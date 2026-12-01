//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Server-side mounted vehicle weapons: gun & cannon firing, recoil,
//          cannon blast wave, APFSDS/HEAT/HE shell impacts, reload with loader
//          seat speedup, ammo type switching, SACLOS missiles, and MBT smoke.
//
//=============================================================================//
#include "cbase.h"
#include "rvb_weapons_sv.h"
#include "rvb_base.h"
#include "rvb_seat.h"
#include "rvb_tracefilter.h"
#include "rvb_glass_shared.h"
#include "te_effect_dispatch.h"
#include "decals.h"
#include "in_buttons.h"
#include "shake.h"

#include "tier0/memdbgon.h"

extern ConVar rvb_recoil;
extern ConVar rvb_manual;

// Collects every weapon's current yaw so parent-turret aware solvers can chain mounts
static void RVB_GatherMountYaws(const RVBVehicleSpec_t* pSpec, const RVBServerWeaponState_t* pStates, float* pOut)
{
	for (int k = 0; k < RVB_MAX_WEAPONS; ++k)
		pOut[k] = (k < pSpec->numWeapons) ? pStates[k].yaw : 0.0f;
}

static CUtlVector<RVBSmokeCloud_t> s_SmokeClouds;

void RVB_RegisterSmokeCloud(const Vector& pos, float radius, float duration)
{
	RVBSmokeCloud_t cloud;
	cloud.pos = pos;
	cloud.radiusSqr = radius * radius;
	cloud.expireTime = gpGlobals->curtime + duration;
	s_SmokeClouds.AddToTail(cloud);
}

bool RVB_IsLineInSmokeCloud(const Vector& start, const Vector& end)
{
	float now = gpGlobals->curtime;
	for (int i = s_SmokeClouds.Count() - 1; i >= 0; --i)
	{
		if (now >= s_SmokeClouds[i].expireTime)
		{
			s_SmokeClouds.Remove(i);
			continue;
		}
		Vector delta = end - start;
		float lenSqr = delta.LengthSqr();
		if (lenSqr < 1e-4f)
			continue;
		float t = clamp(DotProduct(s_SmokeClouds[i].pos - start, delta) / lenSqr, 0.0f, 1.0f);
		Vector closest = start + delta * t;
		if (closest.DistToSqr(s_SmokeClouds[i].pos) <= s_SmokeClouds[i].radiusSqr)
			return true;
	}
	return false;
}

//-----------------------------------------------------------------------------
// CRVBWeaponController
//-----------------------------------------------------------------------------
CRVBWeaponController::CRVBWeaponController()
{
	m_pVehicle = NULL;
	V_memset(m_State, 0, sizeof(m_State));
	for (int i = 0; i < RVB_MAX_SEATS; ++i)
		m_SeatSelection[i] = -1;
	m_SmokeSalvosLeft = 0;
	m_SmokeNextTime = 0.0f;
	m_SmokeReloadEnd = 0.0f;
}

void CRVBWeaponController::Init(CRVBBase* pVeh)
{
	m_pVehicle = pVeh;
	const RVBVehicleSpec_t* pSpec = pVeh ? pVeh->GetSpec() : NULL;
	if (!pSpec)
		return;

	V_memset(m_State, 0, sizeof(m_State));
	for (int i = 0; i < pSpec->numWeapons; ++i)
	{
		const RVBWeaponSpec_t& w = pSpec->weapons[i];
		RVBServerWeaponState_t& s = m_State[i];
		s.yaw = w.restYaw;
		s.pitch = 0.0f;
		s.ctrlSeat = 0;
		s.curAmmoType = 0;
		s.shots = 0;

		if (w.numAmmo > 0)
		{
			for (int t = 0; t < w.numAmmo; ++t)
			{
				s.rounds[t] = w.ammo[t].belt;
				s.spares[t] = w.ammo[t].belts;
			}
		}
		else
		{
			s.rounds[0] = w.belt;
			s.spares[0] = w.belts;
		}
		SyncAmmoNet(i);
	}

	// Default first weapon for each seat
	for (int seat = 1; seat <= pSpec->numSeats; ++seat)
	{
		m_SeatSelection[seat - 1] = -1;
		for (int i = 0; i < pSpec->numWeapons; ++i)
		{
			const RVBWeaponSpec_t& w = pSpec->weapons[i];
			for (int k = 0; k < w.numSeats; ++k)
			{
				if (w.seats[k] == seat)
				{
					m_SeatSelection[seat - 1] = i;
					break;
				}
			}
			if (m_SeatSelection[seat - 1] >= 0)
				break;
		}
	}

	if (pSpec->smokeLaunchers.enabled)
	{
		m_SmokeSalvosLeft = MAX(1, pSpec->smokeLaunchers.salvos);
		m_SmokeReloadEnd = 0.0f;
		pVeh->m_nSmokeSalvos = m_SmokeSalvosLeft;
		pVeh->m_flSmokeReloadEnd = 0.0f;
	}
}

void CRVBWeaponController::SyncAmmoNet(int i)
{
	if (!m_pVehicle)
		return;
	RVBServerWeaponState_t& s = m_State[i];
	int t = s.curAmmoType;
	m_pVehicle->m_nWpnAmmo.Set(i, s.rounds[t]);
	m_pVehicle->m_nWpnSpares.Set(i, s.spares[t]);
	m_pVehicle->m_nWpnAmmoType.Set(i, t + 1); // 1-based for HUD
}

int CRVBWeaponController::GetSelectedWeaponForSeat(int seat1Based) const
{
	if (!m_pVehicle || !m_pVehicle->GetSpec() || seat1Based < 1 || seat1Based > RVB_MAX_SEATS)
		return -1;

	int sel = m_SeatSelection[seat1Based - 1];
	const RVBVehicleSpec_t* pSpec = m_pVehicle->GetSpec();
	if (sel >= 0 && sel < pSpec->numWeapons)
		return sel;

	for (int i = 0; i < pSpec->numWeapons; ++i)
	{
		const RVBWeaponSpec_t& w = pSpec->weapons[i];
		for (int k = 0; k < w.numSeats; ++k)
		{
			if (w.seats[k] == seat1Based)
				return i;
		}
	}
	return -1;
}

void CRVBWeaponController::SetSelectedWeaponForSeat(int seat1Based, int wpnIdx0Based)
{
	if (seat1Based >= 1 && seat1Based <= RVB_MAX_SEATS)
		m_SeatSelection[seat1Based - 1] = wpnIdx0Based;
}

bool CRVBWeaponController::DriverCanOperateTurret() const
{
	if (!m_pVehicle || !m_pVehicle->GetSpec())
		return false;
	const RVBVehicleSpec_t* pSpec = m_pVehicle->GetSpec();
	for (int i = 0; i < pSpec->numWeapons; ++i)
	{
		const RVBWeaponSpec_t& w = pSpec->weapons[i];
		for (int k = 0; k < w.numSeats; ++k)
		{
			if (w.seats[k] == 1)
				return true;
		}
	}
	return false;
}

int CRVBWeaponController::GetWeaponOperator(int i, CBasePlayer*& outPlayer) const
{
	outPlayer = NULL;
	if (!m_pVehicle || !m_pVehicle->GetSpec())
		return 0;
	const RVBWeaponSpec_t& w = m_pVehicle->GetSpec()->weapons[i];
	bool driverOff = m_pVehicle->m_bDriverTurretOff;

	for (int k = 0; k < w.numSeats; ++k)
	{
		int si = w.seats[k];
		if (si == 1 && driverOff)
			continue;
		CRVBSeat* pSeat = m_pVehicle->GetSeat(si);
		CBasePlayer* pDriver = pSeat ? ToBasePlayer(pSeat->GetDriver()) : NULL;
		if (pDriver)
		{
			outPlayer = pDriver;
			return si;
		}
	}

	if (w.numSeats > 0 && w.seats[0] == 1 && driverOff)
		return 0;

	return (w.numSeats > 0) ? w.seats[0] : 1;
}

Vector CRVBWeaponController::GetWeaponAimEye(int i, int seatIdx1Based, CBasePlayer* pPlayer) const
{
	if (!m_pVehicle || !m_pVehicle->GetSpec())
		return vec3_origin;

	const RVBVehicleSpec_t* pSpec = m_pVehicle->GetSpec();
	if (seatIdx1Based >= 1 && seatIdx1Based <= pSpec->numSeats)
	{
		if (!pSpec->seats[seatIdx1Based - 1].sightView && pPlayer)
			return pPlayer->EyePosition();
	}

	float mountYaws[RVB_MAX_WEAPONS];
	RVB_GatherMountYaws(pSpec, m_State, mountYaws);
	Vector localEye = RVB_MountEye(*pSpec, mountYaws, i, m_State[i].yaw);
	Vector worldEye;
	m_pVehicle->EntityToWorldSpace(localEye, &worldEye);
	return worldEye;
}

float CRVBWeaponController::GetWeaponYaw(int i) const
{
	if (i < 0 || i >= RVB_MAX_WEAPONS)
		return 0.0f;
	return m_State[i].yaw;
}

void CRVBWeaponController::StartReload(int i, RVBServerWeaponState_t& s, int kind, float duration)
{
	s.reloadKind = kind;
	s.reloadEnd = gpGlobals->curtime + duration;
	m_pVehicle->m_flWpnReloadEnd.Set(i, s.reloadEnd);
	m_pVehicle->EmitSound("weapons/shotgun/shotgun_cock.wav");
}

void CRVBWeaponController::CycleWeapon(CBasePlayer* pPlayer)
{
	if (!m_pVehicle || !pPlayer)
		return;
	int seat = RVB_GetPlayerSeatIndex(pPlayer);
	if (seat < 1)
		return;

	const RVBVehicleSpec_t* pSpec = m_pVehicle->GetSpec();
	CUtlVector<int> myWeapons;
	for (int i = 0; i < pSpec->numWeapons; ++i)
	{
		CBasePlayer* pOp = NULL;
		if (GetWeaponOperator(i, pOp) == seat && pOp == pPlayer)
			myWeapons.AddToTail(i);
	}
	if (myWeapons.Count() < 2)
		return;

	int cur = GetSelectedWeaponForSeat(seat);
	int nextIdx = myWeapons[0];
	for (int k = 0; k < myWeapons.Count(); ++k)
	{
		if (myWeapons[k] == cur)
		{
			nextIdx = myWeapons[(k + 1) % myWeapons.Count()];
			break;
		}
	}
	SetSelectedWeaponForSeat(seat, nextIdx);
	m_pVehicle->EmitSound("buttons/lightswitch2.wav");
}

void CRVBWeaponController::CycleAmmoType(CBasePlayer* pPlayer)
{
	if (!m_pVehicle || !pPlayer)
		return;
	int seat = RVB_GetPlayerSeatIndex(pPlayer);
	int wIdx = GetSelectedWeaponForSeat(seat);
	if (wIdx < 0)
		return;

	CBasePlayer* pOp = NULL;
	if (GetWeaponOperator(wIdx, pOp) != seat || pOp != pPlayer)
		return;

	const RVBWeaponSpec_t& w = m_pVehicle->GetSpec()->weapons[wIdx];
	if (w.numAmmo < 2)
		return;

	RVBServerWeaponState_t& s = m_State[wIdx];
	if (s.reloadEnd > 0.0f)
		return;

	int nextType = (s.curAmmoType + 1) % w.numAmmo;
	s.curAmmoType = nextType;
	SyncAmmoNet(wIdx);

	float dur = (w.ammoSwitchTime > 0.0f) ? w.ammoSwitchTime : 1.5f;
	StartReload(wIdx, s, 2, dur);
}

void CRVBWeaponController::ManualReload(CBasePlayer* pPlayer)
{
	if (!m_pVehicle || !pPlayer)
		return;
	int seat = RVB_GetPlayerSeatIndex(pPlayer);
	int wIdx = GetSelectedWeaponForSeat(seat);
	if (wIdx < 0)
		return;

	CBasePlayer* pOp = NULL;
	if (GetWeaponOperator(wIdx, pOp) != seat || pOp != pPlayer)
		return;

	const RVBWeaponSpec_t& w = m_pVehicle->GetSpec()->weapons[wIdx];
	RVBServerWeaponState_t& s = m_State[wIdx];
	int t = s.curAmmoType;
	int maxBelt = (w.numAmmo > 0) ? w.ammo[t].belt : w.belt;

	if (s.reloadEnd > 0.0f || s.rounds[t] >= maxBelt || s.spares[t] <= 0)
		return;

	float reloadTime = w.reloadTime > 0.0f ? w.reloadTime : 3.0f;
	int loaderSeat = (w.loaderSeat > 0) ? w.loaderSeat : m_pVehicle->GetSpec()->loaderSeat;
	if (loaderSeat > 0)
	{
		CRVBSeat* pLoader = m_pVehicle->GetSeat(loaderSeat);
		if (!pLoader || pLoader->GetDriver() == NULL)
			reloadTime = (w.reloadTimeNoLoader > 0.0f) ? w.reloadTimeNoLoader : reloadTime * 1.35f;
	}
	StartReload(wIdx, s, 1, reloadTime);
}

void CRVBWeaponController::ClearAllSpares(int wpnIdx0Based)
{
	if (wpnIdx0Based < 0 || wpnIdx0Based >= RVB_MAX_WEAPONS)
		return;
	RVBServerWeaponState_t& s = m_State[wpnIdx0Based];
	for (int t = 0; t < RVB_MAX_AMMO_TYPES; ++t)
		s.spares[t] = 0;
	SyncAmmoNet(wpnIdx0Based);
}

bool CRVBWeaponController::IsWeaponEmpty(int i) const
{
	const RVBWeaponSpec_t& w = m_pVehicle->GetSpec()->weapons[i];
	int n = MAX(1, w.numAmmo);
	for (int t = 0; t < n; ++t)
	{
		if (m_State[i].rounds[t] > 0 || m_State[i].spares[t] > 0)
			return false;
	}
	return true;
}

void CRVBWeaponController::RefillWeapon(int i)
{
	const RVBWeaponSpec_t& w = m_pVehicle->GetSpec()->weapons[i];
	RVBServerWeaponState_t& s = m_State[i];
	if (w.numAmmo > 0)
	{
		for (int t = 0; t < w.numAmmo; ++t)
		{
			s.rounds[t] = w.ammo[t].belt;
			s.spares[t] = w.ammo[t].belts;
		}
	}
	else
	{
		s.rounds[0] = w.belt;
		s.spares[0] = w.belts;
	}
	s.reloadEnd = 0.0f;
	m_pVehicle->m_flWpnReloadEnd.Set(i, 0.0f);
	SyncAmmoNet(i);
}

bool CRVBWeaponController::RestockSpares(int beltsToAdd)
{
	const RVBVehicleSpec_t* pSpec = m_pVehicle->GetSpec();
	bool any = false;
	for (int i = 0; i < pSpec->numWeapons; ++i)
	{
		const RVBWeaponSpec_t& w = pSpec->weapons[i];
		RVBServerWeaponState_t& s = m_State[i];
		int n = MAX(1, w.numAmmo);
		for (int t = 0; t < n; ++t)
		{
			int maxSpares = (w.numAmmo > 0) ? w.ammo[t].belts : w.belts;
			if (s.spares[t] < maxSpares)
			{
				s.spares[t] = MIN(maxSpares, s.spares[t] + beltsToAdd);
				SyncAmmoNet(i);
				any = true;
			}
		}
	}
	if (pSpec->smokeLaunchers.enabled)
	{
		int maxS = MAX(1, pSpec->smokeLaunchers.salvos);
		if (m_SmokeSalvosLeft < maxS)
		{
			m_SmokeSalvosLeft++;
			m_pVehicle->m_nSmokeSalvos = m_SmokeSalvosLeft;
			any = true;
		}
	}
	return any;
}

void CRVBWeaponController::ApplyRecoil(const RVBWeaponSpec_t& w, const RVBAmmoSpec_t* pAmmo, const Vector& worldSrc, const Vector& worldDir, bool isMissile)
{
	float rec = (pAmmo && pAmmo->recoil > 0.0f) ? pAmmo->recoil : w.recoil;
	if (rec <= 0.0f)
		return;
	IPhysicsObject* pPhys = m_pVehicle->VPhysicsGetObject();
	if (!pPhys)
		return;

	float imp = rec * rvb_recoil.GetFloat() / RVB_UNIT;
	Vector at = worldSrc;
	if (!isMissile && w.hasPitchPivot)
		m_pVehicle->EntityToWorldSpace(w.pitchPivot, &at);

	pPhys->Wake();
	pPhys->ApplyForceOffset(-worldDir * imp, at);
}

void CRVBWeaponController::CannonBlast(const RVBWeaponSpec_t& w, const Vector& worldSrc, const Vector& worldDir, float fxScale)
{
	Vector forward = worldDir;
	forward.NormalizeInPlace();
	float blastRadius = 320.0f * fxScale;

	CBaseEntity* pList[64];
	int count = UTIL_EntitiesInSphere(pList, 64, worldSrc + forward * (120.0f * fxScale), blastRadius, 0);
	for (int i = 0; i < count; ++i)
	{
		CBaseEntity* pEnt = pList[i];
		if (!pEnt || pEnt == m_pVehicle || pEnt->GetMoveParent() == m_pVehicle)
			continue;

		Vector toEnt = pEnt->WorldSpaceCenter() - worldSrc;
		float dist = toEnt.NormalizeInPlace();
		float falloff = clamp(1.0f - dist / blastRadius, 0.0f, 1.0f);
		if (falloff <= 0.0f)
			continue;

		if (pEnt->IsPlayer() || pEnt->IsNPC())
		{
			pEnt->SetAbsVelocity(pEnt->GetAbsVelocity() + (toEnt * 450.0f + Vector(0, 0, 180.0f)) * falloff * fxScale);
		}
		else if (pEnt->VPhysicsGetObject() && pEnt->VPhysicsGetObject()->IsMoveable())
		{
			pEnt->VPhysicsGetObject()->Wake();
			pEnt->VPhysicsGetObject()->ApplyForceCenter(toEnt * (15000.0f * falloff * fxScale));
		}
	}

	UTIL_ScreenShake(worldSrc, 8.0f * fxScale, 4.0f, 0.6f, 900.0f * fxScale, SHAKE_START);

	CEffectData data;
	data.m_vOrigin = worldSrc;
	data.m_vNormal = forward;
	data.m_flScale = fxScale;
	DispatchEffect("rvb_cannon_blast", data);
}

void CRVBWeaponController::FireGun(int i, CBasePlayer* pPlayer, RVBServerWeaponState_t& s, int ownerIdx)
{
	const RVBVehicleSpec_t* pSpec = m_pVehicle->GetSpec();
	const RVBWeaponSpec_t& w = pSpec->weapons[i];
	int t = s.curAmmoType;
	const RVBAmmoSpec_t* pAmmo = (w.numAmmo > 0 && t < w.numAmmo) ? &w.ammo[t] : NULL;

	s.shots++;
	m_pVehicle->m_nWpnShots.Set(i, s.shots);

	float mountYaws[RVB_MAX_WEAPONS];
	RVB_GatherMountYaws(pSpec, m_State, mountYaws);
	const RVBServerWeaponState_t& aim = (w.mount > 0) ? s : m_State[ownerIdx];
	const RVBBarrelSpec_t* pBarrel = (w.numBarrels > 0) ? RVB_WeaponBarrel(w, s.shots) : NULL;
	Vector localSrc, localDir;
	RVB_MountMuzzle(*pSpec, mountYaws, i, aim.yaw, aim.pitch, pBarrel, localSrc, localDir);

	Vector worldSrc, worldDir;
	m_pVehicle->EntityToWorldSpace(localSrc, &worldSrc);
	Vector localEnd = localSrc + localDir;
	Vector worldEnd;
	m_pVehicle->EntityToWorldSpace(localEnd, &worldEnd);
	worldDir = worldEnd - worldSrc;
	worldDir.NormalizeInPlace();

	float spread = (pAmmo && pAmmo->spread > 0.0f) ? pAmmo->spread : w.spread;
	float damage = (pAmmo && pAmmo->damage > 0.0f) ? pAmmo->damage : w.damage;
	float pen = (pAmmo && pAmmo->penetration > 0.0f) ? pAmmo->penetration : w.penetration;
	float force = (pAmmo && pAmmo->force > 0.0f) ? pAmmo->force : w.force;
	bool isHeavy = w.heavy;
	if (pAmmo && pAmmo->heavyOverride >= 0)
		isHeavy = (pAmmo->heavyOverride > 0);
	bool isHeat = (pAmmo && pAmmo->heat);
	float fxScale = (pAmmo && pAmmo->fxScale > 0.0f) ? pAmmo->fxScale : (w.fxScale > 0.0f ? w.fxScale : 1.0f);
	float punch = (pAmmo && pAmmo->punch > 0.0f) ? pAmmo->punch : w.punch;
	const char* impactKind = (pAmmo && pAmmo->impact) ? pAmmo->impact : w.impact;
	int tracerFreq = (pAmmo && pAmmo->tracer > 0) ? pAmmo->tracer : w.tracer;
	const char* tracerName = (pAmmo && pAmmo->tracerName) ? pAmmo->tracerName : w.tracerName;

	// Sound selection
	if (w.numSounds > 0)
	{
		int pick = RandomInt(0, w.numSounds - 1);
		m_pVehicle->EmitSound(w.sounds[pick]);
	}
	else if (w.sound && w.sound[0])
	{
		m_pVehicle->EmitSound(w.sound);
	}

	// Spread dispersion
	Vector right, up;
	VectorVectors(worldDir, right, up);
	Vector shotDir = worldDir + right * RandomFloat(-spread, spread) + up * RandomFloat(-spread, spread);
	shotDir.NormalizeInPlace();

	trace_t tr;
	CRVBVehicleTraceFilter filter(m_pVehicle, static_cast<const IHandleEntity*>(m_pVehicle));
	UTIL_TraceLine(worldSrc, worldSrc + shotDir * 32000.0f, MASK_SHOT, &filter, &tr);

	if (tracerFreq > 0 && (s.shots % tracerFreq) == 0)
	{
		CEffectData tdata;
		tdata.m_vStart = worldSrc;
		tdata.m_vOrigin = tr.endpos;
		tdata.m_flScale = fxScale;
		tdata.m_nMaterial = (tracerName && V_stristr(tracerName, "green")) ? 1 : 0;
		DispatchEffect("rvb_tracer", tdata);
	}

	if (tr.DidHit() && !(tr.surface.flags & SURF_SKY))
	{
		CBaseEntity* pHit = tr.m_pEnt;
		if (pHit)
		{
			CRVBBase* pHitVeh = dynamic_cast<CRVBBase*>(pHit);
			if (pHitVeh)
				pHitVeh->SetIncomingBulletMeta(pen, isHeavy, isHeat);

			CTakeDamageInfo info(m_pVehicle, pPlayer ? (CBaseEntity*)pPlayer : m_pVehicle, damage, DMG_BULLET);
			info.SetDamagePosition(tr.endpos);
			info.SetDamageForce(shotDir * MAX(force, 1.0f) * 100.0f);
			pHit->TakeDamage(info);
		}

		// Glass pass-through check on hit world/glass brush
		if (impactKind && impactKind[0])
		{
			int impFlag = (!V_stricmp(impactKind, "apfsds")) ? 1 : ((!V_stricmp(impactKind, "heat")) ? 2 : 3);
			CEffectData fx;
			fx.m_vOrigin = tr.endpos;
			fx.m_vNormal = tr.plane.normal;
			fx.m_fFlags = impFlag;
			fx.m_flScale = fxScale;
			fx.m_flRadius = (pHit && !pHit->IsWorld()) ? 1.0f : 0.0f;
			DispatchEffect("rvb_shell_impact", fx);
			UTIL_ScreenShake(tr.endpos, 10.0f * fxScale, 5.0f, 1.2f, 1800.0f * fxScale, SHAKE_START);
			UTIL_DecalTrace(&tr, impFlag == 1 ? "SmallScorch" : "Scorch");
		}
		else if (isHeavy)
		{
			CEffectData fx;
			fx.m_vOrigin = tr.endpos;
			fx.m_vNormal = tr.plane.normal;
			fx.m_flScale = fxScale;
			fx.m_nSurfaceProp = tr.surface.surfaceProps;
			DispatchEffect("rvb_bullet_impact", fx);
		}

		// Kinetic momentum punch
		if (punch > 0.0f && pHit && !pHit->IsWorld())
		{
			float imp = punch / RVB_UNIT;
			if (pHit->IsPlayer() || pHit->IsNPC())
			{
				pHit->SetAbsVelocity(shotDir * 900.0f + Vector(0, 0, 250.0f));
			}
			else if (pHit->VPhysicsGetObject() && pHit->VPhysicsGetObject()->IsMoveable())
			{
				pHit->VPhysicsGetObject()->Wake();
				pHit->VPhysicsGetObject()->ApplyForceOffset(shotDir * imp, tr.endpos);
			}
		}

		// High-explosive splash
		const RVBExplosiveSpec_t* ex = (pAmmo && pAmmo->explosive.enabled) ? &pAmmo->explosive : (w.explosive.enabled ? &w.explosive : NULL);
		if (ex)
		{
			Vector bpos = tr.endpos + tr.plane.normal * 2.0f;
			CTakeDamageInfo blastInfo(m_pVehicle, pPlayer ? (CBaseEntity*)pPlayer : m_pVehicle, ex->damage, DMG_BLAST);
			RadiusDamage(blastInfo, bpos, ex->radius, CLASS_NONE, NULL);
			if (!impactKind || !impactKind[0])
			{
				CEffectData e2;
				e2.m_vOrigin = bpos;
				e2.m_vNormal = tr.plane.normal;
				e2.m_flMagnitude = 1.0f;
				e2.m_flScale = 1.0f;
				e2.m_flRadius = ex->radius;
				DispatchEffect("Explosion", e2);
				UTIL_DecalTrace(&tr, "SmallScorch");
			}
		}
	}

	ApplyRecoil(w, pAmmo, worldSrc, worldDir, false);
	if (w.cannon)
		CannonBlast(w, worldSrc, worldDir, fxScale);

	s.rounds[t]--;
	SyncAmmoNet(i);
}

void CRVBWeaponController::FireMissile(int i, CBasePlayer* pPlayer, RVBServerWeaponState_t& s, int ownerIdx)
{
	const RVBVehicleSpec_t* pSpec = m_pVehicle->GetSpec();
	const RVBWeaponSpec_t& w = pSpec->weapons[i];
	int ownerSeat = (w.on > 0) ? (w.on - 1) : i;

	Vector localSrc, localDir;
	float mountYaws[RVB_MAX_WEAPONS];
	RVB_GatherMountYaws(pSpec, m_State, mountYaws);
	const RVBBarrelSpec_t* pBarrel = (w.numBarrels > 0) ? RVB_WeaponBarrel(w, s.shots + 1) : NULL;
	if (pBarrel)
	{
		RVB_MountMuzzle(*pSpec, mountYaws, i, m_State[ownerSeat].yaw, m_State[ownerSeat].pitch, pBarrel, localSrc, localDir);
	}
	else if (w.hasLaunch)
	{
		localSrc = RVB_TurretPoint(pSpec->weapons[ownerSeat], w.launch, m_State[ownerSeat].yaw);
		Vector dummy;
		RVB_MountMuzzle(*pSpec, mountYaws, ownerSeat, m_State[ownerSeat].yaw, m_State[ownerSeat].pitch + 2.0f, NULL, dummy, localDir);
	}
	else
	{
		RVB_MountMuzzle(*pSpec, mountYaws, i, m_State[ownerSeat].yaw, m_State[ownerSeat].pitch, NULL, localSrc, localDir);
		Vector dummy;
		RVB_MountMuzzle(*pSpec, mountYaws, ownerSeat, m_State[ownerSeat].yaw, m_State[ownerSeat].pitch + 2.0f, NULL, dummy, localDir);
	}

	Vector worldSrc, worldEnd;
	m_pVehicle->EntityToWorldSpace(localSrc, &worldSrc);
	m_pVehicle->EntityToWorldSpace(localSrc + localDir, &worldEnd);
	Vector worldDir = worldEnd - worldSrc;
	worldDir.NormalizeInPlace();

	QAngle misAng;
	VectorAngles(worldDir, misAng);

	CBaseEntity* pMis = CreateEntityByName("rvb_missile");
	if (pMis)
	{
		pMis->SetAbsOrigin(worldSrc + worldDir * 20.0f);
		pMis->SetAbsAngles(misAng);
		pMis->SetOwnerEntity(m_pVehicle);
		DispatchSpawn(pMis);

		// Pass SACLOS guidance link & config via keyvalues / dynamic setter helper
		extern void RVB_ConfigureMissile(CBaseEntity * pMis, CRVBBase * pLauncher, int weaponIdx0Based, CBasePlayer * pAttacker, const RVBMissileSpec_t & cfg);
		RVB_ConfigureMissile(pMis, m_pVehicle, i, pPlayer, w.missile);
		s.inFlightMissile = pMis;
	}

	int t = s.curAmmoType;
	const RVBAmmoSpec_t* pAmmo = (w.numAmmo > 0 && t < w.numAmmo) ? &w.ammo[t] : NULL;
	ApplyRecoil(w, pAmmo, worldSrc, worldDir, true);

	s.rounds[t]--;
	s.shots++;
	m_pVehicle->m_nWpnShots.Set(i, s.shots);
	SyncAmmoNet(i);
}

bool CRVBWeaponController::Think(float dt)
{
	if (!m_pVehicle || !m_pVehicle->GetSpec())
		return false;

	const RVBVehicleSpec_t* pSpec = m_pVehicle->GetSpec();
	float now = gpGlobals->curtime;
	bool crewed = false;

	// Smoke launcher salvo stepper
	if (pSpec->smokeLaunchers.enabled)
	{
		if (m_SmokeReloadEnd > 0.0f && now >= m_SmokeReloadEnd)
		{
			m_SmokeReloadEnd = 0.0f;
			m_SmokeSalvosLeft = MAX(1, pSpec->smokeLaunchers.salvos);
			m_pVehicle->m_nSmokeSalvos = m_SmokeSalvosLeft;
			m_pVehicle->m_flSmokeReloadEnd = 0.0f;
		}
	}

	int firingMask = 0;

	for (int i = 0; i < pSpec->numWeapons; ++i)
	{
		const RVBWeaponSpec_t& w = pSpec->weapons[i];
		RVBServerWeaponState_t& s = m_State[i];
		int ownerIdx = (w.mount > 0) ? (w.mount - 1) : ((w.on > 0) ? (w.on - 1) : i);

		CBasePlayer* pPlayer = NULL;
		int ctl = GetWeaponOperator(i, pPlayer);
		if (s.ctrlSeat != ctl)
		{
			s.ctrlSeat = ctl;
			m_pVehicle->m_nWpnCtrlSeat.Set(i, ctl);
		}

		bool alive = (pPlayer != NULL && !m_pVehicle->GetDestroyed());
		if (alive && w.mount <= 0)
		{
			crewed = true;

			Vector aimPos;
			if (m_pVehicle->HasCustomWeaponAim())
			{
				aimPos = m_pVehicle->GetCustomWeaponAimPos(ctl, pPlayer, w);
			}
			else
			{
				Vector eye = GetWeaponAimEye(i, ctl, pPlayer);
				Vector aimDir;
				AngleVectors(pPlayer->EyeAngles(), &aimDir);
				trace_t tr;
				CRVBVehicleTraceFilter filter(m_pVehicle, static_cast<const IHandleEntity*>(m_pVehicle));
				UTIL_TraceLine(eye, eye + aimDir * 32000.0f, MASK_SHOT, &filter, &tr);
				aimPos = tr.endpos;
			}

			Vector localAim;
			m_pVehicle->WorldToEntitySpace(aimPos, &localAim);

			float ty = 0.0f, tp = 0.0f;
			float mountYaws[RVB_MAX_WEAPONS];
			RVB_GatherMountYaws(pSpec, m_State, mountYaws);
			RVB_MountSolve(*pSpec, mountYaws, i, localAim, s.yaw, ty, tp);
			RVB_TurretClamp(w, ty, tp);

			float dy = clamp(RVB_AngleDiff(ty, s.yaw), -w.traverseSpeed * dt, w.traverseSpeed * dt);
			s.yaw = anglemod(s.yaw + dy);
			if (s.yaw > 180.0f) s.yaw -= 360.0f;
			if (w.hasYawClamp)
				s.yaw = clamp(s.yaw, w.yawMin, w.yawMax);
			s.pitch = RVB_Approach(s.pitch, tp, w.elevationSpeed * dt);
		}

		// Finish reload or ammo switch
		if (s.reloadEnd > 0.0f && now >= s.reloadEnd)
		{
			if (s.reloadKind == 1)
			{
				int t = s.curAmmoType;
				int maxBelt = (w.numAmmo > 0) ? w.ammo[t].belt : w.belt;
				s.rounds[t] = maxBelt;
				s.spares[t] = MAX(0, s.spares[t] - 1);
			}
			s.reloadEnd = 0.0f;
			s.reloadKind = 0;
			m_pVehicle->m_flWpnReloadEnd.Set(i, 0.0f);
			SyncAmmoNet(i);
		}

		int t = s.curAmmoType;
		bool manualDriver = (ctl == 1 && pPlayer && rvb_manual.GetBool());
		bool wantFire = false;
		if (m_pVehicle->HasCustomWeaponTrigger())
		{
			wantFire = alive && m_pVehicle->GetCustomWeaponTrigger(ctl, pPlayer, w);
		}
		else if (alive && !manualDriver)
		{
			wantFire = ((pPlayer->m_nButtons & IN_ATTACK) != 0) && (GetSelectedWeaponForSeat(ctl) == i);
		}

		bool ready = (s.rounds[t] > 0 && s.reloadEnd == 0.0f);
		if (w.kind == RVB_WPN_MISSILE)
		{
			s.blockedReason = NULL;
			if (w.requireStopped > 0.0f && m_pVehicle->GetAbsVelocity().Length() * RVB_UNIT > w.requireStopped)
				s.blockedReason = "stop";
			if (w.oneInFlight && s.inFlightMissile.Get() != NULL)
				s.blockedReason = "guiding";

			if (wantFire && ready && !s.blockedReason && now >= s.nextShot)
			{
				FireMissile(i, pPlayer, s, ownerIdx);
				s.nextShot = now + 60.0f / MAX(w.rpm, 1.0f);
				if (w.sound && w.sound[0])
					m_pVehicle->EmitSound(w.sound);
				if (s.rounds[t] <= 0 && s.spares[t] > 0)
				{
					float rTime = (w.reloadTime > 0.0f) ? w.reloadTime : 3.0f;
					StartReload(i, s, 1, rTime);
				}
			}
		}
		else
		{
			bool firing = wantFire && ready;
			if (firing)
			{
				if (s.nextShot < now - 0.1f)
					s.nextShot = now;
				float interval = 60.0f / MAX(w.rpm, 1.0f);
				while (s.nextShot <= now && s.rounds[t] > 0)
				{
					FireGun(i, pPlayer, s, ownerIdx);
					s.nextShot += interval;
				}
				if (s.rounds[t] <= 0 && s.spares[t] > 0)
				{
					float rTime = (w.reloadTime > 0.0f) ? w.reloadTime : 3.0f;
					int loaderSeat = (w.loaderSeat > 0) ? w.loaderSeat : pSpec->loaderSeat;
					if (loaderSeat > 0)
					{
						CRVBSeat* pLoader = m_pVehicle->GetSeat(loaderSeat);
						if (!pLoader || pLoader->GetDriver() == NULL)
							rTime = (w.reloadTimeNoLoader > 0.0f) ? w.reloadTimeNoLoader : rTime * 1.35f;
					}
					StartReload(i, s, 1, rTime);
				}
			}
			else if (wantFire && s.rounds[t] <= 0 && s.reloadEnd == 0.0f && s.spares[t] <= 0 && s.nextClick < now)
			{
				s.nextClick = now + 0.4f;
				m_pVehicle->EmitSound("weapons/ar2/ar2_empty.wav");
			}
			s.firing = firing;
			if (firing)
				firingMask |= (1 << i);
		}

		if (now >= s.nextNet)
		{
			s.nextNet = now + 0.05f;
			if (w.mount <= 0)
			{
				m_pVehicle->m_flWpnYaw.Set(i, RVB_Quantize(s.yaw, -180.0f, 180.0f, 11));
				m_pVehicle->m_flWpnPitch.Set(i, RVB_Quantize(s.pitch, -90.0f, 90.0f, 10));
			}
			m_pVehicle->m_nWpnAmmo.Set(i, s.rounds[t]);
		}
	}

	m_pVehicle->m_nWpnFiringBits = firingMask;
	return crewed;
}

void CRVBWeaponController::FireSmokeLaunchers(CBasePlayer* pPlayer)
{
	if (!m_pVehicle || !m_pVehicle->GetSpec() || m_pVehicle->GetDestroyed())
		return;
	const RVBSmokeLauncherSpec_t& SL = m_pVehicle->GetSpec()->smokeLaunchers;
	if (!SL.enabled)
		return;

	int seat = RVB_GetPlayerSeatIndex(pPlayer);
	bool allowed = (SL.numSeats == 0 && seat == 1);
	for (int i = 0; i < SL.numSeats; ++i)
	{
		if (SL.seats[i] == seat)
		{
			allowed = true;
			break;
		}
	}
	if (!allowed)
		return;

	float now = gpGlobals->curtime;
	if (now < m_SmokeNextTime || m_SmokeSalvosLeft <= 0)
		return;

	m_SmokeSalvosLeft--;
	m_pVehicle->m_nSmokeSalvos = m_SmokeSalvosLeft;
	m_SmokeNextTime = now + 1.5f;
	if (m_SmokeSalvosLeft <= 0)
	{
		m_SmokeReloadEnd = now + (SL.reloadTime > 0.0f ? SL.reloadTime : 20.0f);
		m_pVehicle->m_flSmokeReloadEnd = m_SmokeReloadEnd;
	}

	float turretYaw = (m_pVehicle->GetSpec()->numWeapons > 0) ? m_State[0].yaw : 0.0f;
	int nCount = MAX(2, SL.perSide * 2);
	float spreadDeg = (SL.spread > 0.0f) ? SL.spread : 55.0f;
	float range = (SL.range > 0.0f) ? SL.range : 420.0f;
	float duration = (SL.duration > 0.0f) ? SL.duration : 18.0f;

	for (int i = 0; i < nCount; ++i)
	{
		float frac = (nCount > 1) ? ((float)i / (float)(nCount - 1) - 0.5f) : 0.0f;
		float angDeg = turretYaw + frac * spreadDeg;
		float rad = DEG2RAD(angDeg);
		Vector localDir(cosf(rad), sinf(rad), 0.15f);
		localDir.NormalizeInPlace();

		Vector worldOrigin, worldTip;
		m_pVehicle->EntityToWorldSpace(Vector(0, 0, 72.0f), &worldOrigin);
		m_pVehicle->EntityToWorldSpace(Vector(0, 0, 72.0f) + localDir * range, &worldTip);

		trace_t tr;
		CRVBVehicleTraceFilter filter(m_pVehicle, static_cast<const IHandleEntity*>(m_pVehicle));
		UTIL_TraceLine(worldOrigin, worldTip, MASK_SOLID, &filter, &tr);

		Vector cloudPos = tr.endpos + tr.plane.normal * 16.0f;
		RVB_RegisterSmokeCloud(cloudPos, 210.0f, duration);

		CEffectData fx;
		fx.m_vOrigin = cloudPos;
		fx.m_vNormal = Vector(0, 0, 1);
		fx.m_flMagnitude = 210.0f;
		fx.m_flScale = duration;
		DispatchEffect("rvb_smokegrenade", fx);
	}

	m_pVehicle->EmitSound("weapons/grenade_launcher1.wav");
}