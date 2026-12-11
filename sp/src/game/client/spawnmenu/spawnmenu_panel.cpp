//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Modern Garry's Mod 13+ style VGUI Spawnmenu (Q-Menu) panel.
//
//=============================================================================//

#include "cbase.h"
#include "spawnmenu_panel.h"

#include <vgui/ISurface.h>
#include <vgui/IInput.h>
#include <vgui/IPanel.h>
#include <vgui/IScheme.h>
#include <vgui/ILocalize.h>
#include <vgui_controls/Menu.h>
#include "vgui_int.h"
#include "filesystem.h"
#include "tier1/KeyValues.h"
#include "tier1/strtools.h"
#include "hud_macros.h"
#include "usermessages.h"
#include "convar.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

static CSpawnMenuPanel* g_pSpawnMenuPanel = NULL;

//=============================================================================
// CSpawnUtilityDrawer
//=============================================================================
CSpawnUtilityDrawer::CSpawnUtilityDrawer(vgui::Panel* parent, const char* panelName, vgui::Panel* pTarget)
	: BaseClass(parent, panelName),
	m_bExpanded(true)
{
	m_hTarget.Set(pTarget);
	m_szSelectedNpcWeapon[0] = '\0';

	m_pToggleBtn = new CSpawnDarkActionButton(this, "DrawerToggleBtn", ">", this, "toggle_drawer");

	m_pBodyPanel = new vgui::Panel(this, "DrawerBody");
	m_pBodyPanel->SetPaintBackgroundEnabled(false);
	m_pBodyPanel->SetPaintBorderEnabled(false);
	m_pBodyPanel->SetCursor(vgui::dc_arrow);
	m_pBodyPanel->SetMouseInputEnabled(true);

	m_pSettingsHeader = new vgui::Label(m_pBodyPanel, "SettingsHeader", "SPAWNMENU SETTINGS");
	m_pToggleModeCheck = new CSpawnToolCheckBox(m_pBodyPanel, "ToggleModeCheck", "Toggle Menu (Press Q to toggle)", "gm_spawnmenu_toggle", false);

	m_pPhysicsHeader = new vgui::Label(m_pBodyPanel, "PhysicsHeader", "PHYSICS & WORLD");
	// Prefer physgun_wheelspeed if present in mod, otherwise physcannon_maxforce binds gracefully
	const char* pszWheelVar = (g_pCVar && g_pCVar->FindVar("physgun_wheelspeed")) ? "physgun_wheelspeed" : "physcannon_maxforce";
	m_pWheelSpeedSlider = new CSpawnToolSlider(m_pBodyPanel, "WheelSpeedSlider", "Physgun / Grab Force", pszWheelVar, 10.0f, 3000.0f, 1.0f);
	m_pGravitySlider = new CSpawnToolSlider(m_pBodyPanel, "GravitySlider", "World Gravity (sv_gravity)", "sv_gravity", 0.0f, 1600.0f, 1.0f);
	m_pTimescaleSlider = new CSpawnToolSlider(m_pBodyPanel, "TimescaleSlider", "Time Scale", "host_timescale", 0.1f, 2.0f, 100.0f);
	m_pIconSizeSlider = new CSpawnToolSlider(m_pBodyPanel, "IconSizeSlider", "Spawnicon Size (px)", NULL, 48.0f, 144.0f, 1.0f);
	m_pIconSizeSlider->SetManualValue(96);
	m_pIconSizeSlider->AddActionSignalTarget(this);

	m_pPlayerAiHeader = new vgui::Label(m_pBodyPanel, "PlayerAiHeader", "AI & SANDBOX CHEATS");
	m_pAiDisableCheck = new CSpawnToolCheckBox(m_pBodyPanel, "AiDisableCheck", "Disable AI (ai_disable)", "ai_disable", false);
	m_pNoTargetCheck = new CSpawnToolCheckBox(m_pBodyPanel, "NoTargetCheck", "AI Ignore Player (notarget)", "notarget", true);
	m_pGodModeCheck = new CSpawnToolCheckBox(m_pBodyPanel, "GodModeCheck", "God Mode (god)", "god", true);
	m_pNoclipCheck = new CSpawnToolCheckBox(m_pBodyPanel, "NoclipCheck", "Noclip (noclip)", "noclip", true);

	m_pNpcWeaponHeader = new vgui::Label(m_pBodyPanel, "NpcWeaponHeader", "NPC WEAPON OVERRIDE");
	m_pNpcWeaponBtn = new CSpawnDarkActionButton(m_pBodyPanel, "NpcWeaponBtn", "Weapon: Default", this, "pick_npc_weapon");

	m_pCleanupHeader = new vgui::Label(m_pBodyPanel, "CleanupHeader", "CLEANUP & CACHE");
	m_pUndoBtn = new CSpawnDarkActionButton(m_pBodyPanel, "UndoBtn", "Undo Last Spawn", this, "cmd_undo");
	m_pUndoBtn->SetAccentStyle(true);
	m_pCleanPropsBtn = new CSpawnDarkActionButton(m_pBodyPanel, "CleanPropsBtn", "Clean Up Spawned Props", this, "cmd_clean_props");
	m_pCleanNpcsBtn = new CSpawnDarkActionButton(m_pBodyPanel, "CleanNpcsBtn", "Clean Up Spawned NPCs", this, "cmd_clean_npcs");
	m_pCleanAllBtn = new CSpawnDarkActionButton(m_pBodyPanel, "CleanAllBtn", "Clean Up Everything", this, "cmd_clean_all");
	m_pRefreshCatalogBtn = new CSpawnDarkActionButton(m_pBodyPanel, "RefreshCatalogBtn", "Refresh Server Catalog", this, "cmd_refresh_catalog");
	m_pRebuildIconsBtn = new CSpawnDarkActionButton(m_pBodyPanel, "RebuildIconsBtn", "Rebuild Spawnicons", this, "cmd_rebuild_icons");
}

void CSpawnUtilityDrawer::ApplySchemeSettings(vgui::IScheme* pScheme)
{
	BaseClass::ApplySchemeSettings(pScheme);

	SetBorder(NULL);
	SetPaintBorderEnabled(false);

	vgui::HFont hHeaderFont = pScheme->GetFont("DefaultSmall", false);
	if (hHeaderFont == vgui::INVALID_FONT)
		hHeaderFont = pScheme->GetFont("Default", false);

	vgui::Label* headers[] = { m_pSettingsHeader, m_pPhysicsHeader, m_pPlayerAiHeader, m_pNpcWeaponHeader, m_pCleanupHeader };
	for (int i = 0; i < ARRAYSIZE(headers); ++i)
	{
		headers[i]->SetFont(hHeaderFont);
		headers[i]->SetFgColor(SpawnMenuColors::AccentBlue());
		headers[i]->SetPaintBackgroundEnabled(false);
	}
}

void CSpawnUtilityDrawer::SetExpanded(bool bExpanded)
{
	if (m_bExpanded == bExpanded)
		return;

	m_bExpanded = bExpanded;
	m_pToggleBtn->SetText(m_bExpanded ? ">" : "<");
	m_pBodyPanel->SetVisible(m_bExpanded);

	if (GetParent())
	{
		GetParent()->InvalidateLayout();
	}
	InvalidateLayout();
}

void CSpawnUtilityDrawer::SyncControls()
{
	m_pToggleModeCheck->SyncFromConVar();
	m_pWheelSpeedSlider->SyncFromConVar();
	m_pGravitySlider->SyncFromConVar();
	m_pTimescaleSlider->SyncFromConVar();
	m_pAiDisableCheck->SyncFromConVar();
}

void CSpawnUtilityDrawer::SetDiscoveredWeapons(const CUtlVector< SpawnItem_t >& weapons)
{
	m_WeaponChoices.Purge();
	m_WeaponChoices.AddVectorToTail(weapons);
}

void CSpawnUtilityDrawer::PerformLayout()
{
	BaseClass::PerformLayout();

	int w, t;
	GetSize(w, t);

	const int toggleW = 24;
	m_pToggleBtn->SetBounds(0, 0, toggleW, t);
	m_pBodyPanel->SetVisible(m_bExpanded);

	if (!m_bExpanded)
		return;

	int bodyW = MAX(0, w - toggleW - 16);
	m_pBodyPanel->SetBounds(toggleW + 8, 8, bodyW, MAX(0, t - 16));

	int y = 0;
	m_pSettingsHeader->SetBounds(0, y, bodyW, 14);
	y += 16;
	m_pToggleModeCheck->SetBounds(0, y, bodyW, 18);
	y += 24;

	m_pPhysicsHeader->SetBounds(0, y, bodyW, 14);
	y += 16;
	m_pWheelSpeedSlider->SetBounds(0, y, bodyW, 34);
	y += 36;
	m_pGravitySlider->SetBounds(0, y, bodyW, 34);
	y += 36;
	m_pTimescaleSlider->SetBounds(0, y, bodyW, 34);
	y += 36;
	m_pIconSizeSlider->SetBounds(0, y, bodyW, 34);
	y += 40;

	m_pPlayerAiHeader->SetBounds(0, y, bodyW, 14);
	y += 16;
	m_pAiDisableCheck->SetBounds(0, y, bodyW, 18);
	y += 20;
	m_pNoTargetCheck->SetBounds(0, y, bodyW, 18);
	y += 20;
	m_pGodModeCheck->SetBounds(0, y, bodyW, 18);
	y += 20;
	m_pNoclipCheck->SetBounds(0, y, bodyW, 18);
	y += 24;

	m_pNpcWeaponHeader->SetBounds(0, y, bodyW, 14);
	y += 16;
	m_pNpcWeaponBtn->SetBounds(0, y, bodyW, 22);
	y += 26;

	m_pCleanupHeader->SetBounds(0, y, bodyW, 14);
	y += 16;
	m_pUndoBtn->SetBounds(0, y, bodyW, 22);
	y += 24;
	m_pCleanPropsBtn->SetBounds(0, y, bodyW, 20);
	y += 22;
	m_pCleanNpcsBtn->SetBounds(0, y, bodyW, 20);
	y += 22;
	m_pCleanAllBtn->SetBounds(0, y, bodyW, 20);
	y += 22;
	m_pRefreshCatalogBtn->SetBounds(0, y, bodyW, 20);
	y += 22;
	m_pRebuildIconsBtn->SetBounds(0, y, bodyW, 20);
}

void CSpawnUtilityDrawer::PaintBackground()
{
	int w, t;
	GetSize(w, t);

	vgui::surface()->DrawSetColor(SpawnMenuColors::SidebarBg());
	vgui::surface()->DrawFilledRect(0, 0, w, t);

	vgui::surface()->DrawSetColor(SpawnMenuColors::BorderIdle());
	vgui::surface()->DrawOutlinedRect(0, 0, w, t);
}

void CSpawnUtilityDrawer::OpenNpcWeaponMenu()
{
	vgui::Menu* pMenu = new vgui::Menu(this, "NpcWeaponSelectMenu");
	pMenu->SetBgColor(SpawnMenuColors::PanelBg());
	pMenu->SetFgColor(SpawnMenuColors::TextPrimary());
	pMenu->SetMenuItemHeight(22);
	pMenu->SetMinimumWidth(220);
	pMenu->SetNumberOfVisibleItems(14);

	pMenu->AddMenuItem("Default (NPC Defined)", "npc_wep:", this);
	pMenu->AddMenuItem("None (Unarmed)", "npc_wep:none", this);
	pMenu->AddSeparator();

	for (int i = 0; i < m_WeaponChoices.Count(); ++i)
	{
		const SpawnItem_t& wep = m_WeaponChoices[i];
		if (!wep.szClassName[0])
			continue;

		char szLabel[192];
		Q_snprintf(szLabel, sizeof(szLabel), "%s (%s)",
			wep.szDisplayName[0] ? wep.szDisplayName : wep.szClassName,
			wep.szClassName);

		char szCmd[160];
		Q_snprintf(szCmd, sizeof(szCmd), "npc_wep:%s", wep.szClassName);
		pMenu->AddMenuItem(szLabel, szCmd, this);
	}

	int x, y;
	m_pNpcWeaponBtn->GetPos(x, y);
	m_pNpcWeaponBtn->LocalToScreen(x, y);
	pMenu->PositionRelativeToPanel(m_pNpcWeaponBtn, vgui::Menu::DOWN, 0, true);
}

void CSpawnUtilityDrawer::OnToolSliderChanged(KeyValues* data)
{
	if (m_hTarget.Get())
	{
		PostMessage(m_hTarget.Get(), data->MakeCopy());
	}
}

void CSpawnUtilityDrawer::OnCommand(const char* command)
{
	if (Q_stricmp(command, "toggle_drawer") == 0)
	{
		SetExpanded(!m_bExpanded);
		return;
	}
	else if (Q_stricmp(command, "pick_npc_weapon") == 0)
	{
		OpenNpcWeaponMenu();
		return;
	}
	else if (Q_strnicmp(command, "npc_wep:", 8) == 0)
	{
		const char* pszWep = command + 8;
		V_strncpy(m_szSelectedNpcWeapon, pszWep, sizeof(m_szSelectedNpcWeapon));

		char szBtnLabel[160];
		if (!pszWep[0])
			V_strncpy(szBtnLabel, "Weapon: Default", sizeof(szBtnLabel));
		else if (Q_stricmp(pszWep, "none") == 0)
			V_strncpy(szBtnLabel, "Weapon: None", sizeof(szBtnLabel));
		else
			Q_snprintf(szBtnLabel, sizeof(szBtnLabel), "Weapon: %s", pszWep);

		m_pNpcWeaponBtn->SetText(szBtnLabel);
		return;
	}
	else if (Q_stricmp(command, "cmd_undo") == 0)
	{
		engine->ClientCmd_Unrestricted("gm_undo\n");
		return;
	}
	else if (Q_stricmp(command, "cmd_clean_props") == 0)
	{
		engine->ClientCmd_Unrestricted("gm_cleanup props\n");
		return;
	}
	else if (Q_stricmp(command, "cmd_clean_npcs") == 0)
	{
		engine->ClientCmd_Unrestricted("gm_cleanup npcs\n");
		return;
	}
	else if (Q_stricmp(command, "cmd_clean_all") == 0)
	{
		engine->ClientCmd_Unrestricted("gm_cleanup all\n");
		return;
	}
	else if (Q_stricmp(command, "cmd_refresh_catalog") == 0)
	{
		if (m_hTarget.Get())
		{
			PostMessage(m_hTarget.Get(), new KeyValues("Command", "command", "refresh_catalog"));
		}
		return;
	}
	else if (Q_stricmp(command, "cmd_rebuild_icons") == 0)
	{
		engine->ClientCmd_Unrestricted("gm_rebuild_spawnicons\n");
		return;
	}

	BaseClass::OnCommand(command);
}

//=============================================================================
// CSpawnMenuPanel
//=============================================================================
CSpawnMenuPanel::CSpawnMenuPanel(vgui::VPANEL parent)
	: BaseClass(NULL, "SpawnMenuPanel"),
	m_bOpen(false),
	m_bCatalogRequested(false),
	m_flFadeAlpha(0.0f),
	m_eActiveTab(TAB_PROPS),
	m_hHeaderFont(vgui::INVALID_FONT)
{
	SetParent(parent);
	SetProportional(false);
	MakePopup();
	SetVisible(false);
	SetAlpha(0);
	SetMouseInputEnabled(false);
	SetKeyBoardInputEnabled(false);
	SetPaintBackgroundEnabled(true);
	SetPaintBorderEnabled(false);
	SetCursor(vgui::dc_none);

	m_szActiveCategory[0] = '\0';
	m_szSearchFilter[0] = '\0';

	m_pWorkspace = new vgui::Panel(this, "WorkspaceContainer");
	m_pWorkspace->SetPaintBackgroundEnabled(false);
	m_pWorkspace->SetPaintBorderEnabled(false);
	m_pWorkspace->SetCursor(vgui::dc_arrow);
	m_pWorkspace->SetMouseInputEnabled(true);

	m_pTabBar = new vgui::Panel(m_pWorkspace, "TopTabBar");
	m_pTabBar->SetPaintBackgroundEnabled(false);
	m_pTabBar->SetCursor(vgui::dc_arrow);
	m_pTabBar->SetMouseInputEnabled(true);

	static const char* s_TabNames[TAB_COUNT] = {
		"Props", "Weapons", "Entities", "NPCs", "Vehicles", "Tools"
	};

	for (int i = 0; i < TAB_COUNT; ++i)
	{
		char szCmd[32];
		Q_snprintf(szCmd, sizeof(szCmd), "tab_%d", i);

		m_pTabButtons[i] = new CSpawnTabButton(m_pTabBar, "SpawnTabBtn", s_TabNames[i], i);
		m_pTabButtons[i]->SetCommand(szCmd);
		m_pTabButtons[i]->AddActionSignalTarget(this);
	}

	m_pLeftSidebar = new vgui::Panel(m_pWorkspace, "LeftSidebar");
	m_pLeftSidebar->SetPaintBackgroundEnabled(false);
	m_pLeftSidebar->SetCursor(vgui::dc_arrow);
	m_pLeftSidebar->SetMouseInputEnabled(true);

	m_pSearchEntry = new CSpawnDarkTextEntry(m_pLeftSidebar, "SearchEntry", "Search models, NPCs, weapons...");
	m_pSearchEntry->AddActionSignalTarget(this);

	m_pCategoryTree = new CSpawnDarkTreeView(m_pLeftSidebar, "CategoryTree");
	m_pCategoryTree->AddActionSignalTarget(this);

	m_pCenterArea = new vgui::Panel(m_pWorkspace, "CenterArea");
	m_pCenterArea->SetPaintBackgroundEnabled(false);
	m_pCenterArea->SetCursor(vgui::dc_arrow);
	m_pCenterArea->SetMouseInputEnabled(true);

	m_pToolsBanner = new vgui::Label(m_pCenterArea, "ToolsBanner",
		"UTILITY & SANDBOX CONTROLS ACTIVE IN THE RIGHT DRAWER  (Collapse or adjust sliders anytime)");
	m_pToolsBanner->SetContentAlignment(vgui::Label::a_center);
	m_pToolsBanner->SetVisible(false);

	m_pIconGrid = new CSpawnIconGrid(m_pCenterArea, "SpawnIconGrid");
	m_pUtilityDrawer = new CSpawnUtilityDrawer(m_pWorkspace, "UtilityDrawer", this);

	ReloadAllSpawnlists();
	SwitchTab(TAB_PROPS);
}

CSpawnMenuPanel::~CSpawnMenuPanel()
{
	if (g_pSpawnMenuPanel == this)
	{
		g_pSpawnMenuPanel = NULL;
	}
}

void CSpawnMenuPanel::ApplySchemeSettings(vgui::IScheme* pScheme)
{
	BaseClass::ApplySchemeSettings(pScheme);

	SetBorder(NULL);
	m_hHeaderFont = pScheme->GetFont("Default", false);

	if (m_pToolsBanner)
	{
		m_pToolsBanner->SetFont(m_hHeaderFont);
		m_pToolsBanner->SetFgColor(SpawnMenuColors::TextMuted());
		m_pToolsBanner->SetBgColor(SpawnMenuColors::CardBg());
	}
}

void CSpawnMenuPanel::PerformLayout()
{
	BaseClass::PerformLayout();

	int screenW, screenH;
	vgui::surface()->GetScreenSize(screenW, screenH);
	SetBounds(0, 0, screenW, screenH);

	const int outerPadX = MAX(16, screenW / 40);
	const int outerPadY = MAX(16, screenH / 32);

	int workW = MAX(400, screenW - outerPadX * 2);
	int workH = MAX(300, screenH - outerPadY * 2);
	m_pWorkspace->SetBounds(outerPadX, outerPadY, workW, workH);

	const int tabBarH = 36;
	m_pTabBar->SetBounds(0, 0, workW, tabBarH);

	const int tabW = 136;
	for (int i = 0; i < TAB_COUNT; ++i)
	{
		m_pTabButtons[i]->SetBounds(i * tabW, 0, tabW, tabBarH);
	}

	const int bodyY = tabBarH + 6;
	const int bodyH = MAX(100, workH - bodyY);

	int drawerW = m_pUtilityDrawer->GetDesiredWidth();
	m_pUtilityDrawer->SetBounds(workW - drawerW, bodyY, drawerW, bodyH);

	int splitW = MAX(200, workW - drawerW - 6);
	int leftW = clamp((int)(splitW * 0.25f), 180, 340);
	int centerX = leftW + 6;
	int centerW = MAX(120, splitW - centerX);

	m_pLeftSidebar->SetBounds(0, bodyY, leftW, bodyH);
	m_pSearchEntry->SetBounds(0, 0, leftW, 28);
	m_pCategoryTree->SetBounds(0, 34, leftW, MAX(40, bodyH - 34));

	m_pCenterArea->SetBounds(centerX, bodyY, centerW, bodyH);
	if (m_eActiveTab == TAB_TOOLS)
	{
		m_pToolsBanner->SetVisible(true);
		m_pToolsBanner->SetBounds(0, 0, centerW, 34);
		m_pIconGrid->SetBounds(0, 40, centerW, MAX(40, bodyH - 40));
	}
	else
	{
		m_pToolsBanner->SetVisible(false);
		m_pIconGrid->SetBounds(0, 0, centerW, bodyH);
	}
}

void CSpawnMenuPanel::PaintBackground()
{
	int w, t;
	GetSize(w, t);

	// Subtle darkened backdrop over live 3D world
	Color dim = SpawnMenuColors::BackdropDim();
	int nDimAlpha = (int)(dim.a() * (m_flFadeAlpha / 255.0f));
	vgui::surface()->DrawSetColor(dim.r(), dim.g(), dim.b(), nDimAlpha);
	vgui::surface()->DrawFilledRect(0, 0, w, t);

	// Dark header strip behind tab bar
	int wx, wy, ww, wt;
	m_pWorkspace->GetBounds(wx, wy, ww, wt);

	vgui::surface()->DrawSetColor(SpawnMenuColors::HeaderBg());
	vgui::surface()->DrawFilledRect(wx, wy, wx + ww, wy + 36);
	vgui::surface()->DrawSetColor(SpawnMenuColors::BorderIdle());
	vgui::surface()->DrawOutlinedRect(wx, wy, wx + ww, wy + 36);
}

void CSpawnMenuPanel::OnThink()
{
	BaseClass::OnThink();

	float flTarget = m_bOpen ? 255.0f : 0.0f;
	if (fabs(m_flFadeAlpha - flTarget) > 0.5f)
	{
		float flStep = gpGlobals->frametime * 2200.0f;
		if (m_flFadeAlpha < flTarget)
			m_flFadeAlpha = MIN(flTarget, m_flFadeAlpha + flStep);
		else
			m_flFadeAlpha = MAX(flTarget, m_flFadeAlpha - flStep);

		SetAlpha((int)m_flFadeAlpha);
		Repaint();
	}
	else
	{
		m_flFadeAlpha = flTarget;
		SetAlpha((int)m_flFadeAlpha);

		if (!m_bOpen && IsVisible())
		{
			SetVisible(false);
		}
	}
}

void CSpawnMenuPanel::OpenMenu()
{
	m_bOpen = true;
	m_flFadeAlpha = 255.0f;
	SetAlpha(255);
	SetVisible(true);
	SetMouseInputEnabled(true);
	SetKeyBoardInputEnabled(true);
	SetCursor(vgui::dc_arrow);

	MoveToFront();
	RequestFocus();

	// Modal surface traps all mouse and keyboard routing directly to spawnmenu and children
	vgui::input()->SetAppModalSurface(GetVPanel());
	vgui::surface()->UnlockCursor();
	vgui::surface()->SetCursor(vgui::dc_arrow);
	vgui::surface()->CalculateMouseVisible();

	m_pUtilityDrawer->SyncControls();
	InvalidateLayout();

	if (!m_bCatalogRequested)
	{
		RequestServerCatalog();
	}
}

bool CSpawnMenuPanel::IsSearchEntryFocused() const
{
	if (!m_pSearchEntry)
		return false;

	vgui::VPANEL hFocus = vgui::input()->GetFocus();
	if (!hFocus)
		return false;

	vgui::VPANEL hSearch = m_pSearchEntry->GetVPanel();
	return (hFocus == hSearch) || vgui::ipanel()->HasParent(hFocus, hSearch);
}

void CSpawnMenuPanel::CloseMenu(bool bFromKeyRelease)
{
	if (!m_bOpen)
	{
		SetMouseInputEnabled(false);
		SetKeyBoardInputEnabled(false);
		if (vgui::input()->GetAppModalSurface() == GetVPanel())
		{
			vgui::input()->ReleaseAppModalSurface();
		}
		return;
	}

	if (bFromKeyRelease && IsSearchEntryFocused())
		return;

	m_bOpen = false;
	m_flFadeAlpha = 0.0f;
	SetAlpha(0);
	SetVisible(false);
	SetMouseInputEnabled(false);
	SetKeyBoardInputEnabled(false);

	if (vgui::input()->GetAppModalSurface() == GetVPanel())
	{
		vgui::input()->ReleaseAppModalSurface();
	}

	vgui::surface()->LockCursor();
	vgui::surface()->SetCursor(vgui::dc_none);
	vgui::surface()->CalculateMouseVisible();
}

void CSpawnMenuPanel::OnKeyCodeTyped(vgui::KeyCode code)
{
	if (code == KEY_ESCAPE)
	{
		if (IsSearchEntryFocused())
		{
			RequestFocus();
			return;
		}
		CloseMenu(false);
		return;
	}

	if (code == KEY_ENTER && IsSearchEntryFocused())
	{
		RequestFocus();
		return;
	}

	BaseClass::OnKeyCodeTyped(code);
}

void CSpawnMenuPanel::OnCommand(const char* command)
{
	if (Q_strnicmp(command, "tab_", 4) == 0)
	{
		int nTab = atoi(command + 4);
		if (nTab >= 0 && nTab < TAB_COUNT)
		{
			SwitchTab((SpawnMenuTab_t)nTab);
		}
		return;
	}
	else if (Q_stricmp(command, "refresh_catalog") == 0)
	{
		ReloadAllSpawnlists();
		RequestServerCatalog();
		return;
	}

	BaseClass::OnCommand(command);
}

void CSpawnMenuPanel::OnTextChanged()
{
	m_pSearchEntry->GetText(m_szSearchFilter, sizeof(m_szSearchFilter));
	PopulateGrid();
}

void CSpawnMenuPanel::OnTreeViewItemSelected(int itemIndex)
{
	KeyValues* pData = m_pCategoryTree->GetItemData(itemIndex);
	if (pData)
	{
		V_strncpy(m_szActiveCategory, pData->GetString("CategoryPath", ""), sizeof(m_szActiveCategory));
	}
	else
	{
		m_szActiveCategory[0] = '\0';
	}

	m_pIconGrid->ResetScroll();
	PopulateGrid();
}

void CSpawnMenuPanel::OnToolSliderChanged(KeyValues* data)
{
	const char* pszPanel = data->GetString("panel", "");
	if (Q_stricmp(pszPanel, "IconSizeSlider") == 0)
	{
		m_pIconGrid->SetTileSize(data->GetInt("value", 96));
	}
}

void CSpawnMenuPanel::OnSpawnItemClicked(KeyValues* data)
{
	SpawnItemType_t eType = (SpawnItemType_t)data->GetInt("itemType", SPAWN_ITEM_PROP);
	const char* pszClass = data->GetString("classname", "");
	const char* pszModel = data->GetString("model", "");
	const char* pszVehicle = data->GetString("vehicle", "");

	char szCmd[512];
	switch (eType)
	{
	case SPAWN_ITEM_PROP:
		if (pszModel[0])
		{
			Q_snprintf(szCmd, sizeof(szCmd), "gm_spawn \"%s\"\n", pszModel);
			engine->ClientCmd_Unrestricted(szCmd);
		}
		break;

	case SPAWN_ITEM_WEAPON:
		if (pszClass[0])
		{
			Q_snprintf(szCmd, sizeof(szCmd), "gm_giveswep \"%s\"\n", pszClass);
			engine->ClientCmd_Unrestricted(szCmd);
		}
		break;

	case SPAWN_ITEM_NPC:
		if (pszClass[0])
		{
			const char* pszOverride = m_pUtilityDrawer->GetNpcWeaponOverride();
			if (pszOverride && pszOverride[0])
				Q_snprintf(szCmd, sizeof(szCmd), "gm_spawnnpc \"%s\" \"%s\"\n", pszClass, pszOverride);
			else if (data->GetString("weapon", "")[0])
				Q_snprintf(szCmd, sizeof(szCmd), "gm_spawnnpc \"%s\" \"%s\"\n", pszClass, data->GetString("weapon", ""));
			else
				Q_snprintf(szCmd, sizeof(szCmd), "gm_spawnnpc \"%s\"\n", pszClass);

			engine->ClientCmd_Unrestricted(szCmd);
		}
		break;

	case SPAWN_ITEM_VEHICLE:
		if (pszClass[0])
		{
			Q_snprintf(szCmd, sizeof(szCmd), "gm_spawnvehicle \"%s\" \"%s\" \"%s\"\n",
				pszClass, pszModel, pszVehicle);
			engine->ClientCmd_Unrestricted(szCmd);
		}
		break;

	case SPAWN_ITEM_ENTITY:
	default:
		if (pszClass[0])
		{
			Q_snprintf(szCmd, sizeof(szCmd), "gm_spawnsent \"%s\" \"%s\"\n", pszClass, pszModel);
			engine->ClientCmd_Unrestricted(szCmd);
		}
		break;
	}
}

SpawnItemType_t CSpawnMenuPanel::TabToItemType(SpawnMenuTab_t eTab)
{
	switch (eTab)
	{
	case TAB_WEAPONS:	return SPAWN_ITEM_WEAPON;
	case TAB_ENTITIES:	return SPAWN_ITEM_ENTITY;
	case TAB_NPCS:		return SPAWN_ITEM_NPC;
	case TAB_VEHICLES:	return SPAWN_ITEM_VEHICLE;
	case TAB_PROPS:
	case TAB_TOOLS:
	default:			return SPAWN_ITEM_PROP;
	}
}

void CSpawnMenuPanel::SwitchTab(SpawnMenuTab_t eTab)
{
	m_eActiveTab = eTab;
	m_szActiveCategory[0] = '\0';

	for (int i = 0; i < TAB_COUNT; ++i)
	{
		m_pTabButtons[i]->SetActiveTab(i == (int)eTab);
	}

	if (eTab == TAB_TOOLS)
	{
		m_pUtilityDrawer->SetExpanded(true);
	}

	RebuildCategoryTree();
	PopulateGrid();
	InvalidateLayout();
}

int CSpawnMenuPanel::FindOrCreateTreePath(const char* pszCategoryPath)
{
	int nParentIdx = m_pCategoryTree->GetRootItemIndex();
	if (!pszCategoryPath || !pszCategoryPath[0])
		return nParentIdx;

	char szCopy[256];
	V_strncpy(szCopy, pszCategoryPath, sizeof(szCopy));
	V_FixSlashes(szCopy, '/');

	char szAccumulated[256];
	szAccumulated[0] = '\0';

	char* pToken = szCopy;
	while (pToken && *pToken)
	{
		char* pSlash = strchr(pToken, '/');
		if (pSlash)
			*pSlash = '\0';

		if (pToken[0])
		{
			if (szAccumulated[0])
				V_strncat(szAccumulated, "/", sizeof(szAccumulated));
			V_strncat(szAccumulated, pToken, sizeof(szAccumulated));

			int nFoundIdx = -1;
			int nChildCount = m_pCategoryTree->GetNumChildren(nParentIdx);
			for (int c = 0; c < nChildCount; ++c)
			{
				int childIdx = m_pCategoryTree->GetChild(nParentIdx, c);
				KeyValues* pData = m_pCategoryTree->GetItemData(childIdx);
				if (pData && Q_stricmp(pData->GetString("Text", ""), pToken) == 0)
				{
					nFoundIdx = childIdx;
					break;
				}
			}

			if (nFoundIdx == -1)
			{
				KeyValuesAD pKV("TreeNode");
				pKV->SetString("Text", pToken);
				pKV->SetString("CategoryPath", szAccumulated);
				nFoundIdx = m_pCategoryTree->AddItem(pKV, nParentIdx);
				m_pCategoryTree->ApplyDarkNodeColors(nFoundIdx);
			}

			nParentIdx = nFoundIdx;
		}

		if (!pSlash)
			break;
		pToken = pSlash + 1;
	}

	return nParentIdx;
}

void CSpawnMenuPanel::RebuildCategoryTree()
{
	m_pCategoryTree->RemoveAll();

	const char* pszRootLabel = "All Props";
	switch (m_eActiveTab)
	{
	case TAB_WEAPONS:	pszRootLabel = "All Weapons"; break;
	case TAB_ENTITIES:	pszRootLabel = "All Entities"; break;
	case TAB_NPCS:		pszRootLabel = "All NPCs"; break;
	case TAB_VEHICLES:	pszRootLabel = "All Vehicles"; break;
	case TAB_TOOLS:		pszRootLabel = "All Spawnlists"; break;
	case TAB_PROPS:
	default:			pszRootLabel = "All Props"; break;
	}

	KeyValuesAD pRootKV("Root");
	pRootKV->SetString("Text", pszRootLabel);
	pRootKV->SetString("CategoryPath", "");
	int nRootIdx = m_pCategoryTree->AddItem(pRootKV, -1);
	m_pCategoryTree->ApplyDarkNodeColors(nRootIdx);

	SpawnItemType_t eTargetType = TabToItemType(m_eActiveTab);

	for (int i = 0; i < m_AllItems.Count(); ++i)
	{
		if (m_eActiveTab != TAB_TOOLS && m_AllItems[i].eType != eTargetType)
			continue;

		if (m_AllItems[i].szCategory[0])
		{
			FindOrCreateTreePath(m_AllItems[i].szCategory);
		}
	}

	m_pCategoryTree->ExpandItem(nRootIdx, true);
	m_pCategoryTree->AddSelectedItem(nRootIdx, true, false);
}

void CSpawnMenuPanel::PopulateGrid()
{
	m_pIconGrid->ClearItems();

	SpawnItemType_t eTargetType = TabToItemType(m_eActiveTab);
	int nCatLen = Q_strlen(m_szActiveCategory);
	bool bHasFilter = (m_szSearchFilter[0] != '\0');

	for (int i = 0; i < m_AllItems.Count(); ++i)
	{
		const SpawnItem_t& item = m_AllItems[i];
		if (m_eActiveTab != TAB_TOOLS && item.eType != eTargetType)
			continue;

		if (nCatLen > 0)
		{
			if (Q_strnicmp(item.szCategory, m_szActiveCategory, nCatLen) != 0)
				continue;
			if (item.szCategory[nCatLen] != '\0' && item.szCategory[nCatLen] != '/')
				continue;
		}

		if (bHasFilter)
		{
			bool bMatch =
				(Q_stristr(item.szDisplayName, m_szSearchFilter) != NULL) ||
				(Q_stristr(item.szClassName, m_szSearchFilter) != NULL) ||
				(Q_stristr(item.szModelPath, m_szSearchFilter) != NULL) ||
				(Q_stristr(item.szCategory, m_szSearchFilter) != NULL);

			if (!bMatch)
				continue;
		}

		m_pIconGrid->AddItem(item, this);
	}

	m_pIconGrid->InvalidateLayout();
}

void CSpawnMenuPanel::FormatFriendlyName(const char* pszRaw, char* pszOut, int nOutSize)
{
	if (!pszRaw || !pszRaw[0])
	{
		pszOut[0] = '\0';
		return;
	}

	const char* pBase = V_UnqualifiedFileName(pszRaw);
	char szWork[128];
	V_strncpy(szWork, pBase, sizeof(szWork));
	V_StripExtension(szWork, szWork, sizeof(szWork));

	// Strip common class prefixes for readable UI captions
	const char* pStart = szWork;
	if (Q_strnicmp(pStart, "npc_", 4) == 0)			pStart += 4;
	else if (Q_strnicmp(pStart, "weapon_", 7) == 0)	pStart += 7;
	else if (Q_strnicmp(pStart, "prop_vehicle_", 13) == 0) pStart += 13;
	else if (Q_strnicmp(pStart, "item_", 5) == 0)	pStart += 5;

	V_strncpy(pszOut, pStart, nOutSize);

	bool bCapNext = true;
	for (int i = 0; pszOut[i]; ++i)
	{
		if (pszOut[i] == '_' || pszOut[i] == '-')
		{
			pszOut[i] = ' ';
			bCapNext = true;
		}
		else if (bCapNext && pszOut[i] >= 'a' && pszOut[i] <= 'z')
		{
			pszOut[i] = (char)(pszOut[i] - 'a' + 'A');
			bCapNext = false;
		}
		else
		{
			bCapNext = false;
		}
	}
}

void CSpawnMenuPanel::AddOrMergeItem(const SpawnItem_t& item)
{
	for (int i = 0; i < m_AllItems.Count(); ++i)
	{
		SpawnItem_t& existing = m_AllItems[i];
		if (existing.eType != item.eType)
			continue;

		bool bSame = false;
		if (item.eType == SPAWN_ITEM_PROP && item.szModelPath[0] && existing.szModelPath[0])
		{
			bSame = (Q_stricmp(existing.szModelPath, item.szModelPath) == 0);
		}
		else if (item.szClassName[0] && existing.szClassName[0])
		{
			bSame = (Q_stricmp(existing.szClassName, item.szClassName) == 0);
		}

		if (bSame)
		{
			// Fill in missing model path from scripts/server if static entry omitted it
			if (!existing.szModelPath[0] && item.szModelPath[0])
				V_strncpy(existing.szModelPath, item.szModelPath, sizeof(existing.szModelPath));
			if (!existing.szVehicleScript[0] && item.szVehicleScript[0])
				V_strncpy(existing.szVehicleScript, item.szVehicleScript, sizeof(existing.szVehicleScript));
			return;
		}
	}

	m_AllItems.AddToTail(item);
}

void CSpawnMenuPanel::ReloadAllSpawnlists()
{
	m_AllItems.Purge();

	ParseSpawnlistDirectory();
	ScanWeaponScripts();
	ScanVehicleScripts();

	CUtlVector< SpawnItem_t > weapons;
	for (int i = 0; i < m_AllItems.Count(); ++i)
	{
		if (m_AllItems[i].eType == SPAWN_ITEM_WEAPON)
			weapons.AddToTail(m_AllItems[i]);
	}
	m_pUtilityDrawer->SetDiscoveredWeapons(weapons);
}

//-----------------------------------------------------------------------------
// Purpose: Runtime parser for all scripts/spawnlists/*.txt KeyValues files
//-----------------------------------------------------------------------------
void CSpawnMenuPanel::ParseSpawnlistDirectory()
{
	if (!g_pFullFileSystem)
		return;

	FileFindHandle_t hFind = FILESYSTEM_INVALID_FIND_HANDLE;
	const char* pszFile = g_pFullFileSystem->FindFirstEx("scripts/spawnlists/*.txt", "GAME", &hFind);
	while (pszFile)
	{
		if (!g_pFullFileSystem->FindIsDirectory(hFind))
		{
			char szFullPath[MAX_PATH];
			Q_snprintf(szFullPath, sizeof(szFullPath), "scripts/spawnlists/%s", pszFile);

			KeyValuesAD pKV("Spawnlist");
			if (pKV->LoadFromFile(g_pFullFileSystem, szFullPath, "GAME"))
			{
				const char* pszRootCat = pKV->GetString("name", "");
				if (!pszRootCat[0])
				{
					char szFallbackName[128];
					FormatFriendlyName(pszFile, szFallbackName, sizeof(szFallbackName));
					ParseSpawnlistKeyValues(pKV, szFallbackName, SPAWN_ITEM_PROP);
				}
				else
				{
					ParseSpawnlistKeyValues(pKV, pszRootCat, SPAWN_ITEM_PROP);
				}
			}
		}

		pszFile = g_pFullFileSystem->FindNext(hFind);
	}

	if (hFind != FILESYSTEM_INVALID_FIND_HANDLE)
	{
		g_pFullFileSystem->FindClose(hFind);
	}
}

void CSpawnMenuPanel::ParseSpawnlistKeyValues(KeyValues* pKV, const char* pszParentCategory, SpawnItemType_t eDefaultType)
{
	if (!pKV)
		return;

	for (KeyValues* pSub = pKV->GetFirstSubKey(); pSub != NULL; pSub = pSub->GetNextKey())
	{
		const char* pszKey = pSub->GetName();

		if (Q_stricmp(pszKey, "category") == 0 || Q_stricmp(pszKey, "folder") == 0 || Q_stricmp(pszKey, "subcategories") == 0)
		{
			const char* pszCatName = pSub->GetString("name", pszKey);
			char szNextCat[256];
			if (pszParentCategory && pszParentCategory[0] && Q_stricmp(pszKey, "subcategories") != 0)
				Q_snprintf(szNextCat, sizeof(szNextCat), "%s/%s", pszParentCategory, pszCatName);
			else if (Q_stricmp(pszKey, "subcategories") == 0)
				V_strncpy(szNextCat, pszParentCategory ? pszParentCategory : "", sizeof(szNextCat));
			else
				V_strncpy(szNextCat, pszCatName, sizeof(szNextCat));

			const char* pszTypeStr = pSub->GetString("type", "");
			SpawnItemType_t eSubType = eDefaultType;
			if (Q_stricmp(pszTypeStr, "weapons") == 0 || Q_stricmp(pszTypeStr, "weapon") == 0)			eSubType = SPAWN_ITEM_WEAPON;
			else if (Q_stricmp(pszTypeStr, "npcs") == 0 || Q_stricmp(pszTypeStr, "npc") == 0)		eSubType = SPAWN_ITEM_NPC;
			else if (Q_stricmp(pszTypeStr, "entities") == 0 || Q_stricmp(pszTypeStr, "entity") == 0)	eSubType = SPAWN_ITEM_ENTITY;
			else if (Q_stricmp(pszTypeStr, "vehicles") == 0 || Q_stricmp(pszTypeStr, "vehicle") == 0)	eSubType = SPAWN_ITEM_VEHICLE;
			else if (Q_stricmp(pszTypeStr, "props") == 0 || Q_stricmp(pszTypeStr, "prop") == 0)		eSubType = SPAWN_ITEM_PROP;

			ParseSpawnlistKeyValues(pSub, szNextCat, eSubType);
		}
		else if (Q_stricmp(pszKey, "item") == 0 || Q_stricmp(pszKey, "model") == 0 ||
			Q_stricmp(pszKey, "npc") == 0 || Q_stricmp(pszKey, "weapon") == 0 ||
			Q_stricmp(pszKey, "entity") == 0 || Q_stricmp(pszKey, "vehicle") == 0)
		{
			SpawnItem_t item;
			item.eType = eDefaultType;
			if (Q_stricmp(pszKey, "npc") == 0)			item.eType = SPAWN_ITEM_NPC;
			else if (Q_stricmp(pszKey, "weapon") == 0)	item.eType = SPAWN_ITEM_WEAPON;
			else if (Q_stricmp(pszKey, "entity") == 0)	item.eType = SPAWN_ITEM_ENTITY;
			else if (Q_stricmp(pszKey, "vehicle") == 0)	item.eType = SPAWN_ITEM_VEHICLE;

			if (pSub->GetDataType() == KeyValues::TYPE_STRING)
			{
				const char* pszVal = pSub->GetString();
				if (Q_stristr(pszVal, ".mdl"))
				{
					V_strncpy(item.szModelPath, pszVal, sizeof(item.szModelPath));
					V_strncpy(item.szClassName, "prop_physics", sizeof(item.szClassName));
					FormatFriendlyName(pszVal, item.szDisplayName, sizeof(item.szDisplayName));
				}
				else
				{
					V_strncpy(item.szClassName, pszVal, sizeof(item.szClassName));
					FormatFriendlyName(pszVal, item.szDisplayName, sizeof(item.szDisplayName));
				}
			}
			else
			{
				const char* pszTypeOverride = pSub->GetString("type", "");
				if (Q_stricmp(pszTypeOverride, "npc") == 0)				item.eType = SPAWN_ITEM_NPC;
				else if (Q_stricmp(pszTypeOverride, "weapon") == 0)		item.eType = SPAWN_ITEM_WEAPON;
				else if (Q_stricmp(pszTypeOverride, "entity") == 0)		item.eType = SPAWN_ITEM_ENTITY;
				else if (Q_stricmp(pszTypeOverride, "vehicle") == 0)	item.eType = SPAWN_ITEM_VEHICLE;
				else if (Q_stricmp(pszTypeOverride, "prop") == 0)		item.eType = SPAWN_ITEM_PROP;

				V_strncpy(item.szClassName, pSub->GetString("classname", ""), sizeof(item.szClassName));
				V_strncpy(item.szModelPath, pSub->GetString("model", ""), sizeof(item.szModelPath));
				V_strncpy(item.szWeaponOverride, pSub->GetString("weapon", ""), sizeof(item.szWeaponOverride));
				V_strncpy(item.szVehicleScript, pSub->GetString("vehiclescript", ""), sizeof(item.szVehicleScript));

				const char* pszName = pSub->GetString("name", "");
				if (pszName[0])
					V_strncpy(item.szDisplayName, pszName, sizeof(item.szDisplayName));
				else
					FormatFriendlyName(item.szClassName[0] ? item.szClassName : item.szModelPath, item.szDisplayName, sizeof(item.szDisplayName));
			}

			V_strncpy(item.szCategory, pszParentCategory ? pszParentCategory : "General", sizeof(item.szCategory));
			AddOrMergeItem(item);
		}
		else if (Q_stricmp(pszKey, "props") == 0 || Q_stricmp(pszKey, "weapons") == 0 ||
			Q_stricmp(pszKey, "entities") == 0 || Q_stricmp(pszKey, "npcs") == 0 ||
			Q_stricmp(pszKey, "vehicles") == 0)
		{
			SpawnItemType_t eSectionType = eDefaultType;
			if (Q_stricmp(pszKey, "weapons") == 0)		eSectionType = SPAWN_ITEM_WEAPON;
			else if (Q_stricmp(pszKey, "entities") == 0)eSectionType = SPAWN_ITEM_ENTITY;
			else if (Q_stricmp(pszKey, "npcs") == 0)	eSectionType = SPAWN_ITEM_NPC;
			else if (Q_stricmp(pszKey, "vehicles") == 0)eSectionType = SPAWN_ITEM_VEHICLE;
			else											eSectionType = SPAWN_ITEM_PROP;

			ParseSpawnlistKeyValues(pSub, pszParentCategory, eSectionType);
		}
	}
}

//-----------------------------------------------------------------------------
// Purpose: Automatically discover all weapons from scripts/weapon_*.txt
//-----------------------------------------------------------------------------
void CSpawnMenuPanel::ScanWeaponScripts()
{
	if (!g_pFullFileSystem)
		return;

	FileFindHandle_t hFind = FILESYSTEM_INVALID_FIND_HANDLE;
	const char* pszFile = g_pFullFileSystem->FindFirstEx("scripts/weapon_*.txt", "GAME", &hFind);
	while (pszFile)
	{
		if (!g_pFullFileSystem->FindIsDirectory(hFind))
		{
			char szPath[MAX_PATH];
			Q_snprintf(szPath, sizeof(szPath), "scripts/%s", pszFile);

			char szClassName[128];
			V_strncpy(szClassName, pszFile, sizeof(szClassName));
			V_StripExtension(szClassName, szClassName, sizeof(szClassName));

			KeyValuesAD pKV("WeaponData");
			if (pKV->LoadFromFile(g_pFullFileSystem, szPath, "GAME"))
			{
				SpawnItem_t item;
				item.eType = SPAWN_ITEM_WEAPON;
				item.bDiscoveredDynamically = true;
				V_strncpy(item.szClassName, szClassName, sizeof(item.szClassName));
				V_strncpy(item.szModelPath, pKV->GetString("playermodel", ""), sizeof(item.szModelPath));

				const char* pszPrintName = pKV->GetString("printname", "");
				if (pszPrintName[0] && pszPrintName[0] != '#')
					V_strncpy(item.szDisplayName, pszPrintName, sizeof(item.szDisplayName));
				else
					FormatFriendlyName(szClassName, item.szDisplayName, sizeof(item.szDisplayName));

				V_strncpy(item.szCategory, "Weapon Scripts", sizeof(item.szCategory));
				AddOrMergeItem(item);
			}
		}
		pszFile = g_pFullFileSystem->FindNext(hFind);
	}

	if (hFind != FILESYSTEM_INVALID_FIND_HANDLE)
	{
		g_pFullFileSystem->FindClose(hFind);
	}
}

//-----------------------------------------------------------------------------
// Purpose: Automatically discover vehicle scripts from scripts/vehicles/*.txt
//-----------------------------------------------------------------------------
void CSpawnMenuPanel::ScanVehicleScripts()
{
	if (!g_pFullFileSystem)
		return;

	FileFindHandle_t hFind = FILESYSTEM_INVALID_FIND_HANDLE;
	const char* pszFile = g_pFullFileSystem->FindFirstEx("scripts/vehicles/*.txt", "GAME", &hFind);
	while (pszFile)
	{
		if (!g_pFullFileSystem->FindIsDirectory(hFind))
		{
			char szScriptPath[MAX_PATH];
			Q_snprintf(szScriptPath, sizeof(szScriptPath), "scripts/vehicles/%s", pszFile);

			SpawnItem_t item;
			item.eType = SPAWN_ITEM_VEHICLE;
			item.bDiscoveredDynamically = true;
			V_strncpy(item.szVehicleScript, szScriptPath, sizeof(item.szVehicleScript));

			if (Q_stristr(pszFile, "airboat"))
			{
				V_strncpy(item.szClassName, "prop_vehicle_airboat", sizeof(item.szClassName));
				V_strncpy(item.szModelPath, "models/airboat.mdl", sizeof(item.szModelPath));
			}
			else if (Q_stristr(pszFile, "apc"))
			{
				V_strncpy(item.szClassName, "prop_vehicle_drivable_apc", sizeof(item.szClassName));
				V_strncpy(item.szModelPath, "models/combine_apc.mdl", sizeof(item.szModelPath));
			}
			else
			{
				V_strncpy(item.szClassName, "prop_vehicle_jeep", sizeof(item.szClassName));
				V_strncpy(item.szModelPath, "models/buggy.mdl", sizeof(item.szModelPath));
			}

			FormatFriendlyName(pszFile, item.szDisplayName, sizeof(item.szDisplayName));
			V_strncpy(item.szCategory, "Vehicle Scripts", sizeof(item.szCategory));
			AddOrMergeItem(item);
		}
		pszFile = g_pFullFileSystem->FindNext(hFind);
	}

	if (hFind != FILESYSTEM_INVALID_FIND_HANDLE)
	{
		g_pFullFileSystem->FindClose(hFind);
	}
}

void CSpawnMenuPanel::RequestServerCatalog()
{
	if (engine && engine->IsConnected())
	{
		m_bCatalogRequested = true;
		engine->ClientCmd_Unrestricted("gm_request_catalog\n");
	}
}

void CSpawnMenuPanel::BeginServerCatalogSync()
{
	// Keeps existing static spawnlists intact while server streams live C++ classes
}

void CSpawnMenuPanel::ReceiveServerCatalogEntry(SpawnItemType_t eType, const char* pszClassName, const char* pszModelPath, const char* pszCategory)
{
	if (!pszClassName || !pszClassName[0])
		return;

	SpawnItem_t item;
	item.eType = eType;
	item.bDiscoveredDynamically = true;
	V_strncpy(item.szClassName, pszClassName, sizeof(item.szClassName));
	V_strncpy(item.szModelPath, pszModelPath ? pszModelPath : "", sizeof(item.szModelPath));
	FormatFriendlyName(pszClassName, item.szDisplayName, sizeof(item.szDisplayName));
	V_strncpy(item.szCategory, (pszCategory && pszCategory[0]) ? pszCategory : "Discovered C++ Classes", sizeof(item.szCategory));

	AddOrMergeItem(item);
}

void CSpawnMenuPanel::EndServerCatalogSync()
{
	CUtlVector< SpawnItem_t > weapons;
	for (int i = 0; i < m_AllItems.Count(); ++i)
	{
		if (m_AllItems[i].eType == SPAWN_ITEM_WEAPON)
			weapons.AddToTail(m_AllItems[i]);
	}
	m_pUtilityDrawer->SetDiscoveredWeapons(weapons);

	RebuildCategoryTree();
	PopulateGrid();
}

//-----------------------------------------------------------------------------
// Purpose: UserMessage receiver for server-discovered NPCs/weapons/entities
//-----------------------------------------------------------------------------
static void __MsgFunc_SpawnMenuCatalog(bf_read& msg)
{
	CSpawnMenuPanel* pPanel = GetSpawnMenuPanel();
	if (!pPanel)
		return;

	int nAction = msg.ReadByte();
	if (nAction == 0)
	{
		pPanel->BeginServerCatalogSync();
	}
	else if (nAction == 1)
	{
		SpawnItemType_t eType = (SpawnItemType_t)msg.ReadByte();
		char szClassName[128];
		char szModelPath[MAX_PATH];
		char szCategory[128];
		msg.ReadString(szClassName, sizeof(szClassName));
		msg.ReadString(szModelPath, sizeof(szModelPath));
		msg.ReadString(szCategory, sizeof(szCategory));

		pPanel->ReceiveServerCatalogEntry(eType, szClassName, szModelPath, szCategory);
	}
	else if (nAction == 2)
	{
		pPanel->EndServerCatalogSync();
	}
}

//-----------------------------------------------------------------------------
// Purpose: Global Lifecycle & ConCommands
//-----------------------------------------------------------------------------
CSpawnMenuPanel* GetSpawnMenuPanel()
{
	if (!g_pSpawnMenuPanel)
	{
		vgui::VPANEL root = VGui_GetClientDLLRootPanel();
		if (root)
		{
			g_pSpawnMenuPanel = new CSpawnMenuPanel(root);
		}
	}
	return g_pSpawnMenuPanel;
}

void SpawnMenu_Init()
{
	SpawnIconBaker().Init();
	HOOK_MESSAGE(SpawnMenuCatalog);
	GetSpawnMenuPanel();
}

void SpawnMenu_Shutdown()
{
	SpawnIconBaker().Shutdown();
	if (g_pSpawnMenuPanel)
	{
		g_pSpawnMenuPanel->MarkForDeletion();
		g_pSpawnMenuPanel = NULL;
	}
}

void SpawnMenu_OnLevelInit()
{
	if (g_pSpawnMenuPanel)
	{
		g_pSpawnMenuPanel->CloseMenu(false);
		g_pSpawnMenuPanel->ReloadAllSpawnlists();
		g_pSpawnMenuPanel->RequestServerCatalog();
	}
}

ConVar gm_spawnmenu_toggle("gm_spawnmenu_toggle", "0", FCVAR_ARCHIVE, "If 1, pressing Q toggles the spawnmenu open/closed instead of holding.");

void SpawnMenu_OnMenuDown()
{
	CSpawnMenuPanel* pPanel = GetSpawnMenuPanel();
	if (pPanel)
	{
		if (gm_spawnmenu_toggle.GetBool())
		{
			if (pPanel->IsMenuOpen())
			{
				pPanel->CloseMenu(false);
			}
			else
			{
				pPanel->OpenMenu();
			}
		}
		else
		{
			pPanel->OpenMenu();
		}
	}
}

void SpawnMenu_OnMenuUp()
{
	if (gm_spawnmenu_toggle.GetBool())
		return;

	if (g_pSpawnMenuPanel)
	{
		g_pSpawnMenuPanel->CloseMenu(true);
	}
}

CON_COMMAND(gm_rebuild_spawnicons, "Forces all active spawnicons to re-render from 3D models to disk.")
{
	SpawnIconBaker().ClearQueue();
	SpawnIconBaker().RebuildAllActiveIcons();
	Msg("SpawnMenu: Queued active spawnicons for 3D re-baking.\n");
}

CON_COMMAND(gm_spawnmenu_reload, "Reloads scripts/spawnlists/*.txt and refreshes the dynamic server catalog.")
{
	CSpawnMenuPanel* pPanel = GetSpawnMenuPanel();
	if (pPanel)
	{
		pPanel->ReloadAllSpawnlists();
		pPanel->RequestServerCatalog();
		pPanel->InvalidateLayout();
	}
}
