//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Client-side Unified Armored & Armed Vehicle Framework (c_hlz_tank)
//          Provides C_PropVehicleTankBase (matching DT_TankDriveableBase),
//          C_NPC_TankBase (matching DT_NPC_TankBase), 360-degree stabilized
//          optics camera, optical weapon HUD (cannon/autocannon/MG + ATGM),
//          and per-frame TextureScroll ($basetexturetransform) track scrolling.
//
//=============================================================================//

#ifndef C_HLZ_TANK_H
#define C_HLZ_TANK_H

#ifdef _WIN32
#pragma once
#endif

#include "c_prop_vehicle.h"
#include "c_ai_basenpc.h"
#include <vgui/IScheme.h>
#include <vgui/ISurface.h>
#include <vgui_controls/Controls.h>

// Must match server TankSecondaryMode_t in hlz_tank.h
enum ClientTankSecondaryMode_t
{
	CLIENT_TANK_SEC_MG = 0,
	CLIENT_TANK_SEC_ATGM,
	CLIENT_TANK_SEC_NONE,
};

//-----------------------------------------------------------------------------
// Purpose: Shared per-vehicle UV TextureScroll controller for track materials
//-----------------------------------------------------------------------------
class CTankTrackScrollHelper
{
public:
	CTankTrackScrollHelper();

	void ApplyAndStepScroll( C_BaseAnimating *pEntity, float flLeftSpeed, float flRightSpeed );

private:
	float	m_flLeftTrackUV;
	float	m_flRightTrackUV;
	float	m_flSharedTrackUV;
	int		m_nLastScrollFrame;
};

//-----------------------------------------------------------------------------
// Purpose: Base client entity for all drivable armored vehicles (CTankDriveableBase)
//-----------------------------------------------------------------------------
class C_PropVehicleTankBase : public C_PropVehicleDriveable
{
	DECLARE_CLASS( C_PropVehicleTankBase, C_PropVehicleDriveable );

public:
	DECLARE_CLIENTCLASS();

	C_PropVehicleTankBase();
	virtual ~C_PropVehicleTankBase();

	// Variant display & camera hooks
	virtual const wchar_t	*GetHudLabel( void ) const { return L"TANK"; }
	virtual const wchar_t	*GetPrimaryWeaponLabel( void ) const { return L"125MM"; }
	virtual const wchar_t	*GetSecondaryWeaponLabel( void ) const { return L"ATGM"; }
	virtual const char		*GetPrimaryEyeAttachmentName( void ) const { return "vehicle_driver_eyes"; }
	virtual const char		*GetSecondaryEyeAttachmentName( void ) const { return NULL; }
	virtual float			GetCameraHeightFallback( void ) const { return 124.0f; }
	virtual float			GetCupolaHeightOffset( void ) const { return 62.0f; }
	virtual float			GetViewPitchMin( void ) const { return -30.0f; }
	virtual float			GetViewPitchMax( void ) const { return 35.0f; }
	virtual float			GetViewFOV( void ) const { return 82.0f; }

	virtual int		DrawModel( int flags );
	virtual void	GetVehicleViewPosition( int nRole, Vector *pOrigin, QAngle *pAngles, float *pFOV = NULL );
	virtual void	UpdateViewAngles( C_BasePlayer *pLocalPlayer, CUserCmd *pCmd );
	virtual void	DampenEyePosition( Vector &vecVehicleEyePos, QAngle &vecVehicleEyeAngles );
	virtual void	GetVehicleClipPlanes( float &flZNear, float &flZFar ) const;
	virtual void	DrawHudElements( void );

protected:
	vgui::HFont		GetHudFont( void );

	// Mirrored 1:1 with server DT_TankDriveableBase
	float					m_flTurretYaw;
	float					m_flTurretPitch;
	float					m_flLeftTrackSpeed;
	float					m_flRightTrackSpeed;
	float					m_flNextCannonTime;
	float					m_flCannonReloadDuration;
	bool					m_bCannonReady;
	float					m_flNextSecondaryTime;
	float					m_flSecondaryReloadDuration;
	bool					m_bSecondaryReady;
	int						m_iSecondaryModeNet;

	vgui::HFont				m_hHudFont;
	CTankTrackScrollHelper	m_TrackScroll;
};

//-----------------------------------------------------------------------------
// Purpose: Base client entity for AI armored vehicles (CNPC_TankBase)
//-----------------------------------------------------------------------------
class C_NPC_TankBase : public C_AI_BaseNPC
{
	DECLARE_CLASS( C_NPC_TankBase, C_AI_BaseNPC );

public:
	DECLARE_CLIENTCLASS();

	C_NPC_TankBase();
	virtual int DrawModel( int flags );

protected:
	float					m_flLeftTrackSpeed;
	float					m_flRightTrackSpeed;
	CTankTrackScrollHelper	m_TrackScroll;
};

#endif // C_HLZ_TANK_H
