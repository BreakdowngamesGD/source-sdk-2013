//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Server-side helicopter flight physics (CRVBHeli), rotor strikes,
//          pilot abilities (guns, rockets, flares, spotlight, cargo ramp, gear),
//          plus CRVBHeliRamp, CRVBFlare, and CRVBMissile entities.
//
//=============================================================================//
#ifndef RVB_HELI_H
#define RVB_HELI_H
#ifdef _WIN32
#pragma once
#endif

#include "rvb_base.h"
#include "vphysics_interface.h"

//-----------------------------------------------------------------------------
// Invisible solid cargo ramp slab carried by a transport helicopter
//-----------------------------------------------------------------------------
class CRVBHeliRamp : public CBaseAnimating
{
	DECLARE_CLASS( CRVBHeliRamp, CBaseAnimating );
	DECLARE_DATADESC();
public:
	void	SetupSlab( float len, float wid, float thick, float dropDeg );
	void	SyncPhysics();
	virtual int OnTakeDamage( const CTakeDamageInfo &info );
};

//-----------------------------------------------------------------------------
// Decoy countermeasure flare launched by helicopters
//-----------------------------------------------------------------------------
class CRVBFlare : public CBaseAnimating
{
	DECLARE_CLASS( CRVBFlare, CBaseAnimating );
	DECLARE_SERVERCLASS();
	DECLARE_DATADESC();
public:
	CRVBFlare();
	virtual void Precache();
	virtual void Spawn();
	virtual void Think();
	float	m_flExpireTime;
};

//-----------------------------------------------------------------------------
// Guided SACLOS missile or unguided rocket projectile
//-----------------------------------------------------------------------------
class CRVBMissile : public CBaseAnimating
{
	DECLARE_CLASS( CRVBMissile, CBaseAnimating );
	DECLARE_SERVERCLASS();
	DECLARE_DATADESC();
public:
	CRVBMissile();
	virtual void Precache();
	virtual void Spawn();
	virtual void Think();
	virtual void UpdateOnRemove();

	void Configure( CRVBBase *pLauncher, int weaponIdx0Based, CBasePlayer *pAttacker, const RVBMissileSpec_t &cfg, float dropSpeed = 0.0f );
	void Detonate( const trace_t *pTr = NULL );

	CNetworkVar( bool, m_bGuided );

private:
	Vector			m_vecDir;
	float			m_flBornTime;
	CHandle<CRVBBase> m_hLauncher;
	CHandle<CBasePlayer> m_hAttacker;
	int				m_nWeaponIdx;
	RVBMissileSpec_t m_Cfg;
	float			m_flBoostTime;
	float			m_flDropRate;
	bool			m_bDone;
	CSoundPatch		*m_pMotorSound;
};

//-----------------------------------------------------------------------------
// CRVBHeli
//-----------------------------------------------------------------------------
class CRVBHeli : public CRVBBase, public IMotionEvent
{
	DECLARE_CLASS( CRVBHeli, CRVBBase );
	DECLARE_SERVERCLASS();
	DECLARE_DATADESC();

public:
	CRVBHeli();
	virtual ~CRVBHeli();

	virtual const char *GetVehicleClassName() const { return "rvb_heli"; }
	virtual void	UpdateOnRemove();

	virtual void	InitVehicle( IPhysicsObject *pPhys );
	virtual void	VehicleThink( float dt );
	virtual void	OnEngineStarted();
	virtual void	OnComponentDamaged( RVBComponentType_t comp, float frac );
	virtual void	OnSeatLeft( CBasePlayer *pPlayer, int seat1Based );
	virtual void	OnDestroyed();
	virtual bool	Refuel( float litres );

	virtual bool	HasCustomWeaponAim() const { return true; }
	virtual Vector	GetCustomWeaponAimPos( int seatIdx, CBasePlayer *pPlayer, const RVBWeaponSpec_t &w );
	virtual bool	HasCustomWeaponTrigger() const { return true; }
	virtual bool	GetCustomWeaponTrigger( int seatIdx, CBasePlayer *pPlayer, const RVBWeaponSpec_t &w );

	// IMotionEvent
	virtual simresult_e Simulate( IPhysicsMotionController *pController, IPhysicsObject *pObject, float deltaTime, Vector &linear, AngularImpulse &angular );

	// Pilot mouse & abilities
	void			AccumulatePilotMouse( float mx, float my );
	void			SetPilotAimPoint( const Vector &pos );
	void			HandleAbilityInput( int abilityIdx1Based, bool pressed, CBasePlayer *pPlayer );

	CNetworkVar( float, m_flRotorFrac );
	CNetworkVar( float, m_flCollective );
	CNetworkVar( float, m_flPedal );
	CNetworkVar( float, m_flStickP );
	CNetworkVar( float, m_flStickR );
	CNetworkVar( bool,  m_bRotorBroken );
	CNetworkVar( bool,  m_bTailBroken );
	CNetworkVar( bool,  m_bNavLightsOn );
	CNetworkVar( bool,  m_bSpotlightOn );
	CNetworkVar( bool,  m_bRampOpen );
	CNetworkVar( bool,  m_bGearUp );
	CNetworkVar( bool,  m_bGunFiring );
	CNetworkVar( int,   m_nFlaresLeft );
	CNetworkArray( int, m_nAbilityAmmo, RVB_MAX_HELI_ABILITIES );
	CNetworkArray( float, m_flAbilityReload, RVB_MAX_HELI_ABILITIES );

private:
	void			HeliInput( float dt, bool landed );
	void			RotorStrikes();
	void			AbilitiesThink( float dt );
	void			FireFlares();
	void			FireRocket( const RVBHeliAbilitySpec_t &a, int abilityIdx, int ammoLeft );
	Vector			BoresightPoint( const Vector &worldFrom, float converge, float depressDeg ) const;

	IPhysicsMotionController *m_pMotionController;
	float			m_flRotor;
	float			m_flColl;
	float			m_flPedalIn;
	float			m_flStickPitch;
	float			m_flStickRoll;
	float			m_flThrust;
	float			m_flAGL;
	float			m_flMouseIdle;
	float			m_flPilotMX;
	float			m_flPilotMY;
	float			m_flLiftStuck;
	float			m_flNextStrike;
	float			m_flNextFlares;
	float			m_flGunSpin;
	float			m_flGunAcc;
	int				m_nGunSide;
	float			m_flNextRocket[RVB_MAX_HELI_ABILITIES];
	bool			m_bAbilityTrigger[RVB_MAX_HELI_ABILITIES];
	Vector			m_vecPilotAim;
	bool			m_bHasPilotAim;
	float			m_flNetNext;
	float			m_flNextAbilityUse;
	CHandle<CRVBHeliRamp> m_hRamp;
	float			m_flRampFrac;
};

#endif // RVB_HELI_H
