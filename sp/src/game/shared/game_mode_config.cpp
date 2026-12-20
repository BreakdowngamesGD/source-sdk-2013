//========= Unified SDK Game Mode Configuration ==============================//

#include "cbase.h"
#include "game_mode_config.h"
#include "filesystem.h"
#include "KeyValues.h"
#include "tier1/utlbuffer.h"
#include "tier1/utlstring.h"
#include "tier1/utlvector.h"
#include "tier1/strtools.h"
#include "convar.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

static GameMode_t s_eGameInfoMode = GAME_MODE_EZ2;
static bool s_bGameModeInitialized = false;
static CUtlVector< CUtlString > s_KickDisabledMaps;
static bool s_bKickListLoaded = false;

static GameMode_t ParseGameModeString( const char *pszMode )
{
	if ( !pszMode || !pszMode[0] )
		return GAME_MODE_EZ2;

	if ( Q_stricmp( pszMode, "hl2" ) == 0 )
		return GAME_MODE_HL2;

	if ( Q_stricmp( pszMode, "hl2r" ) == 0 )
		return GAME_MODE_HL2R;

	return GAME_MODE_EZ2;
}

static const char *GameModeToString( GameMode_t mode )
{
	switch ( mode )
	{
	case GAME_MODE_HL2:  return "hl2";
	case GAME_MODE_HL2R: return "hl2r";
	case GAME_MODE_EZ2:
	default:             return "ez2";
	}
}

#ifdef GAME_DLL
static ConVar sv_game_mode(
	"sv_game_mode",
	"",
	FCVAR_REPLICATED,
	"Active game_mode parsed from gameinfo.txt (ez2, hl2, hl2r). Set to override for testing." );
#endif

static void NormalizeMapName( const char *pszIn, char *pszOut, int nOutSize )
{
	if ( !pszIn || !pszIn[0] )
	{
		pszOut[0] = '\0';
		return;
	}

	// Trim leading whitespace
	while ( *pszIn == ' ' || *pszIn == '\t' || *pszIn == '\r' || *pszIn == '\n' )
		++pszIn;

	// Strip directory prefix if present (e.g. "maps/d1_trainstation_01")
	const char *pSlash = Q_strrchr( pszIn, '/' );
	const char *pBackslash = Q_strrchr( pszIn, '\\' );
	if ( pBackslash && ( !pSlash || pBackslash > pSlash ) )
		pSlash = pBackslash;
	if ( pSlash )
		pszIn = pSlash + 1;

	Q_strncpy( pszOut, pszIn, nOutSize );

	// Trim trailing whitespace and comments
	char *pComment = Q_strstr( pszOut, "//" );
	if ( pComment )
		*pComment = '\0';
	pComment = strchr( pszOut, '#' );
	if ( pComment )
		*pComment = '\0';

	int len = Q_strlen( pszOut );
	while ( len > 0 && ( pszOut[len - 1] == ' ' || pszOut[len - 1] == '\t' || pszOut[len - 1] == '\r' || pszOut[len - 1] == '\n' ) )
	{
		pszOut[--len] = '\0';
	}

	// Strip optional ".bsp" suffix
	if ( len > 4 && Q_stricmp( pszOut + len - 4, ".bsp" ) == 0 )
	{
		pszOut[len - 4] = '\0';
	}

	Q_strlower( pszOut );
}

void ReloadKickDisabledMaps( IFileSystem *pFileSystem )
{
	s_KickDisabledMaps.Purge();
	s_bKickListLoaded = true;

	if ( !pFileSystem )
		return;

	CUtlBuffer buf( 0, 0, CUtlBuffer::TEXT_BUFFER );
	const char *pszPath = "cfg/kick_disabled_maps.txt";
	if ( !pFileSystem->ReadFile( pszPath, "MOD", buf ) &&
		 !pFileSystem->ReadFile( pszPath, "GAME", buf ) )
	{
		return;
	}

	char szLine[256];
	char szMap[128];
	while ( buf.IsValid() && buf.TellGet() < buf.TellPut() )
	{
		buf.GetLine( szLine, sizeof( szLine ) );
		NormalizeMapName( szLine, szMap, sizeof( szMap ) );
		if ( szMap[0] != '\0' )
		{
			s_KickDisabledMaps.AddToTail( CUtlString( szMap ) );
		}
	}

	DevMsg( "[GameMode] Loaded %d kick-disabled maps from %s\n", s_KickDisabledMaps.Count(), pszPath );
}

void InitGameModeConfig( IFileSystem *pFileSystem )
{
	if ( s_bGameModeInitialized )
		return;

	s_bGameModeInitialized = true;
	s_eGameInfoMode = GAME_MODE_EZ2;

	if ( pFileSystem )
	{
		KeyValues *pGameInfo = new KeyValues( "GameInfo" );
		if ( pGameInfo->LoadFromFile( pFileSystem, "gameinfo.txt", "MOD" ) ||
			 pGameInfo->LoadFromFile( pFileSystem, "gameinfo.txt", "GAME" ) )
		{
			const char *pszMode = pGameInfo->GetString( "game_mode", "ez2" );
			s_eGameInfoMode = ParseGameModeString( pszMode );
		}
		pGameInfo->deleteThis();

		ReloadKickDisabledMaps( pFileSystem );
	}

#ifdef GAME_DLL
	const char *pszModeStr = GameModeToString( s_eGameInfoMode );
	sv_game_mode.SetDefault( pszModeStr );
	if ( !sv_game_mode.GetString()[0] )
	{
		sv_game_mode.SetValue( pszModeStr );
	}

	// Restore stock Half-Life 2 ConVar defaults when not in EZ2 mode
	if ( !IsGameModeEZ2() )
	{
		ConVarRef hl2_sprintspeed( "hl2_sprintspeed" );
		if ( hl2_sprintspeed.IsValid() )
			hl2_sprintspeed.SetValue( 320.0f );

		ConVarRef sk_suit_maxarmor( "sk_suit_maxarmor" );
		if ( sk_suit_maxarmor.IsValid() )
			sk_suit_maxarmor.SetValue( 100 );

		ConVarRef sk_flashlight_hud( "sk_flashlight_hud" );
		if ( sk_flashlight_hud.IsValid() )
			sk_flashlight_hud.SetValue( 1 );

		if ( IsGameModeHL2() )
		{
			ConVarRef sv_flashlight_cc_enabled( "sv_flashlight_cc_enabled" );
			if ( sv_flashlight_cc_enabled.IsValid() )
				sv_flashlight_cc_enabled.SetValue( 0 );
		}
	}
#endif

	Msg( "[GameMode] Initialized game_mode = '%s'\n", GetGameModeName() );
}

GameMode_t GetGameMode()
{
#ifdef GAME_DLL
	const char *pszOverride = sv_game_mode.GetString();
	if ( pszOverride && pszOverride[0] )
		return ParseGameModeString( pszOverride );
#else
	static ConVarRef s_svGameMode( "sv_game_mode" );
	if ( s_svGameMode.IsValid() )
	{
		const char *pszOverride = s_svGameMode.GetString();
		if ( pszOverride && pszOverride[0] )
			return ParseGameModeString( pszOverride );
	}
#endif
	return s_eGameInfoMode;
}

const char *GetGameModeName()
{
	return GameModeToString( GetGameMode() );
}

bool IsKickDisabledOnCurrentMap( const char *pszMapName )
{
	if ( !pszMapName || !pszMapName[0] )
		return false;

	if ( !s_bKickListLoaded && filesystem )
	{
		ReloadKickDisabledMaps( filesystem );
	}

	if ( s_KickDisabledMaps.Count() == 0 )
		return false;

	char szClean[128];
	NormalizeMapName( pszMapName, szClean, sizeof( szClean ) );
	if ( szClean[0] == '\0' )
		return false;

	for ( int i = 0; i < s_KickDisabledMaps.Count(); ++i )
	{
		if ( Q_stricmp( s_KickDisabledMaps[i].Get(), szClean ) == 0 )
			return true;
	}

	return false;
}
