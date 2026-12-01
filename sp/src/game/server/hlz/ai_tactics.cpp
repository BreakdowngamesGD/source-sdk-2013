//=============================================================================//
// Purpose: Modular Humanoid NPC Tactics Controller & Squad Coordinator.
//          Kinds of tactics: SCORED (original) and RIFLE_SQUAD (USMC B2F2837).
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
ConVar ez2_tactics_doctrine_override("ez2_tactics_doctrine_override", "-1", FCVAR_NONE, "-1 = each NPC uses the doctrine it asked for. 0 = force scored tactics, 1 = force USMC rifle squad tactics for everyone.");

// Rifle squad doctrine (B2F2837 Rifle Squad Tactics)
ConVar ez2_rifle_assemble_time("ez2_rifle_assemble_time", "3", FCVAR_NONE, "Preparation: seconds the squad forms up (column) before the attack when contact is not yet visual.");
ConVar ez2_rifle_fix_time("ez2_rifle_fix_time", "5", FCVAR_NONE, "Seconds the support-by-fire element fixes the enemy before the maneuver element steps off.");
ConVar ez2_rifle_bound_time("ez2_rifle_bound_time", "3.5", FCVAR_NONE, "Seconds per bound; the buddy who moves swaps every bound.");
ConVar ez2_rifle_rush_length("ez2_rifle_rush_length", "8", FCVAR_NONE, "Metres: longest single rush (short enough that the buddy keeps engaging).");
ConVar ez2_rifle_assault_dist("ez2_rifle_assault_dist", "15", FCVAR_NONE, "Metres: the maneuver element is on the assault position when this close to the objective.");
ConVar ez2_rifle_breach_dist("ez2_rifle_breach_dist", "6", FCVAR_NONE, "Metres: inside this range the maneuver element goes through the objective.");
ConVar ez2_rifle_frontal_odds("ez2_rifle_frontal_odds", "3", FCVAR_NONE, "Friendlies:enemies ratio at which a frontal attack is chosen. Below it the squad fixes and flanks.");
ConVar ez2_rifle_flank_enable("ez2_rifle_flank_enable", "1", FCVAR_NONE, "0 = always frontal attack.");
ConVar ez2_rifle_consolidate_time("ez2_rifle_consolidate_time", "25", FCVAR_NONE, "Seconds the squad holds its all-round security (S.A.F.E.) before returning to normal behaviour.");
ConVar ez2_rifle_exploit_time("ez2_rifle_exploit_time", "12", FCVAR_NONE, "Seconds the squad continues the attack / pursues after the enemy breaks contact.");
ConVar ez2_rifle_spacing("ez2_rifle_spacing", "3", FCVAR_NONE, "Metres between men in formations.");
ConVar ez2_rifle_fratricide_mils("ez2_rifle_fratricide_mils", "300", FCVAR_NONE, "The 300 mil rule: nobody fires when a friendly is inside this angle (mils) between him and the target.");

CEZ2_TacticsSquadCoordinator g_EZ2TacticsCoordinator;

#define RIFLE_M2U	52.49f		// source units per metre

//-----------------------------------------------------------------------------
// Doctrine names
//-----------------------------------------------------------------------------
static const char* s_pszDoctrineNames[TACTICS_DOCTRINE_COUNT] = { "scored", "rifle_squad" };
static const char* s_pszRiflePhaseNames[] = { "none", "prepare", "fix", "maneuver", "assault", "consolidate", "exploit" };

const char* TacticsDoctrineName(TacticsDoctrine_t d)
{
	if (d < 0 || d >= TACTICS_DOCTRINE_COUNT)
		return "scored";
	return s_pszDoctrineNames[d];
}

TacticsDoctrine_t TacticsDoctrineFromString(const char* psz)
{
	if (!psz || !psz[0])
		return TACTICS_DOCTRINE_SCORED;
	if (!Q_stricmp(psz, "rifle_squad") || !Q_stricmp(psz, "rifle") || !Q_stricmp(psz, "usmc") || !Q_stricmp(psz, "1"))
		return TACTICS_DOCTRINE_RIFLE_SQUAD;
	return TACTICS_DOCTRINE_SCORED;
}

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

// Formation slots (fwd along the direction of travel / of the enemy, lat to the right of it).
// Column, wedge, vee, line, echelon and the all-round circle from the handout.
static void RifleFormationSlot(RifleFormation_t form, int idx, int n, float S, float& fwd, float& lat)
{
	switch (form)
	{
	case RIFLE_FORM_COLUMN:
		fwd = -(float)(idx + 1) * S;
		lat = ((idx & 1) ? 1.0f : -1.0f) * 0.35f * S;		// staggered
		break;

	case RIFLE_FORM_WEDGE:
	{
		const int row = idx / 2 + 1;
		fwd = -(float)row * S * 0.9f;
		lat = ((idx & 1) ? 1.0f : -1.0f) * (float)row * S * 0.8f;
		break;
	}

	case RIFLE_FORM_VEE:
	{
		const int row = idx / 2 + 1;
		fwd = (float)row * S * 0.9f;						// arms forward of the leader, open to the enemy
		lat = ((idx & 1) ? 1.0f : -1.0f) * (float)row * S * 0.8f;
		break;
	}

	case RIFLE_FORM_LINE:
		fwd = 0.0f;
		lat = ((float)idx - 0.5f * (float)(n - 1)) * S;
		break;

	case RIFLE_FORM_ECHELON_LEFT:
		fwd = -(float)idx * S * 0.8f;
		lat = -(float)idx * S;
		break;

	case RIFLE_FORM_ECHELON_RIGHT:
		fwd = -(float)idx * S * 0.8f;
		lat = (float)idx * S;
		break;

	default:	// CIRCLE
	{
		const float ang = DEG2RAD(360.0f * ((float)idx + 0.5f) / (float)MAX(n, 1));
		const float r = S * 1.5f;
		fwd = cosf(ang) * r;
		lat = sinf(ang) * r;
		break;
	}
	}
}

// A point that is not inside a wall and has floor under it. Pulled back along the line from vecFrom if a wall is in the way.
static bool RifleClampPoint(CAI_BaseNPC* pOwner, const Vector& vecFrom, const Vector& vecRaw, Vector& vecOut)
{
	trace_t tr;
	const Vector vecA = vecFrom + Vector(0, 0, 32);
	Vector vecB = vecRaw + Vector(0, 0, 32);

	UTIL_TraceLine(vecA, vecB, MASK_NPCSOLID_BRUSHONLY, pOwner, COLLISION_GROUP_NONE, &tr);
	if (tr.fraction < 1.0f)
	{
		const Vector vecD = tr.endpos - vecA;
		const float flLen = vecD.Length();
		vecB = (flLen > 48.0f) ? vecA + vecD * ((flLen - 48.0f) / flLen) : vecA;
	}

	UTIL_TraceLine(vecB, vecB - Vector(0, 0, 160), MASK_NPCSOLID_BRUSHONLY, pOwner, COLLISION_GROUP_NONE, &tr);
	if (tr.fraction < 1.0f && !tr.startsolid)
	{
		vecOut = tr.endpos + Vector(0, 0, 2);
		return true;
	}
	return false;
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
// Rifle squad plan: registry
//-----------------------------------------------------------------------------
void CEZ2_TacticsSquadCoordinator::RegisterController(CAI_TacticsController* pCtrl)
{
	if (!pCtrl)
		return;
	for (size_t i = 0; i < m_Controllers.size(); ++i)
	{
		if (m_Controllers[i] == pCtrl)
			return;
	}
	m_Controllers.push_back(pCtrl);
}

void CEZ2_TacticsSquadCoordinator::UnregisterController(CAI_TacticsController* pCtrl)
{
	for (int i = (int)m_Controllers.size() - 1; i >= 0; --i)
	{
		if (m_Controllers[i] == pCtrl)
			m_Controllers.erase(m_Controllers.begin() + i);
	}
}

// Living rifle-doctrine members of a squad, always in registration order (so pair parity is stable).
int CEZ2_TacticsSquadCoordinator::CollectRifleMembers(CAI_Squad* pSquad, CAI_TacticsController** pOut, int nMax)
{
	int n = 0;
	for (size_t i = 0; i < m_Controllers.size() && n < nMax; ++i)
	{
		CAI_TacticsController* pC = m_Controllers[i];
		if (!pC || !pC->m_pOwner || !pC->m_pOwner->IsAlive())
			continue;
		if (pC->m_pOwner->GetSquad() != pSquad)
			continue;
		if (pC->GetEffectiveDoctrine() != TACTICS_DOCTRINE_RIFLE_SQUAD)
			continue;
		pOut[n++] = pC;
	}
	return n;
}

RifleSquadPlan_t* CEZ2_TacticsSquadCoordinator::FindRifleSquadPlan(CAI_Squad* pSquad)
{
	for (size_t i = 0; i < m_Plans.size(); ++i)
	{
		if (m_Plans[i].pSquad == pSquad)
			return &m_Plans[i];
	}
	return NULL;
}

void CEZ2_TacticsSquadCoordinator::RemoveRifleSquadPlan(CAI_Squad* pSquad)
{
	for (int i = (int)m_Plans.size() - 1; i >= 0; --i)
	{
		if (m_Plans[i].pSquad == pSquad)
			m_Plans.erase(m_Plans.begin() + i);
	}
}

void CEZ2_TacticsSquadCoordinator::SetRiflePhase(RifleSquadPlan_t& P, RifleSquadPhase_t phase)
{
	if (P.phase == phase)
		return;

	const float now = gpGlobals->curtime;
	P.phase = phase;
	P.flPhaseStart = now;
	P.flNextBound = now + ez2_rifle_bound_time.GetFloat();

	if (phase == RIFLE_PHASE_CONSOLIDATE)
		P.iConsolidateSerial++;

	if (ez2_tactics_debug.GetBool())
		DevMsg("rifle squad: phase -> %s (%s)\n", s_pszRiflePhaseNames[clamp((int)phase, 0, 6)], P.maneuver == RIFLE_MANEUVER_FLANK ? "fix and flank" : "frontal");
}

//-----------------------------------------------------------------------------
// METT-TC in miniature: overwhelming odds -> frontal ("overrunning a weak or disorganized
// enemy"), otherwise fix and flank, which needs something to fix with.
//-----------------------------------------------------------------------------
void CEZ2_TacticsSquadCoordinator::ChooseManeuver(RifleSquadPlan_t& P, CAI_TacticsController* pLeader, int nManeuver, int nSupport, int n)
{
	int nEnemies = 1;
	CAI_Enemies* pEnemies = pLeader->m_pOwner->GetEnemies();
	if (pEnemies)
		nEnemies = MAX(1, pEnemies->NumEnemies());

	const float flRatio = (float)n / (float)nEnemies;
	const bool bCanFlank = ez2_rifle_flank_enable.GetBool() && nManeuver >= 2 && (nSupport > 0 || nManeuver >= 3);

	if (flRatio >= ez2_rifle_frontal_odds.GetFloat() || !bCanFlank)
	{
		P.maneuver = RIFLE_MANEUVER_FRONTAL;
	}
	else
	{
		P.maneuver = RIFLE_MANEUVER_FLANK;
		P.iFlankSide = (pLeader->m_pOwner->entindex() & 1) ? 1 : -1;
	}
}

//-----------------------------------------------------------------------------
// Fire teams, base unit, buddy pairs, sectors and the formation for the current phase.
//-----------------------------------------------------------------------------
void CEZ2_TacticsSquadCoordinator::AssignRifleRoles(RifleSquadPlan_t& P, CAI_TacticsController** men, int n)
{
	const float flRush = ez2_rifle_rush_length.GetFloat() * RIFLE_M2U;

	int   teamCount[RIFLE_MAX_TEAMS];
	float teamDist[RIFLE_MAX_TEAMS];
	Vector teamPos[RIFLE_MAX_TEAMS];
	for (int t = 0; t < RIFLE_MAX_TEAMS; t++)
	{
		teamCount[t] = 0;
		teamDist[t] = 0.0f;
		teamPos[t] = vec3_origin;
	}

	// pass 1: indices and fire-team stats (teams of up to 4 men in squad order)
	int idx = 0;
	float flDistSum = 0.0f;
	int nArrived = 0;
	for (int i = 0; i < n; i++)
	{
		CAI_TacticsController* c = men[i];
		c->m_iRifleAllIdx = i;
		c->m_iRifleAllCount = n;
		c->m_iRifleIdx = -1;
		c->m_iRifleTeam = -1;
		c->m_iSectorIdx = -1;

		if (c->m_Role != TACTICAL_ROLE_ASSAULT && c->m_Role != TACTICAL_ROLE_BREACHER)
			continue;

		const int team = MIN(idx / 4, RIFLE_MAX_TEAMS - 1);
		c->m_iRifleIdx = idx;
		c->m_iRifleTeam = team;

		const Vector vecPos = c->m_pOwner->GetAbsOrigin();
		const float flD = (vecPos - P.vecObjective).Length2D();
		teamCount[team]++;
		teamDist[team] += flD;
		teamPos[team] += vecPos;
		flDistSum += flD;

		if (c->m_ActivePosture == TACTIC_FLANK && c->m_bAtGoal)
			nArrived++;

		idx++;
	}

	P.nManeuver = idx;
	P.nTeams = MAX(1, MIN((idx + 3) / 4, RIFLE_MAX_TEAMS));
	P.nFlankArrived = nArrived;
	P.flAvgManeuverDist = idx > 0 ? flDistSum / (float)idx : 0.0f;

	// the base unit: the fire team the squad leader keys on. A team that is down to one man hands over to the biggest.
	if (P.iBaseTeam >= P.nTeams || teamCount[P.iBaseTeam] < 2)
	{
		int best = 0;
		for (int t = 1; t < P.nTeams; t++)
		{
			if (teamCount[t] > teamCount[best])
				best = t;
		}
		P.iBaseTeam = best;
	}

	float flBaseDist = 0.0f;
	if (teamCount[P.iBaseTeam] > 0)
	{
		flBaseDist = teamDist[P.iBaseTeam] / (float)teamCount[P.iBaseTeam];
		P.vecBaseTeamPos = teamPos[P.iBaseTeam] / (float)teamCount[P.iBaseTeam];
	}
	P.flBaseTeamDist = flBaseDist;

	// pass 2: who moves this bound. Within a pair the parity alternates every bound (suppress / assess / move).
	// The other fire teams guide off the base unit: ahead of it by more than a rush they hold and fire, behind it they catch up.
	for (int i = 0; i < n; i++)
	{
		CAI_TacticsController* c = men[i];
		if (c->m_iRifleIdx < 0)
		{
			c->m_bRifleMover = false;
			continue;
		}

		bool bMover = ((c->m_iRifleIdx & 1) == (P.iBoundCycle & 1));
		const int t = c->m_iRifleTeam;
		if (t != P.iBaseTeam && teamCount[t] > 0)
		{
			const float flTeamD = teamDist[t] / (float)teamCount[t];
			if (flTeamD < flBaseDist - flRush)
				bMover = false;
			else if (flTeamD > flBaseDist + 1.5f * flRush)
				bMover = true;
		}
		c->m_bRifleMover = bMover;
	}

	// S.A.F.E.: automatic weapons get the first sectors, then the riflemen
	int s = 0;
	for (int i = 0; i < n; i++)
	{
		if (men[i]->m_Role == TACTICAL_ROLE_OVERWATCH)
			men[i]->m_iSectorIdx = s++;
	}
	for (int i = 0; i < n; i++)
	{
		if (men[i]->m_iRifleIdx >= 0)
			men[i]->m_iSectorIdx = s++;
	}
	P.nSectors = s;

	// formations: handout table - column to the line of departure, wedge/column LD->assault position, line or echelon after
	switch (P.phase)
	{
	case RIFLE_PHASE_PREPARE:		P.formation = RIFLE_FORM_COLUMN; break;
	case RIFLE_PHASE_FIX:			P.formation = RIFLE_FORM_LINE; break;
	case RIFLE_PHASE_MANEUVER:		P.formation = (P.maneuver == RIFLE_MANEUVER_FLANK) ? RIFLE_FORM_COLUMN : RIFLE_FORM_WEDGE; break;
	case RIFLE_PHASE_ASSAULT:
		if (P.maneuver == RIFLE_MANEUVER_FLANK)
			P.formation = (P.iFlankSide > 0) ? RIFLE_FORM_ECHELON_RIGHT : RIFLE_FORM_ECHELON_LEFT;
		else
			P.formation = RIFLE_FORM_LINE;
		break;
	case RIFLE_PHASE_EXPLOIT:		P.formation = RIFLE_FORM_WEDGE; break;
	case RIFLE_PHASE_CONSOLIDATE:	P.formation = RIFLE_FORM_CIRCLE; break;
	default:						P.formation = RIFLE_FORM_COLUMN; break;
	}
}

//-----------------------------------------------------------------------------
// The squad plan. Every rifle-doctrine member calls this each think; only the first call
// per 0.4 s does any work. Phase flow:
//
//   (contact) -> PREPARE (only if the enemy isn't visual yet) -> FIX -> MANEUVER -> ASSAULT
//             -> enemy dead:  CONSOLIDATE (S.A.F.E., A.C.E.)
//             -> enemy broke contact: EXPLOIT (pursuit by fire / continue the attack) -> CONSOLIDATE
//   a stalled maneuver (losses) falls back to FIX: without suppression ground is not gained.
//-----------------------------------------------------------------------------
void CEZ2_TacticsSquadCoordinator::UpdateRifleSquadPlan(CAI_Squad* pSquad)
{
	if (!pSquad)
		return;

	const float now = gpGlobals->curtime;
	RifleSquadPlan_t* pPlan = FindRifleSquadPlan(pSquad);
	if (pPlan && now < pPlan->flNextThink)
		return;

	CAI_TacticsController* men[RIFLE_MAX_MEMBERS];
	const int n = CollectRifleMembers(pSquad, men, RIFLE_MAX_MEMBERS);
	if (n == 0)
	{
		RemoveRifleSquadPlan(pSquad);
		return;
	}

	// survey
	CAI_TacticsController* pLeader = NULL;
	CAI_BaseNPC* pEnemyOwner = NULL;
	CBaseEntity* pEnemy = NULL;
	bool bAnySeen = false;
	int nSupport = 0, nManeuver = 0, nSupportSeeing = 0;

	for (int i = 0; i < n; i++)
	{
		CAI_BaseNPC* pNPC = men[i]->m_pOwner;
		const TacticalRole_t role = men[i]->m_Role;

		if (role == TACTICAL_ROLE_OVERWATCH)
		{
			nSupport++;
			if (pNPC->HasCondition(COND_SEE_ENEMY))
				nSupportSeeing++;
		}
		else if (role == TACTICAL_ROLE_ASSAULT || role == TACTICAL_ROLE_BREACHER)
		{
			nManeuver++;
		}
		else if (!pLeader)
		{
			pLeader = men[i];
		}

		if (pNPC->GetState() == NPC_STATE_COMBAT && pNPC->GetEnemy() && pNPC->GetEnemy()->IsAlive())
		{
			if (!pEnemy || men[i] == pLeader)
			{
				pEnemy = pNPC->GetEnemy();
				pEnemyOwner = pNPC;
			}
			if (pNPC->HasCondition(COND_SEE_ENEMY))
				bAnySeen = true;
		}
	}
	if (!pLeader)
		pLeader = men[0];		// no leader role in the squad: the first man is the reference

	if (!pPlan)
	{
		if (!pEnemy)
			return;

		m_Plans.push_back(RifleSquadPlan_t());
		pPlan = &m_Plans.back();
		pPlan->pSquad = pSquad;
		pPlan->nStartStrength = n;
		pPlan->flPhaseStart = now;
	}

	RifleSquadPlan_t& P = *pPlan;
	P.flNextThink = now + 0.4f;
	P.nSupportSeeing = nSupportSeeing;
	P.bHasSupport = (nSupport > 0);

	// where the enemy is
	if (pEnemy)
	{
		P.hEnemy = pEnemy;
		if (bAnySeen)
		{
			P.vecObjective = pEnemy->GetAbsOrigin();
			P.flLastSeenTime = now;
			P.bObjectiveSeen = true;
		}
		else
		{
			P.vecObjective = pEnemyOwner->GetEnemyLKP();
			P.bObjectiveSeen = false;
		}
	}

	// reference man and axis of advance
	const Vector vecRef = pLeader->m_pOwner->GetAbsOrigin();
	P.vecCenter = vecRef;
	Vector vecAxis = P.vecObjective - vecRef;
	vecAxis.z = 0.0f;
	if (VectorNormalize(vecAxis) > 1.0f)
		P.vecDir = vecAxis;

	// bound clock: the buddy who moves swaps every bound (assault bounds are shorter)
	if ((P.phase == RIFLE_PHASE_MANEUVER || P.phase == RIFLE_PHASE_ASSAULT) && now >= P.flNextBound)
	{
		P.iBoundCycle++;
		P.flNextBound = now + ez2_rifle_bound_time.GetFloat() * (P.phase == RIFLE_PHASE_ASSAULT ? 0.7f : 1.0f);
	}

	AssignRifleRoles(P, men, n);

	const RifleSquadPhase_t phaseBefore = P.phase;
	const float flIn = now - P.flPhaseStart;
	const int   nLosses = P.nStartStrength - n;
	const bool  bAceOK = nLosses < MAX(2, (P.nStartStrength + 1) / 2);		// capable of continuing after A.C.E.

	if (!pEnemy)
	{
		// nobody has an enemy any more
		if (P.phase == RIFLE_PHASE_NONE)
		{
			RemoveRifleSquadPlan(pSquad);
			return;
		}

		if (P.phase == RIFLE_PHASE_CONSOLIDATE)
		{
			if (flIn >= ez2_rifle_consolidate_time.GetFloat())
			{
				RemoveRifleSquadPlan(pSquad);		// squad is free again
				return;
			}
		}
		else
		{
			CBaseEntity* pOld = P.hEnemy.Get();
			const bool bDead = !pOld || !pOld->IsAlive();

			if (bDead)
			{
				SetRiflePhase(P, RIFLE_PHASE_CONSOLIDATE);		// objective seized
			}
			else if (P.phase != RIFLE_PHASE_EXPLOIT)
			{
				SetRiflePhase(P, bAceOK ? RIFLE_PHASE_EXPLOIT : RIFLE_PHASE_CONSOLIDATE);	// enemy withdrew: pursue, or consolidate if we can't
			}
			else
			{
				const float flToObj = (vecRef - P.vecObjective).Length2D();
				if (flIn >= ez2_rifle_exploit_time.GetFloat() || flToObj < 4.0f * RIFLE_M2U)
					SetRiflePhase(P, RIFLE_PHASE_CONSOLIDATE);
			}
		}
	}
	else
	{
		const float flFix = ez2_rifle_fix_time.GetFloat();

		switch (P.phase)
		{
		case RIFLE_PHASE_NONE:
			P.nStartStrength = n;
			ChooseManeuver(P, pLeader, nManeuver, nSupport, n);
			// hasty attack if he is visual (chance contact), otherwise take a moment to assemble
			SetRiflePhase(P, bAnySeen ? RIFLE_PHASE_FIX : RIFLE_PHASE_PREPARE);
			break;

		case RIFLE_PHASE_PREPARE:
			if (flIn >= ez2_rifle_assemble_time.GetFloat() || bAnySeen)
				SetRiflePhase(P, RIFLE_PHASE_FIX);
			break;

		case RIFLE_PHASE_FIX:
			// fix him first. With a base of fire we wait until it is actually engaged (or three times as long)
			if (flIn >= flFix && (nSupport == 0 || nSupportSeeing > 0 || flIn >= flFix * 3.0f))
				SetRiflePhase(P, RIFLE_PHASE_MANEUVER);
			break;

		case RIFLE_PHASE_MANEUVER:
			if (P.maneuver == RIFLE_MANEUVER_FLANK)
			{
				// the flanking element is round: go in from the flank
				if (P.nFlankArrived >= MAX(1, (P.nManeuver * 3 + 3) / 4) || flIn >= 7.0f)
					SetRiflePhase(P, RIFLE_PHASE_ASSAULT);
			}
			else
			{
				if (P.nManeuver > 0 && P.flAvgManeuverDist <= ez2_rifle_assault_dist.GetFloat() * RIFLE_M2U)
					SetRiflePhase(P, RIFLE_PHASE_ASSAULT);		// on the assault position
				else if (flIn >= 2.0f && nLosses >= MAX(2, (P.nStartStrength + 1) / 2))
					SetRiflePhase(P, RIFLE_PHASE_FIX);			// stalled
			}
			break;

		case RIFLE_PHASE_ASSAULT:
			if (flIn >= 2.0f && nLosses >= MAX(2, (P.nStartStrength + 1) / 2))
				SetRiflePhase(P, RIFLE_PHASE_FIX);				// no fire superiority: re-fix before trying again
			break;

		case RIFLE_PHASE_EXPLOIT:
			if (bAnySeen)
				SetRiflePhase(P, RIFLE_PHASE_FIX);
			break;

		case RIFLE_PHASE_CONSOLIDATE:
			SetRiflePhase(P, RIFLE_PHASE_FIX);		// counter-attack
			break;
		}

		if (P.phase == RIFLE_PHASE_FIX && phaseBefore != RIFLE_PHASE_FIX && phaseBefore != RIFLE_PHASE_NONE && phaseBefore != RIFLE_PHASE_PREPARE)
			P.nStartStrength = n;		// stall / counter-attack: the new attempt is measured from here
	}

	if (P.phase != phaseBefore)
		AssignRifleRoles(P, men, n);	// formation / roles for the new phase
}

//-----------------------------------------------------------------------------
// CAI_TacticsController
//-----------------------------------------------------------------------------
CAI_TacticsController::CAI_TacticsController()
	: m_pOwner(NULL)
	, m_Role(TACTICAL_ROLE_ASSAULT)
	, m_Doctrine(TACTICS_DOCTRINE_SCORED)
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
	, m_bAtGoal(false)
	, m_bRifleMover(false)
	, m_iRifleIdx(-1)
	, m_iRifleTeam(-1)
	, m_iRifleAllIdx(0)
	, m_iRifleAllCount(1)
	, m_iSectorIdx(-1)
	, m_iRifleRushCycle(-1)
	, m_iAceSerial(0)
	, m_flLastSeenEnemyTime(0.0f)
{
}

CAI_TacticsController::~CAI_TacticsController()
{
	ReleaseActiveClaims();
	g_EZ2TacticsCoordinator.UnregisterController(this);
}

void CAI_TacticsController::Init(CAI_BaseNPC* pOwner, TacticalRole_t role, TacticsDoctrine_t doctrine)
{
	m_pOwner = pOwner;
	m_Role = role;
	m_Doctrine = doctrine;
	m_ActivePosture = TACTIC_NONE;
	m_bMovingToGoal = false;
	m_bCrouchOnArrival = false;
	m_pClaimedHint = NULL;
	m_flNextEvalTime = gpGlobals->curtime + RandomFloat(0.2f, 0.7f);
	m_flPostureHoldUntil = 0.0f;
	m_flGoalStartedTime = 0.0f;
	m_flRecentDamage = 0.0f;
	m_iLastHealth = pOwner ? pOwner->GetHealth() : 0;

	m_bAtGoal = false;
	m_bRifleMover = false;
	m_iRifleIdx = -1;
	m_iRifleTeam = -1;
	m_iRifleAllIdx = 0;
	m_iRifleAllCount = 1;
	m_iSectorIdx = -1;
	m_iRifleRushCycle = -1;
	m_iAceSerial = 0;
	m_flLastSeenEnemyTime = 0.0f;

	g_EZ2TacticsCoordinator.RegisterController(this);
}

TacticsDoctrine_t CAI_TacticsController::GetEffectiveDoctrine() const
{
	const int iOverride = ez2_tactics_doctrine_override.GetInt();
	if (iOverride >= 0 && iOverride < TACTICS_DOCTRINE_COUNT)
		return (TacticsDoctrine_t)iOverride;
	return m_Doctrine;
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

RifleSquadPhase_t CAI_TacticsController::GetRiflePhase()
{
	if (!m_pOwner || !m_pOwner->GetSquad() || GetEffectiveDoctrine() != TACTICS_DOCTRINE_RIFLE_SQUAD)
		return RIFLE_PHASE_NONE;
	RifleSquadPlan_t* pPlan = g_EZ2TacticsCoordinator.FindRifleSquadPlan(m_pOwner->GetSquad());
	return pPlan ? pPlan->phase : RIFLE_PHASE_NONE;
}

bool CAI_TacticsController::IsRifleOperationActive()
{
	const RifleSquadPhase_t ph = GetRiflePhase();
	return ph == RIFLE_PHASE_CONSOLIDATE || ph == RIFLE_PHASE_EXPLOIT;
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
	const bool bRifle = ez2_tactics_enable.GetBool() && GetEffectiveDoctrine() == TACTICS_DOCTRINE_RIFLE_SQUAD;

	if (pEnemy && m_pOwner->HasCondition(COND_SEE_ENEMY))
		m_flLastSeenEnemyTime = now;

	// rifle squad: keep the squad plan ticking (also outside combat, so consolidation / exploitation run)
	if (bRifle && m_pOwner->GetSquad())
		g_EZ2TacticsCoordinator.UpdateRifleSquadPlan(m_pOwner->GetSquad());

	if (!ez2_tactics_enable.GetBool() || m_pOwner->GetState() != NPC_STATE_COMBAT || !pEnemy || !pEnemy->IsAlive())
	{
		if (bRifle && IsRifleOperationActive())
		{
			// consolidating / exploiting out of combat: keep monitoring the move, don't drop the order
			if (m_bMovingToGoal)
			{
				const Vector vecOff = m_pOwner->GetAbsOrigin() - m_vecTacticalGoal;
				const bool bArrived = (vecOff.Length2D() < 64.0f && fabsf(vecOff.z) < 72.0f);
				const bool bTimedOut = (now - m_flGoalStartedTime > 5.5f);

				if (bArrived || bTimedOut || !m_pOwner->IsCurSchedule(SCHED_FORCED_GO_RUN, false))
				{
					m_bMovingToGoal = false;
					m_bAtGoal = bArrived;

					if (bArrived && m_bCrouchOnArrival)
						m_pOwner->DesireCrouch();

					if (bArrived && m_pOwner->IsCurSchedule(SCHED_FORCED_GO_RUN, false))
						m_pOwner->ClearSchedule("Tactical maneuver complete");
				}
			}
			return;
		}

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
			m_bAtGoal = bArrived;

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

//-----------------------------------------------------------------------------
// Entry point: shared checks, then the kind of tactics this NPC uses
//-----------------------------------------------------------------------------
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

	switch (GetEffectiveDoctrine())
	{
	case TACTICS_DOCTRINE_RIFLE_SQUAD:
		return SelectRifleSquadSchedule(pEnemy);

	case TACTICS_DOCTRINE_SCORED:
	default:
		return SelectScoredSchedule(pEnemy);
	}
}

//-----------------------------------------------------------------------------
// Kind 1: SCORED (the original behaviour, logic unchanged)
//-----------------------------------------------------------------------------
int CAI_TacticsController::SelectScoredSchedule(CBaseEntity* pEnemy)
{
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

//=============================================================================
// Kind 2: RIFLE_SQUAD  (USMC B2F2837 Rifle Squad Tactics)
//
//   handout concept                          implemented as
//   ---------------------------------------  ------------------------------------------
//   hasty vs deliberate attack               PREPARE phase only when contact isn't visual
//   METT-TC / form of maneuver               ChooseManeuver: frontal vs fix-and-flank
//   fix and flank / fire and maneuver        support element (IAR) fixes, maneuver element flanks
//   fire and movement, buddy pairs           suppress / assess / move, swapped every bound
//   base unit concept                        base fire team; others guide off it; leader keeps station on it
//   formations (column wedge vee line ech.)  RifleFormationSlot, chosen per phase
//   300 mil rule                             FriendlyInFireArc: nobody fires with a buddy in the arc
//   short rushes to covered positions        FindRifleRushPosition (cover spot, else short open rush)
//   assault through the objective            ASSAULT phase, inside breach distance everyone closes
//   S.A.F.E. consolidation                   CONSOLIDATE: automatic weapons take sectors first, all-round, crouched
//   A.C.E. reports                           WantsAceReport / GetAceReport
//   exploitation: pursuit by fire / continue EXPLOIT phase
//=============================================================================
int CAI_TacticsController::BeginMove(const Vector& vecGoal, TacticalPosture_t posture, float flHold, float flClaim)
{
	const float now = gpGlobals->curtime;

	m_ActivePosture = posture;
	m_vecTacticalGoal = vecGoal;
	m_bMovingToGoal = true;
	m_bAtGoal = false;
	m_flGoalStartedTime = now;
	m_flPostureHoldUntil = now + flHold;
	g_EZ2TacticsCoordinator.ClaimPosition(m_pOwner, vecGoal, posture, flClaim);
	m_pOwner->m_vecLastPosition = vecGoal;
	return SCHED_FORCED_GO_RUN;
}

// The 300 mil rule: 17.8 mils per degree, so 300 mils is ~16.9 degrees either side of the line to the target.
// A friendly closer than the target and inside that angle means: do not fire.
bool CAI_TacticsController::FriendlyInFireArc(CBaseEntity* pEnemy)
{
	CAI_Squad* pSquad = m_pOwner->GetSquad();
	if (!pSquad || !pEnemy)
		return false;

	const Vector vecMe = m_pOwner->WorldSpaceCenter();
	Vector vecToEnemy = pEnemy->WorldSpaceCenter() - vecMe;
	const float flEnemyDist = VectorNormalize(vecToEnemy);
	if (flEnemyDist < 1.0f)
		return false;

	const float flCosLimit = cosf(DEG2RAD(ez2_rifle_fratricide_mils.GetFloat() / 17.8f));

	AISquadIter_t iter;
	for (CAI_BaseNPC* p = pSquad->GetFirstMember(&iter); p; p = pSquad->GetNextMember(&iter))
	{
		if (p == m_pOwner || !p->IsAlive())
			continue;

		Vector vecToFriend = p->WorldSpaceCenter() - vecMe;
		const float flFriendDist = VectorNormalize(vecToFriend);
		if (flFriendDist < 24.0f || flFriendDist > flEnemyDist)
			continue;

		if (vecToFriend.Dot(vecToEnemy) > flCosLimit)
			return true;
	}
	return false;
}

bool CAI_TacticsController::GetRifleFormationPoint(const RifleSquadPlan_t& P, Vector& outPos)
{
	const float S = ez2_rifle_spacing.GetFloat() * RIFLE_M2U;

	float fwd = 0.0f, lat = 0.0f;
	RifleFormationSlot(P.formation, m_iRifleAllIdx, m_iRifleAllCount, S, fwd, lat);

	const Vector vecRight(P.vecDir.y, -P.vecDir.x, 0.0f);
	const Vector vecRaw = P.vecCenter + P.vecDir * fwd + vecRight * lat;
	return RifleClampPoint(m_pOwner, P.vecCenter, vecRaw, outPos);
}

// A short rush to a covered position closer to the objective. No cover: a short rush in the open and go to ground
// ("I'm up - they see me - I'm down"). Rushes are short so the buddy can keep engaging.
bool CAI_TacticsController::FindRifleRushPosition(CBaseEntity* pEnemy, const RifleSquadPlan_t& P, float flLen, Vector& outGoal)
{
	const Vector vecOrigin = m_pOwner->GetAbsOrigin();
	Vector vecDir = P.vecObjective - vecOrigin;
	vecDir.z = 0.0f;
	if (VectorNormalize(vecDir) < 1.0f)
		return false;

	const float flCurDist = vecOrigin.DistTo(P.vecObjective);

	// never rush onto the objective: stop a few metres short, the final assault is a separate step
	const float flMinStop = 3.0f * RIFLE_M2U;
	if (flCurDist - flLen < flMinStop)
		flLen = MAX(0.0f, flCurDist - flMinStop);
	if (flLen < 80.0f)
		return false;

	// 1. cover
	const Vector vecCenter = vecOrigin + vecDir * (flLen * 0.7f);
	std::vector<EZ2_CoverSpot_t> spots;
	FindCoverSpotsAroundOrigin(vecCenter, P.vecObjective, flLen * 0.6f, 8, spots, true);

	for (size_t i = 0; i < spots.size(); ++i)
	{
		if (spots[i].vecPos.DistTo(vecOrigin) > flLen * 1.35f)
			continue;
		if (spots[i].vecPos.DistTo(P.vecObjective) >= flCurDist - 100.0f)
			continue;		// must actually advance
		if (g_EZ2TacticsCoordinator.IsPositionClaimedByOther(m_pOwner, spots[i].vecPos, 110.0f))
			continue;

		if (ValidateReachableGoal(spots[i].vecPos))
		{
			outGoal = spots[i].vecPos;
			m_bCrouchOnArrival = (spots[i].kind == EZ2_COVER_LOW_SHORT);
			return true;
		}
	}

	// 2. open ground, short rush, staggered laterally so the pair doesn't stack
	const Vector vecRight(vecDir.y, -vecDir.x, 0.0f);
	const float flLat = ((m_iRifleIdx & 1) ? 1.0f : -1.0f) * 0.5f * ez2_rifle_spacing.GetFloat() * RIFLE_M2U;

	Vector vecCandidate;
	if (!RifleClampPoint(m_pOwner, vecOrigin, vecOrigin + vecDir * (flLen * 0.8f) + vecRight * flLat, vecCandidate))
		return false;

	if (g_EZ2TacticsCoordinator.IsPositionClaimedByOther(m_pOwner, vecCandidate, 80.0f) || !ValidateReachableGoal(vecCandidate))
		return false;

	outGoal = vecCandidate;
	m_bCrouchOnArrival = true;
	return true;
}

// Flank position on the squad's chosen side. The men spread across ~30 degrees so they don't stack on one point.
bool CAI_TacticsController::FindRifleFlankPosition(CBaseEntity* pEnemy, const RifleSquadPlan_t& P, Vector& outGoal)
{
	const Vector vecEnemyPos = pEnemy->GetAbsOrigin();
	const float flMinAngle = ez2_tactics_flank_min_angle.GetFloat();

	Vector vecToMe = m_pOwner->GetAbsOrigin() - vecEnemyPos;
	vecToMe.z = 0.0f;
	if (VectorNormalize(vecToMe) < 1.0f)
		vecToMe = Vector(1, 0, 0);

	const float flRadius = clamp((m_pOwner->GetAbsOrigin() - vecEnemyPos).Length2D() * 0.7f, 260.0f, 650.0f);
	const float flSpread = 65.0f + 10.0f * (float)(MAX(m_iRifleIdx, 0) % 4);

	for (int s = 0; s < 2; ++s)
	{
		const float flSide = (s == 0 ? 1.0f : -1.0f) * (float)P.iFlankSide;

		Vector vecDir;
		VectorYawRotate(vecToMe, flSide * flSpread, vecDir);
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

	// navmesh pinch / flank hints, then the original arc logic
	return FindFlankPosition(pEnemy, outGoal);
}

int CAI_TacticsController::RifleFireOrHold(bool bCanShoot, bool bBlocked)
{
	if (bBlocked)
		return SCHED_COMBAT_FACE;		// a buddy is in the arc: hold fire

	if (bCanShoot && m_pOwner->OccupyStrategySlotRange(SQUAD_SLOT_ATTACK1, SQUAD_SLOT_ATTACK2))
	{
		const float now = gpGlobals->curtime;
		m_ActivePosture = TACTIC_FIX_BY_FIRE;
		m_bMovingToGoal = false;
		m_flPostureHoldUntil = now + 1.2f;
		g_EZ2TacticsCoordinator.ClaimPosition(m_pOwner, m_pOwner->GetAbsOrigin(), TACTIC_FIX_BY_FIRE, 1.5f);
		return SCHED_RANGE_ATTACK1;
	}

	return SCHED_NONE;
}

// IAR / marksman / sniper: the base of fire. Fixes the enemy, never pushes, falls back if rushed.
int CAI_TacticsController::RifleSupportByFire(RifleSquadPlan_t& P, CBaseEntity* pEnemy, bool bSeen, float flDist, float flSinceSeen, bool bCanShoot, bool bBlocked)
{
	// rushed
	Vector vecGoal;
	if (bSeen && flDist < 6.0f * RIFLE_M2U && FindFallbackCoverPosition(pEnemy, vecGoal))
		return BeginMove(vecGoal, TACTIC_FALLBACK, 4.0f, 5.0f);

	const int iFire = RifleFireOrHold(bCanShoot, bBlocked);
	if (iFire != SCHED_NONE)
		return iFire;

	if (!bSeen)
	{
		// lost the target: keep eyes on his last position (pursuit by fire); if it has been a while, find a new base-of-fire position
		if (flSinceSeen > 8.0f && (P.phase == RIFLE_PHASE_FIX || P.phase == RIFLE_PHASE_MANEUVER))
			return SCHED_ESTABLISH_LINE_OF_FIRE;
		return SCHED_COMBAT_FACE;
	}

	return SCHED_NONE;
}

// Squad leader: keeps station just behind the base unit fire team (base unit concept), fires when he can.
int CAI_TacticsController::RifleLeader(RifleSquadPlan_t& P, CBaseEntity* pEnemy, bool bCanShoot, bool bBlocked)
{
	if ((P.phase == RIFLE_PHASE_FIX || P.phase == RIFLE_PHASE_MANEUVER || P.phase == RIFLE_PHASE_ASSAULT || P.phase == RIFLE_PHASE_EXPLOIT) && P.nManeuver > 0)
	{
		const Vector vecRaw = P.vecBaseTeamPos - P.vecDir * (3.0f * RIFLE_M2U);
		Vector vecGoal;
		if (RifleClampPoint(m_pOwner, P.vecBaseTeamPos, vecRaw, vecGoal) &&
			(vecGoal - m_pOwner->GetAbsOrigin()).Length2D() > 5.0f * RIFLE_M2U &&
			!g_EZ2TacticsCoordinator.IsPositionClaimedByOther(m_pOwner, vecGoal, 80.0f))
		{
			m_bCrouchOnArrival = false;
			return BeginMove(vecGoal, TACTIC_COMMAND, 3.0f, 3.5f);
		}
	}

	return RifleFireOrHold(bCanShoot, bBlocked);
}

// One bound of fire and movement. The "aft" buddy moves to a position he already identified under his buddy's fire;
// the "fore" buddy suppresses. One rush per bound, so the man who just moved waits for the swap.
int CAI_TacticsController::RifleBuddyBound(RifleSquadPlan_t& P, CBaseEntity* pEnemy, bool bCanShoot, bool bBlocked, bool bShort)
{
	if (m_bRifleMover && m_iRifleRushCycle != P.iBoundCycle)
	{
		const float flLen = ez2_rifle_rush_length.GetFloat() * RIFLE_M2U * (bShort ? 0.7f : 1.0f);
		Vector vecGoal;
		if (FindRifleRushPosition(pEnemy, P, flLen, vecGoal))
		{
			m_iRifleRushCycle = P.iBoundCycle;
			return BeginMove(vecGoal, TACTIC_BUDDY_RUSH, 3.0f, 3.5f);
		}
	}

	// "fore" buddy (or nowhere to go): suppress
	return RifleFireOrHold(bCanShoot, bBlocked);
}

// Fire teams / maneuver element
int CAI_TacticsController::RifleManeuverElement(RifleSquadPlan_t& P, CBaseEntity* pEnemy, bool bSeen, float flDist, bool bCanShoot, bool bBlocked)
{
	const bool bBreach = flDist < ez2_rifle_breach_dist.GetFloat() * RIFLE_M2U;
	const float now = gpGlobals->curtime;

	switch (P.phase)
	{
	case RIFLE_PHASE_PREPARE:
	{
		// assembly area: take the column slot behind the leader
		Vector vecSlot;
		if (GetRifleFormationPoint(P, vecSlot) && (vecSlot - m_pOwner->GetAbsOrigin()).Length2D() > 96.0f)
		{
			m_bCrouchOnArrival = false;
			return BeginMove(vecSlot, TACTIC_ASSEMBLE, 3.0f, 4.0f);
		}
		return SCHED_NONE;
	}

	case RIFLE_PHASE_FIX:
	case RIFLE_PHASE_MANEUVER:
		if (P.maneuver == RIFLE_MANEUVER_FLANK)
		{
			// fix and flank: this element goes round while the support element fixes him
			if (m_ActivePosture == TACTIC_FLANK && (m_bAtGoal || m_bMovingToGoal))
				return m_bAtGoal ? RifleFireOrHold(bCanShoot, bBlocked) : SCHED_NONE;

			Vector vecGoal;
			if (FindRifleFlankPosition(pEnemy, P, vecGoal))
				return BeginMove(vecGoal, TACTIC_FLANK, 5.0f, 6.0f);

			// no way round for this man: he fights frontally with the others
		}
		else if (P.phase == RIFLE_PHASE_FIX)
		{
			// frontal: hold the attack position and add to the fire until the squad steps off
			return RifleFireOrHold(bCanShoot, bBlocked);
		}

		// frontal MANEUVER (LD -> assault position), or a flanker with no route
		return RifleBuddyBound(P, pEnemy, bCanShoot, bBlocked, false);

	case RIFLE_PHASE_ASSAULT:
		// assault through the objective: close with and destroy
		if (bBreach && !m_pOwner->IsUnreachable(pEnemy))
		{
			m_ActivePosture = TACTIC_BREACH_PUSH;
			m_bMovingToGoal = false;
			m_flPostureHoldUntil = now + 3.0f;
			g_EZ2TacticsCoordinator.ClaimPosition(m_pOwner, pEnemy->GetAbsOrigin(), TACTIC_BREACH_PUSH, 3.5f);
			return SCHED_CHASE_ENEMY;
		}
		return RifleBuddyBound(P, pEnemy, bCanShoot, bBlocked, true);

	case RIFLE_PHASE_EXPLOIT:
		// continuation of the attack: maintain pressure
		if (!m_pOwner->IsUnreachable(pEnemy))
		{
			m_ActivePosture = TACTIC_EXPLOIT;
			m_bMovingToGoal = false;
			m_flPostureHoldUntil = now + 3.0f;
			g_EZ2TacticsCoordinator.ClaimPosition(m_pOwner, pEnemy->GetAbsOrigin(), TACTIC_EXPLOIT, 3.5f);
			return SCHED_CHASE_ENEMY;
		}
		return RifleFireOrHold(bCanShoot, bBlocked);

	default:
		break;
	}

	return SCHED_NONE;
}

int CAI_TacticsController::SelectRifleSquadSchedule(CBaseEntity* pEnemy)
{
	CAI_Squad* pSquad = m_pOwner->GetSquad();
	if (!pSquad)
		return SelectScoredSchedule(pEnemy);		// a lone man has no squad to run a doctrine with

	g_EZ2TacticsCoordinator.UpdateRifleSquadPlan(pSquad);
	RifleSquadPlan_t* pPlan = g_EZ2TacticsCoordinator.FindRifleSquadPlan(pSquad);
	if (!pPlan || pPlan->phase == RIFLE_PHASE_NONE || pPlan->phase == RIFLE_PHASE_CONSOLIDATE)
		return SCHED_NONE;		// stock combat AI until the plan exists

	RifleSquadPlan_t& P = *pPlan;
	const float now = gpGlobals->curtime;
	const bool  bSeen = m_pOwner->HasCondition(COND_SEE_ENEMY);
	const bool  bCanShoot = bSeen && m_pOwner->HasCondition(COND_CAN_RANGE_ATTACK1);
	const float flDist = (pEnemy->GetAbsOrigin() - m_pOwner->GetAbsOrigin()).Length();
	const float flSinceSeen = now - m_flLastSeenEnemyTime;

	// the 300 mil rule is checked every call (cheap), not only on the evaluation tick
	const bool bBlocked = bCanShoot && FriendlyInFireArc(pEnemy);

	// keep running to the current destination
	if (m_bMovingToGoal && now < m_flPostureHoldUntil)
		return SCHED_NONE;

	if (now < m_flNextEvalTime)
		return bBlocked ? SCHED_COMBAT_FACE : SCHED_NONE;

	m_flNextEvalTime = now + RandomFloat(0.4f, 0.7f);

	// badly hurt or out of ammo with the enemy close: drop back to cover (any role)
	if (ScoreFallback(pEnemy, flDist, bSeen) > 0.6f && m_Role != TACTICAL_ROLE_OVERWATCH)
	{
		Vector vecGoal;
		if (FindFallbackCoverPosition(pEnemy, vecGoal))
			return BeginMove(vecGoal, TACTIC_FALLBACK, 4.0f, 5.0f);
	}

	switch (m_Role)
	{
	case TACTICAL_ROLE_OVERWATCH:
		return RifleSupportByFire(P, pEnemy, bSeen, flDist, flSinceSeen, bCanShoot, bBlocked);

	case TACTICAL_ROLE_SUPPORT:
		return RifleLeader(P, pEnemy, bCanShoot, bBlocked);

	default:
		return RifleManeuverElement(P, pEnemy, bSeen, flDist, bCanShoot, bBlocked);
	}
}

//-----------------------------------------------------------------------------
// Rifle squad outside of combat: consolidation (S.A.F.E.) and exploitation.
// Call from SelectSchedule() before patrol / idle. Returns SCHED_NONE if not applicable.
//-----------------------------------------------------------------------------
int CAI_TacticsController::SelectPostCombatSchedule()
{
	if (!ez2_tactics_enable.GetBool() || !m_pOwner || !m_pOwner->IsAlive() || GetEffectiveDoctrine() != TACTICS_DOCTRINE_RIFLE_SQUAD)
		return SCHED_NONE;

	if (m_pOwner->IsInAScript() || m_pOwner->IsOnFire() || m_pOwner->GetState() == NPC_STATE_COMBAT)
		return SCHED_NONE;

	CAI_Squad* pSquad = m_pOwner->GetSquad();
	if (!pSquad)
		return SCHED_NONE;

	RifleSquadPlan_t* pPlan = g_EZ2TacticsCoordinator.FindRifleSquadPlan(pSquad);
	if (!pPlan)
		return SCHED_NONE;

	RifleSquadPlan_t& P = *pPlan;
	const float now = gpGlobals->curtime;

	if (m_bMovingToGoal && now < m_flPostureHoldUntil)
		return SCHED_NONE;

	if (P.phase == RIFLE_PHASE_EXPLOIT)
	{
		if (m_Role == TACTICAL_ROLE_OVERWATCH)
		{
			// pursuit by fire: keep covering where he was last seen
			m_pOwner->AddFacingTarget(P.vecObjective + Vector(0, 0, 40), 1.0f, 1.0f, 0.1f);
			return SCHED_NONE;
		}

		// continuation of the attack: everyone else moves up to his last known position
		Vector vecGoal;
		if ((P.vecObjective - m_pOwner->GetAbsOrigin()).Length2D() > 4.0f * RIFLE_M2U &&
			RifleClampPoint(m_pOwner, m_pOwner->GetAbsOrigin(), P.vecObjective, vecGoal) &&
			ValidateReachableGoal(vecGoal))
		{
			m_bCrouchOnArrival = false;
			return BeginMove(vecGoal, TACTIC_EXPLOIT, 4.0f, 5.0f);
		}
		return SCHED_NONE;
	}

	if (P.phase != RIFLE_PHASE_CONSOLIDATE)
		return SCHED_NONE;

	// S.A.F.E. - Security: all-round, every man his own sector, automatic weapons emplaced first
	if (m_iSectorIdx < 0)
		return SCHED_NONE;		// the leader stays at the centre of the circle

	const float S = ez2_rifle_spacing.GetFloat() * RIFLE_M2U;
	const int   nS = MAX(1, P.nSectors);
	const float flRadius = MAX(S * 1.5f, S * (float)nS / 6.2831853f);
	const float flBaseYaw = RAD2DEG(atan2f(P.vecDir.y, P.vecDir.x));
	const float flAng = DEG2RAD(flBaseYaw + 360.0f * ((float)m_iSectorIdx + 0.5f) / (float)nS);
	const Vector vecOut(cosf(flAng), sinf(flAng), 0.0f);

	Vector vecSlot;
	if (!RifleClampPoint(m_pOwner, P.vecCenter, P.vecCenter + vecOut * flRadius, vecSlot))
		vecSlot = P.vecCenter;

	if ((vecSlot - m_pOwner->GetAbsOrigin()).Length2D() > 96.0f)
	{
		m_bCrouchOnArrival = true;		// Entrench: get low once in position
		return BeginMove(vecSlot, TACTIC_CONSOLIDATE, 4.0f, 5.0f);
	}

	// in position: Fields of fire - face the sector, stay low
	m_ActivePosture = TACTIC_CONSOLIDATE;
	m_pOwner->DesireCrouch();
	m_pOwner->AddFacingTarget(vecSlot + vecOut * 600.0f + Vector(0, 0, 40), 1.0f, 1.0f, 0.1f);
	return SCHED_ALERT_STAND;
}

// A.C.E. (Ammo, Casualties, Equipment): each man reports once per consolidation, staggered.
bool CAI_TacticsController::WantsAceReport()
{
	if (GetRiflePhase() != RIFLE_PHASE_CONSOLIDATE)
		return false;

	RifleSquadPlan_t* pPlan = g_EZ2TacticsCoordinator.FindRifleSquadPlan(m_pOwner->GetSquad());
	if (!pPlan || m_iAceSerial == pPlan->iConsolidateSerial)
		return false;

	if (gpGlobals->curtime - pPlan->flPhaseStart < 3.0f + 0.9f * (float)m_iRifleAllIdx)
		return false;

	m_iAceSerial = pPlan->iConsolidateSerial;
	return true;
}

void CAI_TacticsController::GetAceReport(int& nAmmoPct, int& nCasualties)
{
	nAmmoPct = 100;
	nCasualties = 0;

	CBaseCombatWeapon* pWeapon = m_pOwner ? m_pOwner->GetActiveWeapon() : NULL;
	if (pWeapon && pWeapon->UsesClipsForAmmo1() && pWeapon->GetMaxClip1() > 0)
		nAmmoPct = (int)(100.0f * (float)pWeapon->Clip1() / (float)pWeapon->GetMaxClip1());

	if (m_pOwner && m_pOwner->GetSquad())
	{
		RifleSquadPlan_t* pPlan = g_EZ2TacticsCoordinator.FindRifleSquadPlan(m_pOwner->GetSquad());
		if (pPlan)
		{
			CAI_TacticsController* men[RIFLE_MAX_MEMBERS];
			const int n = g_EZ2TacticsCoordinator.CollectRifleMembers(m_pOwner->GetSquad(), men, RIFLE_MAX_MEMBERS);
			nCasualties = MAX(0, pPlan->nStartStrength - n);
		}
	}
}

//-----------------------------------------------------------------------------
// Debug
//-----------------------------------------------------------------------------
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
	case TACTIC_FIX_BY_FIRE:      pszPosture = "FIX";      r = 255; g = 80;  b = 80;  break;
	case TACTIC_BUDDY_RUSH:       pszPosture = "RUSH";     r = 0;   g = 200; b = 255; break;
	case TACTIC_ASSEMBLE:         pszPosture = "ASSEMBLE"; r = 180; g = 180; b = 255; break;
	case TACTIC_COMMAND:          pszPosture = "COMMAND";  r = 255; g = 255; b = 255; break;
	case TACTIC_CONSOLIDATE:      pszPosture = "SAFE";     r = 80;  g = 255; b = 80;  break;
	case TACTIC_EXPLOIT:          pszPosture = "EXPLOIT";  r = 255; g = 120; b = 255; break;
	default: break;
	}

	NDebugOverlay::Text(m_pOwner->EyePosition() + Vector(0, 0, 16), pszPosture, false, 0.1f);

	if (GetEffectiveDoctrine() == TACTICS_DOCTRINE_RIFLE_SQUAD && m_pOwner->GetSquad())
	{
		RifleSquadPlan_t* pPlan = g_EZ2TacticsCoordinator.FindRifleSquadPlan(m_pOwner->GetSquad());
		if (pPlan)
		{
			char sz[96];
			Q_snprintf(sz, sizeof(sz), "%s %s T%d%s", s_pszRiflePhaseNames[clamp((int)pPlan->phase, 0, 6)],
				pPlan->maneuver == RIFLE_MANEUVER_FLANK ? "flank" : "frontal", m_iRifleTeam,
				(m_iRifleTeam >= 0 && m_iRifleTeam == pPlan->iBaseTeam) ? " BASE" : "");
			NDebugOverlay::Text(m_pOwner->EyePosition() + Vector(0, 0, 28), sz, false, 0.1f);
			NDebugOverlay::Cross3D(pPlan->vecObjective, 12, 255, 0, 0, true, 0.1f);
		}
	}

	if (m_bMovingToGoal)
	{
		NDebugOverlay::Line(m_pOwner->GetAbsOrigin() + Vector(0, 0, 24), m_vecTacticalGoal + Vector(0, 0, 24), r, g, b, true, 0.1f);
		NDebugOverlay::Box(m_vecTacticalGoal, Vector(-14, -14, 0), Vector(14, 14, 36), r, g, b, 64, 0.1f);
	}
	else if (m_ActivePosture == TACTIC_SUPPRESS_AND_HOLD || m_ActivePosture == TACTIC_FIX_BY_FIRE)
	{
		NDebugOverlay::Line(m_pOwner->EyePosition(), pEnemy->WorldSpaceCenter(), 255, 50, 50, true, 0.1f);
	}
}