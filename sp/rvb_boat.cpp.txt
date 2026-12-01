//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Server-side boat physics & searchlight implementation (CRVBBoat).
//
//=============================================================================//
#include "cbase.h"
#include "rvb_boat.h"
#include "rvb_seat.h"
#include "in_buttons.h"
#include "physics_saverestore.h"

#include "tier0/memdbgon.h"

extern ConVar rvb_gravity;

IMPLEMENT_SERVERCLASS_ST(CRVBBoat, DT_RVBBoat)
SendPropFloat(SENDINFO(m_flSubmerged), 8, SPROP_ROUNDDOWN, 0.0f, 1.0f),
SendPropFloat(SENDINFO(m_flWaterZ), 0, SPROP_NOSCALE),
SendPropBool(SENDINFO(m_bFrontLightOn)),
SendPropBool(SENDINFO(m_bSearchLightOn)),
SendPropFloat(SENDINFO(m_flSearchLightYaw), 10, SPROP_NOSCALE),
SendPropFloat(SENDINFO(m_flSearchLightPitch), 10, SPROP_NOSCALE),
END_SEND_TABLE()

BEGIN_DATADESC(CRVBBoat)
DEFINE_PHYSPTR(m_pMotionController),
DEFINE_FIELD(m_bFrontLightOn, FIELD_BOOLEAN),
DEFINE_FIELD(m_bSearchLightOn, FIELD_BOOLEAN),
DEFINE_FIELD(m_flSearchLightYaw, FIELD_FLOAT),
DEFINE_FIELD(m_flSearchLightPitch, FIELD_FLOAT),
END_DATADESC()

LINK_ENTITY_TO_CLASS(rvb_boat, CRVBBoat);

CRVBBoat::CRVBBoat()
{
	m_pMotionController = NULL;
	m_flEngineRPM = 0.0f;
	m_flThrottleState = 0.0f;
	m_flSteerIn = 0.0f;
	m_flSteerDeg = 0.0f;
	m_flSub = 0.0f;
	m_flCurWaterZ = -99999.0f;
	m_bHasWater = false;
	m_bPropInWater = false;
	m_flSLYaw = 0.0f;
	m_flSLPitch = 8.0f;
	m_flNetNext = 0.0f;
	m_flNextAbilityTime = 0.0f;

	m_flSubmerged = 0.0f;
	m_flWaterZ = -99999.0f;
	m_bFrontLightOn = false;
	m_bSearchLightOn = false;
	m_flSearchLightYaw = 0.0f;
	m_flSearchLightPitch = 8.0f;
}

CRVBBoat::~CRVBBoat()
{
	if (m_pMotionController)
	{
		physenv->DestroyMotionController(m_pMotionController);
		m_pMotionController = NULL;
	}
}

void CRVBBoat::UpdateOnRemove()
{
	if (m_pMotionController)
	{
		physenv->DestroyMotionController(m_pMotionController);
		m_pMotionController = NULL;
	}
	BaseClass::UpdateOnRemove();
}

void CRVBBoat::InitVehicle(IPhysicsObject* pPhys)
{
	if (!m_pSpec || !pPhys)
		return;

	m_flSLPitch = m_pSpec->boat.searchLight.enabled ? m_pSpec->boat.searchLight.pitch : 8.0f;
	m_flSearchLightPitch = m_flSLPitch;

	if (!m_pMotionController)
		m_pMotionController = physenv->CreateMotionController(this);
	if (m_pMotionController)
		m_pMotionController->AttachObject(pPhys, true);
}

void CRVBBoat::OnEngineStarted()
{
	m_flEngineRPM = 900.0f;
}

void CRVBBoat::CycleLights()
{
	if (m_pSpec && (m_pSpec->boat.frontLight.enabled || m_pSpec->boat.searchLight.enabled))
		return;
	BaseClass::CycleLights();
}

bool CRVBBoat::FindWater(float& outWaterZ)
{
	Vector c = WorldSpaceCenter();
	trace_t tr;
	UTIL_TraceLine(c + Vector(0, 0, 400.0f), c - Vector(0, 0, 800.0f), MASK_WATER, this, COLLISION_GROUP_NONE, &tr);
	if (tr.DidHit() && !tr.startsolid)
	{
		m_flCurWaterZ = tr.endpos.z;
		m_bHasWater = true;
		outWaterZ = m_flCurWaterZ;
		return true;
	}
	m_bHasWater = false;
	return false;
}

float CRVBBoat::Swell(const Vector& wp, float now) const
{
	float a = m_pSpec ? m_pSpec->boat.waves : 0.0f;
	if (a <= 0.0f) return 0.0f;
	return a * sinf(now * 1.1f + wp.x * 0.004f) * cosf(now * 0.8f + wp.y * 0.005f);
}

IMotionEvent::simresult_e CRVBBoat::Simulate(IPhysicsMotionController* pController, IPhysicsObject* pPhys, float dt, Vector& linear, AngularImpulse& angular)
{
	if (dt <= 0.0f || !pPhys || !m_pSpec)
		return SIM_NOTHING;

	const RVBBoatSpec_t& B = m_pSpec->boat;
	float mass = pPhys->GetMass();
	Vector gv;
	physenv->GetGravity(&gv);
	float gWorld = gv.Length() * RVB_UNIT;
	bool realG = rvb_gravity.GetBool();
	float g = realG ? MIN(gWorld, RVB_GRAVITY) : gWorld;
	if (g <= 0.1f) g = RVB_GRAVITY;
	float weight = mass * g;
	float now = gpGlobals->curtime;
	bool destroyed = m_bDestroyed;

	if (realG && gWorld > RVB_GRAVITY)
	{
		Vector gDir = gv;
		gDir.NormalizeInPlace();
		pPhys->ApplyForceCenter(gDir * (-(gWorld - RVB_GRAVITY) * mass) * dt * RVB_M2U);
	}

	float wz = 0.0f;
	bool hasWater = FindWater(wz);
	float sub = 0.0f;

	if (hasWater)
	{
		float lift = destroyed ? 0.55f : 1.0f;
		float draft = MAX(B.draft, 0.05f);
		float dmax = draft * (B.maxDepth > 0.0f ? B.maxDepth : 3.0f);
		float dampRatio = (B.damping > 0.0f) ? B.damping : 0.5f;

		for (int i = 0; i < B.numFloats; ++i)
		{
			const RVBBoatFloat_t& fl = B.floats[i];
			Vector wp;
			EntityToWorldSpace(fl.pos, &wp);
			float depth = (wz + Swell(wp, now) - wp.z) * RVB_UNIT;
			if (depth > 0.0f)
			{
				float k = fl.w * weight / draft;
				float c = 2.0f * dampRatio * sqrtf(MAX(1.0f, k * fl.w * mass));
				Vector velPt;
				pPhys->GetVelocityAtPoint(wp, &velPt);
				float vz = velPt.z * RVB_UNIT;
				float F = k * MIN(depth, dmax) * lift - c * vz;
				pPhys->ApplyForceOffset(Vector(0, 0, F * dt * RVB_M2U), wp);
				sub += fl.w * clamp(depth / draft, 0.0f, 1.0f);
			}
		}
	}
	sub = clamp(sub, 0.0f, 1.0f);
	m_flSub = sub;

	const RVBDriverKeys_t& k = m_Keys;
	bool running = m_bEngineOn && !destroyed;
	float want = 0.0f;
	if (k.present && running)
		want = (k.fwd ? 1.0f : 0.0f) - (k.back ? 1.0f : 0.0f);

	float rate = (B.throttleRate > 0.0f) ? B.throttleRate : 0.9f;
	if (fabsf(want) < fabsf(m_flThrottleState) || want * m_flThrottleState < 0.0f)
		rate *= 2.0f;
	m_flThrottleState = RVB_Approach(m_flThrottleState, want, rate * dt);

	float sw = k.present ? ((k.right ? 1.0f : 0.0f) - (k.left ? 1.0f : 0.0f)) : 0.0f;
	m_flSteerIn = RVB_Approach(m_flSteerIn, sw, (B.steerRate > 0.0f ? B.steerRate : 2.0f) * dt);

	Vector vel;
	pPhys->GetVelocity(&vel, NULL);
	Vector vl;
	VectorIRotate(vel, EntityToWorldTransform(), vl);
	vl *= RVB_UNIT;

	float maxSpeed = MAX(B.maxSpeed, 1.0f);
	float speedFrac = clamp(fabsf(vl.x) / maxSpeed, 0.0f, 1.0f);
	float steerDeg = m_flSteerIn * B.maxSteer * Lerp(speedFrac, 1.0f, (B.steerAtSpeed > 0.0f) ? B.steerAtSpeed : 0.5f);
	m_flSteerDeg = steerDeg;

	// Outboard prop thrust
	Vector propW;
	EntityToWorldSpace(B.propPos, &propW);
	bool propIn = hasWater && (wz + Swell(propW, now) - propW.z) > 0.0f;
	m_bPropInWater = propIn;

	float thr = m_flThrottleState;
	float T = 0.0f;
	if (running && propIn)
	{
		float revMul = (B.reverse > 0.0f) ? B.reverse : 0.4f;
		T = B.thrust * (thr >= 0.0f ? thr : thr * revMul) * (0.45f + 0.55f * CompFrac(RVB_COMP_ENGINE));
	}

	if (T != 0.0f)
	{
		float steerRad = DEG2RAD(steerDeg);
		Vector dirL(cosf(steerRad), sinf(steerRad), 0.0f);
		Vector dirW;
		VectorRotate(dirL * T, EntityToWorldTransform(), dirW);
		pPhys->ApplyForceOffset(dirW * (dt * RVB_M2U), propW);
	}

	// Hydrodynamics
	if (sub > 0.0f)
	{
		float cx = B.thrust / (maxSpeed * maxSpeed);
		float fx = -cx * vl.x * fabsf(vl.x) * sub;
		float fy = -mass * vl.y * (B.lateral > 0.0f ? B.lateral : 2.0f) * sub;
		Vector forceW;
		VectorRotate(Vector(fx, fy, 0.0f), EntityToWorldTransform(), forceW);
		pPhys->ApplyForceCenter(forceW * (dt * RVB_M2U));

		if (propIn && B.rudder > 0.0f)
		{
			float fr = mass * B.rudder * vl.x * sinf(DEG2RAD(steerDeg));
			Vector rfW;
			VectorRotate(Vector(0.0f, fr, 0.0f), EntityToWorldTransform(), rfW);
			pPhys->ApplyForceOffset(rfW * (dt * RVB_M2U), propW);
		}

		if (B.planeLift > 0.0f && vl.x > 0.0f && B.numFloats > 0)
		{
			float pSpd = MAX(B.planeSpeed, 1.0f);
			float pf = clamp(vl.x / pSpd, 0.0f, 1.0f);
			pf *= (1.0f - 0.35f * clamp((vl.x - pSpd) / pSpd, 0.0f, 1.0f));
			Vector bow;
			EntityToWorldSpace(Vector(B.floats[0].pos.x, 0.0f, B.floats[0].pos.z), &bow);
			pPhys->ApplyForceOffset(Vector(0, 0, weight * B.planeLift * pf * sub * dt * RVB_M2U), bow);
		}

		Vector vDummy;
		AngularImpulse av;
		pPhys->GetVelocity(&vDummy, &av);
		QAngle a = GetAbsAngles();
		float lean = clamp(-av.z * speedFrac * B.bank, -14.0f, 14.0f);
		float dRoll = -av.x * B.angDampRoll + (lean - AngleNormalize(a.z)) * 0.8f;
		AngularImpulse dAv(dRoll * dt * sub, -av.y * B.angDampPitch * dt * sub, -av.z * B.angDampYaw * dt * sub);
		Vector zVel(0, 0, 0);
		pPhys->AddVelocity(&zVel, &dAv);
	}

	float load = propIn ? 1.0f : 0.0f;
	float targetRPM = 0.0f;
	if (running)
	{
		targetRPM = 900.0f + 3700.0f * (fabsf(thr) * (load > 0.0f ? 0.6f : 1.0f) + (load > 0.0f ? 0.4f * speedFrac : 0.0f));
	}
	m_flEngineRPM = RVB_Approach(m_flEngineRPM, targetRPM, (targetRPM > m_flEngineRPM ? 2600.0f : 1800.0f) * dt);
	m_flEnginePowerKW = running ? (0.1f + 0.9f * fabsf(thr)) * m_pSpec->engineMaxKW : 0.0f;

	return SIM_NOTHING;
}

void CRVBBoat::SearchlightThink(float dt)
{
	if (!m_pSpec || !m_pSpec->boat.searchLight.enabled) return;
	const RVBBoatLight_t& S = m_pSpec->boat.searchLight;
	CRVBSeat* pSeat = GetSeat(S.seat);
	CBasePlayer* pPl = pSeat ? ToBasePlayer(pSeat->GetDriver()) : NULL;
	if (!pPl) return;

	float rate = (S.rate > 0.0f ? S.rate : 60.0f) * dt;
	int btn = pPl->m_nButtons;
	float dy = ((btn & IN_MOVELEFT) ? 1.0f : 0.0f) - ((btn & IN_MOVERIGHT) ? 1.0f : 0.0f);
	float dp = ((btn & IN_BACK) ? 1.0f : 0.0f) - ((btn & IN_FORWARD) ? 1.0f : 0.0f);

	m_flSLYaw = clamp(m_flSLYaw + dy * rate, -S.yawLimit, S.yawLimit);
	m_flSLPitch = clamp(m_flSLPitch + dp * rate, S.pitchMin, S.pitchMax);
	m_flSearchLightYaw = RVB_Quantize(m_flSLYaw, -180.0f, 180.0f, 10);
	m_flSearchLightPitch = RVB_Quantize(m_flSLPitch, -90.0f, 90.0f, 9);
}

void CRVBBoat::UseBoatAbility(int abilityIdx1Based, CBasePlayer* pPlayer)
{
	if (!m_pSpec || m_bDestroyed || gpGlobals->curtime < m_flNextAbilityTime)
		return;
	int idx = abilityIdx1Based - 1;
	if (idx < 0 || idx >= m_pSpec->boat.numAbilities)
		return;

	m_flNextAbilityTime = gpGlobals->curtime + 0.15f;
	const char* kind = m_pSpec->boat.abilities[idx];
	if (kind && !V_stricmp(kind, "spotlight"))
	{
		m_bFrontLightOn = !m_bFrontLightOn;
		EmitSound(m_bFrontLightOn ? "buttons/button14.wav" : "buttons/lightswitch2.wav");
	}
	else if (kind && !V_stricmp(kind, "searchlight"))
	{
		m_bSearchLightOn = !m_bSearchLightOn;
		EmitSound(m_bSearchLightOn ? "buttons/button14.wav" : "buttons/lightswitch2.wav");
	}
}

void CRVBBoat::VehicleThink(float dt)
{
	IPhysicsObject* pPhys = VPhysicsGetObject();
	if (!pPhys) return;

	SearchlightThink(dt);

	if ((GetDriver() != NULL || m_bEngineOn) && pPhys->IsAsleep())
		pPhys->Wake();

	float now = gpGlobals->curtime;
	if (now < m_flNetNext) return;
	m_flNetNext = now + (GetDriver() ? 0.05f : 0.2f);

	m_nEngineRPM = (int)m_flEngineRPM;
	m_flThrottle = fabsf(m_flThrottleState);
	m_flSteer = m_flSteerIn;
	m_nGear = (m_flThrottleState > 0.02f) ? 1 : ((m_flThrottleState < -0.02f) ? -1 : 0);
	m_flSubmerged = m_flSub;
	m_flWaterZ = m_bHasWater ? m_flCurWaterZ : -99999.0f;
}
