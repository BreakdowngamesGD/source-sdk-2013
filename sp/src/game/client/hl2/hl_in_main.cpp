//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: HL2 specific input handling
//
// $NoKeywords: $
//=============================================================================//
#include "cbase.h"
#include "kbutton.h"
#include "input.h"

#include "spawnmenu/spawnmenu_panel.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

static void IN_MenuDown(void) { SpawnMenu_OnMenuDown(); }
static void IN_MenuUp(void) { SpawnMenu_OnMenuUp(); }

static ConCommand startmenu("+menu", IN_MenuDown);
static ConCommand endmenu("-menu", IN_MenuUp);

//-----------------------------------------------------------------------------
// Purpose: HL Input interface
//-----------------------------------------------------------------------------
class CHLInput : public CInput
{
public:
};

static CHLInput g_Input;

// Expose this interface
IInput *input = ( IInput * )&g_Input;
