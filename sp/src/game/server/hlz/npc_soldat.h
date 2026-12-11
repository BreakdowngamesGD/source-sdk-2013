//=============================================================================//
// Purpose: npc_soldat - Post-War Military Remnant Soldier (Entropy : Zero 2)
//
// Preserves Soldat roles, equipment/weapons/camo, Russian VAC_RU voices,
// idle chatter, medic healing/medkit toss, auto-squad, weapon sidearm swap,
// proficiency scaling, and navmesh patrol. All combat tactical reasoning is
// delegated to TACTICS_DOCTRINE_SOLDAT inside ai_tactics (zero legacy nodegraph
// or CAI_Hint usage).
//=============================================================================//

#ifndef NPC_SOLDAT_H
#define NPC_SOLDAT_H
#ifdef _WIN32
#pragma once
#endif

#include "ai_basenpc.h"
#include "ai_behavior.h"
#include "npc_combines.h"
#include "npc_combine_hla.h"
#include "hlz/ai_tactics.h"

// Hammer keyvalue "soldatrole" (choices) - order matches s_Roles in the .cpp.
enum SoldatRole_t
{
	SOLDAT_ROLE_RIFLEMAN = 0,
	SOLDAT_ROLE_LEADER,
	SOLDAT_ROLE_AUTORIFLE,
	SOLDAT_ROLE_GRENADIER,
	SOLDAT_ROLE_MEDIC,
	SOLDAT_ROLE_MARKSMAN,
	SOLDAT_ROLE_RTO,
	SOLDAT_ROLE_AT,
	SOLDAT_ROLE_SNIPER,
	SOLDAT_ROLE_HSNIPER,
	SOLDAT_ROLE_BREACHER,

	SOLDAT_ROLE_COUNT
};

bool npc_soldat_auto_squad_enabled();

class CNPC_Soldat : public CNPC_CombineHLABase
{
	DECLARE_CLASS(CNPC_Soldat, CNPC_CombineHLABase);
	DECLARE_DATADESC();

public:
	CNPC_Soldat();

	// Player-squad membership is a convar (npc_soldat_player_ally)
	virtual bool	CanBePlayerSquadmate();
	Class_T			Classify(void);

	// Doctrine hooks (inherits m_Tactics from CNPC_Combine without shadowing)
	virtual TacticsDoctrine_t	GetDefaultTacticsDoctrine() const { return TACTICS_DOCTRINE_SOLDAT; }
	virtual TacticalRole_t		GetDefaultTacticalRole() const;
	virtual bool				UsesCustomTactics() const;
	virtual int					SelectCustomDoctrineSchedule(void);

	void			Spawn(void);
	void			Precache(void);
	void			PostNPCInit(void);
	void			PrescheduleThink(void);
	void			OnListened(void);
	void			OnStartSchedule(int scheduleType);
	int				SelectSchedule(void);
	void			BuildScheduleTestBits(void);
	void			Event_Killed(const CTakeDamageInfo& info);
	int				OnTakeDamage_Alive(const CTakeDamageInfo& info);
	WeaponProficiency_t	CalcWeaponProficiency(CBaseCombatWeapon* pWeapon);
	int				DrawDebugTextOverlays(void);
	void			StartTask(const Task_t* pTask);
	int				SelectFailSchedule(int failedSchedule, int failedTask, AI_TaskFailureCode_t taskFailCode);

	bool			InPlayerSquad();

	// Russian voice (sound/vac_alife/ru/<voice>/<category>/NN.wav via VAC_RU soundscripts)
	void			PainSound(const CTakeDamageInfo& info);
	void			DeathSound(const CTakeDamageInfo& info);
	void			IdleSound(void);
	void			AlertSound(void);
	void			LostEnemySound(CBaseEntity* pEnemy);
	void			FoundEnemySound(CBaseEntity* pEnemy);
	void			NotifyDeadFriend(CBaseEntity* pFriend);
	void			FollowSound();
	void			StopFollowSound();

	bool			PlayVoice(const char* pszCategory, bool bForce = false, float flGap = -1.0f);

	// Medic: calls & healing
	void			RequestHeal(CBaseEntity* pWho);
	void			UpdateOnRemove(void);

	// Called by the dying leader on his squadmates
	void			OnLeaderLost(WeaponProficiency_t prof, float flStun);

	int				GetSoldatRole() const { return m_iRole; }
	bool			IsLeaderRole() const { return m_iRole == SOLDAT_ROLE_LEADER || m_bActingLeader; }
	bool			IsSupportRole() const { return m_iRole == SOLDAT_ROLE_AUTORIFLE || m_iRole == SOLDAT_ROLE_MARKSMAN || m_iRole == SOLDAT_ROLE_SNIPER || m_iRole == SOLDAT_ROLE_HSNIPER; }
	bool			IsAssaultRole() const { return m_iRole == SOLDAT_ROLE_RIFLEMAN || m_iRole == SOLDAT_ROLE_GRENADIER || m_iRole == SOLDAT_ROLE_AT || m_iRole == SOLDAT_ROLE_BREACHER; }

#ifdef NPC_SOLDAT_SILENCE_STOCK_VO
	virtual bool	SpeakDispatchResponse(AIConcept_t concept, AI_Response* response, AI_CriteriaSet* criteria, IRecipientFilter* filter = NULL) { return false; }
#endif

protected:
	virtual int		SelectCombatSchedule();
	virtual bool	ShouldInvestigateSound(CSound* pSound, CBaseEntity* pOwner);

private:
	// Morale/proficiency & leader status
	void			UpdateFeelings(float dt);
	void			UpdateProficiency();
	void			UpdateWeaponSwap();
	void			HandleLeaderDown();
	void			UpdateCommandSuccession();
	bool			IsHeavyEnemy(CBaseEntity* pEnemy);
	const char*		ContactCategory(CBaseEntity* pEnemy);

	// Auto squad (Soldats only; never recruits Citizens or touches player_squad)
	bool			AutoSquadEnabled() const { return m_iAutoSquad < 0 ? npc_soldat_auto_squad_enabled() : m_iAutoSquad != 0; }
	void			UpdateAutoSquad();
	CNPC_Soldat*	FindSquadMedic();

	// Voice
	void			UpdateVoice();

	// Medic: hands medkits to player / heals wounded allies
	void			UpdateMedic();
	CBaseEntity*	FindHealTarget();
	bool			MedicInRange(CBaseEntity* pTarget);
	void			DoHeal(CBaseEntity* pTarget);
	void			TossMedkit(CBaseEntity* pTarget);

	// Idle chatter
	bool			IsRelaxed();
	CNPC_Soldat*	FindChatPartner();
	void			UpdateIdleChatter();
	void			UpdateChatReply();

	// Accuracy (role + skill + suppression)
	int				ComputeProficiency();

	// Player squad bookkeeping
	void			UpdatePlayerSquadWatch();

	// Idle patrol (navmesh-snapped formation slots, zero CAI_Network)
	bool			HasMapDuty();
	bool			CanPatrol();
	CNPC_Soldat*	FindPatrolLeader();
	int				CollectPatrollers(CNPC_Soldat** pOut, int nMax);
	void			UpdatePatrol();
	void			LeaderPatrol();
	bool			PickPatrolGoal();
	int				SelectPatrolSchedule();

	// Identity & attributes
	int				m_iRole;
	int				m_iVoice;
	int				m_iAutoSquad;
	float			m_flNextAutoSquadT;
	float			m_flNextCommandCheckT;
	float			m_flSkill;
	float			m_flNerve;
	float			m_flFear;
	float			m_flDiscipline;
	string_t		m_iszPrimary;
	bool			m_bActingLeader;

	// State & proficiency
	float			m_flLastThinkT;
	int				m_iLastProficiency;

	// Timers
	float			m_flNextWeaponCheckT;
	float			m_flPistolNearT;
	float			m_flNextMedicCallT;

	// Voice timers
	float			m_flNextVoiceT;
	float			m_flNextRadioT;
	float			m_flNextIdleTalkT;
	bool			m_bKillSpoken;
	bool			m_bPrecached;

	// Medic state
	EHANDLE			m_hHealTarget;
	float			m_flNextHealCheckT;
	float			m_flHealGiveUpT;
	float			m_flNextHealKickT;
	float			m_flNextHealPlayerT;
	float			m_flNextHealAllyT;

	// Idle chatter state
	float			m_flNextChatT;
	float			m_flChatReplyT;
	EHANDLE			m_hChatPartner;
	int				m_iChatLeft;

	// Leader loss shock
	float			m_flShakenUntilT;
	int				m_iShakenProf;

	bool			m_bWasInPlayerSquad;

	// Patrol (navmesh-only)
	int				m_iPatrol;
	Vector			m_vecPatrolGoal;
	Vector			m_vecPatrolDir;
	Vector			m_vecPatrolSlotGoal;
	bool			m_bPatrolMoving;
	bool			m_bPatrolSlotActive;
	float			m_flPatrolRestUntilT;
	float			m_flPatrolRestStartT;
	float			m_flPatrolGiveUpT;
	float			m_flNextPatrolThinkT;
	float			m_flNextPatrolKickT;
	int				m_iPatrolForm;
};

#endif // NPC_SOLDAT_H
