//=============================================================================//
// Purpose: Modular Humanoid NPC Tactics Controller & Squad Coordinator.
//=============================================================================//

#include "cbase.h"
#include "ai_tactics.h"
#include "../ai_basenpc.h"
#include "ai_squad.h"
#include "ai_memory.h"
#include "NavMeshManager.h"
#include "NavMeshCover.h"
#include "ndebugoverlay.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

ConVar ez2_tactics_enable("ez2_tactics_enable", "1", FCVAR_NONE, "Enable modular humanoid tactical combat behaviors.");
ConVar ez2_tactics_debug("ez2_tactics_debug", "0", FCVAR_NONE, "Draw tactical flank routes, claimed cover, and posture overlays.");
ConVar ez2_tactics_flank_min_angle("ez2_tactics_flank_min_angle", "55", FCVAR_NONE, "Minimum angular deviation (degrees) from enemy view for flank selection.");

CEZ2_TacticsSquadCoordinator g_EZ2TacticsCoordinator;

//-----------------------------------------------------------------------------
// Helpers
//-----------------------------------------------------------------------------
static float AngleFromEnemyForwardDeg(CBaseEntity* pEnemy, const Vector& vecCandidatePos)
{
	if (!pEnemy)
		return 0.0f;

	Vector vecEnemyFwd;
	pEnemy->GetVectors(&vecEnemyFwd, NULL, NULL);
	vecEnemyFwd.z = 0.0f;
	if (VectorNormalize(vecEnemyFwd) < 0.01f)
		return 0.0f;

	Vector vecToCandidate = vecCandidatePos - pEnemy->GetAbsOrigin();
	vecToCandidate.z = 0.0f;
	if (VectorNormalize(vecToCandidate) < 0.01f)
		return 0.0f;

	float flDot = clamp(vecEnemyFwd.Dot(vecToCandidate), -1.0f, 1.0f);
	return RAD2DEG(acosf(flDot));
}

//-----------------------------------------------------------------------------
// CEZ2_TacticsSquadCoordinator
//-----------------------------------------------------------------------------
void CEZ2_TacticsSquadCoordinator::PruneExpired()
{
	const float now = gpGlobals->curtime;
	for (int i = (int)m_Claims.size() - 1; i >= 0; --i)
	{
		CBaseEntity* pEnt = m_Claims[i].hClaimant.Get();
		if (!pEnt || !pEnt->IsAlive() || now >= m_Claims[i].flExpireTime)
		{
			m_Claims.erase(m_Claims.begin() + i);
		}
	}
}

void CEZ2_TacticsSquadCoordinator::ClaimPosition(CBaseEntity* pClaimant, const Vector& vecPos, TacticalPosture_t posture, float flDuration)
{
	if (!pClaimant)
		return;

	PruneExpired();

	for (size_t i = 0; i < m_Claims.size(); ++i)
	{
		if (m_Claims[i].hClaimant.Get() == pClaimant)
		{
			m_Claims[i].vecPos = vecPos;
			m_Claims[i].posture = posture;
			m_Claims[i].flExpireTime = gpGlobals->curtime + flDuration;
			return;
		}
	}

	TacticalClaim_t claim;
	claim.hClaimant = pClaimant;
	claim.vecPos = vecPos;
	claim.posture = posture;
	claim.flExpireTime = gpGlobals->curtime + flDuration;
	m_Claims.push_back(claim);
}

void CEZ2_TacticsSquadCoordinator::ReleaseClaim(CBaseEntity* pClaimant)
{
	if (!pClaimant)
		return;

	for (int i = (int)m_Claims.size() - 1; i >= 0; --i)
	{
		if (m_Claims[i].hClaimant.Get() == pClaimant)
			m_Claims.erase(m_Claims.begin() + i);
	}
}

bool CEZ2_TacticsSquadCoordinator::IsPositionClaimedByOther(CBaseEntity* pClaimant, const Vector& vecPos, float flMinSpacing)
{
	PruneExpired();
	const float flMinDistSqr = flMinSpacing * flMinSpacing;

	for (size_t i = 0; i < m_Claims.size(); ++i)
	{
		CBaseEntity* pOther = m_Claims[i].hClaimant.Get();
		if (!pOther || pOther == pClaimant)
			continue;

		if (m_Claims[i].vecPos.DistToSqr(vecPos) < flMinDistSqr)
			return true;
	}
	return false;
}

void CEZ2_TacticsSquadCoordinator::CountSquadPostures(CAI_Squad* pSquad, CAI_BaseNPC* pExclude, int& outFlankers, int& outSuppressors)
{
	outFlankers = 0;
	outSuppressors = 0;

	if (!pSquad)
		return;

	PruneExpired();

	for (size_t i = 0; i < m_Claims.size(); ++i)
	{
		CBaseEntity* pEnt = m_Claims[i].hClaimant.Get();
		if (!pEnt || pEnt == pExclude)
			continue;

		CAI_BaseNPC* pNPC = pEnt->MyNPCPointer();
		if (!pNPC || pNPC->GetSquad() != pSquad)
			continue;

		if (m_Claims[i].posture == TACTIC_FLANK || m_Claims[i].posture == TACTIC_BREACH_PUSH)
			outFlankers++;
		else if (m_Claims[i].posture == TACTIC_SUPPRESS_AND_HOLD)
			outSuppressors++;
	}
}

//-----------------------------------------------------------------------------
// CAI_TacticsController
//-----------------------------------------------------------------------------
CAI_TacticsController::CAI_TacticsController()
	: m_pOwner(NULL)
	, m_Role(TACTICAL_ROLE_ASSAULT)
	, m_ActivePosture(TACTIC_NONE)
	, m_vecTacticalGoal(vec3_origin)
	, m_bMovingToGoal(false)
	, m_bCrouchOnArrival(false)
	, m_pClaimedHint(NULL)
	, m_flNextEvalTime(0.0f)
	, m_flPostureHoldUntil(0.0f)
	, m_flGoalStartedTime(0.0f)
	, m_flRecentDamage(0.0f)
	, m_iLastHealth(0)
{
}

CAI_TacticsController::~CAI_TacticsController()
{
	ReleaseActiveClaims();
}

void CAI_TacticsController::Init(CAI_BaseNPC* pOwner, TacticalRole_t role)
{
	m_pOwner = pOwner;
	m_Role = role;
	m_ActivePosture = TACTIC_NONE;
	m_bMovingToGoal = false;
	m_bCrouchOnArrival = false;
	m_pClaimedHint = NULL;
	m_flNextEvalTime = gpGlobals->curtime + RandomFloat(0.2f, 0.7f);
	m_flPostureHoldUntil = 0.0f;
	m_flGoalStartedTime = 0.0f;
	m_flRecentDamage = 0.0f;
	m_iLastHealth = pOwner ? pOwner->GetHealth() : 0;
}

void CAI_TacticsController::ReleaseActiveClaims()
{
	if (m_pOwner)
		g_EZ2TacticsCoordinator.ReleaseClaim(m_pOwner);

	if (m_pClaimedHint)
	{
		g_EZ2NavMeshManager.ReleaseNavHint(m_pClaimedHint, 2.0f);
		m_pClaimedHint = NULL;
	}
}

void CAI_TacticsController::OnKilled()
{
	ReleaseActiveClaims();
	m_bMovingToGoal = false;
	m_ActivePosture = TACTIC_NONE;
}

void CAI_TacticsController::Update()
{
	if (!m_pOwner || !m_pOwner->IsAlive())
	{
		OnKilled();
		return;
	}

	const float now = gpGlobals->curtime;

	// Track recent damage burst for fallback urgency
	const int iCurHP = m_pOwner->GetHealth();
	if (m_iLastHealth > 0 && iCurHP < m_iLastHealth)
	{
		m_flRecentDamage += (float)(m_iLastHealth - iCurHP);
	}
	m_iLastHealth = iCurHP;
	m_flRecentDamage = MAX(0.0f, m_flRecentDamage - 12.0f * gpGlobals->frametime);

	CBaseEntity* pEnemy = m_pOwner->GetEnemy();
	if (!ez2_tactics_enable.GetBool() || m_pOwner->GetState() != NPC_STATE_COMBAT || !pEnemy || !pEnemy->IsAlive())
	{
		if (m_ActivePosture != TACTIC_NONE || m_bMovingToGoal)
		{
			ReleaseActiveClaims();
			m_bMovingToGoal = false;
			m_ActivePosture = TACTIC_NONE;
		}
		return;
	}

	// Monitor active movement on stock SCHED_FORCED_GO_RUN without needing RunTask()
	if (m_bMovingToGoal)
	{
		const Vector vecOff = m_pOwner->GetAbsOrigin() - m_vecTacticalGoal;
		const bool bArrived = (vecOff.Length2D() < 64.0f && fabsf(vecOff.z) < 72.0f);
		const bool bTimedOut = (now - m_flGoalStartedTime > 5.5f);
		const bool bCloseContact = (m_ActivePosture == TACTIC_FLANK &&
			m_pOwner->HasCondition(COND_SEE_ENEMY) &&
			(pEnemy->GetAbsOrigin() - m_pOwner->GetAbsOrigin()).Length() < 240.0f);

		if (bArrived || bTimedOut || bCloseContact || !m_pOwner->IsCurSchedule(SCHED_FORCED_GO_RUN, false))
		{
			m_bMovingToGoal = false;

			if (bArrived && m_bCrouchOnArrival)
				m_pOwner->DesireCrouch();

			if ((bArrived || bCloseContact) && m_pOwner->IsCurSchedule(SCHED_FORCED_GO_RUN, false))
				m_pOwner->ClearSchedule("Tactical maneuver complete");
		}
	}

	if (ez2_tactics_debug.GetBool())
		DrawDebugOverlays(pEnemy);
}

bool CAI_TacticsController::StartTacticalTask(const Task_t* /*pTask*/)
{
	// All tactical schedules execute via stock Source tasks; nothing blocks for RunTask.
	return false;
}

bool CAI_TacticsController::ValidateReachableGoal(const Vector& vecGoal) const
{
	if (!m_pOwner)
		return false;

	if (g_EZ2NavMeshManager.IsReady() && g_EZ2NavMeshManager.ShouldUseNavMesh())
	{
		Vector vecNextWp;
		if (!g_EZ2NavMeshManager.FindStraightPathSimple(m_pOwner->GetAbsOrigin(), vecGoal, vecNextWp))
			return false;
	}

	return true;
}

float CAI_TacticsController::ScoreFlank(CBaseEntity* pEnemy, float flDist, bool bSeen, int nFlankers, int nSuppressors) const
{
	if (m_Role == TACTICAL_ROLE_OVERWATCH || m_Role == TACTICAL_ROLE_SUPPORT)
		return 0.05f;

	if (flDist < 240.0f || flDist > 1800.0f)
		return 0.1f;

	float score = 0.45f;
	if (!bSeen)
		score += 0.25f;
	if (nSuppressors > 0)
		score += 0.2f;
	if (nFlankers >= 2)
		score -= 0.45f;
	if (m_Role == TACTICAL_ROLE_BREACHER)
		score += 0.15f;

	return clamp(score, 0.0f, 1.0f);
}

float CAI_TacticsController::ScoreBoundingAdvance(CBaseEntity* pEnemy, float flDist, bool bSeen) const
{
	if (m_Role == TACTICAL_ROLE_OVERWATCH)
		return 0.05f;

	if (flDist < 320.0f || flDist > 2200.0f)
		return 0.1f;

	float score = 0.35f;
	if (m_Role == TACTICAL_ROLE_BREACHER)
		score += 0.25f;
	if (!bSeen)
		score += 0.15f;

	const float flHealthPct = (float)m_pOwner->GetHealth() / (float)MAX(m_pOwner->GetMaxHealth(), 1);
	if (flHealthPct < 0.4f)
		score -= 0.25f;

	return clamp(score, 0.0f, 1.0f);
}

float CAI_TacticsController::ScoreFallback(CBaseEntity* pEnemy, float flDist, bool bSeen) const
{
	const float flHealthPct = (float)m_pOwner->GetHealth() / (float)MAX(m_pOwner->GetMaxHealth(), 1);
	float score = 0.05f;

	if (m_flRecentDamage > 25.0f || flHealthPct < 0.35f)
		score += 0.55f;

	if (m_Role == TACTICAL_ROLE_OVERWATCH && bSeen && flDist < 420.0f)
		score += 0.6f;

	if (m_pOwner->HasCondition(COND_NO_PRIMARY_AMMO) && bSeen && flDist < 400.0f)
		score += 0.35f;

	return clamp(score, 0.0f, 1.0f);
}

float CAI_TacticsController::ScoreSuppress(CBaseEntity* pEnemy, float flDist, bool bSeen, int nSuppressors) const
{
	if (!bSeen || !m_pOwner->HasCondition(COND_CAN_RANGE_ATTACK1))
		return 0.0f;

	float score = 0.4f;
	if (m_Role == TACTICAL_ROLE_OVERWATCH || m_Role == TACTICAL_ROLE_SUPPORT)
		score += 0.35f;
	if (nSuppressors == 0)
		score += 0.15f;
	if (flDist > 450.0f && flDist < 1800.0f)
		score += 0.1f;

	return clamp(score, 0.0f, 1.0f);
}

float CAI_TacticsController::ScoreBreachPush(CBaseEntity* pEnemy, float flDist, bool bSeen) const
{
	if (m_Role != TACTICAL_ROLE_BREACHER)
		return 0.0f;

	if (flDist > 900.0f || m_pOwner->IsUnreachable(pEnemy))
		return 0.05f;

	float score = 0.5f;
	if (flDist < 550.0f)
		score += 0.25f;
	if (!bSeen)
		score += 0.15f;

	return clamp(score, 0.0f, 1.0f);
}

bool CAI_TacticsController::FindFlankPosition(CBaseEntity* pEnemy, Vector& outGoal)
{
	if (!m_pOwner || !pEnemy)
		return false;

	const Vector vecEnemyPos = pEnemy->GetAbsOrigin();
	const float flMinAngle = ez2_tactics_flank_min_angle.GetFloat();

	// 1. Prefer baked navmesh flank/pinch hints
	if (g_EZ2NavMeshManager.IsReady())
	{
		EZ2_NavHint_t* pHint = g_EZ2NavMeshManager.FindBestNavHint(
			m_pOwner,
			vecEnemyPos,
			EZ2_NAVHINT_PINCH_OR_FLANK,
			1100.0f,
			&vecEnemyPos,
			false
		);

		if (pHint &&
			AngleFromEnemyForwardDeg(pEnemy, pHint->vecPos) >= flMinAngle &&
			!g_EZ2TacticsCoordinator.IsPositionClaimedByOther(m_pOwner, pHint->vecPos, 140.0f) &&
			ValidateReachableGoal(pHint->vecPos))
		{
			if (m_pClaimedHint)
				g_EZ2NavMeshManager.ReleaseNavHint(m_pClaimedHint, 1.0f);
			m_pClaimedHint = pHint;
			g_EZ2NavMeshManager.ClaimNavHint(pHint, m_pOwner);
			outGoal = pHint->vecPos;
			m_bCrouchOnArrival = false;
			return true;
		}
	}

	// 2. Fallback: construct left/right lateral arc points around enemy and snap onto navmesh
	Vector vecToMe = m_pOwner->GetAbsOrigin() - vecEnemyPos;
	vecToMe.z = 0.0f;
	if (VectorNormalize(vecToMe) < 1.0f)
		vecToMe = Vector(1, 0, 0);

	const float flRadius = clamp((m_pOwner->GetAbsOrigin() - vecEnemyPos).Length2D() * 0.7f, 260.0f, 650.0f);
	const float flSideSign = (m_pOwner->entindex() & 1) ? 1.0f : -1.0f;
	const float angles[2] = { flSideSign * 75.0f, -flSideSign * 75.0f };

	for (int i = 0; i < 2; ++i)
	{
		Vector vecDir;
		VectorYawRotate(vecToMe, angles[i], vecDir);
		Vector vecCandidate = vecEnemyPos + vecDir * flRadius;

		trace_t tr;
		UTIL_TraceLine(vecCandidate + Vector(0, 0, 64), vecCandidate - Vector(0, 0, 128), MASK_NPCSOLID_BRUSHONLY, m_pOwner, COLLISION_GROUP_NONE, &tr);
		if (!tr.DidHit() || tr.startsolid)
			continue;

		vecCandidate = tr.endpos + Vector(0, 0, 4);
		if (AngleFromEnemyForwardDeg(pEnemy, vecCandidate) < flMinAngle)
			continue;

		if (g_EZ2TacticsCoordinator.IsPositionClaimedByOther(m_pOwner, vecCandidate, 140.0f))
			continue;

		if (ValidateReachableGoal(vecCandidate))
		{
			outGoal = vecCandidate;
			m_bCrouchOnArrival = false;
			return true;
		}
	}

	return false;
}

bool CAI_TacticsController::FindAdvanceCoverPosition(CBaseEntity* pEnemy, Vector& outGoal)
{
	if (!m_pOwner || !pEnemy)
		return false;

	const Vector vecOrigin = m_pOwner->GetAbsOrigin();
	const Vector vecEnemyPos = pEnemy->GetAbsOrigin();
	const float flCurDist = vecOrigin.DistTo(vecEnemyPos);

	Vector vecMidpoint = vecOrigin + (vecEnemyPos - vecOrigin) * 0.45f;

	std::vector<EZ2_CoverSpot_t> spots;
	FindCoverSpotsAroundOrigin(vecMidpoint, vecEnemyPos, 450.0f, 8, spots, true);

	for (size_t i = 0; i < spots.size(); ++i)
	{
		const float flSpotDist = spots[i].vecPos.DistTo(vecEnemyPos);
		if (flSpotDist >= flCurDist - 80.0f)
			continue; // must actually advance

		if (g_EZ2TacticsCoordinator.IsPositionClaimedByOther(m_pOwner, spots[i].vecPos, 110.0f))
			continue;

		if (ValidateReachableGoal(spots[i].vecPos))
		{
			outGoal = spots[i].vecPos;
			m_bCrouchOnArrival = (spots[i].kind == EZ2_COVER_LOW_SHORT);
			return true;
		}
	}

	return false;
}

bool CAI_TacticsController::FindFallbackCoverPosition(CBaseEntity* pEnemy, Vector& outGoal)
{
	if (!m_pOwner || !pEnemy)
		return false;

	const Vector vecOrigin = m_pOwner->GetAbsOrigin();
	const Vector vecEnemyPos = pEnemy->GetAbsOrigin();
	Vector vecAway = vecOrigin - vecEnemyPos;
	vecAway.z = 0.0f;
	if (VectorNormalize(vecAway) < 1.0f)
		vecAway = Vector(-1, 0, 0);

	Vector vecSearchCenter = vecOrigin + vecAway * 260.0f;
	std::vector<EZ2_CoverSpot_t> spots;
	FindCoverSpotsAroundOrigin(vecSearchCenter, vecEnemyPos, 450.0f, 8, spots, true);

	const float flCurDist = vecOrigin.DistTo(vecEnemyPos);
	for (size_t i = 0; i < spots.size(); ++i)
	{
		if (spots[i].vecPos.DistTo(vecEnemyPos) < flCurDist + 80.0f)
			continue;

		if (g_EZ2TacticsCoordinator.IsPositionClaimedByOther(m_pOwner, spots[i].vecPos, 110.0f))
			continue;

		if (ValidateReachableGoal(spots[i].vecPos))
		{
			outGoal = spots[i].vecPos;
			m_bCrouchOnArrival = (spots[i].kind == EZ2_COVER_LOW_SHORT);
			return true;
		}
	}

	return false;
}

int CAI_TacticsController::SelectTacticalSchedule()
{
	if (!ez2_tactics_enable.GetBool() || !m_pOwner || !m_pOwner->IsAlive())
		return SCHED_NONE;

	if (m_pOwner->IsInAScript() || m_pOwner->IsOnFire() || m_pOwner->GetState() != NPC_STATE_COMBAT)
		return SCHED_NONE;

	if (m_pOwner->HasCondition(COND_HEAR_DANGER) || m_pOwner->HasCondition(COND_CAN_MELEE_ATTACK1))
		return SCHED_NONE;

	CBaseEntity* pEnemy = m_pOwner->GetEnemy();
	if (!pEnemy || !pEnemy->IsAlive())
		return SCHED_NONE;

	const float now = gpGlobals->curtime;

	// If actively running to a tactical destination, keep running that schedule until Update() clears it
	if (m_bMovingToGoal && now < m_flPostureHoldUntil)
		return SCHED_NONE;

	if (now < m_flNextEvalTime)
		return SCHED_NONE;

	m_flNextEvalTime = now + RandomFloat(0.65f, 1.0f);

	const float flDist = (pEnemy->GetAbsOrigin() - m_pOwner->GetAbsOrigin()).Length();
	const bool bSeen = m_pOwner->HasCondition(COND_SEE_ENEMY);

	int nFlankers = 0, nSuppressors = 0;
	g_EZ2TacticsCoordinator.CountSquadPostures(m_pOwner->GetSquad(), m_pOwner, nFlankers, nSuppressors);

	const float sFlank = ScoreFlank(pEnemy, flDist, bSeen, nFlankers, nSuppressors);
	const float sBound = ScoreBoundingAdvance(pEnemy, flDist, bSeen);
	const float sFallback = ScoreFallback(pEnemy, flDist, bSeen);
	const float sSuppress = ScoreSuppress(pEnemy, flDist, bSeen, nSuppressors);
	const float sBreach = ScoreBreachPush(pEnemy, flDist, bSeen);

	TacticalPosture_t bestPosture = TACTIC_NONE;
	float bestScore = 0.45f; // threshold before overriding stock combat behavior

	if (sFallback > bestScore) { bestScore = sFallback; bestPosture = TACTIC_FALLBACK; }
	if (sFlank > bestScore) { bestScore = sFlank;    bestPosture = TACTIC_FLANK; }
	if (sBound > bestScore) { bestScore = sBound;    bestPosture = TACTIC_BOUNDING_ADVANCE; }
	if (sBreach > bestScore) { bestScore = sBreach;   bestPosture = TACTIC_BREACH_PUSH; }
	if (sSuppress > bestScore) { bestScore = sSuppress; bestPosture = TACTIC_SUPPRESS_AND_HOLD; }

	if (bestPosture == TACTIC_NONE)
		return SCHED_NONE;

	Vector vecGoal = vec3_origin;

	switch (bestPosture)
	{
	case TACTIC_FALLBACK:
		if (FindFallbackCoverPosition(pEnemy, vecGoal))
		{
			m_ActivePosture = TACTIC_FALLBACK;
			m_vecTacticalGoal = vecGoal;
			m_bMovingToGoal = true;
			m_flGoalStartedTime = now;
			m_flPostureHoldUntil = now + 4.0f;
			g_EZ2TacticsCoordinator.ClaimPosition(m_pOwner, vecGoal, TACTIC_FALLBACK, 5.0f);
			m_pOwner->m_vecLastPosition = vecGoal;
			return SCHED_FORCED_GO_RUN;
		}
		m_ActivePosture = TACTIC_FALLBACK;
		return SCHED_TAKE_COVER_FROM_ENEMY;

	case TACTIC_FLANK:
		if (FindFlankPosition(pEnemy, vecGoal))
		{
			m_ActivePosture = TACTIC_FLANK;
			m_vecTacticalGoal = vecGoal;
			m_bMovingToGoal = true;
			m_flGoalStartedTime = now;
			m_flPostureHoldUntil = now + 5.0f;
			g_EZ2TacticsCoordinator.ClaimPosition(m_pOwner, vecGoal, TACTIC_FLANK, 6.0f);
			m_pOwner->m_vecLastPosition = vecGoal;
			return SCHED_FORCED_GO_RUN;
		}
		break;

	case TACTIC_BOUNDING_ADVANCE:
		if (FindAdvanceCoverPosition(pEnemy, vecGoal))
		{
			m_ActivePosture = TACTIC_BOUNDING_ADVANCE;
			m_vecTacticalGoal = vecGoal;
			m_bMovingToGoal = true;
			m_flGoalStartedTime = now;
			m_flPostureHoldUntil = now + 4.5f;
			g_EZ2TacticsCoordinator.ClaimPosition(m_pOwner, vecGoal, TACTIC_BOUNDING_ADVANCE, 5.0f);
			m_pOwner->m_vecLastPosition = vecGoal;
			return SCHED_FORCED_GO_RUN;
		}
		break;

	case TACTIC_BREACH_PUSH:
		if (!m_pOwner->IsUnreachable(pEnemy))
		{
			m_ActivePosture = TACTIC_BREACH_PUSH;
			m_bMovingToGoal = false;
			m_flPostureHoldUntil = now + 3.0f;
			g_EZ2TacticsCoordinator.ClaimPosition(m_pOwner, pEnemy->GetAbsOrigin(), TACTIC_BREACH_PUSH, 3.5f);
			return SCHED_CHASE_ENEMY;
		}
		break;

	case TACTIC_SUPPRESS_AND_HOLD:
		if (bSeen && m_pOwner->HasCondition(COND_CAN_RANGE_ATTACK1) &&
			m_pOwner->OccupyStrategySlotRange(SQUAD_SLOT_ATTACK1, SQUAD_SLOT_ATTACK2))
		{
			m_ActivePosture = TACTIC_SUPPRESS_AND_HOLD;
			m_bMovingToGoal = false;
			m_flPostureHoldUntil = now + 2.0f;
			g_EZ2TacticsCoordinator.ClaimPosition(m_pOwner, m_pOwner->GetAbsOrigin(), TACTIC_SUPPRESS_AND_HOLD, 2.5f);
			return SCHED_RANGE_ATTACK1;
		}
		break;

	default:
		break;
	}

	return SCHED_NONE;
}

void CAI_TacticsController::DrawDebugOverlays(CBaseEntity* pEnemy)
{
	if (!m_pOwner || !pEnemy)
		return;

	const char* pszPosture = "NONE";
	int r = 200, g = 200, b = 200;

	switch (m_ActivePosture)
	{
	case TACTIC_FLANK:            pszPosture = "FLANK";    r = 255; g = 220; b = 0;   break;
	case TACTIC_BOUNDING_ADVANCE: pszPosture = "BOUND";    r = 0;   g = 255; b = 255; break;
	case TACTIC_FALLBACK:         pszPosture = "FALLBACK"; r = 255; g = 140; b = 0;   break;
	case TACTIC_SUPPRESS_AND_HOLD:pszPosture = "SUPPRESS"; r = 255; g = 50;  b = 50;  break;
	case TACTIC_BREACH_PUSH:      pszPosture = "BREACH";   r = 255; g = 0;   b = 255; break;
	default: break;
	}

	NDebugOverlay::Text(m_pOwner->EyePosition() + Vector(0, 0, 16), pszPosture, false, 0.1f);

	if (m_bMovingToGoal)
	{
		NDebugOverlay::Line(m_pOwner->GetAbsOrigin() + Vector(0, 0, 24), m_vecTacticalGoal + Vector(0, 0, 24), r, g, b, true, 0.1f);
		NDebugOverlay::Box(m_vecTacticalGoal, Vector(-14, -14, 0), Vector(14, 14, 36), r, g, b, 64, 0.1f);
	}
	else if (m_ActivePosture == TACTIC_SUPPRESS_AND_HOLD)
	{
		NDebugOverlay::Line(m_pOwner->EyePosition(), pEnemy->WorldSpaceCenter(), 255, 50, 50, true, 0.1f);
	}
}