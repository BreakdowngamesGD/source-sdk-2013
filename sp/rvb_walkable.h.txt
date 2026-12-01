//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Walkable vehicle cabin carrier (boats and helicopters) and seat-switch
//          helper state without requiring member additions to unprovided SDK headers.
//          Ported from lua/rvb/sh_walkable.lua.
//
//=============================================================================//
#ifndef RVB_WALKABLE_H
#define RVB_WALKABLE_H
#ifdef _WIN32
#pragma once
#endif

#include "rvb_shareddefs.h"

bool RVB_IsInsideWalkCabin( CBaseEntity *pVeh, const RVBWalkCabinSpec_t &cabin, const Vector &worldPos );
void RVB_WalkableApplyCarry( CBasePlayer *pPlayer, CBaseEntity *pVeh, const Vector &oldPos, const QAngle &oldAng, const Vector &newPos, const QAngle &newAng );

#ifndef CLIENT_DLL
void RVB_SetWalkCabin( CBaseEntity *pEnt, CBaseEntity *pVeh );
CBaseEntity *RVB_GetWalkCabin( CBaseEntity *pEnt );
void RVB_UpdateWalkCabinCarry( CBasePlayer *pPlayer );
void RVB_SetPlayerSwitchingSeat( CBasePlayer *pPlayer, bool bSwitching );
bool RVB_IsPlayerSwitchingSeat( CBasePlayer *pPlayer );
void RVB_ClearWalkCabinCache();
#endif

#endif // RVB_WALKABLE_H
