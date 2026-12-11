//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Server-side Garry's Mod style Spawnmenu spawning, undo, cleanup,
//          eye-trace OBB placement, and dynamic entity catalog streaming
//          for Source SDK 2013 / Mapbase / Entropy : Zero 2.
//
//=============================================================================//

#include "cbase.h"
#include "spawnmenu_server.h"

#include "player.h"
#include "entitylist.h"
#include "ai_basenpc.h"
#include "props.h"
#include "filesystem.h"
#include "tier1/KeyValues.h"
#include "tier1/strtools.h"
#include "tier1/utlvector.h"
#include "usermessages.h"
#include "recipientfilter.h"
#include "vphysics_interface.h"
#include "mathlib/mathlib.h"
#include "datacache/imdlcache.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

ConVar gm_spawnmenu_allow_without_cheats( "gm_spawnmenu_allow_without_cheats", "0", FCVAR_REPLICATED | FCVAR_NOTIFY,
	"If 1, allows Spawnmenu spawning/cleanup commands even when sv_cheats is 0." );
ConVar gm_spawn_max_dist( "gm_spawn_max_dist", "4096", FCVAR_NONE,
	"Maximum eye-trace distance when spawning props, NPCs, or entities." );
ConVar gm_spawn_npc_fade_corpse( "gm_spawn_npc_fade_corpse", "1", FCVAR_NONE,
	"If 1, NPCs spawned via the Spawnmenu fade their corpses out automatically." );

extern ConVar *sv_cheats;

namespace
{
	enum ServerSpawnCategory_t
	{
		SV_SPAWN_PROP = 0,
		SV_SPAWN_WEAPON,
		SV_SPAWN_ENTITY,
		SV_SPAWN_NPC,
		SV_SPAWN_VEHICLE
	};

	struct SpawnedRecord_t
	{
		EHANDLE hEntity;
		ServerSpawnCategory_t eCategory;
		int nOwnerUserID;
	};

	struct DiscoveredCatalogEntry_t
	{
		ServerSpawnCategory_t eType;
		char szClassName[128];
		char szModelPath[MAX_PATH];
		char szCategory[128];
	};

	static CUtlVector< SpawnedRecord_t > g_SpawnHistory;

	static bool CanPlayerUseSpawnMenu( CBasePlayer *pPlayer, bool bRequireCheats )
	{
		if ( !pPlayer || !pPlayer->IsAlive() )
		{
			if ( bRequireCheats && pPlayer )
			{
				ClientPrint( pPlayer, HUD_PRINTTALK, "[SpawnMenu] You must be alive to spawn items.\n" );
			}
			return false;
		}

		if ( bRequireCheats && !gm_spawnmenu_allow_without_cheats.GetBool() )
		{
			bool bCheatsOn = ( sv_cheats && sv_cheats->GetBool() );
			if ( !bCheatsOn )
			{
				ClientPrint( pPlayer, HUD_PRINTTALK, "[SpawnMenu] Enable sv_cheats 1 to spawn items.\n" );
				return false;
			}
		}

		return true;
	}

	static void RecordSpawnedEntity( CBasePlayer *pPlayer, CBaseEntity *pEntity, ServerSpawnCategory_t eCategory )
	{
		if ( !pPlayer || !pEntity )
			return;

		// Prune stale invalid handles from head/middle occasionally to prevent unbounded growth
		for ( int i = g_SpawnHistory.Count() - 1; i >= 0; --i )
		{
			if ( g_SpawnHistory[i].hEntity.Get() == NULL )
			{
				g_SpawnHistory.Remove( i );
			}
		}

		SpawnedRecord_t rec;
		rec.hEntity = pEntity;
		rec.eCategory = eCategory;
		rec.nOwnerUserID = pPlayer->GetUserID();
		g_SpawnHistory.AddToTail( rec );
	}

	static bool PerformPlayerEyeTrace( CBasePlayer *pPlayer, trace_t &tr )
	{
		Vector vecEye = pPlayer->EyePosition();
		Vector vecForward;
		pPlayer->EyeVectors( &vecForward );

		float flMaxDist = clamp( gm_spawn_max_dist.GetFloat(), 64.0f, 16384.0f );
		Vector vecEnd = vecEye + vecForward * flMaxDist;

		UTIL_TraceLine( vecEye, vecEnd, MASK_SOLID, pPlayer, COLLISION_GROUP_NONE, &tr );
		return ( tr.fraction < 1.0f || tr.DidHit() );
	}

	// Computes an exact flush origin so the entity's rotated OBB rests cleanly on tr.endpos along tr.plane.normal.
	static void PlaceEntityFlushWithSurface( CBaseEntity *pEntity, const trace_t &tr, const QAngle &angSpawn, float flExtraPad )
	{
		if ( !pEntity )
			return;

		pEntity->SetAbsAngles( angSpawn );
		pEntity->SetAbsOrigin( tr.endpos );

		Vector vecMins = pEntity->CollisionProp()->OBBMins();
		Vector vecMaxs = pEntity->CollisionProp()->OBBMaxs();

		if ( vecMins.IsZero() && vecMaxs.IsZero() )
		{
			pEntity->Teleport( &tr.endpos, &angSpawn, NULL );
			return;
		}

		const matrix3x4_t &xform = pEntity->EntityToWorldTransform();
		Vector vecNormal = tr.plane.normal;
		if ( vecNormal.LengthSqr() < 0.01f )
		{
			vecNormal.Init( 0.0f, 0.0f, 1.0f );
		}

		float flMinProj = FLT_MAX;
		for ( int ix = 0; ix < 2; ++ix )
		{
			for ( int iy = 0; iy < 2; ++iy )
			{
				for ( int iz = 0; iz < 2; ++iz )
				{
					Vector vecLocalCorner(
						ix ? vecMaxs.x : vecMins.x,
						iy ? vecMaxs.y : vecMins.y,
						iz ? vecMaxs.z : vecMins.z );

					Vector vecWorldCorner;
					VectorTransform( vecLocalCorner, xform, vecWorldCorner );

					Vector vecOffset = vecWorldCorner - tr.endpos;
					float flProj = DotProduct( vecOffset, vecNormal );
					if ( flProj < flMinProj )
					{
						flMinProj = flProj;
					}
				}
			}
		}

		Vector vecFinalPos = tr.endpos;
		if ( flMinProj < FLT_MAX )
		{
			vecFinalPos += vecNormal * ( -flMinProj + flExtraPad );
		}

		pEntity->Teleport( &vecFinalPos, &angSpawn, &vec3_origin );
	}

	static float ComputeFacingYaw( CBasePlayer *pPlayer, const Vector &vecHitPos )
	{
		Vector vecToPlayer = pPlayer->GetAbsOrigin() - vecHitPos;
		vecToPlayer.z = 0.0f;
		if ( vecToPlayer.LengthSqr() < 1.0f )
		{
			return pPlayer->EyeAngles().y + 180.0f;
		}
		return UTIL_VecToYaw( vecToPlayer );
	}

	static bool IsValidSafeModelPath( const char *pszModel )
	{
		if ( !pszModel || !pszModel[0] )
			return false;
		if ( strstr( pszModel, ".." ) != NULL )
			return false;
		if ( !Q_stristr( pszModel, ".mdl" ) )
			return false;

		return filesystem && filesystem->FileExists( pszModel, "GAME" );
	}

	static void HandleSpawnProp( CBasePlayer *pPlayer, const CCommand &args )
	{
		if ( !CanPlayerUseSpawnMenu( pPlayer, true ) || args.ArgC() < 2 )
			return;

		char szModel[MAX_PATH];
		V_strncpy( szModel, args[1], sizeof( szModel ) );
		V_FixSlashes( szModel, '/' );

		if ( !IsValidSafeModelPath( szModel ) )
		{
			ClientPrint( pPlayer, HUD_PRINTCONSOLE, "[SpawnMenu] Invalid or missing model.\n" );
			return;
		}

		trace_t tr;
		PerformPlayerEyeTrace( pPlayer, tr );
		if ( tr.fraction >= 1.0f )
		{
			// Mid-air fallback 128 units in front of player
			Vector vecForward;
			pPlayer->EyeVectors( &vecForward );
			tr.endpos = pPlayer->EyePosition() + vecForward * 128.0f;
			tr.plane.normal.Init( 0.0f, 0.0f, 1.0f );
		}

		MDLCACHE_CRITICAL_SECTION();
		CBaseEntity::PrecacheModel( szModel );

		// Try prop_physics_override first so arbitrary static/ragdoll/dynamic models also simulate physics cleanly
		CBaseEntity *pProp = CreateEntityByName( "prop_physics_override" );
		if ( !pProp )
			return;

		pProp->SetModelName( AllocPooledString( szModel ) );
		pProp->KeyValue( "model", szModel );
		pProp->KeyValue( "spawnflags", "0" );

		QAngle angSpawn( 0.0f, ComputeFacingYaw( pPlayer, tr.endpos ), 0.0f );
		pProp->SetAbsOrigin( tr.endpos );
		pProp->SetAbsAngles( angSpawn );

		DispatchSpawn( pProp );
		pProp->Activate();

		// Fallback if model has no collision mesh or failed VPhysics init as prop_physics_override
		if ( pProp->VPhysicsGetObject() == NULL )
		{
			UTIL_RemoveImmediate( pProp );

			pProp = CreateEntityByName( "prop_dynamic_override" );
			if ( !pProp )
				return;

			pProp->SetModelName( AllocPooledString( szModel ) );
			pProp->KeyValue( "model", szModel );
			pProp->KeyValue( "solid", "6" );
			pProp->SetAbsOrigin( tr.endpos );
			pProp->SetAbsAngles( angSpawn );
			DispatchSpawn( pProp );
			pProp->Activate();
		}

		PlaceEntityFlushWithSurface( pProp, tr, angSpawn, 0.5f );
		RecordSpawnedEntity( pPlayer, pProp, SV_SPAWN_PROP );
	}

	static void HandleSpawnNPC( CBasePlayer *pPlayer, const CCommand &args )
	{
		if ( !CanPlayerUseSpawnMenu( pPlayer, true ) || args.ArgC() < 2 )
			return;

		const char *pszClass = args[1];
		if ( !pszClass || !pszClass[0] )
			return;

		const char *pszWeaponOverride = ( args.ArgC() >= 3 ) ? args[2] : "";

		trace_t tr;
		PerformPlayerEyeTrace( pPlayer, tr );
		if ( tr.fraction >= 1.0f )
		{
			ClientPrint( pPlayer, HUD_PRINTTALK, "[SpawnMenu] Aim at a surface to spawn an NPC.\n" );
			return;
		}

		MDLCACHE_CRITICAL_SECTION();
		UTIL_PrecacheOther( pszClass );

		if ( pszWeaponOverride[0] && Q_stricmp( pszWeaponOverride, "none" ) != 0 && Q_stricmp( pszWeaponOverride, "0" ) != 0 )
		{
			UTIL_PrecacheOther( pszWeaponOverride );
		}

		CBaseEntity *pEntity = CreateEntityByName( pszClass );
		if ( !pEntity )
		{
			ClientPrint( pPlayer, HUD_PRINTCONSOLE, "[SpawnMenu] Unknown NPC class.\n" );
			return;
		}

		// Apply EZ2/Mapbase/HL2 equipment KeyValues prior to DispatchSpawn
		if ( pszWeaponOverride[0] )
		{
			if ( Q_stricmp( pszWeaponOverride, "none" ) == 0 )
				pEntity->KeyValue( "additionalequipment", "0" );
			else
				pEntity->KeyValue( "additionalequipment", pszWeaponOverride );
		}

		if ( gm_spawn_npc_fade_corpse.GetBool() )
		{
			pEntity->AddSpawnFlags( SF_NPC_FADE_CORPSE );
		}

		QAngle angSpawn( 0.0f, ComputeFacingYaw( pPlayer, tr.endpos ), 0.0f );
		pEntity->SetAbsAngles( angSpawn );
		pEntity->SetAbsOrigin( tr.endpos + tr.plane.normal * 8.0f );

		DispatchSpawn( pEntity );
		pEntity->Activate();

		// Ensure NPC OBB clears floor/wall geometry cleanly, then settle onto ground if walkable
		PlaceEntityFlushWithSurface( pEntity, tr, angSpawn, 2.0f );
		if ( tr.plane.normal.z > 0.7f )
		{
			UTIL_DropToFloor( pEntity, MASK_NPCSOLID );
		}

		RecordSpawnedEntity( pPlayer, pEntity, SV_SPAWN_NPC );
	}

	static void HandleSpawnSent( CBasePlayer *pPlayer, const CCommand &args )
	{
		if ( !CanPlayerUseSpawnMenu( pPlayer, true ) || args.ArgC() < 2 )
			return;

		const char *pszClass = args[1];
		const char *pszOptionalModel = ( args.ArgC() >= 3 ) ? args[2] : "";
		if ( !pszClass || !pszClass[0] )
			return;

		trace_t tr;
		PerformPlayerEyeTrace( pPlayer, tr );
		if ( tr.fraction >= 1.0f )
		{
			Vector vecForward;
			pPlayer->EyeVectors( &vecForward );
			tr.endpos = pPlayer->EyePosition() + vecForward * 128.0f;
			tr.plane.normal.Init( 0.0f, 0.0f, 1.0f );
		}

		MDLCACHE_CRITICAL_SECTION();
		UTIL_PrecacheOther( pszClass );

		CBaseEntity *pEntity = CreateEntityByName( pszClass );
		if ( !pEntity )
		{
			ClientPrint( pPlayer, HUD_PRINTCONSOLE, "[SpawnMenu] Unknown entity class.\n" );
			return;
		}

		if ( pszOptionalModel[0] && IsValidSafeModelPath( pszOptionalModel ) )
		{
			CBaseEntity::PrecacheModel( pszOptionalModel );
			pEntity->KeyValue( "model", pszOptionalModel );
		}

		QAngle angSpawn( 0.0f, ComputeFacingYaw( pPlayer, tr.endpos ), 0.0f );
		pEntity->SetAbsAngles( angSpawn );
		pEntity->SetAbsOrigin( tr.endpos );

		DispatchSpawn( pEntity );
		pEntity->Activate();

		PlaceEntityFlushWithSurface( pEntity, tr, angSpawn, 2.0f );
		RecordSpawnedEntity( pPlayer, pEntity, SV_SPAWN_ENTITY );
	}

	static void HandleGiveWeapon( CBasePlayer *pPlayer, const CCommand &args )
	{
		if ( !CanPlayerUseSpawnMenu( pPlayer, true ) || args.ArgC() < 2 )
			return;

		const char *pszWeapon = args[1];
		if ( !pszWeapon || !pszWeapon[0] )
			return;

		MDLCACHE_CRITICAL_SECTION();
		UTIL_PrecacheOther( pszWeapon );

		CBaseCombatWeapon *pExisting = pPlayer->Weapon_OwnsThisType( pszWeapon );
		if ( pExisting )
		{
			pPlayer->Weapon_Switch( pExisting );
			return;
		}

		CBaseEntity *pGiven = pPlayer->GiveNamedItem( pszWeapon );
		if ( pGiven )
		{
			CBaseCombatWeapon *pWep = dynamic_cast< CBaseCombatWeapon * >( pGiven );
			if ( pWep )
			{
				pPlayer->Weapon_Switch( pWep );
			}
		}
	}

	static void HandleSpawnVehicle( CBasePlayer *pPlayer, const CCommand &args )
	{
		if ( !CanPlayerUseSpawnMenu( pPlayer, true ) || args.ArgC() < 2 )
			return;

		const char *pszClass = args[1];
		const char *pszModel = ( args.ArgC() >= 3 ) ? args[2] : "";
		const char *pszScript = ( args.ArgC() >= 4 ) ? args[3] : "";
		if ( !pszClass || !pszClass[0] )
			return;

		trace_t tr;
		PerformPlayerEyeTrace( pPlayer, tr );
		if ( tr.fraction >= 1.0f )
		{
			ClientPrint( pPlayer, HUD_PRINTTALK, "[SpawnMenu] Aim at ground to spawn a vehicle.\n" );
			return;
		}

		MDLCACHE_CRITICAL_SECTION();
		UTIL_PrecacheOther( pszClass );

		CBaseEntity *pVehicle = CreateEntityByName( pszClass );
		if ( !pVehicle )
		{
			ClientPrint( pPlayer, HUD_PRINTCONSOLE, "[SpawnMenu] Unknown vehicle class.\n" );
			return;
		}

		if ( pszScript[0] )
		{
			pVehicle->KeyValue( "vehiclescript", pszScript );
		}
		else if ( Q_stricmp( pszClass, "prop_vehicle_airboat" ) == 0 )
		{
			pVehicle->KeyValue( "vehiclescript", "scripts/vehicles/airboat.txt" );
		}
		else if ( Q_stricmp( pszClass, "prop_vehicle_jeep" ) == 0 )
		{
			pVehicle->KeyValue( "vehiclescript", "scripts/vehicles/jeep_test.txt" );
		}
		else if ( Q_stricmp( pszClass, "prop_vehicle_drivable_apc" ) == 0 )
		{
			pVehicle->KeyValue( "vehiclescript", "scripts/vehicles/apc.txt" );
		}

		if ( pszModel[0] && IsValidSafeModelPath( pszModel ) )
		{
			CBaseEntity::PrecacheModel( pszModel );
			pVehicle->KeyValue( "model", pszModel );
		}
		else if ( Q_stricmp( pszClass, "prop_vehicle_airboat" ) == 0 )
		{
			pVehicle->KeyValue( "model", "models/airboat.mdl" );
		}
		else if ( Q_stricmp( pszClass, "prop_vehicle_jeep" ) == 0 )
		{
			pVehicle->KeyValue( "model", "models/buggy.mdl" );
		}
		else if ( Q_stricmp( pszClass, "prop_vehicle_drivable_apc" ) == 0 )
		{
			pVehicle->KeyValue( "model", "models/combine_apc.mdl" );
		}

		pVehicle->KeyValue( "EnableGun", "1" );

		QAngle angSpawn( 0.0f, ComputeFacingYaw( pPlayer, tr.endpos ), 0.0f );
		pVehicle->SetAbsAngles( angSpawn );
		pVehicle->SetAbsOrigin( tr.endpos + tr.plane.normal * 16.0f );

		DispatchSpawn( pVehicle );
		pVehicle->Activate();

		PlaceEntityFlushWithSurface( pVehicle, tr, angSpawn, 4.0f );
		RecordSpawnedEntity( pPlayer, pVehicle, SV_SPAWN_VEHICLE );
	}

	static void HandleUndo( CBasePlayer *pPlayer )
	{
		if ( !CanPlayerUseSpawnMenu( pPlayer, true ) )
			return;

		int nUserID = pPlayer->GetUserID();
		for ( int i = g_SpawnHistory.Count() - 1; i >= 0; --i )
		{
			if ( g_SpawnHistory[i].nOwnerUserID != nUserID )
				continue;

			CBaseEntity *pEnt = g_SpawnHistory[i].hEntity.Get();
			g_SpawnHistory.Remove( i );

			if ( pEnt )
			{
				UTIL_Remove( pEnt );
				ClientPrint( pPlayer, HUD_PRINTCONSOLE, "[SpawnMenu] Undid last spawn.\n" );
				return;
			}
		}
	}

	static void HandleCleanup( CBasePlayer *pPlayer, const CCommand &args )
	{
		if ( !CanPlayerUseSpawnMenu( pPlayer, true ) )
			return;

		const char *pszMode = ( args.ArgC() >= 2 ) ? args[1] : "all";
		bool bAll = ( Q_stricmp( pszMode, "all" ) == 0 );
		bool bProps = bAll || ( Q_stricmp( pszMode, "props" ) == 0 );
		bool bNPCs = bAll || ( Q_stricmp( pszMode, "npcs" ) == 0 );
		bool bEnts = bAll || ( Q_stricmp( pszMode, "entities" ) == 0 );
		bool bVehicles = bAll || ( Q_stricmp( pszMode, "vehicles" ) == 0 );

		int nRemoved = 0;
		for ( int i = g_SpawnHistory.Count() - 1; i >= 0; --i )
		{
			ServerSpawnCategory_t cat = g_SpawnHistory[i].eCategory;
			bool bMatch =
				( cat == SV_SPAWN_PROP && bProps ) ||
				( cat == SV_SPAWN_NPC && bNPCs ) ||
				( cat == SV_SPAWN_ENTITY && bEnts ) ||
				( cat == SV_SPAWN_VEHICLE && bVehicles );

			if ( !bMatch )
				continue;

			CBaseEntity *pEnt = g_SpawnHistory[i].hEntity.Get();
			g_SpawnHistory.Remove( i );
			if ( pEnt )
			{
				UTIL_Remove( pEnt );
				++nRemoved;
			}
		}

		char szMsg[128];
		Q_snprintf( szMsg, sizeof( szMsg ), "[SpawnMenu] Cleaned up %d spawned object(s).\n", nRemoved );
		ClientPrint( pPlayer, HUD_PRINTCONSOLE, szMsg );
	}

	//-------------------------------------------------------------------------
	// Dynamic Entity Class Classifier & Factory Scanner
	//-------------------------------------------------------------------------
	static bool IsExcludedInternalClass( const char *pszClass )
	{
		if ( !pszClass || !pszClass[0] )
			return true;

		static const char *s_ExcludedExact[] = {
			"worldspawn", "player", "viewmodel", "predicted_viewmodel", "soundent",
			"ai_network", "bodyque", "env_soundscape", "player_manager",
			"hl2_gamerules", "scene_manager", "instanced_scripted_scene",
			"npc_enemyfinder", "npc_bullseye", "npc_heli_avoidsphere",
			"npc_vehicledriver", "npc_apcdriver", "npc_maker", "npc_template_maker",
			"npc_furniture", "npc_puppet"
		};

		for ( int i = 0; i < ARRAYSIZE( s_ExcludedExact ); ++i )
		{
			if ( Q_stricmp( pszClass, s_ExcludedExact[i] ) == 0 )
				return true;
		}

		// Exclude brush/logic/internal map entities not meant for direct sandbox placement
		if ( Q_strnicmp( pszClass, "func_", 5 ) == 0 ||
		     Q_strnicmp( pszClass, "trigger_", 8 ) == 0 ||
		     Q_strnicmp( pszClass, "info_", 5 ) == 0 ||
		     Q_strnicmp( pszClass, "logic_", 6 ) == 0 ||
		     Q_strnicmp( pszClass, "math_", 5 ) == 0 ||
		     Q_strnicmp( pszClass, "filter_", 7 ) == 0 ||
		     Q_strnicmp( pszClass, "path_", 5 ) == 0 ||
		     Q_strnicmp( pszClass, "scripted_", 9 ) == 0 ||
		     Q_strnicmp( pszClass, "ai_", 3 ) == 0 ||
		     Q_strnicmp( pszClass, "momentary_", 10 ) == 0 )
		{
			return true;
		}

		return false;
	}

	static const char *ClassifyNpcCategory( const char *pszClass )
	{
		if ( Q_stristr( pszClass, "combine" ) || Q_stristr( pszClass, "metropolice" ) ||
		     Q_stristr( pszClass, "clonecop" ) || Q_stristr( pszClass, "assassin" ) ||
		     Q_stristr( pszClass, "hunter" ) || Q_stristr( pszClass, "strider" ) ||
		     Q_stristr( pszClass, "manhack" ) || Q_stristr( pszClass, "rollermine" ) ||
		     Q_stristr( pszClass, "stalker" ) || Q_stristr( pszClass, "turret" ) ||
		     Q_stristr( pszClass, "scanner" ) || Q_stristr( pszClass, "gunship" ) ||
		     Q_stristr( pszClass, "dropship" ) || Q_stristr( pszClass, "helicopter" ) ||
		     Q_stristr( pszClass, "soldat" ) || Q_stristr( pszClass, "wilson" ) ||
		     Q_stristr( pszClass, "arbeit" ) || Q_stristr( pszClass, "cremator" ) )
		{
			return "Discovered C++ NPCs/Combine & EZ2";
		}

		if ( Q_stristr( pszClass, "bullsquid" ) || Q_stristr( pszClass, "headcrab" ) ||
		     Q_stristr( pszClass, "zombie" ) || Q_stristr( pszClass, "zombine" ) ||
		     Q_stristr( pszClass, "antlion" ) || Q_stristr( pszClass, "vortigaunt" ) ||
		     Q_stristr( pszClass, "barnacle" ) || Q_stristr( pszClass, "crabsynth" ) ||
		     Q_stristr( pszClass, "houndeye" ) || Q_stristr( pszClass, "ichthyosaur" ) ||
		     Q_stristr( pszClass, "fastzombie" ) || Q_stristr( pszClass, "poisonzombie" ) ||
		     Q_stristr( pszClass, "husk" ) || Q_stristr( pszClass, "beast" ) ||
		     Q_stristr( pszClass, "flora" ) || Q_stristr( pszClass, "egg" ) ||
		     Q_stristr( pszClass, "pitdrone" ) || Q_stristr( pszClass, "gonome" ) )
		{
			return "Discovered C++ NPCs/Xen & Creatures";
		}

		if ( Q_stristr( pszClass, "citizen" ) || Q_stristr( pszClass, "alyx" ) ||
		     Q_stristr( pszClass, "barney" ) || Q_stristr( pszClass, "monk" ) ||
		     Q_stristr( pszClass, "dog" ) || Q_stristr( pszClass, "kleiner" ) ||
		     Q_stristr( pszClass, "eli" ) || Q_stristr( pszClass, "mossman" ) ||
		     Q_stristr( pszClass, "breen" ) || Q_stristr( pszClass, "gman" ) ||
		     Q_stristr( pszClass, "magnusson" ) )
		{
			return "Discovered C++ NPCs/Characters & Rebels";
		}

		return "Discovered C++ NPCs/Custom & Other";
	}

	static void InferFallbackModelForClass( const char *pszClass, char *pszModelOut, int nOutSize )
	{
		pszModelOut[0] = '\0';

		// Lightweight heuristic only for icon preview if no script/spawnlist explicitly mapped a model
		if ( Q_stricmp( pszClass, "npc_metropolice" ) == 0 )				V_strncpy( pszModelOut, "models/police.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "npc_combine_s" ) == 0 )				V_strncpy( pszModelOut, "models/combine_soldier.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "npc_clonecop" ) == 0 )				V_strncpy( pszModelOut, "models/clonecop.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "npc_hunter" ) == 0 )				V_strncpy( pszModelOut, "models/hunter.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "npc_strider" ) == 0 )				V_strncpy( pszModelOut, "models/combine_strider.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "npc_manhack" ) == 0 )				V_strncpy( pszModelOut, "models/manhack.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "npc_rollermine" ) == 0 )			V_strncpy( pszModelOut, "models/roller.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "npc_cscanner" ) == 0 )				V_strncpy( pszModelOut, "models/combine_scanner.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "npc_clawscanner" ) == 0 )			V_strncpy( pszModelOut, "models/shield_scanner.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "npc_turret_floor" ) == 0 )			V_strncpy( pszModelOut, "models/combine_turrets/floor_turret.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "npc_citizen" ) == 0 )				V_strncpy( pszModelOut, "models/humans/group03/male_07.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "npc_zombie" ) == 0 )				V_strncpy( pszModelOut, "models/zombie/classic.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "npc_fastzombie" ) == 0 )			V_strncpy( pszModelOut, "models/zombie/fast.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "npc_poisonzombie" ) == 0 )			V_strncpy( pszModelOut, "models/zombie/poison.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "npc_zombine" ) == 0 )				V_strncpy( pszModelOut, "models/zombie/zombie_soldier.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "npc_headcrab" ) == 0 )				V_strncpy( pszModelOut, "models/headcrabclassic.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "npc_headcrab_fast" ) == 0 )			V_strncpy( pszModelOut, "models/headcrab.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "npc_headcrab_black" ) == 0 )		V_strncpy( pszModelOut, "models/headcrabblack.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "npc_antlion" ) == 0 )				V_strncpy( pszModelOut, "models/antlion.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "npc_antlionguard" ) == 0 )			V_strncpy( pszModelOut, "models/antlion_guard.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "npc_vortigaunt" ) == 0 )			V_strncpy( pszModelOut, "models/vortigaunt.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "npc_bullsquid" ) == 0 )				V_strncpy( pszModelOut, "models/bullsquid.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "npc_assassin" ) == 0 )				V_strncpy( pszModelOut, "models/fassassin.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "npc_crabsynth" ) == 0 )				V_strncpy( pszModelOut, "models/crabsynth.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "item_healthkit" ) == 0 )			V_strncpy( pszModelOut, "models/items/healthkit.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "item_healthvial" ) == 0 )			V_strncpy( pszModelOut, "models/healthvial.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "item_battery" ) == 0 )				V_strncpy( pszModelOut, "models/items/battery.mdl", nOutSize );
		else if ( Q_stricmp( pszClass, "combine_mine" ) == 0 )				V_strncpy( pszModelOut, "models/props_combine/combine_mine01.mdl", nOutSize );

		// Strip invalid fallback if this EZ2/mod build doesn't ship that specific model
		if ( pszModelOut[0] && ( !filesystem || !filesystem->FileExists( pszModelOut, "GAME" ) ) )
		{
			pszModelOut[0] = '\0';
		}
	}

	static void AddCatalogEntryUnique( CUtlVector< DiscoveredCatalogEntry_t > &outList,
		ServerSpawnCategory_t eType, const char *pszClass, const char *pszModel, const char *pszCategory )
	{
		if ( !pszClass || !pszClass[0] )
			return;

		for ( int i = 0; i < outList.Count(); ++i )
		{
			if ( Q_stricmp( outList[i].szClassName, pszClass ) == 0 )
				return;
		}

		DiscoveredCatalogEntry_t entry;
		entry.eType = eType;
		V_strncpy( entry.szClassName, pszClass, sizeof( entry.szClassName ) );

		if ( pszModel && pszModel[0] )
			V_strncpy( entry.szModelPath, pszModel, sizeof( entry.szModelPath ) );
		else
			InferFallbackModelForClass( pszClass, entry.szModelPath, sizeof( entry.szModelPath ) );

		V_strncpy( entry.szCategory, pszCategory ? pszCategory : "Discovered C++ Classes", sizeof( entry.szCategory ) );
		outList.AddToTail( entry );
	}

	static bool TryClassifyFactoryClass( const char *pszClass, ServerSpawnCategory_t &eTypeOut, const char *&pszCategoryOut )
	{
		if ( IsExcludedInternalClass( pszClass ) )
			return false;

		if ( Q_strnicmp( pszClass, "npc_", 4 ) == 0 )
		{
			eTypeOut = SV_SPAWN_NPC;
			pszCategoryOut = ClassifyNpcCategory( pszClass );
			return true;
		}

		if ( Q_strnicmp( pszClass, "weapon_", 7 ) == 0 )
		{
			eTypeOut = SV_SPAWN_WEAPON;
			pszCategoryOut = "Discovered C++ Weapons";
			return true;
		}

		if ( Q_strnicmp( pszClass, "prop_vehicle_", 13 ) == 0 ||
		     Q_strnicmp( pszClass, "rvb_", 4 ) == 0 )
		{
			eTypeOut = SV_SPAWN_VEHICLE;
			pszCategoryOut = "Discovered C++ Vehicles";
			return true;
		}

		if ( Q_strnicmp( pszClass, "item_", 5 ) == 0 ||
		     Q_strnicmp( pszClass, "ammo_", 5 ) == 0 ||
		     Q_strnicmp( pszClass, "grenade_", 8 ) == 0 ||
		     Q_strnicmp( pszClass, "ent_", 4 ) == 0 ||
		     Q_stricmp( pszClass, "combine_mine" ) == 0 ||
		     Q_stricmp( pszClass, "prop_thumper" ) == 0 ||
		     Q_stricmp( pszClass, "prop_emplacement" ) == 0 ||
		     Q_stricmp( pszClass, "prop_combine_ball" ) == 0 ||
		     Q_stricmp( pszClass, "env_headcrabcanister" ) == 0 )
		{
			eTypeOut = SV_SPAWN_ENTITY;
			pszCategoryOut = "Discovered C++ Entities";
			return true;
		}

		return false;
	}

	static void BuildDynamicServerCatalog( CUtlVector< DiscoveredCatalogEntry_t > &outList )
	{
		outList.Purge();

#ifdef SPAWNMENU_HAS_FACTORY_ITERATOR
		// 1. Full zero-config reflection over every LINK_ENTITY_TO_CLASS C++ entity in server_ez2
		IEntityFactoryDictionary *pDict = EntityFactoryDictionary();
		if ( pDict )
		{
			for ( unsigned short it = pDict->FirstFactory(); it != pDict->InvalidFactory(); it = pDict->NextFactory( it ) )
			{
				const char *pszClass = pDict->GetFactoryName( it );
				ServerSpawnCategory_t eType;
				const char *pszCategory = NULL;
				if ( TryClassifyFactoryClass( pszClass, eType, pszCategory ) )
				{
					AddCatalogEntryUnique( outList, eType, pszClass, "", pszCategory );
				}
			}
		}
#endif

		// 2. Also verify scripts/weapon_*.txt against live EntityFactoryDictionary so weapon scripts without factory symbols aren't orphaned
		if ( filesystem )
		{
			FileFindHandle_t hFind = FILESYSTEM_INVALID_FIND_HANDLE;
			const char *pszFile = filesystem->FindFirstEx( "scripts/weapon_*.txt", "GAME", &hFind );
			while ( pszFile )
			{
				if ( !filesystem->FindIsDirectory( hFind ) )
				{
					char szClass[128];
					V_strncpy( szClass, pszFile, sizeof( szClass ) );
					V_StripExtension( szClass, szClass, sizeof( szClass ) );

					if ( EntityFactoryDictionary() && EntityFactoryDictionary()->FindFactory( szClass ) != NULL )
					{
						char szPath[MAX_PATH];
						Q_snprintf( szPath, sizeof( szPath ), "scripts/%s", pszFile );
						KeyValuesAD pKV( "WeaponData" );
						const char *pszModel = "";
						if ( pKV->LoadFromFile( filesystem, szPath, "GAME" ) )
						{
							pszModel = pKV->GetString( "playermodel", "" );
						}
						AddCatalogEntryUnique( outList, SV_SPAWN_WEAPON, szClass, pszModel, "Discovered Weapons" );
					}
				}
				pszFile = filesystem->FindNext( hFind );
			}
			if ( hFind != FILESYSTEM_INVALID_FIND_HANDLE )
			{
				filesystem->FindClose( hFind );
			}
		}

		// 3. Probe common HL2 + Episodic + EZ2 + aHLZ + RVB classes in case SPAWNMENU_HAS_FACTORY_ITERATOR isn't wired yet
		static const char *s_ProbeClasses[] = {
			// EZ2 / aHLZ / HL2 NPCs
			"npc_clonecop", "npc_assassin", "npc_crabsynth", "npc_bullsquid", "npc_wilson",
			"npc_arbeit_personality_core", "npc_combine_hla", "npc_combine_grunt",
			"npc_combine_ordinal", "npc_combine_suppressor", "npc_combine_wallhammer", "npc_soldat",
			"npc_combine_s", "npc_metropolice", "npc_hunter", "npc_strider", "npc_manhack",
			"npc_rollermine", "npc_cscanner", "npc_clawscanner", "npc_turret_floor", "npc_turret_ground",
			"npc_zombie", "npc_fastzombie", "npc_poisonzombie", "npc_zombine",
			"npc_headcrab", "npc_headcrab_fast", "npc_headcrab_black",
			"npc_antlion", "npc_antlion_worker", "npc_antlionguard", "npc_vortigaunt",
			"npc_citizen", "npc_alyx", "npc_barney", "npc_monk", "npc_dog", "npc_stalker",
			// Vehicles
			"prop_vehicle_jeep", "prop_vehicle_airboat", "prop_vehicle_drivable_apc",
			"rvb_wheeled", "rvb_boat", "rvb_heli",
			// Entities
			"item_healthkit", "item_healthvial", "item_battery", "item_suit",
			"item_ammo_pistol", "item_ammo_smg1", "item_ammo_smg1_grenade",
			"item_ammo_ar2", "item_ammo_ar2_altfire", "item_box_buckshot",
			"item_ammo_357", "item_ammo_crossbow", "item_rpg_round",
			"combine_mine", "prop_thumper", "prop_emplacement",
			"prop_combine_ball", "env_headcrabcanister",
			// Core Weapons
			"weapon_physgun", "weapon_physcannon", "weapon_crowbar", "weapon_stunstick",
			"weapon_pistol", "weapon_357", "weapon_smg1", "weapon_ar2", "weapon_shotgun",
			"weapon_crossbow", "weapon_frag", "weapon_rpg", "weapon_bugbait",
			"weapon_oicw", "weapon_pulse_pistol", "weapon_manhacktoss", "weapon_slam"
		};

		if ( EntityFactoryDictionary() )
		{
			for ( int i = 0; i < ARRAYSIZE( s_ProbeClasses ); ++i )
			{
				const char *pszClass = s_ProbeClasses[i];
				if ( EntityFactoryDictionary()->FindFactory( pszClass ) != NULL )
				{
					ServerSpawnCategory_t eType;
					const char *pszCategory = NULL;
					if ( TryClassifyFactoryClass( pszClass, eType, pszCategory ) )
					{
						AddCatalogEntryUnique( outList, eType, pszClass, "", pszCategory );
					}
				}
			}
		}
	}

	static void HandleRequestCatalog( CBasePlayer *pPlayer )
	{
		if ( !pPlayer )
			return;

		int nMsgIndex = usermessages->LookupUserMessage( "SpawnMenuCatalog" );
		if ( nMsgIndex == -1 )
		{
			Warning( "SpawnMenu: UserMessage 'SpawnMenuCatalog' is not registered in hl2_usermessages.cpp!\n" );
			return;
		}

		CUtlVector< DiscoveredCatalogEntry_t > catalog;
		BuildDynamicServerCatalog( catalog );

		CSingleUserRecipientFilter user( pPlayer );
		user.MakeReliable();

		// Action 0: Begin Catalog Sync
		UserMessageBegin( user, "SpawnMenuCatalog" );
			WRITE_BYTE( 0 );
		MessageEnd();

		// Action 1: Individual Entries
		for ( int i = 0; i < catalog.Count(); ++i )
		{
			const DiscoveredCatalogEntry_t &entry = catalog[i];
			UserMessageBegin( user, "SpawnMenuCatalog" );
				WRITE_BYTE( 1 );
				WRITE_BYTE( (int)entry.eType );
				WRITE_STRING( entry.szClassName );
				WRITE_STRING( entry.szModelPath );
				WRITE_STRING( entry.szCategory );
			MessageEnd();
		}

		// Action 2: End Catalog Sync
		UserMessageBegin( user, "SpawnMenuCatalog" );
			WRITE_BYTE( 2 );
		MessageEnd();
	}
} // namespace

//-----------------------------------------------------------------------------
// Purpose: Main ClientCommand router called from CBasePlayer::ClientCommand
//-----------------------------------------------------------------------------
bool SpawnMenu_HandleClientCommand( CBasePlayer *pPlayer, const CCommand &args )
{
	if ( !pPlayer || args.ArgC() < 1 )
		return false;

	const char *cmd = args[0];

	if ( Q_stricmp( cmd, "gm_spawn" ) == 0 )
	{
		HandleSpawnProp( pPlayer, args );
		return true;
	}
	else if ( Q_stricmp( cmd, "gm_spawnnpc" ) == 0 )
	{
		HandleSpawnNPC( pPlayer, args );
		return true;
	}
	else if ( Q_stricmp( cmd, "gm_spawnsent" ) == 0 )
	{
		HandleSpawnSent( pPlayer, args );
		return true;
	}
	else if ( Q_stricmp( cmd, "gm_giveswep" ) == 0 )
	{
		HandleGiveWeapon( pPlayer, args );
		return true;
	}
	else if ( Q_stricmp( cmd, "gm_spawnvehicle" ) == 0 )
	{
		HandleSpawnVehicle( pPlayer, args );
		return true;
	}
	else if ( Q_stricmp( cmd, "gm_undo" ) == 0 )
	{
		HandleUndo( pPlayer );
		return true;
	}
	else if ( Q_stricmp( cmd, "gm_cleanup" ) == 0 )
	{
		HandleCleanup( pPlayer, args );
		return true;
	}
	else if ( Q_stricmp( cmd, "gm_request_catalog" ) == 0 )
	{
		HandleRequestCatalog( pPlayer );
		return true;
	}

	return false;
}
