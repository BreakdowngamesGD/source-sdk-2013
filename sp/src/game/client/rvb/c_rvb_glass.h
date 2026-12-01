//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Client-side breakable vehicle glass mesh rendering, spiderweb bullet
//          decals on armored panes, and shard/fleck particles.
//
//=============================================================================//
#ifndef C_RVB_GLASS_H
#define C_RVB_GLASS_H
#ifdef _WIN32
#pragma once
#endif

#include "rvb/rvb_glass_shared.h"

class C_RVBBase;

struct RVBGlassClientHit_t
{
	int paneIdx1Based;
	Vector localPos;
	float size;
	float rot;
	int matIdx;
};

struct RVBGlassClientState_t
{
	const RVBGlassBuiltModel_t *pModel;
	CUtlVector< CUtlVector<byte> > paneCells;
	CUtlVector<RVBGlassClientHit_t> hits;
	float cachedLit;
	float nextLitTime;

	RVBGlassClientState_t() : pModel( NULL ), cachedLit( 0.8f ), nextLitTime( 0.0f ) {}
};

void RVB_GlassClientInit( C_RVBBase *pVeh, RVBGlassClientState_t &state, const char *modelName );
void RVB_GlassClientDraw( C_RVBBase *pVeh, RVBGlassClientState_t &state );
void RVB_GlassClientDrawAll();

#endif // C_RVB_GLASS_H
