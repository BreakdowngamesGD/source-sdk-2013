//=============================================================================//
// Purpose: npc_irg - IRG Guerrilla Fighter (Entropy : Zero 2 / Mapbase)
//
// Combines Soldat-grade marksmanship, composure, weapon discipline, and health
// with asymmetric guerrilla ambush, diversion, stealth flanking, and hit-and-run
// fade tactics via TACTICS_DOCTRINE_IRG in hlz/ai_tactics.
//
// Models: models/irg/group01..03/<citizen_head>.mdl (default group01, keyvalue irggroup)
// Voices: voice.iraqi.<tag>.n (default) / .f (Foreign), keyvalue irgvoice
// Kit:    Iraqi Insurgency kit (AK47, AKS-74U, FAL, SKS, RPK, TOZ, SVD, L42A1) + Makarov + RGD-5 frags (+ RPG-7 AT swap)
//=============================================================================//

#ifndef NPC_IRG_H
#define NPC_IRG_H
#ifdef _WIN32
#pragma once
#endif

#include "ai_basenpc.h"
#include "ai_behavior.h"
#include "npc_combines.h"
#include "npc_combine_hla.h"
#include "hlz/ai_tactics.h"

class CNPC_IRG : public CNPC_CombineHLABase
{
	DECLARE_CLASS( CNPC_IRG, CNPC_CombineHLABase );
	DECLARE_DATADESC();

public:
	CNPC_IRG();

	// Faction & Player-Squad Membership
	virtual bool	CanBePlayerSquadmate();
	virtual Class_T	Classify( void );

	// Doctrine Hooks (inherits m_Tactics from CNPC_Combine without shadowing)
	virtual TacticsDoctrine_t	GetDefaultTacticsDoctrine() const { return TACTICS_DOCTRINE_IRG; }
	virtual TacticalRole_t		GetDefaultTacticalRole() const;
	virtual bool				UsesCustomTactics() const;
	virtual int					TranslateTacticalActionToSchedule( TacticalAction_t action );
	virtual int					SelectCustomDoctrineSchedule( void );

	virtual void		Spawn( void );
	virtual void		Precache( void );
	virtual void		PostNPCInit( void );
	virtual void		PrescheduleThink( void );
	virtual void		UpdateOnRemove( void );
	virtual void		Event_Killed( const CTakeDamageInfo &info );
	virtual void		OnListened( void );
	virtual void		OnStartSchedule( int scheduleType );
	virtual int			SelectSchedule( void );
	virtual int			SelectFailSchedule( int failedSchedule, int failedTask, AI_TaskFailureCode_t taskFailCode );
	virtual void		StartTask( const Task_t *pTask );
	virtual void		RunTask( const Task_t *pTask );
	virtual bool		ShouldMoveAndShoot();
	virtual Activity	NPC_TranslateActivity( Activity eNewActivity );
	virtual WeaponProficiency_t CalcWeaponProficiency( CBaseCombatWeapon *pWeapon );
	virtual int			DrawDebugTextOverlays( void );

	// Silence stock Combine vocoder / response-system radio chatter completely
#ifdef COMBINE_SOLDIER_USES_RESPONSE_SYSTEM
	virtual bool	SpeakIfAllowed( const char *concept, AI_CriteriaSet &modifiers, SentencePriority_t sentencepriority = SENTENCE_PRIORITY_NORMAL, SentenceCriteria_t sentencecriteria = SENTENCE_CRITERIA_IN_SQUAD ) { return false; }
#endif
	virtual bool	SpeakDispatchResponse( AIConcept_t concept, AI_Response *response, AI_CriteriaSet *criteria, IRecipientFilter *filter = NULL ) { return false; }
	void			SpeakSentence( int /*sentType*/ ) {}
	void			RegenSound() {}
	virtual void	BashSound() {}

	// Custom voice.iraqi.* hooks
	virtual void	PainSound( const CTakeDamageInfo &info );
	virtual void	DeathSound( const CTakeDamageInfo &info );
	virtual void	IdleSound( void );
	virtual void	AlertSound( void );
	virtual void	LostEnemySound( CBaseEntity *pEnemy );
	virtual void	FoundEnemySound( CBaseEntity *pEnemy );
	virtual void	NotifyDeadFriend( CBaseEntity *pFriend );
	virtual void	FollowSound();
	virtual void	StopFollowSound();

	bool			PlayIrgVoice( const char *pszTag, bool bForce = false, float flGap = -1.0f );
	bool			InPlayerSquad();

protected:
	virtual int		SelectCombatSchedule();
	virtual bool	ShouldInvestigateSound( CSound *pSound, CBaseEntity *pOwner );

	enum
	{
		SCHED_IRG_AMBUSH_HOLD = BaseClass::NEXT_SCHEDULE,
		SCHED_IRG_FLANK_STEALTH,
		SCHED_IRG_FADE_REPOSITION,
		NEXT_SCHEDULE
	};

	enum
	{
		TASK_IRG_AMBUSH_WAIT = BaseClass::NEXT_TASK,
		TASK_IRG_SNEAK_MOVE,
		NEXT_TASK
	};

	enum
	{
		COND_IRG_AMBUSH_SPRUNG = BaseClass::NEXT_CONDITION,
		NEXT_CONDITION
	};

	DEFINE_CUSTOM_AI;

private:
	void			SelectIRGModel();
	void			SelectDefaultKit();
	void			UpdateWeaponSwap();
	void			UpdateAutoSquad();
	void			UpdateVoice();
	void			UpdatePostureSync();
	int				ComputeProficiency();
	bool			IsHeavyThreat( CBaseEntity *pEnemy ) const;
	const char *	GetVoiceSuffix() const;

	// Hammer keyvalues
	int				m_iGroup;		// 1..3 (models/irg/group01..03, default 1)
	int				m_iVoice;		// 0 = .n (Normal English default), 1 = .f (Foreign Arabic)
	int				m_iAutoSquad;	// -1 = ConVar, 0 = off, 1 = on

	// Kit & proficiency tracking
	string_t		m_iszPrimary;
	int				m_iHeadIndex;
	int				m_iLastProficiency;
	float			m_flSkill;

	// Timers & state
	float			m_flNextWeaponCheckT;
	float			m_flPistolNearT;
	float			m_flNextAutoSquadT;
	float			m_flNextVoiceT;
	float			m_flNextIdleTalkT;
	float			m_flNextDiversionVoiceT;
	bool			m_bKillSpoken;
	bool			m_bHeavyWarnSpoken;
	bool			m_bHasRpg;
};

#endif // NPC_IRG_H
