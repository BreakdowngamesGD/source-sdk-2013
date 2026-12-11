//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Server-side Garry's Mod style Spawnmenu command & catalog handler.
//
//=============================================================================//

#ifndef SPAWNMENU_SERVER_H
#define SPAWNMENU_SERVER_H

#ifdef _WIN32
#pragma once
#endif

class CBasePlayer;
class CCommand;

// Call from CBasePlayer::ClientCommand() before returning false.
// Returns true if the command was handled by the spawnmenu system.
bool SpawnMenu_HandleClientCommand( CBasePlayer *pPlayer, const CCommand &args );

#endif // SPAWNMENU_SERVER_H
