//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Modern Garry's Mod 13+ style VGUI Spawnmenu (Q-Menu) panel.
//
//=============================================================================//

#ifndef SPAWNMENU_PANEL_H
#define SPAWNMENU_PANEL_H

#ifdef _WIN32
#pragma once
#endif

#include <vgui_controls/EditablePanel.h>
#include <vgui_controls/Button.h>
#include "spawnmenu_controls.h"
#include "tier1/utlvector.h"

enum SpawnMenuTab_t
{
	TAB_PROPS = 0,
	TAB_WEAPONS,
	TAB_ENTITIES,
	TAB_NPCS,
	TAB_VEHICLES,
	TAB_TOOLS,

	TAB_COUNT
};

//-----------------------------------------------------------------------------
// Purpose: Collapsible right-hand utility drawer containing ConVar sliders,
//          toggle checkboxes, NPC weapon override selector, and cleanup tools.
//-----------------------------------------------------------------------------
class CSpawnUtilityDrawer : public vgui::Panel
{
	DECLARE_CLASS_SIMPLE(CSpawnUtilityDrawer, vgui::Panel);

public:
	CSpawnUtilityDrawer(vgui::Panel* parent, const char* panelName, vgui::Panel* pTarget);

	void SetExpanded(bool bExpanded);
	bool IsExpanded() const { return m_bExpanded; }
	int GetDesiredWidth() const { return m_bExpanded ? 276 : 26; }

	void SyncControls();
	void SetDiscoveredWeapons(const CUtlVector< SpawnItem_t >& weapons);
	const char* GetNpcWeaponOverride() const { return m_szSelectedNpcWeapon; }

protected:
	virtual void ApplySchemeSettings(vgui::IScheme* pScheme);
	virtual void PerformLayout();
	virtual void PaintBackground();
	virtual void OnCommand(const char* command);
	MESSAGE_FUNC_PARAMS(OnToolSliderChanged, "ToolSliderChanged", data);

private:
	void OpenNpcWeaponMenu();

	bool m_bExpanded;
	vgui::PHandle m_hTarget;

	CSpawnDarkActionButton* m_pToggleBtn;
	vgui::Panel* m_pBodyPanel;

	vgui::Label* m_pPhysicsHeader;
	CSpawnToolSlider* m_pWheelSpeedSlider;
	CSpawnToolSlider* m_pGravitySlider;
	CSpawnToolSlider* m_pTimescaleSlider;
	CSpawnToolSlider* m_pIconSizeSlider;

	vgui::Label* m_pPlayerAiHeader;
	CSpawnToolCheckBox* m_pAiDisableCheck;
	CSpawnToolCheckBox* m_pNoTargetCheck;
	CSpawnToolCheckBox* m_pGodModeCheck;
	CSpawnToolCheckBox* m_pNoclipCheck;

	vgui::Label* m_pNpcWeaponHeader;
	CSpawnDarkActionButton* m_pNpcWeaponBtn;

	vgui::Label* m_pCleanupHeader;
	CSpawnDarkActionButton* m_pUndoBtn;
	CSpawnDarkActionButton* m_pCleanPropsBtn;
	CSpawnDarkActionButton* m_pCleanNpcsBtn;
	CSpawnDarkActionButton* m_pCleanAllBtn;
	CSpawnDarkActionButton* m_pRefreshCatalogBtn;
	CSpawnDarkActionButton* m_pRebuildIconsBtn;

	vgui::Label* m_pSettingsHeader;
	CSpawnToolCheckBox* m_pToggleModeCheck;

	char m_szSelectedNpcWeapon[128];
	CUtlVector< SpawnItem_t > m_WeaponChoices;
};

//-----------------------------------------------------------------------------
// Purpose: Main GMod 13+ style Q-Menu Spawnmenu overlay panel
//-----------------------------------------------------------------------------
class CSpawnMenuPanel : public vgui::EditablePanel
{
	DECLARE_CLASS_SIMPLE(CSpawnMenuPanel, vgui::EditablePanel);

public:
	CSpawnMenuPanel(vgui::VPANEL parent);
	virtual ~CSpawnMenuPanel();

	void OpenMenu();
	void CloseMenu(bool bFromKeyRelease);
	bool IsMenuOpen() const { return m_bOpen; }
	bool IsSearchEntryFocused() const;

	void ReloadAllSpawnlists();
	void RequestServerCatalog();
	void BeginServerCatalogSync();
	void ReceiveServerCatalogEntry(SpawnItemType_t eType, const char* pszClassName, const char* pszModelPath, const char* pszCategory);
	void EndServerCatalogSync();

protected:
	virtual void ApplySchemeSettings(vgui::IScheme* pScheme);
	virtual void PerformLayout();
	virtual void PaintBackground();
	virtual void OnThink();
	virtual void OnCommand(const char* command);
	virtual void OnKeyCodeTyped(vgui::KeyCode code);

	MESSAGE_FUNC(OnTextChanged, "TextChanged");
	MESSAGE_FUNC_INT(OnTreeViewItemSelected, "TreeViewItemSelected", itemIndex);
	MESSAGE_FUNC_PARAMS(OnSpawnItemClicked, "SpawnItemClicked", data);
	MESSAGE_FUNC_PARAMS(OnToolSliderChanged, "ToolSliderChanged", data);

private:
	void SwitchTab(SpawnMenuTab_t eTab);
	void RebuildCategoryTree();
	void PopulateGrid();
	void ParseSpawnlistDirectory();
	void ParseSpawnlistKeyValues(KeyValues* pKV, const char* pszParentCategory, SpawnItemType_t eDefaultType);
	void ScanWeaponScripts();
	void ScanVehicleScripts();
	void AddOrMergeItem(const SpawnItem_t& item);
	int FindOrCreateTreePath(const char* pszCategoryPath);

	static SpawnItemType_t TabToItemType(SpawnMenuTab_t eTab);
	static void FormatFriendlyName(const char* pszRaw, char* pszOut, int nOutSize);

	bool m_bOpen;
	bool m_bCatalogRequested;
	float m_flFadeAlpha;

	SpawnMenuTab_t m_eActiveTab;
	char m_szActiveCategory[256];
	char m_szSearchFilter[128];

	// Workspace container inside dimmed fullscreen overlay
	vgui::Panel* m_pWorkspace;
	vgui::Panel* m_pTabBar;
	vgui::Panel* m_pLeftSidebar;
	vgui::Panel* m_pCenterArea;

	CSpawnTabButton* m_pTabButtons[TAB_COUNT];
	CSpawnDarkTextEntry* m_pSearchEntry;
	CSpawnDarkTreeView* m_pCategoryTree;
	CSpawnIconGrid* m_pIconGrid;
	CSpawnUtilityDrawer* m_pUtilityDrawer;

	// Dedicated tools overview banner when Tools tab is selected
	vgui::Label* m_pToolsBanner;

	CUtlVector< SpawnItem_t > m_AllItems;
	vgui::HFont m_hHeaderFont;
};

// Global client hooks for +menu / -menu, ClientModeShared::Init/LevelInit/Shutdown, & UserMessage
CSpawnMenuPanel* GetSpawnMenuPanel();
void SpawnMenu_Init();
void SpawnMenu_Shutdown();
void SpawnMenu_OnLevelInit();
void SpawnMenu_OnMenuDown();
void SpawnMenu_OnMenuUp();

#endif // SPAWNMENU_PANEL_H
