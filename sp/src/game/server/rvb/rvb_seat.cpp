//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Server-side RVB passenger seat entity, safe exit & WalkCabin placement,
//          door lock, seat switching, and occupant armor/crash protection.
//
//=============================================================================//
#include "cbase.h"
#include "rvb_seat.h"
#include "rvb_base.h"
#include "rvb_walkable.h"
#include "in_buttons.h"
#include "engine/IEngineSound.h"

#include "tier0/memdbgon.h"

extern ConVar rvb_seat_weapons;
extern ConVar rvb_armored_crew;
extern ConVar rvb_occupant_min_health;

//-----------------------------------------------------------------------------
// Hull check helper for exit points (no player available inside the server vehicle)
//-----------------------------------------------------------------------------
static bool RVB_IsExitPointClear(const Vector& pos, CBaseEntity* pIgnore)
{
	trace_t tr;
	UTIL_TraceHull(pos, pos, VEC_HULL_MIN, VEC_HULL_MAX, MASK_PLAYERSOLID, pIgnore, COLLISION_GROUP_PLAYER_MOVEMENT, &tr);
	return !tr.startsolid && !tr.allsolid;
}

//-----------------------------------------------------------------------------
// CRVBServerVehicle
//-----------------------------------------------------------------------------
BEGIN_SIMPLE_DATADESC(CRVBServerVehicle)
END_DATADESC()

CRVBServerVehicle::CRVBServerVehicle()
{
}

CRVBServerVehicle::~CRVBServerVehicle()
{
}

void CRVBServerVehicle::SetVehicle(CBaseEntity* pVehicle)
{
	ASSERT(dynamic_cast<CRVBSeat*>(pVehicle) != NULL);
	BaseClass::SetVehicle(pVehicle);
}

CRVBSeat* CRVBServerVehicle::GetSeatEntity()
{
	return static_cast<CRVBSeat*>(GetVehicleEnt());
}

void CRVBServerVehicle::GetVehicleViewPosition(int nRole, Vector* pOrigin, QAngle* pAngles, float* pFOV)
{
	CRVBSeat* pSeat = GetSeatEntity();
	if (!pSeat)
		return;

	CBaseEntity* pDriver = pSeat->GetDriver();
	if (!pDriver)
	{
		if (pOrigin) *pOrigin = pSeat->GetAbsOrigin();
		if (pAngles) *pAngles = pSeat->GetAbsAngles();
		return;
	}

	CBasePlayer* pPlayer = ToBasePlayer(pDriver);
	if (pPlayer)
	{
		QAngle eyeAng = pPlayer->EyeAngles();
		Vector forward;
		AngleVectors(eyeAng, &forward);

		if (pOrigin)
			*pOrigin = pSeat->GetAbsOrigin() + Vector(0, 0, 28);
		if (pAngles)
			*pAngles = eyeAng;
		if (pFOV)
			*pFOV = pPlayer->GetFOV();
	}
}

//-----------------------------------------------------------------------------
// Safe exit point that does NOT require HL2 jeep attachments / exit animations
// (many GMod/RVB .mdl ports omit "vehicle_driver_exit").
//   1. Seat-spec explicit exit position (via FindSafeExitPos) wins if defined
//   2. Otherwise the "vehicle_driver_exit" attachment, if present and clear
//   3. Otherwise hull-traced candidates around the vehicle (FindSafeExitPos)
//-----------------------------------------------------------------------------
bool CRVBServerVehicle::GetPassengerExitPoint(int nRole, Vector* pExitPoint, QAngle* pExitAngles)
{
	CRVBSeat* pSeat = GetSeatEntity();
	CRVBBase* pVeh = pSeat ? pSeat->GetParentVehicle() : NULL;
	CBaseEntity* pRef = pVeh ? (CBaseEntity*)pVeh : (CBaseEntity*)pSeat;
	if (!pRef || !pExitPoint || !pExitAngles)
		return false;

	const RVBSeatSpec_t* pSeatSpec = pSeat ? pSeat->GetSeatSpec() : NULL;
	bool hasExplicitExit = (pSeatSpec && pSeatSpec->hasExit);

	if (pVeh && !hasExplicitExit)
	{
		int att = pVeh->LookupAttachment("vehicle_driver_exit");
		if (att > 0)
		{
			Vector attPos;
			QAngle attAng;
			if (pVeh->GetAttachment(att, attPos, attAng) && RVB_IsExitPointClear(attPos, pVeh))
			{
				*pExitPoint = attPos;
				*pExitAngles = QAngle(0, attAng.y, 0);
				return true;
			}
		}
	}

	CBasePlayer* pPlayer = pSeat ? ToBasePlayer(pSeat->GetDriver()) : NULL;
	if (pSeat && pPlayer)
	{
		*pExitPoint = pSeat->FindSafeExitPos(pPlayer);
	}
	else
	{
		// No occupant to size the hull from: fall back to simple traced offsets.
		Vector fwd, right, up;
		pRef->GetVectors(&fwd, &right, &up);
		Vector base = pSeat ? pSeat->GetAbsOrigin() : pRef->GetAbsOrigin();
		Vector offsets[] = {
			right * -76.0f + up * 12.0f,
			right * 76.0f + up * 12.0f,
			fwd * -120.0f + up * 16.0f,
			fwd * 120.0f + up * 16.0f,
			up * 96.0f
		};
		*pExitPoint = base + Vector(0, 0, 96.0f);
		for (int i = 0; i < ARRAYSIZE(offsets); ++i)
		{
			Vector cand = base + offsets[i];
			if (RVB_IsExitPointClear(cand, pVeh))
			{
				*pExitPoint = cand;
				break;
			}
		}
	}

	*pExitAngles = QAngle(0, pRef->GetAbsAngles().y, 0);
	return true;
}

//-----------------------------------------------------------------------------
// CRVBSeat
//-----------------------------------------------------------------------------
IMPLEMENT_SERVERCLASS_ST(CRVBSeat, DT_RVBSeat)
SendPropEHandle(SENDINFO(m_hParentVehicle)),
SendPropEHandle(SENDINFO(m_hDriver)),
SendPropInt(SENDINFO(m_nSeatIndex), 6, SPROP_UNSIGNED),
END_SEND_TABLE()

BEGIN_DATADESC(CRVBSeat)
DEFINE_FIELD(m_hParentVehicle, FIELD_EHANDLE),
DEFINE_FIELD(m_hDriver, FIELD_EHANDLE),
DEFINE_FIELD(m_nSeatIndex, FIELD_INTEGER),
DEFINE_FIELD(m_iszVehicleScript, FIELD_STRING),
DEFINE_FIELD(m_bAllowWeapons, FIELD_BOOLEAN),
DEFINE_FIELD(m_flInitialEyeYaw, FIELD_FLOAT),
END_DATADESC()

LINK_ENTITY_TO_CLASS(rvb_seat, CRVBSeat);

CRVBSeat::CRVBSeat()
{
	m_pServerVehicle = NULL;
	m_nSeatIndex = 1;
	m_bAllowWeapons = false;
	m_flInitialEyeYaw = 90.0f;
}

CRVBSeat::~CRVBSeat()
{
	DestroyServerVehicle();
}

void CRVBSeat::CreateServerVehicle()
{
	DestroyServerVehicle();
	m_pServerVehicle = new CRVBServerVehicle();
	m_pServerVehicle->SetVehicle(this);
}

void CRVBSeat::DestroyServerVehicle()
{
	if (m_pServerVehicle)
	{
		delete m_pServerVehicle;
		m_pServerVehicle = NULL;
	}
}

void CRVBSeat::Precache()
{
	BaseClass::Precache();
	PrecacheModel("models/nova/airboat_seat.mdl");
	PrecacheScriptSound("DoorSound.Null");
}

void CRVBSeat::Spawn()
{
	Precache();
	m_iszVehicleScript = MAKE_STRING("scripts/vehicles/prisoner_pod.txt");

	CreateServerVehicle();
	BaseClass::Spawn();

	// Seats are logical attachment anchors; the parent CRVBBase owns VPhysics collision.
	// Applied after BaseClass::Spawn() so nothing re-enables collision.
	SetSolid(SOLID_NONE);
	AddSolidFlags(FSOLID_NOT_SOLID);
	SetMoveType(MOVETYPE_NONE);
	SetCollisionGroup(COLLISION_GROUP_NONE);
	AddEffects(EF_NODRAW);
	AddEFlags(EFL_NO_DISSOLVE);
	m_takedamage = DAMAGE_NO;
}

// Allow +USE aimed directly at a seat to still enter the parent vehicle
int CRVBSeat::ObjectCaps()
{
	return BaseClass::ObjectCaps() | FCAP_IMPULSE_USE;
}

void CRVBSeat::Use(CBaseEntity* pActivator, CBaseEntity* pCaller, USE_TYPE useType, float value)
{
	CRVBBase* pVeh = m_hParentVehicle.Get();
	if (pVeh)
	{
		pVeh->Use(pActivator, pCaller, useType, value);
		return;
	}
	BaseClass::Use(pActivator, pCaller, useType, value);
}

void CRVBSeat::Think()
{
	BaseClass::Think();
	if (GetDriver())
	{
		SetNextThink(gpGlobals->curtime + 0.05f);
	}
}

void CRVBSeat::InitSeat(CRVBBase* pParent, int seatIndex1Based, const RVBSeatSpec_t& spec, const char* seatModel, const Vector& localPos, const QAngle& localAng)
{
	m_hParentVehicle = pParent;
	m_nSeatIndex = seatIndex1Based;
	m_flInitialEyeYaw = spec.yaw;

	if (seatModel && seatModel[0])
	{
		PrecacheModel(seatModel);
		SetModel(seatModel);
	}
	else
	{
		SetModel("models/nova/airboat_seat.mdl");
	}

	SetParent(pParent);
	SetLocalOrigin(localPos);
	SetLocalAngles(localAng);
	AddEffects(EF_NODRAW);
	SetSolid(SOLID_NONE);
	AddSolidFlags(FSOLID_NOT_SOLID);

	// Never let the seat collide with the chassis / interfere with wheel traces
	if (pParent)
		PhysDisableEntityCollisions(pParent, this);
}

CRVBBase* CRVBSeat::GetParentVehicle() const
{
	return m_hParentVehicle.Get();
}

const RVBSeatSpec_t* CRVBSeat::GetSeatSpec() const
{
	CRVBBase* pVeh = GetParentVehicle();
	if (!pVeh || !pVeh->GetSpec())
		return NULL;
	int idx = m_nSeatIndex - 1;
	if (idx < 0 || idx >= pVeh->GetSpec()->numSeats)
		return NULL;
	return &pVeh->GetSpec()->seats[idx];
}

CBaseEntity* CRVBSeat::GetDriver(void)
{
	return m_hDriver.Get();
}

void CRVBSeat::ItemPostFrame(CBasePlayer* pPlayer)
{
	// Handheld weapons inside seats are permitted if configured
	if (m_bAllowWeapons && rvb_seat_weapons.GetBool() && pPlayer)
	{
		CBaseCombatWeapon* pWeapon = pPlayer->GetActiveWeapon();
		if (pWeapon)
		{
			pWeapon->ItemPostFrame();
		}
	}
}

void CRVBSeat::SetupMove(CBasePlayer* player, CUserCmd* ucmd, IMoveHelper* pHelper, CMoveData* move)
{
	if (m_pServerVehicle)
	{
		m_pServerVehicle->SetupMove(player, ucmd, pHelper, move);
	}
}

bool CRVBSeat::CanEnterVehicle(CBaseEntity* pEntity)
{
	if (!pEntity || !pEntity->IsPlayer())
		return false;

	if (m_hDriver.Get() != NULL)
		return false;

	CBasePlayer* pPlayer = ToBasePlayer(pEntity);
	CRVBBase* pVeh = GetParentVehicle();
	if (!pVeh)
		return false;

	if (pVeh->GetDestroyed())
		return false;

	if (!RVB_IsPlayerSwitchingSeat(pPlayer) && RVB_IsVehicleLockedFor(pVeh, pPlayer))
		return false;

	return true;
}

bool CRVBSeat::CanExitVehicle(CBaseEntity* pEntity)
{
	return (m_hDriver.Get() == pEntity);
}

void CRVBSeat::EnterVehicle(CBaseCombatCharacter* pPassenger)
{
	if (!pPassenger)
		return;

	CBasePlayer* pPlayer = ToBasePlayer(pPassenger);
	if (!pPlayer)
		return;

	m_hDriver = pPlayer;
	pPlayer->SetViewEntity(NULL);

	// Clear IN_USE so the same keypress doesn't immediately eject / re-trigger
	pPlayer->m_afButtonPressed &= ~IN_USE;

	CRVBBase* pVeh = GetParentVehicle();
	const RVBVehicleSpec_t* pSpec = pVeh ? pVeh->GetSpec() : NULL;
	const RVBSeatSpec_t* pSeatSpec = GetSeatSpec();

	bool allowWeapons = false;
	if (pSpec)
	{
		if (m_nSeatIndex == 1)
			allowWeapons = pSpec->driverWeapons;
		else
			allowWeapons = pSpec->passengerWeapons;
	}
	if (pSeatSpec)
	{
		allowWeapons = pSeatSpec->weapons;
	}
	m_bAllowWeapons = allowWeapons && rvb_seat_weapons.GetBool();

	// Snap eye angles forward along vehicle or custom view attachment
	float lookYaw = 90.0f;
	if (pVeh && pSeatSpec && pSeatSpec->view && pSeatSpec->view[0])
	{
		Vector attPos;
		QAngle attAng;
		if (pVeh->AttachmentLocal(pSeatSpec->view, attPos, attAng))
		{
			lookYaw = attAng.y + 90.0f - pSeatSpec->yaw;
		}
	}
	QAngle worldLook = GetParentVehicle() ? GetParentVehicle()->GetAbsAngles() : GetAbsAngles();
	worldLook.x = 0.0f;
	worldLook.z = 0.0f;
	if (pSeatSpec && pSeatSpec->view && pSeatSpec->view[0])
		worldLook.y += (lookYaw - 90.0f);
	pPlayer->SnapEyeAngles(worldLook);

	if (pVeh)
	{
		pVeh->SetOccupied(true);
		pVeh->OnSeatEntered(pPlayer, m_nSeatIndex);
		pVeh->SetNextThink(gpGlobals->curtime);
	}
}

void CRVBSeat::PreExitVehicle(CBaseCombatCharacter* pPassenger, int nRole)
{
}

Vector CRVBSeat::FindSafeExitPos(CBasePlayer* pPlayer)
{
	CRVBBase* pVeh = GetParentVehicle();
	if (!pVeh)
		return GetAbsOrigin();

	Vector mins = pPlayer->GetPlayerMins();
	Vector maxs = pPlayer->GetPlayerMaxs();

	const RVBSeatSpec_t* pSeatSpec = GetSeatSpec();
	Vector lp;
	pVeh->EntityToWorldSpace(Vector(0, 0, 0), &lp); // unused placeholder
	Vector seatWorld = GetAbsOrigin();
	pVeh->WorldToEntitySpace(seatWorld, &lp);

	Vector vehMins = pVeh->CollisionProp()->OBBMins();
	Vector vehMaxs = pVeh->CollisionProp()->OBBMaxs();

	CTraceFilterSimple filter(this, COLLISION_GROUP_NONE);

	CUtlVector<Vector> candidates;
	if (pSeatSpec && pSeatSpec->hasExit)
	{
		candidates.AddToTail(pSeatSpec->exitPos);
	}
	float sideY = (lp.y >= 0.0f) ? (vehMaxs.y + 30.0f) : (vehMins.y - 30.0f);
	float otherY = -sideY;
	candidates.AddToTail(Vector(lp.x, sideY, 4.0f));
	candidates.AddToTail(Vector(lp.x, otherY, 4.0f));
	candidates.AddToTail(Vector(vehMins.x - 30.0f, lp.y, 4.0f));
	candidates.AddToTail(Vector(vehMaxs.x + 30.0f, lp.y, 4.0f));
	candidates.AddToTail(Vector(lp.x, lp.y, vehMaxs.z + 4.0f));

	for (int i = 0; i < candidates.Count(); ++i)
	{
		Vector wp;
		pVeh->EntityToWorldSpace(candidates[i], &wp);

		trace_t tr;
		UTIL_TraceHull(wp + Vector(0, 0, 10.0f), wp + Vector(0, 0, 10.0f), mins, maxs, MASK_PLAYERSOLID, pVeh, COLLISION_GROUP_NONE, &tr);
		if (!tr.DidHit())
		{
			trace_t down;
			UTIL_TraceHull(wp + Vector(0, 0, 10.0f), wp - Vector(0, 0, 60.0f), mins, maxs, MASK_PLAYERSOLID, pVeh, COLLISION_GROUP_NONE, &down);
			return down.endpos;
		}
	}

	Vector roof;
	pVeh->EntityToWorldSpace(Vector(lp.x, lp.y, vehMaxs.z + 8.0f), &roof);
	return roof;
}

void CRVBSeat::ExitVehicle(int nRole)
{
	CBasePlayer* pPlayer = m_hDriver.Get();
	m_hDriver = NULL;
	m_bAllowWeapons = false;

	// Clear IN_USE so the exit keypress doesn't instantly re-enter
	if (pPlayer)
		pPlayer->m_afButtonPressed &= ~IN_USE;

	CRVBBase* pVeh = GetParentVehicle();
	if (pVeh && pPlayer)
	{
		pVeh->OnSeatLeft(pPlayer, m_nSeatIndex);

		if (!RVB_IsPlayerSwitchingSeat(pPlayer))
		{
			// Check WalkCabin stand-up spot first
			const RVBVehicleSpec_t* pSpec = pVeh->GetSpec();
			bool placedInCabin = false;
			if (pSpec && pSpec->walkCabin.enabled)
			{
				Vector lp;
				pVeh->WorldToEntitySpace(GetAbsOrigin(), &lp);
				const RVBWalkCabinSpec_t& wc = pSpec->walkCabin;
				if (lp.x > wc.mins.x && lp.x < wc.maxs.x &&
					lp.y > wc.mins.y - 4.0f && lp.y < wc.maxs.y + 4.0f &&
					lp.z < wc.maxs.z)
				{
					Vector mins = pPlayer->GetPlayerMins();
					Vector maxs = pPlayer->GetPlayerMaxs();
					float midY = 0.5f * (wc.mins.y + wc.maxs.y);
					for (int k = 0; k <= 6; ++k)
					{
						float y = Lerp(k / 6.0f, lp.y, midY);
						Vector wp;
						pVeh->EntityToWorldSpace(Vector(lp.x, y, wc.mins.z + 2.0f), &wp);
						trace_t tr;
						UTIL_TraceHull(wp, wp, mins, maxs, MASK_PLAYERSOLID, pVeh, COLLISION_GROUP_NONE, &tr);
						if (!tr.DidHit())
						{
							pPlayer->SetAbsOrigin(wp);
							pPlayer->SetAbsVelocity(pVeh->GetAbsVelocity());
							RVB_SetWalkCabin(pPlayer, pVeh);
							placedInCabin = true;
							break;
						}
					}
				}
			}

			if (!placedInCabin)
			{
				Vector exitPos = FindSafeExitPos(pPlayer);
				pPlayer->SetAbsOrigin(exitPos);
				Vector toExit = exitPos - pVeh->GetAbsOrigin();
				QAngle exitAng;
				VectorAngles(toExit, exitAng);
				exitAng.x = 0.0f;
				exitAng.z = 0.0f;
				pPlayer->SnapEyeAngles(exitAng);
				pPlayer->SetAbsVelocity(pVeh->GetAbsVelocity() * 0.8f);
			}
		}
	}
}

//-----------------------------------------------------------------------------
// Global seat & crew helpers
//-----------------------------------------------------------------------------
bool RVB_IsVehicleLockedFor(CRVBBase* pVeh, CBasePlayer* pPlayer)
{
	if (!pVeh || !pVeh->GetLocked())
		return false;
	CBasePlayer* pOwner = pVeh->GetLockOwner();
	if (!pOwner)
	{
		pVeh->SetLocked(false);
		return false;
	}
	return (pOwner != pPlayer);
}

void RVB_ToggleVehicleLock(CRVBBase* pVeh, CBasePlayer* pPlayer)
{
	if (!pVeh || !pPlayer)
		return;
	bool lock = !pVeh->GetLocked();
	pVeh->SetLocked(lock);
	pVeh->SetLockOwner(lock ? pPlayer : NULL);
	pVeh->EmitSound(lock ? "doors/door_latch1.wav" : "doors/door_latch3.wav");
}

bool RVB_SwitchSeat(CBasePlayer* pPlayer, int targetSeat1Based)
{
	if (!pPlayer || !pPlayer->IsInAVehicle())
		return false;

	IServerVehicle* pCurVehicle = pPlayer->GetVehicle();
	if (!pCurVehicle)
		return false;

	CRVBSeat* pCurSeat = dynamic_cast<CRVBSeat*>(pCurVehicle->GetVehicleEnt());
	if (!pCurSeat)
		return false;

	CRVBBase* pVeh = pCurSeat->GetParentVehicle();
	if (!pVeh)
		return false;

	if (pCurSeat->GetSeatIndex() == targetSeat1Based)
		return false;

	CRVBSeat* pTargetSeat = pVeh->GetSeat(targetSeat1Based);
	if (!pTargetSeat || pTargetSeat->GetDriver() != NULL)
		return false;

	RVB_SetPlayerSwitchingSeat(pPlayer, true);
	pPlayer->LeaveVehicle();
	bool ok = pPlayer->GetInVehicle(pTargetSeat->GetServerVehicle(), VEHICLE_ROLE_DRIVER);
	RVB_SetPlayerSwitchingSeat(pPlayer, false);
	return ok;
}

bool RVB_ShouldBlockCrewDamage(CBasePlayer* pVictim, CTakeDamageInfo& info)
{
	if (!pVictim || !pVictim->IsInAVehicle())
		return false;

	IServerVehicle* pSV = pVictim->GetVehicle();
	CRVBSeat* pSeat = pSV ? dynamic_cast<CRVBSeat*>(pSV->GetVehicleEnt()) : NULL;
	if (!pSeat)
		return false;

	CRVBBase* pVeh = pSeat->GetParentVehicle();
	if (!pVeh)
		return false;

	// Friendly fire from another occupant inside the same vehicle
	CBaseEntity* pAttacker = info.GetAttacker();
	if ((info.GetDamageType() & (DMG_BULLET | DMG_BUCKSHOT)) && pAttacker && pAttacker->IsPlayer())
	{
		CBaseEntity* pAttVeh = RVB_GetPlayerVehicle(ToBasePlayer(pAttacker));
		if (pAttVeh == pVeh)
			return true;
	}

	// Armored vehicles protect their crew completely unless exploding with them inside
	if (rvb_armored_crew.GetBool() && !pVeh->IsLightVehicle() && !pVeh->m_bCrewKillInProgress)
		return true;

	return false;
}

void RVB_ClampOccupantDamage(CBasePlayer* pVictim, CTakeDamageInfo& info)
{
	if (!pVictim || !pVictim->IsInAVehicle())
		return;

	IServerVehicle* pSV = pVictim->GetVehicle();
	CRVBSeat* pSeat = pSV ? dynamic_cast<CRVBSeat*>(pSV->GetVehicleEnt()) : NULL;
	if (!pSeat)
		return;

	CRVBBase* pVeh = pSeat->GetParentVehicle();
	if (!pVeh)
		return;

	float frac = rvb_occupant_min_health.GetFloat();
	if (frac <= 0.0f)
		return;

	if (info.GetDamageType() & (DMG_BLAST | DMG_BULLET | DMG_BUCKSHOT))
		return;

	CBaseEntity* pInf = info.GetInflictor();
	bool fromVehicle = (pInf == pVeh || pInf == pSeat || info.GetAttacker() == pVeh);
	int vehMask = (DMG_CRUSH | DMG_VEHICLE | DMG_FALL | DMG_PHYSGUN);
	bool crashType = (info.GetDamageType() & vehMask) != 0;
	bool burn = ((info.GetDamageType() & DMG_BURN) != 0) && fromVehicle;

	if (!(crashType || burn || (fromVehicle && info.GetDamageType() == DMG_GENERIC)))
		return;

	int floorHP = MAX(1, (int)ceilf(pVictim->GetMaxHealth() * frac));
	int room = pVictim->GetHealth() - floorHP;
	if (info.GetDamage() > (float)room)
	{
		info.SetDamage((float)MAX(0, room));
	}
}