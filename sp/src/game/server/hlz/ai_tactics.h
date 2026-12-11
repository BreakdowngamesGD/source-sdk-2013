//=============================================================================//
// Purpose: Asymmetric Tactical AI Controller & Squad Coordinator (Navmesh-Only)
//
// Implements six distinct tactical doctrines using Detour / g_EZ2NavMeshManager
// spatial reasoning (zero legacy CAI_Network / CAI_Hint dependencies):
//   1. TACTICS_DOCTRINE_SOLDAT            - Post-War Military Remnants (+T-72, Cover, High-Low Kneel & Civilian Escort)
//   2. TACTICS_DOCTRINE_REBEL             - Organized Lambda Resistance (group03+ & Melee Ambushers)
//   3. TACTICS_DOCTRINE_REFUGEE           - Armed Refugees & Rioters (group01/group02)
//   4. TACTICS_DOCTRINE_COMBINE_OVERWATCH - Combine Overwatch (npc_combine_s)
//   5. TACTICS_DOCTRINE_IRG               - IRG Guerrilla Fighters (npc_irg: Ambush, Diversion & Flank-Fade)
//   6. TACTICS_DOCTRINE_USMC              - US Fireteam (npc_us_soldier: Base-of-Fire Suppression & Bounding)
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
class CBaseCombatWeapon;
class CTakeDamageInfo;
class CAI_TacticsController;
struct Task_t;

//-----------------------------------------------------------------------------
// Hammer Spawnflag: When set, NPCs bypass all custom ai_tactics doctrines
// and execute standard vanilla Valve / EZ2 AI.
//-----------------------------------------------------------------------------
#ifndef SF_NPC_USE_VANILLA_TACTICS
#define SF_NPC_USE_VANILLA_TACTICS ( 1 << 26 )
#endif

#define TACTICS_MAX_SQUAD_MEMBERS 24

//-----------------------------------------------------------------------------
// Active Tactical Doctrines
//-----------------------------------------------------------------------------
enum TacticsDoctrine_t
{
	TACTICS_DOCTRINE_NONE = 0,
	TACTICS_DOCTRINE_SOLDAT,
	TACTICS_DOCTRINE_REBEL,
	TACTICS_DOCTRINE_REFUGEE,
	TACTICS_DOCTRINE_COMBINE_OVERWATCH,
	TACTICS_DOCTRINE_IRG,
	TACTICS_DOCTRINE_USMC,

	TACTICS_DOCTRINE_COUNT
};

//-----------------------------------------------------------------------------
// Tactical Sub-Roles
//-----------------------------------------------------------------------------
enum TacticalRole_t
{
	TACTICAL_ROLE_ASSAULT = 0,
	TACTICAL_ROLE_BREACHER,
	TACTICAL_ROLE_SUPPORT,
	TACTICAL_ROLE_OVERWATCH
};

//-----------------------------------------------------------------------------
// Diagnostic / Coordinator Postures
//-----------------------------------------------------------------------------
enum TacticalPosture_t
{
	TACTIC_NONE = 0,

	// Soldat Remnants
	TACTIC_HOLD_COVER,
	TACTIC_HOLD_ANGLE,
	TACTIC_RELOCATE,
	TACTIC_CONCEALED,
	TACTIC_BOUNDING_FALLBACK,
	TACTIC_ARMOR_SUPPORT,
	TACTIC_ESCORT_CIVILIAN,

	// Lambda Resistance Rebels
	TACTIC_FLANK,
	TACTIC_FIX_BY_FIRE,
	TACTIC_GUERRILLA_FADE,
	TACTIC_SURGE,
	TACTIC_MELEE_AMBUSH_WAIT,
	TACTIC_MELEE_AMBUSH_STRIKE,

	// Armed Refugees / Rioters
	TACTIC_PANIC_SPRAY,
	TACTIC_ROUT,
	TACTIC_MELEE_RIOT_RUSH,

	// Combine Overwatch
	TACTIC_OVERWATCH_BOUND,
	TACTIC_OVERWATCH_SUPPRESS,
	TACTIC_OVERWATCH_BREACH,
	TACTIC_OVERWATCH_FLUSH,
	TACTIC_OVERWATCH_PIN,

	// IRG Guerrilla Fighters
	TACTIC_IRG_AMBUSH_HOLD,
	TACTIC_IRG_DIVERSION,
	TACTIC_IRG_FLANK,
	TACTIC_IRG_REPOSITION,

	// USMC Fireteam
	TACTIC_USMC_BASE_OF_FIRE,
	TACTIC_USMC_BOUND,
	TACTIC_USMC_FLANK,
	TACTIC_USMC_SUPPRESSED
};

//-----------------------------------------------------------------------------
// Generic Tactical Actions (mapped to NPC-class-specific schedules)
//-----------------------------------------------------------------------------
enum TacticalAction_t
{
	TACTIC_ACT_NONE = 0,
	TACTIC_ACT_MOVE_RUN,
	TACTIC_ACT_MOVE_AIM,
	TACTIC_ACT_WALK_AIM,
	TACTIC_ACT_FALLBACK,
	TACTIC_ACT_HOLD_LKP,
	TACTIC_ACT_FIRE_BURST,
	TACTIC_ACT_HIDE_CROUCH,
	TACTIC_ACT_RELOAD_COVER,
	TACTIC_ACT_FLUSH_ALTFIRE,
	TACTIC_ACT_FLUSH_GRENADE,
	TACTIC_ACT_CHASE,
	TACTIC_ACT_MELEE_AMBUSH_WAIT,
	TACTIC_ACT_MELEE_STRIKE,
	TACTIC_ACT_ROUT,
	TACTIC_ACT_AMBUSH_HOLD,
	TACTIC_ACT_FLANK_STEALTH,
	TACTIC_ACT_FADE_REPOSITION
};

//-----------------------------------------------------------------------------
// Combine Overwatch Squad Telemetry Network
//-----------------------------------------------------------------------------
struct CombineSquadNetwork_t
{
	CombineSquadNetwork_t()
	{
		pSquad = NULL;
		vecSharedTargetPos = vec3_origin;
		vecSharedTargetVel = vec3_origin;
		flLastVisualTime = 0.0f;
		flTargetCoverDuration = 0.0f;
		flNextTelemetryTick = 0.0f;
		flNextFlushTime = 0.0f;
		bAnyVisual = false;
		iBoundElement = 0;
		flNextBoundSwitchTime = 0.0f;
	}

	CAI_Squad *pSquad;
	EHANDLE hPrimaryEnemy;
	Vector vecSharedTargetPos;
	Vector vecSharedTargetVel;
	float flLastVisualTime;
	float flTargetCoverDuration;
	float flNextTelemetryTick;
	float flNextFlushTime;
	bool bAnyVisual;
	int iBoundElement; // 0 = Element Alpha fires while Bravo bounds; 1 = vice versa
	float flNextBoundSwitchTime;
	EHANDLE hFlushUnit;
	EHANDLE hPinLeftUnit;
	EHANDLE hPinRightUnit;
};

//-----------------------------------------------------------------------------
// Global Tactical Utilities & Classification Helpers
//-----------------------------------------------------------------------------
const char *TacticsDoctrineName( TacticsDoctrine_t d );
TacticsDoctrine_t TacticsDoctrineFromString( const char *psz );
bool IsTacticsDebugEnabled();

// Parses "group01", "group02", "group03", "group04", etc. from model name.
// Falls back cleanly based on citizen type if non-standard model path.
int GetCitizenModelGroup( const CBaseEntity *pEntity );
bool IsArmedCitizen( const CBaseEntity *pEntity );
bool IsMeleeWeaponEntity( CBaseCombatWeapon *pWeapon );
TacticsDoctrine_t ResolveCitizenDoctrine( CBaseEntity *pCitizen );

bool SnapPointToNavMesh( const Vector &vecPos, Vector &outPos, float flSearchRadiusXZ = 96.0f, CAI_BaseNPC *pNPC = NULL );

//-----------------------------------------------------------------------------
// Squad & World Coordinator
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

	struct CivilianEscortClaim_t
	{
		EHANDLE hSoldat;
		EHANDLE hCitizen;
		Vector vecSafeHaven;
		float flExpireTime;
	};

	void ClaimPosition( CBaseEntity *pClaimant, const Vector &vecPos, TacticalPosture_t posture, float flDuration = 6.0f );
	void ReleaseClaim( CBaseEntity *pClaimant );
	bool IsPositionClaimedByOther( CBaseEntity *pClaimant, const Vector &vecPos, float flMinSpacing = 128.0f );
	void CountSquadPostures( CAI_Squad *pSquad, CAI_BaseNPC *pExclude, int &outFlankers, int &outSuppressors );

	void RegisterController( CAI_TacticsController *pCtrl );
	void UnregisterController( CAI_TacticsController *pCtrl );
	const std::vector<CAI_TacticsController *> &GetControllers() const { return m_Controllers; }

	// Overwatch telemetry network
	void UpdateCombineTelemetry( CAI_Squad *pSquad, CBaseEntity *pEnemy, const Vector &vecPos, bool bVisual );
	CombineSquadNetwork_t *GetCombineNetwork( CAI_Squad *pSquad, bool bCreate = false );
	void TickCombineSquadNetwork( CAI_Squad *pSquad );

	// Rebel fix-and-flank balancer (max 2 fixers per squad)
	void CountRebelSquadSlots( CAI_Squad *pSquad, CAI_BaseNPC *pExclude, int &outFixers, int &outFlankers );
	bool CanClaimRebelFixerSlot( CAI_Squad *pSquad, CAI_BaseNPC *pExclude );

	// IRG guerrilla diversion-and-flank balancer
	void CountIrgSquadSlots( CAI_Squad *pSquad, CAI_BaseNPC *pExclude, int &outDiversions, int &outFlankers );
	bool ShouldIrgBeDiversion( CAI_Squad *pSquad, CAI_BaseNPC *pExclude, int &outDiversions, int &outFlankers );
	bool HasIrgActiveFlankerInPosition( CAI_Squad *pSquad, CAI_BaseNPC *pExclude, CBaseEntity *pEnemy );

	// USMC fireteam base-of-fire & bounding balancer
	void CountUsmcSquadSlots( CAI_Squad *pSquad, CAI_BaseNPC *pExclude, int &outBaseOfFire, int &outBounders );
	bool ShouldUsmcBeBaseOfFire( CAI_Squad *pSquad, CAI_BaseNPC *pExclude, TacticalRole_t selfRole, int &outBaseOfFire, int &outBounders );
	bool HasUsmcBaseOfFireActive( CAI_Squad *pSquad, CAI_BaseNPC *pExclude );

	// Soldat buddy pairs & threat balance
	CAI_TacticsController *FindBuddySoldat( CAI_TacticsController *pSelf, float flMaxDist = 600.0f );
	bool EvaluateSoldatThreatBalance( CAI_TacticsController *pSelf, float &outThreatRatio, int &outPeakCount, int &outAliveCount );

	// Soldat single-escort assignment for unarmed citizens
	bool TryClaimCivilianEscort( CAI_BaseNPC *pSoldat, CBaseEntity *pUnarmedCit, const Vector &vecSafeHaven );
	void ReleaseCivilianEscort( CBaseEntity *pSoldat );
	void ReleaseEscortForCitizen( CBaseEntity *pCitizen );
	bool IsUnarmedCitizenAlreadyEscorted( CBaseEntity *pCitizen, CBaseEntity *pIgnoreSoldat = NULL, float flClusterRadius = 220.0f );
	bool GetEscortAssignment( CBaseEntity *pSoldat, CBaseEntity **ppOutCitizen, Vector *pOutHaven );

private:
	void PruneExpired();
	void RemoveCombineNetwork( CAI_Squad *pSquad );

	std::vector<TacticalClaim_t> m_Claims;
	std::vector<CAI_TacticsController *> m_Controllers;
	std::vector<CombineSquadNetwork_t> m_CombineNetworks;
	std::vector<CivilianEscortClaim_t> m_EscortClaims;
};

extern CEZ2_TacticsSquadCoordinator g_EZ2TacticsCoordinator;

//-----------------------------------------------------------------------------
// Per-NPC Modular Tactics Controller
//-----------------------------------------------------------------------------
class CAI_TacticsController
{
public:
	CAI_TacticsController();
	~CAI_TacticsController();

	void Init( CAI_BaseNPC *pOwner, TacticalRole_t role = TACTICAL_ROLE_ASSAULT, TacticsDoctrine_t doctrine = TACTICS_DOCTRINE_NONE );

	void SetRole( TacticalRole_t role ) { m_Role = role; }
	TacticalRole_t GetRole() const { return m_Role; }

	void SetSoldatRole( int iSoldatRole ) { m_iSoldatRole = iSoldatRole; }
	int GetSoldatRole() const { return m_iSoldatRole; }

	void SetDoctrine( TacticsDoctrine_t doctrine ) { m_Doctrine = doctrine; }
	TacticsDoctrine_t GetDoctrine() const { return m_Doctrine; }
	TacticsDoctrine_t GetEffectiveDoctrine() const;
	bool UsesCustomDoctrine() const;

	void Update();
	TacticalAction_t EvaluateTacticalAction();
	int SelectTacticalSchedule();
	bool StartTacticalTask( const Task_t *pTask );
	inline bool RunTacticalTask( const Task_t * /*pTask*/ ) { return false; }
	void OnKilled();

	// Event notifications from owning NPC
	void OnEnemyTelemetry( CBaseEntity *pEnemy, const Vector &vecPos );
	void OnTakeDamage( const CTakeDamageInfo &info );
	void OnBulletWhiz( const Vector &vecSoundOrigin );
	void OnDangerSound( const Vector &vecSoundOrigin );
	void OnFriendlyKilled( CBaseEntity *pFriend );
	void OnWeaponChanged( CBaseCombatWeapon *pNewWeapon );
	void OnFiredBurst();

	// Tactical state queries for NPC classes
	int GetTacticalBurstOverride( int iDefaultBurst ) const;
	bool ShouldUsePanicSpread() const;
	bool IsSuppressed() const { return m_flSuppression >= 65.0f; }
	bool IsBoundingFallback() const { return m_ActivePosture == TACTIC_BOUNDING_FALLBACK; }
	bool IsEscortingCivilian() const { return m_ActivePosture == TACTIC_ESCORT_CIVILIAN; }
	bool IsArmorSupported() const { return m_bArmorSupportActive; }
	bool IsRouting() const { return m_ActivePosture == TACTIC_ROUT; }
	float GetSuppression() const { return m_flSuppression; }
	float GetMorale() const { return m_flEffectiveMorale; }

	// Posture / cover queries (NPC subclasses invoke protected Crouch()/Stand() safely)
	bool IsHighLowKneeling() const { return m_bHighLowKneeling; }
	bool WantsTacticalCrouch() const;
	bool WantsTacticalStand() const { return m_bHighLowJustReleased; }
	void ConsumeHighLowRelease() { m_bHighLowJustReleased = false; }

	// IRG tactical queries
	bool IsIrgAmbushHolding() const { return m_ActivePosture == TACTIC_IRG_AMBUSH_HOLD; }
	bool ShouldSpringIrgAmbush() const { return !m_bIrgAmbushReady; }
	bool IsIrgDiversion() const { return m_ActivePosture == TACTIC_IRG_DIVERSION; }
	bool IsIrgFlanking() const { return m_ActivePosture == TACTIC_IRG_FLANK; }
	bool IsIrgRepositioning() const { return m_ActivePosture == TACTIC_IRG_REPOSITION; }
	bool HasIrgSurpriseBonus() const { return gpGlobals->curtime < m_flIrgSurpriseBonusUntil; }

	// USMC tactical queries
	bool IsUsmcBaseOfFire() const { return m_ActivePosture == TACTIC_USMC_BASE_OF_FIRE; }
	bool IsUsmcBounding() const { return m_ActivePosture == TACTIC_USMC_BOUND; }
	bool IsUsmcFlanking() const { return m_ActivePosture == TACTIC_USMC_FLANK; }
	bool IsUsmcSuppressedHold() const { return m_ActivePosture == TACTIC_USMC_SUPPRESSED; }

	TacticalPosture_t GetActivePosture() const { return m_ActivePosture; }
	const Vector &GetTacticalGoal() const { return m_vecTacticalGoal; }
	const Vector &GetFaceTarget() const { return m_vecFaceTarget; }
	int GetMoveActivity() const { return m_eMoveActivity; }
	bool ShouldCrouchOnArrival() const { return m_bCrouchOnArrival; }
	float GetArrivalTolerance() const { return m_flArrivalTolerance; }

	bool ApplyTacticalMoveGoal();

	// Reusable Navmesh Spatial Engine (Detour + g_EZ2NavMeshManager only)
	bool FindTacticalNavCover( const Vector &vecSearchOrigin, const Vector &vecThreatEye, float flMinDist, float flMaxDist, Vector &outGoal, Vector &outPeekDir, bool &outCrouchCover, bool bPreferCloser = false, bool bAvoidForwardCone = false, const Vector *pEnemyFwd = NULL );
	bool FindNavFlankPosition( CBaseEntity *pEnemy, float flSideBias, Vector &outGoal, bool &outCrouchCover );
	bool FindNavFallbackArea( CBaseEntity *pEnemy, float flMinGain, float flMaxDist, Vector &outGoal, bool &outCrouchCover );
	bool FindNavSafeHavenArea( const Vector &vecCivPos, const Vector &vecThreatPos, Vector &outGoal );
	bool FindNavBlindCornerCover( CBaseEntity *pEnemy, Vector &outGoal, Vector &outFaceTarget );
	bool ValidateReachableGoal( const Vector &vecGoal, float *outPathDist = NULL ) const;

private:
	friend class CEZ2_TacticsSquadCoordinator;

	void ReleaseActiveClaims();
	void DrawDebugOverlays( CBaseEntity *pEnemy );
	TacticalAction_t BeginNavMove( const Vector &vecGoal, TacticalPosture_t posture, int moveAct, float flHold, float flClaim, bool bCrouchArrive = false, float flTol = 48.0f );

	// Doctrine evaluators
	TacticalAction_t EvaluateSoldatDoctrine( CBaseEntity *pEnemy );
	TacticalAction_t EvaluateRebelDoctrine( CBaseEntity *pEnemy );
	TacticalAction_t EvaluateRefugeeDoctrine( CBaseEntity *pEnemy );
	TacticalAction_t EvaluateCombineOverwatchDoctrine( CBaseEntity *pEnemy );
	TacticalAction_t EvaluateIrgDoctrine( CBaseEntity *pEnemy );
	TacticalAction_t EvaluateUsmcDoctrine( CBaseEntity *pEnemy );

	// Soldat helpers
	CBaseEntity *FindNearbyFriendlyT72( float flMaxDist = 1200.0f ) const;
	bool IsInsideTankMuzzleCone( CBaseEntity *pTank, const Vector &vecTestPos ) const;
	bool FindTankFlankCover( CBaseEntity *pTank, CBaseEntity *pEnemy, Vector &outGoal, bool &outCrouch );
	CBaseEntity *SelectSoldatPriorityTarget( CBaseEntity *pCurrentEnemy, CBaseEntity *pTank );
	bool CheckCitizenSeparationRepulsion( Vector &outEscapeGoal );
	TacticalAction_t EvaluateSoldatEscort( CBaseEntity *pEnemy );
	bool HasNavCoverAtOrigin( const Vector &vecPos, const Vector &vecThreatEye ) const;
	void UpdateSoldatHighLowKneel( CBaseEntity *pEnemy );

	// Citizen helpers
	TacticalAction_t EvaluateRebelMeleeAmbush( CBaseEntity *pEnemy );
	TacticalAction_t EvaluateRefugeeMeleeRiot( CBaseEntity *pEnemy );
	bool CheckRebelBuddyRescue( CBaseEntity *pEnemy );
	bool IsTargetDistractedOrVulnerable( CBaseEntity *pEnemy ) const;
	bool ComputeCivilianCentroid( Vector &outCentroid, int &outCount, float flRadius = 550.0f ) const;

	// Overwatch helpers
	int GetOverwatchElementIndex() const;

	CAI_BaseNPC *m_pOwner;
	TacticalRole_t m_Role;
	int m_iSoldatRole;
	TacticsDoctrine_t m_Doctrine;
	TacticalPosture_t m_ActivePosture;

	Vector m_vecTacticalGoal;
	Vector m_vecFaceTarget;
	Vector m_vecLastPeekPos;
	Vector m_vecLastEnemyLKP;
	int m_eMoveActivity;
	float m_flArrivalTolerance;
	bool m_bMovingToGoal;
	bool m_bCrouchOnArrival;
	bool m_bAtGoal;

	float m_flNextEvalTime;
	float m_flPostureHoldUntil;
	float m_flGoalStartedTime;
	float m_flLastThinkTime;
	float m_flLastSeenEnemyTime;
	float m_flCoverEnterTime;
	float m_flPeekStartTime;

	// Health & Damage burst tracking
	float m_flRecentDamage;
	int m_iLastHealth;
	int m_iPeakSquadStrength;

	// Soldat tactical state
	float m_flSuppression;        // 0..100
	float m_flConcealUntil;       // suppression pin hold
	float m_flLKPWatchUntil;      // LKP hold timer
	float m_flNextReactionFireAt; // 0.08s snap reaction when target re-peeks
	float m_flNextThreatBalanceCheck;
	float m_flFallbackActiveUntil;
	int m_iConsecutivePeeksSameSpot;
	bool m_bWasSeeingEnemy;
	bool m_bArmorSupportActive;
	float m_flLastTankHealthPct;
	EHANDLE m_hSupportTank;

	// Soldat cover-duck & high-low firing line state
	bool m_bHighLowKneeling;
	bool m_bHighLowJustReleased;
	float m_flHighLowHoldUntil;
	float m_flSoldatDuckUntil;

	// Citizen (Rebel & Refugee) state
	float m_flBaseMorale;         // 0..100
	float m_flEffectiveMorale;
	float m_flStartleUntil;
	float m_flFixationUntil;
	float m_flRoutUntil;
	EHANDLE m_hFixatedEnemy;
	bool m_bFirstContactTriggered;
	int m_iLastBurstSize;

	// Overwatch state
	int m_iOverwatchSlot;         // 0=alpha, 1=bravo
	float m_flNextAltFireCheck;

	// IRG Guerrilla state
	bool m_bIrgAmbushReady;
	bool m_bIrgIsDiversion;
	float m_flIrgAmbushStartedAt;
	float m_flIrgNextShiftAt;
	float m_flIrgLastFlankSide;
	float m_flIrgSurpriseBonusUntil;
	int m_iIrgBurstsFromAngle;

	// USMC Fireteam state
	bool m_bUsmcIsBaseOfFire;
	float m_flUsmcNextBoundAt;
	float m_flUsmcNextGrenadeCheckAt;
	float m_flUsmcLastFlankSide;
	int m_iUsmcBurstsFromPos;
};

#endif // AI_TACTICS_H
