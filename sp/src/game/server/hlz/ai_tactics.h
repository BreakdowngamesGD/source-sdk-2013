//=============================================================================//
// Purpose: Modular Humanoid NPC Tactics Controller & Squad Coordinator.
//          Works with standard Source schedules (no RunTask override needed).
//=============================================================================//

#ifndef AI_TACTICS_H
#define AI_TACTICS_H

#if defined( _WIN32 )
#pragma once
#endif

#include "mathlib/vector.h"
#include "ehandle.h"
#include <vector>

class CAI_BaseNPC;
class CAI_Squad;
class CBaseEntity;
struct Task_t;
struct EZ2_NavHint_t;

enum TacticalRole_t
{
	TACTICAL_ROLE_ASSAULT = 0,	// Riflemen / Grunts: flank, bound cover-to-cover, push
	TACTICAL_ROLE_BREACHER,		// Shotgunners / Wallhammers: close distance aggressively via cover
	TACTICAL_ROLE_SUPPORT,		// Leaders / Medics / RTO: hold favorable cover, avoid reckless rushes
	TACTICAL_ROLE_OVERWATCH		// Snipers / Marksmen / Autorifle: hold vantage/range, fallback if rushed
};

enum TacticalPosture_t
{
	TACTIC_NONE = 0,
	TACTIC_FLANK,
	TACTIC_BOUNDING_ADVANCE,
	TACTIC_FALLBACK,
	TACTIC_SUPPRESS_AND_HOLD,
	TACTIC_BREACH_PUSH
};

//-----------------------------------------------------------------------------
// Squad-level coordinator: prevents bunching on the same cover/flank point
// and balances flankers vs. suppressors.
//-----------------------------------------------------------------------------
class CEZ2_TacticsSquadCoordinator
{
public:
	struct TacticalClaim_t
	{
		EHANDLE hClaimant;
		Vector vecPos;
		TacticalPosture_t posture;
		float flExpireTime;
	};

	void ClaimPosition(CBaseEntity* pClaimant, const Vector& vecPos, TacticalPosture_t posture, float flDuration = 6.0f);
	void ReleaseClaim(CBaseEntity* pClaimant);
	bool IsPositionClaimedByOther(CBaseEntity* pClaimant, const Vector& vecPos, float flMinSpacing = 128.0f);
	void CountSquadPostures(CAI_Squad* pSquad, CAI_BaseNPC* pExclude, int& outFlankers, int& outSuppressors);

private:
	void PruneExpired();
	std::vector<TacticalClaim_t> m_Claims;
};

extern CEZ2_TacticsSquadCoordinator g_EZ2TacticsCoordinator;

//-----------------------------------------------------------------------------
// Per-NPC pluggable tactics controller.
// Call Init() in Spawn(), Update() in PrescheduleThink(),
// SelectTacticalSchedule() in SelectCombatSchedule()/SelectSchedule(),
// StartTacticalTask() in StartTask(), and OnKilled() in Event_Killed/UpdateOnRemove.
//-----------------------------------------------------------------------------
class CAI_TacticsController
{
public:
	CAI_TacticsController();
	~CAI_TacticsController();

	void Init(CAI_BaseNPC* pOwner, TacticalRole_t role = TACTICAL_ROLE_ASSAULT);
	void SetRole(TacticalRole_t role) { m_Role = role; }
	TacticalRole_t GetRole() const { return m_Role; }

	void Update();
	int  SelectTacticalSchedule();
	bool StartTacticalTask(const Task_t* pTask);

	// Optional no-op stub; RunTask is NOT required on any NPC using CAI_TacticsController.
	inline bool RunTacticalTask(const Task_t* /*pTask*/) { return false; }

	void OnKilled();

	TacticalPosture_t GetActivePosture() const { return m_ActivePosture; }
	const Vector& GetTacticalGoal() const { return m_vecTacticalGoal; }

private:
	void ReleaseActiveClaims();
	void DrawDebugOverlays(CBaseEntity* pEnemy);

	float ScoreFlank(CBaseEntity* pEnemy, float flDist, bool bSeen, int nFlankers, int nSuppressors) const;
	float ScoreBoundingAdvance(CBaseEntity* pEnemy, float flDist, bool bSeen) const;
	float ScoreFallback(CBaseEntity* pEnemy, float flDist, bool bSeen) const;
	float ScoreSuppress(CBaseEntity* pEnemy, float flDist, bool bSeen, int nSuppressors) const;
	float ScoreBreachPush(CBaseEntity* pEnemy, float flDist, bool bSeen) const;

	bool FindFlankPosition(CBaseEntity* pEnemy, Vector& outGoal);
	bool FindAdvanceCoverPosition(CBaseEntity* pEnemy, Vector& outGoal);
	bool FindFallbackCoverPosition(CBaseEntity* pEnemy, Vector& outGoal);
	bool ValidateReachableGoal(const Vector& vecGoal) const;

	CAI_BaseNPC* m_pOwner;
	TacticalRole_t m_Role;
	TacticalPosture_t m_ActivePosture;

	Vector m_vecTacticalGoal;
	bool m_bMovingToGoal;
	bool m_bCrouchOnArrival;
	EZ2_NavHint_t* m_pClaimedHint;

	float m_flNextEvalTime;
	float m_flPostureHoldUntil;
	float m_flGoalStartedTime;
	float m_flRecentDamage;
	int m_iLastHealth;
};

#endif // AI_TACTICS_H