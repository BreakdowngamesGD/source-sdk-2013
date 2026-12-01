//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Walkable vehicle cabin rider transform carry.
//
//=============================================================================//
#include "cbase.h"
#include "rvb_walkable.h"

#ifdef CLIENT_DLL
#include "c_baseplayer.h"
#else
#include "player.h"
#include "rvb/rvb_base.h"
#endif

#include "tier0/memdbgon.h"

bool RVB_IsInsideWalkCabin( CBaseEntity *pVeh, const RVBWalkCabinSpec_t &cabin, const Vector &worldPos )
{
	if ( !pVeh || !cabin.enabled )
		return false;

	Vector localPos;
	pVeh->WorldToEntitySpace( worldPos, &localPos );

	return ( localPos.x >= cabin.mins.x && localPos.x <= cabin.maxs.x &&
			 localPos.y >= cabin.mins.y && localPos.y <= cabin.maxs.y &&
			 localPos.z >= cabin.mins.z && localPos.z <= cabin.maxs.z );
}

void RVB_WalkableApplyCarry( CBasePlayer *pPlayer, CBaseEntity *pVeh, const Vector &oldPos, const QAngle &oldAng, const Vector &newPos, const QAngle &newAng )
{
	if ( !pPlayer || !pVeh || pPlayer->IsInAVehicle() )
		return;

	matrix3x4_t oldMat, newMat, invOld;
	AngleMatrix( oldAng, oldPos, oldMat );
	AngleMatrix( newAng, newPos, newMat );
	MatrixInvert( oldMat, invOld );

	Vector plyPos = pPlayer->GetAbsOrigin();
	Vector relPos, targetPos;
	VectorTransform( plyPos, invOld, relPos );
	VectorTransform( relPos, newMat, targetPos );

	Vector delta = targetPos - plyPos;
	if ( delta.LengthSqr() > ( 256.0f * 256.0f ) )
		return;

	pPlayer->SetAbsOrigin( targetPos );

#ifndef CLIENT_DLL
	float yawDelta = AngleDiff( newAng.y, oldAng.y );
	if ( fabsf( yawDelta ) > 0.001f )
	{
		QAngle eye = pPlayer->EyeAngles();
		eye.y = AngleNormalize( eye.y + yawDelta );
		pPlayer->SnapEyeAngles( eye );
	}
#endif
}

#ifndef CLIENT_DLL
struct RVBPlayerCabinTrack_t
{
	EHANDLE hEnt;
	EHANDLE hVeh;
	Vector prevPos;
	QAngle prevAng;
	float prevTime;
	bool switchingSeat;
};

static CUtlVector<RVBPlayerCabinTrack_t> s_CabinTracks;

static RVBPlayerCabinTrack_t *FindOrCreateTrack( CBaseEntity *pEnt, bool create )
{
	if ( !pEnt )
		return NULL;

	for ( int i = s_CabinTracks.Count() - 1; i >= 0; --i )
	{
		if ( !s_CabinTracks[i].hEnt.Get() )
		{
			s_CabinTracks.Remove( i );
			continue;
		}
		if ( s_CabinTracks[i].hEnt.Get() == pEnt )
			return &s_CabinTracks[i];
	}

	if ( !create )
		return NULL;

	int idx = s_CabinTracks.AddToTail();
	s_CabinTracks[idx].hEnt = pEnt;
	s_CabinTracks[idx].hVeh = NULL;
	s_CabinTracks[idx].prevPos = vec3_origin;
	s_CabinTracks[idx].prevAng = vec3_angle;
	s_CabinTracks[idx].prevTime = 0.0f;
	s_CabinTracks[idx].switchingSeat = false;
	return &s_CabinTracks[idx];
}

void RVB_SetWalkCabin( CBaseEntity *pEnt, CBaseEntity *pVeh )
{
	RVBPlayerCabinTrack_t *pTr = FindOrCreateTrack( pEnt, pVeh != NULL );
	if ( !pTr )
		return;
	pTr->hVeh = pVeh;
	if ( pVeh )
	{
		pTr->prevPos = pVeh->GetAbsOrigin();
		pTr->prevAng = pVeh->GetAbsAngles();
		pTr->prevTime = gpGlobals->curtime;
	}
}

CBaseEntity *RVB_GetWalkCabin( CBaseEntity *pEnt )
{
	RVBPlayerCabinTrack_t *pTr = FindOrCreateTrack( pEnt, false );
	return pTr ? pTr->hVeh.Get() : NULL;
}

void RVB_UpdateWalkCabinCarry( CBasePlayer *pPlayer )
{
	if ( !pPlayer || pPlayer->IsInAVehicle() )
	{
		RVB_SetWalkCabin( pPlayer, NULL );
		return;
	}

	RVBPlayerCabinTrack_t *pTr = FindOrCreateTrack( pPlayer, false );
	CRVBBase *pVeh = pTr ? dynamic_cast<CRVBBase *>( pTr->hVeh.Get() ) : NULL;
	if ( !pVeh || !pVeh->GetSpec() || !pVeh->GetSpec()->walkCabin.enabled )
	{
		if ( pTr ) pTr->hVeh = NULL;
		return;
	}

	if ( !RVB_IsInsideWalkCabin( pVeh, pVeh->GetSpec()->walkCabin, pPlayer->GetAbsOrigin() ) )
	{
		pTr->hVeh = NULL;
		return;
	}

	Vector curPos = pVeh->GetAbsOrigin();
	QAngle curAng = pVeh->GetAbsAngles();
	RVB_WalkableApplyCarry( pPlayer, pVeh, pTr->prevPos, pTr->prevAng, curPos, curAng );
	pPlayer->SetAbsVelocity( pVeh->GetAbsVelocity() );
	pTr->prevPos = curPos;
	pTr->prevAng = curAng;
	pTr->prevTime = gpGlobals->curtime;
}

void RVB_SetPlayerSwitchingSeat( CBasePlayer *pPlayer, bool bSwitching )
{
	RVBPlayerCabinTrack_t *pTr = FindOrCreateTrack( pPlayer, bSwitching );
	if ( pTr )
		pTr->switchingSeat = bSwitching;
}

bool RVB_IsPlayerSwitchingSeat( CBasePlayer *pPlayer )
{
	RVBPlayerCabinTrack_t *pTr = FindOrCreateTrack( pPlayer, false );
	return pTr ? pTr->switchingSeat : false;
}

void RVB_ClearWalkCabinCache()
{
	s_CabinTracks.RemoveAll();
}
#endif
