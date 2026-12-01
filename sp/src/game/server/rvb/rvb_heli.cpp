//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Server-side helicopter flight model, rotor strikes, decoy flares,
//          SACLOS missiles, cargo ramp physics, and pilot abilities.
//
//=============================================================================//
#include "cbase.h"
#include "rvb_heli.h"
#include "rvb_seat.h"
#include "te_effect_dispatch.h"
#include "decals.h"
#include "soundenvelope.h"
#include "physics_saverestore.h"
#include "in_buttons.h"

#include "tier0/memdbgon.h"

extern ConVar rvb_gravity;
extern ConVar rvb_heli_sens;
extern ConVar rvb_heli_invert;

// Track active decoy flares for SACLOS missiles
static CUtlVector<CHandle<CRVBFlare> > s_ActiveFlares;

//-----------------------------------------------------------------------------
// CRVBHeliRamp
//-----------------------------------------------------------------------------
BEGIN_DATADESC(CRVBHeliRamp)
END_DATADESC()

LINK_ENTITY_TO_CLASS(rvb_heli_ramp, CRVBHeliRamp);

void CRVBHeliRamp::SetupSlab(float len, float wid, float thick, float dropDeg)
{
	SetModel("models/hunter/blocks/cube025x025x025.mdl");
	SetMoveType(MOVETYPE_NONE);
	SetSolid(SOLID_BBOX);
	SetCollisionGroup(COLLISION_GROUP_NONE);
	AddEffects(EF_NODRAW);
	UTIL_SetSize(this, Vector(-len, -wid, -thick), Vector(8.0f, wid, 8.0f));
}

void CRVBHeliRamp::SyncPhysics()
{
	IPhysicsObject* pPhys = VPhysicsGetObject();
	if (pPhys)
	{
		pPhys->SetPosition(GetAbsOrigin(), GetAbsAngles(), true);
	}
}

int CRVBHeliRamp::OnTakeDamage(const CTakeDamageInfo& info)
{
	if (GetMoveParent())
		return GetMoveParent()->OnTakeDamage(info);
	return 0;
}

//-----------------------------------------------------------------------------
// CRVBFlare
//-----------------------------------------------------------------------------
IMPLEMENT_SERVERCLASS_ST(CRVBFlare, DT_RVBFlare)
END_SEND_TABLE()

BEGIN_DATADESC(CRVBFlare)
DEFINE_FIELD(m_flExpireTime, FIELD_TIME),
END_DATADESC()

LINK_ENTITY_TO_CLASS(rvb_flare, CRVBFlare);

CRVBFlare::CRVBFlare()
{
	m_flExpireTime = 0.0f;
}

void CRVBFlare::Precache()
{
	BaseClass::Precache();
	PrecacheModel("models/hunter/blocks/cube025x025x025.mdl");
}

void CRVBFlare::Spawn()
{
	Precache();
	SetModel("models/hunter/blocks/cube025x025x025.mdl");
	SetMoveType(MOVETYPE_FLYGRAVITY);
	SetGravity(0.35f);
	SetSolid(SOLID_NONE);
	AddEffects(EF_NODRAW);

	if (m_flExpireTime <= 0.0f)
		m_flExpireTime = gpGlobals->curtime + 3.5f;

	s_ActiveFlares.AddToTail(this);
	SetThink(&CRVBFlare::Think);
	SetNextThink(gpGlobals->curtime + 0.1f);
}

void CRVBFlare::Think()
{
	if (gpGlobals->curtime >= m_flExpireTime)
	{
		s_ActiveFlares.FindAndRemove(this);
		UTIL_Remove(this);
		return;
	}
	SetNextThink(gpGlobals->curtime + 0.1f);
}

//-----------------------------------------------------------------------------
// CRVBMissile
//-----------------------------------------------------------------------------
IMPLEMENT_SERVERCLASS_ST(CRVBMissile, DT_RVBMissile)
SendPropBool(SENDINFO(m_bGuided)),
END_SEND_TABLE()

BEGIN_DATADESC(CRVBMissile)
DEFINE_FIELD(m_bGuided, FIELD_BOOLEAN),
DEFINE_FIELD(m_vecDir, FIELD_VECTOR),
DEFINE_FIELD(m_flBornTime, FIELD_TIME),
DEFINE_FIELD(m_hLauncher, FIELD_EHANDLE),
DEFINE_FIELD(m_hAttacker, FIELD_EHANDLE),
DEFINE_FIELD(m_nWeaponIdx, FIELD_INTEGER),
DEFINE_FIELD(m_bDone, FIELD_BOOLEAN),
END_DATADESC()

LINK_ENTITY_TO_CLASS(rvb_missile, CRVBMissile);

CRVBMissile::CRVBMissile()
{
	m_bGuided = false;
	m_vecDir.Init(1, 0, 0);
	m_flBornTime = 0.0f;
	m_nWeaponIdx = -1;
	m_flBoostTime = 0.35f;
	m_flDropRate = 0.0f;
	m_bDone = false;
	m_pMotorSound = NULL;

	m_Cfg.speed = 5000.0f;
	m_Cfg.turnRate = 35.0f;
	m_Cfg.life = 12.0f;
	m_Cfg.damage = 600.0f;
	m_Cfg.splash = 260.0f;
	m_Cfg.radius = 220.0f;
}

void CRVBMissile::Precache()
{
	BaseClass::Precache();
	PrecacheModel("models/weapons/w_missile.mdl");
	PrecacheSound("weapons/rpg/rocket1.wav");
	PrecacheSound("ambient/explosions/explode_1.wav");
	PrecacheSound("ambient/explosions/explode_2.wav");
}

void CRVBMissile::Spawn()
{
	Precache();
	SetModel("models/weapons/w_missile.mdl");
	SetMoveType(MOVETYPE_NONE);
	SetSolid(SOLID_NONE);

	AngleVectors(GetAbsAngles(), &m_vecDir);
	m_vecDir.NormalizeInPlace();
	m_flBornTime = gpGlobals->curtime;

	CSoundEnvelopeController& ctrl = CSoundEnvelopeController::GetController();
	CReliableBroadcastRecipientFilter filter;
	m_pMotorSound = ctrl.SoundCreate(filter, entindex(), "weapons/rpg/rocket1.wav");
	if (m_pMotorSound)
		ctrl.Play(m_pMotorSound, 0.9f, 100);

	SetThink(&CRVBMissile::Think);
	SetNextThink(gpGlobals->curtime);
}

void CRVBMissile::UpdateOnRemove()
{
	if (m_pMotorSound)
	{
		CSoundEnvelopeController::GetController().SoundDestroy(m_pMotorSound);
		m_pMotorSound = NULL;
	}
	BaseClass::UpdateOnRemove();
}

void CRVBMissile::Configure(CRVBBase* pLauncher, int weaponIdx0Based, CBasePlayer* pAttacker, const RVBMissileSpec_t& cfg, float dropSpeed)
{
	m_hLauncher = pLauncher;
	m_nWeaponIdx = weaponIdx0Based;
	m_hAttacker = pAttacker;
	if (cfg.speed > 0.0f) m_Cfg = cfg;
	m_flDropRate = dropSpeed;
	m_flBoostTime = (dropSpeed > 0.0f) ? 0.0f : 0.35f;
}

void RVB_ConfigureMissile(CBaseEntity* pMis, CRVBBase* pLauncher, int weaponIdx0Based, CBasePlayer* pAttacker, const RVBMissileSpec_t& cfg)
{
	CRVBMissile* pM = dynamic_cast<CRVBMissile*>(pMis);
	if (pM)
		pM->Configure(pLauncher, weaponIdx0Based, pAttacker, cfg);
}

void CRVBMissile::Think()
{
	float now = gpGlobals->curtime;
	float dt = gpGlobals->frametime;
	if (dt <= 0.0f) dt = TICK_INTERVAL;

	Vector pos = GetAbsOrigin();
	bool guided = false;

	// Decoy flare capture check
	Vector targetPos = vec3_origin;
	bool hasTarget = false;
	float bestFlareDistSqr = 900.0f * 900.0f;
	for (int i = s_ActiveFlares.Count() - 1; i >= 0; --i)
	{
		CRVBFlare* pFlare = s_ActiveFlares[i].Get();
		if (!pFlare) { s_ActiveFlares.Remove(i); continue; }
		if (pFlare->GetOwnerEntity() == m_hLauncher.Get()) continue;
		float d2 = pFlare->GetAbsOrigin().DistToSqr(pos);
		if (d2 < bestFlareDistSqr)
		{
			Vector toF = pFlare->GetAbsOrigin() - pos;
			toF.NormalizeInPlace();
			if (DotProduct(toF, m_vecDir) > 0.4f)
			{
				bestFlareDistSqr = d2;
				targetPos = pFlare->GetAbsOrigin();
				hasTarget = true;
			}
		}
	}

	// SACLOS wire guidance if not decoyed
	if (!hasTarget && m_nWeaponIdx >= 0 && (now - m_flBornTime) > m_flBoostTime)
	{
		CRVBBase* pVeh = m_hLauncher.Get();
		if (pVeh && !pVeh->GetDestroyed())
		{
			CBasePlayer* pOp = NULL;
			int ctl = pVeh->GetWeaponController()->GetWeaponOperator(m_nWeaponIdx, pOp);
			if (pOp)
			{
				Vector eye = pVeh->GetWeaponController()->GetWeaponAimEye(m_nWeaponIdx, ctl, pOp);
				Vector aimDir;
				AngleVectors(pOp->EyeAngles(), &aimDir);
				trace_t gtr;
				UTIL_TraceLine(eye, eye + aimDir * 40000.0f, MASK_SHOT, pVeh, COLLISION_GROUP_NONE, &gtr);
				targetPos = gtr.endpos;
				hasTarget = true;
			}
		}
	}

	if (hasTarget)
	{
		guided = true;
		Vector want = targetPos - pos;
		want.NormalizeInPlace();
		float cosA = clamp(DotProduct(m_vecDir, want), -1.0f, 1.0f);
		float ang = RAD2DEG(acosf(cosA));
		float maxA = m_Cfg.turnRate * dt;
		if (ang > 1e-3f)
		{
			float f = MIN(1.0f, maxA / ang);
			m_vecDir = Lerp(f, m_vecDir, want);
			m_vecDir.NormalizeInPlace();
		}
	}
	m_bGuided = guided;

	if (m_flDropRate > 0.0f && !guided)
	{
		Vector v = m_vecDir * m_Cfg.speed;
		v.z -= m_flDropRate * dt;
		m_vecDir = v;
		m_vecDir.NormalizeInPlace();
	}

	Vector npos = pos + m_vecDir * (m_Cfg.speed * dt);
	trace_t tr;
	CBaseEntity* pIgnore = ((now - m_flBornTime) < 1.0f) ? (CBaseEntity*)m_hLauncher.Get() : (CBaseEntity*)this;
	UTIL_TraceLine(pos, npos, MASK_SHOT, pIgnore, COLLISION_GROUP_NONE, &tr);
	if (tr.DidHit())
	{
		Detonate(&tr);
		return;
	}

	SetAbsOrigin(npos);
	QAngle ang;
	VectorAngles(m_vecDir, ang);
	SetAbsAngles(ang);

	if ((now - m_flBornTime) > m_Cfg.life)
	{
		Detonate(NULL);
		return;
	}
	SetNextThink(now);
}

void CRVBMissile::Detonate(const trace_t* pTr)
{
	if (m_bDone) return;
	m_bDone = true;

	Vector pos = pTr ? pTr->endpos : GetAbsOrigin();
	CBaseEntity* pAtt = m_hAttacker.Get() ? (CBaseEntity*)m_hAttacker.Get() : this;

	if (pTr && pTr->m_pEnt)
	{
		CTakeDamageInfo d(this, pAtt, m_Cfg.damage, DMG_BLAST);
		d.SetDamagePosition(pos);
		d.SetDamageForce(m_vecDir * m_Cfg.damage * 200.0f);
		pTr->m_pEnt->TakeDamage(d);
	}

	CTakeDamageInfo splash(this, pAtt, m_Cfg.splash, DMG_BLAST);
	RadiusDamage(splash, pos - m_vecDir * 4.0f, m_Cfg.radius, CLASS_NONE, NULL);

	CEffectData e;
	e.m_vOrigin = pos;
	e.m_flMagnitude = 2.0f;
	e.m_flScale = 2.0f;
	e.m_flRadius = m_Cfg.radius;
	DispatchEffect("Explosion", e);
	EmitSound("ambient/explosions/explode_1.wav");

	if (pTr)
		UTIL_DecalTrace(const_cast<trace_t*>(pTr), "Scorch");

	UTIL_Remove(this);
}

//-----------------------------------------------------------------------------
// CRVBHeli
//-----------------------------------------------------------------------------
IMPLEMENT_SERVERCLASS_ST(CRVBHeli, DT_RVBHeli)
SendPropFloat(SENDINFO(m_flRotorFrac), 10, SPROP_ROUNDDOWN, 0.0f, 1.0f),
SendPropFloat(SENDINFO(m_flCollective), 8, SPROP_ROUNDDOWN, 0.0f, 1.0f),
SendPropFloat(SENDINFO(m_flPedal), 8, SPROP_NOSCALE),
SendPropFloat(SENDINFO(m_flStickP), 8, SPROP_NOSCALE),
SendPropFloat(SENDINFO(m_flStickR), 8, SPROP_NOSCALE),
SendPropBool(SENDINFO(m_bRotorBroken)),
SendPropBool(SENDINFO(m_bTailBroken)),
SendPropBool(SENDINFO(m_bNavLightsOn)),
SendPropBool(SENDINFO(m_bSpotlightOn)),
SendPropBool(SENDINFO(m_bRampOpen)),
SendPropBool(SENDINFO(m_bGearUp)),
SendPropBool(SENDINFO(m_bGunFiring)),
SendPropInt(SENDINFO(m_nFlaresLeft), 8, SPROP_UNSIGNED),
SendPropArray3(SENDINFO_ARRAY3(m_nAbilityAmmo), SendPropInt(SENDINFO_ARRAY(m_nAbilityAmmo), 14)),
SendPropArray3(SENDINFO_ARRAY3(m_flAbilityReload), SendPropFloat(SENDINFO_ARRAY(m_flAbilityReload), 0, SPROP_NOSCALE)),
END_SEND_TABLE()

BEGIN_DATADESC(CRVBHeli)
DEFINE_PHYSPTR(m_pMotionController),
END_DATADESC()

LINK_ENTITY_TO_CLASS(rvb_heli, CRVBHeli);

CRVBHeli::CRVBHeli()
{
	m_pMotionController = NULL;
	m_flRotor = 0.0f;
	m_flColl = 0.0f;
	m_flPedalIn = 0.0f;
	m_flStickPitch = 0.0f;
	m_flStickRoll = 0.0f;
	m_flThrust = 0.0f;
	m_flAGL = 99999.0f;
	m_flMouseIdle = 0.0f;
	m_flPilotMX = 0.0f;
	m_flPilotMY = 0.0f;
	m_flLiftStuck = 0.0f;
	m_flNextStrike = 0.0f;
	m_flNextFlares = 0.0f;
	m_flGunSpin = 0.0f;
	m_flGunAcc = 0.0f;
	m_nGunSide = 0;
	m_bHasPilotAim = false;
	m_flNetNext = 0.0f;
	m_flNextAbilityUse = 0.0f;
	m_flRampFrac = 0.0f;
	V_memset(m_flNextRocket, 0, sizeof(m_flNextRocket));
	V_memset(m_bAbilityTrigger, 0, sizeof(m_bAbilityTrigger));

	m_flRotorFrac = 0.0f;
	m_flCollective = 0.0f;
	m_flPedal = 0.0f;
	m_flStickP = 0.0f;
	m_flStickR = 0.0f;
	m_bRotorBroken = false;
	m_bTailBroken = false;
	m_bNavLightsOn = true;
	m_bSpotlightOn = false;
	m_bRampOpen = false;
	m_bGearUp = false;
	m_bGunFiring = false;
	m_nFlaresLeft = 0;
	for (int i = 0; i < RVB_MAX_HELI_ABILITIES; ++i)
	{
		m_nAbilityAmmo.Set(i, -1);
		m_flAbilityReload.Set(i, 0.0f);
	}
}

CRVBHeli::~CRVBHeli()
{
	if (m_pMotionController)
	{
		physenv->DestroyMotionController(m_pMotionController);
		m_pMotionController = NULL;
	}
}

void CRVBHeli::UpdateOnRemove()
{
	if (m_pMotionController)
	{
		physenv->DestroyMotionController(m_pMotionController);
		m_pMotionController = NULL;
	}
	if (m_hRamp.Get())
		UTIL_Remove(m_hRamp.Get());
	BaseClass::UpdateOnRemove();
}

void CRVBHeli::InitVehicle(IPhysicsObject* pPhys)
{
	if (!m_pSpec || !pPhys)
		return;

	m_nFlaresLeft = m_pSpec->heli.flares.count;

	for (int i = 0; i < m_pSpec->heli.numAbilities; ++i)
	{
		const RVBHeliAbilitySpec_t& a = m_pSpec->heli.abilities[i];
		if (a.kind == RVB_HABILITY_GUN)
			m_nAbilityAmmo.Set(i, 1200);
		else if (a.kind == RVB_HABILITY_ROCKETS)
			m_nAbilityAmmo.Set(i, 14);
	}

	if (!m_pMotionController)
		m_pMotionController = physenv->CreateMotionController(this);
	if (m_pMotionController)
		m_pMotionController->AttachObject(pPhys, true);
}

void CRVBHeli::OnEngineStarted()
{
	EmitSound("buttons/button9.wav");
}

void CRVBHeli::AccumulatePilotMouse(float mx, float my)
{
	m_flPilotMX += mx;
	m_flPilotMY += my;
}

void CRVBHeli::SetPilotAimPoint(const Vector& pos)
{
	m_vecPilotAim = pos;
	m_bHasPilotAim = true;
}

Vector CRVBHeli::GetCustomWeaponAimPos(int seatIdx, CBasePlayer* pPlayer, const RVBWeaponSpec_t& w)
{
	if (seatIdx == 1)
	{
		if (m_bHasPilotAim) return m_vecPilotAim;
		Vector defPos;
		EntityToWorldSpace(Vector(20000.0f, 0.0f, -2100.0f), &defPos);
		return defPos;
	}
	Vector eye = m_Weapons.GetWeaponAimEye(0, seatIdx, pPlayer);
	Vector dir;
	AngleVectors(pPlayer->EyeAngles(), &dir);
	return eye + dir * 32000.0f;
}

bool CRVBHeli::GetCustomWeaponTrigger(int seatIdx, CBasePlayer* pPlayer, const RVBWeaponSpec_t& w)
{
	if (seatIdx == 1)
	{
		for (int i = 0; i < m_pSpec->heli.numAbilities; ++i)
		{
			if (m_pSpec->heli.abilities[i].kind == RVB_HABILITY_TURRET && m_bAbilityTrigger[i])
				return true;
		}
		return false;
	}
	return (pPlayer->m_nButtons & IN_ATTACK) != 0;
}

void CRVBHeli::OnSeatLeft(CBasePlayer* pPlayer, int seat1Based)
{
	if (seat1Based == 1)
	{
		V_memset(m_bAbilityTrigger, 0, sizeof(m_bAbilityTrigger));
		m_bHasPilotAim = false;
	}
}

void CRVBHeli::HeliInput(float dt, bool landed)
{
	const RVBHeliSpec_t& H = m_pSpec->heli;
	const RVBDriverKeys_t& k = m_Keys;
	CBasePlayer* pDriver = GetDriver();
	bool present = (k.present && pDriver != NULL);

	float c = m_flColl;
	if (!present)
		c = RVB_Approach(c, 0.0f, 0.5f * dt);
	else if (k.fwd && !k.back)
		c = MIN(1.0f, c + H.collectiveRate * dt);
	else if (k.back && !k.fwd)
		c = MAX(0.0f, c - H.collectiveRate * dt);
	else
	{
		float rest = landed ? 0.0f : 0.5f;
		c = RVB_Approach(c, rest, (H.collectiveReturn > 0.0f ? H.collectiveReturn : 1.2f) * dt);
	}
	m_flColl = c;

	float wantPedal = present ? ((k.right ? 1.0f : 0.0f) - (k.left ? 1.0f : 0.0f)) : 0.0f;
	m_flPedalIn = RVB_Approach(m_flPedalIn, wantPedal, 4.0f * dt);

	float mx = 0.0f, my = 0.0f;
	if (present)
	{
		mx = m_flPilotMX;
		my = m_flPilotMY;
		m_flPilotMX = 0.0f;
		m_flPilotMY = 0.0f;

		float sens = 0.035f * rvb_heli_sens.GetFloat();
		float inv = rvb_heli_invert.GetBool() ? -1.0f : 1.0f;
		m_flStickPitch = clamp(m_flStickPitch - my * sens * inv, -18.0f, 26.0f);
		m_flStickRoll = clamp(m_flStickRoll + mx * sens, -30.0f, 30.0f);
	}
	if (mx != 0.0f || my != 0.0f) m_flMouseIdle = 0.0f;
	else m_flMouseIdle += dt;

	if (!present && m_flMouseIdle > 0.35f)
	{
		float d = 1.0f - expf(-dt / 0.5f);
		m_flStickPitch *= (1.0f - d);
		m_flStickRoll *= (1.0f - d);
	}
}

IMotionEvent::simresult_e CRVBHeli::Simulate(IPhysicsMotionController* pController, IPhysicsObject* pPhys, float dt, Vector& linear, AngularImpulse& angular)
{
	if (dt <= 0.0f || !pPhys || !m_pSpec)
		return SIM_NOTHING;

	const RVBHeliSpec_t& H = m_pSpec->heli;
	float mass = pPhys->GetMass();
	Vector gv;
	physenv->GetGravity(&gv);
	float gWorld = gv.Length() * RVB_UNIT;
	bool realG = rvb_gravity.GetBool();
	float g = realG ? MIN(gWorld, RVB_GRAVITY) : gWorld;
	if (g <= 0.1f) g = RVB_GRAVITY;
	float weight = mass * g;
	bool destroyed = m_bDestroyed;

	// Rotor RPM
	bool on = m_bEngineOn && !destroyed;
	float eng = CompFrac(RVB_COMP_ENGINE);
	float gear = CompFrac(RVB_COMP_TRANSMISSION);
	float r = m_flRotor;
	if (on)
	{
		float top = 1.0f - MAX(0.0f, m_flColl - 0.75f) * 0.12f * (1.4f - eng);
		if (r < top) r = MIN(top, r + dt / MAX(H.spoolUp, 0.5f) * (0.4f + 0.6f * eng));
		else r = MAX(top, r - dt * 0.05f);
	}
	else
	{
		r = MAX(0.0f, r - dt / MAX(H.spoolDown, 0.5f) * (0.35f + r));
	}
	if (gear <= 0.0f) r = MAX(0.0f, r - dt * 0.15f);
	m_flRotor = r;
	float lift = m_bRotorBroken ? 0.0f : (r * r);

	Vector fwd, right, up;
	GetVectors(&fwd, &right, &up);
	Vector velRaw;
	pPhys->GetVelocity(&velRaw, NULL);
	Vector vel = velRaw * RVB_UNIT;
	float hspeed = sqrtf(vel.x * vel.x + vel.y * vel.y);

	// Ground effect height trace
	Vector hub;
	EntityToWorldSpace(Vector(0, 0, 90.0f), &hub);
	trace_t tr;
	UTIL_TraceLine(hub, hub - Vector(0, 0, H.rotorRadius * 2.2f), MASK_SOLID, this, COLLISION_GROUP_NONE, &tr);
	float agl = tr.DidHit() ? (tr.fraction * H.rotorRadius * 2.2f) : 99999.0f;
	m_flAGL = agl;

	float landedAGL = (H.rotorRadius * 0.45f);
	bool landed = (agl < landedAGL);
	HeliInput(dt, landed);

	float etl = H.etl * clamp((hspeed - 6.0f) / 12.0f, 0.0f, 1.0f);
	float ge = H.groundEffect * clamp(1.0f - agl / MAX(H.rotorRadius * 2.0f, 1.0f), 0.0f, 1.0f);
	float vrs = H.vrs * clamp((-vel.z - 6.0f) / 6.0f, 0.0f, 1.0f) * clamp(1.0f - hspeed / 12.0f, 0.0f, 1.0f);
	float rotorHP = CompFrac(RVB_COMP_ROTOR_MAIN);
	float cap = lift * (0.35f + 0.65f * rotorHP) * (1.0f - vrs);

	float c = m_flColl;
	float aglM = agl * RVB_UNIT;
	float sink = Lerp(clamp((aglM - 3.0f) / 10.0f, 0.0f, 1.0f), 2.2f, 6.0f);
	float vzt = (c >= 0.5f) ? ((c - 0.5f) * 2.0f * 9.0f) : ((c - 0.5f) * 2.0f * sink);
	float fmax = weight * H.maxThrust * (1.0f + etl + ge) * cap;
	float wantThrust = clamp(weight + mass * 1.6f * (vzt - vel.z), 0.0f, fmax);
	m_flThrust += (wantThrust - m_flThrust) * (1.0f - expf(-dt / MAX(H.thrustLag, 0.05f)));
	float thrust = m_flThrust;

	if (landed && vzt > 1.0f && cap > 0.75f && vel.z < 0.25f)
	{
		m_flLiftStuck += dt;
		if (m_flLiftStuck > 1.0f)
		{
			pPhys->EnableMotion(true);
			pPhys->Wake();
			Vector upImpulse(0, 0, 60.0f);
			pPhys->AddVelocity(&upImpulse, NULL);
			m_flLiftStuck = 0.5f;
		}
	}
	else m_flLiftStuck = 0.0f;

	float q = 0.5f * 1.225f;
	float fz = thrust - q * H.cdaDisc * (0.15f + 0.85f * r) * vel.z * fabsf(vel.z) * (1.0f - cap);

	Vector tilt(up.x, up.y, 0.0f);
	float tiltSin = tilt.Length();
	float drive = clamp(thrust / MAX(weight, 1.0f), 0.0f, 1.25f);
	Vector vt(0, 0, 0);
	if (tiltSin > 1e-4f)
	{
		float frac = powf(clamp(tiltSin / sinf(DEG2RAD(28.0f)), 0.0f, 1.1f), 1.5f);
		vt = tilt * (H.maxSpeed * frac * MIN(drive, 1.1f) / tiltSin);
		Vector fh(fwd.x, fwd.y, 0.0f);
		fh.NormalizeInPlace();
		float along = DotProduct(vt, fh);
		vt = fh * along + (vt - fh * along) * 0.35f;
	}

	Vector vh(vel.x, vel.y, 0.0f);
	float k = ((vt.LengthSqr() >= vh.LengthSqr()) ? 0.45f : 0.9f) * clamp(drive * 1.5f, 0.0f, 1.0f);
	float fx = mass * (vt.x - vel.x) * k - q * 1.2f * vel.x * fabsf(vel.x) * (1.0f - drive * 0.8f);
	float fy = mass * (vt.y - vel.y) * k - q * 1.2f * vel.y * fabsf(vel.y) * (1.0f - drive * 0.8f);
	pPhys->ApplyForceCenter(Vector(fx, fy, fz) * (dt * RVB_M2U));

	if (realG && gWorld > RVB_GRAVITY)
	{
		Vector gDir = gv;
		gDir.NormalizeInPlace();
		pPhys->ApplyForceCenter(gDir * (-(gWorld - RVB_GRAVITY) * mass) * (dt * RVB_M2U));
	}

	// Attitude control
	float auth = lift * (landed ? clamp(thrust / MAX(weight, 1.0f) * 1.4f - 0.2f, 0.05f, 1.0f) : 1.0f);
	if (destroyed) auth = 0.0f;

	QAngle a = GetAbsAngles();
	float gain = 2.6f;
	float spd01 = clamp(hspeed / MAX(H.maxSpeed, 1.0f), 0.0f, 1.0f);
	float wantP = clamp((m_flStickPitch - AngleNormalize(a.x)) * gain, -H.rateCommand.y, H.rateCommand.y);
	float wantR = clamp((m_flStickRoll - AngleNormalize(a.z)) * gain, -H.rateCommand.x, H.rateCommand.x);
	float yawAuth = (1.0f - (1.0f - H.yawAtSpeed) * spd01);
	float wantY = -m_flPedalIn * H.rateCommand.z * yawAuth;

	float tailHP = m_bTailBroken ? 0.0f : CompFrac(RVB_COMP_ROTOR_TAIL);
	if (tailHP < 0.25f)
		wantY = wantY * tailHP * 4.0f - (1.0f - tailHP * 4.0f) * (40.0f + 120.0f * m_flColl) * r;

	if (hspeed > 4.0f)
	{
		float vfac = clamp((hspeed - 4.0f) / 25.0f, 0.0f, 1.0f);
		wantY -= AngleNormalize(a.z) * H.turnCoord * vfac;
		Vector fwdH(fwd.x, fwd.y, 0.0f); fwdH.NormalizeInPlace();
		Vector velH(vel.x, vel.y, 0.0f); velH.NormalizeInPlace();
		float side = fwdH.Cross(velH).z;
		wantY += RAD2DEG(asinf(clamp(side, -1.0f, 1.0f))) * H.weathervane * vfac * (1.0f - fabsf(m_flPedalIn));
	}

	Vector vDummy;
	AngularImpulse av;
	pPhys->GetVelocity(&vDummy, &av);
	float kp = auth * (1.0f - expf(-dt / MAX(H.rateResponse.y, 0.05f)));
	float kr = auth * (1.0f - expf(-dt / MAX(H.rateResponse.x, 0.05f)));
	float ky = (1.0f - expf(-dt / MAX(H.rateResponse.z, 0.05f))) * ((tailHP < 0.25f) ? lift : auth);

	AngularImpulse addAv((wantR - av.x) * kr, (wantP - av.y) * kp, (wantY - av.z) * ky);
	Vector zVec(0, 0, 0);
	pPhys->AddVelocity(&zVec, &addAv);

	m_flEnginePowerKW = on ? (0.25f + 0.75f * m_flColl) * m_pSpec->engineMaxKW * r : 0.0f;
	return SIM_NOTHING;
}

void CRVBHeli::RotorStrikes()
{
	float now = gpGlobals->curtime;
	if (now < m_flNextStrike || m_flRotor < 0.25f || m_bRotorBroken)
		return;
	m_flNextStrike = now + 0.1f;

	Vector fwd, right, up;
	GetVectors(&fwd, &right, &up);
	Vector hub;
	EntityToWorldSpace(Vector(0, 0, 90.0f), &hub);
	float rad = m_pSpec->heli.rotorRadius;

	float a0 = fmodf(now * 7.0f, 2.0f * M_PI);
	for (int i = 0; i < 6; ++i)
	{
		float a = a0 + i * (M_PI / 3.0f);
		Vector spoke = fwd * cosf(a) + right * sinf(a);
		trace_t tr;
		UTIL_TraceLine(hub + spoke * (rad * 0.25f), hub + spoke * rad, MASK_SOLID, this, COLLISION_GROUP_NONE, &tr);
		if (tr.DidHit())
		{
			CBaseEntity* pHit = tr.m_pEnt;
			if (pHit && (pHit->IsPlayer() || pHit->IsNPC()))
			{
				CTakeDamageInfo d(this, GetDriver() ? (CBaseEntity*)GetDriver() : this, 400.0f * m_flRotor, DMG_SLASH);
				d.SetDamagePosition(tr.endpos);
				pHit->TakeDamage(d);
			}
			else
			{
				DamageComponent(RVB_COMP_ROTOR_MAIN, 140.0f * m_flRotor);
				CEffectData e;
				e.m_vOrigin = tr.endpos;
				e.m_vNormal = tr.plane.normal;
				e.m_flMagnitude = 3.0f;
				e.m_flScale = 2.0f;
				DispatchEffect("MetalSpark", e);
			}
			return;
		}
	}
}

void CRVBHeli::OnComponentDamaged(RVBComponentType_t comp, float frac)
{
	if (comp == RVB_COMP_ROTOR_MAIN && frac <= 0.0f && !m_bRotorBroken)
	{
		m_bRotorBroken = true;
		EmitSound("weapons/explode4.wav");
	}
	else if (comp == RVB_COMP_ROTOR_TAIL && frac <= 0.0f && !m_bTailBroken)
	{
		m_bTailBroken = true;
		EmitSound("physics/metal/metal_box_break2.wav");
	}
}

void CRVBHeli::OnDestroyed()
{
	EmitSound("weapons/explode5.wav");
}

Vector CRVBHeli::BoresightPoint(const Vector& worldFrom, float converge, float depressDeg) const
{
	Vector lp;
	WorldToEntitySpace(worldFrom, &lp);
	Vector targetLocal(lp.x + converge, 0.0f, lp.z - tanf(DEG2RAD(depressDeg)) * converge);
	Vector wp;
	EntityToWorldSpace(targetLocal, &wp);
	return wp;
}

void CRVBHeli::FireFlares()
{
	const RVBHeliFlares_t& F = m_pSpec->heli.flares;
	if (F.count <= 0) return;
	float now = gpGlobals->curtime;
	if (now < m_flNextFlares) return;
	if (m_nFlaresLeft <= 0)
	{
		m_flNextFlares = now + 0.5f;
		return;
	}
	m_flNextFlares = now + F.cooldown;
	int n = MIN(MAX(1, F.salvo), (int)m_nFlaresLeft);
	m_nFlaresLeft -= n;

	for (int i = 0; i < n; ++i)
	{
		const RVBFlareDispenser_t& d = F.dispensers[i % MAX(1, F.numDispensers)];
		Vector wp, wp2;
		EntityToWorldSpace(d.pos, &wp);
		EntityToWorldSpace(d.pos + d.dir, &wp2);
		Vector dir = wp2 - wp;
		dir.NormalizeInPlace();
		dir += RandomVector(-0.15f, 0.15f);
		dir.NormalizeInPlace();

		CRVBFlare* pFlare = (CRVBFlare*)CreateEntityByName("rvb_flare");
		if (pFlare)
		{
			pFlare->SetAbsOrigin(wp);
			pFlare->SetOwnerEntity(this);
			pFlare->m_flExpireTime = now + (F.life > 0.0f ? F.life : 3.5f);
			DispatchSpawn(pFlare);
			pFlare->SetAbsVelocity(GetAbsVelocity() + dir * F.speed * RandomFloat(0.85f, 1.1f));
		}
	}
	EmitSound("weapons/grenade_launcher1.wav");
}

void CRVBHeli::HandleAbilityInput(int abilityIdx1Based, bool pressed, CBasePlayer* pPlayer)
{
	if (!m_pSpec || abilityIdx1Based < 1 || abilityIdx1Based > m_pSpec->heli.numAbilities)
		return;
	int idx = abilityIdx1Based - 1;
	const RVBHeliAbilitySpec_t& a = m_pSpec->heli.abilities[idx];

	if (a.kind == RVB_HABILITY_GUN || a.kind == RVB_HABILITY_ROCKETS || a.kind == RVB_HABILITY_TURRET)
	{
		V_memset(m_bAbilityTrigger, 0, sizeof(m_bAbilityTrigger));
		if (pressed && !m_bDestroyed)
			m_bAbilityTrigger[idx] = true;
		return;
	}

	if (!pressed || m_bDestroyed || gpGlobals->curtime < m_flNextAbilityUse)
		return;
	m_flNextAbilityUse = gpGlobals->curtime + 0.15f;

	if (a.kind == RVB_HABILITY_FLARES) FireFlares();
	else if (a.kind == RVB_HABILITY_LIGHTS) m_bNavLightsOn = !m_bNavLightsOn;
	else if (a.kind == RVB_HABILITY_SPOTLIGHT) m_bSpotlightOn = !m_bSpotlightOn;
	else if (a.kind == RVB_HABILITY_RAMP) m_bRampOpen = !m_bRampOpen;
	else if (a.kind == RVB_HABILITY_GEAR)
	{
		if (m_bGearUp || m_flAGL >= (m_pSpec->heli.rotorRadius * 0.45f))
			m_bGearUp = !m_bGearUp;
	}
}

bool CRVBHeli::Refuel(float litres)
{
	if (m_flFuel < m_pSpec->fuelCapacity)
		return BaseClass::Refuel(litres);

	const RVBHeliFlares_t& F = m_pSpec->heli.flares;
	if (F.count > 0 && m_nFlaresLeft < F.count)
	{
		m_nFlaresLeft = MIN(F.count, m_nFlaresLeft + 2);
		return true;
	}
	for (int i = 0; i < m_pSpec->heli.numAbilities; ++i)
	{
		const RVBHeliAbilitySpec_t& a = m_pSpec->heli.abilities[i];
		if (a.kind == RVB_HABILITY_GUN || a.kind == RVB_HABILITY_ROCKETS)
		{
			int full = (a.kind == RVB_HABILITY_GUN) ? 1200 : 14;
			int cur = m_nAbilityAmmo[i];
			if (cur < full)
			{
				m_nAbilityAmmo.Set(i, MIN(full, cur + (a.kind == RVB_HABILITY_GUN ? 100 : 1)));
				return true;
			}
		}
	}
	return false;
}

void CRVBHeli::AbilitiesThink(float dt)
{
	float now = gpGlobals->curtime;
	CBasePlayer* pDriver = GetDriver();
	bool firingGun = false;

	for (int i = 0; i < m_pSpec->heli.numAbilities; ++i)
	{
		const RVBHeliAbilitySpec_t& a = m_pSpec->heli.abilities[i];
		bool held = m_bAbilityTrigger[i] && pDriver && !m_bDestroyed;
		int ammo = m_nAbilityAmmo[i];

		if (a.kind == RVB_HABILITY_GUN)
		{
			if (held && ammo > 0)
			{
				m_flGunSpin = MIN(1.0f, m_flGunSpin + dt / 0.3f);
				firingGun = (m_flGunSpin >= 1.0f);
			}
			else m_flGunSpin = 0.0f;

			if (firingGun)
			{
				m_flGunAcc += dt * 3000.0f / 60.0f;
				while (m_flGunAcc >= 1.0f && ammo > 0)
				{
					m_flGunAcc -= 1.0f;
					Vector src;
					EntityToWorldSpace(Vector(120.0f, (m_nGunSide++ % 2 == 0) ? 32.0f : -32.0f, -18.0f), &src);
					Vector dir = BoresightPoint(src, 10000.0f, 0.0f) - src;
					dir.NormalizeInPlace();

					trace_t tr;
					UTIL_TraceLine(src, src + dir * 40000.0f, MASK_SHOT, this, COLLISION_GROUP_NONE, &tr);
					if (tr.DidHit() && !(tr.surface.flags & SURF_SKY) && tr.m_pEnt)
					{
						CTakeDamageInfo d(this, pDriver, 30.0f, DMG_BULLET);
						d.SetDamagePosition(tr.endpos);
						tr.m_pEnt->TakeDamage(d);
					}
					ammo--;
				}
				m_nAbilityAmmo.Set(i, ammo);
			}
			else m_flGunAcc = 0.0f;
		}
		else if (a.kind == RVB_HABILITY_ROCKETS)
		{
			if (held && ammo > 0 && now >= m_flNextRocket[i])
			{
				m_flNextRocket[i] = now + 0.3f;
				Vector src;
				EntityToWorldSpace(Vector(80.0f, (ammo % 2 == 0) ? 45.0f : -45.0f, -20.0f), &src);
				Vector dir = BoresightPoint(src, 10000.0f, 0.0f) - src;
				dir.NormalizeInPlace();

				CRVBMissile* pRocket = (CRVBMissile*)CreateEntityByName("rvb_missile");
				if (pRocket)
				{
					QAngle rAng;
					VectorAngles(dir, rAng);
					pRocket->SetAbsOrigin(src + dir * 20.0f);
					pRocket->SetAbsAngles(rAng);
					DispatchSpawn(pRocket);
					RVBMissileSpec_t rcfg = { 16000.0f, 0.0f, 6.0f, 300.0f, 280.0f, 300.0f };
					pRocket->Configure(this, -1, pDriver, rcfg, 120.0f);
				}
				m_nAbilityAmmo.Set(i, ammo - 1);
			}
		}

		// Auto-refill empty fixed guns/rockets
		if (a.kind == RVB_HABILITY_GUN || a.kind == RVB_HABILITY_ROCKETS)
		{
			if (m_nAbilityAmmo[i] <= 0)
			{
				if (m_flAbilityReload[i] <= 0.0f)
					m_flAbilityReload.Set(i, now + 20.0f);
				else if (now >= m_flAbilityReload[i])
				{
					m_nAbilityAmmo.Set(i, a.kind == RVB_HABILITY_GUN ? 1200 : 14);
					m_flAbilityReload.Set(i, 0.0f);
					EmitSound("items/ammo_pickup.wav");
				}
			}
			else if (m_flAbilityReload[i] > 0.0f)
			{
				m_flAbilityReload.Set(i, 0.0f);
			}
		}
	}
	m_bGunFiring = firingGun;
}

void CRVBHeli::VehicleThink(float dt)
{
	IPhysicsObject* pPhys = VPhysicsGetObject();
	if (!pPhys) return;

	bool busy = (GetDriver() != NULL || m_bEngineOn || m_bStarting || m_flRotor > 0.001f || GetAbsVelocity().LengthSqr() > 4.0f);
	if (busy && pPhys->IsAsleep()) pPhys->Wake();
	if (busy) RotorStrikes();
	AbilitiesThink(dt);

	float now = gpGlobals->curtime;
	if (now < m_flNetNext) return;
	m_flNetNext = now + (GetDriver() ? 0.05f : 0.2f);

	m_flRotorFrac = m_flRotor;
	m_flCollective = m_flColl;
	m_flThrottle = m_flColl;
	m_flPedal = m_flPedalIn;
	m_nEngineRPM = (int)(m_flRotor * m_pSpec->heli.rotorRPM);
	m_flStickP = m_flStickPitch / ((m_flStickPitch >= 0.0f) ? 26.0f : 18.0f);
	m_flStickR = m_flStickRoll / 30.0f;
}