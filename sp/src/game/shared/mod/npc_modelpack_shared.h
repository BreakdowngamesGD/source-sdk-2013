//========= Copyright Mod Team, All rights reserved. ==========================//
//
// Purpose: Data-driven NPC Type & Modelpack registry, resolver, user settings,
//          and dual Hammer .fgd exporter for mod_ez2.
//
//=============================================================================//

#ifndef NPC_MODELPACK_SHARED_H
#define NPC_MODELPACK_SHARED_H
#ifdef _WIN32
#pragma once
#endif

#include "igamesystem.h"
#include "utlvector.h"

class KeyValues;

//-----------------------------------------------------------------------------
// Paths relative to the MOD search path (game/mod_ez2/)
//-----------------------------------------------------------------------------
#define NPC_TYPES_FILE_PATH				"scripts/npc_types.txt"
#define MODELPACKS_FILE_PATH			"scripts/modelpacks.txt"
#define MODELPACK_USER_SETTINGS_PATH	"cfg/modelpack_user_settings.txt"
#define FGD_GENERATED_BASE_PATH			"fgd/npc_types_generated_base.fgd"
#define FGD_GENERATED_ENTITIES_PATH		"fgd/npc_types_generated.fgd"

#define MODELPACK_MAX_NAME				64
#define MODELPACK_MAX_DISPLAY			96
#define MODELPACK_MAX_DESC				192
#define MODELPACK_MAX_PATH				260

//-----------------------------------------------------------------------------
// How an NPC Type is exposed in Hammer and spawned in-game
//-----------------------------------------------------------------------------
enum NPCTypeMode_t
{
	NPC_TYPE_MODE_KEYVALUE = 0, // Exposed via "npctype" choices on its base entity
	NPC_TYPE_MODE_ENTITY   = 1, // Standalone @NPCClass in FGD + runtime proxy factory
};

//-----------------------------------------------------------------------------
// Priority order for resolving final skin
//-----------------------------------------------------------------------------
enum ModelpackSkinSource_t
{
	SKIN_SOURCE_AUTO         = 0, // Hammer skin (if allowed) -> Enabled weapon rule -> Pack -> Type default
	SKIN_SOURCE_PACK_FIRST   = 1, // Pack / Type default skin -> Enabled weapon rule (ignores Hammer skin)
	SKIN_SOURCE_HAMMER_FIRST = 2, // Hammer skin always wins when explicitly set
	SKIN_SOURCE_WEAPON_FIRST = 3, // Enabled weapon rule wins first -> Hammer -> Pack -> Type default
};

//-----------------------------------------------------------------------------
// POD structs (safe inside CUtlVector without copy/move issues in VS2022/VPC)
//-----------------------------------------------------------------------------
struct FixedName64_t
{
	char szValue[MODELPACK_MAX_NAME];
};

struct WeaponSkinRule_t
{
	char szWeaponClass[256]; // Single classname, "*", or comma/space-separated weapon list
	int nSkin;
};

struct BodygroupSetting_t
{
	char szName[MODELPACK_MAX_NAME]; // Bodygroup name or numeric index string
	int nValue;
};

struct WeaponCatalogEntry_t
{
	char szClassname[MODELPACK_MAX_NAME];
	char szDisplayName[MODELPACK_MAX_DISPLAY];
};

struct ActivePackBinding_t
{
	char szTarget[MODELPACK_MAX_NAME]; // NPC classname or NPC Type id
	char szPackId[MODELPACK_MAX_NAME];
};

struct WeaponSkinToggle_t
{
	char szWeaponClass[256];
	bool bEnabled;
};

//-----------------------------------------------------------------------------
// Custom NPC Type Definition (scripts/npc_types.txt)
//-----------------------------------------------------------------------------
struct NPCTypeDef_t
{
	char szId[MODELPACK_MAX_NAME];
	char szBaseClass[MODELPACK_MAX_NAME];
	char szDisplayName[MODELPACK_MAX_DISPLAY];
	char szFGDCategory[MODELPACK_MAX_NAME];
	NPCTypeMode_t eMode;
	char szFGDBase[128];

	char szModel[MODELPACK_MAX_PATH];
	char szEfficientModel[MODELPACK_MAX_PATH];
	int nSkin; // -1 = inherit / do not force

	int nHealth; // <= 0 uses szHealthCvar or base entity default
	char szHealthCvar[MODELPACK_MAX_NAME];
	float flHealthMult;

	int nSpawnFlagsOr;
	char szFlags[128]; // Space/comma separated tags e.g. "elite"
	bool bRespectHammerSkin;

	char szDefaultWeapon[MODELPACK_MAX_NAME];

	CUtlVector<BodygroupSetting_t> vecBodygroups;
	CUtlVector<FixedName64_t> vecAllowedWeapons;
	CUtlVector<WeaponSkinRule_t> vecWeaponSkins;

	NPCTypeDef_t()
	{
		Reset();
	}

	void Reset()
	{
		szId[0] = '\0';
		szBaseClass[0] = '\0';
		szDisplayName[0] = '\0';
		Q_strncpy( szFGDCategory, "NPCs", sizeof( szFGDCategory ) );
		eMode = NPC_TYPE_MODE_KEYVALUE;
		szFGDBase[0] = '\0';
		szModel[0] = '\0';
		szEfficientModel[0] = '\0';
		nSkin = -1;
		nHealth = 0;
		szHealthCvar[0] = '\0';
		flHealthMult = 1.0f;
		nSpawnFlagsOr = 0;
		szFlags[0] = '\0';
		bRespectHammerSkin = true;
		szDefaultWeapon[0] = '\0';
		vecBodygroups.Purge();
		vecAllowedWeapons.Purge();
		vecWeaponSkins.Purge();
	}

	void CopyFrom( const NPCTypeDef_t &src )
	{
		Q_strncpy( szId, src.szId, sizeof( szId ) );
		Q_strncpy( szBaseClass, src.szBaseClass, sizeof( szBaseClass ) );
		Q_strncpy( szDisplayName, src.szDisplayName, sizeof( szDisplayName ) );
		Q_strncpy( szFGDCategory, src.szFGDCategory, sizeof( szFGDCategory ) );
		eMode = src.eMode;
		Q_strncpy( szFGDBase, src.szFGDBase, sizeof( szFGDBase ) );
		Q_strncpy( szModel, src.szModel, sizeof( szModel ) );
		Q_strncpy( szEfficientModel, src.szEfficientModel, sizeof( szEfficientModel ) );
		nSkin = src.nSkin;
		nHealth = src.nHealth;
		Q_strncpy( szHealthCvar, src.szHealthCvar, sizeof( szHealthCvar ) );
		flHealthMult = src.flHealthMult;
		nSpawnFlagsOr = src.nSpawnFlagsOr;
		Q_strncpy( szFlags, src.szFlags, sizeof( szFlags ) );
		bRespectHammerSkin = src.bRespectHammerSkin;
		Q_strncpy( szDefaultWeapon, src.szDefaultWeapon, sizeof( szDefaultWeapon ) );

		vecBodygroups.RemoveAll();
		for ( int i = 0; i < src.vecBodygroups.Count(); ++i )
		{
			vecBodygroups.AddToTail( src.vecBodygroups[i] );
		}

		vecAllowedWeapons.RemoveAll();
		for ( int i = 0; i < src.vecAllowedWeapons.Count(); ++i )
		{
			vecAllowedWeapons.AddToTail( src.vecAllowedWeapons[i] );
		}

		vecWeaponSkins.RemoveAll();
		for ( int i = 0; i < src.vecWeaponSkins.Count(); ++i )
		{
			vecWeaponSkins.AddToTail( src.vecWeaponSkins[i] );
		}
	}

	bool HasFlag( const char *pszFlag ) const;
	bool IsWeaponAllowed( const char *pszWeaponClass ) const;
	bool FindWeaponSkin( const char *pszWeaponClass, int &nOutSkin, const char **ppszMatchedRule = NULL ) const;
};

//-----------------------------------------------------------------------------
// Modelpack Entry & Pack Definition (scripts/modelpacks.txt)
//-----------------------------------------------------------------------------
struct ModelpackEntry_t
{
	char szTarget[MODELPACK_MAX_NAME]; // npc_* classname or NPC Type id
	char szModel[MODELPACK_MAX_PATH];
	char szEfficientModel[MODELPACK_MAX_PATH];
	int nSkin; // -1 = do not override
	CUtlVector<BodygroupSetting_t> vecBodygroups;
	CUtlVector<WeaponSkinRule_t> vecWeaponSkins;

	ModelpackEntry_t()
	{
		Reset();
	}

	void Reset()
	{
		szTarget[0] = '\0';
		szModel[0] = '\0';
		szEfficientModel[0] = '\0';
		nSkin = -1;
		vecBodygroups.Purge();
		vecWeaponSkins.Purge();
	}

	void CopyFrom( const ModelpackEntry_t &src )
	{
		Q_strncpy( szTarget, src.szTarget, sizeof( szTarget ) );
		Q_strncpy( szModel, src.szModel, sizeof( szModel ) );
		Q_strncpy( szEfficientModel, src.szEfficientModel, sizeof( szEfficientModel ) );
		nSkin = src.nSkin;

		vecBodygroups.RemoveAll();
		for ( int i = 0; i < src.vecBodygroups.Count(); ++i )
		{
			vecBodygroups.AddToTail( src.vecBodygroups[i] );
		}

		vecWeaponSkins.RemoveAll();
		for ( int i = 0; i < src.vecWeaponSkins.Count(); ++i )
		{
			vecWeaponSkins.AddToTail( src.vecWeaponSkins[i] );
		}
	}

	bool FindWeaponSkin( const char *pszWeaponClass, int &nOutSkin, const char **ppszMatchedRule = NULL ) const;
};

struct ModelpackDef_t
{
	char szId[MODELPACK_MAX_NAME];
	char szDisplayName[MODELPACK_MAX_DISPLAY];
	char szDescription[MODELPACK_MAX_DESC];
	char szAuthor[MODELPACK_MAX_NAME];
	CUtlVector<ModelpackEntry_t *> vecEntries;

	ModelpackDef_t()
	{
		szId[0] = '\0';
		szDisplayName[0] = '\0';
		szDescription[0] = '\0';
		szAuthor[0] = '\0';
	}

	~ModelpackDef_t()
	{
		vecEntries.PurgeAndDeleteElements();
	}

	const ModelpackEntry_t *FindEntry( const char *pszTarget ) const;
	ModelpackEntry_t *FindOrCreateEntry( const char *pszTarget );
};

//-----------------------------------------------------------------------------
// Registered / Discovered NPC Class Info
//-----------------------------------------------------------------------------
struct NPCClassRegistryItem_t
{
	char szClassname[MODELPACK_MAX_NAME];
	char szDisplayName[MODELPACK_MAX_DISPLAY];
	char szCategory[MODELPACK_MAX_NAME];
	char szDefaultModel[MODELPACK_MAX_PATH];
	bool bFromFactory;
};

//-----------------------------------------------------------------------------
// Resolved Runtime State for an NPC Instance
//-----------------------------------------------------------------------------
struct ResolvedNPCAppearance_t
{
	const NPCTypeDef_t *pType;
	const ModelpackDef_t *pPack;
	const ModelpackEntry_t *pPackEntry;
	char szModel[MODELPACK_MAX_PATH];
	int nSkin; // -1 = keep current / 0
	CUtlVector<BodygroupSetting_t> vecBodygroups;

	ResolvedNPCAppearance_t()
	{
		pType = NULL;
		pPack = NULL;
		pPackEntry = NULL;
		szModel[0] = '\0';
		nSkin = -1;
	}
};

//-----------------------------------------------------------------------------
// Shared Registry, Resolver & Dual FGD Exporter
//-----------------------------------------------------------------------------
class CNPCModelpackSystem : public CAutoGameSystem
{
public:
	CNPCModelpackSystem();
	virtual ~CNPCModelpackSystem();

	// CAutoGameSystem overrides
	virtual bool Init();
	virtual void Shutdown();
	virtual void LevelInitPreEntity();

	// Load / Save / Reload
	void EnsureLoaded();
	bool ReloadAll();
	bool ReloadUserSettings();

	bool SaveNPCTypes();
	bool SaveModelpacks();
	bool SaveUserSettings();

	// FGD Dual Exporter (writes fgd/npc_types_generated_base.fgd and fgd/npc_types_generated.fgd)
	bool ExportGeneratedFGDs();

	// Discovery (server entity factory or external registration)
	void RegisterKnownNPCClass( const char *pszClassname, const char *pszDisplayName = NULL, const char *pszCategory = NULL, const char *pszDefaultModel = NULL, bool bFromFactory = false );

	// Query NPC Classes
	int GetNPCClassCount() const { return m_vecNPCClasses.Count(); }
	const NPCClassRegistryItem_t *GetNPCClass( int iIndex ) const;
	const NPCClassRegistryItem_t *FindNPCClass( const char *pszClassname ) const;

	// Query & Mutate NPC Types
	int GetNPCTypeCount() const { return m_vecNPCTypes.Count(); }
	const NPCTypeDef_t *GetNPCType( int iIndex ) const;
	const NPCTypeDef_t *FindNPCType( const char *pszTypeId ) const;
	bool UpsertNPCType( const NPCTypeDef_t &typeDef );
	bool RemoveNPCType( const char *pszTypeId );

	// Query & Mutate Modelpacks
	int GetModelpackCount() const { return m_vecModelpacks.Count(); }
	const ModelpackDef_t *GetModelpack( int iIndex ) const;
	const ModelpackDef_t *FindModelpack( const char *pszPackId ) const;
	ModelpackDef_t *FindModelpackMutable( const char *pszPackId );
	bool UpsertModelpackMeta( const char *pszPackId, const char *pszDisplayName, const char *pszDescription, const char *pszAuthor );
	bool SetModelpackEntry( const char *pszPackId, const ModelpackEntry_t &entry );
	bool RemoveModelpack( const char *pszPackId );

	// User Settings: Pinned entries, Active Packs, Skin Source, Weapon-Skin toggles
	bool IsPinned( const char *pszTargetId ) const;
	void SetPinned( const char *pszTargetId, bool bPinned );
	const CUtlVector<FixedName64_t> &GetPinnedList() const { return m_vecPinned; }

	const char *GetActivePackId( const char *pszTargetId, const char *pszFallbackClass = NULL ) const;
	void SetActivePackId( const char *pszTargetId, const char *pszPackId );

	ModelpackSkinSource_t GetSkinSource() const { return m_eSkinSource; }
	void SetSkinSource( ModelpackSkinSource_t eSource );

	bool IsWeaponSkinEnabled( const char *pszWeaponClass ) const;
	bool IsWeaponSkinExplicitlyDisabled( const char *pszWeaponClass ) const;
	void SetWeaponSkinEnabled( const char *pszWeaponClass, bool bEnabled );
	const CUtlVector<WeaponSkinToggle_t> &GetWeaponSkinToggles() const { return m_vecWeaponSkinToggles; }

	// Weapon Catalog Helper (for dropdowns & FGD choices)
	void CollectKnownWeapons( CUtlVector<WeaponCatalogEntry_t> &outWeapons ) const;
	const char *GetWeaponDisplayName( const char *pszWeaponClass ) const;

	// Runtime Resolution API
	bool ResolveAppearance(
		const char *pszNPCType,
		const char *pszClassname,
		const char *pszEntityModel,
		bool bEfficient,
		const char *pszWeaponClass,
		int nHammerSkin,
		bool bHammerSkinSet,
		ResolvedNPCAppearance_t &outResult ) const;

	int ResolveSkinOnly(
		const char *pszNPCType,
		const char *pszClassname,
		const char *pszWeaponClass,
		int nHammerSkin,
		bool bHammerSkinSet ) const;

	int ResolveHealthOverride(
		const char *pszNPCType,
		const char *pszClassname,
		int nBaseHealth,
		bool bHammerHealthSet ) const;

	bool HasExplicitSkinRule(
		const char *pszNPCType,
		const char *pszClassname,
		const char *pszWeaponClass ) const;

private:
	void SeedBuiltinCatalogs();
	bool LoadNPCTypesFromFile();
	bool LoadModelpacksFromFile();
	bool LoadUserSettingsFromFile();

	void ParseNPCTypeKeyValues( KeyValues *pSub, NPCTypeDef_t *pOut );
	void WriteNPCTypeKeyValues( const NPCTypeDef_t *pType, KeyValues *pParent );
	void ParseModelpackEntryKeyValues( KeyValues *pSub, ModelpackEntry_t *pOut );
	void WriteModelpackEntryKeyValues( const ModelpackEntry_t *pEntry, KeyValues *pParent );

	bool WriteBufferToModFile( const char *pszRelativePath, const void *pData, int nBytes );
	void EnsureModDirectory( const char *pszDirPath );
	void SanitizeIdentifier( const char *pszInput, char *pszOut, int nOutLen ) const;

	bool m_bLoaded;
	bool m_bLoadAttempted;

	CUtlVector<NPCClassRegistryItem_t> m_vecNPCClasses;
	CUtlVector<NPCTypeDef_t *> m_vecNPCTypes;
	CUtlVector<ModelpackDef_t *> m_vecModelpacks;

	CUtlVector<FixedName64_t> m_vecPinned;
	CUtlVector<ActivePackBinding_t> m_vecActivePacks;
	ModelpackSkinSource_t m_eSkinSource;
	CUtlVector<WeaponSkinToggle_t> m_vecWeaponSkinToggles;
};

CNPCModelpackSystem *NPCModelpackSystem();

#endif // NPC_MODELPACK_SHARED_H
