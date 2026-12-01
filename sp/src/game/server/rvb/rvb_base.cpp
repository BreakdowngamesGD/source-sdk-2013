//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Base server vehicle entity (CRVBBase) implementing armor penetration,
//          ERA, blowout panels, carousel turret toss, fuel/cooling/fire,
//          impact effects, glass damage delegation, repair/refuel, seats,
//          VPhysics collision setup/fallback, and +USE vehicle entry.
//
// Fixed for Entropy: Zero 2 (Source SDK 2013 SP):
//   - Removed SetOwnerEntity(pOwner) from RVB_SpawnVehicleByClass (was disabling
//     all collision & +USE traces between spawner and vehicle)
//   - Added BaseClass::Spawn(), DAMAGE_YES, CreateVPhysics() with SOLID_BBOX
//     fallback when .mdl lacks a single rigid .phy, and fixed SetInertia units
//   - Added ObjectCaps() returning FCAP_IMPULSE_USE so +USE hits CRVBBase::Use
//   - Hardened CRVBBase::Use() with ResetUseKey, CanEnterVehicle, and driver-first
//     seat preference
//   - Hardened CreateSeats() to keep seat entities non-solid and non-colliding
//     with the vehicle hull and wheel raycasts
//
//=============================================================================//
#include "cbase.h"
#include "rvb_base.h"
#include "rvb_seat.h"
#include "rvb_walkable.h"
#include "rvb_engineclass.h"
#include "rvb_emergency.h"
#include "te_effect_dispatch.h"
#include "decals.h"
#include "physics_saverestore.h"
#include "in_buttons.h"

#include "tier0/memdbgon.h"

// ---- RVB server ConVar definitions ----
ConVar rvb_manual("rvb_manual", "0", FCVAR_NOTIFY, "Manual transmission");
ConVar rvb_armor("rvb_armor", "1", FCVAR_NOTIFY, "Enable armor penetration model");
ConVar rvb_bullet_damage("rvb_bullet_damage", "1", FCVAR_NOTIFY, "Bullet damage multiplier vs vehicles");
ConVar rvb_heavy_bullet("rvb_heavy_bullet", "0", FCVAR_NOTIFY, "Damage at/above which untagged bullets count as heavy (0=off)");
ConVar rvb_pen_scale("rvb_pen_scale", "2", FCVAR_NOTIFY, "Penetration per point of damage for untagged bullets");
ConVar rvb_occupant_bullets("rvb_occupant_bullets", "1", FCVAR_NOTIFY, "Bullets can hit seated occupants");
ConVar rvb_occupant_damage("rvb_occupant_damage", "1", FCVAR_NOTIFY, "Crash damage to occupants");
ConVar rvb_occupant_damage_scale("rvb_occupant_damage_scale", "1", FCVAR_NOTIFY, "Crash occupant damage scale");
ConVar rvb_occupant_min_health("rvb_occupant_min_health", "0.1", FCVAR_NOTIFY, "Crash/burn cannot drop occupants below this health fraction (0=off)");
ConVar rvb_armored_crew("rvb_armored_crew", "1", FCVAR_NOTIFY, "Armored vehicles protect their crew");
ConVar rvb_runover_damage("rvb_runover_damage", "1", FCVAR_NOTIFY, "Vehicles damage players/NPCs they hit");
ConVar rvb_wreck_time("rvb_wreck_time", "120", FCVAR_NOTIFY, "Seconds before wrecks are removed (0=never)");
ConVar rvb_seat_z("rvb_seat_z", "0", FCVAR_NOTIFY, "Seat height offset");
ConVar rvb_seat_weapons("rvb_seat_weapons", "1", FCVAR_NOTIFY, "Allow handheld weapons in seats that permit them");
ConVar rvb_gravity("rvb_gravity", "1", FCVAR_NOTIFY, "Clamp vehicle gravity to real-world 9.81 m/s^2");
ConVar rvb_heli_sens("rvb_heli_sens", "1", FCVAR_NOTIFY, "Helicopter mouse sensitivity");
ConVar rvb_heli_invert("rvb_heli_invert", "0", FCVAR_NOTIFY, "Invert helicopter pitch");
ConVar rvb_recoil("rvb_recoil", "1", FCVAR_NOTIFY, "Weapon recoil impulse scale");
ConVar rvb_substeps("rvb_substeps", "4", FCVAR_NOTIFY, "Wheeled physics substeps (1-16)");
ConVar rvb_spring_scale("rvb_spring_scale", "1", FCVAR_NOTIFY, "Suspension spring rate scale");
ConVar rvb_damper_scale("rvb_damper_scale", "1", FCVAR_NOTIFY, "Suspension damper scale");
ConVar rvb_steer_assist("rvb_steer_assist", "1", FCVAR_NOTIFY, "Speed-sensitive steering lock and countersteer assist");
ConVar rvb_tc("rvb_tc", "1", FCVAR_NOTIFY, "Driver traction control");

static const char* s_RicochetSounds[] =
{
	"weapons/fx/rics/ric1.wav",
	"weapons/fx/rics/ric2.wav",
	"weapons/fx/rics/ric3.wav",
	"weapons/fx/rics/ric4.wav",
	"weapons/fx/rics/ric5.wav",
};

static int s_ImpactBudgetSec = 0;
static int s_ImpactBudgetCount = 0;

//-----------------------------------------------------------------------------
// Network table & DataDesc
//-----------------------------------------------------------------------------
IMPLEMENT_SERVERCLASS_ST(CRVBBase, DT_RVBBase)
SendPropStringT(SENDINFO(m_iszSpecName)),
SendPropFloat(SENDINFO(m_flHealthFrac), 10, SPROP_ROUNDDOWN, 0.0f, 1.0f),
SendPropFloat(SENDINFO(m_flFuel), 12, SPROP_NOSCALE),
SendPropFloat(SENDINFO(m_flEngineTemp), 10, SPROP_NOSCALE),
SendPropInt(SENDINFO(m_nEngineRPM), 14, SPROP_UNSIGNED),
SendPropFloat(SENDINFO(m_flThrottle), 8, SPROP_ROUNDDOWN, 0.0f, 1.0f),
SendPropFloat(SENDINFO(m_flSteer), 10, SPROP_NOSCALE),
SendPropInt(SENDINFO(m_nGear), 5),
SendPropInt(SENDINFO(m_nRange), 4, SPROP_UNSIGNED),
SendPropInt(SENDINFO(m_nLightMode), 3, SPROP_UNSIGNED),
SendPropBool(SENDINFO(m_bEngineOn)),
SendPropBool(SENDINFO(m_bStarting)),
SendPropBool(SENDINFO(m_bDestroyed)),
SendPropBool(SENDINFO(m_bBurning)),
SendPropBool(SENDINFO(m_bHorn)),
SendPropBool(SENDINFO(m_bBraking)),
SendPropBool(SENDINFO(m_bOccupied)),
SendPropBool(SENDINFO(m_bLocked)),
SendPropBool(SENDINFO(m_bAWD)),
SendPropBool(SENDINFO(m_bDiffLock)),
SendPropBool(SENDINFO(m_bDriverTurretOff)),
SendPropBool(SENDINFO(m_bEmergencyOn)),
SendPropInt(SENDINFO(m_nSirenIndex), 4, SPROP_UNSIGNED),
SendPropFloat(SENDINFO(m_flBlowoutTime), 0, SPROP_NOSCALE),
SendPropInt(SENDINFO(m_nHeadlightStyle), 5, SPROP_UNSIGNED),
SendPropEHandle(SENDINFO(m_hDriver)),

SendPropArray3(SENDINFO_ARRAY3(m_flCompHealth), SendPropFloat(SENDINFO_ARRAY(m_flCompHealth), 8, SPROP_ROUNDDOWN, 0.0f, 1.0f)),
SendPropInt(SENDINFO(m_nBrokenLightsBits), 32, SPROP_UNSIGNED),
SendPropArray3(SENDINFO_ARRAY3(m_nERALeft), SendPropInt(SENDINFO_ARRAY(m_nERALeft), 6, SPROP_UNSIGNED)),
SendPropArray3(SENDINFO_ARRAY3(m_hSeats), SendPropEHandle(SENDINFO_ARRAY(m_hSeats))),

SendPropArray3(SENDINFO_ARRAY3(m_flWpnYaw), SendPropFloat(SENDINFO_ARRAY(m_flWpnYaw), 12, SPROP_NOSCALE)),
SendPropArray3(SENDINFO_ARRAY3(m_flWpnPitch), SendPropFloat(SENDINFO_ARRAY(m_flWpnPitch), 12, SPROP_NOSCALE)),
SendPropArray3(SENDINFO_ARRAY3(m_nWpnAmmo), SendPropInt(SENDINFO_ARRAY(m_nWpnAmmo), 14)),
SendPropArray3(SENDINFO_ARRAY3(m_nWpnSpares), SendPropInt(SENDINFO_ARRAY(m_nWpnSpares), 10)),
SendPropArray3(SENDINFO_ARRAY3(m_nWpnAmmoType), SendPropInt(SENDINFO_ARRAY(m_nWpnAmmoType), 4, SPROP_UNSIGNED)),
SendPropArray3(SENDINFO_ARRAY3(m_flWpnReloadEnd), SendPropFloat(SENDINFO_ARRAY(m_flWpnReloadEnd), 0, SPROP_NOSCALE)),
SendPropArray3(SENDINFO_ARRAY3(m_flWpnRefillAt), SendPropFloat(SENDINFO_ARRAY(m_flWpnRefillAt), 0, SPROP_NOSCALE)),
SendPropArray3(SENDINFO_ARRAY3(m_nWpnShots), SendPropInt(SENDINFO_ARRAY(m_nWpnShots), 16, SPROP_UNSIGNED)),
SendPropArray3(SENDINFO_ARRAY3(m_nWpnCtrlSeat), SendPropInt(SENDINFO_ARRAY(m_nWpnCtrlSeat), 6, SPROP_UNSIGNED)),
SendPropInt(SENDINFO(m_nWpnFiringBits), 16, SPROP_UNSIGNED),
SendPropInt(SENDINFO(m_nSmokeSalvos), 6, SPROP_UNSIGNED),
SendPropFloat(SENDINFO(m_flSmokeReloadEnd), 0, SPROP_NOSCALE),

SendPropArray3(SENDINFO_ARRAY3(m_flTuneValues), SendPropFloat(SENDINFO_ARRAY(m_flTuneValues), 10, SPROP_NOSCALE)),
SendPropInt(SENDINFO(m_nTuneWheelIdx), 6, SPROP_UNSIGNED),
SendPropFloat(SENDINFO(m_flTuneWheelOff), 10, SPROP_NOSCALE),
SendPropFloat(SENDINFO(m_flTuneWheelScale), 10, SPROP_NOSCALE),
SendPropBool(SENDINFO(m_bFlipModel)),
END_SEND_TABLE()

BEGIN_DATADESC(CRVBBase)
DEFINE_FIELD(m_iszSpecName, FIELD_STRING),
DEFINE_FIELD(m_flHealthFrac, FIELD_FLOAT),
DEFINE_FIELD(m_flFuel, FIELD_FLOAT),
DEFINE_FIELD(m_flEngineTemp, FIELD_FLOAT),
DEFINE_FIELD(m_nEngineRPM, FIELD_INTEGER),
DEFINE_FIELD(m_flThrottle, FIELD_FLOAT),
DEFINE_FIELD(m_flSteer, FIELD_FLOAT),
DEFINE_FIELD(m_nGear, FIELD_INTEGER),
DEFINE_FIELD(m_nRange, FIELD_INTEGER),
DEFINE_FIELD(m_nLightMode, FIELD_INTEGER),
DEFINE_FIELD(m_bEngineOn, FIELD_BOOLEAN),
DEFINE_FIELD(m_bStarting, FIELD_BOOLEAN),
DEFINE_FIELD(m_bDestroyed, FIELD_BOOLEAN),
DEFINE_FIELD(m_bBurning, FIELD_BOOLEAN),
DEFINE_FIELD(m_bHorn, FIELD_BOOLEAN),
DEFINE_FIELD(m_bBraking, FIELD_BOOLEAN),
DEFINE_FIELD(m_bOccupied, FIELD_BOOLEAN),
DEFINE_FIELD(m_bLocked, FIELD_BOOLEAN),
DEFINE_FIELD(m_bAWD, FIELD_BOOLEAN),
DEFINE_FIELD(m_bDiffLock, FIELD_BOOLEAN),
DEFINE_FIELD(m_bDriverTurretOff, FIELD_BOOLEAN),
DEFINE_FIELD(m_bEmergencyOn, FIELD_BOOLEAN),
DEFINE_FIELD(m_nSirenIndex, FIELD_INTEGER),
DEFINE_FIELD(m_flBlowoutTime, FIELD_TIME),
DEFINE_FIELD(m_nHeadlightStyle, FIELD_INTEGER),
DEFINE_FIELD(m_hDriver, FIELD_EHANDLE),
DEFINE_FIELD(m_nBrokenLightsBits, FIELD_INTEGER),
DEFINE_KEYFIELD(m_bStartEngineOnSpawn, FIELD_BOOLEAN, "start_engine"),
DEFINE_KEYFIELD(m_bSpawnLocked, FIELD_BOOLEAN, "locked"),
DEFINE_KEYFIELD(m_flSpawnFuelFrac, FIELD_FLOAT, "fuel"),

DEFINE_INPUTFUNC(FIELD_VOID, "StartEngine", InputStartEngine),
DEFINE_INPUTFUNC(FIELD_VOID, "StopEngine", InputStopEngine),
DEFINE_INPUTFUNC(FIELD_VOID, "Lock", InputLock),
DEFINE_INPUTFUNC(FIELD_VOID, "Unlock", InputUnlock),
DEFINE_INPUTFUNC(FIELD_VOID, "Destroy", InputDestroy),
DEFINE_INPUTFUNC(FIELD_FLOAT, "Repair", InputRepair),
DEFINE_INPUTFUNC(FIELD_FLOAT, "Refuel", InputRefuel),
DEFINE_INPUTFUNC(FIELD_VOID, "CycleLights", InputCycleLights),
DEFINE_INPUTFUNC(FIELD_VOID, "ToggleEmergency", InputToggleEmergency),

DEFINE_OUTPUT(m_OnEngineStart, "OnEngineStart"),
DEFINE_OUTPUT(m_OnEngineStop, "OnEngineStop"),
DEFINE_OUTPUT(m_OnDestroyed, "OnDestroyed"),
DEFINE_OUTPUT(m_OnPlayerEnter, "OnPlayerEnter"),
DEFINE_OUTPUT(m_OnPlayerExit, "OnPlayerExit"),
END_DATADESC()

LINK_ENTITY_TO_CLASS(rvb_base, CRVBBase);

CRVBBase::CRVBBase()
{
	m_pSpec = NULL;
	m_Keys.Reset();
	V_memset(m_Comp, 0, sizeof(m_Comp));
	m_Tune.Reset();

	m_bCrewKillInProgress = false;
	m_flMaxHealthPts = 1000.0f;
	m_flHealthPts = 1000.0f;
	m_flCoolant = 1.0f;
	m_flEnginePowerKW = 0.0f;
	m_bFireRisk = false;
	m_bBlownOut = false;

	m_flLastThinkTime = 0.0f;
	m_flStartDoneTime = 0.0f;
	m_flNextBurnHurt = 0.0f;
	m_flNextRicochetFX = 0.0f;
	m_flNextATHitTime = 0.0f;
	m_flNextCrashTime = 0.0f;
	m_flNextImpactFXTime = 0.0f;
	m_flLastImpactSpeed = 0.0f;
	m_flNextGlassKnock = 0.0f;
	m_flRestockAcc = 0.0f;
	m_flNextLockedMsg = 0.0f;

	m_flIncomingPen = 0.0f;
	m_bHasIncomingPen = false;
	m_bIncomingHeavy = false;
	m_bIncomingHeat = false;

	m_bStartEngineOnSpawn = false;
	m_bSpawnLocked = false;
	m_flSpawnFuelFrac = 1.0f;

	m_flHealthFrac = 1.0f;
	m_flEngineTemp = 20.0f;
	m_nRange = 1;
	m_nTuneWheelIdx = 1;
	m_flTuneWheelScale = 1.0f;
	for (int i = 0; i < 5; ++i) m_flTuneValues.Set(i, 1.0f);
}

CRVBBase::~CRVBBase()
{
}

int CRVBBase::ObjectCaps()
{
	return BaseClass::ObjectCaps() | FCAP_IMPULSE_USE;
}

bool CRVBBase::ShouldCollide(int collisionGroup, int contentsMask)
{
	if (m_bDestroyed && collisionGroup == COLLISION_GROUP_DEBRIS)
		return false;

	return BaseClass::ShouldCollide(collisionGroup, contentsMask);
}

bool CRVBBase::KeyValue(const char* szKeyName, const char* szValue)
{
	if (FStrEq(szKeyName, "tune_power")) { m_Tune.power = atof(szValue); return true; }
	if (FStrEq(szKeyName, "tune_brake")) { m_Tune.brake = atof(szValue); return true; }
	if (FStrEq(szKeyName, "tune_steer")) { m_Tune.steer = atof(szValue); return true; }
	if (FStrEq(szKeyName, "tune_spring")) { m_Tune.spring = atof(szValue); return true; }
	if (FStrEq(szKeyName, "tune_damp")) { m_Tune.damp = atof(szValue); return true; }
	if (FStrEq(szKeyName, "headlight_style")) { m_Tune.headlightStyle = atoi(szValue); return true; }
	return BaseClass::KeyValue(szKeyName, szValue);
}

void CRVBBase::Precache()
{
	BaseClass::Precache();
	m_pSpec = RVB_FindVehicleSpec(GetVehicleClassName());
	if (m_pSpec)
	{
		if (m_pSpec->model && m_pSpec->model[0])
			PrecacheModel(m_pSpec->model);
		if (m_pSpec->seatModel && m_pSpec->seatModel[0])
			PrecacheModel(m_pSpec->seatModel);
		if (m_pSpec->wheelGibModel && m_pSpec->wheelGibModel[0])
			PrecacheModel(m_pSpec->wheelGibModel);
		if (m_pSpec->turretGibModel && m_pSpec->turretGibModel[0])
			PrecacheModel(m_pSpec->turretGibModel);

		if (m_pSpec->sounds.start && m_pSpec->sounds.start[0]) PrecacheScriptSound(m_pSpec->sounds.start);
		if (m_pSpec->sounds.stop && m_pSpec->sounds.stop[0]) PrecacheScriptSound(m_pSpec->sounds.stop);
		if (m_pSpec->sounds.horn && m_pSpec->sounds.horn[0]) PrecacheScriptSound(m_pSpec->sounds.horn);
		for (int i = 0; i < m_pSpec->sounds.numEngineLayers; ++i)
		{
			if (m_pSpec->sounds.engine[i].sound && m_pSpec->sounds.engine[i].sound[0])
				PrecacheSound(m_pSpec->sounds.engine[i].sound);
		}
		for (int i = 0; i < m_pSpec->numWeapons; ++i)
		{
			if (m_pSpec->weapons[i].sound && m_pSpec->weapons[i].sound[0])
				PrecacheSound(m_pSpec->weapons[i].sound);
			for (int s = 0; s < m_pSpec->weapons[i].numSounds; ++s)
			{
				if (m_pSpec->weapons[i].sounds[s] && m_pSpec->weapons[i].sounds[s][0])
					PrecacheSound(m_pSpec->weapons[i].sounds[s]);
			}
		}
	}

	for (int i = 0; i < ARRAYSIZE(s_RicochetSounds); ++i)
		PrecacheSound(s_RicochetSounds[i]);
	PrecacheSound("buttons/lightswitch2.wav");
	PrecacheSound("buttons/button14.wav");
	PrecacheSound("buttons/lever7.wav");
	PrecacheSound("doors/default_locked.wav");
	PrecacheSound("doors/door_latch1.wav");
	PrecacheSound("doors/door_latch3.wav");
	PrecacheSound("vehicles/jetski/jetski_off.wav");
	PrecacheSound("weapons/ar2/ar2_empty.wav");
	PrecacheSound("weapons/shotgun/shotgun_cock.wav");
	PrecacheSound("weapons/grenade_launcher1.wav");
	PrecacheSound("ambient/fire/ignite.wav");
	PrecacheSound("weapons/explode3.wav");
	PrecacheSound("weapons/explode4.wav");
	PrecacheSound("weapons/explode5.wav");
	PrecacheSound("items/ammo_pickup.wav");
}

bool CRVBBase::CreateVPhysics()
{
	if (VPhysicsGetObject())
		return true;

	SetSolid(SOLID_VPHYSICS);
	SetMoveType(MOVETYPE_VPHYSICS);
	SetCollisionGroup(COLLISION_GROUP_VEHICLE);
	RemoveSolidFlags(FSOLID_NOT_SOLID);

	IPhysicsObject* pPhys = VPhysicsInitNormal(SOLID_VPHYSICS, 0, false);
	if (!pPhys)
	{
		// Fallback for models missing a .phy or built with a multi-part/ragdoll .phy
		Vector vecMins = CollisionProp()->OBBMins();
		Vector vecMaxs = CollisionProp()->OBBMaxs();
		if (GetModel() && modelinfo)
		{
			Vector mdlMins, mdlMaxs;
			modelinfo->GetModelBounds(GetModel(), mdlMins, mdlMaxs);
			if ((mdlMaxs - mdlMins).LengthSqr() > 1.0f)
			{
				vecMins = mdlMins;
				vecMaxs = mdlMaxs;
			}
		}
		if ((vecMaxs - vecMins).LengthSqr() <= 1.0f)
		{
			vecMins.Init(-72.0f, -38.0f, 4.0f);
			vecMaxs.Init(72.0f, 38.0f, 64.0f);
		}

		// Keep fallback box clear of the tire contact plane so chassis does not drag
		if (vecMins.z < 4.0f && vecMaxs.z > 16.0f)
			vecMins.z = 4.0f;

		SetCollisionBounds(vecMins, vecMaxs);
		SetSolid(SOLID_BBOX);
		pPhys = VPhysicsInitNormal(SOLID_BBOX, 0, false);

		Warning("[RVB] %s (%s): VPhysicsInitNormal(SOLID_VPHYSICS) failed (missing or non-rigid .phy); using SOLID_BBOX fallback (%s).\n",
			GetVehicleClassName(),
			m_pSpec ? m_pSpec->model : "null",
			pPhys ? "ok" : "failed");
	}

	if (!pPhys)
		return false;

	if (m_pSpec)
	{
		pPhys->SetMass(MAX(m_pSpec->mass, 10.0f));
		if (!m_pSpec->inertia.IsZero())
		{
			// m_pSpec->inertia is in kg*m^2; Source VPhysics expects kg*in^2
			pPhys->SetInertia(m_pSpec->inertia * (RVB_M2U * RVB_M2U));
		}
	}
	pPhys->Wake();
	CollisionRulesChanged();
	return true;
}

void CRVBBase::Spawn()
{
	Precache();
	m_pSpec = RVB_FindVehicleSpec(GetVehicleClassName());
	if (!m_pSpec)
	{
		Warning("[RVB] Missing vehicle spec for %s!\n", GetVehicleClassName());
		UTIL_Remove(this);
		return;
	}

	m_iszSpecName = MAKE_STRING(m_pSpec->classname);
	SetModel(m_pSpec->model);
	BaseClass::Spawn();

	if (m_nSkin == 0 && m_pSpec->defaultSkin > 0)
		m_nSkin = m_pSpec->defaultSkin;

	m_takedamage = DAMAGE_YES;
	SetOwnerEntity(NULL);

	CreateVPhysics();
	IPhysicsObject* pPhys = VPhysicsGetObject();

	m_flMaxHealthPts = MAX(100.0f, m_pSpec->maxHealth);
	m_flHealthPts = m_flMaxHealthPts;
	m_flHealthFrac = 1.0f;
	SetHealth((int)m_flMaxHealthPts);
	SetMaxHealth((int)m_flMaxHealthPts);

	float fuelFrac = clamp(m_flSpawnFuelFrac, 0.0f, 1.0f);
	m_flFuel = m_pSpec->fuelCapacity * fuelFrac;
	m_flEngineTemp = 20.0f;
	m_flCoolant = 1.0f;
	m_bAWD = m_pSpec->awdDefault;
	m_bLocked = m_bSpawnLocked;

	// Components
	for (int c = 0; c < RVB_COMP_COUNT; ++c)
	{
		m_Comp[c].enabled = false;
		m_flCompHealth.Set(c, 1.0f);
	}
	for (int i = 0; i < m_pSpec->numComponents; ++i)
	{
		const RVBComponentSpec_t& cs = m_pSpec->components[i];
		if (cs.type >= 0 && cs.type < RVB_COMP_COUNT)
		{
			m_Comp[cs.type].enabled = cs.enabled;
			ResolveLocalPoint(cs.attachment, cs.pos, m_Comp[cs.type].pos);
			m_Comp[cs.type].radius = cs.radius;
			m_Comp[cs.type].maxHp = MAX(1.0f, cs.health);
			m_Comp[cs.type].hp = m_Comp[cs.type].maxHp;
			m_flCompHealth.Set(cs.type, 1.0f);
		}
	}

	// Lights
	m_LightPositions.RemoveAll();
	m_nBrokenLightsBits = 0;
	for (int i = 0; i < m_pSpec->numLights; ++i)
	{
		Vector lp;
		ResolveLocalPoint(m_pSpec->lights[i].attachment, m_pSpec->lights[i].pos, lp);
		m_LightPositions.AddToTail(lp);
	}

	// ERA
	m_nERALeft.Set(0, m_pSpec->era.enabled ? m_pSpec->era.front : 0);
	m_nERALeft.Set(1, m_pSpec->era.enabled ? m_pSpec->era.side : 0);
	m_nERALeft.Set(2, m_pSpec->era.enabled ? m_pSpec->era.side : 0); // rear defaults 0 unless configured
	m_nERALeft.Set(3, m_pSpec->era.enabled ? m_pSpec->era.top : 0);
	m_nERALeft.Set(4, 0);

	// Seats, Weapons, Glass, Subclass physics
	CreateSeats();
	m_Weapons.Init(this);
	InitGlass();
	if (pPhys)
		InitVehicle(pPhys);

	if (m_bStartEngineOnSpawn)
		StartEngine();

	m_flLastThinkTime = gpGlobals->curtime;
	SetThink(&CRVBBase::Think);
	SetNextThink(gpGlobals->curtime + 0.05f);
}

void CRVBBase::Activate()
{
	BaseClass::Activate();
}

void CRVBBase::UpdateOnRemove()
{
	for (int i = 0; i < RVB_MAX_SEATS; ++i)
	{
		CRVBSeat* pSeat = m_hSeats[i].Get();
		if (pSeat)
		{
			if (pSeat->GetDriver())
			{
				CBasePlayer* pPl = ToBasePlayer(pSeat->GetDriver());
				if (pPl) pPl->LeaveVehicle();
			}
			UTIL_Remove(pSeat);
			m_hSeats.Set(i, NULL);
		}
	}
	if (m_pSpec && m_pSpec->sounds.start && m_pSpec->sounds.start[0])
		StopSound(m_pSpec->sounds.start);
	BaseClass::UpdateOnRemove();
}

bool CRVBBase::AttachmentLocal(const char* name, Vector& outPos, QAngle& outAng) const
{
	outPos.Zero();
	outAng.Init();
	if (!name || !name[0])
		return false;

	int idx = const_cast<CRVBBase*>(this)->LookupAttachment(name);
	if (idx <= 0)
		return false;

	matrix3x4_t matAtt;
	if (!const_cast<CRVBBase*>(this)->GetAttachmentLocal(idx, matAtt))
		return false;

	MatrixAngles(matAtt, outAng, outPos);
	return true;
}

void CRVBBase::ResolveLocalPoint(const char* attName, const Vector& fallback, Vector& outPos) const
{
	QAngle dummy;
	if (attName && attName[0] && AttachmentLocal(attName, outPos, dummy))
		return;
	outPos = fallback;
}

void CRVBBase::CreateSeats()
{
	if (!m_pSpec)
		return;

	m_hTraceFilter.RemoveAll();
	m_hTraceFilter.AddToTail(this);

	for (int i = 0; i < RVB_MAX_SEATS; ++i)
		m_hSeats.Set(i, NULL);

	for (int i = 0; i < m_pSpec->numSeats; ++i)
	{
		const RVBSeatSpec_t& cfg = m_pSpec->seats[i];
		Vector lp;
		QAngle la;
		if (cfg.hasPosOverride)
		{
			lp = cfg.posOverride;
		}
		else if (!AttachmentLocal(cfg.attachment, lp, la))
		{
			// Graceful fallback if the .mdl lacks the attachment so seats don't stack at (0,0,0)
			lp = Vector(0.0f, (i == 0 ? 18.0f : -18.0f) * ((i % 2) ? -1.0f : 1.0f), 24.0f);
		}

		lp += m_pSpec->seatOffset + cfg.offset + Vector(0, 0, rvb_seat_z.GetFloat());
		QAngle seatAng(0.0f, -90.0f + cfg.yaw, 0.0f);

		CRVBSeat* pSeat = (CRVBSeat*)CreateEntityByName("rvb_seat");
		if (!pSeat)
			continue;

		Vector wp;
		EntityToWorldSpace(lp, &wp);
		pSeat->SetAbsOrigin(wp);
		pSeat->Spawn();
		pSeat->AddSolidFlags(FSOLID_NOT_SOLID);
		pSeat->SetSolid(SOLID_NONE);
		pSeat->InitSeat(this, i + 1, cfg, m_pSpec->seatModel, lp, seatAng);
		pSeat->AddSolidFlags(FSOLID_NOT_SOLID);
		pSeat->SetSolid(SOLID_NONE);
		pSeat->Activate();

		PhysDisableEntityCollisions(this, pSeat);

		m_hSeats.Set(i, pSeat);
		m_hTraceFilter.AddToTail(pSeat);
	}
}

CRVBSeat* CRVBBase::GetSeat(int seat1Based) const
{
	if (seat1Based < 1 || seat1Based > RVB_MAX_SEATS)
		return NULL;
	return m_hSeats[seat1Based - 1].Get();
}

void CRVBBase::GetOccupants(CUtlVector<CBasePlayer*>& out) const
{
	out.RemoveAll();
	for (int i = 0; i < RVB_MAX_SEATS; ++i)
	{
		CRVBSeat* pSeat = m_hSeats[i].Get();
		if (pSeat && pSeat->GetDriver())
		{
			CBasePlayer* pPl = ToBasePlayer(pSeat->GetDriver());
			if (pPl)
				out.AddToTail(pPl);
		}
	}
}

void CRVBBase::OnSeatEntered(CBasePlayer* pPlayer, int seat1Based)
{
	if (pPlayer)
		ResetUseKey(pPlayer);

	if (seat1Based == 1)
	{
		IPhysicsObject* pPhys = VPhysicsGetObject();
		if (pPhys) pPhys->Wake();
		m_OnPlayerEnter.FireOutput(pPlayer, this);
	}
}

void CRVBBase::ResetUseKey(CBasePlayer* pPlayer)
{
	if (pPlayer)
		pPlayer->m_afButtonPressed &= ~IN_USE;
}

void CRVBBase::Use(CBaseEntity* pActivator, CBaseEntity* pCaller, USE_TYPE useType, float value)
{
	CBasePlayer* pPlayer = ToBasePlayer(pActivator);
	if (!pPlayer || pPlayer->IsInAVehicle() || m_bDestroyed)
		return;

	ResetUseKey(pPlayer);

	if (RVB_IsVehicleLockedFor(this, pPlayer))
	{
		if (gpGlobals->curtime > m_flNextLockedMsg)
		{
			m_flNextLockedMsg = gpGlobals->curtime + 1.0f;
			EmitSound("doors/default_locked.wav");
			ClientPrint(pPlayer, HUD_PRINTCENTER, "This vehicle is locked");
		}
		return;
	}

	// Pick closest open seat, strongly preferring the driver seat (index 0) when free
	CRVBSeat* pBest = NULL;
	float bestD2 = FLT_MAX;
	for (int i = 0; i < RVB_MAX_SEATS; ++i)
	{
		CRVBSeat* pSeat = m_hSeats[i].Get();
		if (pSeat && !pSeat->GetDriver() && pSeat->GetServerVehicle())
		{
			float d2 = pSeat->GetAbsOrigin().DistToSqr(pPlayer->EyePosition());
			if (i == 0)
				d2 *= 0.35f;
			if (d2 < bestD2)
			{
				bestD2 = d2;
				pBest = pSeat;
			}
		}
	}

	if (pBest && pBest->GetServerVehicle())
	{
		IServerVehicle* pServVeh = pBest->GetServerVehicle();
		if (pPlayer->CanEnterVehicle(pServVeh, VEHICLE_ROLE_DRIVER))
		{
			pPlayer->GetInVehicle(pServVeh, VEHICLE_ROLE_DRIVER);
		}
	}
}

void CRVBBase::ReadKeys(CBasePlayer* pDriver)
{
	if (pDriver && !m_bDestroyed)
	{
		int btn = pDriver->m_nButtons;
		m_Keys.fwd = (btn & IN_FORWARD) != 0;
		m_Keys.back = (btn & IN_BACK) != 0;
		m_Keys.left = (btn & IN_MOVELEFT) != 0;
		m_Keys.right = (btn & IN_MOVERIGHT) != 0;
		m_Keys.jump = (btn & IN_JUMP) != 0;
		m_Keys.speed = (btn & IN_SPEED) != 0;
		m_Keys.att1 = (btn & IN_ATTACK) != 0;
		m_Keys.att2 = (btn & IN_ATTACK2) != 0;
		m_Keys.manual = rvb_manual.GetBool();
		m_Keys.assist = true;
		m_Keys.tc = true;
		m_Keys.present = true;
	}
	else
	{
		m_Keys.fwd = m_Keys.back = m_Keys.left = m_Keys.right = m_Keys.speed = m_Keys.att1 = m_Keys.att2 = false;
		m_Keys.jump = true;
		m_Keys.present = false;
	}
}

void CRVBBase::ToggleEngine()
{
	if (m_bEngineOn || m_bStarting)
		StopEngine();
	else
		StartEngine();
}

void CRVBBase::StartEngine()
{
	if (m_bDestroyed || m_bEngineOn || m_bStarting)
		return;
	m_bStarting = true;
	float eng = CompFrac(RVB_COMP_ENGINE);
	m_flStartDoneTime = gpGlobals->curtime + 0.8f + (1.0f - eng) * 1.6f;
	if (m_pSpec && m_pSpec->sounds.start && m_pSpec->sounds.start[0])
		EmitSound(m_pSpec->sounds.start);
}

void CRVBBase::StopEngine(bool stalled)
{
	if (!m_bEngineOn && !m_bStarting)
		return;
	bool wasOn = m_bEngineOn;
	m_bEngineOn = false;
	m_bStarting = false;
	if (m_pSpec && m_pSpec->sounds.start && m_pSpec->sounds.start[0])
		StopSound(m_pSpec->sounds.start);
	if (m_pSpec && m_pSpec->sounds.stop && m_pSpec->sounds.stop[0])
		EmitSound(m_pSpec->sounds.stop);
	if (wasOn)
		m_OnEngineStop.FireOutput(this, this);
}

bool CRVBBase::CanEngineRun() const
{
	if (m_bDestroyed) return false;
	if (CompFrac(RVB_COMP_ENGINE) <= 0.0f) return false;
	if (rvb_fuel.GetBool() && m_flFuel <= 0.0f) return false;
	if (EngineSubmerged()) return false;
	return true;
}

bool CRVBBase::EngineSubmerged() const
{
	if (!m_Comp[RVB_COMP_ENGINE].enabled)
		return GetWaterLevel() >= 2;

	Vector wp;
	EntityToWorldSpace(m_Comp[RVB_COMP_ENGINE].pos, &wp);
	return (UTIL_PointContents(wp) & CONTENTS_WATER) != 0;
}

void CRVBBase::CycleLights()
{
	m_nLightMode = (m_nLightMode + 1) % 3;
	EmitSound("buttons/lightswitch2.wav");
}

void CRVBBase::SetHorn(bool on)
{
	if (m_bHorn == on)
		return;
	m_bHorn = on;
}

void CRVBBase::ToggleEmergency()
{
	if (!m_pSpec || !m_pSpec->emergency.enabled || m_bDestroyed)
		return;
	m_bEmergencyOn = !m_bEmergencyOn;
	EmitSound(m_bEmergencyOn ? "buttons/button14.wav" : "buttons/lightswitch2.wav");
}

void CRVBBase::CycleSiren()
{
	if (!m_pSpec || !m_pSpec->emergency.enabled || m_pSpec->emergency.numSirens == 0 || m_bDestroyed)
		return;
	m_nSirenIndex = (m_nSirenIndex + 1) % (m_pSpec->emergency.numSirens + 1);
	EmitSound("buttons/lightswitch2.wav");
}

void CRVBBase::Think()
{
	float now = gpGlobals->curtime;
	float dt = clamp(now - m_flLastThinkTime, 0.0f, 0.2f);
	m_flLastThinkTime = now;

	CRVBSeat* pSeat1 = m_hSeats[0].Get();
	CBasePlayer* pDriver = pSeat1 ? ToBasePlayer(pSeat1->GetDriver()) : NULL;
	if (pDriver != m_hDriver.Get())
	{
		if (!pDriver && m_hDriver.Get())
			m_OnPlayerExit.FireOutput(m_hDriver.Get(), this);
		m_hDriver = pDriver;
	}

	bool occupied = false;
	for (int i = 0; i < RVB_MAX_SEATS; ++i)
	{
		if (m_hSeats[i].Get() && m_hSeats[i].Get()->GetDriver() != NULL)
		{
			occupied = true;
			break;
		}
	}
	if (occupied != m_bOccupied)
		m_bOccupied = occupied;

	ReadKeys(pDriver);

	// Starter motor completion
	if (m_bStarting && now >= m_flStartDoneTime)
	{
		m_bStarting = false;
		if (m_pSpec && m_pSpec->sounds.start && m_pSpec->sounds.start[0])
			StopSound(m_pSpec->sounds.start);

		if (CanEngineRun() && RandomFloat(0.0f, 1.0f) < 0.35f + CompFrac(RVB_COMP_ENGINE))
		{
			m_bEngineOn = true;
			OnEngineStarted();
			m_OnEngineStart.FireOutput(this, this);
		}
		else
		{
			EmitSound("vehicles/jetski/jetski_off.wav");
		}
	}

	if (dt > 0.0f)
		UpdateSystems(dt);

	VehicleThink(dt);

	bool crewed = (m_pSpec && m_pSpec->numWeapons > 0) ? m_Weapons.Think(dt) : false;
	IPhysicsObject* pPhys = VPhysicsGetObject();
	bool settling = (pPhys && !pPhys->IsAsleep());
	bool active = (pDriver != NULL || crewed || m_bEngineOn || m_bStarting || m_bBurning || settling || GetAbsVelocity().LengthSqr() > 4.0f);
	SetNextThink(active ? now : (now + 0.2f));
}

void CRVBBase::UpdateSystems(float dt)
{
	if (!m_pSpec)
		return;

	bool on = m_bEngineOn;
	float kw = on ? m_flEnginePowerKW : 0.0f;

	if (rvb_fuel.GetBool())
	{
		float fuel = m_flFuel;
		float use = 0.0f;
		if (on)
		{
			use = (MAX(kw, 0.0f) * m_pSpec->fuelBSFC / 745.0f + m_pSpec->fuelIdle) / 3600.0f * dt * rvb_fuel_scale.GetFloat();
		}
		float tank = CompFrac(RVB_COMP_FUELTANK);
		if (tank < 0.85f)
			use += (0.85f - tank) * 0.06f * dt;
		fuel = MAX(0.0f, fuel - use);
		m_flFuel = fuel;
		if (on && fuel <= 0.0f)
			StopEngine(true);
	}

	// Cooling & overheating
	float rad = CompFrac(RVB_COMP_RADIATOR);
	if (rad < 0.7f)
		m_flCoolant = MAX(0.0f, m_flCoolant - (0.7f - rad) * 0.01f * dt);

	float temp = m_flEngineTemp;
	if (on)
	{
		float maxKW = MAX(m_pSpec->engineMaxKW, 50.0f);
		float load = clamp(kw / maxKW, 0.0f, 1.0f);
		float airflow = clamp(GetAbsVelocity().Length() * RVB_UNIT / 15.0f, 0.0f, 1.0f);
		float deficit = 1.0f - m_flCoolant * (0.55f + 0.45f * rad);
		float target = 88.0f + 8.0f * load + deficit * (40.0f + 90.0f * load) * (1.0f - 0.35f * airflow);
		float rate = (target > temp) ? (0.6f + 2.5f * load) : 1.0f;
		temp = RVB_Approach(temp, target, rate * dt);
	}
	else
	{
		temp = RVB_Approach(temp, 20.0f, 0.25f * dt);
	}
	m_flEngineTemp = temp;
	if (temp > 118.0f)
		DamageComponent(RVB_COMP_ENGINE, (temp - 118.0f) * 0.6f * dt);

	if (EngineSubmerged())
	{
		if (on)
		{
			DamageComponent(RVB_COMP_ENGINE, 80.0f);
			StopEngine(true);
		}
		if (m_bBurning && !m_bDestroyed)
			m_bBurning = false;
	}

	if (on && CompFrac(RVB_COMP_ENGINE) <= 0.0f)
		StopEngine(true);

	if (m_bFireRisk && !m_bBurning && !m_bDestroyed)
	{
		float eng = CompFrac(RVB_COMP_ENGINE);
		float tank = CompFrac(RVB_COMP_FUELTANK);
		if ((eng < 0.12f && on) || (tank < 0.10f && m_flFuel > 1.0f))
		{
			if (RandomFloat(0.0f, 1.0f) < 0.15f * dt)
				m_bBurning = true;
		}
	}

	if (m_bBurning)
	{
		DamageChassis(6.0f * dt, this);
		DamageComponent(RVB_COMP_ENGINE, 4.0f * dt);
		DamageComponent(RVB_COMP_FUELTANK, 3.0f * dt);
		if (CompFrac(RVB_COMP_FUELTANK) <= 0.0f && !m_bDestroyed)
			Destroy(this);

		if (gpGlobals->curtime > m_flNextBurnHurt)
		{
			m_flNextBurnHurt = gpGlobals->curtime + 0.5f;
			CUtlVector<CBasePlayer*> occ;
			GetOccupants(occ);
			for (int i = 0; i < occ.Count(); ++i)
			{
				CTakeDamageInfo d(this, this, 2.0f, DMG_BURN);
				occ[i]->TakeDamage(d);
			}
		}
	}
}

float CRVBBase::CompFrac(RVBComponentType_t comp) const
{
	if (comp < 0 || comp >= RVB_COMP_COUNT || !m_Comp[comp].enabled)
		return 1.0f;
	return m_Comp[comp].hp / m_Comp[comp].maxHp;
}

void CRVBBase::DamageComponent(RVBComponentType_t comp, float amount)
{
	if (comp < 0 || comp >= RVB_COMP_COUNT || !m_Comp[comp].enabled || amount <= 0.0f)
		return;
	m_Comp[comp].hp = MAX(0.0f, m_Comp[comp].hp - amount);
	float frac = m_Comp[comp].hp / m_Comp[comp].maxHp;
	m_flCompHealth.Set(comp, frac);
	OnComponentDamaged(comp, frac);
}

void CRVBBase::DamageChassis(float amount, CBaseEntity* pAttacker)
{
	if (m_bDestroyed || amount <= 0.0f)
		return;
	m_flHealthPts = MAX(0.0f, m_flHealthPts - amount);
	m_flHealthFrac = m_flHealthPts / m_flMaxHealthPts;
	SetHealth((int)ceilf(m_flHealthPts));
	if (m_flHealthPts <= 0.0f)
		Destroy(pAttacker);
}

void CRVBBase::DamageAt(const Vector& lp, float amount, const char* kind, CBaseEntity* pAttacker)
{
	if (amount <= 0.0f || m_bDestroyed || !m_pSpec)
		return;

	bool smallArms = (!V_stricmp(kind, "bullet") || !V_stricmp(kind, "melee"));
	bool pointHit = smallArms || !V_stricmp(kind, "heavy");
	bool isBlast = !V_stricmp(kind, "blast");
	bool isCrash = !V_stricmp(kind, "crash");

	float chassisMul = (!V_stricmp(kind, "bullet")) ? 0.3f : ((!V_stricmp(kind, "heavy")) ? 0.6f : (isBlast ? 1.2f : 1.0f));

	for (int c = 0; c < RVB_COMP_COUNT; ++c)
	{
		if (!m_Comp[c].enabled)
			continue;
		float d = lp.DistTo(m_Comp[c].pos);
		float f = 0.0f;
		if (pointHit)
			f = (d <= m_Comp[c].radius + 2.0f) ? 1.0f : 0.0f;
		else if (isBlast)
			f = clamp(1.0f - d / 220.0f, 0.0f, 1.0f);
		else
			f = clamp(1.0f - d / (MAX(m_Comp[c].radius, 4.0f) * 4.0f), 0.0f, 1.0f) * 1.5f;

		if (f > 0.0f)
		{
			DamageComponent((RVBComponentType_t)c, amount * f);
			if (!smallArms && !isCrash && (c == RVB_COMP_ENGINE || c == RVB_COMP_FUELTANK))
				m_bFireRisk = true;
		}
	}

	for (int i = 0; i < m_LightPositions.Count() && i < 32; ++i)
	{
		float r = pointHit ? 7.0f : 30.0f;
		if (lp.DistTo(m_LightPositions[i]) < r && (!isCrash || amount > 40.0f))
			m_nBrokenLightsBits |= (1 << i);
	}

	DamageWheelsAt(lp, amount, kind);

	float chassis = amount * chassisMul;
	if (smallArms)
	{
		chassis = MIN(chassis, m_flHealthPts - m_flMaxHealthPts * m_pSpec->smallArmsChassisFloor);
	}
	else if (isCrash)
	{
		chassis = MIN(chassis, m_flHealthPts - m_flMaxHealthPts * m_pSpec->crashChassisFloor);
	}
	DamageChassis(chassis, pAttacker);
}

bool CRVBBase::IsLightVehicle() const
{
	if (!m_pSpec)
		return true;
	if (m_pSpec->lightVehicle)
		return true;
	return MAX(m_pSpec->armor.front, m_pSpec->armor.side) < 10.0f;
}

void CRVBBase::SetIncomingBulletMeta(float pen, bool heavy, bool heat)
{
	m_flIncomingPen = pen;
	m_bHasIncomingPen = true;
	m_bIncomingHeavy = heavy;
	m_bIncomingHeat = heat;
}

float CRVBBase::BulletPenetration(const CTakeDamageInfo& info, bool& outHeavy)
{
	outHeavy = m_bIncomingHeavy;
	if (m_bHasIncomingPen)
	{
		m_bHasIncomingPen = false;
		m_bIncomingHeavy = false;
		return m_flIncomingPen;
	}
	float pen = info.GetDamage() * rvb_pen_scale.GetFloat();
	if (info.GetDamageType() & DMG_BUCKSHOT) pen *= 0.4f;
	return pen;
}

int CRVBBase::ArmorFace(const Vector& worldDir, float& outThick, float& outCos) const
{
	Vector localDir;
	VectorIRotate(worldDir, EntityToWorldTransform(), localDir);
	localDir.NormalizeInPlace();

	float ax = fabsf(localDir.x), ay = fabsf(localDir.y), az = fabsf(localDir.z);
	const RVBArmorSpec_t& a = m_pSpec->armor;

	if (ax >= ay && ax >= az)
	{
		if (localDir.x < 0.0f)
		{
			outThick = a.front;
			outCos = ax;
			return 0; // front
		}
		outThick = (a.rear > 0.0f) ? a.rear : a.side;
		outCos = ax;
		return 2; // rear
	}
	else if (ay >= az)
	{
		outThick = a.side;
		outCos = ay;
		return 1; // side
	}
	else
	{
		if (localDir.z < 0.0f)
		{
			outThick = a.top;
			outCos = az;
			return 3; // top
		}
		outThick = (a.bottom > 0.0f) ? a.bottom : a.top;
		outCos = az;
		return 4; // bottom
	}
}

void CRVBBase::BulletToOccupants(const Vector& pos, const Vector& dir, float amount, CBaseEntity* pAttacker)
{
	if (!rvb_occupant_bullets.GetBool() || amount <= 0.0f)
		return;

	CBasePlayer* best = NULL;
	float bestT = FLT_MAX;
	Vector bestQ = vec3_origin;
	bool head = false;

	for (int i = 0; i < RVB_MAX_SEATS; ++i)
	{
		CRVBSeat* pSeat = m_hSeats[i].Get();
		CBasePlayer* pPl = pSeat ? ToBasePlayer(pSeat->GetDriver()) : NULL;
		if (pPl && pPl->IsAlive() && pPl != pAttacker)
		{
			Vector eye = pPl->EyePosition();
			Vector hip = pSeat->GetAbsOrigin() + Vector(0, 0, 8.0f);
			for (int k = 0; k <= 5; ++k)
			{
				Vector q = Lerp(k / 5.0f, hip, eye);
				float t = DotProduct(q - pos, dir);
				if (t > -8.0f && t < 220.0f)
				{
					float d = q.DistTo(pos + dir * t);
					float r = (k == 5) ? 7.0f : 11.0f;
					if (d < r && t < bestT)
					{
						best = pPl;
						bestT = t;
						bestQ = q;
						head = (k == 5);
					}
				}
			}
		}
	}

	if (!best)
		return;

	CTakeDamageInfo d(pAttacker ? pAttacker : this, pAttacker ? pAttacker : this, amount * 0.85f * (head ? 2.0f : 1.0f), DMG_BULLET);
	d.SetDamagePosition(bestQ);
	d.SetDamageForce(dir * amount * 40.0f);
	best->TakeDamage(d);
}

bool CRVBBase::UseERA(int face, const Vector& worldPos)
{
	if (!m_pSpec || !m_pSpec->era.enabled || face < 0 || face > 4)
		return false;

	int n = m_nERALeft[face];
	if (n <= 0)
		return false;

	m_nERALeft.Set(face, n - 1);

	CEffectData e;
	e.m_vOrigin = worldPos;
	e.m_flMagnitude = 1.0f;
	e.m_flScale = 1.0f;
	e.m_flRadius = 60.0f;
	DispatchEffect("HelicopterMegaBomb", e);
	EmitSound("weapons/explode3.wav");
	return true;
}

float CRVBBase::ArmorBullet(const CTakeDamageInfo& info, const Vector& pos, float amount, CBaseEntity* pAttacker)
{
	Vector dir = info.GetDamageForce();
	if (dir.IsZero() && pAttacker)
		dir = pos - pAttacker->EyePosition();
	if (dir.IsZero())
		dir = WorldSpaceCenter() - pos;
	dir.NormalizeInPlace();

	bool hasArmor = (m_pSpec->armor.front > 0.0f || m_pSpec->armor.side > 0.0f || m_pSpec->armor.rear > 0.0f || m_pSpec->armor.top > 0.0f);
	if (!hasArmor || !rvb_armor.GetBool())
	{
		BulletToOccupants(pos, dir, amount, pAttacker);
		return amount;
	}

	bool heat = m_bIncomingHeat;
	m_bIncomingHeat = false;
	bool dummyHeavy = false;
	float pen = BulletPenetration(info, dummyHeavy);

	float thick = 0.0f, cosv = 1.0f;
	int face = ArmorFace(dir, thick, cosv);
	if (heat && UseERA(face, pos))
		pen *= (1.0f - m_pSpec->era.reduce);

	float eff = thick / MAX(cosv, 0.3f);
	bool stopped = (pen < eff) || (cosv < 0.35f && pen < thick * 3.0f);
	if (stopped)
	{
		if (m_flNextRicochetFX < gpGlobals->curtime)
		{
			m_flNextRicochetFX = gpGlobals->curtime + 0.08f;
			CEffectData e;
			e.m_vOrigin = pos;
			e.m_vNormal = -dir;
			e.m_flMagnitude = 1.0f;
			e.m_flScale = 1.0f;
			e.m_flRadius = 1.0f;
			DispatchEffect("MetalSpark", e);
			EmitSound(s_RicochetSounds[RandomInt(0, ARRAYSIZE(s_RicochetSounds) - 1)]);
		}
		return 0.0f;
	}

	float frac = clamp((pen - eff) / MAX(pen, 1.0f) + 0.25f, 0.25f, 1.0f);
	if (IsLightVehicle())
		BulletToOccupants(pos, dir, amount * frac, pAttacker);

	return amount * frac;
}

void CRVBBase::TakeAntiTankHit(const CTakeDamageInfo& info, const Vector& lp, const Vector& pos)
{
	float now = gpGlobals->curtime;
	if (m_flNextATHitTime > now)
		return;
	m_flNextATHitTime = now + 0.25f;

	float raw = info.GetDamage();
	float refDmg = (m_pSpec->atReferenceDamage > 0.0f) ? m_pSpec->atReferenceDamage : 100.0f;
	float frac = clamp(raw / refDmg, 0.3f, 1.0f);
	CBaseEntity* pAttacker = info.GetAttacker();

	Vector dir = info.GetDamageForce();
	if (dir.IsZero() && pAttacker) dir = pos - pAttacker->EyePosition();
	if (dir.IsZero()) dir = WorldSpaceCenter() - pos;
	dir.NormalizeInPlace();

	if (m_pSpec->atFaceResist.enabled || m_pSpec->era.enabled)
	{
		float dummyThick, dummyCos;
		int face = ArmorFace(dir, dummyThick, dummyCos);
		if (m_pSpec->atFaceResist.enabled)
		{
			float res = 1.0f;
			if (face == 0) res = m_pSpec->atFaceResist.front;
			else if (face == 1) res = m_pSpec->atFaceResist.side;
			else if (face == 2) res = m_pSpec->atFaceResist.rear;
			else if (face == 3) res = m_pSpec->atFaceResist.top;
			else res = m_pSpec->atFaceResist.bottom;
			frac *= res;
		}
		if (UseERA(face, pos))
			frac *= (1.0f - m_pSpec->era.reduce);
	}

	if (m_pSpec->ammoRack.kind != RVB_AMMORACK_NONE && frac > 0.35f)
	{
		Vector rp = AmmoRackPos();
		float rad = (m_pSpec->ammoRack.radius > 0.0f) ? m_pSpec->ammoRack.radius : 60.0f;
		if (lp.DistTo(rp) < rad)
		{
			if (m_pSpec->ammoRack.kind == RVB_AMMORACK_BLOWOUT)
				BlowOut(pAttacker, false);
			else
			{
				Destroy(pAttacker);
				return;
			}
		}
	}

	for (int c = 0; c < RVB_COMP_COUNT; ++c)
	{
		if (!m_Comp[c].enabled) continue;
		float d = lp.DistTo(m_Comp[c].pos);
		if (d < 80.0f)
			DamageComponent((RVBComponentType_t)c, m_Comp[c].maxHp * 0.7f * frac * (1.0f - d / 80.0f) + 50.0f * frac);
	}

	m_bFireRisk = true;
	DamageWheelsAt(lp, 300.0f * frac, "blast");

	for (int i = 0; i < RVB_MAX_SEATS; ++i)
	{
		CRVBSeat* pSeat = m_hSeats[i].Get();
		CBasePlayer* pPl = pSeat ? ToBasePlayer(pSeat->GetDriver()) : NULL;
		if (pPl)
		{
			Vector slp;
			WorldToEntitySpace(pSeat->GetAbsOrigin(), &slp);
			float d = slp.DistTo(lp);
			if (d < 110.0f)
			{
				CTakeDamageInfo di(this, pAttacker ? pAttacker : this, 90.0f * frac * (1.0f - d / 110.0f), DMG_BLAST);
				di.SetDamagePosition(pPl->WorldSpaceCenter());
				pPl->TakeDamage(di);
			}
		}
	}

	float hitsToKill = MAX(1.0f, (float)m_pSpec->atHitsToKill);
	DamageChassis((m_flMaxHealthPts / hitsToKill) * frac * 1.001f, pAttacker);
}

void CRVBBase::TraceAttack(const CTakeDamageInfo& info, const Vector& vecDir, trace_t* ptr, CDmgAccumulator* pAccumulator)
{
	if (ptr)
		RVB_GlassOnBulletImpact(&m_Glass, this, ptr->endpos, vecDir, info.GetDamage(), m_bIncomingHeavy);
	BaseClass::TraceAttack(info, vecDir, ptr, pAccumulator);
}

int CRVBBase::OnTakeDamage(const CTakeDamageInfo& info)
{
	if (!m_pSpec)
		return 0;

	Vector pos = info.GetDamagePosition();
	if (pos.IsZero()) pos = WorldSpaceCenter();

	if (info.GetDamageType() & DMG_BLAST)
		RVB_GlassOnExplosion(&m_Glass, this, pos, info.GetDamage());

	if (!rvb_damage.GetBool() || m_bDestroyed)
		return 0;

	VPhysicsTakeDamage(info);

	float amount = info.GetDamage() * rvb_bullet_damage.GetFloat();
	Vector lp;
	WorldToEntitySpace(pos, &lp);
	const char* kind = "crash";

	if (info.GetDamageType() & DMG_BLAST)
	{
		kind = "blast";
		if (m_pSpec->atHitsToKill > 0 && RVB_IsAntiTankDamage(info, m_pSpec->atReferenceDamage))
		{
			TakeAntiTankHit(info, lp, pos);
			return 0;
		}
		if (m_pSpec->armor.front > 0.0f && rvb_armor.GetBool())
			amount *= m_pSpec->blastResist;
	}
	else if (info.GetDamageType() & (DMG_BULLET | DMG_BUCKSHOT))
	{
		float heavyThresh = rvb_heavy_bullet.GetFloat();
		bool isHeavy = m_bIncomingHeavy || (heavyThresh > 0.0f && info.GetDamage() >= heavyThresh);
		kind = isHeavy ? "heavy" : "bullet";
		float through = ArmorBullet(info, pos, amount, info.GetAttacker());
		m_bHasIncomingPen = false;
		m_bIncomingHeavy = false;
		if (through <= 0.0f)
		{
			DamageWheelsAt(lp, amount, kind);
			for (int i = 0; i < m_LightPositions.Count() && i < 32; ++i)
			{
				if (lp.DistTo(m_LightPositions[i]) < 7.0f)
					m_nBrokenLightsBits |= (1 << i);
			}
			DamageChassis(MIN(amount * 0.02f, m_flHealthPts - m_flMaxHealthPts * m_pSpec->smallArmsChassisFloor), info.GetAttacker());
			return 0;
		}
		amount = through;

		if (m_pSpec->ammoRack.kind != RVB_AMMORACK_NONE && isHeavy)
		{
			Vector rp = AmmoRackPos();
			float rad = (m_pSpec->ammoRack.radius > 0.0f) ? m_pSpec->ammoRack.radius : 60.0f;
			if (lp.DistTo(rp) < rad && RandomFloat(0.0f, 1.0f) < m_pSpec->ammoRack.cookChance)
			{
				if (m_pSpec->ammoRack.kind == RVB_AMMORACK_BLOWOUT)
					BlowOut(info.GetAttacker(), false);
				else
				{
					Destroy(info.GetAttacker());
					return 0;
				}
			}
		}
	}
	else if (info.GetDamageType() & DMG_BURN)
	{
		m_bFireRisk = true;
		DamageChassis(amount * 0.5f, info.GetAttacker());
		if (amount > 30.0f && RandomFloat(0.0f, 1.0f) < 0.3f)
			m_bBurning = true;
		return 0;
	}
	else if (info.GetDamageType() & (DMG_CLUB | DMG_SLASH))
	{
		kind = "melee";
		amount *= 0.2f;
	}

	DamageAt(lp, amount, kind, info.GetAttacker());
	return 0;
}

void CRVBBase::ImpactFX(const gamevcollisionevent_t* pEvent, CBaseEntity* pHit, float speedMS)
{
	if (speedMS < 1.2f || !pEvent)
		return;

	CRVBBase* pOtherVeh = dynamic_cast<CRVBBase*>(pHit);
	if (pOtherVeh && pOtherVeh->entindex() < entindex())
		return;

	float now = gpGlobals->curtime;
	if (now < m_flNextImpactFXTime && speedMS < m_flLastImpactSpeed * 1.6f)
		return;

	int sec = (int)floorf(now);
	if (sec != s_ImpactBudgetSec)
	{
		s_ImpactBudgetSec = sec;
		s_ImpactBudgetCount = 0;
	}
	if (s_ImpactBudgetCount >= 30)
		return;
	s_ImpactBudgetCount++;

	m_flNextImpactFXTime = now + 0.12f;
	m_flLastImpactSpeed = speedMS;

	int flags = 0;
	if (m_pSpec && m_pSpec->armor.front >= 10.0f) flags |= 1;
	if (pHit && (pHit->IsPlayer() || pHit->IsNPC()))
		flags |= 4;
	else
	{
		int mat = pEvent->surfaceProps[1];
		const RVBSurfaceDef_t* sd = RVB_GetSurfaceDef(mat);
		if (mat == CHAR_TEX_WOOD) flags |= 8;
		else if (sd && sd->loose) flags |= 2;
	}

	Vector hitPos, hitNormal;
	pEvent->pInternalData->GetContactPoint(hitPos);
	pEvent->pInternalData->GetSurfaceNormal(hitNormal);

	CEffectData ed;
	ed.m_vOrigin = hitPos;
	ed.m_vNormal = hitNormal;
	ed.m_flMagnitude = MIN(speedMS, 40.0f);
	ed.m_flScale = clamp((m_pSpec ? m_pSpec->mass : 1500.0f) / 1000.0f, 0.3f, 60.0f);
	ed.m_fFlags = flags;
	DispatchEffect("rvb_impact", ed);
}

void CRVBBase::VPhysicsCollision(int index, gamevcollisionevent_t* pEvent)
{
	BaseClass::VPhysicsCollision(index, pEvent);
	if (!pEvent || !m_pSpec)
		return;

	float now = gpGlobals->curtime;
	CBaseEntity* pHit = pEvent->pEntities[!index];
	Vector ourOld = pEvent->preVelocity[index];
	Vector theirOld = pEvent->preVelocity[!index];
	Vector ourNew = pEvent->postVelocity[index];
	Vector hitPos, hitNormal;
	pEvent->pInternalData->GetContactPoint(hitPos);
	pEvent->pInternalData->GetSurfaceNormal(hitNormal);

	float closing = DotProduct(ourOld - theirOld, hitNormal) * RVB_UNIT;
	ImpactFX(pEvent, pHit, fabsf(closing));

	float driveIn = DotProduct(ourOld, hitNormal) * RVB_UNIT;
	if (pHit && (pHit->IsPlayer() || pHit->IsNPC()) && RVB_GetWalkCabin(pHit) != this && driveIn > 3.0f && rvb_runover_damage.GetBool())
	{
		float amt = (driveIn - 2.5f) * (driveIn - 2.5f) * 4.0f;
		CBaseEntity* pAttacker = m_hDriver.Get() ? (CBaseEntity*)m_hDriver.Get() : this;
		CTakeDamageInfo d(this, pAttacker, amt, DMG_VEHICLE);
		d.SetDamageForce(hitNormal * amt * 400.0f);
		d.SetDamagePosition(pHit->WorldSpaceCenter());
		pHit->TakeDamage(d);
	}

	float dv = (ourNew - ourOld).Length() * RVB_UNIT;
	if (dv > 4.0f && now >= m_flNextGlassKnock)
	{
		m_flNextGlassKnock = now + 0.1f;
		RVB_GlassOnCrash(&m_Glass, this, hitPos, dv);
	}

	if (!rvb_damage.GetBool() || m_flNextCrashTime > now || dv <= m_pSpec->crashThreshold)
		return;
	m_flNextCrashTime = now + 0.15f;

	float over = dv - m_pSpec->crashThreshold;
	float amount = over * over * m_pSpec->crashScale * rvb_collision_damage.GetFloat();
	Vector lp;
	WorldToEntitySpace(hitPos, &lp);
	DamageAt(lp, amount, "crash", pHit);

	float severity = amount / m_flMaxHealthPts;
	if (severity > 0.35f && m_bEngineOn)
		StopEngine(true);
	if (severity > 0.6f && lp.x > 0.0f && m_Comp[RVB_COMP_ENGINE].enabled)
		DamageComponent(RVB_COMP_ENGINE, m_Comp[RVB_COMP_ENGINE].maxHp * MIN(1.0f, (severity - 0.6f) * 1.5f));

	if (rvb_occupant_damage.GetBool() && dv > 12.0f)
	{
		float hurt = (dv - 12.0f) * (dv - 12.0f) * 0.6f * rvb_occupant_damage_scale.GetFloat();
		CUtlVector<CBasePlayer*> occ;
		GetOccupants(occ);
		CBaseEntity* pWorld = CBaseEntity::Instance(INDEXENT(0));
		for (int i = 0; i < occ.Count(); ++i)
		{
			CTakeDamageInfo d(this, pHit ? pHit : pWorld, hurt, DMG_CRUSH);
			occ[i]->TakeDamage(d);
		}
	}
}

Vector CRVBBase::AmmoRackPos() const
{
	if (!m_pSpec) return vec3_origin;
	if (m_pSpec->ammoRack.onTurret && m_pSpec->numWeapons > 0)
	{
		return RVB_TurretPoint(m_pSpec->weapons[0], m_pSpec->ammoRack.pos, m_Weapons.GetWeaponYaw(0));
	}
	return m_pSpec->ammoRack.pos;
}

void CRVBBase::BlowOut(CBaseEntity* pAttacker, bool destroyed)
{
	if (m_bBlownOut) return;
	m_bBlownOut = true;
	m_flBlowoutTime = gpGlobals->curtime;
	if (m_pSpec->numWeapons > 0)
		m_Weapons.ClearAllSpares(0);
	m_bFireRisk = true;

	EmitSound("ambient/fire/ignite.wav");
	EmitSound("weapons/explode3.wav");

	if (!destroyed)
		DamageChassis(m_flMaxHealthPts * 0.25f, pAttacker);
}

void CRVBBase::TurretToss(CBaseEntity* pAttacker)
{
	if (!m_pSpec || !m_pSpec->turretGibModel || !m_pSpec->turretGibModel[0])
		return;

	float yaw = (m_pSpec->numWeapons > 0) ? m_Weapons.GetWeaponYaw(0) : 0.0f;
	for (int i = 0; i < m_pSpec->numTurretBodygroups; ++i)
	{
		int bg = FindBodygroupByName(m_pSpec->turretBodygroups[i].name);
		if (bg >= 0) SetBodygroup(bg, 1);
	}

	Vector pivot = (m_pSpec->numWeapons > 0) ? m_pSpec->weapons[0].yawPivot : vec3_origin;
	Vector worldPivot;
	EntityToWorldSpace(pivot, &worldPivot);

	QAngle worldAng;
	matrix3x4_t localTurret, worldTurret;
	AngleMatrix(QAngle(0, yaw, 0), localTurret);
	ConcatTransforms(EntityToWorldTransform(), localTurret, worldTurret);
	MatrixAngles(worldTurret, worldAng);

	Vector worldGibOrigin = worldPivot;
	Vector rotatedPivot;
	VectorRotate(pivot, worldTurret, rotatedPivot);
	worldGibOrigin -= rotatedPivot;

	CBaseEntity* pGib = CreateEntityByName("prop_physics");
	if (pGib)
	{
		pGib->SetModel(m_pSpec->turretGibModel);
		pGib->SetAbsOrigin(worldGibOrigin);
		pGib->SetAbsAngles(worldAng);
		CBaseAnimating* pAnimGib = pGib->GetBaseAnimating();
		if (pAnimGib) pAnimGib->m_nSkin = m_nSkin;
		pGib->SetRenderColor(60, 58, 55);
		DispatchSpawn(pGib);

		IPhysicsObject* gp = pGib->VPhysicsGetObject();
		if (gp)
		{
			gp->SetMass(MIN(m_pSpec->turretGibMass > 0.0f ? m_pSpec->turretGibMass : 12000.0f, 50000.0f));
			Vector up;
			GetVectors(NULL, NULL, &up);
			Vector vel = GetAbsVelocity() + up * RandomFloat(500.0f, 750.0f) + RandomVector(-120.0f, 120.0f);
			gp->SetVelocity(&vel, NULL);
			AngularImpulse angImp = RandomVector(-140.0f, 140.0f);
			gp->AddVelocity(NULL, &angImp);
		}
	}

	CEffectData e;
	e.m_vOrigin = worldPivot;
	e.m_flMagnitude = 3.0f;
	e.m_flScale = 3.0f;
	e.m_flRadius = 300.0f;
	DispatchEffect("HelicopterMegaBomb", e);
	DispatchEffect("Explosion", e);
}

void CRVBBase::OnDestroyed()
{
}

void CRVBBase::Destroy(CBaseEntity* pAttacker)
{
	if (m_bDestroyed)
		return;

	StopEngine(true);
	m_bDestroyed = true;
	m_bBurning = true;
	m_bHorn = false;
	m_nLightMode = 0;
	m_bEmergencyOn = false;
	m_nSirenIndex = 0;
	SetRenderColor(60, 58, 55);

	bool blowout = (m_pSpec->ammoRack.kind == RVB_AMMORACK_BLOWOUT);
	if (blowout)
		BlowOut(pAttacker, true);

	if (m_pSpec->explodeOnDestroy && !blowout && (m_flFuel > 1.0f || m_pSpec->ammoRack.kind == RVB_AMMORACK_CAROUSEL))
	{
		Vector pos = WorldSpaceCenter();
		if (m_Comp[RVB_COMP_FUELTANK].enabled)
			EntityToWorldSpace(m_Comp[RVB_COMP_FUELTANK].pos, &pos);

		CEffectData eff;
		eff.m_vOrigin = pos;
		DispatchEffect("Explosion", eff);

		CTakeDamageInfo blast(this, pAttacker ? pAttacker : this, 130.0f, DMG_BLAST);
		RadiusDamage(blast, pos, 280.0f, CLASS_NONE, NULL);

		IPhysicsObject* pPhys = VPhysicsGetObject();
		if (pPhys)
		{
			Vector off;
			EntityToWorldSpace(CollisionProp()->OBBCenter() + RandomVector(-20.0f, 20.0f), &off);
			pPhys->ApplyForceOffset(Vector(0, 0, m_pSpec->mass * 220.0f), off);
		}

		if (!IsLightVehicle() && rvb_armored_crew.GetBool())
		{
			m_bCrewKillInProgress = true;
			CUtlVector<CBasePlayer*> occ;
			GetOccupants(occ);
			for (int i = 0; i < occ.Count(); ++i)
			{
				if (occ[i]->IsAlive())
				{
					CTakeDamageInfo d(this, pAttacker ? pAttacker : this, occ[i]->GetHealth() + occ[i]->ArmorValue() + 1000.0f, DMG_BLAST);
					d.SetDamagePosition(occ[i]->WorldSpaceCenter());
					occ[i]->TakeDamage(d);
				}
			}
			m_bCrewKillInProgress = false;
		}

		if (m_pSpec->ammoRack.kind == RVB_AMMORACK_CAROUSEL)
			TurretToss(pAttacker);
	}

	CUtlVector<CBasePlayer*> occ;
	GetOccupants(occ);
	for (int i = 0; i < occ.Count(); ++i)
	{
		if (occ[i]->IsInAVehicle())
			occ[i]->LeaveVehicle();
	}

	OnDestroyed();
	m_OnDestroyed.FireOutput(pAttacker ? pAttacker : this, this);

	float wreckT = rvb_wreck_time.GetFloat();
	if (wreckT > 0.0f)
	{
		SetThink(&CRVBBase::SUB_Remove);
		SetNextThink(gpGlobals->curtime + wreckT);
	}
}

bool CRVBBase::Repair(float amount)
{
	if (m_bDestroyed || !m_pSpec)
		return false;

	bool any = false;
	if (m_pSpec->era.enabled)
	{
		int maxFaces[5] = { m_pSpec->era.front, m_pSpec->era.side, 0, m_pSpec->era.top, 0 };
		for (int f = 0; f < 5; ++f)
		{
			if (maxFaces[f] > 0 && m_nERALeft[f] < maxFaces[f])
			{
				m_nERALeft.Set(f, m_nERALeft[f] + 1);
				any = true;
				break;
			}
		}
	}

	if (m_flHealthPts < m_flMaxHealthPts)
	{
		m_flHealthPts = MIN(m_flMaxHealthPts, m_flHealthPts + amount);
		m_flHealthFrac = m_flHealthPts / m_flMaxHealthPts;
		any = true;
	}

	for (int c = 0; c < RVB_COMP_COUNT; ++c)
	{
		if (m_Comp[c].enabled && m_Comp[c].hp < m_Comp[c].maxHp)
		{
			m_Comp[c].hp = MIN(m_Comp[c].maxHp, m_Comp[c].hp + amount * m_Comp[c].maxHp / 300.0f);
			m_flCompHealth.Set(c, m_Comp[c].hp / m_Comp[c].maxHp);
			any = true;
		}
	}

	if (m_flCoolant < 1.0f && CompFrac(RVB_COMP_RADIATOR) > 0.7f)
	{
		m_flCoolant = MIN(1.0f, m_flCoolant + amount / 200.0f);
		any = true;
	}

	if (m_nBrokenLightsBits != 0)
	{
		m_nBrokenLightsBits = 0;
		any = true;
	}

	if (RepairWheels(amount))
		any = true;

	if (RVB_GlassRepairAll(&m_Glass, this))
		any = true;

	if (m_bBurning && m_flHealthPts > m_flMaxHealthPts * 0.3f)
		m_bBurning = false;
	if (!m_bBurning && CompFrac(RVB_COMP_ENGINE) > 0.5f && CompFrac(RVB_COMP_FUELTANK) > 0.5f)
		m_bFireRisk = false;

	return any;
}

bool CRVBBase::Refuel(float litres)
{
	if (!m_pSpec) return false;
	if (m_flFuel >= m_pSpec->fuelCapacity)
	{
		if (m_pSpec->numWeapons > 0)
		{
			m_flRestockAcc += 0.25f;
			if (m_flRestockAcc >= 1.0f)
			{
				m_flRestockAcc = 0.0f;
				return m_Weapons.RestockSpares(1);
			}
			return true;
		}
		return false;
	}
	m_flFuel = MIN(m_pSpec->fuelCapacity, m_flFuel + litres);
	return true;
}

void CRVBBase::ApplyTune(const RVBTuneState_t& tune)
{
	m_Tune = tune;
	m_Tune.Clamp();
	m_flTuneValues.Set(0, m_Tune.power);
	m_flTuneValues.Set(1, m_Tune.brake);
	m_flTuneValues.Set(2, m_Tune.steer);
	m_flTuneValues.Set(3, m_Tune.spring);
	m_flTuneValues.Set(4, m_Tune.damp);
	m_nHeadlightStyle = m_Tune.headlightStyle;
	m_nTuneWheelIdx = m_Tune.wheelModelIndex;
	m_flTuneWheelOff = m_Tune.wheelOffset;
	m_flTuneWheelScale = m_Tune.wheelScale;
	m_bFlipModel = m_Tune.flipModel;
	OnTuneChanged();
}

void CRVBBase::InitGlass()
{
	if (m_pSpec)
	{
		bool isArmored = (m_pSpec->armoredGlassOverride >= 0) ? (m_pSpec->armoredGlassOverride > 0) : !IsLightVehicle();
		RVB_GlassInit(&m_Glass, m_pSpec->model, isArmored);
	}
}

void CRVBBase::SyncGlassToPlayer(CBasePlayer* pPlayer)
{
	RVB_GlassSendSnapshot(&m_Glass, this, pPlayer);
}

//-----------------------------------------------------------------------------
// Hammer Inputs
//-----------------------------------------------------------------------------
void CRVBBase::InputStartEngine(inputdata_t& inputdata) { StartEngine(); }
void CRVBBase::InputStopEngine(inputdata_t& inputdata) { StopEngine(); }
void CRVBBase::InputLock(inputdata_t& inputdata) { SetLocked(true); }
void CRVBBase::InputUnlock(inputdata_t& inputdata) { SetLocked(false); SetLockOwner(NULL); }
void CRVBBase::InputDestroy(inputdata_t& inputdata) { Destroy(inputdata.pActivator); }
void CRVBBase::InputRepair(inputdata_t& inputdata) { Repair(inputdata.value.Float() > 0.0f ? inputdata.value.Float() : 99999.0f); }
void CRVBBase::InputRefuel(inputdata_t& inputdata) { Refuel(inputdata.value.Float() > 0.0f ? inputdata.value.Float() : 99999.0f); }
void CRVBBase::InputCycleLights(inputdata_t& inputdata) { CycleLights(); }
void CRVBBase::InputToggleEmergency(inputdata_t& inputdata) { ToggleEmergency(); }

//-----------------------------------------------------------------------------
// Global factory helper
//-----------------------------------------------------------------------------
CRVBBase* RVB_SpawnVehicleByClass(const char* classname, const Vector& pos, const QAngle& ang, CBasePlayer* pOwner)
{
	if (!classname || !RVB_FindVehicleSpec(classname))
		return NULL;

	CBaseEntity* pEnt = CreateEntityByName(classname);
	CRVBBase* pVeh = dynamic_cast<CRVBBase*>(pEnt);
	if (!pVeh)
	{
		if (pEnt) UTIL_Remove(pEnt);
		return NULL;
	}

	const RVBVehicleSpec_t* pSpec = RVB_FindVehicleSpec(classname);
	Vector spawnPos = pos + Vector(0, 0, pSpec ? pSpec->spawnHeight : 16.0f);
	pVeh->SetAbsOrigin(spawnPos);
	pVeh->SetAbsAngles(ang);
	// NEVER call pVeh->SetOwnerEntity(pOwner): in Source Engine, OwnerEntity
	// disables both VPhysics collision and +USE traces between pOwner and pVeh.
	pVeh->SetLockOwner(pOwner);
	DispatchSpawn(pVeh);
	pVeh->Activate();
	return pVeh;
}
