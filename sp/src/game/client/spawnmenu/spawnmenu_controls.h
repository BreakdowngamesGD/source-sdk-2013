//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Custom dark-slate GMod 13+ style VGUI controls for the Spawnmenu.
//
//=============================================================================//

#ifndef SPAWNMENU_CONTROLS_H
#define SPAWNMENU_CONTROLS_H

#ifdef _WIN32
#pragma once
#endif

#include <vgui/VGUI.h>
#include <vgui_controls/Panel.h>
#include <vgui_controls/Button.h>
#include <vgui_controls/CheckButton.h>
#include <vgui_controls/Slider.h>
#include <vgui_controls/ScrollBar.h>
#include <vgui_controls/TextEntry.h>
#include <vgui_controls/TreeView.h>
#include <vgui_controls/Menu.h>
#include <vgui_controls/Label.h>
#include "tier1/utlvector.h"
#include "convar.h"
#include "spawnicon_baker.h"

//-----------------------------------------------------------------------------
// Purpose: Shared modern GMod 13+ dark slate palette
//-----------------------------------------------------------------------------
namespace SpawnMenuColors
{
	inline Color BackdropDim() { return Color(10, 12, 16, 140); }
	inline Color PanelBg() { return Color(30, 32, 36, 238); }	// #1E2024
	inline Color HeaderBg() { return Color(24, 26, 30, 245); }
	inline Color SidebarBg() { return Color(25, 27, 31, 240); }
	inline Color CardBg() { return Color(37, 40, 46, 235); }	// #25282E
	inline Color CardHoverBg() { return Color(47, 52, 61, 245); }
	inline Color CardDepressedBg() { return Color(32, 36, 44, 250); }
	inline Color InputBg() { return Color(20, 22, 26, 250); }
	inline Color BorderIdle() { return Color(52, 56, 66, 255); }	// #343842
	inline Color AccentBlue() { return Color(43, 114, 214, 255); }	// #2B72D6
	inline Color AccentBlueSoft() { return Color(43, 114, 214, 70); }
	inline Color TextPrimary() { return Color(230, 233, 239, 255); }	// #E6E9EF
	inline Color TextMuted() { return Color(154, 162, 177, 255); }	// #9AA2B1
	inline Color FooterOverlay() { return Color(14, 16, 20, 195); }
}

//-----------------------------------------------------------------------------
// Purpose: Spawnable item types & metadata record
//-----------------------------------------------------------------------------
enum SpawnItemType_t
{
	SPAWN_ITEM_PROP = 0,
	SPAWN_ITEM_WEAPON,
	SPAWN_ITEM_ENTITY,
	SPAWN_ITEM_NPC,
	SPAWN_ITEM_VEHICLE,

	SPAWN_ITEM_TYPE_COUNT
};

struct SpawnItem_t
{
	SpawnItemType_t eType;
	char szClassName[128];
	char szModelPath[MAX_PATH];
	char szDisplayName[128];
	char szCategory[256];
	char szWeaponOverride[128];
	char szVehicleScript[MAX_PATH];
	bool bDiscoveredDynamically;

	SpawnItem_t()
	{
		eType = SPAWN_ITEM_PROP;
		szClassName[0] = '\0';
		szModelPath[0] = '\0';
		szDisplayName[0] = '\0';
		szCategory[0] = '\0';
		szWeaponOverride[0] = '\0';
		szVehicleScript[0] = '\0';
		bDiscoveredDynamically = false;
	}
};

//-----------------------------------------------------------------------------
// Purpose: Flat dark-slate horizontal tab button (zero HL2 chrome)
//-----------------------------------------------------------------------------
class CSpawnTabButton : public vgui::Button
{
	DECLARE_CLASS_SIMPLE(CSpawnTabButton, vgui::Button);

public:
	CSpawnTabButton(vgui::Panel* parent, const char* panelName, const char* text, int nTabIndex);

	void SetActiveTab(bool bActive);
	bool IsActiveTab() const { return m_bActiveTab; }
	int GetTabIndex() const { return m_nTabIndex; }

protected:
	virtual void ApplySchemeSettings(vgui::IScheme* pScheme);
	virtual void Paint();
	virtual void PaintBackground();
	virtual void OnMousePressed(vgui::MouseCode code);

private:
	int m_nTabIndex;
	bool m_bActiveTab;
	vgui::HFont m_hFont;
};

//-----------------------------------------------------------------------------
// Purpose: Dark-styled Search TextEntry with placeholder hint
//-----------------------------------------------------------------------------
class CSpawnDarkTextEntry : public vgui::TextEntry
{
	DECLARE_CLASS_SIMPLE(CSpawnDarkTextEntry, vgui::TextEntry);

public:
	CSpawnDarkTextEntry(vgui::Panel* parent, const char* panelName, const char* pszPlaceholder);

protected:
	virtual void ApplySchemeSettings(vgui::IScheme* pScheme);
	virtual void PaintBackground();

private:
	char m_szPlaceholder[128];
	vgui::HFont m_hPlaceholderFont;
};

//-----------------------------------------------------------------------------
// Purpose: Dark-styled collapsible TreeView
//-----------------------------------------------------------------------------
class CSpawnDarkTreeView : public vgui::TreeView
{
	DECLARE_CLASS_SIMPLE(CSpawnDarkTreeView, vgui::TreeView);

public:
	CSpawnDarkTreeView(vgui::Panel* parent, const char* panelName);

	void ApplyDarkNodeColors(int itemIndex);

protected:
	virtual void ApplySchemeSettings(vgui::IScheme* pScheme);
	virtual void PaintBackground();
};

//-----------------------------------------------------------------------------
// Purpose: Individual square Spawnicon tile with cached VMT loading,
//          async baker notification, and right-click context menu.
//-----------------------------------------------------------------------------
class CSpawnIconButton : public vgui::Button, public ISpawnIconBakeListener
{
	DECLARE_CLASS_SIMPLE(CSpawnIconButton, vgui::Button);

public:
	CSpawnIconButton(vgui::Panel* parent, const char* panelName);
	virtual ~CSpawnIconButton();

	void SetSpawnItem(const SpawnItem_t& item, vgui::Panel* pSpawnTarget);
	const SpawnItem_t& GetSpawnItem() const { return m_Item; }

	// ISpawnIconBakeListener
	virtual void OnSpawnIconBaked(const char* pszModelPath, const char* pszMaterialName, bool bSuccess);

	void RequestRerender();

protected:
	virtual void ApplySchemeSettings(vgui::IScheme* pScheme);
	virtual void Paint();
	virtual void PaintBackground();
	virtual void OnMousePressed(vgui::MouseCode code);
	virtual void OnMouseReleased(vgui::MouseCode code);
	virtual void OnCommand(const char* command);

private:
	void RefreshIconTexture(bool bForceReload);
	void OpenContextMenu();
	const char* GetTypeBadgeText() const;

	SpawnItem_t m_Item;
	vgui::PHandle m_hSpawnTarget;
	int m_nTextureID;
	bool m_bHasTexture;
	bool m_bBakingQueued;
	vgui::HFont m_hCaptionFont;
	vgui::HFont m_hBadgeFont;
};

//-----------------------------------------------------------------------------
// Purpose: Scrollable auto-wrapping flow-layout grid of CSpawnIconButtons
//-----------------------------------------------------------------------------
class CSpawnIconGrid : public vgui::Panel
{
	DECLARE_CLASS_SIMPLE(CSpawnIconGrid, vgui::Panel);

public:
	CSpawnIconGrid(vgui::Panel* parent, const char* panelName);
	virtual ~CSpawnIconGrid();

	void ClearItems();
	void AddItem(const SpawnItem_t& item, vgui::Panel* pSpawnTarget);
	void ResetScroll();

	void SetTileSize(int nSize);
	int GetTileSize() const { return m_nTileSize; }
	void SetTilePadding(int nPadding);
	int GetItemCount() const { return m_Buttons.Count(); }

protected:
	virtual void ApplySchemeSettings(vgui::IScheme* pScheme);
	virtual void PerformLayout();
	virtual void PaintBackground();
	virtual void OnSizeChanged(int wide, int tall);
	virtual void OnMouseWheeled(int delta);
	MESSAGE_FUNC_INT(OnSliderMoved, "ScrollBarSliderMoved", position);

private:
	vgui::Panel* m_pViewport;
	vgui::ScrollBar* m_pScrollBar;
	CUtlVector< CSpawnIconButton* > m_Buttons;

	int m_nTileSize;
	int m_nPadding;
	int m_nScrollOffset;
	int m_nContentHeight;
};

//-----------------------------------------------------------------------------
// Purpose: Custom dark slider widget bound to a ConVar (or custom signal)
//-----------------------------------------------------------------------------
class CSpawnDarkSlider : public vgui::Slider
{
	DECLARE_CLASS_SIMPLE(CSpawnDarkSlider, vgui::Slider);

public:
	CSpawnDarkSlider(vgui::Panel* parent, const char* panelName);

protected:
	virtual void ApplySchemeSettings(vgui::IScheme* pScheme);
	virtual void Paint();
	virtual void PaintBackground();
	virtual void DrawNob();
};

class CSpawnToolSlider : public vgui::Panel
{
	DECLARE_CLASS_SIMPLE(CSpawnToolSlider, vgui::Panel);

public:
	CSpawnToolSlider(vgui::Panel* parent, const char* panelName, const char* pszTitle,
		const char* pszConVarName, float flMin, float flMax, float flScale = 1.0f);

	void SyncFromConVar();
	void SetManualValue(int nVal);
	int GetSliderValue() const;

protected:
	virtual void ApplySchemeSettings(vgui::IScheme* pScheme);
	virtual void PerformLayout();
	virtual void PaintBackground();
	MESSAGE_FUNC(OnSliderMoved, "SliderMoved");

private:
	void UpdateValueText(float flDisplayValue);

	vgui::Label* m_pTitleLabel;
	vgui::Label* m_pValueLabel;
	CSpawnDarkSlider* m_pSlider;

	char m_szConVarName[64];
	float m_flScale;
	bool m_bHasConVar;
};

//-----------------------------------------------------------------------------
// Purpose: Custom dark checkbox bound to a ConVar or toggle server command
//-----------------------------------------------------------------------------
class CSpawnToolCheckBox : public vgui::CheckButton
{
	DECLARE_CLASS_SIMPLE(CSpawnToolCheckBox, vgui::CheckButton);

public:
	CSpawnToolCheckBox(vgui::Panel* parent, const char* panelName, const char* pszText,
		const char* pszConVarOrCmd, bool bIsServerCommand = false);

	void SyncFromConVar();

protected:
	virtual void ApplySchemeSettings(vgui::IScheme* pScheme);
	virtual void Paint();
	virtual void DoClick();

private:
	char m_szTarget[64];
	bool m_bIsServerCommand;
	vgui::HFont m_hFont;
};

//-----------------------------------------------------------------------------
// Purpose: Flat dark-slate push button for drawer actions & cleanup
//-----------------------------------------------------------------------------
class CSpawnDarkActionButton : public vgui::Button
{
	DECLARE_CLASS_SIMPLE(CSpawnDarkActionButton, vgui::Button);

public:
	CSpawnDarkActionButton(vgui::Panel* parent, const char* panelName, const char* pszText,
		vgui::Panel* pTarget = NULL, const char* pszCommand = NULL);

	void SetAccentStyle(bool bAccent) { m_bAccent = bAccent; }

protected:
	virtual void ApplySchemeSettings(vgui::IScheme* pScheme);
	virtual void Paint();
	virtual void PaintBackground();
	virtual void OnMousePressed(vgui::MouseCode code);

private:
	bool m_bAccent;
	vgui::HFont m_hFont;
};

#endif // SPAWNMENU_CONTROLS_H
