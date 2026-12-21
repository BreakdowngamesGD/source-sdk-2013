//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Draws the normal TF2 or HL2 HUD.
//
//=============================================================================
#include "cbase.h"
#include "game_mode_config.h"
#include "filesystem.h"
#include "clientmode_hlnormal.h"
#include "vgui_int.h"
#include "hud.h"
#include <vgui/IInput.h>
#include <vgui/IPanel.h>
#include <vgui/ISurface.h>
#include <vgui_controls/AnimationController.h>
#include "iinput.h"
#include "ienginevgui.h"
#include "scenefilecache/ISceneFileCache.h"
#include "SoundEmitterSystem/isoundemittersystembase.h"
#include <vgui/ILocalize.h>
#include "materialsystem/imaterialsystem.h"
#ifdef EZ2
#include "ez2/c_ez2_player.h"
#include "materialsystem/itexture.h"
#include "view_scene.h"
#endif

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

extern bool g_bRollingCredits;
extern ISceneFileCache *scenefilecache;
extern ISoundEmitterSystemBase *soundemitterbase;

ConVar fov_desired( "fov_desired", "75", FCVAR_ARCHIVE | FCVAR_USERINFO, "Sets the base field-of-view.", true, 75.0, true, 120.0 );

// HL2 20th Anniversary 4-game hub launch helpers (hl2 / hl2r only; ez2 untouched)
static void FindSteamHL2Root( char *pszOut, int nOutSize )
{
	Q_strncpy( pszOut, "D:\\Program Files (x86)\\Steam\\steamapps\\common\\Half-Life 2", nOutSize );
	if ( !filesystem )
		return;

	char szSearchPaths[4096];
	if ( filesystem->GetSearchPath( "GAME", false, szSearchPaths, sizeof( szSearchPaths ) ) <= 0 )
		return;

	const char *pCur = szSearchPaths;
	while ( pCur && *pCur )
	{
		const char *pSep = strchr( pCur, ';' );
		char szEntry[MAX_PATH];
		int nLen = pSep ? (int)( pSep - pCur ) : (int)strlen( pCur );
		if ( nLen > 0 && nLen < (int)sizeof( szEntry ) )
		{
			memcpy( szEntry, pCur, nLen );
			szEntry[nLen] = '\0';
			const char *pMarker = Q_stristr( szEntry, "\\hl2_complete" );
			if ( !pMarker )
				pMarker = Q_stristr( szEntry, "/hl2_complete" );
			if ( pMarker )
			{
				int nRootLen = (int)( pMarker - szEntry );
				if ( nRootLen > 0 && nRootLen < nOutSize )
				{
					memcpy( pszOut, szEntry, nRootLen );
					pszOut[nRootLen] = '\0';
					return;
				}
			}
		}
		pCur = pSep ? ( pSep + 1 ) : NULL;
	}
}

static void RemoveExpansionSearchPaths( const char *pszSteamRoot )
{
	if ( !filesystem || !pszSteamRoot || !pszSteamRoot[0] )
		return;

	static const char *s_pszExpansionPaths[] = {
		"episodic\\ep1_sound_vo_english.vpk",
		"episodic\\ep1_pak.vpk",
		"episodic",
		"ep2\\ep2_sound_vo_english.vpk",
		"ep2\\ep2_pak.vpk",
		"ep2",
		"lostcoast\\lostcoast_sound_vo_english.vpk",
		"lostcoast\\lostcoast_pak.vpk",
		"lostcoast",
	};

	char szPath[MAX_PATH];
	for ( int i = 0; i < ARRAYSIZE( s_pszExpansionPaths ); ++i )
	{
		Q_snprintf( szPath, sizeof( szPath ), "%s\\%s", pszSteamRoot, s_pszExpansionPaths[i] );
		filesystem->RemoveSearchPath( szPath, "GAME" );
		filesystem->RemoveSearchPath( szPath, "MOD" );
	}
}

static void AddExpansionPathToHead( const char *pszSteamRoot, const char *pszRelPath )
{
	char szPath[MAX_PATH];
	Q_snprintf( szPath, sizeof( szPath ), "%s\\%s", pszSteamRoot, pszRelPath );
	filesystem->AddSearchPath( szPath, "GAME", PATH_ADD_TO_HEAD );
	filesystem->AddSearchPath( szPath, "MOD", PATH_ADD_TO_HEAD );
}

static char s_szActiveHL2Expansion[32] = "hl2";

const char *GetActiveHL2Expansion()
{
	return s_szActiveHL2Expansion;
}

static void LazyMountHL2Expansion( const char *pszGame )
{
	if ( !filesystem || !pszGame )
		return;

	const char *pszCanonical = "hl2";
	if ( Q_stricmp( pszGame, "episodic" ) == 0 || Q_stricmp( pszGame, "ep1" ) == 0 )
		pszCanonical = "episodic";
	else if ( Q_stricmp( pszGame, "ep2" ) == 0 )
		pszCanonical = "ep2";
	else if ( Q_stricmp( pszGame, "lostcoast" ) == 0 )
		pszCanonical = "lostcoast";

	if ( Q_stricmp( s_szActiveHL2Expansion, pszCanonical ) == 0 )
		return;

	char szSteamRoot[MAX_PATH];
	FindSteamHL2Root( szSteamRoot, sizeof( szSteamRoot ) );

	// Clear previously mounted expansion paths so the active expansion always wins above base hl2 / hl2_complete
	RemoveExpansionSearchPaths( szSteamRoot );

	// PATH_ADD_TO_HEAD pushes onto the front, so add lowest-priority first and highest-priority last.
	if ( Q_stricmp( pszCanonical, "episodic" ) == 0 || Q_stricmp( pszCanonical, "ep2" ) == 0 )
	{
		AddExpansionPathToHead( szSteamRoot, "episodic" );
		AddExpansionPathToHead( szSteamRoot, "episodic\\ep1_pak.vpk" );
		AddExpansionPathToHead( szSteamRoot, "episodic\\ep1_sound_vo_english.vpk" );
		Msg( "[MenuHub] Mounted Episode One assets at HEAD from '%s\\episodic'.\n", szSteamRoot );
	}

	if ( Q_stricmp( pszCanonical, "ep2" ) == 0 )
	{
		AddExpansionPathToHead( szSteamRoot, "ep2" );
		AddExpansionPathToHead( szSteamRoot, "ep2\\ep2_pak.vpk" );
		AddExpansionPathToHead( szSteamRoot, "ep2\\ep2_sound_vo_english.vpk" );
		Msg( "[MenuHub] Mounted Episode Two assets at HEAD from '%s\\ep2'.\n", szSteamRoot );
	}

	if ( Q_stricmp( pszCanonical, "lostcoast" ) == 0 )
	{
		AddExpansionPathToHead( szSteamRoot, "lostcoast" );
		AddExpansionPathToHead( szSteamRoot, "lostcoast\\lostcoast_pak.vpk" );
		AddExpansionPathToHead( szSteamRoot, "lostcoast\\lostcoast_sound_vo_english.vpk" );
		Msg( "[MenuHub] Mounted Lost Coast assets at HEAD from '%s\\lostcoast'.\n", szSteamRoot );
	}

	Q_strncpy( s_szActiveHL2Expansion, pszCanonical, sizeof( s_szActiveHL2Expansion ) );

	// Register expansion custom title fonts (HL2EP1 / HL2EP2) from mounted read-only Steam paths
	if ( vgui::surface() )
	{
		if ( ( Q_stricmp( pszCanonical, "episodic" ) == 0 || Q_stricmp( pszCanonical, "ep2" ) == 0 ) &&
			filesystem->FileExists( "resource/hl2ep1.ttf", "GAME" ) )
		{
			vgui::surface()->AddCustomFontFile( "HL2EP1", "resource/hl2ep1.ttf" );
		}
		if ( Q_stricmp( pszCanonical, "ep2" ) == 0 &&
			filesystem->FileExists( "resource/hl2ep2.ttf", "GAME" ) )
		{
			vgui::surface()->AddCustomFontFile( "HL2EP2", "resource/hl2ep2.ttf" );
		}
	}

	// Sync hl2_episodic gameplay/scene flag with the active campaign
	ConVarRef hl2_episodicRef( "hl2_episodic" );
	if ( hl2_episodicRef.IsValid() )
	{
		bool bEpisodic = ( Q_stricmp( pszCanonical, "episodic" ) == 0 || Q_stricmp( pszCanonical, "ep2" ) == 0 );
		hl2_episodicRef.SetValue( bEpisodic ? 1 : 0 );
	}

	// Reload scenes.image from the newly prioritized search path (singleton shared by client & server)
	if ( scenefilecache )
	{
		scenefilecache->Reload();
	}

	// Flush soundemitterbase so scripts/game_sounds_manifest.txt is unconditionally re-parsed
	// (ModShutdown/ModInit is a no-op when both client and server hold an init refcount)
	if ( soundemitterbase )
	{
		soundemitterbase->Flush();
	}

	// Reload expansion localization & closed-caption tables
	if ( g_pVGuiLocalize )
	{
		g_pVGuiLocalize->AddFile( "resource/closecaption_%language%.txt", "GAME", true );
		if ( Q_stricmp( pszCanonical, "episodic" ) == 0 || Q_stricmp( pszCanonical, "ep2" ) == 0 )
		{
			g_pVGuiLocalize->AddFile( "resource/episodic_%language%.txt", "GAME", true );
		}
		if ( Q_stricmp( pszCanonical, "ep2" ) == 0 )
		{
			g_pVGuiLocalize->AddFile( "resource/ep2_%language%.txt", "GAME", true );
		}
		if ( Q_stricmp( pszCanonical, "lostcoast" ) == 0 )
		{
			g_pVGuiLocalize->AddFile( "resource/lostcoast_%language%.txt", "GAME", true );
		}
	}

	// Uncache unused materials so expansion material overrides take effect cleanly
	if ( materials )
	{
		materials->UncacheUnusedMaterials( true );
	}
}

static void LaunchHL2HubGame( const char *pszGame, bool bCommentary )
{
	if ( !IsGameModeHL2() && !IsGameModeHL2R() )
	{
		Warning( "[MenuHub] Only available when game_mode is 'hl2' or 'hl2r'.\n" );
		return;
	}

	const char *pszEntryMap = NULL;
	const char *pszDisplayName = NULL;
	const char *pszCanonicalKey = NULL;
	if ( !pszGame || !pszGame[0] || Q_stricmp( pszGame, "hl2" ) == 0 )
	{
		pszCanonicalKey = "hl2";
		pszEntryMap = "d1_trainstation_01";
		pszDisplayName = "Half-Life 2";
	}
	else if ( Q_stricmp( pszGame, "episodic" ) == 0 || Q_stricmp( pszGame, "ep1" ) == 0 )
	{
		pszCanonicalKey = "episodic";
		pszEntryMap = "ep1_citadel_00";
		pszDisplayName = "Half-Life 2: Episode One";
	}
	else if ( Q_stricmp( pszGame, "ep2" ) == 0 )
	{
		pszCanonicalKey = "ep2";
		pszEntryMap = "ep2_outland_01";
		pszDisplayName = "Half-Life 2: Episode Two";
	}
	else if ( Q_stricmp( pszGame, "lostcoast" ) == 0 )
	{
		pszCanonicalKey = "lostcoast";
		pszEntryMap = "d2_lostcoast";
		pszDisplayName = "Half-Life 2: Lost Coast";
	}
	else
	{
		Warning( "[MenuHub] Unknown game '%s' (expected: hl2, episodic, ep2, lostcoast).\n", pszGame );
		return;
	}

	Msg( "[MenuHub] Clicked '%s' (game='%s', entry='%s', commentary=%d)\n", pszDisplayName, pszCanonicalKey, pszEntryMap, bCommentary ? 1 : 0 );

	// Always ensure active expansion search paths + scenes.image / soundscripts are active
	LazyMountHL2Expansion( pszCanonicalKey );

	char szMapPath[MAX_PATH];
	Q_snprintf( szMapPath, sizeof( szMapPath ), "maps/%s.bsp", pszEntryMap );

	if ( !filesystem || !filesystem->FileExists( szMapPath, "GAME" ) )
	{
		Warning( "[MenuHub] Cannot launch %s: '%s' is not mounted or missing from Steam Half-Life 2.\n", pszDisplayName, szMapPath );
		return;
	}

	Msg( "[MenuHub] Launching %s -> map %s\n", pszDisplayName, pszEntryMap );
	char szCmd[256];
	Q_snprintf( szCmd, sizeof( szCmd ), "commentary %d; map %s\n", bCommentary ? 1 : 0, pszEntryMap );
	engine->ClientCmd_Unrestricted( szCmd );
}

static void SelectHL2HubGame( const char *pszGame )
{
	if ( !IsGameModeHL2() && !IsGameModeHL2R() )
	{
		Warning( "[MenuHub] Only available when game_mode is 'hl2' or 'hl2r'.\n" );
		return;
	}

	const char *pszEntryMap = NULL;
	const char *pszDisplayName = NULL;
	const char *pszCanonicalKey = NULL;
	if ( !pszGame || !pszGame[0] || Q_stricmp( pszGame, "hl2" ) == 0 )
	{
		pszCanonicalKey = "hl2";
		pszEntryMap = "d1_trainstation_01";
		pszDisplayName = "Half-Life 2";
	}
	else if ( Q_stricmp( pszGame, "episodic" ) == 0 || Q_stricmp( pszGame, "ep1" ) == 0 )
	{
		pszCanonicalKey = "episodic";
		pszEntryMap = "ep1_citadel_00";
		pszDisplayName = "Half-Life 2: Episode One";
	}
	else if ( Q_stricmp( pszGame, "ep2" ) == 0 )
	{
		pszCanonicalKey = "ep2";
		pszEntryMap = "ep2_outland_01";
		pszDisplayName = "Half-Life 2: Episode Two";
	}
	else if ( Q_stricmp( pszGame, "lostcoast" ) == 0 )
	{
		pszCanonicalKey = "lostcoast";
		pszEntryMap = "d2_lostcoast";
		pszDisplayName = "Half-Life 2: Lost Coast";
	}
	else
	{
		Warning( "[MenuHub] Unknown game '%s' (expected: hl2, episodic, ep2, lostcoast).\n", pszGame );
		return;
	}

	Msg( "[MenuHub] Opened submenu for '%s' (game='%s').\n", pszDisplayName, pszCanonicalKey );

	// Always ensure active expansion search paths + scenes.image / soundscripts are active
	LazyMountHL2Expansion( pszCanonicalKey );

	char szMapPath[MAX_PATH];
	Q_snprintf( szMapPath, sizeof( szMapPath ), "maps/%s.bsp", pszEntryMap );

	if ( !filesystem || !filesystem->FileExists( szMapPath, "GAME" ) )
	{
		Warning( "[MenuHub] Warning: '%s' was not found after mounting %s.\n", szMapPath, pszDisplayName );
	}
}

CON_COMMAND( hl2_select_game, "Select a Half-Life 2 20th Anniversary hub game submenu and lazily mount its assets without launching a map." )
{
	SelectHL2HubGame( args.ArgC() >= 2 ? args[1] : "hl2" );
}

CON_COMMAND( hl2_launch_game, "Launch a Half-Life 2 20th Anniversary hub game (hl2, episodic, ep2, lostcoast)." )
{
	LaunchHL2HubGame( args.ArgC() >= 2 ? args[1] : "hl2", false );
}

CON_COMMAND( hl2_newgame_commentary, "Launch a Half-Life 2 20th Anniversary hub game with Developer Commentary enabled (hl2, episodic, ep2, lostcoast)." )
{
	LaunchHL2HubGame( args.ArgC() >= 2 ? args[1] : "hl2", true );
}

CON_COMMAND( SwitchExpansion, "20th Anniversary GameMenu expansion launcher hook (hl2, episodic, ep2, lostcoast)." )
{
	LaunchHL2HubGame( args.ArgC() >= 2 ? args[1] : "hl2", false );
}

//-----------------------------------------------------------------------------
// Globals
//-----------------------------------------------------------------------------
vgui::HScheme g_hVGuiCombineScheme = 0;


// Instance the singleton and expose the interface to it.
IClientMode *GetClientModeNormal()
{
	static ClientModeHLNormal g_ClientModeNormal;
	return &g_ClientModeNormal;
}


//-----------------------------------------------------------------------------
// Purpose: this is the viewport that contains all the hud elements
//-----------------------------------------------------------------------------
class CHudViewport : public CBaseViewport
{
private:
	DECLARE_CLASS_SIMPLE( CHudViewport, CBaseViewport );

protected:
	virtual void ApplySchemeSettings( vgui::IScheme *pScheme )
	{
		BaseClass::ApplySchemeSettings( pScheme );

		gHUD.InitColors( pScheme );

		SetPaintBackgroundEnabled( false );
	}

	virtual void CreateDefaultPanels( void ) { /* don't create any panels yet*/ };
};


//-----------------------------------------------------------------------------
// ClientModeHLNormal implementation
//-----------------------------------------------------------------------------
ClientModeHLNormal::ClientModeHLNormal()
{
	m_pViewport = new CHudViewport();
	m_pViewport->Start( gameuifuncs, gameeventmanager );
}


//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
ClientModeHLNormal::~ClientModeHLNormal()
{
}


//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void ClientModeHLNormal::Init()
{
	BaseClass::Init();

	// Load up the combine control panel scheme
	g_hVGuiCombineScheme = vgui::scheme()->LoadSchemeFromFileEx( enginevgui->GetPanel( PANEL_CLIENTDLL ), IsXbox() ? "resource/ClientScheme.res" : "resource/CombinePanelScheme.res", "CombineScheme" );
	if (!g_hVGuiCombineScheme)
	{
		Warning( "Couldn't load combine panel scheme!\n" );
	}
}

bool ClientModeHLNormal::ShouldDrawCrosshair( void )
{
	return ( g_bRollingCredits == false );
}

#ifdef EZ2
//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
bool ClientModeHLNormal::DoPostScreenSpaceEffects( const CViewSetup *pSetup )
{
	if ( !BaseClass::DoPostScreenSpaceEffects( pSetup ) )
		return false;
	
	C_BasePlayer *pPlayer = C_BasePlayer::GetLocalPlayer();
	if ( pPlayer )
	{
		C_EZ2_Player *pEZ2Player = ToEZ2Player( pPlayer );
		if ( IsGameModeEZ2() && pEZ2Player->IsNVGActive() )
		{
			IMaterial *pOverlayMaterial = materials->FindMaterial( "Ezero/Mask_NvMap", TEXTURE_GROUP_OTHER, true );
			DrawScreenEffectMaterial( pOverlayMaterial, 0, 0, pSetup->width, pSetup->height );
		}
	}

	return true;
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void ClientModeHLNormal::OnColorCorrectionWeightsReset( void )
{
	BaseClass::OnColorCorrectionWeightsReset();
	
	C_BasePlayer *pPlayer = C_BasePlayer::GetLocalPlayer();
	if ( pPlayer )
	{
		// Set the player's color correction weights
		C_EZ2_Player *pEZ2Player = ToEZ2Player( pPlayer );
		pEZ2Player->SetCCWeights();
	}
}
#endif


