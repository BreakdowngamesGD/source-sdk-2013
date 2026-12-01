//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Source VGUI CHudElement drawing RVB ground, boat, helicopter, and
//          gunner HUD telemetry, damage schematic, reticle, and status hints.
//          Ported from lua/rvb/cl_hud.lua & cl_weapons.lua & sh_mbt.lua.
//
//=============================================================================//
#ifndef HUD_RVB_H
#define HUD_RVB_H
#ifdef _WIN32
#pragma once
#endif

#include "hudelement.h"
#include <vgui_controls/Panel.h>

class C_RVBBase;
class C_RVBHeli;
class C_RVBBoat;

class CHudRVB : public CHudElement, public vgui::Panel
{
	DECLARE_CLASS_SIMPLE( CHudRVB, vgui::Panel );
public:
	CHudRVB( const char *pElementName );
	virtual ~CHudRVB();

	virtual void Init();
	virtual void VidInit();
	virtual bool ShouldDraw();
	virtual void Paint();

protected:
	void PaintGroundHUD( C_RVBBase *pVeh, int seatIdx, int scrW, int scrH );
	void PaintDamageSchematic( C_RVBBase *pVeh, int x, int y );
	void PaintHeliHUD( C_RVBHeli *pHeli, int seatIdx, int scrW, int scrH );
	void PaintBoatHUD( C_RVBBoat *pBoat, int seatIdx, int scrW, int scrH );
	void PaintGunnerHUD( C_RVBBase *pVeh, int seatIdx, int scrW, int scrH );

	void DrawOutlinedText( vgui::HFont font, int x, int y, Color col, int align, const char *text );

protected:
	vgui::HFont m_hFontBig;
	vgui::HFont m_hFontMed;
	vgui::HFont m_hFontSmall;
};

#endif // HUD_RVB_H
