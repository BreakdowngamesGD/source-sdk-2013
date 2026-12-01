//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Client-side base vehicle (C_RVBBase), seat (C_RVBSeat), acoustic DSP
//          mixing, LOD manager, engine/horn/siren sound loops, headlights,
//          particles, blowout FX, and turret bone animation.
//
//=============================================================================//
#include "cbase.h"
#include "c_rvb_base.h"
#include "rvb/rvb_engineclass.h"
#include "rvb/rvb_emergency.h"
#include "rvb/rvb_weapons_shared.h"
#include "engine/IEngineSound.h"
#include "c_te_effect_dispatch.h"
#include "materialsystem/imaterial.h"
#include "materialsystem/imesh.h"
#include "bone_setup.h"
#include "view.h"
#include "KeyValues.h"

#include "tier0/memdbgon.h"

#ifndef STUDIO_TRANSPARENCY
#define STUDIO_TRANSPARENCY 0x80000000
#endif

ConVar rvb_lod_scale( "rvb_lod_scale", "1", FCVAR_ARCHIVE, "Distance multiplier for vehicle detail levels", true, 0.25f, true, 4.0f );
ConVar rvb_headlight_budget( "rvb_headlight_budget", "3", FCVAR_ARCHIVE, "Max vehicles casting real headlight beams at once", true, 0.0f, true, 16.0f );
ConVar rvb_effects( "rvb_effects", "2", FCVAR_ARCHIVE, "Tyre dust/smoke/skidmarks/exhaust: 0 off, 1 reduced, 2 full", true, 0.0f, true, 2.0f );
ConVar rvb_acoustics( "rvb_acoustics", "1", FCVAR_ARCHIVE, "RVB acoustic environment DSP reverb & occlusion" );

int RVB_GetEffectsLevel()
{
	return rvb_effects.GetInt();
}

static CUtlVector<C_RVBBase *> s_ClientVehicles;

const CUtlVector<C_RVBBase *> &C_RVBBase::GetAllClientVehicles()
{
	return s_ClientVehicles;
}

//-----------------------------------------------------------------------------
// Acoustic DSP environment grid cache & occlusion (cl_acoustics.lua)
//-----------------------------------------------------------------------------
struct RVBAcouEnv_t
{
	int keyX, keyY, keyZ;
	float open;
	float room;
	float minWall;
	float maxWall;
	float time;
};

static CUtlVector<RVBAcouEnv_t> s_AcouCache;

void RVB_FlushAcousticsCache()
{
	s_AcouCache.RemoveAll();
}

static RVBAcouEnv_t ProbeAcouEnv( const Vector &pos )
{
	static const Vector upDirs[5] = {
		Vector( 0, 0, 1 ),
		Vector( 0.7071f, 0, 0.7071f ), Vector( -0.7071f, 0, 0.7071f ),
		Vector( 0, 0.7071f, 0.7071f ), Vector( 0, -0.7071f, 0.7071f )
	};
	static const Vector flatDirs[4] = {
		Vector( 1, 0, 0 ), Vector( -1, 0, 0 ), Vector( 0, 1, 0 ), Vector( 0, -1, 0 )
	};

	const float SKY_LEN = 16384.0f;
	const float WALL_LEN = 2048.0f;

	int sky = 0, n = 0;
	for ( int i = 0; i < 5; ++i )
	{
		trace_t tr;
		UTIL_TraceLine( pos, pos + upDirs[i] * SKY_LEN, MASK_SOLID_BRUSHONLY, NULL, COLLISION_GROUP_NONE, &tr );
		if ( !tr.startsolid )
		{
			n++;
			if ( !tr.DidHit() || ( tr.surface.flags & SURF_SKY ) )
				sky++;
		}
	}

	float sum = 0.0f, mn = WALL_LEN, mx = 0.0f;
	int m = 0;
	for ( int i = 0; i < 4; ++i )
	{
		trace_t tr;
		UTIL_TraceLine( pos, pos + flatDirs[i] * WALL_LEN, MASK_SOLID_BRUSHONLY, NULL, COLLISION_GROUP_NONE, &tr );
		if ( !tr.startsolid )
		{
			float dist = tr.fraction * WALL_LEN;
			sum += dist;
			m++;
			mn = MIN( mn, dist );
			mx = MAX( mx, dist );
		}
	}

	RVBAcouEnv_t e;
	e.keyX = e.keyY = e.keyZ = 0;
	e.open = ( n > 0 ) ? ( (float)sky / (float)n ) : 0.0f;
	e.room = ( m > 0 ) ? ( sum / (float)m ) : WALL_LEN;
	e.minWall = mn;
	e.maxWall = mx;
	e.time = gpGlobals->curtime;
	return e;
}

void RVB_EvaluateAcoustics( const Vector &src, bool inside, int &outDSP, float &outDry, float &outWet )
{
	if ( !rvb_acoustics.GetBool() )
	{
		outDSP = 0;
		outDry = 1.0f;
		outWet = 0.0f;
		return;
	}

	C_BasePlayer *pLP = C_BasePlayer::GetLocalPlayer();
	if ( pLP && pLP->GetWaterLevel() >= 3 )
	{
		outDSP = 14; // underwater
		outDry = 0.05f;
		outWet = 0.4f;
		return;
	}

	int kx = (int)floorf( src.x / 192.0f );
	int ky = (int)floorf( src.y / 192.0f );
	int kz = (int)floorf( src.z / 192.0f );
	float now = gpGlobals->curtime;

	const RVBAcouEnv_t *pEnv = NULL;
	for ( int i = 0; i < s_AcouCache.Count(); ++i )
	{
		if ( s_AcouCache[i].keyX == kx && s_AcouCache[i].keyY == ky && s_AcouCache[i].keyZ == kz && ( now - s_AcouCache[i].time ) < 20.0f )
		{
			pEnv = &s_AcouCache[i];
			break;
		}
	}
	if ( !pEnv )
	{
		if ( s_AcouCache.Count() > 1024 )
			s_AcouCache.RemoveAll();
		RVBAcouEnv_t e = ProbeAcouEnv( src + Vector( 0, 0, 24.0f ) );
		e.keyX = kx; e.keyY = ky; e.keyZ = kz;
		int idx = s_AcouCache.AddToTail( e );
		pEnv = &s_AcouCache[idx];
	}

	int dsp = 0;
	float dry = 1.0f, wet = 0.0f;
	if ( pEnv->open >= 0.6f )
	{
		if ( pEnv->room >= 1500.0f ) { dsp = 0; dry = 1.0f; wet = 0.0f; }
		else if ( pEnv->minWall < 450.0f && pEnv->room < 900.0f ) { dsp = 18; dry = 0.9f; wet = 0.5f; } // canyon
		else { dsp = 21; dry = 1.0f; wet = 0.3f; } // outdoorNear
	}
	else if ( pEnv->minWall < 220.0f && pEnv->maxWall > 1100.0f )
	{
		dsp = 23; dry = 0.75f; wet = 0.7f; // tunnel
	}
	else if ( pEnv->room < 300.0f ) { dsp = 2; dry = 0.8f; wet = 0.6f; }
	else if ( pEnv->room < 800.0f ) { dsp = 22; dry = 0.75f; wet = 0.65f; }
	else { dsp = 23; dry = 0.75f; wet = 0.7f; }

	if ( !inside )
	{
		Vector ear = MainViewOrigin();
		trace_t tr;
		UTIL_TraceLine( ear, src, MASK_SOLID_BRUSHONLY, NULL, COLLISION_GROUP_NONE, &tr );
		float occ = 0.0f;
		if ( tr.fraction < 0.99f )
		{
			trace_t trOver1, trOver2;
			UTIL_TraceLine( ear, src + Vector( 0, 0, 96.0f ), MASK_SOLID_BRUSHONLY, NULL, COLLISION_GROUP_NONE, &trOver1 );
			UTIL_TraceLine( ear + Vector( 0, 0, 96.0f ), src, MASK_SOLID_BRUSHONLY, NULL, COLLISION_GROUP_NONE, &trOver2 );
			occ = ( trOver1.fraction >= 0.99f || trOver2.fraction >= 0.99f ) ? 0.5f : 1.0f;
		}
		if ( occ >= 1.0f )
		{
			dsp = 30; dry = 0.2f; wet = 0.55f;
		}
		else if ( ear.DistTo( src ) * RVB_UNIT > 400.0f )
		{
			dsp = 30; dry = 0.4f; wet = 0.6f;
		}
		else if ( occ > 0.0f )
		{
			dry *= 0.7f;
		}
	}

	outDSP = dsp;
	outDry = dry;
	outWet = wet;
}

//-----------------------------------------------------------------------------
// Client LOD manager system (cl_lod.lua)
//-----------------------------------------------------------------------------
class CRVBClientLODSystem : public CAutoGameSystemPerFrame
{
public:
	CRVBClientLODSystem() : CAutoGameSystemPerFrame( "CRVBClientLODSystem" ), m_flNextUpdate( 0.0f ) {}

	virtual void LevelShutdownPreEntity()
	{
		RVB_FlushAcousticsCache();
	}

	virtual void Update( float frametime )
	{
		float now = gpGlobals->curtime;
		if ( now < m_flNextUpdate )
			return;
		m_flNextUpdate = now + 0.2f;

		Vector eye = MainViewOrigin();
		float s = rvb_lod_scale.GetFloat();
		float d0 = ( 2000.0f * s ) * ( 2000.0f * s );
		float d1 = ( 5000.0f * s ) * ( 5000.0f * s );
		float d2 = ( 12000.0f * s ) * ( 12000.0f * s );

		C_BasePlayer *pLP = C_BasePlayer::GetLocalPlayer();
		C_RVBBase *pMine = RVB_GetClientPlayerVehicle( pLP );

		CUtlVector<C_RVBBase *> lit;
		for ( int i = 0; i < s_ClientVehicles.Count(); ++i )
		{
			C_RVBBase *pVeh = s_ClientVehicles[i];
			if ( !pVeh ) continue;

			int lod = 0;
			float d = 0.0f;
			if ( pVeh == pMine )
			{
				lod = 0; d = 0.0f;
			}
			else if ( pVeh->IsDormant() )
			{
				lod = 3; d = 1e12f;
			}
			else
			{
				d = pVeh->GetAbsOrigin().DistToSqr( eye );
				lod = ( d < d0 ) ? 0 : ( ( d < d1 ) ? 1 : ( ( d < d2 ) ? 2 : 3 ) );
			}
			pVeh->SetLOD( lod, d );
			pVeh->SetHeadlightAllowed( false );

			if ( lod <= 1 && pVeh->GetLightMode() > 0 && !pVeh->GetDestroyed() )
				lit.AddToTail( pVeh );
		}

		// Nearest rvb_headlight_budget vehicles get real dynamic lights/beams
		for ( int i = 0; i < lit.Count() - 1; ++i )
		{
			for ( int j = i + 1; j < lit.Count(); ++j )
			{
				if ( lit[j]->GetDistSqr() < lit[i]->GetDistSqr() )
				{
					C_RVBBase *tmp = lit[i];
					lit[i] = lit[j];
					lit[j] = tmp;
				}
			}
		}

		int budget = rvb_headlight_budget.GetInt();
		for ( int i = 0; i < MIN( lit.Count(), budget ); ++i )
			lit[i]->SetHeadlightAllowed( true );
	}

private:
	float m_flNextUpdate;
};
static CRVBClientLODSystem s_RVBClientLODSystem;

//-----------------------------------------------------------------------------
// Player seat helpers
//-----------------------------------------------------------------------------
C_RVBSeat *RVB_GetClientPlayerSeat( C_BasePlayer *pPlayer )
{
	if ( !pPlayer || !pPlayer->IsInAVehicle() )
		return NULL;
	IClientVehicle *pCliVeh = pPlayer->GetVehicle();
	return pCliVeh ? dynamic_cast<C_RVBSeat *>( pCliVeh->GetVehicleEnt() ) : NULL;
}

C_RVBBase *RVB_GetClientPlayerVehicle( C_BasePlayer *pPlayer )
{
	C_RVBSeat *pSeat = RVB_GetClientPlayerSeat( pPlayer );
	return pSeat ? pSeat->GetParentVehicle() : NULL;
}

int RVB_GetClientPlayerSeatIndex( C_BasePlayer *pPlayer )
{
	C_RVBSeat *pSeat = RVB_GetClientPlayerSeat( pPlayer );
	return pSeat ? pSeat->GetSeatIndex() : -1;
}

//-----------------------------------------------------------------------------
// C_RVBSeat
//-----------------------------------------------------------------------------
IMPLEMENT_CLIENTCLASS_DT( C_RVBSeat, DT_RVBSeat, CRVBSeat )
	RecvPropEHandle( RECVINFO( m_hParentVehicle ) ),
	RecvPropEHandle( RECVINFO( m_hDriver ) ),
	RecvPropInt( RECVINFO( m_nSeatIndex ) ),
END_RECV_TABLE()

C_RVBSeat::C_RVBSeat()
{
	m_nSeatIndex = 1;
}

C_RVBSeat::~C_RVBSeat()
{
}

void C_RVBSeat::GetVehicleViewPosition( int nRole, Vector *pOrigin, QAngle *pAngles, float *pFOV )
{
	C_BasePlayer *pDriver = m_hDriver.Get();
	if ( !pDriver )
	{
		if ( pOrigin ) *pOrigin = GetAbsOrigin();
		if ( pAngles ) *pAngles = GetAbsAngles();
		return;
	}
	if ( pOrigin ) *pOrigin = GetAbsOrigin() + Vector( 0, 0, 28.0f );
	if ( pAngles ) *pAngles = pDriver->EyeAngles();
	if ( pFOV ) *pFOV = pDriver->GetFOV();
}

void C_RVBSeat::GetVehicleFOV( float &flFOV )
{
	C_BasePlayer *pDriver = m_hDriver.Get();
	flFOV = pDriver ? pDriver->GetFOV() : 75.0f;
}

bool C_RVBSeat::IsPassengerUsingStandardWeapons( int nRole )
{
	C_RVBBase *pVeh = GetParentVehicle();
	if ( !pVeh || !pVeh->GetSpec() )
		return false;
	const RVBVehicleSpec_t *pSpec = pVeh->GetSpec();
	int idx = m_nSeatIndex - 1;
	if ( idx >= 0 && idx < pSpec->numSeats )
		return pSpec->seats[idx].weapons;
	return ( m_nSeatIndex == 1 ) ? pSpec->driverWeapons : pSpec->passengerWeapons;
}

void C_RVBSeat::UpdateViewAngles( C_BasePlayer *pLocalPlayer, CUserCmd *pCmd )
{
	// Handled cleanly in RVB_ClientCreateMove()
}

C_BaseCombatCharacter *C_RVBSeat::GetPassenger( int nRole )
{
	return ( nRole == VEHICLE_ROLE_DRIVER ) ? m_hDriver.Get() : NULL;
}

int C_RVBSeat::GetPassengerRole( C_BaseCombatCharacter *pPassenger )
{
	return ( pPassenger && pPassenger == m_hDriver.Get() ) ? VEHICLE_ROLE_DRIVER : -1;
}

void C_RVBSeat::GetVehicleClipPlanes( float &flZNear, float &flZFar ) const
{
	flZNear = 5.0f;
	flZFar = 0.0f;
}

//-----------------------------------------------------------------------------
// C_RVBBase
//-----------------------------------------------------------------------------
IMPLEMENT_CLIENTCLASS_DT( C_RVBBase, DT_RVBBase, CRVBBase )
	RecvPropString( RECVINFO( m_iszSpecName ) ),
	RecvPropFloat( RECVINFO( m_flHealthFrac ) ),
	RecvPropFloat( RECVINFO( m_flFuel ) ),
	RecvPropFloat( RECVINFO( m_flEngineTemp ) ),
	RecvPropInt( RECVINFO( m_nEngineRPM ) ),
	RecvPropFloat( RECVINFO( m_flThrottle ) ),
	RecvPropFloat( RECVINFO( m_flSteer ) ),
	RecvPropInt( RECVINFO( m_nGear ) ),
	RecvPropInt( RECVINFO( m_nRange ) ),
	RecvPropInt( RECVINFO( m_nLightMode ) ),
	RecvPropBool( RECVINFO( m_bEngineOn ) ),
	RecvPropBool( RECVINFO( m_bStarting ) ),
	RecvPropBool( RECVINFO( m_bDestroyed ) ),
	RecvPropBool( RECVINFO( m_bBurning ) ),
	RecvPropBool( RECVINFO( m_bHorn ) ),
	RecvPropBool( RECVINFO( m_bBraking ) ),
	RecvPropBool( RECVINFO( m_bOccupied ) ),
	RecvPropBool( RECVINFO( m_bLocked ) ),
	RecvPropBool( RECVINFO( m_bAWD ) ),
	RecvPropBool( RECVINFO( m_bDiffLock ) ),
	RecvPropBool( RECVINFO( m_bDriverTurretOff ) ),
	RecvPropBool( RECVINFO( m_bEmergencyOn ) ),
	RecvPropInt( RECVINFO( m_nSirenIndex ) ),
	RecvPropFloat( RECVINFO( m_flBlowoutTime ) ),
	RecvPropInt( RECVINFO( m_nHeadlightStyle ) ),
	RecvPropEHandle( RECVINFO( m_hDriver ) ),
	RecvPropArray3(RECVINFO_ARRAY( m_flCompHealth ), RecvPropFloat( RECVINFO( m_flCompHealth[0] ) ) ),
	RecvPropInt( RECVINFO( m_nBrokenLightsBits ) ),
	RecvPropArray3(RECVINFO_ARRAY( m_nERALeft ), RecvPropInt( RECVINFO( m_nERALeft[0] ) ) ),
	RecvPropArray3(RECVINFO_ARRAY( m_hSeats ), RecvPropEHandle( RECVINFO( m_hSeats[0] ) ) ),
	RecvPropArray3(RECVINFO_ARRAY( m_flWpnYaw ), RecvPropFloat( RECVINFO( m_flWpnYaw[0] ) ) ),
	RecvPropArray3(RECVINFO_ARRAY( m_flWpnPitch ), RecvPropFloat( RECVINFO( m_flWpnPitch[0] ) ) ),
	RecvPropArray3(RECVINFO_ARRAY( m_nWpnAmmo ), RecvPropInt( RECVINFO( m_nWpnAmmo[0] ) ) ),
	RecvPropArray3(RECVINFO_ARRAY( m_nWpnSpares ), RecvPropInt( RECVINFO( m_nWpnSpares[0] ) ) ),
	RecvPropArray3(RECVINFO_ARRAY( m_nWpnAmmoType ), RecvPropInt( RECVINFO( m_nWpnAmmoType[0] ) ) ),
	RecvPropArray3(RECVINFO_ARRAY( m_flWpnReloadEnd ), RecvPropFloat( RECVINFO( m_flWpnReloadEnd[0] ) ) ),
	RecvPropArray3(RECVINFO_ARRAY( m_flWpnRefillAt ), RecvPropFloat( RECVINFO( m_flWpnRefillAt[0] ) ) ),
	RecvPropArray3(RECVINFO_ARRAY( m_nWpnShots ), RecvPropInt( RECVINFO( m_nWpnShots[0] ) ) ),
	RecvPropArray3(RECVINFO_ARRAY( m_nWpnCtrlSeat ), RecvPropInt( RECVINFO( m_nWpnCtrlSeat[0] ) ) ),
	RecvPropInt( RECVINFO( m_nWpnFiringBits ) ),
	RecvPropInt( RECVINFO( m_nSmokeSalvos ) ),
	RecvPropFloat( RECVINFO( m_flSmokeReloadEnd ) ),
	RecvPropArray3(RECVINFO_ARRAY( m_flTuneValues ), RecvPropFloat( RECVINFO( m_flTuneValues[0] ) ) ),
	RecvPropInt( RECVINFO( m_nTuneWheelIdx ) ),
	RecvPropFloat( RECVINFO( m_flTuneWheelOff ) ),
	RecvPropFloat( RECVINFO( m_flTuneWheelScale ) ),
	RecvPropBool( RECVINFO( m_bFlipModel ) ),
END_RECV_TABLE()

C_RVBBase::C_RVBBase()
{
	m_iszSpecName[0] = '\0';
	m_pSpec = NULL;
	m_nLOD = 0;
	m_flDistSqr = 0.0f;
	m_bPTAllowed = false;
	m_flLastCLThink = 0.0f;
	m_flNextFXTime = 0.0f;
	m_flNextBlowoutFX = 0.0f;
	m_bWasEngineOn = false;
	m_bWasStarting = false;
	m_szLastHorn[0] = '\0';
	m_nLastSirenIdx = 0;
	m_bRegistered = false;
	m_flHealthFrac = 1.0f;
	m_flFuel = 100.0f;
	m_flEngineTemp = 20.0f;
	m_nEngineRPM = 0;
	m_flThrottle = 0.0f;
	m_flSteer = 0.0f;
	m_nGear = 0;
	m_nRange = 0;
	m_nLightMode = 0;
	m_bEngineOn = false;
	m_bStarting = false;
	m_bDestroyed = false;
	m_bBurning = false;
	m_bHorn = false;
	m_bBraking = false;
	m_bOccupied = false;
	m_bLocked = false;
	m_bAWD = false;
	m_bDiffLock = false;
	m_bDriverTurretOff = false;
	m_bEmergencyOn = false;
	m_nSirenIndex = 0;
	m_flBlowoutTime = 0.0f;
	m_nHeadlightStyle = 0;
	m_nBrokenLightsBits = 0;
	m_nWpnFiringBits = 0;
	m_nSmokeSalvos = 0;
	m_flSmokeReloadEnd = 0.0f;
	m_nTuneWheelIdx = 0;
	m_flTuneWheelOff = 0.0f;
	m_flTuneWheelScale = 1.0f;
	m_bFlipModel = false;
	for ( int i = 0; i < RVB_MAX_COMPONENTS; ++i ) m_flCompHealth[i] = 1.0f;
	for ( int i = 0; i < 5; ++i ) { m_nERALeft[i] = 0; m_flTuneValues[i] = 1.0f; }
}

C_RVBBase::~C_RVBBase()
{
	StopAllLoops();
	if ( m_bRegistered )
	{
		s_ClientVehicles.FindAndRemove( this );
		m_bRegistered = false;
	}
}

void C_RVBBase::UpdateOnRemove()
{
	StopAllLoops();
	if ( m_bRegistered )
	{
		s_ClientVehicles.FindAndRemove( this );
		m_bRegistered = false;
	}
	BaseClass::UpdateOnRemove();
}

void C_RVBBase::OnDataChanged( DataUpdateType_t updateType )
{
	BaseClass::OnDataChanged( updateType );

	if ( !m_pSpec && m_iszSpecName[0] )
	{
		m_pSpec = RVB_FindVehicleSpec( m_iszSpecName );
		if ( m_pSpec )
		{
			RVB_GlassClientInit( this, m_Glass, m_pSpec->model );
		}
	}

	if ( updateType == DATA_UPDATE_CREATED )
	{
		if ( !m_bRegistered )
		{
			s_ClientVehicles.AddToTail( this );
			m_bRegistered = true;
		}
		m_flLastCLThink = gpGlobals->curtime;
		SetNextClientThink( CLIENT_THINK_ALWAYS );
	}
}

int C_RVBBase::GetSeatCount() const
{
	return m_pSpec ? m_pSpec->numSeats : 0;
}

C_RVBSeat *C_RVBBase::GetSeat( int idx1Based ) const
{
	int idx = idx1Based - 1;
	if ( idx < 0 || idx >= RVB_MAX_SEATS )
		return NULL;
	return m_hSeats[idx].Get();
}

int C_RVBBase::GetGunnerHUDWeaponIndex( int seatIdx ) const
{
	return m_pSpec ? RVB_FindWeaponForSeat( *m_pSpec, seatIdx, m_bDriverTurretOff ) : -1;
}

bool C_RVBBase::AttachmentLocalClient( const char *name, Vector &outPos, QAngle &outAng ) const
{
	if ( !name || !name[0] )
		return false;

	int att = const_cast<C_RVBBase *>( this )->LookupAttachment( name );
	if ( att > 0 )
	{
		Vector wp;
		QAngle wa;
		if ( const_cast<C_RVBBase *>( this )->GetAttachment( att, wp, wa ) )
		{
			matrix3x4_t inv;
			MatrixInvert( EntityToWorldTransform(), inv );
			VectorTransform( wp, inv, outPos );
			matrix3x4_t wMat, lMat;
			AngleMatrix( wa, wMat );
			ConcatTransforms( inv, wMat, lMat );
			MatrixAngles( lMat, outAng );
			return true;
		}
	}

	if ( m_pSpec )
	{
		for ( int i = 0; i < m_pSpec->numAttachPoints; ++i )
		{
			if ( !Q_stricmp( m_pSpec->attachPoints[i].name, name ) )
			{
				outPos = m_pSpec->attachPoints[i].pos;
				outAng = m_pSpec->attachPoints[i].ang;
				return true;
			}
		}
	}
	return false;
}

void C_RVBBase::EmitOneShotSound( const char *path, int level, int pitch, float vol )
{
	if ( !path || !path[0] )
		return;
	CLocalPlayerFilter filter;
	EmitSound_t ep;
	ep.m_nChannel = CHAN_STATIC;
	ep.m_pSoundName = path;
	ep.m_flVolume = vol;
	ep.m_SoundLevel = (soundlevel_t)level;
	ep.m_nPitch = pitch;
	Vector org = GetAbsOrigin();
	ep.m_pOrigin = &org;
	EmitSound( filter, entindex(), ep );
}

void C_RVBBase::LoopSound( const char *key, const char *path, bool play, float vol, float pitch, int level )
{
	int idx = -1;
	for ( int i = 0; i < m_LoopSounds.Count(); ++i )
	{
		if ( !Q_stricmp( m_LoopSounds[i].key, key ) )
		{
			idx = i;
			break;
		}
	}

	if ( !play || !path || !path[0] || vol <= 0.002f )
	{
		if ( idx >= 0 && m_LoopSounds[idx].active )
		{
			CSoundEnvelopeController &ctrl = CSoundEnvelopeController::GetController();
			if ( m_LoopSounds[idx].pDry ) { ctrl.SoundDestroy( m_LoopSounds[idx].pDry ); m_LoopSounds[idx].pDry = NULL; }
			if ( m_LoopSounds[idx].pWet ) { ctrl.SoundDestroy( m_LoopSounds[idx].pWet ); m_LoopSounds[idx].pWet = NULL; }
			m_LoopSounds[idx].active = false;
		}
		return;
	}

	CSoundEnvelopeController &ctrl = CSoundEnvelopeController::GetController();
	C_BasePlayer *pLP = C_BasePlayer::GetLocalPlayer();
	bool inside = ( RVB_GetClientPlayerVehicle( pLP ) == this );

	int dsp = 0;
	float dryMul = 1.0f, wetMul = 0.0f;
	RVB_EvaluateAcoustics( GetAbsOrigin(), inside, dsp, dryMul, wetMul );

	if ( idx < 0 )
	{
		idx = m_LoopSounds.AddToTail();
		Q_strncpy( m_LoopSounds[idx].key, key, sizeof( m_LoopSounds[idx].key ) );
		Q_strncpy( m_LoopSounds[idx].path, path, sizeof( m_LoopSounds[idx].path ) );
		m_LoopSounds[idx].pDry = NULL;
		m_LoopSounds[idx].pWet = NULL;
		m_LoopSounds[idx].wetDSP = 0;
		m_LoopSounds[idx].active = false;
	}

	RVBLoopSoundEntry_t &e = m_LoopSounds[idx];
	if ( Q_stricmp( e.path, path ) != 0 )
	{
		if ( e.pDry ) { ctrl.SoundDestroy( e.pDry ); e.pDry = NULL; }
		if ( e.pWet ) { ctrl.SoundDestroy( e.pWet ); e.pWet = NULL; }
		Q_strncpy( e.path, path, sizeof( e.path ) );
		e.active = false;
	}

	CLocalPlayerFilter filter;
	if ( !e.pDry )
	{
		e.pDry = ctrl.SoundCreate( filter, entindex(), CHAN_STATIC, path, (soundlevel_t)level );
		if ( e.pDry )
			ctrl.Play( e.pDry, clamp( vol * dryMul, 0.0f, 1.0f ), clamp( pitch, 10.0f, 255.0f ) );
	}
	else
	{
		ctrl.SoundChangeVolume( e.pDry, clamp( vol * dryMul, 0.0f, 1.0f ), 0.0f );
		ctrl.SoundChangePitch( e.pDry, clamp( pitch, 10.0f, 255.0f ), 0.0f );
	}

	e.active = true;
	e.wetDSP = dsp;
}

void C_RVBBase::KillLoop( const char *key )
{
	LoopSound( key, NULL, false, 0.0f, 100.0f, 75 );
}

void C_RVBBase::StopAllLoops()
{
	CSoundEnvelopeController &ctrl = CSoundEnvelopeController::GetController();
	for ( int i = 0; i < m_LoopSounds.Count(); ++i )
	{
		if ( m_LoopSounds[i].pDry ) ctrl.SoundDestroy( m_LoopSounds[i].pDry );
		if ( m_LoopSounds[i].pWet ) ctrl.SoundDestroy( m_LoopSounds[i].pWet );
	}
	m_LoopSounds.RemoveAll();

	for ( int i = 0; i < RVB_MAX_WEAPONS; ++i )
	{
		if ( m_WpnFX[i].pTravSound )
		{
			ctrl.SoundDestroy( m_WpnFX[i].pTravSound );
			m_WpnFX[i].pTravSound = NULL;
		}
	}
}

static float LayerFade( float rpm, float inA, float inB, float outA, float outB )
{
	float f = 1.0f;
	if ( inB > inA )
		f = MIN( f, clamp( ( rpm - inA ) / ( inB - inA ), 0.0f, 1.0f ) );
	if ( outB > outA )
		f = MIN( f, clamp( ( outB - rpm ) / ( outB - outA ), 0.0f, 1.0f ) );
	return f;
}

void C_RVBBase::UpdateSoundLoops( float dt )
{
	if ( !m_pSpec ) return;

	if ( m_nLOD >= 3 )
	{
		StopAllLoops();
		return;
	}

	// Start/stop one-shot transitions
	if ( ( m_bStarting && !m_bWasStarting ) || ( m_bEngineOn && !m_bWasEngineOn && !m_bWasStarting ) )
	{
		if ( m_pSpec->sounds.start && m_pSpec->sounds.start[0] )
			EmitOneShotSound( m_pSpec->sounds.start, m_pSpec->sounds.level, 100, 0.9f );
	}
	else if ( !m_bEngineOn && m_bWasEngineOn && !m_bDestroyed )
	{
		if ( m_pSpec->sounds.stop && m_pSpec->sounds.stop[0] )
			EmitOneShotSound( m_pSpec->sounds.stop, m_pSpec->sounds.level, 100, 0.85f );
	}
	m_bWasEngineOn = m_bEngineOn;
	m_bWasStarting = m_bStarting;

	if ( m_pSpec->kind != RVB_VEH_HELI )
	{
		bool on = m_bEngineOn && !m_bDestroyed;
		float rpm = (float)m_nEngineRPM;
		float thr = m_flThrottle;
		float pexp = ( m_pSpec->soundPitchExp > 0.0f ) ? m_pSpec->soundPitchExp : 1.0f;
		bool ep = m_pSpec->soundEqualPower;
		int level = ( m_pSpec->sounds.level > 0 ) ? m_pSpec->sounds.level : 80;
		bool misfire = ( m_flCompHealth[RVB_COMP_ENGINE] < 0.35f && RandomFloat( 0.0f, 1.0f ) < 0.1f );

		for ( int i = 0; i < m_pSpec->sounds.numEngineLayers; ++i )
		{
			const RVBEngineSoundLayer_t &l = m_pSpec->sounds.engine[i];
			float f = LayerFade( rpm, l.fadeInStart, l.fadeInEnd, l.fadeOutStart, l.fadeOutEnd );
			if ( ep ) f = sinf( f * M_PI * 0.5f );
			float vol = f * l.vol * ( 1.0f - l.throttleVol + l.throttleVol * thr );
			if ( misfire ) vol *= 0.3f;
			float r = MAX( rpm, 1.0f ) / MAX( l.rpm, 1.0f );
			float pitch = 100.0f * ( ( pexp == 1.0f ) ? r : powf( r, pexp ) );
			char key[32];
			Q_snprintf( key, sizeof( key ), "eng%d", i );
			LoopSound( key, l.sound, on, vol, pitch, level );
		}
	}

	// Horn / emergency airhorn
	const char *horn = m_pSpec->sounds.horn;
	if ( m_pSpec->emergency.enabled && m_pSpec->emergency.horn && m_bEmergencyOn )
		horn = m_pSpec->emergency.horn;
	if ( Q_stricmp( m_szLastHorn, horn ? horn : "" ) != 0 )
	{
		KillLoop( "horn" );
		Q_strncpy( m_szLastHorn, horn ? horn : "", sizeof( m_szLastHorn ) );
	}
	LoopSound( "horn", horn, m_bHorn && !m_bDestroyed, 1.0f, 100.0f, 95 );

	// Siren
	const char *sirenSnd = NULL;
	if ( m_pSpec->emergency.enabled && m_nSirenIndex > 0 && m_nSirenIndex <= m_pSpec->emergency.numSirens && !m_bDestroyed )
		sirenSnd = m_pSpec->emergency.sirens[m_nSirenIndex - 1].sound;
	if ( m_nLastSirenIdx != m_nSirenIndex )
	{
		KillLoop( "siren" );
		m_nLastSirenIdx = m_nSirenIndex;
	}
	LoopSound( "siren", sirenSnd, sirenSnd != NULL, 0.95f, 100.0f, 100 );

	// Fire loop
	LoopSound( "fire", "ambient/fire/fire_small_loop1.wav", m_bBurning, 0.8f, 100.0f, 80 );
}

void C_RVBBase::UpdateHeadlightsAndSprites()
{
	if ( !m_pSpec || m_bDestroyed || m_nLightMode <= 0 || !m_bPTAllowed )
		return;

	Vector sum = vec3_origin;
	int n = 0;
	for ( int i = 0; i < m_pSpec->numLights; ++i )
	{
		if ( m_pSpec->lights[i].type == RVB_LIGHT_HEAD && !IsLightBroken( i ) )
		{
			Vector lp; QAngle la;
			if ( AttachmentLocalClient( m_pSpec->lights[i].attachment, lp, la ) )
			{
				Vector wp;
				EntityToWorldSpace( lp, &wp );
				sum += wp;
				n++;
			}
		}
	}
	if ( n == 0 ) return;

	Vector org = sum / (float)n;
	Vector fwd;
	AngleVectors( GetAbsAngles(), &fwd );

	float farDist = ( m_nLightMode >= 2 ) ? m_pSpec->headlightFarHigh : m_pSpec->headlightFarLow;
	if ( farDist <= 0.0f ) farDist = ( m_nLightMode >= 2 ) ? 2400.0f : 1400.0f;

	dlight_t *dl = effects->CL_AllocDlight( entindex() );
	if ( dl )
	{
		dl->origin = org + fwd * 48.0f;
		dl->color.r = 255;
		dl->color.g = 242;
		dl->color.b = 225;
		dl->radius = MIN( farDist * 0.35f, 650.0f );
		dl->die = gpGlobals->curtime + 0.08f;
		dl->decay = 1000.0f;
	}
}

void C_RVBBase::UpdateEmergencyLights()
{
	if ( !m_pSpec || !m_pSpec->emergency.enabled || !m_bEmergencyOn || m_bDestroyed || m_nLOD > 1 )
		return;

	int grp = RVB_EmergencyActiveGroup( m_pSpec->emergency, gpGlobals->curtime );
	if ( grp <= 0 ) return;

	for ( int i = 0; i < m_pSpec->emergency.numLights; ++i )
	{
		const RVBEmergencyLightSpec_t &el = m_pSpec->emergency.lights[i];
		if ( el.group != grp ) continue;

		Vector lp; QAngle la;
		if ( AttachmentLocalClient( el.attachment, lp, la ) || !el.pos.IsZero() )
		{
			Vector useL = !el.pos.IsZero() ? el.pos : lp;
			Vector wp;
			EntityToWorldSpace( useL, &wp );
			Color c = RVB_EmergencyColorByName( el.colorName );

			dlight_t *dl = effects->CL_AllocDlight( entindex() + 4096 + ( grp % 2 ) );
			if ( dl )
			{
				dl->origin = wp + Vector( 0, 0, 12.0f );
				dl->color.r = c.r();
				dl->color.g = c.g();
				dl->color.b = c.b();
				dl->radius = 240.0f;
				dl->die = gpGlobals->curtime + 0.08f;
				dl->decay = 1600.0f;
			}
			break;
		}
	}
}

static inline float RVB_LerpFloat(float t, float a, float b)
{
	return a + (b - a) * t;
}

struct RVBExhaustPresetCL_t
{
	float lugRPM;
	float rateMin;
	float rateMax;
	float lifeMin;
	float lifeMax;
	float alphaMin;
	float alphaMax;
	float sizeStartMin;
	float sizeStartMax;
	float sizeEndMin;
	float sizeEndMax;
	Color color;
};

struct RVBEngineClassPresetCL_t
{
	RVBExhaustPresetCL_t exhaust;
};

static inline const RVBEngineClassPresetCL_t& RVB_GetEngineClassPresetCL(RVBEngineClass_t kind)
{
	static const RVBEngineClassPresetCL_t petrol = {
		{ 0.35f, 1.0f, 5.0f, 0.4f, 0.9f, 25.0f, 80.0f, 4.0f, 8.0f, 16.0f, 32.0f, Color(180, 180, 185, 255) }
	};
	static const RVBEngineClassPresetCL_t diesel = {
		{ 0.45f, 3.0f, 12.0f, 0.7f, 1.6f, 60.0f, 175.0f, 6.0f, 12.0f, 28.0f, 64.0f, Color(65, 65, 70, 255) }
	};
	static const RVBEngineClassPresetCL_t sport = {
		{ 0.30f, 1.0f, 4.0f, 0.35f, 0.8f, 20.0f, 65.0f, 3.0f, 7.0f, 14.0f, 28.0f, Color(190, 190, 195, 255) }
	};

	if (kind == RVB_ENG_HEAVY_DIESEL)
		return diesel;
	if (kind == RVB_ENG_SPORT)
		return sport;
	return petrol;
}

void C_RVBBase::UpdateParticlesAndExhaust()
{
	if (!m_pSpec) return;
	float now = gpGlobals->curtime;
	if (now < m_flNextFXTime) return;
	m_flNextFXTime = now + 0.05f;

	float eng = m_flCompHealth[RVB_COMP_ENGINE];
	bool burning = m_bBurning;
	bool hot = m_flEngineTemp > 112.0f;
	bool exhaust = m_bEngineOn && m_nLOD <= 1 && RVB_GetEffectsLevel() > 0;
	if (!(eng < 0.5f || burning || hot || exhaust))
		return;

	Vector lp; QAngle la;
	Vector epos = AttachmentLocalClient("engine", lp, la) ? (EntityToWorldSpace(lp, &epos), epos) : WorldSpaceCenter();
	Vector vel = GetAbsVelocity();

	CSmartPtr<CSimpleEmitter> pEm = CSimpleEmitter::Create("rvb_veh_fx");
	if (!pEm.IsValid()) return;
	pEm->SetSortOrigin(epos);

	if (eng < 0.5f || burning || hot)
	{
		PMaterialHandle hSmoke = pEm->GetPMaterial("particle/particle_smokegrenade");
		SimpleParticle* p = (SimpleParticle*)pEm->AddParticle(sizeof(SimpleParticle), hSmoke, epos + RandomVector(-6.0f, 6.0f));
		if (p)
		{
			byte c = (hot && eng > 0.5f) ? 230 : (byte)RVB_LerpFloat(clamp(eng * 2.0f, 0.0f, 1.0f), 25.0f, 140.0f);
			p->m_Pos = epos + RandomVector(-6.0f, 6.0f);
			p->m_vecVelocity = Vector(0, 0, 50.0f) + RandomVector(-15.0f, 15.0f) + vel * 0.4f;
			p->m_flDieTime = RandomFloat(1.5f, 3.5f);
			p->m_flLifetime = 0.0f;
			p->m_uchStartAlpha = burning ? 220 : 130;
			p->m_uchEndAlpha = 0;
			p->m_uchStartSize = 8;
			p->m_uchEndSize = burning ? 90 : 50;
			p->m_flRoll = RandomFloat(0.0f, 360.0f);
			p->m_flRollDelta = RandomFloat(-1.0f, 1.0f);
			p->m_uchColor[0] = p->m_uchColor[1] = p->m_uchColor[2] = c;
			p->m_iFlags = 0;
		}
	}

	if (burning)
	{
		Vector mins = CollisionProp()->OBBMins();
		Vector maxs = CollisionProp()->OBBMaxs();
		int count = m_bDestroyed ? 4 : 2;
		for (int i = 0; i < count; ++i)
		{
			Vector pos = epos;
			if (m_bDestroyed)
			{
				Vector rl(RandomFloat(mins.x, maxs.x) * 0.8f, RandomFloat(mins.y, maxs.y) * 0.8f, RandomFloat(10.0f, 35.0f));
				EntityToWorldSpace(rl, &pos);
			}
			char fmat[48];
			Q_snprintf(fmat, sizeof(fmat), "particles/flamelet%d", RandomInt(1, 5));
			PMaterialHandle hFlame = pEm->GetPMaterial(fmat);
			SimpleParticle* p = (SimpleParticle*)pEm->AddParticle(sizeof(SimpleParticle), hFlame, pos);
			if (p)
			{
				p->m_Pos = pos + RandomVector(-5.0f, 5.0f);
				p->m_vecVelocity = Vector(0, 0, RandomFloat(40.0f, 100.0f)) + vel * 0.6f;
				p->m_flDieTime = RandomFloat(0.3f, 0.7f);
				p->m_flLifetime = 0.0f;
				p->m_uchStartAlpha = 255;
				p->m_uchEndAlpha = 0;
				p->m_uchStartSize = (byte)RandomInt(12, 26);
				p->m_uchEndSize = 2;
				p->m_flRoll = RandomFloat(0.0f, 360.0f);
				p->m_flRollDelta = RandomFloat(-3.0f, 3.0f);
				p->m_uchColor[0] = p->m_uchColor[1] = p->m_uchColor[2] = 255;
				p->m_iFlags = 0;
			}
		}

		dlight_t* dl = effects->CL_AllocDlight(entindex() + 2048);
		if (dl)
		{
			dl->origin = epos + Vector(0, 0, 20.0f);
			dl->color.r = 255; dl->color.g = 130; dl->color.b = 40;
			dl->radius = 260.0f + RandomFloat(0.0f, 60.0f);
			dl->die = now + 0.1f;
			dl->decay = 1000.0f;
		}
	}

	if (exhaust && AttachmentLocalClient("exhaust", lp, la))
	{
		Vector exWorld, exDir;
		EntityToWorldSpace(lp, &exWorld);
		VectorRotate(Vector(-1, 0, 0), EntityToWorldTransform(), exDir);
		const RVBEngineClassPresetCL_t& ec = RVB_GetEngineClassPresetCL(m_pSpec->engineClass);
		float redline = MAX(m_pSpec->engine.redlineRPM, 1000.0f);
		float rpmFrac = clamp((float)m_nEngineRPM / redline, 0.0f, 1.0f);
		float load = m_flThrottle * (0.6f + 0.4f * (1.0f - rpmFrac));
		if (m_flThrottle > 0.7f && rpmFrac < ec.exhaust.lugRPM)
			load = MIN(1.0f, load * 1.6f);

		float rate = RVB_LerpFloat(load, ec.exhaust.rateMin, ec.exhaust.rateMax);
		int n = (int)floorf(rate) + (RandomFloat(0.0f, 1.0f) < fmodf(rate, 1.0f) ? 1 : 0);
		PMaterialHandle hSmoke = pEm->GetPMaterial("particle/particle_smokegrenade");
		for (int i = 0; i < n; ++i)
		{
			SimpleParticle* p = (SimpleParticle*)pEm->AddParticle(sizeof(SimpleParticle), hSmoke, exWorld);
			if (p)
			{
				p->m_Pos = exWorld;
				p->m_vecVelocity = exDir * RandomFloat(50.0f, 130.0f + load * 110.0f) + Vector(0, 0, RandomFloat(15.0f, 40.0f)) + vel * 0.5f;
				p->m_flDieTime = RVB_LerpFloat(load, ec.exhaust.lifeMin, ec.exhaust.lifeMax);
				p->m_flLifetime = 0.0f;
				p->m_uchStartAlpha = (byte)clamp(RVB_LerpFloat(load, ec.exhaust.alphaMin, ec.exhaust.alphaMax), 5.0f, 255.0f);
				p->m_uchEndAlpha = 0;
				p->m_uchStartSize = (byte)clamp(RVB_LerpFloat(load, ec.exhaust.sizeStartMin, ec.exhaust.sizeStartMax), 2.0f, 255.0f);
				p->m_uchEndSize = (byte)clamp(RVB_LerpFloat(load, ec.exhaust.sizeEndMin, ec.exhaust.sizeEndMax), 4.0f, 255.0f);
				p->m_flRoll = RandomFloat(0.0f, 360.0f);
				p->m_flRollDelta = RandomFloat(-1.0f, 1.0f);
				p->m_uchColor[0] = (byte)ec.exhaust.color.r();
				p->m_uchColor[1] = (byte)ec.exhaust.color.g();
				p->m_uchColor[2] = (byte)ec.exhaust.color.b();
				p->m_iFlags = 0;
			}
		}
	}
}

void C_RVBBase::UpdateBlowoutFX( float now )
{
	if ( !m_pSpec || m_pSpec->ammoRack.numVents <= 0 )
		return;

	float age = now - m_flBlowoutTime;
	if ( m_flBlowoutTime <= 0.0f || age > 9.0f )
	{
		KillLoop( "blowout_vent" );
		return;
	}

	float vol = clamp( 1.0f - ( age - 6.0f ) / 3.0f, 0.0f, 1.0f );
	LoopSound( "blowout_vent", "ambient/fire/fire_big_loop1.wav", true, vol, 120.0f, 95 );

	if ( now < m_flNextBlowoutFX )
		return;
	m_flNextBlowoutFX = now + 0.03f;

	float strength = clamp( 1.2f - age / 8.0f, 0.15f, 1.0f );
	for ( int vi = 0; vi < m_pSpec->ammoRack.numVents; ++vi )
	{
		Vector lp; QAngle la;
		if ( !AttachmentLocalClient( m_pSpec->ammoRack.vents[vi], lp, la ) )
			continue;
		Vector wp, up;
		EntityToWorldSpace( lp, &wp );
		Vector lfwd;
		AngleVectors( la, &lfwd );
		VectorRotate( lfwd, EntityToWorldTransform(), up );

		CSmartPtr<CSimpleEmitter> pEm = CSimpleEmitter::Create( "rvb_blowout" );
		if ( pEm.IsValid() )
		{
			pEm->SetSortOrigin( wp );
			for ( int k = 0; k < 2; ++k )
			{
				char fmat[48];
				Q_snprintf( fmat, sizeof( fmat ), "particles/flamelet%d", RandomInt( 1, 5 ) );
				PMaterialHandle hFlame = pEm->GetPMaterial( fmat );
				SimpleParticle *p = (SimpleParticle *)pEm->AddParticle( sizeof( SimpleParticle ), hFlame, wp );
				if ( p )
				{
					p->m_Pos = wp + RandomVector( -6.0f, 6.0f );
					p->m_vecVelocity = up * RandomFloat( 500.0f, 900.0f ) * strength + RandomVector( -40.0f, 40.0f ) + GetAbsVelocity();
					p->m_flDieTime = RandomFloat( 0.35f, 0.6f );
					p->m_flLifetime = 0.0f;
					p->m_uchStartAlpha = 255;
					p->m_uchEndAlpha = 0;
					p->m_uchStartSize = (byte)( RandomFloat( 14.0f, 22.0f ) * ( 0.5f + strength ) );
					p->m_uchEndSize = (byte)MIN( 250.0f, RandomFloat( 50.0f, 80.0f ) * ( 0.5f + strength ) );
					p->m_flRoll = RandomFloat( 0.0f, 360.0f );
					p->m_flRollDelta = RandomFloat( -3.0f, 3.0f );
					p->m_uchColor[0] = 255; p->m_uchColor[1] = 220; p->m_uchColor[2] = 180;
					p->m_iFlags = 0;
				}
			}
			PMaterialHandle hSmoke = pEm->GetPMaterial( "particle/particle_smokegrenade" );
			SimpleParticle *s = (SimpleParticle *)pEm->AddParticle( sizeof( SimpleParticle ), hSmoke, wp + up * 60.0f );
			if ( s )
			{
				s->m_Pos = wp + up * 60.0f;
				s->m_vecVelocity = up * RandomFloat( 200.0f, 350.0f ) + RandomVector( -30.0f, 30.0f );
				s->m_flDieTime = RandomFloat( 2.0f, 3.5f );
				s->m_flLifetime = 0.0f;
				s->m_uchStartAlpha = 140;
				s->m_uchEndAlpha = 0;
				s->m_uchStartSize = 30;
				s->m_uchEndSize = 140;
				s->m_flRoll = RandomFloat( 0.0f, 360.0f );
				s->m_flRollDelta = RandomFloat( -0.6f, 0.6f );
				s->m_uchColor[0] = 40; s->m_uchColor[1] = 38; s->m_uchColor[2] = 36;
				s->m_iFlags = 0;
			}
		}

		dlight_t *dl = effects->CL_AllocDlight( entindex() + 8192 );
		if ( dl )
		{
			dl->origin = wp + up * 40.0f;
			dl->color.r = 255; dl->color.g = 140; dl->color.b = 50;
			dl->radius = 600.0f;
			dl->die = now + 0.1f;
			dl->decay = 1000.0f;
		}
	}
}

void C_RVBBase::SpawnWeaponShotFX( int wIdx, const RVBWeaponSpec_t &w, int barrelIdx )
{
	float yaw = m_flWpnYaw[wIdx];
	float pitch = m_flWpnPitch[wIdx];
	Vector m, d;
	MountMuzzleCL( w, yaw, pitch, barrelIdx, m, d );

	Vector wp, wdir;
	EntityToWorldSpace( m, &wp );
	VectorRotate( d, EntityToWorldTransform(), wdir );
	wdir.NormalizeInPlace();

	float fscale = ( w.flashScale > 0.0f ) ? w.flashScale : 1.0f;
	CSmartPtr<CSimpleEmitter> pEm = CSimpleEmitter::Create( "rvb_wpn_muzzle" );
	if ( pEm.IsValid() )
	{
		pEm->SetSortOrigin( wp );
		char fmat[48];
		Q_snprintf( fmat, sizeof( fmat ), "effects/muzzleflash%d", RandomInt( 1, 4 ) );
		PMaterialHandle hMat = pEm->GetPMaterial( fmat );
		SimpleParticle *p = (SimpleParticle *)pEm->AddParticle( sizeof( SimpleParticle ), hMat, wp + wdir * 4.0f );
		if ( p )
		{
			p->m_Pos = wp + wdir * 4.0f;
			p->m_vecVelocity = wdir * 60.0f + GetAbsVelocity();
			p->m_flDieTime = 0.06f;
			p->m_flLifetime = 0.0f;
			p->m_uchStartAlpha = 255;
			p->m_uchEndAlpha = 0;
			p->m_uchStartSize = (byte)clamp( 14.0f * fscale, 4.0f, 250.0f );
			p->m_uchEndSize = (byte)clamp( 22.0f * fscale, 6.0f, 250.0f );
			p->m_flRoll = RandomFloat( 0.0f, 360.0f );
			p->m_flRollDelta = 0.0f;
			p->m_uchColor[0] = p->m_uchColor[1] = p->m_uchColor[2] = 255;
			p->m_iFlags = 0;
		}
	}

	if ( w.cannon )
	{
		CEffectData ed;
		ed.m_vOrigin = wp;
		ed.m_vNormal = wdir;
		ed.m_flScale = fscale * 0.5f;
		DispatchEffect( "rvb_cannon_blast", ed );
	}
}

void C_RVBBase::UpdateWeaponsFX( float now, float dt )
{
	if ( !m_pSpec ) return;
	for ( int i = 0; i < m_pSpec->numWeapons && i < RVB_MAX_WEAPONS; ++i )
	{
		const RVBWeaponSpec_t &w = m_pSpec->weapons[i];
		RVBWeaponFXState_t &st = m_WpnFX[i];

		float targetYaw = m_flWpnYaw[i];
		float targetPitch = m_flWpnPitch[i];
		if ( !st.initialized )
		{
			st.yaw = targetYaw;
			st.pitch = targetPitch;
			st.prevPitch = targetPitch;
			st.shots = m_nWpnShots[i];
			st.initialized = true;
		}

		float k = MIN( dt * 20.0f, 1.0f );
		st.yaw = AngleNormalize( st.yaw + RVB_AngleDiff( targetYaw, st.yaw ) * k );
		st.pitch = st.pitch + ( targetPitch - st.pitch ) * k;

		if ( w.traverseSound && w.traverseSound[0] )
		{
			float mv = fabsf( RVB_AngleDiff( targetYaw, st.yaw ) ) + fabsf( st.pitch - st.prevPitch ) / MAX( dt, 0.01f );
			bool moving = mv > 1.5f && !m_bDestroyed;
			char tkey[32];
			Q_snprintf( tkey, sizeof( tkey ), "trav_%d", i );
			LoopSound( tkey, w.traverseSound, moving, clamp( mv * 0.03f, 0.05f, 0.65f ), 85.0f + MIN( mv, 20.0f ), 70 );
		}
		st.prevPitch = st.pitch;

		if ( w.kind == RVB_WPN_MISSILE )
		{
			int shots = m_nWpnShots[i];
			if ( shots > st.shots && m_nLOD <= 2 )
			{
				int bIdx = ( w.numBarrels > 0 ) ? ( shots % w.numBarrels ) : 0;
				SpawnWeaponShotFX( i, w, bIdx );
			}
			st.shots = shots;
		}
		else if ( IsWeaponFiring( i ) && m_nLOD <= 2 )
		{
			if ( st.nextFx < now - 0.1f )
				st.nextFx = now;
			float interval = 60.0f / MAX( w.rpm, 30.0f );
			int n = 0;
			while ( st.nextFx <= now && n < 4 )
			{
				st.nextFx += interval;
				n++;
			}
			if ( n > 0 )
			{
				st.fxShot += n;
				int nb = MAX( 1, w.numBarrels );
				for ( int b = 0; b < MIN( n, nb ); ++b )
					SpawnWeaponShotFX( i, w, ( st.fxShot - b ) % nb );
			}
		}
	}
}

void C_RVBBase::ClientThink()
{
	BaseClass::ClientThink();
	float now = gpGlobals->curtime;
	float dt = clamp( now - m_flLastCLThink, 0.001f, 0.5f );
	m_flLastCLThink = now;

	UpdateSoundLoops( dt );
	if ( m_nLOD <= 2 )
	{
		UpdateHeadlightsAndSprites();
		UpdateEmergencyLights();
		UpdateParticlesAndExhaust();
		UpdateBlowoutFX( now );
		UpdateWeaponsFX( now, dt );
	}

	OnVehicleClientThink( dt, m_nLOD );
}

void C_RVBBase::RotateBoneLocal(CStudioHdr* pStudioHdr, Vector* pos, Quaternion q[], int boneIdx, const QAngle& deltaAng, const Vector* pOffset, const Vector* pScale)
{
	if (!pStudioHdr || boneIdx < 0 || boneIdx >= pStudioHdr->numbones())
		return;

	if (deltaAng.x != 0.0f || deltaAng.y != 0.0f || deltaAng.z != 0.0f)
	{
		Quaternion dq;
		AngleQuaternion(deltaAng, dq);
		Quaternion out;
		QuaternionMult(q[boneIdx], dq, out);
		q[boneIdx] = out;
	}
	if (pOffset && !pOffset->IsZero())
	{
		pos[boneIdx] += *pOffset;
	}
}

void C_RVBBase::BuildTransformations( CStudioHdr *pStudioHdr, Vector *pos, Quaternion q[], const matrix3x4_t &cameraTransform, int boneMask, CBoneBitList &boneComputed )
{
	if ( m_pSpec && pStudioHdr )
	{
		for ( int i = 0; i < m_pSpec->numWeapons && i < RVB_MAX_WEAPONS; ++i )
		{
			const RVBWeaponSpec_t &w = m_pSpec->weapons[i];
			float yaw = m_WpnFX[i].initialized ? m_WpnFX[i].yaw : m_flWpnYaw[i];
			float pitch = m_WpnFX[i].initialized ? m_WpnFX[i].pitch : m_flWpnPitch[i];

			if ( w.yawBone && w.yawBone[0] )
			{
				int yb = LookupBone( w.yawBone );
				if ( yb >= 0 ) RotateBoneLocal( pStudioHdr, pos, q, yb, QAngle( 0.0f, yaw, 0.0f ) );
			}
			if ( w.pitchBone && w.pitchBone[0] )
			{
				int pb = LookupBone( w.pitchBone );
				if ( pb >= 0 ) RotateBoneLocal( pStudioHdr, pos, q, pb, QAngle( -pitch, 0.0f, 0.0f ) );
			}
			for ( int e = 0; e < w.numExtraPitchBones; ++e )
			{
				if ( w.extraPitchBones[e] && w.extraPitchBones[e][0] )
				{
					int eb = LookupBone( w.extraPitchBones[e] );
					if ( eb >= 0 ) RotateBoneLocal( pStudioHdr, pos, q, eb, QAngle( -pitch, 0.0f, 0.0f ) );
				}
			}
		}
	}

	BaseClass::BuildTransformations( pStudioHdr, pos, q, cameraTransform, boneMask, boneComputed );
}

int C_RVBBase::DrawModel( int flags )
{
	int ret = BaseClass::DrawModel( flags );

	// Draw translucent headlight/brake/emergency sprites and custom overlays
	if ( ( flags & STUDIO_TRANSPARENCY ) && m_pSpec && !m_bDestroyed && m_nLOD <= 2 )
	{
		static CMaterialReference s_GlowMat;
		if ( !s_GlowMat.IsValid() )
			s_GlowMat.Init( "sprites/light_glow02_add", TEXTURE_GROUP_CLIENT_EFFECTS );

		if ( s_GlowMat.IsValid() )
		{
			CMatRenderContextPtr pRC( materials );
			pRC->Bind( s_GlowMat );

			int mode = m_nLightMode;
			bool braking = m_bBraking;
			bool rev = IsReversing() && m_bEngineOn;
			if ( mode > 0 || braking || rev )
			{
				for ( int i = 0; i < m_pSpec->numLights; ++i )
				{
					if ( IsLightBroken( i ) ) continue;
					Vector lp; QAngle la;
					if ( !AttachmentLocalClient( m_pSpec->lights[i].attachment, lp, la ) ) continue;
					Vector wp;
					EntityToWorldSpace( lp, &wp );

					RVBLightType_t t = m_pSpec->lights[i].type;
					float sz = 0.0f;
					byte r = 255, g = 255, b = 255, a = 255;
					if ( t == RVB_LIGHT_HEAD && mode > 0 ) { sz = 48.0f; r = 255; g = 245; b = 230; }
					else if ( t == RVB_LIGHT_TAIL && ( mode > 0 || braking ) ) { sz = braking ? 34.0f : 18.0f; r = 255; g = 20; b = 10; a = braking ? 255 : 160; }
					else if ( t == RVB_LIGHT_BRAKE && braking ) { sz = 30.0f; r = 255; g = 20; b = 10; }
					else if ( t == RVB_LIGHT_REVERSE && rev ) { sz = 20.0f; }

					if ( sz > 0.0f )
					{
						Vector right = CurrentViewRight() * ( sz * 0.5f );
						Vector up = CurrentViewUp() * ( sz * 0.5f );
						IMesh *pMesh = pRC->GetDynamicMesh( true );
						CMeshBuilder mb;
						mb.Begin( pMesh, MATERIAL_QUADS, 1 );
						Vector corners[4] = { wp - right + up, wp + right + up, wp + right - up, wp - right - up };
						float uvs[4][2] = { {0,0}, {1,0}, {1,1}, {0,1} };
						for ( int k = 0; k < 4; ++k )
						{
							mb.Position3fv( corners[k].Base() );
							mb.TexCoord2f( 0, uvs[k][0], uvs[k][1] );
							mb.Color4ub( r, g, b, a );
							mb.AdvanceVertex();
						}
						mb.End();
						pMesh->Draw();
					}
				}
			}

			// Emergency lightbar sprites
			if ( m_pSpec->emergency.enabled && m_bEmergencyOn )
			{
				int grp = RVB_EmergencyActiveGroup( m_pSpec->emergency, gpGlobals->curtime );
				if ( grp > 0 )
				{
					for ( int i = 0; i < m_pSpec->emergency.numLights; ++i )
					{
						const RVBEmergencyLightSpec_t &el = m_pSpec->emergency.lights[i];
						if ( el.group != grp ) continue;
						Vector lp; QAngle la;
						if ( !AttachmentLocalClient( el.attachment, lp, la ) && el.pos.IsZero() ) continue;
						Vector useL = !el.pos.IsZero() ? el.pos : lp;
						Vector wp; EntityToWorldSpace( useL, &wp );
						Color c = RVB_EmergencyColorByName( el.colorName );
						float sz = ( el.size > 0.0f ) ? el.size : 40.0f;
						Vector right = CurrentViewRight() * ( sz * 0.5f );
						Vector up = CurrentViewUp() * ( sz * 0.5f );
						IMesh *pMesh = pRC->GetDynamicMesh( true );
						CMeshBuilder mb;
						mb.Begin( pMesh, MATERIAL_QUADS, 1 );
						Vector corners[4] = { wp - right + up, wp + right + up, wp + right - up, wp - right - up };
						float uvs[4][2] = { {0,0}, {1,0}, {1,1}, {0,1} };
						for ( int k = 0; k < 4; ++k )
						{
							mb.Position3fv( corners[k].Base() );
							mb.TexCoord2f( 0, uvs[k][0], uvs[k][1] );
							mb.Color4ub( c.r(), c.g(), c.b(), 255 );
							mb.AdvanceVertex();
						}
						mb.End();
						pMesh->Draw();
					}
				}
			}
		}

		OnVehicleClientDrawTranslucent();
	}

	return ret;
}
