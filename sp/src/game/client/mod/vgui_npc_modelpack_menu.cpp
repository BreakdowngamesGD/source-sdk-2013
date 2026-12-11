//========= Copyright Mod Team, All rights reserved. ==========================//
//
// Purpose: GamepadUI-styled NPC Modelpack & NPC Type Workbench Menu.
//          Includes Pinned tab (default), All NPCs browser, Weapon-driven skin
//          controls, Add/Edit Modelpack dialog, Add/Edit NPC Type dialog
//          (with KeyValue vs Separate Hammer Entity mode & auto FGD export),
//          and interactive 3D .mdl viewport.
//
//=============================================================================//

#include "cbase.h"
#include "vgui_npc_modelpack_menu.h"
#include "vgui_model_viewport.h"
#include "npc_modelpack_shared.h"

#include "ienginevgui.h"
#include "cdll_client_int.h"
#include "filesystem.h"
#include "convar.h"
#include "KeyValues.h"

#include <vgui/ISurface.h>
#include <vgui/IInput.h>
#include <vgui/IPanel.h>
#include <vgui/IVGui.h>
#include <vgui/ISystem.h>
#include <vgui/ILocalize.h>
#include <vgui/KeyCode.h>
#include <vgui_controls/Button.h>
#include <vgui_controls/CheckButton.h>
#include <vgui_controls/TextEntry.h>
#include <vgui_controls/Label.h>
#include <vgui_controls/ScrollBar.h>

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

//-----------------------------------------------------------------------------
// GamepadUI Palette (matches mod_ez2/gamepadui/schememainmenu.res)
//-----------------------------------------------------------------------------
static const Color s_ColBackdrop(12, 8, 6, 255);
static const Color s_ColSurface(25, 15, 10, 255);
static const Color s_ColSurfaceDark(18, 11, 7, 255);
static const Color s_ColRowOut(28, 17, 11, 255);
static const Color s_ColRowHover(48, 25, 12, 255);
static const Color s_ColRowSelected(70, 34, 12, 255);
static const Color s_ColAccentOrange(255, 134, 44, 255);
static const Color s_ColBorderSoft(120, 68, 30, 190);
static const Color s_ColTextPrimary(227, 224, 224, 255);
static const Color s_ColTextMuted(168, 156, 148, 255);
static const Color s_ColBtnPressed(255, 255, 255, 255);
static const Color s_ColBtnTextDark(16, 10, 6, 255);

static void StyleGamepadButton(vgui::Button* pBtn, bool bPrimaryAccent = false)
{
	if (!pBtn)
		return;

	pBtn->SetPaintBackgroundEnabled(true);
	pBtn->SetPaintBorderEnabled(true);

	if (bPrimaryAccent)
	{
		pBtn->SetDefaultColor(s_ColBtnTextDark, Color(230, 116, 36, 255));
		pBtn->SetArmedColor(s_ColBtnTextDark, Color(255, 150, 66, 255));
		pBtn->SetDepressedColor(s_ColBtnTextDark, s_ColBtnPressed);
	}
	else
	{
		pBtn->SetDefaultColor(s_ColTextPrimary, s_ColRowOut);
		pBtn->SetArmedColor(s_ColAccentOrange, s_ColRowHover);
		pBtn->SetDepressedColor(s_ColBtnTextDark, s_ColBtnPressed);
	}
}

static bool ContainsCaseInsensitive(const char* pszHaystack, const char* pszNeedle)
{
	if (!pszNeedle || !pszNeedle[0])
		return true;
	if (!pszHaystack || !pszHaystack[0])
		return false;
	return (V_stristr(pszHaystack, pszNeedle) != NULL);
}

//-----------------------------------------------------------------------------
// Helper to parse comma-separated "name=val, 2=1" bodygroup strings
//-----------------------------------------------------------------------------
static void ParseBodygroupText(const char* pszText, CUtlVector<BodygroupSetting_t>& outList)
{
	outList.RemoveAll();
	if (!pszText || !pszText[0])
		return;

	char szCopy[256];
	Q_strncpy(szCopy, pszText, sizeof(szCopy));

	char* pToken = szCopy;
	while (pToken && *pToken)
	{
		while (*pToken == ' ' || *pToken == '\t' || *pToken == ',' || *pToken == ';')
			++pToken;
		if (!*pToken)
			break;

		char* pNext = pToken;
		while (*pNext && *pNext != ',' && *pNext != ';')
			++pNext;
		if (*pNext)
		{
			*pNext = '\0';
			++pNext;
		}

		char* pEq = strchr(pToken, '=');
		if (!pEq)
			pEq = strchr(pToken, ':');
		if (pEq)
		{
			*pEq = '\0';
			const char* pszVal = pEq + 1;
			while (*pszVal == ' ')
				++pszVal;

			// Trim trailing spaces on key
			int len = Q_strlen(pToken);
			while (len > 0 && pToken[len - 1] == ' ')
			{
				pToken[--len] = '\0';
			}

			if (pToken[0])
			{
				BodygroupSetting_t bg;
				Q_strncpy(bg.szName, pToken, sizeof(bg.szName));
				bg.nValue = atoi(pszVal);
				outList.AddToTail(bg);
			}
		}

		pToken = pNext;
	}
}

static void FormatBodygroupText(const CUtlVector<BodygroupSetting_t>& inList, char* pszOut, int nOutLen)
{
	pszOut[0] = '\0';
	for (int i = 0; i < inList.Count(); ++i)
	{
		char szPart[96];
		Q_snprintf(szPart, sizeof(szPart), "%s%s=%d", (i > 0) ? ", " : "", inList[i].szName, inList[i].nValue);
		Q_strncat(pszOut, szPart, nOutLen, COPY_ALL_CHARACTERS);
	}
}

static void ParseTokenListText(const char* pszText, CUtlVector<FixedName64_t>& outList)
{
	outList.RemoveAll();
	if (!pszText || !pszText[0])
		return;

	char szCopy[512];
	Q_strncpy(szCopy, pszText, sizeof(szCopy));

	char* pToken = szCopy;
	while (pToken && *pToken)
	{
		while (*pToken == ' ' || *pToken == '\t' || *pToken == ',' || *pToken == ';')
			++pToken;
		if (!*pToken)
			break;

		char* pNext = pToken;
		while (*pNext && *pNext != ' ' && *pNext != '\t' && *pNext != ',' && *pNext != ';')
			++pNext;
		if (*pNext)
		{
			*pNext = '\0';
			++pNext;
		}

		if (pToken[0])
		{
			FixedName64_t item;
			Q_strncpy(item.szValue, pToken, sizeof(item.szValue));
			outList.AddToTail(item);
		}

		pToken = pNext;
	}
}

static void FormatTokenListText(const CUtlVector<FixedName64_t>& inList, char* pszOut, int nOutLen)
{
	pszOut[0] = '\0';
	for (int i = 0; i < inList.Count(); ++i)
	{
		if (i > 0)
			Q_strncat(pszOut, ", ", nOutLen, COPY_ALL_CHARACTERS);
		Q_strncat(pszOut, inList[i].szValue, nOutLen, COPY_ALL_CHARACTERS);
	}
}

static void ParseWeaponSkinsText(const char* pszText, CUtlVector<WeaponSkinRule_t>& outRules)
{
	outRules.RemoveAll();
	if (!pszText || !pszText[0])
		return;

	char szCopy[512];
	Q_strncpy(szCopy, pszText, sizeof(szCopy));

	char* pToken = szCopy;
	while (pToken && *pToken)
	{
		while (*pToken == ' ' || *pToken == '\t' || *pToken == ';' || *pToken == '\n' || *pToken == '\r')
			++pToken;
		if (!*pToken)
			break;

		char* pNext = pToken;
		while (*pNext && *pNext != ';' && *pNext != '\n' && *pNext != '\r')
			++pNext;
		if (*pNext)
		{
			*pNext = '\0';
			++pNext;
		}

		char* pEq = strchr(pToken, '=');
		if (!pEq)
			pEq = strchr(pToken, ':');
		if (pEq)
		{
			*pEq = '\0';
			const char* pszVal = pEq + 1;
			while (*pszVal == ' ' || *pszVal == '\t')
				++pszVal;

			int len = Q_strlen(pToken);
			while (len > 0 && (pToken[len - 1] == ' ' || pToken[len - 1] == '\t'))
			{
				pToken[--len] = '\0';
			}

			if (pToken[0])
			{
				WeaponSkinRule_t rule;
				Q_strncpy(rule.szWeaponClass, pToken, sizeof(rule.szWeaponClass));
				rule.nSkin = atoi(pszVal);
				if (rule.nSkin >= 0)
				{
					outRules.AddToTail(rule);
				}
			}
		}

		pToken = pNext;
	}
}

static void FormatWeaponSkinsText(const CUtlVector<WeaponSkinRule_t>& inRules, char* pszOut, int nOutLen)
{
	pszOut[0] = '\0';
	for (int i = 0; i < inRules.Count(); ++i)
	{
		char szPart[300];
		Q_snprintf(szPart, sizeof(szPart), "%s%s=%d", (i > 0) ? "; " : "", inRules[i].szWeaponClass, inRules[i].nSkin);
		Q_strncat(pszOut, szPart, nOutLen, COPY_ALL_CHARACTERS);
	}
}

//-----------------------------------------------------------------------------
// Workbench layout helper & Custom Non-Popup High-Z Opaque Dropdown Control
//-----------------------------------------------------------------------------
static void ComputeWorkbenchCardRect(int sw, int sh, int& ox, int& oy, int& w, int& h)
{
	w = MIN(1160, MAX(620, sw - 40));
	h = MIN(700, MAX(460, sh - 40));
	ox = MAX(0, (sw - w) / 2);
	oy = MAX(0, (sh - h) / 2);
}

static void DrawAnsiTextClipped(vgui::HFont font, int x, int y, int maxW, const Color& col, const char* pszText)
{
	if (font == vgui::INVALID_FONT || !g_pVGuiLocalize || !pszText || !pszText[0] || maxW <= 4)
		return;

	char szBuf[256];
	Q_strncpy(szBuf, pszText, sizeof(szBuf));

	wchar_t wszBuf[256];
	g_pVGuiLocalize->ConvertANSIToUnicode(szBuf, wszBuf, sizeof(wszBuf));

	int tw = 0, th = 0;
	vgui::surface()->GetTextSize(font, wszBuf, tw, th);
	if (tw > maxW && maxW > 20)
	{
		int len = Q_strlen(szBuf);
		while (len > 3)
		{
			szBuf[--len] = '\0';
			char szEllipsis[256];
			Q_snprintf(szEllipsis, sizeof(szEllipsis), "%s...", szBuf);
			g_pVGuiLocalize->ConvertANSIToUnicode(szEllipsis, wszBuf, sizeof(wszBuf));
			vgui::surface()->GetTextSize(font, wszBuf, tw, th);
			if (tw <= maxW)
				break;
		}
	}

	int fontH = vgui::surface()->GetFontTall(font);
	int drawY = y;
	if (fontH > 0)
		drawY = y - fontH / 2;

	vgui::surface()->DrawSetTextFont(font);
	vgui::surface()->DrawSetTextColor(col);
	vgui::surface()->DrawSetTextPos(x, drawY);
	vgui::surface()->DrawPrintText(wszBuf, wcslen(wszBuf));
}

struct OpaqueDropdownItem_t
{
	char szText[192];
};

class COpaqueComboBox;

class COpaqueDropdownList : public vgui::Panel
{
	DECLARE_CLASS_SIMPLE(COpaqueDropdownList, vgui::Panel);

public:
	COpaqueDropdownList(vgui::Panel* pParent, const char* pName)
		: BaseClass(pParent, pName)
	{
		m_pOwner = NULL;
		m_bOpen = false;
		m_nScrollOffset = 0;
		m_nVisibleRows = 6;
		m_nRowHeight = 22;
		m_hFont = vgui::INVALID_FONT;

		SetVisible(false);
		SetZPos(9999);
		SetPaintBackgroundEnabled(true);
		SetPaintBorderEnabled(false);
		SetMouseInputEnabled(true);
		SetKeyBoardInputEnabled(true);
	}

	void SetListFont(vgui::HFont hFont) { m_hFont = hFont; }
	void DetachOwner()
	{
		m_pOwner = NULL;
		Close();
	}

	bool IsOpen() const { return m_bOpen && const_cast<COpaqueDropdownList*>(this)->IsVisible(); }

	void OpenFor(COpaqueComboBox* pOwner, int x, int y, int w, int h, int rowH, int visRows, int initialScroll)
	{
		m_pOwner = pOwner;
		m_nRowHeight = MAX(18, rowH);
		m_nVisibleRows = MAX(1, visRows);
		m_nScrollOffset = MAX(0, initialScroll);
		m_bOpen = true;

		SetBounds(x, y, w, h);
		SetZPos(9999);
		SetVisible(true);
		MoveToFront();
		if (vgui::input())
		{
			vgui::input()->SetMouseCapture(GetVPanel());
		}
	}

	void Close()
	{
		m_bOpen = false;
		SetVisible(false);
		if (vgui::input() && vgui::input()->GetMouseCapture() == GetVPanel())
		{
			vgui::input()->SetMouseCapture(NULL);
		}
	}

protected:
	virtual void ApplySchemeSettings(vgui::IScheme* pScheme)
	{
		BaseClass::ApplySchemeSettings(pScheme);
		if (pScheme && m_hFont == vgui::INVALID_FONT)
		{
			m_hFont = pScheme->GetFont("Default", false);
		}
		SetPaintBackgroundEnabled(true);
		SetPaintBorderEnabled(false);
	}

	virtual void OnThink();
	virtual void PaintBackground();
	virtual void Paint();
	virtual void OnMousePressed(vgui::MouseCode code);
	virtual void OnMouseWheeled(int delta);

private:
	COpaqueComboBox* m_pOwner;
	bool m_bOpen;
	int m_nScrollOffset;
	int m_nVisibleRows;
	int m_nRowHeight;
	vgui::HFont m_hFont;
};

class COpaqueComboBox : public vgui::Panel
{
	DECLARE_CLASS_SIMPLE(COpaqueComboBox, vgui::Panel);

public:
	COpaqueComboBox(vgui::Panel* parent, const char* panelName, int numLines, bool allowEdit)
		: BaseClass(parent, panelName)
	{
		(void)allowEdit;
		m_nMaxLines = clamp(numLines, 2, 16);
		m_nActiveItem = -1;
		m_bHovered = false;
		m_hFont = vgui::INVALID_FONT;

		SetPaintBackgroundEnabled(true);
		SetPaintBorderEnabled(false);
		SetMouseInputEnabled(true);
		SetKeyBoardInputEnabled(false);

		m_pListPanel = new COpaqueDropdownList(parent, "OpaqueDropdownList");
	}

	virtual ~COpaqueComboBox()
	{
		if (m_pListPanel)
		{
			m_pListPanel->DetachOwner();
			m_pListPanel = NULL;
		}
	}

	int AddItem(const char* pszText, KeyValues* pUserData)
	{
		(void)pUserData;
		OpaqueDropdownItem_t item;
		Q_strncpy(item.szText, pszText ? pszText : "", sizeof(item.szText));
		int idx = m_vecItems.AddToTail(item);
		if (m_nActiveItem < 0)
			m_nActiveItem = 0;
		return idx;
	}

	void RemoveAll()
	{
		CloseDropdown();
		m_vecItems.RemoveAll();
		m_nActiveItem = -1;
	}

	void ActivateItem(int index)
	{
		if (!m_vecItems.IsValidIndex(index))
			return;

		m_nActiveItem = index;
		PostTextChangedSignal();
	}

	int GetActiveItem() const { return m_nActiveItem; }
	int GetItemCount() const { return m_vecItems.Count(); }

	const char* GetItemText(int index) const
	{
		if (m_vecItems.IsValidIndex(index))
			return m_vecItems[index].szText;
		return "";
	}

	bool IsDropdownOpen() const
	{
		return (m_pListPanel && m_pListPanel->IsOpen());
	}

	void CloseDropdown()
	{
		if (m_pListPanel && m_pListPanel->IsOpen())
		{
			m_pListPanel->Close();
		}
	}

	void SelectFromDropdown(int index)
	{
		CloseDropdown();
		if (m_vecItems.IsValidIndex(index))
		{
			m_nActiveItem = index;
			vgui::surface()->PlaySound("ui/buttonclickrelease.wav");
			PostTextChangedSignal();
		}
	}

	virtual void SetVisible(bool state)
	{
		BaseClass::SetVisible(state);
		if (!state)
		{
			CloseDropdown();
		}
	}

protected:
	virtual void ApplySchemeSettings(vgui::IScheme* pScheme)
	{
		BaseClass::ApplySchemeSettings(pScheme);
		if (pScheme)
		{
			m_hFont = pScheme->GetFont("Default", false);
		}
		if (m_hFont == vgui::INVALID_FONT)
		{
			m_hFont = vgui::surface()->CreateFont();
			vgui::surface()->SetFontGlyphSet(m_hFont, "Tahoma", 13, 500, 0, 0, vgui::ISurface::FONTFLAG_ANTIALIAS);
		}
		if (m_pListPanel)
		{
			m_pListPanel->SetListFont(m_hFont);
		}
		SetPaintBackgroundEnabled(true);
		SetPaintBorderEnabled(false);
	}

	virtual void OnCursorEntered()
	{
		m_bHovered = true;
		BaseClass::OnCursorEntered();
	}

	virtual void OnCursorExited()
	{
		m_bHovered = false;
		BaseClass::OnCursorExited();
	}

	virtual void OnMousePressed(vgui::MouseCode code)
	{
		if (code != MOUSE_LEFT)
		{
			BaseClass::OnMousePressed(code);
			return;
		}

		vgui::surface()->PlaySound("ui/buttonclickrelease.wav");
		if (IsDropdownOpen())
		{
			CloseDropdown();
			return;
		}

		OpenDropdown();
	}

	virtual void PaintBackground()
	{
		int w, h;
		GetSize(w, h);
		Color bg = (IsDropdownOpen() || m_bHovered) ? s_ColRowHover : s_ColRowOut;
		vgui::surface()->DrawSetColor(bg);
		vgui::surface()->DrawFilledRect(0, 0, w, h);
	}

	virtual void Paint()
	{
		int w, h;
		GetSize(w, h);

		if (m_hFont == vgui::INVALID_FONT)
		{
			m_hFont = vgui::surface()->CreateFont();
			vgui::surface()->SetFontGlyphSet(m_hFont, "Tahoma", 13, 500, 0, 0, vgui::ISurface::FONTFLAG_ANTIALIAS);
			if (m_pListPanel)
				m_pListPanel->SetListFont(m_hFont);
		}

		// Border
		vgui::surface()->DrawSetColor((IsDropdownOpen() || m_bHovered) ? s_ColAccentOrange : s_ColBorderSoft);
		vgui::surface()->DrawOutlinedRect(0, 0, w, h);

		// Chevron divider & arrow button box on right
		int arrowBoxX = MAX(4, w - 20);
		vgui::surface()->DrawSetColor(Color(42, 24, 14, 255));
		vgui::surface()->DrawFilledRect(arrowBoxX, 1, w - 1, h - 1);
		vgui::surface()->DrawSetColor(s_ColBorderSoft);
		vgui::surface()->DrawLine(arrowBoxX, 1, arrowBoxX, h - 1);

		// Chevron glyph ('v' or '^')
		int cx = arrowBoxX + (w - arrowBoxX) / 2;
		int cy = h / 2;
		vgui::surface()->DrawSetColor((IsDropdownOpen() || m_bHovered) ? s_ColAccentOrange : s_ColTextPrimary);
		if (IsDropdownOpen())
		{
			vgui::surface()->DrawLine(cx - 4, cy + 2, cx, cy - 2);
			vgui::surface()->DrawLine(cx, cy - 2, cx + 4, cy + 2);
		}
		else
		{
			vgui::surface()->DrawLine(cx - 4, cy - 2, cx, cy + 2);
			vgui::surface()->DrawLine(cx, cy + 2, cx + 4, cy - 2);
		}

		// Active label
		if (m_vecItems.IsValidIndex(m_nActiveItem))
		{
			DrawAnsiTextClipped(m_hFont, 8, h / 2, MAX(8, arrowBoxX - 12), s_ColTextPrimary, m_vecItems[m_nActiveItem].szText);
		}
	}

private:
	void PostTextChangedSignal()
	{
		KeyValues* pMsg = new KeyValues("TextChanged");
		pMsg->SetPtr("panel", this);
		PostActionSignal(pMsg);
	}

	void OpenDropdown()
	{
		if (!m_pListPanel || m_vecItems.Count() <= 0)
			return;

		vgui::Panel* pParent = GetParent();
		if (pParent && m_pListPanel->GetParent() != pParent)
		{
			m_pListPanel->SetParent(pParent);
		}

		if (m_hFont != vgui::INVALID_FONT)
		{
			m_pListPanel->SetListFont(m_hFont);
		}

		int bx, by, bw, bh;
		GetBounds(bx, by, bw, bh);

		int pw = 1024, ph = 768;
		if (pParent)
		{
			pParent->GetSize(pw, ph);
		}

		const int rowH = 22;
		int nVisRows = MIN(m_nMaxLines, m_vecItems.Count());
		if (nVisRows < 1)
			nVisRows = 1;

		int listW = MAX(bw, 160);
		if (listW > pw - 16)
			listW = MAX(80, pw - 16);

		int lx = bx;
		if (lx + listW > pw - 8)
			lx = MAX(8, pw - 8 - listW);

		int listH = nVisRows * rowH + 4;
		int spaceBelow = ph - (by + bh + 6);
		int spaceAbove = by - 6;

		int ly = by + bh + 1;
		if (listH > spaceBelow)
		{
			if (spaceAbove >= listH || spaceAbove > spaceBelow)
			{
				nVisRows = MIN(nVisRows, MAX(1, (spaceAbove - 4) / rowH));
				listH = nVisRows * rowH + 4;
				ly = by - listH - 1;
			}
			else
			{
				nVisRows = MIN(nVisRows, MAX(1, (spaceBelow - 4) / rowH));
				listH = nVisRows * rowH + 4;
				ly = by + bh + 1;
			}
		}

		int nMaxScroll = MAX(0, m_vecItems.Count() - nVisRows);
		int initialScroll = 0;
		if (m_nActiveItem >= nVisRows)
		{
			initialScroll = clamp(m_nActiveItem - nVisRows / 2, 0, nMaxScroll);
		}

		m_pListPanel->OpenFor(this, lx, ly, listW, listH, rowH, nVisRows, initialScroll);
	}

	int m_nMaxLines;
	int m_nActiveItem;
	bool m_bHovered;
	vgui::HFont m_hFont;
	CUtlVector<OpaqueDropdownItem_t> m_vecItems;
	COpaqueDropdownList* m_pListPanel;
};

void COpaqueDropdownList::OnThink()
{
	BaseClass::OnThink();
	if (!m_bOpen)
		return;

	if (!m_pOwner || !m_pOwner->IsVisible() || (GetParent() && !GetParent()->IsVisible()))
	{
		Close();
		return;
	}

	SetZPos(9999);
	MoveToFront();
	if (vgui::input() && vgui::input()->GetMouseCapture() != GetVPanel())
	{
		vgui::input()->SetMouseCapture(GetVPanel());
	}
}

void COpaqueDropdownList::PaintBackground()
{
	int w, h;
	GetSize(w, h);
	vgui::surface()->DrawSetColor(Color(14, 9, 6, 255));
	vgui::surface()->DrawFilledRect(0, 0, w, h);
}

void COpaqueDropdownList::Paint()
{
	if (!m_pOwner)
		return;

	int w, h;
	GetSize(w, h);

	// Solid opaque base fill blocking everything underneath
	vgui::surface()->DrawSetColor(Color(16, 10, 7, 255));
	vgui::surface()->DrawFilledRect(0, 0, w, h);

	if (m_hFont == vgui::INVALID_FONT)
	{
		m_hFont = vgui::surface()->CreateFont();
		vgui::surface()->SetFontGlyphSet(m_hFont, "Tahoma", 13, 500, 0, 0, vgui::ISurface::FONTFLAG_ANTIALIAS);
	}

	int nTotal = m_pOwner->GetItemCount();
	int nActive = m_pOwner->GetActiveItem();
	bool bHasScroll = (nTotal > m_nVisibleRows);
	int scrollStripW = bHasScroll ? 14 : 0;
	int itemAreaW = w - 2 - scrollStripW;

	int mx = -1, my = -1;
	if (vgui::input())
	{
		vgui::input()->GetCursorPos(mx, my);
		ScreenToLocal(mx, my);
	}
	int hoverVisRow = -1;
	if (mx >= 1 && mx < 1 + itemAreaW && my >= 2 && my < 2 + m_nVisibleRows * m_nRowHeight)
	{
		hoverVisRow = (my - 2) / m_nRowHeight;
	}

	for (int r = 0; r < m_nVisibleRows; ++r)
	{
		int idx = m_nScrollOffset + r;
		int ry = 2 + r * m_nRowHeight;
		if (idx >= nTotal)
			break;

		bool bHovered = (r == hoverVisRow);
		bool bSelected = (idx == nActive);

		Color rowBg = (idx % 2 == 0) ? Color(22, 13, 9, 255) : Color(27, 16, 11, 255);
		Color textCol = s_ColTextPrimary;

		if (bHovered)
		{
			rowBg = s_ColAccentOrange;
			textCol = s_ColBtnTextDark;
		}
		else if (bSelected)
		{
			rowBg = s_ColRowSelected;
			textCol = s_ColAccentOrange;
		}

		vgui::surface()->DrawSetColor(rowBg);
		vgui::surface()->DrawFilledRect(1, ry, 1 + itemAreaW, ry + m_nRowHeight);

		DrawAnsiTextClipped(m_hFont, 8, ry + m_nRowHeight / 2, MAX(8, itemAreaW - 14), textCol, m_pOwner->GetItemText(idx));
	}

	if (bHasScroll)
	{
		int trackX = w - scrollStripW - 1;
		int trackY = 2;
		int trackH = h - 4;

		vgui::surface()->DrawSetColor(Color(12, 8, 5, 255));
		vgui::surface()->DrawFilledRect(trackX, trackY, w - 1, h - 2);

		int thumbH = MAX(16, (trackH * m_nVisibleRows) / nTotal);
		int nMaxScroll = MAX(1, nTotal - m_nVisibleRows);
		int thumbY = trackY + ((trackH - thumbH) * m_nScrollOffset) / nMaxScroll;

		vgui::surface()->DrawSetColor(s_ColAccentOrange);
		vgui::surface()->DrawFilledRect(trackX + 2, thumbY, w - 3, thumbY + thumbH);
	}

	// Crisp opaque orange border
	vgui::surface()->DrawSetColor(s_ColAccentOrange);
	vgui::surface()->DrawOutlinedRect(0, 0, w, h);
}

void COpaqueDropdownList::OnMousePressed(vgui::MouseCode code)
{
	if (!m_pOwner)
	{
		Close();
		return;
	}

	if (code != MOUSE_LEFT)
	{
		Close();
		return;
	}

	int mx = -1, my = -1;
	if (vgui::input())
	{
		vgui::input()->GetCursorPos(mx, my);
		ScreenToLocal(mx, my);
	}

	int w, h;
	GetSize(w, h);

	if (mx < 0 || mx >= w || my < 0 || my >= h)
	{
		Close();
		return;
	}

	int nTotal = m_pOwner->GetItemCount();
	bool bHasScroll = (nTotal > m_nVisibleRows);
	if (bHasScroll && mx >= w - 16)
	{
		int nMaxScroll = MAX(0, nTotal - m_nVisibleRows);
		int trackH = MAX(1, h - 4);
		float frac = clamp((float)(my - 2) / (float)trackH, 0.0f, 1.0f);
		m_nScrollOffset = clamp((int)(frac * (float)(nMaxScroll + 1)), 0, nMaxScroll);
		return;
	}

	int visRow = (my - 2) / m_nRowHeight;
	int idx = m_nScrollOffset + visRow;
	if (visRow >= 0 && visRow < m_nVisibleRows && idx >= 0 && idx < nTotal)
	{
		m_pOwner->SelectFromDropdown(idx);
	}
	else
	{
		Close();
	}
}

void COpaqueDropdownList::OnMouseWheeled(int delta)
{
	if (!m_pOwner)
		return;

	int nTotal = m_pOwner->GetItemCount();
	int nMaxScroll = MAX(0, nTotal - m_nVisibleRows);
	if (nMaxScroll <= 0)
		return;

	m_nScrollOffset = clamp(m_nScrollOffset - (delta > 0 ? 1 : -1), 0, nMaxScroll);
}

//-----------------------------------------------------------------------------
// Sub-Dialog A: Add / Edit Custom NPC Type
//-----------------------------------------------------------------------------
class CNPCTypeEditorDialog : public vgui::EditablePanel
{
	DECLARE_CLASS_SIMPLE(CNPCTypeEditorDialog, vgui::EditablePanel);

public:
	CNPCTypeEditorDialog(CNPCModelpackMenuPanel* pOwner);

	void OpenCreate(const char* pszSuggestedBaseClass, const char* pszSuggestedModel);
	void OpenEdit(const NPCTypeDef_t* pExisting);
	bool IsAnyDropdownVisible() const
	{
		return (m_pBaseClassCombo && m_pBaseClassCombo->IsDropdownOpen()) ||
			(m_pModeCombo && m_pModeCombo->IsDropdownOpen()) ||
			(m_pDefaultWeaponCombo && m_pDefaultWeaponCombo->IsDropdownOpen());
	}
	void CloseAllDropdowns()
	{
		if (m_pBaseClassCombo) m_pBaseClassCombo->CloseDropdown();
		if (m_pModeCombo) m_pModeCombo->CloseDropdown();
		if (m_pDefaultWeaponCombo) m_pDefaultWeaponCombo->CloseDropdown();
	}

protected:
	virtual void PerformLayout();
	virtual void PaintBackground();
	virtual void OnCommand(const char* command);
	virtual void OnKeyCodePressed(vgui::KeyCode code);

private:
	void PopulateCombos(const char* pszSelectBase, const char* pszSelectDefaultWpn);

	CNPCModelpackMenuPanel* m_pOwner;
	bool m_bEditExisting;
	char m_szOriginalId[MODELPACK_MAX_NAME];

	CUtlVector<FixedName64_t> m_vecBaseClassIds;
	CUtlVector<FixedName64_t> m_vecWeaponIds;

	vgui::Label* m_pTitleLabel;
	vgui::TextEntry* m_pIdEntry;
	vgui::TextEntry* m_pDisplayEntry;
	COpaqueComboBox* m_pBaseClassCombo;
	COpaqueComboBox* m_pModeCombo;
	vgui::TextEntry* m_pCategoryEntry;
	vgui::TextEntry* m_pFGDBaseEntry;
	vgui::TextEntry* m_pModelEntry;
	vgui::TextEntry* m_pSkinEntry;
	vgui::TextEntry* m_pBodygroupEntry;
	vgui::TextEntry* m_pHealthEntry;
	vgui::TextEntry* m_pHealthCvarEntry;
	vgui::TextEntry* m_pHealthMultEntry;
	vgui::TextEntry* m_pFlagsEntry;
	vgui::CheckButton* m_pRespectHammerSkinCheck;
	COpaqueComboBox* m_pDefaultWeaponCombo;
	vgui::TextEntry* m_pAllowedWeaponsEntry;
	vgui::Button* m_pAddWpnToAllowedBtn;
	vgui::TextEntry* m_pWeaponSkinsEntry;

	vgui::Button* m_pSaveBtn;
	vgui::Button* m_pDeleteBtn;
	vgui::Button* m_pCancelBtn;

	vgui::Label* m_pLabels[16];
};

CNPCTypeEditorDialog::CNPCTypeEditorDialog(CNPCModelpackMenuPanel* pOwner)
	: BaseClass(pOwner, "NPCTypeEditorDialog")
{
	m_pOwner = pOwner;
	m_bEditExisting = false;
	m_szOriginalId[0] = '\0';

	SetVisible(false);
	SetZPos(5500);
	SetPaintBackgroundEnabled(true);
	SetMouseInputEnabled(true);
	SetKeyBoardInputEnabled(true);

	m_pTitleLabel = new vgui::Label(this, "Title", "CREATE / EDIT NPC TYPE");
	m_pTitleLabel->SetFgColor(s_ColAccentOrange);

	const char* pszFieldLabels[16] =
	{
		"Type ID:",
		"Display Name:",
		"Base NPC Class:",
		"Hammer Exposure:",
		"FGD Category:",
		"FGD Base:",
		"Model (.mdl):",
		"Default Skin:",
		"Bodygroups:",
		"Health (0=base):",
		"Health ConVar:",
		"Health Mult:",
		"Flags (e.g. elite):",
		"Default Weapon:",
		"Allowed Weapons:",
		"Weapon Skin Rules:"
	};

	for (int i = 0; i < 16; ++i)
	{
		m_pLabels[i] = new vgui::Label(this, "FieldLbl", pszFieldLabels[i]);
		m_pLabels[i]->SetFgColor(s_ColTextPrimary);
	}

	m_pIdEntry = new vgui::TextEntry(this, "IdEntry");
	m_pDisplayEntry = new vgui::TextEntry(this, "DisplayEntry");
	m_pBaseClassCombo = new COpaqueComboBox(this, "BaseClassCombo", 10, false);
	m_pModeCombo = new COpaqueComboBox(this, "ModeCombo", 4, false);
	m_pModeCombo->AddItem("KeyValue Preset (npctype dropdown)", NULL);
	m_pModeCombo->AddItem("Separate Hammer Entity (@NPCClass)", NULL);

	m_pCategoryEntry = new vgui::TextEntry(this, "CategoryEntry");
	m_pFGDBaseEntry = new vgui::TextEntry(this, "FGDBaseEntry");
	m_pModelEntry = new vgui::TextEntry(this, "ModelEntry");
	m_pSkinEntry = new vgui::TextEntry(this, "SkinEntry");
	m_pBodygroupEntry = new vgui::TextEntry(this, "BodygroupEntry");
	m_pHealthEntry = new vgui::TextEntry(this, "HealthEntry");
	m_pHealthCvarEntry = new vgui::TextEntry(this, "HealthCvarEntry");
	m_pHealthMultEntry = new vgui::TextEntry(this, "HealthMultEntry");
	m_pFlagsEntry = new vgui::TextEntry(this, "FlagsEntry");

	m_pRespectHammerSkinCheck = new vgui::CheckButton(this, "RespectHammer", "Respect Hammer Skin");
	m_pRespectHammerSkinCheck->SetFgColor(s_ColTextPrimary);

	m_pDefaultWeaponCombo = new COpaqueComboBox(this, "DefWeaponCombo", 10, false);
	m_pAllowedWeaponsEntry = new vgui::TextEntry(this, "AllowedWpnsEntry");
	m_pAddWpnToAllowedBtn = new vgui::Button(this, "AddWpnBtn", "+ Add Default Wpn", this, "add_wpn");
	m_pWeaponSkinsEntry = new vgui::TextEntry(this, "WeaponSkinsEntry");
	StyleGamepadButton(m_pAddWpnToAllowedBtn);

	m_pSaveBtn = new vgui::Button(this, "SaveTypeBtn", "SAVE & EXPORT FGD", this, "save_type");
	m_pDeleteBtn = new vgui::Button(this, "DeleteTypeBtn", "DELETE TYPE", this, "delete_type");
	m_pCancelBtn = new vgui::Button(this, "CancelTypeBtn", "CANCEL", this, "cancel_type");
	StyleGamepadButton(m_pSaveBtn, true);
	StyleGamepadButton(m_pDeleteBtn);
	StyleGamepadButton(m_pCancelBtn);
}

void CNPCTypeEditorDialog::PopulateCombos(const char* pszSelectBase, const char* pszSelectDefaultWpn)
{
	m_pBaseClassCombo->RemoveAll();
	m_vecBaseClassIds.RemoveAll();

	int nBaseSel = 0;
	int nClasses = NPCModelpackSystem()->GetNPCClassCount();
	for (int i = 0; i < nClasses; ++i)
	{
		const NPCClassRegistryItem_t* pCls = NPCModelpackSystem()->GetNPCClass(i);
		if (!pCls)
			continue;
		FixedName64_t item;
		Q_strncpy(item.szValue, pCls->szClassname, sizeof(item.szValue));
		int idx = m_vecBaseClassIds.AddToTail(item);
		m_pBaseClassCombo->AddItem(pCls->szClassname, NULL);
		if (pszSelectBase && !Q_stricmp(pCls->szClassname, pszSelectBase))
			nBaseSel = idx;
	}
	if (m_vecBaseClassIds.Count() > 0)
		m_pBaseClassCombo->ActivateItem(nBaseSel);

	m_pDefaultWeaponCombo->RemoveAll();
	m_vecWeaponIds.RemoveAll();

	FixedName64_t noneWpn;
	Q_strncpy(noneWpn.szValue, "", sizeof(noneWpn.szValue));
	m_vecWeaponIds.AddToTail(noneWpn);
	m_pDefaultWeaponCombo->AddItem("<Inherit Base Weapon>", NULL);

	CUtlVector<WeaponCatalogEntry_t> vecCatalog;
	NPCModelpackSystem()->CollectKnownWeapons(vecCatalog);

	int nWpnSel = 0;
	for (int i = 0; i < vecCatalog.Count(); ++i)
	{
		FixedName64_t w;
		Q_strncpy(w.szValue, vecCatalog[i].szClassname, sizeof(w.szValue));
		int idx = m_vecWeaponIds.AddToTail(w);

		char szLabel[128];
		Q_snprintf(szLabel, sizeof(szLabel), "%s (%s)", vecCatalog[i].szDisplayName, vecCatalog[i].szClassname);
		m_pDefaultWeaponCombo->AddItem(szLabel, NULL);

		if (pszSelectDefaultWpn && pszSelectDefaultWpn[0] && !Q_stricmp(vecCatalog[i].szClassname, pszSelectDefaultWpn))
			nWpnSel = idx;
	}
	m_pDefaultWeaponCombo->ActivateItem(nWpnSel);
}

void CNPCTypeEditorDialog::OpenCreate(const char* pszSuggestedBaseClass, const char* pszSuggestedModel)
{
	m_bEditExisting = false;
	m_szOriginalId[0] = '\0';

	m_pTitleLabel->SetText("CREATE NEW NPC TYPE");
	m_pIdEntry->SetText("npc_custom_variant");
	m_pDisplayEntry->SetText("Custom NPC Variant");
	m_pModeCombo->ActivateItem(0);
	m_pCategoryEntry->SetText("NPCs");
	m_pFGDBaseEntry->SetText(pszSuggestedBaseClass ? pszSuggestedBaseClass : "npc_combine_s");
	m_pModelEntry->SetText(pszSuggestedModel ? pszSuggestedModel : "");
	m_pSkinEntry->SetText("-1");
	m_pBodygroupEntry->SetText("");
	m_pHealthEntry->SetText("0");
	m_pHealthCvarEntry->SetText("");
	m_pHealthMultEntry->SetText("1.0");
	m_pFlagsEntry->SetText("");
	m_pRespectHammerSkinCheck->SetSelected(true);
	m_pAllowedWeaponsEntry->SetText("");
	m_pWeaponSkinsEntry->SetText("");
	m_pDeleteBtn->SetEnabled(false);

	PopulateCombos(pszSuggestedBaseClass ? pszSuggestedBaseClass : "npc_combine_s", "");

	SetZPos(5500);
	SetVisible(true);
	MoveToFront();
	InvalidateLayout(true);
	RequestFocus();
}

void CNPCTypeEditorDialog::OpenEdit(const NPCTypeDef_t* pExisting)
{
	if (!pExisting)
		return;

	m_bEditExisting = true;
	Q_strncpy(m_szOriginalId, pExisting->szId, sizeof(m_szOriginalId));

	m_pTitleLabel->SetText("EDIT NPC TYPE");
	m_pIdEntry->SetText(pExisting->szId);
	m_pDisplayEntry->SetText(pExisting->szDisplayName);
	m_pModeCombo->ActivateItem((pExisting->eMode == NPC_TYPE_MODE_ENTITY) ? 1 : 0);
	m_pCategoryEntry->SetText(pExisting->szFGDCategory);
	m_pFGDBaseEntry->SetText(pExisting->szFGDBase);
	m_pModelEntry->SetText(pExisting->szModel);

	char szBuf[64];
	Q_snprintf(szBuf, sizeof(szBuf), "%d", pExisting->nSkin);
	m_pSkinEntry->SetText(szBuf);

	char szBG[256];
	FormatBodygroupText(pExisting->vecBodygroups, szBG, sizeof(szBG));
	m_pBodygroupEntry->SetText(szBG);

	Q_snprintf(szBuf, sizeof(szBuf), "%d", pExisting->nHealth);
	m_pHealthEntry->SetText(szBuf);

	m_pHealthCvarEntry->SetText(pExisting->szHealthCvar);

	Q_snprintf(szBuf, sizeof(szBuf), "%.2f", pExisting->flHealthMult);
	m_pHealthMultEntry->SetText(szBuf);

	m_pFlagsEntry->SetText(pExisting->szFlags);
	m_pRespectHammerSkinCheck->SetSelected(pExisting->bRespectHammerSkin);

	char szWpnList[512];
	FormatTokenListText(pExisting->vecAllowedWeapons, szWpnList, sizeof(szWpnList));
	m_pAllowedWeaponsEntry->SetText(szWpnList);

	FormatWeaponSkinsText(pExisting->vecWeaponSkins, szWpnList, sizeof(szWpnList));
	m_pWeaponSkinsEntry->SetText(szWpnList);
	m_pDeleteBtn->SetEnabled(true);

	PopulateCombos(pExisting->szBaseClass, pExisting->szDefaultWeapon);

	SetZPos(5500);
	SetVisible(true);
	MoveToFront();
	InvalidateLayout(true);
	RequestFocus();
}

void CNPCTypeEditorDialog::PerformLayout()
{
	BaseClass::PerformLayout();

	int pw = 700, ph = 568;
	if (GetParent())
	{
		int w, h;
		GetParent()->GetSize(w, h);
		SetBounds((w - pw) / 2, (h - ph) / 2, pw, ph);
	}
	else
	{
		SetSize(pw, ph);
	}

	m_pTitleLabel->SetBounds(20, 14, pw - 40, 24);

	int y = 46;
	const int rowH = 26;
	const int lblW = 148;
	const int fldX = 172;
	const int fldW = pw - fldX - 22;

	m_pLabels[0]->SetBounds(20, y, lblW, 22);
	m_pIdEntry->SetBounds(fldX, y, fldW, 22);
	y += rowH;

	m_pLabels[1]->SetBounds(20, y, lblW, 22);
	m_pDisplayEntry->SetBounds(fldX, y, fldW, 22);
	y += rowH;

	m_pLabels[2]->SetBounds(20, y, lblW, 22);
	m_pBaseClassCombo->SetBounds(fldX, y, 220, 22);
	m_pLabels[3]->SetBounds(402, y, 120, 22);
	m_pModeCombo->SetBounds(518, y, pw - 540, 22);
	y += rowH;

	m_pLabels[4]->SetBounds(20, y, lblW, 22);
	m_pCategoryEntry->SetBounds(fldX, y, 160, 22);
	m_pLabels[5]->SetBounds(342, y, 80, 22);
	m_pFGDBaseEntry->SetBounds(420, y, pw - 442, 22);
	y += rowH;

	m_pLabels[6]->SetBounds(20, y, lblW, 22);
	m_pModelEntry->SetBounds(fldX, y, fldW, 22);
	y += rowH;

	m_pLabels[7]->SetBounds(20, y, lblW, 22);
	m_pSkinEntry->SetBounds(fldX, y, 72, 22);
	m_pLabels[8]->SetBounds(256, y, 90, 22);
	m_pBodygroupEntry->SetBounds(346, y, pw - 368, 22);
	y += rowH;

	m_pLabels[9]->SetBounds(20, y, lblW, 22);
	m_pHealthEntry->SetBounds(fldX, y, 80, 22);
	m_pLabels[10]->SetBounds(262, y, 100, 22);
	m_pHealthCvarEntry->SetBounds(364, y, 166, 22);
	m_pLabels[11]->SetBounds(538, y, 76, 22);
	m_pHealthMultEntry->SetBounds(616, y, 62, 22);
	y += rowH;

	m_pLabels[12]->SetBounds(20, y, lblW, 22);
	m_pFlagsEntry->SetBounds(fldX, y, 220, 22);
	m_pRespectHammerSkinCheck->SetBounds(406, y, 240, 22);
	y += rowH;

	m_pLabels[13]->SetBounds(20, y, lblW, 22);
	m_pDefaultWeaponCombo->SetBounds(fldX, y, 310, 22);
	m_pAddWpnToAllowedBtn->SetBounds(492, y, 186, 22);
	y += rowH;

	m_pLabels[14]->SetBounds(20, y, lblW, 22);
	m_pAllowedWeaponsEntry->SetBounds(fldX, y, fldW, 42);
	y += 48;

	m_pLabels[15]->SetBounds(20, y, lblW, 22);
	m_pWeaponSkinsEntry->SetBounds(fldX, y, fldW, 24);

	int btnY = ph - 44;
	m_pSaveBtn->SetBounds(20, btnY, 210, 28);
	m_pDeleteBtn->SetBounds(242, btnY, 130, 28);
	m_pCancelBtn->SetBounds(pw - 140, btnY, 120, 28);
}

void CNPCTypeEditorDialog::PaintBackground()
{
	int w, h;
	GetSize(w, h);
	vgui::surface()->DrawSetColor(s_ColSurfaceDark);
	vgui::surface()->DrawFilledRect(0, 0, w, h);
	vgui::surface()->DrawSetColor(s_ColAccentOrange);
	vgui::surface()->DrawOutlinedRect(0, 0, w, h);
}

void CNPCTypeEditorDialog::OnKeyCodePressed(vgui::KeyCode code)
{
	if (code == KEY_ESCAPE || code == KEY_XBUTTON_B)
	{
		if (IsAnyDropdownVisible())
		{
			CloseAllDropdowns();
			return;
		}
		CloseAllDropdowns();
		SetVisible(false);
		return;
	}
	BaseClass::OnKeyCodePressed(code);
}

void CNPCTypeEditorDialog::OnCommand(const char* command)
{
	if (!Q_stricmp(command, "cancel_type"))
	{
		vgui::surface()->PlaySound("ui/buttonclickrelease.wav");
		CloseAllDropdowns();
		SetVisible(false);
		return;
	}

	if (!Q_stricmp(command, "add_wpn"))
	{
		int idx = m_pDefaultWeaponCombo->GetActiveItem();
		if (m_vecWeaponIds.IsValidIndex(idx) && m_vecWeaponIds[idx].szValue[0])
		{
			char szCur[512];
			m_pAllowedWeaponsEntry->GetText(szCur, sizeof(szCur));
			if (!ContainsCaseInsensitive(szCur, m_vecWeaponIds[idx].szValue))
			{
				if (szCur[0])
					Q_strncat(szCur, ", ", sizeof(szCur), COPY_ALL_CHARACTERS);
				Q_strncat(szCur, m_vecWeaponIds[idx].szValue, sizeof(szCur), COPY_ALL_CHARACTERS);
				m_pAllowedWeaponsEntry->SetText(szCur);
			}
		}
		return;
	}

	if (!Q_stricmp(command, "delete_type"))
	{
		vgui::surface()->PlaySound("ui/buttonclickrelease.wav");
		if (m_bEditExisting && m_szOriginalId[0])
		{
			NPCModelpackSystem()->RemoveNPCType(m_szOriginalId);
			engine->ClientCmd_Unrestricted("npc_modelpacks_reload\n");
			m_pOwner->RefreshAllData(NULL);
			m_pOwner->SetStatusText("Removed NPC Type '%s' & regenerated FGD.", m_szOriginalId);
		}
		CloseAllDropdowns();
		SetVisible(false);
		return;
	}

	if (!Q_stricmp(command, "save_type"))
	{
		vgui::surface()->PlaySound("ui/buttonclickrelease.wav");

		NPCTypeDef_t def;
		if (m_bEditExisting)
		{
			if (const NPCTypeDef_t* pPrev = NPCModelpackSystem()->FindNPCType(m_szOriginalId))
				def.CopyFrom(*pPrev);
		}

		char szTmp[512];
		m_pIdEntry->GetText(def.szId, sizeof(def.szId));
		m_pDisplayEntry->GetText(def.szDisplayName, sizeof(def.szDisplayName));

		int iBaseIdx = m_pBaseClassCombo->GetActiveItem();
		if (m_vecBaseClassIds.IsValidIndex(iBaseIdx))
			Q_strncpy(def.szBaseClass, m_vecBaseClassIds[iBaseIdx].szValue, sizeof(def.szBaseClass));
		else
			Q_strncpy(def.szBaseClass, "npc_combine_s", sizeof(def.szBaseClass));

		def.eMode = (m_pModeCombo->GetActiveItem() == 1) ? NPC_TYPE_MODE_ENTITY : NPC_TYPE_MODE_KEYVALUE;
		m_pCategoryEntry->GetText(def.szFGDCategory, sizeof(def.szFGDCategory));
		m_pFGDBaseEntry->GetText(def.szFGDBase, sizeof(def.szFGDBase));
		m_pModelEntry->GetText(def.szModel, sizeof(def.szModel));
		V_FixSlashes(def.szModel, '/');

		m_pSkinEntry->GetText(szTmp, sizeof(szTmp));
		def.nSkin = szTmp[0] ? atoi(szTmp) : -1;

		m_pBodygroupEntry->GetText(szTmp, sizeof(szTmp));
		ParseBodygroupText(szTmp, def.vecBodygroups);

		m_pHealthEntry->GetText(szTmp, sizeof(szTmp));
		def.nHealth = atoi(szTmp);

		m_pHealthCvarEntry->GetText(def.szHealthCvar, sizeof(def.szHealthCvar));

		m_pHealthMultEntry->GetText(szTmp, sizeof(szTmp));
		def.flHealthMult = szTmp[0] ? (float)atof(szTmp) : 1.0f;

		m_pFlagsEntry->GetText(def.szFlags, sizeof(def.szFlags));
		def.bRespectHammerSkin = m_pRespectHammerSkinCheck->IsSelected();

		int iWpnIdx = m_pDefaultWeaponCombo->GetActiveItem();
		if (m_vecWeaponIds.IsValidIndex(iWpnIdx))
			Q_strncpy(def.szDefaultWeapon, m_vecWeaponIds[iWpnIdx].szValue, sizeof(def.szDefaultWeapon));

		m_pAllowedWeaponsEntry->GetText(szTmp, sizeof(szTmp));
		ParseTokenListText(szTmp, def.vecAllowedWeapons);

		m_pWeaponSkinsEntry->GetText(szTmp, sizeof(szTmp));
		ParseWeaponSkinsText(szTmp, def.vecWeaponSkins);

		if (m_bEditExisting && m_szOriginalId[0] && Q_stricmp(m_szOriginalId, def.szId))
		{
			NPCModelpackSystem()->RemoveNPCType(m_szOriginalId);
		}

		if (NPCModelpackSystem()->UpsertNPCType(def))
		{
			if (!m_bEditExisting)
			{
				NPCModelpackSystem()->SetPinned(def.szId, true);
			}
			engine->ClientCmd_Unrestricted("npc_modelpacks_reload\n");
			m_pOwner->RefreshAllData(def.szId);
			m_pOwner->SetStatusText("Saved NPC Type '%s' & exported FGDs (reload FGD in Hammer).", def.szId);
		}
		else
		{
			m_pOwner->SetStatusText("Failed to save NPC Type (check ID & base class).");
		}

		CloseAllDropdowns();
		SetVisible(false);
		return;
	}

	BaseClass::OnCommand(command);
}

//-----------------------------------------------------------------------------
// Sub-Dialog B: Create Modelpack / Edit Entry in Pack
//-----------------------------------------------------------------------------
class CModelpackEditorDialog : public vgui::EditablePanel
{
	DECLARE_CLASS_SIMPLE(CModelpackEditorDialog, vgui::EditablePanel);

public:
	CModelpackEditorDialog(CNPCModelpackMenuPanel* pOwner);

	void OpenNewPack(const char* pszSelectedTarget, const char* pszSuggestedModel);
	void OpenEditEntry(const char* pszPackId, const char* pszTarget);

protected:
	virtual void PerformLayout();
	virtual void PaintBackground();
	virtual void OnCommand(const char* command);
	virtual void OnKeyCodePressed(vgui::KeyCode code);

private:
	CNPCModelpackMenuPanel* m_pOwner;
	bool m_bNewPackMode;
	char m_szPackId[MODELPACK_MAX_NAME];
	char m_szTargetId[MODELPACK_MAX_NAME];

	vgui::Label* m_pTitleLabel;
	vgui::Label* m_pLabels[7];
	vgui::TextEntry* m_pPackIdEntry;
	vgui::TextEntry* m_pDisplayEntry;
	vgui::TextEntry* m_pAuthorEntry;
	vgui::TextEntry* m_pTargetEntry;
	vgui::TextEntry* m_pModelEntry;
	vgui::TextEntry* m_pEffModelEntry;
	vgui::TextEntry* m_pSkinEntry;
	vgui::Label* m_pBGLabel;
	vgui::TextEntry* m_pBGEntry;

	vgui::Button* m_pSaveBtn;
	vgui::Button* m_pCancelBtn;
};

CModelpackEditorDialog::CModelpackEditorDialog(CNPCModelpackMenuPanel* pOwner)
	: BaseClass(pOwner, "ModelpackEditorDialog")
{
	m_pOwner = pOwner;
	m_bNewPackMode = true;
	m_szPackId[0] = '\0';
	m_szTargetId[0] = '\0';

	SetVisible(false);
	SetZPos(5500);
	SetPaintBackgroundEnabled(true);
	SetMouseInputEnabled(true);
	SetKeyBoardInputEnabled(true);

	m_pTitleLabel = new vgui::Label(this, "Title", "MODELPACK EDITOR");
	m_pTitleLabel->SetFgColor(s_ColAccentOrange);

	const char* pszNames[7] =
	{
		"Pack ID:",
		"Pack Display Name:",
		"Author:",
		"Target NPC / Type:",
		"Model Path (.mdl):",
		"Efficient Model:",
		"Override Skin (-1=none):"
	};

	for (int i = 0; i < 7; ++i)
	{
		m_pLabels[i] = new vgui::Label(this, "Lbl", pszNames[i]);
		m_pLabels[i]->SetFgColor(s_ColTextPrimary);
	}

	m_pPackIdEntry = new vgui::TextEntry(this, "PackId");
	m_pDisplayEntry = new vgui::TextEntry(this, "PackDisplay");
	m_pAuthorEntry = new vgui::TextEntry(this, "PackAuthor");
	m_pTargetEntry = new vgui::TextEntry(this, "TargetId");
	m_pModelEntry = new vgui::TextEntry(this, "ModelPath");
	m_pEffModelEntry = new vgui::TextEntry(this, "EffModelPath");
	m_pSkinEntry = new vgui::TextEntry(this, "Skin");

	m_pBGLabel = new vgui::Label(this, "BGLbl", "Bodygroups (name=val):");
	m_pBGLabel->SetFgColor(s_ColTextPrimary);
	m_pBGEntry = new vgui::TextEntry(this, "BGEntry");

	m_pSaveBtn = new vgui::Button(this, "SaveBtn", "SAVE & APPLY", this, "save_pack");
	m_pCancelBtn = new vgui::Button(this, "CancelBtn", "CANCEL", this, "cancel_pack");
	StyleGamepadButton(m_pSaveBtn, true);
	StyleGamepadButton(m_pCancelBtn);
}

void CModelpackEditorDialog::OpenNewPack(const char* pszSelectedTarget, const char* pszSuggestedModel)
{
	m_bNewPackMode = true;
	m_szPackId[0] = '\0';
	Q_strncpy(m_szTargetId, pszSelectedTarget ? pszSelectedTarget : "", sizeof(m_szTargetId));

	m_pTitleLabel->SetText("CREATE NEW MODELPACK");
	m_pPackIdEntry->SetText("custom_pack_1");
	m_pPackIdEntry->SetEditable(true);
	m_pDisplayEntry->SetText("Custom Modelpack 1");
	m_pAuthorEntry->SetText("Player");
	m_pTargetEntry->SetText(m_szTargetId);
	m_pTargetEntry->SetEditable(false);
	m_pModelEntry->SetText(pszSuggestedModel ? pszSuggestedModel : "");
	m_pEffModelEntry->SetText("");
	m_pSkinEntry->SetText("-1");
	m_pBGEntry->SetText("");

	SetZPos(5500);
	SetVisible(true);
	MoveToFront();
	InvalidateLayout(true);
	RequestFocus();
}

void CModelpackEditorDialog::OpenEditEntry(const char* pszPackId, const char* pszTarget)
{
	m_bNewPackMode = false;
	Q_strncpy(m_szPackId, (pszPackId && pszPackId[0]) ? pszPackId : "default", sizeof(m_szPackId));
	Q_strncpy(m_szTargetId, pszTarget ? pszTarget : "", sizeof(m_szTargetId));

	const ModelpackDef_t* pPack = NPCModelpackSystem()->FindModelpack(m_szPackId);
	const ModelpackEntry_t* pEntry = pPack ? pPack->FindEntry(m_szTargetId) : NULL;

	m_pTitleLabel->SetText("EDIT MODELPACK ENTRY");
	m_pPackIdEntry->SetText(m_szPackId);
	m_pPackIdEntry->SetEditable(false);
	m_pDisplayEntry->SetText(pPack ? pPack->szDisplayName : m_szPackId);
	m_pAuthorEntry->SetText(pPack ? pPack->szAuthor : "");
	m_pTargetEntry->SetText(m_szTargetId);
	m_pTargetEntry->SetEditable(false);
	m_pModelEntry->SetText(pEntry ? pEntry->szModel : "");
	m_pEffModelEntry->SetText(pEntry ? pEntry->szEfficientModel : "");

	char szSkin[32];
	Q_snprintf(szSkin, sizeof(szSkin), "%d", pEntry ? pEntry->nSkin : -1);
	m_pSkinEntry->SetText(szSkin);

	char szBG[256];
	szBG[0] = '\0';
	if (pEntry)
		FormatBodygroupText(pEntry->vecBodygroups, szBG, sizeof(szBG));
	m_pBGEntry->SetText(szBG);

	SetZPos(5500);
	SetVisible(true);
	MoveToFront();
	InvalidateLayout(true);
	RequestFocus();
}

void CModelpackEditorDialog::PerformLayout()
{
	BaseClass::PerformLayout();

	int pw = 620, ph = 360;
	if (GetParent())
	{
		int w, h;
		GetParent()->GetSize(w, h);
		SetBounds((w - pw) / 2, (h - ph) / 2, pw, ph);
	}

	m_pTitleLabel->SetBounds(20, 14, pw - 40, 24);

	int y = 50;
	const int rowH = 30;
	const int lblW = 160;
	const int fldX = 186;
	const int fldW = pw - fldX - 20;

	m_pLabels[0]->SetBounds(20, y, lblW, 22);
	m_pPackIdEntry->SetBounds(fldX, y, fldW, 22);
	y += rowH;

	m_pLabels[1]->SetBounds(20, y, lblW, 22);
	m_pDisplayEntry->SetBounds(fldX, y, fldW, 22);
	y += rowH;

	m_pLabels[2]->SetBounds(20, y, lblW, 22);
	m_pAuthorEntry->SetBounds(fldX, y, 180, 22);
	m_pLabels[3]->SetBounds(378, y, 120, 22);
	m_pTargetEntry->SetBounds(494, y, pw - 514, 22);
	y += rowH;

	m_pLabels[4]->SetBounds(20, y, lblW, 22);
	m_pModelEntry->SetBounds(fldX, y, fldW, 22);
	y += rowH;

	m_pLabels[5]->SetBounds(20, y, lblW, 22);
	m_pEffModelEntry->SetBounds(fldX, y, fldW, 22);
	y += rowH;

	m_pLabels[6]->SetBounds(20, y, lblW, 22);
	m_pSkinEntry->SetBounds(fldX, y, 76, 22);
	m_pBGLabel->SetBounds(272, y, 140, 22);
	m_pBGEntry->SetBounds(414, y, pw - 434, 22);

	int btnY = ph - 46;
	m_pSaveBtn->SetBounds(20, btnY, 170, 28);
	m_pCancelBtn->SetBounds(pw - 140, btnY, 120, 28);
}

void CModelpackEditorDialog::PaintBackground()
{
	int w, h;
	GetSize(w, h);
	vgui::surface()->DrawSetColor(s_ColSurfaceDark);
	vgui::surface()->DrawFilledRect(0, 0, w, h);
	vgui::surface()->DrawSetColor(s_ColAccentOrange);
	vgui::surface()->DrawOutlinedRect(0, 0, w, h);
}

void CModelpackEditorDialog::OnKeyCodePressed(vgui::KeyCode code)
{
	if (code == KEY_ESCAPE || code == KEY_XBUTTON_B)
	{
		SetVisible(false);
		return;
	}
	BaseClass::OnKeyCodePressed(code);
}

void CModelpackEditorDialog::OnCommand(const char* command)
{
	if (!Q_stricmp(command, "cancel_pack"))
	{
		vgui::surface()->PlaySound("ui/buttonclickrelease.wav");
		SetVisible(false);
		return;
	}

	if (!Q_stricmp(command, "save_pack"))
	{
		vgui::surface()->PlaySound("ui/buttonclickrelease.wav");

		char szPackId[MODELPACK_MAX_NAME];
		char szDisplay[MODELPACK_MAX_DISPLAY];
		char szAuthor[MODELPACK_MAX_NAME];
		char szTarget[MODELPACK_MAX_NAME];

		m_pPackIdEntry->GetText(szPackId, sizeof(szPackId));
		m_pDisplayEntry->GetText(szDisplay, sizeof(szDisplay));
		m_pAuthorEntry->GetText(szAuthor, sizeof(szAuthor));
		m_pTargetEntry->GetText(szTarget, sizeof(szTarget));

		if (!NPCModelpackSystem()->UpsertModelpackMeta(szPackId, szDisplay, "", szAuthor))
		{
			m_pOwner->SetStatusText("Invalid Pack ID.");
			return;
		}

		// Re-resolve canonical sanitized ID
		const ModelpackDef_t* pExistingPack = NPCModelpackSystem()->FindModelpack(szPackId);
		if (!pExistingPack && NPCModelpackSystem()->GetModelpackCount() > 0)
		{
			pExistingPack = NPCModelpackSystem()->GetModelpack(NPCModelpackSystem()->GetModelpackCount() - 1);
		}
		const char* pszResolvedPack = pExistingPack ? pExistingPack->szId : szPackId;

		if (szTarget[0])
		{
			ModelpackEntry_t entry;
			if (const ModelpackEntry_t* pPrev = (pExistingPack ? pExistingPack->FindEntry(szTarget) : NULL))
			{
				entry.CopyFrom(*pPrev);
			}
			else
			{
				Q_strncpy(entry.szTarget, szTarget, sizeof(entry.szTarget));
			}

			char szSkin[32], szBG[256];
			m_pModelEntry->GetText(entry.szModel, sizeof(entry.szModel));
			m_pEffModelEntry->GetText(entry.szEfficientModel, sizeof(entry.szEfficientModel));
			m_pSkinEntry->GetText(szSkin, sizeof(szSkin));
			entry.nSkin = szSkin[0] ? atoi(szSkin) : -1;

			m_pBGEntry->GetText(szBG, sizeof(szBG));
			ParseBodygroupText(szBG, entry.vecBodygroups);

			NPCModelpackSystem()->SetModelpackEntry(pszResolvedPack, entry);
			NPCModelpackSystem()->SetActivePackId(szTarget, pszResolvedPack);
		}

		engine->ClientCmd_Unrestricted("npc_modelpacks_reload\n");
		m_pOwner->RefreshAllData(szTarget[0] ? szTarget : NULL);
		m_pOwner->SetStatusText("Saved modelpack '%s' & applied.", pszResolvedPack);
		SetVisible(false);
		return;
	}

	BaseClass::OnCommand(command);
}

//-----------------------------------------------------------------------------
// Main Workbench Panel
//-----------------------------------------------------------------------------
CNPCModelpackMenuPanel::CNPCModelpackMenuPanel(vgui::Panel* pParent)
	: BaseClass(pParent, "NPCModelpackMenuPanel")
{
	m_nActiveTab = TAB_PINNED;
	m_nScrollOffset = 0;
	m_nSelectedRow = 0;
	m_szSelectedTarget[0] = '\0';
	m_szSelectedModelFile[0] = '\0';
	m_szInspectedPresetType[0] = '\0';
	Q_strncpy(m_szStatusBanner, "Ready. Pinned NPCs shown first for fast pack swapping.", sizeof(m_szStatusBanner));
	m_bUpdatingUI = false;

	m_nLastCategoryCombo = -1;
	m_nLastPackCombo = -1;
	m_nLastTypePresetCombo = -1;
	m_nLastSkinSourceCombo = -1;
	m_nLastWeaponCombo = -1;
	m_nLastSeqCombo = -1;
	m_nLastBGCombo = -1;

	m_bScannedGameModels = false;
	m_bScannedModModels = false;
	m_hPrevModalSurface = NULL;

	m_hTitleFont = vgui::INVALID_FONT;
	m_hTabFont = vgui::INVALID_FONT;
	m_hBodyFont = vgui::INVALID_FONT;
	m_hSmallFont = vgui::INVALID_FONT;

	SetPaintBackgroundEnabled(true);
	SetMouseInputEnabled(true);
	SetKeyBoardInputEnabled(true);
	SetZPos(5000);
	SetVisible(false);

	// Top tabs & bar actions
	m_pTabPinnedBtn = new vgui::Button(this, "TabPinned", "[*] PINNED", this, "tab_pinned");
	m_pTabAllBtn = new vgui::Button(this, "TabAll", "ALL NPCS", this, "tab_all");
	m_pTabModelViewerBtn = new vgui::Button(this, "TabModelViewer", "MODEL VIEWER", this, "tab_models");
	m_pApplyLiveBtn = new vgui::Button(this, "ApplyLive", "APPLY LIVE", this, "apply_live");
	m_pExportFGDBtn = new vgui::Button(this, "ExportFGD", "EXPORT FGD", this, "export_fgd");
	m_pReloadBtn = new vgui::Button(this, "ReloadBtn", "RELOAD", this, "reload_all");
	m_pCloseBtn = new vgui::Button(this, "CloseBtn", "CLOSE [X]", this, "close_menu");

	StyleGamepadButton(m_pApplyLiveBtn, true);
	StyleGamepadButton(m_pExportFGDBtn);
	StyleGamepadButton(m_pReloadBtn);
	StyleGamepadButton(m_pCloseBtn);

	// Left Pane Filters
	m_pSearchLabel = new vgui::Label(this, "SearchLbl", "Filter:");
	m_pSearchLabel->SetFgColor(s_ColTextMuted);
	m_pSearchEntry = new vgui::TextEntry(this, "SearchEntry");
	m_pSearchEntry->AddActionSignalTarget(this);
	m_pCategoryCombo = new COpaqueComboBox(this, "CategoryCombo", 10, false);
	m_pCategoryCombo->AddActionSignalTarget(this);

	// List rows + scrollbar
	for (int i = 0; i < VISIBLE_LIST_ROWS; ++i)
	{
		char szCmd[32], szPinCmd[32];
		Q_snprintf(szCmd, sizeof(szCmd), "row_sel_%d", i);
		Q_snprintf(szPinCmd, sizeof(szPinCmd), "row_pin_%d", i);

		m_pRowSelectBtns[i] = new vgui::Button(this, "RowSelBtn", "", this, szCmd);
		m_pRowSelectBtns[i]->SetContentAlignment(vgui::Label::a_west);
		StyleGamepadButton(m_pRowSelectBtns[i]);

		m_pRowPinBtns[i] = new vgui::Button(this, "RowPinBtn", "*", this, szPinCmd);
		m_pRowPinBtns[i]->SetContentAlignment(vgui::Label::a_center);
		StyleGamepadButton(m_pRowPinBtns[i]);
	}

	m_pRowScrollBar = new vgui::ScrollBar(this, "RowScroll", true);
	m_pRowScrollBar->AddActionSignalTarget(this);
	m_pRowScrollBar->SetButtonPressedScrollValue(1);

	m_pEmptyListLabel = new vgui::Label(this, "EmptyLbl", "No pinned NPCs yet.\nSwitch to ALL NPCS (RB / E) to star entries.");
	m_pEmptyListLabel->SetFgColor(s_ColTextMuted);
	m_pEmptyListLabel->SetVisible(false);

	// Right Pane: 3D Viewport + controls
	m_pViewport = new CModelPreviewViewport(this, "ModelViewport");
	m_pViewport->AddActionSignalTarget(this);
	m_pAutoRotateBtn = new vgui::Button(this, "AutoRotBtn", "SPIN: ON", this, "toggle_spin");
	m_pResetCamBtn = new vgui::Button(this, "ResetCamBtn", "RESET CAM", this, "reset_cam");
	m_pSeqCombo = new COpaqueComboBox(this, "SeqCombo", 10, false);
	m_pSeqCombo->AddActionSignalTarget(this);

	m_pSkinPrevBtn = new vgui::Button(this, "SkinPrev", "<", this, "skin_prev");
	m_pSkinValueLabel = new vgui::Label(this, "SkinVal", "Skin 0/1");
	m_pSkinValueLabel->SetFgColor(s_ColTextPrimary);
	m_pSkinValueLabel->SetContentAlignment(vgui::Label::a_center);
	m_pSkinNextBtn = new vgui::Button(this, "SkinNext", ">", this, "skin_next");

	m_pBGCombo = new COpaqueComboBox(this, "BGCombo", 8, false);
	m_pBGCombo->AddActionSignalTarget(this);
	m_pBGPrevBtn = new vgui::Button(this, "BGPrev", "<", this, "bg_prev");
	m_pBGValueLabel = new vgui::Label(this, "BGVal", "0");
	m_pBGValueLabel->SetFgColor(s_ColTextPrimary);
	m_pBGValueLabel->SetContentAlignment(vgui::Label::a_center);
	m_pBGNextBtn = new vgui::Button(this, "BGNext", ">", this, "bg_next");

	StyleGamepadButton(m_pAutoRotateBtn);
	StyleGamepadButton(m_pResetCamBtn);
	StyleGamepadButton(m_pSkinPrevBtn);
	StyleGamepadButton(m_pSkinNextBtn);
	StyleGamepadButton(m_pBGPrevBtn);
	StyleGamepadButton(m_pBGNextBtn);

	// Right Pane: Modelpack, NPC Type & Weapon-Skin Inspector
	m_pSelectionHeader = new vgui::Label(this, "SelHdr", "No Selection");
	m_pSelectionHeader->SetFgColor(s_ColAccentOrange);
	m_pModelPathLabel = new vgui::Label(this, "ModelLbl", "");
	m_pModelPathLabel->SetFgColor(s_ColTextMuted);
	m_pCopyPathBtn = new vgui::Button(this, "CopyPathBtn", "COPY PATH", this, "copy_model_path");
	StyleGamepadButton(m_pCopyPathBtn, true);

	m_pPackLabel = new vgui::Label(this, "PackLbl", "Active Modelpack:");
	m_pPackLabel->SetFgColor(s_ColTextPrimary);
	m_pPackCombo = new COpaqueComboBox(this, "PackCombo", 10, false);
	m_pPackCombo->AddActionSignalTarget(this);
	m_pNewPackBtn = new vgui::Button(this, "NewPackBtn", "+ NEW PACK", this, "new_pack");
	m_pEditPackEntryBtn = new vgui::Button(this, "EditPackBtn", "EDIT ENTRY", this, "edit_pack");
	StyleGamepadButton(m_pNewPackBtn);
	StyleGamepadButton(m_pEditPackEntryBtn);

	m_pTypeLabel = new vgui::Label(this, "TypeLbl", "NPC Type Preset:");
	m_pTypeLabel->SetFgColor(s_ColTextPrimary);
	m_pTypePresetCombo = new COpaqueComboBox(this, "TypeCombo", 10, false);
	m_pTypePresetCombo->AddActionSignalTarget(this);
	m_pNewTypeBtn = new vgui::Button(this, "NewTypeBtn", "+ NEW TYPE", this, "new_type");
	m_pEditTypeBtn = new vgui::Button(this, "EditTypeBtn", "EDIT TYPE", this, "edit_type");
	StyleGamepadButton(m_pNewTypeBtn);
	StyleGamepadButton(m_pEditTypeBtn);

	m_pSkinSourceLabel = new vgui::Label(this, "SkinSrcLbl", "Skin Priority:");
	m_pSkinSourceLabel->SetFgColor(s_ColTextPrimary);
	m_pSkinSourceCombo = new COpaqueComboBox(this, "SkinSrcCombo", 6, false);
	m_pSkinSourceCombo->AddActionSignalTarget(this);
	m_pSkinSourceCombo->AddItem("Auto (Hammer > Weapon > Pack)", NULL);
	m_pSkinSourceCombo->AddItem("Pack / Type Overrides All", NULL);
	m_pSkinSourceCombo->AddItem("Hammer Skin Always Wins", NULL);
	m_pSkinSourceCombo->AddItem("Weapon Rule Wins First", NULL);

	m_pWeaponLabel = new vgui::Label(this, "WpnLbl", "Weapon Skin Rule:");
	m_pWeaponLabel->SetFgColor(s_ColTextPrimary);
	m_pWeaponCombo = new COpaqueComboBox(this, "WpnCombo", 12, false);
	m_pWeaponCombo->AddActionSignalTarget(this);

	m_pAllowWeaponSkinCheck = new vgui::CheckButton(this, "AllowWpnSkin", "Weapon Can Change Skin");
	m_pAllowWeaponSkinCheck->SetFgColor(s_ColTextPrimary);
	m_pAllowWeaponSkinCheck->SetCommand("toggle_wpn_skin");
	m_pAllowWeaponSkinCheck->AddActionSignalTarget(this);

	m_pWpnSkinLabel = new vgui::Label(this, "WpnSkinIdxLbl", "Skin Index:");
	m_pWpnSkinLabel->SetFgColor(s_ColTextMuted);
	m_pWpnSkinEntry = new vgui::TextEntry(this, "WpnSkinEntry");
	m_pApplyWpnSkinBtn = new vgui::Button(this, "ApplyWpnSkin", "SET RULE", this, "set_wpn_skin");
	StyleGamepadButton(m_pApplyWpnSkinBtn);

	// Modals
	m_pTypeEditorDialog = new CNPCTypeEditorDialog(this);
	m_pPackEditorDialog = new CModelpackEditorDialog(this);
}

CNPCModelpackMenuPanel::~CNPCModelpackMenuPanel()
{
	m_vecHiddenMenuPanels.RemoveAll();
	m_vecSuppressedPopups.RemoveAll();
	if (vgui::input() && vgui::input()->GetAppModalSurface() == GetVPanel())
	{
		vgui::input()->ReleaseAppModalSurface();
	}
}

void CNPCModelpackMenuPanel::ApplySchemeSettings(vgui::IScheme* pScheme)
{
	BaseClass::ApplySchemeSettings(pScheme);

	if (m_hTitleFont == vgui::INVALID_FONT)
	{
		m_hTitleFont = vgui::surface()->CreateFont();
		vgui::surface()->SetFontGlyphSet(m_hTitleFont, "Alte DIN 1451 Mittelschrift", 24, 600, 0, 0, vgui::ISurface::FONTFLAG_ANTIALIAS);

		m_hTabFont = vgui::surface()->CreateFont();
		vgui::surface()->SetFontGlyphSet(m_hTabFont, "Alte DIN 1451 Mittelschrift", 18, 600, 0, 0, vgui::ISurface::FONTFLAG_ANTIALIAS);

		m_hBodyFont = vgui::surface()->CreateFont();
		vgui::surface()->SetFontGlyphSet(m_hBodyFont, "Tahoma", 14, 500, 0, 0, vgui::ISurface::FONTFLAG_ANTIALIAS);

		m_hSmallFont = vgui::surface()->CreateFont();
		vgui::surface()->SetFontGlyphSet(m_hSmallFont, "Tahoma", 12, 400, 0, 0, vgui::ISurface::FONTFLAG_ANTIALIAS);
	}

	m_pSelectionHeader->SetFont(m_hTabFont);
	m_pModelPathLabel->SetFont(m_hSmallFont);
	m_pTabPinnedBtn->SetFont(m_hTabFont);
	m_pTabAllBtn->SetFont(m_hTabFont);
	m_pTabModelViewerBtn->SetFont(m_hTabFont);
}

static bool IsProtectedSystemPanelName(const char* pszName, const char* pszClass)
{
	static const char* s_ProtectedTokens[] =
	{
		"Console", "Loading", "Steam", "Static", "Focus",
		"Engine", "Tool", "VGuiModule", "NetGraph", "MatSystemTop",
		"RenderView", "ClientDLL", "GameConsole"
	};

	for (int i = 0; i < ARRAYSIZE(s_ProtectedTokens); ++i)
	{
		if ((pszName && pszName[0] && V_stristr(pszName, s_ProtectedTokens[i])) ||
			(pszClass && pszClass[0] && V_stristr(pszClass, s_ProtectedTokens[i])))
		{
			return true;
		}
	}
	return false;
}

static bool IsMainMenuOrGamepadPanelName(const char* pszName, const char* pszClass)
{
	static const char* s_MenuTokens[] =
	{
		"Gamepad", "MainMenu", "GameMenu", "BaseMod", "MenuButton"
	};

	for (int i = 0; i < ARRAYSIZE(s_MenuTokens); ++i)
	{
		if ((pszName && pszName[0] && V_stristr(pszName, s_MenuTokens[i])) ||
			(pszClass && pszClass[0] && V_stristr(pszClass, s_MenuTokens[i])))
		{
			return true;
		}
	}
	return false;
}

static bool IsPanelInHierarchyRecursive(vgui::VPANEL hRoot, vgui::VPANEL hTarget, int nDepth)
{
	if (!hRoot || !hTarget || !vgui::ipanel() || nDepth > 32)
		return false;
	if (hRoot == hTarget)
		return true;

	int nChildren = vgui::ipanel()->GetChildCount(hRoot);
	for (int i = 0; i < nChildren; ++i)
	{
		vgui::VPANEL hChild = vgui::ipanel()->GetChild(hRoot, i);
		if (IsPanelInHierarchyRecursive(hChild, hTarget, nDepth + 1))
			return true;
	}
	return false;
}

static bool IsLiveVPanel(vgui::VPANEL hTarget)
{
	if (!hTarget)
		return false;

	if (vgui::surface())
	{
		if (IsPanelInHierarchyRecursive(vgui::surface()->GetEmbeddedPanel(), hTarget, 0))
			return true;

		int nPopups = vgui::surface()->GetPopupCount();
		for (int i = 0; i < nPopups; ++i)
		{
			if (vgui::surface()->GetPopup(i) == hTarget)
				return true;
		}
	}

	if (enginevgui)
	{
		if (IsPanelInHierarchyRecursive(enginevgui->GetPanel(PANEL_ROOT), hTarget, 0) ||
			IsPanelInHierarchyRecursive(enginevgui->GetPanel(PANEL_GAMEUIDLL), hTarget, 0))
		{
			return true;
		}
	}

	return false;
}

static void CollectAndHideMenuPanelsRecursive(
	vgui::VPANEL hRoot,
	vgui::VPANEL hSelf,
	bool bUnderGameUIDLL,
	int nDepth,
	CUtlVector<vgui::VPANEL>& hiddenList)
{
	if (!hRoot || !vgui::ipanel() || nDepth > 4)
		return;

	int nChildren = vgui::ipanel()->GetChildCount(hRoot);
	for (int i = 0; i < nChildren; ++i)
	{
		vgui::VPANEL vp = vgui::ipanel()->GetChild(hRoot, i);
		if (!vp || vp == hSelf || vgui::ipanel()->HasParent(vp, hSelf) || vgui::ipanel()->HasParent(hSelf, vp))
			continue;

		const char* pszName = vgui::ipanel()->GetName(vp);
		const char* pszClass = vgui::ipanel()->GetClassName(vp);

		if (IsProtectedSystemPanelName(pszName, pszClass))
			continue;

		bool bIsBaseGameUI = (pszName && !Q_stricmp(pszName, "BaseGameUIPanel"));
		bool bMatch = IsMainMenuOrGamepadPanelName(pszName, pszClass);
		if (!bMatch && bUnderGameUIDLL && !bIsBaseGameUI && nDepth <= 2 && pszClass && V_stristr(pszClass, "Button"))
		{
			bMatch = true;
		}

		if (bMatch)
		{
			if (vgui::ipanel()->IsVisible(vp))
			{
				if (hiddenList.Find(vp) == -1)
				{
					hiddenList.AddToTail(vp);
				}
				vgui::ipanel()->SetVisible(vp, false);
			}
			continue;
		}

		CollectAndHideMenuPanelsRecursive(vp, hSelf, bUnderGameUIDLL || bIsBaseGameUI, nDepth + 1, hiddenList);
	}
}

void CNPCModelpackMenuPanel::SuppressConflictingMenus()
{
	if (!vgui::ipanel() || !vgui::surface())
		return;

	vgui::VPANEL hSelf = GetVPanel();
	vgui::VPANEL hGameUIDLL = enginevgui ? enginevgui->GetPanel(PANEL_GAMEUIDLL) : NULL;

	// 1. Suppress conflicting child panels under GameUI / Root / Embedded Surface
	if (hGameUIDLL)
	{
		CollectAndHideMenuPanelsRecursive(hGameUIDLL, hSelf, true, 1, m_vecHiddenMenuPanels);
	}
	if (enginevgui)
	{
		CollectAndHideMenuPanelsRecursive(enginevgui->GetPanel(PANEL_ROOT), hSelf, false, 1, m_vecHiddenMenuPanels);
	}
	CollectAndHideMenuPanelsRecursive(vgui::surface()->GetEmbeddedPanel(), hSelf, false, 1, m_vecHiddenMenuPanels);

	// 2. Collect and suppress conflicting GamepadUI / MainMenu popups (avoid mutating list during iteration)
	CUtlVector<vgui::VPANEL> vecPopupsToHide;
	int nPopups = vgui::surface()->GetPopupCount();
	for (int i = 0; i < nPopups; ++i)
	{
		vgui::VPANEL vp = vgui::surface()->GetPopup(i);
		if (!vp || vp == hSelf || vgui::ipanel()->HasParent(vp, hSelf) || vgui::ipanel()->HasParent(hSelf, vp))
			continue;

		if (!vgui::ipanel()->IsVisible(vp))
			continue;

		const char* pszName = vgui::ipanel()->GetName(vp);
		const char* pszClass = vgui::ipanel()->GetClassName(vp);
		if (IsProtectedSystemPanelName(pszName, pszClass))
			continue;

		bool bGameUIChild = (hGameUIDLL && vgui::ipanel()->HasParent(vp, hGameUIDLL));
		if (IsMainMenuOrGamepadPanelName(pszName, pszClass) || bGameUIChild)
		{
			vecPopupsToHide.AddToTail(vp);
		}
	}

	for (int i = 0; i < vecPopupsToHide.Count(); ++i)
	{
		vgui::VPANEL vp = vecPopupsToHide[i];
		vgui::surface()->MovePopupToBack(vp);
		if (m_vecSuppressedPopups.Find(vp) == -1)
			m_vecSuppressedPopups.AddToTail(vp);
		if (m_vecHiddenMenuPanels.Find(vp) == -1)
			m_vecHiddenMenuPanels.AddToTail(vp);
		vgui::ipanel()->SetVisible(vp, false);
	}
}

void CNPCModelpackMenuPanel::RestoreSuppressedMenus()
{
	vgui::VPANEL hFocusTarget = NULL;

	if (vgui::ipanel())
	{
		for (int i = 0; i < m_vecHiddenMenuPanels.Count(); ++i)
		{
			vgui::VPANEL vp = m_vecHiddenMenuPanels[i];
			if (IsLiveVPanel(vp))
			{
				vgui::ipanel()->SetVisible(vp, true);
				vgui::ipanel()->SetMouseInputEnabled(vp, true);
				vgui::ipanel()->SetKeyBoardInputEnabled(vp, true);

				const char* pszName = vgui::ipanel()->GetName(vp);
				const char* pszClass = vgui::ipanel()->GetClassName(vp);
				if (!hFocusTarget || IsMainMenuOrGamepadPanelName(pszName, pszClass))
				{
					hFocusTarget = vp;
				}
			}
		}
	}

	if (vgui::surface())
	{
		for (int i = 0; i < m_vecSuppressedPopups.Count(); ++i)
		{
			vgui::VPANEL vp = m_vecSuppressedPopups[i];
			if (IsLiveVPanel(vp))
			{
				vgui::surface()->MovePopupToFront(vp);
				hFocusTarget = vp;
			}
		}
	}

	if (vgui::ipanel())
	{
		if (hFocusTarget && IsLiveVPanel(hFocusTarget))
		{
			vgui::ipanel()->MoveToFront(hFocusTarget);
			vgui::ipanel()->RequestFocus(hFocusTarget, 0);
		}
		else if (enginevgui)
		{
			vgui::VPANEL hGameUIDLL = enginevgui->GetPanel(PANEL_GAMEUIDLL);
			if (hGameUIDLL)
			{
				vgui::ipanel()->RequestFocus(hGameUIDLL, 0);
			}
		}
	}

	m_vecHiddenMenuPanels.RemoveAll();
	m_vecSuppressedPopups.RemoveAll();
}

void CNPCModelpackMenuPanel::OpenMenu()
{
	NPCModelpackSystem()->EnsureLoaded();
	CloseAllDropdowns();

	if (vgui::input())
	{
		vgui::VPANEL hCurModal = vgui::input()->GetAppModalSurface();
		if (hCurModal != GetVPanel())
		{
			m_hPrevModalSurface = hCurModal;
		}
	}

	int sw = ScreenWidth();
	int sh = ScreenHeight();
	SetBounds(0, 0, sw, sh);
	SetZPos(5000);

	SuppressConflictingMenus();

	SetMouseInputEnabled(true);
	SetKeyBoardInputEnabled(true);
	SetVisible(true);
	MakePopup();
	MoveToFront();
	vgui::surface()->MovePopupToFront(GetVPanel());
	RequestFocus();
	if (vgui::input())
	{
		vgui::input()->SetAppModalSurface(GetVPanel());
	}

	// Always default to Pinned tab on open
	m_nActiveTab = TAB_PINNED;
	m_nScrollOffset = 0;
	m_nSelectedRow = 0;
	m_szInspectedPresetType[0] = '\0';

	PopulateFilterComboForActiveTab();
	SwitchTab(TAB_PINNED);
	PlayClickSound();
}

void CNPCModelpackMenuPanel::CloseMenu()
{
	PlayClickSound();
	CloseAllDropdowns();
	m_pTypeEditorDialog->SetVisible(false);
	m_pPackEditorDialog->SetVisible(false);

	if (vgui::input())
	{
		vgui::input()->SetMouseCapture(NULL);
		if (vgui::input()->GetAppModalSurface() == GetVPanel())
		{
			vgui::input()->ReleaseAppModalSurface();
			if (vgui::input()->GetAppModalSurface() == GetVPanel())
			{
				vgui::input()->SetAppModalSurface(NULL);
			}
			if (m_hPrevModalSurface && IsLiveVPanel(m_hPrevModalSurface))
			{
				vgui::input()->SetAppModalSurface(m_hPrevModalSurface);
			}
		}
	}
	m_hPrevModalSurface = NULL;

	SetMouseInputEnabled(false);
	SetKeyBoardInputEnabled(false);
	SetVisible(false);
	if (vgui::surface())
	{
		vgui::surface()->MovePopupToBack(GetVPanel());
	}
	RestoreSuppressedMenus();
}

bool CNPCModelpackMenuPanel::IsAnyDropdownMenuVisible() const
{
	if ((m_pCategoryCombo && m_pCategoryCombo->IsDropdownOpen()) ||
		(m_pSeqCombo && m_pSeqCombo->IsDropdownOpen()) ||
		(m_pBGCombo && m_pBGCombo->IsDropdownOpen()) ||
		(m_pPackCombo && m_pPackCombo->IsDropdownOpen()) ||
		(m_pTypePresetCombo && m_pTypePresetCombo->IsDropdownOpen()) ||
		(m_pSkinSourceCombo && m_pSkinSourceCombo->IsDropdownOpen()) ||
		(m_pWeaponCombo && m_pWeaponCombo->IsDropdownOpen()))
	{
		return true;
	}

	if (m_pTypeEditorDialog && m_pTypeEditorDialog->IsVisible() && m_pTypeEditorDialog->IsAnyDropdownVisible())
		return true;

	return false;
}

void CNPCModelpackMenuPanel::CloseAllDropdowns()
{
	if (m_pCategoryCombo) m_pCategoryCombo->CloseDropdown();
	if (m_pSeqCombo) m_pSeqCombo->CloseDropdown();
	if (m_pBGCombo) m_pBGCombo->CloseDropdown();
	if (m_pPackCombo) m_pPackCombo->CloseDropdown();
	if (m_pTypePresetCombo) m_pTypePresetCombo->CloseDropdown();
	if (m_pSkinSourceCombo) m_pSkinSourceCombo->CloseDropdown();
	if (m_pWeaponCombo) m_pWeaponCombo->CloseDropdown();
	if (m_pTypeEditorDialog) m_pTypeEditorDialog->CloseAllDropdowns();
}

void CNPCModelpackMenuPanel::OnThink()
{
	BaseClass::OnThink();

	if (!IsVisible())
	{
		if (vgui::input() && vgui::input()->GetAppModalSurface() == GetVPanel())
		{
			vgui::input()->ReleaseAppModalSurface();
		}
		return;
	}

	SuppressConflictingMenus();

	if (vgui::input() && vgui::input()->GetAppModalSurface() != GetVPanel())
	{
		vgui::input()->SetAppModalSurface(GetVPanel());
	}

	vgui::surface()->MovePopupToFront(GetVPanel());
}

void CNPCModelpackMenuPanel::RefreshAllData(const char* pszSelectId)
{
	if (m_nActiveTab == TAB_MODEL_VIEWER && pszSelectId && pszSelectId[0] && NPCModelpackSystem()->FindNPCType(pszSelectId))
	{
		SwitchTab(TAB_PINNED);
	}

	RebuildCatalogRows();
	if (m_nActiveTab == TAB_MODEL_VIEWER)
	{
		if (m_vecFilteredItems.Count() > 0)
		{
			int iMatch = 0;
			if (m_szSelectedModelFile[0])
			{
				for (int i = 0; i < m_vecFilteredItems.Count(); ++i)
				{
					if (!Q_stricmp(m_vecFilteredItems[i].szModelPath, m_szSelectedModelFile))
					{
						iMatch = i;
						break;
					}
				}
			}
			SelectBrowserIndex(iMatch);
		}
		else
		{
			UpdateVisibleRows();
			RefreshInspectorForSelection();
		}
		return;
	}

	if (pszSelectId && pszSelectId[0])
	{
		SelectTargetById(pszSelectId);
	}
	else if (m_szSelectedTarget[0])
	{
		SelectTargetById(m_szSelectedTarget);
	}
	else if (m_vecFilteredItems.Count() > 0)
	{
		SelectBrowserIndex(0);
	}
	else
	{
		UpdateVisibleRows();
		RefreshInspectorForSelection();
	}
}

void CNPCModelpackMenuPanel::SetStatusText(const char* pszFormat, ...)
{
	va_list args;
	va_start(args, pszFormat);
	Q_vsnprintf(m_szStatusBanner, sizeof(m_szStatusBanner), pszFormat, args);
	va_end(args);
}

void CNPCModelpackMenuPanel::SyncCommandToServer(const char* pszCmd)
{
	if (pszCmd && pszCmd[0])
	{
		engine->ClientCmd_Unrestricted(pszCmd);
	}
}

void CNPCModelpackMenuPanel::PlayHoverSound()
{
	vgui::surface()->PlaySound("ui/buttonrollover.wav");
}

void CNPCModelpackMenuPanel::PlayClickSound()
{
	vgui::surface()->PlaySound("ui/buttonclickrelease.wav");
}

//-----------------------------------------------------------------------------
// Recursive Mod + VPK .mdl Scanner (for Model Viewer tab)
//-----------------------------------------------------------------------------
static int __cdecl CompareModelPathEntryVoid(const void* pA, const void* pB)
{
	const ModelPathEntry_t* a = static_cast<const ModelPathEntry_t*>(pA);
	const ModelPathEntry_t* b = static_cast<const ModelPathEntry_t*>(pB);
	return Q_stricmp(a->szPath, b->szPath);
}

static int __cdecl CompareFolderNameVoid(const void* pA, const void* pB)
{
	const FixedName64_t* a = static_cast<const FixedName64_t*>(pA);
	const FixedName64_t* b = static_cast<const FixedName64_t*>(pB);
	return Q_stricmp(a->szValue, b->szValue);
}

static void ScanModelsRecursive(
	const char* pszDir,
	const char* pszPathId,
	int nDepth,
	CUtlVector<ModelPathEntry_t>& outModels)
{
	if (!g_pFullFileSystem || nDepth > 8 || outModels.Count() >= 32768)
		return;

	char szSearchPattern[MODELPACK_MAX_PATH];
	Q_snprintf(szSearchPattern, sizeof(szSearchPattern), "%s/*", pszDir);

	CUtlVector<ModelPathEntry_t> vecSubDirs;
	FileFindHandle_t hFind = FILESYSTEM_INVALID_FIND_HANDLE;
	const char* pszEntry = g_pFullFileSystem->FindFirstEx(szSearchPattern, pszPathId, &hFind);
	while (pszEntry)
	{
		if (Q_strcmp(pszEntry, ".") != 0 && Q_strcmp(pszEntry, "..") != 0)
		{
			if (g_pFullFileSystem->FindIsDirectory(hFind))
			{
				char szSubDir[MODELPACK_MAX_PATH];
				Q_snprintf(szSubDir, sizeof(szSubDir), "%s/%s", pszDir, pszEntry);
				V_FixSlashes(szSubDir, '/');

				bool bHaveSubDir = false;
				for (int i = 0; i < vecSubDirs.Count(); ++i)
				{
					if (!Q_stricmp(vecSubDirs[i].szPath, szSubDir))
					{
						bHaveSubDir = true;
						break;
					}
				}
				if (!bHaveSubDir)
				{
					ModelPathEntry_t dirEntry;
					Q_strncpy(dirEntry.szPath, szSubDir, sizeof(dirEntry.szPath));
					vecSubDirs.AddToTail(dirEntry);
				}
			}
			else
			{
				int len = Q_strlen(pszEntry);
				if (len > 4 && !Q_stricmp(pszEntry + len - 4, ".mdl"))
				{
					if (outModels.Count() < 32768)
					{
						ModelPathEntry_t mdl;
						Q_snprintf(mdl.szPath, sizeof(mdl.szPath), "%s/%s", pszDir, pszEntry);
						V_FixSlashes(mdl.szPath, '/');
						outModels.AddToTail(mdl);
					}
				}
			}
		}

		pszEntry = g_pFullFileSystem->FindNext(hFind);
	}

	if (hFind != FILESYSTEM_INVALID_FIND_HANDLE)
	{
		g_pFullFileSystem->FindClose(hFind);
	}

	for (int i = 0; i < vecSubDirs.Count(); ++i)
	{
		ScanModelsRecursive(vecSubDirs[i].szPath, pszPathId, nDepth + 1, outModels);
	}
}

static void SortAndDeduplicateModels(CUtlVector<ModelPathEntry_t>& vecModels)
{
	if (vecModels.Count() <= 1)
		return;

	qsort(vecModels.Base(), vecModels.Count(), sizeof(ModelPathEntry_t), CompareModelPathEntryVoid);

	int writeIdx = 0;
	for (int i = 0; i < vecModels.Count(); ++i)
	{
		if (writeIdx == 0 || Q_stricmp(vecModels[writeIdx - 1].szPath, vecModels[i].szPath) != 0)
		{
			if (writeIdx != i)
				vecModels[writeIdx] = vecModels[i];
			++writeIdx;
		}
	}
	if (writeIdx < vecModels.Count())
	{
		vecModels.RemoveMultipleFromTail(vecModels.Count() - writeIdx);
	}
}

void CNPCModelpackMenuPanel::EnsureModelsScanned(bool bModOnly, bool bForceRescan)
{
	if (bModOnly)
	{
		if (m_bScannedModModels && !bForceRescan)
			return;

		m_vecModOnlyModels.RemoveAll();
		ScanModelsRecursive("models", "MOD", 0, m_vecModOnlyModels);
		SortAndDeduplicateModels(m_vecModOnlyModels);
		m_bScannedModModels = true;
		return;
	}

	if (m_bScannedGameModels && !bForceRescan)
		return;

	m_vecGameModels.RemoveAll();
	m_vecModelFolders.RemoveAll();
	ScanModelsRecursive("models", "GAME", 0, m_vecGameModels);
	SortAndDeduplicateModels(m_vecGameModels);

	for (int i = 0; i < m_vecGameModels.Count(); ++i)
	{
		const char* pszRel = m_vecGameModels[i].szPath;
		if (!Q_strnicmp(pszRel, "models/", 7))
			pszRel += 7;

		const char* pszSlash = strchr(pszRel, '/');
		char szFolder[MODELPACK_MAX_NAME];
		if (pszSlash && pszSlash > pszRel)
		{
			int copyLen = MIN((int)(pszSlash - pszRel), (int)sizeof(szFolder) - 1);
			Q_strncpy(szFolder, pszRel, copyLen + 1);
		}
		else
		{
			Q_strncpy(szFolder, "(root)", sizeof(szFolder));
		}

		bool bFound = false;
		for (int f = 0; f < m_vecModelFolders.Count(); ++f)
		{
			if (!Q_stricmp(m_vecModelFolders[f].szValue, szFolder))
			{
				bFound = true;
				break;
			}
		}
		if (!bFound)
		{
			FixedName64_t folderItem;
			Q_strncpy(folderItem.szValue, szFolder, sizeof(folderItem.szValue));
			m_vecModelFolders.AddToTail(folderItem);
		}
	}

	if (m_vecModelFolders.Count() > 1)
	{
		qsort(m_vecModelFolders.Base(), m_vecModelFolders.Count(), sizeof(FixedName64_t), CompareFolderNameVoid);
	}

	m_bScannedGameModels = true;
}

void CNPCModelpackMenuPanel::PopulateFilterComboForActiveTab()
{
	bool bWasUpdating = m_bUpdatingUI;
	m_bUpdatingUI = true;

	m_pCategoryCombo->RemoveAll();
	m_vecCategoryFilters.RemoveAll();

	if (m_nActiveTab == TAB_MODEL_VIEWER)
	{
		EnsureModelsScanned(false, false);

		FixedName64_t scopeAll, scopeMod;
		Q_strncpy(scopeAll.szValue, "", sizeof(scopeAll.szValue));
		Q_strncpy(scopeMod.szValue, "__mod_only__", sizeof(scopeMod.szValue));
		m_vecCategoryFilters.AddToTail(scopeAll);
		m_vecCategoryFilters.AddToTail(scopeMod);

		m_pCategoryCombo->AddItem("All Models (Mod + VPKs)", NULL);
		m_pCategoryCombo->AddItem("Loose Mod Folder Only (MOD)", NULL);

		for (int i = 0; i < m_vecModelFolders.Count(); ++i)
		{
			m_vecCategoryFilters.AddToTail(m_vecModelFolders[i]);
			char szLabel[96];
			if (!Q_stricmp(m_vecModelFolders[i].szValue, "(root)"))
				Q_strncpy(szLabel, "models/ (root)", sizeof(szLabel));
			else
				Q_snprintf(szLabel, sizeof(szLabel), "models/%s/", m_vecModelFolders[i].szValue);
			m_pCategoryCombo->AddItem(szLabel, NULL);
		}
	}
	else
	{
		FixedName64_t catAll, catCustom;
		Q_strncpy(catAll.szValue, "", sizeof(catAll.szValue));
		Q_strncpy(catCustom.szValue, "__custom__", sizeof(catCustom.szValue));
		m_vecCategoryFilters.AddToTail(catAll);
		m_vecCategoryFilters.AddToTail(catCustom);

		m_pCategoryCombo->AddItem("All Categories", NULL);
		m_pCategoryCombo->AddItem("Custom Types Only", NULL);

		for (int i = 0; i < NPCModelpackSystem()->GetNPCClassCount(); ++i)
		{
			const NPCClassRegistryItem_t* pCls = NPCModelpackSystem()->GetNPCClass(i);
			if (!pCls || !pCls->szCategory[0])
				continue;
			bool bFound = false;
			for (int c = 2; c < m_vecCategoryFilters.Count(); ++c)
			{
				if (!Q_stricmp(m_vecCategoryFilters[c].szValue, pCls->szCategory))
				{
					bFound = true;
					break;
				}
			}
			if (!bFound)
			{
				FixedName64_t cat;
				Q_strncpy(cat.szValue, pCls->szCategory, sizeof(cat.szValue));
				m_vecCategoryFilters.AddToTail(cat);
				m_pCategoryCombo->AddItem(cat.szValue, NULL);
			}
		}
	}

	m_pCategoryCombo->ActivateItem(0);
	m_nLastCategoryCombo = 0;

	m_bUpdatingUI = bWasUpdating;
}

void CNPCModelpackMenuPanel::SwitchTab(int iTab)
{
	CloseAllDropdowns();
	if (iTab == TAB_ALL_NPCS)
		m_nActiveTab = TAB_ALL_NPCS;
	else if (iTab == TAB_MODEL_VIEWER)
		m_nActiveTab = TAB_MODEL_VIEWER;
	else
		m_nActiveTab = TAB_PINNED;

	m_nScrollOffset = 0;
	m_nSelectedRow = 0;

	bool bShowSearch = (m_nActiveTab == TAB_ALL_NPCS || m_nActiveTab == TAB_MODEL_VIEWER);
	m_pSearchLabel->SetVisible(bShowSearch);
	m_pSearchEntry->SetVisible(bShowSearch);
	m_pCategoryCombo->SetVisible(bShowSearch);

	StyleGamepadButton(m_pTabPinnedBtn, (m_nActiveTab == TAB_PINNED));
	StyleGamepadButton(m_pTabAllBtn, (m_nActiveTab == TAB_ALL_NPCS));
	StyleGamepadButton(m_pTabModelViewerBtn, (m_nActiveTab == TAB_MODEL_VIEWER));

	if (m_nActiveTab == TAB_MODEL_VIEWER)
	{
		m_pEmptyListLabel->SetText("No matching .mdl files found.\nAdjust your filter text or click RELOAD to rescan.");
	}
	else if (m_nActiveTab == TAB_ALL_NPCS)
	{
		m_pEmptyListLabel->SetText("No NPCs match the current filter.");
	}
	else
	{
		m_pEmptyListLabel->SetText("No pinned NPCs yet.\nSwitch to ALL NPCS (RB / E) to star entries.");
	}

	if (bShowSearch)
	{
		PopulateFilterComboForActiveTab();
	}

	RebuildCatalogRows();
	if (m_vecFilteredItems.Count() > 0)
	{
		SelectBrowserIndex(0);
	}
	else
	{
		if (m_nActiveTab != TAB_MODEL_VIEWER)
			m_szSelectedTarget[0] = '\0';
		UpdateVisibleRows();
		RefreshInspectorForSelection();
	}

	InvalidateLayout(true);
}

void CNPCModelpackMenuPanel::RebuildCatalogRows()
{
	m_vecFilteredItems.RemoveAll();

	char szFilter[128];
	szFilter[0] = '\0';
	char szCatFilter[64];
	szCatFilter[0] = '\0';
	int iCatIdx = 0;

	if (m_nActiveTab == TAB_ALL_NPCS || m_nActiveTab == TAB_MODEL_VIEWER)
	{
		m_pSearchEntry->GetText(szFilter, sizeof(szFilter));
		iCatIdx = m_pCategoryCombo->GetActiveItem();
		if (iCatIdx >= 2 && m_vecCategoryFilters.IsValidIndex(iCatIdx))
		{
			Q_strncpy(szCatFilter, m_vecCategoryFilters[iCatIdx].szValue, sizeof(szCatFilter));
		}
	}

	if (m_nActiveTab == TAB_MODEL_VIEWER)
	{
		bool bModOnly = (iCatIdx == 1);
		EnsureModelsScanned(bModOnly, false);

		const CUtlVector<ModelPathEntry_t>& srcModels = bModOnly ? m_vecModOnlyModels : m_vecGameModels;
		for (int i = 0; i < srcModels.Count(); ++i)
		{
			const char* pszPath = srcModels[i].szPath;

			if (iCatIdx >= 2 && szCatFilter[0])
			{
				const char* pszRel = pszPath;
				if (!Q_strnicmp(pszRel, "models/", 7))
					pszRel += 7;

				const char* pszSlash = strchr(pszRel, '/');
				if (!Q_stricmp(szCatFilter, "(root)"))
				{
					if (pszSlash != NULL)
						continue;
				}
				else
				{
					int folderLen = Q_strlen(szCatFilter);
					if (!pszSlash || (int)(pszSlash - pszRel) != folderLen || Q_strnicmp(pszRel, szCatFilter, folderLen) != 0)
						continue;
				}
			}

			if (szFilter[0] && !ContainsCaseInsensitive(pszPath, szFilter))
				continue;

			const char* pszFileName = V_GetFileName(pszPath);

			MenuBrowserItem_t row;
			row.bIsCustomType = false;
			row.bIsModelFile = true;
			row.szId[0] = '\0';
			Q_strncpy(row.szBaseClass, "npc_combine_s", sizeof(row.szBaseClass));
			Q_strncpy(row.szDisplayName, (pszFileName && pszFileName[0]) ? pszFileName : pszPath, sizeof(row.szDisplayName));
			row.szCategory[0] = '\0';
			Q_strncpy(row.szModelPath, pszPath, sizeof(row.szModelPath));
			row.eTypeMode = NPC_TYPE_MODE_KEYVALUE;
			m_vecFilteredItems.AddToTail(row);
		}

		int nTotal = m_vecFilteredItems.Count();
		int nMaxScroll = MAX(0, nTotal - VISIBLE_LIST_ROWS);
		m_nScrollOffset = clamp(m_nScrollOffset, 0, nMaxScroll);
		m_pRowScrollBar->SetRange(0, MAX(VISIBLE_LIST_ROWS, nTotal));
		m_pRowScrollBar->SetRangeWindow(VISIBLE_LIST_ROWS);
		m_pRowScrollBar->SetValue(m_nScrollOffset);

		m_pEmptyListLabel->SetVisible(nTotal == 0);
		SetStatusText("Model Viewer: %d / %d .mdl files%s.", nTotal, srcModels.Count(), bModOnly ? " (loose MOD folder)" : " (Mod + VPKs)");
		return;
	}

	// 1. Add Custom NPC Types first if matching
	for (int i = 0; i < NPCModelpackSystem()->GetNPCTypeCount(); ++i)
	{
		const NPCTypeDef_t* pType = NPCModelpackSystem()->GetNPCType(i);
		if (!pType)
			continue;

		bool bPinned = NPCModelpackSystem()->IsPinned(pType->szId);
		if (m_nActiveTab == TAB_PINNED && !bPinned)
			continue;

		if (m_nActiveTab == TAB_ALL_NPCS)
		{
			if (iCatIdx >= 2 && Q_stricmp(pType->szFGDCategory, szCatFilter))
				continue;

			if (szFilter[0] &&
				!ContainsCaseInsensitive(pType->szId, szFilter) &&
				!ContainsCaseInsensitive(pType->szDisplayName, szFilter) &&
				!ContainsCaseInsensitive(pType->szBaseClass, szFilter) &&
				!ContainsCaseInsensitive(pType->szModel, szFilter))
			{
				continue;
			}
		}

		MenuBrowserItem_t row;
		row.bIsCustomType = true;
		row.bIsModelFile = false;
		Q_strncpy(row.szId, pType->szId, sizeof(row.szId));
		Q_strncpy(row.szBaseClass, pType->szBaseClass, sizeof(row.szBaseClass));
		Q_strncpy(row.szDisplayName, pType->szDisplayName, sizeof(row.szDisplayName));
		Q_strncpy(row.szCategory, pType->szFGDCategory, sizeof(row.szCategory));
		Q_strncpy(row.szModelPath, pType->szModel, sizeof(row.szModelPath));
		row.eTypeMode = pType->eMode;
		m_vecFilteredItems.AddToTail(row);
	}

	// 2. Add Base NPC Classes (unless "Custom Types Only" filter is active)
	if (!(m_nActiveTab == TAB_ALL_NPCS && iCatIdx == 1))
	{
		for (int i = 0; i < NPCModelpackSystem()->GetNPCClassCount(); ++i)
		{
			const NPCClassRegistryItem_t* pCls = NPCModelpackSystem()->GetNPCClass(i);
			if (!pCls)
				continue;

			// Avoid duplicating classes that already exist as custom NPC Types
			if (NPCModelpackSystem()->FindNPCType(pCls->szClassname) != NULL)
				continue;

			bool bPinned = NPCModelpackSystem()->IsPinned(pCls->szClassname);
			if (m_nActiveTab == TAB_PINNED && !bPinned)
				continue;

			if (m_nActiveTab == TAB_ALL_NPCS)
			{
				if (iCatIdx >= 2 && Q_stricmp(pCls->szCategory, szCatFilter))
					continue;

				if (szFilter[0] &&
					!ContainsCaseInsensitive(pCls->szClassname, szFilter) &&
					!ContainsCaseInsensitive(pCls->szDisplayName, szFilter) &&
					!ContainsCaseInsensitive(pCls->szCategory, szFilter) &&
					!ContainsCaseInsensitive(pCls->szDefaultModel, szFilter))
				{
					continue;
				}
			}

			MenuBrowserItem_t row;
			row.bIsCustomType = false;
			row.bIsModelFile = false;
			Q_strncpy(row.szId, pCls->szClassname, sizeof(row.szId));
			Q_strncpy(row.szBaseClass, pCls->szClassname, sizeof(row.szBaseClass));
			Q_strncpy(row.szDisplayName, pCls->szDisplayName, sizeof(row.szDisplayName));
			Q_strncpy(row.szCategory, pCls->szCategory, sizeof(row.szCategory));
			Q_strncpy(row.szModelPath, pCls->szDefaultModel, sizeof(row.szModelPath));
			row.eTypeMode = NPC_TYPE_MODE_KEYVALUE;
			m_vecFilteredItems.AddToTail(row);
		}
	}

	// Update scrollbar range
	int nTotal = m_vecFilteredItems.Count();
	int nMaxScroll = MAX(0, nTotal - VISIBLE_LIST_ROWS);
	m_nScrollOffset = clamp(m_nScrollOffset, 0, nMaxScroll);
	m_pRowScrollBar->SetRange(0, MAX(VISIBLE_LIST_ROWS, nTotal));
	m_pRowScrollBar->SetRangeWindow(VISIBLE_LIST_ROWS);
	m_pRowScrollBar->SetValue(m_nScrollOffset);

	m_pEmptyListLabel->SetVisible(nTotal == 0);
}

void CNPCModelpackMenuPanel::UpdateVisibleRows()
{
	for (int i = 0; i < VISIBLE_LIST_ROWS; ++i)
	{
		int dataIdx = m_nScrollOffset + i;
		if (!m_vecFilteredItems.IsValidIndex(dataIdx))
		{
			m_pRowSelectBtns[i]->SetVisible(false);
			m_pRowPinBtns[i]->SetVisible(false);
			continue;
		}

		const MenuBrowserItem_t& item = m_vecFilteredItems[dataIdx];
		bool bSelected = (dataIdx == m_nSelectedRow);
		char szRowLabel[MODELPACK_MAX_PATH + 32];

		if (item.bIsModelFile)
		{
			Q_snprintf(szRowLabel, sizeof(szRowLabel), " %s", item.szModelPath);
		}
		else
		{
			const char* pszPackId = NPCModelpackSystem()->GetActivePackId(item.szId, item.szBaseClass);
			if (item.bIsCustomType)
			{
				Q_snprintf(szRowLabel, sizeof(szRowLabel), " %s  [%s | %s]",
					item.szDisplayName,
					(item.eTypeMode == NPC_TYPE_MODE_ENTITY) ? "ENT" : "KV",
					pszPackId);
			}
			else
			{
				Q_snprintf(szRowLabel, sizeof(szRowLabel), " %s  (%s) [%s]",
					item.szDisplayName,
					item.szId,
					pszPackId);
			}
		}

		m_pRowSelectBtns[i]->SetVisible(true);
		m_pRowSelectBtns[i]->SetText(szRowLabel);

		if (bSelected)
		{
			m_pRowSelectBtns[i]->SetDefaultColor(s_ColAccentOrange, s_ColRowSelected);
			m_pRowSelectBtns[i]->SetArmedColor(s_ColAccentOrange, s_ColRowSelected);
		}
		else
		{
			m_pRowSelectBtns[i]->SetDefaultColor(s_ColTextPrimary, s_ColRowOut);
			m_pRowSelectBtns[i]->SetArmedColor(s_ColAccentOrange, s_ColRowHover);
		}

		if (item.bIsModelFile)
		{
			m_pRowPinBtns[i]->SetVisible(false);
		}
		else
		{
			bool bPinned = NPCModelpackSystem()->IsPinned(item.szId);
			m_pRowPinBtns[i]->SetVisible(true);
			m_pRowPinBtns[i]->SetText(bPinned ? "[*]" : "[ ]");
			m_pRowPinBtns[i]->SetDefaultColor(bPinned ? s_ColAccentOrange : s_ColTextMuted, s_ColRowOut);
		}
	}
}

void CNPCModelpackMenuPanel::SelectTargetById(const char* pszTargetId)
{
	if (!pszTargetId || !pszTargetId[0])
		return;

	for (int i = 0; i < m_vecFilteredItems.Count(); ++i)
	{
		if (!Q_stricmp(m_vecFilteredItems[i].szId, pszTargetId))
		{
			SelectBrowserIndex(i);
			return;
		}
	}

	if (m_vecFilteredItems.Count() > 0)
		SelectBrowserIndex(0);
	else
	{
		UpdateVisibleRows();
		RefreshInspectorForSelection();
	}
}

void CNPCModelpackMenuPanel::SelectBrowserIndex(int iFilteredIndex)
{
	if (!m_vecFilteredItems.IsValidIndex(iFilteredIndex))
	{
		UpdateVisibleRows();
		RefreshInspectorForSelection();
		return;
	}

	m_nSelectedRow = iFilteredIndex;

	if (m_nSelectedRow < m_nScrollOffset)
		m_nScrollOffset = m_nSelectedRow;
	else if (m_nSelectedRow >= m_nScrollOffset + VISIBLE_LIST_ROWS)
		m_nScrollOffset = m_nSelectedRow - VISIBLE_LIST_ROWS + 1;

	m_pRowScrollBar->SetValue(m_nScrollOffset);

	const MenuBrowserItem_t& item = m_vecFilteredItems[m_nSelectedRow];
	if (item.bIsModelFile)
	{
		Q_strncpy(m_szSelectedModelFile, item.szModelPath, sizeof(m_szSelectedModelFile));
	}
	else
	{
		Q_strncpy(m_szSelectedTarget, item.szId, sizeof(m_szSelectedTarget));
		m_szInspectedPresetType[0] = '\0';
	}

	UpdateVisibleRows();
	RefreshInspectorForSelection();
}

void CNPCModelpackMenuPanel::RefreshInspectorForSelection()
{
	bool bWasUpdating = m_bUpdatingUI;
	m_bUpdatingUI = true;

	const MenuBrowserItem_t* pSel = m_vecFilteredItems.IsValidIndex(m_nSelectedRow) ? &m_vecFilteredItems[m_nSelectedRow] : NULL;
	if (!pSel)
	{
		m_pSelectionHeader->SetText((m_nActiveTab == TAB_MODEL_VIEWER) ? "No Model Selected" : "No NPC Selected");
		m_pModelPathLabel->SetText((m_nActiveTab == TAB_MODEL_VIEWER)
			? "Adjust your search filter or click RELOAD to scan models/."
			: "Switch to ALL NPCS or create a custom NPC Type.");
		m_pCopyPathBtn->SetEnabled(false);
		m_pViewport->SetModelPath("");
		m_pPackCombo->RemoveAll();
		m_pTypePresetCombo->RemoveAll();
		m_pSeqCombo->RemoveAll();
		m_pBGCombo->RemoveAll();
		m_pSkinValueLabel->SetText("Skin 0/1");
		m_pBGValueLabel->SetText("-");
		m_bUpdatingUI = bWasUpdating;
		return;
	}

	if (pSel->bIsModelFile)
	{
		char szHdr[160];
		Q_snprintf(szHdr, sizeof(szHdr), "%s  (%d / %d)", pSel->szDisplayName, m_nSelectedRow + 1, m_vecFilteredItems.Count());
		m_pSelectionHeader->SetText(szHdr);
		m_pModelPathLabel->SetText(pSel->szModelPath);
		m_pCopyPathBtn->SetEnabled(pSel->szModelPath[0] != '\0');

		m_pViewport->SetModelPath(pSel->szModelPath);
		m_pViewport->SetSkin(0);
		CUtlVector<BodygroupSetting_t> emptyBG;
		m_pViewport->ApplyBodygroupList(emptyBG);
		PopulateViewportMetadataUI();

		m_bUpdatingUI = bWasUpdating;
		return;
	}

	// Header
	char szHdr[160];
	Q_snprintf(szHdr, sizeof(szHdr), "%s  [%s]", pSel->szDisplayName, pSel->szId);
	m_pSelectionHeader->SetText(szHdr);

	// Active Modelpack Combo
	const char* pszActivePack = NPCModelpackSystem()->GetActivePackId(pSel->szId, pSel->szBaseClass);
	m_pPackCombo->RemoveAll();
	int iActivePackIdx = 0;
	for (int i = 0; i < NPCModelpackSystem()->GetModelpackCount(); ++i)
	{
		const ModelpackDef_t* pPack = NPCModelpackSystem()->GetModelpack(i);
		if (!pPack)
			continue;

		bool bHasSpecific = pSel->bIsCustomType
			? (pPack->FindEntry(pSel->szId) != NULL)
			: (pPack->FindEntry(pSel->szId) != NULL || pPack->FindEntry(pSel->szBaseClass) != NULL);
		char szPackLabel[128];
		Q_snprintf(szPackLabel, sizeof(szPackLabel), "%s (%s)%s",
			pPack->szDisplayName, pPack->szId, bHasSpecific ? " *" : "");
		m_pPackCombo->AddItem(szPackLabel, NULL);
		if (!Q_stricmp(pPack->szId, pszActivePack))
			iActivePackIdx = i;
	}
	if (NPCModelpackSystem()->GetModelpackCount() > 0)
	{
		m_pPackCombo->ActivateItem(iActivePackIdx);
		m_nLastPackCombo = iActivePackIdx;
	}

	// NPC Type Preset Combo (shows matching KeyValue/Entity types for the base class)
	m_pTypePresetCombo->RemoveAll();
	int iSelectedPresetIdx = 0;
	if (pSel->bIsCustomType)
	{
		m_pTypePresetCombo->AddItem(pSel->szDisplayName, NULL);
		m_pTypePresetCombo->ActivateItem(0);
		m_nLastTypePresetCombo = 0;
		m_pEditTypeBtn->SetEnabled(true);
	}
	else
	{
		m_pTypePresetCombo->AddItem("Base Default (None)", NULL);
		int comboIdx = 1;
		for (int i = 0; i < NPCModelpackSystem()->GetNPCTypeCount(); ++i)
		{
			const NPCTypeDef_t* pType = NPCModelpackSystem()->GetNPCType(i);
			if (!pType || Q_stricmp(pType->szBaseClass, pSel->szBaseClass))
				continue;

			char szTypeLabel[128];
			Q_snprintf(szTypeLabel, sizeof(szTypeLabel), "%s (%s)", pType->szDisplayName, pType->szId);
			m_pTypePresetCombo->AddItem(szTypeLabel, NULL);

			if (m_szInspectedPresetType[0] && !Q_stricmp(m_szInspectedPresetType, pType->szId))
				iSelectedPresetIdx = comboIdx;
			++comboIdx;
		}
		m_pTypePresetCombo->ActivateItem(iSelectedPresetIdx);
		m_nLastTypePresetCombo = iSelectedPresetIdx;
		m_pEditTypeBtn->SetEnabled(iSelectedPresetIdx > 0);
	}

	// Skin Source Combo
	int iSrc = clamp((int)NPCModelpackSystem()->GetSkinSource(), 0, 3);
	m_pSkinSourceCombo->ActivateItem(iSrc);
	m_nLastSkinSourceCombo = iSrc;

	// Weapon Combo
	m_pWeaponCombo->RemoveAll();
	CUtlVector<WeaponCatalogEntry_t> vecWpns;
	NPCModelpackSystem()->CollectKnownWeapons(vecWpns);
	int iDefaultWpn = 0;
	for (int i = 0; i < vecWpns.Count(); ++i)
	{
		char szWpnLbl[128];
		Q_snprintf(szWpnLbl, sizeof(szWpnLbl), "%s [%s]", vecWpns[i].szDisplayName, vecWpns[i].szClassname);
		m_pWeaponCombo->AddItem(szWpnLbl, NULL);
		if (!Q_stricmp(vecWpns[i].szClassname, "weapon_shotgun"))
			iDefaultWpn = i;
	}
	if (vecWpns.Count() > 0)
	{
		if (m_nLastWeaponCombo < 0 || m_nLastWeaponCombo >= vecWpns.Count())
			m_nLastWeaponCombo = iDefaultWpn;
		m_pWeaponCombo->ActivateItem(m_nLastWeaponCombo);
	}

	RefreshWeaponSkinUI();
	RefreshViewportFromInspector();

	m_bUpdatingUI = bWasUpdating;
}

void CNPCModelpackMenuPanel::RefreshWeaponSkinUI()
{
	bool bWasUpdating = m_bUpdatingUI;
	m_bUpdatingUI = true;

	CUtlVector<WeaponCatalogEntry_t> vecWpns;
	NPCModelpackSystem()->CollectKnownWeapons(vecWpns);
	int idx = m_pWeaponCombo->GetActiveItem();
	if (!vecWpns.IsValidIndex(idx))
	{
		m_pAllowWeaponSkinCheck->SetSelected(false);
		m_pWpnSkinEntry->SetText("-1");
		m_bUpdatingUI = bWasUpdating;
		return;
	}

	const char* pszWpn = vecWpns[idx].szClassname;

	const MenuBrowserItem_t* pSel = m_vecFilteredItems.IsValidIndex(m_nSelectedRow) ? &m_vecFilteredItems[m_nSelectedRow] : NULL;
	const char* pszEffectiveType = (pSel && pSel->bIsCustomType) ? pSel->szId : m_szInspectedPresetType;
	const char* pszBaseClass = pSel ? pSel->szBaseClass : "";
	const NPCTypeDef_t* pType = (pszEffectiveType && pszEffectiveType[0]) ? NPCModelpackSystem()->FindNPCType(pszEffectiveType) : NULL;

	int nRuleSkin = -1;
	const char* pszMatchedRule = NULL;
	const char* pszActivePack = NPCModelpackSystem()->GetActivePackId((pszEffectiveType && pszEffectiveType[0]) ? pszEffectiveType : pszBaseClass, pszBaseClass);
	const ModelpackDef_t* pPack = NPCModelpackSystem()->FindModelpack(pszActivePack);
	const ModelpackEntry_t* pSpecificEntry = NULL;
	const ModelpackEntry_t* pBaseEntry = NULL;
	if (pPack)
	{
		if (pType)
		{
			pSpecificEntry = pPack->FindEntry(pType->szId);
			if (pszBaseClass[0] && Q_stricmp(pType->szId, pszBaseClass))
				pBaseEntry = pPack->FindEntry(pszBaseClass);
		}
		else if (pszBaseClass[0])
		{
			pSpecificEntry = pPack->FindEntry(pszBaseClass);
		}
	}

	bool bFoundRule = false;
	if (pSpecificEntry)
		bFoundRule = pSpecificEntry->FindWeaponSkin(pszWpn, nRuleSkin, &pszMatchedRule);
	if (!bFoundRule && pType)
		bFoundRule = pType->FindWeaponSkin(pszWpn, nRuleSkin, &pszMatchedRule);
	if (!bFoundRule && pBaseEntry && (!pType || !pType->szModel[0]))
		bFoundRule = pBaseEntry->FindWeaponSkin(pszWpn, nRuleSkin, &pszMatchedRule);

	bool bEnabled = NPCModelpackSystem()->IsWeaponSkinEnabled(pszWpn) ||
		(nRuleSkin >= 0 && !NPCModelpackSystem()->IsWeaponSkinExplicitlyDisabled(pszWpn) && (!pszMatchedRule || !NPCModelpackSystem()->IsWeaponSkinExplicitlyDisabled(pszMatchedRule)));
	m_pAllowWeaponSkinCheck->SetSelected(bEnabled);

	char szNum[16];
	Q_snprintf(szNum, sizeof(szNum), "%d", nRuleSkin);
	m_pWpnSkinEntry->SetText(szNum);

	m_bUpdatingUI = bWasUpdating;
}

void CNPCModelpackMenuPanel::RefreshViewportFromInspector()
{
	const MenuBrowserItem_t* pSel = m_vecFilteredItems.IsValidIndex(m_nSelectedRow) ? &m_vecFilteredItems[m_nSelectedRow] : NULL;
	if (!pSel)
		return;

	if (pSel->bIsModelFile)
	{
		m_pModelPathLabel->SetText(pSel->szModelPath[0] ? pSel->szModelPath : "<No model selected>");
		m_pCopyPathBtn->SetEnabled(pSel->szModelPath[0] != '\0');
		m_pViewport->SetModelPath(pSel->szModelPath);
		PopulateViewportMetadataUI();
		return;
	}

	const char* pszEffectiveType = pSel->bIsCustomType ? pSel->szId : m_szInspectedPresetType;

	CUtlVector<WeaponCatalogEntry_t> vecWpns;
	NPCModelpackSystem()->CollectKnownWeapons(vecWpns);
	int iWpn = m_pWeaponCombo->GetActiveItem();
	const char* pszPreviewWeapon = vecWpns.IsValidIndex(iWpn) ? vecWpns[iWpn].szClassname : "";

	ResolvedNPCAppearance_t resolved;
	NPCModelpackSystem()->ResolveAppearance(
		pszEffectiveType,
		pSel->szBaseClass,
		NULL,
		false,
		pszPreviewWeapon,
		0,
		false,
		resolved);

	m_pModelPathLabel->SetText(resolved.szModel[0] ? resolved.szModel : "<No model resolved>");
	m_pCopyPathBtn->SetEnabled(resolved.szModel[0] != '\0');
	m_pViewport->SetModelPath(resolved.szModel);
	m_pViewport->SetSkin(MAX(0, resolved.nSkin));
	m_pViewport->ApplyBodygroupList(resolved.vecBodygroups);

	PopulateViewportMetadataUI();
}

void CNPCModelpackMenuPanel::CopyCurrentModelPathToClipboard()
{
	char szPath[MODELPACK_MAX_PATH];
	szPath[0] = '\0';

	if (m_vecFilteredItems.IsValidIndex(m_nSelectedRow) && m_vecFilteredItems[m_nSelectedRow].bIsModelFile)
	{
		Q_strncpy(szPath, m_vecFilteredItems[m_nSelectedRow].szModelPath, sizeof(szPath));
	}
	else if (m_pViewport && m_pViewport->GetModelPath()[0])
	{
		Q_strncpy(szPath, m_pViewport->GetModelPath(), sizeof(szPath));
	}

	if (!szPath[0])
	{
		SetStatusText("No model path selected to copy.");
		return;
	}

	V_FixSlashes(szPath, '/');
	if (vgui::system())
	{
		vgui::system()->SetClipboardText(szPath, Q_strlen(szPath));
		SetStatusText("Copied to clipboard: %s", szPath);
	}
	else
	{
		SetStatusText("Clipboard unavailable: %s", szPath);
	}
}

void CNPCModelpackMenuPanel::OnModelLoaded()
{
	PopulateViewportMetadataUI();
}

void CNPCModelpackMenuPanel::PopulateViewportMetadataUI()
{
	bool bWasUpdating = m_bUpdatingUI;
	m_bUpdatingUI = true;

	// Populate sequence list
	m_pSeqCombo->RemoveAll();
	int nSeqCount = m_pViewport->GetSequenceCount();
	for (int i = 0; i < nSeqCount; ++i)
	{
		const char* pszSeqName = m_pViewport->GetSequenceName(i);
		m_pSeqCombo->AddItem((pszSeqName && pszSeqName[0]) ? pszSeqName : "seq", NULL);
	}
	if (nSeqCount > 0)
	{
		int nCurSeq = clamp(m_pViewport->GetSequence(), 0, nSeqCount - 1);
		m_pSeqCombo->ActivateItem(nCurSeq);
		m_nLastSeqCombo = nCurSeq;
	}
	else
	{
		m_nLastSeqCombo = -1;
	}

	// Update skin readout
	char szSkinReadout[48];
	Q_snprintf(szSkinReadout, sizeof(szSkinReadout), "Skin %d/%d", m_pViewport->GetSkin(), m_pViewport->GetSkinCount());
	m_pSkinValueLabel->SetText(szSkinReadout);

	// Populate bodygroups
	m_pBGCombo->RemoveAll();
	int nBGs = m_pViewport->GetBodyGroupCount();
	for (int i = 0; i < nBGs; ++i)
	{
		const char* pszName = m_pViewport->GetBodyGroupName(i);
		m_pBGCombo->AddItem((pszName && pszName[0]) ? pszName : "bodygroup", NULL);
	}
	if (nBGs > 0)
	{
		m_pBGCombo->ActivateItem(0);
		m_nLastBGCombo = 0;
	}
	else
	{
		m_nLastBGCombo = -1;
	}

	RefreshViewportBodygroupUI();
	m_bUpdatingUI = bWasUpdating;
}

void CNPCModelpackMenuPanel::RefreshViewportBodygroupUI()
{
	int iGroup = m_pBGCombo->GetActiveItem();
	int nBGs = m_pViewport->GetBodyGroupCount();
	if (iGroup < 0 || iGroup >= nBGs)
	{
		m_pBGValueLabel->SetText("-");
		return;
	}

	char szVal[32];
	Q_snprintf(szVal, sizeof(szVal), "%d/%d",
		m_pViewport->GetBodyGroupValue(iGroup),
		MAX(0, m_pViewport->GetBodyGroupValueCount(iGroup) - 1));
	m_pBGValueLabel->SetText(szVal);
}

//-----------------------------------------------------------------------------
// Layout & Painting
//-----------------------------------------------------------------------------
void CNPCModelpackMenuPanel::PerformLayout()
{
	BaseClass::PerformLayout();

	int sw, sh;
	GetSize(sw, sh);
	if (sw <= 0 || sh <= 0)
	{
		sw = ScreenWidth();
		sh = ScreenHeight();
	}

	int ox, oy, w, h;
	ComputeWorkbenchCardRect(sw, sh, ox, oy, w, h);

	// Header Bar (3 tabs + 4 right-aligned utility buttons)
	int tabX = ox + 190;
	int rightActsW = 382;
	int availTabW = MAX(240, w - 190 - rightActsW - 14);
	int wPin = clamp((availTabW * 31) / 100, 80, 114);
	int wAll = clamp((availTabW * 31) / 100, 80, 110);
	int wMdl = clamp(availTabW - wPin - wAll - 8, 96, 138);

	m_pTabPinnedBtn->SetBounds(tabX, oy + 10, wPin, 30);
	m_pTabAllBtn->SetBounds(tabX + wPin + 4, oy + 10, wAll, 30);
	m_pTabModelViewerBtn->SetBounds(tabX + wPin + wAll + 8, oy + 10, wMdl, 30);

	m_pApplyLiveBtn->SetBounds(ox + w - 386, oy + 10, 100, 28);
	m_pExportFGDBtn->SetBounds(ox + w - 282, oy + 10, 96, 28);
	m_pReloadBtn->SetBounds(ox + w - 182, oy + 10, 74, 28);
	m_pCloseBtn->SetBounds(ox + w - 104, oy + 10, 88, 28);

	// Left Browser Column
	const int leftX = ox + 16;
	const int leftW = clamp((w * 40) / 100, 320, 460);
	int listTop = oy + 58;

	bool bShowSearch = (m_nActiveTab == TAB_ALL_NPCS || m_nActiveTab == TAB_MODEL_VIEWER);
	if (bShowSearch)
	{
		m_pSearchLabel->SetBounds(leftX, oy + 58, 42, 24);
		m_pSearchEntry->SetBounds(leftX + 46, oy + 58, leftW - 224, 24);
		m_pCategoryCombo->SetBounds(leftX + leftW - 172, oy + 58, 172, 24);
		listTop = oy + 90;
	}

	const int footerY = oy + h - 34;
	const int listH = footerY - listTop - 10;
	const int rowH = MAX(32, listH / VISIBLE_LIST_ROWS);

	bool bModelViewer = (m_nActiveTab == TAB_MODEL_VIEWER);
	for (int i = 0; i < VISIBLE_LIST_ROWS; ++i)
	{
		int ry = listTop + i * rowH;
		if (bModelViewer)
		{
			m_pRowSelectBtns[i]->SetBounds(leftX, ry, leftW - 20, rowH - 4);
			m_pRowPinBtns[i]->SetBounds(0, 0, 0, 0);
		}
		else
		{
			m_pRowSelectBtns[i]->SetBounds(leftX, ry, leftW - 56, rowH - 4);
			m_pRowPinBtns[i]->SetBounds(leftX + leftW - 52, ry, 34, rowH - 4);
		}
	}
	m_pRowScrollBar->SetBounds(leftX + leftW - 16, listTop, 16, VISIBLE_LIST_ROWS * rowH - 4);
	m_pEmptyListLabel->SetBounds(leftX + 14, listTop + 40, leftW - 36, 60);

	// Right Column: 3D Viewport + Controls + Inspector
	const int rightX = leftX + leftW + 16;
	const int rightW = (ox + w) - rightX - 16;

	m_pSelectionHeader->SetBounds(rightX, oy + 54, MAX(120, rightW - 114), 24);
	m_pModelPathLabel->SetBounds(rightX, oy + 78, MAX(120, rightW - 114), 18);
	m_pCopyPathBtn->SetBounds(rightX + rightW - 106, oy + 56, 106, 36);

	int vpTop = oy + 98;
	int vpH = bModelViewer ? MAX(220, h - 226) : MAX(180, h - 386);
	m_pViewport->SetBounds(rightX, vpTop, rightW, vpH);

	// Strip below 3D viewport
	int barY = vpTop + vpH + 6;
	m_pAutoRotateBtn->SetBounds(rightX, barY, 72, 24);
	m_pResetCamBtn->SetBounds(rightX + 76, barY, 82, 24);
	m_pSeqCombo->SetBounds(rightX + 164, barY, MAX(100, rightW - 430), 24);

	int skinX = rightX + rightW - 260;
	m_pSkinPrevBtn->SetBounds(skinX, barY, 22, 24);
	m_pSkinValueLabel->SetBounds(skinX + 24, barY, 72, 24);
	m_pSkinNextBtn->SetBounds(skinX + 98, barY, 22, 24);

	int bgX = rightX + rightW - 134;
	m_pBGCombo->SetBounds(bgX, barY, 64, 24);
	m_pBGPrevBtn->SetBounds(bgX + 66, barY, 20, 24);
	m_pBGValueLabel->SetBounds(bgX + 86, barY, 28, 24);
	m_pBGNextBtn->SetBounds(bgX + 114, barY, 20, 24);

	bool bShowNpcInspector = !bModelViewer;
	m_pPackLabel->SetVisible(bShowNpcInspector);
	m_pPackCombo->SetVisible(bShowNpcInspector);
	m_pEditPackEntryBtn->SetVisible(bShowNpcInspector);
	m_pTypeLabel->SetVisible(bShowNpcInspector);
	m_pTypePresetCombo->SetVisible(bShowNpcInspector);
	m_pEditTypeBtn->SetVisible(bShowNpcInspector);
	m_pSkinSourceLabel->SetVisible(bShowNpcInspector);
	m_pSkinSourceCombo->SetVisible(bShowNpcInspector);
	m_pWeaponLabel->SetVisible(bShowNpcInspector);
	m_pWeaponCombo->SetVisible(bShowNpcInspector);
	m_pAllowWeaponSkinCheck->SetVisible(bShowNpcInspector);
	m_pWpnSkinLabel->SetVisible(bShowNpcInspector);
	m_pWpnSkinEntry->SetVisible(bShowNpcInspector);
	m_pApplyWpnSkinBtn->SetVisible(bShowNpcInspector);

	if (bModelViewer)
	{
		int actY = barY + 36;
		int halfW = (rightW - 10) / 2;
		m_pNewTypeBtn->SetBounds(rightX, actY, halfW, 28);
		m_pNewPackBtn->SetBounds(rightX + halfW + 10, actY, rightW - halfW - 10, 28);
		return;
	}

	// Inspector controls below viewport strip
	int inspY = barY + 36;
	const int rowStep = 32;
	const int lblW = 126;

	// Row 1: Pack
	m_pPackLabel->SetBounds(rightX, inspY, lblW, 24);
	m_pPackCombo->SetBounds(rightX + lblW + 4, inspY, MAX(120, rightW - lblW - 196), 24);
	m_pNewPackBtn->SetBounds(rightX + rightW - 186, inspY, 90, 24);
	m_pEditPackEntryBtn->SetBounds(rightX + rightW - 92, inspY, 92, 24);
	inspY += rowStep;

	// Row 2: NPC Type Preset + Add/Edit Type
	m_pTypeLabel->SetBounds(rightX, inspY, lblW, 24);
	m_pTypePresetCombo->SetBounds(rightX + lblW + 4, inspY, MAX(120, rightW - lblW - 196), 24);
	m_pNewTypeBtn->SetBounds(rightX + rightW - 186, inspY, 90, 24);
	m_pEditTypeBtn->SetBounds(rightX + rightW - 92, inspY, 92, 24);
	inspY += rowStep;

	// Row 3: Skin Source
	m_pSkinSourceLabel->SetBounds(rightX, inspY, lblW, 24);
	m_pSkinSourceCombo->SetBounds(rightX + lblW + 4, inspY, rightW - lblW - 4, 24);
	inspY += rowStep;

	// Row 4: Weapon Dropdown + Allow Skin Change Check + Rule Skin Input
	m_pWeaponLabel->SetBounds(rightX, inspY, lblW, 24);
	int wpnComboW = MAX(130, (rightW - lblW) / 2 - 20);
	m_pWeaponCombo->SetBounds(rightX + lblW + 4, inspY, wpnComboW, 24);
	m_pAllowWeaponSkinCheck->SetBounds(rightX + lblW + wpnComboW + 10, inspY, rightW - lblW - wpnComboW - 10, 24);
	inspY += rowStep;

	m_pWpnSkinLabel->SetBounds(rightX + lblW + 4, inspY, 72, 24);
	m_pWpnSkinEntry->SetBounds(rightX + lblW + 78, inspY, 54, 24);
	m_pApplyWpnSkinBtn->SetBounds(rightX + lblW + 138, inspY, 92, 24);
}

void CNPCModelpackMenuPanel::PaintBackground()
{
	int sw, sh;
	GetSize(sw, sh);
	if (sw <= 0 || sh <= 0)
	{
		sw = ScreenWidth();
		sh = ScreenHeight();
	}

	// Fullscreen dimmer blocking underlying main menu buttons visually & interactively
	vgui::surface()->DrawSetColor(Color(6, 4, 3, 232));
	vgui::surface()->DrawFilledRect(0, 0, sw, sh);

	int ox, oy, w, h;
	ComputeWorkbenchCardRect(sw, sh, ox, oy, w, h);

	// Outer workbench backdrop (opaque)
	vgui::surface()->DrawSetColor(s_ColBackdrop);
	vgui::surface()->DrawFilledRect(ox, oy, ox + w, oy + h);

	// Top header band
	vgui::surface()->DrawSetColor(s_ColSurface);
	vgui::surface()->DrawFilledRect(ox + 1, oy + 1, ox + w - 1, oy + 48);

	// Footer band
	vgui::surface()->DrawFilledRect(ox + 1, oy + h - 32, ox + w - 1, oy + h - 1);

	// Orange borders & dividers
	vgui::surface()->DrawSetColor(s_ColAccentOrange);
	vgui::surface()->DrawOutlinedRect(ox, oy, ox + w, oy + h);
	vgui::surface()->DrawLine(ox, oy + 48, ox + w, oy + 48);

	vgui::surface()->DrawSetColor(s_ColBorderSoft);
	vgui::surface()->DrawLine(ox, oy + h - 32, ox + w, oy + h - 32);

	// Left border accent bar on selected row (GamepadUI signature style)
	int visSel = m_nSelectedRow - m_nScrollOffset;
	if (visSel >= 0 && visSel < VISIBLE_LIST_ROWS && m_pRowSelectBtns[visSel]->IsVisible())
	{
		int rx, ry, rw, rh;
		m_pRowSelectBtns[visSel]->GetBounds(rx, ry, rw, rh);
		vgui::surface()->DrawSetColor(s_ColAccentOrange);
		vgui::surface()->DrawFilledRect(rx - 4, ry, rx, ry + rh);
	}

	// Title text
	if (m_hTitleFont != vgui::INVALID_FONT)
	{
		const wchar_t* pTitle = L"NPC MODELPACKS";
		vgui::surface()->DrawSetTextFont(m_hTitleFont);
		vgui::surface()->DrawSetTextColor(s_ColAccentOrange);
		vgui::surface()->DrawSetTextPos(ox + 14, oy + 12);
		vgui::surface()->DrawPrintText(pTitle, wcslen(pTitle));
	}

	// Footer status & legend
	if (m_hSmallFont != vgui::INVALID_FONT && g_pVGuiLocalize)
	{
		wchar_t wszStatus[256];
		g_pVGuiLocalize->ConvertANSIToUnicode(m_szStatusBanner, wszStatus, sizeof(wszStatus));
		vgui::surface()->DrawSetTextFont(m_hSmallFont);
		vgui::surface()->DrawSetTextColor(s_ColTextPrimary);
		vgui::surface()->DrawSetTextPos(ox + 14, oy + h - 22);
		vgui::surface()->DrawPrintText(wszStatus, wcslen(wszStatus));

		const wchar_t* pLegend = (m_nActiveTab == TAB_MODEL_VIEWER)
			? L"[LB/RB] Switch Tab   [Up/Down] Select   [C] Copy Path   [B/ESC] Close"
			: L"[LB/RB] Switch Tab   [Up/Down] Select   [A] Pin/Unpin   [B/ESC] Close";
		int tw, th;
		vgui::surface()->GetTextSize(m_hSmallFont, pLegend, tw, th);
		vgui::surface()->DrawSetTextColor(s_ColAccentOrange);
		vgui::surface()->DrawSetTextPos(ox + MAX(360, w - tw - 14), oy + h - 22);
		vgui::surface()->DrawPrintText(pLegend, wcslen(pLegend));
	}
}

//-----------------------------------------------------------------------------
// Events & Input
//-----------------------------------------------------------------------------
void CNPCModelpackMenuPanel::OnScrollBarSliderMoved()
{
	m_nScrollOffset = MAX(0, m_pRowScrollBar->GetValue());
	UpdateVisibleRows();
}

void CNPCModelpackMenuPanel::OnMouseWheeled(int delta)
{
	if (IsAnyDropdownMenuVisible())
		return;

	int mx, my;
	vgui::input()->GetCursorPos(mx, my);
	int vx, vy, vw, vh;
	m_pViewport->GetBounds(vx, vy, vw, vh);
	ScreenToLocal(mx, my);

	if (mx >= vx && mx <= vx + vw && my >= vy && my <= vy + vh)
	{
		m_pViewport->ZoomBy(-delta * 8.0f);
		return;
	}

	int nMaxScroll = MAX(0, m_vecFilteredItems.Count() - VISIBLE_LIST_ROWS);
	m_nScrollOffset = clamp(m_nScrollOffset - (delta > 0 ? 1 : -1), 0, nMaxScroll);
	m_pRowScrollBar->SetValue(m_nScrollOffset);
	UpdateVisibleRows();
}

void CNPCModelpackMenuPanel::OnKeyCodePressed(vgui::KeyCode code)
{
	vgui::VPANEL hFocus = vgui::input()->GetFocus();
	bool bTyping = (hFocus == m_pSearchEntry->GetVPanel() || hFocus == m_pWpnSkinEntry->GetVPanel());

	if (code == KEY_ESCAPE || code == KEY_XBUTTON_B)
	{
		if (IsAnyDropdownMenuVisible())
		{
			CloseAllDropdowns();
			return;
		}
		CloseMenu();
		return;
	}

	if (code == KEY_XBUTTON_LEFT_SHOULDER || (!bTyping && code == KEY_Q))
	{
		PlayHoverSound();
		SwitchTab((m_nActiveTab + 2) % 3);
		return;
	}

	if (code == KEY_XBUTTON_RIGHT_SHOULDER || (!bTyping && code == KEY_E))
	{
		PlayHoverSound();
		SwitchTab((m_nActiveTab + 1) % 3);
		return;
	}

	if (code == KEY_UP || code == KEY_XBUTTON_UP)
	{
		if (m_vecFilteredItems.Count() > 0)
		{
			PlayHoverSound();
			SelectBrowserIndex(MAX(0, m_nSelectedRow - 1));
		}
		return;
	}

	if (code == KEY_DOWN || code == KEY_XBUTTON_DOWN)
	{
		if (m_vecFilteredItems.Count() > 0)
		{
			PlayHoverSound();
			SelectBrowserIndex(MIN(m_vecFilteredItems.Count() - 1, m_nSelectedRow + 1));
		}
		return;
	}

	if (!bTyping && code == KEY_C)
	{
		PlayClickSound();
		CopyCurrentModelPathToClipboard();
		return;
	}

	if (code == KEY_XBUTTON_A || (!bTyping && code == KEY_SPACE))
	{
		if (m_nActiveTab != TAB_MODEL_VIEWER && m_vecFilteredItems.IsValidIndex(m_nSelectedRow))
		{
			const char* pszId = m_vecFilteredItems[m_nSelectedRow].szId;
			bool bNow = !NPCModelpackSystem()->IsPinned(pszId);
			NPCModelpackSystem()->SetPinned(pszId, bNow);
			PlayClickSound();
			RefreshAllData(pszId);
		}
		else if (m_nActiveTab == TAB_MODEL_VIEWER)
		{
			PlayClickSound();
			CopyCurrentModelPathToClipboard();
		}
		return;
	}

	BaseClass::OnKeyCodePressed(code);
}

void CNPCModelpackMenuPanel::OnTextChanged(KeyValues* pData)
{
	if (m_bUpdatingUI)
		return;

	vgui::Panel* pSender = pData ? reinterpret_cast<vgui::Panel*>(pData->GetPtr("panel")) : NULL;
	if (!pSender)
		return;

	if (pSender == m_pSearchEntry)
	{
		RebuildCatalogRows();
		UpdateVisibleRows();
		return;
	}
	else if (pSender == m_pCategoryCombo)
	{
		int curCat = m_pCategoryCombo->GetActiveItem();
		if (curCat != m_nLastCategoryCombo)
		{
			m_nLastCategoryCombo = curCat;
			RebuildCatalogRows();
			if (m_vecFilteredItems.Count() > 0)
				SelectBrowserIndex(0);
			else
			{
				UpdateVisibleRows();
				RefreshInspectorForSelection();
			}
		}
		return;
	}
	else if (pSender == m_pPackCombo)
	{
		int curPack = m_pPackCombo->GetActiveItem();
		if (curPack != m_nLastPackCombo)
		{
			m_nLastPackCombo = curPack;
			if (m_nActiveTab != TAB_MODEL_VIEWER && m_vecFilteredItems.IsValidIndex(m_nSelectedRow))
			{
				const ModelpackDef_t* pPack = NPCModelpackSystem()->GetModelpack(curPack);
				if (pPack)
				{
					const char* pszTarget = m_vecFilteredItems[m_nSelectedRow].szId;
					NPCModelpackSystem()->SetActivePackId(pszTarget, pPack->szId);
					UpdateVisibleRows();
					RefreshWeaponSkinUI();
					RefreshViewportFromInspector();
					SyncCommandToServer("npc_modelpacks_apply_live\n");
					SetStatusText("Active pack for '%s' set to '%s'.", pszTarget, pPack->szId);
				}
			}
		}
		return;
	}
	else if (pSender == m_pTypePresetCombo)
	{
		int curPreset = m_pTypePresetCombo->GetActiveItem();
		if (curPreset != m_nLastTypePresetCombo)
		{
			m_nLastTypePresetCombo = curPreset;
			m_szInspectedPresetType[0] = '\0';

			if (m_nActiveTab != TAB_MODEL_VIEWER && m_vecFilteredItems.IsValidIndex(m_nSelectedRow))
			{
				const MenuBrowserItem_t& sel = m_vecFilteredItems[m_nSelectedRow];
				if (!sel.bIsCustomType && curPreset > 0)
				{
					int matchIdx = 1;
					for (int i = 0; i < NPCModelpackSystem()->GetNPCTypeCount(); ++i)
					{
						const NPCTypeDef_t* pType = NPCModelpackSystem()->GetNPCType(i);
						if (pType && !Q_stricmp(pType->szBaseClass, sel.szBaseClass))
						{
							if (matchIdx == curPreset)
							{
								Q_strncpy(m_szInspectedPresetType, pType->szId, sizeof(m_szInspectedPresetType));
								break;
							}
							++matchIdx;
						}
					}
				}
				m_pEditTypeBtn->SetEnabled(sel.bIsCustomType || curPreset > 0);
				RefreshWeaponSkinUI();
				RefreshViewportFromInspector();
			}
		}
		return;
	}
	else if (pSender == m_pSkinSourceCombo)
	{
		int curSkinSrc = m_pSkinSourceCombo->GetActiveItem();
		if (curSkinSrc != m_nLastSkinSourceCombo)
		{
			m_nLastSkinSourceCombo = curSkinSrc;
			NPCModelpackSystem()->SetSkinSource((ModelpackSkinSource_t)clamp(curSkinSrc, 0, 3));
			RefreshViewportFromInspector();
			SyncCommandToServer("npc_modelpacks_apply_live\n");
			SetStatusText("Updated skin resolution priority.");
		}
		return;
	}
	else if (pSender == m_pWeaponCombo)
	{
		int curWpn = m_pWeaponCombo->GetActiveItem();
		if (curWpn != m_nLastWeaponCombo)
		{
			m_nLastWeaponCombo = curWpn;
			RefreshWeaponSkinUI();
			RefreshViewportFromInspector();
		}
		return;
	}
	else if (pSender == m_pSeqCombo)
	{
		int curSeq = m_pSeqCombo->GetActiveItem();
		if (curSeq != m_nLastSeqCombo)
		{
			m_nLastSeqCombo = curSeq;
			m_pViewport->SetSequence(curSeq);
		}
		return;
	}
	else if (pSender == m_pBGCombo)
	{
		int curBG = m_pBGCombo->GetActiveItem();
		if (curBG != m_nLastBGCombo)
		{
			m_nLastBGCombo = curBG;
			RefreshViewportBodygroupUI();
		}
		return;
	}
}

void CNPCModelpackMenuPanel::OnCommand(const char* command)
{
	if (!Q_stricmp(command, "close_menu"))
	{
		CloseMenu();
		return;
	}
	if (!Q_stricmp(command, "tab_pinned"))
	{
		PlayClickSound();
		SwitchTab(TAB_PINNED);
		return;
	}
	if (!Q_stricmp(command, "tab_all"))
	{
		PlayClickSound();
		SwitchTab(TAB_ALL_NPCS);
		return;
	}
	if (!Q_stricmp(command, "tab_models"))
	{
		PlayClickSound();
		SwitchTab(TAB_MODEL_VIEWER);
		return;
	}
	if (!Q_stricmp(command, "copy_model_path"))
	{
		PlayClickSound();
		CopyCurrentModelPathToClipboard();
		return;
	}
	if (!Q_stricmp(command, "apply_live"))
	{
		PlayClickSound();
		NPCModelpackSystem()->SaveUserSettings();
		SyncCommandToServer("npc_modelpacks_apply_live\n");
		SetStatusText("Saved cfg/modelpack_user_settings.txt and live-applied to active NPCs.");
		return;
	}
	if (!Q_stricmp(command, "export_fgd"))
	{
		PlayClickSound();
		if (NPCModelpackSystem()->ExportGeneratedFGDs())
			SetStatusText("Exported fgd/npc_types_generated_base.fgd & npc_types_generated.fgd (Reload FGD in Hammer).");
		else
			SetStatusText("Failed to export FGD files.");
		return;
	}
	if (!Q_stricmp(command, "reload_all"))
	{
		PlayClickSound();
		NPCModelpackSystem()->ReloadAll();
		SyncCommandToServer("npc_modelpacks_reload\n");
		m_bScannedGameModels = false;
		m_bScannedModModels = false;
		if (m_nActiveTab == TAB_MODEL_VIEWER)
		{
			PopulateFilterComboForActiveTab();
		}
		RefreshAllData(m_szSelectedTarget);
		if (m_nActiveTab != TAB_MODEL_VIEWER)
		{
			SetStatusText("Reloaded %d NPC types and %d modelpacks.",
				NPCModelpackSystem()->GetNPCTypeCount(), NPCModelpackSystem()->GetModelpackCount());
		}
		return;
	}

	// Row select / pin clicks
	if (!Q_strnicmp(command, "row_sel_", 8))
	{
		int visIdx = atoi(command + 8);
		PlayClickSound();
		SelectBrowserIndex(m_nScrollOffset + visIdx);
		return;
	}
	if (!Q_strnicmp(command, "row_pin_", 8))
	{
		int visIdx = atoi(command + 8);
		int dataIdx = m_nScrollOffset + visIdx;
		if (m_vecFilteredItems.IsValidIndex(dataIdx))
		{
			const char* pszId = m_vecFilteredItems[dataIdx].szId;
			bool bNewPin = !NPCModelpackSystem()->IsPinned(pszId);
			NPCModelpackSystem()->SetPinned(pszId, bNewPin);
			PlayClickSound();
			RefreshAllData(m_szSelectedTarget);
			SetStatusText("%s '%s'.", bNewPin ? "Pinned" : "Unpinned", pszId);
		}
		return;
	}

	// Viewport controls
	if (!Q_stricmp(command, "toggle_spin"))
	{
		PlayClickSound();
		bool bSpin = !m_pViewport->IsAutoRotate();
		m_pViewport->SetAutoRotate(bSpin);
		m_pAutoRotateBtn->SetText(bSpin ? "SPIN: ON" : "SPIN: OFF");
		return;
	}
	if (!Q_stricmp(command, "reset_cam"))
	{
		PlayClickSound();
		m_pViewport->ResetCamera();
		return;
	}
	if (!Q_stricmp(command, "skin_prev") || !Q_stricmp(command, "skin_next"))
	{
		PlayClickSound();
		int nCount = MAX(1, m_pViewport->GetSkinCount());
		int nNext = m_pViewport->GetSkin() + (!Q_stricmp(command, "skin_next") ? 1 : -1);
		if (nNext < 0) nNext = nCount - 1;
		if (nNext >= nCount) nNext = 0;
		m_pViewport->SetSkin(nNext);

		char szReadout[48];
		Q_snprintf(szReadout, sizeof(szReadout), "Skin %d/%d", m_pViewport->GetSkin(), nCount);
		m_pSkinValueLabel->SetText(szReadout);
		return;
	}
	if (!Q_stricmp(command, "bg_prev") || !Q_stricmp(command, "bg_next"))
	{
		PlayClickSound();
		int iGroup = m_pBGCombo->GetActiveItem();
		if (iGroup >= 0 && iGroup < m_pViewport->GetBodyGroupCount())
		{
			int nVals = MAX(1, m_pViewport->GetBodyGroupValueCount(iGroup));
			int nCur = m_pViewport->GetBodyGroupValue(iGroup);
			int nNext = nCur + (!Q_stricmp(command, "bg_next") ? 1 : -1);
			if (nNext < 0) nNext = nVals - 1;
			if (nNext >= nVals) nNext = 0;
			m_pViewport->SetBodyGroupValue(iGroup, nNext);
			RefreshViewportBodygroupUI();
		}
		return;
	}

	// Weapon skin toggle & rule editing
	if (!Q_stricmp(command, "toggle_wpn_skin"))
	{
		PlayClickSound();
		CUtlVector<WeaponCatalogEntry_t> vecWpns;
		NPCModelpackSystem()->CollectKnownWeapons(vecWpns);
		int iWpn = m_pWeaponCombo->GetActiveItem();
		if (vecWpns.IsValidIndex(iWpn))
		{
			bool bEnabled = m_pAllowWeaponSkinCheck->IsSelected();
			NPCModelpackSystem()->SetWeaponSkinEnabled(vecWpns[iWpn].szClassname, bEnabled);
			RefreshViewportFromInspector();
			SyncCommandToServer("npc_modelpacks_apply_live\n");
			SetStatusText("Weapon '%s' skin changing %s.",
				vecWpns[iWpn].szClassname, bEnabled ? "ENABLED" : "DISABLED");
		}
		return;
	}

	if (!Q_stricmp(command, "set_wpn_skin"))
	{
		PlayClickSound();
		if (m_vecFilteredItems.IsValidIndex(m_nSelectedRow))
		{
			const MenuBrowserItem_t& sel = m_vecFilteredItems[m_nSelectedRow];
			CUtlVector<WeaponCatalogEntry_t> vecWpns;
			NPCModelpackSystem()->CollectKnownWeapons(vecWpns);
			int iWpn = m_pWeaponCombo->GetActiveItem();
			if (vecWpns.IsValidIndex(iWpn))
			{
				char szSkinStr[32];
				m_pWpnSkinEntry->GetText(szSkinStr, sizeof(szSkinStr));
				int nSkinVal = atoi(szSkinStr);

				const char* pszTargetKey = sel.bIsCustomType ? sel.szId : (m_szInspectedPresetType[0] ? m_szInspectedPresetType : sel.szBaseClass);
				const char* pszPackId = NPCModelpackSystem()->GetActivePackId(pszTargetKey, sel.szBaseClass);

				const ModelpackDef_t* pPack = NPCModelpackSystem()->FindModelpack(pszPackId);
				ModelpackEntry_t entry;
				if (pPack)
				{
					if (const ModelpackEntry_t* pPrev = pPack->FindEntry(pszTargetKey))
						entry.CopyFrom(*pPrev);
				}
				Q_strncpy(entry.szTarget, pszTargetKey, sizeof(entry.szTarget));

				bool bUpdated = false;
				for (int r = 0; r < entry.vecWeaponSkins.Count(); ++r)
				{
					if (!Q_stricmp(entry.vecWeaponSkins[r].szWeaponClass, vecWpns[iWpn].szClassname))
					{
						if (nSkinVal < 0)
							entry.vecWeaponSkins.Remove(r);
						else
							entry.vecWeaponSkins[r].nSkin = nSkinVal;
						bUpdated = true;
						break;
					}
				}
				if (!bUpdated && nSkinVal >= 0)
				{
					WeaponSkinRule_t rule;
					Q_strncpy(rule.szWeaponClass, vecWpns[iWpn].szClassname, sizeof(rule.szWeaponClass));
					rule.nSkin = nSkinVal;
					entry.vecWeaponSkins.AddToTail(rule);
				}

				NPCModelpackSystem()->SetModelpackEntry(pszPackId, entry);
				if (nSkinVal >= 0 && !NPCModelpackSystem()->IsWeaponSkinEnabled(vecWpns[iWpn].szClassname))
				{
					NPCModelpackSystem()->SetWeaponSkinEnabled(vecWpns[iWpn].szClassname, true);
					m_pAllowWeaponSkinCheck->SetSelected(true);
				}

				RefreshViewportFromInspector();
				SyncCommandToServer("npc_modelpacks_reload\n");
				SetStatusText("Set %s skin=%d on '%s' in pack '%s'.",
					vecWpns[iWpn].szClassname, nSkinVal, pszTargetKey, pszPackId);
			}
		}
		return;
	}

	// Sub-dialogs
	if (!Q_stricmp(command, "new_pack"))
	{
		PlayClickSound();
		CloseAllDropdowns();
		const MenuBrowserItem_t* pSel = m_vecFilteredItems.IsValidIndex(m_nSelectedRow) ? &m_vecFilteredItems[m_nSelectedRow] : NULL;
		const char* pszTarget = (pSel && !pSel->bIsModelFile && pSel->szId[0]) ? pSel->szId : "npc_combine_s";
		m_pPackEditorDialog->OpenNewPack(pszTarget, m_pViewport->GetModelPath());
		return;
	}
	if (!Q_stricmp(command, "edit_pack"))
	{
		PlayClickSound();
		CloseAllDropdowns();
		if (m_nActiveTab != TAB_MODEL_VIEWER && m_vecFilteredItems.IsValidIndex(m_nSelectedRow))
		{
			const MenuBrowserItem_t& sel = m_vecFilteredItems[m_nSelectedRow];
			const char* pszPackId = NPCModelpackSystem()->GetActivePackId(sel.szId, sel.szBaseClass);
			m_pPackEditorDialog->OpenEditEntry(pszPackId, sel.szId);
		}
		return;
	}
	if (!Q_stricmp(command, "new_type"))
	{
		PlayClickSound();
		CloseAllDropdowns();
		const MenuBrowserItem_t* pSel = m_vecFilteredItems.IsValidIndex(m_nSelectedRow) ? &m_vecFilteredItems[m_nSelectedRow] : NULL;
		const char* pszBase = (pSel && pSel->szBaseClass[0]) ? pSel->szBaseClass : "npc_combine_s";
		m_pTypeEditorDialog->OpenCreate(pszBase, m_pViewport->GetModelPath());
		return;
	}
	if (!Q_stricmp(command, "edit_type"))
	{
		PlayClickSound();
		CloseAllDropdowns();
		const char* pszEditId = NULL;
		if (m_vecFilteredItems.IsValidIndex(m_nSelectedRow) && m_vecFilteredItems[m_nSelectedRow].bIsCustomType)
			pszEditId = m_vecFilteredItems[m_nSelectedRow].szId;
		else if (m_szInspectedPresetType[0])
			pszEditId = m_szInspectedPresetType;

		if (const NPCTypeDef_t* pType = pszEditId ? NPCModelpackSystem()->FindNPCType(pszEditId) : NULL)
			m_pTypeEditorDialog->OpenEdit(pType);
		return;
	}

	BaseClass::OnCommand(command);
}

//-----------------------------------------------------------------------------
// Singleton UI Launcher & Console Command
//-----------------------------------------------------------------------------
static CNPCModelpackMenuPanel* g_pNPCModelpackMenuPanel = NULL;

void NPCModelpack_ShowMenu()
{
	vgui::VPANEL hParent = vgui::surface() ? vgui::surface()->GetEmbeddedPanel() : NULL;
	if (!hParent && enginevgui)
		hParent = enginevgui->GetPanel(PANEL_ROOT);
	if (!hParent && enginevgui)
		hParent = enginevgui->GetPanel(PANEL_TOOLS);
	if (!hParent && enginevgui)
		hParent = enginevgui->GetPanel(PANEL_GAMEUIDLL);
	if (!hParent)
		return;

	if (!g_pNPCModelpackMenuPanel)
	{
		g_pNPCModelpackMenuPanel = new CNPCModelpackMenuPanel(NULL);
		g_pNPCModelpackMenuPanel->SetParent(hParent);
	}
	else if (g_pNPCModelpackMenuPanel->GetVParent() != hParent)
	{
		g_pNPCModelpackMenuPanel->SetParent(hParent);
	}

	g_pNPCModelpackMenuPanel->OpenMenu();
}

CON_COMMAND(npc_modelpack_menu, "Opens the GamepadUI-styled NPC Modelpack & NPC Type workbench menu.")
{
	NPCModelpack_ShowMenu();
}

CON_COMMAND(open_npc_modelpack_menu, "Opens the GamepadUI-styled NPC Modelpack & NPC Type workbench menu.")
{
	NPCModelpack_ShowMenu();
}

CON_COMMAND(OpenNPCModelpackMenu, "Opens the GamepadUI-styled NPC Modelpack & NPC Type workbench menu.")
{
	NPCModelpack_ShowMenu();
}

