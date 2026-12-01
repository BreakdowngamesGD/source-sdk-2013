//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Source VGUI2 dialogs replacing GMod Sandbox spawnmenu, context tune
//          panel, and Wheel Changer tool panel:
//          - CRVBSpawnMenu ("rvb_menu")
//          - CRVBTunePanel ("rvb_tune")
//          - CRVBWheelMenu ("rvb_wheels_menu")
//
//=============================================================================//
#ifndef VGUI_RVB_PANELS_H
#define VGUI_RVB_PANELS_H
#ifdef _WIN32
#pragma once
#endif

#include <vgui/VGUI.h>

void RVB_CreateVGUIPanels( vgui::VPANEL parent );
void RVB_DestroyVGUIPanels();

void RVB_ToggleSpawnMenu();
void RVB_ToggleTunePanel();
void RVB_ToggleWheelMenu();

#endif // VGUI_RVB_PANELS_H
