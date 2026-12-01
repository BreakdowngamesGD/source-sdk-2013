//========= Copyright © 1996-2005, Valve Corporation, All rights reserved. ============//
//
// Purpose: GMod-style Physics Gun (Server)
//
//=============================================================================//

#include "cbase.h"
#include "beam_shared.h"
#include "player.h"
#include "gamerules.h"
#include "basecombatweapon.h"
#include "baseviewmodel.h"
#include "vphysics/constraints.h"
#include "physics.h"
#include "vphysics_interface.h"
#include "physics_prop_ragdoll.h"
#include "in_buttons.h"
#include "IEffects.h"
#include "engine/IEngineSound.h"
#include "ndebugoverlay.h"
#include "physics_saverestore.h"
#include "player_pickup.h"
#include "soundemittersystem/isoundemittersystembase.h"
#include "ai_basenpc.h"
#include "usercmd.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

ConVar phys_gunvel("phys_gunvel", "2500");
ConVar phys_gunforce("phys_gunforce", "5e7");
ConVar phys_guntorque("phys_guntorque", "5000");
ConVar phys_gunrotspeed("phys_gunrotspeed", "0.2");
ConVar phys_gunscrollspeed("phys_gunscrollspeed", "48");
ConVar phys_gunmindist("phys_gunmindist", "40");
ConVar phys_gunmaxdist("phys_gunmaxdist", "4096");

static int g_physgunBeam;
#define PHYSGUN_BEAM_SPRITE "sprites/physbeam.vmt"
#define MAX_FROZEN_PROPS 128

//-----------------------------------------------------------------------------
// Motion controller with active GMod-style angular spring alignment
//-----------------------------------------------------------------------------
class CGravControllerPoint : public IMotionEvent
{
	DECLARE_SIMPLE_DATADESC();

public:
	CGravControllerPoint(void);
	~CGravControllerPoint(void);

	void AttachEntity(CBaseEntity* pEntity, IPhysicsObject* pPhys, const Vector& position);
	void DetachEntity(void);

	void SetMaxVelocity(float maxVel) { m_maxVel = maxVel; }

	void SetTargetPosition(const Vector& target)
	{
		m_targetPosition = target;
		if (m_attachedEntity == NULL)
		{
			m_worldPosition = target;
		}
		m_timeToArrive = gpGlobals->frametime;
	}

	IMotionEvent::simresult_e Simulate(IPhysicsMotionController* pController, IPhysicsObject* pObject, float deltaTime, Vector& linear, AngularImpulse& angular);

	Vector			m_localPosition;
	Vector			m_targetPosition;
	Vector			m_worldPosition;
	float			m_saveDamping;
	float			m_saveRotDamping;
	float			m_maxVel;
	float			m_maxAcceleration;
	Vector			m_maxAngularAcceleration;
	EHANDLE			m_attachedEntity;
	IPhysicsObject* m_pPhysObject;
	QAngle			m_targetRotation;
	float			m_timeToArrive;
	bool			m_bIsRagdoll;

	IPhysicsMotionController* m_controller;
};

BEGIN_SIMPLE_DATADESC(CGravControllerPoint)

DEFINE_FIELD(m_localPosition, FIELD_VECTOR),
DEFINE_FIELD(m_targetPosition, FIELD_POSITION_VECTOR),
DEFINE_FIELD(m_worldPosition, FIELD_POSITION_VECTOR),
DEFINE_FIELD(m_saveDamping, FIELD_FLOAT),
DEFINE_FIELD(m_saveRotDamping, FIELD_FLOAT),
DEFINE_FIELD(m_maxVel, FIELD_FLOAT),
DEFINE_FIELD(m_maxAcceleration, FIELD_FLOAT),
DEFINE_FIELD(m_maxAngularAcceleration, FIELD_VECTOR),
DEFINE_FIELD(m_attachedEntity, FIELD_EHANDLE),
DEFINE_FIELD(m_targetRotation, FIELD_VECTOR),
DEFINE_FIELD(m_timeToArrive, FIELD_FLOAT),
DEFINE_FIELD(m_bIsRagdoll, FIELD_BOOLEAN),

END_DATADESC()

CGravControllerPoint::CGravControllerPoint(void)
{
	m_attachedEntity = NULL;
	m_pPhysObject = NULL;
	m_controller = NULL;
	m_bIsRagdoll = false;
}

CGravControllerPoint::~CGravControllerPoint(void)
{
	DetachEntity();
}

void CGravControllerPoint::AttachEntity(CBaseEntity* pEntity, IPhysicsObject* pPhys, const Vector& position)
{
	m_attachedEntity = pEntity;
	m_pPhysObject = pPhys;
	m_bIsRagdoll = (dynamic_cast<CRagdollProp*>(pEntity) != NULL);

	pPhys->WorldToLocal(&m_localPosition, position);
	m_worldPosition = position;

	pPhys->GetDamping(&m_saveDamping, &m_saveRotDamping);
	float linearDamp = 2.0f;
	float rotDamp = 10.0f;
	pPhys->SetDamping(&linearDamp, &rotDamp);

	m_controller = physenv->CreateMotionController(this);
	m_controller->AttachObject(pPhys, true);
	m_controller->SetPriority(IPhysicsMotionController::HIGH_PRIORITY);

	SetTargetPosition(position);

	m_maxAcceleration = phys_gunforce.GetFloat();

	Vector curPos;
	QAngle curAngles;
	pPhys->GetPosition(&curPos, &curAngles);
	m_targetRotation = curAngles;

	float torque = phys_guntorque.GetFloat();
	m_maxAngularAcceleration = Vector(torque, torque, torque);
}

void CGravControllerPoint::DetachEntity(void)
{
	CBaseEntity* pEntity = m_attachedEntity;
	if (pEntity && m_pPhysObject)
	{
		m_pPhysObject->Wake();
		m_pPhysObject->SetDamping(&m_saveDamping, &m_saveRotDamping);
	}

	m_attachedEntity = NULL;
	m_pPhysObject = NULL;
	m_bIsRagdoll = false;

	if (m_controller)
	{
		physenv->DestroyMotionController(m_controller);
		m_controller = NULL;
	}

	m_targetPosition = vec3_origin;
	m_worldPosition = vec3_origin;
}

IMotionEvent::simresult_e CGravControllerPoint::Simulate(IPhysicsMotionController* pController, IPhysicsObject* pObject, float deltaTime, Vector& linear, AngularImpulse& angular)
{
	if (deltaTime <= 0.0f)
		return SIM_NOTHING;

	Vector vel;
	AngularImpulse angVel;

	float fracRemainingSimTime = 1.0f;
	if (m_timeToArrive > 0)
	{
		fracRemainingSimTime *= deltaTime / m_timeToArrive;
		if (fracRemainingSimTime > 1.0f)
			fracRemainingSimTime = 1.0f;
	}

	m_timeToArrive -= deltaTime;
	if (m_timeToArrive < 0)
		m_timeToArrive = 0;

	float invDeltaTime = (1.0f / deltaTime);
	Vector world;
	pObject->LocalToWorld(&world, m_localPosition);
	m_worldPosition = world;

	pObject->GetVelocity(&vel, &angVel);
	world += vel * deltaTime;

	Vector delta = (m_targetPosition - world) * fracRemainingSimTime * invDeltaTime;
	linear = vec3_origin;
	angular = vec3_origin;

	Vector nextVel = delta + vel;
	float nextSpeed = nextVel.Length();
	if (nextSpeed > m_maxVel)
	{
		nextVel *= (m_maxVel / nextSpeed);
		delta = nextVel - vel;
	}

	delta *= invDeltaTime;

	float linearAccel = delta.Length();
	if (linearAccel > m_maxAcceleration)
	{
		delta *= m_maxAcceleration / linearAccel;
	}

	if (m_bIsRagdoll)
	{
		linear += delta;
	}
	else
	{
		Vector accel;
		AngularImpulse angAccel;
		pObject->CalculateForceOffset(delta, world, &accel, &angAccel);
		linear += accel;
		angular += angAccel;

		Vector curPos;
		QAngle curAngles;
		pObject->GetPosition(&curPos, &curAngles);

		matrix3x4_t curMat, targetMat, invCurMat, diffMat;
		AngleMatrix(curAngles, curMat);
		AngleMatrix(m_targetRotation, targetMat);
		MatrixInvert(curMat, invCurMat);
		ConcatTransforms(targetMat, invCurMat, diffMat);

		QAngle diffAngles;
		MatrixAngles(diffMat, diffAngles);

		Vector worldAxis;
		worldAxis.x = AngleNormalize(diffAngles.z);
		worldAxis.y = AngleNormalize(diffAngles.x);
		worldAxis.z = AngleNormalize(diffAngles.y);

		AngularImpulse localRotError;
		VectorIRotate(worldAxis, curMat, localRotError);

		AngularImpulse desiredAngVel = localRotError * 15.0f;
		AngularImpulse torque = (desiredAngVel - angVel) * invDeltaTime * 0.5f;

		for (int i = 0; i < 3; i++)
		{
			torque[i] = clamp(torque[i], -m_maxAngularAcceleration[i], m_maxAngularAcceleration[i]);
		}
		angular += torque;
	}

	return SIM_GLOBAL_ACCELERATION;
}

//-----------------------------------------------------------------------------
// Weapon Class
//-----------------------------------------------------------------------------
class CWeaponGravityGun : public CBaseCombatWeapon
{
	DECLARE_DATADESC();

public:
	DECLARE_CLASS(CWeaponGravityGun, CBaseCombatWeapon);

	CWeaponGravityGun();
	void Spawn(void);
	void OnRestore(void);
	void Precache(void);

	void PrimaryAttack(void);
	void SecondaryAttack(void);
	void WeaponIdle(void);
	void ItemPostFrame(void);
	bool Reload(void);
	bool HasAnyAmmo(void) { return true; }

	virtual bool Holster(CBaseCombatWeapon* pSwitchingTo)
	{
		EffectDestroy();
		return BaseClass::Holster(pSwitchingTo);
	}

	void AttachObject(CBaseEntity* pEntity, IPhysicsObject* pPhys, const Vector& start, const Vector& end, float distance);
	void DetachObject(void);
	void FreezeObject(void);
	void UnfreezeSingle(void);
	void UnfreezeAll(void);
	void AdjustDistance(float delta);

	void TrackFrozenEntity(CBaseEntity* pEnt);
	void UntrackFrozenEntity(CBaseEntity* pEnt);

	void EffectCreate(void);
	void EffectUpdate(void);
	void EffectDestroy(void);

	void SoundCreate(void);
	void SoundDestroy(void);
	void SoundStop(void);
	void SoundStart(void);
	void SoundUpdate(void);

	int ObjectCaps(void)
	{
		int caps = BaseClass::ObjectCaps();
		if (m_active)
		{
			caps |= FCAP_DIRECTIONAL_USE;
		}
		return caps;
	}

	DECLARE_SERVERCLASS();

private:
	CNetworkVar(int, m_active);
	CNetworkVar(int, m_viewModelIndex);

	EHANDLE		m_hObject;
	bool		m_bHoldingNPC;
	MoveType_t	m_savedNPCMoveType;

	float		m_distance;
	float		m_movementLength;
	float		m_lastYaw;
	float		m_flLastReloadTime;
	int			m_soundState;
	Vector		m_originalObjectPosition;

	QAngle		m_rawRotation;
	CGravControllerPoint m_gravCallback;
	EHANDLE		m_frozenEntities[MAX_FROZEN_PROPS];
};

IMPLEMENT_SERVERCLASS_ST(CWeaponGravityGun, DT_WeaponGravityGun)
SendPropVector(SENDINFO_NAME(m_gravCallback.m_targetPosition, m_targetPosition), -1, SPROP_COORD),
SendPropVector(SENDINFO_NAME(m_gravCallback.m_worldPosition, m_worldPosition), -1, SPROP_COORD),
SendPropInt(SENDINFO(m_active), 1, SPROP_UNSIGNED),
SendPropModelIndex(SENDINFO(m_viewModelIndex)),
END_SEND_TABLE()

LINK_ENTITY_TO_CLASS(weapon_physgun, CWeaponGravityGun);
PRECACHE_WEAPON_REGISTER(weapon_physgun);

BEGIN_DATADESC(CWeaponGravityGun)

DEFINE_FIELD(m_active, FIELD_INTEGER),
DEFINE_FIELD(m_viewModelIndex, FIELD_INTEGER),
DEFINE_FIELD(m_hObject, FIELD_EHANDLE),
DEFINE_FIELD(m_bHoldingNPC, FIELD_BOOLEAN),
DEFINE_FIELD(m_savedNPCMoveType, FIELD_INTEGER),

DEFINE_FIELD(m_distance, FIELD_FLOAT),
DEFINE_FIELD(m_movementLength, FIELD_FLOAT),
DEFINE_FIELD(m_lastYaw, FIELD_FLOAT),
DEFINE_FIELD(m_flLastReloadTime, FIELD_TIME),
DEFINE_FIELD(m_soundState, FIELD_INTEGER),
DEFINE_FIELD(m_originalObjectPosition, FIELD_POSITION_VECTOR),
DEFINE_FIELD(m_rawRotation, FIELD_VECTOR),
DEFINE_EMBEDDED(m_gravCallback),
DEFINE_PHYSPTR(m_gravCallback.m_controller),
DEFINE_AUTO_ARRAY(m_frozenEntities, FIELD_EHANDLE),
END_DATADESC()
enum physgun_soundstate { SS_SCANNING, SS_LOCKEDON };
CWeaponGravityGun::CWeaponGravityGun()
{
	m_active = false;
	m_bFiresUnderwater = true;
	m_bHoldingNPC = false;
	m_flLastReloadTime = 0.0f;
}
void CWeaponGravityGun::Spawn(void)
{
	BaseClass::Spawn();
	SetModel(GetWorldModel());
	FallInit();
}
void CWeaponGravityGun::OnRestore(void)
{
	BaseClass::OnRestore();
	if (m_gravCallback.m_controller)
	{
		m_gravCallback.m_controller->SetEventHandler(&m_gravCallback);
	}
}
void CWeaponGravityGun::Precache(void)
{
	BaseClass::Precache();
	g_physgunBeam = PrecacheModel(PHYSGUN_BEAM_SPRITE);
	PrecacheScriptSound("Weapon_Physgun.Scanning");
	PrecacheScriptSound("Weapon_Physgun.LockedOn");
	PrecacheScriptSound("Weapon_Physgun.LightObject");
	PrecacheScriptSound("Weapon_Physgun.HeavyObject");
}
void CWeaponGravityGun::TrackFrozenEntity(CBaseEntity* pEnt)
{
	if (!pEnt)
		return;
	int freeSlot = -1;
	for (int i = 0; i < MAX_FROZEN_PROPS; i++)
	{
		if (m_frozenEntities[i].Get() == pEnt)
			return;
		if (freeSlot == -1 && m_frozenEntities[i].Get() == NULL)
			freeSlot = i;
	}
	if (freeSlot != -1)
	{
		m_frozenEntities[freeSlot] = pEnt;
	}
}
void CWeaponGravityGun::UntrackFrozenEntity(CBaseEntity* pEnt)
{
	if (!pEnt)
		return;
	for (int i = 0; i < MAX_FROZEN_PROPS; i++)
	{
		if (m_frozenEntities[i].Get() == pEnt)
		{
			m_frozenEntities[i] = NULL;
		}
	}
}
void CWeaponGravityGun::AdjustDistance(float delta)
{
	if (!m_active || m_hObject == NULL)
		return;
	m_distance = clamp(m_distance + delta, phys_gunmindist.GetFloat(), phys_gunmaxdist.GetFloat());
}
CON_COMMAND(physgun_dist_up, "Push physgun object away")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer)
		return;
	CWeaponGravityGun* pGun = dynamic_cast<CWeaponGravityGun*>(pPlayer->GetActiveWeapon());
	if (pGun)
	{
		pGun->AdjustDistance(phys_gunscrollspeed.GetFloat());
	}
}
CON_COMMAND(physgun_dist_down, "Pull physgun object closer")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer)
		return;
	CWeaponGravityGun* pGun = dynamic_cast<CWeaponGravityGun*>(pPlayer->GetActiveWeapon());
	if (pGun)
	{
		pGun->AdjustDistance(-phys_gunscrollspeed.GetFloat());
	}
}
void CWeaponGravityGun::FreezeObject(void)
{
	CBaseEntity* pObject = m_hObject;
	if (!pObject || m_bHoldingNPC)
		return;
	CRagdollProp* pRagdoll = dynamic_cast<CRagdollProp*>(pObject);
	if (pRagdoll && pRagdoll->GetRagdoll())
	{
		ragdoll_t* pRag = pRagdoll->GetRagdoll();
		for (int i = 0; i < pRag->listCount; i++)
		{
			if (pRag->list[i].pObject)
			{
				pRag->list[i].pObject->EnableMotion(false);
			}
		}
	}
	else
	{
		IPhysicsObject* pPhys = pObject->VPhysicsGetObject();
		if (pPhys)
		{
			pPhys->EnableMotion(false);
		}
	}
	TrackFrozenEntity(pObject);
	WeaponSound(SPECIAL1);
	EffectDestroy();
	SoundDestroy();
}
void CWeaponGravityGun::UnfreezeSingle(void)
{
	CBasePlayer* pOwner = ToBasePlayer(GetOwner());
	if (!pOwner)
		return;
	Vector forward;
	pOwner->EyeVectors(&forward);
	Vector start = pOwner->Weapon_ShootPosition();
	Vector end = start + forward * phys_gunmaxdist.GetFloat();
	trace_t tr;
	UTIL_TraceLine(start, end, MASK_SHOT, pOwner, COLLISION_GROUP_NONE, &tr);
	if (!tr.DidHitNonWorldEntity() || !tr.m_pEnt || tr.m_pEnt->IsNPC() || tr.m_pEnt->IsPlayer())
		return;
	CBaseEntity* pTarget = tr.m_pEnt;
	bool bUnfroze = false;
	CRagdollProp* pRagdoll = dynamic_cast<CRagdollProp*>(pTarget);
	if (pRagdoll && pRagdoll->GetRagdoll())
	{
		ragdoll_t* pRag = pRagdoll->GetRagdoll();
		for (int i = 0; i < pRag->listCount; i++)
		{
			if (pRag->list[i].pObject && !pRag->list[i].pObject->IsMotionEnabled())
			{
				pRag->list[i].pObject->EnableMotion(true);
				pRag->list[i].pObject->Wake();
				bUnfroze = true;
			}
		}
	}
	else
	{
		IPhysicsObject* pPhys = pTarget->VPhysicsGetObject();
		if (pPhys && !pPhys->IsMotionEnabled())
		{
			pPhys->EnableMotion(true);
			pPhys->Wake();
			bUnfroze = true;
		}
	}
	if (bUnfroze)
	{
		UntrackFrozenEntity(pTarget);
		WeaponSound(RELOAD);
	}
}
void CWeaponGravityGun::UnfreezeAll(void)
{
	bool bAnyUnfrozen = false;
	for (int i = 0; i < MAX_FROZEN_PROPS; i++)
	{
		CBaseEntity* pEnt = m_frozenEntities[i].Get();
		m_frozenEntities[i] = NULL;
		if (!pEnt)
			continue;
		CRagdollProp* pRagdoll = dynamic_cast<CRagdollProp*>(pEnt);
		if (pRagdoll && pRagdoll->GetRagdoll())
		{
			ragdoll_t* pRag = pRagdoll->GetRagdoll();
			for (int j = 0; j < pRag->listCount; j++)
			{
				if (pRag->list[j].pObject)
				{
					pRag->list[j].pObject->EnableMotion(true);
					pRag->list[j].pObject->Wake();
					bAnyUnfrozen = true;
				}
			}
		}
		else
		{
			IPhysicsObject* pPhys = pEnt->VPhysicsGetObject();
			if (pPhys && !pPhys->IsMotionEnabled())
			{
				pPhys->EnableMotion(true);
				pPhys->Wake();
				bAnyUnfrozen = true;
			}
		}
	}
	if (bAnyUnfrozen)
	{
		WeaponSound(RELOAD);
	}
}
void CWeaponGravityGun::EffectCreate(void)
{
	EffectUpdate();
	m_active = true;
}
void CWeaponGravityGun::EffectUpdate(void)
{
	Vector start, forward, right, up;
	trace_t tr;
	CBasePlayer* pOwner = ToBasePlayer(GetOwner());
	if (!pOwner)
		return;
	m_viewModelIndex = pOwner->entindex();
	CBaseViewModel* vm = pOwner->GetViewModel();
	if (vm)
	{
		m_viewModelIndex = vm->entindex();
	}
	pOwner->EyeVectors(&forward, &right, &up);
	start = pOwner->Weapon_ShootPosition();
	Vector end = start + forward * phys_gunmaxdist.GetFloat();
	UTIL_TraceLine(start, end, MASK_SHOT, pOwner, COLLISION_GROUP_NONE, &tr);
	end = tr.endpos;
	float distance = tr.fraction * phys_gunmaxdist.GetFloat();
	if (m_hObject == NULL && tr.DidHitNonWorldEntity() && tr.m_pEnt)
	{
		CBaseEntity* pEntity = tr.m_pEnt;
		if (!pEntity->IsPlayer())
		{
			IPhysicsObject* pHitPhys = NULL;
			CRagdollProp* pRagdoll = dynamic_cast<CRagdollProp*>(pEntity);
			if (pRagdoll && pRagdoll->GetRagdoll())
			{
				ragdoll_t* pRag = pRagdoll->GetRagdoll();
				int boneIdx = clamp((int)tr.physicsbone, 0, pRag->listCount - 1);
				pHitPhys = pRag->list[boneIdx].pObject;
			}
			else
			{
				pHitPhys = pEntity->VPhysicsGetObject();
			}
			ClearMultiDamage();
			pEntity->DispatchTraceAttack(CTakeDamageInfo(pOwner, pOwner, 0, DMG_PHYSGUN), forward, &tr);
			ApplyMultiDamage();
			AttachObject(pEntity, pHitPhys, start, tr.endpos, distance);
			m_lastYaw = pOwner->EyeAngles().y;
		}
	}
	CBaseEntity* pObject = m_hObject;
	if (pObject)
	{
		bool bRotating = (pOwner->m_nButtons & IN_USE) != 0;
		if (bRotating)
		{
			const CUserCmd* pCmd = pOwner->GetCurrentCommand();
			if (pCmd)
			{
				float rotSpeed = phys_gunrotspeed.GetFloat();
				float deltaYaw = -pCmd->mousedx * rotSpeed;
				float deltaPitch = pCmd->mousedy * rotSpeed;
				matrix3x4_t curMat, yawMat, pitchMat, tmpMat, nextMat;
				AngleMatrix(m_rawRotation, curMat);
				MatrixBuildRotationAboutAxis(Vector(0, 0, 1), deltaYaw, yawMat);
				MatrixBuildRotationAboutAxis(right, deltaPitch, pitchMat);
				ConcatTransforms(yawMat, curMat, tmpMat);
				ConcatTransforms(pitchMat, tmpMat, nextMat);
				MatrixAngles(nextMat, m_rawRotation);
			}
			if (pOwner->m_nButtons & IN_SPEED)
			{
				m_gravCallback.m_targetRotation.x = round(m_rawRotation.x / 45.0f) * 45.0f;
				m_gravCallback.m_targetRotation.y = round(m_rawRotation.y / 45.0f) * 45.0f;
				m_gravCallback.m_targetRotation.z = round(m_rawRotation.z / 45.0f) * 45.0f;
			}
			else
			{
				m_gravCallback.m_targetRotation = m_rawRotation;
			}
		}
		else
		{
			float yawDiff = pOwner->EyeAngles().y - m_lastYaw;
			matrix3x4_t curMatrix, incMatrix, nextMatrix;
			AngleMatrix(m_rawRotation, curMatrix);
			AngleMatrix(QAngle(0, yawDiff, 0), incMatrix);
			ConcatTransforms(incMatrix, curMatrix, nextMatrix);
			MatrixAngles(nextMatrix, m_rawRotation);
			m_gravCallback.m_targetRotation = m_rawRotation;
		}
		m_lastYaw = pOwner->EyeAngles().y;
		Vector newPosition = start + forward * m_distance;
		if (m_bHoldingNPC)
		{
			CAI_BaseNPC* pNPC = pObject->MyNPCPointer();
			if (pNPC && pNPC->IsAlive())
			{
				Vector targetOrigin = newPosition - pNPC->WorldSpaceCenter() + pNPC->GetAbsOrigin();
				Vector moveVel = (targetOrigin - pNPC->GetAbsOrigin()) * 15.0f;
				pNPC->SetAbsVelocity(moveVel);
				pNPC->AddFlag(FL_FLY);
				pNPC->SetGroundEntity(NULL);
				QAngle npcAng = pNPC->GetAbsAngles();
				npcAng.y = m_gravCallback.m_targetRotation.y;
				pNPC->SetAbsAngles(npcAng);
				m_gravCallback.m_targetPosition = newPosition;
				m_gravCallback.m_worldPosition = pNPC->WorldSpaceCenter();
				m_movementLength = (newPosition - pNPC->GetAbsOrigin()).Length();
			}
			else
			{
				DetachObject();
			}
		}
		else
		{
			pObject->TakeDamage(CTakeDamageInfo(this, pOwner, 0, DMG_PHYSGUN));
			Vector awayFromPlayer = start + forward * 24.0f;
			UTIL_TraceLine(start, awayFromPlayer, MASK_SOLID, pOwner, COLLISION_GROUP_NONE, &tr);
			if (tr.fraction == 1.0f)
			{
				UTIL_TraceLine(awayFromPlayer, newPosition, MASK_SOLID, pObject, COLLISION_GROUP_NONE, &tr);
				Vector dir = tr.endpos - newPosition;
				float dist = VectorNormalize(dir);
				float maxDist = m_gravCallback.m_maxVel * gpGlobals->frametime;
				if (dist > maxDist)
				{
					newPosition += dir * maxDist;
				}
				else
				{
					newPosition = tr.endpos;
				}
			}
			else
			{
				newPosition = tr.endpos;
			}
			m_gravCallback.SetTargetPosition(newPosition);
			Vector dir = (newPosition - pObject->GetLocalOrigin());
			m_movementLength = dir.Length();
		}
	}
	else
	{
		m_gravCallback.SetTargetPosition(end);
	}
	NetworkStateChanged();
}
void CWeaponGravityGun::EffectDestroy(void)
{
	m_active = false;
	SoundStop();
	DetachObject();
}
void CWeaponGravityGun::DetachObject(void)
{
	if (m_hObject)
	{
		CBasePlayer* pOwner = ToBasePlayer(GetOwner());
		if (m_bHoldingNPC)
		{
			CAI_BaseNPC* pNPC = m_hObject->MyNPCPointer();
			if (pNPC)
			{
				pNPC->SetMoveType(m_savedNPCMoveType);
				pNPC->RemoveFlag(FL_FLY);
				pNPC->ClearCondition(COND_NPC_FREEZE);
			}
			m_bHoldingNPC = false;
		}
		else
		{
			Pickup_OnPhysGunDrop(m_hObject, pOwner, DROPPED_BY_CANNON);
			m_gravCallback.DetachEntity();
		}
		m_hObject = NULL;
	}
}
void CWeaponGravityGun::AttachObject(CBaseEntity* pObject, IPhysicsObject* pPhysics, const Vector& start, const Vector& end, float distance)
{
	if (!pObject)
		return;
	if (pObject->IsNPC())
	{
		CAI_BaseNPC* pNPC = pObject->MyNPCPointer();
		if (pNPC && pNPC->IsAlive())
		{
			m_hObject = pObject;
			m_bHoldingNPC = true;
			m_savedNPCMoveType = pNPC->GetMoveType();
			m_distance = clamp(distance, phys_gunmindist.GetFloat(), phys_gunmaxdist.GetFloat());
			m_originalObjectPosition = pNPC->GetAbsOrigin();
			m_rawRotation = pNPC->GetAbsAngles();
			pNPC->SetMoveType(MOVETYPE_FLY);
			pNPC->AddFlag(FL_FLY);
			pNPC->SetGroundEntity(NULL);
			pNPC->SetCondition(COND_NPC_FREEZE);
			m_gravCallback.m_targetPosition = end;
			m_gravCallback.m_worldPosition = pNPC->WorldSpaceCenter();
			m_gravCallback.m_targetRotation = m_rawRotation;
		}
		return;
	}
	if (pPhysics && pObject->GetMoveType() == MOVETYPE_VPHYSICS)
	{
		m_hObject = pObject;
		m_bHoldingNPC = false;
		m_distance = clamp(distance, phys_gunmindist.GetFloat(), phys_gunmaxdist.GetFloat());
		CRagdollProp* pRagdoll = dynamic_cast<CRagdollProp*>(pObject);
		if (pRagdoll && pRagdoll->GetRagdoll())
		{
			ragdoll_t* pRag = pRagdoll->GetRagdoll();
			for (int i = 0; i < pRag->listCount; i++)
			{
				if (pRag->list[i].pObject)
				{
					pRag->list[i].pObject->EnableMotion(true);
					pRag->list[i].pObject->Wake();
				}
			}
		}
		else
		{
			pPhysics->EnableMotion(true);
			pPhysics->Wake();
		}
		UntrackFrozenEntity(pObject);
		m_gravCallback.AttachEntity(pObject, pPhysics, end);
		m_gravCallback.SetMaxVelocity(phys_gunvel.GetFloat());
		m_rawRotation = m_gravCallback.m_targetRotation;
		m_originalObjectPosition = pObject->GetAbsOrigin();
		CBasePlayer* pOwner = ToBasePlayer(GetOwner());
		if (pOwner)
		{
			Pickup_OnPhysGunPickup(pObject, pOwner);
		}
	}
}
void CWeaponGravityGun::PrimaryAttack(void)
{
	if (!m_active)
	{
		SendWeaponAnim(ACT_VM_PRIMARYATTACK);
		EffectCreate();
		SoundCreate();
	}
	else
	{
		EffectUpdate();
		SoundUpdate();
	}
}
void CWeaponGravityGun::SecondaryAttack(void)
{
	m_flNextSecondaryAttack = gpGlobals->curtime + 0.15f;
	if (m_active && m_hObject != NULL)
	{
		FreezeObject();
	}
}
bool CWeaponGravityGun::Reload(void)
{
	if (m_active)
		return false;
	if (gpGlobals->curtime - m_flLastReloadTime < 0.4f)
	{
		UnfreezeAll();
		m_flLastReloadTime = 0.0f;
	}
	else
	{
		UnfreezeSingle();
		m_flLastReloadTime = gpGlobals->curtime;
	}
	return true;
}
void CWeaponGravityGun::WeaponIdle(void)
{
	if (HasWeaponIdleTimeElapsed())
	{
		SendWeaponAnim(ACT_VM_IDLE);
		if (m_active)
		{
			EffectDestroy();
			SoundDestroy();
		}
	}
}
void CWeaponGravityGun::ItemPostFrame(void)
{
	CBasePlayer* pOwner = ToBasePlayer(GetOwner());
	if (!pOwner)
		return;
	if (pOwner->m_afButtonPressed & IN_ATTACK2)
	{
		SecondaryAttack();
	}
	else if (pOwner->m_nButtons & IN_ATTACK)
	{
		PrimaryAttack();
	}
	else if (pOwner->m_afButtonPressed & IN_RELOAD)
	{
		Reload();
	}
	else
	{
		WeaponIdle();
	}
}
void CWeaponGravityGun::SoundCreate(void)
{
	m_soundState = SS_SCANNING;
	SoundStart();
}
void CWeaponGravityGun::SoundDestroy(void)
{
	SoundStop();
}
void CWeaponGravityGun::SoundStop(void)
{
	CBaseEntity* pOwner = GetOwner();
	if (!pOwner)
		return;
	pOwner->StopSound("Weapon_Physgun.Scanning");
	pOwner->StopSound("Weapon_Physgun.LockedOn");
	pOwner->StopSound("Weapon_Physgun.LightObject");
	pOwner->StopSound("Weapon_Physgun.HeavyObject");
}
static float UTIL_LineFraction(float value, float low, float high, float scale)
{
	value = clamp(value, low, high);
	float delta = high - low;
	if (delta == 0)
		return 0;
	return scale * (value - low) / delta;
}
void CWeaponGravityGun::SoundStart(void)
{
	CPASAttenuationFilter filter(GetOwner());
	filter.MakeReliable();
	switch (m_soundState)
	{
	case SS_SCANNING:
		EmitSound(filter, GetOwner()->entindex(), "Weapon_Physgun.Scanning");
		break;
	case SS_LOCKEDON:
		EmitSound(filter, GetOwner()->entindex(), "Weapon_Physgun.LockedOn");
		EmitSound(filter, GetOwner()->entindex(), "Weapon_Physgun.Scanning");
		EmitSound(filter, GetOwner()->entindex(), "Weapon_Physgun.LightObject");
		EmitSound(filter, GetOwner()->entindex(), "Weapon_Physgun.HeavyObject");
		break;
	}
}
void CWeaponGravityGun::SoundUpdate(void)
{
	int newState = m_hObject ? SS_LOCKEDON : SS_SCANNING;
	if (newState != m_soundState)
	{
		SoundStop();
		m_soundState = newState;
		SoundStart();
	}
	if (m_soundState == SS_LOCKEDON && m_hObject)
	{
		CPASAttenuationFilter filter(GetOwner());
		filter.MakeReliable();
		float height = m_hObject->GetAbsOrigin().z - m_originalObjectPosition.z;
		int pitch = 90 + (int)UTIL_LineFraction(height, 0, 500, 60);
		CSoundParameters params;
		if (GetParametersForSound("Weapon_Physgun.LockedOn", params, NULL))
		{
			EmitSound_t ep(params);
			ep.m_nFlags = SND_CHANGE_VOL | SND_CHANGE_PITCH;
			ep.m_nPitch = pitch;
			EmitSound(filter, GetOwner()->entindex(), ep);
		}
		float distance = UTIL_LineFraction(m_movementLength, 0, 200, 1.0f);
		IPhysicsObject* pPhys = m_hObject->VPhysicsGetObject();
		float mass = pPhys ? pPhys->GetMass() : 100.0f;
		float fade = UTIL_LineFraction(mass, 50, 500, 1.0f);
		if (GetParametersForSound("Weapon_Physgun.LightObject", params, NULL))
		{
			EmitSound_t ep(params);
			ep.m_nFlags = SND_CHANGE_VOL;
			ep.m_flVolume = fade * distance;
			EmitSound(filter, GetOwner()->entindex(), ep);
		}
		if (GetParametersForSound("Weapon_Physgun.HeavyObject", params, NULL))
		{
			EmitSound_t ep(params);
			ep.m_nFlags = SND_CHANGE_VOL;
			ep.m_flVolume = (1.0f - fade) * distance;
			EmitSound(filter, GetOwner()->entindex(), ep);
		}
	}
}