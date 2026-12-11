//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Unified Armored & Armed Vehicle Framework for Entropy: Zero 2 / HLZ.
//          Implements shared transform helpers, shadow collision proxies,
//          visual 4x4 wheel props, explosive cannon shells, guided ATGMs,
//          multi-part destroyed wreckage spawning, shared drivable vehicle
//          physics (tracked skid-steer & 4x4 wheeled), shared AI tank
//          navigation, combat AI, and seamless +use NPC <-> Vehicle swapping.
//
//=============================================================================//

#include "cbase.h"
#include "hlz_tank.h"
#include "ai_navigator.h"
#include "ai_moveprobe.h"
#include "ai_memory.h"
#include "ai_schedule.h"
#include "ai_task.h"
#include "ai_squad.h"
#include "ammodef.h"
#include "IEffects.h"
#include "engine/IEngineSound.h"
#include "soundenvelope.h"
#include "soundent.h"
#include "in_buttons.h"
#include "ndebugoverlay.h"
#include "gib.h"
#include "EntityFlame.h"
#include "explode.h"
#include "effect_dispatch_data.h"
#include "te_effect_dispatch.h"
#include "vphysics/vehicles.h"
#include "player.h"
#include "physics.h"
#include "physics_saverestore.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

#define TANK_SHELL_MODEL			"models/weapons/w_missile_closed.mdl"
#define TANK_ATGM_MODEL				"models/weapons/w_missile_launch.mdl"
#define TANK_DEFAULT_SCORCH_MODEL	"models/vehicles/t72_destroyed_scorch.mdl"

#define TANK_LATERAL_GRIP_DAMP		7.5f
#define TANK_COAST_DECEL_INS_S2		210.0f
#define TANK_BRAKE_DECEL_INS_S2		520.0f
#define TANK_TURN_ACCEL_DEG_S2		75.0f
#define TANK_WHEEL_RADIUS_INCHES	15.0f

#define TANK_NPC_ACCEL				175.0f
#define TANK_NPC_BRAKE_DECEL		340.0f
#define TANK_NPC_YAW_ACCEL			75.0f
#define TANK_NPC_REVERSE_MAX_DIST	340.0f
#define TANK_NPC_REVERSE_CONE_DEG	130.0f
#define TANK_NPC_PIVOT_ENTER_DEG	32.0f
#define TANK_NPC_PIVOT_EXIT_DEG		14.0f
#define TANK_NPC_REMEMBER_TIME		5.0f

extern short g_sModelIndexFireball;

static const char* s_pTankChunkModels[] =
{
	"models/gibs/helicopter_brokenpiece_01.mdl",
	"models/gibs/helicopter_brokenpiece_02.mdl",
	"models/gibs/helicopter_brokenpiece_03.mdl",
};

//=============================================================================
// Shared Transform & Coordinate Axis Helpers
//=============================================================================
void TankComputeVectors(const matrix3x4_t& entityToWorld, TankForwardAxis_t eAxis, Vector* pForward, Vector* pRight, Vector* pUp)
{
	switch (eAxis)
	{
	case TANK_AXIS_POS_Y:
		if (pForward)
			MatrixGetColumn(entityToWorld, 1, *pForward);
		if (pRight)
			MatrixGetColumn(entityToWorld, 0, *pRight);
		break;

	case TANK_AXIS_NEG_X:
		if (pForward)
		{
			MatrixGetColumn(entityToWorld, 0, *pForward);
			*pForward *= -1.0f;
		}
		if (pRight)
			MatrixGetColumn(entityToWorld, 1, *pRight);
		break;

	case TANK_AXIS_POS_X:
		if (pForward)
			MatrixGetColumn(entityToWorld, 0, *pForward);
		if (pRight)
		{
			MatrixGetColumn(entityToWorld, 1, *pRight);
			*pRight *= -1.0f;
		}
		break;

	case TANK_AXIS_NEG_Y:
	default:
		if (pForward)
		{
			MatrixGetColumn(entityToWorld, 1, *pForward);
			*pForward *= -1.0f;
		}
		if (pRight)
		{
			MatrixGetColumn(entityToWorld, 0, *pRight);
			*pRight *= -1.0f;
		}
		break;
	}

	if (pUp)
	{
		MatrixGetColumn(entityToWorld, 2, *pUp);
	}
}

void TankComputeAngleVectors(const QAngle& angles, TankForwardAxis_t eAxis, Vector* pForward, Vector* pRight, Vector* pUp)
{
	matrix3x4_t mat;
	AngleMatrix(angles, mat);
	TankComputeVectors(mat, eAxis, pForward, pRight, pUp);
}

void TankBuildGroundMatrix(const Vector& vecFwd, const Vector& vecRight, const Vector& vecUp, TankForwardAxis_t eAxis, matrix3x4_t& matOut)
{
	switch (eAxis)
	{
	case TANK_AXIS_POS_Y:
		MatrixSetColumn(vecRight, 0, matOut);
		MatrixSetColumn(vecFwd, 1, matOut);
		MatrixSetColumn(vecUp, 2, matOut);
		break;

	case TANK_AXIS_NEG_X:
		MatrixSetColumn(-vecFwd, 0, matOut);
		MatrixSetColumn(vecRight, 1, matOut);
		MatrixSetColumn(vecUp, 2, matOut);
		break;

	case TANK_AXIS_POS_X:
		MatrixSetColumn(vecFwd, 0, matOut);
		MatrixSetColumn(-vecRight, 1, matOut);
		MatrixSetColumn(vecUp, 2, matOut);
		break;

	case TANK_AXIS_NEG_Y:
	default:
		MatrixSetColumn(-vecRight, 0, matOut);
		MatrixSetColumn(-vecFwd, 1, matOut);
		MatrixSetColumn(vecUp, 2, matOut);
		break;
	}
}

float TankGetHullYawOffset(TankForwardAxis_t eAxis)
{
	switch (eAxis)
	{
	case TANK_AXIS_POS_Y:	return -90.0f;
	case TANK_AXIS_NEG_X:	return 180.0f;
	case TANK_AXIS_POS_X:	return 0.0f;
	case TANK_AXIS_NEG_Y:	return 90.0f;
	default:				return 0.0f;
	}
}

//=============================================================================
// CTraceFilterTank - Ignore vehicle and all owned proxies/wheels
//=============================================================================
CTraceFilterTank::CTraceFilterTank(const IHandleEntity* pTank, int collisionGroup)
	: CTraceFilterSimple(pTank, collisionGroup)
{
	m_pTankEntity = EntityFromEntityHandle(const_cast<IHandleEntity*>(pTank));
}

bool CTraceFilterTank::ShouldHitEntity(IHandleEntity* pHandleEntity, int contentsMask)
{
	if (!CTraceFilterSimple::ShouldHitEntity(pHandleEntity, contentsMask))
		return false;

	CBaseEntity* pEnt = EntityFromEntityHandle(pHandleEntity);
	if (!pEnt || !m_pTankEntity)
		return true;

	if (pEnt == m_pTankEntity)
		return false;

	if (pEnt->GetOwnerEntity() == m_pTankEntity || pEnt->GetMoveParent() == m_pTankEntity)
		return false;

	return true;
}

//=============================================================================
// CTankCollisionProxy - Non-rendering SOLID_VPHYSICS shadow copy of .mdl
//=============================================================================
LINK_ENTITY_TO_CLASS(tank_collision_proxy, CTankCollisionProxy);
LINK_ENTITY_TO_CLASS(t72_collision_proxy, CTankCollisionProxy);

BEGIN_DATADESC(CTankCollisionProxy)
END_DATADESC()

CTankCollisionProxy* CTankCollisionProxy::Create(CBaseEntity* pOwner, const char* pszModelName)
{
	if (!pOwner || !pszModelName || pszModelName[0] == '\0')
		return NULL;

	CTankCollisionProxy* pProxy = (CTankCollisionProxy*)CreateEntityByName("tank_collision_proxy");
	if (!pProxy)
		return NULL;

	pProxy->SetOwnerEntity(pOwner);
	pProxy->SetAbsOrigin(pOwner->GetAbsOrigin());
	pProxy->SetAbsAngles(pOwner->GetAbsAngles());
	pProxy->SetModelName(AllocPooledString(pszModelName));
	pProxy->SetModel(pszModelName);
	pProxy->Spawn();

	return pProxy;
}

void CTankCollisionProxy::Spawn(void)
{
	AddEffects(EF_NODRAW);
	SetMoveType(MOVETYPE_NONE);
	SetSolid(SOLID_VPHYSICS);
	AddSolidFlags(FSOLID_NOT_STANDABLE);
	SetCollisionGroup(COLLISION_GROUP_NONE);
	m_takedamage = DAMAGE_YES;
	m_iHealth = m_iMaxHealth = 99999;

	if (GetModelName() != NULL_STRING && STRING(GetModelName())[0] != '\0')
	{
		SetModel(STRING(GetModelName()));
	}

	VPhysicsInitShadow(false, false);
	UpdateTransmitState();
}

int CTankCollisionProxy::UpdateTransmitState(void)
{
	return SetTransmitState(FL_EDICT_DONTSEND);
}

int CTankCollisionProxy::ObjectCaps(void)
{
	int nCaps = BaseClass::ObjectCaps();
	CBaseEntity* pOwner = GetOwnerEntity();
	if (pOwner && (pOwner->ObjectCaps() & FCAP_IMPULSE_USE))
	{
		nCaps |= FCAP_IMPULSE_USE;
	}
	return nCaps;
}

void CTankCollisionProxy::Use(CBaseEntity* pActivator, CBaseEntity* pCaller, USE_TYPE useType, float value)
{
	CBaseEntity* pOwner = GetOwnerEntity();
	if (pOwner)
	{
		pOwner->Use(pActivator, pCaller, useType, value);
	}
}

void CTankCollisionProxy::TraceAttack(const CTakeDamageInfo& info, const Vector& vecDir, trace_t* ptr, CDmgAccumulator* pAccumulator)
{
	CBaseEntity* pOwner = GetOwnerEntity();
	if (pOwner)
	{
		pOwner->DispatchTraceAttack(info, vecDir, ptr, pAccumulator);
	}
}

int CTankCollisionProxy::OnTakeDamage(const CTakeDamageInfo& info)
{
	CBaseEntity* pOwner = GetOwnerEntity();
	if (pOwner)
	{
		pOwner->TakeDamage(info);
	}
	return 0;
}

void CTankCollisionProxy::SyncToTransform(const Vector& vecOrigin, const QAngle& angAngles, float flDeltaTime)
{
	IPhysicsObject* pPhys = VPhysicsGetObject();
	if (GetAbsOrigin().DistToSqr(vecOrigin) > (64.0f * 64.0f) || flDeltaTime <= 0.0f || !pPhys)
	{
		Teleport(&vecOrigin, &angAngles, NULL);
		if (pPhys)
		{
			pPhys->SetPosition(vecOrigin, angAngles, true);
			pPhys->Wake();
		}
		return;
	}

	QAngle angCur = GetAbsAngles();
	if (GetAbsOrigin().DistToSqr(vecOrigin) < 0.0025f &&
		fabs(AngleDiff(angCur.x, angAngles.x)) < 0.05f &&
		fabs(AngleDiff(angCur.y, angAngles.y)) < 0.05f &&
		fabs(AngleDiff(angCur.z, angAngles.z)) < 0.05f)
	{
		return;
	}

	SetAbsOrigin(vecOrigin);
	SetAbsAngles(angAngles);
	pPhys->Wake();
	pPhys->UpdateShadow(vecOrigin, angAngles, false, flDeltaTime);
}

//=============================================================================
// CTankSubShadowProxy - Non-rendering SOLID_BBOX VPhysics shadow collider
//=============================================================================
LINK_ENTITY_TO_CLASS(tank_sub_collision_proxy, CTankSubShadowProxy);
LINK_ENTITY_TO_CLASS(t72_sub_collision_proxy, CTankSubShadowProxy);

BEGIN_DATADESC(CTankSubShadowProxy)
END_DATADESC()

CTankSubShadowProxy* CTankSubShadowProxy::Create(CBaseEntity* pOwner, const Vector& vecMins, const Vector& vecMaxs)
{
	if (!pOwner)
		return NULL;

	CTankSubShadowProxy* pProxy = (CTankSubShadowProxy*)CreateEntityByName("tank_sub_collision_proxy");
	if (!pProxy)
		return NULL;

	pProxy->SetOwnerEntity(pOwner);
	pProxy->SetAbsOrigin(pOwner->WorldSpaceCenter());
	pProxy->SetAbsAngles(pOwner->GetAbsAngles());
	UTIL_SetSize(pProxy, vecMins, vecMaxs);
	pProxy->Spawn();
	UTIL_SetSize(pProxy, vecMins, vecMaxs);
	pProxy->VPhysicsInitShadow(false, false);

	return pProxy;
}

void CTankSubShadowProxy::Spawn(void)
{
	AddEffects(EF_NODRAW);
	SetMoveType(MOVETYPE_NONE);
	SetSolid(SOLID_BBOX);
	AddSolidFlags(FSOLID_NOT_STANDABLE);
	SetCollisionGroup(COLLISION_GROUP_NONE);
	m_takedamage = DAMAGE_YES;
	m_iHealth = m_iMaxHealth = 99999;
	UpdateTransmitState();
}

int CTankSubShadowProxy::UpdateTransmitState(void)
{
	return SetTransmitState(FL_EDICT_DONTSEND);
}

int CTankSubShadowProxy::ObjectCaps(void)
{
	int nCaps = BaseClass::ObjectCaps();
	CBaseEntity* pOwner = GetOwnerEntity();
	if (pOwner && (pOwner->ObjectCaps() & FCAP_IMPULSE_USE))
	{
		nCaps |= FCAP_IMPULSE_USE;
	}
	return nCaps;
}

void CTankSubShadowProxy::Use(CBaseEntity* pActivator, CBaseEntity* pCaller, USE_TYPE useType, float value)
{
	CBaseEntity* pOwner = GetOwnerEntity();
	if (pOwner)
	{
		pOwner->Use(pActivator, pCaller, useType, value);
	}
}

void CTankSubShadowProxy::TraceAttack(const CTakeDamageInfo& info, const Vector& vecDir, trace_t* ptr, CDmgAccumulator* pAccumulator)
{
	CBaseEntity* pOwner = GetOwnerEntity();
	if (pOwner)
	{
		pOwner->DispatchTraceAttack(info, vecDir, ptr, pAccumulator);
	}
}

int CTankSubShadowProxy::OnTakeDamage(const CTakeDamageInfo& info)
{
	CBaseEntity* pOwner = GetOwnerEntity();
	if (pOwner)
	{
		pOwner->TakeDamage(info);
	}
	return 0;
}

void CTankSubShadowProxy::SyncToTransform(const Vector& vecOrigin, const QAngle& angAngles, float flDeltaTime)
{
	IPhysicsObject* pPhys = VPhysicsGetObject();
	if (GetAbsOrigin().DistToSqr(vecOrigin) > (64.0f * 64.0f) || flDeltaTime <= 0.0f || !pPhys)
	{
		Teleport(&vecOrigin, &angAngles, NULL);
		if (pPhys)
		{
			pPhys->SetPosition(vecOrigin, angAngles, true);
			pPhys->Wake();
		}
		return;
	}

	QAngle angCur = GetAbsAngles();
	if (GetAbsOrigin().DistToSqr(vecOrigin) < 0.0025f &&
		fabs(AngleDiff(angCur.x, angAngles.x)) < 0.05f &&
		fabs(AngleDiff(angCur.y, angAngles.y)) < 0.05f &&
		fabs(AngleDiff(angCur.z, angAngles.z)) < 0.05f)
	{
		return;
	}

	SetAbsOrigin(vecOrigin);
	SetAbsAngles(angAngles);
	pPhys->Wake();
	pPhys->UpdateShadow(vecOrigin, angAngles, false, flDeltaTime);
}

void UpdateTankTurretAndBarrelProxies(
	CBaseAnimating* pTank,
	const char* pszTurretBoneName,
	float flTurretYaw,
	int nCannonMuzzleAttachment,
	CTankSubShadowProxy* pTurretProxy,
	CTankSubShadowProxy* pBarrelProxy,
	float flDeltaTime)
{
	if (!pTank)
		return;

	Vector vecHullFwd, vecHullRight, vecHullUp;
	pTank->GetVectors(&vecHullFwd, &vecHullRight, &vecHullUp);

	Quaternion qTurretYaw;
	AxisAngleQuaternion(vecHullUp, flTurretYaw, qTurretYaw);
	Vector vecTurretFwd;
	VectorRotate(vecHullFwd, qTurretYaw, vecTurretFwd);
	VectorNormalize(vecTurretFwd);

	Vector vecTurretRight = CrossProduct(vecTurretFwd, vecHullUp);
	if (vecTurretRight.LengthSqr() > 0.001f)
	{
		VectorNormalize(vecTurretRight);
	}
	else
	{
		vecTurretRight = vecHullRight;
	}

	matrix3x4_t matTurret;
	MatrixSetColumn(vecTurretFwd, 0, matTurret);
	MatrixSetColumn(-vecTurretRight, 1, matTurret);
	MatrixSetColumn(vecHullUp, 2, matTurret);

	QAngle angTurret;
	MatrixAngles(matTurret, angTurret);

	if (pTurretProxy)
	{
		Vector vecTurretPos = pTank->WorldSpaceCenter() + vecHullUp * 40.0f;
		if (pszTurretBoneName && pszTurretBoneName[0] != '\0')
		{
			int nTurretBone = pTank->LookupBone(pszTurretBoneName);
			if (nTurretBone >= 0)
			{
				QAngle angDummy;
				pTank->GetBonePosition(nTurretBone, vecTurretPos, angDummy);
			}
		}

		Vector vecTurretCenter = vecTurretPos - vecTurretFwd * 10.0f + vecHullUp * 18.0f;
		pTurretProxy->SyncToTransform(vecTurretCenter, angTurret, flDeltaTime);
	}

	if (pBarrelProxy && nCannonMuzzleAttachment > 0)
	{
		Vector vecMuzzlePos = pTank->WorldSpaceCenter() + vecTurretFwd * 130.0f + vecHullUp * 56.0f;
		Vector vecMuzzleDir = vecTurretFwd;
		pTank->GetAttachment(nCannonMuzzleAttachment, vecMuzzlePos, &vecMuzzleDir);

		Vector vecBarrelCenter = vecMuzzlePos - vecMuzzleDir * 68.0f;
		QAngle angBarrel;
		VectorAngles(vecMuzzleDir, angBarrel);
		pBarrelProxy->SyncToTransform(vecBarrelCenter, angBarrel, flDeltaTime);
	}
}

//=============================================================================
// CTankWheelProp - Animated 4x4 wheel prop (e.g. models/avx/humvee_wheel.mdl)
//=============================================================================
LINK_ENTITY_TO_CLASS(tank_wheel_prop, CTankWheelProp);

BEGIN_DATADESC(CTankWheelProp)
END_DATADESC()

CTankWheelProp* CTankWheelProp::Create(CBaseEntity* pOwner, const char* pszModelName)
{
	if (!pOwner || !pszModelName || pszModelName[0] == '\0')
		return NULL;

	CTankWheelProp* pWheel = (CTankWheelProp*)CreateEntityByName("tank_wheel_prop");
	if (!pWheel)
		return NULL;

	pWheel->SetOwnerEntity(pOwner);
	pWheel->SetAbsOrigin(pOwner->GetAbsOrigin());
	pWheel->SetAbsAngles(pOwner->GetAbsAngles());
	pWheel->SetModelName(AllocPooledString(pszModelName));
	pWheel->SetModel(pszModelName);
	pWheel->Spawn();

	return pWheel;
}

void CTankWheelProp::Spawn(void)
{
	SetMoveType(MOVETYPE_NONE);
	SetSolid(SOLID_NONE);
	AddSolidFlags(FSOLID_NOT_SOLID);
	SetCollisionGroup(COLLISION_GROUP_DEBRIS);
	m_takedamage = DAMAGE_NO;

	if (GetModelName() != NULL_STRING && STRING(GetModelName())[0] != '\0')
	{
		SetModel(STRING(GetModelName()));
	}

	int iIdle = SelectWeightedSequence(ACT_IDLE);
	if (iIdle > ACTIVITY_NOT_AVAILABLE)
	{
		SetCycle(0.0f);
		ResetSequence(iIdle);
	}
}

int CTankWheelProp::ObjectCaps(void)
{
	int nCaps = BaseClass::ObjectCaps();
	CBaseEntity* pOwner = GetOwnerEntity();
	if (pOwner && (pOwner->ObjectCaps() & FCAP_IMPULSE_USE))
	{
		nCaps |= FCAP_IMPULSE_USE;
	}
	return nCaps;
}

void CTankWheelProp::Use(CBaseEntity* pActivator, CBaseEntity* pCaller, USE_TYPE useType, float value)
{
	CBaseEntity* pOwner = GetOwnerEntity();
	if (pOwner)
	{
		pOwner->Use(pActivator, pCaller, useType, value);
	}
}

void CTankWheelProp::TraceAttack(const CTakeDamageInfo& info, const Vector& vecDir, trace_t* ptr, CDmgAccumulator* pAccumulator)
{
	CBaseEntity* pOwner = GetOwnerEntity();
	if (pOwner)
	{
		pOwner->DispatchTraceAttack(info, vecDir, ptr, pAccumulator);
	}
}

int CTankWheelProp::OnTakeDamage(const CTakeDamageInfo& info)
{
	CBaseEntity* pOwner = GetOwnerEntity();
	if (pOwner)
	{
		pOwner->TakeDamage(info);
	}
	return 0;
}

void UpdateTankWheelProps(
	CBaseEntity* pTank,
	const TankWheelLayout_t& layout,
	CHandle<CTankWheelProp> wheels[4],
	float flSteerDeg,
	float flSpinDeg)
{
	if (!pTank)
		return;

	Vector vecHullFwd, vecHullRight, vecHullUp;
	pTank->GetVectors(&vecHullFwd, &vecHullRight, &vecHullUp);

	Vector vecOrigin = pTank->GetAbsOrigin();

	for (int i = 0; i < 4; i++)
	{
		CTankWheelProp* pWheel = wheels[i].Get();
		if (!pWheel)
			continue;

		bool bFront = (i == 0 || i == 1);
		bool bLeft = (i == 0 || i == 2);

		Vector vecWheelPos = vecOrigin
			+ vecHullFwd * layout.vecOffsets[i].x
			+ vecHullRight * layout.vecOffsets[i].y
			+ vecHullUp * layout.vecOffsets[i].z;

		float flYawOffset = bLeft ? layout.flYawOffsetLeft : layout.flYawOffsetRight;
		float flSteer = bFront ? flSteerDeg : 0.0f;

		// Build wheel frame from hull axes rotated by yawOffset + front steering
		Quaternion qYaw;
		AxisAngleQuaternion(vecHullUp, flYawOffset + flSteer, qYaw);

		Vector vecWheelFwd, vecWheelRight;
		VectorRotate(vecHullFwd, qYaw, vecWheelFwd);
		VectorRotate(vecHullRight, qYaw, vecWheelRight);
		VectorNormalize(vecWheelFwd);
		VectorNormalize(vecWheelRight);

		// Apply spin rotation around the axle direction (wheel right)
		float flSignedSpin = bLeft ? -flSpinDeg : flSpinDeg;
		Quaternion qSpin;
		AxisAngleQuaternion(vecWheelRight, flSignedSpin, qSpin);

		Vector vecSpunFwd, vecSpunUp;
		VectorRotate(vecWheelFwd, qSpin, vecSpunFwd);
		VectorRotate(vecHullUp, qSpin, vecSpunUp);

		matrix3x4_t matWheel;
		MatrixSetColumn(vecSpunFwd, 0, matWheel);
		MatrixSetColumn(-vecWheelRight, 1, matWheel);
		MatrixSetColumn(vecSpunUp, 2, matWheel);

		QAngle angWheel;
		MatrixAngles(matWheel, angWheel);

		pWheel->SetAbsOrigin(vecWheelPos);
		pWheel->SetAbsAngles(angWheel);
		pWheel->InvalidateBoneCache();
	}
}

//=============================================================================
// CTankShell - Shared Cannon & Autocannon High-Explosive Projectile
//=============================================================================
LINK_ENTITY_TO_CLASS(tank_shell, CTankShell);
LINK_ENTITY_TO_CLASS(t72_shell, CTankShell);

BEGIN_DATADESC(CTankShell)
DEFINE_FIELD(m_flDamage, FIELD_FLOAT),
DEFINE_FIELD(m_flDamageRadius, FIELD_FLOAT),
DEFINE_FIELD(m_flShellScale, FIELD_FLOAT),
DEFINE_FIELD(m_flShellGravity, FIELD_FLOAT),
DEFINE_FIELD(m_bLightImpact, FIELD_BOOLEAN),
DEFINE_FIELD(m_iszImpactSound, FIELD_STRING),
DEFINE_FIELD(m_flSpawnTime, FIELD_TIME),
DEFINE_FIELD(m_bDetonated, FIELD_BOOLEAN),
DEFINE_FIELD(m_hSmokeTrail, FIELD_EHANDLE),

DEFINE_ENTITYFUNC(ShellTouch),
DEFINE_THINKFUNC(FlyThink),
END_DATADESC()

CTankShell::CTankShell()
{
	m_flDamage = 350.0f;
	m_flDamageRadius = 260.0f;
	m_flShellScale = 1.35f;
	m_flShellGravity = 0.15f;
	m_bLightImpact = false;
	m_iszImpactSound = MAKE_STRING("T72.CannonImpact");
	m_flSpawnTime = 0.0f;
	m_bDetonated = false;
}

CTankShell::~CTankShell()
{
}

CTankShell* CTankShell::Create(
	const Vector& vecOrigin,
	const QAngle& angAngles,
	const Vector& vecVelocity,
	CBaseEntity* pOwner,
	float flDamage,
	float flRadius,
	float flScale,
	float flGravity,
	const char* pszImpactSound,
	bool bLightImpact)
{
	CTankShell* pShell = (CTankShell*)CreateEntityByName("tank_shell");
	if (!pShell)
		return NULL;

	pShell->SetAbsOrigin(vecOrigin);
	pShell->SetAbsAngles(angAngles);
	pShell->SetOwnerEntity(pOwner);
	pShell->m_flDamage = flDamage;
	pShell->m_flDamageRadius = flRadius;
	pShell->m_flShellScale = flScale;
	pShell->m_flShellGravity = flGravity;
	pShell->m_bLightImpact = bLightImpact;
	pShell->m_iszImpactSound = (pszImpactSound && pszImpactSound[0] != '\0') ? AllocPooledString(pszImpactSound) : MAKE_STRING("T72.CannonImpact");
	pShell->Spawn();
	pShell->SetAbsVelocity(vecVelocity);

	return pShell;
}

void CTankShell::Precache(void)
{
	PrecacheModel(TANK_SHELL_MODEL);
	PrecacheScriptSound("T72.CannonImpact");
	if (m_iszImpactSound != NULL_STRING && STRING(m_iszImpactSound)[0] != '\0')
	{
		PrecacheScriptSound(STRING(m_iszImpactSound));
	}
	BaseClass::Precache();
}

void CTankShell::Spawn(void)
{
	Precache();

	SetSolid(SOLID_BBOX);
	SetMoveType(MOVETYPE_FLYGRAVITY, MOVECOLLIDE_FLY_CUSTOM);
	SetGravity(m_flShellGravity);
	SetModel(TANK_SHELL_MODEL);
	SetModelScale(m_flShellScale);

	float flHalf = m_bLightImpact ? 2.5f : 4.0f;
	UTIL_SetSize(this, Vector(-flHalf, -flHalf, -flHalf), Vector(flHalf, flHalf, flHalf));
	AddSolidFlags(FSOLID_NOT_STANDABLE);
	SetCollisionGroup(COLLISION_GROUP_PROJECTILE);

	m_flSpawnTime = gpGlobals->curtime;
	m_bDetonated = false;

	SmokeTrail* pTrail = SmokeTrail::CreateSmokeTrail();
	if (pTrail)
	{
		pTrail->m_SpawnRate = m_bLightImpact ? 45 : 65;
		pTrail->m_ParticleLifetime = m_bLightImpact ? 0.35f : 0.65f;
		pTrail->m_StartColor.Init(0.85f, 0.82f, 0.78f);
		pTrail->m_EndColor.Init(0.5f, 0.5f, 0.5f);
		pTrail->m_StartSize = m_bLightImpact ? 3.0f : 6.0f;
		pTrail->m_EndSize = m_bLightImpact ? 9.0f : 18.0f;
		pTrail->m_SpawnRadius = 2.0f;
		pTrail->m_Opacity = m_bLightImpact ? 0.35f : 0.45f;
		pTrail->m_MinSpeed = 10.0f;
		pTrail->m_MaxSpeed = 25.0f;
		pTrail->SetLifetime(6.0f);
		pTrail->FollowEntity(this);
		m_hSmokeTrail = pTrail;
	}

	SetTouch(&CTankShell::ShellTouch);
	SetThink(&CTankShell::FlyThink);
	SetNextThink(gpGlobals->curtime + 0.05f);
}

void CTankShell::UpdateOnRemove(void)
{
	if (m_hSmokeTrail)
	{
		m_hSmokeTrail->SetEmit(false);
		m_hSmokeTrail->SetLifetime(0.5f);
		m_hSmokeTrail = NULL;
	}
	BaseClass::UpdateOnRemove();
}

unsigned int CTankShell::PhysicsSolidMaskForEntity(void) const
{
	return MASK_SHOT;
}

void CTankShell::FlyThink(void)
{
	if (gpGlobals->curtime - m_flSpawnTime > 6.0f)
	{
		Detonate(NULL);
		return;
	}

	Vector vecVel = GetAbsVelocity();
	if (vecVel.LengthSqr() > 1.0f)
	{
		QAngle angFlight;
		VectorAngles(vecVel, angFlight);
		SetAbsAngles(angFlight);
	}

	SetNextThink(gpGlobals->curtime + 0.05f);
}

void CTankShell::ShellTouch(CBaseEntity* pOther)
{
	if (m_bDetonated)
		return;

	CBaseEntity* pOwner = GetOwnerEntity();
	if (pOther && (pOther == pOwner || (pOwner && pOther->GetOwnerEntity() == pOwner)))
		return;

	if (pOther && !pOther->IsSolid())
		return;

	const trace_t& tr = GetTouchTrace();
	if (tr.surface.flags & SURF_SKY)
	{
		UTIL_Remove(this);
		return;
	}

	Detonate(&tr);
}

void CTankShell::Detonate(const trace_t* pTrace)
{
	if (m_bDetonated)
		return;

	m_bDetonated = true;

	Vector vecOrigin = GetAbsOrigin();
	if (pTrace && pTrace->DidHit())
	{
		vecOrigin = pTrace->endpos + pTrace->plane.normal * (m_bLightImpact ? 4.0f : 8.0f);
		UTIL_DecalTrace(const_cast<trace_t*>(pTrace), m_bLightImpact ? "SmallScorch" : "Scorch");
	}

	CBaseEntity* pOwner = GetOwnerEntity();
	CBaseEntity* pAttacker = pOwner ? pOwner : this;

	CTankDriveableBase* pTankVeh = dynamic_cast<CTankDriveableBase*>(pOwner);
	if (pTankVeh && pTankVeh->GetDriver())
	{
		pAttacker = pTankVeh->GetDriver();
	}

	if (m_bLightImpact)
	{
		CPASFilter filter(vecOrigin);
		te->Explosion(filter, 0.0f, &vecOrigin, g_sModelIndexFireball, 0.55f, 18, TE_EXPLFLAG_NONE, (int)(m_flDamageRadius * 0.55f), (int)m_flDamage);
	}
	else
	{
		ExplosionCreate(vecOrigin, vec3_angle, pOwner, (int)m_flDamage, (int)m_flDamageRadius,
			SF_ENVEXPLOSION_NODAMAGE | SF_ENVEXPLOSION_NODLIGHTS, 0.0f);
	}

	CTakeDamageInfo dmgInfo(this, pAttacker, m_flDamage, DMG_BLAST);
	dmgInfo.SetDamagePosition(vecOrigin);
	RadiusDamage(dmgInfo, vecOrigin, m_flDamageRadius, CLASS_NONE, pOwner);

	if (!m_bLightImpact)
	{
		UTIL_ScreenShake(vecOrigin, 18.0f, 120.0f, 1.0f, 950.0f, SHAKE_START);
		const char* pszSound = (m_iszImpactSound != NULL_STRING && STRING(m_iszImpactSound)[0] != '\0') ? STRING(m_iszImpactSound) : "T72.CannonImpact";
		EmitSound(pszSound);
	}

	CSoundEnt::InsertSound(SOUND_COMBAT | SOUND_DANGER, vecOrigin, m_bLightImpact ? 512 : 1024, 0.4f, pOwner);

	if (m_hSmokeTrail)
	{
		m_hSmokeTrail->SetEmit(false);
		m_hSmokeTrail->SetLifetime(0.8f);
		m_hSmokeTrail = NULL;
	}

	SetTouch(NULL);
	SetThink(NULL);
	AddEffects(EF_NODRAW);
	AddSolidFlags(FSOLID_NOT_SOLID);
	UTIL_Remove(this);
}

//=============================================================================
// CTankATGM - Guided Anti-Tank Missile (BMP-1 / BMP-2)
//=============================================================================
LINK_ENTITY_TO_CLASS(tank_atgm_missile, CTankATGM);

BEGIN_DATADESC(CTankATGM)
DEFINE_FIELD(m_flSpeed, FIELD_FLOAT),
DEFINE_FIELD(m_flDamage, FIELD_FLOAT),
DEFINE_FIELD(m_flDamageRadius, FIELD_FLOAT),
DEFINE_FIELD(m_flSpawnTime, FIELD_TIME),
DEFINE_FIELD(m_bDetonated, FIELD_BOOLEAN),
DEFINE_FIELD(m_hGuideTarget, FIELD_EHANDLE),
DEFINE_FIELD(m_hSmokeTrail, FIELD_EHANDLE),

DEFINE_ENTITYFUNC(MissileTouch),
DEFINE_THINKFUNC(GuideThink),
END_DATADESC()

CTankATGM::CTankATGM()
{
	m_flSpeed = 1650.0f;
	m_flDamage = 320.0f;
	m_flDamageRadius = 240.0f;
	m_flSpawnTime = 0.0f;
	m_bDetonated = false;
}

CTankATGM::~CTankATGM()
{
}

CTankATGM* CTankATGM::Create(
	const Vector& vecOrigin,
	const QAngle& angAngles,
	const Vector& vecDir,
	CBaseEntity* pOwner,
	CBaseEntity* pTargetEnt,
	float flSpeed,
	float flDamage,
	float flRadius)
{
	CTankATGM* pMissile = (CTankATGM*)CreateEntityByName("tank_atgm_missile");
	if (!pMissile)
		return NULL;

	pMissile->SetAbsOrigin(vecOrigin);
	pMissile->SetAbsAngles(angAngles);
	pMissile->SetOwnerEntity(pOwner);
	pMissile->m_hGuideTarget = pTargetEnt;
	pMissile->m_flSpeed = flSpeed;
	pMissile->m_flDamage = flDamage;
	pMissile->m_flDamageRadius = flRadius;
	pMissile->Spawn();

	Vector vecFlight = vecDir;
	if (vecFlight.LengthSqr() < 0.001f)
	{
		AngleVectors(angAngles, &vecFlight);
	}
	VectorNormalize(vecFlight);
	pMissile->SetAbsVelocity(vecFlight * flSpeed);

	return pMissile;
}

void CTankATGM::Precache(void)
{
	PrecacheModel(TANK_ATGM_MODEL);
	PrecacheScriptSound("T72.CannonImpact");
	PrecacheScriptSound("Missile.Ignite");
	BaseClass::Precache();
}

void CTankATGM::Spawn(void)
{
	Precache();

	SetSolid(SOLID_BBOX);
	SetMoveType(MOVETYPE_FLY, MOVECOLLIDE_FLY_CUSTOM);
	SetModel(TANK_ATGM_MODEL);
	SetModelScale(1.25f);
	UTIL_SetSize(this, Vector(-4, -4, -4), Vector(4, 4, 4));
	AddSolidFlags(FSOLID_NOT_STANDABLE);
	SetCollisionGroup(COLLISION_GROUP_PROJECTILE);

	m_flSpawnTime = gpGlobals->curtime;
	m_bDetonated = false;

	EmitSound("Missile.Ignite");

	SmokeTrail* pTrail = SmokeTrail::CreateSmokeTrail();
	if (pTrail)
	{
		pTrail->m_SpawnRate = 90;
		pTrail->m_ParticleLifetime = 1.1f;
		pTrail->m_StartColor.Init(0.95f, 0.85f, 0.70f);
		pTrail->m_EndColor.Init(0.55f, 0.55f, 0.55f);
		pTrail->m_StartSize = 7.0f;
		pTrail->m_EndSize = 24.0f;
		pTrail->m_SpawnRadius = 3.0f;
		pTrail->m_Opacity = 0.65f;
		pTrail->m_MinSpeed = 12.0f;
		pTrail->m_MaxSpeed = 28.0f;
		pTrail->SetLifetime(8.0f);
		pTrail->FollowEntity(this);
		m_hSmokeTrail = pTrail;
	}

	SetTouch(&CTankATGM::MissileTouch);
	SetThink(&CTankATGM::GuideThink);
	SetNextThink(gpGlobals->curtime + 0.05f);
}

void CTankATGM::UpdateOnRemove(void)
{
	if (m_hSmokeTrail)
	{
		m_hSmokeTrail->SetEmit(false);
		m_hSmokeTrail->SetLifetime(0.8f);
		m_hSmokeTrail = NULL;
	}
	BaseClass::UpdateOnRemove();
}

unsigned int CTankATGM::PhysicsSolidMaskForEntity(void) const
{
	return MASK_SHOT;
}

void CTankATGM::GuideThink(void)
{
	if (gpGlobals->curtime - m_flSpawnTime > 8.0f)
	{
		Detonate(NULL);
		return;
	}

	Vector vecDesiredPoint = vec3_origin;
	bool bHasGuidePoint = false;

	CBaseEntity* pOwner = GetOwnerEntity();
	if (CTankDriveableBase* pVeh = dynamic_cast<CTankDriveableBase*>(pOwner))
	{
		if (pVeh->GetDriver() && pVeh->GetDriver()->IsPlayer() && pVeh->GetServerVehicle())
		{
			Vector vecEyePos;
			QAngle angEye;
			pVeh->GetServerVehicle()->GetVehicleViewPosition(VEHICLE_ROLE_DRIVER, &vecEyePos, &angEye, NULL);

			Vector vecAimDir;
			AngleVectors(angEye, &vecAimDir);

			trace_t tr;
			CTraceFilterTank filter(pVeh, COLLISION_GROUP_NONE);
			UTIL_TraceLine(vecEyePos + vecAimDir * 64.0f, vecEyePos + vecAimDir * 8192.0f, MASK_SHOT, &filter, &tr);
			vecDesiredPoint = tr.endpos;
			bHasGuidePoint = true;
		}
	}
	else if (m_hGuideTarget.Get() && m_hGuideTarget->IsAlive())
	{
		vecDesiredPoint = m_hGuideTarget->BodyTarget(GetAbsOrigin(), false);
		bHasGuidePoint = true;
	}

	Vector vecCurVel = GetAbsVelocity();
	Vector vecCurDir = vecCurVel;
	if (vecCurDir.LengthSqr() < 1.0f)
	{
		GetVectors(&vecCurDir, NULL, NULL);
	}
	VectorNormalize(vecCurDir);

	if (bHasGuidePoint)
	{
		Vector vecToTarget = vecDesiredPoint - GetAbsOrigin();
		float flDist = VectorNormalize(vecToTarget);
		if (flDist > 48.0f)
		{
			float flDot = DotProduct(vecCurDir, vecToTarget);
			if (flDot > 0.2f)
			{
				Vector vecNewDir = vecCurDir + (vecToTarget - vecCurDir) * 0.22f;
				VectorNormalize(vecNewDir);
				vecCurDir = vecNewDir;
			}
		}
	}

	SetAbsVelocity(vecCurDir * m_flSpeed);

	QAngle angFlight;
	VectorAngles(vecCurDir, angFlight);
	SetAbsAngles(angFlight);

	SetNextThink(gpGlobals->curtime + 0.05f);
}

void CTankATGM::MissileTouch(CBaseEntity* pOther)
{
	if (m_bDetonated)
		return;

	CBaseEntity* pOwner = GetOwnerEntity();
	if (pOther && (pOther == pOwner || (pOwner && pOther->GetOwnerEntity() == pOwner)))
		return;

	if (pOther && !pOther->IsSolid())
		return;

	const trace_t& tr = GetTouchTrace();
	if (tr.surface.flags & SURF_SKY)
	{
		UTIL_Remove(this);
		return;
	}

	Detonate(&tr);
}

void CTankATGM::Detonate(const trace_t* pTrace)
{
	if (m_bDetonated)
		return;

	m_bDetonated = true;

	Vector vecOrigin = GetAbsOrigin();
	if (pTrace && pTrace->DidHit())
	{
		vecOrigin = pTrace->endpos + pTrace->plane.normal * 8.0f;
		UTIL_DecalTrace(const_cast<trace_t*>(pTrace), "Scorch");
	}

	CBaseEntity* pOwner = GetOwnerEntity();
	CBaseEntity* pAttacker = pOwner ? pOwner : this;

	CTankDriveableBase* pTankVeh = dynamic_cast<CTankDriveableBase*>(pOwner);
	if (pTankVeh && pTankVeh->GetDriver())
	{
		pAttacker = pTankVeh->GetDriver();
	}

	ExplosionCreate(vecOrigin, vec3_angle, pOwner, (int)m_flDamage, (int)m_flDamageRadius,
		SF_ENVEXPLOSION_NODAMAGE | SF_ENVEXPLOSION_NODLIGHTS, 0.0f);

	CTakeDamageInfo dmgInfo(this, pAttacker, m_flDamage, DMG_BLAST);
	dmgInfo.SetDamagePosition(vecOrigin);
	RadiusDamage(dmgInfo, vecOrigin, m_flDamageRadius, CLASS_NONE, pOwner);

	UTIL_ScreenShake(vecOrigin, 20.0f, 120.0f, 1.0f, 950.0f, SHAKE_START);
	EmitSound("T72.CannonImpact");
	CSoundEnt::InsertSound(SOUND_COMBAT | SOUND_DANGER, vecOrigin, 1024, 0.5f, pOwner);

	if (m_hSmokeTrail)
	{
		m_hSmokeTrail->SetEmit(false);
		m_hSmokeTrail->SetLifetime(0.8f);
		m_hSmokeTrail = NULL;
	}

	SetTouch(NULL);
	SetThink(NULL);
	AddEffects(EF_NODRAW);
	AddSolidFlags(FSOLID_NOT_SOLID);
	UTIL_Remove(this);
}

//=============================================================================
// Multi-Part Destroyed Wreckage Spawner (chassis, popped turret, scorch, wheels)
//=============================================================================
void SpawnTankWreckage(
	CBaseEntity* pTank,
	const TankWreckageConfig_t& cfg,
	int nSkin,
	int nBody,
	const Vector& vecInheritVel,
	const TankWheelLayout_t* pWheelLayout)
{
	if (!pTank)
		return;

	Vector vecOrigin = pTank->GetAbsOrigin();
	QAngle angAngles = pTank->GetAbsAngles();
	Vector vecCenter = pTank->WorldSpaceCenter();

	ExplosionCreate(vecCenter, vec3_angle, pTank, (int)cfg.flExplosionDamage, cfg.flExplosionRadius, 0, 0.0f);

	// 1. Optional ground scorch decal prop
	if (cfg.pszScorchModel && cfg.pszScorchModel[0] != '\0')
	{
		CBaseEntity* pScorch = CreateEntityByName("prop_dynamic_override");
		if (pScorch)
		{
			pScorch->SetAbsOrigin(vecOrigin + Vector(0, 0, 1.0f));
			pScorch->SetAbsAngles(QAngle(0.0f, angAngles.y, 0.0f));
			pScorch->SetModelName(AllocPooledString(cfg.pszScorchModel));
			pScorch->KeyValue("solid", "0");
			pScorch->Spawn();
		}
	}

	// 2. Main destroyed/crashed chassis physics husk
	const char* pszChassis = (cfg.pszChassisModel && cfg.pszChassisModel[0] != '\0') ? cfg.pszChassisModel : STRING(pTank->GetModelName());
	if (pszChassis && pszChassis[0] != '\0')
	{
		CPhysicsProp* pWreck = assert_cast<CPhysicsProp*>(CreateEntityByName("prop_physics"));
		if (pWreck)
		{
			pWreck->SetAbsOrigin(vecOrigin);
			pWreck->SetAbsAngles(angAngles);
			pWreck->SetAbsVelocity(vecInheritVel);
			pWreck->SetModelName(AllocPooledString(pszChassis));
			pWreck->SetModel(pszChassis);
			pWreck->m_nSkin = nSkin;
			pWreck->m_nBody = nBody;
			pWreck->Spawn();
			pWreck->Ignite(35.0f, false);
		}
	}

	// 3. Upward-ejected spinning turret (tanks & IFVs)
	if (cfg.pszTurretModel && cfg.pszTurretModel[0] != '\0')
	{
		CPhysicsProp* pTurret = assert_cast<CPhysicsProp*>(CreateEntityByName("prop_physics"));
		if (pTurret)
		{
			pTurret->SetAbsOrigin(vecOrigin + Vector(0.0f, 0.0f, cfg.flTurretUpOffset));
			pTurret->SetAbsAngles(angAngles);
			pTurret->SetModelName(AllocPooledString(cfg.pszTurretModel));
			pTurret->SetModel(cfg.pszTurretModel);
			pTurret->m_nSkin = nSkin;
			pTurret->Spawn();
			pTurret->Ignite(25.0f, false);

			IPhysicsObject* pTurretPhys = pTurret->VPhysicsGetObject();
			if (pTurretPhys)
			{
				pTurretPhys->EnableMotion(true);
				Vector vecPopVel(
					random->RandomFloat(-140.0f, 140.0f),
					random->RandomFloat(-140.0f, 140.0f),
					random->RandomFloat(360.0f, 540.0f));
				vecPopVel += vecInheritVel;
				AngularImpulse angSpin = RandomAngularImpulse(-220.0f, 220.0f);
				pTurretPhys->SetVelocity(&vecPopVel, &angSpin);
			}
		}
	}

	// 4. Detached flying wheels (e.g. Humvee)
	if (cfg.pszWheelModel && cfg.pszWheelModel[0] != '\0' && pWheelLayout)
	{
		Vector vecFwd, vecRight, vecUp;
		pTank->GetVectors(&vecFwd, &vecRight, &vecUp);

		for (int i = 0; i < 4; i++)
		{
			CPhysicsProp* pWheelDebris = assert_cast<CPhysicsProp*>(CreateEntityByName("prop_physics"));
			if (!pWheelDebris)
				continue;

			Vector vecWPos = vecOrigin
				+ vecFwd * pWheelLayout->vecOffsets[i].x
				+ vecRight * pWheelLayout->vecOffsets[i].y
				+ vecUp * pWheelLayout->vecOffsets[i].z;

			pWheelDebris->SetAbsOrigin(vecWPos);
			pWheelDebris->SetAbsAngles(angAngles);
			pWheelDebris->SetModelName(AllocPooledString(cfg.pszWheelModel));
			pWheelDebris->SetModel(cfg.pszWheelModel);
			pWheelDebris->SetCollisionGroup(COLLISION_GROUP_DEBRIS);
			pWheelDebris->Spawn();

			IPhysicsObject* pWPhys = pWheelDebris->VPhysicsGetObject();
			if (pWPhys)
			{
				pWPhys->EnableMotion(true);
				float flSide = (pWheelLayout->vecOffsets[i].y >= 0.0f) ? 1.0f : -1.0f;
				Vector vecFlyVel = vecRight * (flSide * random->RandomFloat(160.0f, 320.0f))
					+ vecUp * random->RandomFloat(180.0f, 360.0f)
					+ vecInheritVel;
				AngularImpulse angSpin = RandomAngularImpulse(-300.0f, 300.0f);
				pWPhys->SetVelocity(&vecFlyVel, &angSpin);
			}
		}
	}
}

//=============================================================================
// CTankFourWheelServerVehicle - Shared Vehicle Server Interface
//=============================================================================
void CTankFourWheelServerVehicle::GetVehicleViewPosition(int nRole, Vector* pOrigin, QAngle* pAngles, float* pFOV)
{
	Assert(nRole == VEHICLE_ROLE_DRIVER);

	CBaseEntity* pDriver = GetPassenger(nRole);
	CTankDriveableBase* pTank = assert_cast<CTankDriveableBase*>(m_pVehicle);
	if (!pTank || !pDriver || !pDriver->IsPlayer())
	{
		BaseClass::GetVehicleViewPosition(nRole, pOrigin, pAngles, pFOV);
		return;
	}

	CBasePlayer* pPlayer = ToBasePlayer(pDriver);

	if (pOrigin)
	{
		*pOrigin = pTank->EyePosition();
	}

	if (pAngles)
	{
		*pAngles = pPlayer->EyeAngles();
	}

	if (pFOV)
	{
		*pFOV = 82.0f;
	}
}

bool CTankFourWheelServerVehicle::GetPassengerExitPoint(int nRole, Vector* pExitPoint, QAngle* pAngles)
{
	Assert(nRole == VEHICLE_ROLE_DRIVER);

	CTankDriveableBase* pTank = assert_cast<CTankDriveableBase*>(m_pVehicle);
	if (!pTank)
		return BaseClass::GetPassengerExitPoint(nRole, pExitPoint, pAngles);

	Vector vecForward, vecRight, vecUp;
	pTank->GetVectors(&vecForward, &vecRight, &vecUp);

	Vector vecOrigin = pTank->GetAbsOrigin();
	Vector vecCenter = pTank->WorldSpaceCenter();
	float flSideDist = pTank->GetExitSideOffset();
	float flRearDist = pTank->GetExitRearOffset();
	float flFwdDist = pTank->GetExitFrontOffset();

	struct ExitCandidate_t
	{
		Vector offset;
	};

	const ExitCandidate_t candidates[] =
	{
		{ -vecRight * flSideDist + Vector(0, 0, 24.0f) },
		{  vecRight * flSideDist + Vector(0, 0, 24.0f) },
		{ -vecForward * flRearDist + Vector(0, 0, 24.0f) },
		{  vecForward * flFwdDist + Vector(0, 0, 24.0f) },
		{ -vecRight * flSideDist - vecForward * 70.0f + Vector(0, 0, 36.0f) },
		{  vecRight * flSideDist - vecForward * 70.0f + Vector(0, 0, 36.0f) },
	};

	float flForwardYaw = UTIL_VecToYaw(vecForward);
	CTraceFilterTank filter(pTank, COLLISION_GROUP_NONE);

	trace_t tr;
	for (int i = 0; i < ARRAYSIZE(candidates); i++)
	{
		Vector vecTest = vecOrigin + candidates[i].offset;

		UTIL_TraceHull(vecCenter + Vector(0, 0, 48.0f), vecTest, VEC_HULL_MIN, VEC_HULL_MAX, MASK_PLAYERSOLID, &filter, &tr);
		if (tr.fraction < 1.0f || tr.startsolid)
			continue;

		UTIL_TraceHull(vecTest + Vector(0, 0, 16.0f), vecTest - Vector(0, 0, 72.0f), VEC_HULL_MIN, VEC_HULL_MAX, MASK_PLAYERSOLID, &filter, &tr);
		if (tr.startsolid)
			continue;

		Vector vecFinal = tr.endpos;
		UTIL_TraceHull(vecFinal, vecFinal, VEC_HULL_MIN, VEC_HULL_MAX, MASK_PLAYERSOLID, &filter, &tr);
		if (!tr.startsolid)
		{
			if (pExitPoint)
				*pExitPoint = vecFinal;
			if (pAngles)
				*pAngles = QAngle(0.0f, flForwardYaw, 0.0f);
			return true;
		}
	}

	Vector vecWorldMins, vecWorldMaxs;
	pTank->CollisionProp()->WorldSpaceAABB(&vecWorldMins, &vecWorldMaxs);
	Vector vecTop((vecWorldMins.x + vecWorldMaxs.x) * 0.5f, (vecWorldMins.y + vecWorldMaxs.y) * 0.5f, vecWorldMaxs.z + 56.0f);
	UTIL_TraceHull(vecTop, vecTop, VEC_HULL_MIN, VEC_HULL_MAX, MASK_PLAYERSOLID, &filter, &tr);
	if (!tr.startsolid)
	{
		if (pExitPoint)
			*pExitPoint = vecTop;
		if (pAngles)
			*pAngles = QAngle(0.0f, flForwardYaw, 0.0f);
		return true;
	}

	return false;
}

void CTankFourWheelServerVehicle::NPC_AimPrimaryWeapon(Vector vecTarget)
{
	CTankDriveableBase* pTank = assert_cast<CTankDriveableBase*>(m_pVehicle);
	if (pTank)
	{
		pTank->AimTurretAtWorldPos(vecTarget, gpGlobals->frametime);
	}
}

bool CTankFourWheelServerVehicle::NPC_HasSecondaryWeapon(void)
{
	CTankDriveableBase* pTank = assert_cast<CTankDriveableBase*>(m_pVehicle);
	return pTank && (pTank->GetSecondaryWeaponMode() != TANK_SEC_NONE);
}

void CTankFourWheelServerVehicle::NPC_AimSecondaryWeapon(Vector vecTarget)
{
	CTankDriveableBase* pTank = assert_cast<CTankDriveableBase*>(m_pVehicle);
	if (pTank)
	{
		pTank->AimTurretAtWorldPos(vecTarget, gpGlobals->frametime);
	}
}

void CTankFourWheelServerVehicle::Weapon_PrimaryRanges(float* flMinRange, float* flMaxRange)
{
	CTankDriveableBase* pTank = assert_cast<CTankDriveableBase*>(m_pVehicle);
	if (pTank && pTank->GetPrimaryWeaponMode() != TANK_PRI_CANNON)
	{
		*flMinRange = 0.0f;
		*flMaxRange = 4500.0f;
	}
	else
	{
		*flMinRange = 180.0f;
		*flMaxRange = 6000.0f;
	}
}

void CTankFourWheelServerVehicle::Weapon_SecondaryRanges(float* flMinRange, float* flMaxRange)
{
	*flMinRange = 0.0f;
	*flMaxRange = 3600.0f;
}

float CTankFourWheelServerVehicle::Weapon_PrimaryCanFireAt(void)
{
	CTankDriveableBase* pTank = assert_cast<CTankDriveableBase*>(m_pVehicle);
	return pTank ? pTank->GetPrimaryNextFireTime() : gpGlobals->curtime;
}

float CTankFourWheelServerVehicle::Weapon_SecondaryCanFireAt(void)
{
	CTankDriveableBase* pTank = assert_cast<CTankDriveableBase*>(m_pVehicle);
	return pTank ? pTank->GetSecondaryNextFireTime() : gpGlobals->curtime;
}

//=============================================================================
// CTankDriveableBase - Shared Drivable Armored Vehicle Base
//=============================================================================
IMPLEMENT_SERVERCLASS_ST(CTankDriveableBase, DT_TankDriveableBase)
SendPropFloat(SENDINFO(m_flTurretYaw), 0, SPROP_NOSCALE),
SendPropFloat(SENDINFO(m_flTurretPitch), 0, SPROP_NOSCALE),
SendPropFloat(SENDINFO(m_flLeftTrackSpeed), 0, SPROP_NOSCALE),
SendPropFloat(SENDINFO(m_flRightTrackSpeed), 0, SPROP_NOSCALE),
SendPropTime(SENDINFO(m_flNextCannonTime)),
SendPropFloat(SENDINFO(m_flCannonReloadDuration), 0, SPROP_NOSCALE),
SendPropBool(SENDINFO(m_bCannonReady)),
SendPropTime(SENDINFO(m_flNextSecondaryTime)),
SendPropFloat(SENDINFO(m_flSecondaryReloadDuration), 0, SPROP_NOSCALE),
SendPropBool(SENDINFO(m_bSecondaryReady)),
SendPropInt(SENDINFO(m_iSecondaryModeNet), 4, SPROP_UNSIGNED),
END_SEND_TABLE();

BEGIN_DATADESC(CTankDriveableBase)
DEFINE_FIELD(m_nCannonMuzzleAttachment, FIELD_INTEGER),
DEFINE_FIELD(m_nCoaxMuzzleAttachment, FIELD_INTEGER),
DEFINE_FIELD(m_nRoofMuzzleAttachment, FIELD_INTEGER),
DEFINE_FIELD(m_nMissileMuzzleAttachment, FIELD_INTEGER),
DEFINE_FIELD(m_nDriverEyesAttachment, FIELD_INTEGER),
DEFINE_FIELD(m_nSecondaryEyesAttachment, FIELD_INTEGER),
DEFINE_ARRAY(m_nSusLeftAttachment, FIELD_INTEGER, TANK_MAX_SUSPENSION),
DEFINE_ARRAY(m_nSusRightAttachment, FIELD_INTEGER, TANK_MAX_SUSPENSION),

DEFINE_FIELD(m_nPoseCannonYaw, FIELD_INTEGER),
DEFINE_FIELD(m_nPoseCannonPitch, FIELD_INTEGER),
DEFINE_FIELD(m_nPoseMGYaw, FIELD_INTEGER),
DEFINE_FIELD(m_nPoseMGPitch, FIELD_INTEGER),
DEFINE_FIELD(m_nPoseSpinWheelsLeft, FIELD_INTEGER),
DEFINE_FIELD(m_nPoseSpinWheelsRight, FIELD_INTEGER),
DEFINE_ARRAY(m_nPoseSusLeft, FIELD_INTEGER, TANK_MAX_SUSPENSION),
DEFINE_ARRAY(m_nPoseSusRight, FIELD_INTEGER, TANK_MAX_SUSPENSION),
DEFINE_ARRAY(m_flLeftSusMin, FIELD_FLOAT, TANK_MAX_SUSPENSION),
DEFINE_ARRAY(m_flLeftSusMax, FIELD_FLOAT, TANK_MAX_SUSPENSION),
DEFINE_ARRAY(m_flRightSusMin, FIELD_FLOAT, TANK_MAX_SUSPENSION),
DEFINE_ARRAY(m_flRightSusMax, FIELD_FLOAT, TANK_MAX_SUSPENSION),

DEFINE_FIELD(m_flTurretYaw, FIELD_FLOAT),
DEFINE_FIELD(m_flTurretPitch, FIELD_FLOAT),
DEFINE_FIELD(m_flMGYaw, FIELD_FLOAT),
DEFINE_FIELD(m_flMGPitch, FIELD_FLOAT),
DEFINE_FIELD(m_flLeftWheelSpin, FIELD_FLOAT),
DEFINE_FIELD(m_flRightWheelSpin, FIELD_FLOAT),
DEFINE_FIELD(m_flSteerWheelAngle, FIELD_FLOAT),
DEFINE_FIELD(m_flLeftTrackSpeed, FIELD_FLOAT),
DEFINE_FIELD(m_flRightTrackSpeed, FIELD_FLOAT),
DEFINE_ARRAY(m_flLeftSus, FIELD_FLOAT, TANK_MAX_SUSPENSION),
DEFINE_ARRAY(m_flRightSus, FIELD_FLOAT, TANK_MAX_SUSPENSION),

DEFINE_FIELD(m_hTurretProxy, FIELD_EHANDLE),
DEFINE_FIELD(m_hBarrelProxy, FIELD_EHANDLE),
DEFINE_ARRAY(m_hWheelProps, FIELD_EHANDLE, 4),
DEFINE_FIELD(m_hLastBlastInflictor, FIELD_EHANDLE),
DEFINE_FIELD(m_flLastBlastTime, FIELD_TIME),

DEFINE_FIELD(m_flNextCannonTime, FIELD_TIME),
DEFINE_FIELD(m_flCannonReloadDuration, FIELD_FLOAT),
DEFINE_FIELD(m_bCannonReady, FIELD_BOOLEAN),
DEFINE_FIELD(m_flNextSecondaryTime, FIELD_TIME),
DEFINE_FIELD(m_flSecondaryReloadDuration, FIELD_FLOAT),
DEFINE_FIELD(m_bSecondaryReady, FIELD_BOOLEAN),
DEFINE_FIELD(m_iSecondaryModeNet, FIELD_INTEGER),
DEFINE_FIELD(m_flDangerSoundTime, FIELD_TIME),
DEFINE_FIELD(m_nAmmoTypeMG, FIELD_INTEGER),

DEFINE_FIELD(m_bHasStandardWheelAttachments, FIELD_BOOLEAN),
DEFINE_FIELD(m_bDummyWheelsDisabled, FIELD_BOOLEAN),
DEFINE_FIELD(m_bTankEngineOn, FIELD_BOOLEAN),
DEFINE_FIELD(m_bInitialHandbrake, FIELD_BOOLEAN),
DEFINE_FIELD(m_flCurrentThrottleInput, FIELD_FLOAT),
DEFINE_FIELD(m_flCurrentTurnInput, FIELD_FLOAT),
DEFINE_FIELD(m_flLastTrackedThinkTime, FIELD_TIME),
DEFINE_FIELD(m_flBoostFuel, FIELD_FLOAT),
DEFINE_FIELD(m_bWasBoosting, FIELD_BOOLEAN),

DEFINE_FIELD(m_nSmokeTrailCount, FIELD_INTEGER),
DEFINE_FIELD(m_flDyingExplosionTime, FIELD_TIME),
DEFINE_FIELD(m_nDyingExplosionsLeft, FIELD_INTEGER),

DEFINE_KEYFIELD(m_bDrivable, FIELD_BOOLEAN, "Drivable"),
DEFINE_KEYFIELD(m_bSwapToNPCOnExit, FIELD_BOOLEAN, "SwapToNPCOnExit"),
DEFINE_FIELD(m_bPendingExitToNPC, FIELD_BOOLEAN),
DEFINE_FIELD(m_flPendingExitSwapTime, FIELD_TIME),
DEFINE_FIELD(m_iszOriginalNPCName, FIELD_STRING),
DEFINE_FIELD(m_iszSquadName, FIELD_STRING),
DEFINE_KEYFIELD(m_iSavedRelationshipClass, FIELD_INTEGER, "FactionClass"),
DEFINE_FIELD(m_bSavedFriendlyToPlayer, FIELD_BOOLEAN),

DEFINE_INPUTFUNC(FIELD_VOID, "Destroy", InputDestroy),
DEFINE_INPUTFUNC(FIELD_STRING, "FireCannonAt", InputFireCannonAt),
DEFINE_INPUTFUNC(FIELD_VOID, "SwapToNPC", InputSwapToNPC),

DEFINE_OUTPUT(m_OnDeath, "OnDeath"),
DEFINE_OUTPUT(m_OnFiredCannon, "OnFiredCannon"),
DEFINE_OUTPUT(m_OnFiredMG, "OnFiredMG"),
DEFINE_OUTPUT(m_OnDamaged, "OnDamaged"),
DEFINE_OUTPUT(m_OnDamagedByPlayer, "OnDamagedByPlayer"),
END_DATADESC()

CTankDriveableBase::CTankDriveableBase()
{
	m_nCannonMuzzleAttachment = -1;
	m_nCoaxMuzzleAttachment = -1;
	m_nRoofMuzzleAttachment = -1;
	m_nMissileMuzzleAttachment = -1;
	m_nDriverEyesAttachment = -1;
	m_nSecondaryEyesAttachment = -1;
	for (int i = 0; i < TANK_MAX_SUSPENSION; i++)
	{
		m_nSusLeftAttachment[i] = -1;
		m_nSusRightAttachment[i] = -1;
		m_nPoseSusLeft[i] = -1;
		m_nPoseSusRight[i] = -1;
		m_flLeftSusMin[i] = -5.0f;
		m_flLeftSusMax[i] = 5.0f;
		m_flRightSusMin[i] = -5.0f;
		m_flRightSusMax[i] = 5.0f;
		m_flLeftSus[i] = 0.0f;
		m_flRightSus[i] = 0.0f;
	}

	m_nPoseCannonYaw = -1;
	m_nPoseCannonPitch = -1;
	m_nPoseMGYaw = -1;
	m_nPoseMGPitch = -1;
	m_nPoseSpinWheelsLeft = -1;
	m_nPoseSpinWheelsRight = -1;

	m_flTurretYaw = 0.0f;
	m_flTurretPitch = 0.0f;
	m_flMGYaw = 0.0f;
	m_flMGPitch = 0.0f;
	m_flLeftWheelSpin = 0.0f;
	m_flRightWheelSpin = 0.0f;
	m_flSteerWheelAngle = 0.0f;
	m_flLeftTrackSpeed = 0.0f;
	m_flRightTrackSpeed = 0.0f;
	m_flLastBlastTime = -1.0f;

	m_flNextCannonTime = 0.0f;
	m_flCannonReloadDuration = 3.5f;
	m_bCannonReady = true;
	m_flNextSecondaryTime = 0.0f;
	m_flSecondaryReloadDuration = 0.1f;
	m_bSecondaryReady = true;
	m_iSecondaryModeNet = TANK_SEC_MG;
	m_flDangerSoundTime = 0.0f;
	m_nAmmoTypeMG = -1;

	m_bHasStandardWheelAttachments = false;
	m_bDummyWheelsDisabled = false;
	m_bTankEngineOn = false;
	m_bInitialHandbrake = false;
	m_flCurrentThrottleInput = 0.0f;
	m_flCurrentTurnInput = 0.0f;
	m_flLastTrackedThinkTime = 0.0f;
	m_flBoostFuel = 1.0f;
	m_bWasBoosting = false;

	m_nSmokeTrailCount = 0;
	m_flDyingExplosionTime = 0.0f;
	m_nDyingExplosionsLeft = 0;

	m_bDrivable = true;
	m_bSwapToNPCOnExit = false;
	m_bPendingExitToNPC = false;
	m_flPendingExitSwapTime = 0.0f;
	m_iszOriginalNPCName = NULL_STRING;
	m_iszSquadName = NULL_STRING;
	m_iSavedRelationshipClass = CLASS_COMBINE;
	m_bSavedFriendlyToPlayer = true;
}

void CTankDriveableBase::GetWreckageConfig(TankWreckageConfig_t& cfg) const
{
	cfg.pszChassisModel = STRING(GetModelName());
	cfg.pszTurretModel = NULL;
	cfg.pszScorchModel = TANK_DEFAULT_SCORCH_MODEL;
	cfg.pszWheelModel = NULL;
	cfg.flTurretUpOffset = 68.0f;
	cfg.flExplosionDamage = 300.0f;
	cfg.flExplosionRadius = 300.0f;
}

void CTankDriveableBase::Precache(void)
{
	if (GetModelName() == NULL_STRING || STRING(GetModelName())[0] == '\0')
	{
		SetModelName(AllocPooledString(GetDefaultModelName()));
	}
	if (m_vehicleScript == NULL_STRING || STRING(m_vehicleScript)[0] == '\0')
	{
		m_vehicleScript = AllocPooledString(GetDefaultVehicleScript());
	}

	BaseClass::Precache();

	PrecacheModel(STRING(GetModelName()));
	PrecacheModel(GetDefaultModelName());
	for (int i = 0; i < ARRAYSIZE(s_pTankChunkModels); i++)
	{
		PrecacheModel(s_pTankChunkModels[i]);
	}

	TankWreckageConfig_t wreckCfg;
	GetWreckageConfig(wreckCfg);
	if (wreckCfg.pszChassisModel && wreckCfg.pszChassisModel[0] != '\0')
		PrecacheModel(wreckCfg.pszChassisModel);
	if (wreckCfg.pszTurretModel && wreckCfg.pszTurretModel[0] != '\0')
		PrecacheModel(wreckCfg.pszTurretModel);
	if (wreckCfg.pszScorchModel && wreckCfg.pszScorchModel[0] != '\0')
		PrecacheModel(wreckCfg.pszScorchModel);
	if (wreckCfg.pszWheelModel && wreckCfg.pszWheelModel[0] != '\0')
		PrecacheModel(wreckCfg.pszWheelModel);

	TankWheelLayout_t wheelLayout;
	if (GetWheelLayout(wheelLayout) && wheelLayout.pszWheelModel && wheelLayout.pszWheelModel[0] != '\0')
	{
		PrecacheModel(wheelLayout.pszWheelModel);
		UTIL_PrecacheOther("tank_wheel_prop");
	}

	UTIL_PrecacheOther("tank_shell");
	UTIL_PrecacheOther("t72_shell");
	UTIL_PrecacheOther("tank_atgm_missile");
	UTIL_PrecacheOther("tank_collision_proxy");
	UTIL_PrecacheOther("tank_sub_collision_proxy");
	{
		static bool s_bPrecachingPairedNPC = false;
		if (!s_bPrecachingPairedNPC)
		{
			s_bPrecachingPairedNPC = true;
			UTIL_PrecacheOther(GetPairedNPCClassname());
			s_bPrecachingPairedNPC = false;
		}
	}

	PrecacheScriptSound(GetPrimaryFireSound());
	PrecacheScriptSound(GetSecondaryFireSound());
	PrecacheScriptSound(GetPrimaryReloadSound());
	PrecacheScriptSound(GetPrimaryImpactSound());
	PrecacheScriptSound(GetEngineStartSound());
	PrecacheScriptSound(GetEngineIdleSound());
	PrecacheScriptSound(GetEngineMoveSound());
	PrecacheScriptSound(GetEngineSlowdownSound());
	PrecacheScriptSound(GetEngineStopSound());
}

bool CTankDriveableBase::CreateVPhysics(void)
{
	if (m_bHasStandardWheelAttachments)
	{
		return BaseClass::CreateVPhysics();
	}

	// Bypass CPropVehicle::CreateVPhysics -> m_VehiclePhysics.Initialize so no dummy
	// Havok wheel rigid bodies or IVP_Car_System vehicle controller are created.
	SetSolid(SOLID_VPHYSICS);
	SetMoveType(MOVETYPE_VPHYSICS);

	IPhysicsObject* pPhys = VPhysicsInitNormal(SOLID_VPHYSICS, 0, false);
	if (!pPhys)
	{
		SetSolid(SOLID_BBOX);
		UTIL_SetSize(this, Vector(-64.0f, -64.0f, 0.0f), Vector(64.0f, 64.0f, 112.0f));
		pPhys = VPhysicsInitNormal(SOLID_BBOX, FSOLID_NOT_STANDABLE, false);
	}

	if (pPhys)
	{
		if (pPhys->GetMass() < 500.0f)
		{
			pPhys->SetMass((GetMobilityMode() == TANK_MOBILITY_WHEELED_4X4) ? 3200.0f : 15000.0f);
		}
		PhysSetGameFlags(pPhys, FVPHYSICS_NO_PLAYER_PICKUP);

		float flLinearDamping = 0.25f;
		float flAngularDamping = 3.5f;
		pPhys->SetDamping(&flLinearDamping, &flAngularDamping);
		pPhys->EnableGravity(true);
		pPhys->EnableMotion(true);
	}

	m_bDummyWheelsDisabled = true;
	return (pPhys != NULL);
}

void CTankDriveableBase::ResolveTankSpawnGrounding(void)
{
	IPhysicsObject* pPhys = VPhysicsGetObject();
	Vector vecLocalMins, vecLocalMaxs;
	if (pPhys && pPhys->GetCollide())
	{
		physcollision->CollideGetAABB(&vecLocalMins, &vecLocalMaxs, pPhys->GetCollide(), vec3_origin, GetAbsAngles());
	}
	else
	{
		vecLocalMins = CollisionProp()->OBBMins();
		vecLocalMaxs = CollisionProp()->OBBMaxs();
	}

	Vector vecCurOrigin = GetAbsOrigin();
	CTraceFilterTank filter(this, COLLISION_GROUP_NONE);

	static const float s_flLiftHeights[] = { 96.0f, 48.0f, 24.0f };
	trace_t tr;
	bool bFoundValid = false;

	for (int i = 0; i < ARRAYSIZE(s_flLiftHeights); i++)
	{
		Vector vecStart = vecCurOrigin + Vector(0.0f, 0.0f, s_flLiftHeights[i]);
		Vector vecEnd = vecCurOrigin - Vector(0.0f, 0.0f, 96.0f);
		UTIL_TraceHull(vecStart, vecEnd, vecLocalMins, vecLocalMaxs, MASK_SOLID_BRUSHONLY, &filter, &tr);
		if (!tr.startsolid)
		{
			bFoundValid = true;
			break;
		}
	}

	if (bFoundValid && tr.fraction < 1.0f)
	{
		float flDeltaZ = tr.endpos.z - vecCurOrigin.z;
		if (flDeltaZ > 0.1f || (flDeltaZ <= 0.1f && flDeltaZ >= -48.0f))
		{
			Vector vecGrounded = tr.endpos + Vector(0.0f, 0.0f, 0.5f);
			Teleport(&vecGrounded, NULL, &vec3_origin);
			if (pPhys)
			{
				pPhys->SetPosition(vecGrounded, GetAbsAngles(), true);
				pPhys->SetVelocity(&vec3_origin, &vec3_origin);
			}
		}
	}
	else if (!bFoundValid && vecLocalMins.z < -1.0f)
	{
		Vector vecLifted = vecCurOrigin + Vector(0.0f, 0.0f, -vecLocalMins.z + 0.5f);
		Teleport(&vecLifted, NULL, &vec3_origin);
		if (pPhys)
		{
			pPhys->SetPosition(vecLifted, GetAbsAngles(), true);
			pPhys->SetVelocity(&vec3_origin, &vec3_origin);
		}
	}
}

void CTankDriveableBase::Spawn(void)
{
	if (GetModelName() == NULL_STRING || STRING(GetModelName())[0] == '\0')
	{
		SetModelName(AllocPooledString(GetDefaultModelName()));
	}
	if (m_vehicleScript == NULL_STRING || STRING(m_vehicleScript)[0] == '\0')
	{
		m_vehicleScript = AllocPooledString(GetDefaultVehicleScript());
	}

	Precache();
	SetModel(STRING(GetModelName()));

	m_bHasStandardWheelAttachments =
		(LookupAttachment("wheel_fl") > 0) &&
		(LookupAttachment("wheel_fr") > 0) &&
		(LookupAttachment("wheel_rl") > 0) &&
		(LookupAttachment("wheel_rr") > 0);

	if (m_bHasStandardWheelAttachments)
	{
		SetVehicleType(VEHICLE_TYPE_CAR_WHEELS);
		BaseClass::Spawn();

		if (GetModelIndex() <= 0)
		{
			SetModel(STRING(GetModelName()));
		}
		if (!VPhysicsGetObject())
		{
			CreateVPhysics();
		}
	}
	else
	{
		if (m_pServerVehicle == NULL)
		{
			CreateServerVehicle();
		}

		SetVehicleType(VEHICLE_TYPE_CAR_RAYCAST);
		CBaseProp::Spawn();

		if (GetModelIndex() <= 0)
		{
			SetModel(STRING(GetModelName()));
		}

		// CBaseProp::Spawn() sets MOVETYPE_NONE; replace with dynamic SOLID_VPHYSICS hull
		// without calling CPropVehicle::Spawn() -> m_VehiclePhysics.Initialize().
		VPhysicsDestroyObject();
		CreateVPhysics();

		SetCollisionGroup(COLLISION_GROUP_VEHICLE);

		if (m_pServerVehicle)
		{
			m_pServerVehicle->Initialize(STRING(m_vehicleScript));
		}

		m_nHasBoost = 1;
		m_nBoostTimeLeft = 100;
		m_bDummyWheelsDisabled = true;
	}

	if (HasSpawnFlags(SF_TANK_VEH_NOT_DRIVABLE))
	{
		m_bDrivable = false;
	}
	if (HasSpawnFlags(SF_TANK_VEH_SWAP_ON_EXIT))
	{
		m_bSwapToNPCOnExit = true;
	}

	SetBlocksLOS(true);
	m_iHealth = m_iMaxHealth = GetMaxArmorHealth();
	m_takedamage = DAMAGE_YES;
	m_lifeState = LIFE_ALIVE;
	m_bHasGun = true;
	m_bUnableToFire = false;
	m_bTankEngineOn = false;

	m_flCannonReloadDuration = MAX(0.05f, GetPrimaryCooldown());
	m_bCannonReady = true;
	m_flNextCannonTime = gpGlobals->curtime;

	m_flSecondaryReloadDuration = MAX(0.05f, GetSecondaryCooldown());
	m_bSecondaryReady = true;
	m_flNextSecondaryTime = gpGlobals->curtime;
	m_iSecondaryModeNet = (int)GetSecondaryWeaponMode();

	m_nAmmoTypeMG = GetAmmoDef()->Index("AR2");
	m_flLastTrackedThinkTime = gpGlobals->curtime;

	int iIdleSeq = SelectWeightedSequence(ACT_IDLE);
	if (iIdleSeq > ACTIVITY_NOT_AVAILABLE)
	{
		SetCycle(0.0f);
		ResetSequence(iIdleSeq);
	}

	InitAttachmentsAndPoseParams();

	if (!m_bHasStandardWheelAttachments)
	{
		ResolveTankSpawnGrounding();
	}

	AimTurretPoseImmediate(m_flTurretYaw, m_flTurretPitch, m_flMGYaw, m_flMGPitch);
	EnsureCollisionProxiesAndWheels();
	UpdateCollisionProxiesAndWheels(0.0f);

	if (g_pGameRules && g_pGameRules->GetAutoAimMode() == AUTOAIM_ON_CONSOLE)
	{
		AddFlag(FL_AIMTARGET);
	}

	SetNextThink(gpGlobals->curtime);
}

void CTankDriveableBase::Activate(void)
{
	if (m_bDummyWheelsDisabled)
	{
		CBaseProp::Activate();
	}
	else
	{
		BaseClass::Activate();
		if (!m_bHasStandardWheelAttachments)
		{
			DisableDummyPhysicsWheels();
		}
	}

	InitAttachmentsAndPoseParams();
	EnsureCollisionProxiesAndWheels();
	UpdateCollisionProxiesAndWheels(0.0f);
}

void CTankDriveableBase::OnRestore(void)
{
	if (m_bDummyWheelsDisabled)
	{
		CBaseProp::OnRestore();
	}
	else
	{
		BaseClass::OnRestore();
		if (!m_bHasStandardWheelAttachments)
		{
			DisableDummyPhysicsWheels();
		}
	}

	IServerVehicle* pServerVehicle = GetServerVehicle();
	if (pServerVehicle)
	{
		pServerVehicle->RestorePassengerInfo();
	}

	InitAttachmentsAndPoseParams();
	m_nAmmoTypeMG = GetAmmoDef()->Index("AR2");

	EnsureCollisionProxiesAndWheels();
	UpdateCollisionProxiesAndWheels(0.0f);
}

void CTankDriveableBase::UpdateOnRemove(void)
{
	DestroyCollisionProxiesAndWheels();
	BaseClass::UpdateOnRemove();
}

void CTankDriveableBase::CreateServerVehicle(void)
{
	m_pServerVehicle = new CTankFourWheelServerVehicle();
	m_pServerVehicle->SetVehicle(this);
}

void CTankDriveableBase::GetVectors(Vector* pForward, Vector* pRight, Vector* pUp) const
{
	TankComputeVectors(EntityToWorldTransform(), GetForwardAxis(), pForward, pRight, pUp);
}

void CTankDriveableBase::VehicleAngleVectors(const QAngle& angles, Vector* pForward, Vector* pRight, Vector* pUp)
{
	TankComputeAngleVectors(angles, GetForwardAxis(), pForward, pRight, pUp);
}

void CTankDriveableBase::InitAttachmentsAndPoseParams(void)
{
	const char* pszPrimary = GetCannonAttachmentName();
	const char* pszCoax = GetCoaxAttachmentName();
	const char* pszRoof = GetRoofAttachmentName();
	const char* pszMissile = GetSecondaryMissileAttachmentName();
	const char* pszEye = GetDriverEyeAttachmentName();
	const char* pszEye2 = GetSecondaryEyeAttachmentName();

	m_nCannonMuzzleAttachment = (pszPrimary && pszPrimary[0]) ? LookupAttachment(pszPrimary) : -1;
	m_nCoaxMuzzleAttachment = (pszCoax && pszCoax[0]) ? LookupAttachment(pszCoax) : -1;
	m_nRoofMuzzleAttachment = (pszRoof && pszRoof[0]) ? LookupAttachment(pszRoof) : -1;
	m_nMissileMuzzleAttachment = (pszMissile && pszMissile[0]) ? LookupAttachment(pszMissile) : -1;
	m_nDriverEyesAttachment = (pszEye && pszEye[0]) ? LookupAttachment(pszEye) : -1;
	m_nSecondaryEyesAttachment = (pszEye2 && pszEye2[0]) ? LookupAttachment(pszEye2) : -1;

	m_nPoseCannonYaw = LookupPoseParameter(GetCannonYawPoseName());
	m_nPoseCannonPitch = LookupPoseParameter(GetCannonPitchPoseName());

	const char* pszMGYaw = GetMGYawPoseName();
	const char* pszMGPitch = GetMGPitchPoseName();
	m_nPoseMGYaw = (pszMGYaw && pszMGYaw[0]) ? LookupPoseParameter(pszMGYaw) : -1;
	m_nPoseMGPitch = (pszMGPitch && pszMGPitch[0]) ? LookupPoseParameter(pszMGPitch) : -1;

	m_nPoseSpinWheelsLeft = LookupPoseParameter("spin_wheels_left");
	m_nPoseSpinWheelsRight = LookupPoseParameter("spin_wheels_right");

	int nSusCount = clamp(GetSuspensionCount(), 0, TANK_MAX_SUSPENSION);
	char szAttach[64];
	char szPose[64];
	for (int i = 0; i < nSusCount; i++)
	{
		Q_snprintf(szAttach, sizeof(szAttach), "sus_left_attach_%d", i + 1);
		m_nSusLeftAttachment[i] = LookupAttachment(szAttach);

		Q_snprintf(szAttach, sizeof(szAttach), "sus_right_attach_%d", i + 1);
		m_nSusRightAttachment[i] = LookupAttachment(szAttach);

		Q_snprintf(szPose, sizeof(szPose), "suspension_left_%d", i + 1);
		m_nPoseSusLeft[i] = LookupPoseParameter(szPose);
		if (m_nPoseSusLeft[i] < 0 || !GetPoseParameterRange(m_nPoseSusLeft[i], m_flLeftSusMin[i], m_flLeftSusMax[i]))
		{
			m_flLeftSusMin[i] = GetDefaultSuspensionMin();
			m_flLeftSusMax[i] = GetDefaultSuspensionMax();
		}
		m_flLeftSus[i] = clamp(m_flLeftSus[i], m_flLeftSusMin[i], m_flLeftSusMax[i]);

		Q_snprintf(szPose, sizeof(szPose), "suspension_right_%d", i + 1);
		m_nPoseSusRight[i] = LookupPoseParameter(szPose);
		if (m_nPoseSusRight[i] < 0 || !GetPoseParameterRange(m_nPoseSusRight[i], m_flRightSusMin[i], m_flRightSusMax[i]))
		{
			m_flRightSusMin[i] = GetDefaultSuspensionMin();
			m_flRightSusMax[i] = GetDefaultSuspensionMax();
		}
		m_flRightSus[i] = clamp(m_flRightSus[i], m_flRightSusMin[i], m_flRightSusMax[i]);
	}
}

void CTankDriveableBase::EnsureCollisionProxiesAndWheels(void)
{
	if (m_lifeState != LIFE_ALIVE)
		return;

	if (!m_hTurretProxy.Get())
	{
		Vector vecTMins = (GetPrimaryWeaponMode() == TANK_PRI_MG_ONLY) ? Vector(-24.0f, -24.0f, -14.0f) : Vector(-52.0f, -46.0f, -20.0f);
		Vector vecTMaxs = (GetPrimaryWeaponMode() == TANK_PRI_MG_ONLY) ? Vector(24.0f, 24.0f, 16.0f) : Vector(52.0f, 46.0f, 22.0f);
		m_hTurretProxy = CTankSubShadowProxy::Create(this, vecTMins, vecTMaxs);
	}

	if (HasBarrelShadowCollider() && !m_hBarrelProxy.Get())
	{
		m_hBarrelProxy = CTankSubShadowProxy::Create(this, Vector(-70.0f, -9.0f, -9.0f), Vector(70.0f, 9.0f, 9.0f));
	}

	if (VPhysicsGetObject())
	{
		if (m_hTurretProxy.Get() && m_hTurretProxy->VPhysicsGetObject())
			PhysDisableEntityCollisions(this, m_hTurretProxy.Get());
		if (m_hBarrelProxy.Get() && m_hBarrelProxy->VPhysicsGetObject())
			PhysDisableEntityCollisions(this, m_hBarrelProxy.Get());
	}
	if (m_hTurretProxy.Get() && m_hBarrelProxy.Get() &&
		m_hTurretProxy->VPhysicsGetObject() && m_hBarrelProxy->VPhysicsGetObject())
	{
		PhysDisableEntityCollisions(m_hTurretProxy.Get(), m_hBarrelProxy.Get());
	}

	TankWheelLayout_t wheelLayout;
	if (GetWheelLayout(wheelLayout) && wheelLayout.pszWheelModel && wheelLayout.pszWheelModel[0] != '\0')
	{
		for (int i = 0; i < 4; i++)
		{
			if (!m_hWheelProps[i].Get())
			{
				m_hWheelProps[i] = CTankWheelProp::Create(this, wheelLayout.pszWheelModel);
				if (m_hWheelProps[i].Get())
				{
					m_hWheelProps[i]->m_nSkin = m_nSkin;
				}
			}
		}
	}
}

void CTankDriveableBase::UpdateCollisionProxiesAndWheels(float flFrameTime)
{
	UpdateTankTurretAndBarrelProxies(
		this,
		GetTurretBoneName(),
		m_flTurretYaw,
		HasBarrelShadowCollider() ? m_nCannonMuzzleAttachment : -1,
		m_hTurretProxy.Get(),
		m_hBarrelProxy.Get(),
		flFrameTime);

	TankWheelLayout_t wheelLayout;
	if (GetWheelLayout(wheelLayout))
	{
		UpdateTankWheelProps(this, wheelLayout, m_hWheelProps, m_flSteerWheelAngle, m_flLeftWheelSpin);
	}
}

void CTankDriveableBase::DestroyCollisionProxiesAndWheels(void)
{
	if (m_hTurretProxy.Get())
	{
		UTIL_Remove(m_hTurretProxy.Get());
		m_hTurretProxy = NULL;
	}
	if (m_hBarrelProxy.Get())
	{
		UTIL_Remove(m_hBarrelProxy.Get());
		m_hBarrelProxy = NULL;
	}
	for (int i = 0; i < 4; i++)
	{
		if (m_hWheelProps[i].Get())
		{
			UTIL_Remove(m_hWheelProps[i].Get());
			m_hWheelProps[i] = NULL;
		}
	}
}

void CTankDriveableBase::DisableDummyPhysicsWheels(void)
{
	if (m_bDummyWheelsDisabled)
		return;

	Vector vecZero = vec3_origin;
	AngularImpulse angZero = vec3_origin;

	for (int i = 0; i < 4; i++)
	{
		IPhysicsObject* pWheel = m_VehiclePhysics.GetWheel(i);
		if (pWheel)
		{
			pWheel->SetVelocity(&vecZero, &angZero);
			pWheel->EnableCollisions(false);
			pWheel->EnableGravity(false);
			pWheel->EnableMotion(false);
		}
	}

	IPhysicsObject* pHullPhys = VPhysicsGetObject();
	if (pHullPhys)
	{
		float flLinearDamping = 0.25f;
		float flAngularDamping = 3.5f;
		pHullPhys->SetDamping(&flLinearDamping, &flAngularDamping);
		pHullPhys->Wake();
	}

	m_bDummyWheelsDisabled = true;
}

bool CTankDriveableBase::ShouldThink(void)
{
	if (m_bPendingExitToNPC || m_lifeState == LIFE_DYING || IsEngineOn())
		return true;

	if (GetDriver() != NULL || m_bEnterAnimOn || m_bExitAnimOn)
		return true;

	IPhysicsObject* pHullPhys = VPhysicsGetObject();
	if (pHullPhys && !pHullPhys->IsAsleep())
		return true;

	if (m_bDummyWheelsDisabled)
		return false;

	return BaseClass::ShouldThink();
}

void CTankDriveableBase::StartEngine(void)
{
	if (!m_bDummyWheelsDisabled)
	{
		BaseClass::StartEngine();
		return;
	}

	if (!m_bTankEngineOn)
	{
		m_bTankEngineOn = true;
		if (m_pServerVehicle)
		{
			m_pServerVehicle->SoundStart();
		}
	}
}

void CTankDriveableBase::StopEngine(void)
{
	if (!m_bDummyWheelsDisabled)
	{
		BaseClass::StopEngine();
		return;
	}

	if (m_bTankEngineOn)
	{
		m_bTankEngineOn = false;
		if (m_pServerVehicle)
		{
			m_pServerVehicle->SoundShutdown();
		}
	}
}

bool CTankDriveableBase::IsEngineOn(void)
{
	if (m_bDummyWheelsDisabled)
	{
		return m_bTankEngineOn;
	}
	return BaseClass::IsEngineOn();
}

bool CTankDriveableBase::IsOverturned(void)
{
	if (m_bDummyWheelsDisabled)
	{
		Vector vecUp;
		GetVectors(NULL, NULL, &vecUp);
		return (vecUp.z < 0.25f);
	}
	return BaseClass::IsOverturned();
}

void CTankDriveableBase::Use(CBaseEntity* pActivator, CBaseEntity* pCaller, USE_TYPE useType, float value)
{
	CBasePlayer* pPlayer = ToBasePlayer(pActivator);
	if (!pPlayer)
		return;

	if (!m_bDrivable || m_bLocked || m_lifeState != LIFE_ALIVE)
	{
		ResetUseKey(pPlayer);
		pPlayer->PlayUseDenySound();
		return;
	}

	BaseClass::Use(pActivator, pCaller, useType, value);
}

bool CTankDriveableBase::CanEnterVehicle(CBaseEntity* pEntity)
{
	if (!m_bDrivable || m_lifeState != LIFE_ALIVE)
		return false;

	return BaseClass::CanEnterVehicle(pEntity);
}

bool CTankDriveableBase::CanExitVehicle(CBaseEntity* pEntity)
{
	if (m_bEnterAnimOn || m_bExitAnimOn || m_bLocked)
		return false;

	return (m_nSpeed <= 30);
}

Class_T CTankDriveableBase::ClassifyPassenger(CBaseCombatCharacter* pPassenger, Class_T defaultClassification)
{
	if (pPassenger && pPassenger->IsPlayer())
		return CLASS_PLAYER;

	return (Class_T)m_iSavedRelationshipClass;
}

float CTankDriveableBase::PassengerDamageModifier(const CTakeDamageInfo& info)
{
	if (TakesSmallArmsDamage())
	{
		if (info.GetDamageType() & (DMG_SLASH | DMG_CLUB | DMG_BLAST))
			return 0.1f;

		return 0.35f;
	}

	if (info.GetDamageType() & (DMG_BULLET | DMG_BUCKSHOT | DMG_SLASH | DMG_CLUB | DMG_BLAST | DMG_BURN))
		return 0.0f;

	return 0.25f;
}

Vector CTankDriveableBase::EyePosition(void)
{
	if (m_nDriverEyesAttachment > 0)
	{
		Vector vecPos;
		QAngle angDummy;
		GetAttachment(m_nDriverEyesAttachment, vecPos, angDummy);
		return vecPos;
	}

	if (m_nSecondaryEyesAttachment > 0)
	{
		Vector vecPos;
		QAngle angDummy;
		GetAttachment(m_nSecondaryEyesAttachment, vecPos, angDummy);
		return vecPos;
	}

	Vector vecUp;
	GetVectors(NULL, NULL, &vecUp);

	const char* pszBone = GetTurretBoneName();
	if (pszBone && pszBone[0] != '\0')
	{
		int nTurretBone = LookupBone(pszBone);
		if (nTurretBone >= 0)
		{
			Vector vecTurretPos;
			QAngle angDummy;
			GetBonePosition(nTurretBone, vecTurretPos, angDummy);
			return vecTurretPos + vecUp * 60.0f;
		}
	}

	return GetAbsOrigin() + vecUp * GetEyeHeightOffset();
}

Vector CTankDriveableBase::BodyTarget(const Vector& posSrc, bool bNoisy)
{
	return WorldSpaceCenter();
}

bool CTankDriveableBase::ShouldAttractAutoAim(CBaseEntity* pAimingEnt)
{
	if (g_pGameRules && g_pGameRules->GetAutoAimMode() == AUTOAIM_ON_CONSOLE && pAimingEnt && pAimingEnt->IsPlayer() && GetDriver())
		return true;

	return BaseClass::ShouldAttractAutoAim(pAimingEnt);
}

void CTankDriveableBase::ExitVehicle(int nRole)
{
	BaseClass::ExitVehicle(nRole);

	if (m_bSwapToNPCOnExit && m_lifeState == LIFE_ALIVE)
	{
		m_bPendingExitToNPC = true;
		m_flPendingExitSwapTime = gpGlobals->curtime + 0.05f;
		SetNextThink(gpGlobals->curtime);
	}
}

void CTankDriveableBase::ConfigureFromNPC(CNPC_TankBase* pSourceNPC)
{
	if (!pSourceNPC)
		return;

	m_bDrivable = pSourceNPC->IsDrivable();
	m_bSwapToNPCOnExit = true;
	m_iszOriginalNPCName = pSourceNPC->GetEntityName();
	m_iszSquadName = MAKE_STRING(pSourceNPC->GetSquad() ? pSourceNPC->GetSquad()->GetName() : "");
	m_iSavedRelationshipClass = (int)pSourceNPC->GetFactionClass();
	m_bSavedFriendlyToPlayer = pSourceNPC->IsFriendlyToPlayer();

	m_nSkin = pSourceNPC->m_nSkin;
	m_nBody = pSourceNPC->m_nBody;

	m_iMaxHealth = pSourceNPC->GetMaxHealth() > 0 ? pSourceNPC->GetMaxHealth() : GetMaxArmorHealth();
	m_iHealth = clamp(pSourceNPC->GetHealth(), 1, m_iMaxHealth);

	AimTurretPoseImmediate(pSourceNPC->GetTurretYaw(), pSourceNPC->GetTurretPitch(),
		pSourceNPC->GetMGYaw(), pSourceNPC->GetMGPitch());
	UpdateCollisionProxiesAndWheels(0.0f);
}

CNPC_TankBase* CTankDriveableBase::SwapToAINPC(void)
{
	m_bPendingExitToNPC = false;

	if (m_lifeState != LIFE_ALIVE || GetDriver() != NULL)
		return NULL;

	CNPC_TankBase* pNPC = (CNPC_TankBase*)CreateEntityByName(GetPairedNPCClassname());
	if (!pNPC)
		return NULL;

	pNPC->SetAbsOrigin(GetAbsOrigin());
	QAngle angSpawn = GetAbsAngles();
	angSpawn.x = 0.0f;
	angSpawn.z = 0.0f;
	pNPC->SetAbsAngles(angSpawn);

	if (GetModelName() != NULL_STRING && STRING(GetModelName())[0] != '\0')
	{
		pNPC->SetModelName(GetModelName());
	}
	else
	{
		pNPC->SetModelName(AllocPooledString(pNPC->GetDefaultModelName()));
	}

	if (m_iszOriginalNPCName != NULL_STRING)
	{
		pNPC->SetName(m_iszOriginalNPCName);
	}
	else if (GetEntityName() != NULL_STRING)
	{
		pNPC->SetName(GetEntityName());
	}

	if (m_iszSquadName != NULL_STRING && STRING(m_iszSquadName)[0] != '\0')
	{
		pNPC->SetSquadName(m_iszSquadName);
	}

	pNPC->KeyValue("Drivable", m_bDrivable ? "1" : "0");
	pNPC->KeyValue("FriendlyToPlayer", m_bSavedFriendlyToPlayer ? "1" : "0");

	char szClass[16];
	Q_snprintf(szClass, sizeof(szClass), "%d", m_iSavedRelationshipClass);
	pNPC->KeyValue("FactionClass", szClass);

	if (m_vehicleScript != NULL_STRING && STRING(m_vehicleScript)[0] != '\0')
	{
		pNPC->KeyValue("VehicleScript", STRING(m_vehicleScript));
	}

	DestroyCollisionProxiesAndWheels();

	DispatchSpawn(pNPC);
	pNPC->Activate();
	pNPC->ConfigureFromVehicle(this);

	UTIL_Remove(this);
	return pNPC;
}

void CTankDriveableBase::Think(void)
{
	if (m_bPendingExitToNPC && gpGlobals->curtime >= m_flPendingExitSwapTime && !GetDriver())
	{
		SwapToAINPC();
		return;
	}

	if (!m_bDummyWheelsDisabled)
	{
		BaseClass::Think();
	}
	else
	{
		CBaseProp::Think();

		if (m_hNPCDriver)
		{
			GetServerVehicle()->NPC_DriveVehicle();
		}

		if (m_flTurnOffKeepUpright)
		{
			SetNextThink(gpGlobals->curtime);
			if (m_hKeepUpright != NULL && m_flTurnOffKeepUpright < gpGlobals->curtime)
			{
				variant_t emptyVariant;
				m_hKeepUpright->AcceptInput("TurnOff", this, this, emptyVariant, USE_TOGGLE);
				m_flTurnOffKeepUpright = 0;
				UTIL_Remove(m_hKeepUpright);
			}
		}
	}

	SetNextThink(gpGlobals->curtime);

	if (!m_bInitialHandbrake)
	{
		m_bInitialHandbrake = true;
		if (!m_bDummyWheelsDisabled)
		{
			m_VehiclePhysics.SetHandbrake(true);
			m_VehiclePhysics.Think();
		}
	}

	StudioFrameAdvance();

	if (IsSequenceFinished())
	{
		int iSequence = SelectWeightedSequence(ACT_IDLE);
		if (iSequence > ACTIVITY_NOT_AVAILABLE)
		{
			SetCycle(0.0f);
			m_flAnimTime = gpGlobals->curtime;
			ResetSequence(iSequence);
			ResetClientsideFrame();
		}
	}

	if (!m_bCannonReady && gpGlobals->curtime >= m_flNextCannonTime)
	{
		m_bCannonReady = true;
		if (GetDriver() && GetDriver()->IsPlayer() && GetPrimaryWeaponMode() == TANK_PRI_CANNON)
		{
			const char* pszReloadSound = GetPrimaryReloadSound();
			if (pszReloadSound && pszReloadSound[0] != '\0')
			{
				EmitSound(pszReloadSound);
			}
		}
	}

	if (!m_bSecondaryReady && gpGlobals->curtime >= m_flNextSecondaryTime)
	{
		m_bSecondaryReady = true;
	}

	if (m_lifeState == LIFE_DYING)
	{
		if (gpGlobals->curtime >= m_flDyingExplosionTime)
		{
			if (m_nDyingExplosionsLeft > 0)
			{
				Vector vecExpPos = WorldSpaceCenter() + RandomVector(-48.0f, 48.0f);
				ExplodeAndThrowChunk(vecExpPos);
				m_nDyingExplosionsLeft--;
				m_flDyingExplosionTime = gpGlobals->curtime + random->RandomFloat(0.25f, 0.45f);
			}
			else
			{
				CreateWreckage();
				return;
			}
		}
	}

	float flDt = clamp(gpGlobals->curtime - m_flLastTrackedThinkTime, 0.005f, 0.1f);
	m_flLastTrackedThinkTime = gpGlobals->curtime;

	if (!m_bHasStandardWheelAttachments && GetDriver() == NULL && m_lifeState == LIFE_ALIVE)
	{
		IPhysicsObject* pPhys = VPhysicsGetObject();
		if (pPhys && !pPhys->IsAsleep())
		{
			Vector vecVel;
			AngularImpulse angVel;
			pPhys->GetVelocity(&vecVel, &angVel);
			if (vecVel.Length2DSqr() > 4.0f || angVel.LengthSqr() > 4.0f)
			{
				SimulateVehiclePhysics(flDt, 0.0f, 0.0f, true, false);
			}
		}
	}

	if (m_lifeState == LIFE_ALIVE)
	{
		UpdateCollisionProxiesAndWheels(flDt);
	}
}

void CTankDriveableBase::VPhysicsUpdate(IPhysicsObject* pPhysics)
{
	if (IsMarkedForDeletion())
		return;

	if (m_bDummyWheelsDisabled)
	{
		if (pPhysics != VPhysicsGetObject())
			return;

		CBaseProp::VPhysicsUpdate(pPhysics);
		return;
	}

	BaseClass::VPhysicsUpdate(pPhysics);
}

void CTankDriveableBase::VPhysicsCollision(int index, gamevcollisionevent_t* pEvent)
{
	if (m_bDummyWheelsDisabled)
	{
		CBaseProp::VPhysicsCollision(index, pEvent);
		return;
	}

	BaseClass::VPhysicsCollision(index, pEvent);
}

void CTankDriveableBase::DriveVehicle(float flFrameTime, CUserCmd* ucmd, int iButtonsDown, int iButtonsReleased)
{
	if (m_lifeState != LIFE_ALIVE)
		return;

	float flForwardInput = 0.0f;
	float flTurnInput = 0.0f;

	if (ucmd->buttons & IN_FORWARD)
		flForwardInput += 1.0f;
	if (ucmd->buttons & IN_BACK)
		flForwardInput -= 1.0f;
	if (flForwardInput == 0.0f && fabs(ucmd->forwardmove) > 10.0f)
		flForwardInput = clamp(ucmd->forwardmove / 400.0f, -1.0f, 1.0f);

	if (ucmd->buttons & IN_MOVELEFT)
		flTurnInput += 1.0f;
	if (ucmd->buttons & IN_MOVERIGHT)
		flTurnInput -= 1.0f;
	if (flTurnInput == 0.0f && fabs(ucmd->sidemove) > 10.0f)
		flTurnInput = clamp(-ucmd->sidemove / 400.0f, -1.0f, 1.0f);

	bool bBrake = (ucmd->buttons & IN_JUMP) != 0;
	bool bBoost = (ucmd->buttons & IN_SPEED) != 0;

	if (m_bHasStandardWheelAttachments)
	{
		BaseClass::DriveVehicle(flFrameTime, ucmd, iButtonsDown, iButtonsReleased);

		if (GetMobilityMode() == TANK_MOBILITY_TRACKED && fabs(flTurnInput) > 0.1f && VPhysicsGetObject())
		{
			AngularImpulse angSpin(0.0f, 0.0f, flTurnInput * 80.0f * flFrameTime);
			VPhysicsGetObject()->AddVelocity(NULL, &angSpin);
		}
	}
	else
	{
		SimulateVehiclePhysics(flFrameTime, flForwardInput, flTurnInput, bBrake, bBoost);
		m_flLastTrackedThinkTime = gpGlobals->curtime;

		if (iButtonsDown & IN_ATTACK)
			m_pressedAttack.FireOutput(this, this, 0);
		if (iButtonsDown & IN_ATTACK2)
			m_pressedAttack2.FireOutput(this, this, 0);

		m_attackaxis.Set((ucmd->buttons & IN_ATTACK) ? 1.0f : 0.0f, this, this);
		m_attack2axis.Set((ucmd->buttons & IN_ATTACK2) ? 1.0f : 0.0f, this, this);
	}

	CBaseEntity* pDriver = GetDriver();
	if (pDriver && pDriver->IsPlayer())
	{
		Vector vecEyePos;
		QAngle angEye;
		float flFov = 82.0f;
		GetServerVehicle()->GetVehicleViewPosition(VEHICLE_ROLE_DRIVER, &vecEyePos, &angEye, &flFov);

		Vector vecAimDir;
		AngleVectors(angEye, &vecAimDir);

		trace_t tr;
		CTraceFilterTank filter(this, COLLISION_GROUP_NONE);
		UTIL_TraceLine(vecEyePos + vecAimDir * 64.0f, vecEyePos + vecAimDir * 8192.0f, MASK_SHOT, &filter, &tr);

		m_vecGunCrosshair = tr.endpos;
		AimTurretAtWorldPos(tr.endpos, flFrameTime);
	}

	UpdateCollisionProxiesAndWheels(flFrameTime);

	if ((ucmd->buttons & IN_ATTACK) && !m_bUnableToFire)
	{
		FirePrimaryWeapon(NULL);
	}
	if ((ucmd->buttons & IN_ATTACK2) && !m_bUnableToFire)
	{
		FireSecondaryWeapon(NULL);
	}
}

void CTankDriveableBase::ProcessMovement(CBasePlayer* pPlayer, CMoveData* pMoveData)
{
	if (m_bDummyWheelsDisabled)
	{
		if (GetServerVehicle())
		{
			GetServerVehicle()->ProcessMovement(pPlayer, pMoveData);
		}
	}
	else
	{
		BaseClass::ProcessMovement(pPlayer, pMoveData);
	}

	if (m_flDangerSoundTime > gpGlobals->curtime)
		return;

	Vector vecForward;
	GetVectors(&vecForward, NULL, NULL);
	Vector vecSpot = GetAbsOrigin() + vecForward * 500.0f;
	CSoundEnt::InsertSound(SOUND_DANGER, vecSpot, 380, 0.2f, this);

	m_flDangerSoundTime = gpGlobals->curtime + 0.3f;
}

void CTankDriveableBase::SimulateVehiclePhysics(float flFrameTime, float flForwardInput, float flTurnInput, bool bBrake, bool bBoost)
{
	IPhysicsObject* pPhys = VPhysicsGetObject();
	if (!pPhys)
		return;

	if (GetDriver() != NULL || fabs(flForwardInput) > 0.05f || fabs(flTurnInput) > 0.05f)
	{
		pPhys->Wake();
	}

	m_flCurrentThrottleInput = flForwardInput;
	m_flCurrentTurnInput = flTurnInput;

	Vector vecForward, vecRight, vecUp;
	GetVectors(&vecForward, &vecRight, &vecUp);

	float flFrontOffset = GetWheelBaseFront();
	float flRearOffset = GetWheelBaseRear();

	float flHullBottomZ = 0.0f;
	if (pPhys->GetCollide())
	{
		Vector vecPhyMins, vecPhyMaxs;
		physcollision->CollideGetAABB(&vecPhyMins, &vecPhyMaxs, pPhys->GetCollide(), vec3_origin, GetAbsAngles());
		flHullBottomZ = clamp(vecPhyMins.z, -48.0f, 16.0f);
	}

	Vector vecTrackFront = GetAbsOrigin() + vecForward * flFrontOffset + Vector(0, 0, flHullBottomZ + 28.0f);
	Vector vecTrackRear = GetAbsOrigin() - vecForward * flRearOffset + Vector(0, 0, flHullBottomZ + 28.0f);

	CTraceFilterTank filter(this, COLLISION_GROUP_NONE);
	trace_t trFront, trRear;
	UTIL_TraceLine(vecTrackFront, vecTrackFront - Vector(0, 0, 44.0f), MASK_SOLID_BRUSHONLY, &filter, &trFront);
	UTIL_TraceLine(vecTrackRear, vecTrackRear - Vector(0, 0, 44.0f), MASK_SOLID_BRUSHONLY, &filter, &trRear);

	bool bGrounded = (trFront.fraction < 1.0f) || (trRear.fraction < 1.0f);
	if (!bGrounded)
	{
		trace_t trCenter;
		Vector vecHullTraceStart = GetAbsOrigin() + Vector(0, 0, flHullBottomZ + 24.0f);
		Vector vecHullTraceEnd = GetAbsOrigin() + Vector(0, 0, flHullBottomZ - 12.0f);
		UTIL_TraceHull(vecHullTraceStart, vecHullTraceEnd, Vector(-48, -48, 0), Vector(48, 48, 16), MASK_SOLID, &filter, &trCenter);
		bGrounded = (trCenter.fraction < 1.0f) || trCenter.startsolid;
	}

	Vector vecGroundNormal(0, 0, 1);
	if (trFront.fraction < 1.0f && trRear.fraction < 1.0f)
	{
		vecGroundNormal = (trFront.plane.normal + trRear.plane.normal);
		VectorNormalize(vecGroundNormal);
	}
	else if (trFront.fraction < 1.0f)
	{
		vecGroundNormal = trFront.plane.normal;
	}
	else if (trRear.fraction < 1.0f)
	{
		vecGroundNormal = trRear.plane.normal;
	}

	Vector vecDriveForward = vecForward - vecGroundNormal * DotProduct(vecForward, vecGroundNormal);
	if (vecDriveForward.LengthSqr() > 0.001f)
	{
		VectorNormalize(vecDriveForward);
	}
	else
	{
		vecDriveForward = vecForward;
	}

	Vector vecVel;
	AngularImpulse angVel;
	pPhys->GetVelocity(&vecVel, &angVel);

	float flForwardSpeed = DotProduct(vecVel, vecDriveForward);
	float flLateralSpeed = DotProduct(vecVel, vecRight);

	bool bUsingBoost = false;
	if (bBoost && fabs(flForwardInput) > 0.1f && m_flBoostFuel > 0.05f)
	{
		bUsingBoost = true;
		m_flBoostFuel = MAX(0.0f, m_flBoostFuel - flFrameTime * 0.30f);
	}
	else
	{
		m_flBoostFuel = MIN(1.0f, m_flBoostFuel + flFrameTime * 0.22f);
	}
	m_bWasBoosting = bUsingBoost;
	m_nHasBoost = 1;
	m_nBoostTimeLeft = (int)(m_flBoostFuel * 100.0f);

	float flMaxNormalFwd = GetMaxForwardSpeed();
	float flMaxFwd = bUsingBoost ? GetMaxBoostSpeed() : flMaxNormalFwd;
	float flMaxRev = GetMaxReverseSpeed();
	float flAccelRate = bUsingBoost ? GetBoostAccelRate() : GetAccelRate();

	float flNewForwardSpeed = flForwardSpeed;
	float flNewLateralSpeed = flLateralSpeed;
	float flTargetYawRate = 0.0f;

	TankWheelLayout_t wheelLayout;
	bool bIsWheeled = (GetMobilityMode() == TANK_MOBILITY_WHEELED_4X4);
	bool bHasWheels = bIsWheeled && GetWheelLayout(wheelLayout);

	if (bHasWheels)
	{
		float flDesiredSteer = flTurnInput * wheelLayout.flMaxSteerAngle;
		m_flSteerWheelAngle = Approach(flDesiredSteer, m_flSteerWheelAngle, 140.0f * flFrameTime);
	}

	if (bGrounded)
	{
		if (bBrake)
		{
			flNewForwardSpeed = Approach(0.0f, flForwardSpeed, TANK_BRAKE_DECEL_INS_S2 * flFrameTime);
		}
		else if (flForwardInput > 0.05f)
		{
			if (flForwardSpeed < -10.0f)
			{
				flNewForwardSpeed = Approach(0.0f, flForwardSpeed, TANK_BRAKE_DECEL_INS_S2 * flFrameTime);
			}
			else
			{
				flNewForwardSpeed = Approach(flMaxFwd * flForwardInput, flForwardSpeed, flAccelRate * flFrameTime);
			}
		}
		else if (flForwardInput < -0.05f)
		{
			if (flForwardSpeed > 10.0f)
			{
				flNewForwardSpeed = Approach(0.0f, flForwardSpeed, TANK_BRAKE_DECEL_INS_S2 * flFrameTime);
			}
			else
			{
				flNewForwardSpeed = Approach(flMaxRev * flForwardInput, flForwardSpeed, flAccelRate * 0.85f * flFrameTime);
			}
		}
		else
		{
			float flCoastDecel = (GetDriver() == NULL) ? TANK_BRAKE_DECEL_INS_S2 : TANK_COAST_DECEL_INS_S2;
			flNewForwardSpeed = Approach(0.0f, flForwardSpeed, flCoastDecel * flFrameTime);
		}

		float flGrip = bIsWheeled ? 9.5f : TANK_LATERAL_GRIP_DAMP;
		flNewLateralSpeed = Approach(0.0f, flLateralSpeed, fabs(flLateralSpeed) * flGrip * flFrameTime + 120.0f * flFrameTime);

		Vector vecDeltaVel = vecDriveForward * (flNewForwardSpeed - flForwardSpeed) + vecRight * (flNewLateralSpeed - flLateralSpeed);
		if (bBrake && vecVel.z > 0.0f && fabs(flForwardSpeed) < 12.0f && fabs(flTurnInput) < 0.05f)
		{
			vecDeltaVel.z += -vecVel.z * MIN(1.0f, 6.0f * flFrameTime);
		}
		pPhys->AddVelocity(&vecDeltaVel, NULL);

		if (bIsWheeled)
		{
			// Ackermann steering: yaw rate scales with linear speed (no stationary track pivot)
			float flWheelBase = MAX(60.0f, flFrontOffset + flRearOffset);
			float flSteerRad = DEG2RAD(m_flSteerWheelAngle);
			float flTurnCurve = tanf(flSteerRad) / flWheelBase;
			float flDesiredAckermannYaw = RAD2DEG(flNewForwardSpeed * flTurnCurve);
			float flMaxRate = GetMovingTurnRate();
			flDesiredAckermannYaw = clamp(flDesiredAckermannYaw, -flMaxRate, flMaxRate);
			flTargetYawRate = flDesiredAckermannYaw;
		}
		else
		{
			// Tracked skid-steer with neutral pivot in place
			float flSpeedRatio = clamp(fabs(flForwardSpeed) / MAX(1.0f, flMaxNormalFwd), 0.0f, 1.0f);
			float flMaxTurnRate = Lerp(flSpeedRatio, GetStationaryTurnRate(), GetMovingTurnRate());
			float flTurnSign = (flForwardInput < -0.05f && flForwardSpeed < -25.0f) ? -1.0f : 1.0f;
			flTargetYawRate = flTurnInput * flTurnSign * flMaxTurnRate;
		}

		float flCurYawRate = angVel.z;
		float flDesiredYawRate = Approach(flTargetYawRate, flCurYawRate, (bIsWheeled ? 160.0f : TANK_TURN_ACCEL_DEG_S2) * flFrameTime);

		AngularImpulse angDelta(
			-angVel.x * MIN(1.0f, 4.0f * flFrameTime),
			-angVel.y * MIN(1.0f, 4.0f * flFrameTime),
			flDesiredYawRate - flCurYawRate);
		pPhys->AddVelocity(NULL, &angDelta);

		flTargetYawRate = flDesiredYawRate;
	}

	m_nSpeed = (int)fabs(INS2MPH(flNewForwardSpeed));
	m_flThrottle = flForwardInput;

	float flSpeedFrac = clamp(fabs(flNewForwardSpeed) / MAX(1.0f, flMaxNormalFwd), 0.0f, 1.0f);
	float flTurnLoad = fabs(flTurnInput) * (bIsWheeled ? 0.15f : 0.35f);
	m_nRPM = clamp((int)(750.0f + MAX(flSpeedFrac, flTurnLoad) * 2250.0f), 650, 3200);

	bool bThrottleDown = (fabs(flForwardInput) > 0.05f) || (!bIsWheeled && fabs(flTurnInput) > 0.05f);
	bool bReverse = (flForwardInput < -0.05f);

	UpdateVehicleSoundState(flFrameTime, flNewForwardSpeed, flMaxFwd, bThrottleDown, bReverse, bUsingBoost);
	UpdateWheelSpinAndSuspension(flFrameTime, flNewForwardSpeed, flTargetYawRate);
}

void CTankDriveableBase::UpdateVehicleSoundState(float flFrameTime, float flForwardSpeed, float flMaxSpeed, bool bThrottleDown, bool bReverse, bool bBoost)
{
	if (!m_pServerVehicle || !IsEngineOn())
		return;

	vbs_sound_update_t params;
	params.Defaults();
	params.bReverse = bReverse;
	params.bThrottleDown = bThrottleDown;
	params.bTurbo = bBoost;
	params.bVehicleInWater = IsVehicleBodyInWater();
	params.flCurrentSpeedFraction = clamp(fabs(flForwardSpeed) / MAX(1.0f, flMaxSpeed), 0.0f, 1.0f);
	params.flFrameTime = flFrameTime;
	params.flWorldSpaceSpeed = flForwardSpeed;

	m_pServerVehicle->SoundUpdate(params);
}

void CTankDriveableBase::UpdateWheelSpinAndSuspension(float flFrameTime, float flForwardSpeed, float flTurnRate)
{
	float flLeftLinear = flForwardSpeed;
	float flRightLinear = flForwardSpeed;

	if (GetMobilityMode() == TANK_MOBILITY_TRACKED)
	{
		float flTurnLinearSpeed = DEG2RAD(flTurnRate) * GetTrackHalfWidth();
		flLeftLinear = flForwardSpeed - flTurnLinearSpeed;
		flRightLinear = flForwardSpeed + flTurnLinearSpeed;
	}

	m_flLeftTrackSpeed = flLeftLinear;
	m_flRightTrackSpeed = flRightLinear;

	float flWheelRadius = TANK_WHEEL_RADIUS_INCHES;
	TankWheelLayout_t wheelLayout;
	if (GetWheelLayout(wheelLayout))
	{
		flWheelRadius = MAX(6.0f, wheelLayout.flWheelRadius);
	}

	float flLeftDegDelta = RAD2DEG(flLeftLinear / flWheelRadius) * flFrameTime;
	float flRightDegDelta = RAD2DEG(flRightLinear / flWheelRadius) * flFrameTime;

	m_flLeftWheelSpin = UTIL_AngleMod(m_flLeftWheelSpin + flLeftDegDelta);
	m_flRightWheelSpin = UTIL_AngleMod(m_flRightWheelSpin + flRightDegDelta);

	if (m_flLeftWheelSpin > 180.0f)
		m_flLeftWheelSpin -= 360.0f;
	if (m_flRightWheelSpin > 180.0f)
		m_flRightWheelSpin -= 360.0f;

	if (m_nPoseSpinWheelsLeft >= 0)
		SetPoseParameter(m_nPoseSpinWheelsLeft, m_flLeftWheelSpin);
	if (m_nPoseSpinWheelsRight >= 0)
		SetPoseParameter(m_nPoseSpinWheelsRight, m_flRightWheelSpin);

	int nSusCount = clamp(GetSuspensionCount(), 0, TANK_MAX_SUSPENSION);
	if (nSusCount > 0)
	{
		CTraceFilterTank filter(this, COLLISION_GROUP_NONE);
		for (int i = 0; i < nSusCount; i++)
		{
			if (m_nSusLeftAttachment[i] > 0 && m_nPoseSusLeft[i] >= 0)
			{
				Vector vecPos;
				QAngle angDummy;
				GetAttachment(m_nSusLeftAttachment[i], vecPos, angDummy);

				trace_t tr;
				UTIL_TraceLine(vecPos + Vector(0, 0, 12.0f), vecPos - Vector(0, 0, 20.0f), MASK_SOLID_BRUSHONLY, &filter, &tr);
				float flTargetSus = (tr.fraction < 1.0f) ? RemapValClamped(tr.fraction, 0.0f, 1.0f, m_flLeftSusMax[i], m_flLeftSusMin[i]) : m_flLeftSusMin[i];
				float flRate = MAX(35.0f, (m_flLeftSusMax[i] - m_flLeftSusMin[i]) * 4.0f);
				m_flLeftSus[i] = Approach(flTargetSus, m_flLeftSus[i], flRate * flFrameTime);
				SetPoseParameter(m_nPoseSusLeft[i], m_flLeftSus[i]);
			}

			if (m_nSusRightAttachment[i] > 0 && m_nPoseSusRight[i] >= 0)
			{
				Vector vecPos;
				QAngle angDummy;
				GetAttachment(m_nSusRightAttachment[i], vecPos, angDummy);

				trace_t tr;
				UTIL_TraceLine(vecPos + Vector(0, 0, 12.0f), vecPos - Vector(0, 0, 20.0f), MASK_SOLID_BRUSHONLY, &filter, &tr);
				float flTargetSus = (tr.fraction < 1.0f) ? RemapValClamped(tr.fraction, 0.0f, 1.0f, m_flRightSusMax[i], m_flRightSusMin[i]) : m_flRightSusMin[i];
				float flRate = MAX(35.0f, (m_flRightSusMax[i] - m_flRightSusMin[i]) * 4.0f);
				m_flRightSus[i] = Approach(flTargetSus, m_flRightSus[i], flRate * flFrameTime);
				SetPoseParameter(m_nPoseSusRight[i], m_flRightSus[i]);
			}
		}
	}
}

void CTankDriveableBase::AimTurretAtWorldPos(const Vector& vecWorldTarget, float flFrameTime)
{
	Vector vecFwd, vecRight, vecUp;
	GetVectors(&vecFwd, &vecRight, &vecUp);

	Vector vecPivot = GetAbsOrigin() + vecUp * 64.0f;
	Vector vecDelta = vecWorldTarget - vecPivot;

	float flFwd = DotProduct(vecDelta, vecFwd);
	float flRight = DotProduct(vecDelta, vecRight);
	float flUp = DotProduct(vecDelta, vecUp);

	float flDesiredYaw = RAD2DEG(atan2f(-flRight, flFwd));
	float flHorizDist = sqrtf(flFwd * flFwd + flRight * flRight);
	float flDesiredPitch = RAD2DEG(atan2f(flUp, MAX(1.0f, flHorizDist)));

	float flTargetCannonPitch = clamp(flDesiredPitch, GetCannonPitchMin(), GetCannonPitchMax());
	float flTargetMGPitch = clamp(flDesiredPitch, GetMGPitchMin(), GetMGPitchMax());

	m_flTurretYaw = UTIL_ApproachAngle(flDesiredYaw, m_flTurretYaw, GetTurretYawSpeed() * flFrameTime);
	if (m_flTurretYaw > 180.0f)
		m_flTurretYaw -= 360.0f;
	else if (m_flTurretYaw < -180.0f)
		m_flTurretYaw += 360.0f;

	m_flTurretPitch = Approach(flTargetCannonPitch, m_flTurretPitch, GetTurretPitchSpeed() * flFrameTime);

	m_flMGYaw = UTIL_ApproachAngle(flDesiredYaw, m_flMGYaw, 140.0f * flFrameTime);
	if (m_flMGYaw > 180.0f)
		m_flMGYaw -= 360.0f;
	else if (m_flMGYaw < -180.0f)
		m_flMGYaw += 360.0f;

	m_flMGPitch = Approach(flTargetMGPitch, m_flMGPitch, 90.0f * flFrameTime);

	if (m_nPoseCannonYaw >= 0)
		SetPoseParameter(m_nPoseCannonYaw, m_flTurretYaw);
	if (m_nPoseCannonPitch >= 0)
		SetPoseParameter(m_nPoseCannonPitch, m_flTurretPitch);
	if (m_nPoseMGYaw >= 0)
		SetPoseParameter(m_nPoseMGYaw, m_flMGYaw);
	if (m_nPoseMGPitch >= 0)
		SetPoseParameter(m_nPoseMGPitch, m_flMGPitch);

	OnAdditionalWeaponsAim(vecWorldTarget, flDesiredYaw, flDesiredPitch, flFrameTime);
}

void CTankDriveableBase::AimTurretPoseImmediate(float flCannonYaw, float flCannonPitch, float flMGYaw, float flMGPitch)
{
	m_flTurretYaw = clamp(AngleNormalize(flCannonYaw), -180.0f, 180.0f);
	m_flTurretPitch = clamp(flCannonPitch, GetCannonPitchMin(), GetCannonPitchMax());
	m_flMGYaw = clamp(AngleNormalize(flMGYaw), -180.0f, 180.0f);
	m_flMGPitch = clamp(flMGPitch, GetMGPitchMin(), GetMGPitchMax());

	if (m_nPoseCannonYaw >= 0)
		SetPoseParameter(m_nPoseCannonYaw, m_flTurretYaw);
	if (m_nPoseCannonPitch >= 0)
		SetPoseParameter(m_nPoseCannonPitch, m_flTurretPitch);
	if (m_nPoseMGYaw >= 0)
		SetPoseParameter(m_nPoseMGYaw, m_flMGYaw);
	if (m_nPoseMGPitch >= 0)
		SetPoseParameter(m_nPoseMGPitch, m_flMGPitch);
}

void CTankDriveableBase::DoImpactEffect(trace_t& tr, int nDamageType)
{
	UTIL_ImpactTrace(&tr, nDamageType, "HelicopterImpact");
}

void CTankDriveableBase::DoMuzzleFlash(void)
{
	int nAttach = (m_nCoaxMuzzleAttachment > 0) ? m_nCoaxMuzzleAttachment : m_nRoofMuzzleAttachment;
	if (nAttach > 0)
	{
		CEffectData data;
		data.m_nEntIndex = entindex();
		data.m_nAttachmentIndex = nAttach;
		data.m_flScale = 0.8f;
		DispatchEffect("ChopperMuzzleFlash", data);
	}
	BaseClass::DoMuzzleFlash();
}

void CTankDriveableBase::FirePrimaryWeapon(const Vector* pOverrideTarget)
{
	if (gpGlobals->curtime < m_flNextCannonTime)
		return;

	TankPrimaryMode_t eMode = GetPrimaryWeaponMode();

	if (eMode == TANK_PRI_MG_ONLY)
	{
		m_flCannonReloadDuration = MAX(0.05f, GetPrimaryCooldown());
		m_flNextCannonTime = gpGlobals->curtime + m_flCannonReloadDuration;
		m_bCannonReady = true;

		int nAttach = (m_nCoaxMuzzleAttachment > 0) ? m_nCoaxMuzzleAttachment : m_nRoofMuzzleAttachment;
		Vector vecMuzzlePos = EyePosition();
		Vector vecMuzzleDir;
		GetVectors(&vecMuzzleDir, NULL, NULL);

		if (nAttach > 0)
		{
			GetAttachment(nAttach, vecMuzzlePos, &vecMuzzleDir);
		}

		if (pOverrideTarget)
		{
			vecMuzzleDir = *pOverrideTarget - vecMuzzlePos;
			VectorNormalize(vecMuzzleDir);
		}
		else if (GetDriver() && GetDriver()->IsPlayer())
		{
			Vector vecAim = m_vecGunCrosshair - vecMuzzlePos;
			if (VectorNormalize(vecAim) > 32.0f && DotProduct(vecAim, vecMuzzleDir) > 0.7f)
			{
				vecMuzzleDir = vecAim;
			}
		}

		if (m_nAmmoTypeMG < 0)
		{
			m_nAmmoTypeMG = GetAmmoDef()->Index("AR2");
		}

		FireBulletsInfo_t info(1, vecMuzzlePos + vecMuzzleDir * 12.0f, vecMuzzleDir, VECTOR_CONE_2DEGREES, MAX_TRACE_LENGTH, m_nAmmoTypeMG);
		info.m_flDamage = GetPrimaryDamage();
		info.m_iTracerFreq = 1;
		info.m_pAttacker = GetDriver() ? GetDriver() : this;
		info.m_pAdditionalIgnoreEnt = this;
		FireBullets(info);

		DoMuzzleFlash();
		EmitSound(GetPrimaryFireSound());
		CSoundEnt::InsertSound(SOUND_COMBAT, vecMuzzlePos, 640, 0.25f, this);
		m_OnFiredMG.FireOutput(this, this);
		return;
	}

	// Cannon or 30mm Autocannon projectile
	bool bIsAutocannon = (eMode == TANK_PRI_AUTOCANNON);
	m_flCannonReloadDuration = MAX(0.05f, GetPrimaryCooldown());
	m_flNextCannonTime = gpGlobals->curtime + m_flCannonReloadDuration;
	m_bCannonReady = bIsAutocannon ? true : false;

	Vector vecMuzzlePos = WorldSpaceCenter() + Vector(0, 0, 72.0f);
	Vector vecMuzzleDir;
	GetVectors(&vecMuzzleDir, NULL, NULL);

	if (m_nCannonMuzzleAttachment > 0)
	{
		GetAttachment(m_nCannonMuzzleAttachment, vecMuzzlePos, &vecMuzzleDir);
	}

	if (pOverrideTarget)
	{
		vecMuzzleDir = *pOverrideTarget - vecMuzzlePos;
		VectorNormalize(vecMuzzleDir);
	}

	QAngle angShell;
	VectorAngles(vecMuzzleDir, angShell);

	if (m_nCannonMuzzleAttachment > 0)
	{
		CEffectData data;
		data.m_nEntIndex = entindex();
		data.m_nAttachmentIndex = m_nCannonMuzzleAttachment;
		data.m_flScale = bIsAutocannon ? 1.25f : 2.2f;
		DispatchEffect("ChopperMuzzleFlash", data);
	}

	trace_t trMuzzle;
	CTraceFilterTank filter(this, COLLISION_GROUP_NONE);
	UTIL_TraceLine(vecMuzzlePos - vecMuzzleDir * 12.0f, vecMuzzlePos + vecMuzzleDir * 36.0f, MASK_SHOT, &filter, &trMuzzle);

	CTankShell* pShell = CTankShell::Create(
		vecMuzzlePos + vecMuzzleDir * 16.0f,
		angShell,
		vecMuzzleDir * GetPrimaryProjectileSpeed(),
		this,
		GetPrimaryDamage(),
		GetPrimarySplashRadius(),
		bIsAutocannon ? 0.55f : 1.35f,
		GetPrimaryProjectileGravity(),
		GetPrimaryImpactSound(),
		bIsAutocannon);

	if (pShell && trMuzzle.fraction < 1.0f && trMuzzle.m_pEnt && trMuzzle.m_pEnt != this && trMuzzle.m_pEnt->GetOwnerEntity() != this)
	{
		pShell->Detonate(&trMuzzle);
	}

	if (!bIsAutocannon)
	{
		IPhysicsObject* pPhys = VPhysicsGetObject();
		if (pPhys)
		{
			Vector vecRecoilVel = -vecMuzzleDir * 36.0f;
			vecRecoilVel.z = 0.0f;
			pPhys->AddVelocity(&vecRecoilVel, NULL);
		}
		UTIL_ScreenShake(vecMuzzlePos, 10.0f, 90.0f, 0.45f, 650.0f, SHAKE_START);
	}

	EmitSound(GetPrimaryFireSound());
	CSoundEnt::InsertSound(SOUND_COMBAT, vecMuzzlePos, bIsAutocannon ? 700 : 1024, 0.4f, this);

	m_OnFiredCannon.FireOutput(this, this);
}

void CTankDriveableBase::FireSecondaryWeapon(const Vector* pOverrideTarget)
{
	TankSecondaryMode_t eSec = GetSecondaryWeaponMode();
	if (eSec == TANK_SEC_NONE)
		return;

	if (gpGlobals->curtime < m_flNextSecondaryTime)
		return;

	m_flSecondaryReloadDuration = MAX(0.05f, GetSecondaryCooldown());
	m_flNextSecondaryTime = gpGlobals->curtime + m_flSecondaryReloadDuration;

	if (eSec == TANK_SEC_ATGM)
	{
		m_bSecondaryReady = false;

		int nAttach = (m_nMissileMuzzleAttachment > 0) ? m_nMissileMuzzleAttachment : m_nCannonMuzzleAttachment;
		Vector vecMuzzlePos = WorldSpaceCenter() + Vector(0, 0, 80.0f);
		Vector vecMuzzleDir;
		GetVectors(&vecMuzzleDir, NULL, NULL);

		if (nAttach > 0)
		{
			GetAttachment(nAttach, vecMuzzlePos, &vecMuzzleDir);
		}

		if (pOverrideTarget)
		{
			vecMuzzleDir = *pOverrideTarget - vecMuzzlePos;
			VectorNormalize(vecMuzzleDir);
		}
		else if (GetDriver() && GetDriver()->IsPlayer())
		{
			Vector vecAim = m_vecGunCrosshair - vecMuzzlePos;
			if (VectorNormalize(vecAim) > 48.0f)
			{
				vecMuzzleDir = vecAim;
			}
		}

		QAngle angMissile;
		VectorAngles(vecMuzzleDir, angMissile);

		if (nAttach > 0)
		{
			CEffectData data;
			data.m_nEntIndex = entindex();
			data.m_nAttachmentIndex = nAttach;
			data.m_flScale = 1.6f;
			DispatchEffect("ChopperMuzzleFlash", data);
		}

		CTankATGM::Create(
			vecMuzzlePos + vecMuzzleDir * 24.0f,
			angMissile,
			vecMuzzleDir,
			this,
			NULL,
			GetSecondaryMissileSpeed(),
			GetSecondaryDamage(),
			GetSecondarySplashRadius());

		EmitSound(GetSecondaryFireSound());
		CSoundEnt::InsertSound(SOUND_COMBAT, vecMuzzlePos, 900, 0.4f, this);
		m_OnFiredMG.FireOutput(this, this);
		return;
	}

	// TANK_SEC_MG
	m_bSecondaryReady = true;

	int nAttach = (m_nCoaxMuzzleAttachment > 0) ? m_nCoaxMuzzleAttachment : m_nRoofMuzzleAttachment;
	Vector vecMuzzlePos = WorldSpaceCenter() + Vector(0, 0, 72.0f);
	Vector vecMuzzleDir;
	GetVectors(&vecMuzzleDir, NULL, NULL);

	if (nAttach > 0)
	{
		GetAttachment(nAttach, vecMuzzlePos, &vecMuzzleDir);
	}

	if (m_nAmmoTypeMG < 0)
	{
		m_nAmmoTypeMG = GetAmmoDef()->Index("AR2");
	}

	CBaseEntity* pAttacker = GetDriver() ? GetDriver() : this;
	FireBulletsInfo_t info(1, vecMuzzlePos + vecMuzzleDir * 12.0f, vecMuzzleDir, VECTOR_CONE_3DEGREES, MAX_TRACE_LENGTH, m_nAmmoTypeMG);
	info.m_iTracerFreq = 1;
	info.m_pAttacker = pAttacker;
	info.m_pAdditionalIgnoreEnt = this;
	FireBullets(info);

	FireExtraMGs(pAttacker);

	DoMuzzleFlash();
	EmitSound(GetSecondaryFireSound());
	CSoundEnt::InsertSound(SOUND_COMBAT, vecMuzzlePos, 512, 0.2f, this);

	m_OnFiredMG.FireOutput(this, this);
}

bool CTankDriveableBase::ShouldTriggerDamageEffect(int nPrevHealth, int nEffectCount) const
{
	if (GetMaxHealth() <= 0)
		return false;

	int nPrevRange = (int)(((float)nPrevHealth / (float)GetMaxHealth()) * nEffectCount);
	int nRange = (int)(((float)GetHealth() / (float)GetMaxHealth()) * nEffectCount);
	return (nRange != nPrevRange);
}

void CTankDriveableBase::AddDamageSmokeTrail(const Vector& vecPos)
{
	if (m_nSmokeTrailCount >= TANK_MAX_SMOKE_TRAILS)
		return;

	m_nSmokeTrailCount++;

	SmokeTrail* pSmoke = SmokeTrail::CreateSmokeTrail();
	if (!pSmoke)
		return;

	pSmoke->m_SpawnRate = 10;
	pSmoke->m_ParticleLifetime = 4.0f;
	pSmoke->m_StartColor.Init(0.25f, 0.25f, 0.25f);
	pSmoke->m_EndColor.Init(0.1f, 0.1f, 0.1f);
	pSmoke->m_StartSize = 24.0f;
	pSmoke->m_EndSize = 56.0f;
	pSmoke->m_SpawnRadius = 8.0f;
	pSmoke->m_Opacity = 0.65f;
	pSmoke->m_MinSpeed = 16.0f;
	pSmoke->m_MaxSpeed = 32.0f;
	pSmoke->SetLifetime(8.0f);
	pSmoke->SetAbsOrigin(vecPos);
	pSmoke->SetParent(this);
}

void CTankDriveableBase::ExplodeAndThrowChunk(const Vector& vecPos)
{
	ExplosionCreate(vecPos, vec3_angle, this, 150, 200.0f,
		SF_ENVEXPLOSION_NODAMAGE | SF_ENVEXPLOSION_NOSPARKS | SF_ENVEXPLOSION_NODLIGHTS, 0.0f);
	UTIL_ScreenShake(vecPos, 20.0f, 120.0f, 0.8f, 700.0f, SHAKE_START);

	CGib* pChunk = CREATE_ENTITY(CGib, "gib");
	if (!pChunk)
		return;

	int nGib = random->RandomInt(0, ARRAYSIZE(s_pTankChunkModels) - 1);
	pChunk->Spawn(s_pTankChunkModels[nGib]);
	pChunk->SetBloodColor(DONT_BLEED);
	pChunk->SetAbsOrigin(vecPos);

	QAngle angRand;
	angRand.Random(-90, 90);
	pChunk->SetAbsAngles(angRand);
	pChunk->SetOwnerEntity(this);
	pChunk->m_lifeTime = random->RandomFloat(6.0f, 8.0f);
	pChunk->SetCollisionGroup(COLLISION_GROUP_DEBRIS);

	IPhysicsObject* pPhys = pChunk->VPhysicsInitNormal(SOLID_VPHYSICS, pChunk->GetSolidFlags(), false);
	if (pPhys)
	{
		pPhys->EnableMotion(true);
		QAngle angVel;
		angVel.x = random->RandomFloat(-45, 0);
		angVel.y = random->RandomFloat(0, 360);
		angVel.z = 0.0f;

		Vector vecVel;
		AngleVectors(angVel, &vecVel);
		vecVel *= random->RandomFloat(350.0f, 850.0f);
		vecVel += GetAbsVelocity();

		AngularImpulse angImp = RandomAngularImpulse(-180, 180);
		pPhys->SetVelocity(&vecVel, &angImp);
	}

	CEntityFlame* pFlame = CEntityFlame::Create(pChunk, false);
	if (pFlame)
	{
		pFlame->SetLifetime(pChunk->m_lifeTime);
	}
}

void CTankDriveableBase::CreateWreckage(void)
{
	m_lifeState = LIFE_DEAD;
	DestroyCollisionProxiesAndWheels();

	TankWreckageConfig_t wreckCfg;
	GetWreckageConfig(wreckCfg);

	TankWheelLayout_t wheelLayout;
	bool bHasWheels = GetWheelLayout(wheelLayout);

	SpawnTankWreckage(this, wreckCfg, m_nSkin, m_nBody, GetAbsVelocity(), bHasWheels ? &wheelLayout : NULL);

	AddSolidFlags(FSOLID_NOT_SOLID);
	AddEffects(EF_NODRAW);
	UTIL_Remove(this);
}

int CTankDriveableBase::OnTakeDamage(const CTakeDamageInfo& info)
{
	if (m_iHealth <= 0 || m_lifeState != LIFE_ALIVE)
		return 0;

	if (!TakesSmallArmsDamage() && (info.GetDamageType() & (DMG_BULLET | DMG_BUCKSHOT | DMG_CLUB | DMG_SLASH)))
	{
		return 0;
	}

	if (TakesSmallArmsDamage())
	{
		if (!(info.GetDamageType() & (DMG_BULLET | DMG_BUCKSHOT | DMG_BLAST | DMG_SONIC | DMG_AIRBOAT | DMG_DISSOLVE)))
		{
			return 0;
		}
	}
	else if (!(info.GetDamageType() & (DMG_BLAST | DMG_SONIC | DMG_AIRBOAT | DMG_DISSOLVE)))
	{
		return 0;
	}

	if ((info.GetDamageType() & (DMG_BLAST | DMG_BURN | DMG_SONIC)) && info.GetInflictor() != NULL)
	{
		if (m_hLastBlastInflictor.Get() == info.GetInflictor() && fabs(gpGlobals->curtime - m_flLastBlastTime) < 0.001f)
		{
			return 0;
		}
		m_hLastBlastInflictor = info.GetInflictor();
		m_flLastBlastTime = gpGlobals->curtime;
	}

	float flAdjustedDamage = info.GetDamage();
	if (TakesSmallArmsDamage() && (info.GetDamageType() & (DMG_BULLET | DMG_BUCKSHOT)))
	{
		flAdjustedDamage *= 0.35f;
	}

	m_OnDamaged.FireOutput(info.GetAttacker(), this);
	if (info.GetAttacker() && info.GetAttacker()->IsPlayer())
	{
		m_OnDamagedByPlayer.FireOutput(info.GetAttacker(), this);
	}

	int nPrevHealth = m_iHealth;
	m_iHealth -= (int)MAX(1.0f, flAdjustedDamage);

	if (m_iHealth <= 0)
	{
		m_iHealth = 0;
		Event_Killed(info);
		return 0;
	}

	if (nPrevHealth != m_iHealth)
	{
		if (ShouldTriggerDamageEffect(nPrevHealth, TANK_MAX_SMOKE_TRAILS))
		{
			AddDamageSmokeTrail(info.GetDamagePosition());
		}
		if (ShouldTriggerDamageEffect(nPrevHealth, TANK_MAX_EXPLOSIONS))
		{
			ExplodeAndThrowChunk(info.GetDamagePosition());
		}
	}

	return 1;
}

void CTankDriveableBase::Event_Killed(const CTakeDamageInfo& info)
{
	m_bPendingExitToNPC = false;
	DestroyCollisionProxiesAndWheels();
	m_OnDeath.FireOutput(info.GetAttacker(), this);

	if (GetDriver() && GetDriver()->IsPlayer())
	{
		CBasePlayer* pPlayer = ToBasePlayer(GetDriver());
		GetServerVehicle()->HandlePassengerExit(pPlayer);
	}

	m_lifeState = LIFE_DYING;
	m_nDyingExplosionsLeft = (GetMobilityMode() == TANK_MOBILITY_WHEELED_4X4) ? 1 : 3;
	m_flDyingExplosionTime = gpGlobals->curtime;
	Ignite(25.0f, false);
}

void CTankDriveableBase::InputDestroy(inputdata_t& inputdata)
{
	CTakeDamageInfo info(this, this, (float)m_iHealth + 100.0f, DMG_BLAST);
	info.SetDamagePosition(WorldSpaceCenter());
	info.SetDamageForce(Vector(0, 0, 1));
	TakeDamage(info);
}

void CTankDriveableBase::InputFireCannonAt(inputdata_t& inputdata)
{
	CBaseEntity* pTarget = gEntList.FindEntityByName(NULL, inputdata.value.String(), NULL, inputdata.pActivator, inputdata.pCaller);
	if (!pTarget)
		return;

	Vector vecTarget = pTarget->BodyTarget(WorldSpaceCenter(), false);
	AimTurretAtWorldPos(vecTarget, 1.0f);
	UpdateCollisionProxiesAndWheels(0.0f);
	m_flNextCannonTime = gpGlobals->curtime;
	FirePrimaryWeapon(&vecTarget);
}

void CTankDriveableBase::InputSwapToNPC(inputdata_t& inputdata)
{
	if (GetDriver() && GetDriver()->IsPlayer())
	{
		ToBasePlayer(GetDriver())->LeaveVehicle();
	}

	m_bSwapToNPCOnExit = true;
	m_bPendingExitToNPC = true;
	m_flPendingExitSwapTime = gpGlobals->curtime + 0.05f;
	SetNextThink(gpGlobals->curtime);
}

//=============================================================================
// CNPC_TankBase - Shared AI Armored Vehicle Base
//=============================================================================
enum
{
	SCHED_TANK_RANGE_ATTACK1 = CAI_BaseNPC::NEXT_SCHEDULE,
	SCHED_TANK_RANGE_ATTACK2,
	SCHED_TANK_COMBAT_FACE,
};

enum
{
	TASK_TANK_AIM_TURRET = CAI_BaseNPC::NEXT_TASK,
	TASK_TANK_FIRE_PRIMARY,
	TASK_TANK_FIRE_SECONDARY,
};

IMPLEMENT_SERVERCLASS_ST(CNPC_TankBase, DT_NPC_TankBase)
SendPropFloat(SENDINFO(m_flLeftTrackSpeed), 0, SPROP_NOSCALE),
SendPropFloat(SENDINFO(m_flRightTrackSpeed), 0, SPROP_NOSCALE),
END_SEND_TABLE();

BEGIN_DATADESC(CNPC_TankBase)
DEFINE_KEYFIELD(m_bDrivable, FIELD_BOOLEAN, "Drivable"),
DEFINE_KEYFIELD(m_bFriendlyToPlayer, FIELD_BOOLEAN, "FriendlyToPlayer"),
DEFINE_KEYFIELD(m_bFiringDisabled, FIELD_BOOLEAN, "StartFiringDisabled"),
DEFINE_KEYFIELD(m_iFactionClass, FIELD_INTEGER, "FactionClass"),
DEFINE_KEYFIELD(m_iszVehicleScript, FIELD_STRING, "VehicleScript"),

DEFINE_FIELD(m_nCannonMuzzleAttachment, FIELD_INTEGER),
DEFINE_FIELD(m_nCoaxMuzzleAttachment, FIELD_INTEGER),
DEFINE_FIELD(m_nRoofMuzzleAttachment, FIELD_INTEGER),
DEFINE_FIELD(m_nMissileMuzzleAttachment, FIELD_INTEGER),
DEFINE_ARRAY(m_nSusLeftAttachment, FIELD_INTEGER, TANK_MAX_SUSPENSION),
DEFINE_ARRAY(m_nSusRightAttachment, FIELD_INTEGER, TANK_MAX_SUSPENSION),

DEFINE_FIELD(m_nPoseCannonYaw, FIELD_INTEGER),
DEFINE_FIELD(m_nPoseCannonPitch, FIELD_INTEGER),
DEFINE_FIELD(m_nPoseMGYaw, FIELD_INTEGER),
DEFINE_FIELD(m_nPoseMGPitch, FIELD_INTEGER),
DEFINE_FIELD(m_nPoseSpinWheelsLeft, FIELD_INTEGER),
DEFINE_FIELD(m_nPoseSpinWheelsRight, FIELD_INTEGER),
DEFINE_ARRAY(m_nPoseSusLeft, FIELD_INTEGER, TANK_MAX_SUSPENSION),
DEFINE_ARRAY(m_nPoseSusRight, FIELD_INTEGER, TANK_MAX_SUSPENSION),
DEFINE_ARRAY(m_flLeftSusMin, FIELD_FLOAT, TANK_MAX_SUSPENSION),
DEFINE_ARRAY(m_flLeftSusMax, FIELD_FLOAT, TANK_MAX_SUSPENSION),
DEFINE_ARRAY(m_flRightSusMin, FIELD_FLOAT, TANK_MAX_SUSPENSION),
DEFINE_ARRAY(m_flRightSusMax, FIELD_FLOAT, TANK_MAX_SUSPENSION),

DEFINE_FIELD(m_flTurretYaw, FIELD_FLOAT),
DEFINE_FIELD(m_flTurretPitch, FIELD_FLOAT),
DEFINE_FIELD(m_flMGYaw, FIELD_FLOAT),
DEFINE_FIELD(m_flMGPitch, FIELD_FLOAT),
DEFINE_FIELD(m_bCannonInCone, FIELD_BOOLEAN),
DEFINE_FIELD(m_bSecondaryInCone, FIELD_BOOLEAN),

DEFINE_FIELD(m_flNextCannonTime, FIELD_TIME),
DEFINE_FIELD(m_flNextSecondaryTime, FIELD_TIME),
DEFINE_FIELD(m_iSecondaryBurstRemaining, FIELD_INTEGER),
DEFINE_FIELD(m_nAmmoTypeMG, FIELD_INTEGER),
DEFINE_FIELD(m_flTimeLastSeenEnemy, FIELD_TIME),
DEFINE_FIELD(m_hSpecificCannonTarget, FIELD_EHANDLE),

DEFINE_FIELD(m_eMoveMode, FIELD_INTEGER),
DEFINE_FIELD(m_flCurrentSpeed, FIELD_FLOAT),
DEFINE_FIELD(m_flCurrentYawRate, FIELD_FLOAT),
DEFINE_FIELD(m_flSteerWheelAngle, FIELD_FLOAT),
DEFINE_FIELD(m_flLeftWheelSpin, FIELD_FLOAT),
DEFINE_FIELD(m_flRightWheelSpin, FIELD_FLOAT),
DEFINE_FIELD(m_flLeftTrackSpeed, FIELD_FLOAT),
DEFINE_FIELD(m_flRightTrackSpeed, FIELD_FLOAT),
DEFINE_ARRAY(m_flLeftSus, FIELD_FLOAT, TANK_MAX_SUSPENSION),
DEFINE_ARRAY(m_flRightSus, FIELD_FLOAT, TANK_MAX_SUSPENSION),
DEFINE_FIELD(m_flDangerSoundTime, FIELD_TIME),
DEFINE_FIELD(m_nSmokeTrailCount, FIELD_INTEGER),

DEFINE_FIELD(m_hHullProxy, FIELD_EHANDLE),
DEFINE_FIELD(m_hTurretProxy, FIELD_EHANDLE),
DEFINE_FIELD(m_hBarrelProxy, FIELD_EHANDLE),
DEFINE_ARRAY(m_hWheelProps, FIELD_EHANDLE, 4),
DEFINE_FIELD(m_hLastBlastInflictor, FIELD_EHANDLE),
DEFINE_FIELD(m_flLastBlastTime, FIELD_TIME),

DEFINE_SOUNDPATCH(m_pEngineSound),

DEFINE_INPUTFUNC(FIELD_VOID, "EnableFiring", InputEnableFiring),
DEFINE_INPUTFUNC(FIELD_VOID, "DisableFiring", InputDisableFiring),
DEFINE_INPUTFUNC(FIELD_VOID, "EnableDrivable", InputEnableDrivable),
DEFINE_INPUTFUNC(FIELD_VOID, "DisableDrivable", InputDisableDrivable),
DEFINE_INPUTFUNC(FIELD_STRING, "FireCannonAt", InputFireCannonAt),
DEFINE_INPUTFUNC(FIELD_VOID, "EnterVehicle", InputEnterVehicle),

DEFINE_OUTPUT(m_OnFiredCannon, "OnFiredCannon"),
DEFINE_OUTPUT(m_OnFiredMG, "OnFiredMG"),
DEFINE_OUTPUT(m_OnPlayerEnter, "OnPlayerEnter"),
END_DATADESC()

CNPC_TankBase::CNPC_TankBase()
{
	m_bDrivable = true;
	m_bFriendlyToPlayer = true;
	m_bFiringDisabled = false;
	m_iFactionClass = CLASS_COMBINE;
	m_iszVehicleScript = NULL_STRING;

	m_nCannonMuzzleAttachment = -1;
	m_nCoaxMuzzleAttachment = -1;
	m_nRoofMuzzleAttachment = -1;
	m_nMissileMuzzleAttachment = -1;
	for (int i = 0; i < TANK_MAX_SUSPENSION; i++)
	{
		m_nSusLeftAttachment[i] = -1;
		m_nSusRightAttachment[i] = -1;
		m_nPoseSusLeft[i] = -1;
		m_nPoseSusRight[i] = -1;
		m_flLeftSusMin[i] = -5.0f;
		m_flLeftSusMax[i] = 5.0f;
		m_flRightSusMin[i] = -5.0f;
		m_flRightSusMax[i] = 5.0f;
		m_flLeftSus[i] = 0.0f;
		m_flRightSus[i] = 0.0f;
	}

	m_nPoseCannonYaw = -1;
	m_nPoseCannonPitch = -1;
	m_nPoseMGYaw = -1;
	m_nPoseMGPitch = -1;
	m_nPoseSpinWheelsLeft = -1;
	m_nPoseSpinWheelsRight = -1;

	m_flTurretYaw = 0.0f;
	m_flTurretPitch = 0.0f;
	m_flMGYaw = 0.0f;
	m_flMGPitch = 0.0f;
	m_bCannonInCone = false;
	m_bSecondaryInCone = false;

	m_flNextCannonTime = 0.0f;
	m_flNextSecondaryTime = 0.0f;
	m_iSecondaryBurstRemaining = 8;
	m_nAmmoTypeMG = -1;
	m_flTimeLastSeenEnemy = -TANK_NPC_REMEMBER_TIME;

	m_eMoveMode = TANK_MOVE_IDLE;
	m_flCurrentSpeed = 0.0f;
	m_flCurrentYawRate = 0.0f;
	m_flSteerWheelAngle = 0.0f;
	m_flLeftWheelSpin = 0.0f;
	m_flRightWheelSpin = 0.0f;
	m_flLeftTrackSpeed = 0.0f;
	m_flRightTrackSpeed = 0.0f;
	m_flDangerSoundTime = 0.0f;
	m_nSmokeTrailCount = 0;
	m_flLastBlastTime = -1.0f;

	m_pEngineSound = NULL;
}

CNPC_TankBase::~CNPC_TankBase()
{
}

void CNPC_TankBase::GetWreckageConfig(TankWreckageConfig_t& cfg) const
{
	cfg.pszChassisModel = STRING(GetModelName());
	cfg.pszTurretModel = NULL;
	cfg.pszScorchModel = TANK_DEFAULT_SCORCH_MODEL;
	cfg.pszWheelModel = NULL;
	cfg.flTurretUpOffset = 68.0f;
	cfg.flExplosionDamage = 300.0f;
	cfg.flExplosionRadius = 300.0f;
}

void CNPC_TankBase::Precache(void)
{
	if (GetModelName() == NULL_STRING || STRING(GetModelName())[0] == '\0')
	{
		SetModelName(AllocPooledString(GetDefaultModelName()));
	}
	if (m_iszVehicleScript == NULL_STRING || STRING(m_iszVehicleScript)[0] == '\0')
	{
		m_iszVehicleScript = AllocPooledString(GetDefaultVehicleScript());
	}

	PrecacheModel(STRING(GetModelName()));
	PrecacheModel(GetDefaultModelName());
	for (int i = 0; i < ARRAYSIZE(s_pTankChunkModels); i++)
	{
		PrecacheModel(s_pTankChunkModels[i]);
	}

	TankWreckageConfig_t wreckCfg;
	GetWreckageConfig(wreckCfg);
	if (wreckCfg.pszChassisModel && wreckCfg.pszChassisModel[0] != '\0')
		PrecacheModel(wreckCfg.pszChassisModel);
	if (wreckCfg.pszTurretModel && wreckCfg.pszTurretModel[0] != '\0')
		PrecacheModel(wreckCfg.pszTurretModel);
	if (wreckCfg.pszScorchModel && wreckCfg.pszScorchModel[0] != '\0')
		PrecacheModel(wreckCfg.pszScorchModel);
	if (wreckCfg.pszWheelModel && wreckCfg.pszWheelModel[0] != '\0')
		PrecacheModel(wreckCfg.pszWheelModel);

	TankWheelLayout_t wheelLayout;
	if (GetWheelLayout(wheelLayout) && wheelLayout.pszWheelModel && wheelLayout.pszWheelModel[0] != '\0')
	{
		PrecacheModel(wheelLayout.pszWheelModel);
		UTIL_PrecacheOther("tank_wheel_prop");
	}

	{
		static bool s_bPrecachingPairedVehicle = false;
		if (!s_bPrecachingPairedVehicle)
		{
			s_bPrecachingPairedVehicle = true;
			UTIL_PrecacheOther(GetPairedVehicleClassname());
			s_bPrecachingPairedVehicle = false;
		}
	}
	UTIL_PrecacheOther("tank_shell");
	UTIL_PrecacheOther("t72_shell");
	UTIL_PrecacheOther("tank_atgm_missile");
	UTIL_PrecacheOther("tank_collision_proxy");
	UTIL_PrecacheOther("tank_sub_collision_proxy");

	PrecacheScriptSound(GetPrimaryFireSound());
	PrecacheScriptSound(GetSecondaryFireSound());
	PrecacheScriptSound(GetPrimaryImpactSound());
	PrecacheScriptSound(GetEngineIdleSound());

	BaseClass::Precache();
}

void CNPC_TankBase::Spawn(void)
{
	Precache();

	if (GetModelName() == NULL_STRING || STRING(GetModelName())[0] == '\0')
	{
		SetModelName(AllocPooledString(GetDefaultModelName()));
	}
	SetModel(STRING(GetModelName()));

	SetHullType(HULL_LARGE);
	SetHullSizeNormal();
	UTIL_SetSize(this, GetHullMinsSize(), GetHullMaxsSize());

	SetSolid(SOLID_BBOX);
	AddSolidFlags(FSOLID_NOT_STANDABLE);
	SetMoveType(MOVETYPE_STEP);
	SetBloodColor(DONT_BLEED);
	m_takedamage = DAMAGE_YES;
	m_iHealth = m_iMaxHealth = GetMaxArmorHealth();

	if (HasSpawnFlags(SF_TANK_NO_PRIMARY_ATTACK) && HasSpawnFlags(SF_TANK_NO_SECONDARY_ATTACK))
	{
		m_bFiringDisabled = true;
	}
	if (HasSpawnFlags(SF_TANK_NOT_DRIVABLE))
	{
		m_bDrivable = false;
	}
	if (HasSpawnFlags(SF_TANK_FRIENDLY_TO_PLAYER))
	{
		m_bFriendlyToPlayer = true;
	}

	CapabilitiesClear();
	CapabilitiesAdd(bits_CAP_MOVE_GROUND | bits_CAP_SQUAD | bits_CAP_TURN_HEAD | bits_CAP_INNATE_RANGE_ATTACK1);
	if (GetSecondaryWeaponMode() != TANK_SEC_NONE)
	{
		CapabilitiesAdd(bits_CAP_INNATE_RANGE_ATTACK2);
	}

	SetDistLook(GetPrimaryMaxRange());
	m_flDistTooFar = GetPrimaryMaxRange();
	m_flFieldOfView = -1.0f;

	m_nAmmoTypeMG = GetAmmoDef()->Index("AR2");
	m_iSecondaryBurstRemaining = MAX(1, GetSecondaryBurstSize());
	m_flNextCannonTime = gpGlobals->curtime + 0.5f;
	m_flNextSecondaryTime = gpGlobals->curtime + 0.25f;

	NPCInit();
	UTIL_SetSize(this, GetHullMinsSize(), GetHullMaxsSize());

	Vector vecHullFwd;
	GetVectors(&vecHullFwd, NULL, NULL);
	AlignHullToGround(vecHullFwd, 1.0f);

	InitAttachmentsAndPoseParams();
	EnsureCollisionProxiesAndWheels();
	UpdateCollisionProxiesAndWheels(0.0f);
	StartEngineSound();
}

void CNPC_TankBase::Activate(void)
{
	BaseClass::Activate();
	InitAttachmentsAndPoseParams();
	EnsureCollisionProxiesAndWheels();
	UpdateCollisionProxiesAndWheels(0.0f);
}

void CNPC_TankBase::OnRestore(void)
{
	BaseClass::OnRestore();
	InitAttachmentsAndPoseParams();
	m_nAmmoTypeMG = GetAmmoDef()->Index("AR2");
	EnsureCollisionProxiesAndWheels();
	UpdateCollisionProxiesAndWheels(0.0f);
	StartEngineSound();
}

void CNPC_TankBase::UpdateOnRemove(void)
{
	DestroyCollisionProxiesAndWheels();
	StopEngineSound();
	BaseClass::UpdateOnRemove();
}

void CNPC_TankBase::EnsureCollisionProxiesAndWheels(void)
{
	if (m_lifeState != LIFE_ALIVE)
		return;

	if (!m_hHullProxy.Get())
	{
		m_hHullProxy = CTankCollisionProxy::Create(this, STRING(GetModelName()));
	}

	if (!m_hTurretProxy.Get())
	{
		Vector vecTMins = (GetPrimaryWeaponMode() == TANK_PRI_MG_ONLY) ? Vector(-24.0f, -24.0f, -14.0f) : Vector(-52.0f, -46.0f, -20.0f);
		Vector vecTMaxs = (GetPrimaryWeaponMode() == TANK_PRI_MG_ONLY) ? Vector(24.0f, 24.0f, 16.0f) : Vector(52.0f, 46.0f, 22.0f);
		m_hTurretProxy = CTankSubShadowProxy::Create(this, vecTMins, vecTMaxs);
	}

	if (HasBarrelShadowCollider() && !m_hBarrelProxy.Get())
	{
		m_hBarrelProxy = CTankSubShadowProxy::Create(this, Vector(-70.0f, -9.0f, -9.0f), Vector(70.0f, 9.0f, 9.0f));
	}

	if (VPhysicsGetObject())
	{
		if (m_hHullProxy.Get() && m_hHullProxy->VPhysicsGetObject())
			PhysDisableEntityCollisions(this, m_hHullProxy.Get());
		if (m_hTurretProxy.Get() && m_hTurretProxy->VPhysicsGetObject())
			PhysDisableEntityCollisions(this, m_hTurretProxy.Get());
		if (m_hBarrelProxy.Get() && m_hBarrelProxy->VPhysicsGetObject())
			PhysDisableEntityCollisions(this, m_hBarrelProxy.Get());
	}
	if (m_hHullProxy.Get() && m_hHullProxy->VPhysicsGetObject())
	{
		if (m_hTurretProxy.Get() && m_hTurretProxy->VPhysicsGetObject())
			PhysDisableEntityCollisions(m_hHullProxy.Get(), m_hTurretProxy.Get());
		if (m_hBarrelProxy.Get() && m_hBarrelProxy->VPhysicsGetObject())
			PhysDisableEntityCollisions(m_hHullProxy.Get(), m_hBarrelProxy.Get());
	}
	if (m_hTurretProxy.Get() && m_hBarrelProxy.Get() &&
		m_hTurretProxy->VPhysicsGetObject() && m_hBarrelProxy->VPhysicsGetObject())
	{
		PhysDisableEntityCollisions(m_hTurretProxy.Get(), m_hBarrelProxy.Get());
	}

	TankWheelLayout_t wheelLayout;
	if (GetWheelLayout(wheelLayout) && wheelLayout.pszWheelModel && wheelLayout.pszWheelModel[0] != '\0')
	{
		for (int i = 0; i < 4; i++)
		{
			if (!m_hWheelProps[i].Get())
			{
				m_hWheelProps[i] = CTankWheelProp::Create(this, wheelLayout.pszWheelModel);
				if (m_hWheelProps[i].Get())
				{
					m_hWheelProps[i]->m_nSkin = m_nSkin;
				}
			}
		}
	}
}

void CNPC_TankBase::UpdateCollisionProxiesAndWheels(float flInterval)
{
	if (m_hHullProxy.Get())
	{
		m_hHullProxy->SyncToTransform(GetAbsOrigin(), GetAbsAngles(), flInterval);
	}

	UpdateTankTurretAndBarrelProxies(
		this,
		GetTurretBoneName(),
		m_flTurretYaw,
		HasBarrelShadowCollider() ? m_nCannonMuzzleAttachment : -1,
		m_hTurretProxy.Get(),
		m_hBarrelProxy.Get(),
		flInterval);

	TankWheelLayout_t wheelLayout;
	if (GetWheelLayout(wheelLayout))
	{
		UpdateTankWheelProps(this, wheelLayout, m_hWheelProps, m_flSteerWheelAngle, m_flLeftWheelSpin);
	}
}

void CNPC_TankBase::DestroyCollisionProxiesAndWheels(void)
{
	if (m_hHullProxy.Get())
	{
		UTIL_Remove(m_hHullProxy.Get());
		m_hHullProxy = NULL;
	}
	if (m_hTurretProxy.Get())
	{
		UTIL_Remove(m_hTurretProxy.Get());
		m_hTurretProxy = NULL;
	}
	if (m_hBarrelProxy.Get())
	{
		UTIL_Remove(m_hBarrelProxy.Get());
		m_hBarrelProxy = NULL;
	}
	for (int i = 0; i < 4; i++)
	{
		if (m_hWheelProps[i].Get())
		{
			UTIL_Remove(m_hWheelProps[i].Get());
			m_hWheelProps[i] = NULL;
		}
	}
}

int CNPC_TankBase::ObjectCaps(void)
{
	int nCaps = BaseClass::ObjectCaps();
	if (m_bDrivable)
	{
		nCaps |= FCAP_IMPULSE_USE;
	}
	return nCaps;
}

void CNPC_TankBase::InitAttachmentsAndPoseParams(void)
{
	const char* pszPrimary = GetCannonAttachmentName();
	const char* pszCoax = GetCoaxAttachmentName();
	const char* pszRoof = GetRoofAttachmentName();
	const char* pszMissile = GetSecondaryMissileAttachmentName();

	m_nCannonMuzzleAttachment = (pszPrimary && pszPrimary[0]) ? LookupAttachment(pszPrimary) : -1;
	m_nCoaxMuzzleAttachment = (pszCoax && pszCoax[0]) ? LookupAttachment(pszCoax) : -1;
	m_nRoofMuzzleAttachment = (pszRoof && pszRoof[0]) ? LookupAttachment(pszRoof) : -1;
	m_nMissileMuzzleAttachment = (pszMissile && pszMissile[0]) ? LookupAttachment(pszMissile) : -1;

	m_nPoseCannonYaw = LookupPoseParameter(GetCannonYawPoseName());
	m_nPoseCannonPitch = LookupPoseParameter(GetCannonPitchPoseName());

	const char* pszMGYaw = GetMGYawPoseName();
	const char* pszMGPitch = GetMGPitchPoseName();
	m_nPoseMGYaw = (pszMGYaw && pszMGYaw[0]) ? LookupPoseParameter(pszMGYaw) : -1;
	m_nPoseMGPitch = (pszMGPitch && pszMGPitch[0]) ? LookupPoseParameter(pszMGPitch) : -1;

	m_nPoseSpinWheelsLeft = LookupPoseParameter("spin_wheels_left");
	m_nPoseSpinWheelsRight = LookupPoseParameter("spin_wheels_right");

	int nSusCount = clamp(GetSuspensionCount(), 0, TANK_MAX_SUSPENSION);
	char szAttach[64];
	char szPose[64];
	for (int i = 0; i < nSusCount; i++)
	{
		Q_snprintf(szAttach, sizeof(szAttach), "sus_left_attach_%d", i + 1);
		m_nSusLeftAttachment[i] = LookupAttachment(szAttach);

		Q_snprintf(szAttach, sizeof(szAttach), "sus_right_attach_%d", i + 1);
		m_nSusRightAttachment[i] = LookupAttachment(szAttach);

		Q_snprintf(szPose, sizeof(szPose), "suspension_left_%d", i + 1);
		m_nPoseSusLeft[i] = LookupPoseParameter(szPose);
		if (m_nPoseSusLeft[i] < 0 || !GetPoseParameterRange(m_nPoseSusLeft[i], m_flLeftSusMin[i], m_flLeftSusMax[i]))
		{
			m_flLeftSusMin[i] = GetDefaultSuspensionMin();
			m_flLeftSusMax[i] = GetDefaultSuspensionMax();
		}
		m_flLeftSus[i] = clamp(m_flLeftSus[i], m_flLeftSusMin[i], m_flLeftSusMax[i]);

		Q_snprintf(szPose, sizeof(szPose), "suspension_right_%d", i + 1);
		m_nPoseSusRight[i] = LookupPoseParameter(szPose);
		if (m_nPoseSusRight[i] < 0 || !GetPoseParameterRange(m_nPoseSusRight[i], m_flRightSusMin[i], m_flRightSusMax[i]))
		{
			m_flRightSusMin[i] = GetDefaultSuspensionMin();
			m_flRightSusMax[i] = GetDefaultSuspensionMax();
		}
		m_flRightSus[i] = clamp(m_flRightSus[i], m_flRightSusMin[i], m_flRightSusMax[i]);
	}
}

void CNPC_TankBase::GetVectors(Vector* pForward, Vector* pRight, Vector* pUp) const
{
	TankComputeVectors(EntityToWorldTransform(), GetForwardAxis(), pForward, pRight, pUp);
}

Vector CNPC_TankBase::HeadDirection2D(void)
{
	Vector vecDir = HeadDirection3D();
	vecDir.z = 0.0f;
	VectorNormalize(vecDir);
	return vecDir;
}

Vector CNPC_TankBase::HeadDirection3D(void)
{
	int nAttach = (m_nCannonMuzzleAttachment > 0) ? m_nCannonMuzzleAttachment : m_nCoaxMuzzleAttachment;
	if (nAttach > 0)
	{
		Vector vecPos, vecDir;
		GetAttachment(nAttach, vecPos, &vecDir);
		return vecDir;
	}

	Vector vecFwd;
	GetVectors(&vecFwd, NULL, NULL);
	return vecFwd;
}

Vector CNPC_TankBase::EyeDirection2D(void)
{
	return HeadDirection2D();
}

Vector CNPC_TankBase::EyeDirection3D(void)
{
	return HeadDirection3D();
}

Vector CNPC_TankBase::EyePosition(void)
{
	return WorldSpaceCenter() + Vector(0.0f, 0.0f, GetEyeHeightOffset());
}

Vector CNPC_TankBase::BodyTarget(const Vector& posSrc, bool bNoisy)
{
	return WorldSpaceCenter();
}

Vector CNPC_TankBase::GetActualShootPosition(const Vector& shootOrigin)
{
	int nAttach = (m_nCoaxMuzzleAttachment > 0) ? m_nCoaxMuzzleAttachment : m_nRoofMuzzleAttachment;
	if (nAttach > 0)
	{
		Vector vecPos;
		QAngle angDummy;
		GetAttachment(nAttach, vecPos, angDummy);
		return vecPos;
	}
	return EyePosition();
}

Vector CNPC_TankBase::GetActualShootTrajectory(const Vector& shootOrigin)
{
	if (GetEnemy())
	{
		Vector vecDir = GetEnemy()->BodyTarget(shootOrigin, false) - shootOrigin;
		VectorNormalize(vecDir);
		return vecDir;
	}
	return HeadDirection3D();
}

void CNPC_TankBase::DoImpactEffect(trace_t& tr, int nDamageType)
{
	UTIL_ImpactTrace(&tr, nDamageType, "HelicopterImpact");
}

void CNPC_TankBase::DoMuzzleFlash(void)
{
	int nAttach = (m_nCoaxMuzzleAttachment > 0) ? m_nCoaxMuzzleAttachment : m_nRoofMuzzleAttachment;
	if (nAttach > 0)
	{
		CEffectData data;
		data.m_nEntIndex = entindex();
		data.m_nAttachmentIndex = nAttach;
		data.m_flScale = 0.8f;
		DispatchEffect("ChopperMuzzleFlash", data);
	}
	BaseClass::DoMuzzleFlash();
}

Class_T CNPC_TankBase::Classify(void)
{
	if (m_iFactionClass > 0)
		return (Class_T)m_iFactionClass;

	return m_bFriendlyToPlayer ? CLASS_PLAYER_ALLY : CLASS_COMBINE;
}

Disposition_t CNPC_TankBase::IRelationType(CBaseEntity* pTarget)
{
	if (!pTarget)
		return D_NU;

	if (pTarget->GetOwnerEntity() == this)
		return D_LI;

	if (pTarget->IsPlayer() && m_bFriendlyToPlayer)
		return D_LI;

	return BaseClass::IRelationType(pTarget);
}

bool CNPC_TankBase::FInViewCone(const Vector& vecSpot)
{
	return true;
}

bool CNPC_TankBase::FVisible(const Vector& vecTarget, int traceMask, CBaseEntity** ppBlocker)
{
	if (m_lifeState != LIFE_ALIVE)
		return false;

	trace_t tr;
	CTraceFilterTank filter(this, COLLISION_GROUP_NONE);
	UTIL_TraceLine(EyePosition(), vecTarget, traceMask, &filter, &tr);

	if (ppBlocker)
	{
		*ppBlocker = tr.m_pEnt;
	}

	return (tr.fraction == 1.0f);
}

bool CNPC_TankBase::FVisible(CBaseEntity* pEntity, int traceMask, CBaseEntity** ppBlocker)
{
	if (!pEntity || m_lifeState != LIFE_ALIVE)
		return false;

	if (pEntity->GetOwnerEntity() == this)
		return false;

	if (GetAbsOrigin().DistTo(pEntity->GetAbsOrigin()) > GetPrimaryMaxRange())
		return false;

	trace_t tr;
	CTraceFilterTank filter(this, COLLISION_GROUP_NONE);
	UTIL_TraceLine(EyePosition(), pEntity->BodyTarget(EyePosition(), false), traceMask, &filter, &tr);

	if (ppBlocker)
	{
		*ppBlocker = tr.m_pEnt;
	}

	bool bVisible = (tr.fraction == 1.0f) || (tr.m_pEnt == pEntity) || (tr.m_pEnt && tr.m_pEnt->GetOwnerEntity() == pEntity);
	if (bVisible && pEntity == GetEnemy())
	{
		m_flTimeLastSeenEnemy = gpGlobals->curtime;
	}

	if (!bVisible && (pEntity->IsPlayer() || pEntity->Classify() == CLASS_BULLSEYE))
	{
		if ((gpGlobals->curtime - m_flTimeLastSeenEnemy) <= TANK_NPC_REMEMBER_TIME)
			return true;
	}

	return bVisible;
}

bool CNPC_TankBase::WeaponLOSCondition(const Vector& ownerPos, const Vector& targetPos, bool bSetConditions)
{
	if (m_lifeState != LIFE_ALIVE || m_bFiringDisabled)
		return false;

	return (ownerPos.DistTo(targetPos) <= GetPrimaryMaxRange());
}

void CNPC_TankBase::UpdateEfficiency(bool bInPVS)
{
	SetEfficiency((GetSleepState() != AISS_AWAKE) ? AIE_DORMANT : AIE_NORMAL);
	SetMoveEfficiency(AIME_NORMAL);
}

float CNPC_TankBase::MaxYawSpeed(void)
{
	return GetAIStationaryYawSpeed();
}

bool CNPC_TankBase::CanPlayerEnterTank(CBasePlayer* pPlayer) const
{
	if (!pPlayer || !pPlayer->IsAlive())
		return false;

	if (!m_bDrivable || m_lifeState != LIFE_ALIVE)
		return false;

	if (!m_bFriendlyToPlayer && const_cast<CNPC_TankBase*>(this)->IRelationType(pPlayer) == D_HT)
		return false;

	return true;
}

void CNPC_TankBase::Use(CBaseEntity* pActivator, CBaseEntity* pCaller, USE_TYPE useType, float value)
{
	CBasePlayer* pPlayer = ToBasePlayer(pActivator);
	if (pPlayer)
	{
		if (CanPlayerEnterTank(pPlayer))
		{
			SwapToDrivableVehicle(pPlayer);
		}
		else
		{
			pPlayer->PlayUseDenySound();
		}
		return;
	}

	BaseClass::Use(pActivator, pCaller, useType, value);
}

CTankDriveableBase* CNPC_TankBase::SwapToDrivableVehicle(CBasePlayer* pPlayer)
{
	if (!pPlayer)
		return NULL;

	CTankDriveableBase* pVehicle = (CTankDriveableBase*)CreateEntityByName(GetPairedVehicleClassname());
	if (!pVehicle)
		return NULL;

	pVehicle->SetAbsOrigin(GetAbsOrigin());
	pVehicle->SetAbsAngles(GetAbsAngles());

	if (GetModelName() != NULL_STRING && STRING(GetModelName())[0] != '\0')
	{
		pVehicle->SetModelName(GetModelName());
	}
	else
	{
		pVehicle->SetModelName(AllocPooledString(pVehicle->GetDefaultModelName()));
	}

	const char* pszScript = (m_iszVehicleScript != NULL_STRING && STRING(m_iszVehicleScript)[0] != '\0') ? STRING(m_iszVehicleScript) : GetDefaultVehicleScript();
	pVehicle->KeyValue("VehicleScript", pszScript);
	pVehicle->KeyValue("Drivable", m_bDrivable ? "1" : "0");
	pVehicle->KeyValue("SwapToNPCOnExit", "1");

	char szClass[16];
	Q_snprintf(szClass, sizeof(szClass), "%d", m_iFactionClass);
	pVehicle->KeyValue("FactionClass", szClass);

	DestroyCollisionProxiesAndWheels();

	DispatchSpawn(pVehicle);
	pVehicle->Activate();
	pVehicle->ConfigureFromNPC(this);

	if (pPlayer->IsInAVehicle())
	{
		pPlayer->LeaveVehicle();
	}

	pVehicle->ResetUseKey(pPlayer);
	pPlayer->GetInVehicle(pVehicle->GetServerVehicle(), VEHICLE_ROLE_DRIVER);

	m_OnPlayerEnter.FireOutput(pPlayer, this);

	StopEngineSound();
	UTIL_Remove(this);

	return pVehicle;
}

void CNPC_TankBase::ConfigureFromVehicle(CTankDriveableBase* pVehicle)
{
	if (!pVehicle)
		return;

	m_nSkin = pVehicle->m_nSkin;
	m_nBody = pVehicle->m_nBody;
	m_iMaxHealth = pVehicle->GetMaxHealth() > 0 ? pVehicle->GetMaxHealth() : GetMaxArmorHealth();
	m_iHealth = clamp(pVehicle->GetHealth(), 1, m_iMaxHealth);

	m_flTurretYaw = pVehicle->GetTurretYaw();
	m_flTurretPitch = clamp(pVehicle->GetTurretPitch(), GetCannonPitchMin(), GetCannonPitchMax());
	m_flMGYaw = pVehicle->GetMGYaw();
	m_flMGPitch = clamp(pVehicle->GetMGPitch(), GetMGPitchMin(), GetMGPitchMax());

	if (m_nPoseCannonYaw >= 0)
		SetPoseParameter(m_nPoseCannonYaw, m_flTurretYaw);
	if (m_nPoseCannonPitch >= 0)
		SetPoseParameter(m_nPoseCannonPitch, m_flTurretPitch);
	if (m_nPoseMGYaw >= 0)
		SetPoseParameter(m_nPoseMGYaw, m_flMGYaw);
	if (m_nPoseMGPitch >= 0)
		SetPoseParameter(m_nPoseMGPitch, m_flMGPitch);

	UpdateCollisionProxiesAndWheels(0.0f);
}

void CNPC_TankBase::PrescheduleThink(void)
{
	BaseClass::PrescheduleThink();

	if (m_lifeState != LIFE_ALIVE)
		return;

	float flInterval = gpGlobals->frametime;
	if (flInterval <= 0.0f)
		flInterval = TICK_INTERVAL;

	CBaseEntity* pTarget = m_hSpecificCannonTarget.Get();
	if (!pTarget)
		pTarget = GetEnemy();

	if (pTarget)
	{
		Vector vecTargetPos = pTarget->BodyTarget(EyePosition(), false);
		AimTurretAtWorldPos(vecTargetPos, flInterval);
	}
	else
	{
		m_flTurretYaw = UTIL_ApproachAngle(0.0f, m_flTurretYaw, 18.0f * flInterval);
		if (m_flTurretYaw > 180.0f)
			m_flTurretYaw -= 360.0f;
		else if (m_flTurretYaw < -180.0f)
			m_flTurretYaw += 360.0f;

		m_flTurretPitch = Approach(0.0f, m_flTurretPitch, 12.0f * flInterval);
		m_flMGYaw = m_flTurretYaw;
		m_flMGPitch = m_flTurretPitch;

		if (m_nPoseCannonYaw >= 0)
			SetPoseParameter(m_nPoseCannonYaw, m_flTurretYaw);
		if (m_nPoseCannonPitch >= 0)
			SetPoseParameter(m_nPoseCannonPitch, m_flTurretPitch);
		if (m_nPoseMGYaw >= 0)
			SetPoseParameter(m_nPoseMGYaw, m_flMGYaw);
		if (m_nPoseMGPitch >= 0)
			SetPoseParameter(m_nPoseMGPitch, m_flMGPitch);
	}

	if (!GetNavigator()->IsGoalActive())
	{
		Vector vecHullFwd;
		GetVectors(&vecHullFwd, NULL, NULL);
		AlignHullToGround(vecHullFwd, flInterval);

		m_eMoveMode = TANK_MOVE_IDLE;
		m_flCurrentSpeed = Approach(0.0f, m_flCurrentSpeed, TANK_NPC_BRAKE_DECEL * flInterval);
		m_flCurrentYawRate = Approach(0.0f, m_flCurrentYawRate, TANK_NPC_YAW_ACCEL * flInterval);
		m_flSteerWheelAngle = Approach(0.0f, m_flSteerWheelAngle, 90.0f * flInterval);
		UpdateVisualWheelsAndSuspension(flInterval, m_flCurrentSpeed, m_flCurrentYawRate);
		UpdateEngineSound(m_flCurrentSpeed);
	}

	UpdateCollisionProxiesAndWheels(flInterval);
}

bool CNPC_TankBase::OverrideMoveFacing(const AILocalMoveGoal_t& move, float flInterval)
{
	return true;
}

bool CNPC_TankBase::OverrideMove(float flInterval)
{
	if (IsInAScript())
		return false;

	if (flInterval <= 0.0f)
		flInterval = TICK_INTERVAL;

	if (!GetNavigator()->IsGoalActive())
		return true;

	Vector vecWaypoint = GetNavigator()->GetCurWaypointPos();
	Vector vecDelta = vecWaypoint - GetAbsOrigin();
	float flDist2D = vecDelta.Length2D();

	float flGoalTolerance = GetNavigator()->CurWaypointIsGoal() ? 72.0f : 56.0f;
	if (flDist2D <= flGoalTolerance)
	{
		if (GetNavigator()->CurWaypointIsGoal())
		{
			GetNavigator()->StopMoving();
			TaskMovementComplete();
			m_eMoveMode = TANK_MOVE_IDLE;
			m_flCurrentSpeed = Approach(0.0f, m_flCurrentSpeed, TANK_NPC_BRAKE_DECEL * flInterval);
			m_flCurrentYawRate = Approach(0.0f, m_flCurrentYawRate, TANK_NPC_YAW_ACCEL * flInterval);
			m_flSteerWheelAngle = Approach(0.0f, m_flSteerWheelAngle, 90.0f * flInterval);
			UpdateVisualWheelsAndSuspension(flInterval, m_flCurrentSpeed, m_flCurrentYawRate);
			UpdateEngineSound(m_flCurrentSpeed);
			UpdateCollisionProxiesAndWheels(flInterval);
			return true;
		}
		else
		{
			GetNavigator()->AdvancePath();
			vecWaypoint = GetNavigator()->GetCurWaypointPos();
			vecDelta = vecWaypoint - GetAbsOrigin();
			flDist2D = vecDelta.Length2D();
		}
	}

	if (flDist2D < 1.0f)
		return true;

	float flTargetWorldYaw = UTIL_VecToYaw(vecDelta);
	float flDesiredEntYaw = UTIL_AngleMod(flTargetWorldYaw + TankGetHullYawOffset(GetForwardAxis()));

	QAngle angCur = GetAbsAngles();
	float flYawDiffFwd = AngleDiff(flDesiredEntYaw, angCur.y);
	float flAbsYawError = fabs(flYawDiffFwd);
	bool bIsFinalGoal = GetNavigator()->CurWaypointIsGoal();

	Vector vecHullFwd;
	GetVectors(&vecHullFwd, NULL, NULL);
	vecHullFwd.z = 0.0f;
	if (vecHullFwd.LengthSqr() > 0.001f)
	{
		VectorNormalize(vecHullFwd);
	}

	CTraceFilterTank filter(this, COLLISION_GROUP_NONE);
	float flMaxFwdSpeed = GetAIMaxSpeed();
	float flMaxRevSpeed = GetAIReverseSpeed();
	float flMovingYaw = GetAIMovingYawSpeed();
	float flStationaryYaw = GetAIStationaryYawSpeed();

	float flDesiredYawRate = 0.0f;

	if (GetMobilityMode() == TANK_MOBILITY_WHEELED_4X4)
	{
		// 4x4 Wheeled AI: 3-point reverse if rear target or tight angle blocked, otherwise Ackermann steer
		bool bShouldReverse = (flAbsYawError >= 120.0f) && (flDist2D <= 320.0f || bIsFinalGoal);
		if (bShouldReverse)
		{
			Vector vecStartRear = GetAbsOrigin() + Vector(0.0f, 0.0f, StepHeight());
			Vector vecEndRear = vecStartRear - vecHullFwd * 120.0f;
			trace_t trRear;
			UTIL_TraceHull(vecStartRear, vecEndRear, GetHullMins(), GetHullMaxs(), MASK_NPCSOLID, &filter, &trRear);
			bShouldReverse = (!trRear.startsolid && trRear.fraction >= 0.75f);
		}

		TankWheelLayout_t layout;
		float flMaxSteer = GetWheelLayout(layout) ? layout.flMaxSteerAngle : 32.0f;

		if (bShouldReverse)
		{
			m_eMoveMode = TANK_MOVE_REVERSE;
			float flRearYawDiff = AngleDiff(UTIL_AngleMod(flDesiredEntYaw + 180.0f), angCur.y);
			flDesiredYawRate = clamp(flRearYawDiff / flInterval, -flMovingYaw, flMovingYaw);
			m_flCurrentSpeed = Approach(-flMaxRevSpeed, m_flCurrentSpeed, TANK_NPC_ACCEL * flInterval);
			m_flSteerWheelAngle = Approach(clamp(-flRearYawDiff, -flMaxSteer, flMaxSteer), m_flSteerWheelAngle, 140.0f * flInterval);
		}
		else
		{
			m_eMoveMode = TANK_MOVE_FORWARD;
			float flTurnScale = clamp(fabs(m_flCurrentSpeed) / MAX(1.0f, flMaxFwdSpeed), 0.35f, 1.0f);
			flDesiredYawRate = clamp(flYawDiffFwd / flInterval, -flMovingYaw * flTurnScale, flMovingYaw * flTurnScale);
			float flSpeedFactor = (flAbsYawError > 70.0f) ? 0.55f : 1.0f;
			m_flCurrentSpeed = Approach(flMaxFwdSpeed * flSpeedFactor, m_flCurrentSpeed, TANK_NPC_ACCEL * flInterval);
			m_flSteerWheelAngle = Approach(clamp(flYawDiffFwd, -flMaxSteer, flMaxSteer), m_flSteerWheelAngle, 140.0f * flInterval);
		}
	}
	else
	{
		// Tracked 3-zone AI decision
		bool bCanReverseShort = false;
		if (bIsFinalGoal && flDist2D <= TANK_NPC_REVERSE_MAX_DIST && flAbsYawError >= TANK_NPC_REVERSE_CONE_DEG)
		{
			float flCheckDist = MIN(flDist2D, 140.0f);
			Vector vecStartRear = GetAbsOrigin() + Vector(0.0f, 0.0f, StepHeight());
			Vector vecEndRear = vecStartRear - vecHullFwd * flCheckDist;
			trace_t trRearCheck;
			UTIL_TraceHull(vecStartRear, vecEndRear, GetHullMins(), GetHullMaxs(), MASK_NPCSOLID, &filter, &trRearCheck);
			bCanReverseShort = (!trRearCheck.startsolid && trRearCheck.fraction >= 0.85f);
		}

		if (bCanReverseShort)
		{
			m_eMoveMode = TANK_MOVE_REVERSE;
		}
		else
		{
			if (m_eMoveMode == TANK_MOVE_REVERSE)
			{
				m_eMoveMode = TANK_MOVE_PIVOT;
			}
			else if (m_eMoveMode == TANK_MOVE_PIVOT)
			{
				if (flAbsYawError <= TANK_NPC_PIVOT_EXIT_DEG)
				{
					m_eMoveMode = TANK_MOVE_FORWARD;
				}
			}
			else
			{
				m_eMoveMode = (flAbsYawError > TANK_NPC_PIVOT_ENTER_DEG) ? TANK_MOVE_PIVOT : TANK_MOVE_FORWARD;
			}
		}

		if (m_eMoveMode == TANK_MOVE_REVERSE)
		{
			float flRearAlignedEntYaw = UTIL_AngleMod(flDesiredEntYaw + 180.0f);
			float flRearYawDiff = AngleDiff(flRearAlignedEntYaw, angCur.y);
			flDesiredYawRate = clamp(flRearYawDiff / flInterval, -flMovingYaw, flMovingYaw);
			m_flCurrentSpeed = Approach(-flMaxRevSpeed, m_flCurrentSpeed, TANK_NPC_ACCEL * flInterval);
		}
		else if (m_eMoveMode == TANK_MOVE_PIVOT)
		{
			m_flCurrentSpeed = Approach(0.0f, m_flCurrentSpeed, TANK_NPC_BRAKE_DECEL * flInterval);
			flDesiredYawRate = clamp(flYawDiffFwd / flInterval, -flStationaryYaw, flStationaryYaw);
		}
		else
		{
			flDesiredYawRate = clamp(flYawDiffFwd / flInterval, -flMovingYaw, flMovingYaw);
			m_flCurrentSpeed = Approach(flMaxFwdSpeed, m_flCurrentSpeed, TANK_NPC_ACCEL * flInterval);
		}
	}

	m_flCurrentYawRate = Approach(flDesiredYawRate, m_flCurrentYawRate, TANK_NPC_YAW_ACCEL * flInterval);
	angCur.y = UTIL_AngleMod(angCur.y + m_flCurrentYawRate * flInterval);
	SetAbsAngles(angCur);

	GetVectors(&vecHullFwd, NULL, NULL);
	vecHullFwd.z = 0.0f;
	if (vecHullFwd.LengthSqr() > 0.001f)
	{
		VectorNormalize(vecHullFwd);
	}

	Vector vecStep = vecHullFwd * (m_flCurrentSpeed * flInterval);
	Vector vecStart = GetAbsOrigin();
	Vector vecRaisedStart = vecStart + Vector(0.0f, 0.0f, StepHeight());
	Vector vecRaisedEnd = vecRaisedStart + vecStep;

	trace_t trMove;
	UTIL_TraceHull(vecRaisedStart, vecRaisedEnd, GetHullMins(), GetHullMaxs(), MASK_NPCSOLID, &filter, &trMove);

	Vector vecNewPos = trMove.endpos;
	if (trMove.fraction < 1.0f && trMove.plane.normal.z < 0.7f)
	{
		Vector vecSlide = vecStep - trMove.plane.normal * DotProduct(vecStep, trMove.plane.normal);
		vecSlide.z = 0.0f;
		UTIL_TraceHull(vecRaisedStart, vecRaisedStart + vecSlide * 0.5f, GetHullMins(), GetHullMaxs(), MASK_NPCSOLID, &filter, &trMove);
		vecNewPos = trMove.endpos;
	}

	trace_t trDown;
	UTIL_TraceHull(vecNewPos, vecNewPos - Vector(0.0f, 0.0f, StepHeight() + 48.0f), GetHullMins(), GetHullMaxs(), MASK_NPCSOLID, &filter, &trDown);
	if (!trDown.startsolid && trDown.fraction < 1.0f)
	{
		SetAbsOrigin(trDown.endpos);
	}
	else
	{
		Vector vecFlat = vecNewPos;
		vecFlat.z = vecStart.z;
		SetAbsOrigin(vecFlat);
	}

	AlignHullToGround(vecHullFwd, flInterval);
	UpdateVisualWheelsAndSuspension(flInterval, m_flCurrentSpeed, m_flCurrentYawRate);
	UpdateEngineSound(MAX(fabs(m_flCurrentSpeed), fabs(m_flCurrentYawRate) * 3.0f));
	UpdateCollisionProxiesAndWheels(flInterval);

	if (gpGlobals->curtime >= m_flDangerSoundTime)
	{
		Vector vecWarnDir = (m_flCurrentSpeed < -10.0f) ? -vecHullFwd : vecHullFwd;
		CSoundEnt::InsertSound(SOUND_DANGER, GetAbsOrigin() + vecWarnDir * 420.0f, 360, 0.2f, this);
		m_flDangerSoundTime = gpGlobals->curtime + 0.3f;
	}

	return true;
}

void CNPC_TankBase::AlignHullToGround(const Vector& vecForward, float flInterval)
{
	Vector vecFlatFwd = vecForward;
	vecFlatFwd.z = 0.0f;
	if (vecFlatFwd.LengthSqr() < 0.001f)
		return;
	VectorNormalize(vecFlatFwd);

	Vector vecFlatRight = CrossProduct(vecFlatFwd, Vector(0.0f, 0.0f, 1.0f));
	VectorNormalize(vecFlatRight);

	float flFwdDist = GetSlopeFrontDist();
	float flRearDist = GetSlopeRearDist();
	float flSideDist = GetSlopeSideDist();

	Vector vecFrontOrigin = GetAbsOrigin() + vecFlatFwd * flFwdDist + Vector(0.0f, 0.0f, 36.0f);
	Vector vecRearOrigin = GetAbsOrigin() - vecFlatFwd * flRearDist + Vector(0.0f, 0.0f, 36.0f);
	Vector vecLeftOrigin = GetAbsOrigin() - vecFlatRight * flSideDist + Vector(0.0f, 0.0f, 36.0f);
	Vector vecRightOrigin = GetAbsOrigin() + vecFlatRight * flSideDist + Vector(0.0f, 0.0f, 36.0f);

	CTraceFilterTank filter(this, COLLISION_GROUP_NONE);
	trace_t trF, trB, trL, trR;
	UTIL_TraceLine(vecFrontOrigin, vecFrontOrigin - Vector(0, 0, 72), MASK_SOLID_BRUSHONLY, &filter, &trF);
	UTIL_TraceLine(vecRearOrigin, vecRearOrigin - Vector(0, 0, 72), MASK_SOLID_BRUSHONLY, &filter, &trB);
	UTIL_TraceLine(vecLeftOrigin, vecLeftOrigin - Vector(0, 0, 72), MASK_SOLID_BRUSHONLY, &filter, &trL);
	UTIL_TraceLine(vecRightOrigin, vecRightOrigin - Vector(0, 0, 72), MASK_SOLID_BRUSHONLY, &filter, &trR);

	float flPitchSlope = 0.0f;
	float flRollSlope = 0.0f;

	if (trF.fraction < 1.0f && trB.fraction < 1.0f)
	{
		float flDZ = trF.endpos.z - trB.endpos.z;
		flPitchSlope = clamp(atan2f(flDZ, flFwdDist + flRearDist), DEG2RAD(-25.0f), DEG2RAD(25.0f));
	}
	if (trL.fraction < 1.0f && trR.fraction < 1.0f)
	{
		float flDZ = trR.endpos.z - trL.endpos.z;
		flRollSlope = clamp(atan2f(flDZ, flSideDist * 2.0f), DEG2RAD(-20.0f), DEG2RAD(20.0f));
	}

	Vector vecAlignedForward = vecFlatFwd * cosf(flPitchSlope) + Vector(0.0f, 0.0f, sinf(flPitchSlope));
	Vector vecAlignedRight = vecFlatRight * cosf(flRollSlope) + Vector(0.0f, 0.0f, sinf(flRollSlope));
	Vector vecAlignedUp = CrossProduct(vecAlignedRight, vecAlignedForward);
	VectorNormalize(vecAlignedUp);
	vecAlignedRight = CrossProduct(vecAlignedForward, vecAlignedUp);
	VectorNormalize(vecAlignedRight);

	matrix3x4_t matTarget;
	TankBuildGroundMatrix(vecAlignedForward, vecAlignedRight, vecAlignedUp, GetForwardAxis(), matTarget);

	QAngle angTarget;
	MatrixAngles(matTarget, angTarget);

	QAngle ang = GetAbsAngles();
	ang.x = ApproachAngle(angTarget.x, ang.x, 45.0f * flInterval);
	ang.z = ApproachAngle(angTarget.z, ang.z, 45.0f * flInterval);
	SetAbsAngles(ang);
}

void CNPC_TankBase::UpdateVisualWheelsAndSuspension(float flInterval, float flForwardSpeed, float flYawRate)
{
	float flLeftLinear = flForwardSpeed;
	float flRightLinear = flForwardSpeed;

	if (GetMobilityMode() == TANK_MOBILITY_TRACKED)
	{
		float flTurnLinearSpeed = DEG2RAD(flYawRate) * GetTrackHalfWidth();
		flLeftLinear = flForwardSpeed - flTurnLinearSpeed;
		flRightLinear = flForwardSpeed + flTurnLinearSpeed;
	}

	m_flLeftTrackSpeed = flLeftLinear;
	m_flRightTrackSpeed = flRightLinear;

	float flWheelRadius = TANK_WHEEL_RADIUS_INCHES;
	TankWheelLayout_t wheelLayout;
	if (GetWheelLayout(wheelLayout))
	{
		flWheelRadius = MAX(6.0f, wheelLayout.flWheelRadius);
	}

	m_flLeftWheelSpin = UTIL_AngleMod(m_flLeftWheelSpin + RAD2DEG(flLeftLinear / flWheelRadius) * flInterval);
	m_flRightWheelSpin = UTIL_AngleMod(m_flRightWheelSpin + RAD2DEG(flRightLinear / flWheelRadius) * flInterval);

	if (m_flLeftWheelSpin > 180.0f)
		m_flLeftWheelSpin -= 360.0f;
	if (m_flRightWheelSpin > 180.0f)
		m_flRightWheelSpin -= 360.0f;

	if (m_nPoseSpinWheelsLeft >= 0)
		SetPoseParameter(m_nPoseSpinWheelsLeft, m_flLeftWheelSpin);
	if (m_nPoseSpinWheelsRight >= 0)
		SetPoseParameter(m_nPoseSpinWheelsRight, m_flRightWheelSpin);

	int nSusCount = clamp(GetSuspensionCount(), 0, TANK_MAX_SUSPENSION);
	if (nSusCount > 0)
	{
		CTraceFilterTank filter(this, COLLISION_GROUP_NONE);
		for (int i = 0; i < nSusCount; i++)
		{
			if (m_nSusLeftAttachment[i] > 0 && m_nPoseSusLeft[i] >= 0)
			{
				Vector vecPos;
				QAngle angDummy;
				GetAttachment(m_nSusLeftAttachment[i], vecPos, angDummy);

				trace_t tr;
				UTIL_TraceLine(vecPos + Vector(0, 0, 12.0f), vecPos - Vector(0, 0, 20.0f), MASK_SOLID_BRUSHONLY, &filter, &tr);
				float flTarget = (tr.fraction < 1.0f) ? RemapValClamped(tr.fraction, 0.0f, 1.0f, m_flLeftSusMax[i], m_flLeftSusMin[i]) : m_flLeftSusMin[i];
				float flRate = MAX(35.0f, (m_flLeftSusMax[i] - m_flLeftSusMin[i]) * 4.0f);
				m_flLeftSus[i] = Approach(flTarget, m_flLeftSus[i], flRate * flInterval);
				SetPoseParameter(m_nPoseSusLeft[i], m_flLeftSus[i]);
			}

			if (m_nSusRightAttachment[i] > 0 && m_nPoseSusRight[i] >= 0)
			{
				Vector vecPos;
				QAngle angDummy;
				GetAttachment(m_nSusRightAttachment[i], vecPos, angDummy);

				trace_t tr;
				UTIL_TraceLine(vecPos + Vector(0, 0, 12.0f), vecPos - Vector(0, 0, 20.0f), MASK_SOLID_BRUSHONLY, &filter, &tr);
				float flTarget = (tr.fraction < 1.0f) ? RemapValClamped(tr.fraction, 0.0f, 1.0f, m_flRightSusMax[i], m_flRightSusMin[i]) : m_flRightSusMin[i];
				float flRate = MAX(35.0f, (m_flRightSusMax[i] - m_flRightSusMin[i]) * 4.0f);
				m_flRightSus[i] = Approach(flTarget, m_flRightSus[i], flRate * flInterval);
				SetPoseParameter(m_nPoseSusRight[i], m_flRightSus[i]);
			}
		}
	}
}

void CNPC_TankBase::AimTurretAtWorldPos(const Vector& vecTarget, float flInterval)
{
	Vector vecFwd, vecRight, vecUp;
	GetVectors(&vecFwd, &vecRight, &vecUp);

	Vector vecPivot = GetAbsOrigin() + vecUp * 64.0f;
	Vector vecDelta = vecTarget - vecPivot;

	float flFwd = DotProduct(vecDelta, vecFwd);
	float flRight = DotProduct(vecDelta, vecRight);
	float flUp = DotProduct(vecDelta, vecUp);

	float flDesiredYaw = RAD2DEG(atan2f(-flRight, flFwd));
	float flHorizDist = sqrtf(flFwd * flFwd + flRight * flRight);
	float flDesiredPitch = RAD2DEG(atan2f(flUp, MAX(1.0f, flHorizDist)));

	float flClampedCannonPitch = clamp(flDesiredPitch, GetCannonPitchMin(), GetCannonPitchMax());
	float flClampedMGPitch = clamp(flDesiredPitch, GetMGPitchMin(), GetMGPitchMax());

	m_flTurretYaw = UTIL_ApproachAngle(flDesiredYaw, m_flTurretYaw, GetTurretYawSpeed() * flInterval);
	if (m_flTurretYaw > 180.0f)
		m_flTurretYaw -= 360.0f;
	else if (m_flTurretYaw < -180.0f)
		m_flTurretYaw += 360.0f;

	m_flTurretPitch = Approach(flClampedCannonPitch, m_flTurretPitch, GetTurretPitchSpeed() * flInterval);

	m_flMGYaw = UTIL_ApproachAngle(flDesiredYaw, m_flMGYaw, 130.0f * flInterval);
	if (m_flMGYaw > 180.0f)
		m_flMGYaw -= 360.0f;
	else if (m_flMGYaw < -180.0f)
		m_flMGYaw += 360.0f;

	m_flMGPitch = Approach(flClampedMGPitch, m_flMGPitch, 85.0f * flInterval);

	if (m_nPoseCannonYaw >= 0)
		SetPoseParameter(m_nPoseCannonYaw, m_flTurretYaw);
	if (m_nPoseCannonPitch >= 0)
		SetPoseParameter(m_nPoseCannonPitch, m_flTurretPitch);
	if (m_nPoseMGYaw >= 0)
		SetPoseParameter(m_nPoseMGYaw, m_flMGYaw);
	if (m_nPoseMGPitch >= 0)
		SetPoseParameter(m_nPoseMGPitch, m_flMGPitch);

	OnAdditionalWeaponsAim(vecTarget, flDesiredYaw, flDesiredPitch, flInterval);

	m_bCannonInCone = (fabs(AngleDiff(flDesiredYaw, m_flTurretYaw)) < 8.0f) &&
		(fabs(flClampedCannonPitch - m_flTurretPitch) < 6.0f);

	if (GetSecondaryWeaponMode() == TANK_SEC_ATGM)
	{
		m_bSecondaryInCone = m_bCannonInCone;
	}
	else
	{
		m_bSecondaryInCone = (fabs(AngleDiff(flDesiredYaw, m_flMGYaw)) < 12.0f) &&
			(fabs(flClampedMGPitch - m_flMGPitch) < 8.0f);
	}
}

bool CNPC_TankBase::FCanCheckAttacks(void)
{
	if (m_bFiringDisabled || m_lifeState != LIFE_ALIVE)
		return false;

	return BaseClass::FCanCheckAttacks();
}

int CNPC_TankBase::RangeAttack1Conditions(float flDot, float flDist)
{
	if (HasSpawnFlags(SF_TANK_NO_PRIMARY_ATTACK) || m_bFiringDisabled)
		return COND_NONE;

	if (!HasCondition(COND_SEE_ENEMY))
		return COND_NONE;

	if (!m_bCannonInCone)
		return COND_NONE;

	if (gpGlobals->curtime < m_flNextCannonTime)
		return COND_NONE;

	if (flDist < GetPrimaryMinRange() || flDist > GetPrimaryMaxRange())
		return COND_NONE;

	return COND_CAN_RANGE_ATTACK1;
}

int CNPC_TankBase::RangeAttack2Conditions(float flDot, float flDist)
{
	if (GetSecondaryWeaponMode() == TANK_SEC_NONE)
		return COND_NONE;

	if (HasSpawnFlags(SF_TANK_NO_SECONDARY_ATTACK) || m_bFiringDisabled)
		return COND_NONE;

	if (!HasCondition(COND_SEE_ENEMY))
		return COND_NONE;

	if (!m_bSecondaryInCone)
		return COND_NONE;

	if (gpGlobals->curtime < m_flNextSecondaryTime)
		return COND_NONE;

	if (flDist > GetSecondaryMaxRange())
		return COND_NONE;

	return COND_CAN_RANGE_ATTACK2;
}

int CNPC_TankBase::SelectSchedule(void)
{
	if (m_hSpecificCannonTarget.Get() != NULL && gpGlobals->curtime >= m_flNextCannonTime)
		return SCHED_TANK_RANGE_ATTACK1;

	if (m_NPCState == NPC_STATE_COMBAT && GetEnemy() && HasCondition(COND_SEE_ENEMY))
	{
		if (HasCondition(COND_CAN_RANGE_ATTACK1))
			return SCHED_TANK_RANGE_ATTACK1;

		if (HasCondition(COND_CAN_RANGE_ATTACK2))
			return SCHED_TANK_RANGE_ATTACK2;

		float flEnemyDist = EnemyDistance(GetEnemy());
		if (!IsInAScript() && !HasCondition(COND_RECEIVED_ORDERS) && flEnemyDist <= GetPrimaryMaxRange())
			return SCHED_TANK_COMBAT_FACE;
	}

	return BaseClass::SelectSchedule();
}

int CNPC_TankBase::TranslateSchedule(int scheduleType)
{
	switch (scheduleType)
	{
	case SCHED_RANGE_ATTACK1:
		return SCHED_TANK_RANGE_ATTACK1;
	case SCHED_RANGE_ATTACK2:
		return SCHED_TANK_RANGE_ATTACK2;
	case SCHED_COMBAT_FACE:
		return SCHED_TANK_COMBAT_FACE;
	}

	return BaseClass::TranslateSchedule(scheduleType);
}

void CNPC_TankBase::StartTask(const Task_t* pTask)
{
	switch (pTask->iTask)
	{
	case TASK_TANK_AIM_TURRET:
		SetWait(0.2f);
		break;

	case TASK_TANK_FIRE_PRIMARY:
	{
		Vector vecOverride;
		const Vector* pOverride = NULL;
		if (m_hSpecificCannonTarget.Get())
		{
			vecOverride = m_hSpecificCannonTarget->BodyTarget(EyePosition(), false);
			pOverride = &vecOverride;
			m_hSpecificCannonTarget = NULL;
		}
		FirePrimaryWeapon(pOverride);
		TaskComplete();
		break;
	}

	case TASK_TANK_FIRE_SECONDARY:
		FireSecondaryWeapon(NULL);
		TaskComplete();
		break;

	default:
		BaseClass::StartTask(pTask);
		break;
	}
}

void CNPC_TankBase::RunTask(const Task_t* pTask)
{
	switch (pTask->iTask)
	{
	case TASK_TANK_AIM_TURRET:
		if (m_bCannonInCone || IsWaitFinished())
		{
			TaskComplete();
		}
		break;

	default:
		BaseClass::RunTask(pTask);
		break;
	}
}

void CNPC_TankBase::FirePrimaryWeapon(const Vector* pOverrideTarget)
{
	if (gpGlobals->curtime < m_flNextCannonTime)
		return;

	TankPrimaryMode_t eMode = GetPrimaryWeaponMode();

	if (eMode == TANK_PRI_MG_ONLY)
	{
		m_flNextCannonTime = gpGlobals->curtime + MAX(0.05f, GetPrimaryCooldown());

		int nAttach = (m_nCoaxMuzzleAttachment > 0) ? m_nCoaxMuzzleAttachment : m_nRoofMuzzleAttachment;
		Vector vecMuzzlePos = EyePosition();
		Vector vecMuzzleDir = HeadDirection3D();
		if (nAttach > 0)
		{
			GetAttachment(nAttach, vecMuzzlePos, &vecMuzzleDir);
		}

		if (pOverrideTarget)
		{
			vecMuzzleDir = *pOverrideTarget - vecMuzzlePos;
			VectorNormalize(vecMuzzleDir);
		}
		else if (GetEnemy())
		{
			Vector vecAim = GetEnemy()->BodyTarget(vecMuzzlePos, true) - vecMuzzlePos;
			VectorNormalize(vecAim);
			if (DotProduct(vecAim, vecMuzzleDir) > 0.7f)
			{
				vecMuzzleDir = vecAim;
			}
		}

		if (m_nAmmoTypeMG < 0)
		{
			m_nAmmoTypeMG = GetAmmoDef()->Index("AR2");
		}

		FireBulletsInfo_t info(1, vecMuzzlePos + vecMuzzleDir * 12.0f, vecMuzzleDir, VECTOR_CONE_3DEGREES, MAX_TRACE_LENGTH, m_nAmmoTypeMG);
		info.m_flDamage = GetPrimaryDamage();
		info.m_iTracerFreq = 1;
		info.m_pAttacker = this;
		info.m_pAdditionalIgnoreEnt = this;
		FireBullets(info);

		DoMuzzleFlash();
		EmitSound(GetPrimaryFireSound());
		CSoundEnt::InsertSound(SOUND_COMBAT, vecMuzzlePos, 640, 0.25f, this);
		m_OnFiredMG.FireOutput(this, this);
		return;
	}

	bool bIsAutocannon = (eMode == TANK_PRI_AUTOCANNON);
	m_flNextCannonTime = gpGlobals->curtime + MAX(0.05f, GetPrimaryCooldown());

	Vector vecMuzzlePos = EyePosition();
	Vector vecMuzzleDir = HeadDirection3D();

	if (m_nCannonMuzzleAttachment > 0)
	{
		GetAttachment(m_nCannonMuzzleAttachment, vecMuzzlePos, &vecMuzzleDir);
	}

	if (pOverrideTarget)
	{
		vecMuzzleDir = *pOverrideTarget - vecMuzzlePos;
		VectorNormalize(vecMuzzleDir);
	}
	else if (GetEnemy())
	{
		Vector vecDesiredDir = GetEnemy()->BodyTarget(vecMuzzlePos, true) - vecMuzzlePos;
		VectorNormalize(vecDesiredDir);
		if (DotProduct(vecDesiredDir, vecMuzzleDir) > 0.85f)
		{
			vecMuzzleDir = vecDesiredDir;
		}
	}

	QAngle angShell;
	VectorAngles(vecMuzzleDir, angShell);

	if (m_nCannonMuzzleAttachment > 0)
	{
		CEffectData data;
		data.m_nEntIndex = entindex();
		data.m_nAttachmentIndex = m_nCannonMuzzleAttachment;
		data.m_flScale = bIsAutocannon ? 1.25f : 2.2f;
		DispatchEffect("ChopperMuzzleFlash", data);
	}

	trace_t trMuzzle;
	CTraceFilterTank filter(this, COLLISION_GROUP_NONE);
	UTIL_TraceLine(vecMuzzlePos - vecMuzzleDir * 12.0f, vecMuzzlePos + vecMuzzleDir * 36.0f, MASK_SHOT, &filter, &trMuzzle);

	CTankShell* pShell = CTankShell::Create(
		vecMuzzlePos + vecMuzzleDir * 16.0f,
		angShell,
		vecMuzzleDir * GetPrimaryProjectileSpeed(),
		this,
		GetPrimaryDamage(),
		GetPrimarySplashRadius(),
		bIsAutocannon ? 0.55f : 1.35f,
		GetPrimaryProjectileGravity(),
		GetPrimaryImpactSound(),
		bIsAutocannon);

	if (pShell && trMuzzle.fraction < 1.0f && trMuzzle.m_pEnt && trMuzzle.m_pEnt != this && trMuzzle.m_pEnt->GetOwnerEntity() != this)
	{
		pShell->Detonate(&trMuzzle);
	}

	EmitSound(GetPrimaryFireSound());
	if (!bIsAutocannon)
	{
		UTIL_ScreenShake(vecMuzzlePos, 10.0f, 90.0f, 0.45f, 650.0f, SHAKE_START);
	}
	CSoundEnt::InsertSound(SOUND_COMBAT, vecMuzzlePos, bIsAutocannon ? 700 : 1024, 0.4f, this);

	m_OnFiredCannon.FireOutput(this, this);
}

void CNPC_TankBase::FireSecondaryWeapon(const Vector* pOverrideTarget)
{
	TankSecondaryMode_t eSec = GetSecondaryWeaponMode();
	if (eSec == TANK_SEC_NONE)
		return;

	if (gpGlobals->curtime < m_flNextSecondaryTime)
		return;

	if (eSec == TANK_SEC_ATGM)
	{
		m_flNextSecondaryTime = gpGlobals->curtime + MAX(1.0f, GetSecondaryCooldown());

		int nAttach = (m_nMissileMuzzleAttachment > 0) ? m_nMissileMuzzleAttachment : m_nCannonMuzzleAttachment;
		Vector vecMuzzlePos = EyePosition();
		Vector vecMuzzleDir = HeadDirection3D();
		if (nAttach > 0)
		{
			GetAttachment(nAttach, vecMuzzlePos, &vecMuzzleDir);
		}

		CBaseEntity* pEnemy = GetEnemy();
		if (pOverrideTarget)
		{
			vecMuzzleDir = *pOverrideTarget - vecMuzzlePos;
			VectorNormalize(vecMuzzleDir);
		}
		else if (pEnemy)
		{
			vecMuzzleDir = pEnemy->BodyTarget(vecMuzzlePos, false) - vecMuzzlePos;
			VectorNormalize(vecMuzzleDir);
		}

		QAngle angMissile;
		VectorAngles(vecMuzzleDir, angMissile);

		if (nAttach > 0)
		{
			CEffectData data;
			data.m_nEntIndex = entindex();
			data.m_nAttachmentIndex = nAttach;
			data.m_flScale = 1.6f;
			DispatchEffect("ChopperMuzzleFlash", data);
		}

		CTankATGM::Create(
			vecMuzzlePos + vecMuzzleDir * 24.0f,
			angMissile,
			vecMuzzleDir,
			this,
			pEnemy,
			GetSecondaryMissileSpeed(),
			GetSecondaryDamage(),
			GetSecondarySplashRadius());

		EmitSound(GetSecondaryFireSound());
		CSoundEnt::InsertSound(SOUND_COMBAT, vecMuzzlePos, 900, 0.4f, this);
		m_OnFiredMG.FireOutput(this, this);
		return;
	}

	// TANK_SEC_MG burst loop
	m_iSecondaryBurstRemaining--;
	if (m_iSecondaryBurstRemaining > 0)
	{
		m_flNextSecondaryTime = gpGlobals->curtime + MAX(0.05f, GetSecondaryCooldown());
	}
	else
	{
		m_iSecondaryBurstRemaining = MAX(1, GetSecondaryBurstSize());
		m_flNextSecondaryTime = gpGlobals->curtime + GetSecondaryBurstPause();
	}

	int nAttach = (m_nCoaxMuzzleAttachment > 0) ? m_nCoaxMuzzleAttachment : m_nRoofMuzzleAttachment;
	Vector vecMuzzlePos = EyePosition();
	Vector vecMuzzleDir = HeadDirection3D();

	if (nAttach > 0)
	{
		GetAttachment(nAttach, vecMuzzlePos, &vecMuzzleDir);
	}

	if (GetEnemy())
	{
		Vector vecAim = GetEnemy()->BodyTarget(vecMuzzlePos, true) - vecMuzzlePos;
		VectorNormalize(vecAim);
		if (DotProduct(vecAim, vecMuzzleDir) > 0.7f)
		{
			vecMuzzleDir = vecAim;
		}
	}

	if (m_nAmmoTypeMG < 0)
	{
		m_nAmmoTypeMG = GetAmmoDef()->Index("AR2");
	}

	FireBulletsInfo_t info(1, vecMuzzlePos + vecMuzzleDir * 12.0f, vecMuzzleDir, VECTOR_CONE_4DEGREES, MAX_TRACE_LENGTH, m_nAmmoTypeMG);
	info.m_iTracerFreq = 1;
	info.m_pAttacker = this;
	info.m_pAdditionalIgnoreEnt = this;
	FireBullets(info);

	FireExtraMGs();

	DoMuzzleFlash();
	EmitSound(GetSecondaryFireSound());
	CSoundEnt::InsertSound(SOUND_COMBAT, vecMuzzlePos, 512, 0.2f, this);

	m_OnFiredMG.FireOutput(this, this);
}

void CNPC_TankBase::StartEngineSound(void)
{
	if (m_pEngineSound)
		return;

	const char* pszIdle = GetEngineIdleSound();
	if (!pszIdle || pszIdle[0] == '\0')
		return;

	CSoundEnvelopeController& controller = CSoundEnvelopeController::GetController();
	CPASAttenuationFilter filter(this);
	m_pEngineSound = controller.SoundCreate(filter, entindex(), CHAN_STATIC, pszIdle, ATTN_NORM);
	if (m_pEngineSound)
	{
		controller.Play(m_pEngineSound, 0.65f, 95);
	}
}

void CNPC_TankBase::UpdateEngineSound(float flForwardSpeed)
{
	if (!m_pEngineSound)
		return;

	CSoundEnvelopeController& controller = CSoundEnvelopeController::GetController();
	float flSpeedFrac = clamp(fabs(flForwardSpeed) / MAX(1.0f, GetAIMaxSpeed()), 0.0f, 1.0f);
	float flPitch = Lerp(flSpeedFrac, 92.0f, 122.0f);
	float flVol = Lerp(flSpeedFrac, 0.60f, 0.90f);

	controller.SoundChangePitch(m_pEngineSound, flPitch, 0.1f);
	controller.SoundChangeVolume(m_pEngineSound, flVol, 0.1f);
}

void CNPC_TankBase::StopEngineSound(void)
{
	if (m_pEngineSound)
	{
		CSoundEnvelopeController& controller = CSoundEnvelopeController::GetController();
		controller.SoundDestroy(m_pEngineSound);
		m_pEngineSound = NULL;
	}
}

bool CNPC_TankBase::ShouldTriggerDamageEffect(int nPrevHealth, int nEffectCount) const
{
	if (GetMaxHealth() <= 0)
		return false;

	int nPrevRange = (int)(((float)nPrevHealth / (float)GetMaxHealth()) * nEffectCount);
	int nRange = (int)(((float)GetHealth() / (float)GetMaxHealth()) * nEffectCount);
	return (nRange != nPrevRange);
}

void CNPC_TankBase::AddDamageSmokeTrail(const Vector& vecPos)
{
	if (m_nSmokeTrailCount >= TANK_MAX_SMOKE_TRAILS)
		return;

	m_nSmokeTrailCount++;

	SmokeTrail* pSmoke = SmokeTrail::CreateSmokeTrail();
	if (!pSmoke)
		return;

	pSmoke->m_SpawnRate = 10;
	pSmoke->m_ParticleLifetime = 4.0f;
	pSmoke->m_StartColor.Init(0.25f, 0.25f, 0.25f);
	pSmoke->m_EndColor.Init(0.1f, 0.1f, 0.1f);
	pSmoke->m_StartSize = 24.0f;
	pSmoke->m_EndSize = 56.0f;
	pSmoke->m_SpawnRadius = 8.0f;
	pSmoke->m_Opacity = 0.65f;
	pSmoke->m_MinSpeed = 16.0f;
	pSmoke->m_MaxSpeed = 32.0f;
	pSmoke->SetLifetime(8.0f);
	pSmoke->SetAbsOrigin(vecPos);
	pSmoke->SetParent(this);
}

void CNPC_TankBase::ExplodeAndThrowChunk(const Vector& vecPos)
{
	ExplosionCreate(vecPos, vec3_angle, this, 150, 200.0f,
		SF_ENVEXPLOSION_NODAMAGE | SF_ENVEXPLOSION_NOSPARKS | SF_ENVEXPLOSION_NODLIGHTS, 0.0f);
	UTIL_ScreenShake(vecPos, 20.0f, 120.0f, 0.8f, 700.0f, SHAKE_START);

	CGib* pChunk = CREATE_ENTITY(CGib, "gib");
	if (!pChunk)
		return;

	int nGib = random->RandomInt(0, ARRAYSIZE(s_pTankChunkModels) - 1);
	pChunk->Spawn(s_pTankChunkModels[nGib]);
	pChunk->SetBloodColor(DONT_BLEED);
	pChunk->SetAbsOrigin(vecPos);

	QAngle angRand;
	angRand.Random(-90, 90);
	pChunk->SetAbsAngles(angRand);
	pChunk->SetOwnerEntity(this);
	pChunk->m_lifeTime = random->RandomFloat(6.0f, 8.0f);
	pChunk->SetCollisionGroup(COLLISION_GROUP_DEBRIS);

	IPhysicsObject* pPhys = pChunk->VPhysicsInitNormal(SOLID_VPHYSICS, pChunk->GetSolidFlags(), false);
	if (pPhys)
	{
		pPhys->EnableMotion(true);
		QAngle angVel;
		angVel.x = random->RandomFloat(-45, 0);
		angVel.y = random->RandomFloat(0, 360);
		angVel.z = 0.0f;

		Vector vecVel;
		AngleVectors(angVel, &vecVel);
		vecVel *= random->RandomFloat(350.0f, 850.0f);

		AngularImpulse angImp = RandomAngularImpulse(-180, 180);
		pPhys->SetVelocity(&vecVel, &angImp);
	}

	CEntityFlame* pFlame = CEntityFlame::Create(pChunk, false);
	if (pFlame)
	{
		pFlame->SetLifetime(pChunk->m_lifeTime);
	}
}

void CNPC_TankBase::SpawnDestroyedHusk(void)
{
	for (int i = 0; i < 2; i++)
	{
		ExplodeAndThrowChunk(WorldSpaceCenter() + RandomVector(-32.0f, 32.0f));
	}

	TankWreckageConfig_t wreckCfg;
	GetWreckageConfig(wreckCfg);

	TankWheelLayout_t wheelLayout;
	bool bHasWheels = GetWheelLayout(wheelLayout);

	SpawnTankWreckage(this, wreckCfg, m_nSkin, m_nBody, vec3_origin, bHasWheels ? &wheelLayout : NULL);
}

int CNPC_TankBase::OnTakeDamage_Alive(const CTakeDamageInfo& info)
{
	if (!TakesSmallArmsDamage() && (info.GetDamageType() & (DMG_BULLET | DMG_BUCKSHOT | DMG_CLUB | DMG_SLASH)))
	{
		return 0;
	}

	if (TakesSmallArmsDamage())
	{
		if (!(info.GetDamageType() & (DMG_BULLET | DMG_BUCKSHOT | DMG_BLAST | DMG_SONIC | DMG_AIRBOAT | DMG_DISSOLVE)))
		{
			return 0;
		}
	}
	else if (!(info.GetDamageType() & (DMG_BLAST | DMG_SONIC | DMG_AIRBOAT | DMG_DISSOLVE)))
	{
		return 0;
	}

	if ((info.GetDamageType() & (DMG_BLAST | DMG_BURN | DMG_SONIC)) && info.GetInflictor() != NULL)
	{
		if (m_hLastBlastInflictor.Get() == info.GetInflictor() && fabs(gpGlobals->curtime - m_flLastBlastTime) < 0.001f)
		{
			return 0;
		}
		m_hLastBlastInflictor = info.GetInflictor();
		m_flLastBlastTime = gpGlobals->curtime;
	}

	CTakeDamageInfo adjInfo = info;
	if (TakesSmallArmsDamage() && (info.GetDamageType() & (DMG_BULLET | DMG_BUCKSHOT)))
	{
		adjInfo.ScaleDamage(0.35f);
	}

	int nPrevHealth = GetHealth();
	int nResult = BaseClass::OnTakeDamage_Alive(adjInfo);

	if (GetHealth() > 0 && nPrevHealth != GetHealth())
	{
		if (ShouldTriggerDamageEffect(nPrevHealth, TANK_MAX_SMOKE_TRAILS))
		{
			AddDamageSmokeTrail(info.GetDamagePosition());
		}
		if (ShouldTriggerDamageEffect(nPrevHealth, TANK_MAX_EXPLOSIONS))
		{
			ExplodeAndThrowChunk(info.GetDamagePosition());
		}
	}

	return nResult;
}

void CNPC_TankBase::Event_Killed(const CTakeDamageInfo& info)
{
	DestroyCollisionProxiesAndWheels();
	StopEngineSound();
	m_OnDeath.FireOutput(info.GetAttacker(), this);
	SpawnDestroyedHusk();

	AddSolidFlags(FSOLID_NOT_SOLID);
	AddEffects(EF_NODRAW);
	UTIL_Remove(this);
}

void CNPC_TankBase::InputEnableFiring(inputdata_t& inputdata)
{
	m_bFiringDisabled = false;
}

void CNPC_TankBase::InputDisableFiring(inputdata_t& inputdata)
{
	m_bFiringDisabled = true;
}

void CNPC_TankBase::InputEnableDrivable(inputdata_t& inputdata)
{
	m_bDrivable = true;
}

void CNPC_TankBase::InputDisableDrivable(inputdata_t& inputdata)
{
	m_bDrivable = false;
}

void CNPC_TankBase::InputFireCannonAt(inputdata_t& inputdata)
{
	CBaseEntity* pTarget = gEntList.FindEntityByName(NULL, inputdata.value.String(), NULL, inputdata.pActivator, inputdata.pCaller);
	if (!pTarget)
		return;

	m_hSpecificCannonTarget = pTarget;
	m_flNextCannonTime = gpGlobals->curtime;
	SetSchedule(SCHED_TANK_RANGE_ATTACK1);
}

void CNPC_TankBase::InputEnterVehicle(inputdata_t& inputdata)
{
	CBasePlayer* pPlayer = ToBasePlayer(inputdata.pActivator);
	if (!pPlayer)
	{
		pPlayer = UTIL_PlayerByIndex(1);
	}
	if (pPlayer)
	{
		SwapToDrivableVehicle(pPlayer);
	}
}

AI_BEGIN_CUSTOM_NPC(hlz_tank_npc_base, CNPC_TankBase)

DECLARE_TASK(TASK_TANK_AIM_TURRET)
DECLARE_TASK(TASK_TANK_FIRE_PRIMARY)
DECLARE_TASK(TASK_TANK_FIRE_SECONDARY)

DEFINE_SCHEDULE
(
	SCHED_TANK_RANGE_ATTACK1,

	"	Tasks"
	"		TASK_TANK_AIM_TURRET		0"
	"		TASK_TANK_FIRE_PRIMARY		0"
	""
	"	Interrupts"
	"		COND_NEW_ENEMY"
	"		COND_ENEMY_DEAD"
)

DEFINE_SCHEDULE
(
	SCHED_TANK_RANGE_ATTACK2,

	"	Tasks"
	"		TASK_TANK_FIRE_SECONDARY	0"
	""
	"	Interrupts"
	"		COND_NEW_ENEMY"
	"		COND_ENEMY_DEAD"
)

DEFINE_SCHEDULE
(
	SCHED_TANK_COMBAT_FACE,

	"	Tasks"
	"		TASK_TANK_AIM_TURRET		0"
	""
	"	Interrupts"
	"		COND_NEW_ENEMY"
	"		COND_ENEMY_DEAD"
	"		COND_ENEMY_OCCLUDED"
	"		COND_CAN_RANGE_ATTACK1"
	"		COND_CAN_RANGE_ATTACK2"
	"		COND_RECEIVED_ORDERS"
)

AI_END_CUSTOM_NPC()
