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
#ifdef EZ2
#include "ez2/c_ez2_player.h"
#include "materialsystem/itexture.h"
#include "view_scene.h"
#endif

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

extern bool g_bRollingCredits;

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

static void LazyMountHL2Expansion( const char *pszGame )
{
	if ( !filesystem || !pszGame )
		return;

	static bool s_bMountedEpisodic = false;
	static bool s_bMountedEp2 = false;
	static bool s_bMountedLostCoast = false;

	char szSteamRoot[MAX_PATH];
	FindSteamHL2Root( szSteamRoot, sizeof( szSteamRoot ) );

	char szPath[MAX_PATH];
	if ( ( Q_stricmp( pszGame, "episodic" ) == 0 || Q_stricmp( pszGame, "ep2" ) == 0 ) && !s_bMountedEpisodic )
	{
		Q_snprintf( szPath, sizeof( szPath ), "%s\\episodic\\ep1_sound_vo_english.vpk", szSteamRoot );
		filesystem->AddSearchPath( szPath, "GAME", PATH_ADD_TO_TAIL );
		Q_snprintf( szPath, sizeof( szPath ), "%s\\episodic\\ep1_pak.vpk", szSteamRoot );
		filesystem->AddSearchPath( szPath, "GAME", PATH_ADD_TO_TAIL );
		Q_snprintf( szPath, sizeof( szPath ), "%s\\episodic", szSteamRoot );
		filesystem->AddSearchPath( szPath, "GAME", PATH_ADD_TO_TAIL );
		s_bMountedEpisodic = true;
		Msg( "[MenuHub] Lazily mounted Episode One assets from '%s\\episodic'.\n", szSteamRoot );
	}

	if ( Q_stricmp( pszGame, "ep2" ) == 0 && !s_bMountedEp2 )
	{
		Q_snprintf( szPath, sizeof( szPath ), "%s\\ep2\\ep2_sound_vo_english.vpk", szSteamRoot );
		filesystem->AddSearchPath( szPath, "GAME", PATH_ADD_TO_TAIL );
		Q_snprintf( szPath, sizeof( szPath ), "%s\\ep2\\ep2_pak.vpk", szSteamRoot );
		filesystem->AddSearchPath( szPath, "GAME", PATH_ADD_TO_TAIL );
		Q_snprintf( szPath, sizeof( szPath ), "%s\\ep2", szSteamRoot );
		filesystem->AddSearchPath( szPath, "GAME", PATH_ADD_TO_TAIL );
		s_bMountedEp2 = true;
		Msg( "[MenuHub] Lazily mounted Episode Two assets from '%s\\ep2'.\n", szSteamRoot );
	}

	if ( Q_stricmp( pszGame, "lostcoast" ) == 0 && !s_bMountedLostCoast )
	{
		Q_snprintf( szPath, sizeof( szPath ), "%s\\lostcoast\\lostcoast_pak.vpk", szSteamRoot );
		filesystem->AddSearchPath( szPath, "GAME", PATH_ADD_TO_TAIL );
		Q_snprintf( szPath, sizeof( szPath ), "%s\\lostcoast", szSteamRoot );
		filesystem->AddSearchPath( szPath, "GAME", PATH_ADD_TO_TAIL );
		s_bMountedLostCoast = true;
		Msg( "[MenuHub] Lazily mounted Lost Coast assets from '%s\\lostcoast'.\n", szSteamRoot );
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

	char szMapPath[MAX_PATH];
	Q_snprintf( szMapPath, sizeof( szMapPath ), "maps/%s.bsp", pszEntryMap );
	if ( filesystem && !filesystem->FileExists( szMapPath, "GAME" ) )
	{
		LazyMountHL2Expansion( pszCanonicalKey );
	}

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

	char szMapPath[MAX_PATH];
	Q_snprintf( szMapPath, sizeof( szMapPath ), "maps/%s.bsp", pszEntryMap );
	if ( filesystem && !filesystem->FileExists( szMapPath, "GAME" ) )
	{
		LazyMountHL2Expansion( pszCanonicalKey );
	}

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


