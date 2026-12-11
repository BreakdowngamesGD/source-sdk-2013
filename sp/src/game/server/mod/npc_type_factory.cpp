//========= Copyright Mod Team, All rights reserved. ==========================//
//
// Purpose: Dynamic proxy IEntityFactory for standalone NPC Types defined in
//          scripts/npc_types.txt plus server live-apply & FGD export commands.
//
//=============================================================================//

#include "cbase.h"
#include "npc_type_factory.h"
#include "npc_modelpack_shared.h"
#include "ai_basenpc.h"
#include "entitylist.h"
#include "igamesystem.h"
#include "convar.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

//-----------------------------------------------------------------------------
// Proxy Entity Factory: spawns base C++ entity and binds m_iszNPCType immediately
//-----------------------------------------------------------------------------
class CNPCTypeProxyFactory : public IEntityFactory
{
public:
	CNPCTypeProxyFactory( const char *pszTypeId, const char *pszBaseClass )
	{
		Q_strncpy( m_szTypeId, pszTypeId ? pszTypeId : "", sizeof( m_szTypeId ) );
		Q_strncpy( m_szBaseClass, pszBaseClass ? pszBaseClass : "", sizeof( m_szBaseClass ) );
		m_bActive = true;
	}

	void UpdateBaseClass( const char *pszBaseClass, bool bActive )
	{
		if ( pszBaseClass && pszBaseClass[0] )
		{
			Q_strncpy( m_szBaseClass, pszBaseClass, sizeof( m_szBaseClass ) );
		}
		m_bActive = bActive;
	}

	const char *GetTypeId() const { return m_szTypeId; }
	bool IsActive() const { return m_bActive; }

	virtual IServerNetworkable *Create( const char *pClassName )
	{
		if ( !EntityFactoryDictionary() )
			return NULL;

		const NPCTypeDef_t *pType = NPCModelpackSystem()->FindNPCType( m_szTypeId );
		const char *pszBase = ( pType && pType->szBaseClass[0] ) ? pType->szBaseClass : m_szBaseClass;

		// Walk inheritance chain to root engine factory if nested
		int nMaxDepth = 8;
		IEntityFactory *pBaseFactory = NULL;
		while ( nMaxDepth-- > 0 && pszBase && pszBase[0] )
		{
			pBaseFactory = EntityFactoryDictionary()->FindFactory( pszBase );
			if ( pBaseFactory && pBaseFactory != this )
			{
				const NPCTypeDef_t *pNextType = NPCModelpackSystem()->FindNPCType( pszBase );
				if ( pNextType && pNextType->szBaseClass[0] && !FStrEq( pNextType->szBaseClass, pszBase ) )
				{
					pszBase = pNextType->szBaseClass;
					continue;
				}
				break;
			}
			break;
		}

		if ( !pBaseFactory )
		{
			Warning( "CNPCTypeProxyFactory: Base class factory '%s' not found for NPC Type '%s'.\n", pszBase, m_szTypeId );
			return NULL;
		}

		// Create underlying C++ NPC entity under the custom classname
		IServerNetworkable *pNet = pBaseFactory->Create( pClassName );
		if ( pNet )
		{
			CBaseEntity *pEnt = pNet->GetBaseEntity();
			if ( pEnt )
			{
				CAI_BaseNPC *pNPC = pEnt->MyNPCPointer();
				if ( pNPC )
				{
					if ( !pNPC->GetNPCTypeName() || !pNPC->GetNPCTypeName()[0] )
					{
						pNPC->SetNPCTypeName( m_szTypeId );
					}
				}
			}
		}

		return pNet;
	}

	virtual void Destroy( IServerNetworkable *pNetworkable )
	{
		if ( !pNetworkable )
			return;

		IEntityFactory *pBaseFactory = EntityFactoryDictionary() ? EntityFactoryDictionary()->FindFactory( m_szBaseClass ) : NULL;
		if ( pBaseFactory )
		{
			pBaseFactory->Destroy( pNetworkable );
			return;
		}

		CBaseEntity *pEnt = pNetworkable->GetBaseEntity();
		if ( pEnt )
		{
			UTIL_RemoveImmediate( pEnt );
		}
	}

	virtual size_t GetEntitySize()
	{
		IEntityFactory *pBaseFactory = EntityFactoryDictionary() ? EntityFactoryDictionary()->FindFactory( m_szBaseClass ) : NULL;
		if ( pBaseFactory )
			return pBaseFactory->GetEntitySize();

		return sizeof( CAI_BaseNPC );
	}

private:
	char m_szTypeId[MODELPACK_MAX_NAME];
	char m_szBaseClass[MODELPACK_MAX_NAME];
	bool m_bActive;
};

//-----------------------------------------------------------------------------
// Server GameSystem keeping EntityFactoryDictionary synchronized
//-----------------------------------------------------------------------------
class CNPCTypeServerSystem : public CAutoGameSystem
{
public:
	CNPCTypeServerSystem() : CAutoGameSystem( "CNPCTypeServerSystem" ) {}

	virtual bool Init()
	{
		SyncFactories();
		return true;
	}

	virtual void LevelInitPreEntity()
	{
		SyncFactories();
	}

	virtual void Shutdown()
	{
		// Note: Do not remove pointers from Engine EntityFactoryDictionary at shutdown;
		// free them only at DLL unload in destructor / engine teardown.
	}

	~CNPCTypeServerSystem()
	{
		m_vecProxies.PurgeAndDeleteElements();
	}

	void SyncFactories()
	{
		IEntityFactoryDictionary *pDict = EntityFactoryDictionary();
		if ( !pDict )
			return;

		NPCModelpackSystem()->EnsureLoaded();

		// Mark registered catalog entries that exist in server entity dictionary
		int nClassCount = NPCModelpackSystem()->GetNPCClassCount();
		for ( int i = 0; i < nClassCount; ++i )
		{
			const NPCClassRegistryItem_t *pItem = NPCModelpackSystem()->GetNPCClass( i );
			if ( pItem && pDict->FindFactory( pItem->szClassname ) != NULL )
			{
				NPCModelpackSystem()->RegisterKnownNPCClass( pItem->szClassname, NULL, NULL, NULL, true );
			}
		}

		// Mark existing proxies inactive before scanning active NPC types
		for ( int i = 0; i < m_vecProxies.Count(); ++i )
		{
			m_vecProxies[i]->UpdateBaseClass( NULL, false );
		}

		int nTypeCount = NPCModelpackSystem()->GetNPCTypeCount();
		for ( int i = 0; i < nTypeCount; ++i )
		{
			const NPCTypeDef_t *pType = NPCModelpackSystem()->GetNPCType( i );
			if ( !pType || pType->eMode != NPC_TYPE_MODE_ENTITY )
				continue;

			if ( !pType->szId[0] || !pType->szBaseClass[0] )
				continue;

			CNPCTypeProxyFactory *pExistingProxy = FindProxy( pType->szId );
			if ( pExistingProxy )
			{
				pExistingProxy->UpdateBaseClass( pType->szBaseClass, true );
				continue;
			}

			// Do not clobber a compiled native C++ entity class with the same name
			if ( pDict->FindFactory( pType->szId ) != NULL )
			{
				DevWarning( "NPCModelpack: Skipping proxy for '%s' (native C++ factory already registered).\n", pType->szId );
				continue;
			}

			if ( pDict->FindFactory( pType->szBaseClass ) == NULL )
			{
				DevWarning( "NPCModelpack: Base factory '%s' not found for NPC Type '%s'.\n", pType->szBaseClass, pType->szId );
				continue;
			}

			CNPCTypeProxyFactory *pProxy = new CNPCTypeProxyFactory( pType->szId, pType->szBaseClass );
			m_vecProxies.AddToTail( pProxy );
			pDict->InstallFactory( pProxy, pType->szId );
		}
	}

private:
	CNPCTypeProxyFactory *FindProxy( const char *pszTypeId ) const
	{
		for ( int i = 0; i < m_vecProxies.Count(); ++i )
		{
			if ( !Q_stricmp( m_vecProxies[i]->GetTypeId(), pszTypeId ) )
				return m_vecProxies[i];
		}
		return NULL;
	}

	CUtlVector<CNPCTypeProxyFactory *> m_vecProxies;
};

static CNPCTypeServerSystem g_NPCTypeServerSystem;

void NPCModelpack_SyncServerFactories()
{
	g_NPCTypeServerSystem.SyncFactories();
}

//-----------------------------------------------------------------------------
// Live-apply helper across spawned NPCs in current map
//-----------------------------------------------------------------------------
static void ApplyModelpacksToLiveNPCs()
{
	for ( CBaseEntity *pEnt = gEntList.FirstEnt(); pEnt != NULL; pEnt = gEntList.NextEnt( pEnt ) )
	{
		CAI_BaseNPC *pNPC = pEnt->MyNPCPointer();
		if ( pNPC && pNPC->IsAlive() )
		{
			pNPC->RefreshModelpackAppearance( true );
		}
	}
}

//-----------------------------------------------------------------------------
// Console Commands
//-----------------------------------------------------------------------------
CON_COMMAND( npc_modelpacks_reload, "Reloads scripts/npc_types.txt, scripts/modelpacks.txt, cfg/modelpack_user_settings.txt and syncs NPC factories." )
{
	NPCModelpackSystem()->ReloadAll();
	NPCModelpack_SyncServerFactories();
	ApplyModelpacksToLiveNPCs();
	Msg( "NPCModelpack: Reloaded %d NPC types and %d modelpacks.\n",
		NPCModelpackSystem()->GetNPCTypeCount(),
		NPCModelpackSystem()->GetModelpackCount() );
}

CON_COMMAND( npc_modelpacks_apply_live, "Re-applies active modelpacks and user skin settings to all living NPCs in the current map." )
{
	NPCModelpackSystem()->ReloadUserSettings();
	ApplyModelpacksToLiveNPCs();
	Msg( "NPCModelpack: Live-applied modelpacks and skin settings to active NPCs.\n" );
}

CON_COMMAND( npc_modelpacks_export_fgd, "Regenerates fgd/npc_types_generated_base.fgd and fgd/npc_types_generated.fgd from scripts/npc_types.txt." )
{
	NPCModelpackSystem()->EnsureLoaded();
	if ( NPCModelpackSystem()->ExportGeneratedFGDs() )
	{
		Msg( "NPCModelpack: Exported %s and %s (reload FGD in Hammer to see changes).\n",
			FGD_GENERATED_BASE_PATH,
			FGD_GENERATED_ENTITIES_PATH );
	}
	else
	{
		Warning( "NPCModelpack: Failed to export generated FGD files.\n" );
	}
}

CON_COMMAND( npc_type_list, "Lists all registered data-driven NPC Types from scripts/npc_types.txt." )
{
	NPCModelpackSystem()->EnsureLoaded();
	int nCount = NPCModelpackSystem()->GetNPCTypeCount();
	Msg( "Registered NPC Types (%d):\n", nCount );
	for ( int i = 0; i < nCount; ++i )
	{
		const NPCTypeDef_t *pType = NPCModelpackSystem()->GetNPCType( i );
		Msg( "  [%s] base=%s mode=%s health=%d cvar=%s mult=%.2f model=%s flags=%s\n",
			pType->szId,
			pType->szBaseClass,
			( pType->eMode == NPC_TYPE_MODE_ENTITY ) ? "entity" : "keyvalue",
			pType->nHealth,
			pType->szHealthCvar[0] ? pType->szHealthCvar : "-",
			pType->flHealthMult,
			pType->szModel[0] ? pType->szModel : "<base>",
			pType->szFlags[0] ? pType->szFlags : "-" );
	}
}

CON_COMMAND( npc_type_add, "Usage: npc_type_add <id> <baseclass> <entity|keyvalue> <model> [health] [flags]" )
{
	if ( args.ArgC() < 5 )
	{
		Msg( "Usage: npc_type_add <id> <baseclass> <entity|keyvalue> <model> [health] [flags]\n" );
		return;
	}

	NPCTypeDef_t def;
	Q_strncpy( def.szId, args[1], sizeof( def.szId ) );
	Q_strncpy( def.szDisplayName, args[1], sizeof( def.szDisplayName ) );
	Q_strncpy( def.szBaseClass, args[2], sizeof( def.szBaseClass ) );
	Q_strncpy( def.szFGDBase, args[2], sizeof( def.szFGDBase ) );
	def.eMode = !Q_stricmp( args[3], "entity" ) ? NPC_TYPE_MODE_ENTITY : NPC_TYPE_MODE_KEYVALUE;
	Q_strncpy( def.szModel, args[4], sizeof( def.szModel ) );

	if ( args.ArgC() >= 6 )
		def.nHealth = atoi( args[5] );
	if ( args.ArgC() >= 7 )
		Q_strncpy( def.szFlags, args[6], sizeof( def.szFlags ) );

	if ( NPCModelpackSystem()->UpsertNPCType( def ) )
	{
		NPCModelpack_SyncServerFactories();
		Msg( "NPCModelpack: Saved NPC Type '%s' and updated generated FGDs.\n", def.szId );
	}
	else
	{
		Warning( "NPCModelpack: Failed to add NPC Type '%s'.\n", args[1] );
	}
}
