//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Server-side mounted vehicle weapon controller (turrets, pintle guns,
//          coaxial guns, SACLOS ATGMs, cannon blast shockwaves, recoil,
//          loader-seat reload speedup, MBT smoke grenade launchers).
//
//=============================================================================//
#ifndef RVB_WEAPONS_SV_H
#define RVB_WEAPONS_SV_H
#ifdef _WIN32
#pragma once
#endif

#include "cbase.h"
#include "rvb_shareddefs.h"
#include "rvb_weapons_shared.h"

class CRVBBase;
class CRVBMissile;

struct RVBServerWeaponState_t
{
	float	yaw;
	float	pitch;
	int		ctrlSeat;
	int		curAmmoType;
	int		rounds[RVB_MAX_AMMO_TYPES];
	int		spares[RVB_MAX_AMMO_TYPES];
	float	reloadEnd;
	int		reloadKind;		// 0=none, 1=reload, 2=ammoSwitch
	float	nextShot;
	float	nextClick;
	float	nextNet;
	bool	firing;
	int		shots;
	CHandle<CBaseEntity> inFlightMissile;
	const char *blockedReason;
};

struct RVBSmokeCloud_t
{
	Vector	pos;
	float	radiusSqr;
	float	expireTime;
};

class CRVBWeaponController
{
public:
	CRVBWeaponController();

	void Init( CRVBBase *pVeh );
	bool Think( float dt );		// returns true if any weapon is crewed

	void CycleWeapon( CBasePlayer *pPlayer );
	void CycleAmmoType( CBasePlayer *pPlayer );
	void ManualReload( CBasePlayer *pPlayer );
	void ClearAllSpares( int weaponIdx0Based );
	bool IsWeaponEmpty( int weaponIdx0Based ) const;
	void RefillWeapon( int weaponIdx0Based );
	bool RestockSpares( int beltsToAdd );

	int  GetSelectedWeaponForSeat( int seat1Based ) const;
	void SetSelectedWeaponForSeat( int seat1Based, int wpnIdx0Based );

	bool DriverCanOperateTurret() const;
	int  GetWeaponOperator( int wpnIdx0Based, CBasePlayer *&outPlayer ) const;
	Vector GetWeaponAimEye( int wpnIdx0Based, int seatIdx1Based, CBasePlayer *pPlayer ) const;

	float GetWeaponYaw( int wpnIdx0Based ) const;
	const RVBServerWeaponState_t &GetState( int idx0 ) const { return m_State[idx0]; }

	// MBT Smoke Launchers
	void FireSmokeLaunchers( CBasePlayer *pPlayer );

private:
	void FireGun( int wpnIdx0Based, CBasePlayer *pPlayer, RVBServerWeaponState_t &s, int ownerIdx0Based );
	void FireMissile( int wpnIdx0Based, CBasePlayer *pPlayer, RVBServerWeaponState_t &s, int ownerIdx0Based );
	void ApplyRecoil( const RVBWeaponSpec_t &w, const RVBAmmoSpec_t *pAmmo, const Vector &worldSrc, const Vector &worldDir, bool isMissile );
	void CannonBlast( const RVBWeaponSpec_t &w, const Vector &worldSrc, const Vector &worldDir, float fxScale );
	void StartReload( int wpnIdx0Based, RVBServerWeaponState_t &s, int kind, float duration );
	void SyncAmmoNet( int wpnIdx0Based );

	CRVBBase *m_pVehicle;
	RVBServerWeaponState_t m_State[RVB_MAX_WEAPONS];
	int		m_SeatSelection[RVB_MAX_SEATS];		// 0-based index into spec->weapons
	int		m_SmokeSalvosLeft;
	float	m_SmokeNextTime;
	float	m_SmokeReloadEnd;
};

// Active smoke cloud concealment check for AI/NPCs
void RVB_RegisterSmokeCloud( const Vector &pos, float radius, float duration );
bool RVB_IsLineInSmokeCloud( const Vector &start, const Vector &end );

#endif // RVB_WEAPONS_SV_H
