//=============================================================================//
// Purpose: npc_irg - IRG Guerrilla Fighter (Entropy : Zero 2 / Mapbase)
//
// Soldier-tier player-ally guerrilla combatant driven by TACTICS_DOCTRINE_IRG
// in hlz/ai_tactics (ambush, diversion, stealth Detour-checked flanking, and
// hit-and-run fade repositioning; zero legacy CAI_Network / CAI_Hint).
//=============================================================================//

#include "cbase.h"
#include "ai_hull.h"
#include "ai_squad.h"
#include "ai_memory.h"
#include "ai_navigator.h"
#include "soundent.h"
#include "npcevent.h"
#include "basecombatweapon.h"
#include "filesystem.h"
#include "npc_combine.h"
#include "npc_irg.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

LINK_ENTITY_TO_CLASS( npc_irg, CNPC_IRG );

#define IRG_M2U 52.49f

static inline int IrgClampI( int v, int lo, int hi ) { return v < lo ? lo : (v > hi ? hi : v); }
static inline float IrgClampF( float v, float lo, float hi ) { return v < lo ? lo : (v > hi ? hi : v); }

extern ConVar sk_combine_s_health;
extern ConVar sk_combine_s_kick;

//-----------------------------------------------------------------------------
// ConVars
//-----------------------------------------------------------------------------
ConVar npc_irg_player_ally( "npc_irg_player_ally", "1", FCVAR_NONE, "1 = npc_irg classifies as CLASS_PLAYER_ALLY and fights Combine." );
ConVar npc_irg_group( "npc_irg_group", "0", FCVAR_ARCHIVE, "Override models/irg/group0# folder: 0 = per-entity keyvalue (default group01), 1-3 = force group01..03." );
ConVar npc_irg_voice( "npc_irg_voice", "-1", FCVAR_ARCHIVE, "Override IRG voice set: -1 = per-entity keyvalue, 0 = Normal English (.n), 1 = Foreign Arabic (.f)." );
ConVar npc_irg_voice_gap( "npc_irg_voice_gap", "2.6", FCVAR_NONE, "Minimum seconds between non-critical IRG voice lines per fighter." );
ConVar npc_irg_health( "npc_irg_health", "0", FCVAR_NONE, "IRG fighter health (0 = match sk_combine_s_health)." );
ConVar npc_irg_auto_squad( "npc_irg_auto_squad", "1", FCVAR_NONE, "1 = unsquadded npc_irg fighters auto-group with nearby npc_irg." );
ConVar npc_irg_auto_squad_range( "npc_irg_auto_squad_range", "30", FCVAR_NONE, "Metres: search range for IRG auto-squad." );
ConVar npc_irg_auto_squad_max( "npc_irg_auto_squad_max", "8", FCVAR_NONE, "Max members in an IRG auto-squad." );
ConVar npc_irg_investigate_following( "npc_irg_investigate_following", "0", FCVAR_NONE, "1 = npc_irg following player still investigate combat sounds." );
ConVar npc_irg_at_use_rpg( "npc_irg_at_use_rpg", "1", FCVAR_NONE, "1 = selected IRG riflemen carry a holstered weapon_ins_rpg7 against heavy armor/striders." );

#ifdef PLAYER_SQUADNAME
#define IRG_PLAYER_SQUADNAME PLAYER_SQUADNAME
#else
#define IRG_PLAYER_SQUADNAME "player_squad"
#endif

//-----------------------------------------------------------------------------
// Citizen-Style Models (models/irg/group01..03) & Mixed Guerrilla Kit
//-----------------------------------------------------------------------------
static const char *s_pszIrgHeadModels[] =
{
	"male_01.mdl",
	"male_02.mdl",
	"female_01.mdl",
	"male_03.mdl",
	"female_02.mdl",
	"male_04.mdl",
	"female_03.mdl",
	"male_05.mdl",
	"female_04.mdl",
	"male_06.mdl",
	"female_06.mdl",
	"male_07.mdl",
	"female_07.mdl",
	"male_08.mdl",
	"male_09.mdl"
};

struct IrgKitEntry_t
{
	const char *pszWeapon;
	int iWeight;
	int iFrags;
	bool bCanCarryRpg;
};

static const IrgKitEntry_t s_IrgDefaultKit[] =
{
	{ "weapon_ins_ak47",	32, 2, true  },
	{ "weapon_ins_aks74u",	20, 2, true  },
	{ "weapon_ins_fnfal",	12, 1, false },
	{ "weapon_ins_sks",		12, 1, false },
	{ "weapon_ins_rpk",		 9, 1, false },
	{ "weapon_ins_toz",		 8, 2, false },
	{ "weapon_ins_svd",		 4, 0, false },
	{ "weapon_ins_l42a1",	 3, 0, false }
};

// All 22 custom Iraqi soundscript tags (played as voice.iraqi.<tag>.n / .f)
static const char *s_pszIrgVoiceTags[] =
{
	"standingby",
	"capturing",
	"reinforce",
	"attack",
	"defend",
	"secure",
	"move",
	"regroup",
	"stealth",
	"flankleft",
	"flankright",
	"moving",
	"takecover",
	"coveringfire",
	"holdfire",
	"returnfire",
	"doing.flankleft",
	"allahuakbar",
	"ready",
	"clear",
	"thatssuicide",
	"negative"
};

//-----------------------------------------------------------------------------
// DataDesc
//-----------------------------------------------------------------------------
BEGIN_DATADESC( CNPC_IRG )
	DEFINE_KEYFIELD( m_iGroup, FIELD_INTEGER, "irggroup" ),
	DEFINE_KEYFIELD( m_iVoice, FIELD_INTEGER, "irgvoice" ),
	DEFINE_KEYFIELD( m_iAutoSquad, FIELD_INTEGER, "irgautosquad" ),

	DEFINE_FIELD( m_iszPrimary, FIELD_STRING ),
	DEFINE_FIELD( m_iHeadIndex, FIELD_INTEGER ),
	DEFINE_FIELD( m_iLastProficiency, FIELD_INTEGER ),
	DEFINE_FIELD( m_flSkill, FIELD_FLOAT ),
	DEFINE_FIELD( m_flNextWeaponCheckT, FIELD_TIME ),
	DEFINE_FIELD( m_flPistolNearT, FIELD_TIME ),
	DEFINE_FIELD( m_flNextAutoSquadT, FIELD_TIME ),
	DEFINE_FIELD( m_flNextVoiceT, FIELD_TIME ),
	DEFINE_FIELD( m_flNextIdleTalkT, FIELD_TIME ),
	DEFINE_FIELD( m_flNextDiversionVoiceT, FIELD_TIME ),
	DEFINE_FIELD( m_bKillSpoken, FIELD_BOOLEAN ),
	DEFINE_FIELD( m_bHeavyWarnSpoken, FIELD_BOOLEAN ),
	DEFINE_FIELD( m_bHasRpg, FIELD_BOOLEAN ),
END_DATADESC()

//-----------------------------------------------------------------------------
// Constructor & Allegiances
//-----------------------------------------------------------------------------
CNPC_IRG::CNPC_IRG()
{
	m_iGroup = 1;
	m_iVoice = 0; // Normal English (.n) by default
	m_iAutoSquad = -1;
	m_iszPrimary = NULL_STRING;
	m_iHeadIndex = -1;
	m_iLastProficiency = -1;
	m_flSkill = 1.0f;

	m_flNextWeaponCheckT = 0.0f;
	m_flPistolNearT = 0.0f;
	m_flNextAutoSquadT = 0.0f;
	m_flNextVoiceT = 0.0f;
	m_flNextIdleTalkT = 0.0f;
	m_flNextDiversionVoiceT = 0.0f;
	m_bKillSpoken = false;
	m_bHeavyWarnSpoken = false;
	m_bHasRpg = false;

	if ( npc_irg_player_ally.GetBool() )
		AddSpawnFlags( SF_COMBINE_COMMANDABLE | SF_COMBINE_REGENERATE );
}

Class_T CNPC_IRG::Classify( void )
{
	if ( npc_irg_player_ally.GetBool() )
		return CLASS_PLAYER_ALLY;
	return BaseClass::Classify();
}

bool CNPC_IRG::CanBePlayerSquadmate()
{
	return npc_irg_player_ally.GetBool();
}

TacticalRole_t CNPC_IRG::GetDefaultTacticalRole() const
{
	CNPC_IRG *pMutable = const_cast<CNPC_IRG *>(this);
	CBaseCombatWeapon *pWep = pMutable->GetActiveWeapon();
	if ( pWep )
	{
		if ( FClassnameIs( pWep, "weapon_ins_toz" ) || FClassnameIs( pWep, "weapon_shotgun" ) )
			return TACTICAL_ROLE_BREACHER;
		if ( FClassnameIs( pWep, "weapon_ins_svd" ) || FClassnameIs( pWep, "weapon_ins_l42a1" ) || FClassnameIs( pWep, "weapon_crossbow" ) )
			return TACTICAL_ROLE_OVERWATCH;
		if ( FClassnameIs( pWep, "weapon_ins_rpk" ) )
			return TACTICAL_ROLE_SUPPORT;
	}
	return TACTICAL_ROLE_ASSAULT;
}

bool CNPC_IRG::UsesCustomTactics() const
{
	return !HasSpawnFlags( SF_NPC_USE_VANILLA_TACTICS ) && BaseClass::UsesCustomTactics();
}

int CNPC_IRG::TranslateTacticalActionToSchedule( TacticalAction_t action )
{
	switch ( action )
	{
	case TACTIC_ACT_AMBUSH_HOLD:
		return SCHED_IRG_AMBUSH_HOLD;

	case TACTIC_ACT_FLANK_STEALTH:
		return SCHED_IRG_FLANK_STEALTH;

	case TACTIC_ACT_FADE_REPOSITION:
		return SCHED_IRG_FADE_REPOSITION;

	default:
		return BaseClass::TranslateTacticalActionToSchedule( action );
	}
}

int CNPC_IRG::SelectCustomDoctrineSchedule( void )
{
	if ( !UsesCustomTactics() )
		return SCHED_NONE;

	return TranslateTacticalActionToSchedule( m_Tactics.EvaluateTacticalAction() );
}

//-----------------------------------------------------------------------------
// Model & Mixed Kit Selection
//-----------------------------------------------------------------------------
void CNPC_IRG::SelectIRGModel()
{
	int iGroup = m_iGroup;
	if ( npc_irg_group.GetInt() >= 1 && npc_irg_group.GetInt() <= 3 )
		iGroup = npc_irg_group.GetInt();
	iGroup = IrgClampI( iGroup, 1, 3 );
	m_iGroup = iGroup;

	if ( GetModelName() != NULL_STRING )
		return;

	const int nHeads = ARRAYSIZE( s_pszIrgHeadModels );
	int counts[ARRAYSIZE( s_pszIrgHeadModels )];
	for ( int i = 0; i < nHeads; ++i )
		counts[i] = 0;

	for ( int i = 0; i < g_AI_Manager.NumAIs(); ++i )
	{
		CNPC_IRG *pOther = dynamic_cast<CNPC_IRG *>(g_AI_Manager.AccessAIs()[i]);
		if ( pOther && pOther != this && pOther->IsAlive() && pOther->m_iHeadIndex >= 0 && pOther->m_iHeadIndex < nHeads )
			counts[pOther->m_iHeadIndex]++;
	}

	// Only consider head models that actually exist on disk (fallback to group01 if chosen group has none)
	int iChosenGroup = iGroup;
	bool bAvailable[ARRAYSIZE( s_pszIrgHeadModels )];
	int nAvailable = 0;
	for ( int pass = 0; pass < 2; ++pass )
	{
		const int iTestGroup = (pass == 0) ? iGroup : 1;
		if ( pass == 1 && iTestGroup == iGroup )
			break;

		nAvailable = 0;
		for ( int i = 0; i < nHeads; ++i )
		{
			char szPath[MAX_PATH];
			Q_snprintf( szPath, sizeof( szPath ), "models/irg/group%02d/%s", iTestGroup, s_pszIrgHeadModels[i] );
			const bool bExists = (!g_pFullFileSystem || g_pFullFileSystem->FileExists( szPath ));
			bAvailable[i] = bExists;
			if ( bExists )
				nAvailable++;
		}

		if ( nAvailable > 0 )
		{
			iChosenGroup = iTestGroup;
			break;
		}
	}

	if ( nAvailable <= 0 )
	{
		m_iHeadIndex = 0;
		SetModelName( AllocPooledString( "models/irg/group01/male_01.mdl" ) );
		return;
	}

	int minCount = 0x7FFFFFFF;
	for ( int i = 0; i < nHeads; ++i )
	{
		if ( bAvailable[i] )
			minCount = MIN( minCount, counts[i] );
	}

	int candidates[ARRAYSIZE( s_pszIrgHeadModels )];
	int nCandidates = 0;
	for ( int i = 0; i < nHeads; ++i )
	{
		if ( bAvailable[i] && counts[i] == minCount )
			candidates[nCandidates++] = i;
	}

	m_iHeadIndex = (nCandidates > 0) ? candidates[RandomInt( 0, nCandidates - 1 )] : 0;
	SetModelName( AllocPooledString( CFmtStr( "models/irg/group%02d/%s", iChosenGroup, s_pszIrgHeadModels[m_iHeadIndex] ) ) );
}

void CNPC_IRG::SelectDefaultKit()
{
	if ( m_spawnEquipment != NULL_STRING )
		return;

	int total = 0;
	for ( int i = 0; i < ARRAYSIZE( s_IrgDefaultKit ); ++i )
		total += s_IrgDefaultKit[i].iWeight;

	int roll = RandomInt( 0, MAX( 1, total ) - 1 );
	int chosen = 0;
	for ( int i = 0; i < ARRAYSIZE( s_IrgDefaultKit ); ++i )
	{
		if ( roll < s_IrgDefaultKit[i].iWeight )
		{
			chosen = i;
			break;
		}
		roll -= s_IrgDefaultKit[i].iWeight;
	}

	m_spawnEquipment = AllocPooledString( s_IrgDefaultKit[chosen].pszWeapon );
	if ( m_iNumGrenades <= 0 )
		m_iNumGrenades = s_IrgDefaultKit[chosen].iFrags;
	if ( npc_irg_at_use_rpg.GetBool() && s_IrgDefaultKit[chosen].bCanCarryRpg && RandomFloat( 0.0f, 1.0f ) < 0.2f )
		m_bHasRpg = true;
}

//-----------------------------------------------------------------------------
// Spawn, Precache & PostNPCInit
//-----------------------------------------------------------------------------
void CNPC_IRG::Spawn( void )
{
	SelectIRGModel();
	SelectDefaultKit();

	if ( npc_irg_voice.GetInt() >= 0 )
		m_iVoice = npc_irg_voice.GetInt();
	m_iVoice = IrgClampI( m_iVoice, 0, 1 );

	m_flSkill = RandomFloat( 0.85f, 1.25f );
	m_flNextAutoSquadT = gpGlobals->curtime + RandomFloat( 0.4f, 1.2f );

	BaseClass::Spawn();

	// Enforce citizen-rig model & non-elite soldier health parity
	m_fIsElite = false;
	const float flHealth = (npc_irg_health.GetFloat() > 0.0f)
		? npc_irg_health.GetFloat()
		: ((sk_combine_s_health.GetFloat() > 0.0f) ? sk_combine_s_health.GetFloat() : 70.0f);
	SetHealth( (int)flHealth );
	SetMaxHealth( (int)flHealth );
	SetKickDamage( (sk_combine_s_kick.GetFloat() > 0.0f) ? sk_combine_s_kick.GetFloat() : 10.0f );

	m_Tactics.SetDoctrine( GetDefaultTacticsDoctrine() );
	m_Tactics.SetRole( GetDefaultTacticalRole() );
}

void CNPC_IRG::Precache( void )
{
	SelectIRGModel();

	const string_t iszDesiredModel = GetModelName();

	// Precache Iraqi Insurgency kit, Makarov sidearm, RPG-7 AT, and frag grenades
	for ( int i = 0; i < ARRAYSIZE( s_IrgDefaultKit ); ++i )
		UTIL_PrecacheOther( s_IrgDefaultKit[i].pszWeapon );
	UTIL_PrecacheOther( "weapon_ins_makarov" );
	UTIL_PrecacheOther( "weapon_ins_rpg7" );
	UTIL_PrecacheOther( "weapon_frag" );

	// Precache active group heads that exist on disk
	const int iStartGroup = (m_iGroup >= 1 && m_iGroup <= 3) ? m_iGroup : 1;
	const int iEndGroup = (m_iGroup >= 1 && m_iGroup <= 3) ? m_iGroup : 3;
	for ( int g = iStartGroup; g <= iEndGroup; ++g )
	{
		for ( int h = 0; h < ARRAYSIZE( s_pszIrgHeadModels ); ++h )
		{
			char szPath[MAX_PATH];
			Q_snprintf( szPath, sizeof( szPath ), "models/irg/group%02d/%s", g, s_pszIrgHeadModels[h] );
			if ( !g_pFullFileSystem || g_pFullFileSystem->FileExists( szPath ) )
				PrecacheModel( szPath );
		}
	}

	if ( iszDesiredModel != NULL_STRING )
		PrecacheModel( STRING( iszDesiredModel ) );

	// Precache all 22 voice.iraqi.* script sounds (both .n and .f variants)
	for ( int i = 0; i < ARRAYSIZE( s_pszIrgVoiceTags ); ++i )
	{
		PrecacheScriptSound( CFmtStr( "voice.iraqi.%s.n", s_pszIrgVoiceTags[i] ) );
		PrecacheScriptSound( CFmtStr( "voice.iraqi.%s.f", s_pszIrgVoiceTags[i] ) );
	}

	BaseClass::Precache();

	// Prevent CNPC_CombineS skinpack/elite detection from altering IRG citizen models
	if ( iszDesiredModel != NULL_STRING )
		SetModelName( iszDesiredModel );
	m_fIsElite = false;
}

void CNPC_IRG::PostNPCInit( void )
{
	BaseClass::PostNPCInit();

	if ( !GetActiveWeapon() )
		GiveWeapon( AllocPooledString( "weapon_ins_ak47" ) );

	if ( GetActiveWeapon() )
		m_iszPrimary = AllocPooledString( GetActiveWeapon()->GetClassname() );

	if ( !Weapon_OwnsThisType( "weapon_ins_makarov" ) )
		GiveWeaponHolstered( AllocPooledString( "weapon_ins_makarov" ) );

	if ( m_bHasRpg && npc_irg_at_use_rpg.GetBool() && !Weapon_OwnsThisType( "weapon_ins_rpg7" ) )
		GiveWeaponHolstered( AllocPooledString( "weapon_ins_rpg7" ) );

	const TacticalRole_t role = GetDefaultTacticalRole();
	if ( role == TACTICAL_ROLE_OVERWATCH )
		SetDistLook( 4200.0f );
	else
		SetDistLook( 2400.0f );

	m_Tactics.SetDoctrine( GetDefaultTacticsDoctrine() );
	m_Tactics.SetRole( role );
}

//-----------------------------------------------------------------------------
// Activity Translation for Citizen Skeletons on CNPC_CombineHLABase
//-----------------------------------------------------------------------------
Activity CNPC_IRG::NPC_TranslateActivity( Activity eNewActivity )
{
	Activity baseAct = BaseClass::NPC_TranslateActivity( eNewActivity );

	if ( baseAct == ACT_COMBINE_THROW_GRENADE )
	{
		if ( !HaveSequenceForActivity( baseAct ) )
			return HaveSequenceForActivity( ACT_RANGE_ATTACK2 ) ? ACT_RANGE_ATTACK2 : ACT_RANGE_ATTACK1;
	}

	if ( !HaveSequenceForActivity( baseAct ) )
	{
		if ( eNewActivity == ACT_RUN_AIM || baseAct == ACT_RUN_AIM )
			return HaveSequenceForActivity( ACT_RUN ) ? ACT_RUN : ACT_IDLE;
		if ( eNewActivity == ACT_WALK_AIM || baseAct == ACT_WALK_AIM )
			return HaveSequenceForActivity( ACT_WALK ) ? ACT_WALK : ACT_IDLE;
		if ( eNewActivity == ACT_WALK || baseAct == ACT_WALK_RELAXED || baseAct == ACT_WALK_RIFLE )
			return HaveSequenceForActivity( ACT_WALK ) ? ACT_WALK : ACT_IDLE;
		if ( eNewActivity == ACT_RUN || baseAct == ACT_RUN_RIFLE || baseAct == ACT_RUN_PROTECTED )
			return HaveSequenceForActivity( ACT_RUN ) ? ACT_RUN : ACT_IDLE;
		if ( eNewActivity == ACT_IDLE || baseAct == ACT_IDLE_ANGRY || baseAct == ACT_IDLE_SMG1 )
			return HaveSequenceForActivity( ACT_IDLE ) ? ACT_IDLE : baseAct;
	}

	return baseAct;
}

//-----------------------------------------------------------------------------
// Think, Proficiency & Posture Sync
//-----------------------------------------------------------------------------
void CNPC_IRG::PrescheduleThink( void )
{
	BaseClass::PrescheduleThink(); // Updates m_Tactics once

	if ( !IsAlive() )
		return;

	UpdatePostureSync();

	int prof = ComputeProficiency();
	if ( prof != m_iLastProficiency )
	{
		m_iLastProficiency = prof;
		SetCurrentWeaponProficiency( (WeaponProficiency_t)prof );
	}

	UpdateWeaponSwap();
	UpdateAutoSquad();
	UpdateVoice();
}

void CNPC_IRG::UpdatePostureSync()
{
	if ( !UsesCustomTactics() )
		return;

	if ( m_Tactics.WantsTacticalCrouch() && GetDefaultTacticalRole() != TACTICAL_ROLE_BREACHER )
	{
		DesireCrouch();
		if ( !IsCrouching() )
			Crouch();
	}
	else if ( m_Tactics.IsIrgAmbushHolding() && !IsMoving() )
	{
		DesireCrouch();
		if ( !IsCrouching() )
			Crouch();
	}
	else if ( m_Tactics.WantsTacticalStand() )
	{
		DesireStand();
		if ( IsCrouching() )
			Stand();
		m_Tactics.ConsumeHighLowRelease();
	}
}

int CNPC_IRG::ComputeProficiency()
{
	// Soldat-parity marksmanship with sharp opening ambush discipline
	const float flSupprNorm = clamp( m_Tactics.GetSuppression() / 100.0f, 0.0f, 1.0f );
	int iBase = 2; // WEAPON_PROFICIENCY_GOOD
	if ( GetDefaultTacticalRole() == TACTICAL_ROLE_OVERWATCH )
		iBase = 3; // WEAPON_PROFICIENCY_VERY_GOOD

	float flScore = (float)iBase + (m_flSkill - 1.0f) * 2.0f - flSupprNorm * 1.6f;
	if ( m_Tactics.HasIrgSurpriseBonus() )
		flScore += 0.8f;

	return IrgClampI( (int)floor( flScore + 0.5f ), (int)WEAPON_PROFICIENCY_POOR, (int)WEAPON_PROFICIENCY_PERFECT );
}

WeaponProficiency_t CNPC_IRG::CalcWeaponProficiency( CBaseCombatWeapon * /*pWeapon*/ )
{
	return (WeaponProficiency_t)ComputeProficiency();
}

void CNPC_IRG::UpdateWeaponSwap()
{
	const float now = gpGlobals->curtime;
	if ( now < m_flNextWeaponCheckT || m_iszPrimary == NULL_STRING )
		return;
	m_flNextWeaponCheckT = now + 0.5f;

	CBaseCombatWeapon *pActive = GetActiveWeapon();
	if ( !pActive || IsInAScript() )
		return;

	CBaseEntity *pEnemy = GetEnemy();
	const float flDistM = pEnemy ? (pEnemy->GetAbsOrigin() - GetAbsOrigin()).Length() / IRG_M2U : 9999.0f;

	CBaseCombatWeapon *pPrimary = Weapon_OwnsThisType( STRING( m_iszPrimary ) );
	CBaseCombatWeapon *pPistol = Weapon_OwnsThisType( "weapon_ins_makarov" );
	CBaseCombatWeapon *pRPG = (m_bHasRpg && npc_irg_at_use_rpg.GetBool()) ? Weapon_OwnsThisType( "weapon_ins_rpg7" ) : NULL;

	const bool bOnPistol = (pPistol && pActive == pPistol);
	const bool bOnRPG = (pRPG && pActive == pRPG);

	if ( pRPG )
	{
		if ( !bOnRPG && IsHeavyThreat( pEnemy ) )
		{
			Weapon_Switch( pRPG );
			return;
		}
		if ( bOnRPG && !IsHeavyThreat( pEnemy ) && pPrimary )
		{
			Weapon_Switch( pPrimary );
			return;
		}
	}

	if ( !pPrimary || !pPistol )
		return;

	const bool bDryClose = (!bOnPistol && !bOnRPG && pActive->UsesClipsForAmmo1() && pActive->Clip1() <= 0 && flDistM < 15.0f);
	const bool bSniperClose = (!bOnPistol && !bOnRPG && GetDefaultTacticalRole() == TACTICAL_ROLE_OVERWATCH && flDistM < 10.0f);
	if ( bDryClose || bSniperClose )
	{
		Weapon_Switch( pPistol );
		m_flPistolNearT = now;
		return;
	}

	if ( bOnPistol )
	{
		if ( flDistM < 22.0f )
			m_flPistolNearT = now;
		else if ( now - m_flPistolNearT > 4.0f )
			Weapon_Switch( pPrimary );
	}
}

void CNPC_IRG::UpdateAutoSquad()
{
	const float now = gpGlobals->curtime;
	if ( now < m_flNextAutoSquadT )
		return;
	m_flNextAutoSquadT = now + 2.0f + RandomFloat( 0.0f, 0.5f );

	const bool bAuto = (m_iAutoSquad < 0) ? npc_irg_auto_squad.GetBool() : (m_iAutoSquad != 0);
	if ( !IsAlive() || GetSquad() || !bAuto || IsInAScript() )
		return;

	const float flRange = npc_irg_auto_squad_range.GetFloat() * IRG_M2U;
	const int nMax = MAX( 2, npc_irg_auto_squad_max.GetInt() );

	CBaseEntity *pList[64];
	int nCount = UTIL_EntitiesInSphere( pList, ARRAYSIZE( pList ), GetAbsOrigin(), flRange, FL_NPC );

	CNPC_IRG *pBestSquadded = NULL;
	CNPC_IRG *pBestLoner = NULL;
	float flSquadded = FLT_MAX;
	float flLoner = FLT_MAX;

	for ( int i = 0; i < nCount; ++i )
	{
		CNPC_IRG *pOther = dynamic_cast<CNPC_IRG *>(pList[i]);
		if ( !pOther || pOther == this || !pOther->IsAlive() || pOther->InPlayerSquad() )
			continue;
		const bool bOtherAuto = (pOther->m_iAutoSquad < 0) ? npc_irg_auto_squad.GetBool() : (pOther->m_iAutoSquad != 0);
		if ( !bOtherAuto || IRelationType( pOther ) == D_HT )
			continue;

		const float d2 = GetAbsOrigin().DistToSqr( pOther->GetAbsOrigin() );
		if ( pOther->GetSquad() )
		{
			if ( pOther->GetSquad()->NumMembers() < nMax && d2 < flSquadded )
			{
				flSquadded = d2;
				pBestSquadded = pOther;
			}
		}
		else if ( d2 < flLoner )
		{
			flLoner = d2;
			pBestLoner = pOther;
		}
	}

	if ( pBestSquadded )
	{
		AddToSquad( AllocPooledString( pBestSquadded->GetSquad()->GetName() ) );
		PlayIrgVoice( "regroup", false, 4.0f );
	}
	else if ( pBestLoner )
	{
		char szName[64];
		Q_snprintf( szName, sizeof( szName ), "irg_squad_%d", entindex() );
		string_t iszName = AllocPooledString( szName );
		pBestLoner->AddToSquad( iszName );
		AddToSquad( iszName );
		PlayIrgVoice( "ready", false, 4.0f );
	}
}

bool CNPC_IRG::InPlayerSquad()
{
	CAI_Squad *pSquad = GetSquad();
	return pSquad && !Q_stricmp( pSquad->GetName(), IRG_PLAYER_SQUADNAME );
}

void CNPC_IRG::UpdateOnRemove( void )
{
	m_Tactics.OnKilled();
	BaseClass::UpdateOnRemove();
}

void CNPC_IRG::Event_Killed( const CTakeDamageInfo &info )
{
	m_Tactics.OnKilled();
	BaseClass::Event_Killed( info );
}

bool CNPC_IRG::ShouldInvestigateSound( CSound * /*pSound*/, CBaseEntity * /*pOwner*/ )
{
	if ( GetDefaultTacticalRole() == TACTICAL_ROLE_OVERWATCH )
		return false;
	if ( !npc_irg_investigate_following.GetBool() && m_FollowBehavior.GetFollowTarget() )
		return false;
	return true;
}

//-----------------------------------------------------------------------------
// Schedules & Tasks
//-----------------------------------------------------------------------------
int CNPC_IRG::SelectCombatSchedule()
{
	if ( UsesCustomTactics() )
	{
		const int nSched = SelectCustomDoctrineSchedule();
		if ( nSched != SCHED_NONE )
			return nSched;
	}

	return BaseClass::SelectCombatSchedule();
}

int CNPC_IRG::SelectSchedule( void )
{
	return BaseClass::SelectSchedule();
}

int CNPC_IRG::SelectFailSchedule( int failedSchedule, int failedTask, AI_TaskFailureCode_t taskFailCode )
{
	if ( failedSchedule == SCHED_IRG_FLANK_STEALTH || failedSchedule == SCHED_IRG_FADE_REPOSITION || failedSchedule == SCHED_IRG_AMBUSH_HOLD )
		PlayIrgVoice( "negative", false, 5.0f );

	return BaseClass::SelectFailSchedule( failedSchedule, failedTask, taskFailCode );
}

void CNPC_IRG::StartTask( const Task_t *pTask )
{
	if ( m_Tactics.StartTacticalTask( pTask ) )
		return;

	switch ( pTask->iTask )
	{
	case TASK_IRG_AMBUSH_WAIT:
		SetWait( pTask->flTaskData );
		DesireCrouch();
		if ( !IsCrouching() )
			Crouch();
		break;

	case TASK_IRG_SNEAK_MOVE:
		if ( !m_Tactics.ApplyTacticalMoveGoal() )
		{
			TaskFail( FAIL_NO_ROUTE );
			return;
		}
		TaskComplete();
		break;

	default:
		BaseClass::StartTask( pTask );
		break;
	}
}

void CNPC_IRG::RunTask( const Task_t *pTask )
{
	switch ( pTask->iTask )
	{
	case TASK_IRG_AMBUSH_WAIT:
	{
		if ( m_Tactics.GetFaceTarget() != vec3_origin )
			GetMotor()->SetIdealYawToTargetAndUpdate( m_Tactics.GetFaceTarget() );

		DesireCrouch();
		if ( !IsCrouching() )
			Crouch();

		CBaseEntity *pEnemy = GetEnemy();
		const bool bCloseDanger = (pEnemy && pEnemy->IsAlive() && GetAbsOrigin().DistTo( pEnemy->GetAbsOrigin() ) < 220.0f);
		if ( m_Tactics.ShouldSpringIrgAmbush() || bCloseDanger || IsWaitFinished() )
		{
			SetCondition( COND_IRG_AMBUSH_SPRUNG );
			TaskComplete();
		}
		break;
	}

	case TASK_IRG_SNEAK_MOVE:
		TaskComplete();
		break;

	default:
		BaseClass::RunTask( pTask );
		break;
	}
}

bool CNPC_IRG::ShouldMoveAndShoot()
{
	if ( IsCurSchedule( SCHED_IRG_AMBUSH_HOLD, false ) ||
		 IsCurSchedule( SCHED_IRG_FLANK_STEALTH, false ) ||
		 IsCurSchedule( SCHED_IRG_FADE_REPOSITION, false ) )
	{
		return false;
	}

	return BaseClass::ShouldMoveAndShoot();
}

//-----------------------------------------------------------------------------
// Custom Voice Mapping (voice.iraqi.<tag>.n / .f)
//-----------------------------------------------------------------------------
const char *CNPC_IRG::GetVoiceSuffix() const
{
	int v = m_iVoice;
	if ( npc_irg_voice.GetInt() >= 0 )
		v = npc_irg_voice.GetInt();
	return (v == 1) ? "f" : "n";
}

bool CNPC_IRG::PlayIrgVoice( const char *pszTag, bool bForce, float flGap )
{
	if ( !pszTag || !pszTag[0] )
		return false;
	if ( GetFlags() & FL_DISSOLVING )
		return false;

	const float now = gpGlobals->curtime;
	if ( !bForce && now < m_flNextVoiceT )
		return false;

	EmitSound( CFmtStr( "voice.iraqi.%s.%s", pszTag, GetVoiceSuffix() ) );
	m_flNextVoiceT = now + ((flGap >= 0.0f) ? flGap : npc_irg_voice_gap.GetFloat());
	return true;
}

bool CNPC_IRG::IsHeavyThreat( CBaseEntity *pEnemy ) const
{
	return pEnemy && (FClassnameIs( pEnemy, "npc_strider" ) || FClassnameIs( pEnemy, "npc_combinegunship" ) ||
		FClassnameIs( pEnemy, "npc_helicopter" ) || FClassnameIs( pEnemy, "npc_combinedropship" ) || FClassnameIs( pEnemy, "npc_t72" ));
}

void CNPC_IRG::OnStartSchedule( int scheduleType )
{
	BaseClass::OnStartSchedule( scheduleType );

	const float now = gpGlobals->curtime;

	if ( scheduleType == SCHED_IRG_AMBUSH_HOLD )
	{
		PlayIrgVoice( (RandomFloat( 0.0f, 1.0f ) < 0.5f) ? "stealth" : "holdfire", false, 4.5f );
	}
	else if ( scheduleType == SCHED_IRG_FLANK_STEALTH )
	{
		Vector vecRight;
		GetVectors( NULL, &vecRight, NULL );
		Vector vecToGoal = m_Tactics.GetTacticalGoal() - GetAbsOrigin();
		vecToGoal.z = 0.0f;
		const float flSide = vecToGoal.Dot( vecRight );
		if ( flSide < 0.0f )
			PlayIrgVoice( (RandomFloat( 0.0f, 1.0f ) < 0.5f) ? "flankleft" : "doing.flankleft", false, 4.0f );
		else
			PlayIrgVoice( "flankright", false, 4.0f );
	}
	else if ( scheduleType == SCHED_IRG_FADE_REPOSITION || scheduleType == SCHED_COMBINE_TACTICS_FALLBACK )
	{
		PlayIrgVoice( (RandomFloat( 0.0f, 1.0f ) < 0.6f) ? "takecover" : "moving", false, 3.8f );
	}
	else if ( scheduleType == SCHED_COMBINE_TACTICS_MOVE || scheduleType == SCHED_COMBINE_TACTICS_MOVE_AIM )
	{
		PlayIrgVoice( (RandomFloat( 0.0f, 1.0f ) < 0.5f) ? "move" : "moving", false, 4.5f );
	}
	else if ( scheduleType == SCHED_COMBINE_TACTICS_HOLD_LKP )
	{
		PlayIrgVoice( "defend", false, 5.5f );
	}
	else if ( scheduleType == SCHED_RANGE_ATTACK1 || scheduleType == SCHED_COMBINE_RANGE_ATTACK1 )
	{
		if ( m_Tactics.HasIrgSurpriseBonus() )
			PlayIrgVoice( (RandomFloat( 0.0f, 1.0f ) < 0.25f) ? "allahuakbar" : "attack", true, 3.0f );
		else if ( m_Tactics.IsIrgDiversion() && now >= m_flNextDiversionVoiceT )
		{
			m_flNextDiversionVoiceT = now + 5.0f;
			PlayIrgVoice( "coveringfire", false, 4.0f );
		}
	}
	else if ( scheduleType == SCHED_COMBINE_PRESS_ATTACK || scheduleType == SCHED_COMBINE_ASSAULT )
	{
		PlayIrgVoice( (RandomFloat( 0.0f, 1.0f ) < 0.3f) ? "allahuakbar" : "capturing", false, 4.5f );
	}
}

void CNPC_IRG::OnListened( void )
{
	BaseClass::OnListened();

	if ( HasCondition( COND_HEAR_DANGER ) )
		PlayIrgVoice( "takecover", true, 2.5f );
	else if ( GetState() == NPC_STATE_COMBAT && m_Tactics.GetSuppression() >= 70.0f && !m_bHeavyWarnSpoken )
	{
		m_bHeavyWarnSpoken = true;
		PlayIrgVoice( "thatssuicide", false, 8.0f );
	}
}

void CNPC_IRG::UpdateVoice()
{
	if ( HasCondition( COND_ENEMY_DEAD ) )
	{
		if ( !m_bKillSpoken )
		{
			m_bKillSpoken = true;
			PlayIrgVoice( (RandomFloat( 0.0f, 1.0f ) < 0.5f) ? "clear" : "secure", false, 4.5f );
		}
	}
	else
	{
		m_bKillSpoken = false;
	}

	if ( GetState() != NPC_STATE_COMBAT )
		m_bHeavyWarnSpoken = false;
}

void CNPC_IRG::FoundEnemySound( CBaseEntity *pEnemy )
{
	if ( IsHeavyThreat( pEnemy ) )
	{
		PlayIrgVoice( "thatssuicide", true, 6.0f );
		return;
	}

	if ( m_Tactics.IsIrgAmbushHolding() )
		PlayIrgVoice( "stealth", false, 4.5f );
	else
		PlayIrgVoice( "attack", false, 4.0f );
}

void CNPC_IRG::LostEnemySound( CBaseEntity * /*pEnemy*/ )
{
	PlayIrgVoice( "secure", false, 6.0f );
}

void CNPC_IRG::AlertSound( void )
{
	PlayIrgVoice( "ready", false, 5.5f );
}

void CNPC_IRG::IdleSound( void )
{
	if ( gpGlobals->curtime < m_flNextIdleTalkT )
		return;
	m_flNextIdleTalkT = gpGlobals->curtime + RandomFloat( 18.0f, 45.0f );
	PlayIrgVoice( (RandomFloat( 0.0f, 1.0f ) < 0.5f) ? "standingby" : "ready", false, 5.0f );
}

void CNPC_IRG::PainSound( const CTakeDamageInfo & /*info*/ )
{
	if ( GetFlags() & FL_DISSOLVING )
		return;
	PlayIrgVoice( "returnfire", true, 2.2f );
}

void CNPC_IRG::DeathSound( const CTakeDamageInfo & /*info*/ )
{
	PlayIrgVoice( "takecover", true, 1.0f );
}

void CNPC_IRG::NotifyDeadFriend( CBaseEntity *pFriend )
{
	BaseClass::NotifyDeadFriend( pFriend );

	if ( !pFriend || FClassnameIs( pFriend, "npc_manhack" ) )
		return;

	const bool bLowSquad = (!GetSquad() || GetSquad()->NumMembers() <= 2);
	PlayIrgVoice( bLowSquad ? "reinforce" : "regroup", true, 2.5f );
}

void CNPC_IRG::FollowSound()
{
	PlayIrgVoice( "ready", true, 2.0f );
}

void CNPC_IRG::StopFollowSound()
{
	PlayIrgVoice( "standingby", true, 2.0f );
}

int CNPC_IRG::DrawDebugTextOverlays( void )
{
	int text_offset = BaseClass::DrawDebugTextOverlays();

	if ( m_debugOverlays & OVERLAY_TEXT_BIT )
	{
		char tempstr[256];
		Q_snprintf( tempstr, sizeof( tempstr ), "IRG: grp0%d voice=%s suppr=%.0f%s%s%s",
			m_iGroup, GetVoiceSuffix(), m_Tactics.GetSuppression(),
			m_Tactics.IsIrgAmbushHolding() ? " [AMBUSH]" : "",
			m_Tactics.IsIrgDiversion() ? " [DIVERT]" : "",
			m_Tactics.IsIrgFlanking() ? " [FLANK]" : "" );
		EntityText( text_offset, tempstr, 0 );
		text_offset++;
	}
	return text_offset;
}

//-----------------------------------------------------------------------------
// Custom Schedules (Navmesh-Only)
//-----------------------------------------------------------------------------
AI_BEGIN_CUSTOM_NPC( npc_irg, CNPC_IRG )

	DECLARE_TASK( TASK_IRG_AMBUSH_WAIT )
	DECLARE_TASK( TASK_IRG_SNEAK_MOVE )

	DECLARE_CONDITION( COND_IRG_AMBUSH_SPRUNG )

	//=========================================================
	// SCHED_IRG_AMBUSH_HOLD
	// Hold crouched concealment outside enemy sight cone before springing
	//=========================================================
	DEFINE_SCHEDULE
	(
		SCHED_IRG_AMBUSH_HOLD,

		"	Tasks"
		"		TASK_STOP_MOVING				0"
		"		TASK_COMBINE_TACTICS_ARRIVE		0"
		"		TASK_COMBINE_TACTICS_FACE_LKP	0"
		"		TASK_IRG_AMBUSH_WAIT			1.8"
		""
		"	Interrupts"
		"		COND_IRG_AMBUSH_SPRUNG"
		"		COND_NEW_ENEMY"
		"		COND_ENEMY_DEAD"
		"		COND_CAN_MELEE_ATTACK1"
		"		COND_HEAR_DANGER"
		"		COND_HEAR_MOVE_AWAY"
		"		COND_LIGHT_DAMAGE"
		"		COND_HEAVY_DAMAGE"
	)

	//=========================================================
	// SCHED_IRG_FLANK_STEALTH
	// Route stealthily along occluded Detour nav flank path
	//=========================================================
	DEFINE_SCHEDULE
	(
		SCHED_IRG_FLANK_STEALTH,

		"	Tasks"
		"		TASK_SET_FAIL_SCHEDULE			SCHEDULE:SCHED_COMBINE_TAKE_COVER1"
		"		TASK_COMBINE_TACTICS_SET_GOAL	0"
		"		TASK_RUN_PATH					0"
		"		TASK_WAIT_FOR_MOVEMENT			0"
		"		TASK_COMBINE_TACTICS_ARRIVE		0"
		"		TASK_COMBINE_TACTICS_FACE_LKP	0"
		""
		"	Interrupts"
		"		COND_HEAR_DANGER"
		"		COND_HEAR_MOVE_AWAY"
		"		COND_CAN_MELEE_ATTACK1"
		"		COND_NO_PRIMARY_AMMO"
		"		COND_ENEMY_DEAD"
		"		COND_LIGHT_DAMAGE"
		"		COND_HEAVY_DAMAGE"
	)

	//=========================================================
	// SCHED_IRG_FADE_REPOSITION
	// Break contact early and sprint to a fresh lateral cover angle
	//=========================================================
	DEFINE_SCHEDULE
	(
		SCHED_IRG_FADE_REPOSITION,

		"	Tasks"
		"		TASK_SET_FAIL_SCHEDULE			SCHEDULE:SCHED_COMBINE_TAKE_COVER1"
		"		TASK_COMBINE_TACTICS_SET_GOAL	0"
		"		TASK_RUN_PATH					0"
		"		TASK_WAIT_FOR_MOVEMENT			0"
		"		TASK_COMBINE_TACTICS_ARRIVE		0"
		"		TASK_COMBINE_TACTICS_FACE_LKP	0"
		""
		"	Interrupts"
		"		COND_HEAR_DANGER"
		"		COND_HEAR_MOVE_AWAY"
		"		COND_CAN_MELEE_ATTACK1"
		"		COND_ENEMY_DEAD"
	)

AI_END_CUSTOM_NPC()
