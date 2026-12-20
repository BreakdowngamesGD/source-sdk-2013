//========= Unified SDK Game Mode Configuration ==============================//
//
// Parses "game_mode" from gameinfo.txt once at client.dll / server.dll init:
//   "ez2"  (default) - Stock Entropy: Zero 2 behavior
//   "hl2"            - Stock Half-Life 2 behavior (with optional kick + visual FX)
//   "hl2r"           - Half-Life 2 (20th Anniversary) presentation & stock HL2
//                      relationships with EZ2 NPCs integrated + compatible EZ2 tech
//
// Also loads cfg/kick_disabled_maps.txt to disable kicking on listed BSPs.
//
//============================================================================//

#ifndef GAME_MODE_CONFIG_H
#define GAME_MODE_CONFIG_H

#ifdef _WIN32
#pragma once
#endif

class IFileSystem;

enum GameMode_t
{
	GAME_MODE_EZ2 = 0,
	GAME_MODE_HL2,
	GAME_MODE_HL2R,
};

// Parse gameinfo.txt ("game_mode") and cfg/kick_disabled_maps.txt once at DLL init.
void InitGameModeConfig( IFileSystem *pFileSystem );

// Reload cfg/kick_disabled_maps.txt (e.g. on level init or manual reload).
void ReloadKickDisabledMaps( IFileSystem *pFileSystem );

// Query active game mode (respects sv_game_mode override ConVar if non-empty).
GameMode_t GetGameMode();
const char *GetGameModeName();

inline bool IsGameModeEZ2()  { return GetGameMode() == GAME_MODE_EZ2; }
inline bool IsGameModeHL2()  { return GetGameMode() == GAME_MODE_HL2; }
inline bool IsGameModeHL2R() { return GetGameMode() == GAME_MODE_HL2R; }

// Returns true if kicking is disabled on pszMapName via cfg/kick_disabled_maps.txt.
bool IsKickDisabledOnCurrentMap( const char *pszMapName );

#endif // GAME_MODE_CONFIG_H
