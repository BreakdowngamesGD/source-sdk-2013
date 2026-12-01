//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Base server entity for all RVB vehicles (CRVBBase). Handles armor
//          penetration, ERA blocks, blowout/carousel ammo racks, component
//          health, fuel, cooling/overheating, fire, repair/refuel, seats,
//          Hammer KeyValues & I/O, and mounted weapon controller integration.
//
//=============================================================================//
#ifndef RVB_BASE_H
#define RVB_BASE_H
#ifdef _WIN32
#pragma once
#endif

#include "cbase.h"
#include "rvb_shareddefs.h"
#include "rvb_vehicle_registry.h"
#include "rvb_tune_shared.h"
#include "rvb_glass_shared.h"
#include "rvb_weapons_sv.h"
#include "vphysics/constraints.h"

class CRVBSeat;

//-----------------------------------------------------------------------------
// Key state read each tick from the driver
//-----------------------------------------------------------------------------
struct RVBDriverKeys_t
{
	bool present;
	bool fwd;
	bool back;
	bool left;
	bool right;
	bool jump;
	bool speed;
	bool att1;
	bool att2;
	bool manual;
	bool assist;
	bool tc;

	void Reset()
	{
		present = fwd = back = left = right = jump = speed = att1 = att2 = false;
		manual = false;
		assist = true;
		tc = true;
	}
};

//-----------------------------------------------------------------------------
// Runtime component health
//-----------------------------------------------------------------------------
struct RVBComponentState_t
{
	bool enabled;
	Vector pos;
	float radius;
	float hp;
	float maxHp;
};

//-----------------------------------------------------------------------------
// CRVBBase
//-----------------------------------------------------------------------------
class CRVBBase : public CBaseAnimating
{
	DECLARE_CLASS(CRVBBase, CBaseAnimating);
	DECLARE_SERVERCLASS();
	DECLARE_DATADESC();

public:
	CRVBBase();
	virtual ~CRVBBase();

	virtual void	Spawn();
	virtual void	Precache();
	virtual void	Activate();
	void Think();
	virtual void	UpdateOnRemove();
	virtual bool	KeyValue(const char* szKeyName, const char* szValue);

	// Fixes Bug #2 (+USE entry) & Bug #3 (VPhysics / BBOX collision)
	virtual int		ObjectCaps();
	virtual bool	ShouldCollide(int collisionGroup, int contentsMask);
	virtual bool	CreateVPhysics();
	virtual void	Use(CBaseEntity* pActivator, CBaseEntity* pCaller, USE_TYPE useType, float value);


	virtual int		OnTakeDamage(const CTakeDamageInfo& info);
	virtual void	TraceAttack(const CTakeDamageInfo& info, const Vector& vecDir, trace_t* ptr, CDmgAccumulator* pAccumulator);
	virtual void	VPhysicsCollision(int index, gamevcollisionevent_t* pEvent);

	void			ResetUseKey(CBasePlayer* pPlayer);

	friend class CRVBVehicleTraceFilter;

	// Subclass virtual hooks
	virtual const char* GetVehicleClassName() const { return "rvb_base"; }
	virtual void	InitVehicle(IPhysicsObject* pPhys) {}
	virtual void	VehicleThink(float dt) {}
	virtual void	OnEngineStarted() {}
	virtual void	OnComponentDamaged(RVBComponentType_t comp, float frac) {}
	virtual void	DamageWheelsAt(const Vector& localPos, float amount, const char* kind) {}
	virtual bool	RepairWheels(float amount) { return false; }
	virtual void	OnTuneChanged() {}
	virtual void	OnSeatEntered(CBasePlayer* pPlayer, int seat1Based);
	virtual void	OnSeatLeft(CBasePlayer* pPlayer, int seat1Based) {}
	virtual void	OnDestroyed();
	virtual void	CycleLights();
	virtual bool	Refuel(float litres);

	// Weapon controller hooks (for heli boresight / pilot trigger override)
	virtual bool	HasCustomWeaponAim() const { return false; }
	virtual Vector	GetCustomWeaponAimPos(int seatIdx, CBasePlayer* pPlayer, const RVBWeaponSpec_t& w) { return vec3_origin; }
	virtual bool	HasCustomWeaponTrigger() const { return false; }
	virtual bool	GetCustomWeaponTrigger(int seatIdx, CBasePlayer* pPlayer, const RVBWeaponSpec_t& w) { return false; }

	// Spec access
	const RVBVehicleSpec_t* GetSpec() const { return m_pSpec; }
	bool			AttachmentLocal(const char* name, Vector& outPos, QAngle& outAng) const;
	void			ResolveLocalPoint(const char* attName, const Vector& fallback, Vector& outPos) const;

	// Systems & controls
	void			CreateSeats();
	CRVBSeat* GetSeat(int seat1Based) const;
	CBasePlayer* GetDriver() const { return m_hDriver.Get(); }
	void			GetOccupants(CUtlVector<CBasePlayer*>& out) const;

	void			ReadKeys(CBasePlayer* pDriver);
	void			ToggleEngine();
	void			StartEngine();
	void			StopEngine(bool stalled = false);
	bool			CanEngineRun() const;
	bool			EngineSubmerged() const;
	void			UpdateSystems(float dt);

	// Armor & damage
	float			CompFrac(RVBComponentType_t comp) const;
	void			DamageComponent(RVBComponentType_t comp, float amount);
	void			DamageChassis(float amount, CBaseEntity* pAttacker);
	void			DamageAt(const Vector& localPos, float amount, const char* kind, CBaseEntity* pAttacker);
	bool			IsLightVehicle() const;
	float			BulletPenetration(const CTakeDamageInfo& info, bool& outHeavy);
	int				ArmorFace(const Vector& worldDir, float& outThick, float& outCos) const; // 0=front,1=side,2=rear,3=top,4=bottom
	void			BulletToOccupants(const Vector& pos, const Vector& dir, float amount, CBaseEntity* pAttacker);
	float			ArmorBullet(const CTakeDamageInfo& info, const Vector& pos, float amount, CBaseEntity* pAttacker);
	void			TakeAntiTankHit(const CTakeDamageInfo& info, const Vector& localPos, const Vector& pos);
	void			ImpactFX(const gamevcollisionevent_t* pEvent, CBaseEntity* pHit, float speedMS);

	// MBT ERA / ammo rack / blowout / turret toss
	bool			UseERA(int face, const Vector& worldPos);
	Vector			AmmoRackPos() const;
	void			BlowOut(CBaseEntity* pAttacker, bool destroyed);
	void			TurretToss(CBaseEntity* pAttacker);
	bool			Repair(float amount);
	void			Destroy(CBaseEntity* pAttacker = NULL);

	// Emergency / horn / turret lock
	void			ToggleEmergency();
	void			CycleSiren();
	void			SetHorn(bool on);
	void			SetLocked(bool locked) { m_bLocked = locked; }
	bool			GetLocked() const { return m_bLocked; }
	void			SetLockOwner(CBasePlayer* pOwner) { m_hLockOwner = pOwner; }
	CBasePlayer* GetLockOwner() const { return m_hLockOwner.Get(); }
	void			SetOccupied(bool occ) { m_bOccupied = occ; }
	bool			GetOccupied() const { return m_bOccupied; }
	bool			GetDestroyed() const { return m_bDestroyed; }
	bool			GetEngineOn() const { return m_bEngineOn; }
	bool			GetStarting() const { return m_bStarting; }
	bool			GetBurning() const { return m_bBurning; }
	void			SetBurning(bool b) { m_bBurning = b; }
	float			GetFuel() const { return m_flFuel; }
	float			GetEngineTemp() const { return m_flEngineTemp; }

	// Weapon controller access
	CRVBWeaponController* GetWeaponController() { return &m_Weapons; }
	void			SetIncomingBulletMeta(float pen, bool heavy, bool heat);

	// Tuning access
	const RVBTuneState_t& GetTune() const { return m_Tune; }
	void			ApplyTune(const RVBTuneState_t& tune);

	// Glass damage & sync
	RVBGlassInstance_t* GetGlassInstance() { return &m_Glass; }
	void			InitGlass();
	void			SyncGlassToPlayer(CBasePlayer* pPlayer);

	// Hammer Inputs
	void			InputStartEngine(inputdata_t& inputdata);
	void			InputStopEngine(inputdata_t& inputdata);
	void			InputLock(inputdata_t& inputdata);
	void			InputUnlock(inputdata_t& inputdata);
	void			InputDestroy(inputdata_t& inputdata);
	void			InputRepair(inputdata_t& inputdata);
	void			InputRefuel(inputdata_t& inputdata);
	void			InputCycleLights(inputdata_t& inputdata);
	void			InputToggleEmergency(inputdata_t& inputdata);

	// Public state used by weapons/seats
	bool			m_bCrewKillInProgress;
	CUtlVector<EHANDLE> m_hTraceFilter;

	// Networked state
	CNetworkVar(string_t, m_iszSpecName);
	CNetworkVar(float, m_flHealthFrac);
	CNetworkVar(float, m_flFuel);
	CNetworkVar(float, m_flEngineTemp);
	CNetworkVar(int, m_nEngineRPM);
	CNetworkVar(float, m_flThrottle);
	CNetworkVar(float, m_flSteer);
	CNetworkVar(int, m_nGear);
	CNetworkVar(int, m_nRange);
	CNetworkVar(int, m_nLightMode);
	CNetworkVar(bool, m_bEngineOn);
	CNetworkVar(bool, m_bStarting);
	CNetworkVar(bool, m_bDestroyed);
	CNetworkVar(bool, m_bBurning);
	CNetworkVar(bool, m_bHorn);
	CNetworkVar(bool, m_bBraking);
	CNetworkVar(bool, m_bOccupied);
	CNetworkVar(bool, m_bLocked);
	CNetworkVar(bool, m_bAWD);
	CNetworkVar(bool, m_bDiffLock);
	CNetworkVar(bool, m_bDriverTurretOff);
	CNetworkVar(bool, m_bEmergencyOn);
	CNetworkVar(int, m_nSirenIndex);
	CNetworkVar(float, m_flBlowoutTime);
	CNetworkVar(int, m_nHeadlightStyle);
	CNetworkHandle(CBasePlayer, m_hDriver);

	CNetworkArray(float, m_flCompHealth, RVB_MAX_COMPONENTS);
	CNetworkVar(int, m_nBrokenLightsBits);
	CNetworkArray(int, m_nERALeft, 5);
	CNetworkArray(CHandle<CRVBSeat>, m_hSeats, RVB_MAX_SEATS);

	// Weapon networked telemetry (up to 8 weapons)
	CNetworkArray(float, m_flWpnYaw, RVB_MAX_WEAPONS);
	CNetworkArray(float, m_flWpnPitch, RVB_MAX_WEAPONS);
	CNetworkArray(int, m_nWpnAmmo, RVB_MAX_WEAPONS);
	CNetworkArray(int, m_nWpnSpares, RVB_MAX_WEAPONS);
	CNetworkArray(int, m_nWpnAmmoType, RVB_MAX_WEAPONS);
	CNetworkArray(float, m_flWpnReloadEnd, RVB_MAX_WEAPONS);
	CNetworkArray(float, m_flWpnRefillAt, RVB_MAX_WEAPONS);
	CNetworkArray(int, m_nWpnShots, RVB_MAX_WEAPONS);
	CNetworkArray(int, m_nWpnCtrlSeat, RVB_MAX_WEAPONS);
	CNetworkVar(int, m_nWpnFiringBits);
	CNetworkVar(int, m_nSmokeSalvos);
	CNetworkVar(float, m_flSmokeReloadEnd);

	// Tune synced to client
	CNetworkArray(float, m_flTuneValues, 5); // power, brake, steer, spring, damp
	CNetworkVar(int, m_nTuneWheelIdx);
	CNetworkVar(float, m_flTuneWheelOff);
	CNetworkVar(float, m_flTuneWheelScale);
	CNetworkVar(bool, m_bFlipModel);

protected:
	const RVBVehicleSpec_t* m_pSpec;
	RVBDriverKeys_t	m_Keys;
	RVBComponentState_t m_Comp[RVB_COMP_COUNT];
	RVBTuneState_t	m_Tune;
	CRVBWeaponController m_Weapons;
	CUtlVector<Vector> m_LightPositions;

	float			m_flMaxHealthPts;
	float			m_flHealthPts;
	float			m_flCoolant;
	float			m_flEnginePowerKW;
	bool			m_bFireRisk;
	bool			m_bBlownOut;

	float			m_flLastThinkTime;
	float			m_flStartDoneTime;
	float			m_flNextBurnHurt;
	float			m_flNextRicochetFX;
	float			m_flNextATHitTime;
	float			m_flNextCrashTime;
	float			m_flNextImpactFXTime;
	float			m_flLastImpactSpeed;
	float			m_flNextGlassKnock;
	float			m_flRestockAcc;
	float			m_flNextLockedMsg;

	// Incoming tagged bullet metadata
	float			m_flIncomingPen;
	bool			m_bHasIncomingPen;
	bool			m_bIncomingHeavy;
	bool			m_bIncomingHeat;

	// Hammer spawn overrides
	bool			m_bStartEngineOnSpawn;
	bool			m_bSpawnLocked;
	float			m_flSpawnFuelFrac;
	CHandle<CBasePlayer> m_hLockOwner;

	// Glass state
	RVBGlassInstance_t m_Glass;

	// Hammer Outputs
	COutputEvent	m_OnEngineStart;
	COutputEvent	m_OnEngineStop;
	COutputEvent	m_OnDestroyed;
	COutputEvent	m_OnPlayerEnter;
	COutputEvent	m_OnPlayerExit;
};

// Static factory helper for `rvb_spawn` and Hammer
CRVBBase* RVB_SpawnVehicleByClass(const char* classname, const Vector& pos, const QAngle& ang, CBasePlayer* pOwner = NULL);

#endif // RVB_BASE_H
