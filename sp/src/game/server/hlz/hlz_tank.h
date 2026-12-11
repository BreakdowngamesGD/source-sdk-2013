//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Unified Armored & Armed Vehicle Framework for Entropy: Zero 2 / HLZ.
//          Provides shared server-side AI NPC ground navigation (CNPC_TankBase),
//          drivable VPhysics locomotion (CTankDriveableBase), shadow collision
//          proxies (CTankCollisionProxy / CTankSubShadowProxy), shells & guided
//          ATGMs (CTankShell / CTankATGM), 4x4 animated visual wheel props
//          (CTankWheelProp), multi-part destroyed wreckage spawning, and
//          seamless +use NPC <-> Vehicle swapping.
//
//=============================================================================//

#ifndef HLZ_TANK_H
#define HLZ_TANK_H

#ifdef _WIN32
#pragma once
#endif

#include "ai_basenpc.h"
#include "vehicle_base.h"
#include "smoke_trail.h"

class CSoundPatch;
class CTankDriveableBase;
class CNPC_TankBase;

#define TANK_MAX_SUSPENSION		7
#define TANK_MAX_SMOKE_TRAILS	4
#define TANK_MAX_EXPLOSIONS		4

// Spawnflags for AI vehicles
#define SF_TANK_NO_PRIMARY_ATTACK	( 1 << 16 )
#define SF_TANK_NO_SECONDARY_ATTACK	( 1 << 17 )
#define SF_TANK_NOT_DRIVABLE		( 1 << 18 )
#define SF_TANK_FRIENDLY_TO_PLAYER	( 1 << 19 )

// Spawnflags for drivable vehicles
#define SF_TANK_VEH_NOT_DRIVABLE	( 1 << 16 )
#define SF_TANK_VEH_SWAP_ON_EXIT	( 1 << 17 )

enum TankForwardAxis_t
{
	TANK_AXIS_POS_Y = 0,	// +Y fwd, +X right (models/t72.mdl)
	TANK_AXIS_NEG_X,		// -X fwd, +Y right (models/avx/t72.mdl, avx/m1a1.mdl, avx/humvee.mdl)
	TANK_AXIS_POS_X,		// +X fwd, -Y right (models/avx/bmp1.mdl, avx/bmp2.mdl)
	TANK_AXIS_NEG_Y,		// -Y fwd, -X right
};

enum TankMobilityMode_t
{
	TANK_MOBILITY_TRACKED = 0,
	TANK_MOBILITY_WHEELED_4X4,
};

enum TankPrimaryMode_t
{
	TANK_PRI_CANNON = 0,	// High-explosive projectile shell
	TANK_PRI_AUTOCANNON,	// Rapid explosive autocannon projectile / bolt
	TANK_PRI_MG_ONLY,		// Heavy machine gun hitscan primary
};

enum TankSecondaryMode_t
{
	TANK_SEC_MG = 0,		// Coaxial / roof machine gun(s)
	TANK_SEC_ATGM,			// Guided anti-tank missile (muzzle_missile)
	TANK_SEC_NONE,			// No secondary weapon (e.g. Humvee uses zoom/boost or burst)
};

enum TankMoveMode_t
{
	TANK_MOVE_IDLE = 0,
	TANK_MOVE_PIVOT,
	TANK_MOVE_FORWARD,
	TANK_MOVE_REVERSE,
};

struct TankWreckageConfig_t
{
	const char* pszChassisModel;		// Destroyed/charred chassis hull prop (fallback: live model)
	const char* pszTurretModel;		// Popped cook-off turret model (NULL if wheeled / no popped turret)
	const char* pszScorchModel;		// Ground scorch prop (NULL to skip)
	const char* pszWheelModel;			// Detached wheel prop for wheeled vehicles (NULL if tracked)
	float		flTurretUpOffset;		// Vertical spawn offset for popped turret
	float		flExplosionDamage;
	float		flExplosionRadius;
};

struct TankWheelLayout_t
{
	const char* pszWheelModel;
	Vector		vecOffsets[4];			// Local vehicle-space offsets (FL, FR, RL, RR): x=fwd, y=right, z=up
	float		flWheelRadius;
	float		flMaxSteerAngle;
	float		flYawOffsetLeft;		// Model orientation offset on left wheels
	float		flYawOffsetRight;		// Model orientation offset on right wheels
};

// Shared transform helpers
void TankComputeVectors(const matrix3x4_t& entityToWorld, TankForwardAxis_t eAxis, Vector* pForward, Vector* pRight, Vector* pUp);
void TankComputeAngleVectors(const QAngle& angles, TankForwardAxis_t eAxis, Vector* pForward, Vector* pRight, Vector* pUp);
void TankBuildGroundMatrix(const Vector& vecFwd, const Vector& vecRight, const Vector& vecUp, TankForwardAxis_t eAxis, matrix3x4_t& matOut);
float TankGetHullYawOffset(TankForwardAxis_t eAxis);

//-----------------------------------------------------------------------------
// Purpose: Trace filter ignoring a vehicle and all of its proxies/wheels
//-----------------------------------------------------------------------------
class CTraceFilterTank : public CTraceFilterSimple
{
public:
	CTraceFilterTank(const IHandleEntity* pTank, int collisionGroup);
	virtual bool ShouldHitEntity(IHandleEntity* pHandleEntity, int contentsMask);

private:
	const CBaseEntity* m_pTankEntity;
};

//-----------------------------------------------------------------------------
// Purpose: Non-rendering SOLID_VPHYSICS shadow copy of a vehicle .mdl
//-----------------------------------------------------------------------------
class CTankCollisionProxy : public CBaseAnimating
{
	DECLARE_CLASS(CTankCollisionProxy, CBaseAnimating);
	DECLARE_DATADESC();

public:
	static CTankCollisionProxy* Create(CBaseEntity* pOwner, const char* pszModelName);

	virtual void	Spawn(void);
	virtual int		UpdateTransmitState(void);
	virtual int		ObjectCaps(void);
	virtual void	Use(CBaseEntity* pActivator, CBaseEntity* pCaller, USE_TYPE useType, float value);
	virtual void	TraceAttack(const CTakeDamageInfo& info, const Vector& vecDir, trace_t* ptr, CDmgAccumulator* pAccumulator = NULL);
	virtual int		OnTakeDamage(const CTakeDamageInfo& info);
	virtual void	Touch(CBaseEntity* pOther) {}
	virtual void	VPhysicsCollision(int index, gamevcollisionevent_t* pEvent) {}

	void			SyncToTransform(const Vector& vecOrigin, const QAngle& angAngles, float flDeltaTime);
};

//-----------------------------------------------------------------------------
// Purpose: Non-rendering SOLID_BBOX VPhysics shadow collider for rotating
//          turret dome & elevating cannon barrel
//-----------------------------------------------------------------------------
class CTankSubShadowProxy : public CBaseEntity
{
	DECLARE_CLASS(CTankSubShadowProxy, CBaseEntity);
	DECLARE_DATADESC();

public:
	static CTankSubShadowProxy* Create(CBaseEntity* pOwner, const Vector& vecMins, const Vector& vecMaxs);

	virtual void	Spawn(void);
	virtual int		UpdateTransmitState(void);
	virtual int		ObjectCaps(void);
	virtual void	Use(CBaseEntity* pActivator, CBaseEntity* pCaller, USE_TYPE useType, float value);
	virtual void	TraceAttack(const CTakeDamageInfo& info, const Vector& vecDir, trace_t* ptr, CDmgAccumulator* pAccumulator = NULL);
	virtual int		OnTakeDamage(const CTakeDamageInfo& info);
	virtual void	Touch(CBaseEntity* pOther) {}
	virtual void	VPhysicsCollision(int index, gamevcollisionevent_t* pEvent) {}

	void			SyncToTransform(const Vector& vecOrigin, const QAngle& angAngles, float flDeltaTime);
};

void UpdateTankTurretAndBarrelProxies(
	CBaseAnimating* pTank,
	const char* pszTurretBoneName,
	float flTurretYaw,
	int nCannonMuzzleAttachment,
	CTankSubShadowProxy* pTurretProxy,
	CTankSubShadowProxy* pBarrelProxy,
	float flDeltaTime);

//-----------------------------------------------------------------------------
// Purpose: Visual wheel prop (e.g. avx/humvee_wheel.mdl) driven by chassis speed/steer
//-----------------------------------------------------------------------------
class CTankWheelProp : public CBaseAnimating
{
	DECLARE_CLASS(CTankWheelProp, CBaseAnimating);
	DECLARE_DATADESC();

public:
	static CTankWheelProp* Create(CBaseEntity* pOwner, const char* pszModelName);

	virtual void	Spawn(void);
	virtual int		ObjectCaps(void);
	virtual void	Use(CBaseEntity* pActivator, CBaseEntity* pCaller, USE_TYPE useType, float value);
	virtual void	TraceAttack(const CTakeDamageInfo& info, const Vector& vecDir, trace_t* ptr, CDmgAccumulator* pAccumulator = NULL);
	virtual int		OnTakeDamage(const CTakeDamageInfo& info);
};

void UpdateTankWheelProps(
	CBaseEntity* pTank,
	const TankWheelLayout_t& layout,
	CHandle<CTankWheelProp> wheels[4],
	float flSteerDeg,
	float flSpinDeg);

//-----------------------------------------------------------------------------
// Purpose: Explosive Cannon / Autocannon Projectile (t72_shell / tank_shell)
//-----------------------------------------------------------------------------
class CTankShell : public CBaseCombatCharacter
{
	DECLARE_CLASS(CTankShell, CBaseCombatCharacter);

public:
	CTankShell();
	~CTankShell();

	static CTankShell* Create(
		const Vector& vecOrigin,
		const QAngle& angAngles,
		const Vector& vecVelocity,
		CBaseEntity* pOwner,
		float flDamage = 350.0f,
		float flRadius = 260.0f,
		float flScale = 1.35f,
		float flGravity = 0.15f,
		const char* pszImpactSound = "T72.CannonImpact",
		bool bLightImpact = false);

	virtual void	Precache(void);
	virtual void	Spawn(void);
	virtual void	UpdateOnRemove(void);
	virtual unsigned int PhysicsSolidMaskForEntity(void) const;

	void			ShellTouch(CBaseEntity* pOther);
	void			FlyThink(void);
	void			Detonate(const trace_t* pTrace = NULL);

	DECLARE_DATADESC();

private:
	float				m_flDamage;
	float				m_flDamageRadius;
	float				m_flShellScale;
	float				m_flShellGravity;
	bool				m_bLightImpact;
	string_t			m_iszImpactSound;
	float				m_flSpawnTime;
	bool				m_bDetonated;
	CHandle<SmokeTrail>	m_hSmokeTrail;
};

//-----------------------------------------------------------------------------
// Purpose: Guided Anti-Tank Guided Missile (ATGM) for BMP-1 / BMP-2
//-----------------------------------------------------------------------------
class CTankATGM : public CBaseCombatCharacter
{
	DECLARE_CLASS(CTankATGM, CBaseCombatCharacter);

public:
	CTankATGM();
	~CTankATGM();

	static CTankATGM* Create(
		const Vector& vecOrigin,
		const QAngle& angAngles,
		const Vector& vecDir,
		CBaseEntity* pOwner,
		CBaseEntity* pTargetEnt,
		float flSpeed = 1650.0f,
		float flDamage = 320.0f,
		float flRadius = 240.0f);

	virtual void	Precache(void);
	virtual void	Spawn(void);
	virtual void	UpdateOnRemove(void);
	virtual unsigned int PhysicsSolidMaskForEntity(void) const;

	void			MissileTouch(CBaseEntity* pOther);
	void			GuideThink(void);
	void			Detonate(const trace_t* pTrace = NULL);

	DECLARE_DATADESC();

private:
	float				m_flSpeed;
	float				m_flDamage;
	float				m_flDamageRadius;
	float				m_flSpawnTime;
	bool				m_bDetonated;
	EHANDLE				m_hGuideTarget;
	CHandle<SmokeTrail>	m_hSmokeTrail;
};

// Shared multi-part wreckage spawner (uses destroyed chassis, popped turret, scorch, wheels)
void SpawnTankWreckage(
	CBaseEntity* pTank,
	const TankWreckageConfig_t& cfg,
	int nSkin,
	int nBody,
	const Vector& vecInheritVel,
	const TankWheelLayout_t* pWheelLayout = NULL);

//-----------------------------------------------------------------------------
// Purpose: Shared server vehicle interface for all HLZ armored vehicles
//-----------------------------------------------------------------------------
class CTankFourWheelServerVehicle : public CFourWheelServerVehicle
{
	DECLARE_CLASS(CTankFourWheelServerVehicle, CFourWheelServerVehicle);

public:
	virtual void	GetVehicleViewPosition(int nRole, Vector* pOrigin, QAngle* pAngles, float* pFOV = NULL);
	virtual bool	GetPassengerExitPoint(int nRole, Vector* pExitPoint, QAngle* pAngles);

	virtual bool	NPC_HasPrimaryWeapon(void) { return true; }
	virtual void	NPC_AimPrimaryWeapon(Vector vecTarget);
	virtual bool	NPC_HasSecondaryWeapon(void);
	virtual void	NPC_AimSecondaryWeapon(Vector vecTarget);

	virtual void	Weapon_PrimaryRanges(float* flMinRange, float* flMaxRange);
	virtual void	Weapon_SecondaryRanges(float* flMinRange, float* flMaxRange);
	virtual float	Weapon_PrimaryCanFireAt(void);
	virtual float	Weapon_SecondaryCanFireAt(void);
};

//-----------------------------------------------------------------------------
// Purpose: Base drivable armored vehicle / tank / IFV / tactical 4x4
//-----------------------------------------------------------------------------
class CTankDriveableBase : public CPropVehicleDriveable
{
	DECLARE_CLASS(CTankDriveableBase, CPropVehicleDriveable);
	DECLARE_SERVERCLASS();
	DECLARE_DATADESC();

public:
	CTankDriveableBase();

	// Variant descriptor hooks
	virtual const char* GetHudLabel(void) const { return "TANK"; }
	virtual TankForwardAxis_t	GetForwardAxis(void) const { return TANK_AXIS_POS_Y; }
	virtual TankMobilityMode_t	GetMobilityMode(void) const { return TANK_MOBILITY_TRACKED; }
	virtual TankPrimaryMode_t	GetPrimaryWeaponMode(void) const { return TANK_PRI_CANNON; }
	virtual TankSecondaryMode_t	GetSecondaryWeaponMode(void) const { return TANK_SEC_MG; }

	virtual const char* GetDefaultModelName(void) const { return "models/t72.mdl"; }
	virtual const char* GetDefaultVehicleScript(void) const { return "scripts/vehicles/t72.txt"; }
	virtual const char* GetPairedNPCClassname(void) const { return "npc_t72"; }
	virtual int					GetMaxArmorHealth(void) const { return 1500; }
	virtual int					GetSuspensionCount(void) const { return 6; }

	// Bone & attachment names
	virtual const char* GetTurretBoneName(void) const { return "cannon_yaw"; }
	virtual const char* GetCannonYawPoseName(void) const { return "cannon_aim_yaw"; }
	virtual const char* GetCannonPitchPoseName(void) const { return "cannon_aim_pitch"; }
	virtual const char* GetCannonAttachmentName(void) const { return "cannon_muzzle"; }
	virtual const char* GetCoaxAttachmentName(void) const { return "mg_muzzle"; }
	virtual const char* GetRoofAttachmentName(void) const { return "muzzle"; }
	virtual const char* GetSecondaryMissileAttachmentName(void) const { return "muzzle_missile"; }
	virtual const char* GetMGYawPoseName(void) const { return "mg_aim_yaw"; }
	virtual const char* GetMGPitchPoseName(void) const { return "mg_aim_pitch"; }
	virtual const char* GetDriverEyeAttachmentName(void) const { return "vehicle_driver_eyes"; }
	virtual const char* GetSecondaryEyeAttachmentName(void) const { return NULL; }
	virtual float				GetEyeHeightOffset(void) const { return 124.0f; }

	// Weapon & turret limits
	virtual float				GetCannonPitchMin(void) const { return -5.0f; }
	virtual float				GetCannonPitchMax(void) const { return 25.0f; }
	virtual float				GetMGPitchMin(void) const { return -25.0f; }
	virtual float				GetMGPitchMax(void) const { return 45.0f; }
	virtual float				GetTurretYawSpeed(void) const { return 55.0f; }
	virtual float				GetTurretPitchSpeed(void) const { return 30.0f; }
	virtual float				GetPrimaryCooldown(void) const { return 3.5f; }
	virtual float				GetPrimaryDamage(void) const { return 350.0f; }
	virtual float				GetPrimarySplashRadius(void) const { return 260.0f; }
	virtual float				GetPrimaryProjectileSpeed(void) const { return 3200.0f; }
	virtual float				GetPrimaryProjectileGravity(void) const { return 0.15f; }
	virtual float				GetSecondaryCooldown(void) const { return 0.085f; }
	virtual float				GetSecondaryDamage(void) const { return 320.0f; }
	virtual float				GetSecondarySplashRadius(void) const { return 240.0f; }
	virtual float				GetSecondaryMissileSpeed(void) const { return 1650.0f; }
	virtual float				GetMGSpreadDegrees(void) const { return 3.0f; }
	virtual bool				TakesSmallArmsDamage(void) const { return false; }

	// Locomotion & suspension parameters
	virtual float				GetMaxForwardSpeed(void) const { return 420.0f; }
	virtual float				GetMaxBoostSpeed(void) const { return 560.0f; }
	virtual float				GetMaxReverseSpeed(void) const { return 220.0f; }
	virtual float				GetAccelRate(void) const { return 320.0f; }
	virtual float				GetBoostAccelRate(void) const { return 480.0f; }
	virtual float				GetStationaryTurnRate(void) const { return 28.0f; }
	virtual float				GetMovingTurnRate(void) const { return 20.0f; }
	virtual float				GetWheelBaseFront(void) const { return 88.0f; }
	virtual float				GetWheelBaseRear(void) const { return 76.0f; }
	virtual float				GetTrackHalfWidth(void) const { return 58.0f; }
	virtual float				GetExitSideOffset(void) const { return 126.0f; }
	virtual float				GetExitRearOffset(void) const { return 195.0f; }
	virtual float				GetExitFrontOffset(void) const { return 275.0f; }
	virtual float				GetDefaultSuspensionMin(void) const { return -5.0f; }
	virtual float				GetDefaultSuspensionMax(void) const { return 5.0f; }
	virtual bool				HasBarrelShadowCollider(void) const { return true; }

	// Soundscripts
	virtual const char* GetPrimaryFireSound(void) const { return "T72.FireCannon"; }
	virtual const char* GetSecondaryFireSound(void) const { return "T72.FireMG"; }
	virtual const char* GetPrimaryReloadSound(void) const { return "T72.CannonReloaded"; }
	virtual const char* GetPrimaryImpactSound(void) const { return "T72.CannonImpact"; }
	virtual const char* GetEngineStartSound(void) const { return "T72.EngineStart"; }
	virtual const char* GetEngineIdleSound(void) const { return "T72.EngineIdle"; }
	virtual const char* GetEngineMoveSound(void) const { return "T72.EngineMove"; }
	virtual const char* GetEngineSlowdownSound(void) const { return "T72.EngineSlowdown"; }
	virtual const char* GetEngineStopSound(void) const { return "T72.EngineStop"; }

	// Wreckage & optional 4x4 wheel layout
	virtual void				GetWreckageConfig(TankWreckageConfig_t& cfg) const;
	virtual bool				GetWheelLayout(TankWheelLayout_t& layout) const { return false; }

	// CBaseEntity
	virtual void	Precache(void);
	virtual void	Spawn(void);
	virtual bool	CreateVPhysics(void);
	virtual void	Activate(void);
	virtual void	OnRestore(void);
	virtual void	UpdateOnRemove(void);
	virtual void	Think(void);
	virtual void	VPhysicsUpdate(IPhysicsObject* pPhysics);
	virtual void	VPhysicsCollision(int index, gamevcollisionevent_t* pEvent);
	virtual int		OnTakeDamage(const CTakeDamageInfo& info);
	virtual void	Event_Killed(const CTakeDamageInfo& info);
	virtual Vector	EyePosition(void);
	virtual Vector	BodyTarget(const Vector& posSrc, bool bNoisy = true);
	virtual bool	ShouldAttractAutoAim(CBaseEntity* pAimingEnt);
	virtual void	GetVectors(Vector* pForward, Vector* pRight, Vector* pUp) const;

	// CPropVehicleDriveable
	virtual void	CreateServerVehicle(void);
	virtual void	VehicleAngleVectors(const QAngle& angles, Vector* pForward, Vector* pRight, Vector* pUp);
	virtual void	Use(CBaseEntity* pActivator, CBaseEntity* pCaller, USE_TYPE useType, float value);
	virtual void	DriveVehicle(float flFrameTime, CUserCmd* ucmd, int iButtonsDown, int iButtonsReleased);
	virtual void	ProcessMovement(CBasePlayer* pPlayer, CMoveData* pMoveData);
	virtual void	ExitVehicle(int nRole);
	virtual bool	CanEnterVehicle(CBaseEntity* pEntity);
	virtual bool	CanExitVehicle(CBaseEntity* pEntity);
	virtual Class_T	ClassifyPassenger(CBaseCombatCharacter* pPassenger, Class_T defaultClassification);
	virtual float	PassengerDamageModifier(const CTakeDamageInfo& info);
	virtual bool	AllowBlockedExit(CBaseCombatCharacter* pPassenger, int nRole) { return true; }
	virtual bool	AllowMidairExit(CBaseCombatCharacter* pPassenger, int nRole) { return true; }
	virtual bool	ShouldThink(void);
	virtual void	StartEngine(void);
	virtual void	StopEngine(void);
	virtual bool	IsEngineOn(void);
	virtual bool	IsOverturned(void);
	virtual const char* GetTracerType(void) { return "HelicopterTracer"; }
	virtual void	DoImpactEffect(trace_t& tr, int nDamageType);
	virtual void	DoMuzzleFlash(void);

	// Seamless swap
	void			ConfigureFromNPC(CNPC_TankBase* pSourceNPC);
	CNPC_TankBase* SwapToAINPC(void);

	// Weapon & turret accessors
	virtual void	AimTurretAtWorldPos(const Vector& vecWorldTarget, float flFrameTime);
	virtual void	AimTurretPoseImmediate(float flCannonYaw, float flCannonPitch, float flMGYaw, float flMGPitch);
	float			GetPrimaryNextFireTime(void) const { return m_flNextCannonTime; }
	float			GetSecondaryNextFireTime(void) const { return m_flNextSecondaryTime; }
	float			GetTurretYaw(void) const { return m_flTurretYaw; }
	float			GetTurretPitch(void) const { return m_flTurretPitch; }
	float			GetMGYaw(void) const { return m_flMGYaw; }
	float			GetMGPitch(void) const { return m_flMGPitch; }

	// Inputs
	void			InputDestroy(inputdata_t& inputdata);
	void			InputFireCannonAt(inputdata_t& inputdata);
	void			InputSwapToNPC(inputdata_t& inputdata);

protected:
	virtual void	InitAttachmentsAndPoseParams(void);
	virtual void	OnAdditionalWeaponsAim(const Vector& vecWorldTarget, float flDesiredYaw, float flDesiredPitch, float flFrameTime) {}
	virtual void	FirePrimaryWeapon(const Vector* pOverrideTarget = NULL);
	virtual void	FireSecondaryWeapon(const Vector* pOverrideTarget = NULL);
	virtual void	FireExtraMGs(CBaseEntity* pAttacker) {}

	void			EnsureCollisionProxiesAndWheels(void);
	void			UpdateCollisionProxiesAndWheels(float flFrameTime);
	void			DestroyCollisionProxiesAndWheels(void);
	void			DisableDummyPhysicsWheels(void);
	void			ResolveTankSpawnGrounding(void);
	void			SimulateVehiclePhysics(float flFrameTime, float flForwardInput, float flTurnInput, bool bBrake, bool bBoost);
	void			UpdateVehicleSoundState(float flFrameTime, float flForwardSpeed, float flMaxSpeed, bool bThrottleDown, bool bReverse, bool bBoost);
	void			UpdateWheelSpinAndSuspension(float flFrameTime, float flForwardSpeed, float flTurnRate);
	void			AddDamageSmokeTrail(const Vector& vecPos);
	bool			ShouldTriggerDamageEffect(int nPrevHealth, int nEffectCount) const;
	void			ExplodeAndThrowChunk(const Vector& vecPos);
	void			CreateWreckage(void);

protected:
	int				m_nCannonMuzzleAttachment;
	int				m_nCoaxMuzzleAttachment;
	int				m_nRoofMuzzleAttachment;
	int				m_nMissileMuzzleAttachment;
	int				m_nDriverEyesAttachment;
	int				m_nSecondaryEyesAttachment;

	int				m_nSusLeftAttachment[TANK_MAX_SUSPENSION];
	int				m_nSusRightAttachment[TANK_MAX_SUSPENSION];

	int				m_nPoseCannonYaw;
	int				m_nPoseCannonPitch;
	int				m_nPoseMGYaw;
	int				m_nPoseMGPitch;
	int				m_nPoseSpinWheelsLeft;
	int				m_nPoseSpinWheelsRight;
	int				m_nPoseSusLeft[TANK_MAX_SUSPENSION];
	int				m_nPoseSusRight[TANK_MAX_SUSPENSION];
	float			m_flLeftSusMin[TANK_MAX_SUSPENSION];
	float			m_flLeftSusMax[TANK_MAX_SUSPENSION];
	float			m_flRightSusMin[TANK_MAX_SUSPENSION];
	float			m_flRightSusMax[TANK_MAX_SUSPENSION];

	CNetworkVar(float, m_flTurretYaw);
	CNetworkVar(float, m_flTurretPitch);
	float			m_flMGYaw;
	float			m_flMGPitch;

	float			m_flLeftWheelSpin;
	float			m_flRightWheelSpin;
	float			m_flSteerWheelAngle;
	CNetworkVar(float, m_flLeftTrackSpeed);
	CNetworkVar(float, m_flRightTrackSpeed);
	float			m_flLeftSus[TANK_MAX_SUSPENSION];
	float			m_flRightSus[TANK_MAX_SUSPENSION];

	CHandle<CTankSubShadowProxy>	m_hTurretProxy;
	CHandle<CTankSubShadowProxy>	m_hBarrelProxy;
	CHandle<CTankWheelProp>			m_hWheelProps[4];

	EHANDLE			m_hLastBlastInflictor;
	float			m_flLastBlastTime;

	CNetworkVar(float, m_flNextCannonTime);
	CNetworkVar(float, m_flCannonReloadDuration);
	CNetworkVar(bool, m_bCannonReady);
	CNetworkVar(float, m_flNextSecondaryTime);
	CNetworkVar(float, m_flSecondaryReloadDuration);
	CNetworkVar(bool, m_bSecondaryReady);
	CNetworkVar(int, m_iSecondaryModeNet);

	float			m_flDangerSoundTime;
	int				m_nAmmoTypeMG;

	bool			m_bHasStandardWheelAttachments;
	bool			m_bDummyWheelsDisabled;
	bool			m_bTankEngineOn;
	bool			m_bInitialHandbrake;
	float			m_flCurrentThrottleInput;
	float			m_flCurrentTurnInput;
	float			m_flLastTrackedThinkTime;
	float			m_flBoostFuel;
	bool			m_bWasBoosting;

	int				m_nSmokeTrailCount;
	float			m_flDyingExplosionTime;
	int				m_nDyingExplosionsLeft;

	bool			m_bDrivable;
	bool			m_bSwapToNPCOnExit;
	bool			m_bPendingExitToNPC;
	float			m_flPendingExitSwapTime;
	string_t		m_iszOriginalNPCName;
	string_t		m_iszSquadName;
	int				m_iSavedRelationshipClass;
	bool			m_bSavedFriendlyToPlayer;

	COutputEvent	m_OnDeath;
	COutputEvent	m_OnFiredCannon;
	COutputEvent	m_OnFiredMG;
	COutputEvent	m_OnDamaged;
	COutputEvent	m_OnDamagedByPlayer;
};

//-----------------------------------------------------------------------------
// Purpose: Base AI armored vehicle / tank / IFV / tactical 4x4 NPC
//-----------------------------------------------------------------------------
class CNPC_TankBase : public CAI_BaseNPC
{
	DECLARE_CLASS(CNPC_TankBase, CAI_BaseNPC);
	DECLARE_SERVERCLASS();
	DECLARE_DATADESC();
	DEFINE_CUSTOM_AI;

public:
	CNPC_TankBase();
	virtual ~CNPC_TankBase();

	// Variant descriptor hooks
	virtual TankForwardAxis_t	GetForwardAxis(void) const { return TANK_AXIS_POS_Y; }
	virtual TankMobilityMode_t	GetMobilityMode(void) const { return TANK_MOBILITY_TRACKED; }
	virtual TankPrimaryMode_t	GetPrimaryWeaponMode(void) const { return TANK_PRI_CANNON; }
	virtual TankSecondaryMode_t	GetSecondaryWeaponMode(void) const { return TANK_SEC_MG; }

	virtual const char* GetDefaultModelName(void) const { return "models/t72.mdl"; }
	virtual const char* GetDefaultVehicleScript(void) const { return "scripts/vehicles/t72.txt"; }
	virtual const char* GetPairedVehicleClassname(void) const { return "prop_vehicle_t72"; }
	virtual int					GetMaxArmorHealth(void) const { return 1500; }
	virtual int					GetSuspensionCount(void) const { return 6; }
	virtual Vector				GetHullMinsSize(void) const { return Vector(-74.0f, -74.0f, 0.0f); }
	virtual Vector				GetHullMaxsSize(void) const { return Vector(74.0f, 74.0f, 128.0f); }

	// Bone & attachment names
	virtual const char* GetTurretBoneName(void) const { return "cannon_yaw"; }
	virtual const char* GetCannonYawPoseName(void) const { return "cannon_aim_yaw"; }
	virtual const char* GetCannonPitchPoseName(void) const { return "cannon_aim_pitch"; }
	virtual const char* GetCannonAttachmentName(void) const { return "cannon_muzzle"; }
	virtual const char* GetCoaxAttachmentName(void) const { return "mg_muzzle"; }
	virtual const char* GetRoofAttachmentName(void) const { return "muzzle"; }
	virtual const char* GetSecondaryMissileAttachmentName(void) const { return "muzzle_missile"; }
	virtual const char* GetMGYawPoseName(void) const { return "mg_aim_yaw"; }
	virtual const char* GetMGPitchPoseName(void) const { return "mg_aim_pitch"; }

	// Weapon & locomotion parameters
	virtual float				GetCannonPitchMin(void) const { return -5.0f; }
	virtual float				GetCannonPitchMax(void) const { return 25.0f; }
	virtual float				GetMGPitchMin(void) const { return -25.0f; }
	virtual float				GetMGPitchMax(void) const { return 45.0f; }
	virtual float				GetTurretYawSpeed(void) const { return 55.0f; }
	virtual float				GetTurretPitchSpeed(void) const { return 30.0f; }
	virtual float				GetPrimaryMinRange(void) const { return 220.0f; }
	virtual float				GetPrimaryMaxRange(void) const { return 5500.0f; }
	virtual float				GetSecondaryMaxRange(void) const { return 2400.0f; }
	virtual float				GetPrimaryCooldown(void) const { return 3.5f; }
	virtual float				GetPrimaryDamage(void) const { return 350.0f; }
	virtual float				GetPrimarySplashRadius(void) const { return 260.0f; }
	virtual float				GetPrimaryProjectileSpeed(void) const { return 3200.0f; }
	virtual float				GetPrimaryProjectileGravity(void) const { return 0.15f; }
	virtual float				GetSecondaryCooldown(void) const { return 0.09f; }
	virtual int					GetSecondaryBurstSize(void) const { return 8; }
	virtual float				GetSecondaryBurstPause(void) const { return 1.4f; }
	virtual float				GetSecondaryDamage(void) const { return 320.0f; }
	virtual float				GetSecondarySplashRadius(void) const { return 240.0f; }
	virtual float				GetSecondaryMissileSpeed(void) const { return 1650.0f; }
	virtual bool				TakesSmallArmsDamage(void) const { return false; }

	virtual float				GetAIMaxSpeed(void) const { return 200.0f; }
	virtual float				GetAIReverseSpeed(void) const { return 115.0f; }
	virtual float				GetAIStationaryYawSpeed(void) const { return 28.0f; }
	virtual float				GetAIMovingYawSpeed(void) const { return 20.0f; }
	virtual float				GetSlopeFrontDist(void) const { return 88.0f; }
	virtual float				GetSlopeRearDist(void) const { return 76.0f; }
	virtual float				GetSlopeSideDist(void) const { return 52.0f; }
	virtual float				GetTrackHalfWidth(void) const { return 58.0f; }
	virtual float				GetEyeHeightOffset(void) const { return 70.0f; }
	virtual float				GetDefaultSuspensionMin(void) const { return -5.0f; }
	virtual float				GetDefaultSuspensionMax(void) const { return 5.0f; }
	virtual bool				HasBarrelShadowCollider(void) const { return true; }

	virtual const char* GetPrimaryFireSound(void) const { return "T72.FireCannon"; }
	virtual const char* GetSecondaryFireSound(void) const { return "T72.FireMG"; }
	virtual const char* GetPrimaryImpactSound(void) const { return "T72.CannonImpact"; }
	virtual const char* GetEngineIdleSound(void) const { return "T72.EngineIdle"; }

	virtual void				GetWreckageConfig(TankWreckageConfig_t& cfg) const;
	virtual bool				GetWheelLayout(TankWheelLayout_t& layout) const { return false; }

	// CBaseEntity / CAI_BaseNPC lifecycle
	virtual void	Precache(void);
	virtual void	Spawn(void);
	virtual void	Activate(void);
	virtual void	OnRestore(void);
	virtual void	UpdateOnRemove(void);
	virtual int		ObjectCaps(void);
	virtual void	Use(CBaseEntity* pActivator, CBaseEntity* pCaller, USE_TYPE useType, float value);

	// Orientation & shooting
	virtual void	GetVectors(Vector* pForward, Vector* pRight, Vector* pUp) const;
	virtual Vector	HeadDirection2D(void);
	virtual Vector	HeadDirection3D(void);
	virtual Vector	EyeDirection2D(void);
	virtual Vector	EyeDirection3D(void);
	virtual Vector	EyePosition(void);
	virtual Vector	BodyTarget(const Vector& posSrc, bool bNoisy = true);
	virtual Vector	GetActualShootPosition(const Vector& shootOrigin);
	virtual Vector	GetActualShootTrajectory(const Vector& shootOrigin);
	virtual const char* GetTracerType(void) { return "HelicopterTracer"; }
	virtual void	DoImpactEffect(trace_t& tr, int nDamageType);
	virtual void	DoMuzzleFlash(void);

	// Sensing & Classification
	virtual Class_T		Classify(void);
	virtual Disposition_t IRelationType(CBaseEntity* pTarget);
	virtual bool		FVisible(CBaseEntity* pEntity, int traceMask = MASK_BLOCKLOS, CBaseEntity** ppBlocker = NULL);
	virtual bool		FVisible(const Vector& vecTarget, int traceMask = MASK_BLOCKLOS, CBaseEntity** ppBlocker = NULL);
	virtual bool		FInViewCone(const Vector& vecSpot);
	virtual bool		WeaponLOSCondition(const Vector& ownerPos, const Vector& targetPos, bool bSetConditions);
	virtual int			GetSoundInterests(void) { return (SOUND_PLAYER | SOUND_COMBAT | SOUND_DANGER); }
	virtual bool		ShouldNotDistanceCull(void) { return true; }
	virtual void		UpdateEfficiency(bool bInPVS);
	virtual float		MaxYawSpeed(void);
	virtual float		StepHeight(void) const { return 28.0f; }
	virtual bool		ShouldPlayerAvoid(void) { return false; }
	virtual bool		ShouldGib(const CTakeDamageInfo& info) { return false; }

	// Movement & AI
	virtual void	PrescheduleThink(void);
	virtual bool	OverrideMove(float flInterval);
	virtual bool	OverrideMoveFacing(const AILocalMoveGoal_t& move, float flInterval);
	virtual int		RangeAttack1Conditions(float flDot, float flDist);
	virtual int		RangeAttack2Conditions(float flDot, float flDist);
	virtual int		SelectSchedule(void);
	virtual int		TranslateSchedule(int scheduleType);
	virtual void	StartTask(const Task_t* pTask);
	virtual void	RunTask(const Task_t* pTask);
	virtual bool	FCanCheckAttacks(void);

	// Damage & Destruction
	virtual int		OnTakeDamage_Alive(const CTakeDamageInfo& info);
	virtual void	Event_Killed(const CTakeDamageInfo& info);

	// Seamless swap
	bool				CanPlayerEnterTank(CBasePlayer* pPlayer) const;
	CTankDriveableBase* SwapToDrivableVehicle(CBasePlayer* pPlayer);
	void				ConfigureFromVehicle(CTankDriveableBase* pVehicle);

	// Accessors
	bool			IsDrivable(void) const { return m_bDrivable; }
	bool			IsFriendlyToPlayer(void) const { return m_bFriendlyToPlayer; }
	int				GetFactionClass(void) const { return m_iFactionClass; }
	float			GetTurretYaw(void) const { return m_flTurretYaw; }
	float			GetTurretPitch(void) const { return m_flTurretPitch; }
	float			GetMGYaw(void) const { return m_flMGYaw; }
	float			GetMGPitch(void) const { return m_flMGPitch; }

	// Inputs
	void			InputEnableFiring(inputdata_t& inputdata);
	void			InputDisableFiring(inputdata_t& inputdata);
	void			InputEnableDrivable(inputdata_t& inputdata);
	void			InputDisableDrivable(inputdata_t& inputdata);
	void			InputFireCannonAt(inputdata_t& inputdata);
	void			InputEnterVehicle(inputdata_t& inputdata);

protected:
	virtual void	InitAttachmentsAndPoseParams(void);
	virtual void	OnAdditionalWeaponsAim(const Vector& vecWorldTarget, float flDesiredYaw, float flDesiredPitch, float flInterval) {}
	virtual void	FirePrimaryWeapon(const Vector* pOverrideTarget = NULL);
	virtual void	FireSecondaryWeapon(const Vector* pOverrideTarget = NULL);
	virtual void	FireExtraMGs(void) {}

	void			EnsureCollisionProxiesAndWheels(void);
	void			UpdateCollisionProxiesAndWheels(float flInterval);
	void			DestroyCollisionProxiesAndWheels(void);
	void			AimTurretAtWorldPos(const Vector& vecTarget, float flInterval);
	void			UpdateVisualWheelsAndSuspension(float flInterval, float flForwardSpeed, float flYawRate);
	void			AlignHullToGround(const Vector& vecForward, float flInterval);
	void			StartEngineSound(void);
	void			UpdateEngineSound(float flForwardSpeed);
	void			StopEngineSound(void);
	void			AddDamageSmokeTrail(const Vector& vecPos);
	bool			ShouldTriggerDamageEffect(int nPrevHealth, int nEffectCount) const;
	void			ExplodeAndThrowChunk(const Vector& vecPos);
	void			SpawnDestroyedHusk(void);

	// Keyvalues / config
	bool			m_bDrivable;
	bool			m_bFriendlyToPlayer;
	bool			m_bFiringDisabled;
	int				m_iFactionClass;
	string_t		m_iszVehicleScript;

	// Cached attachments & pose params
	int				m_nCannonMuzzleAttachment;
	int				m_nCoaxMuzzleAttachment;
	int				m_nRoofMuzzleAttachment;
	int				m_nMissileMuzzleAttachment;
	int				m_nSusLeftAttachment[TANK_MAX_SUSPENSION];
	int				m_nSusRightAttachment[TANK_MAX_SUSPENSION];

	int				m_nPoseCannonYaw;
	int				m_nPoseCannonPitch;
	int				m_nPoseMGYaw;
	int				m_nPoseMGPitch;
	int				m_nPoseSpinWheelsLeft;
	int				m_nPoseSpinWheelsRight;
	int				m_nPoseSusLeft[TANK_MAX_SUSPENSION];
	int				m_nPoseSusRight[TANK_MAX_SUSPENSION];
	float			m_flLeftSusMin[TANK_MAX_SUSPENSION];
	float			m_flLeftSusMax[TANK_MAX_SUSPENSION];
	float			m_flRightSusMin[TANK_MAX_SUSPENSION];
	float			m_flRightSusMax[TANK_MAX_SUSPENSION];

	// Turret & weapon state
	float			m_flTurretYaw;
	float			m_flTurretPitch;
	float			m_flMGYaw;
	float			m_flMGPitch;
	bool			m_bCannonInCone;
	bool			m_bSecondaryInCone;

	float			m_flNextCannonTime;
	float			m_flNextSecondaryTime;
	int				m_iSecondaryBurstRemaining;
	int				m_nAmmoTypeMG;
	float			m_flTimeLastSeenEnemy;
	EHANDLE			m_hSpecificCannonTarget;

	// Tracked / wheeled locomotion state
	int				m_eMoveMode;
	float			m_flCurrentSpeed;
	float			m_flCurrentYawRate;
	float			m_flSteerWheelAngle;
	float			m_flLeftWheelSpin;
	float			m_flRightWheelSpin;
	CNetworkVar(float, m_flLeftTrackSpeed);
	CNetworkVar(float, m_flRightTrackSpeed);
	float			m_flLeftSus[TANK_MAX_SUSPENSION];
	float			m_flRightSus[TANK_MAX_SUSPENSION];
	float			m_flDangerSoundTime;
	int				m_nSmokeTrailCount;

	// Shadow collision proxies & optional 4x4 visual wheels
	CHandle<CTankCollisionProxy>	m_hHullProxy;
	CHandle<CTankSubShadowProxy>	m_hTurretProxy;
	CHandle<CTankSubShadowProxy>	m_hBarrelProxy;
	CHandle<CTankWheelProp>			m_hWheelProps[4];

	EHANDLE			m_hLastBlastInflictor;
	float			m_flLastBlastTime;

	CSoundPatch* m_pEngineSound;

	COutputEvent	m_OnFiredCannon;
	COutputEvent	m_OnFiredMG;
	COutputEvent	m_OnPlayerEnter;
};

#endif // HLZ_TANK_H
