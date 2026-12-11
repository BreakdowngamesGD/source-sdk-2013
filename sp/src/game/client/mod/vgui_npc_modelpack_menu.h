//========= Copyright Mod Team, All rights reserved. ==========================//
//
// Purpose: GamepadUI-styled NPC Modelpack & NPC Type Workbench Menu.
//          Tabs:
//            0 = Pinned (default opening tab)
//            1 = All NPCs (browser, pinning, pack swap, weapon skins, editors)
//            2 = Model Viewer (browse all mod + VPK .mdl files & copy path)
//
//=============================================================================//

#ifndef VGUI_NPC_MODELPACK_MENU_H
#define VGUI_NPC_MODELPACK_MENU_H
#ifdef _WIN32
#pragma once
#endif

#include <vgui_controls/EditablePanel.h>
#include "utlvector.h"
#include "npc_modelpack_shared.h"

namespace vgui
{
	class Button;
	class CheckButton;
	class TextEntry;
	class Label;
	class ScrollBar;
}

class COpaqueComboBox;
class CModelPreviewViewport;
class CNPCTypeEditorDialog;
class CModelpackEditorDialog;

//-----------------------------------------------------------------------------
// Selectable list row entry (POD-safe)
//-----------------------------------------------------------------------------
struct MenuBrowserItem_t
{
	bool bIsCustomType;
	bool bIsModelFile;
	char szId[MODELPACK_MAX_NAME];			// Classname or Type ID
	char szBaseClass[MODELPACK_MAX_NAME];	// Base npc_* class
	char szDisplayName[MODELPACK_MAX_DISPLAY];
	char szCategory[MODELPACK_MAX_NAME];
	char szModelPath[MODELPACK_MAX_PATH];
	NPCTypeMode_t eTypeMode;
};

struct ModelPathEntry_t
{
	char szPath[MODELPACK_MAX_PATH];
};

//-----------------------------------------------------------------------------
// Main Three-Tab NPC Modelpack & Model Viewer Workbench Panel
//-----------------------------------------------------------------------------
class CNPCModelpackMenuPanel : public vgui::EditablePanel
{
	DECLARE_CLASS_SIMPLE(CNPCModelpackMenuPanel, vgui::EditablePanel);

public:
	enum
	{
		TAB_PINNED = 0,
		TAB_ALL_NPCS = 1,
		TAB_MODEL_VIEWER = 2,
		VISIBLE_LIST_ROWS = 10
	};

	CNPCModelpackMenuPanel(vgui::Panel* pParent);
	virtual ~CNPCModelpackMenuPanel();

	void OpenMenu();
	void CloseMenu();

	void RefreshAllData(const char* pszSelectId = NULL);
	void SetStatusText(const char* pszFormat, ...);

protected:
	virtual void ApplySchemeSettings(vgui::IScheme* pScheme);
	virtual void PerformLayout();
	virtual void PaintBackground();
	virtual void OnCommand(const char* command);
	virtual void OnKeyCodePressed(vgui::KeyCode code);
	virtual void OnMouseWheeled(int delta);
	virtual void OnThink();

	MESSAGE_FUNC(OnScrollBarSliderMoved, "ScrollBarSliderMoved");
	MESSAGE_FUNC(OnModelLoaded, "ModelLoaded");
	MESSAGE_FUNC_PARAMS(OnTextChanged, "TextChanged", pData);

private:
	bool IsAnyDropdownMenuVisible() const;
	void CloseAllDropdowns();
	void SuppressConflictingMenus();
	void RestoreSuppressedMenus();
	void SwitchTab(int iTab);
	void EnsureModelsScanned(bool bModOnly, bool bForceRescan = false);
	void PopulateFilterComboForActiveTab();
	void RebuildCatalogRows();
	void UpdateVisibleRows();
	void SelectBrowserIndex(int iFilteredIndex);
	void SelectTargetById(const char* pszTargetId);

	void RefreshInspectorForSelection();
	void RefreshViewportFromInspector();
	void PopulateViewportMetadataUI();
	void RefreshViewportBodygroupUI();
	void RefreshWeaponSkinUI();
	void CopyCurrentModelPathToClipboard();

	void SyncCommandToServer(const char* pszCmd);
	void PlayHoverSound();
	void PlayClickSound();

	int m_nActiveTab;
	int m_nScrollOffset;
	int m_nSelectedRow;
	char m_szSelectedTarget[MODELPACK_MAX_NAME];
	char m_szSelectedModelFile[MODELPACK_MAX_PATH];
	char m_szInspectedPresetType[MODELPACK_MAX_NAME]; // When inspecting a base class preset
	char m_szStatusBanner[256];
	bool m_bUpdatingUI;

	// ComboBox change-detection guards
	int m_nLastCategoryCombo;
	int m_nLastPackCombo;
	int m_nLastTypePresetCombo;
	int m_nLastSkinSourceCombo;
	int m_nLastWeaponCombo;
	int m_nLastSeqCombo;
	int m_nLastBGCombo;

	CUtlVector<MenuBrowserItem_t> m_vecFilteredItems;
	CUtlVector<FixedName64_t> m_vecCategoryFilters;
	CUtlVector<FixedName64_t> m_vecModelFolders;
	CUtlVector<ModelPathEntry_t> m_vecGameModels;
	CUtlVector<ModelPathEntry_t> m_vecModOnlyModels;
	bool m_bScannedGameModels;
	bool m_bScannedModModels;

	vgui::VPANEL m_hPrevModalSurface;
	CUtlVector<vgui::VPANEL> m_vecHiddenMenuPanels;
	CUtlVector<vgui::VPANEL> m_vecSuppressedPopups;

	// Fonts (schememainmenu.res style)
	vgui::HFont m_hTitleFont;
	vgui::HFont m_hTabFont;
	vgui::HFont m_hBodyFont;
	vgui::HFont m_hSmallFont;

	// Header & Tabs
	vgui::Button* m_pTabPinnedBtn;
	vgui::Button* m_pTabAllBtn;
	vgui::Button* m_pTabModelViewerBtn;
	vgui::Button* m_pApplyLiveBtn;
	vgui::Button* m_pExportFGDBtn;
	vgui::Button* m_pReloadBtn;
	vgui::Button* m_pCloseBtn;

	// Left Pane Filters (All NPCs & Model Viewer tabs)
	vgui::Label* m_pSearchLabel;
	vgui::TextEntry* m_pSearchEntry;
	COpaqueComboBox* m_pCategoryCombo;

	// Virtualized List Rows
	vgui::Button* m_pRowSelectBtns[VISIBLE_LIST_ROWS];
	vgui::Button* m_pRowPinBtns[VISIBLE_LIST_ROWS];
	vgui::ScrollBar* m_pRowScrollBar;
	vgui::Label* m_pEmptyListLabel;

	// Right Pane: 3D Model Viewport & Controls
	CModelPreviewViewport* m_pViewport;
	vgui::Button* m_pAutoRotateBtn;
	vgui::Button* m_pResetCamBtn;
	COpaqueComboBox* m_pSeqCombo;
	vgui::Button* m_pSkinPrevBtn;
	vgui::Label* m_pSkinValueLabel;
	vgui::Button* m_pSkinNextBtn;
	COpaqueComboBox* m_pBGCombo;
	vgui::Button* m_pBGPrevBtn;
	vgui::Label* m_pBGValueLabel;
	vgui::Button* m_pBGNextBtn;

	// Right Pane: Inspector Controls
	vgui::Label* m_pSelectionHeader;
	vgui::Label* m_pModelPathLabel;
	vgui::Button* m_pCopyPathBtn;

	vgui::Label* m_pPackLabel;
	COpaqueComboBox* m_pPackCombo;
	vgui::Button* m_pNewPackBtn;
	vgui::Button* m_pEditPackEntryBtn;

	vgui::Label* m_pTypeLabel;
	COpaqueComboBox* m_pTypePresetCombo;
	vgui::Button* m_pNewTypeBtn;
	vgui::Button* m_pEditTypeBtn;

	vgui::Label* m_pSkinSourceLabel;
	COpaqueComboBox* m_pSkinSourceCombo;

	vgui::Label* m_pWeaponLabel;
	COpaqueComboBox* m_pWeaponCombo;
	vgui::CheckButton* m_pAllowWeaponSkinCheck;
	vgui::Label* m_pWpnSkinLabel;
	vgui::TextEntry* m_pWpnSkinEntry;
	vgui::Button* m_pApplyWpnSkinBtn;

	// Modals
	CNPCTypeEditorDialog* m_pTypeEditorDialog;
	CModelpackEditorDialog* m_pPackEditorDialog;
};

void NPCModelpack_ShowMenu();

#endif // VGUI_NPC_MODELPACK_MENU_H
