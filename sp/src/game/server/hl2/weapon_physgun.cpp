//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Garry's Mod-style Physics Gun (weapon_physgun) - Server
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
#include "in_buttons.h"
#include "IEffects.h"
#include "engine/IEngineSound.h"
#include "ndebugoverlay.h"
#include "physics_saverestore.h"
#include "player_pickup.h"
#include "soundemittersystem/isoundemittersystembase.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

#define PHYSGUN_BEAM_SPRITE		"sprites/physbeam.vmt"
#define MAX_FROZEN_PROPS		256
#define PHYSGUN_MAX_PHYS_OBJECTS 32

ConVar phys_gunmass("phys_gunmass", "200");
ConVar phys_gunvel("phys_gunvel", "600");
ConVar phys_gunforce("phys_gunforce", "5e5");
ConVar phys_guntorque("phys_guntorque", "250");

ConVar physgun_minrange("physgun_minrange", "40", FCVAR_NONE, "Minimum hold distance for the physics gun.");
ConVar physgun_maxrange("physgun_maxrange", "4096", FCVAR_NONE, "Maximum hold/grab distance for the physics gun.");
ConVar physgun_wheelspeed("physgun_wheelspeed", "24", FCVAR_NONE, "Minimum distance step per scroll wheel tick.");
ConVar physgun_rotationspeed("physgun_rotationspeed", "0.25", FCVAR_NONE, "Mouse rotation sensitivity while holding USE.");
ConVar physgun_rotation_snap("physgun_rotation_snap", "45", FCVAR_NONE, "Angle snap increment in degrees when holding SPEED while rotating.");

static int g_physgunBeam;

//-----------------------------------------------------------------------------
// Helper: normalize angle to [-180, 180) and snap to increment
//-----------------------------------------------------------------------------
static float SnapAngleToIncrement(float angle, float increment)
{
	if (increment <= 0.0f)
		return anglemod(angle);

	float normalized = AngleNormalize(angle);
	float snapped = floorf((normalized / increment) + 0.5f) * increment;
	return AngleNormalize(snapped);
}

//-----------------------------------------------------------------------------
// Purpose: Physics motion controller for holding and rotating a grabbed prop
//-----------------------------------------------------------------------------
class CGravControllerPoint : public IMotionEvent
{
	DECLARE_SIMPLE_DATADESC();

public:
	CGravControllerPoint(void);
	~CGravControllerPoint(void);

	void AttachEntity(CBaseEntity* pEntity, IPhysicsObject* pPhys, int physIndex, const Vector& position);
	void DetachEntity(void);

	void SetMaxVelocity(float maxVel)
	{
		m_maxVel = maxVel;
	}

	void SetTargetPosition(const Vector& target)
	{
		m_targetPosition = target;
		if (m_attachedEntity == NULL)
		{
			m_worldPosition = target;
		}
		m_timeToArrive = gpGlobals->frametime;
	}

	IPhysicsObject* GetAttachedPhysicsObject(void) const;

	IMotionEvent::simresult_e Simulate(IPhysicsMotionController* pController, IPhysicsObject* pObject, float deltaTime, Vector& linear, AngularImpulse& angular);

	Vector			m_localPosition;
	Vector			m_targetPosition;
	Vector			m_worldPosition;
	float			m_saveLinearDamping;
	float			m_saveRotDamping;
	float			m_maxVel;
	float			m_maxAcceleration;
	Vector			m_maxAngularAcceleration;
	EHANDLE			m_attachedEntity;
	int				m_attachedPhysIndex;
	QAngle			m_targetRotation;
	float			m_timeToArrive;

	IPhysicsMotionController* m_controller;
};

BEGIN_SIMPLE_DATADESC(CGravControllerPoint)

DEFINE_FIELD(m_localPosition, FIELD_VECTOR),
DEFINE_FIELD(m_targetPosition, FIELD_POSITION_VECTOR),
DEFINE_FIELD(m_worldPosition, FIELD_POSITION_VECTOR),
DEFINE_FIELD(m_saveLinearDamping, FIELD_FLOAT),
DEFINE_FIELD(m_saveRotDamping, FIELD_FLOAT),
DEFINE_FIELD(m_maxVel, FIELD_FLOAT),
DEFINE_FIELD(m_maxAcceleration, FIELD_FLOAT),
DEFINE_FIELD(m_maxAngularAcceleration, FIELD_VECTOR),
DEFINE_FIELD(m_attachedEntity, FIELD_EHANDLE),
DEFINE_FIELD(m_attachedPhysIndex, FIELD_INTEGER),
DEFINE_FIELD(m_targetRotation, FIELD_VECTOR),
DEFINE_FIELD(m_timeToArrive, FIELD_FLOAT),

// Physptrs can't be saved in embedded classes... this is to silence classcheck
// DEFINE_PHYSPTR( m_controller ),

END_DATADESC()

CGravControllerPoint::CGravControllerPoint(void)
{
	m_attachedEntity = NULL;
	m_attachedPhysIndex = 0;
	m_controller = NULL;
	m_saveLinearDamping = 0.0f;
	m_saveRotDamping = 0.0f;
	m_maxVel = 600.0f;
	m_maxAcceleration = 0.0f;
	m_maxAngularAcceleration.Init();
	m_targetRotation.Init();
	m_timeToArrive = 0.0f;
}

CGravControllerPoint::~CGravControllerPoint(void)
{
	DetachEntity();
}

IPhysicsObject* CGravControllerPoint::GetAttachedPhysicsObject(void) const
{
	CBaseEntity* pEntity = m_attachedEntity.Get();
	if (!pEntity)
		return NULL;

	IPhysicsObject* pList[PHYSGUN_MAX_PHYS_OBJECTS];
	int count = pEntity->VPhysicsGetObjectList(pList, ARRAYSIZE(pList));
	if (count <= 0)
		return pEntity->VPhysicsGetObject();

	int idx = clamp(m_attachedPhysIndex, 0, count - 1);
	return pList[idx];
}

void CGravControllerPoint::AttachEntity(CBaseEntity* pEntity, IPhysicsObject* pPhys, int physIndex, const Vector& position)
{
	m_attachedEntity = pEntity;
	m_attachedPhysIndex = physIndex;

	pPhys->WorldToLocal(&m_localPosition, position);
	m_worldPosition = position;

	pPhys->GetDamping(&m_saveLinearDamping, &m_saveRotDamping);
	float linearDamping = 2.0f;
	float rotDamping = 4.0f;
	pPhys->SetDamping(&linearDamping, &rotDamping);

	m_controller = physenv->CreateMotionController(this);
	m_controller->AttachObject(pPhys, true);
	m_controller->SetPriority(IPhysicsMotionController::HIGH_PRIORITY);

	SetTargetPosition(position);
	m_maxAcceleration = clamp(phys_gunforce.GetFloat() * pPhys->GetInvMass(), 500.0f, 3500.0f);

	QAngle physAngles;
	pPhys->GetPosition(NULL, &physAngles);
	m_targetRotation = physAngles;

	float torque = phys_guntorque.GetFloat();
	m_maxAngularAcceleration = torque * pPhys->GetInvInertia();
	for (int i = 0; i < 3; i++)
	{
		m_maxAngularAcceleration[i] = clamp(m_maxAngularAcceleration[i], 100.0f, 3600.0f);
	}
}

void CGravControllerPoint::DetachEntity(void)
{
	IPhysicsObject* pPhys = GetAttachedPhysicsObject();
	if (pPhys)
	{
		pPhys->Wake();
		pPhys->SetDamping(&m_saveLinearDamping, &m_saveRotDamping);
	}

	m_attachedEntity = NULL;
	m_attachedPhysIndex = 0;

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
	linear = vec3_origin;
	angular = vec3_origin;

	if (deltaTime <= 0.0f)
		return SIM_NOTHING;

	Vector vel;
	AngularImpulse angVel;

	float fracRemainingSimTime = 1.0f;
	if (m_timeToArrive > 0.0f)
	{
		fracRemainingSimTime *= deltaTime / m_timeToArrive;
		if (fracRemainingSimTime > 1.0f)
		{
			fracRemainingSimTime = 1.0f;
		}
	}

	m_timeToArrive -= deltaTime;
	if (m_timeToArrive < 0.0f)
	{
		m_timeToArrive = 0.0f;
	}

	float invDeltaTime = (1.0f / deltaTime);

	Vector world;
	pObject->LocalToWorld(&world, m_localPosition);
	m_worldPosition = world;

	pObject->GetVelocity(&vel, &angVel);

	// Predict grab point forward slightly for smooth damping
	Vector predictedWorld = world + vel * deltaTime;
	Vector delta = (m_targetPosition - predictedWorld);

	// Anti-explosion: prevent massive spring forces when blocked by world brushes or heavy obstacles
	float distToTarget = delta.Length();
	const float MAX_PHYSGUN_PULL_DIST = 512.0f;
	if (distToTarget > MAX_PHYSGUN_PULL_DIST && distToTarget > 0.0f)
	{
		delta *= (MAX_PHYSGUN_PULL_DIST / distToTarget);
	}

	delta *= fracRemainingSimTime * invDeltaTime;

	// Clamp future velocity to max speed
	Vector nextVel = delta + vel;
	float nextSpeed = nextVel.Length();
	if (nextSpeed > m_maxVel && nextSpeed > 0.0f)
	{
		nextVel *= (m_maxVel / nextSpeed);
		delta = nextVel - vel;
	}

	delta *= invDeltaTime;

	float linearAccel = delta.Length();
	if (linearAccel > m_maxAcceleration && linearAccel > 0.0f)
	{
		delta *= m_maxAcceleration / linearAccel;
	}

	// Apply linear acceleration at center of mass so rotation control stays clean and uncoupled
	if (delta.IsValid())
	{
		linear += delta;
	}

	// Orientation PD controller toward m_targetRotation
	Vector curOrigin;
	QAngle curAngles;
	pObject->GetPosition(&curOrigin, &curAngles);

	Quaternion qCur, qTarget, qInvCur, qDelta;
	AngleQuaternion(curAngles, qCur);
	AngleQuaternion(m_targetRotation, qTarget);
	QuaternionConjugate(qCur, qInvCur);
	QuaternionMult(qTarget, qInvCur, qDelta);

	// Take shortest rotation path
	if (qDelta.w < 0.0f)
	{
		qDelta.x = -qDelta.x;
		qDelta.y = -qDelta.y;
		qDelta.z = -qDelta.z;
		qDelta.w = -qDelta.w;
	}

	Vector worldAxis;
	float angleDeg = 0.0f;
	QuaternionAxisAngle(qDelta, worldAxis, angleDeg);

	// Transform world-space angular error into object-local axes
	VMatrix curMat = SetupMatrixOrgAngles(curOrigin, curAngles);
	AngularImpulse localError = WorldToLocalRotation(curMat, worldAxis * angleDeg, 1.0f);

	// Critically damped PD torque in object-local axes
	AngularImpulse targetAngVel = localError * 12.0f;
	AngularImpulse rotAccel = (targetAngVel - angVel) * invDeltaTime;

	for (int i = 0; i < 3; i++)
	{
		if (rotAccel[i] > m_maxAngularAcceleration[i])
			rotAccel[i] = m_maxAngularAcceleration[i];
		else if (rotAccel[i] < -m_maxAngularAcceleration[i])
			rotAccel[i] = -m_maxAngularAcceleration[i];
	}

	if (rotAccel.IsValid())
	{
		angular += rotAccel;
	}

	return SIM_GLOBAL_ACCELERATION;
}

//-----------------------------------------------------------------------------
// Purpose: CWeaponPhysGun
//-----------------------------------------------------------------------------
class CWeaponPhysGun : public CBaseCombatWeapon
{
	DECLARE_DATADESC();

public:
	DECLARE_CLASS(CWeaponPhysGun, CBaseCombatWeapon);

	CWeaponPhysGun();

	void Spawn(void);
	void OnRestore(void);
	void Precache(void);

	void PrimaryAttack(void);
	void SecondaryAttack(void);
	void WeaponIdle(void);
	void ItemPostFrame(void);
	bool Reload(void);
	bool HasAnyAmmo(void);

	virtual bool Holster(CBaseCombatWeapon* pSwitchingTo)
	{
		EffectDestroy();
		SoundDestroy();
		return BaseClass::Holster(pSwitchingTo);
	}

	virtual void Drop(const Vector& vecVelocity)
	{
		EffectDestroy();
		SoundDestroy();
		BaseClass::Drop(vecVelocity);
	}

	void AttachObject(CBaseEntity* pObject, int physicsBone, const Vector& start, const Vector& end, float distance);
	void DetachObject(void);

	void FreezeHeldObject(void);
	void UnfreezeObject(CBaseEntity* pObject);
	void UnfreezeAllObjects(void);
	void TrackFrozenObject(CBaseEntity* pObject);
	void UntrackFrozenObject(CBaseEntity* pObject);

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
		if (m_bActive)
		{
			caps |= FCAP_DIRECTIONAL_USE;
		}
		return caps;
	}

	DECLARE_SERVERCLASS();

private:
	CNetworkVar(int, m_bActive);
	CNetworkHandle(CBaseEntity, m_hObject);
	CNetworkVector(m_vecLocalHitPos);
	CNetworkVar(int, m_viewModelIndex);

	float		m_distance;
	float		m_movementLength;
	float		m_lastYaw;
	int			m_soundState;
	Vector		m_originalObjectPosition;

	bool		m_bWaitForAttackRelease;
	bool		m_bRotating;
	bool		m_bWasSnapping;
	QAngle		m_angUnsnappedRotation;
	QAngle		m_angLockedEyeAngles;
	float		m_flLastReloadTime;

	CGravControllerPoint	m_gravCallback;
	EHANDLE					m_FrozenObjects[MAX_FROZEN_PROPS];

	// Mass override & collision safety
	float					m_rgSavedMass[PHYSGUN_MAX_PHYS_OBJECTS];
	Vector					m_rgSavedInertia[PHYSGUN_MAX_PHYS_OBJECTS];
	int						m_nSavedCollisionGroup;
	bool					m_bHasSavedCollisionGroup;
};

IMPLEMENT_SERVERCLASS_ST(CWeaponPhysGun, DT_WeaponPhysGun)
SendPropVector(SENDINFO_NAME(m_gravCallback.m_targetPosition, m_targetPosition), -1, SPROP_COORD),
SendPropVector(SENDINFO_NAME(m_gravCallback.m_worldPosition, m_worldPosition), -1, SPROP_COORD),
SendPropEHandle(SENDINFO(m_hObject)),
SendPropVector(SENDINFO(m_vecLocalHitPos), -1, SPROP_COORD),
SendPropInt(SENDINFO(m_bActive), 1, SPROP_UNSIGNED),
SendPropModelIndex(SENDINFO(m_viewModelIndex)),
END_SEND_TABLE()

LINK_ENTITY_TO_CLASS(weapon_physgun, CWeaponPhysGun);
PRECACHE_WEAPON_REGISTER(weapon_physgun);

BEGIN_DATADESC(CWeaponPhysGun)

DEFINE_FIELD(m_bActive, FIELD_INTEGER),
DEFINE_FIELD(m_hObject, FIELD_EHANDLE),
DEFINE_FIELD(m_vecLocalHitPos, FIELD_VECTOR),
DEFINE_FIELD(m_viewModelIndex, FIELD_INTEGER),
DEFINE_FIELD(m_distance, FIELD_FLOAT),
DEFINE_FIELD(m_movementLength, FIELD_FLOAT),
DEFINE_FIELD(m_lastYaw, FIELD_FLOAT),
DEFINE_FIELD(m_soundState, FIELD_INTEGER),
DEFINE_FIELD(m_originalObjectPosition, FIELD_POSITION_VECTOR),
DEFINE_FIELD(m_bWaitForAttackRelease, FIELD_BOOLEAN),
DEFINE_FIELD(m_bRotating, FIELD_BOOLEAN),
DEFINE_FIELD(m_bWasSnapping, FIELD_BOOLEAN),
DEFINE_FIELD(m_angUnsnappedRotation, FIELD_VECTOR),
DEFINE_FIELD(m_angLockedEyeAngles, FIELD_VECTOR),
DEFINE_FIELD(m_flLastReloadTime, FIELD_TIME),

DEFINE_EMBEDDED(m_gravCallback),
// Physptrs can't be saved in embedded classes..
DEFINE_PHYSPTR(m_gravCallback.m_controller),
DEFINE_AUTO_ARRAY(m_FrozenObjects, FIELD_EHANDLE),
DEFINE_AUTO_ARRAY(m_rgSavedMass, FIELD_FLOAT),
DEFINE_AUTO_ARRAY(m_rgSavedInertia, FIELD_VECTOR),
DEFINE_FIELD(m_nSavedCollisionGroup, FIELD_INTEGER),
DEFINE_FIELD(m_bHasSavedCollisionGroup, FIELD_BOOLEAN),

END_DATADESC()

enum physgun_soundstate { SS_SCANNING, SS_LOCKEDON };

//=========================================================
//=========================================================
CWeaponPhysGun::CWeaponPhysGun()
{
	m_bActive = 0;
	m_bFiresUnderwater = true;
	m_distance = 0.0f;
	m_movementLength = 0.0f;
	m_lastYaw = 0.0f;
	m_soundState = SS_SCANNING;
	m_bWaitForAttackRelease = false;
	m_bRotating = false;
	m_bWasSnapping = false;
	m_angUnsnappedRotation.Init();
	m_angLockedEyeAngles.Init();
	m_flLastReloadTime = -10.0f;
	m_vecLocalHitPos.Init();
	m_bHasSavedCollisionGroup = false;
	m_nSavedCollisionGroup = 0;
	for (int i = 0; i < PHYSGUN_MAX_PHYS_OBJECTS; i++)
	{
		m_rgSavedMass[i] = 0.0f;
		m_rgSavedInertia[i].Init();
	}
}

void CWeaponPhysGun::Spawn(void)
{
	BaseClass::Spawn();
	SetModel(GetWorldModel());
	FallInit();
}

void CWeaponPhysGun::OnRestore(void)
{
	BaseClass::OnRestore();

	if (m_gravCallback.m_controller)
	{
		m_gravCallback.m_controller->SetEventHandler(&m_gravCallback);
	}
}

void CWeaponPhysGun::Precache(void)
{
	BaseClass::Precache();

	g_physgunBeam = PrecacheModel(PHYSGUN_BEAM_SPRITE);

	PrecacheScriptSound("Weapon_Physgun.Scanning");
	PrecacheScriptSound("Weapon_Physgun.LockedOn");
	PrecacheScriptSound("Weapon_Physgun.LightObject");
	PrecacheScriptSound("Weapon_Physgun.HeavyObject");
}

//-----------------------------------------------------------------------------
// Purpose: Freeze / unfreeze helpers (safe outside physics callbacks)
//-----------------------------------------------------------------------------
void CWeaponPhysGun::TrackFrozenObject(CBaseEntity* pObject)
{
	if (!pObject)
		return;

	int freeSlot = -1;
	for (int i = 0; i < MAX_FROZEN_PROPS; i++)
	{
		CBaseEntity* pExisting = m_FrozenObjects[i].Get();
		if (pExisting == pObject)
			return;

		if (!pExisting && freeSlot < 0)
		{
			freeSlot = i;
		}
	}

	if (freeSlot >= 0)
	{
		m_FrozenObjects[freeSlot] = pObject;
	}
	else
	{
		// Shift / overwrite slot 0 if full
		m_FrozenObjects[0] = pObject;
	}
}

void CWeaponPhysGun::UntrackFrozenObject(CBaseEntity* pObject)
{
	if (!pObject)
		return;

	for (int i = 0; i < MAX_FROZEN_PROPS; i++)
	{
		if (m_FrozenObjects[i].Get() == pObject)
		{
			m_FrozenObjects[i] = NULL;
		}
	}
}

void CWeaponPhysGun::UnfreezeObject(CBaseEntity* pObject)
{
	if (!pObject || PhysIsInCallback())
		return;

	IPhysicsObject* pList[PHYSGUN_MAX_PHYS_OBJECTS];
	int count = pObject->VPhysicsGetObjectList(pList, ARRAYSIZE(pList));
	for (int i = 0; i < count; i++)
	{
		if (pList[i] && !pList[i]->IsStatic())
		{
			pList[i]->EnableMotion(true);
			pList[i]->Wake();
		}
	}

	UntrackFrozenObject(pObject);
}

void CWeaponPhysGun::FreezeHeldObject(void)
{
	CBaseEntity* pObject = m_hObject.Get();
	if (!pObject || PhysIsInCallback())
		return;

	Vector sparkPos = m_gravCallback.m_worldPosition;

	// Detach motion controller first so damping is restored cleanly
	DetachObject();

	IPhysicsObject* pList[PHYSGUN_MAX_PHYS_OBJECTS];
	int count = pObject->VPhysicsGetObjectList(pList, ARRAYSIZE(pList));
	for (int i = 0; i < count; i++)
	{
		if (pList[i] && !pList[i]->IsStatic())
		{
			pList[i]->SetVelocityInstantaneous(&vec3_origin, &vec3_origin);
			pList[i]->EnableMotion(false);
		}
	}

	TrackFrozenObject(pObject);

	g_pEffects->Sparks(sparkPos);
	WeaponSound(SPECIAL1);

	EffectDestroy();
	SoundDestroy();

	// Require player to release and re-press IN_ATTACK before grabbing again
	m_bWaitForAttackRelease = true;
}

void CWeaponPhysGun::UnfreezeAllObjects(void)
{
	if (PhysIsInCallback())
		return;

	bool bAnyUnfrozen = false;
	for (int i = 0; i < MAX_FROZEN_PROPS; i++)
	{
		CBaseEntity* pEnt = m_FrozenObjects[i].Get();
		if (pEnt)
		{
			IPhysicsObject* pList[PHYSGUN_MAX_PHYS_OBJECTS];
			int count = pEnt->VPhysicsGetObjectList(pList, ARRAYSIZE(pList));
			for (int j = 0; j < count; j++)
			{
				if (pList[j] && !pList[j]->IsStatic() && !pList[j]->IsMotionEnabled())
				{
					pList[j]->EnableMotion(true);
					pList[j]->Wake();
					bAnyUnfrozen = true;
				}
			}
			m_FrozenObjects[i] = NULL;
		}
	}

	if (bAnyUnfrozen)
	{
		WeaponSound(RELOAD);
	}
}

//-----------------------------------------------------------------------------
// Purpose: Beam & hold lifecycle
//-----------------------------------------------------------------------------
void CWeaponPhysGun::EffectCreate(void)
{
	EffectUpdate();
	m_bActive = 1;
	NetworkStateChanged();
}

void CWeaponPhysGun::EffectUpdate(void)
{
	CBasePlayer* pOwner = ToBasePlayer(GetOwner());
	if (!pOwner)
		return;

	m_viewModelIndex = pOwner->entindex();
	CBaseViewModel* vm = pOwner->GetViewModel();
	if (vm)
	{
		m_viewModelIndex = vm->entindex();
	}

	// Lock or track player eye angles for IN_USE rotation
	bool bUseHeld = (pOwner->m_nButtons & IN_USE) != 0;
	if (m_hObject.Get() != NULL && bUseHeld)
	{
		if (!m_bRotating)
		{
			m_bRotating = true;
			m_angLockedEyeAngles = pOwner->EyeAngles();
			m_angUnsnappedRotation = m_gravCallback.m_targetRotation;
			m_bWasSnapping = false;
		}
		else
		{
			// Keep server eye angles consistent with client camera lock
			QAngle curEye = pOwner->EyeAngles();
			if (fabsf(AngleDiff(curEye.x, m_angLockedEyeAngles.x)) > 0.1f ||
				fabsf(AngleDiff(curEye.y, m_angLockedEyeAngles.y)) > 0.1f)
			{
				pOwner->SnapEyeAngles(m_angLockedEyeAngles);
			}
		}
	}
	else
	{
		m_bRotating = false;
		m_bWasSnapping = false;
		m_angLockedEyeAngles = pOwner->EyeAngles();
	}

	Vector forward, right, up;
	AngleVectors(m_angLockedEyeAngles, &forward, &right, &up);

	Vector start = pOwner->Weapon_ShootPosition();
	float maxRange = physgun_maxrange.GetFloat();
	float minRange = physgun_minrange.GetFloat();
	Vector end = start + forward * maxRange;

	trace_t tr;
	UTIL_TraceLine(start, end, MASK_SHOT, pOwner, COLLISION_GROUP_NONE, &tr);
	end = tr.endpos;
	float traceDist = tr.fraction * maxRange;

	if (m_hObject.Get() == NULL && tr.DidHitNonWorldEntity() && tr.m_pEnt)
	{
		CBaseEntity* pEntity = tr.m_pEnt;
		if (!pEntity->IsPlayer() && pEntity->GetMoveType() == MOVETYPE_VPHYSICS)
		{
			IPhysicsObject* pPhysics = pEntity->VPhysicsGetObject();
			if (pPhysics && !pPhysics->IsStatic() && !PhysIsInCallback())
			{
				// Unfreeze automatically if grabbed with Left-Click
				if (!pPhysics->IsMotionEnabled())
				{
					UnfreezeObject(pEntity);
				}
				else
				{
					// Also ensure all ragdoll/child bodies are unfrozen when grabbed
					IPhysicsObject* pList[PHYSGUN_MAX_PHYS_OBJECTS];
					int count = pEntity->VPhysicsGetObjectList(pList, ARRAYSIZE(pList));
					for (int i = 0; i < count; i++)
					{
						if (pList[i] && !pList[i]->IsStatic() && !pList[i]->IsMotionEnabled())
						{
							pList[i]->EnableMotion(true);
							pList[i]->Wake();
						}
					}
					UntrackFrozenObject(pEntity);
				}

				ClearMultiDamage();
				pEntity->DispatchTraceAttack(CTakeDamageInfo(pOwner, pOwner, 0, DMG_PHYSGUN), forward, &tr);
				ApplyMultiDamage();

				float grabDist = clamp(traceDist, minRange, maxRange);
				AttachObject(pEntity, tr.physicsbone, start, tr.endpos, grabDist);
				m_lastYaw = m_angLockedEyeAngles.y;
			}
		}
	}

	CBaseEntity* pObject = m_hObject.Get();
	if (pObject)
	{
		// Scroll-wheel distance adjustment (IN_WEAPON1 = push, IN_WEAPON2 = pull)
		float wheelStep = MAX(m_distance * 0.08f, physgun_wheelspeed.GetFloat());
		if (pOwner->m_nButtons & IN_WEAPON1)
		{
			m_distance = clamp(m_distance + wheelStep, minRange, maxRange);
		}
		if (pOwner->m_nButtons & IN_WEAPON2)
		{
			m_distance = clamp(m_distance - wheelStep, minRange, maxRange);
		}

		// Rotation handling
		if (m_bRotating)
		{
			const CUserCmd* pCmd = pOwner->GetCurrentCommand();
			if (pCmd && (pCmd->mousedx != 0 || pCmd->mousedy != 0))
			{
				float rotSpeed = physgun_rotationspeed.GetFloat();
				float yawDelta = -pCmd->mousedx * rotSpeed;
				float pitchDelta = pCmd->mousedy * rotSpeed;

				matrix3x4_t curMat, rotYaw, rotPitch, tmpMat, nextMat;
				AngleMatrix(m_angUnsnappedRotation, curMat);

				// Rotate around world up (yaw) and player's right vector (pitch)
				Vector worldUp(0.0f, 0.0f, 1.0f);
				MatrixBuildRotationAboutAxis(worldUp, yawDelta, rotYaw);
				MatrixBuildRotationAboutAxis(right, pitchDelta, rotPitch);

				ConcatTransforms(rotYaw, curMat, tmpMat);
				ConcatTransforms(rotPitch, tmpMat, nextMat);
				MatrixAngles(nextMat, m_angUnsnappedRotation);
			}

			if (pOwner->m_nButtons & IN_SPEED)
			{
				float snapInc = physgun_rotation_snap.GetFloat();
				m_gravCallback.m_targetRotation.x = SnapAngleToIncrement(m_angUnsnappedRotation.x, snapInc);
				m_gravCallback.m_targetRotation.y = SnapAngleToIncrement(m_angUnsnappedRotation.y, snapInc);
				m_gravCallback.m_targetRotation.z = SnapAngleToIncrement(m_angUnsnappedRotation.z, snapInc);
				m_bWasSnapping = true;
			}
			else
			{
				if (m_bWasSnapping)
				{
					m_angUnsnappedRotation = m_gravCallback.m_targetRotation;
					m_bWasSnapping = false;
				}
				m_gravCallback.m_targetRotation = m_angUnsnappedRotation;
			}
		}
		else
		{
			// Rotate object horizontally along with player's view yaw
			float yawDiff = m_angLockedEyeAngles.y - m_lastYaw;
			if (fabsf(yawDiff) > 0.001f)
			{
				matrix3x4_t curMat, incMat, nextMat;
				AngleMatrix(m_gravCallback.m_targetRotation, curMat);
				AngleMatrix(QAngle(0.0f, yawDiff, 0.0f), incMat);
				ConcatTransforms(incMat, curMat, nextMat);
				MatrixAngles(nextMat, m_gravCallback.m_targetRotation);
			}
			m_angUnsnappedRotation = m_gravCallback.m_targetRotation;
		}
		m_lastYaw = m_angLockedEyeAngles.y;

		// Notify object of physgun control
		pObject->TakeDamage(CTakeDamageInfo(this, pOwner, 0, DMG_PHYSGUN));

		Vector newPosition = start + forward * m_distance;
		m_gravCallback.SetTargetPosition(newPosition);

		Vector dir = (newPosition - pObject->GetLocalOrigin());
		m_movementLength = dir.Length();
	}
	else
	{
		m_gravCallback.SetTargetPosition(end);
		m_movementLength = 0.0f;
	}

	NetworkStateChanged();
}

void CWeaponPhysGun::EffectDestroy(void)
{
	m_bActive = 0;
	m_bRotating = false;
	m_bWasSnapping = false;
	SoundStop();

	DetachObject();
	NetworkStateChanged();
}

void CWeaponPhysGun::AttachObject(CBaseEntity* pObject, int physicsBone, const Vector& start, const Vector& end, float distance)
{
	IPhysicsObject* pList[PHYSGUN_MAX_PHYS_OBJECTS];
	int count = pObject ? pObject->VPhysicsGetObjectList(pList, ARRAYSIZE(pList)) : 0;
	IPhysicsObject* pPhysics = NULL;
	int physIndex = 0;

	if (count > 0)
	{
		physIndex = clamp(physicsBone, 0, count - 1);
		pPhysics = pList[physIndex];
	}
	else if (pObject)
	{
		pPhysics = pObject->VPhysicsGetObject();
	}

	if (pObject && pPhysics && !pPhysics->IsStatic() && pObject->GetMoveType() == MOVETYPE_VPHYSICS)
	{
		m_hObject = pObject;
		m_distance = distance;

		// 1. Player-prop collision safety:
		// Switch to COLLISION_GROUP_DEBRIS so the held prop never collides with or crushes the holding player,
		// preventing player crushing damage, penetration assertions, and VPhysics collision solver pair explosion.
		if (!m_bHasSavedCollisionGroup)
		{
			m_nSavedCollisionGroup = pObject->GetCollisionGroup();
			m_bHasSavedCollisionGroup = true;
		}
		pObject->SetCollisionGroup(COLLISION_GROUP_DEBRIS);
		pObject->CollisionRulesChanged();

		// 2. Weight override:
		// Save original mass and inertia. If an object is heavier than 100 kg, temporarily override
		// mass to 100 kg and scale its inertia tensor proportionally so it moves and rotates effortlessly.
		const float PHYSGUN_OVERRIDE_MASS = 100.0f;
		for (int i = 0; i < PHYSGUN_MAX_PHYS_OBJECTS; i++)
		{
			m_rgSavedMass[i] = 0.0f;
			m_rgSavedInertia[i].Init();
		}

		if (count > 0)
		{
			for (int i = 0; i < count; i++)
			{
				if (pList[i] && !pList[i]->IsStatic())
				{
					float originalMass = pList[i]->GetMass();
					m_rgSavedMass[i] = originalMass;
					m_rgSavedInertia[i] = pList[i]->GetInertia();

					if (originalMass > PHYSGUN_OVERRIDE_MASS)
					{
						pList[i]->SetMass(PHYSGUN_OVERRIDE_MASS);
						if (originalMass > 0.0f)
						{
							Vector newInertia = m_rgSavedInertia[i] * (PHYSGUN_OVERRIDE_MASS / originalMass);
							pList[i]->SetInertia(newInertia);
						}
					}
				}
			}
		}
		else if (pPhysics)
		{
			float originalMass = pPhysics->GetMass();
			m_rgSavedMass[0] = originalMass;
			m_rgSavedInertia[0] = pPhysics->GetInertia();

			if (originalMass > PHYSGUN_OVERRIDE_MASS)
			{
				pPhysics->SetMass(PHYSGUN_OVERRIDE_MASS);
				if (originalMass > 0.0f)
				{
					Vector newInertia = m_rgSavedInertia[0] * (PHYSGUN_OVERRIDE_MASS / originalMass);
					pPhysics->SetInertia(newInertia);
				}
			}
		}

		Vector localHit;
		pObject->WorldToEntitySpace(end, &localHit);
		m_vecLocalHitPos = localHit;

		m_gravCallback.AttachEntity(pObject, pPhysics, physIndex, end);

		// Set full velocity without mass-throttling penalty
		m_gravCallback.SetMaxVelocity(phys_gunvel.GetFloat());

		m_originalObjectPosition = pObject->GetAbsOrigin();
		m_angUnsnappedRotation = m_gravCallback.m_targetRotation;

		pPhysics->Wake();

		CBasePlayer* pOwner = ToBasePlayer(GetOwner());
		if (pOwner)
		{
			Pickup_OnPhysGunPickup(pObject, pOwner);
		}
	}
	else
	{
		m_hObject = NULL;
		m_vecLocalHitPos.Init();
	}
}

void CWeaponPhysGun::DetachObject(void)
{
	CBaseEntity* pObject = m_hObject.Get();
	if (pObject)
	{
		CBasePlayer* pOwner = ToBasePlayer(GetOwner());
		Pickup_OnPhysGunDrop(pObject, pOwner, DROPPED_BY_CANNON);

		m_gravCallback.DetachEntity();

		// 1. Restore original mass and inertia for all physics bodies
		IPhysicsObject* pList[PHYSGUN_MAX_PHYS_OBJECTS];
		int count = pObject->VPhysicsGetObjectList(pList, ARRAYSIZE(pList));
		if (count > 0)
		{
			for (int i = 0; i < count; i++)
			{
				if (pList[i] && m_rgSavedMass[i] > 0.0f)
				{
					pList[i]->SetMass(m_rgSavedMass[i]);
					pList[i]->SetInertia(m_rgSavedInertia[i]);
					m_rgSavedMass[i] = 0.0f;
					m_rgSavedInertia[i].Init();
				}
			}
		}
		else
		{
			IPhysicsObject* pPhysics = pObject->VPhysicsGetObject();
			if (pPhysics && m_rgSavedMass[0] > 0.0f)
			{
				pPhysics->SetMass(m_rgSavedMass[0]);
				pPhysics->SetInertia(m_rgSavedInertia[0]);
				m_rgSavedMass[0] = 0.0f;
				m_rgSavedInertia[0].Init();
			}
		}

		// 2. Restore original collision group and update rules
		if (m_bHasSavedCollisionGroup)
		{
			pObject->SetCollisionGroup(m_nSavedCollisionGroup);
			pObject->CollisionRulesChanged();
			m_bHasSavedCollisionGroup = false;
		}

		m_hObject = NULL;
		m_vecLocalHitPos.Init();
	}
	else
	{
		m_bHasSavedCollisionGroup = false;
		for (int i = 0; i < PHYSGUN_MAX_PHYS_OBJECTS; i++)
		{
			m_rgSavedMass[i] = 0.0f;
			m_rgSavedInertia[i].Init();
		}
	}
}

//-----------------------------------------------------------------------------
// Purpose: Sound management
//-----------------------------------------------------------------------------
void CWeaponPhysGun::SoundCreate(void)
{
	m_soundState = SS_SCANNING;
	SoundStart();
}

void CWeaponPhysGun::SoundDestroy(void)
{
	SoundStop();
}

void CWeaponPhysGun::SoundStop(void)
{
	CBaseEntity* pOwner = GetOwner();
	if (!pOwner)
		return;

	switch (m_soundState)
	{
	case SS_SCANNING:
		pOwner->StopSound("Weapon_Physgun.Scanning");
		break;
	case SS_LOCKEDON:
		pOwner->StopSound("Weapon_Physgun.Scanning");
		pOwner->StopSound("Weapon_Physgun.LockedOn");
		pOwner->StopSound("Weapon_Physgun.LightObject");
		pOwner->StopSound("Weapon_Physgun.HeavyObject");
		break;
	}
}

static float UTIL_LineFraction(float value, float low, float high, float scale)
{
	if (value < low)
		value = low;
	if (value > high)
		value = high;

	float delta = high - low;
	if (delta == 0.0f)
		return 0.0f;

	return scale * (value - low) / delta;
}

void CWeaponPhysGun::SoundStart(void)
{
	CBaseEntity* pOwner = GetOwner();
	if (!pOwner)
		return;

	CPASAttenuationFilter filter(pOwner);
	filter.MakeReliable();

	switch (m_soundState)
	{
	case SS_SCANNING:
		EmitSound(filter, pOwner->entindex(), "Weapon_Physgun.Scanning");
		break;
	case SS_LOCKEDON:
		EmitSound(filter, pOwner->entindex(), "Weapon_Physgun.LockedOn");
		EmitSound(filter, pOwner->entindex(), "Weapon_Physgun.Scanning");
		EmitSound(filter, pOwner->entindex(), "Weapon_Physgun.LightObject");
		EmitSound(filter, pOwner->entindex(), "Weapon_Physgun.HeavyObject");
		break;
	}
}

void CWeaponPhysGun::SoundUpdate(void)
{
	CBaseEntity* pOwner = GetOwner();
	if (!pOwner)
		return;

	int newState = (m_hObject.Get() != NULL) ? SS_LOCKEDON : SS_SCANNING;
	if (newState != m_soundState)
	{
		SoundStop();
		m_soundState = newState;
		SoundStart();
	}

	if (m_soundState == SS_LOCKEDON && m_hObject.Get() != NULL)
	{
		CPASAttenuationFilter filter(pOwner);
		filter.MakeReliable();

		float height = m_hObject->GetAbsOrigin().z - m_originalObjectPosition.z;
		int pitch = 90 + (int)UTIL_LineFraction(height, 0.0f, 500.0f, 60.0f);

		CSoundParameters params;
		if (GetParametersForSound("Weapon_Physgun.LockedOn", params, NULL))
		{
			EmitSound_t ep(params);
			ep.m_nFlags = SND_CHANGE_VOL | SND_CHANGE_PITCH;
			ep.m_nPitch = pitch;
			EmitSound(filter, pOwner->entindex(), ep);
		}

		float distanceFrac = UTIL_LineFraction(m_movementLength, 0.0f, 200.0f, 1.0f);
		IPhysicsObject* pPhys = m_gravCallback.GetAttachedPhysicsObject();
		int physIdx = clamp(m_gravCallback.m_attachedPhysIndex, 0, PHYSGUN_MAX_PHYS_OBJECTS - 1);
		float mass = (m_rgSavedMass[physIdx] > 0.0f) ? m_rgSavedMass[physIdx] : (pPhys ? pPhys->GetMass() : 50.0f);
		float fade = UTIL_LineFraction(mass, 50.0f, 500.0f, 1.0f);

		if (GetParametersForSound("Weapon_Physgun.LightObject", params, NULL))
		{
			EmitSound_t ep(params);
			ep.m_nFlags = SND_CHANGE_VOL;
			ep.m_flVolume = fade * distanceFrac;
			EmitSound(filter, pOwner->entindex(), ep);
		}

		if (GetParametersForSound("Weapon_Physgun.HeavyObject", params, NULL))
		{
			EmitSound_t ep(params);
			ep.m_nFlags = SND_CHANGE_VOL;
			ep.m_flVolume = (1.0f - fade) * distanceFrac;
			EmitSound(filter, pOwner->entindex(), ep);
		}
	}
}

//-----------------------------------------------------------------------------
// Purpose: Input & attack handling
//-----------------------------------------------------------------------------
void CWeaponPhysGun::PrimaryAttack(void)
{
	if (!m_bActive)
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

void CWeaponPhysGun::SecondaryAttack(void)
{
	m_flNextSecondaryAttack = gpGlobals->curtime + 0.1f;

	if (m_bActive && m_hObject.Get() != NULL)
	{
		FreezeHeldObject();
	}
}

void CWeaponPhysGun::WeaponIdle(void)
{
	if (HasWeaponIdleTimeElapsed())
	{
		SendWeaponAnim(ACT_VM_IDLE);
	}

	if (m_bActive)
	{
		EffectDestroy();
		SoundDestroy();
	}
}

void CWeaponPhysGun::ItemPostFrame(void)
{
	CBasePlayer* pOwner = ToBasePlayer(GetOwner());
	if (!pOwner)
		return;

	if (!(pOwner->m_nButtons & IN_ATTACK))
	{
		m_bWaitForAttackRelease = false;
	}

	// Handle Reload: IN_USE + IN_RELOAD or double-tap IN_RELOAD unfreezes all props
	if (pOwner->m_afButtonPressed & IN_RELOAD)
	{
		Reload();
	}

	// Right-click while holding an object freezes it in place
	if ((pOwner->m_afButtonPressed & IN_ATTACK2) && m_bActive && m_hObject.Get() != NULL)
	{
		SecondaryAttack();
		return;
	}

	if ((pOwner->m_nButtons & IN_ATTACK) && !m_bWaitForAttackRelease)
	{
		PrimaryAttack();
	}
	else
	{
		WeaponIdle();
	}
}

bool CWeaponPhysGun::HasAnyAmmo(void)
{
	return true;
}

bool CWeaponPhysGun::Reload(void)
{
	CBasePlayer* pOwner = ToBasePlayer(GetOwner());
	if (!pOwner)
		return false;

	bool bDoubleTap = (gpGlobals->curtime - m_flLastReloadTime) <= 0.4f;
	m_flLastReloadTime = gpGlobals->curtime;

	if ((pOwner->m_nButtons & IN_USE) || bDoubleTap)
	{
		UnfreezeAllObjects();
		return true;
	}

	return false;
}
