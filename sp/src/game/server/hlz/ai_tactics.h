//=============================================================================//
// Purpose: Modular Humanoid NPC Tactics Controller & Squad Coordinator.
//          Works with standard Source schedules (no RunTask override needed).
//
//          Tactics come in more than one KIND ("doctrine"). Each controller is
//          given one in Init() and it can be overridden globally with the
//          convar ez2_tactics_doctrine_override (-1 = use what the NPC asked for).
//
//            TACTICS_DOCTRINE_SCORED       the original utility-scored behaviour
//                                          (flank / bound / fallback / suppress / breach)
//            TACTICS_DOCTRINE_RIFLE_SQUAD  USMC "Rifle Squad Tactics" (B2F2837):
//                                          preparation -> conduct -> consolidation /
//                                          exploitation, fix-and-flank or frontal
//                                          attack, base-unit fire teams, buddy pairs
//                                          (suppress / assess / move), 300-mil rule,
//                                          squad formations, S.A.F.E. + A.C.E.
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
class CAI_TacticsController;
struct Task_t;
struct EZ2_NavHint_t;

#define RIFLE_MAX_MEMBERS	16
#define RIFLE_MAX_TEAMS		4		// fire teams of up to 4 men

//-----------------------------------------------------------------------------
// Which kind of tactics a controller runs
//-----------------------------------------------------------------------------
enum TacticsDoctrine_t
{
	TACTICS_DOCTRINE_SCORED = 0,		// original behaviour
	TACTICS_DOCTRINE_RIFLE_SQUAD,		// USMC rifle squad attack doctrine

	TACTICS_DOCTRINE_COUNT
};

const char* TacticsDoctrineName(TacticsDoctrine_t d);
TacticsDoctrine_t	TacticsDoctrineFromString(const char* psz);	// "scored", "rifle_squad" / "rifle" / "usmc", or a number

enum TacticalRole_t
{
	TACTICAL_ROLE_ASSAULT = 0,	// Riflemen / Grunts: flank, bound cover-to-cover, push   (rifle squad: maneuver element / fire teams)
	TACTICAL_ROLE_BREACHER,		// Shotgunners / Wallhammers: close distance aggressively  (rifle squad: maneuver element / assault point)
	TACTICAL_ROLE_SUPPORT,		// Leaders / Medics / RTO: hold favorable cover            (rifle squad: squad leader, stays with base unit)
	TACTICAL_ROLE_OVERWATCH		// Snipers / Marksmen / Autorifle: hold vantage/range      (rifle squad: IAR / support-by-fire element)
};

enum TacticalPosture_t
{
	TACTIC_NONE = 0,
	TACTIC_FLANK,
	TACTIC_BOUNDING_ADVANCE,
	TACTIC_FALLBACK,
	TACTIC_SUPPRESS_AND_HOLD,
	TACTIC_BREACH_PUSH,

	// rifle squad doctrine
	TACTIC_FIX_BY_FIRE,			// support by fire / "fore" buddy suppressing
	TACTIC_BUDDY_RUSH,			// "aft" buddy moving under cover of his partner
	TACTIC_ASSEMBLE,			// assembly area / attack position, taking formation slot
	TACTIC_COMMAND,				// squad leader keeping station on the base unit
	TACTIC_CONSOLIDATE,			// S.A.F.E. sector of the all-round defence
	TACTIC_EXPLOIT				// continuation of the attack / pursuit
};

//-----------------------------------------------------------------------------
// Rifle squad doctrine
//-----------------------------------------------------------------------------
enum RifleSquadPhase_t
{
	RIFLE_PHASE_NONE = 0,
	RIFLE_PHASE_PREPARE,		// Preparation: assemble, form up in column, METT-TC picks the form of maneuver
	RIFLE_PHASE_FIX,			// Support-by-fire fixes the enemy; maneuver element takes attack position / moves to the flank
	RIFLE_PHASE_MANEUVER,		// Conduct, LD -> assault position: fire teams bound off the base unit (or hold at the flank)
	RIFLE_PHASE_ASSAULT,		// Conduct, assault position -> objective: buddy rushes, then everyone goes through
	RIFLE_PHASE_CONSOLIDATE,	// S.A.F.E. (Security, Automatic weapons, Fields of fire, Entrench) then A.C.E. reports
	RIFLE_PHASE_EXPLOIT			// Pursuit by fire / continuation of the attack
};

enum RifleManeuver_t
{
	RIFLE_MANEUVER_FRONTAL = 0,	// overwhelming odds / nothing to fix with
	RIFLE_MANEUVER_FLANK		// fix and flank
};

enum RifleFormation_t
{
	RIFLE_FORM_COLUMN = 0,
	RIFLE_FORM_WEDGE,
	RIFLE_FORM_VEE,
	RIFLE_FORM_LINE,
	RIFLE_FORM_ECHELON_LEFT,
	RIFLE_FORM_ECHELON_RIGHT,
	RIFLE_FORM_CIRCLE			// all-round security at the halt
};

// One plan per squad, run by whichever squad member thinks first (see UpdateRifleSquadPlan).
struct RifleSquadPlan_t
{
	RifleSquadPlan_t()
	{
		pSquad = NULL;
		phase = RIFLE_PHASE_NONE;
		maneuver = RIFLE_MANEUVER_FRONTAL;
		formation = RIFLE_FORM_COLUMN;
		iFlankSide = 1;
		bHasSupport = false;
		bObjectiveSeen = false;
		nStartStrength = 0;
		nManeuver = 0;
		nTeams = 1;
		iBaseTeam = 0;
		iBoundCycle = 0;
		iConsolidateSerial = 0;
		nSectors = 0;
		nFlankArrived = 0;
		nSupportSeeing = 0;
		flNextThink = 0.0f;
		flPhaseStart = 0.0f;
		flNextBound = 0.0f;
		flLastSeenTime = 0.0f;
		flBaseTeamDist = 0.0f;
		flAvgManeuverDist = 0.0f;
		vecObjective = vec3_origin;
		vecCenter = vec3_origin;
		vecDir = Vector(1, 0, 0);
		vecBaseTeamPos = vec3_origin;
	}

	CAI_Squad* pSquad;
	RifleSquadPhase_t	phase;
	RifleManeuver_t		maneuver;
	RifleFormation_t	formation;
	int					iFlankSide;			// +1 / -1
	bool				bHasSupport;
	bool				bObjectiveSeen;
	int					nStartStrength;		// squad strength when the attack began (for A.C.E. / stall checks)
	int					nManeuver;			// men in the maneuver element
	int					nTeams;				// fire teams in the maneuver element
	int					iBaseTeam;			// the base unit fire team
	int					iBoundCycle;		// flips which buddy of each pair moves
	int					iConsolidateSerial;	// bumps on every consolidation (A.C.E. reports once per serial)
	int					nSectors;
	int					nFlankArrived;
	int					nSupportSeeing;
	float				flNextThink;
	float				flPhaseStart;
	float				flNextBound;
	float				flLastSeenTime;
	float				flBaseTeamDist;		// base unit's average distance to the objective
	float				flAvgManeuverDist;
	Vector				vecObjective;		// seen position, or last known position
	Vector				vecCenter;			// squad leader (reference man)
	Vector				vecDir;				// reference man -> objective (flat, normalised)
	Vector				vecBaseTeamPos;
	EHANDLE				hEnemy;
};

//-----------------------------------------------------------------------------
// Squad-level coordinator: prevents bunching on the same cover/flank point
// and balances flankers vs. suppressors. Also owns the rifle squad plans.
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

	// --- rifle squad doctrine ---
	void RegisterController(CAI_TacticsController* pCtrl);
	void UnregisterController(CAI_TacticsController* pCtrl);
	int  CollectRifleMembers(CAI_Squad* pSquad, CAI_TacticsController** pOut, int nMax);

	RifleSquadPlan_t* FindRifleSquadPlan(CAI_Squad* pSquad);
	void UpdateRifleSquadPlan(CAI_Squad* pSquad);	// cheap: throttled, safe for every member to call

private:
	void PruneExpired();

	void RemoveRifleSquadPlan(CAI_Squad* pSquad);
	void SetRiflePhase(RifleSquadPlan_t& P, RifleSquadPhase_t phase);
	void ChooseManeuver(RifleSquadPlan_t& P, CAI_TacticsController* pLeader, int nManeuver, int nSupport, int n);
	void AssignRifleRoles(RifleSquadPlan_t& P, CAI_TacticsController** men, int n);

	std::vector<TacticalClaim_t> m_Claims;
	std::vector<CAI_TacticsController*> m_Controllers;
	std::vector<RifleSquadPlan_t> m_Plans;
};

extern CEZ2_TacticsSquadCoordinator g_EZ2TacticsCoordinator;

//-----------------------------------------------------------------------------
// Per-NPC pluggable tactics controller.
// Call Init() in Spawn(), Update() in PrescheduleThink(),
// SelectTacticalSchedule() in SelectCombatSchedule()/SelectSchedule(),
// StartTacticalTask() in StartTask(), and OnKilled() in Event_Killed/UpdateOnRemove.
//
// Rifle squad doctrine extras (optional hooks):
//   SelectPostCombatSchedule()  call from SelectSchedule() when NOT in combat (consolidation / exploitation)
//   IsRifleOperationActive()    veto patrol / chatter while true
//   WantsAceReport()/GetAceReport()  A.C.E. voice lines during consolidation
//-----------------------------------------------------------------------------
class CAI_TacticsController
{
public:
	CAI_TacticsController();
	~CAI_TacticsController();

	void Init(CAI_BaseNPC* pOwner, TacticalRole_t role = TACTICAL_ROLE_ASSAULT, TacticsDoctrine_t doctrine = TACTICS_DOCTRINE_SCORED);
	void SetRole(TacticalRole_t role) { m_Role = role; }
	TacticalRole_t GetRole() const { return m_Role; }

	void SetDoctrine(TacticsDoctrine_t doctrine) { m_Doctrine = doctrine; }
	TacticsDoctrine_t GetDoctrine() const { return m_Doctrine; }
	TacticsDoctrine_t GetEffectiveDoctrine() const;		// honours ez2_tactics_doctrine_override

	void Update();
	int  SelectTacticalSchedule();
	bool StartTacticalTask(const Task_t* pTask);

	// Optional no-op stub; RunTask is NOT required on any NPC using CAI_TacticsController.
	inline bool RunTacticalTask(const Task_t* /*pTask*/) { return false; }

	void OnKilled();

	TacticalPosture_t GetActivePosture() const { return m_ActivePosture; }
	const Vector& GetTacticalGoal() const { return m_vecTacticalGoal; }

	// ---- rifle squad doctrine, outside of combat ----
	// Consolidation (S.A.F.E. all-round security) and exploitation (continue the attack).
	// Returns SCHED_NONE when not applicable.
	int  SelectPostCombatSchedule();
	bool IsRifleOperationActive();									// consolidating or exploiting
	bool WantsAceReport();											// true once per consolidation, staggered per man
	void GetAceReport(int& nAmmoPct, int& nCasualties);				// Ammo %, Casualties (A.C.E.; equipment is up to you)
	RifleSquadPhase_t GetRiflePhase();

private:
	friend class CEZ2_TacticsSquadCoordinator;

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

	// --- kinds of tactics ---
	int  SelectScoredSchedule(CBaseEntity* pEnemy);			// the original behaviour, unchanged
	int  SelectRifleSquadSchedule(CBaseEntity* pEnemy);		// USMC rifle squad

	// --- rifle squad doctrine ---
	int  BeginMove(const Vector& vecGoal, TacticalPosture_t posture, float flHold, float flClaim);
	int  RifleFireOrHold(bool bCanShoot, bool bBlocked);
	int  RifleSupportByFire(RifleSquadPlan_t& P, CBaseEntity* pEnemy, bool bSeen, float flDist, float flSinceSeen, bool bCanShoot, bool bBlocked);
	int  RifleLeader(RifleSquadPlan_t& P, CBaseEntity* pEnemy, bool bCanShoot, bool bBlocked);
	int  RifleManeuverElement(RifleSquadPlan_t& P, CBaseEntity* pEnemy, bool bSeen, float flDist, bool bCanShoot, bool bBlocked);
	int  RifleBuddyBound(RifleSquadPlan_t& P, CBaseEntity* pEnemy, bool bCanShoot, bool bBlocked, bool bShort);

	bool FriendlyInFireArc(CBaseEntity* pEnemy);			// the 300 mil rule
	bool GetRifleFormationPoint(const RifleSquadPlan_t& P, Vector& outPos);
	bool FindRifleRushPosition(CBaseEntity* pEnemy, const RifleSquadPlan_t& P, float flLen, Vector& outGoal);
	bool FindRifleFlankPosition(CBaseEntity* pEnemy, const RifleSquadPlan_t& P, Vector& outGoal);

	CAI_BaseNPC* m_pOwner;
	TacticalRole_t m_Role;
	TacticsDoctrine_t m_Doctrine;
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

	// rifle squad state (written by the coordinator each plan tick)
	bool  m_bAtGoal;			// reached the last BeginMove goal
	bool  m_bRifleMover;		// "aft" buddy: this man moves this bound
	int   m_iRifleIdx;			// index in the maneuver element (-1 = not in it)
	int   m_iRifleTeam;			// fire team
	int   m_iRifleAllIdx;		// index among all rifle-doctrine squadmates (formation slot)
	int   m_iRifleAllCount;
	int   m_iSectorIdx;			// S.A.F.E. sector (-1 = none)
	int   m_iRifleRushCycle;	// bound cycle of this man's last rush (one rush per bound)
	int   m_iAceSerial;
	float m_flLastSeenEnemyTime;
};

#endif // AI_TACTICS_H