//=============================================================================//
// Purpose: npc_us_soldier - USMC Fireteam Soldier (Entropy : Zero 2 / Mapbase)
//
// Driven by TACTICS_DOCTRINE_USMC in hlz/ai_tactics:
//   - Support (M249 SAW / M14) establishes Base-of-Fire suppression
//   - Assault (M16A4/M16M203/M4) & Engineer (M4/M4MED/M1014) bound cover-to-cover,
//     flank pinned enemies, and flush entrenched positions with M67 grenades
//   - Full ACT_INS_* translation for player_animations.mdl + pose params
//   - Cycle-driven gunfire, reloads, and anim_attachment_LH grenade release
//   - Authentic voice.usmc.* combat & fireteam radio callouts
//=============================================================================//

#include "cbase.h"
#include "ai_hull.h"
#include "ai_squad.h"
#include "ai_memory.h"
#include "ai_navigator.h"
#include "ai_motor.h"
#include "soundent.h"
#include "npcevent.h"
#include "basecombatweapon.h"
#include "basegrenade_shared.h"
#include "grenade_frag.h"
#include "activitylist.h"
#include "filesystem.h"
#include "npc_combine.h"
#include "npc_us_soldier.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

LINK_ENTITY_TO_CLASS(npc_us_soldier, CNPC_USSoldier);

#define USMC_M2U				52.49f
#define USMC_GRENADE_TIMER		3.5f

static inline int UsmcClampI(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline float UsmcClampF(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

static inline Vector UsmcSafeNormalized(const Vector& v)
{
	Vector out = v;
	float len = out.Length();
	if (len > 1e-4f)
		out /= len;
	else
		out = vec3_origin;
	return out;
}

extern ConVar sk_combine_s_health;
extern ConVar sk_combine_s_kick;

//-----------------------------------------------------------------------------
// ConVars
//-----------------------------------------------------------------------------
ConVar npc_us_soldier_combine_ally("npc_us_soldier_combine_ally", "1", FCVAR_NONE, "1 = US soldiers classify as CLASS_COMBINE and fight alongside Combine against Player and IRG.");
ConVar npc_us_soldier_random_roles("npc_us_soldier_random_roles", "1", FCVAR_ARCHIVE, "1 = weighted random Assault/Support/Engineer role when usrole is unset; 0 = Assault.");
ConVar npc_us_soldier_voice("npc_us_soldier_voice", "1", FCVAR_NONE, "1 = enable voice.usmc.* callouts.");
ConVar npc_us_soldier_voice_gap("npc_us_soldier_voice_gap", "2.4", FCVAR_NONE, "Minimum seconds between non-critical USMC voice lines per soldier.");
ConVar npc_us_soldier_health("npc_us_soldier_health", "85", FCVAR_NONE, "US soldier health (0 = match sk_combine_s_health).");
ConVar npc_us_soldier_auto_squad("npc_us_soldier_auto_squad", "1", FCVAR_NONE, "1 = unsquadded US soldiers auto-group into fireteams.");
ConVar npc_us_soldier_auto_squad_range("npc_us_soldier_auto_squad_range", "30", FCVAR_NONE, "Metres: search range for US fireteam auto-squad.");
ConVar npc_us_soldier_auto_squad_max("npc_us_soldier_auto_squad_max", "6", FCVAR_NONE, "Max members in a US auto-squad.");
ConVar npc_us_soldier_investigate_following("npc_us_soldier_investigate_following", "0", FCVAR_NONE, "1 = US soldiers following a leader still investigate distant combat sounds.");

//-----------------------------------------------------------------------------
// Role Models & US-Only Insurgency Weapon Kits (Grenades NEVER primary!)
//-----------------------------------------------------------------------------
static const char* s_pszUsmcRoleModels[US_ROLE_COUNT] =
{
	"models/player/us_rifleman.mdl",
	"models/player/us_support.mdl",
	"models/player/us_engineer.mdl"
};

static const char* s_pszUsmcRoleNames[US_ROLE_COUNT] =
{
	"Assault",
	"Support",
	"Engineer"
};

struct UsmcKitEntry_t
{
	const char* pszWeapon;
	int iWeight;
	int iFrags;
};

static const UsmcKitEntry_t s_UsmcAssaultKit[] =
{
	{ "weapon_ins_m16a4",	42, 2 },
	{ "weapon_ins_m4",		28, 2 },
	{ "weapon_ins_m16m203",	18, 2 },
	{ "weapon_ins_m14",		12, 1 }
};

static const UsmcKitEntry_t s_UsmcSupportKit[] =
{
	{ "weapon_ins_m249",	100, 1 }
};

static const UsmcKitEntry_t s_UsmcEngineerKit[] =
{
	{ "weapon_ins_m4",		40, 2 },
	{ "weapon_ins_m4med",	30, 2 },
	{ "weapon_ins_m1014",	30, 2 }
};

static const char* s_pszUsmcSidearms[] =
{
	"weapon_ins_m9",
	"weapon_ins_1911"
};

//-----------------------------------------------------------------------------
// Exact Active voice.usmc.* Soundscript Tags
//-----------------------------------------------------------------------------
static const char* s_pszUsmcVoiceTags[] =
{
	"standingby",
	"reinforce",
	"capturing",
	"attack",
	"defend",
	"secure",
	"move",
	"guard",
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
	"done.flankleft",
	"cannot.flankleft",
	"doing.flankright",
	"done.flankright",
	"cannot.flankright",
	"doing.moving",
	"done.moving",
	"cannot.moving",
	"doing.takecover",
	"done.takecover",
	"cannot.takecover",
	"doing.coveringfire",
	"done.coveringfire",
	"cannot.coveringfire",
	"doing.holdfire",
	"done.holdfire",
	"cannot.holdfire",
	"doing.returnfire",
	"done.returnfire",
	"cannot.returnfire",
	"reloading",
	"hit",
	"outofammo",
	"fragout",
	"defending",
	"attacking",
	"guarding",
	"flankingright",
	"help",
	"moveout"
};

//-----------------------------------------------------------------------------
// Custom Insurgency Activity Registry (safe even if ai_activity.h defines ACT_INS_*)
//-----------------------------------------------------------------------------
#define USMC_INS_ACT_LIST( _ ) \
	_( SPRINT, "ACT_INS_SPRINT" ) \
	_( IDLE_M16, "ACT_INS_IDLE_M16" ) \
	_( AIM_M16, "ACT_INS_AIM_M16" ) \
	_( WALK_M16, "ACT_INS_WALK_M16" ) \
	_( RUN_M16, "ACT_INS_RUN_M16" ) \
	_( RELOAD_M16, "ACT_INS_RELOAD_M16" ) \
	_( ATTACK_IDLE_M16, "ACT_INS_ATTACK_IDLE_M16" ) \
	_( ATTACK_AIM_M16, "ACT_INS_ATTACK_AIM_M16" ) \
	_( ATTACK_WALK_M16, "ACT_INS_ATTACK_WALK_M16" ) \
	_( ATTACK_RUN_M16, "ACT_INS_ATTACK_RUN_M16" ) \
	_( IDLE_CROUCH_M16, "ACT_INS_IDLE_CROUCH_M16" ) \
	_( AIM_CROUCH_M16, "ACT_INS_AIM_CROUCH_M16" ) \
	_( WALK_CROUCH_M16, "ACT_INS_WALK_CROUCH_M16" ) \
	_( RUN_CROUCH_M16, "ACT_INS_RUN_CROUCH_M16" ) \
	_( RELOAD_CROUCH_M16, "ACT_INS_RELOAD_CROUCH_M16" ) \
	_( ATTACK_IDLE_CROUCH_M16, "ACT_INS_ATTACK_IDLE_CROUCH_M16" ) \
	_( ATTACK_AIM_CROUCH_M16, "ACT_INS_ATTACK_AIM_CROUCH_M16" ) \
	_( ATTACK_WALK_CROUCH_M16, "ACT_INS_ATTACK_WALK_CROUCH_M16" ) \
	_( ATTACK_RUN_CROUCH_M16, "ACT_INS_ATTACK_RUN_CROUCH_M16" ) \
	_( JUMP_M16, "ACT_INS_JUMP_M16" ) \
	_( IDLE_M249, "ACT_INS_IDLE_M249" ) \
	_( AIM_M249, "ACT_INS_AIM_M249" ) \
	_( WALK_M249, "ACT_INS_WALK_M249" ) \
	_( RUN_M249, "ACT_INS_RUN_M249" ) \
	_( RELOAD_M249, "ACT_INS_RELOAD_M249" ) \
	_( ATTACK_IDLE_M249, "ACT_INS_ATTACK_IDLE_M249" ) \
	_( ATTACK_AIM_M249, "ACT_INS_ATTACK_AIM_M249" ) \
	_( ATTACK_WALK_M249, "ACT_INS_ATTACK_WALK_M249" ) \
	_( ATTACK_RUN_M249, "ACT_INS_ATTACK_RUN_M249" ) \
	_( IDLE_CROUCH_M249, "ACT_INS_IDLE_CROUCH_M249" ) \
	_( AIM_CROUCH_M249, "ACT_INS_AIM_CROUCH_M249" ) \
	_( WALK_CROUCH_M249, "ACT_INS_WALK_CROUCH_M249" ) \
	_( RUN_CROUCH_M249, "ACT_INS_RUN_CROUCH_M249" ) \
	_( RELOAD_CROUCH_M249, "ACT_INS_RELOAD_CROUCH_M249" ) \
	_( ATTACK_IDLE_CROUCH_M249, "ACT_INS_ATTACK_IDLE_CROUCH_M249" ) \
	_( ATTACK_AIM_CROUCH_M249, "ACT_INS_ATTACK_AIM_CROUCH_M249" ) \
	_( ATTACK_WALK_CROUCH_M249, "ACT_INS_ATTACK_WALK_CROUCH_M249" ) \
	_( ATTACK_RUN_CROUCH_M249, "ACT_INS_ATTACK_RUN_CROUCH_M249" ) \
	_( JUMP_M249, "ACT_INS_JUMP_M249" ) \
	_( IDLE_SHOTGUN, "ACT_INS_IDLE_SHOTGUN" ) \
	_( AIM_SHOTGUN, "ACT_INS_AIM_SHOTGUN" ) \
	_( WALK_SHOTGUN, "ACT_INS_WALK_SHOTGUN" ) \
	_( RUN_SHOTGUN, "ACT_INS_RUN_SHOTGUN" ) \
	_( RELOAD_SHOTGUN, "ACT_INS_RELOAD_SHOTGUN" ) \
	_( ATTACK_IDLE_SHOTGUN, "ACT_INS_ATTACK_IDLE_SHOTGUN" ) \
	_( ATTACK_AIM_SHOTGUN, "ACT_INS_ATTACK_AIM_SHOTGUN" ) \
	_( ATTACK_WALK_SHOTGUN, "ACT_INS_ATTACK_WALK_SHOTGUN" ) \
	_( ATTACK_RUN_SHOTGUN, "ACT_INS_ATTACK_RUN_SHOTGUN" ) \
	_( IDLE_CROUCH_SHOTGUN, "ACT_INS_IDLE_CROUCH_SHOTGUN" ) \
	_( AIM_CROUCH_SHOTGUN, "ACT_INS_AIM_CROUCH_SHOTGUN" ) \
	_( WALK_CROUCH_SHOTGUN, "ACT_INS_WALK_CROUCH_SHOTGUN" ) \
	_( RUN_CROUCH_SHOTGUN, "ACT_INS_RUN_CROUCH_SHOTGUN" ) \
	_( RELOAD_CROUCH_SHOTGUN, "ACT_INS_RELOAD_CROUCH_SHOTGUN" ) \
	_( ATTACK_IDLE_CROUCH_SHOTGUN, "ACT_INS_ATTACK_IDLE_CROUCH_SHOTGUN" ) \
	_( ATTACK_AIM_CROUCH_SHOTGUN, "ACT_INS_ATTACK_AIM_CROUCH_SHOTGUN" ) \
	_( ATTACK_WALK_CROUCH_SHOTGUN, "ACT_INS_ATTACK_WALK_CROUCH_SHOTGUN" ) \
	_( ATTACK_RUN_CROUCH_SHOTGUN, "ACT_INS_ATTACK_RUN_CROUCH_SHOTGUN" ) \
	_( JUMP_SHOTGUN, "ACT_INS_JUMP_SHOTGUN" ) \
	_( IDLE_SKS, "ACT_INS_IDLE_SKS" ) \
	_( AIM_SKS, "ACT_INS_AIM_SKS" ) \
	_( WALK_SKS, "ACT_INS_WALK_SKS" ) \
	_( RUN_SKS, "ACT_INS_RUN_SKS" ) \
	_( RELOAD_SKS, "ACT_INS_RELOAD_SKS" ) \
	_( ATTACK_IDLE_SKS, "ACT_INS_ATTACK_IDLE_SKS" ) \
	_( ATTACK_AIM_SKS, "ACT_INS_ATTACK_AIM_SKS" ) \
	_( ATTACK_WALK_SKS, "ACT_INS_ATTACK_WALK_SKS" ) \
	_( ATTACK_RUN_SKS, "ACT_INS_ATTACK_RUN_SKS" ) \
	_( IDLE_CROUCH_SKS, "ACT_INS_IDLE_CROUCH_SKS" ) \
	_( AIM_CROUCH_SKS, "ACT_INS_AIM_CROUCH_SKS" ) \
	_( WALK_CROUCH_SKS, "ACT_INS_WALK_CROUCH_SKS" ) \
	_( RUN_CROUCH_SKS, "ACT_INS_RUN_CROUCH_SKS" ) \
	_( RELOAD_CROUCH_SKS, "ACT_INS_RELOAD_CROUCH_SKS" ) \
	_( ATTACK_IDLE_CROUCH_SKS, "ACT_INS_ATTACK_IDLE_CROUCH_SKS" ) \
	_( ATTACK_AIM_CROUCH_SKS, "ACT_INS_ATTACK_AIM_CROUCH_SKS" ) \
	_( ATTACK_WALK_CROUCH_SKS, "ACT_INS_ATTACK_WALK_CROUCH_SKS" ) \
	_( ATTACK_RUN_CROUCH_SKS, "ACT_INS_ATTACK_RUN_CROUCH_SKS" ) \
	_( JUMP_SKS, "ACT_INS_JUMP_SKS" ) \
	_( IDLE_PISTOL, "ACT_INS_IDLE_PISTOL" ) \
	_( AIM_PISTOL, "ACT_INS_AIM_PISTOL" ) \
	_( WALK_PISTOL, "ACT_INS_WALK_PISTOL" ) \
	_( RUN_PISTOL, "ACT_INS_RUN_PISTOL" ) \
	_( RELOAD_PISTOL, "ACT_INS_RELOAD_PISTOL" ) \
	_( ATTACK_IDLE_PISTOL, "ACT_INS_ATTACK_IDLE_PISTOL" ) \
	_( ATTACK_AIM_PISTOL, "ACT_INS_ATTACK_AIM_PISTOL" ) \
	_( ATTACK_WALK_PISTOL, "ACT_INS_ATTACK_WALK_PISTOL" ) \
	_( ATTACK_RUN_PISTOL, "ACT_INS_ATTACK_RUN_PISTOL" ) \
	_( IDLE_CROUCH_PISTOL, "ACT_INS_IDLE_CROUCH_PISTOL" ) \
	_( AIM_CROUCH_PISTOL, "ACT_INS_AIM_CROUCH_PISTOL" ) \
	_( WALK_CROUCH_PISTOL, "ACT_INS_WALK_CROUCH_PISTOL" ) \
	_( RUN_CROUCH_PISTOL, "ACT_INS_RUN_CROUCH_PISTOL" ) \
	_( RELOAD_CROUCH_PISTOL, "ACT_INS_RELOAD_CROUCH_PISTOL" ) \
	_( ATTACK_IDLE_CROUCH_PISTOL, "ACT_INS_ATTACK_IDLE_CROUCH_PISTOL" ) \
	_( ATTACK_AIM_CROUCH_PISTOL, "ACT_INS_ATTACK_AIM_CROUCH_PISTOL" ) \
	_( ATTACK_WALK_CROUCH_PISTOL, "ACT_INS_ATTACK_WALK_CROUCH_PISTOL" ) \
	_( ATTACK_RUN_CROUCH_PISTOL, "ACT_INS_ATTACK_RUN_CROUCH_PISTOL" ) \
	_( JUMP_PISTOL, "ACT_INS_JUMP_PISTOL" ) \
	_( ATTACK_IDLE_GRENADE, "ACT_INS_ATTACK_IDLE_GRENADE" ) \
	_( ATTACK_IDLE_CROUCH_GRENADE, "ACT_INS_ATTACK_IDLE_CROUCH_GRENADE" ) \
	_( ATTACK_WALK_GRENADE, "ACT_INS_ATTACK_WALK_GRENADE" ) \
	_( ATTACK_RUN_GRENADE, "ACT_INS_ATTACK_RUN_GRENADE" ) \
	_( ATTACK_RUN_CROUCH_GRENADE, "ACT_INS_ATTACK_RUN_CROUCH_GRENADE" ) \
	_( JUMP_GRENADE, "ACT_INS_JUMP_GRENADE" ) \
	_( ATTACK_IDLE_KNIFE, "ACT_INS_ATTACK_IDLE_KNIFE" ) \
	_( ATTACK_IDLE_CROUCH_KNIFE, "ACT_INS_ATTACK_IDLE_CROUCH_KNIFE" )

#define USMC_DEFINE_ACT_VAR( var, name ) static Activity s_ActIns_##var = ACT_INVALID;
USMC_INS_ACT_LIST(USMC_DEFINE_ACT_VAR)
#undef USMC_DEFINE_ACT_VAR

static void EnsureUsmcActivities()
{
	if (s_ActIns_IDLE_M16 != ACT_INVALID && ActivityList_IndexForName("ACT_INS_IDLE_M16") != ACT_INVALID)
		return;

#define USMC_REG_ACT( var, name ) s_ActIns_##var = (Activity)ActivityList_RegisterPrivateActivity( name );
	USMC_INS_ACT_LIST(USMC_REG_ACT)
#undef USMC_REG_ACT
}

enum UsmcAnimFamily_t
{
	USMC_ANIM_M16 = 0,
	USMC_ANIM_M249,
	USMC_ANIM_SHOTGUN,
	USMC_ANIM_SKS,
	USMC_ANIM_PISTOL
};

static UsmcAnimFamily_t GetUsmcAnimFamily(CBaseCombatWeapon* pWep)
{
	if (!pWep)
		return USMC_ANIM_M16;

	if (FClassnameIs(pWep, "weapon_ins_m249") || FClassnameIs(pWep, "weapon_ins_rpk"))
		return USMC_ANIM_M249;

	if (FClassnameIs(pWep, "weapon_ins_m1014") || FClassnameIs(pWep, "weapon_ins_toz") || FClassnameIs(pWep, "weapon_shotgun"))
		return USMC_ANIM_SHOTGUN;

	if (FClassnameIs(pWep, "weapon_ins_m14") || FClassnameIs(pWep, "weapon_ins_sks") ||
		FClassnameIs(pWep, "weapon_ins_svd") || FClassnameIs(pWep, "weapon_ins_l42a1"))
		return USMC_ANIM_SKS;

	if (FClassnameIs(pWep, "weapon_ins_m9") || FClassnameIs(pWep, "weapon_ins_1911") ||
		FClassnameIs(pWep, "weapon_ins_makarov") || FClassnameIs(pWep, "weapon_pistol"))
		return USMC_ANIM_PISTOL;

	return USMC_ANIM_M16;
}

static const UsmcKitEntry_t* PickWeightedKit(const UsmcKitEntry_t* pEntries, int nCount)
{
	int total = 0;
	for (int i = 0; i < nCount; ++i)
		total += pEntries[i].iWeight;

	int roll = RandomInt(0, MAX(1, total) - 1);
	for (int i = 0; i < nCount; ++i)
	{
		if (roll < pEntries[i].iWeight)
			return &pEntries[i];
		roll -= pEntries[i].iWeight;
	}
	return &pEntries[0];
}

//-----------------------------------------------------------------------------
// DataDesc
//-----------------------------------------------------------------------------
BEGIN_DATADESC(CNPC_USSoldier)
DEFINE_KEYFIELD(m_iRole, FIELD_INTEGER, "usrole"),
DEFINE_KEYFIELD(m_iAutoSquad, FIELD_INTEGER, "usautosquad"),
DEFINE_KEYFIELD(m_iSkinOverride, FIELD_INTEGER, "usskin"),

DEFINE_FIELD(m_iszPrimary, FIELD_STRING),
DEFINE_FIELD(m_iszSidearm, FIELD_STRING),
DEFINE_FIELD(m_iChosenSkin, FIELD_INTEGER),
DEFINE_FIELD(m_iLastProficiency, FIELD_INTEGER),
DEFINE_FIELD(m_flSkill, FIELD_FLOAT),
DEFINE_FIELD(m_iUsmcShotsLeft, FIELD_INTEGER),
DEFINE_FIELD(m_flUsmcShotDelay, FIELD_FLOAT),
DEFINE_FIELD(m_iUsmcKickDamage, FIELD_INTEGER),
DEFINE_FIELD(m_flNextShotT, FIELD_TIME),
DEFINE_FIELD(m_flNextMoveFireT, FIELD_TIME),
DEFINE_FIELD(m_flReloadFallbackT, FIELD_TIME),
DEFINE_FIELD(m_bGrenadeThrownThisSeq, FIELD_BOOLEAN),
DEFINE_FIELD(m_bMeleeHitApplied, FIELD_BOOLEAN),
DEFINE_FIELD(m_flNextWeaponCheckT, FIELD_TIME),
DEFINE_FIELD(m_flPistolNearT, FIELD_TIME),
DEFINE_FIELD(m_flNextAutoSquadT, FIELD_TIME),
DEFINE_FIELD(m_flNextVoiceT, FIELD_TIME),
DEFINE_FIELD(m_flNextIdleTalkT, FIELD_TIME),
DEFINE_FIELD(m_flNextSupprVoiceT, FIELD_TIME),
DEFINE_FIELD(m_bKillSpoken, FIELD_BOOLEAN),
DEFINE_FIELD(m_bOutOfAmmoSpoken, FIELD_BOOLEAN),
DEFINE_FIELD(m_bWasFlanking, FIELD_BOOLEAN),
DEFINE_FIELD(m_flLastFlankSide, FIELD_FLOAT),
END_DATADESC()

//-----------------------------------------------------------------------------
// Constructor & Allegiances
//-----------------------------------------------------------------------------
CNPC_USSoldier::CNPC_USSoldier()
{
	m_iRole = -1;
	m_iAutoSquad = -1;
	m_iSkinOverride = -1;
	m_iszPrimary = NULL_STRING;
	m_iszSidearm = NULL_STRING;
	m_iChosenSkin = -1;
	m_iLastProficiency = -1;
	m_flSkill = 1.0f;

	m_iUsmcShotsLeft = 0;
	m_flUsmcShotDelay = 0.1f;
	m_iUsmcKickDamage = 12;
	m_flNextShotT = 0.0f;
	m_flNextMoveFireT = 0.0f;
	m_flReloadFallbackT = 0.0f;
	m_bGrenadeThrownThisSeq = false;
	m_bMeleeHitApplied = false;

	m_flNextWeaponCheckT = 0.0f;
	m_flPistolNearT = 0.0f;
	m_flNextAutoSquadT = 0.0f;
	m_flNextVoiceT = 0.0f;
	m_flNextIdleTalkT = 0.0f;
	m_flNextSupprVoiceT = 0.0f;
	m_bKillSpoken = false;
	m_bOutOfAmmoSpoken = false;
	m_bWasFlanking = false;
	m_flLastFlankSide = 0.0f;

	if (!npc_us_soldier_combine_ally.GetBool())
		AddSpawnFlags(SF_COMBINE_COMMANDABLE | SF_COMBINE_REGENERATE);
}

Class_T CNPC_USSoldier::Classify(void)
{
	if (npc_us_soldier_combine_ally.GetBool())
		return CLASS_COMBINE;
	return CLASS_PLAYER_ALLY;
}

bool CNPC_USSoldier::CanBePlayerSquadmate()
{
	return !npc_us_soldier_combine_ally.GetBool();
}

TacticalRole_t CNPC_USSoldier::GetDefaultTacticalRole() const
{
	CNPC_USSoldier* pMutable = const_cast<CNPC_USSoldier*>(this);
	CBaseCombatWeapon* pWep = pMutable->GetActiveWeapon();

	if (m_iRole == US_ROLE_SUPPORT || (pWep && FClassnameIs(pWep, "weapon_ins_m249")))
		return TACTICAL_ROLE_SUPPORT;

	if (pWep)
	{
		if (FClassnameIs(pWep, "weapon_ins_m1014") || FClassnameIs(pWep, "weapon_shotgun"))
			return TACTICAL_ROLE_BREACHER;
		if (FClassnameIs(pWep, "weapon_ins_m14"))
			return TACTICAL_ROLE_OVERWATCH;
	}

	return TACTICAL_ROLE_ASSAULT;
}

bool CNPC_USSoldier::UsesCustomTactics() const
{
	return !HasSpawnFlags(SF_NPC_USE_VANILLA_TACTICS) && BaseClass::UsesCustomTactics();
}

int CNPC_USSoldier::TranslateTacticalActionToSchedule(TacticalAction_t action)
{
	switch (action)
	{
	case TACTIC_ACT_RELOAD_COVER:
		return SCHED_USMC_RELOAD_COVER;

	default:
		return BaseClass::TranslateTacticalActionToSchedule(action);
	}
}

int CNPC_USSoldier::SelectCustomDoctrineSchedule(void)
{
	if (!UsesCustomTactics())
		return SCHED_NONE;

	return TranslateTacticalActionToSchedule(m_Tactics.EvaluateTacticalAction());
}

//-----------------------------------------------------------------------------
// Role, Model, Kit & Randomized Appearance
//-----------------------------------------------------------------------------
void CNPC_USSoldier::SelectRoleAndModel()
{
	if (m_iRole < 0)
	{
		if (m_spawnEquipment != NULL_STRING)
		{
			const char* pszEq = STRING(m_spawnEquipment);
			if (!Q_stricmp(pszEq, "weapon_ins_m249"))
				m_iRole = US_ROLE_SUPPORT;
			else if (!Q_stricmp(pszEq, "weapon_ins_m1014") || !Q_stricmp(pszEq, "weapon_ins_m4med"))
				m_iRole = US_ROLE_ENGINEER;
			else
				m_iRole = US_ROLE_ASSAULT;
		}
		else if (npc_us_soldier_random_roles.GetBool())
		{
			const int roll = RandomInt(0, 99);
			if (roll < 55)
				m_iRole = US_ROLE_ASSAULT;
			else if (roll < 75)
				m_iRole = US_ROLE_SUPPORT;
			else
				m_iRole = US_ROLE_ENGINEER;
		}
		else
		{
			m_iRole = US_ROLE_ASSAULT;
		}
	}
	m_iRole = UsmcClampI(m_iRole, 0, US_ROLE_COUNT - 1);

	if (GetModelName() == NULL_STRING)
		SetModelName(AllocPooledString(s_pszUsmcRoleModels[m_iRole]));
}

void CNPC_USSoldier::SelectDefaultKit()
{
	if (m_iszSidearm == NULL_STRING)
	{
		const char* pszSidearm = (RandomFloat(0.0f, 1.0f) < 0.7f) ? s_pszUsmcSidearms[0] : s_pszUsmcSidearms[1];
		m_iszSidearm = AllocPooledString(pszSidearm);
	}

	if (m_spawnEquipment != NULL_STRING)
		return;

	const UsmcKitEntry_t* pEntry = NULL;
	if (m_iRole == US_ROLE_SUPPORT)
		pEntry = PickWeightedKit(s_UsmcSupportKit, ARRAYSIZE(s_UsmcSupportKit));
	else if (m_iRole == US_ROLE_ENGINEER)
		pEntry = PickWeightedKit(s_UsmcEngineerKit, ARRAYSIZE(s_UsmcEngineerKit));
	else
		pEntry = PickWeightedKit(s_UsmcAssaultKit, ARRAYSIZE(s_UsmcAssaultKit));

	m_spawnEquipment = AllocPooledString(pEntry->pszWeapon);
	if (m_iNumGrenades <= 0)
		m_iNumGrenades = pEntry->iFrags;
}

void CNPC_USSoldier::ApplyRandomAppearance()
{
	if (m_iChosenSkin < 0)
		m_iChosenSkin = (m_iSkinOverride >= 0) ? UsmcClampI(m_iSkinOverride, 0, 11) : RandomInt(0, 11);

	m_nSkin = m_iChosenSkin;

	const int bgCrotch = FindBodygroupByName("Crotch_Protection");
	if (bgCrotch >= 0)
		SetBodygroup(bgCrotch, RandomInt(0, 1));

	const int bgNeck = FindBodygroupByName("Neck_Protection");
	if (bgNeck >= 0)
		SetBodygroup(bgNeck, RandomInt(0, 1));

	const int bgEye = FindBodygroupByName("Eye_Protection");
	if (bgEye >= 0)
		SetBodygroup(bgEye, RandomInt(0, 1));
}

//-----------------------------------------------------------------------------
// Spawn, Precache & PostNPCInit
//-----------------------------------------------------------------------------
void CNPC_USSoldier::Spawn(void)
{
	EnsureUsmcActivities();
	SelectRoleAndModel();
	SelectDefaultKit();

	m_flSkill = RandomFloat(0.9f, 1.25f);
	m_flNextAutoSquadT = gpGlobals->curtime + RandomFloat(0.3f, 1.0f);

	BaseClass::Spawn();

	// Enforce USMC soldier appearance, non-elite state & health
	m_fIsElite = false;
	ApplyRandomAppearance();

	const float flHealth = (npc_us_soldier_health.GetFloat() > 0.0f)
		? npc_us_soldier_health.GetFloat()
		: ((sk_combine_s_health.GetFloat() > 0.0f) ? sk_combine_s_health.GetFloat() : 85.0f);
	SetHealth((int)flHealth);
	SetMaxHealth((int)flHealth);
	m_iUsmcKickDamage = (sk_combine_s_kick.GetFloat() > 0.0f) ? (int)sk_combine_s_kick.GetFloat() : 12;
	SetKickDamage(m_iUsmcKickDamage);

	m_Tactics.SetDoctrine(GetDefaultTacticsDoctrine());
	m_Tactics.SetRole(GetDefaultTacticalRole());
}

void CNPC_USSoldier::Precache(void)
{
	EnsureUsmcActivities();
	SelectRoleAndModel();

	const string_t iszDesiredModel = GetModelName();

	// Precache all 3 role models
	for (int i = 0; i < US_ROLE_COUNT; ++i)
	{
		if (!g_pFullFileSystem || g_pFullFileSystem->FileExists(s_pszUsmcRoleModels[i]))
			PrecacheModel(s_pszUsmcRoleModels[i]);
	}
	if (iszDesiredModel != NULL_STRING)
		PrecacheModel(STRING(iszDesiredModel));

	// Precache US Insurgency weapons & sidearms + frag entity
	for (int i = 0; i < ARRAYSIZE(s_UsmcAssaultKit); ++i)
		UTIL_PrecacheOther(s_UsmcAssaultKit[i].pszWeapon);
	for (int i = 0; i < ARRAYSIZE(s_UsmcSupportKit); ++i)
		UTIL_PrecacheOther(s_UsmcSupportKit[i].pszWeapon);
	for (int i = 0; i < ARRAYSIZE(s_UsmcEngineerKit); ++i)
		UTIL_PrecacheOther(s_UsmcEngineerKit[i].pszWeapon);
	for (int i = 0; i < ARRAYSIZE(s_pszUsmcSidearms); ++i)
		UTIL_PrecacheOther(s_pszUsmcSidearms[i]);
	UTIL_PrecacheOther("weapon_frag");

	// Precache exact active voice.usmc.* soundscripts
	for (int i = 0; i < ARRAYSIZE(s_pszUsmcVoiceTags); ++i)
		PrecacheScriptSound(CFmtStr("voice.usmc.%s.n", s_pszUsmcVoiceTags[i]));
	PrecacheScriptSound("voice.usmc.standingby.f");
	PrecacheScriptSound("voice.usmc.hit.r");
	PrecacheScriptSound("voice.usmc.attacking.r");

	BaseClass::Precache();

	if (iszDesiredModel != NULL_STRING)
		SetModelName(iszDesiredModel);
	m_fIsElite = false;
}

void CNPC_USSoldier::PostNPCInit(void)
{
	BaseClass::PostNPCInit();

	if (!GetActiveWeapon())
		GiveWeapon(AllocPooledString((m_iRole == US_ROLE_SUPPORT) ? "weapon_ins_m249" : ((m_iRole == US_ROLE_ENGINEER) ? "weapon_ins_m4" : "weapon_ins_m16a4")));

	if (GetActiveWeapon())
		m_iszPrimary = AllocPooledString(GetActiveWeapon()->GetClassname());

	const char* pszSide = (m_iszSidearm != NULL_STRING) ? STRING(m_iszSidearm) : "weapon_ins_m9";
	if (!Weapon_OwnsThisType(pszSide))
		GiveWeaponHolstered(AllocPooledString(pszSide));

	const TacticalRole_t role = GetDefaultTacticalRole();
	SetDistLook((role == TACTICAL_ROLE_OVERWATCH) ? 4200.0f : 2800.0f);

	m_Tactics.SetDoctrine(GetDefaultTacticsDoctrine());
	m_Tactics.SetRole(role);
}

//-----------------------------------------------------------------------------
// ACT_INS_* Activity Translation & Pose Parameter Blending
//-----------------------------------------------------------------------------
static Activity UsmcPickActivityByFamily(CAI_BaseNPC* pNPC, UsmcAnimFamily_t fam, Activity aM16, Activity aM249, Activity aShot, Activity aSks, Activity aPistol)
{
	switch (fam)
	{
	case USMC_ANIM_M249:		return pNPC->HaveSequenceForActivity(aM249) ? aM249 : aM16;
	case USMC_ANIM_SHOTGUN:		return pNPC->HaveSequenceForActivity(aShot) ? aShot : aM16;
	case USMC_ANIM_SKS:			return pNPC->HaveSequenceForActivity(aSks) ? aSks : aM16;
	case USMC_ANIM_PISTOL:		return pNPC->HaveSequenceForActivity(aPistol) ? aPistol : aM16;
	default:					return aM16;
	}
}

Activity CNPC_USSoldier::TranslateInsurgencyActivity(Activity eNewActivity)
{
	EnsureUsmcActivities();

	const UsmcAnimFamily_t fam = GetUsmcAnimFamily(GetActiveWeapon());
	const bool bCrouch = IsCrouching();
	const bool bCombatReady = (GetState() == NPC_STATE_COMBAT || GetState() == NPC_STATE_ALERT || GetEnemy() != NULL);

	if (eNewActivity == ACT_DIERAGDOLL || eNewActivity == ACT_DIESIMPLE ||
		eNewActivity == ACT_DIEFORWARD || eNewActivity == ACT_DIEBACKWARD ||
		eNewActivity == ACT_DIEVIOLENT || eNewActivity == ACT_DIE_BARNACLE_SWALLOW)
	{
		return HaveSequenceForActivity(ACT_DIERAGDOLL) ? ACT_DIERAGDOLL : eNewActivity;
	}

	if (eNewActivity == ACT_RANGE_ATTACK2 || eNewActivity == ACT_COMBINE_THROW_GRENADE)
	{
		return bCrouch ? s_ActIns_ATTACK_IDLE_CROUCH_GRENADE : s_ActIns_ATTACK_IDLE_GRENADE;
	}

	if (eNewActivity == ACT_MELEE_ATTACK1 || eNewActivity == ACT_MELEE_ATTACK2)
	{
		return bCrouch ? s_ActIns_ATTACK_IDLE_CROUCH_KNIFE : s_ActIns_ATTACK_IDLE_KNIFE;
	}

	if (eNewActivity == ACT_SPRINT)
	{
		if (HaveSequenceForActivity(s_ActIns_SPRINT))
			return s_ActIns_SPRINT;
		eNewActivity = ACT_RUN;
	}

	if (eNewActivity == ACT_RELOAD || eNewActivity == ACT_RELOAD_SMG1 ||
		eNewActivity == ACT_RELOAD_SHOTGUN || eNewActivity == ACT_RELOAD_PISTOL ||
		eNewActivity == ACT_RELOAD_LOW)
	{
		return bCrouch
			? UsmcPickActivityByFamily(this, fam, s_ActIns_RELOAD_CROUCH_M16, s_ActIns_RELOAD_CROUCH_M249, s_ActIns_RELOAD_CROUCH_SHOTGUN, s_ActIns_RELOAD_CROUCH_SKS, s_ActIns_RELOAD_CROUCH_PISTOL)
			: UsmcPickActivityByFamily(this, fam, s_ActIns_RELOAD_M16, s_ActIns_RELOAD_M249, s_ActIns_RELOAD_SHOTGUN, s_ActIns_RELOAD_SKS, s_ActIns_RELOAD_PISTOL);
	}

	if (eNewActivity == ACT_GESTURE_RANGE_ATTACK1 || eNewActivity == ACT_GESTURE_RANGE_ATTACK_AR2 ||
		eNewActivity == ACT_GESTURE_RANGE_ATTACK_SMG1 || eNewActivity == ACT_GESTURE_RANGE_ATTACK_SHOTGUN ||
		eNewActivity == ACT_GESTURE_RANGE_ATTACK_PISTOL)
	{
		// Only delta-authored sequences may be returned as gestures
		return bCrouch
			? UsmcPickActivityByFamily(this, fam, s_ActIns_ATTACK_RUN_CROUCH_M16, s_ActIns_ATTACK_RUN_CROUCH_M249, s_ActIns_ATTACK_RUN_CROUCH_SHOTGUN, s_ActIns_ATTACK_RUN_CROUCH_SKS, s_ActIns_ATTACK_RUN_CROUCH_PISTOL)
			: UsmcPickActivityByFamily(this, fam, s_ActIns_ATTACK_RUN_M16, s_ActIns_ATTACK_RUN_M249, s_ActIns_ATTACK_RUN_SHOTGUN, s_ActIns_ATTACK_RUN_SKS, s_ActIns_ATTACK_RUN_PISTOL);
	}

	if (eNewActivity == ACT_RANGE_ATTACK1 || eNewActivity == ACT_RANGE_ATTACK_AR2 ||
		eNewActivity == ACT_RANGE_ATTACK_SMG1 || eNewActivity == ACT_RANGE_ATTACK_SHOTGUN ||
		eNewActivity == ACT_RANGE_ATTACK_PISTOL)
	{
		// Pistol's ATTACK_AIM_* is a delta gesture in QC, so hold full-body AIM_* + fire gesture
		if (fam == USMC_ANIM_PISTOL)
			return bCrouch ? s_ActIns_AIM_CROUCH_PISTOL : s_ActIns_ATTACK_IDLE_PISTOL;

		return bCrouch
			? UsmcPickActivityByFamily(this, fam, s_ActIns_ATTACK_AIM_CROUCH_M16, s_ActIns_ATTACK_AIM_CROUCH_M249, s_ActIns_ATTACK_AIM_CROUCH_SHOTGUN, s_ActIns_ATTACK_AIM_CROUCH_SKS, s_ActIns_ATTACK_IDLE_PISTOL)
			: UsmcPickActivityByFamily(this, fam, s_ActIns_ATTACK_AIM_M16, s_ActIns_ATTACK_AIM_M249, s_ActIns_ATTACK_AIM_SHOTGUN, s_ActIns_ATTACK_AIM_SKS, s_ActIns_ATTACK_IDLE_PISTOL);
	}

	if (eNewActivity == ACT_RUN_CROUCH || eNewActivity == ACT_RUN_CROUCH_AIM || eNewActivity == ACT_RUN_CROUCH_RIFLE)
	{
		return UsmcPickActivityByFamily(this, fam, s_ActIns_RUN_CROUCH_M16, s_ActIns_RUN_CROUCH_M249, s_ActIns_RUN_CROUCH_SHOTGUN, s_ActIns_RUN_CROUCH_SKS, s_ActIns_RUN_CROUCH_PISTOL);
	}

	if (eNewActivity == ACT_WALK_CROUCH || eNewActivity == ACT_WALK_CROUCH_AIM || eNewActivity == ACT_WALK_CROUCH_RIFLE)
	{
		return UsmcPickActivityByFamily(this, fam, s_ActIns_WALK_CROUCH_M16, s_ActIns_WALK_CROUCH_M249, s_ActIns_WALK_CROUCH_SHOTGUN, s_ActIns_WALK_CROUCH_SKS, s_ActIns_WALK_CROUCH_PISTOL);
	}

	if (eNewActivity == ACT_CROUCHIDLE || eNewActivity == ACT_CROUCHIDLE_AIM_STIMULATED || eNewActivity == ACT_CROUCHIDLE_AGITATED)
	{
		return bCombatReady
			? UsmcPickActivityByFamily(this, fam, s_ActIns_AIM_CROUCH_M16, s_ActIns_AIM_CROUCH_M249, s_ActIns_AIM_CROUCH_SHOTGUN, s_ActIns_AIM_CROUCH_SKS, s_ActIns_AIM_CROUCH_PISTOL)
			: UsmcPickActivityByFamily(this, fam, s_ActIns_IDLE_CROUCH_M16, s_ActIns_IDLE_CROUCH_M249, s_ActIns_IDLE_CROUCH_SHOTGUN, s_ActIns_IDLE_CROUCH_SKS, s_ActIns_IDLE_CROUCH_PISTOL);
	}

	if (eNewActivity == ACT_RUN || eNewActivity == ACT_RUN_AIM || eNewActivity == ACT_RUN_AIM_RIFLE ||
		eNewActivity == ACT_RUN_RIFLE || eNewActivity == ACT_RUN_PROTECTED ||
		eNewActivity == ACT_RUN_AIM_SHOTGUN || eNewActivity == ACT_RUN_AIM_PISTOL ||
		eNewActivity == ACT_RUN_AGITATED || eNewActivity == ACT_RUN_STEALTH)
	{
		return bCrouch
			? UsmcPickActivityByFamily(this, fam, s_ActIns_RUN_CROUCH_M16, s_ActIns_RUN_CROUCH_M249, s_ActIns_RUN_CROUCH_SHOTGUN, s_ActIns_RUN_CROUCH_SKS, s_ActIns_RUN_CROUCH_PISTOL)
			: UsmcPickActivityByFamily(this, fam, s_ActIns_RUN_M16, s_ActIns_RUN_M249, s_ActIns_RUN_SHOTGUN, s_ActIns_RUN_SKS, s_ActIns_RUN_PISTOL);
	}

	if (eNewActivity == ACT_WALK || eNewActivity == ACT_WALK_AIM || eNewActivity == ACT_WALK_AIM_RIFLE ||
		eNewActivity == ACT_WALK_RIFLE || eNewActivity == ACT_WALK_RELAXED ||
		eNewActivity == ACT_WALK_AIM_SHOTGUN || eNewActivity == ACT_WALK_AIM_PISTOL ||
		eNewActivity == ACT_WALK_AGITATED || eNewActivity == ACT_WALK_STEALTH)
	{
		return bCrouch
			? UsmcPickActivityByFamily(this, fam, s_ActIns_WALK_CROUCH_M16, s_ActIns_WALK_CROUCH_M249, s_ActIns_WALK_CROUCH_SHOTGUN, s_ActIns_WALK_CROUCH_SKS, s_ActIns_WALK_CROUCH_PISTOL)
			: UsmcPickActivityByFamily(this, fam, s_ActIns_WALK_M16, s_ActIns_WALK_M249, s_ActIns_WALK_SHOTGUN, s_ActIns_WALK_SKS, s_ActIns_WALK_PISTOL);
	}

	if (eNewActivity == ACT_HOP || eNewActivity == ACT_JUMP || eNewActivity == ACT_GLIDE)
	{
		return UsmcPickActivityByFamily(this, fam, s_ActIns_JUMP_M16, s_ActIns_JUMP_M249, s_ActIns_JUMP_SHOTGUN, s_ActIns_JUMP_SKS, s_ActIns_JUMP_PISTOL);
	}

	if (eNewActivity == ACT_IDLE_ANGRY || eNewActivity == ACT_IDLE_ANGRY_SMG1 ||
		eNewActivity == ACT_IDLE_ANGRY_PISTOL || eNewActivity == ACT_IDLE_ANGRY_SHOTGUN ||
		eNewActivity == ACT_IDLE_SMG1 || eNewActivity == ACT_IDLE_AIM_RIFLE_STIMULATED)
	{
		return bCrouch
			? UsmcPickActivityByFamily(this, fam, s_ActIns_AIM_CROUCH_M16, s_ActIns_AIM_CROUCH_M249, s_ActIns_AIM_CROUCH_SHOTGUN, s_ActIns_AIM_CROUCH_SKS, s_ActIns_AIM_CROUCH_PISTOL)
			: UsmcPickActivityByFamily(this, fam, s_ActIns_AIM_M16, s_ActIns_AIM_M249, s_ActIns_AIM_SHOTGUN, s_ActIns_AIM_SKS, s_ActIns_AIM_PISTOL);
	}

	if (eNewActivity == ACT_IDLE || eNewActivity == ACT_IDLE_RELAXED || eNewActivity == ACT_IDLE_STIMULATED ||
		eNewActivity == ACT_IDLE_AGITATED || eNewActivity == ACT_IDLE_SHOTGUN_RELAXED ||
		eNewActivity == ACT_IDLE_ON_FIRE || eNewActivity == ACT_SIGNAL1 ||
		eNewActivity == ACT_SIGNAL2 || eNewActivity == ACT_SIGNAL3 ||
		eNewActivity == ACT_SMALL_FLINCH || eNewActivity == ACT_BIG_FLINCH ||
		eNewActivity == ACT_TURN_LEFT || eNewActivity == ACT_TURN_RIGHT)
	{
		if (bCrouch)
		{
			return bCombatReady
				? UsmcPickActivityByFamily(this, fam, s_ActIns_AIM_CROUCH_M16, s_ActIns_AIM_CROUCH_M249, s_ActIns_AIM_CROUCH_SHOTGUN, s_ActIns_AIM_CROUCH_SKS, s_ActIns_AIM_CROUCH_PISTOL)
				: UsmcPickActivityByFamily(this, fam, s_ActIns_IDLE_CROUCH_M16, s_ActIns_IDLE_CROUCH_M249, s_ActIns_IDLE_CROUCH_SHOTGUN, s_ActIns_IDLE_CROUCH_SKS, s_ActIns_IDLE_CROUCH_PISTOL);
		}

		return bCombatReady
			? UsmcPickActivityByFamily(this, fam, s_ActIns_AIM_M16, s_ActIns_AIM_M249, s_ActIns_AIM_SHOTGUN, s_ActIns_AIM_SKS, s_ActIns_AIM_PISTOL)
			: UsmcPickActivityByFamily(this, fam, s_ActIns_IDLE_M16, s_ActIns_IDLE_M249, s_ActIns_IDLE_SHOTGUN, s_ActIns_IDLE_SKS, s_ActIns_IDLE_PISTOL);
	}

	return ACT_INVALID;
}

Activity CNPC_USSoldier::Weapon_TranslateActivity(Activity eNewActivity, bool* pRequired)
{
	Activity insAct = TranslateInsurgencyActivity(eNewActivity);
	if (insAct != ACT_INVALID && HaveSequenceForActivity(insAct))
	{
		if (pRequired)
			*pRequired = false;
		return insAct;
	}

	return BaseClass::Weapon_TranslateActivity(eNewActivity, pRequired);
}

Activity CNPC_USSoldier::NPC_TranslateActivity(Activity eNewActivity)
{
	Activity insAct = TranslateInsurgencyActivity(eNewActivity);
	if (insAct != ACT_INVALID && HaveSequenceForActivity(insAct))
		return insAct;

	Activity baseAct = BaseClass::NPC_TranslateActivity(eNewActivity);
	if (!HaveSequenceForActivity(baseAct))
	{
		Activity fallback = TranslateInsurgencyActivity(ACT_IDLE);
		if (fallback != ACT_INVALID && HaveSequenceForActivity(fallback))
			return fallback;
	}
	return baseAct;
}

void CNPC_USSoldier::UpdatePoseParameters()
{
	// QC axis mapping (verified from player_animations.qc):
	//   move_x: +1 = Right/East, -1 = Left/West
	//   move_y: +1 = Forward/North, -1 = Backward/South
	Vector vecVel = GetAbsVelocity();
	vecVel.z = 0.0f;
	const float flSpeed = vecVel.Length();
	float flMoveX = 0.0f;
	float flMoveY = 0.0f;

	if (flSpeed > 8.0f)
	{
		Vector vecFwd, vecRight;
		GetVectors(&vecFwd, &vecRight, NULL);
		vecFwd.z = 0.0f;
		vecRight.z = 0.0f;
		VectorNormalize(vecFwd);
		VectorNormalize(vecRight);

		const Vector vecDir = vecVel / flSpeed;
		const float flNorm = UsmcClampF(flSpeed / 170.0f, 0.25f, 1.0f);
		flMoveX = UsmcClampF(vecDir.Dot(vecRight) * flNorm, -1.0f, 1.0f);
		flMoveY = UsmcClampF(vecDir.Dot(vecFwd) * flNorm, -1.0f, 1.0f);
	}

	SetPoseParameter("move_x", flMoveX);
	SetPoseParameter("move_y", flMoveY);

	// Torso aim blending (body_yaw: -45 right..+45 left, body_pitch: -45 up..+45 down)
	Vector vecTarget = vec3_origin;
	if (GetEnemy() && (HasCondition(COND_SEE_ENEMY) || GetState() == NPC_STATE_COMBAT))
		vecTarget = HasCondition(COND_SEE_ENEMY) ? GetEnemy()->BodyTarget(EyePosition(), false) : GetEnemyLKP();
	else if (m_Tactics.GetFaceTarget() != vec3_origin)
		vecTarget = m_Tactics.GetFaceTarget();

	float flBodyYaw = 0.0f;
	float flBodyPitch = 0.0f;
	if (vecTarget != vec3_origin)
	{
		Vector vecTo = vecTarget - EyePosition();
		if (vecTo.LengthSqr() > 64.0f)
		{
			QAngle angAim;
			VectorAngles(vecTo, angAim);
			flBodyYaw = UsmcClampF(UTIL_AngleDiff(angAim.y, GetAbsAngles().y), -50.0f, 45.0f);
			float flPitch = angAim.x;
			if (flPitch > 180.0f)
				flPitch -= 360.0f;
			flBodyPitch = UsmcClampF(flPitch, -45.0f, 45.0f);
		}
	}

	SetPoseParameter("body_yaw", flBodyYaw);
	SetPoseParameter("body_pitch", flBodyPitch);
}

void CNPC_USSoldier::AimGun()
{
	BaseClass::AimGun();
	UpdatePoseParameters();
}

//-----------------------------------------------------------------------------
// Think, Posture, Firing, Reload & Grenade Toss (No QC Animevents)
//-----------------------------------------------------------------------------
void CNPC_USSoldier::PrescheduleThink(void)
{
	BaseClass::PrescheduleThink();

	if (!IsAlive())
		return;

	UpdatePostureSync();
	UpdatePoseParameters();
	UpdateGrenadeThrow();
	UpdateMoveAndShootFire();

	const int prof = ComputeProficiency();
	if (prof != m_iLastProficiency)
	{
		m_iLastProficiency = prof;
		SetCurrentWeaponProficiency((WeaponProficiency_t)prof);
	}

	UpdateWeaponSwap();
	UpdateAutoSquad();
	UpdateVoice();
}

void CNPC_USSoldier::UpdatePostureSync()
{
	if (!UsesCustomTactics())
		return;

	if (m_Tactics.WantsTacticalCrouch() && GetDefaultTacticalRole() != TACTICAL_ROLE_BREACHER)
	{
		DesireCrouch();
		if (!IsCrouching() && !IsMoving())
			Crouch();
	}
	else if (m_Tactics.WantsTacticalStand())
	{
		DesireStand();
		if (IsCrouching())
			Stand();
		m_Tactics.ConsumeHighLowRelease();
	}
}

float CNPC_USSoldier::GetWeaponFireInterval(CBaseCombatWeapon* pWeapon) const
{
	if (!pWeapon)
		return 0.12f;

	if (FClassnameIs(pWeapon, "weapon_ins_m249"))
		return 0.085f;
	if (FClassnameIs(pWeapon, "weapon_ins_m4") || FClassnameIs(pWeapon, "weapon_ins_m4med"))
		return 0.09f;
	if (FClassnameIs(pWeapon, "weapon_ins_m16a4") || FClassnameIs(pWeapon, "weapon_ins_m16m203"))
		return 0.11f;
	if (FClassnameIs(pWeapon, "weapon_ins_m14"))
		return 0.28f;
	if (FClassnameIs(pWeapon, "weapon_ins_m1014"))
		return 0.38f;
	if (FClassnameIs(pWeapon, "weapon_ins_m9") || FClassnameIs(pWeapon, "weapon_ins_1911"))
		return 0.22f;

	return MAX(0.08f, pWeapon->GetFireRate());
}

bool CNPC_USSoldier::FireActiveInsurgencyWeapon()
{
	CBaseCombatWeapon* pWep = GetActiveWeapon();
	if (!pWep)
		return false;

	if (pWep->UsesClipsForAmmo1() && pWep->Clip1() <= 0)
	{
		SetCondition(COND_NO_PRIMARY_AMMO);
		return false;
	}

	const int iClipBefore = pWep->Clip1();

	int iPrimaryEvent = EVENT_WEAPON_AR2;
	const UsmcAnimFamily_t fam = GetUsmcAnimFamily(pWep);
	if (fam == USMC_ANIM_SHOTGUN)
		iPrimaryEvent = EVENT_WEAPON_SHOTGUN_FIRE;
	else if (fam == USMC_ANIM_PISTOL)
		iPrimaryEvent = EVENT_WEAPON_PISTOL_FIRE;

	const int iCandidates[] =
	{
		iPrimaryEvent,
		EVENT_WEAPON_AR2,
		EVENT_WEAPON_SMG1,
		EVENT_WEAPON_PISTOL_FIRE,
		EVENT_WEAPON_SHOTGUN_FIRE
	};

	for (int i = 0; i < ARRAYSIZE(iCandidates); ++i)
	{
		if (i > 0 && iCandidates[i] == iPrimaryEvent)
			continue;

		animevent_t ev;
		V_memset(&ev, 0, sizeof(ev));
		ev.event = iCandidates[i];
		ev.options = "";
		ev.cycle = GetCycle();
		ev.eventtime = gpGlobals->curtime;
		ev.type = AE_TYPE_SERVER;
		ev.pSource = this;

		pWep->Operator_HandleAnimEvent(&ev, this);

		if (!pWep->UsesClipsForAmmo1() || pWep->Clip1() < iClipBefore)
			break;
	}

	if (pWep->UsesClipsForAmmo1())
	{
		if (pWep->Clip1() <= 0)
		{
			SetCondition(COND_NO_PRIMARY_AMMO);
			if (!m_bOutOfAmmoSpoken)
			{
				m_bOutOfAmmoSpoken = true;
				PlayUsmcVoice("outofammo", false, 6.0f);
			}
		}
		else if (pWep->Clip1() <= MAX(1, pWep->GetMaxClip1() / 4))
		{
			SetCondition(COND_LOW_PRIMARY_AMMO);
		}
	}

	return true;
}

void CNPC_USSoldier::UpdateMoveAndShootFire()
{
	if (!IsMoving() || !ShouldMoveAndShoot() || GetState() != NPC_STATE_COMBAT)
		return;

	if (IsCurSchedule(SCHED_USMC_RELOAD_COVER, false) ||
		IsCurSchedule(SCHED_COMBINE_HIDE_AND_RELOAD, false) ||
		IsCurSchedule(SCHED_COMBINE_RANGE_ATTACK2, false) ||
		IsCurSchedule(SCHED_RANGE_ATTACK2, false))
	{
		return;
	}

	if (!GetEnemy() || !HasCondition(COND_SEE_ENEMY))
		return;

	CBaseCombatWeapon* pWep = GetActiveWeapon();
	if (!pWep || (pWep->UsesClipsForAmmo1() && pWep->Clip1() <= 0))
		return;

	const float now = gpGlobals->curtime;
	if (now < m_flNextMoveFireT)
		return;

	if (!FInAimCone(GetEnemy()->BodyTarget(EyePosition(), false)))
		return;

	if (FireActiveInsurgencyWeapon())
	{
		Activity gest = TranslateInsurgencyActivity(ACT_GESTURE_RANGE_ATTACK1);
		if (gest != ACT_INVALID && HaveSequenceForActivity(gest))
			AddGesture(gest);

		m_flNextMoveFireT = now + GetWeaponFireInterval(pWep) * 1.45f;
	}
}

bool CNPC_USSoldier::ReleaseThrownGrenade()
{
	if (m_bGrenadeThrownThisSeq)
		return false;

	m_bGrenadeThrownThisSeq = true;

	Vector vecStart = vec3_origin;
	if (!GetAttachment("anim_attachment_LH", vecStart))
	{
		Vector vecFwd, vecUp;
		GetVectors(&vecFwd, NULL, &vecUp);
		vecStart = WorldSpaceCenter() + vecFwd * 18.0f + vecUp * 18.0f;
	}

	Vector vecThrow = m_vecTossVelocity;
	if (vecThrow == vec3_origin)
	{
		Vector vecTarget = (GetEnemy()) ? GetEnemyLKP() : (vecStart + Vector(250, 0, 0));
		Vector vecDelta = vecTarget - vecStart;
		float flDist2D = vecDelta.Length2D();
		Vector vecDir2D = UsmcSafeNormalized(Vector(vecDelta.x, vecDelta.y, 0.0f));
		vecThrow = vecDir2D * clamp(flDist2D * 1.1f, 350.0f, 820.0f) + Vector(0.0f, 0.0f, 240.0f);
	}

	Vector vecSpin(
		RandomFloat(-1000.0f, 1000.0f),
		RandomFloat(-1000.0f, 1000.0f),
		RandomFloat(-1000.0f, 1000.0f));

	CBaseEntity* pGrenade = Fraggrenade_Create(vecStart, vec3_angle, vecThrow, vecSpin, this, USMC_GRENADE_TIMER, !IsPlayerAlly());
	if (pGrenade)
	{
		m_OnThrowGrenade.Set(pGrenade, pGrenade, this);
		AddGrenades(-1, pGrenade);
	}
	else
	{
		AddGrenades(-1);
	}

	m_flNextGrenadeCheck = gpGlobals->curtime + 6.0f;
	PlayUsmcVoice("fragout", true, 3.0f);
	return true;
}

void CNPC_USSoldier::UpdateGrenadeThrow()
{
	const Activity act = GetActivity();
	const Activity ideal = GetIdealActivity();
	const bool bThrowing = (
		act == ACT_RANGE_ATTACK2 || ideal == ACT_RANGE_ATTACK2 ||
		act == ACT_COMBINE_THROW_GRENADE || ideal == ACT_COMBINE_THROW_GRENADE ||
		act == s_ActIns_ATTACK_IDLE_GRENADE || ideal == s_ActIns_ATTACK_IDLE_GRENADE ||
		act == s_ActIns_ATTACK_IDLE_CROUCH_GRENADE || ideal == s_ActIns_ATTACK_IDLE_CROUCH_GRENADE);

	if (!bThrowing)
	{
		m_bGrenadeThrownThisSeq = false;
		return;
	}

	if (!m_bGrenadeThrownThisSeq && (GetCycle() >= 0.42f || IsSequenceFinished()))
		ReleaseThrownGrenade();
}

//-----------------------------------------------------------------------------
// Proficiency & Weapon Swapping
//-----------------------------------------------------------------------------
int CNPC_USSoldier::ComputeProficiency()
{
	const float flSupprNorm = clamp(m_Tactics.GetSuppression() / 100.0f, 0.0f, 1.0f);
	int iBase = 2; // WEAPON_PROFICIENCY_GOOD
	const TacticalRole_t role = GetDefaultTacticalRole();
	if (role == TACTICAL_ROLE_OVERWATCH)
		iBase = 3; // WEAPON_PROFICIENCY_VERY_GOOD

	float flScore = (float)iBase + (m_flSkill - 1.0f) * 2.0f - flSupprNorm * 1.4f;
	return UsmcClampI((int)floor(flScore + 0.5f), (int)WEAPON_PROFICIENCY_POOR, (int)WEAPON_PROFICIENCY_PERFECT);
}

WeaponProficiency_t CNPC_USSoldier::CalcWeaponProficiency(CBaseCombatWeapon* /*pWeapon*/)
{
	return (WeaponProficiency_t)ComputeProficiency();
}

void CNPC_USSoldier::UpdateWeaponSwap()
{
	const float now = gpGlobals->curtime;
	if (now < m_flNextWeaponCheckT || m_iszPrimary == NULL_STRING || m_iszSidearm == NULL_STRING)
		return;
	m_flNextWeaponCheckT = now + 0.5f;

	CBaseCombatWeapon* pActive = GetActiveWeapon();
	if (!pActive || IsInAScript())
		return;

	CBaseEntity* pEnemy = GetEnemy();
	const float flDistM = pEnemy ? (pEnemy->GetAbsOrigin() - GetAbsOrigin()).Length() / USMC_M2U : 9999.0f;

	CBaseCombatWeapon* pPrimary = Weapon_OwnsThisType(STRING(m_iszPrimary));
	CBaseCombatWeapon* pPistol = Weapon_OwnsThisType(STRING(m_iszSidearm));
	if (!pPrimary || !pPistol)
		return;

	const bool bOnPistol = (pActive == pPistol);
	const bool bDryClose = (!bOnPistol && pActive->UsesClipsForAmmo1() && pActive->Clip1() <= 0 && flDistM < 15.0f);
	const bool bDmrClose = (!bOnPistol && GetDefaultTacticalRole() == TACTICAL_ROLE_OVERWATCH && flDistM < 8.0f);
	if (bDryClose || bDmrClose)
	{
		Weapon_Switch(pPistol);
		m_flPistolNearT = now;
		return;
	}

	if (bOnPistol)
	{
		if (flDistM < 20.0f)
			m_flPistolNearT = now;
		else if (now - m_flPistolNearT > 4.0f)
			Weapon_Switch(pPrimary);
	}
}

void CNPC_USSoldier::UpdateAutoSquad()
{
	const float now = gpGlobals->curtime;
	if (now < m_flNextAutoSquadT)
		return;
	m_flNextAutoSquadT = now + 2.0f + RandomFloat(0.0f, 0.5f);

	const bool bAuto = (m_iAutoSquad < 0) ? npc_us_soldier_auto_squad.GetBool() : (m_iAutoSquad != 0);
	if (!IsAlive() || GetSquad() || !bAuto || IsInAScript())
		return;

	const float flRange = npc_us_soldier_auto_squad_range.GetFloat() * USMC_M2U;
	const int nMax = MAX(2, npc_us_soldier_auto_squad_max.GetInt());

	CBaseEntity* pList[64];
	const int nCount = UTIL_EntitiesInSphere(pList, ARRAYSIZE(pList), GetAbsOrigin(), flRange, FL_NPC);

	CNPC_USSoldier* pBestSquadded = NULL;
	CNPC_USSoldier* pBestLoner = NULL;
	float flSquadded = FLT_MAX;
	float flLoner = FLT_MAX;

	for (int i = 0; i < nCount; ++i)
	{
		CNPC_USSoldier* pOther = dynamic_cast<CNPC_USSoldier*>(pList[i]);
		if (!pOther || pOther == this || !pOther->IsAlive())
			continue;

		const bool bOtherAuto = (pOther->m_iAutoSquad < 0) ? npc_us_soldier_auto_squad.GetBool() : (pOther->m_iAutoSquad != 0);
		if (!bOtherAuto || IRelationType(pOther) == D_HT)
			continue;

		const float d2 = GetAbsOrigin().DistToSqr(pOther->GetAbsOrigin());
		if (pOther->GetSquad())
		{
			if (pOther->GetSquad()->NumMembers() < nMax && d2 < flSquadded)
			{
				flSquadded = d2;
				pBestSquadded = pOther;
			}
		}
		else if (d2 < flLoner)
		{
			flLoner = d2;
			pBestLoner = pOther;
		}
	}

	if (pBestSquadded)
	{
		AddToSquad(AllocPooledString(pBestSquadded->GetSquad()->GetName()));
		PlayUsmcVoice("regroup", false, 4.0f);
	}
	else if (pBestLoner)
	{
		char szName[64];
		Q_snprintf(szName, sizeof(szName), "usmc_squad_%d", entindex());
		string_t iszName = AllocPooledString(szName);
		pBestLoner->AddToSquad(iszName);
		AddToSquad(iszName);
		PlayUsmcVoice("moveout", false, 4.0f);
	}
}

bool CNPC_USSoldier::InPlayerSquad()
{
	CAI_Squad* pSquad = GetSquad();
	return pSquad && !Q_stricmp(pSquad->GetName(), "player_squad");
}

void CNPC_USSoldier::UpdateOnRemove(void)
{
	m_Tactics.OnKilled();
	BaseClass::UpdateOnRemove();
}

void CNPC_USSoldier::Event_Killed(const CTakeDamageInfo& info)
{
	m_Tactics.OnKilled();
	BaseClass::Event_Killed(info);
}

bool CNPC_USSoldier::ShouldInvestigateSound(CSound* /*pSound*/, CBaseEntity* /*pOwner*/)
{
	if (GetDefaultTacticalRole() == TACTICAL_ROLE_OVERWATCH)
		return false;
	if (!npc_us_soldier_investigate_following.GetBool() && m_FollowBehavior.GetFollowTarget())
		return false;
	return true;
}

//-----------------------------------------------------------------------------
// Schedules & Tasks
//-----------------------------------------------------------------------------
int CNPC_USSoldier::SelectCombatSchedule()
{
	if (UsesCustomTactics())
	{
		const int nSched = SelectCustomDoctrineSchedule();
		if (nSched != SCHED_NONE)
			return nSched;
	}

	return BaseClass::SelectCombatSchedule();
}

int CNPC_USSoldier::SelectSchedule(void)
{
	return BaseClass::SelectSchedule();
}

int CNPC_USSoldier::SelectFailSchedule(int failedSchedule, int failedTask, AI_TaskFailureCode_t taskFailCode)
{
	if (m_bWasFlanking)
	{
		m_bWasFlanking = false;
		PlayUsmcVoice((m_flLastFlankSide < 0.0f) ? "cannot.flankleft" : "cannot.flankright", false, 5.0f);
	}
	else if (failedSchedule == SCHED_COMBINE_TACTICS_MOVE || failedSchedule == SCHED_COMBINE_TACTICS_MOVE_AIM)
	{
		PlayUsmcVoice("cannot.moving", false, 5.0f);
	}
	else if (failedSchedule == SCHED_COMBINE_TACTICS_FALLBACK || failedSchedule == SCHED_COMBINE_TAKE_COVER1)
	{
		PlayUsmcVoice("cannot.takecover", false, 5.0f);
	}

	return BaseClass::SelectFailSchedule(failedSchedule, failedTask, taskFailCode);
}

void CNPC_USSoldier::OnScheduleChange(void)
{
	if (m_bWasFlanking && !IsCurSchedule(SCHED_COMBINE_TACTICS_MOVE, false) && !IsCurSchedule(SCHED_COMBINE_TACTICS_MOVE_AIM, false))
	{
		m_bWasFlanking = false;
		if (m_Tactics.GetActivePosture() == TACTIC_USMC_FLANK)
			PlayUsmcVoice((m_flLastFlankSide < 0.0f) ? "done.flankleft" : "done.flankright", false, 4.5f);
	}

	BaseClass::OnScheduleChange();
}

void CNPC_USSoldier::StartTask(const Task_t* pTask)
{
	if (m_Tactics.StartTacticalTask(pTask))
		return;

	switch (pTask->iTask)
	{
	case TASK_RANGE_ATTACK1:
	{
		CBaseCombatWeapon* pWep = GetActiveWeapon();
		if (!pWep)
		{
			TaskFail("No weapon");
			return;
		}

		if (pWep->UsesClipsForAmmo1() && pWep->Clip1() <= 0)
		{
			SetCondition(COND_NO_PRIMARY_AMMO);
			TaskFail("No primary ammo");
			return;
		}

		int iBurst = pWep->GetRandomBurst();
		if (UsesCustomTactics())
			iBurst = m_Tactics.GetTacticalBurstOverride(iBurst);

		m_iUsmcShotsLeft = MAX(1, iBurst);
		m_flUsmcShotDelay = GetWeaponFireInterval(pWep);
		m_flNextShotT = gpGlobals->curtime + 0.03f;
		m_flLastAttackTime = gpGlobals->curtime;
		m_flNextAttack = gpGlobals->curtime + m_flUsmcShotDelay;
		m_bOutOfAmmoSpoken = false;

		ResetIdealActivity(ACT_RANGE_ATTACK1);
		break;
	}

	case TASK_RELOAD:
	{
		CBaseCombatWeapon* pWep = GetActiveWeapon();
		if (!pWep)
		{
			TaskComplete();
			return;
		}

		ResetIdealActivity(ACT_RELOAD);
		m_flReloadFallbackT = gpGlobals->curtime + 3.0f;
		PlayUsmcVoice("reloading", false, 3.0f);
		break;
	}

	case TASK_MELEE_ATTACK1:
	{
		m_bMeleeHitApplied = false;
		ResetIdealActivity(ACT_MELEE_ATTACK1);
		break;
	}

	default:
		BaseClass::StartTask(pTask);
		break;
	}
}

void CNPC_USSoldier::RunTask(const Task_t* pTask)
{
	switch (pTask->iTask)
	{
	case TASK_RANGE_ATTACK1:
	{
		AutoMovement();

		CBaseCombatWeapon* pWep = GetActiveWeapon();
		if (!pWep)
		{
			TaskFail("No weapon");
			return;
		}

		if (GetEnemy())
		{
			Vector vecAimAt = HasCondition(COND_SEE_ENEMY)
				? GetEnemy()->BodyTarget(EyePosition(), false)
				: GetEnemyLKP();

			if (!FInAimCone(vecAimAt))
				GetMotor()->SetIdealYawToTargetAndUpdate(vecAimAt, AI_KEEP_YAW_SPEED);
			else
				GetMotor()->SetIdealYawAndUpdate(GetMotor()->GetIdealYaw(), AI_KEEP_YAW_SPEED);
		}

		UpdatePoseParameters();

		if (pWep->UsesClipsForAmmo1() && pWep->Clip1() <= 0)
		{
			SetCondition(COND_NO_PRIMARY_AMMO);
			if (UsesCustomTactics())
				m_Tactics.OnFiredBurst();
			TaskComplete();
			return;
		}

		const float now = gpGlobals->curtime;
		if (m_iUsmcShotsLeft > 0 && now >= m_flNextShotT)
		{
			if (FireActiveInsurgencyWeapon())
			{
				if (GetUsmcAnimFamily(pWep) == USMC_ANIM_PISTOL)
				{
					Activity gest = IsCrouching() ? s_ActIns_ATTACK_AIM_CROUCH_PISTOL : s_ActIns_ATTACK_AIM_PISTOL;
					if (gest != ACT_INVALID && HaveSequenceForActivity(gest))
						AddGesture(gest);
				}
				else if (IsActivityFinished() || IsSequenceFinished())
				{
					ResetIdealActivity(ACT_RANGE_ATTACK1);
				}
			}

			m_iUsmcShotsLeft--;
			m_flLastAttackTime = now;
			m_flNextShotT = now + m_flUsmcShotDelay;
			m_flNextAttack = m_flNextShotT;
		}

		if (m_iUsmcShotsLeft <= 0 && now >= m_flNextShotT)
		{
			if (UsesCustomTactics())
				m_Tactics.OnFiredBurst();
			TaskComplete();
		}
		break;
	}

	case TASK_RELOAD:
	{
		AutoMovement();

		if (IsSequenceFinished() || IsActivityFinished() || gpGlobals->curtime >= m_flReloadFallbackT)
		{
			CBaseCombatWeapon* pWep = GetActiveWeapon();
			if (pWep)
			{
				pWep->Reload_NPC();
				if (pWep->UsesClipsForAmmo1() && pWep->Clip1() <= 0)
					pWep->m_iClip1 = pWep->GetMaxClip1();
				pWep->m_iClip2 = pWep->GetMaxClip2();
			}

			ClearCondition(COND_LOW_PRIMARY_AMMO);
			ClearCondition(COND_NO_PRIMARY_AMMO);
			ClearCondition(COND_NO_SECONDARY_AMMO);
			m_bOutOfAmmoSpoken = false;
			TaskComplete();
		}
		break;
	}

	case TASK_MELEE_ATTACK1:
	{
		AutoMovement();
		if (!m_bMeleeHitApplied && (GetCycle() >= 0.4f || IsSequenceFinished()))
		{
			m_bMeleeHitApplied = true;
			CBaseEntity* pHurt = CheckTraceHullAttack(70.0f, Vector(-16, -16, -18), Vector(16, 16, 18), 0, DMG_CLUB);
			CBaseCombatCharacter* pBCC = ToBaseCombatCharacter(pHurt);
			if (pBCC)
			{
				Vector forward, up;
				AngleVectors(GetLocalAngles(), &forward, NULL, &up);
				if (pBCC->IsPlayer())
				{
					pBCC->ViewPunch(QAngle(-12, -7, 0));
					pHurt->ApplyAbsVelocityImpulse(forward * 100.0f + up * 50.0f);
				}
				CTakeDamageInfo info(this, this, m_iUsmcKickDamage, DMG_CLUB);
				CalculateMeleeDamageForce(&info, forward, pBCC->GetAbsOrigin());
				pBCC->TakeDamage(info);
			}
		}

		if (IsSequenceFinished() || IsActivityFinished())
			TaskComplete();
		break;
	}

	default:
		BaseClass::RunTask(pTask);
		break;
	}
}

bool CNPC_USSoldier::ShouldMoveAndShoot()
{
	if (IsCurSchedule(SCHED_USMC_RELOAD_COVER, false) ||
		IsCurSchedule(SCHED_COMBINE_HIDE_AND_RELOAD, false) ||
		IsCurSchedule(SCHED_COMBINE_WAIT_IN_COVER, false) ||
		IsCurSchedule(SCHED_COMBINE_RANGE_ATTACK2, false))
	{
		return false;
	}

	return BaseClass::ShouldMoveAndShoot();
}

//-----------------------------------------------------------------------------
// Custom Voice Mapping (voice.usmc.<tag>.n / .r / .f)
//-----------------------------------------------------------------------------
bool CNPC_USSoldier::PlayUsmcVoice(const char* pszTag, bool bForce, float flGap, const char* pszSuffixOverride)
{
	if (!npc_us_soldier_voice.GetBool() || !pszTag || !pszTag[0])
		return false;
	if (GetFlags() & FL_DISSOLVING)
		return false;

	const float now = gpGlobals->curtime;
	if (!bForce && now < m_flNextVoiceT)
		return false;

	const char* pszSuffix = (pszSuffixOverride && pszSuffixOverride[0]) ? pszSuffixOverride : "n";
	EmitSound(CFmtStr("voice.usmc.%s.%s", pszTag, pszSuffix));
	m_flNextVoiceT = now + ((flGap >= 0.0f) ? flGap : npc_us_soldier_voice_gap.GetFloat());
	return true;
}

void CNPC_USSoldier::OnStartSchedule(int scheduleType)
{
	BaseClass::OnStartSchedule(scheduleType);

	if (scheduleType == SCHED_COMBINE_TACTICS_MOVE || scheduleType == SCHED_COMBINE_TACTICS_MOVE_AIM)
	{
		if (m_Tactics.IsUsmcFlanking())
		{
			Vector vecRight;
			GetVectors(NULL, &vecRight, NULL);
			Vector vecToGoal = m_Tactics.GetTacticalGoal() - GetAbsOrigin();
			vecToGoal.z = 0.0f;
			m_flLastFlankSide = vecToGoal.Dot(vecRight);
			m_bWasFlanking = true;

			if (m_flLastFlankSide < 0.0f)
				PlayUsmcVoice((RandomFloat(0.0f, 1.0f) < 0.5f) ? "flankleft" : "doing.flankleft", false, 4.0f);
			else
			{
				const float r = RandomFloat(0.0f, 1.0f);
				PlayUsmcVoice((r < 0.35f) ? "flankright" : ((r < 0.7f) ? "doing.flankright" : "flankingright"), false, 4.0f);
			}
		}
		else
		{
			const float r = RandomFloat(0.0f, 1.0f);
			PlayUsmcVoice((r < 0.4f) ? "moveout" : ((r < 0.7f) ? "moving" : "doing.moving"), false, 4.2f);
		}
	}
	else if (scheduleType == SCHED_COMBINE_TACTICS_FALLBACK || scheduleType == SCHED_COMBINE_TAKE_COVER1)
	{
		PlayUsmcVoice((RandomFloat(0.0f, 1.0f) < 0.65f) ? "takecover" : "doing.takecover", false, 3.8f);
	}
	else if (scheduleType == SCHED_COMBINE_WAIT_IN_COVER)
	{
		PlayUsmcVoice((RandomFloat(0.0f, 1.0f) < 0.65f) ? "takecover" : "holdfire", false, 4.0f);
	}
	else if (scheduleType == SCHED_COMBINE_TACTICS_HOLD_LKP)
	{
		PlayUsmcVoice((RandomFloat(0.0f, 1.0f) < 0.5f) ? "guarding" : "defending", false, 5.0f);
	}
	else if (scheduleType == SCHED_COMBINE_RANGE_ATTACK1 || scheduleType == SCHED_RANGE_ATTACK1)
	{
		if (m_Tactics.IsUsmcBaseOfFire())
			PlayUsmcVoice((RandomFloat(0.0f, 1.0f) < 0.6f) ? "coveringfire" : "doing.coveringfire", false, 4.2f);
		else if (RandomFloat(0.0f, 1.0f) < 0.3f)
			PlayUsmcVoice("attacking", false, 4.5f, (RandomFloat(0.0f, 1.0f) < 0.35f) ? "r" : "n");
	}
	else if (scheduleType == SCHED_COMBINE_PRESS_ATTACK || scheduleType == SCHED_COMBINE_ASSAULT)
	{
		PlayUsmcVoice((RandomFloat(0.0f, 1.0f) < 0.5f) ? "moveout" : "capturing", false, 4.2f);
	}
	else if (scheduleType == SCHED_COMBINE_RANGE_ATTACK2 || scheduleType == SCHED_COMBINE_FORCED_GRENADE_THROW || scheduleType == SCHED_COMBINE_GRENADE_AND_RELOAD)
	{
		PlayUsmcVoice("fragout", true, 3.0f);
	}
}

void CNPC_USSoldier::OnListened(void)
{
	BaseClass::OnListened();

	if (HasCondition(COND_HEAR_DANGER))
	{
		PlayUsmcVoice("takecover", true, 2.5f);
		return;
	}

	if (GetState() == NPC_STATE_COMBAT && m_Tactics.GetSuppression() >= 65.0f && gpGlobals->curtime >= m_flNextSupprVoiceT)
	{
		m_flNextSupprVoiceT = gpGlobals->curtime + 7.5f;
		PlayUsmcVoice((RandomFloat(0.0f, 1.0f) < 0.5f) ? "returnfire" : "help", false, 4.5f);
	}
}

void CNPC_USSoldier::UpdateVoice()
{
	if (HasCondition(COND_ENEMY_DEAD))
	{
		if (!m_bKillSpoken)
		{
			m_bKillSpoken = true;
			PlayUsmcVoice("secure", false, 4.5f);
		}
	}
	else
	{
		m_bKillSpoken = false;
	}
}

void CNPC_USSoldier::FoundEnemySound(CBaseEntity* /*pEnemy*/)
{
	const float r = RandomFloat(0.0f, 1.0f);
	if (r < 0.45f)
		PlayUsmcVoice("attack", false, 3.5f);
	else if (r < 0.8f)
		PlayUsmcVoice("attacking", false, 3.5f, (RandomFloat(0.0f, 1.0f) < 0.35f) ? "r" : "n");
	else
		PlayUsmcVoice("moveout", false, 3.5f);
}

void CNPC_USSoldier::LostEnemySound(CBaseEntity* /*pEnemy*/)
{
	PlayUsmcVoice((RandomFloat(0.0f, 1.0f) < 0.5f) ? "secure" : "guard", false, 6.0f);
}

void CNPC_USSoldier::AlertSound(void)
{
	PlayUsmcVoice((RandomFloat(0.0f, 1.0f) < 0.5f) ? "stealth" : "guard", false, 5.5f);
}

void CNPC_USSoldier::IdleSound(void)
{
	if (gpGlobals->curtime < m_flNextIdleTalkT)
		return;
	m_flNextIdleTalkT = gpGlobals->curtime + RandomFloat(20.0f, 48.0f);
	PlayUsmcVoice("standingby", false, 5.0f, (RandomFloat(0.0f, 1.0f) < 0.2f) ? "f" : "n");
}

void CNPC_USSoldier::PainSound(const CTakeDamageInfo& /*info*/)
{
	if (GetFlags() & FL_DISSOLVING)
		return;
	PlayUsmcVoice("hit", true, 2.0f, "n");
}

void CNPC_USSoldier::DeathSound(const CTakeDamageInfo& /*info*/)
{
	PlayUsmcVoice("hit", true, 1.0f, "r");
}

void CNPC_USSoldier::NotifyDeadFriend(CBaseEntity* pFriend)
{
	BaseClass::NotifyDeadFriend(pFriend);

	if (!pFriend || FClassnameIs(pFriend, "npc_manhack"))
		return;

	const bool bLowSquad = (!GetSquad() || GetSquad()->NumMembers() <= 2);
	PlayUsmcVoice(bLowSquad ? "reinforce" : "hit", true, 2.5f, bLowSquad ? "n" : "r");
}

void CNPC_USSoldier::FollowSound()
{
	PlayUsmcVoice("moveout", true, 2.0f);
}

void CNPC_USSoldier::StopFollowSound()
{
	PlayUsmcVoice("defend", true, 2.0f);
}

int CNPC_USSoldier::DrawDebugTextOverlays(void)
{
	int text_offset = BaseClass::DrawDebugTextOverlays();

	if (m_debugOverlays & OVERLAY_TEXT_BIT)
	{
		char tempstr[256];
		Q_snprintf(tempstr, sizeof(tempstr), "USMC %s skin=%d suppr=%.0f%s%s%s",
			s_pszUsmcRoleNames[UsmcClampI(m_iRole, 0, US_ROLE_COUNT - 1)],
			(int)m_nSkin,
			m_Tactics.GetSuppression(),
			m_Tactics.IsUsmcBaseOfFire() ? " [BOF]" : "",
			m_Tactics.IsUsmcBounding() ? " [BOUND]" : "",
			m_Tactics.IsUsmcFlanking() ? " [FLANK]" : "");
		EntityText(text_offset, tempstr, 0);
		text_offset++;
	}
	return text_offset;
}

//-----------------------------------------------------------------------------
// Custom Schedules (Navmesh-Only)
//-----------------------------------------------------------------------------
AI_BEGIN_CUSTOM_NPC(npc_us_soldier, CNPC_USSoldier)

//=========================================================
// SCHED_USMC_RELOAD_COVER
// Stay tucked behind nav cover while refilling magazine
//=========================================================
DEFINE_SCHEDULE
(
	SCHED_USMC_RELOAD_COVER,

	"	Tasks"
	"		TASK_STOP_MOVING			0"
	"		TASK_RELOAD					0"
	""
	"	Interrupts"
	"		COND_HEAR_DANGER"
	"		COND_HEAR_MOVE_AWAY"
	"		COND_CAN_MELEE_ATTACK1"
	"		COND_HEAVY_DAMAGE"
)

AI_END_CUSTOM_NPC()