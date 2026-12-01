//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Shared weapon & turret IK math (exact parity with lua/rvb/sh_weapons.lua).
//
//=============================================================================//
#include "cbase.h"
#include "rvb_weapons_shared.h"
#include <math.h>

#include "tier0/memdbgon.h"

Vector RVB_RotateLocal( const Vector &v, float pitchDeg, float yawDeg )
{
	QAngle ang( pitchDeg, yawDeg, 0.0f );
	Vector out;
	VectorRotate( v, ang, out );
	return out;
}

static Vector BarrelRotate( const Vector &v, float pitch, float yaw, float rest )
{
	if ( fabsf( rest ) < 1e-4f )
		return RVB_RotateLocal( v, -pitch, yaw );
	Vector unrotated = RVB_RotateLocal( v, 0.0f, -rest );
	return RVB_RotateLocal( unrotated, -pitch, yaw + rest );
}

void RVB_TurretMuzzle( const RVBWeaponSpec_t &w, float yaw, float pitch, const RVBBarrelSpec_t *pBarrel, Vector &outPos, Vector &outDir )
{
	Vector muzzle = w.muzzle;
	Vector pivot = w.pitchPivot;
	if ( pBarrel )
	{
		if ( pBarrel->muzzle.LengthSqr() > 0.0f )
			muzzle = pBarrel->muzzle;
		if ( pBarrel->hasPivot )
			pivot = pBarrel->pivot;
	}

	float rest = w.restYaw;
	outPos = w.yawPivot + RVB_RotateLocal( pivot - w.yawPivot, 0.0f, yaw ) + BarrelRotate( muzzle - pivot, pitch, yaw, rest );
	QAngle dirAng( -pitch, yaw + rest, 0.0f );
	AngleVectors( dirAng, &outDir );
}

Vector RVB_TurretPoint( const RVBWeaponSpec_t &w, const Vector &p, float yaw )
{
	return w.yawPivot + RVB_RotateLocal( p - w.yawPivot, 0.0f, yaw );
}

Vector RVB_TurretEye( const RVBWeaponSpec_t &w, float yaw )
{
	Vector eye = w.hasEye ? w.eye : ( w.pitchPivot + Vector( -30.0f, 0.0f, 6.0f ) );
	return w.yawPivot + RVB_RotateLocal( eye - w.yawPivot, 0.0f, yaw );
}

void RVB_TurretSolve( const RVBWeaponSpec_t &w, const Vector &targetLocal, float curYaw, float &outYaw, float &outPitch )
{
	float yaw = curYaw;
	Vector pp;
	for ( int iter = 0; iter < 2; ++iter )
	{
		pp = w.yawPivot + RVB_RotateLocal( w.pitchPivot - w.yawPivot, 0.0f, yaw );
		yaw = RAD2DEG( atan2f( targetLocal.y - pp.y, targetLocal.x - pp.x ) ) - w.restYaw;
	}
	pp = w.yawPivot + RVB_RotateLocal( w.pitchPivot - w.yawPivot, 0.0f, yaw );
	float dx = targetLocal.x - pp.x;
	float dy = targetLocal.y - pp.y;
	outPitch = RAD2DEG( atan2f( targetLocal.z - pp.z, sqrtf( dx * dx + dy * dy ) ) );
	outYaw = yaw;
}

void RVB_TurretClamp( const RVBWeaponSpec_t &w, float &ioYaw, float &ioPitch )
{
	ioYaw = AngleNormalize( ioYaw );
	if ( w.hasYawClamp )
		ioYaw = clamp( ioYaw, w.yawMin, w.yawMax );
	ioPitch = clamp( ioPitch, w.pitchMin, w.pitchMax );
}

static int GetParentWeaponIdx( const RVBVehicleSpec_t &spec, int weaponIdx )
{
	int ownerIdx = RVB_ResolveWeaponOwnerIndex( spec, weaponIdx );
	if ( ownerIdx < 0 || ownerIdx >= spec.numWeapons )
		return -1;
	int onIdx = spec.weapons[ownerIdx].on - 1;
	if ( onIdx < 0 || onIdx >= spec.numWeapons || onIdx == ownerIdx )
		return -1;
	return onIdx;
}

void RVB_MountMuzzle( const RVBVehicleSpec_t &spec, const float *pMountYaws, int weaponIdx, float yaw, float pitch, const RVBBarrelSpec_t *pBarrel, Vector &outPos, Vector &outDir )
{
	const RVBWeaponSpec_t &w = spec.weapons[weaponIdx];
	RVB_TurretMuzzle( w, yaw, pitch, pBarrel, outPos, outDir );
	int pIdx = GetParentWeaponIdx( spec, weaponIdx );
	if ( pIdx < 0 )
		return;
	float py = pMountYaws ? pMountYaws[pIdx] : 0.0f;
	const RVBWeaponSpec_t &p = spec.weapons[pIdx];
	outPos = p.yawPivot + RVB_RotateLocal( outPos - p.yawPivot, 0.0f, py );
	QAngle dirAng( -pitch, yaw + py + w.restYaw, 0.0f );
	AngleVectors( dirAng, &outDir );
}

Vector RVB_MountEye( const RVBVehicleSpec_t &spec, const float *pMountYaws, int weaponIdx, float yaw )
{
	const RVBWeaponSpec_t &w = spec.weapons[weaponIdx];
	Vector e = RVB_TurretEye( w, yaw );
	int pIdx = GetParentWeaponIdx( spec, weaponIdx );
	if ( pIdx < 0 )
		return e;
	float py = pMountYaws ? pMountYaws[pIdx] : 0.0f;
	const RVBWeaponSpec_t &p = spec.weapons[pIdx];
	return p.yawPivot + RVB_RotateLocal( e - p.yawPivot, 0.0f, py );
}

void RVB_MountSolve( const RVBVehicleSpec_t &spec, const float *pMountYaws, int weaponIdx, const Vector &targetLocal, float curYaw, float &outYaw, float &outPitch )
{
	Vector tl = targetLocal;
	int pIdx = GetParentWeaponIdx( spec, weaponIdx );
	if ( pIdx >= 0 )
	{
		float py = pMountYaws ? pMountYaws[pIdx] : 0.0f;
		const RVBWeaponSpec_t &p = spec.weapons[pIdx];
		tl = p.yawPivot + RVB_RotateLocal( tl - p.yawPivot, 0.0f, -py );
	}
	RVB_TurretSolve( spec.weapons[weaponIdx], tl, curYaw, outYaw, outPitch );
}

const RVBBarrelSpec_t *RVB_WeaponBarrel( const RVBWeaponSpec_t &w, int shotCount )
{
	if ( w.numBarrels <= 0 )
		return NULL;
	int idx = ( shotCount > 0 ? ( shotCount - 1 ) : 0 ) % w.numBarrels;
	return &w.barrels[idx];
}

int RVB_ResolveWeaponOwnerIndex( const RVBVehicleSpec_t &spec, int weaponIdx )
{
	if ( weaponIdx < 0 || weaponIdx >= spec.numWeapons )
		return -1;
	int m = spec.weapons[weaponIdx].mount - 1;
	if ( m >= 0 && m < spec.numWeapons )
		return m;
	return weaponIdx;
}

bool RVB_WeaponHasSeat( const RVBWeaponSpec_t &w, int seatIdx1Based )
{
	for ( int i = 0; i < w.numSeats; ++i )
	{
		if ( w.seats[i] == seatIdx1Based )
			return true;
	}
	return false;
}

bool RVB_DriverCanTurret( const RVBVehicleSpec_t &spec )
{
	for ( int i = 0; i < spec.numWeapons; ++i )
	{
		if ( RVB_WeaponHasSeat( spec.weapons[i], 1 ) )
			return true;
	}
	return false;
}
