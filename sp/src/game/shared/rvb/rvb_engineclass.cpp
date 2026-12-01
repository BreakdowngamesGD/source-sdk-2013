//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Engine thermal and failure behavior curves.
//
//=============================================================================//
#include "cbase.h"
#include "rvb_engineclass.h"

#include "tier0/memdbgon.h"

static const RVBEngineClassDef_t s_EngineClasses[] =
{
	// petrol
	{ "petrol",       90.0f, 108.0f, 120.0f, 138.0f, 1.0f, 1.0f, 0.35f, 0.25f },
	// heavy_diesel
	{ "heavy_diesel", 85.0f, 105.0f, 118.0f, 145.0f, 0.72f, 0.88f, 0.20f, 0.15f },
	// sport
	{ "sport",        95.0f, 112.0f, 125.0f, 140.0f, 1.25f, 1.25f, 0.45f, 0.35f },
};

const RVBEngineClassDef_t *RVB_GetEngineClassDef( RVBEngineClass_t cls )
{
	int idx = (int)cls;
	if ( idx < 0 || idx >= ARRAYSIZE( s_EngineClasses ) )
		idx = 0;
	return &s_EngineClasses[idx];
}
