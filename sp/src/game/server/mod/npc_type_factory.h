//========= Copyright Mod Team, All rights reserved. ==========================//
//
// Purpose: Server-side runtime entity factory proxy for data-driven @NPCClass
//          definitions in scripts/npc_types.txt (e.g. npc_combine_elite,
//          npc_metropolice_elite) and live-reload console commands.
//
//=============================================================================//

#ifndef NPC_TYPE_FACTORY_H
#define NPC_TYPE_FACTORY_H
#ifdef _WIN32
#pragma once
#endif

void NPCModelpack_SyncServerFactories();

#endif // NPC_TYPE_FACTORY_H
