//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Shared ConVars, surface physics properties, math helpers, and player
//          vehicle/seat query functions for Realistic Vehicle Base (RVB).
//
//=============================================================================//
#include "cbase.h"
#include "rvb_shareddefs.h"
#include "takedamageinfo.h"
#include "decals.h"

#ifdef CLIENT_DLL
#include "c_baseplayer.h"
#include "rvb/c_rvb_base.h"
#else
#include "player.h"
#include "rvb/rvb_seat.h"
#include "rvb/rvb_base.h"
#endif

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

//-----------------------------------------------------------------------------
// Shared ConVars
//-----------------------------------------------------------------------------
ConVar rvb_damage( "rvb_damage", "1", FCVAR_REPLICATED | FCVAR_ARCHIVE | FCVAR_NOTIFY, "Enable vehicle damage" );
ConVar rvb_fuel( "rvb_fuel", "1", FCVAR_REPLICATED | FCVAR_ARCHIVE | FCVAR_NOTIFY, "Enable vehicle fuel consumption" );
ConVar rvb_fuel_scale( "rvb_fuel_scale", "1.0", FCVAR_REPLICATED | FCVAR_ARCHIVE, "Fuel consumption multiplier", true, 0.0f, true, 10.0f );
ConVar rvb_collision_damage( "rvb_collision_damage", "1", FCVAR_REPLICATED | FCVAR_ARCHIVE, "Enable vehicle crash damage" );
ConVar rvb_thermal_auto( "rvb_thermal_auto", "0", FCVAR_REPLICATED | FCVAR_ARCHIVE, "Automatically enable thermal optics when entering gunners" );
ConVar rvb_glass( "rvb_glass", "1", FCVAR_REPLICATED | FCVAR_ARCHIVE | FCVAR_NOTIFY, "Breakable vehicle glass", true, 0.0f, true, 1.0f );
ConVar rvb_skidmarks( "rvb_skidmarks", "1", FCVAR_REPLICATED | FCVAR_ARCHIVE, "Enable tire skidmarks" );

#ifdef CLIENT_DLL
ConVar rvb_lod( "rvb_lod", "1", FCVAR_ARCHIVE, "Client vehicle LOD level (0=off, 1=auto)" );
ConVar rvb_fov( "rvb_fov", "0", FCVAR_ARCHIVE, "Override vehicle camera FOV (0=default)" );
ConVar rvb_crosshair( "rvb_crosshair", "1", FCVAR_ARCHIVE, "Show vehicle weapon reticle" );
ConVar rvb_hud( "rvb_hud", "1", FCVAR_ARCHIVE, "Show RVB vehicle HUD" );
ConVar rvb_chase_cam( "rvb_chase_cam", "0", FCVAR_ARCHIVE, "Follow vehicle heading smoothly in 3rd person" );
ConVar rvb_heli_sens( "rvb_heli_sens", "1.0", FCVAR_ARCHIVE, "Helicopter mouse cyclic sensitivity" );
ConVar rvb_turret_sens( "rvb_turret_sens", "1.0", FCVAR_ARCHIVE, "Vehicle turret aim sensitivity" );
#endif

//-----------------------------------------------------------------------------
// Surface Material Table (matching lua/rvb/sh_core.lua)
//-----------------------------------------------------------------------------
static const RVBSurfaceDef_t s_SurfDefault   = { 0.90f, 0.015f, false, false, 160, 150, 130, 0.0f, NULL };
static const RVBSurfaceDef_t s_SurfConcrete  = { 1.00f, 0.014f, false, true,  180, 180, 180, 0.4f, "vehicles/v8/skid_normalfriction.wav" };
static const RVBSurfaceDef_t s_SurfMetal     = { 0.85f, 0.012f, false, true,  170, 175, 180, 0.25f,"vehicles/v8/skid_normalfriction.wav" };
static const RVBSurfaceDef_t s_SurfDirt      = { 0.72f, 0.032f, true,  true,  135, 115, 85,  0.85f,"vehicles/v8/skid_lowfriction.wav" };
static const RVBSurfaceDef_t s_SurfSand      = { 0.58f, 0.055f, true,  true,  190, 170, 125, 0.95f,"vehicles/v8/skid_lowfriction.wav" };
static const RVBSurfaceDef_t s_SurfGrass     = { 0.65f, 0.028f, true,  true,  110, 120, 75,  0.65f,"vehicles/v8/skid_lowfriction.wav" };
static const RVBSurfaceDef_t s_SurfSnow      = { 0.42f, 0.038f, true,  true,  230, 235, 245, 0.80f,"vehicles/v8/skid_lowfriction.wav" };
static const RVBSurfaceDef_t s_SurfIce       = { 0.18f, 0.009f, false, false, 220, 235, 250, 0.20f,"vehicles/v8/skid_lowfriction.wav" };
static const RVBSurfaceDef_t s_SurfMud       = { 0.48f, 0.065f, true,  true,  90,  75,  55,  1.00f,"vehicles/v8/skid_lowfriction.wav" };
static const RVBSurfaceDef_t s_SurfWood      = { 0.78f, 0.020f, false, false, 150, 130, 100, 0.30f,"vehicles/v8/skid_normalfriction.wav" };
static const RVBSurfaceDef_t s_SurfTile      = { 0.92f, 0.014f, false, true,  175, 175, 175, 0.35f,"vehicles/v8/skid_normalfriction.wav" };

const RVBSurfaceDef_t *RVB_GetSurfaceDef( int matType )
{
	switch ( matType )
	{
	case CHAR_TEX_CONCRETE:		return &s_SurfConcrete;
	case CHAR_TEX_METAL:
	case CHAR_TEX_GRATE:
	case CHAR_TEX_VENT:			return &s_SurfMetal;
	case CHAR_TEX_DIRT:			return &s_SurfDirt;
	case CHAR_TEX_SAND:			return &s_SurfSand;
	case CHAR_TEX_SLOSH:		return &s_SurfMud;
	case CHAR_TEX_SNOW:			return &s_SurfSnow;
	case CHAR_TEX_WOOD:			return &s_SurfWood;
	case CHAR_TEX_TILE:			return &s_SurfTile;
	case CHAR_TEX_FOLIAGE:		return &s_SurfGrass;
	case CHAR_TEX_GLASS:		return &s_SurfIce;
	default:					return &s_SurfDefault;
	}
}

//-----------------------------------------------------------------------------
// Shared Math Helpers
//-----------------------------------------------------------------------------
float RVB_Approach( float cur, float target, float rateDt )
{
	if ( cur < target )
		return MIN( cur + rateDt, target );
	if ( cur > target )
		return MAX( cur - rateDt, target );
	return target;
}

float RVB_AngleDiff( float a, float b )
{
	float diff = fmodf( a - b + 180.0f, 360.0f );
	if ( diff < 0.0f )
		diff += 360.0f;
	return diff - 180.0f;
}

float RVB_Curve( const RVBTorquePoint_t *pts, int count, float x )
{
	if ( !pts || count <= 0 )
		return 0.0f;
	if ( x <= pts[0].rpm )
		return pts[0].torqueNm;
	for ( int i = 0; i < count - 1; ++i )
	{
		if ( x <= pts[i + 1].rpm )
		{
			float span = pts[i + 1].rpm - pts[i].rpm;
			float t = ( span > 1e-5f ) ? ( x - pts[i].rpm ) / span : 0.0f;
			return pts[i].torqueNm + ( pts[i + 1].torqueNm - pts[i].torqueNm ) * t;
		}
	}
	return pts[count - 1].torqueNm;
}

int RVB_Quantize( float val, float minVal, float maxVal, int bits )
{
	float t = clamp( ( val - minVal ) / MAX( maxVal - minVal, 1e-6f ), 0.0f, 1.0f );
	int maxQ = ( 1 << bits ) - 1;
	return (int)( t * maxQ + 0.5f );
}

float RVB_Dequantize( int q, float minVal, float maxVal, int bits )
{
	int maxQ = ( 1 << bits ) - 1;
	float t = ( maxQ > 0 ) ? (float)q / (float)maxQ : 0.0f;
	return minVal + t * ( maxVal - minVal );
}

bool RVB_IsAntiTankDamage( const CTakeDamageInfo &info, float refDamage )
{
	int dmgType = info.GetDamageType();
	if ( ( dmgType & ( DMG_BLAST | DMG_BURN | DMG_SHOCK | DMG_AIRBOAT ) ) == 0 )
		return false;

	CBaseEntity *pInf = info.GetInflictor();
	if ( pInf )
	{
		const char *cls = pInf->GetClassname();
		if ( !Q_stricmp( cls, "rpg_missile" ) ||
			 !Q_stricmp( cls, "rvb_missile" ) ||
			 !Q_stricmp( cls, "grenade_ar2" ) ||
			 !Q_stricmp( cls, "prop_combine_ball" ) )
		{
			return true;
		}
	}

	return ( dmgType & DMG_BLAST ) && info.GetDamage() >= ( refDamage * 0.45f );
}

bool RVB_IsVehicleEntity( CBaseEntity *pEnt )
{
	if ( !pEnt )
		return false;
	const char *cls = pEnt->GetClassname();
	return ( cls && !Q_strncmp( cls, "rvb_", 4 ) );
}

#ifndef CLIENT_DLL
CBaseEntity *RVB_GetPlayerVehicle( CBasePlayer *pPlayer )
{
	if ( !pPlayer || !pPlayer->IsInAVehicle() )
		return NULL;
	IServerVehicle *pServVeh = pPlayer->GetVehicle();
	if ( !pServVeh )
		return NULL;
	CBaseEntity *pSeat = pServVeh->GetVehicleEnt();
	CRVBSeat *pRVBSeat = dynamic_cast<CRVBSeat *>( pSeat );
	if ( pRVBSeat )
		return pRVBSeat->GetParentVehicle();
	return NULL;
}

int RVB_GetPlayerSeatIndex( CBasePlayer *pPlayer )
{
	if ( !pPlayer || !pPlayer->IsInAVehicle() )
		return -1;
	IServerVehicle *pServVeh = pPlayer->GetVehicle();
	if ( !pServVeh )
		return -1;
	CRVBSeat *pRVBSeat = dynamic_cast<CRVBSeat *>( pServVeh->GetVehicleEnt() );
	return pRVBSeat ? pRVBSeat->GetSeatIndex() : -1;
}
#else
CBaseEntity *RVB_GetPlayerVehicle( CBasePlayer *pPlayer )
{
	return RVB_GetClientPlayerVehicle( pPlayer );
}

int RVB_GetPlayerSeatIndex( CBasePlayer *pPlayer )
{
	return RVB_GetClientPlayerSeatIndex( pPlayer );
}
#endif
