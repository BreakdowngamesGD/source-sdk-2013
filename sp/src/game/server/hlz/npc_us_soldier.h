//=============================================================================//
// Purpose: npc_us_soldier - USMC Fireteam Soldier (Entropy : Zero 2 / Mapbase)
//
// Driven by TACTICS_DOCTRINE_USMC in hlz/ai_tactics (Support Base-of-Fire
// suppression + Assault/Engineer bounding overwatch, flanking, and M67 flush),
// full player_animations.mdl ACT_INS_* translation & pose parameter blending,
// cycle-driven reload/grenade handling, randomized skin/bodygroup customization,
// and voice.usmc.* normal/radio callouts.
//
// Models: models/player/us_assault.mdl, us_support.mdl, us_engineer.mdl
// Faction: Allied with Combine (CLASS_COMBINE) against Player and IRG
// Kit:     US Insurgency arsenal (M16A4, M16/M203, M4, M4MED, M14, M249, M1014)
//          + M9 / M1911 sidearms + thrown M67 frag grenades
//=============================================================================//

#ifndef NPC_US_SOLDIER_H
#define NPC_US_SOLDIER_H
#ifdef _WIN32
#pragma once
#endif

#include "ai_basenpc.h"
#include "ai_behavior.h"
#include "npc_combines.h"
#include "npc_combine_hla.h"
#include "hlz/ai_tactics.h"

// Hammer keyvalue "usrole": -1 = random (if convar enabled), 0 = Assault, 1 = Support, 2 = Engineer
enum USRole_t
{
	US_ROLE_ASSAULT = 0,
	US_ROLE_SUPPORT,
	US_ROLE_ENGINEER,

	US_ROLE_COUNT
};

class CNPC_USSoldier : public CNPC_CombineHLABase
{
	DECLARE_CLASS( CNPC_USSoldier, CNPC_CombineHLABase );
	DECLARE_DATADESC();

public:
	CNPC_USSoldier();

	// Faction & Player-Squad Membership (allied with Combine by default)
	virtual bool	CanBePlayerSquadmate();
	virtual Class_T	Classify( void );

	// Doctrine Hooks (inherits m_Tactics from CNPC_Combine without shadowing)
	virtual TacticsDoctrine_t	GetDefaultTacticsDoctrine() const { return TACTICS_DOCTRINE_USMC; }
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
	virtual void		OnScheduleChange( void );
	virtual int			SelectSchedule( void );
	virtual int			SelectFailSchedule( int failedSchedule, int failedTask, AI_TaskFailureCode_t taskFailCode );
	virtual void		StartTask( const Task_t *pTask );
	virtual void		RunTask( const Task_t *pTask );
	virtual bool		ShouldMoveAndShoot();
	virtual void		AimGun();
	virtual Activity	Weapon_TranslateActivity( Activity eNewActivity, bool *pRequired = NULL );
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

	// Custom voice.usmc.* hooks
	virtual void	PainSound( const CTakeDamageInfo &info );
	virtual void	DeathSound( const CTakeDamageInfo &info );
	virtual void	IdleSound( void );
	virtual void	AlertSound( void );
	virtual void	LostEnemySound( CBaseEntity *pEnemy );
	virtual void	FoundEnemySound( CBaseEntity *pEnemy );
	virtual void	NotifyDeadFriend( CBaseEntity *pFriend );
	virtual void	FollowSound();
	virtual void	StopFollowSound();

	bool			PlayUsmcVoice( const char *pszTag, bool bForce = false, float flGap = -1.0f, const char *pszSuffixOverride = NULL );
	bool			InPlayerSquad();

	int				GetUSRole() const { return m_iRole; }

protected:
	virtual int		SelectCombatSchedule();
	virtual bool	ShouldInvestigateSound( CSound *pSound, CBaseEntity *pOwner );

	enum
	{
		SCHED_USMC_RELOAD_COVER = BaseClass::NEXT_SCHEDULE,
		NEXT_SCHEDULE
	};

	DEFINE_CUSTOM_AI;

private:
	void			SelectRoleAndModel();
	void			SelectDefaultKit();
	void			ApplyRandomAppearance();
	void			UpdateWeaponSwap();
	void			UpdateAutoSquad();
	void			UpdateVoice();
	void			UpdatePostureSync();
	void			UpdatePoseParameters();
	void			UpdateGrenadeThrow();
	void			UpdateMoveAndShootFire();
	bool			FireActiveInsurgencyWeapon();
	bool			ReleaseThrownGrenade();
	float			GetWeaponFireInterval( CBaseCombatWeapon *pWeapon ) const;
	Activity		TranslateInsurgencyActivity( Activity eNewActivity );
	int				ComputeProficiency();

	// Hammer keyvalues
	int				m_iRole;		// -1 = random, 0 = Assault, 1 = Support, 2 = Engineer
	int				m_iAutoSquad;	// -1 = ConVar, 0 = off, 1 = on
	int				m_iSkinOverride;// -1 = random 0..11, 0..11 = explicit face skin

	// Kit & customization
	string_t		m_iszPrimary;
	string_t		m_iszSidearm;
	int				m_iChosenSkin;
	int				m_iLastProficiency;
	float			m_flSkill;

	// Firing, reload & grenade animation state (no animevents in player_animations.qc)
	int				m_iUsmcShotsLeft;
	float			m_flUsmcShotDelay;
	int				m_iUsmcKickDamage;
	float			m_flNextShotT;
	float			m_flNextMoveFireT;
	float			m_flReloadFallbackT;
	bool			m_bGrenadeThrownThisSeq;
	bool			m_bMeleeHitApplied;

	// Timers & voice state
	float			m_flNextWeaponCheckT;
	float			m_flPistolNearT;
	float			m_flNextAutoSquadT;
	float			m_flNextVoiceT;
	float			m_flNextIdleTalkT;
	float			m_flNextSupprVoiceT;
	bool			m_bKillSpoken;
	bool			m_bOutOfAmmoSpoken;
	bool			m_bWasFlanking;
	float			m_flLastFlankSide;
};

#endif // NPC_US_SOLDIER_H
