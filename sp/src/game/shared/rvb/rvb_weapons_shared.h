//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Shared weapon & turret IK math, barrel resolution, and seat ownership.
//          Ported from lua/rvb/sh_weapons.lua.
//
//=============================================================================//
#ifndef RVB_WEAPONS_SHARED_H
#define RVB_WEAPONS_SHARED_H
#ifdef _WIN32
#pragma once
#endif

#include "rvb_shareddefs.h"

// Model-space IK & transforms
Vector RVB_RotateLocal( const Vector &v, float pitchDeg, float yawDeg );
void   RVB_TurretMuzzle( const RVBWeaponSpec_t &w, float yaw, float pitch, const RVBBarrelSpec_t *pBarrel, Vector &outPos, Vector &outDir );
Vector RVB_TurretEye( const RVBWeaponSpec_t &w, float yaw );
Vector RVB_TurretPoint( const RVBWeaponSpec_t &w, const Vector &p, float yaw );
void   RVB_TurretSolve( const RVBWeaponSpec_t &w, const Vector &targetLocal, float curYaw, float &outYaw, float &outPitch );
void   RVB_TurretClamp( const RVBWeaponSpec_t &w, float &ioYaw, float &ioPitch );

// Parent turret aware transforms
void   RVB_MountMuzzle( const RVBVehicleSpec_t &spec, const float *pMountYaws, int weaponIdx, float yaw, float pitch, const RVBBarrelSpec_t *pBarrel, Vector &outPos, Vector &outDir );
Vector RVB_MountEye( const RVBVehicleSpec_t &spec, const float *pMountYaws, int weaponIdx, float yaw );
void   RVB_MountSolve( const RVBVehicleSpec_t &spec, const float *pMountYaws, int weaponIdx, const Vector &targetLocal, float curYaw, float &outYaw, float &outPitch );

const RVBBarrelSpec_t *RVB_WeaponBarrel( const RVBWeaponSpec_t &w, int shotCount );
int RVB_ResolveWeaponOwnerIndex( const RVBVehicleSpec_t &spec, int weaponIdx );
bool RVB_WeaponHasSeat( const RVBWeaponSpec_t &w, int seatIdx1Based );
bool RVB_DriverCanTurret( const RVBVehicleSpec_t &spec );

#endif // RVB_WEAPONS_SHARED_H
