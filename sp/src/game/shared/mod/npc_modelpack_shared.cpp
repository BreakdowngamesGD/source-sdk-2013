//========= Copyright Mod Team, All rights reserved. ==========================//
//
// Purpose: Implementation of data-driven NPC Type & Modelpack registry,
//          runtime appearance/skin/health resolver, and dual Hammer .fgd exporter.
//
//=============================================================================//

#include "cbase.h"
#include "npc_modelpack_shared.h"
#include "filesystem.h"
#include "KeyValues.h"
#include "utlbuffer.h"
#include "convar.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

//-----------------------------------------------------------------------------
// Static Weapon Display Catalog
//-----------------------------------------------------------------------------
struct StaticWeaponMeta_t
{
	const char* pszClassname;
	const char* pszDisplayName;
};

static const StaticWeaponMeta_t s_KnownWeaponMeta[] =
{
	{ "weapon_ar2",					"AR2" },
	{ "weapon_shotgun",				"Shotgun" },
	{ "weapon_smg1",				"SMG1" },
	{ "weapon_smg2",				"SMG2" },
	{ "weapon_pistol",				"Pistol" },
	{ "weapon_stunstick",			"Stun Stick" },
	{ "weapon_357",					"357" },
	{ "weapon_rpg",					"RPG" },
	{ "weapon_crossbow",			"Crossbow" },
	{ "weapon_crowbar",				"Crowbar" },
	{ "weapon_annabelle",			"Annabelle" },
	{ "weapon_alyxgun",				"Alyx Gun" },
	{ "weapon_cmg",					"Combine Machine Gun (CMG)" },
	{ "weapon_pulsepistol",			"Pulse Pistol" },
	{ "weapon_flechette_shotgun",	"Flechette Shotgun" },
	{ "weapon_combine_shotty",		"Combine Shotty" },
	{ "weapon_arbeit_shotgun",		"Arbeit Shotgun" },
	{ "weapon_arbeit_pistol",		"Arbeit Pistol" },
	{ "weapon_citizenpackage",		"Citizen Package" },
	{ "weapon_citizensuitcase",		"Citizen Suitcase" },
	{ "weapon_css_m249",			"M249 (CSS)" },
	{ "weapon_css_ak47",			"AK-47 (CSS)" },
	{ "weapon_css_mp5navy",			"MP5 (CSS)" },
	{ "weapon_css_combine_mg",		"Combine MG (CSS)" },
	{ "0",							"Nothing" },
};

struct StaticNPCSeed_t
{
	const char* pszClassname;
	const char* pszDisplayName;
	const char* pszCategory;
	const char* pszDefaultModel;
};

static const StaticNPCSeed_t s_DefaultNPCCatalog[] =
{
	{ "npc_combine_s",			"Combine Soldier",			"Combine",		"models/combine_soldier.mdl" },
	{ "npc_metropolice",		"Metropolice",				"Metropolice",	"models/police.mdl" },
	{ "npc_combine_grunt",		"Combine Grunt (HLA)",		"Combine HLA",	"models/combine_grunt.mdl" },
	{ "npc_combine_ordinal",	"Combine Ordinal (HLA)",	"Combine HLA",	"models/combine_ordinal.mdl" },
	{ "npc_combine_wallhammer",	"Combine Wallhammer (HLA)",	"Combine HLA",	"models/combine_wallhammer.mdl" },
	{ "npc_combine_suppressor",	"Combine Suppressor (HLA)",	"Combine HLA",	"models/combine_suppressor.mdl" },
	{ "npc_citizen",			"Citizen",					"Citizens",		"models/humans/group01/male_01.mdl" },
	{ "npc_alyx",				"Alyx Vance",				"Allies",		"models/alyx.mdl" },
	{ "npc_barney",				"Barney Calhoun",			"Allies",		"models/barney.mdl" },
	{ "npc_monk",				"Father Grigori",			"Allies",		"models/monk.mdl" },
	{ "npc_vortigaunt",			"Vortigaunt",				"Allies",		"models/vortigaunt.mdl" },
	{ "npc_hunter",				"Combine Hunter",			"Combine",		"models/hunter.mdl" },
	{ "npc_strider",			"Combine Strider",			"Combine",		"models/combine_strider.mdl" },
	{ "npc_manhack",			"Manhack",					"Combine",		"models/manhack.mdl" },
	{ "npc_cscanner",			"City Scanner",				"Combine",		"models/combine_scanner.mdl" },
	{ "npc_clawscanner",		"Claw Scanner",				"Combine",		"models/shield_scanner.mdl" },
	{ "npc_rollermine",			"Rollermine",				"Combine",		"models/roller.mdl" },
	{ "npc_zombie",				"Zombie",					"Zombies",		"models/zombie/classic.mdl" },
	{ "npc_fastzombie",			"Fast Zombie",				"Zombies",		"models/zombie/fast.mdl" },
	{ "npc_poisonzombie",		"Poison Zombie",			"Zombies",		"models/zombie/poison.mdl" },
	{ "npc_zombine",			"Zombine",					"Zombies",		"models/zombie/zombie_soldier.mdl" },
	{ "npc_headcrab",			"Headcrab",					"Headcrabs",	"models/headcrabclassic.mdl" },
	{ "npc_headcrab_fast",		"Fast Headcrab",			"Headcrabs",	"models/headcrab.mdl" },
	{ "npc_headcrab_black",		"Poison Headcrab",			"Headcrabs",	"models/headcrabblack.mdl" },
	{ "npc_antlion",			"Antlion",					"Xen / Wildlife","models/antlion.mdl" },
	{ "npc_antlionguard",		"Antlion Guard",			"Xen / Wildlife","models/antlion_guard.mdl" },
	{ "npc_assassin",			"Combine Assassin",			"EZ2",			"models/combine_assassin.mdl" },
	{ "npc_wilson",				"Bad Cop / Wilson",			"EZ2",			"models/wilson.mdl" },
	{ "npc_zombigaunt",			"Zombigaunt",				"EZ2",			"models/zombie/zombigaunt.mdl" },
	{ "npc_bullsquid",			"Bullsquid",				"EZ2",			"models/bullsquid.mdl" },
	{ "npc_soldat",				"Soldat",					"HLZ",			"models/taggart/urbnsobr_troopers/helmet_goggles_soldier.mdl" },
	{ "npc_irg",				"IRG Guerrilla",			"HLZ",			"models/irg/group01/male_01.mdl" },
	{ "npc_us_soldier",			"US Soldier",				"HLZ",			"models/player/us_assault.mdl" },
};

//-----------------------------------------------------------------------------
// Singleton instance
//-----------------------------------------------------------------------------
static CNPCModelpackSystem g_NPCModelpackSystem;

CNPCModelpackSystem* NPCModelpackSystem()
{
	return &g_NPCModelpackSystem;
}

//-----------------------------------------------------------------------------
// Helpers on NPCTypeDef_t / ModelpackEntry_t
//-----------------------------------------------------------------------------
bool NPCTypeDef_t::HasFlag(const char* pszFlag) const
{
	if (!pszFlag || !pszFlag[0] || !szFlags[0])
		return false;

	char szCopy[128];
	Q_strncpy(szCopy, szFlags, sizeof(szCopy));

	char* pToken = szCopy;
	while (pToken && *pToken)
	{
		while (*pToken == ' ' || *pToken == '\t' || *pToken == ',' || *pToken == ';')
		{
			++pToken;
		}
		if (!*pToken)
			break;

		char* pStart = pToken;
		while (*pToken && *pToken != ' ' && *pToken != '\t' && *pToken != ',' && *pToken != ';')
		{
			++pToken;
		}
		if (*pToken)
		{
			*pToken = '\0';
			++pToken;
		}

		if (!Q_stricmp(pStart, pszFlag))
			return true;
	}

	return false;
}

bool NPCTypeDef_t::IsWeaponAllowed(const char* pszWeaponClass) const
{
	if (vecAllowedWeapons.Count() == 0)
		return true;

	if (!pszWeaponClass || !pszWeaponClass[0])
		return false;

	for (int i = 0; i < vecAllowedWeapons.Count(); ++i)
	{
		if (!Q_stricmp(vecAllowedWeapons[i].szValue, pszWeaponClass))
			return true;
	}

	return false;
}

static bool DoesWeaponListMatch(const char* pszRuleList, const char* pszWeaponClass)
{
	if (!pszRuleList || !pszRuleList[0] || !pszWeaponClass || !pszWeaponClass[0])
		return false;

	if (!Q_stricmp(pszRuleList, "*"))
		return true;

	char szCopy[256];
	Q_strncpy(szCopy, pszRuleList, sizeof(szCopy));

	char* pToken = szCopy;
	while (pToken && *pToken)
	{
		while (*pToken == ' ' || *pToken == '\t' || *pToken == ',' || *pToken == ';')
			++pToken;
		if (!*pToken)
			break;

		char* pStart = pToken;
		while (*pToken && *pToken != ' ' && *pToken != '\t' && *pToken != ',' && *pToken != ';')
			++pToken;
		if (*pToken)
		{
			*pToken = '\0';
			++pToken;
		}

		if (!Q_stricmp(pStart, "*") || !Q_stricmp(pStart, pszWeaponClass))
			return true;
	}

	return false;
}

bool NPCTypeDef_t::FindWeaponSkin(const char* pszWeaponClass, int& nOutSkin, const char** ppszMatchedRule) const
{
	if (!pszWeaponClass || !pszWeaponClass[0])
		return false;

	for (int i = 0; i < vecWeaponSkins.Count(); ++i)
	{
		if (DoesWeaponListMatch(vecWeaponSkins[i].szWeaponClass, pszWeaponClass))
		{
			nOutSkin = vecWeaponSkins[i].nSkin;
			if (ppszMatchedRule)
				*ppszMatchedRule = vecWeaponSkins[i].szWeaponClass;
			return true;
		}
	}
	return false;
}

bool ModelpackEntry_t::FindWeaponSkin(const char* pszWeaponClass, int& nOutSkin, const char** ppszMatchedRule) const
{
	if (!pszWeaponClass || !pszWeaponClass[0])
		return false;

	for (int i = 0; i < vecWeaponSkins.Count(); ++i)
	{
		if (DoesWeaponListMatch(vecWeaponSkins[i].szWeaponClass, pszWeaponClass))
		{
			nOutSkin = vecWeaponSkins[i].nSkin;
			if (ppszMatchedRule)
				*ppszMatchedRule = vecWeaponSkins[i].szWeaponClass;
			return true;
		}
	}
	return false;
}

const ModelpackEntry_t* ModelpackDef_t::FindEntry(const char* pszTarget) const
{
	if (!pszTarget || !pszTarget[0])
		return NULL;

	for (int i = 0; i < vecEntries.Count(); ++i)
	{
		if (!Q_stricmp(vecEntries[i]->szTarget, pszTarget))
			return vecEntries[i];
	}
	return NULL;
}

ModelpackEntry_t* ModelpackDef_t::FindOrCreateEntry(const char* pszTarget)
{
	if (!pszTarget || !pszTarget[0])
		return NULL;

	for (int i = 0; i < vecEntries.Count(); ++i)
	{
		if (!Q_stricmp(vecEntries[i]->szTarget, pszTarget))
			return vecEntries[i];
	}

	ModelpackEntry_t* pNew = new ModelpackEntry_t();
	Q_strncpy(pNew->szTarget, pszTarget, sizeof(pNew->szTarget));
	vecEntries.AddToTail(pNew);
	return pNew;
}

//-----------------------------------------------------------------------------
// CNPCModelpackSystem lifecycle
//-----------------------------------------------------------------------------
CNPCModelpackSystem::CNPCModelpackSystem() : CAutoGameSystem("CNPCModelpackSystem")
{
	m_bLoaded = false;
	m_bLoadAttempted = false;
	m_eSkinSource = SKIN_SOURCE_AUTO;
}

CNPCModelpackSystem::~CNPCModelpackSystem()
{
	m_vecNPCTypes.PurgeAndDeleteElements();
	m_vecModelpacks.PurgeAndDeleteElements();
}

bool CNPCModelpackSystem::Init()
{
	ReloadAll();
	return true;
}

void CNPCModelpackSystem::Shutdown()
{
	m_vecNPCTypes.PurgeAndDeleteElements();
	m_vecModelpacks.PurgeAndDeleteElements();
	m_vecNPCClasses.Purge();
	m_vecPinned.Purge();
	m_vecActivePacks.Purge();
	m_vecWeaponSkinToggles.Purge();
	m_bLoaded = false;
	m_bLoadAttempted = false;
}

void CNPCModelpackSystem::LevelInitPreEntity()
{
	ReloadAll();
}

void CNPCModelpackSystem::EnsureLoaded()
{
	if (m_bLoaded || m_bLoadAttempted)
		return;

	if (!g_pFullFileSystem)
		return;

	ReloadAll();
}

void CNPCModelpackSystem::SeedBuiltinCatalogs()
{
	for (int i = 0; i < ARRAYSIZE(s_DefaultNPCCatalog); ++i)
	{
		RegisterKnownNPCClass(
			s_DefaultNPCCatalog[i].pszClassname,
			s_DefaultNPCCatalog[i].pszDisplayName,
			s_DefaultNPCCatalog[i].pszCategory,
			s_DefaultNPCCatalog[i].pszDefaultModel,
			false);
	}
}

bool CNPCModelpackSystem::ReloadAll()
{
	if (!g_pFullFileSystem)
		return false;

	m_bLoadAttempted = true;

	m_vecNPCTypes.PurgeAndDeleteElements();
	m_vecModelpacks.PurgeAndDeleteElements();
	m_vecPinned.Purge();
	m_vecActivePacks.Purge();
	m_vecWeaponSkinToggles.Purge();

	SeedBuiltinCatalogs();

	LoadNPCTypesFromFile();
	LoadModelpacksFromFile();
	LoadUserSettingsFromFile();

	// Ensure every NPC Type also appears in its base class catalog if needed
	for (int i = 0; i < m_vecNPCTypes.Count(); ++i)
	{
		const NPCTypeDef_t* pType = m_vecNPCTypes[i];
		if (pType->szBaseClass[0])
		{
			RegisterKnownNPCClass(pType->szBaseClass, NULL, pType->szFGDCategory, pType->szModel, false);
		}
	}

	// Ensure "default" pack always exists in memory
	if (!FindModelpack("default"))
	{
		ModelpackDef_t* pDefault = new ModelpackDef_t();
		Q_strncpy(pDefault->szId, "default", sizeof(pDefault->szId));
		Q_strncpy(pDefault->szDisplayName, "Default Assets", sizeof(pDefault->szDisplayName));
		Q_strncpy(pDefault->szDescription, "Uses each NPC and NPC Type's built-in model and skin.", sizeof(pDefault->szDescription));
		Q_strncpy(pDefault->szAuthor, "mod_ez2", sizeof(pDefault->szAuthor));
		m_vecModelpacks.AddToHead(pDefault);
	}

	m_bLoaded = true;
	return true;
}

bool CNPCModelpackSystem::ReloadUserSettings()
{
	if (!g_pFullFileSystem)
		return false;

	m_vecPinned.Purge();
	m_vecActivePacks.Purge();
	m_vecWeaponSkinToggles.Purge();
	return LoadUserSettingsFromFile();
}

//-----------------------------------------------------------------------------
// Discovery
//-----------------------------------------------------------------------------
void CNPCModelpackSystem::RegisterKnownNPCClass(const char* pszClassname, const char* pszDisplayName, const char* pszCategory, const char* pszDefaultModel, bool bFromFactory)
{
	if (!pszClassname || !pszClassname[0])
		return;

	if (FindNPCType(pszClassname) != NULL)
		return;

	for (int i = 0; i < m_vecNPCClasses.Count(); ++i)
	{
		if (!Q_stricmp(m_vecNPCClasses[i].szClassname, pszClassname))
		{
			if (pszDisplayName && pszDisplayName[0] && !m_vecNPCClasses[i].szDisplayName[0])
				Q_strncpy(m_vecNPCClasses[i].szDisplayName, pszDisplayName, sizeof(m_vecNPCClasses[i].szDisplayName));
			if (pszCategory && pszCategory[0] && !Q_stricmp(m_vecNPCClasses[i].szCategory, "Discovered"))
				Q_strncpy(m_vecNPCClasses[i].szCategory, pszCategory, sizeof(m_vecNPCClasses[i].szCategory));
			if (pszDefaultModel && pszDefaultModel[0] && !m_vecNPCClasses[i].szDefaultModel[0])
				Q_strncpy(m_vecNPCClasses[i].szDefaultModel, pszDefaultModel, sizeof(m_vecNPCClasses[i].szDefaultModel));
			if (bFromFactory)
				m_vecNPCClasses[i].bFromFactory = true;
			return;
		}
	}

	NPCClassRegistryItem_t item;
	Q_strncpy(item.szClassname, pszClassname, sizeof(item.szClassname));
	Q_strncpy(item.szDisplayName, (pszDisplayName && pszDisplayName[0]) ? pszDisplayName : pszClassname, sizeof(item.szDisplayName));
	Q_strncpy(item.szCategory, (pszCategory && pszCategory[0]) ? pszCategory : "Discovered", sizeof(item.szCategory));
	Q_strncpy(item.szDefaultModel, (pszDefaultModel && pszDefaultModel[0]) ? pszDefaultModel : "", sizeof(item.szDefaultModel));
	item.bFromFactory = bFromFactory;
	m_vecNPCClasses.AddToTail(item);
}

const NPCClassRegistryItem_t* CNPCModelpackSystem::GetNPCClass(int iIndex) const
{
	if (!m_vecNPCClasses.IsValidIndex(iIndex))
		return NULL;
	return &m_vecNPCClasses[iIndex];
}

const NPCClassRegistryItem_t* CNPCModelpackSystem::FindNPCClass(const char* pszClassname) const
{
	if (!pszClassname || !pszClassname[0])
		return NULL;

	for (int i = 0; i < m_vecNPCClasses.Count(); ++i)
	{
		if (!Q_stricmp(m_vecNPCClasses[i].szClassname, pszClassname))
			return &m_vecNPCClasses[i];
	}
	return NULL;
}

static void NormalizeModelPath(char* pszPath, int nMaxLen)
{
	if (!pszPath || nMaxLen <= 0)
		return;

	// Trim leading whitespace and quotes
	const char* pStart = pszPath;
	while (*pStart == ' ' || *pStart == '\t' || *pStart == '"')
		++pStart;

	if (pStart != pszPath)
	{
		memmove(pszPath, pStart, Q_strlen(pStart) + 1);
	}

	int nLen = Q_strlen(pszPath);
	while (nLen > 0 && (pszPath[nLen - 1] == ' ' || pszPath[nLen - 1] == '\t' || pszPath[nLen - 1] == '"'))
	{
		pszPath[--nLen] = '\0';
	}

	V_FixSlashes(pszPath, '/');
}

//-----------------------------------------------------------------------------
// Parsing scripts/npc_types.txt
//-----------------------------------------------------------------------------
void CNPCModelpackSystem::ParseNPCTypeKeyValues(KeyValues* pSub, NPCTypeDef_t* pOut)
{
	pOut->Reset();
	Q_strncpy(pOut->szId, pSub->GetName(), sizeof(pOut->szId));
	Q_strncpy(pOut->szBaseClass, pSub->GetString("baseclass", "npc_combine_s"), sizeof(pOut->szBaseClass));
	Q_strncpy(pOut->szDisplayName, pSub->GetString("displayname", pOut->szId), sizeof(pOut->szDisplayName));
	Q_strncpy(pOut->szFGDCategory, pSub->GetString("fgd_category", "NPCs"), sizeof(pOut->szFGDCategory));

	const char* pszMode = pSub->GetString("mode", "keyvalue");
	pOut->eMode = !Q_stricmp(pszMode, "entity") ? NPC_TYPE_MODE_ENTITY : NPC_TYPE_MODE_KEYVALUE;

	Q_strncpy(pOut->szFGDBase, pSub->GetString("fgd_base", pOut->szBaseClass), sizeof(pOut->szFGDBase));
	Q_strncpy(pOut->szModel, pSub->GetString("model", ""), sizeof(pOut->szModel));
	Q_strncpy(pOut->szEfficientModel, pSub->GetString("efficient_model", ""), sizeof(pOut->szEfficientModel));
	NormalizeModelPath(pOut->szModel, sizeof(pOut->szModel));
	NormalizeModelPath(pOut->szEfficientModel, sizeof(pOut->szEfficientModel));
	pOut->nSkin = pSub->GetInt("skin", -1);
	pOut->nHealth = pSub->GetInt("health", 0);
	Q_strncpy(pOut->szHealthCvar, pSub->GetString("health_cvar", ""), sizeof(pOut->szHealthCvar));
	pOut->flHealthMult = pSub->GetFloat("health_mult", 1.0f);
	pOut->nSpawnFlagsOr = pSub->GetInt("spawnflags", 0);
	Q_strncpy(pOut->szFlags, pSub->GetString("flags", ""), sizeof(pOut->szFlags));
	pOut->bRespectHammerSkin = pSub->GetBool("respect_hammer_skin", true);
	Q_strncpy(pOut->szDefaultWeapon, pSub->GetString("default_weapon", ""), sizeof(pOut->szDefaultWeapon));

	if (KeyValues* pBG = pSub->FindKey("bodygroups"))
	{
		FOR_EACH_VALUE(pBG, pVal)
		{
			BodygroupSetting_t bg;
			Q_strncpy(bg.szName, pVal->GetName(), sizeof(bg.szName));
			bg.nValue = pVal->GetInt();
			pOut->vecBodygroups.AddToTail(bg);
		}
	}

	if (KeyValues* pWeapons = pSub->FindKey("allowed_weapons"))
	{
		FOR_EACH_VALUE(pWeapons, pVal)
		{
			// Supports both `"weapon_ar2" "1"` and `"0" "weapon_ar2"`
			const char* pszKey = pVal->GetName();
			const char* pszValStr = pVal->GetString();
			FixedName64_t entry;
			entry.szValue[0] = '\0';

			if (!Q_strnicmp(pszKey, "weapon_", 7) || !Q_stricmp(pszKey, "0"))
			{
				if (pVal->GetInt(NULL, 1) != 0 || !Q_stricmp(pszKey, "0"))
				{
					Q_strncpy(entry.szValue, pszKey, sizeof(entry.szValue));
				}
			}
			else if (pszValStr && pszValStr[0])
			{
				Q_strncpy(entry.szValue, pszValStr, sizeof(entry.szValue));
			}

			if (entry.szValue[0])
			{
				pOut->vecAllowedWeapons.AddToTail(entry);
			}
		}
	}

	if (KeyValues* pWpnSkins = pSub->FindKey("weapon_skins"))
	{
		FOR_EACH_VALUE(pWpnSkins, pVal)
		{
			WeaponSkinRule_t rule;
			Q_strncpy(rule.szWeaponClass, pVal->GetName(), sizeof(rule.szWeaponClass));
			rule.nSkin = pVal->GetInt();
			pOut->vecWeaponSkins.AddToTail(rule);
		}
	}
}

void CNPCModelpackSystem::WriteNPCTypeKeyValues(const NPCTypeDef_t* pType, KeyValues* pParent)
{
	KeyValues* pSub = pParent->CreateNewKey();
	pSub->SetName(pType->szId);
	pSub->SetString("baseclass", pType->szBaseClass);
	pSub->SetString("displayname", pType->szDisplayName);
	pSub->SetString("fgd_category", pType->szFGDCategory);
	pSub->SetString("mode", (pType->eMode == NPC_TYPE_MODE_ENTITY) ? "entity" : "keyvalue");

	if (pType->szFGDBase[0])
		pSub->SetString("fgd_base", pType->szFGDBase);
	if (pType->szModel[0])
		pSub->SetString("model", pType->szModel);
	if (pType->szEfficientModel[0])
		pSub->SetString("efficient_model", pType->szEfficientModel);
	if (pType->nSkin >= 0)
		pSub->SetInt("skin", pType->nSkin);
	if (pType->nHealth > 0)
		pSub->SetInt("health", pType->nHealth);
	if (pType->szHealthCvar[0])
		pSub->SetString("health_cvar", pType->szHealthCvar);
	if (pType->flHealthMult != 1.0f)
		pSub->SetFloat("health_mult", pType->flHealthMult);
	if (pType->nSpawnFlagsOr != 0)
		pSub->SetInt("spawnflags", pType->nSpawnFlagsOr);
	if (pType->szFlags[0])
		pSub->SetString("flags", pType->szFlags);

	pSub->SetInt("respect_hammer_skin", pType->bRespectHammerSkin ? 1 : 0);

	if (pType->szDefaultWeapon[0])
		pSub->SetString("default_weapon", pType->szDefaultWeapon);

	if (pType->vecBodygroups.Count() > 0)
	{
		KeyValues* pBG = new KeyValues("bodygroups");
		for (int i = 0; i < pType->vecBodygroups.Count(); ++i)
		{
			pBG->SetInt(pType->vecBodygroups[i].szName, pType->vecBodygroups[i].nValue);
		}
		pSub->AddSubKey(pBG);
	}

	if (pType->vecAllowedWeapons.Count() > 0)
	{
		KeyValues* pWpn = new KeyValues("allowed_weapons");
		for (int i = 0; i < pType->vecAllowedWeapons.Count(); ++i)
		{
			pWpn->SetInt(pType->vecAllowedWeapons[i].szValue, 1);
		}
		pSub->AddSubKey(pWpn);
	}

	if (pType->vecWeaponSkins.Count() > 0)
	{
		KeyValues* pSkins = new KeyValues("weapon_skins");
		for (int i = 0; i < pType->vecWeaponSkins.Count(); ++i)
		{
			pSkins->SetInt(pType->vecWeaponSkins[i].szWeaponClass, pType->vecWeaponSkins[i].nSkin);
		}
		pSub->AddSubKey(pSkins);
	}
}

bool CNPCModelpackSystem::LoadNPCTypesFromFile()
{
	KeyValuesAD kvRoot("NPCTypes");
	if (!kvRoot->LoadFromFile(g_pFullFileSystem, NPC_TYPES_FILE_PATH, "MOD"))
	{
		if (!kvRoot->LoadFromFile(g_pFullFileSystem, NPC_TYPES_FILE_PATH, NULL))
			return false;
	}

	FOR_EACH_TRUE_SUBKEY(kvRoot, pSub)
	{
		NPCTypeDef_t* pType = new NPCTypeDef_t();
		ParseNPCTypeKeyValues(pSub, pType);
		if (pType->szId[0])
		{
			m_vecNPCTypes.AddToTail(pType);
		}
		else
		{
			delete pType;
		}
	}

	return true;
}

bool CNPCModelpackSystem::SaveNPCTypes()
{
	if (!g_pFullFileSystem)
		return false;

	EnsureModDirectory("scripts");

	KeyValuesAD kvRoot("NPCTypes");
	for (int i = 0; i < m_vecNPCTypes.Count(); ++i)
	{
		WriteNPCTypeKeyValues(m_vecNPCTypes[i], kvRoot);
	}

	return kvRoot->SaveToFile(g_pFullFileSystem, NPC_TYPES_FILE_PATH, "MOD");
}

//-----------------------------------------------------------------------------
// Parsing scripts/modelpacks.txt
//-----------------------------------------------------------------------------
void CNPCModelpackSystem::ParseModelpackEntryKeyValues(KeyValues* pSub, ModelpackEntry_t* pOut)
{
	pOut->Reset();
	Q_strncpy(pOut->szTarget, pSub->GetName(), sizeof(pOut->szTarget));
	Q_strncpy(pOut->szModel, pSub->GetString("model", ""), sizeof(pOut->szModel));
	Q_strncpy(pOut->szEfficientModel, pSub->GetString("efficient_model", ""), sizeof(pOut->szEfficientModel));
	NormalizeModelPath(pOut->szModel, sizeof(pOut->szModel));
	NormalizeModelPath(pOut->szEfficientModel, sizeof(pOut->szEfficientModel));
	pOut->nSkin = pSub->GetInt("skin", -1);

	if (KeyValues* pBG = pSub->FindKey("bodygroups"))
	{
		FOR_EACH_VALUE(pBG, pVal)
		{
			BodygroupSetting_t bg;
			Q_strncpy(bg.szName, pVal->GetName(), sizeof(bg.szName));
			bg.nValue = pVal->GetInt();
			pOut->vecBodygroups.AddToTail(bg);
		}
	}

	if (KeyValues* pWpnSkins = pSub->FindKey("weapon_skins"))
	{
		FOR_EACH_VALUE(pWpnSkins, pVal)
		{
			WeaponSkinRule_t rule;
			Q_strncpy(rule.szWeaponClass, pVal->GetName(), sizeof(rule.szWeaponClass));
			rule.nSkin = pVal->GetInt();
			pOut->vecWeaponSkins.AddToTail(rule);
		}
	}
}

void CNPCModelpackSystem::WriteModelpackEntryKeyValues(const ModelpackEntry_t* pEntry, KeyValues* pParent)
{
	KeyValues* pSub = pParent->CreateNewKey();
	pSub->SetName(pEntry->szTarget);

	if (pEntry->szModel[0])
		pSub->SetString("model", pEntry->szModel);
	if (pEntry->szEfficientModel[0])
		pSub->SetString("efficient_model", pEntry->szEfficientModel);
	if (pEntry->nSkin >= 0)
		pSub->SetInt("skin", pEntry->nSkin);

	if (pEntry->vecBodygroups.Count() > 0)
	{
		KeyValues* pBG = new KeyValues("bodygroups");
		for (int i = 0; i < pEntry->vecBodygroups.Count(); ++i)
		{
			pBG->SetInt(pEntry->vecBodygroups[i].szName, pEntry->vecBodygroups[i].nValue);
		}
		pSub->AddSubKey(pBG);
	}

	if (pEntry->vecWeaponSkins.Count() > 0)
	{
		KeyValues* pSkins = new KeyValues("weapon_skins");
		for (int i = 0; i < pEntry->vecWeaponSkins.Count(); ++i)
		{
			pSkins->SetInt(pEntry->vecWeaponSkins[i].szWeaponClass, pEntry->vecWeaponSkins[i].nSkin);
		}
		pSub->AddSubKey(pSkins);
	}
}

bool CNPCModelpackSystem::LoadModelpacksFromFile()
{
	KeyValuesAD kvRoot("ModelPacks");
	if (!kvRoot->LoadFromFile(g_pFullFileSystem, MODELPACKS_FILE_PATH, "MOD"))
	{
		if (!kvRoot->LoadFromFile(g_pFullFileSystem, MODELPACKS_FILE_PATH, NULL))
			return false;
	}

	FOR_EACH_TRUE_SUBKEY(kvRoot, pPackKV)
	{
		ModelpackDef_t* pPack = new ModelpackDef_t();
		Q_strncpy(pPack->szId, pPackKV->GetName(), sizeof(pPack->szId));
		Q_strncpy(pPack->szDisplayName, pPackKV->GetString("displayname", pPack->szId), sizeof(pPack->szDisplayName));
		Q_strncpy(pPack->szDescription, pPackKV->GetString("description", ""), sizeof(pPack->szDescription));
		Q_strncpy(pPack->szAuthor, pPackKV->GetString("author", ""), sizeof(pPack->szAuthor));

		if (KeyValues* pEntries = pPackKV->FindKey("entries"))
		{
			FOR_EACH_TRUE_SUBKEY(pEntries, pEntryKV)
			{
				ModelpackEntry_t* pEntry = new ModelpackEntry_t();
				ParseModelpackEntryKeyValues(pEntryKV, pEntry);
				if (pEntry->szTarget[0])
				{
					pPack->vecEntries.AddToTail(pEntry);
				}
				else
				{
					delete pEntry;
				}
			}
		}

		m_vecModelpacks.AddToTail(pPack);
	}

	return true;
}

bool CNPCModelpackSystem::SaveModelpacks()
{
	if (!g_pFullFileSystem)
		return false;

	EnsureModDirectory("scripts");

	KeyValuesAD kvRoot("ModelPacks");
	for (int i = 0; i < m_vecModelpacks.Count(); ++i)
	{
		const ModelpackDef_t* pPack = m_vecModelpacks[i];
		KeyValues* pPackKV = kvRoot->CreateNewKey();
		pPackKV->SetName(pPack->szId);
		pPackKV->SetString("displayname", pPack->szDisplayName);
		if (pPack->szDescription[0])
			pPackKV->SetString("description", pPack->szDescription);
		if (pPack->szAuthor[0])
			pPackKV->SetString("author", pPack->szAuthor);

		KeyValues* pEntries = new KeyValues("entries");
		for (int j = 0; j < pPack->vecEntries.Count(); ++j)
		{
			WriteModelpackEntryKeyValues(pPack->vecEntries[j], pEntries);
		}
		pPackKV->AddSubKey(pEntries);
	}

	return kvRoot->SaveToFile(g_pFullFileSystem, MODELPACKS_FILE_PATH, "MOD");
}

//-----------------------------------------------------------------------------
// Parsing cfg/modelpack_user_settings.txt
//-----------------------------------------------------------------------------
bool CNPCModelpackSystem::LoadUserSettingsFromFile()
{
	m_eSkinSource = SKIN_SOURCE_AUTO;

	KeyValuesAD kvRoot("ModelpackUserSettings");
	bool bLoadedFile = kvRoot->LoadFromFile(g_pFullFileSystem, MODELPACK_USER_SETTINGS_PATH, "MOD");
	if (!bLoadedFile)
	{
		bLoadedFile = kvRoot->LoadFromFile(g_pFullFileSystem, MODELPACK_USER_SETTINGS_PATH, NULL);
	}

	if (!bLoadedFile)
	{
		// Sensible defaults when config hasn't been generated yet
		FixedName64_t pin1, pin2, pin3, pin4;
		Q_strncpy(pin1.szValue, "npc_combine_s", sizeof(pin1.szValue));
		Q_strncpy(pin2.szValue, "npc_combine_elite", sizeof(pin2.szValue));
		Q_strncpy(pin3.szValue, "npc_metropolice", sizeof(pin3.szValue));
		Q_strncpy(pin4.szValue, "npc_metropolice_elite", sizeof(pin4.szValue));
		m_vecPinned.AddToTail(pin1);
		m_vecPinned.AddToTail(pin2);
		m_vecPinned.AddToTail(pin3);
		m_vecPinned.AddToTail(pin4);
		return false;
	}

	const char* pszSource = kvRoot->GetString("skin_source", "auto");
	if (!Q_stricmp(pszSource, "pack"))
		m_eSkinSource = SKIN_SOURCE_PACK_FIRST;
	else if (!Q_stricmp(pszSource, "hammer"))
		m_eSkinSource = SKIN_SOURCE_HAMMER_FIRST;
	else if (!Q_stricmp(pszSource, "weapon"))
		m_eSkinSource = SKIN_SOURCE_WEAPON_FIRST;
	else
		m_eSkinSource = SKIN_SOURCE_AUTO;

	if (KeyValues* pPinned = kvRoot->FindKey("pinned"))
	{
		FOR_EACH_VALUE(pPinned, pVal)
		{
			if (pVal->GetInt(NULL, 1) != 0)
			{
				FixedName64_t item;
				Q_strncpy(item.szValue, pVal->GetName(), sizeof(item.szValue));
				if (item.szValue[0] && !IsPinned(item.szValue))
				{
					m_vecPinned.AddToTail(item);
				}
			}
		}
	}

	if (KeyValues* pActive = kvRoot->FindKey("active_packs"))
	{
		FOR_EACH_VALUE(pActive, pVal)
		{
			ActivePackBinding_t binding;
			Q_strncpy(binding.szTarget, pVal->GetName(), sizeof(binding.szTarget));
			Q_strncpy(binding.szPackId, pVal->GetString(NULL, "default"), sizeof(binding.szPackId));
			if (binding.szTarget[0] && binding.szPackId[0])
			{
				m_vecActivePacks.AddToTail(binding);
			}
		}
	}

	if (KeyValues* pWpnEnabled = kvRoot->FindKey("weapon_skin_enabled"))
	{
		FOR_EACH_VALUE(pWpnEnabled, pVal)
		{
			WeaponSkinToggle_t toggle;
			Q_strncpy(toggle.szWeaponClass, pVal->GetName(), sizeof(toggle.szWeaponClass));
			toggle.bEnabled = (pVal->GetInt(NULL, 0) != 0);
			if (toggle.szWeaponClass[0])
			{
				m_vecWeaponSkinToggles.AddToTail(toggle);
			}
		}
	}

	return true;
}

bool CNPCModelpackSystem::SaveUserSettings()
{
	if (!g_pFullFileSystem)
		return false;

	EnsureModDirectory("cfg");

	KeyValuesAD kvRoot("ModelpackUserSettings");

	const char* pszSourceStr = "auto";
	switch (m_eSkinSource)
	{
	case SKIN_SOURCE_PACK_FIRST:	pszSourceStr = "pack"; break;
	case SKIN_SOURCE_HAMMER_FIRST:	pszSourceStr = "hammer"; break;
	case SKIN_SOURCE_WEAPON_FIRST:	pszSourceStr = "weapon"; break;
	default:						pszSourceStr = "auto"; break;
	}
	kvRoot->SetString("skin_source", pszSourceStr);

	KeyValues* pPinned = new KeyValues("pinned");
	for (int i = 0; i < m_vecPinned.Count(); ++i)
	{
		pPinned->SetInt(m_vecPinned[i].szValue, 1);
	}
	kvRoot->AddSubKey(pPinned);

	KeyValues* pActive = new KeyValues("active_packs");
	for (int i = 0; i < m_vecActivePacks.Count(); ++i)
	{
		pActive->SetString(m_vecActivePacks[i].szTarget, m_vecActivePacks[i].szPackId);
	}
	kvRoot->AddSubKey(pActive);

	KeyValues* pWpn = new KeyValues("weapon_skin_enabled");
	for (int i = 0; i < m_vecWeaponSkinToggles.Count(); ++i)
	{
		pWpn->SetInt(m_vecWeaponSkinToggles[i].szWeaponClass, m_vecWeaponSkinToggles[i].bEnabled ? 1 : 0);
	}
	kvRoot->AddSubKey(pWpn);

	return kvRoot->SaveToFile(g_pFullFileSystem, MODELPACK_USER_SETTINGS_PATH, "MOD");
}

//-----------------------------------------------------------------------------
// Queries & Mutations
//-----------------------------------------------------------------------------
const NPCTypeDef_t* CNPCModelpackSystem::GetNPCType(int iIndex) const
{
	if (!m_vecNPCTypes.IsValidIndex(iIndex))
		return NULL;
	return m_vecNPCTypes[iIndex];
}

const NPCTypeDef_t* CNPCModelpackSystem::FindNPCType(const char* pszTypeId) const
{
	if (!pszTypeId || !pszTypeId[0])
		return NULL;

	for (int i = 0; i < m_vecNPCTypes.Count(); ++i)
	{
		if (!Q_stricmp(m_vecNPCTypes[i]->szId, pszTypeId))
			return m_vecNPCTypes[i];
	}
	return NULL;
}

bool CNPCModelpackSystem::UpsertNPCType(const NPCTypeDef_t& typeDef)
{
	if (!typeDef.szId[0] || !typeDef.szBaseClass[0])
		return false;

	char szCleanId[MODELPACK_MAX_NAME];
	SanitizeIdentifier(typeDef.szId, szCleanId, sizeof(szCleanId));
	if (!szCleanId[0])
		return false;

	NPCTypeDef_t* pExisting = NULL;
	for (int i = 0; i < m_vecNPCTypes.Count(); ++i)
	{
		if (!Q_stricmp(m_vecNPCTypes[i]->szId, szCleanId))
		{
			pExisting = m_vecNPCTypes[i];
			break;
		}
	}

	if (!pExisting)
	{
		pExisting = new NPCTypeDef_t();
		m_vecNPCTypes.AddToTail(pExisting);
	}

	pExisting->CopyFrom(typeDef);
	Q_strncpy(pExisting->szId, szCleanId, sizeof(pExisting->szId));
	NormalizeModelPath(pExisting->szModel, sizeof(pExisting->szModel));
	NormalizeModelPath(pExisting->szEfficientModel, sizeof(pExisting->szEfficientModel));
	if (!pExisting->szDisplayName[0])
		Q_strncpy(pExisting->szDisplayName, szCleanId, sizeof(pExisting->szDisplayName));
	if (!pExisting->szFGDBase[0])
		Q_strncpy(pExisting->szFGDBase, pExisting->szBaseClass, sizeof(pExisting->szFGDBase));

	RegisterKnownNPCClass(pExisting->szBaseClass, NULL, pExisting->szFGDCategory, pExisting->szModel, false);
	return SaveNPCTypes() && ExportGeneratedFGDs();
}

bool CNPCModelpackSystem::RemoveNPCType(const char* pszTypeId)
{
	if (!pszTypeId || !pszTypeId[0])
		return false;

	for (int i = 0; i < m_vecNPCTypes.Count(); ++i)
	{
		if (!Q_stricmp(m_vecNPCTypes[i]->szId, pszTypeId))
		{
			delete m_vecNPCTypes[i];
			m_vecNPCTypes.Remove(i);
			return SaveNPCTypes() && ExportGeneratedFGDs();
		}
	}
	return false;
}

const ModelpackDef_t* CNPCModelpackSystem::GetModelpack(int iIndex) const
{
	if (!m_vecModelpacks.IsValidIndex(iIndex))
		return NULL;
	return m_vecModelpacks[iIndex];
}

const ModelpackDef_t* CNPCModelpackSystem::FindModelpack(const char* pszPackId) const
{
	if (!pszPackId || !pszPackId[0])
		return NULL;

	for (int i = 0; i < m_vecModelpacks.Count(); ++i)
	{
		if (!Q_stricmp(m_vecModelpacks[i]->szId, pszPackId))
			return m_vecModelpacks[i];
	}
	return NULL;
}

ModelpackDef_t* CNPCModelpackSystem::FindModelpackMutable(const char* pszPackId)
{
	if (!pszPackId || !pszPackId[0])
		return NULL;

	for (int i = 0; i < m_vecModelpacks.Count(); ++i)
	{
		if (!Q_stricmp(m_vecModelpacks[i]->szId, pszPackId))
			return m_vecModelpacks[i];
	}
	return NULL;
}

bool CNPCModelpackSystem::UpsertModelpackMeta(const char* pszPackId, const char* pszDisplayName, const char* pszDescription, const char* pszAuthor)
{
	char szCleanId[MODELPACK_MAX_NAME];
	SanitizeIdentifier(pszPackId, szCleanId, sizeof(szCleanId));
	if (!szCleanId[0])
		return false;

	ModelpackDef_t* pPack = FindModelpackMutable(szCleanId);
	if (!pPack)
	{
		pPack = new ModelpackDef_t();
		Q_strncpy(pPack->szId, szCleanId, sizeof(pPack->szId));
		m_vecModelpacks.AddToTail(pPack);
	}

	Q_strncpy(pPack->szDisplayName, (pszDisplayName && pszDisplayName[0]) ? pszDisplayName : szCleanId, sizeof(pPack->szDisplayName));
	Q_strncpy(pPack->szDescription, pszDescription ? pszDescription : "", sizeof(pPack->szDescription));
	Q_strncpy(pPack->szAuthor, pszAuthor ? pszAuthor : "", sizeof(pPack->szAuthor));

	return SaveModelpacks();
}

bool CNPCModelpackSystem::SetModelpackEntry(const char* pszPackId, const ModelpackEntry_t& entry)
{
	if (!pszPackId || !pszPackId[0] || !entry.szTarget[0])
		return false;

	ModelpackDef_t* pPack = FindModelpackMutable(pszPackId);
	if (!pPack)
		return false;

	ModelpackEntry_t* pTarget = pPack->FindOrCreateEntry(entry.szTarget);
	if (!pTarget)
		return false;

	pTarget->CopyFrom(entry);
	NormalizeModelPath(pTarget->szModel, sizeof(pTarget->szModel));
	NormalizeModelPath(pTarget->szEfficientModel, sizeof(pTarget->szEfficientModel));
	return SaveModelpacks();
}

bool CNPCModelpackSystem::RemoveModelpack(const char* pszPackId)
{
	if (!pszPackId || !pszPackId[0] || !Q_stricmp(pszPackId, "default"))
		return false;

	for (int i = 0; i < m_vecModelpacks.Count(); ++i)
	{
		if (!Q_stricmp(m_vecModelpacks[i]->szId, pszPackId))
		{
			delete m_vecModelpacks[i];
			m_vecModelpacks.Remove(i);
			return SaveModelpacks();
		}
	}
	return false;
}

bool CNPCModelpackSystem::IsPinned(const char* pszTargetId) const
{
	if (!pszTargetId || !pszTargetId[0])
		return false;

	for (int i = 0; i < m_vecPinned.Count(); ++i)
	{
		if (!Q_stricmp(m_vecPinned[i].szValue, pszTargetId))
			return true;
	}
	return false;
}

void CNPCModelpackSystem::SetPinned(const char* pszTargetId, bool bPinned)
{
	if (!pszTargetId || !pszTargetId[0])
		return;

	for (int i = 0; i < m_vecPinned.Count(); ++i)
	{
		if (!Q_stricmp(m_vecPinned[i].szValue, pszTargetId))
		{
			if (!bPinned)
			{
				m_vecPinned.Remove(i);
				SaveUserSettings();
			}
			return;
		}
	}

	if (bPinned)
	{
		FixedName64_t item;
		Q_strncpy(item.szValue, pszTargetId, sizeof(item.szValue));
		m_vecPinned.AddToTail(item);
		SaveUserSettings();
	}
}

const char* CNPCModelpackSystem::GetActivePackId(const char* pszTargetId, const char* pszFallbackClass) const
{
	if (pszTargetId && pszTargetId[0])
	{
		for (int i = 0; i < m_vecActivePacks.Count(); ++i)
		{
			if (!Q_stricmp(m_vecActivePacks[i].szTarget, pszTargetId))
				return m_vecActivePacks[i].szPackId;
		}
	}

	if (pszFallbackClass && pszFallbackClass[0] && (!pszTargetId || Q_stricmp(pszTargetId, pszFallbackClass)))
	{
		for (int i = 0; i < m_vecActivePacks.Count(); ++i)
		{
			if (!Q_stricmp(m_vecActivePacks[i].szTarget, pszFallbackClass))
				return m_vecActivePacks[i].szPackId;
		}
	}

	return "default";
}

void CNPCModelpackSystem::SetActivePackId(const char* pszTargetId, const char* pszPackId)
{
	if (!pszTargetId || !pszTargetId[0])
		return;

	const char* pszCleanPack = (pszPackId && pszPackId[0]) ? pszPackId : "default";

	for (int i = 0; i < m_vecActivePacks.Count(); ++i)
	{
		if (!Q_stricmp(m_vecActivePacks[i].szTarget, pszTargetId))
		{
			if (!Q_stricmp(pszCleanPack, "default"))
			{
				m_vecActivePacks.Remove(i);
			}
			else
			{
				Q_strncpy(m_vecActivePacks[i].szPackId, pszCleanPack, sizeof(m_vecActivePacks[i].szPackId));
			}
			SaveUserSettings();
			return;
		}
	}

	if (Q_stricmp(pszCleanPack, "default"))
	{
		ActivePackBinding_t binding;
		Q_strncpy(binding.szTarget, pszTargetId, sizeof(binding.szTarget));
		Q_strncpy(binding.szPackId, pszCleanPack, sizeof(binding.szPackId));
		m_vecActivePacks.AddToTail(binding);
		SaveUserSettings();
	}
}

void CNPCModelpackSystem::SetSkinSource(ModelpackSkinSource_t eSource)
{
	m_eSkinSource = eSource;
	SaveUserSettings();
}

bool CNPCModelpackSystem::IsWeaponSkinEnabled(const char* pszWeaponClass) const
{
	if (!pszWeaponClass || !pszWeaponClass[0])
		return false;

	for (int i = 0; i < m_vecWeaponSkinToggles.Count(); ++i)
	{
		if (!Q_stricmp(m_vecWeaponSkinToggles[i].szWeaponClass, pszWeaponClass))
			return m_vecWeaponSkinToggles[i].bEnabled;
	}

	return false;
}

bool CNPCModelpackSystem::IsWeaponSkinExplicitlyDisabled(const char* pszWeaponClass) const
{
	if (!pszWeaponClass || !pszWeaponClass[0])
		return false;

	for (int i = 0; i < m_vecWeaponSkinToggles.Count(); ++i)
	{
		if (!Q_stricmp(m_vecWeaponSkinToggles[i].szWeaponClass, pszWeaponClass))
			return !m_vecWeaponSkinToggles[i].bEnabled;
	}

	return false;
}

void CNPCModelpackSystem::SetWeaponSkinEnabled(const char* pszWeaponClass, bool bEnabled)
{
	if (!pszWeaponClass || !pszWeaponClass[0])
		return;

	for (int i = 0; i < m_vecWeaponSkinToggles.Count(); ++i)
	{
		if (!Q_stricmp(m_vecWeaponSkinToggles[i].szWeaponClass, pszWeaponClass))
		{
			m_vecWeaponSkinToggles[i].bEnabled = bEnabled;
			SaveUserSettings();
			return;
		}
	}

	WeaponSkinToggle_t toggle;
	Q_strncpy(toggle.szWeaponClass, pszWeaponClass, sizeof(toggle.szWeaponClass));
	toggle.bEnabled = bEnabled;
	m_vecWeaponSkinToggles.AddToTail(toggle);
	SaveUserSettings();
}

const char* CNPCModelpackSystem::GetWeaponDisplayName(const char* pszWeaponClass) const
{
	if (!pszWeaponClass || !pszWeaponClass[0])
		return "None";

	for (int i = 0; i < ARRAYSIZE(s_KnownWeaponMeta); ++i)
	{
		if (!Q_stricmp(s_KnownWeaponMeta[i].pszClassname, pszWeaponClass))
			return s_KnownWeaponMeta[i].pszDisplayName;
	}
	return pszWeaponClass;
}

static void AddUniqueWeaponEntry(CUtlVector<WeaponCatalogEntry_t>& outWeapons, const CNPCModelpackSystem* pSys, const char* pszClass)
{
	if (!pszClass || !pszClass[0])
		return;

	for (int i = 0; i < outWeapons.Count(); ++i)
	{
		if (!Q_stricmp(outWeapons[i].szClassname, pszClass))
			return;
	}

	WeaponCatalogEntry_t item;
	Q_strncpy(item.szClassname, pszClass, sizeof(item.szClassname));
	Q_strncpy(item.szDisplayName, pSys->GetWeaponDisplayName(pszClass), sizeof(item.szDisplayName));
	outWeapons.AddToTail(item);
}

static void AddUniqueWeaponTokens(CUtlVector<WeaponCatalogEntry_t>& outWeapons, const CNPCModelpackSystem* pSys, const char* pszList)
{
	if (!pszList || !pszList[0])
		return;

	char szCopy[256];
	Q_strncpy(szCopy, pszList, sizeof(szCopy));

	char* pToken = szCopy;
	while (pToken && *pToken)
	{
		while (*pToken == ' ' || *pToken == '\t' || *pToken == ',' || *pToken == ';')
			++pToken;
		if (!*pToken)
			break;

		char* pStart = pToken;
		while (*pToken && *pToken != ' ' && *pToken != '\t' && *pToken != ',' && *pToken != ';')
			++pToken;
		if (*pToken)
		{
			*pToken = '\0';
			++pToken;
		}

		if (pStart[0] && Q_stricmp(pStart, "*"))
		{
			AddUniqueWeaponEntry(outWeapons, pSys, pStart);
		}
	}
}

void CNPCModelpackSystem::CollectKnownWeapons(CUtlVector<WeaponCatalogEntry_t>& outWeapons) const
{
	outWeapons.RemoveAll();

	for (int i = 0; i < ARRAYSIZE(s_KnownWeaponMeta); ++i)
	{
		AddUniqueWeaponEntry(outWeapons, this, s_KnownWeaponMeta[i].pszClassname);
	}

	for (int i = 0; i < m_vecNPCTypes.Count(); ++i)
	{
		const NPCTypeDef_t* pType = m_vecNPCTypes[i];
		AddUniqueWeaponEntry(outWeapons, this, pType->szDefaultWeapon);
		for (int j = 0; j < pType->vecAllowedWeapons.Count(); ++j)
			AddUniqueWeaponEntry(outWeapons, this, pType->vecAllowedWeapons[j].szValue);
		for (int j = 0; j < pType->vecWeaponSkins.Count(); ++j)
			AddUniqueWeaponTokens(outWeapons, this, pType->vecWeaponSkins[j].szWeaponClass);
	}

	for (int i = 0; i < m_vecWeaponSkinToggles.Count(); ++i)
	{
		AddUniqueWeaponTokens(outWeapons, this, m_vecWeaponSkinToggles[i].szWeaponClass);
	}
}

//-----------------------------------------------------------------------------
// Runtime Resolution
//-----------------------------------------------------------------------------
static void SplitModelpackEntries(
	const ModelpackDef_t* pPack,
	const NPCTypeDef_t* pType,
	const char* pszClassname,
	const char* pszFallbackClass,
	const ModelpackEntry_t*& outSpecificEntry,
	const ModelpackEntry_t*& outBaseEntry)
{
	outSpecificEntry = NULL;
	outBaseEntry = NULL;
	if (!pPack)
		return;

	if (pType)
	{
		outSpecificEntry = pPack->FindEntry(pType->szId);
		if (pszFallbackClass && pszFallbackClass[0] && Q_stricmp(pType->szId, pszFallbackClass))
		{
			outBaseEntry = pPack->FindEntry(pszFallbackClass);
		}
	}
	else if (pszClassname && pszClassname[0])
	{
		outSpecificEntry = pPack->FindEntry(pszClassname);
	}
}

bool CNPCModelpackSystem::HasExplicitSkinRule(const char* pszNPCType, const char* pszClassname, const char* pszWeaponClass) const
{
	const NPCTypeDef_t* pType = (pszNPCType && pszNPCType[0]) ? FindNPCType(pszNPCType) : NULL;
	const char* pszFallbackClass = (pType && pType->szBaseClass[0]) ? pType->szBaseClass : pszClassname;
	const char* pszActiveId = GetActivePackId((pType ? pType->szId : pszClassname), pszFallbackClass);
	const ModelpackDef_t* pPack = FindModelpack(pszActiveId);
	const ModelpackEntry_t* pSpecificEntry = NULL;
	const ModelpackEntry_t* pBaseEntry = NULL;
	SplitModelpackEntries(pPack, pType, pszClassname, pszFallbackClass, pSpecificEntry, pBaseEntry);

	if (pSpecificEntry)
	{
		if (pSpecificEntry->nSkin >= 0)
			return true;
		int dummySkin = 0;
		const char* pszMatchedRule = NULL;
		if (pszWeaponClass && pszWeaponClass[0] &&
			!IsWeaponSkinExplicitlyDisabled(pszWeaponClass) &&
			pSpecificEntry->FindWeaponSkin(pszWeaponClass, dummySkin, &pszMatchedRule) &&
			(!pszMatchedRule || !IsWeaponSkinExplicitlyDisabled(pszMatchedRule)))
			return true;
	}

	if (pType)
	{
		if (pType->nSkin >= 0)
			return true;
		int dummySkin = 0;
		const char* pszMatchedRule = NULL;
		if (pszWeaponClass && pszWeaponClass[0] &&
			!IsWeaponSkinExplicitlyDisabled(pszWeaponClass) &&
			pType->FindWeaponSkin(pszWeaponClass, dummySkin, &pszMatchedRule) &&
			(!pszMatchedRule || !IsWeaponSkinExplicitlyDisabled(pszMatchedRule)))
			return true;
	}

	if (pBaseEntry && (!pType || !pType->szModel[0]))
	{
		if (pBaseEntry->nSkin >= 0)
			return true;
		int dummySkin = 0;
		const char* pszMatchedRule = NULL;
		if (pszWeaponClass && pszWeaponClass[0] &&
			!IsWeaponSkinExplicitlyDisabled(pszWeaponClass) &&
			pBaseEntry->FindWeaponSkin(pszWeaponClass, dummySkin, &pszMatchedRule) &&
			(!pszMatchedRule || !IsWeaponSkinExplicitlyDisabled(pszMatchedRule)))
			return true;
	}

	if (m_eSkinSource != SKIN_SOURCE_AUTO)
		return true;

	return false;
}

int CNPCModelpackSystem::ResolveSkinOnly(
	const char* pszNPCType,
	const char* pszClassname,
	const char* pszWeaponClass,
	int nHammerSkin,
	bool bHammerSkinSet) const
{
	const NPCTypeDef_t* pType = (pszNPCType && pszNPCType[0]) ? FindNPCType(pszNPCType) : NULL;
	const char* pszFallbackClass = (pType && pType->szBaseClass[0]) ? pType->szBaseClass : pszClassname;
	const char* pszActiveId = GetActivePackId((pType ? pType->szId : pszClassname), pszFallbackClass);
	const ModelpackDef_t* pPack = FindModelpack(pszActiveId);
	const ModelpackEntry_t* pSpecificEntry = NULL;
	const ModelpackEntry_t* pBaseEntry = NULL;
	SplitModelpackEntries(pPack, pType, pszClassname, pszFallbackClass, pSpecificEntry, pBaseEntry);

	bool bCanRespectHammer = bHammerSkinSet && (!pType || pType->bRespectHammerSkin);

	int nWeaponSkin = -1;
	bool bHasWeaponSkin = false;
	bool bPackHasWeaponRule = false;
	if (pszWeaponClass && pszWeaponClass[0] && !IsWeaponSkinExplicitlyDisabled(pszWeaponClass))
	{
		const char* pszMatchedRule = NULL;
		if (pSpecificEntry && pSpecificEntry->FindWeaponSkin(pszWeaponClass, nWeaponSkin, &pszMatchedRule))
		{
			if (!pszMatchedRule || !IsWeaponSkinExplicitlyDisabled(pszMatchedRule))
			{
				bHasWeaponSkin = true;
				bPackHasWeaponRule = true;
			}
		}
		else if (pType && pType->FindWeaponSkin(pszWeaponClass, nWeaponSkin, &pszMatchedRule))
		{
			if (!pszMatchedRule || !IsWeaponSkinExplicitlyDisabled(pszMatchedRule))
				bHasWeaponSkin = true;
		}
		else if (pBaseEntry && (!pType || !pType->szModel[0]) && pBaseEntry->FindWeaponSkin(pszWeaponClass, nWeaponSkin, &pszMatchedRule))
		{
			if (!pszMatchedRule || !IsWeaponSkinExplicitlyDisabled(pszMatchedRule))
			{
				bHasWeaponSkin = true;
				bPackHasWeaponRule = true;
			}
		}
	}

	int nPackOrTypeSkin = -1;
	if (pSpecificEntry && pSpecificEntry->nSkin >= 0)
		nPackOrTypeSkin = pSpecificEntry->nSkin;
	else if (pType && pType->nSkin >= 0)
		nPackOrTypeSkin = pType->nSkin;
	else if (pBaseEntry && (!pType || !pType->szModel[0]) && pBaseEntry->nSkin >= 0)
		nPackOrTypeSkin = pBaseEntry->nSkin;

	switch (m_eSkinSource)
	{
	case SKIN_SOURCE_HAMMER_FIRST:
		if (bHammerSkinSet)
			return nHammerSkin;
		if (bHasWeaponSkin)
			return nWeaponSkin;
		if (nPackOrTypeSkin >= 0)
			return nPackOrTypeSkin;
		break;

	case SKIN_SOURCE_PACK_FIRST:
		if (bHasWeaponSkin && bPackHasWeaponRule)
			return nWeaponSkin;
		if (nPackOrTypeSkin >= 0)
			return nPackOrTypeSkin;
		if (bHasWeaponSkin)
			return nWeaponSkin;
		break;

	case SKIN_SOURCE_WEAPON_FIRST:
		if (bHasWeaponSkin)
			return nWeaponSkin;
		if (bCanRespectHammer)
			return nHammerSkin;
		if (nPackOrTypeSkin >= 0)
			return nPackOrTypeSkin;
		break;

	case SKIN_SOURCE_AUTO:
	default:
		if (bCanRespectHammer)
			return nHammerSkin;
		if (bHasWeaponSkin)
			return nWeaponSkin;
		if (nPackOrTypeSkin >= 0)
			return nPackOrTypeSkin;
		break;
	}

	return bHammerSkinSet ? nHammerSkin : -1;
}

int CNPCModelpackSystem::ResolveHealthOverride(
	const char* pszNPCType,
	const char* pszClassname,
	int nBaseHealth,
	bool bHammerHealthSet) const
{
	if (bHammerHealthSet)
		return -1;

	const NPCTypeDef_t* pType = (pszNPCType && pszNPCType[0]) ? FindNPCType(pszNPCType) : NULL;
	if (!pType)
		return -1;

	float flHealth = 0.0f;
	if (pType->szHealthCvar[0])
	{
		ConVarRef cvarHealth(pType->szHealthCvar);
		if (cvarHealth.IsValid() && cvarHealth.GetFloat() > 0.0f)
		{
			flHealth = cvarHealth.GetFloat();
		}
	}

	if (flHealth <= 0.0f && pType->nHealth > 0)
	{
		flHealth = (float)pType->nHealth;
	}
	else if (flHealth <= 0.0f && pType->flHealthMult != 1.0f && nBaseHealth > 0)
	{
		flHealth = (float)nBaseHealth;
	}

	if (flHealth > 0.0f)
	{
		int nFinal = (int)(flHealth * pType->flHealthMult + 0.5f);
		return MAX(1, nFinal);
	}

	return -1;
}

bool CNPCModelpackSystem::ResolveAppearance(
	const char* pszNPCType,
	const char* pszClassname,
	const char* pszEntityModel,
	bool bEfficient,
	const char* pszWeaponClass,
	int nHammerSkin,
	bool bHammerSkinSet,
	ResolvedNPCAppearance_t& outResult) const
{
	const NPCTypeDef_t* pType = (pszNPCType && pszNPCType[0]) ? FindNPCType(pszNPCType) : NULL;
	const char* pszTargetKey = pType ? pType->szId : pszClassname;
	const char* pszFallbackClass = (pType && pType->szBaseClass[0]) ? pType->szBaseClass : pszClassname;
	const char* pszActivePackId = GetActivePackId(pszTargetKey, pszFallbackClass);
	const ModelpackDef_t* pPack = FindModelpack(pszActivePackId);
	const ModelpackEntry_t* pSpecificEntry = NULL;
	const ModelpackEntry_t* pBaseEntry = NULL;
	SplitModelpackEntries(pPack, pType, pszClassname, pszFallbackClass, pSpecificEntry, pBaseEntry);

	const ModelpackEntry_t* pEffectiveEntry = pSpecificEntry ? pSpecificEntry : ((!pType || !pType->szModel[0]) ? pBaseEntry : NULL);

	outResult.pType = pType;
	outResult.pPack = pPack;
	outResult.pPackEntry = pEffectiveEntry;
	outResult.szModel[0] = '\0';
	outResult.nSkin = -1;
	outResult.vecBodygroups.RemoveAll();

	// 1. Model precedence: Specific Modelpack entry -> NPC Type -> Base-class Modelpack entry -> Entity existing model -> Base NPC class seed
	const char* pszChosenModel = NULL;
	if (pSpecificEntry)
	{
		if (bEfficient && pSpecificEntry->szEfficientModel[0])
			pszChosenModel = pSpecificEntry->szEfficientModel;
		else if (pSpecificEntry->szModel[0])
			pszChosenModel = pSpecificEntry->szModel;
	}

	if ((!pszChosenModel || !pszChosenModel[0]) && pType)
	{
		if (bEfficient && pType->szEfficientModel[0])
			pszChosenModel = pType->szEfficientModel;
		else if (pType->szModel[0])
			pszChosenModel = pType->szModel;
	}

	if ((!pszChosenModel || !pszChosenModel[0]) && pBaseEntry)
	{
		if (bEfficient && pBaseEntry->szEfficientModel[0])
			pszChosenModel = pBaseEntry->szEfficientModel;
		else if (pBaseEntry->szModel[0])
			pszChosenModel = pBaseEntry->szModel;
	}

	if ((!pszChosenModel || !pszChosenModel[0]) && pszEntityModel && pszEntityModel[0])
	{
		pszChosenModel = pszEntityModel;
	}

	if ((!pszChosenModel || !pszChosenModel[0]) && pszFallbackClass)
	{
		if (const NPCClassRegistryItem_t* pSeed = FindNPCClass(pszFallbackClass))
		{
			pszChosenModel = pSeed->szDefaultModel;
		}
	}

	if (pszChosenModel && pszChosenModel[0])
	{
		// Verify file exists when it comes from a pack or type override so invalid paths fail gracefully
		if ((pEffectiveEntry || pType) && g_pFullFileSystem && !g_pFullFileSystem->FileExists(pszChosenModel, "GAME"))
		{
			if (pszEntityModel && pszEntityModel[0] && Q_stricmp(pszChosenModel, pszEntityModel))
			{
				DevWarning("Modelpack: '%s' not found on disk, falling back to '%s'.\n", pszChosenModel, pszEntityModel);
				pszChosenModel = pszEntityModel;
			}
		}

		Q_strncpy(outResult.szModel, pszChosenModel, sizeof(outResult.szModel));
		NormalizeModelPath(outResult.szModel, sizeof(outResult.szModel));
	}

	// 2. Skin resolution
	outResult.nSkin = ResolveSkinOnly(pszNPCType, pszClassname, pszWeaponClass, nHammerSkin, bHammerSkinSet);

	// 3. Bodygroups: Type first, Effective Pack overrides/appends
	if (pType)
	{
		for (int i = 0; i < pType->vecBodygroups.Count(); ++i)
		{
			outResult.vecBodygroups.AddToTail(pType->vecBodygroups[i]);
		}
	}

	if (pEffectiveEntry)
	{
		for (int i = 0; i < pEffectiveEntry->vecBodygroups.Count(); ++i)
		{
			bool bUpdated = false;
			for (int j = 0; j < outResult.vecBodygroups.Count(); ++j)
			{
				if (!Q_stricmp(outResult.vecBodygroups[j].szName, pEffectiveEntry->vecBodygroups[i].szName))
				{
					outResult.vecBodygroups[j].nValue = pEffectiveEntry->vecBodygroups[i].nValue;
					bUpdated = true;
					break;
				}
			}
			if (!bUpdated)
			{
				outResult.vecBodygroups.AddToTail(pEffectiveEntry->vecBodygroups[i]);
			}
		}
	}

	return (pType != NULL || pEffectiveEntry != NULL);
}

//-----------------------------------------------------------------------------
// Dual Hammer .fgd Exporter
//-----------------------------------------------------------------------------
static void AppendFGDEscaped(CUtlBuffer& buf, const char* pszText)
{
	if (!pszText)
		return;

	for (const char* p = pszText; *p; ++p)
	{
		if (*p == '"')
			buf.PutChar('\'');
		else if (*p == '\r' || *p == '\n')
			buf.PutChar(' ');
		else
			buf.PutChar(*p);
	}
}

bool CNPCModelpackSystem::ExportGeneratedFGDs()
{
	if (!g_pFullFileSystem)
		return false;

	EnsureModDirectory("fgd");

	//-------------------------------------------------------------------------
	// 1. Base-choices FGD included near top of halflife2.fgd
	//-------------------------------------------------------------------------
	CUtlBuffer baseBuf(0, 0, CUtlBuffer::TEXT_BUFFER);
	baseBuf.Printf("//=============================================================================\n");
	baseBuf.Printf("// AUTO-GENERATED BY NPC MODELPACK SYSTEM - DO NOT HAND-EDIT.\n");
	baseBuf.Printf("// Generated from %s.\n", NPC_TYPES_FILE_PATH);
	baseBuf.Printf("//=============================================================================\n\n");

	struct GroupSpec_t
	{
		const char* pszBaseClassName;
		const char* pszMatches[8];
	};

	static const GroupSpec_t s_Groups[] =
	{
		{ "NPCTypeFields_npc_combine_s",	{ "npc_combine_s", NULL } },
		{ "NPCTypeFields_npc_metropolice",	{ "npc_metropolice", NULL } },
		{ "NPCTypeFields_npc_citizen",		{ "npc_citizen", NULL } },
		{ "NPCTypeFields_CombineHLA",		{ "npc_combine_grunt", "npc_combine_ordinal", "npc_combine_wallhammer", "npc_combine_suppressor", NULL } },
		{ "NPCTypeFields_BaseZombie",		{ "npc_zombie", "npc_fastzombie", "npc_poisonzombie", "npc_zombine", NULL } },
		{ "NPCTypeFields_BaseHeadcrab",		{ "npc_headcrab", "npc_headcrab_fast", "npc_headcrab_black", NULL } },
	};

	for (int g = 0; g < ARRAYSIZE(s_Groups); ++g)
	{
		baseBuf.Printf("@BaseClass = %s\n[\n", s_Groups[g].pszBaseClassName);
		baseBuf.Printf("\tskin(integer) : \"Skin\" : 0 : \"Some models have multiple skin versions.\"\n");
		baseBuf.Printf("\tnpctype(choices) : \"NPC Type\" : \"\" : \"Selects a data-driven preset from scripts/npc_types.txt.\" =\n\t[\n");
		baseBuf.Printf("\t\t\"\" : \"Default / None\"\n");

		for (int i = 0; i < m_vecNPCTypes.Count(); ++i)
		{
			const NPCTypeDef_t* pType = m_vecNPCTypes[i];
			if (pType->eMode != NPC_TYPE_MODE_KEYVALUE)
				continue;

			bool bMatches = false;
			for (int m = 0; s_Groups[g].pszMatches[m] != NULL; ++m)
			{
				if (!Q_stricmp(pType->szBaseClass, s_Groups[g].pszMatches[m]))
				{
					bMatches = true;
					break;
				}
			}
			if (!bMatches)
				continue;

			baseBuf.Printf("\t\t\"");
			AppendFGDEscaped(baseBuf, pType->szId);
			baseBuf.Printf("\" : \"");
			AppendFGDEscaped(baseBuf, pType->szDisplayName);
			baseBuf.Printf("\"\n");
		}

		baseBuf.Printf("\t]\n]\n\n");
	}

	// Generic fallback for any other NPC class
	baseBuf.Printf("@BaseClass = NPCTypeFields_Generic\n[\n");
	baseBuf.Printf("\tskin(integer) : \"Skin\" : 0 : \"Some models have multiple skin versions.\"\n");
	baseBuf.Printf("\tnpctype(choices) : \"NPC Type\" : \"\" : \"Selects a data-driven preset from scripts/npc_types.txt.\" =\n\t[\n");
	baseBuf.Printf("\t\t\"\" : \"Default / None\"\n");
	for (int i = 0; i < m_vecNPCTypes.Count(); ++i)
	{
		const NPCTypeDef_t* pType = m_vecNPCTypes[i];
		if (pType->eMode != NPC_TYPE_MODE_KEYVALUE)
			continue;

		baseBuf.Printf("\t\t\"");
		AppendFGDEscaped(baseBuf, pType->szId);
		baseBuf.Printf("\" : \"");
		AppendFGDEscaped(baseBuf, pType->szDisplayName);
		baseBuf.Printf(" (");
		AppendFGDEscaped(baseBuf, pType->szBaseClass);
		baseBuf.Printf(")\"\n");
	}
	baseBuf.Printf("\t]\n]\n");

	bool bOkBase = WriteBufferToModFile(FGD_GENERATED_BASE_PATH, baseBuf.Base(), baseBuf.TellPut());

	//-------------------------------------------------------------------------
	// 2. Standalone Entity @NPCClass definitions included at bottom of halflife2.fgd
	//-------------------------------------------------------------------------
	CUtlBuffer entBuf(0, 0, CUtlBuffer::TEXT_BUFFER);
	entBuf.Printf("//=============================================================================\n");
	entBuf.Printf("// AUTO-GENERATED BY NPC MODELPACK SYSTEM - DO NOT HAND-EDIT.\n");
	entBuf.Printf("// Standalone @NPCClass definitions generated from %s.\n", NPC_TYPES_FILE_PATH);
	entBuf.Printf("//=============================================================================\n\n");

	for (int i = 0; i < m_vecNPCTypes.Count(); ++i)
	{
		const NPCTypeDef_t* pType = m_vecNPCTypes[i];
		if (pType->eMode != NPC_TYPE_MODE_ENTITY)
			continue;

		const char* pszStudio = pType->szModel[0] ? pType->szModel : "";
		if (!pszStudio[0])
		{
			if (const NPCClassRegistryItem_t* pSeed = FindNPCClass(pType->szBaseClass))
				pszStudio = pSeed->szDefaultModel;
		}

		const char* pszFGDBase = pType->szFGDBase[0] ? pType->szFGDBase : pType->szBaseClass;

		entBuf.Printf("@NPCClass base(");
		AppendFGDEscaped(entBuf, pszFGDBase);
		entBuf.Printf(") studio(\"");
		AppendFGDEscaped(entBuf, pszStudio);
		entBuf.Printf("\") = ");
		AppendFGDEscaped(entBuf, pType->szId);
		entBuf.Printf(" : \"");
		AppendFGDEscaped(entBuf, pType->szDisplayName);
		entBuf.Printf("\"\n[\n");

		// Check for sub-types belonging to this custom entity
		CUtlVector<const NPCTypeDef_t*> vecSubTypes;
		for (int s = 0; s < m_vecNPCTypes.Count(); ++s)
		{
			if (m_vecNPCTypes[s]->eMode == NPC_TYPE_MODE_KEYVALUE && !Q_stricmp(m_vecNPCTypes[s]->szBaseClass, pType->szId))
			{
				vecSubTypes.AddToTail(m_vecNPCTypes[s]);
			}
		}

		if (vecSubTypes.Count() > 0)
		{
			entBuf.Printf("\tnpctype(choices) : \"NPC Sub-Type\" : \"\" : \"Selects a custom sub-type variant.\" =\n\t[\n");
			entBuf.Printf("\t\t\"\" : \"Default (%s)\"\n", pType->szDisplayName);
			for (int st = 0; st < vecSubTypes.Count(); ++st)
			{
				entBuf.Printf("\t\t\"%s\" : \"%s\"\n", vecSubTypes[st]->szId, vecSubTypes[st]->szDisplayName);
			}
			entBuf.Printf("\t]\n");
		}
		else
		{
			entBuf.Printf("\tnpctype(string) : \"NPC Type ID\" : \"");
			AppendFGDEscaped(entBuf, pType->szId);
			entBuf.Printf("\" : \"Data-driven NPC Type identifier in scripts/npc_types.txt.\"\n");
		}

		if (pszStudio[0])
		{
			entBuf.Printf("\tmodel(studio) : \"Model\" : \"");
			AppendFGDEscaped(entBuf, pszStudio);
			entBuf.Printf("\"\n");
		}

		entBuf.Printf("\tskin(integer) : \"Skin\" : %d : \"Some models have multiple skin versions.\"\n", (pType->nSkin >= 0) ? pType->nSkin : 0);

		if (pType->vecAllowedWeapons.Count() > 0)
		{
			const char* pszDefaultWpn = pType->szDefaultWeapon[0]
				? pType->szDefaultWeapon
				: pType->vecAllowedWeapons[0].szValue;

			entBuf.Printf("\tadditionalequipment(choices) : \"Weapons\" : \"");
			AppendFGDEscaped(entBuf, pszDefaultWpn);
			entBuf.Printf("\" =\n\t[\n");

			for (int w = 0; w < pType->vecAllowedWeapons.Count(); ++w)
			{
				const char* pszWpn = pType->vecAllowedWeapons[w].szValue;
				entBuf.Printf("\t\t\"");
				AppendFGDEscaped(entBuf, pszWpn);
				entBuf.Printf("\" : \"");
				AppendFGDEscaped(entBuf, GetWeaponDisplayName(pszWpn));
				entBuf.Printf("\"\n");
			}

			entBuf.Printf("\t]\n");
		}

		entBuf.Printf("]\n\n");
	}

	bool bOkEnt = WriteBufferToModFile(FGD_GENERATED_ENTITIES_PATH, entBuf.Base(), entBuf.TellPut());
	return bOkBase && bOkEnt;
}

//-----------------------------------------------------------------------------
// Filesystem Helpers
//-----------------------------------------------------------------------------
void CNPCModelpackSystem::EnsureModDirectory(const char* pszDirPath)
{
	if (g_pFullFileSystem && pszDirPath && pszDirPath[0])
	{
		g_pFullFileSystem->CreateDirHierarchy(pszDirPath, "MOD");
	}
}

bool CNPCModelpackSystem::WriteBufferToModFile(const char* pszRelativePath, const void* pData, int nBytes)
{
	if (!g_pFullFileSystem || !pszRelativePath || !pData || nBytes < 0)
		return false;

	FileHandle_t fh = g_pFullFileSystem->Open(pszRelativePath, "wb", "MOD");
	if (fh == FILESYSTEM_INVALID_HANDLE)
		return false;

	int nWritten = (nBytes > 0) ? g_pFullFileSystem->Write(pData, nBytes, fh) : 0;
	g_pFullFileSystem->Close(fh);
	return (nWritten == nBytes);
}

void CNPCModelpackSystem::SanitizeIdentifier(const char* pszInput, char* pszOut, int nOutLen) const
{
	if (!pszOut || nOutLen <= 0)
		return;
	pszOut[0] = '\0';
	if (!pszInput)
		return;

	int j = 0;
	for (int i = 0; pszInput[i] && j < nOutLen - 1; ++i)
	{
		unsigned char c = (unsigned char)pszInput[i];
		if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')
		{
			pszOut[j++] = (char)c;
		}
		else if (c >= 'A' && c <= 'Z')
		{
			pszOut[j++] = (char)(c - 'A' + 'a');
		}
		else if (c == ' ' || c == '-' || c == '.')
		{
			pszOut[j++] = '_';
		}
	}
	pszOut[j] = '\0';
}
