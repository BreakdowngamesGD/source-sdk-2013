//=============================================================================//
// Purpose: npc_soldat - Post-War Military Remnant Soldier (Entropy : Zero 2)
//
// Preserves Soldat roles, weapons, camos, VAC_RU Russian voices, idle chatter,
// medic healing/medkit toss, Soldat-only auto-squad, sidearm/AT swap, and
// navmesh-snapped idle team patrol. All combat tactics are driven cleanly by
// TACTICS_DOCTRINE_SOLDAT inside hlz/ai_tactics (zero CAI_Network / CAI_Hint).
//=============================================================================//

#include "cbase.h"
#include "ai_hull.h"
#include "ai_squad.h"
#include "ai_memory.h"
#include "ai_navigator.h"
#include "soundent.h"
#include "npcevent.h"
#include "basecombatweapon.h"
#include "npc_combine.h"
#include "npc_soldat.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

LINK_ENTITY_TO_CLASS(npc_soldat, CNPC_Soldat);

#define SOLDAT_M2U					52.49f

static inline int SoldatClampI(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline float SoldatClampF(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// ---------------------------------------------------------------------------
// Convars
// ---------------------------------------------------------------------------
ConVar npc_soldat_player_ally("npc_soldat_player_ally", "1", FCVAR_NONE, "1 = soldats can be commanded / join the player's squad.");
ConVar npc_soldat_model("npc_soldat_model", "", FCVAR_NONE, "Force one model for every soldat without a mapper-set model.");
ConVar npc_soldat_camo("npc_soldat_camo", "standard", FCVAR_ARCHIVE, "Camo set: urban, woodland, wooden, desert, standard, random - or raw folder under models/taggart/.");
ConVar npc_soldat_random_roles("npc_soldat_random_roles", "1", FCVAR_ARCHIVE, "1 = random role on spawn if soldatrole is unset; 0 = rifleman.");
ConVar npc_soldat_voice("npc_soldat_voice", "1", FCVAR_NONE, "1 = Russian VAC_RU voice lines.");
ConVar npc_soldat_voice_gap("npc_soldat_voice_gap", "2.5", FCVAR_NONE, "Minimum seconds between non-critical voice lines per man.");
ConVar npc_soldat_at_use_rpg("npc_soldat_at_use_rpg", "0", FCVAR_NONE, "1 = AT gunners switch to weapon_rpg against heavy armor/striders.");
ConVar npc_soldat_leader_down("npc_soldat_leader_down", "1", FCVAR_NONE, "1 = squad becomes disorganized when the leader dies.");
ConVar npc_soldat_leader_down_proficiency("npc_soldat_leader_down_proficiency", "0", FCVAR_NONE, "Squadmate accuracy after leader dies (0 = poor).");
ConVar npc_soldat_leader_down_stun("npc_soldat_leader_down_stun", "2.5", FCVAR_NONE, "Seconds squadmates are stunned after leader dies.");
ConVar npc_soldat_leader_down_duration("npc_soldat_leader_down_duration", "15", FCVAR_NONE, "Seconds the leader-down accuracy penalty lasts.");
ConVar npc_soldat_investigate_following("npc_soldat_investigate_following", "0", FCVAR_NONE, "1 = soldats following player still investigate sounds.");
ConVar npc_soldat_debug("npc_soldat_debug", "0", FCVAR_NONE, "1 = print soldat non-combat state messages.");

// Auto squad (Soldat-only)
ConVar npc_soldat_auto_squad("npc_soldat_auto_squad", "1", FCVAR_NONE, "1 = soldats without a squadname auto-group with nearby soldats.");
ConVar npc_soldat_auto_squad_range("npc_soldat_auto_squad_range", "30", FCVAR_NONE, "Metres: range for soldat auto-squad.");
ConVar npc_soldat_auto_squad_max("npc_soldat_auto_squad_max", "8", FCVAR_NONE, "Max members in a soldat auto-squad.");

bool npc_soldat_auto_squad_enabled() { return npc_soldat_auto_squad.GetBool(); }

// Medic
ConVar npc_soldat_medic_heal("npc_soldat_medic_heal", "1", FCVAR_NONE, "1 = medic role tosses medkits to player and heals squadmates.");
ConVar npc_soldat_medic_range("npc_soldat_medic_range", "160", FCVAR_NONE, "Units: range to toss medkit to player.");
ConVar npc_soldat_medic_search("npc_soldat_medic_search", "1500", FCVAR_NONE, "Units: search radius for hurt allies.");
ConVar npc_soldat_medic_player_missing("npc_soldat_medic_player_missing", "25", FCVAR_NONE, "Player missing health threshold to offer medkit.");
ConVar npc_soldat_medic_player_delay("npc_soldat_medic_player_delay", "25", FCVAR_NONE, "Seconds between medkits for player.");
ConVar npc_soldat_medic_ally_pct("npc_soldat_medic_ally_pct", "0.6", FCVAR_NONE, "Squadmate health fraction threshold for treatment.");
ConVar npc_soldat_medic_ally_amount("npc_soldat_medic_ally_amount", "30", FCVAR_NONE, "Health restored to squadmate per treatment.");
ConVar npc_soldat_medic_ally_delay("npc_soldat_medic_ally_delay", "15", FCVAR_NONE, "Seconds between treating squadmates.");
ConVar npc_soldat_medic_throw_speed("npc_soldat_medic_throw_speed", "650", FCVAR_NONE, "Medkit toss speed.");
extern ConVar sv_gravity;

// Idle chatter
ConVar npc_soldat_chatter("npc_soldat_chatter", "1", FCVAR_NONE, "1 = relaxed soldats converse amongst themselves.");
ConVar npc_soldat_chatter_range("npc_soldat_chatter_range", "12", FCVAR_NONE, "Metres: chatter proximity.");
ConVar npc_soldat_chatter_min("npc_soldat_chatter_min", "7", FCVAR_NONE, "Min seconds between chatter exchanges.");
ConVar npc_soldat_chatter_max("npc_soldat_chatter_max", "18", FCVAR_NONE, "Max seconds between chatter exchanges.");
ConVar npc_soldat_chatter_lines("npc_soldat_chatter_lines", "3", FCVAR_NONE, "Max back-and-forth chatter lines.");

// Idle team patrol
ConVar npc_soldat_patrol("npc_soldat_patrol", "1", FCVAR_NONE, "1 = idle soldats patrol in teams on navmesh.");
ConVar npc_soldat_patrol_solo("npc_soldat_patrol_solo", "0", FCVAR_NONE, "1 = solo soldat patrols alone.");
ConVar npc_soldat_patrol_range_min("npc_soldat_patrol_range_min", "15", FCVAR_NONE, "Metres: shortest patrol leg.");
ConVar npc_soldat_patrol_range_max("npc_soldat_patrol_range_max", "45", FCVAR_NONE, "Metres: longest patrol leg.");
ConVar npc_soldat_patrol_wait_min("npc_soldat_patrol_wait_min", "6", FCVAR_NONE, "Min seconds halt between patrol legs.");
ConVar npc_soldat_patrol_wait_max("npc_soldat_patrol_wait_max", "14", FCVAR_NONE, "Max seconds halt between patrol legs.");
ConVar npc_soldat_patrol_regroup("npc_soldat_patrol_regroup", "10", FCVAR_NONE, "Metres: wait for stragglers before next patrol leg.");
ConVar npc_soldat_formation_spacing("npc_soldat_formation_spacing", "3", FCVAR_NONE, "Metres between soldiers in patrol formation.");

#ifdef PLAYER_SQUADNAME
#define SOLDAT_PLAYER_SQUADNAME PLAYER_SQUADNAME
#else
#define SOLDAT_PLAYER_SQUADNAME "player_squad"
#endif

enum SoldatPatrolForm_t
{
	SOLDAT_PATROL_COLUMN = 0,
	SOLDAT_PATROL_WEDGE,
	SOLDAT_PATROL_CIRCLE
};

// ---------------------------------------------------------------------------
// Roles & Camos & Russian Voices
// ---------------------------------------------------------------------------
struct SoldatRoleDef_t
{
	const char* pszName;
	const char* pszWeapon;
	const char* pszSidearm;
	int			iFrags;
	int			iBaseProf;
};

static const SoldatRoleDef_t s_Roles[SOLDAT_ROLE_COUNT] =
{
	{ "rifleman",	"weapon_css_ak47",		NULL,				2, 2 },
	{ "leader",		"weapon_css_mp5navy",	"weapon_css_glock",	1, 2 },
	{ "autorifle",	"weapon_css_m249",		"weapon_css_glock",	1, 1 },
	{ "grenadier",	"weapon_css_ak47",		NULL,				3, 2 },
	{ "medic",		"weapon_css_tmp",		NULL,				1, 1 },
	{ "marksman",	"weapon_css_ak47",		"weapon_css_glock",	1, 3 },
	{ "rto",		"weapon_css_mp5navy",	NULL,				1, 2 },
	{ "at",			"weapon_css_tmp",		"weapon_css_glock",	1, 2 },
	{ "sniper",		"weapon_css_awp",		"weapon_css_glock",	0, 4 },
	{ "hsniper",	"weapon_css_awp",		"weapon_css_glock",	0, 4 },
	{ "breacher",	"weapon_css_xm1014",	"weapon_css_glock",	2, 2 },
};

static const int s_RoleWeights[SOLDAT_ROLE_COUNT] =
{
	36, 6, 9, 9, 7, 7, 6, 6, 4, 2, 8
};

static int SoldatRandomRole()
{
	int total = 0;
	for (int i = 0; i < SOLDAT_ROLE_COUNT; i++)
		total += s_RoleWeights[i];
	int r = RandomInt(0, total - 1);
	for (int i = 0; i < SOLDAT_ROLE_COUNT; i++)
	{
		if (r < s_RoleWeights[i])
			return i;
		r -= s_RoleWeights[i];
	}
	return SOLDAT_ROLE_RIFLEMAN;
}

struct SoldatCamo_t { const char* pszAlias; const char* pszFolder; };
static const SoldatCamo_t s_Camos[] =
{
	{ "urban",		"urbnsobr_troopers" },
	{ "woodland",	"woodsobr_troopers" },
	{ "wooden",		"woodomoh_troopers" },
	{ "desert",		"russiand_troopers" },
	{ "standard",	"russians_troopers" },
};

static const char* s_pszRoleModelFile[SOLDAT_ROLE_COUNT] =
{
	"visor_soldier_visor_up",
	"commander",
	"helmet_goggles_soldier",
	"goggles_soldier",
	"beret_soldier",
	"boonie_soldier",
	"visor_soldier",
	"visor_soldier_visor_up",
	"gear_soldier",
	"boonie_soldier",
	"helmet_goggles_soldier",
};

static const char* SoldatCamoFolder()
{
	const char* psz = npc_soldat_camo.GetString();
	if (!Q_stricmp(psz, "random"))
		return s_Camos[RandomInt(0, ARRAYSIZE(s_Camos) - 1)].pszFolder;
	for (int i = 0; i < ARRAYSIZE(s_Camos); i++)
	{
		if (!Q_stricmp(psz, s_Camos[i].pszAlias))
			return s_Camos[i].pszFolder;
	}
	return psz[0] ? psz : s_Camos[0].pszFolder;
}

CON_COMMAND(npc_soldat_camo_list, "Lists the soldat camo sets")
{
	for (int i = 0; i < ARRAYSIZE(s_Camos); i++)
		Msg("  %-10s -> models/taggart/%s/\n", s_Camos[i].pszAlias, s_Camos[i].pszFolder);
	Msg("  random     -> a random set per soldat\n");
	Msg("current: %s\n", npc_soldat_camo.GetString());
}

static const char* s_pszVoices[] = { "alexei", "dmitri", "ivan", "nikolai", "pavel", "sergei" };

static const char* s_pszVoiceCats[] =
{
	"ack", "aid", "alone_contact", "alone_fight", "alone_mandown", "alone_reload", "attack", "blast_near",
	"clear", "contact", "contact_above", "contact_air", "contact_behind", "contact_close", "contact_creature",
	"contact_front", "contact_giant", "contact_left", "contact_many", "contact_right", "contact_unknown",
	"contact_vehicle", "cover", "creature_dead", "down", "flanked", "frag_out", "freaked", "glimpse", "grenade",
	"heard", "hold", "hurt", "kill", "low_ammo", "mandown", "medic", "moving", "panic", "point", "radio_contact",
	"reload", "shoot_it", "startle", "suppressed", "talk", "under_fire", "where_is", "withdraw",
};

static const int s_CommandSuccession[] =
{
	SOLDAT_ROLE_LEADER,
	SOLDAT_ROLE_RTO,
	SOLDAT_ROLE_RIFLEMAN,
	SOLDAT_ROLE_GRENADIER,
	SOLDAT_ROLE_BREACHER,
	SOLDAT_ROLE_AT,
	SOLDAT_ROLE_MARKSMAN,
	SOLDAT_ROLE_AUTORIFLE,
	SOLDAT_ROLE_MEDIC,
	SOLDAT_ROLE_SNIPER,
	SOLDAT_ROLE_HSNIPER,
};

static int SoldatCommandRank(int iRole)
{
	for (int i = 0; i < ARRAYSIZE(s_CommandSuccession); i++)
	{
		if (s_CommandSuccession[i] == iRole)
			return i;
	}
	return ARRAYSIZE(s_CommandSuccession);
}

BEGIN_DATADESC(CNPC_Soldat)
	DEFINE_KEYFIELD(m_iRole, FIELD_INTEGER, "soldatrole"),
	DEFINE_KEYFIELD(m_iVoice, FIELD_INTEGER, "soldatvoice"),
	DEFINE_KEYFIELD(m_iAutoSquad, FIELD_INTEGER, "soldatautosquad"),
	DEFINE_KEYFIELD(m_iPatrol, FIELD_INTEGER, "soldatpatrol"),
	DEFINE_FIELD(m_flNextAutoSquadT, FIELD_TIME),
	DEFINE_FIELD(m_flNextCommandCheckT, FIELD_TIME),
	DEFINE_FIELD(m_flSkill, FIELD_FLOAT),
	DEFINE_FIELD(m_flNerve, FIELD_FLOAT),
	DEFINE_FIELD(m_flFear, FIELD_FLOAT),
	DEFINE_FIELD(m_flDiscipline, FIELD_FLOAT),
	DEFINE_FIELD(m_iszPrimary, FIELD_STRING),
	DEFINE_FIELD(m_bActingLeader, FIELD_BOOLEAN),
	DEFINE_FIELD(m_flLastThinkT, FIELD_TIME),
	DEFINE_FIELD(m_iLastProficiency, FIELD_INTEGER),
	DEFINE_FIELD(m_flNextWeaponCheckT, FIELD_TIME),
	DEFINE_FIELD(m_flPistolNearT, FIELD_TIME),
	DEFINE_FIELD(m_flNextMedicCallT, FIELD_TIME),
	DEFINE_FIELD(m_flNextVoiceT, FIELD_TIME),
	DEFINE_FIELD(m_flNextRadioT, FIELD_TIME),
	DEFINE_FIELD(m_flNextIdleTalkT, FIELD_TIME),
	DEFINE_FIELD(m_bKillSpoken, FIELD_BOOLEAN),
	DEFINE_FIELD(m_flNextChatT, FIELD_TIME),
	DEFINE_FIELD(m_flChatReplyT, FIELD_TIME),
	DEFINE_FIELD(m_hChatPartner, FIELD_EHANDLE),
	DEFINE_FIELD(m_iChatLeft, FIELD_INTEGER),
	DEFINE_FIELD(m_hHealTarget, FIELD_EHANDLE),
	DEFINE_FIELD(m_flNextHealCheckT, FIELD_TIME),
	DEFINE_FIELD(m_flHealGiveUpT, FIELD_TIME),
	DEFINE_FIELD(m_flNextHealKickT, FIELD_TIME),
	DEFINE_FIELD(m_flNextHealPlayerT, FIELD_TIME),
	DEFINE_FIELD(m_flNextHealAllyT, FIELD_TIME),
	DEFINE_FIELD(m_flShakenUntilT, FIELD_TIME),
	DEFINE_FIELD(m_iShakenProf, FIELD_INTEGER),
	DEFINE_FIELD(m_bWasInPlayerSquad, FIELD_BOOLEAN),
	DEFINE_FIELD(m_vecPatrolGoal, FIELD_POSITION_VECTOR),
	DEFINE_FIELD(m_vecPatrolDir, FIELD_VECTOR),
	DEFINE_FIELD(m_vecPatrolSlotGoal, FIELD_POSITION_VECTOR),
	DEFINE_FIELD(m_bPatrolMoving, FIELD_BOOLEAN),
	DEFINE_FIELD(m_bPatrolSlotActive, FIELD_BOOLEAN),
	DEFINE_FIELD(m_flPatrolRestUntilT, FIELD_TIME),
	DEFINE_FIELD(m_flPatrolRestStartT, FIELD_TIME),
	DEFINE_FIELD(m_flPatrolGiveUpT, FIELD_TIME),
	DEFINE_FIELD(m_flNextPatrolThinkT, FIELD_TIME),
	DEFINE_FIELD(m_flNextPatrolKickT, FIELD_TIME),
	DEFINE_FIELD(m_iPatrolForm, FIELD_INTEGER),
END_DATADESC()

//-----------------------------------------------------------------------------
CNPC_Soldat::CNPC_Soldat()
{
	m_iRole = -1;
	m_iVoice = -1;
	m_iAutoSquad = -1;
	m_flNextAutoSquadT = m_flNextCommandCheckT = 0.0f;
	m_flSkill = 1.0f;
	m_flNerve = 1.0f;
	m_flFear = 0.4f;
	m_flDiscipline = 0.5f;
	m_iszPrimary = NULL_STRING;
	m_bActingLeader = false;
	m_flLastThinkT = 0.0f;
	m_iLastProficiency = -1;
	m_flNextWeaponCheckT = m_flPistolNearT = 0.0f;
	m_flNextMedicCallT = 0.0f;

	m_flNextVoiceT = m_flNextRadioT = m_flNextIdleTalkT = 0.0f;
	m_bKillSpoken = false;
	m_bPrecached = false;

	m_flNextChatT = 0.0f;
	m_flChatReplyT = 0.0f;
	m_hChatPartner = NULL;
	m_iChatLeft = 0;

	m_hHealTarget = NULL;
	m_flNextHealCheckT = m_flHealGiveUpT = m_flNextHealKickT = m_flNextHealPlayerT = m_flNextHealAllyT = 0.0f;

	m_iPatrol = -1;
	m_flShakenUntilT = 0.0f;
	m_iShakenProf = 0;
	m_bWasInPlayerSquad = false;

	m_vecPatrolGoal = vec3_origin;
	m_vecPatrolDir = Vector(1, 0, 0);
	m_vecPatrolSlotGoal = vec3_origin;
	m_bPatrolMoving = false;
	m_bPatrolSlotActive = false;
	m_flPatrolRestUntilT = m_flPatrolRestStartT = m_flPatrolGiveUpT = m_flNextPatrolThinkT = m_flNextPatrolKickT = 0.0f;
	m_iPatrolForm = SOLDAT_PATROL_COLUMN;

	if (npc_soldat_player_ally.GetBool())
		AddSpawnFlags(SF_COMBINE_COMMANDABLE | SF_COMBINE_REGENERATE);
}

Class_T CNPC_Soldat::Classify(void)
{
	if (npc_soldat_player_ally.GetBool())
		return CLASS_PLAYER_ALLY;
	return BaseClass::Classify();
}

bool CNPC_Soldat::CanBePlayerSquadmate()
{
	return npc_soldat_player_ally.GetBool();
}

TacticalRole_t CNPC_Soldat::GetDefaultTacticalRole() const
{
	if (m_iRole == SOLDAT_ROLE_SNIPER || m_iRole == SOLDAT_ROLE_HSNIPER || m_iRole == SOLDAT_ROLE_MARKSMAN || m_iRole == SOLDAT_ROLE_AUTORIFLE)
		return TACTICAL_ROLE_OVERWATCH;
	if (m_iRole == SOLDAT_ROLE_BREACHER)
		return TACTICAL_ROLE_BREACHER;
	if (m_iRole == SOLDAT_ROLE_LEADER || m_iRole == SOLDAT_ROLE_RTO || m_iRole == SOLDAT_ROLE_MEDIC)
		return TACTICAL_ROLE_SUPPORT;
	return TACTICAL_ROLE_ASSAULT;
}

bool CNPC_Soldat::UsesCustomTactics() const
{
	return !HasSpawnFlags(SF_NPC_USE_VANILLA_TACTICS) && BaseClass::UsesCustomTactics();
}

int CNPC_Soldat::SelectCustomDoctrineSchedule(void)
{
	if (!UsesCustomTactics())
		return SCHED_NONE;

	return BaseClass::SelectCustomDoctrineSchedule();
}

//-----------------------------------------------------------------------------
// Spawn & Precache
//-----------------------------------------------------------------------------
void CNPC_Soldat::Spawn()
{
	if (m_iRole < 0)
		m_iRole = npc_soldat_random_roles.GetBool() ? SoldatRandomRole() : SOLDAT_ROLE_RIFLEMAN;
	m_iRole = SoldatClampI(m_iRole, 0, SOLDAT_ROLE_COUNT - 1);
	if (m_iVoice < 0 || m_iVoice >= ARRAYSIZE(s_pszVoices))
		m_iVoice = entindex() % ARRAYSIZE(s_pszVoices);

	m_flSkill = RandomFloat(0.8f, 1.25f);
	m_flNerve = RandomFloat(0.8f, 1.2f);
	m_flFear = RandomFloat(0.2f, 0.7f);
	m_flDiscipline = RandomFloat(0.2f, 0.8f);

	m_flNextChatT = gpGlobals->curtime + RandomFloat(2.0f, npc_soldat_chatter_max.GetFloat());
	m_flNextAutoSquadT = gpGlobals->curtime + RandomFloat(0.5f, 1.5f);

	const SoldatRoleDef_t& R = s_Roles[m_iRole];

	if (GetModelName() == NULL_STRING)
	{
		if (npc_soldat_model.GetString()[0])
			SetModelName(AllocPooledString(npc_soldat_model.GetString()));
		else
			SetModelName(AllocPooledString(CFmtStr("models/taggart/%s/%s.mdl", SoldatCamoFolder(), s_pszRoleModelFile[m_iRole])));
	}

	if (m_spawnEquipment == NULL_STRING)
		m_spawnEquipment = AllocPooledString(R.pszWeapon);

	m_iNumGrenades = R.iFrags;

	BaseClass::Spawn();

	m_Tactics.SetSoldatRole(m_iRole);
	m_Tactics.SetDoctrine(GetDefaultTacticsDoctrine());
	m_Tactics.SetRole(GetDefaultTacticalRole());

	if (m_iRole == SOLDAT_ROLE_MEDIC)
	{
		inputdata_t dummy;
		InputSetMedicOn(dummy);
	}
}

void CNPC_Soldat::Precache()
{
	if (m_iRole < 0)
	{
		for (int r = 0; r < SOLDAT_ROLE_COUNT; r++)
		{
			UTIL_PrecacheOther(s_Roles[r].pszWeapon);
			if (s_Roles[r].pszSidearm)
				UTIL_PrecacheOther(s_Roles[r].pszSidearm);
		}
		for (int c = 0; c < ARRAYSIZE(s_Camos); c++)
		{
			if (Q_stricmp(npc_soldat_camo.GetString(), "random") && Q_stricmp(s_Camos[c].pszFolder, SoldatCamoFolder()))
				continue;
			for (int r = 0; r < SOLDAT_ROLE_COUNT; r++)
				PrecacheModel(CFmtStr("models/taggart/%s/%s.mdl", s_Camos[c].pszFolder, s_pszRoleModelFile[r]));
		}
		UTIL_PrecacheOther("weapon_rpg");
		UTIL_PrecacheOther("weapon_frag");
		for (int i = 0; i < ARRAYSIZE(s_pszVoices); i++)
			for (int j = 0; j < ARRAYSIZE(s_pszVoiceCats); j++)
				PrecacheScriptSound(CFmtStr("VAC_RU.%s.%s", s_pszVoices[i], s_pszVoiceCats[j]));
		PrecacheScriptSound("VAC_RU.radio_blip");
		BaseClass::Precache();
		return;
	}

	const SoldatRoleDef_t& R = s_Roles[SoldatClampI(m_iRole, 0, SOLDAT_ROLE_COUNT - 1)];

	if (GetModelName() != NULL_STRING)
		PrecacheModel(STRING(GetModelName()));
	UTIL_PrecacheOther(R.pszWeapon);
	if (R.pszSidearm)
		UTIL_PrecacheOther(R.pszSidearm);
	if (m_iRole == SOLDAT_ROLE_AT && npc_soldat_at_use_rpg.GetBool())
		UTIL_PrecacheOther("weapon_rpg");
	UTIL_PrecacheOther("weapon_frag");

	int iVoice = (m_iVoice >= 0 && m_iVoice < ARRAYSIZE(s_pszVoices)) ? m_iVoice : 0;
	for (int i = 0; i < ARRAYSIZE(s_pszVoiceCats); i++)
		PrecacheScriptSound(CFmtStr("VAC_RU.%s.%s", s_pszVoices[iVoice], s_pszVoiceCats[i]));
	PrecacheScriptSound("VAC_RU.radio_blip");

	BaseClass::Precache();
}

void CNPC_Soldat::PostNPCInit()
{
	BaseClass::PostNPCInit();

	const SoldatRoleDef_t& R = s_Roles[m_iRole];

	if (!GetActiveWeapon())
		GiveWeapon(AllocPooledString(R.pszWeapon));

	if (GetActiveWeapon())
		m_iszPrimary = AllocPooledString(GetActiveWeapon()->GetClassname());

	if (R.pszSidearm && !Weapon_OwnsThisType(R.pszSidearm))
		GiveWeaponHolstered(AllocPooledString(R.pszSidearm));

	if (m_iRole == SOLDAT_ROLE_AT && npc_soldat_at_use_rpg.GetBool() && !Weapon_OwnsThisType("weapon_rpg"))
		GiveWeaponHolstered(AllocPooledString("weapon_rpg"));

	if (m_iRole == SOLDAT_ROLE_SNIPER || m_iRole == SOLDAT_ROLE_HSNIPER)
		SetDistLook(6000.0f);
	else if (m_iRole == SOLDAT_ROLE_MARKSMAN)
		SetDistLook(4000.0f);

	m_Tactics.SetSoldatRole(m_iRole);
	m_Tactics.SetDoctrine(GetDefaultTacticsDoctrine());
	m_Tactics.SetRole(GetDefaultTacticalRole());

	m_flLastThinkT = gpGlobals->curtime;
}

//-----------------------------------------------------------------------------
// Think
//-----------------------------------------------------------------------------
void CNPC_Soldat::PrescheduleThink()
{
	BaseClass::PrescheduleThink(); // Updates CNPC_Combine::m_Tactics once

	if (!IsAlive())
		return;

	float now = gpGlobals->curtime;
	float dt = SoldatClampF(now - m_flLastThinkT, 0.0f, 1.0f);
	m_flLastThinkT = now;

	UpdateFeelings(dt);
	UpdateProficiency();
	UpdateWeaponSwap();
	UpdateAutoSquad();
	UpdateCommandSuccession();
	UpdateVoice();
	UpdateChatReply();
	UpdateIdleChatter();
	UpdateMedic();
	UpdatePlayerSquadWatch();
	UpdatePatrol();
}

bool CNPC_Soldat::IsHeavyEnemy(CBaseEntity* pEnemy)
{
	return pEnemy && (FClassnameIs(pEnemy, "npc_strider") || FClassnameIs(pEnemy, "npc_combinegunship") ||
		FClassnameIs(pEnemy, "npc_helicopter") || FClassnameIs(pEnemy, "npc_combinedropship") || FClassnameIs(pEnemy, "npc_t72"));
}

void CNPC_Soldat::UpdateFeelings(float dt)
{
	if (!UsesCustomTactics())
		return;

	if (GetState() == NPC_STATE_COMBAT && !IsMoving() && m_Tactics.WantsTacticalCrouch())
	{
		DesireCrouch();
		if (!IsCrouching())
			Crouch();
	}
	else if (m_Tactics.WantsTacticalStand())
	{
		DesireStand();
		if (IsCrouching())
			Stand();
		m_Tactics.ConsumeHighLowRelease();
	}
	else if (m_Tactics.IsSuppressed() && !IsMoving() && GetState() == NPC_STATE_COMBAT &&
		m_iRole != SOLDAT_ROLE_SNIPER && m_iRole != SOLDAT_ROLE_HSNIPER)
	{
		DesireCrouch();
	}
}

void CNPC_Soldat::UpdateProficiency()
{
	int prof = ComputeProficiency();
	if (prof == m_iLastProficiency)
		return;
	m_iLastProficiency = prof;
	SetCurrentWeaponProficiency((WeaponProficiency_t)prof);
}

WeaponProficiency_t CNPC_Soldat::CalcWeaponProficiency(CBaseCombatWeapon* pWeapon)
{
	return (WeaponProficiency_t)ComputeProficiency();
}

//-----------------------------------------------------------------------------
// Sidearm when primary dry in CQC; AT gunners switch to RPG against armor
//-----------------------------------------------------------------------------
void CNPC_Soldat::UpdateWeaponSwap()
{
	float now = gpGlobals->curtime;
	if (now < m_flNextWeaponCheckT || m_iszPrimary == NULL_STRING)
		return;
	m_flNextWeaponCheckT = now + 0.5f;

	CBaseCombatWeapon* pActive = GetActiveWeapon();
	if (!pActive || IsInAScript())
		return;

	CBaseEntity* pEnemy = GetEnemy();
	float flDist = pEnemy ? (pEnemy->GetAbsOrigin() - GetAbsOrigin()).Length() / SOLDAT_M2U : 9999.0f;

	CBaseCombatWeapon* pPrimary = Weapon_OwnsThisType(STRING(m_iszPrimary));
	const char* pszSide = s_Roles[m_iRole].pszSidearm;
	CBaseCombatWeapon* pPistol = pszSide ? Weapon_OwnsThisType(pszSide) : NULL;
	CBaseCombatWeapon* pRPG = (m_iRole == SOLDAT_ROLE_AT && npc_soldat_at_use_rpg.GetBool()) ? Weapon_OwnsThisType("weapon_rpg") : NULL;

	bool bOnPistol = pPistol && pActive == pPistol;
	bool bOnRPG = pRPG && pActive == pRPG;

	if (pRPG)
	{
		if (!bOnRPG && IsHeavyEnemy(pEnemy))
		{
			Weapon_Switch(pRPG);
			return;
		}
		if (bOnRPG && !IsHeavyEnemy(pEnemy) && pPrimary)
		{
			Weapon_Switch(pPrimary);
			return;
		}
	}

	if (!pPistol || !pPrimary)
		return;

	if (!bOnPistol && !bOnRPG && pActive->UsesClipsForAmmo1() && pActive->Clip1() <= 0 && flDist < 15.0f)
	{
		Weapon_Switch(pPistol);
		m_flPistolNearT = now;
		return;
	}

	if (bOnPistol)
	{
		if (flDist < 22.0f)
			m_flPistolNearT = now;
		else if (now - m_flPistolNearT > 4.0f)
			Weapon_Switch(pPrimary);
	}
}

void CNPC_Soldat::OnLeaderLost(WeaponProficiency_t prof, float flStun)
{
	m_flShakenUntilT = gpGlobals->curtime + npc_soldat_leader_down_duration.GetFloat();
	m_iShakenProf = (int)prof;
	SetCurrentWeaponProficiency(prof);
	m_iLastProficiency = (int)prof;
	m_flNextAttack = gpGlobals->curtime + flStun;
	ClearSchedule("Squad leader down");
}

void CNPC_Soldat::HandleLeaderDown()
{
	CAI_Squad* pSquad = GetSquad();
	if (!pSquad)
		return;

	AISquadIter_t iter;
	for (CAI_BaseNPC* p = pSquad->GetFirstMember(&iter); p; p = pSquad->GetNextMember(&iter))
	{
		CNPC_Soldat* pS = dynamic_cast<CNPC_Soldat*>(p);
		if (pS && pS != this && pS->IsAlive() && pS->IsLeaderRole())
			return;
	}

	CNPC_Soldat* pRTO = NULL;
	for (CAI_BaseNPC* p = pSquad->GetFirstMember(&iter); p; p = pSquad->GetNextMember(&iter))
	{
		CNPC_Soldat* pS = dynamic_cast<CNPC_Soldat*>(p);
		if (pS && pS != this && pS->IsAlive() && pS->GetSoldatRole() == SOLDAT_ROLE_RTO)
		{
			pRTO = pS;
			break;
		}
	}

	if (pRTO)
	{
		pRTO->m_bActingLeader = true;
		pRTO->EmitSound("VAC_RU.radio_blip");
		pRTO->PlayVoice("radio_contact", true);
		return;
	}

	WeaponProficiency_t prof = (WeaponProficiency_t)SoldatClampI(npc_soldat_leader_down_proficiency.GetInt(), (int)WEAPON_PROFICIENCY_POOR, (int)WEAPON_PROFICIENCY_PERFECT);
	CNPC_Soldat* pReporter = NULL;

	for (CAI_BaseNPC* p = pSquad->GetFirstMember(&iter); p; p = pSquad->GetNextMember(&iter))
	{
		if (p == this || !p->IsAlive())
			continue;

		CNPC_Soldat* pS = dynamic_cast<CNPC_Soldat*>(p);
		if (pS)
		{
			pS->OnLeaderLost(prof, npc_soldat_leader_down_stun.GetFloat());
			if (!pReporter)
				pReporter = pS;
		}
	}

	if (pReporter)
	{
		pReporter->EmitSound("VAC_RU.radio_blip");
		pReporter->PlayVoice("radio_contact", true);
	}
}

void CNPC_Soldat::Event_Killed(const CTakeDamageInfo& info)
{
	m_hHealTarget = NULL;

	if (IsLeaderRole() && npc_soldat_leader_down.GetBool())
		HandleLeaderDown();

	BaseClass::Event_Killed(info);
}

void CNPC_Soldat::UpdateOnRemove(void)
{
	m_Tactics.OnKilled();
	BaseClass::UpdateOnRemove();
}

int CNPC_Soldat::OnTakeDamage_Alive(const CTakeDamageInfo& info)
{
	int ret = BaseClass::OnTakeDamage_Alive(info);

	const float flNow = gpGlobals->curtime;
	if (ret > 0 && IsAlive() && flNow >= m_flNextMedicCallT && m_iRole != SOLDAT_ROLE_MEDIC &&
		(float)GetHealth() / (float)MAX(GetMaxHealth(), 1) < 0.5f)
	{
		CNPC_Soldat* pMedic = FindSquadMedic();
		if (pMedic)
		{
			m_flNextMedicCallT = flNow + 12.0f;
			PlayVoice("medic", true, 2.0f);
			pMedic->PlayVoice("aid", true, 2.0f);
			pMedic->RequestHeal(this);
		}
	}

	return ret;
}

CNPC_Soldat* CNPC_Soldat::FindSquadMedic()
{
	CAI_Squad* pSquad = GetSquad();
	if (!pSquad)
		return NULL;

	AISquadIter_t iter;
	for (CAI_BaseNPC* p = pSquad->GetFirstMember(&iter); p; p = pSquad->GetNextMember(&iter))
	{
		CNPC_Soldat* pS = dynamic_cast<CNPC_Soldat*>(p);
		if (pS && pS != this && pS->IsAlive() && pS->GetSoldatRole() == SOLDAT_ROLE_MEDIC)
			return pS;
	}
	return NULL;
}

bool CNPC_Soldat::ShouldInvestigateSound(CSound* pSound, CBaseEntity* pOwner)
{
	if (m_iRole == SOLDAT_ROLE_SNIPER || m_iRole == SOLDAT_ROLE_HSNIPER)
		return false;

	if (!npc_soldat_investigate_following.GetBool() && m_FollowBehavior.GetFollowTarget())
		return false;

	return true;
}

void CNPC_Soldat::OnListened()
{
	BaseClass::OnListened();

	if (HasCondition(COND_HEAR_BULLET_IMPACT))
	{
		if (m_Tactics.GetSuppression() >= 65.0f)
			PlayVoice("suppressed");
		else if (m_Tactics.GetSuppression() >= 25.0f && !HasCondition(COND_SEE_ENEMY))
			PlayVoice("under_fire");
	}

	if (HasCondition(COND_HEAR_DANGER))
		PlayVoice("grenade", true, 3.0f);

	if ((m_NPCState == NPC_STATE_IDLE || m_NPCState == NPC_STATE_ALERT) &&
		(HasCondition(COND_HEAR_COMBAT) || HasCondition(COND_HEAR_BULLET_IMPACT)))
	{
		CSound* pSound = GetBestSound(SOUND_COMBAT | SOUND_BULLET_IMPACT);
		if (pSound)
		{
			Vector vecAt = pSound->GetSoundReactOrigin();
			float flDist = (vecAt - GetAbsOrigin()).Length() / SOLDAT_M2U;
			m_flChatReplyT = 0.0f;
			AddLookTarget(vecAt + Vector(0, 0, 40), 0.8f, 1.5f, 0.1f);
			PlayVoice(flDist < 60.0f ? "startle" : "heard", false, 4.0f);
		}
	}
}

void CNPC_Soldat::UpdateCommandSuccession()
{
	const float now = gpGlobals->curtime;
	if (now < m_flNextCommandCheckT)
		return;
	m_flNextCommandCheckT = now + 1.0f;

	if (m_iRole == SOLDAT_ROLE_LEADER)
	{
		m_bActingLeader = false;
		return;
	}

	CAI_Squad* pSquad = GetSquad();
	if (!pSquad)
	{
		m_bActingLeader = false;
		return;
	}

	CNPC_Soldat* pBest = NULL;
	int iBestRank = 0x7FFFFFFF;
	AISquadIter_t iter;
	for (CAI_BaseNPC* p = pSquad->GetFirstMember(&iter); p; p = pSquad->GetNextMember(&iter))
	{
		CNPC_Soldat* pS = dynamic_cast<CNPC_Soldat*>(p);
		if (!pS || !pS->IsAlive())
			continue;
		const int iRank = SoldatCommandRank(pS->m_iRole);
		if (iRank < iBestRank)
		{
			iBestRank = iRank;
			pBest = pS;
		}
	}

	const bool bWas = m_bActingLeader;
	m_bActingLeader = (pBest == this);
	if (m_bActingLeader && !bWas)
		PlayVoice("ack", false, 3.0f);
}

//-----------------------------------------------------------------------------
// Auto Squad (Soldat-only; never recruits Citizens or enters player_squad)
//-----------------------------------------------------------------------------
void CNPC_Soldat::UpdateAutoSquad()
{
	const float now = gpGlobals->curtime;
	if (now < m_flNextAutoSquadT)
		return;
	m_flNextAutoSquadT = now + 2.0f + RandomFloat(0.0f, 0.5f);

	if (!IsAlive() || GetSquad() || !AutoSquadEnabled() || IsInAScript())
		return;

	const float flRange = npc_soldat_auto_squad_range.GetFloat() * SOLDAT_M2U;
	const int   nMax = MAX(2, npc_soldat_auto_squad_max.GetInt());

	CBaseEntity* pList[64];
	int nCount = UTIL_EntitiesInSphere(pList, ARRAYSIZE(pList), GetAbsOrigin(), flRange, FL_NPC);

	CNPC_Soldat* pBestSquadded = NULL;
	CNPC_Soldat* pBestLoner = NULL;
	float flSquadded = FLT_MAX, flLoner = FLT_MAX;

	for (int i = 0; i < nCount; i++)
	{
		CNPC_Soldat* pS = dynamic_cast<CNPC_Soldat*>(pList[i]);
		if (!pS || pS == this || !pS->IsAlive() || !pS->AutoSquadEnabled() || pS->InPlayerSquad())
			continue;

		if (IRelationType(pS) == D_HT)
			continue;

		const float flDist = GetAbsOrigin().DistToSqr(pS->GetAbsOrigin());

		if (pS->GetSquad())
		{
			if (pS->GetSquad()->NumMembers() < nMax && flDist < flSquadded)
			{
				flSquadded = flDist;
				pBestSquadded = pS;
			}
		}
		else if (flDist < flLoner)
		{
			flLoner = flDist;
			pBestLoner = pS;
		}
	}

	if (pBestSquadded)
	{
		AddToSquad(AllocPooledString(pBestSquadded->GetSquad()->GetName()));
	}
	else if (pBestLoner)
	{
		char szName[64];
		Q_snprintf(szName, sizeof(szName), "soldat_squad_%d", entindex());
		string_t iszName = AllocPooledString(szName);
		pBestLoner->AddToSquad(iszName);
		AddToSquad(iszName);
	}
}

void CNPC_Soldat::BuildScheduleTestBits()
{
	BaseClass::BuildScheduleTestBits();
}

int CNPC_Soldat::SelectCombatSchedule()
{
	if (UsesCustomTactics())
	{
		int nTacticalSched = SelectCustomDoctrineSchedule();
		if (nTacticalSched != SCHED_NONE)
		{
			if (nTacticalSched == SCHED_COMBINE_TACTICS_MOVE || nTacticalSched == SCHED_COMBINE_TACTICS_MOVE_AIM)
				PlayVoice("moving", false, 5.0f);
			else if (nTacticalSched == SCHED_COMBINE_TACTICS_FALLBACK)
				PlayVoice("withdraw", false, 5.0f);
			return nTacticalSched;
		}
	}

	return BaseClass::SelectCombatSchedule();
}

int CNPC_Soldat::SelectSchedule()
{
	// Medic goes to wounded ally or player
	if (m_iRole == SOLDAT_ROLE_MEDIC && !IsInAScript())
	{
		CBaseEntity* pHeal = m_hHealTarget.Get();
		if (pHeal && !MedicInRange(pHeal))
		{
			SetTarget(pHeal);
			return SCHED_TARGET_CHASE;
		}
	}

	// Idle team patrol (navmesh)
	if (!IsInAScript() && GetState() != NPC_STATE_COMBAT)
	{
		const int iPatrol = SelectPatrolSchedule();
		if (iPatrol != SCHED_NONE)
			return iPatrol;
	}

	return BaseClass::SelectSchedule();
}

void CNPC_Soldat::OnStartSchedule(int scheduleType)
{
	BaseClass::OnStartSchedule(scheduleType);

	bool bAlone = !GetSquad() || GetSquad()->NumMembers() <= 1;

	if (scheduleType == SCHED_COMBINE_RANGE_ATTACK2 || scheduleType == SCHED_COMBINE_GRENADE_AND_RELOAD || scheduleType == SCHED_COMBINE_TOSS_GRENADE_COVER1)
		PlayVoice("frag_out", true);
	else if (scheduleType == SCHED_RELOAD || scheduleType == SCHED_COMBINE_HIDE_AND_RELOAD)
		PlayVoice(bAlone ? "alone_reload" : "reload");
	else if (scheduleType == SCHED_COMBINE_TAKE_COVER1)
	{
		if (RandomFloat(0, 1) < 0.35f)
			PlayVoice("cover");
	}
	else if (scheduleType == SCHED_COMBINE_PRESS_ATTACK || scheduleType == SCHED_COMBINE_ASSAULT)
	{
		if (RandomFloat(0, 1) < 0.4f)
			PlayVoice("moving");
	}
	else if (scheduleType == SCHED_COMBINE_ORDER_SURRENDER)
		PlayVoice("hold", true);
	else if (scheduleType == SCHED_COMBINE_BURNING_STAND)
		PlayVoice("hurt", true);
}

//-----------------------------------------------------------------------------
// Voice & Idle Chatter
//-----------------------------------------------------------------------------
bool CNPC_Soldat::PlayVoice(const char* pszCategory, bool bForce, float flGap)
{
	if (!npc_soldat_voice.GetBool() || !pszCategory)
		return false;
	if (GetFlags() & FL_DISSOLVING)
		return false;

	float now = gpGlobals->curtime;
	if (!bForce && now < m_flNextVoiceT)
		return false;

	int iVoice = (m_iVoice >= 0 && m_iVoice < ARRAYSIZE(s_pszVoices)) ? m_iVoice : 0;
	EmitSound(CFmtStr("VAC_RU.%s.%s", s_pszVoices[iVoice], pszCategory));

	m_flNextVoiceT = now + (flGap >= 0.0f ? flGap : npc_soldat_voice_gap.GetFloat());
	return true;
}

bool CNPC_Soldat::IsRelaxed()
{
	if (!IsAlive() || IsInAScript() || IsOnFire())
		return false;

	if (IsCurSchedule(SCHED_INVESTIGATE_SOUND, false))
		return false;

	const NPC_STATE state = GetState();
	if (state != NPC_STATE_IDLE && state != NPC_STATE_ALERT)
		return false;

	if (GetEnemy() || m_Tactics.GetSuppression() > 5.0f)
		return false;

	return true;
}

CNPC_Soldat* CNPC_Soldat::FindChatPartner()
{
	const float flRange = npc_soldat_chatter_range.GetFloat() * SOLDAT_M2U;

	CBaseEntity* pList[32];
	int nCount = UTIL_EntitiesInSphere(pList, ARRAYSIZE(pList), GetAbsOrigin(), flRange, FL_NPC);

	CNPC_Soldat* pBest = NULL;
	float flBest = FLT_MAX;

	for (int i = 0; i < nCount; i++)
	{
		CBaseEntity* pEnt = pList[i];
		if (!pEnt || pEnt == this)
			continue;

		CNPC_Soldat* pS = dynamic_cast<CNPC_Soldat*>(pEnt);
		if (!pS || !pS->IsAlive())
			continue;

		if (pS->m_flChatReplyT > 0.0f || !pS->IsRelaxed())
			continue;

		if (IRelationType(pS) == D_HT)
			continue;

		if (!FVisible(pS))
			continue;

		float flDist = GetAbsOrigin().DistToSqr(pS->GetAbsOrigin());
		if (flDist < flBest)
		{
			flBest = flDist;
			pBest = pS;
		}
	}

	return pBest;
}

void CNPC_Soldat::UpdateIdleChatter()
{
	if (!npc_soldat_chatter.GetBool() || !npc_soldat_voice.GetBool())
		return;

	const float now = gpGlobals->curtime;
	if (now < m_flNextChatT || m_flChatReplyT > 0.0f)
		return;

	if (!IsRelaxed())
		return;

	CNPC_Soldat* pPartner = FindChatPartner();
	if (!pPartner)
	{
		m_flNextChatT = now + 4.0f;
		return;
	}

	const float flMin = npc_soldat_chatter_min.GetFloat();
	const float flMax = MAX(flMin, npc_soldat_chatter_max.GetFloat());
	m_flNextChatT = now + RandomFloat(flMin, flMax);
	pPartner->m_flNextChatT = MAX(pPartner->m_flNextChatT, m_flNextChatT);

	PlayVoice(RandomFloat(0.0f, 1.0f) < 0.8f ? "talk" : "clear", true, 1.0f);
	AddLookTarget(pPartner->EyePosition(), 0.6f, 1.0f, 0.1f);

	pPartner->m_hChatPartner = this;
	pPartner->m_flChatReplyT = now + RandomFloat(1.8f, 3.2f);
	pPartner->m_iChatLeft = RandomInt(0, MAX(0, npc_soldat_chatter_lines.GetInt()));
}

void CNPC_Soldat::UpdateChatReply()
{
	if (m_flChatReplyT <= 0.0f || gpGlobals->curtime < m_flChatReplyT)
		return;

	const float now = gpGlobals->curtime;
	m_flChatReplyT = 0.0f;

	CNPC_Soldat* pTo = dynamic_cast<CNPC_Soldat*>(m_hChatPartner.Get());
	if (!pTo || !IsRelaxed() || !pTo->IsRelaxed() || !npc_soldat_chatter.GetBool())
	{
		m_iChatLeft = 0;
		return;
	}

	PlayVoice(RandomFloat(0.0f, 1.0f) < 0.65f ? "talk" : "ack", true, 1.0f);
	AddLookTarget(pTo->EyePosition(), 0.6f, 1.0f, 0.1f);

	if (m_iChatLeft > 0)
	{
		pTo->m_hChatPartner = this;
		pTo->m_flChatReplyT = now + RandomFloat(2.0f, 4.0f);
		pTo->m_iChatLeft = m_iChatLeft - 1;
	}
	m_iChatLeft = 0;
}

const char* CNPC_Soldat::ContactCategory(CBaseEntity* pEnemy)
{
	if (!pEnemy)
		return "contact";

	if (IsHeavyEnemy(pEnemy))
		return (FClassnameIs(pEnemy, "npc_strider") || FClassnameIs(pEnemy, "npc_t72")) ? "contact_giant" : "contact_air";

	if (FClassnameIs(pEnemy, "npc_hunter"))
		return "contact_giant";

	switch (pEnemy->Classify())
	{
	case CLASS_ZOMBIE:
	case CLASS_HEADCRAB:
	case CLASS_ANTLION:
	case CLASS_BARNACLE:
		return "contact_creature";
	}

	if (GetEnemies() && GetEnemies()->NumEnemies() >= 3)
		return "contact_many";

	Vector vecTo = pEnemy->WorldSpaceCenter() - GetAbsOrigin();
	float flDist = vecTo.Length() / SOLDAT_M2U;
	if (vecTo.z > 150.0f)
		return "contact_above";
	if (flDist < 10.0f)
		return "contact_close";

	vecTo.z = 0;
	VectorNormalize(vecTo);
	Vector vecFwd, vecRight;
	GetVectors(&vecFwd, &vecRight, NULL);
	if (vecTo.Dot(vecFwd) < -0.3f)
		return "contact_behind";
	float flR = vecTo.Dot(vecRight);
	if (flR < -0.5f)
		return "contact_left";
	if (flR > 0.5f)
		return "contact_right";
	return "contact_front";
}

void CNPC_Soldat::FoundEnemySound(CBaseEntity* pEnemy)
{
	m_flChatReplyT = 0.0f;

	if (!npc_soldat_voice.GetBool())
		return;

	float now = gpGlobals->curtime;
	bool bAlone = !GetSquad() || GetSquad()->NumMembers() <= 1;
	const char* pszCat = ContactCategory(pEnemy);

	if (bAlone && !Q_stricmp(pszCat, "contact"))
		pszCat = "alone_contact";

	if ((m_iRole == SOLDAT_ROLE_LEADER || m_iRole == SOLDAT_ROLE_RTO) && now > m_flNextRadioT)
	{
		m_flNextRadioT = now + 90.0f;
		EmitSound("VAC_RU.radio_blip");
		PlayVoice("radio_contact", true, 3.0f);
		return;
	}

	PlayVoice(pszCat, true, 3.0f);
}

void CNPC_Soldat::LostEnemySound(CBaseEntity* pEnemy) { PlayVoice("where_is", false, 6.0f); }
void CNPC_Soldat::AlertSound(void) { PlayVoice("glimpse", false, 6.0f); }
void CNPC_Soldat::IdleSound(void)
{
	if (gpGlobals->curtime < m_flNextIdleTalkT)
		return;
	m_flNextIdleTalkT = gpGlobals->curtime + RandomFloat(20.0f, 60.0f);
	PlayVoice("talk", false, 5.0f);
}
void CNPC_Soldat::PainSound(const CTakeDamageInfo& info)
{
	if (GetFlags() & FL_DISSOLVING)
		return;
	PlayVoice("hurt", true, 1.0f);
}
void CNPC_Soldat::DeathSound(const CTakeDamageInfo& info) { PlayVoice("hurt", true); }

void CNPC_Soldat::NotifyDeadFriend(CBaseEntity* pFriend)
{
	BaseClass::NotifyDeadFriend(pFriend);

	if (!pFriend || FClassnameIs(pFriend, "npc_manhack"))
		return;

	bool bAlone = !GetSquad() || GetSquad()->NumMembers() <= 1;
	PlayVoice(bAlone ? "alone_mandown" : "mandown", true, 2.0f);
}

void CNPC_Soldat::FollowSound() { PlayVoice("ack", true); }
void CNPC_Soldat::StopFollowSound() { PlayVoice("hold", true); }

void CNPC_Soldat::UpdateVoice()
{
	if (!npc_soldat_voice.GetBool())
		return;

	if (HasCondition(COND_ENEMY_DEAD))
	{
		if (!m_bKillSpoken)
		{
			m_bKillSpoken = true;
			CBaseEntity* pEnemy = GetEnemy();
			bool bCreature = pEnemy && (pEnemy->Classify() == CLASS_ZOMBIE || pEnemy->Classify() == CLASS_HEADCRAB || pEnemy->Classify() == CLASS_ANTLION);
			PlayVoice(bCreature ? "creature_dead" : "kill", false, 4.0f);
		}
	}
	else
	{
		m_bKillSpoken = false;
	}

	if (GetState() == NPC_STATE_COMBAT && HasCondition(COND_LOW_PRIMARY_AMMO) && !HasCondition(COND_NO_PRIMARY_AMMO))
		PlayVoice("low_ammo", false, 12.0f);
}

int CNPC_Soldat::DrawDebugTextOverlays(void)
{
	int text_offset = BaseClass::DrawDebugTextOverlays();

	if (m_debugOverlays & OVERLAY_TEXT_BIT)
	{
		char tempstr[256];
		Q_snprintf(tempstr, sizeof(tempstr), "Soldat: %s%s, voice %s, suppr %.0f%s%s%s",
			s_Roles[SoldatClampI(m_iRole, 0, SOLDAT_ROLE_COUNT - 1)].pszName, m_bActingLeader ? " (acting leader)" : "",
			s_pszVoices[SoldatClampI(m_iVoice, 0, (int)ARRAYSIZE(s_pszVoices) - 1)],
			m_Tactics.GetSuppression(),
			m_Tactics.IsArmorSupported() ? " [T72]" : "",
			m_Tactics.IsEscortingCivilian() ? " [ESCORT]" : "",
			m_Tactics.IsHighLowKneeling() ? " [KNEEL]" : "");
		EntityText(text_offset, tempstr, 0);
		text_offset++;
	}
	return text_offset;
}

//-----------------------------------------------------------------------------
// Medic (Toss healthkits to player, heal wounded squadmates)
//-----------------------------------------------------------------------------
static bool SoldatNeedsHealing(CBaseEntity* pT, bool bStart)
{
	if (!pT || !pT->IsAlive())
		return false;

	const int iMax = MAX(pT->GetMaxHealth(), 1);
	const int iMissing = iMax - pT->GetHealth();

	if (pT->IsPlayer())
	{
		CBasePlayer* pPlayer = ToBasePlayer(pT);
		if (pPlayer && pPlayer->IsInAVehicle())
			return false;
		return iMissing >= (bStart ? npc_soldat_medic_player_missing.GetInt() : 10);
	}

	return (float)pT->GetHealth() / (float)iMax <= (bStart ? npc_soldat_medic_ally_pct.GetFloat() : 0.9f);
}

void CNPC_Soldat::RequestHeal(CBaseEntity* pWho)
{
	if (m_iRole != SOLDAT_ROLE_MEDIC || !npc_soldat_medic_heal.GetBool() || !IsAlive() || !pWho || pWho == this)
		return;

	CBaseEntity* pCur = m_hHealTarget.Get();
	if (pCur && SoldatNeedsHealing(pCur, false))
		return;

	if (!SoldatNeedsHealing(pWho, false))
		return;

	m_hHealTarget = pWho;
	m_flHealGiveUpT = gpGlobals->curtime + 15.0f;
	m_flNextHealKickT = 0.0f;
}

bool CNPC_Soldat::MedicInRange(CBaseEntity* pTarget)
{
	const float flRange = pTarget->IsPlayer() ? npc_soldat_medic_range.GetFloat() : 96.0f;
	return GetAbsOrigin().DistToSqr(pTarget->GetAbsOrigin()) <= flRange * flRange && FVisible(pTarget);
}

CBaseEntity* CNPC_Soldat::FindHealTarget()
{
	const float now = gpGlobals->curtime;
	const float flSearch = npc_soldat_medic_search.GetFloat();

	CBaseEntity* pBest = NULL;
	float flBest = FLT_MAX;

	CBasePlayer* pPlayer = AI_GetSinglePlayer();
	if (pPlayer && now >= m_flNextHealPlayerT && IRelationType(pPlayer) == D_LI && SoldatNeedsHealing(pPlayer, true))
	{
		const float flDist = GetAbsOrigin().DistTo(pPlayer->GetAbsOrigin());
		if (flDist <= flSearch && (flDist < 600.0f || FVisible(pPlayer)))
		{
			pBest = pPlayer;
			flBest = (float)pPlayer->GetHealth() / (float)MAX(pPlayer->GetMaxHealth(), 1) - 0.15f + flDist / (flSearch * 4.0f);
		}
	}

	if (now >= m_flNextHealAllyT)
	{
		CBaseEntity* pList[64];
		const int nCount = UTIL_EntitiesInSphere(pList, ARRAYSIZE(pList), GetAbsOrigin(), flSearch, FL_NPC);

		for (int i = 0; i < nCount; i++)
		{
			CAI_BaseNPC* pN = pList[i] ? pList[i]->MyNPCPointer() : NULL;
			if (!pN || pN == this || !pN->IsAlive())
				continue;
			if (FClassnameIs(pN, "npc_manhack") || IRelationType(pN) != D_LI)
				continue;
			if (!SoldatNeedsHealing(pN, true))
				continue;

			const bool bSquadmate = GetSquad() && pN->GetSquad() == GetSquad();
			if (!bSquadmate && !FVisible(pN))
				continue;

			const float flDist = GetAbsOrigin().DistTo(pN->GetAbsOrigin());
			const float flScore = (float)pN->GetHealth() / (float)MAX(pN->GetMaxHealth(), 1) + flDist / (flSearch * 4.0f);
			if (flScore < flBest)
			{
				flBest = flScore;
				pBest = pN;
			}
		}
	}

	return pBest;
}

void CNPC_Soldat::UpdateMedic()
{
	if (m_iRole != SOLDAT_ROLE_MEDIC || !npc_soldat_medic_heal.GetBool())
		return;

	const float now = gpGlobals->curtime;

	if (!IsAlive() || IsInAScript() || IsOnFire() || (GetFlags() & FL_DISSOLVING))
	{
		m_hHealTarget = NULL;
		return;
	}

	CBaseEntity* pTarget = m_hHealTarget.Get();
	if (pTarget && !SoldatNeedsHealing(pTarget, false))
	{
		pTarget = NULL;
		m_hHealTarget = NULL;
	}

	const bool bPinned = (GetState() == NPC_STATE_COMBAT && m_Tactics.IsSuppressed());

	if (!pTarget)
	{
		if (now < m_flNextHealCheckT)
			return;
		m_flNextHealCheckT = now + 0.5f;

		if (bPinned)
			return;

		pTarget = FindHealTarget();
		if (!pTarget)
			return;

		m_hHealTarget = pTarget;
		m_flHealGiveUpT = now + 15.0f;
		m_flNextHealKickT = 0.0f;
	}

	if (MedicInRange(pTarget))
	{
		DoHeal(pTarget);
		m_hHealTarget = NULL;
		m_flNextHealCheckT = now + 1.0f;
		if (IsCurSchedule(SCHED_TARGET_CHASE, false))
			ClearSchedule("Medic delivered");
		return;
	}

	if (bPinned || now > m_flHealGiveUpT)
	{
		m_hHealTarget = NULL;
		m_flNextHealCheckT = now + 4.0f;
		if (IsCurSchedule(SCHED_TARGET_CHASE, false))
			ClearSchedule("Medic gave up");
		return;
	}

	if (!IsCurSchedule(SCHED_TARGET_CHASE, false) && now >= m_flNextHealKickT)
	{
		m_flNextHealKickT = now + 1.0f;
		SetTarget(pTarget);
		ClearSchedule("Medic going to heal");
	}
}

void CNPC_Soldat::DoHeal(CBaseEntity* pTarget)
{
	const float now = gpGlobals->curtime;
	AddLookTarget(pTarget, 0.8f, 1.5f, 0.1f);

	if (pTarget->IsPlayer())
	{
		TossMedkit(pTarget);
		m_flNextHealPlayerT = now + npc_soldat_medic_player_delay.GetFloat();
	}
	else
	{
		pTarget->TakeHealth(npc_soldat_medic_ally_amount.GetFloat(), DMG_GENERIC);
		pTarget->RemoveAllDecals();

		CPASAttenuationFilter filter(pTarget, "HealthKit.Touch");
		EmitSound(filter, pTarget->entindex(), "HealthKit.Touch");

		m_flNextHealAllyT = now + npc_soldat_medic_ally_delay.GetFloat();
	}

	PlayVoice("aid", true, 2.0f);
}

void CNPC_Soldat::TossMedkit(CBaseEntity* pTarget)
{
	Vector vecFwd;
	GetVectors(&vecFwd, NULL, NULL);
	const Vector vecStart = WorldSpaceCenter() + vecFwd * 20.0f;
	const Vector vecDest = pTarget->GetAbsOrigin() + Vector(0, 0, 16);

	const Vector vecDelta = vecDest - vecStart;
	const float flSpeed = MAX(100.0f, npc_soldat_medic_throw_speed.GetFloat());
	const float flTime = MAX(0.35f, vecDelta.Length2D() / flSpeed);

	Vector vecVel = vecDelta / flTime;
	vecVel.z += 0.5f * sv_gravity.GetFloat() * flTime;

	CBaseEntity* pKit = CreateEntityByName("item_healthkit");
	if (!pKit)
		return;

	pKit->SetAbsOrigin(vecStart);
	pKit->SetOwnerEntity(this);
	DispatchSpawn(pKit);

	IPhysicsObject* pPhys = pKit->VPhysicsGetObject();
	if (pPhys)
	{
		AngularImpulse angVel(RandomFloat(-200, 200), RandomFloat(-200, 200), RandomFloat(200, 600));
		pPhys->SetVelocity(&vecVel, &angVel);
	}
}

//-----------------------------------------------------------------------------
// Player squad bookkeeping & Proficiency
//-----------------------------------------------------------------------------
bool CNPC_Soldat::InPlayerSquad()
{
	CAI_Squad* pSquad = GetSquad();
	return pSquad && !Q_stricmp(pSquad->GetName(), SOLDAT_PLAYER_SQUADNAME);
}

void CNPC_Soldat::UpdatePlayerSquadWatch()
{
	const bool bIn = InPlayerSquad();
	if (bIn == m_bWasInPlayerSquad)
		return;
	m_bWasInPlayerSquad = bIn;

	if (bIn)
	{
		m_bPatrolMoving = false;
		m_bPatrolSlotActive = false;
	}
}

int CNPC_Soldat::ComputeProficiency()
{
	const int iRole = SoldatClampI(m_iRole, 0, SOLDAT_ROLE_COUNT - 1);
	const float flSupprNorm = clamp(m_Tactics.GetSuppression() / 100.0f, 0.0f, 1.0f);
	const float score = (float)s_Roles[iRole].iBaseProf - (m_flSkill - 1.0f) * 2.5f - flSupprNorm * 2.0f;
	int prof = SoldatClampI((int)floor(score + 0.5f), 0, 4);

	if (gpGlobals->curtime < m_flShakenUntilT)
		prof = MIN(prof, m_iShakenProf);

	return prof;
}

//-----------------------------------------------------------------------------
// Idle Navmesh Team Patrol (Zero CAI_Network)
//-----------------------------------------------------------------------------
static void SoldatPatrolSlot(int iForm, int idx, int n, float S, float& fwd, float& lat)
{
	switch (iForm)
	{
	case SOLDAT_PATROL_COLUMN:
		fwd = -(float)(idx + 1) * S;
		lat = ((idx & 1) ? 1.0f : -1.0f) * 0.35f * S;
		break;
	case SOLDAT_PATROL_WEDGE:
	{
		const int row = idx / 2 + 1;
		const float side = (idx & 1) ? 1.0f : -1.0f;
		fwd = -(float)row * S * 0.9f;
		lat = side * (float)row * S * 0.8f;
		break;
	}
	default:
	{
		const float ang = DEG2RAD(360.0f * ((float)idx + 0.5f) / (float)MAX(n, 1));
		const float r = S * 1.5f;
		fwd = cosf(ang) * r;
		lat = sinf(ang) * r;
		break;
	}
	}
}

bool CNPC_Soldat::HasMapDuty()
{
	if (m_iPatrol == 0)
		return true;
	if (IsInAScript())
		return true;
	if (GetRunningBehavior())
		return true;
	return false;
}

bool CNPC_Soldat::CanPatrol()
{
	if (!npc_soldat_patrol.GetBool() || InPlayerSquad() || HasMapDuty())
		return false;
	if (m_iRole == SOLDAT_ROLE_SNIPER || m_iRole == SOLDAT_ROLE_HSNIPER)
		return false;
	return IsRelaxed();
}

CNPC_Soldat* CNPC_Soldat::FindPatrolLeader()
{
	CAI_Squad* pSquad = GetSquad();
	if (!pSquad)
		return NULL;

	CNPC_Soldat* pBest = NULL;
	int iBestRank = 0x7FFFFFFF;

	AISquadIter_t iter;
	for (CAI_BaseNPC* p = pSquad->GetFirstMember(&iter); p; p = pSquad->GetNextMember(&iter))
	{
		CNPC_Soldat* pS = dynamic_cast<CNPC_Soldat*>(p);
		if (!pS || !pS->CanPatrol())
			continue;

		const int iRank = SoldatCommandRank(pS->m_iRole);
		if (iRank < iBestRank)
		{
			iBestRank = iRank;
			pBest = pS;
		}
	}
	return pBest;
}

int CNPC_Soldat::CollectPatrollers(CNPC_Soldat** pOut, int nMax)
{
	CAI_Squad* pSquad = GetSquad();
	if (!pSquad)
		return 0;

	int n = 0;
	AISquadIter_t iter;
	for (CAI_BaseNPC* p = pSquad->GetFirstMember(&iter); p && n < nMax; p = pSquad->GetNextMember(&iter))
	{
		CNPC_Soldat* pS = dynamic_cast<CNPC_Soldat*>(p);
		if (!pS || pS == this || !pS->CanPatrol())
			continue;
		pOut[n++] = pS;
	}
	return n;
}

bool CNPC_Soldat::PickPatrolGoal()
{
	const float flMin = npc_soldat_patrol_range_min.GetFloat();
	const float flMax = MAX(flMin, npc_soldat_patrol_range_max.GetFloat());

	for (int tries = 0; tries < 8; tries++)
	{
		Vector vecDir;
		AngleVectors(QAngle(0, RandomFloat(0.0f, 360.0f), 0), &vecDir);

		Vector vecRaw = GetAbsOrigin() + vecDir * (RandomFloat(flMin, flMax) * SOLDAT_M2U);
		Vector vecGoal;
		if (!SnapPointToNavMesh(vecRaw, vecGoal, 160.0f, this))
			continue;

		if ((vecGoal - GetAbsOrigin()).Length2D() < flMin * 0.5f * SOLDAT_M2U)
			continue;

		if (!m_Tactics.ValidateReachableGoal(vecGoal))
			continue;

		m_vecPatrolGoal = vecGoal;
		return true;
	}
	return false;
}

void CNPC_Soldat::UpdatePatrol()
{
	const float now = gpGlobals->curtime;
	if (now < m_flNextPatrolThinkT)
		return;
	m_flNextPatrolThinkT = now + 0.5f;

	if (!CanPatrol())
	{
		m_bPatrolMoving = false;
		m_bPatrolSlotActive = false;
		return;
	}

	if (FindPatrolLeader() != this)
	{
		m_bPatrolMoving = false;
		return;
	}

	LeaderPatrol();
}

void CNPC_Soldat::LeaderPatrol()
{
	const float now = gpGlobals->curtime;

	CNPC_Soldat* men[16];
	const int n = CollectPatrollers(men, 16);

	if (n == 0 && !npc_soldat_patrol_solo.GetBool())
	{
		m_bPatrolMoving = false;
		m_bPatrolSlotActive = false;
		return;
	}

	float flFar = 0.0f;
	for (int i = 0; i < n; i++)
		flFar = MAX(flFar, (men[i]->GetAbsOrigin() - GetAbsOrigin()).Length2D() / SOLDAT_M2U);

	const float flRegroup = npc_soldat_patrol_regroup.GetFloat();

	if (m_bPatrolMoving)
	{
		const Vector vecOff = GetAbsOrigin() - m_vecPatrolGoal;
		const bool bArrived = vecOff.Length2D() < 100.0f && fabsf(vecOff.z) < 72.0f;

		if (bArrived || now > m_flPatrolGiveUpT)
		{
			m_bPatrolMoving = false;
			m_bPatrolSlotActive = false;
			m_flPatrolRestStartT = now;
			m_flPatrolRestUntilT = now + RandomFloat(npc_soldat_patrol_wait_min.GetFloat(),
				MAX(npc_soldat_patrol_wait_min.GetFloat(), npc_soldat_patrol_wait_max.GetFloat()));
		}
		else if (flFar > flRegroup * 2.0f)
		{
			m_bPatrolSlotActive = false;
		}
		else
		{
			m_vecPatrolSlotGoal = m_vecPatrolGoal;
			m_bPatrolSlotActive = true;
		}
	}
	else if (now >= m_flPatrolRestUntilT)
	{
		const bool bRegrouped = (flFar < flRegroup) || (now - m_flPatrolRestStartT > 25.0f);
		if (bRegrouped && PickPatrolGoal())
		{
			m_bPatrolMoving = true;
			m_flPatrolGiveUpT = now + 45.0f;
			m_iPatrolForm = (RandomFloat(0.0f, 1.0f) < 0.6f) ? SOLDAT_PATROL_COLUMN : SOLDAT_PATROL_WEDGE;
			m_vecPatrolSlotGoal = m_vecPatrolGoal;
			m_bPatrolSlotActive = true;
			PlayVoice("moving", false, 6.0f);
		}
		else
		{
			m_flPatrolRestUntilT = now + 2.0f;
		}
	}

	if (m_bPatrolMoving)
	{
		Vector vecDir = m_vecPatrolGoal - GetAbsOrigin();
		vecDir.z = 0.0f;
		if (VectorNormalize(vecDir) > 1.0f)
			m_vecPatrolDir = vecDir;
	}

	const int iForm = m_bPatrolMoving ? m_iPatrolForm : SOLDAT_PATROL_CIRCLE;
	const Vector vecRight(m_vecPatrolDir.y, -m_vecPatrolDir.x, 0.0f);
	const float S = npc_soldat_formation_spacing.GetFloat() * SOLDAT_M2U;

	for (int i = 0; i < n; i++)
	{
		float fwd, lat;
		SoldatPatrolSlot(iForm, i, n, S, fwd, lat);
		Vector vecRaw = GetAbsOrigin() + m_vecPatrolDir * fwd + vecRight * lat;
		Vector vecSlot;
		if (!SnapPointToNavMesh(vecRaw, vecSlot, 128.0f, men[i]))
			vecSlot = GetAbsOrigin();
		men[i]->m_vecPatrolSlotGoal = vecSlot;
		men[i]->m_bPatrolSlotActive = true;
	}
}

int CNPC_Soldat::SelectPatrolSchedule()
{
	if (!m_bPatrolSlotActive || !IsRelaxed())
		return SCHED_NONE;

	if (HasCondition(COND_HEAR_COMBAT) || HasCondition(COND_HEAR_DANGER) || HasCondition(COND_HEAR_MOVE_AWAY) ||
		HasCondition(COND_LIGHT_DAMAGE) || HasCondition(COND_HEAVY_DAMAGE))
		return SCHED_NONE;

	if ((GetAbsOrigin() - m_vecPatrolSlotGoal).Length2D() < 80.0f)
		return SCHED_NONE;

	m_vecLastPosition = m_vecPatrolSlotGoal;
	return SCHED_FORCED_GO;
}

void CNPC_Soldat::StartTask(const Task_t* pTask)
{
	if (m_Tactics.StartTacticalTask(pTask))
		return;

	BaseClass::StartTask(pTask);
}

int CNPC_Soldat::SelectFailSchedule(int failedSchedule, int failedTask, AI_TaskFailureCode_t taskFailCode)
{
	if (m_bPatrolSlotActive && (failedSchedule == SCHED_FORCED_GO || failedSchedule == SCHED_FORCED_GO_RUN))
	{
		m_bPatrolMoving = false;
		m_bPatrolSlotActive = false;
		m_flPatrolRestUntilT = gpGlobals->curtime + 2.0f;
	}

	return BaseClass::SelectFailSchedule(failedSchedule, failedTask, taskFailCode);
}
