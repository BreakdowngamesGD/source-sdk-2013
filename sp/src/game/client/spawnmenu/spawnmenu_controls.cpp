//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Custom dark-slate GMod 13+ style VGUI controls for the Spawnmenu.
//
//=============================================================================//

#include "cbase.h"
#include "spawnmenu_controls.h"

#include <vgui/ISurface.h>
#include <vgui/IInput.h>
#include <vgui/ISystem.h>
#include <vgui/IScheme.h>
#include <vgui/ILocalize.h>
#include <vgui/KeyCode.h>
#include "tier1/KeyValues.h"
#include "tier1/strtools.h"
#include "filesystem.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

static void StyleScrollBarDark(vgui::ScrollBar* pScrollBar)
{
	if (!pScrollBar)
		return;

	pScrollBar->SetPaintBorderEnabled(false);
	pScrollBar->SetPaintBackgroundEnabled(true);
	pScrollBar->SetBgColor(Color(20, 22, 26, 255));
	pScrollBar->SetFgColor(Color(72, 78, 92, 255));

	for (int i = 0; i < 2; ++i)
	{
		vgui::Button* pBtn = pScrollBar->GetButton(i);
		if (pBtn)
		{
			pBtn->SetDefaultColor(SpawnMenuColors::TextMuted(), Color(28, 30, 36, 255));
			pBtn->SetArmedColor(SpawnMenuColors::TextPrimary(), Color(44, 48, 56, 255));
			pBtn->SetDepressedColor(SpawnMenuColors::TextPrimary(), SpawnMenuColors::AccentBlue());
			pBtn->SetButtonBorderEnabled(false);
			pBtn->SetBorder(NULL);
		}
	}
}

//=============================================================================
// CSpawnTabButton
//=============================================================================
CSpawnTabButton::CSpawnTabButton(vgui::Panel* parent, const char* panelName, const char* text, int nTabIndex)
	: BaseClass(parent, panelName, text),
	m_nTabIndex(nTabIndex),
	m_bActiveTab(false),
	m_hFont(vgui::INVALID_FONT)
{
	SetShouldPaint(true);
	SetButtonBorderEnabled(false);
	SetContentAlignment(Label::a_center);
	SetCursor(vgui::dc_arrow);
	SetMouseInputEnabled(true);
}

void CSpawnTabButton::SetActiveTab(bool bActive)
{
	m_bActiveTab = bActive;
	SetSelected(bActive);
	Repaint();
}

void CSpawnTabButton::ApplySchemeSettings(vgui::IScheme* pScheme)
{
	BaseClass::ApplySchemeSettings(pScheme);

	SetBorder(NULL);
	SetDefaultBorder(NULL);
	SetDepressedBorder(NULL);
	SetKeyFocusBorder(NULL);
	SetButtonBorderEnabled(false);

	m_hFont = pScheme->GetFont("Default", false);
	if (m_hFont == vgui::INVALID_FONT)
		m_hFont = pScheme->GetFont("Default");

	SetFont(m_hFont);
	SetDefaultColor(SpawnMenuColors::TextMuted(), SpawnMenuColors::PanelBg());
	SetArmedColor(SpawnMenuColors::TextPrimary(), SpawnMenuColors::CardHoverBg());
	SetSelectedColor(SpawnMenuColors::TextPrimary(), Color(38, 43, 52, 255));
	SetDepressedColor(SpawnMenuColors::TextPrimary(), SpawnMenuColors::AccentBlue());
}

void CSpawnTabButton::PaintBackground()
{
	int w, t;
	GetSize(w, t);

	Color bg = SpawnMenuColors::HeaderBg();
	if (m_bActiveTab)
		bg = Color(34, 38, 46, 255);
	else if (IsDepressed())
		bg = SpawnMenuColors::CardDepressedBg();
	else if (IsArmed())
		bg = SpawnMenuColors::CardHoverBg();

	vgui::surface()->DrawSetColor(bg);
	vgui::surface()->DrawFilledRect(0, 0, w, t);

	// Active tab top/bottom blue highlight bar
	if (m_bActiveTab)
	{
		vgui::surface()->DrawSetColor(SpawnMenuColors::AccentBlue());
		vgui::surface()->DrawFilledRect(0, 0, w, 3);
		vgui::surface()->DrawFilledRect(0, t - 2, w, t);
	}
	else
	{
		vgui::surface()->DrawSetColor(SpawnMenuColors::BorderIdle());
		vgui::surface()->DrawLine(w - 1, 4, w - 1, t - 4);
	}
}

void CSpawnTabButton::Paint()
{
	PaintBackground();

	int w, t;
	GetSize(w, t);

	wchar_t wszText[128];
	GetText(wszText, sizeof(wszText));
	if (wszText[0])
	{
		vgui::HFont font = GetFont();
		int textW = 0, textT = 0;
		vgui::surface()->GetTextSize(font, wszText, textW, textT);

		Color fg = m_bActiveTab ? SpawnMenuColors::TextPrimary()
			: (IsArmed() ? SpawnMenuColors::TextPrimary() : SpawnMenuColors::TextMuted());

		vgui::surface()->DrawSetTextFont(font);
		vgui::surface()->DrawSetTextColor(fg);
		vgui::surface()->DrawSetTextPos((w - textW) / 2, (t - textT) / 2);
		vgui::surface()->DrawPrintText(wszText, wcslen(wszText));
	}
}

void CSpawnTabButton::OnMousePressed(vgui::MouseCode code)
{
	if (code == MOUSE_LEFT)
	{
		DoClick();
		return;
	}
	BaseClass::OnMousePressed(code);
}

//=============================================================================
// CSpawnDarkTextEntry
//=============================================================================
CSpawnDarkTextEntry::CSpawnDarkTextEntry(vgui::Panel* parent, const char* panelName, const char* pszPlaceholder)
	: BaseClass(parent, panelName),
	m_hPlaceholderFont(vgui::INVALID_FONT)
{
	V_strncpy(m_szPlaceholder, pszPlaceholder ? pszPlaceholder : "", sizeof(m_szPlaceholder));
}

void CSpawnDarkTextEntry::ApplySchemeSettings(vgui::IScheme* pScheme)
{
	BaseClass::ApplySchemeSettings(pScheme);

	SetBorder(NULL);
	SetPaintBorderEnabled(false);

	m_hPlaceholderFont = pScheme->GetFont("Default", false);
	SetFont(m_hPlaceholderFont);

	SetBgColor(SpawnMenuColors::InputBg());
	SetFgColor(SpawnMenuColors::TextPrimary());
	SetSelectionBgColor(SpawnMenuColors::AccentBlue());
	SetSelectionTextColor(Color(255, 255, 255, 255));
	SetSelectionUnfocusedBgColor(Color(43, 114, 214, 140));
}

void CSpawnDarkTextEntry::PaintBackground()
{
	int w, t;
	GetSize(w, t);

	vgui::surface()->DrawSetColor(SpawnMenuColors::InputBg());
	vgui::surface()->DrawFilledRect(0, 0, w, t);

	bool bFocused = (vgui::input()->GetFocus() == GetVPanel());
	vgui::surface()->DrawSetColor(bFocused ? SpawnMenuColors::AccentBlue() : SpawnMenuColors::BorderIdle());
	vgui::surface()->DrawOutlinedRect(0, 0, w, t);

	if (GetTextLength() == 0 && m_szPlaceholder[0] && !bFocused)
	{
		wchar_t wszHint[128];
		g_pVGuiLocalize->ConvertANSIToUnicode(m_szPlaceholder, wszHint, sizeof(wszHint));

		vgui::HFont font = m_hPlaceholderFont;
		int textW = 0, textT = 0;
		vgui::surface()->GetTextSize(font, wszHint, textW, textT);

		vgui::surface()->DrawSetTextFont(font);
		vgui::surface()->DrawSetTextColor(SpawnMenuColors::TextMuted());
		vgui::surface()->DrawSetTextPos(8, (t - textT) / 2);
		vgui::surface()->DrawPrintText(wszHint, wcslen(wszHint));
	}
}

//=============================================================================
// CSpawnDarkTreeView
//=============================================================================
CSpawnDarkTreeView::CSpawnDarkTreeView(vgui::Panel* parent, const char* panelName)
	: BaseClass(parent, panelName)
{
	EnableExpandTreeOnLeftClick(true);
}

void CSpawnDarkTreeView::ApplySchemeSettings(vgui::IScheme* pScheme)
{
	BaseClass::ApplySchemeSettings(pScheme);

	SetBorder(NULL);
	SetPaintBorderEnabled(false);
	SetBgColor(SpawnMenuColors::SidebarBg());
	SetFgColor(SpawnMenuColors::TextPrimary());
	SetFont(pScheme->GetFont("Default", false));
}

void CSpawnDarkTreeView::PaintBackground()
{
	int w, t;
	GetSize(w, t);

	vgui::surface()->DrawSetColor(SpawnMenuColors::SidebarBg());
	vgui::surface()->DrawFilledRect(0, 0, w, t);

	vgui::surface()->DrawSetColor(SpawnMenuColors::BorderIdle());
	vgui::surface()->DrawOutlinedRect(0, 0, w, t);
}

void CSpawnDarkTreeView::ApplyDarkNodeColors(int itemIndex)
{
	if (!IsItemIDValid(itemIndex))
		return;

	SetItemFgColor(itemIndex, SpawnMenuColors::TextPrimary());
	SetItemBgColor(itemIndex, SpawnMenuColors::SidebarBg());
	SetItemSelectionTextColor(itemIndex, Color(255, 255, 255, 255));
	SetItemSelectionBgColor(itemIndex, SpawnMenuColors::AccentBlue());
	SetItemSelectionUnfocusedBgColor(itemIndex, Color(43, 114, 214, 150));
}

//=============================================================================
// CSpawnIconButton
//=============================================================================
CSpawnIconButton::CSpawnIconButton(vgui::Panel* parent, const char* panelName)
	: BaseClass(parent, panelName, ""),
	m_nTextureID(-1),
	m_bHasTexture(false),
	m_bBakingQueued(false),
	m_hCaptionFont(vgui::INVALID_FONT),
	m_hBadgeFont(vgui::INVALID_FONT)
{
	SetShouldPaint(true);
	SetButtonBorderEnabled(false);
	SetCursor(vgui::dc_arrow);
	SetMouseInputEnabled(true);
}

CSpawnIconButton::~CSpawnIconButton()
{
	SpawnIconBaker().UnregisterListener(this);

	if (m_nTextureID != -1 && vgui::surface() && vgui::surface()->IsTextureIDValid(m_nTextureID))
	{
		vgui::surface()->DeleteTextureByID(m_nTextureID);
		m_nTextureID = -1;
	}
}

void CSpawnIconButton::ApplySchemeSettings(vgui::IScheme* pScheme)
{
	BaseClass::ApplySchemeSettings(pScheme);

	SetBorder(NULL);
	SetDefaultBorder(NULL);
	SetDepressedBorder(NULL);
	SetKeyFocusBorder(NULL);
	SetButtonBorderEnabled(false);

	m_hCaptionFont = pScheme->GetFont("DefaultSmall", false);
	if (m_hCaptionFont == vgui::INVALID_FONT)
		m_hCaptionFont = pScheme->GetFont("Default", false);

	m_hBadgeFont = pScheme->GetFont("DefaultVerySmall", false);
	if (m_hBadgeFont == vgui::INVALID_FONT)
		m_hBadgeFont = m_hCaptionFont;
}

void CSpawnIconButton::SetSpawnItem(const SpawnItem_t& item, vgui::Panel* pSpawnTarget)
{
	m_Item = item;
	m_hSpawnTarget = pSpawnTarget;
	m_bHasTexture = false;
	m_bBakingQueued = false;

	KeyValues* pMsg = new KeyValues("SpawnItemClicked");
	pMsg->SetInt("itemType", (int)m_Item.eType);
	pMsg->SetString("classname", m_Item.szClassName);
	pMsg->SetString("model", m_Item.szModelPath);
	pMsg->SetString("weapon", m_Item.szWeaponOverride);
	pMsg->SetString("vehicle", m_Item.szVehicleScript);
	SetCommand(pMsg);
	if (pSpawnTarget)
	{
		AddActionSignalTarget(pSpawnTarget);
	}

	RefreshIconTexture(false);
}

void CSpawnIconButton::RefreshIconTexture(bool bForceReload)
{
	m_bHasTexture = false;
	m_bBakingQueued = false;

	if (!m_Item.szModelPath[0])
		return;

	if (!bForceReload && SpawnIconBaker().HasCachedIcon(m_Item.szModelPath))
	{
		char szMatName[MAX_PATH];
		CSpawnIconBaker::GetMaterialNameForModel(m_Item.szModelPath, szMatName, sizeof(szMatName));

		if (m_nTextureID == -1 || !vgui::surface()->IsTextureIDValid(m_nTextureID))
		{
			m_nTextureID = vgui::surface()->CreateNewTextureID(false);
		}

		vgui::surface()->DrawSetTextureFile(m_nTextureID, szMatName, true, false);
		m_bHasTexture = true;
		Repaint();
	}
	else
	{
		m_bBakingQueued = true;
		SpawnIconBaker().RequestIconBake(m_Item.szModelPath, this, bForceReload);
	}
}

void CSpawnIconButton::RequestRerender()
{
	if (!m_Item.szModelPath[0])
		return;

	RefreshIconTexture(true);
	Repaint();
}

void CSpawnIconButton::OnSpawnIconBaked(const char* pszModelPath, const char* pszMaterialName, bool bSuccess)
{
	// Empty path broadcast signals gm_rebuild_spawnicons global re-bake
	if ((!pszModelPath || !pszModelPath[0]))
	{
		if (m_Item.szModelPath[0])
		{
			RefreshIconTexture(true);
		}
		return;
	}

	if (!m_Item.szModelPath[0])
		return;

	char szNormSelf[MAX_PATH];
	V_strncpy(szNormSelf, m_Item.szModelPath, sizeof(szNormSelf));
	V_FixSlashes(szNormSelf, '/');

	if (Q_stricmp(szNormSelf, pszModelPath) != 0)
		return;

	m_bBakingQueued = false;

	if (bSuccess && pszMaterialName && pszMaterialName[0])
	{
		if (m_nTextureID == -1 || !vgui::surface()->IsTextureIDValid(m_nTextureID))
		{
			m_nTextureID = vgui::surface()->CreateNewTextureID(false);
		}

		vgui::surface()->DrawSetTextureFile(m_nTextureID, pszMaterialName, true, true);
		m_bHasTexture = true;
	}

	Repaint();
}

const char* CSpawnIconButton::GetTypeBadgeText() const
{
	switch (m_Item.eType)
	{
	case SPAWN_ITEM_WEAPON:		return "SWEP";
	case SPAWN_ITEM_ENTITY:		return "ENT";
	case SPAWN_ITEM_NPC:		return "NPC";
	case SPAWN_ITEM_VEHICLE:	return "VEH";
	case SPAWN_ITEM_PROP:
	default:					return "MDL";
	}
}

void CSpawnIconButton::PaintBackground()
{
	int w, t;
	GetSize(w, t);

	Color bg = SpawnMenuColors::CardBg();
	if (IsDepressed())
		bg = SpawnMenuColors::CardDepressedBg();
	else if (IsArmed())
		bg = SpawnMenuColors::CardHoverBg();

	vgui::surface()->DrawSetColor(bg);
	vgui::surface()->DrawFilledRect(0, 0, w, t);
}

void CSpawnIconButton::Paint()
{
	PaintBackground();

	int w, t;
	GetSize(w, t);

	const int footerH = 18;
	const int inset = 4;

	if (m_bHasTexture && m_nTextureID != -1)
	{
		vgui::surface()->DrawSetColor(255, 255, 255, 255);
		vgui::surface()->DrawSetTexture(m_nTextureID);
		vgui::surface()->DrawTexturedRect(inset, inset, w - inset, t - inset);
	}
	else
	{
		// Clean wireframe cube placeholder while queued or for class-only discovered items
		int cx = w / 2;
		int cy = (t - footerH) / 2;
		int box = MAX(12, MIN(w, t) / 4);

		Color wireCol = m_bBakingQueued ? SpawnMenuColors::AccentBlue() : SpawnMenuColors::TextMuted();
		vgui::surface()->DrawSetColor(wireCol);
		vgui::surface()->DrawOutlinedRect(cx - box, cy - box, cx + box, cy + box);
		vgui::surface()->DrawLine(cx - box, cy - box, cx - box / 2, cy - box - box / 3);
		vgui::surface()->DrawLine(cx + box, cy - box, cx + box + box / 2, cy - box - box / 3);
		vgui::surface()->DrawLine(cx - box / 2, cy - box - box / 3, cx + box + box / 2, cy - box - box / 3);

		if (m_bBakingQueued)
		{
			const wchar_t* pStatus = L"QUEUED";
			int sw = 0, st = 0;
			vgui::surface()->GetTextSize(m_hBadgeFont, pStatus, sw, st);
			vgui::surface()->DrawSetTextFont(m_hBadgeFont);
			vgui::surface()->DrawSetTextColor(SpawnMenuColors::AccentBlue());
			vgui::surface()->DrawSetTextPos((w - sw) / 2, cy + box + 2);
			vgui::surface()->DrawPrintText(pStatus, wcslen(pStatus));
		}
	}

	// Small top-left type tag badge for non-prop categories or dynamically discovered classes
	if (m_Item.eType != SPAWN_ITEM_PROP || m_Item.bDiscoveredDynamically)
	{
		const char* pszBadge = GetTypeBadgeText();
		wchar_t wszBadge[16];
		g_pVGuiLocalize->ConvertANSIToUnicode(pszBadge, wszBadge, sizeof(wszBadge));

		int bw = 0, bt = 0;
		vgui::surface()->GetTextSize(m_hBadgeFont, wszBadge, bw, bt);

		vgui::surface()->DrawSetColor(16, 18, 22, 200);
		vgui::surface()->DrawFilledRect(3, 3, bw + 9, bt + 5);

		vgui::surface()->DrawSetTextFont(m_hBadgeFont);
		vgui::surface()->DrawSetTextColor(m_Item.bDiscoveredDynamically ? SpawnMenuColors::AccentBlue() : SpawnMenuColors::TextMuted());
		vgui::surface()->DrawSetTextPos(6, 4);
		vgui::surface()->DrawPrintText(wszBadge, wcslen(wszBadge));
	}

	// Compact bottom label strip
	vgui::surface()->DrawSetColor(SpawnMenuColors::FooterOverlay());
	vgui::surface()->DrawFilledRect(1, t - footerH, w - 1, t - 1);

	const char* pszLabel = m_Item.szDisplayName[0] ? m_Item.szDisplayName : m_Item.szClassName;
	wchar_t wszLabel[128];
	g_pVGuiLocalize->ConvertANSIToUnicode(pszLabel, wszLabel, sizeof(wszLabel));

	int textW = 0, textT = 0;
	vgui::surface()->GetTextSize(m_hCaptionFont, wszLabel, textW, textT);

	int maxTextW = w - 8;
	if (textW > maxTextW)
	{
		// Trim to fit tile cleanly
		int nLen = wcslen(wszLabel);
		while (nLen > 3 && textW > maxTextW)
		{
			--nLen;
			wszLabel[nLen - 2] = L'.';
			wszLabel[nLen - 1] = L'.';
			wszLabel[nLen] = L'\0';
			vgui::surface()->GetTextSize(m_hCaptionFont, wszLabel, textW, textT);
		}
	}

	vgui::surface()->DrawSetTextFont(m_hCaptionFont);
	vgui::surface()->DrawSetTextColor(SpawnMenuColors::TextPrimary());
	vgui::surface()->DrawSetTextPos(MAX(4, (w - textW) / 2), t - footerH + (footerH - textT) / 2);
	vgui::surface()->DrawPrintText(wszLabel, wcslen(wszLabel));

	// Crisp 1px border (#2B72D6 when armed, #343842 idle)
	Color borderCol = (IsArmed() || IsDepressed()) ? SpawnMenuColors::AccentBlue() : SpawnMenuColors::BorderIdle();
	vgui::surface()->DrawSetColor(borderCol);
	vgui::surface()->DrawOutlinedRect(0, 0, w, t);
}

void CSpawnIconButton::OnMousePressed(vgui::MouseCode code)
{
	if (code == MOUSE_LEFT || code == MOUSE_RIGHT)
	{
		BaseClass::OnMousePressed(code);
		return;
	}
	BaseClass::OnMousePressed(code);
}

void CSpawnIconButton::OnMouseReleased(vgui::MouseCode code)
{
	if (code == MOUSE_LEFT)
	{
		SetSelected(false);
		SetArmed(false);

		KeyValues* pCmd = GetCommand();
		if (pCmd && m_hSpawnTarget.Get())
		{
			PostMessage(m_hSpawnTarget.Get(), pCmd->MakeCopy());
		}
		FireActionSignal();
		return;
	}
	else if (code == MOUSE_RIGHT)
	{
		SetArmed(false);
		OpenContextMenu();
		return;
	}

	BaseClass::OnMouseReleased(code);
}

void CSpawnIconButton::OpenContextMenu()
{
	vgui::Menu* pMenu = new vgui::Menu(this, "SpawnIconContextMenu");
	pMenu->SetBgColor(SpawnMenuColors::PanelBg());
	pMenu->SetFgColor(SpawnMenuColors::TextPrimary());
	pMenu->SetMenuItemHeight(22);
	pMenu->SetMinimumWidth(190);

	pMenu->AddMenuItem("Spawn", "ctx_spawn", this);

	if (m_Item.szModelPath[0])
	{
		pMenu->AddMenuItem("Copy Model Path to Clipboard", "ctx_copy", this);
		pMenu->AddSeparator();
		pMenu->AddMenuItem("Re-render Icon", "ctx_rerender", this);
	}
	else if (m_Item.szClassName[0])
	{
		pMenu->AddMenuItem("Copy Classname to Clipboard", "ctx_copy", this);
	}

	vgui::Menu::PlaceContextMenu(this, pMenu);
}

void CSpawnIconButton::OnCommand(const char* command)
{
	if (Q_stricmp(command, "ctx_spawn") == 0)
	{
		DoClick();
		return;
	}
	else if (Q_stricmp(command, "ctx_copy") == 0)
	{
		const char* pszToCopy = m_Item.szModelPath[0] ? m_Item.szModelPath : m_Item.szClassName;
		if (pszToCopy && pszToCopy[0])
		{
			vgui::system()->SetClipboardText(pszToCopy, Q_strlen(pszToCopy));
		}
		return;
	}
	else if (Q_stricmp(command, "ctx_rerender") == 0)
	{
		RequestRerender();
		return;
	}

	BaseClass::OnCommand(command);
}

//=============================================================================
// CSpawnIconGrid
//=============================================================================
CSpawnIconGrid::CSpawnIconGrid(vgui::Panel* parent, const char* panelName)
	: BaseClass(parent, panelName),
	m_nTileSize(96),
	m_nPadding(6),
	m_nScrollOffset(0),
	m_nContentHeight(0)
{
	m_pViewport = new vgui::Panel(this, "GridViewport");
	m_pViewport->SetPaintBackgroundEnabled(false);
	m_pViewport->SetPaintBorderEnabled(false);

	m_pScrollBar = new vgui::ScrollBar(this, "GridScrollBar", true);
	m_pScrollBar->AddActionSignalTarget(this);
	m_pScrollBar->SetAutohideButtons(false);
}

CSpawnIconGrid::~CSpawnIconGrid()
{
	ClearItems();
}

void CSpawnIconGrid::ApplySchemeSettings(vgui::IScheme* pScheme)
{
	BaseClass::ApplySchemeSettings(pScheme);

	SetBorder(NULL);
	SetPaintBorderEnabled(false);
	StyleScrollBarDark(m_pScrollBar);
}

void CSpawnIconGrid::ClearItems()
{
	for (int i = 0; i < m_Buttons.Count(); ++i)
	{
		if (m_Buttons[i])
		{
			m_Buttons[i]->MarkForDeletion();
		}
	}
	m_Buttons.Purge();
	m_nScrollOffset = 0;
	m_nContentHeight = 0;

	if (m_pScrollBar)
	{
		m_pScrollBar->SetValue(0);
		m_pScrollBar->SetRange(0, 0);
		m_pScrollBar->SetRangeWindow(100);
	}

	InvalidateLayout();
}

void CSpawnIconGrid::AddItem(const SpawnItem_t& item, vgui::Panel* pSpawnTarget)
{
	CSpawnIconButton* pBtn = new CSpawnIconButton(m_pViewport, "SpawnIconTile");
	pBtn->SetSpawnItem(item, pSpawnTarget);
	m_Buttons.AddToTail(pBtn);
}

void CSpawnIconGrid::ResetScroll()
{
	m_nScrollOffset = 0;
	if (m_pScrollBar)
	{
		m_pScrollBar->SetValue(0);
	}
	InvalidateLayout();
}

void CSpawnIconGrid::SetTileSize(int nSize)
{
	m_nTileSize = clamp(nSize, 48, 160);
	InvalidateLayout();
}

void CSpawnIconGrid::SetTilePadding(int nPadding)
{
	m_nPadding = clamp(nPadding, 2, 24);
	InvalidateLayout();
}

void CSpawnIconGrid::OnSizeChanged(int wide, int tall)
{
	BaseClass::OnSizeChanged(wide, tall);
	InvalidateLayout();
}

void CSpawnIconGrid::PerformLayout()
{
	BaseClass::PerformLayout();

	int w, t;
	GetSize(w, t);

	const int scrollW = 16;
	m_pViewport->SetBounds(0, 0, MAX(0, w - scrollW), t);
	m_pScrollBar->SetBounds(MAX(0, w - scrollW), 0, scrollW, t);

	int availW = MAX(1, w - scrollW);
	int step = m_nTileSize + m_nPadding;
	int nCols = MAX(1, (availW - m_nPadding) / step);

	int nCount = m_Buttons.Count();
	int nRows = (nCount > 0) ? ((nCount + nCols - 1) / nCols) : 0;
	m_nContentHeight = nRows * step + m_nPadding;

	int nMaxScroll = MAX(0, m_nContentHeight - t);
	m_nScrollOffset = clamp(m_nScrollOffset, 0, nMaxScroll);

	m_pScrollBar->SetRange(0, m_nContentHeight);
	m_pScrollBar->SetRangeWindow(t);
	m_pScrollBar->SetButtonPressedScrollValue(step);
	m_pScrollBar->SetValue(m_nScrollOffset);

	for (int i = 0; i < nCount; ++i)
	{
		int col = i % nCols;
		int row = i / nCols;

		int x = m_nPadding + col * step;
		int y = m_nPadding + row * step - m_nScrollOffset;

		m_Buttons[i]->SetBounds(x, y, m_nTileSize, m_nTileSize);
		m_Buttons[i]->SetVisible((y + m_nTileSize >= 0) && (y <= t));
	}
}

void CSpawnIconGrid::PaintBackground()
{
	int w, t;
	GetSize(w, t);

	vgui::surface()->DrawSetColor(SpawnMenuColors::PanelBg());
	vgui::surface()->DrawFilledRect(0, 0, w, t);

	vgui::surface()->DrawSetColor(SpawnMenuColors::BorderIdle());
	vgui::surface()->DrawOutlinedRect(0, 0, w, t);
}

void CSpawnIconGrid::OnMouseWheeled(int delta)
{
	int nTall = GetTall();
	int nMaxScroll = MAX(0, m_nContentHeight - nTall);
	if (nMaxScroll <= 0)
		return;

	m_nScrollOffset = clamp(m_nScrollOffset - delta * 48, 0, nMaxScroll);
	m_pScrollBar->SetValue(m_nScrollOffset);
	InvalidateLayout();
}

void CSpawnIconGrid::OnSliderMoved(int position)
{
	m_nScrollOffset = position;
	InvalidateLayout();
}

//=============================================================================
// CSpawnDarkSlider & CSpawnToolSlider
//=============================================================================
CSpawnDarkSlider::CSpawnDarkSlider(vgui::Panel* parent, const char* panelName)
	: BaseClass(parent, panelName)
{
	SetThumbWidth(10);
}

void CSpawnDarkSlider::ApplySchemeSettings(vgui::IScheme* pScheme)
{
	BaseClass::ApplySchemeSettings(pScheme);
	SetBorder(NULL);
	SetPaintBorderEnabled(false);
}

void CSpawnDarkSlider::PaintBackground()
{
	// No default background box
}

void CSpawnDarkSlider::DrawNob()
{
	int nobX0, nobX1;
	GetNobPos(nobX0, nobX1);

	int tx, ty, tw, th;
	GetTrackRect(tx, ty, tw, th);

	int midY = ty + th / 2;
	vgui::surface()->DrawSetColor(IsDragged() ? Color(90, 155, 245, 255) : SpawnMenuColors::AccentBlue());
	vgui::surface()->DrawFilledRect(nobX0, midY - 6, nobX1, midY + 6);

	vgui::surface()->DrawSetColor(SpawnMenuColors::TextPrimary());
	vgui::surface()->DrawOutlinedRect(nobX0, midY - 6, nobX1, midY + 6);
}

void CSpawnDarkSlider::Paint()
{
	int tx, ty, tw, th;
	GetTrackRect(tx, ty, tw, th);

	int midY = ty + th / 2;

	// Track background
	vgui::surface()->DrawSetColor(SpawnMenuColors::InputBg());
	vgui::surface()->DrawFilledRect(tx, midY - 2, tx + tw, midY + 2);
	vgui::surface()->DrawSetColor(SpawnMenuColors::BorderIdle());
	vgui::surface()->DrawOutlinedRect(tx, midY - 2, tx + tw, midY + 2);

	// Active fill up to nob center
	int nobX0, nobX1;
	GetNobPos(nobX0, nobX1);
	int nobMid = (nobX0 + nobX1) / 2;
	if (nobMid > tx)
	{
		vgui::surface()->DrawSetColor(SpawnMenuColors::AccentBlue());
		vgui::surface()->DrawFilledRect(tx + 1, midY - 1, nobMid, midY + 1);
	}

	DrawNob();
}

CSpawnToolSlider::CSpawnToolSlider(vgui::Panel* parent, const char* panelName, const char* pszTitle,
	const char* pszConVarName, float flMin, float flMax, float flScale)
	: BaseClass(parent, panelName),
	m_flScale(flScale),
	m_bHasConVar(false)
{
	m_szConVarName[0] = '\0';
	if (pszConVarName && pszConVarName[0])
	{
		V_strncpy(m_szConVarName, pszConVarName, sizeof(m_szConVarName));
		m_bHasConVar = true;
	}

	m_pTitleLabel = new vgui::Label(this, "SliderTitle", pszTitle ? pszTitle : "");
	m_pValueLabel = new vgui::Label(this, "SliderValue", "0");
	m_pValueLabel->SetContentAlignment(vgui::Label::a_east);

	m_pSlider = new CSpawnDarkSlider(this, "SliderControl");
	m_pSlider->SetRange((int)(flMin * m_flScale), (int)(flMax * m_flScale));
	m_pSlider->AddActionSignalTarget(this);

	SyncFromConVar();
}

void CSpawnToolSlider::ApplySchemeSettings(vgui::IScheme* pScheme)
{
	BaseClass::ApplySchemeSettings(pScheme);

	vgui::HFont hFont = pScheme->GetFont("DefaultSmall", false);
	if (hFont == vgui::INVALID_FONT)
		hFont = pScheme->GetFont("Default", false);

	m_pTitleLabel->SetFont(hFont);
	m_pTitleLabel->SetFgColor(SpawnMenuColors::TextPrimary());
	m_pTitleLabel->SetPaintBackgroundEnabled(false);

	m_pValueLabel->SetFont(hFont);
	m_pValueLabel->SetFgColor(SpawnMenuColors::TextMuted());
	m_pValueLabel->SetPaintBackgroundEnabled(false);
}

void CSpawnToolSlider::PerformLayout()
{
	BaseClass::PerformLayout();

	int w, t;
	GetSize(w, t);

	m_pTitleLabel->SetBounds(2, 0, w - 58, 16);
	m_pValueLabel->SetBounds(w - 56, 0, 54, 16);
	m_pSlider->SetBounds(0, 16, w, t - 16);
}

void CSpawnToolSlider::PaintBackground()
{
	// Transparent container
}

void CSpawnToolSlider::UpdateValueText(float flDisplayValue)
{
	char szVal[32];
	if (m_flScale > 1.0f)
		Q_snprintf(szVal, sizeof(szVal), "%.2f", flDisplayValue);
	else
		Q_snprintf(szVal, sizeof(szVal), "%d", (int)flDisplayValue);

	m_pValueLabel->SetText(szVal);
}

void CSpawnToolSlider::SetManualValue(int nVal)
{
	m_pSlider->SetValue(nVal, false);
	UpdateValueText((float)nVal / m_flScale);
}

int CSpawnToolSlider::GetSliderValue() const
{
	return m_pSlider->GetValue();
}

void CSpawnToolSlider::SyncFromConVar()
{
	if (!m_bHasConVar || m_pSlider->IsDragged())
		return;

	ConVarRef cvar(m_szConVarName);
	if (cvar.IsValid())
	{
		float flVal = cvar.GetFloat();
		m_pSlider->SetValue((int)(flVal * m_flScale), false);
		UpdateValueText(flVal);
	}
}

void CSpawnToolSlider::OnSliderMoved()
{
	float flVal = (float)m_pSlider->GetValue() / m_flScale;
	UpdateValueText(flVal);

	if (m_bHasConVar)
	{
		ConVarRef cvar(m_szConVarName);
		if (cvar.IsValid())
		{
			cvar.SetValue(flVal);
		}
	}
	else
	{
		// Forward non-ConVar slider movement to parent
		KeyValues* pMsg = new KeyValues("ToolSliderChanged");
		pMsg->SetString("panel", GetName());
		pMsg->SetInt("value", m_pSlider->GetValue());
		PostActionSignal(pMsg);
	}
}

//=============================================================================
// CSpawnToolCheckBox
//=============================================================================
CSpawnToolCheckBox::CSpawnToolCheckBox(vgui::Panel* parent, const char* panelName, const char* pszText,
	const char* pszConVarOrCmd, bool bIsServerCommand)
	: BaseClass(parent, panelName, pszText),
	m_bIsServerCommand(bIsServerCommand),
	m_hFont(vgui::INVALID_FONT)
{
	V_strncpy(m_szTarget, pszConVarOrCmd ? pszConVarOrCmd : "", sizeof(m_szTarget));
	SyncFromConVar();
}

void CSpawnToolCheckBox::ApplySchemeSettings(vgui::IScheme* pScheme)
{
	BaseClass::ApplySchemeSettings(pScheme);

	SetBorder(NULL);
	SetButtonBorderEnabled(false);
	SetPaintBackgroundEnabled(false);
	SetCursor(vgui::dc_arrow);
	SetMouseInputEnabled(true);

	m_hFont = pScheme->GetFont("DefaultSmall", false);
	if (m_hFont == vgui::INVALID_FONT)
		m_hFont = pScheme->GetFont("Default", false);

	SetFont(m_hFont);
	SetFgColor(SpawnMenuColors::TextPrimary());
}

void CSpawnToolCheckBox::SyncFromConVar()
{
	if (m_bIsServerCommand || !m_szTarget[0])
		return;

	ConVarRef cvar(m_szTarget);
	if (cvar.IsValid())
	{
		SetSelected(cvar.GetBool());
	}
}

void CSpawnToolCheckBox::DoClick()
{
	BaseClass::DoClick();

	if (!m_szTarget[0])
		return;

	if (m_bIsServerCommand)
	{
		engine->ClientCmd_Unrestricted(VarArgs("%s\n", m_szTarget));
	}
	else
	{
		ConVarRef cvar(m_szTarget);
		if (cvar.IsValid())
		{
			cvar.SetValue(IsSelected() ? 1 : 0);
		}
	}
}

void CSpawnToolCheckBox::Paint()
{
	int w, t;
	GetSize(w, t);

	const int boxSize = 14;
	const int boxY = (t - boxSize) / 2;

	vgui::surface()->DrawSetColor(SpawnMenuColors::InputBg());
	vgui::surface()->DrawFilledRect(2, boxY, 2 + boxSize, boxY + boxSize);

	Color borderCol = IsArmed() ? SpawnMenuColors::AccentBlue() : SpawnMenuColors::BorderIdle();
	vgui::surface()->DrawSetColor(borderCol);
	vgui::surface()->DrawOutlinedRect(2, boxY, 2 + boxSize, boxY + boxSize);

	if (IsSelected())
	{
		vgui::surface()->DrawSetColor(SpawnMenuColors::AccentBlue());
		vgui::surface()->DrawFilledRect(5, boxY + 3, 2 + boxSize - 3, boxY + boxSize - 3);
	}

	wchar_t wszText[128];
	GetText(wszText, sizeof(wszText));
	if (wszText[0])
	{
		int tw = 0, tt = 0;
		vgui::surface()->GetTextSize(m_hFont, wszText, tw, tt);

		vgui::surface()->DrawSetTextFont(m_hFont);
		vgui::surface()->DrawSetTextColor(IsEnabled() ? SpawnMenuColors::TextPrimary() : SpawnMenuColors::TextMuted());
		vgui::surface()->DrawSetTextPos(2 + boxSize + 8, (t - tt) / 2);
		vgui::surface()->DrawPrintText(wszText, wcslen(wszText));
	}
}

//=============================================================================
// CSpawnDarkActionButton
//=============================================================================
CSpawnDarkActionButton::CSpawnDarkActionButton(vgui::Panel* parent, const char* panelName, const char* pszText,
	vgui::Panel* pTarget, const char* pszCommand)
	: BaseClass(parent, panelName, pszText, pTarget, pszCommand),
	m_bAccent(false),
	m_hFont(vgui::INVALID_FONT)
{
	SetShouldPaint(true);
	SetButtonBorderEnabled(false);
}

void CSpawnDarkActionButton::ApplySchemeSettings(vgui::IScheme* pScheme)
{
	BaseClass::ApplySchemeSettings(pScheme);

	SetBorder(NULL);
	SetDefaultBorder(NULL);
	SetDepressedBorder(NULL);
	SetKeyFocusBorder(NULL);
	SetButtonBorderEnabled(false);
	SetCursor(vgui::dc_arrow);
	SetMouseInputEnabled(true);

	m_hFont = pScheme->GetFont("DefaultSmall", false);
	if (m_hFont == vgui::INVALID_FONT)
		m_hFont = pScheme->GetFont("Default", false);
	SetFont(m_hFont);
}

void CSpawnDarkActionButton::OnMousePressed(vgui::MouseCode code)
{
	if (code == MOUSE_LEFT)
	{
		DoClick();
		return;
	}
	BaseClass::OnMousePressed(code);
}

void CSpawnDarkActionButton::PaintBackground()
{
	int w, t;
	GetSize(w, t);

	Color bg = m_bAccent ? Color(36, 88, 165, 255) : SpawnMenuColors::CardBg();
	if (IsDepressed())
		bg = SpawnMenuColors::AccentBlue();
	else if (IsArmed())
		bg = m_bAccent ? SpawnMenuColors::AccentBlue() : SpawnMenuColors::CardHoverBg();

	vgui::surface()->DrawSetColor(bg);
	vgui::surface()->DrawFilledRect(0, 0, w, t);

	vgui::surface()->DrawSetColor((IsArmed() || m_bAccent) ? SpawnMenuColors::AccentBlue() : SpawnMenuColors::BorderIdle());
	vgui::surface()->DrawOutlinedRect(0, 0, w, t);
}

void CSpawnDarkActionButton::Paint()
{
	PaintBackground();

	int w, t;
	GetSize(w, t);

	wchar_t wszText[128];
	GetText(wszText, sizeof(wszText));
	if (wszText[0])
	{
		int tw = 0, tt = 0;
		vgui::surface()->GetTextSize(m_hFont, wszText, tw, tt);

		vgui::surface()->DrawSetTextFont(m_hFont);
		vgui::surface()->DrawSetTextColor(SpawnMenuColors::TextPrimary());
		vgui::surface()->DrawSetTextPos((w - tw) / 2, (t - tt) / 2);
		vgui::surface()->DrawPrintText(wszText, wcslen(wszText));
	}
}
