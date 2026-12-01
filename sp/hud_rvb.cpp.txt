//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Source VGUI CHudElement implementing full RVB dashboard, damage
//          schematic, helicopter ADI/VSI/AGL/pipper, boat abilities, and
//          gunner reticle/ammo/thermal/smoke HUD.
//
//=============================================================================//
#include "cbase.h"
#include "hud_rvb.h"
#include "c_rvb_base.h"
#include "c_rvb_wheeled.h"
#include "c_rvb_boat.h"
#include "c_rvb_heli.h"
#include "rvb_thermal.h"
#include "rvb/rvb_weapons_shared.h"
#include "rvb/rvb_emergency.h"
#include "hud_macros.h"
#include "iclientmode.h"
#include <vgui/ISurface.h>
#include <vgui/IScheme.h>
#include <vgui/ILocalize.h>
#include "view.h"
#include "cdll_util.h"

#include "tier0/memdbgon.h"

// Defined in the client's view code; not declared in the headers this build pulls in
extern int ScreenTransform(const Vector& point, Vector& screen);

using namespace vgui;

ConVar rvb_units_mph( "rvb_units_mph", "0", FCVAR_ARCHIVE, "Show speed in MPH instead of KM/H" );

DECLARE_HUDELEMENT( CHudRVB );

CHudRVB::CHudRVB( const char *pElementName ) : CHudElement( pElementName ), BaseClass( NULL, "HudRVB" )
{
	vgui::Panel *pParent = g_pClientMode->GetViewport();
	SetParent( pParent );
	SetHiddenBits( HIDEHUD_PLAYERDEAD | HIDEHUD_MISCSTATUS );
	SetPaintBackgroundEnabled( false );
	m_hFontBig = INVALID_FONT;
	m_hFontMed = INVALID_FONT;
	m_hFontSmall = INVALID_FONT;
}

CHudRVB::~CHudRVB()
{
}

void CHudRVB::Init()
{
	SetBounds( 0, 0, ScreenWidth(), ScreenHeight() );
}

void CHudRVB::VidInit()
{
	SetBounds( 0, 0, ScreenWidth(), ScreenHeight() );
	IScheme *pScheme = scheme()->GetIScheme( GetScheme() );
	if ( pScheme )
	{
		m_hFontBig = pScheme->GetFont( "HudNumbers", true );
		m_hFontMed = pScheme->GetFont( "HudDefault", true );
		m_hFontSmall = pScheme->GetFont( "Default", true );
	}
}

bool CHudRVB::ShouldDraw()
{
	if ( !rvb_hud.GetBool() || !CHudElement::ShouldDraw() )
		return false;
	C_BasePlayer *pLP = C_BasePlayer::GetLocalPlayer();
	return ( RVB_GetClientPlayerVehicle( pLP ) != NULL );
}

void CHudRVB::DrawOutlinedText( HFont font, int x, int y, Color col, int align, const char *text )
{
	if ( font == INVALID_FONT || !text || !text[0] ) return;
	wchar_t wbuf[256];
	g_pVGuiLocalize->ConvertANSIToUnicode( text, wbuf, sizeof( wbuf ) );
	int tw = 0, th = 0;
	surface()->GetTextSize( font, wbuf, tw, th );
	int drawX = x;
	if ( align == 1 ) drawX -= tw / 2;
	else if ( align == 2 ) drawX -= tw;

	surface()->DrawSetTextFont( font );
	surface()->DrawSetTextColor( 0, 0, 0, 210 );
	surface()->DrawSetTextPos( drawX + 1, y + 1 );
	surface()->DrawPrintText( wbuf, wcslen( wbuf ) );

	surface()->DrawSetTextColor( col );
	surface()->DrawSetTextPos( drawX, y );
	surface()->DrawPrintText( wbuf, wcslen( wbuf ) );
}

void CHudRVB::PaintDamageSchematic( C_RVBBase *pVeh, int x, int y )
{
	const int W = 136, H = 94;
	surface()->DrawSetColor( 10, 12, 14, 170 );
	surface()->DrawFilledRect( x, y, x + W, y + H );

	// Chassis health color (green -> amber -> red)
	float hp = pVeh->GetHealthFrac();
	Color chCol = ( hp > 0.6f ) ? Color( 110, 220, 120, 220 ) : ( hp > 0.3f ? Color( 255, 190, 60, 220 ) : Color( 255, 70, 60, 220 ) );
	surface()->DrawSetColor( chCol );
	surface()->DrawOutlinedRect( x + 36, y + 12, x + W - 36, y + H - 14 );

	// Wheel boxes if wheeled
	C_RVBWheeled *pWh = dynamic_cast<C_RVBWheeled *>( pVeh );
	if ( pWh && pVeh->GetSpec() )
	{
		const RVBVehicleSpec_t *pSpec = pVeh->GetSpec();
		for ( int i = 0; i < pSpec->numWheels && i < RVB_MAX_WHEELS; ++i )
		{
			const RVBWheelSpec_t &ws = pSpec->wheels[i];
			int wx = ( ws.pos.y >= 0.0f ) ? ( x + 22 ) : ( x + W - 32 );
			int wy = y + 24 + ( clamp( ws.axle - 1, 0, 3 ) * 22 );
			bool off = ( pWh->m_nWheelOffBits & ( 1 << i ) ) != 0;
			bool blown = ( pWh->m_nWheelBlownBits & ( 1 << i ) ) != 0;
			Color wc = off ? Color( 70, 70, 70, 160 ) : ( blown ? Color( 255, 70, 60, 230 ) : Color( 130, 225, 130, 230 ) );
			surface()->DrawSetColor( wc );
			surface()->DrawFilledRect( wx, wy, wx + 10, wy + 16 );
		}
	}

	char buf[32];
	Q_snprintf( buf, sizeof( buf ), "ENG %d%%", (int)( pVeh->GetComponentFrac( RVB_COMP_ENGINE ) * 100.0f ) );
	DrawOutlinedText( m_hFontSmall, x + W / 2, y + 28, pVeh->GetComponentFrac( RVB_COMP_ENGINE ) < 0.4f ? Color( 255, 90, 70 ) : Color( 220, 225, 220 ), 1, buf );

	if ( pVeh->GetSpec() && pVeh->GetSpec()->era.enabled )
	{
		Q_snprintf( buf, sizeof( buf ), "ERA %d/%d", pVeh->m_nERALeft[0], pVeh->m_nERALeft[1] );
		DrawOutlinedText( m_hFontSmall, x + W / 2, y + 48, Color( 255, 200, 90 ), 1, buf );
	}
}

void CHudRVB::PaintGroundHUD( C_RVBBase *pVeh, int seatIdx, int scrW, int scrH )
{
	const RVBVehicleSpec_t *pSpec = pVeh->GetSpec();
	if ( !pSpec ) return;

	int panelW = 310, panelH = 120;
	int x = scrW - panelW - 24;
	int y = scrH - panelH - 24;

	surface()->DrawSetColor( 10, 12, 14, 185 );
	surface()->DrawFilledRect( x, y, x + panelW, y + panelH );

	float speedMS = pVeh->GetAbsVelocity().Length() * RVB_UNIT;
	bool mph = rvb_units_mph.GetBool();
	int dispSpeed = (int)roundf( speedMS * ( mph ? RVB_MS_TO_MPH : RVB_MS_TO_KMH ) );

	char spdStr[32];
	Q_snprintf( spdStr, sizeof( spdStr ), "%d", dispSpeed );
	DrawOutlinedText( m_hFontBig, x + 16, y + 12, Color( 245, 245, 240 ), 0, spdStr );
	DrawOutlinedText( m_hFontSmall, x + 98, y + 26, Color( 160, 170, 165 ), 0, mph ? "MPH" : "KM/H" );

	// Gear & range
	int g = pVeh->GetGear();
	char gearBuf[24];
	if ( g < 0 ) Q_strncpy( gearBuf, "R", sizeof( gearBuf ) );
	else if ( g == 0 ) Q_strncpy( gearBuf, "N", sizeof( gearBuf ) );
	else Q_snprintf( gearBuf, sizeof( gearBuf ), "%d", g );
	if ( pSpec->transmission.numRanges > 1 && pVeh->GetRange() >= 0 && pVeh->GetRange() < pSpec->transmission.numRanges )
	{
		char tmp[32];
		Q_snprintf( tmp, sizeof( tmp ), "%s (%s)", gearBuf, pSpec->transmission.ranges[pVeh->GetRange()].name );
		Q_strncpy( gearBuf, tmp, sizeof( gearBuf ) );
	}
	DrawOutlinedText( m_hFontMed, x + panelW - 18, y + 16, Color( 255, 200, 80 ), 2, gearBuf );

	// RPM bar
	float redline = MAX( pSpec->engine.redlineRPM, 1000.0f );
	float rpmFrac = clamp( (float)pVeh->GetEngineRPM() / redline, 0.0f, 1.0f );
	surface()->DrawSetColor( 35, 38, 42, 220 );
	surface()->DrawFilledRect( x + 16, y + 54, x + panelW - 16, y + 64 );
	Color rpmCol = ( rpmFrac > 0.85f ) ? Color( 255, 70, 60, 240 ) : Color( 235, 195, 70, 240 );
	surface()->DrawSetColor( rpmCol );
	surface()->DrawFilledRect( x + 16, y + 54, x + 16 + (int)( ( panelW - 32 ) * rpmFrac ), y + 64 );

	// Fuel & Engine Temp
	char infoLine[96];
	float fuelFrac = clamp( pVeh->GetFuel() / MAX( pSpec->fuelCapacity, 1.0f ), 0.0f, 1.0f );
	Q_snprintf( infoLine, sizeof( infoLine ), "FUEL %d%%    TEMP %dC", (int)( fuelFrac * 100.0f ), (int)pVeh->GetEngineTemp() );
	DrawOutlinedText( m_hFontSmall, x + 16, y + 72, pVeh->GetEngineTemp() > 110.0f ? Color( 255, 90, 70 ) : Color( 210, 215, 210 ), 0, infoLine );

	// Indicators above panel
	char flagsBuf[128] = "";
	if ( !pVeh->GetEngineOn() ) Q_strncat( flagsBuf, "[ENG OFF] ", sizeof( flagsBuf ) );
	if ( pVeh->GetLightMode() > 0 ) Q_strncat( flagsBuf, pVeh->GetLightMode() >= 2 ? "HI-BEAM " : "LIGHTS ", sizeof( flagsBuf ) );
	if ( pVeh->GetEmergencyOn() ) Q_strncat( flagsBuf, "CODE 3 ", sizeof( flagsBuf ) );
	if ( pVeh->GetAWD() ) Q_strncat( flagsBuf, "AWD ", sizeof( flagsBuf ) );
	if ( pVeh->GetDiffLock() ) Q_strncat( flagsBuf, "DIFF-LOCK ", sizeof( flagsBuf ) );
	if ( pVeh->GetBurning() ) Q_strncat( flagsBuf, "FIRE! ", sizeof( flagsBuf ) );
	if ( flagsBuf[0] )
		DrawOutlinedText( m_hFontSmall, x, y - 40, Color( 255, 200, 80 ), 0, flagsBuf );

	char seatBuf[64];
	Q_snprintf( seatBuf, sizeof( seatBuf ), "Seat %d / %d  [1-9 switch]%s", seatIdx, pVeh->GetSeatCount(), pVeh->GetLocked() ? "  LOCKED" : "" );
	DrawOutlinedText( m_hFontSmall, x, y - 20, pVeh->GetLocked() ? Color( 255, 190, 60 ) : Color( 180, 185, 180 ), 0, seatBuf );

	PaintDamageSchematic( pVeh, x - 148, scrH - 118 );
}

void CHudRVB::PaintBoatHUD( C_RVBBoat *pBoat, int seatIdx, int scrW, int scrH )
{
	PaintGroundHUD( pBoat, seatIdx, scrW, scrH );
	const RVBBoatSpec_t &B = pBoat->GetSpec()->boat;
	if ( B.numAbilities <= 0 ) return;

	int x = 24;
	int h = 22;
	int top = scrH - 40 - B.numAbilities * h;
	surface()->DrawSetColor( 10, 12, 14, 175 );
	surface()->DrawFilledRect( x, top - 24, x + 230, top + B.numAbilities * h + 8 );
	DrawOutlinedText( m_hFontSmall, x + 8, top - 18, Color( 160, 170, 165 ), 0, "[MWHEEL] select  [rvb_boat_ability]" );

	for ( int i = 0; i < B.numAbilities; ++i )
	{
		bool sel = ( i == pBoat->GetAbilitySel() );
		if ( sel )
		{
			surface()->DrawSetColor( 255, 190, 60, 65 );
			surface()->DrawFilledRect( x + 4, top + i * h, x + 226, top + ( i + 1 ) * h - 2 );
		}
		DrawOutlinedText( m_hFontSmall, x + 10, top + i * h + 2, sel ? Color( 255, 210, 120 ) : Color( 220, 230, 220 ), 0, B.abilities[i] );
	}
}

void CHudRVB::PaintHeliHUD( C_RVBHeli *pHeli, int seatIdx, int scrW, int scrH )
{
	PaintGroundHUD( pHeli, seatIdx, scrW, scrH );
	if ( seatIdx != 1 || !pHeli->GetSpec() ) return;
	const RVBHeliSpec_t &H = pHeli->GetSpec()->heli;

	int cx = scrW / 2;

	// AGL radar altitude & VSI
	trace_t tr;
	UTIL_TraceLine( pHeli->GetAbsOrigin(), pHeli->GetAbsOrigin() - Vector( 0, 0, 8000.0f ), MASK_SOLID_BRUSHONLY | CONTENTS_WATER, pHeli, COLLISION_GROUP_NONE, &tr );
	float agl = ( pHeli->GetAbsOrigin().z - tr.endpos.z ) * RVB_UNIT;
	float vsi = pHeli->GetAbsVelocity().z * RVB_UNIT;

	char buf[96];
	Q_snprintf( buf, sizeof( buf ), "RTR %d%%   COLL %d%%   AGL %.1fm   VSI %+.1fm/s   FLARES %d",
		(int)( pHeli->GetRotorFrac() * 100.0f ), (int)( pHeli->GetCollective() * 100.0f ), agl, vsi, pHeli->GetFlaresLeft() );
	DrawOutlinedText( m_hFontSmall, cx, 36, Color( 130, 255, 130 ), 1, buf );

	if ( pHeli->GetRotorBroken() )
		DrawOutlinedText( m_hFontMed, cx, 64, Color( 255, 60, 50 ), 1, "MAIN ROTOR FAILURE" );
	else if ( pHeli->GetTailBroken() )
		DrawOutlinedText( m_hFontMed, cx, 64, Color( 255, 140, 50 ), 1, "TAIL ROTOR FAILURE" );

	// Ability box (bottom left)
	if ( H.numAbilities > 0 )
	{
		int ax = 24, h = 22;
		int top = scrH - 40 - H.numAbilities * h;
		surface()->DrawSetColor( 10, 12, 14, 175 );
		surface()->DrawFilledRect( ax, top - 24, ax + 240, top + H.numAbilities * h + 8 );
		DrawOutlinedText( m_hFontSmall, ax + 8, top - 18, Color( 160, 170, 165 ), 0, "[MWHEEL] select  [rvb_heli_ability]" );

		for ( int i = 0; i < H.numAbilities; ++i )
		{
			bool sel = ( i == pHeli->GetAbilitySel() );
			if ( sel )
			{
				surface()->DrawSetColor( 255, 190, 60, 65 );
				surface()->DrawFilledRect( ax + 4, top + i * h, ax + 236, top + ( i + 1 ) * h - 2 );
			}
			DrawOutlinedText( m_hFontSmall, ax + 10, top + i * h + 2, sel ? Color( 255, 210, 120 ) : Color( 220, 230, 220 ), 0, H.abilities[i].name );
		}
	}

	// Boresight pipper for fixed gun / rockets
	if ( H.numAbilities > 0 )
	{
		const RVBHeliAbilitySpec_t &ab = H.abilities[pHeli->GetAbilitySel()];
		if ( ab.kind == RVB_HABILITY_GUN || ab.kind == RVB_HABILITY_ROCKETS )
		{
			Vector fwd;
			AngleVectors( pHeli->GetAbsAngles(), &fwd );
			Vector aimPt = pHeli->WorldSpaceCenter() + fwd * 8000.0f;
			Vector screenPt;
			if ( ScreenTransform( aimPt, screenPt ) == 0 )
			{
				int px = (int)( 0.5f * ( 1.0f + screenPt.x ) * scrW );
				int py = (int)( 0.5f * ( 1.0f - screenPt.y ) * scrH );
				surface()->DrawSetColor( ab.kind == RVB_HABILITY_GUN ? Color( 120, 255, 120, 230 ) : Color( 255, 190, 60, 230 ) );
				surface()->DrawOutlinedCircle( px, py, ab.kind == RVB_HABILITY_GUN ? 8 : 11, 20 );
				surface()->DrawFilledRect( px - 1, py - 1, px + 1, py + 1 );
			}
		}
	}
}

void CHudRVB::PaintGunnerHUD( C_RVBBase *pVeh, int seatIdx, int scrW, int scrH )
{
	const RVBVehicleSpec_t *pSpec = pVeh->GetSpec();
	if ( !pSpec ) return;

	int wIdx = pVeh->GetGunnerHUDWeaponIndex( seatIdx );
	if ( wIdx < 0 || wIdx >= pSpec->numWeapons ) return;

	const RVBWeaponSpec_t &w = pSpec->weapons[wIdx];
	int cx = scrW / 2, cy = scrH / 2;

	// Barrel aim reticle vs mouse center dot
	if ( rvb_crosshair.GetBool() )
	{
		if ( w.kind != RVB_WPN_MISSILE )
		{
			Vector m, d;
			RVB_TurretMuzzle( w, pVeh->GetWeaponYaw( wIdx ), pVeh->GetWeaponPitch( wIdx ), NULL, m, d );
			Vector src, dir;
			pVeh->EntityToWorldSpace( m, &src );
			VectorRotate( d, pVeh->EntityToWorldTransform(), dir );

			trace_t tr;
			UTIL_TraceLine( src, src + dir * 32000.0f, MASK_SHOT, pVeh, COLLISION_GROUP_NONE, &tr );
			Vector screenPt;
			if ( ScreenTransform( tr.endpos, screenPt ) == 0 )
			{
				int sx = (int)( 0.5f * ( 1.0f + screenPt.x ) * scrW );
				int sy = (int)( 0.5f * ( 1.0f - screenPt.y ) * scrH );
				int r = ( pSpec->kind == RVB_VEH_HELI ) ? 6 : 10;
				int tk = ( pSpec->kind == RVB_VEH_HELI ) ? 4 : 8;
				surface()->DrawSetColor( 255, 255, 255, 210 );
				surface()->DrawOutlinedCircle( sx, sy, r, 24 );
				surface()->DrawLine( sx - r - tk, sy, sx - r, sy );
				surface()->DrawLine( sx + r, sy, sx + r + tk, sy );
				surface()->DrawLine( sx, sy + r, sx, sy + r + tk );
			}
		}
		else
		{
			int bw = 18, bh = 12, ln = 40;
			surface()->DrawSetColor( 255, 255, 255, 210 );
			surface()->DrawOutlinedRect( cx - bw, cy - bh, cx + bw, cy + bh );
			surface()->DrawLine( cx - ln, cy, cx - bw, cy );
			surface()->DrawLine( cx + bw, cy, cx + ln, cy );
		}

		surface()->DrawSetColor( 255, 255, 255, 140 );
		surface()->DrawFilledRect( cx - 1, cy - 1, cx + 2, cy + 2 );
	}

	int y = scrH - 165;
	int amType = clamp( pVeh->GetWeaponAmmoType( wIdx ), 0, MAX( 0, w.numAmmo - 1 ) );
	const char *ammoName = ( w.numAmmo > 0 ) ? w.ammo[amType].name : NULL;
	int beltMax = ( w.numAmmo > 0 ) ? w.ammo[amType].belt : w.belt;

	char title[128];
	if ( ammoName && ammoName[0] )
		Q_snprintf( title, sizeof( title ), "%s  -  %s", w.name, ammoName );
	else
		Q_strncpy( title, w.name, sizeof( title ) );
	DrawOutlinedText( m_hFontSmall, cx, y, Color( 255, 255, 255 ), 1, title );

	int ammo = pVeh->GetWeaponAmmo( wIdx );
	int spare = pVeh->GetWeaponSpares( wIdx );
	char ammoBuf[64];
	Q_snprintf( ammoBuf, sizeof( ammoBuf ), "%d / %d   +%d", ammo, beltMax, spare );
	DrawOutlinedText( m_hFontMed, cx, y + 18, ammo == 0 ? Color( 255, 80, 60 ) : Color( 255, 255, 255 ), 1, ammoBuf );

	float rl = pVeh->GetWeaponReloadEnd( wIdx );
	if ( rl > gpGlobals->curtime )
	{
		float total = MAX( w.reloadTime, 0.5f );
		float f = 1.0f - clamp( ( rl - gpGlobals->curtime ) / total, 0.0f, 1.0f );
		surface()->DrawSetColor( 0, 0, 0, 170 );
		surface()->DrawFilledRect( cx - 100, y + 46, cx + 100, y + 54 );
		surface()->DrawSetColor( 255, 200, 80, 235 );
		surface()->DrawFilledRect( cx - 100, y + 46, cx - 100 + (int)( 200.0f * f ), y + 54 );
		DrawOutlinedText( m_hFontSmall, cx, y + 58, Color( 255, 200, 80 ), 1, "RELOADING" );
	}
	else
	{
		const char *ovr = pVeh->GetGunnerHintOverride( seatIdx, wIdx );
		DrawOutlinedText( m_hFontSmall, cx, y + 50, Color( 210, 215, 210, 180 ), 1,
			ovr ? ovr : "LMB fire   RMB zoom   R reload   rvb_weapon_cycle / rvb_ammo_next" );
	}

	// MBT smoke / thermal / stabilizer status bar
	char mbtBuf[128] = "";
	if ( pSpec->smokeLaunchers.enabled )
	{
		char sbuf[48];
		if ( pVeh->m_nSmokeSalvos <= 0 && pVeh->m_flSmokeReloadEnd > gpGlobals->curtime )
			Q_snprintf( sbuf, sizeof( sbuf ), "SMOKE %ds  ", (int)ceilf( pVeh->m_flSmokeReloadEnd - gpGlobals->curtime ) );
		else
			Q_snprintf( sbuf, sizeof( sbuf ), "SMOKE x%d  ", pVeh->m_nSmokeSalvos );
		Q_strncat( mbtBuf, sbuf, sizeof( mbtBuf ) );
	}
	if ( w.thermal )
		Q_strncat( mbtBuf, RVB_IsThermalActive() ? "[THERMAL WHT]  " : "[thermal off]  ", sizeof( mbtBuf ) );
	if ( w.stabilized )
		Q_strncat( mbtBuf, "STAB  ", sizeof( mbtBuf ) );
	if ( mbtBuf[0] )
		DrawOutlinedText( m_hFontSmall, cx, y - 22, Color( 255, 255, 255, 210 ), 1, mbtBuf );
}

void CHudRVB::Paint()
{
	C_BasePlayer *pLP = C_BasePlayer::GetLocalPlayer();
	C_RVBBase *pVeh = RVB_GetClientPlayerVehicle( pLP );
	if ( !pVeh || !pVeh->GetSpec() )
		return;

	int seatIdx = RVB_GetClientPlayerSeatIndex( pLP );
	int w = GetWide(), h = GetTall();

	if ( C_RVBHeli *pHeli = dynamic_cast<C_RVBHeli *>( pVeh ) )
		PaintHeliHUD( pHeli, seatIdx, w, h );
	else if ( C_RVBBoat *pBoat = dynamic_cast<C_RVBBoat *>( pVeh ) )
		PaintBoatHUD( pBoat, seatIdx, w, h );
	else
		PaintGroundHUD( pVeh, seatIdx, w, h );

	PaintGunnerHUD( pVeh, seatIdx, w, h );
}
