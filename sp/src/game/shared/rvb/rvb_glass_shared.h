//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Shared breakable vehicle glass subdivision, raycasting, and state sync.
//          Ported from lua/rvb/sh_glass.lua.
//
//=============================================================================//
#ifndef RVB_GLASS_SHARED_H
#define RVB_GLASS_SHARED_H
#ifdef _WIN32
#pragma once
#endif

#include "rvb_shareddefs.h"
#include "rvb_glass_data.h"

#define RVB_GLASS_CELL_MAX_EDGE		3.0f

enum RVBGlassCellState_t
{
	RVB_GLASS_INTACT = 0,
	RVB_GLASS_CRACKED = 1,
	RVB_GLASS_GONE = 2,
};

enum RVBGlassBreakKind_t
{
	RVB_GLASS_KIND_SYNC   = 0,
	RVB_GLASS_KIND_BULLET = 1,
	RVB_GLASS_KIND_BLOW   = 2,
	RVB_GLASS_KIND_BLAST  = 3,
	RVB_GLASS_KIND_CRASH  = 4,
	RVB_GLASS_KIND_REPAIR = 5,
};

struct RVBGlassCell_t
{
	Vector a, b, c;
	Vector center;
};

struct RVBGlassBuiltPane_t
{
	CUtlVector<RVBGlassRawTri_t> origTris;
	CUtlVector<RVBGlassCell_t> cells;
	bool hasGrid;
	RVBGlassRawGrid_t grid;
	Vector normal;
	Vector e1;
	Vector e2;
	Vector center;
};

struct RVBGlassBuiltModel_t
{
	char modelName[MAX_PATH];
	bool armored;
	CUtlVector<RVBGlassBuiltPane_t> panes;
};

struct RVBGlassHitRecord_t
{
	int paneIdx1Based;
	Vector localPos;
};

struct RVBGlassInstance_t
{
	const RVBGlassBuiltModel_t *pModel;
	bool armored;
	CUtlVector< CUtlVector<byte> > paneCells;
	CUtlVector<RVBGlassHitRecord_t> spiderHits;

	void Reset()
	{
		for ( int pi = 0; pi < paneCells.Count(); ++pi )
		{
			for ( int ci = 0; ci < paneCells[pi].Count(); ++ci )
				paneCells[pi][ci] = RVB_GLASS_INTACT;
		}
		spiderHits.RemoveAll();
	}
};

const RVBGlassBuiltModel_t *RVB_GetBuiltGlassModel( const char *modelName );
int RVB_RayGlassPane( const RVBGlassBuiltModel_t *pGlass, const Vector &localOrigin, const Vector &localDir, float maxT, Vector &outLocalHit );

#ifndef CLIENT_DLL
class CRVBBase;
void RVB_GlassInit( RVBGlassInstance_t *pInst, const char *modelName, bool armored );
void RVB_GlassShootOut( CBaseEntity *pVehEnt, const Vector &worldSrc, const Vector &worldDir );
void RVB_GlassOnBulletImpact( RVBGlassInstance_t *pInst, CRVBBase *pVeh, const Vector &worldPos, const Vector &worldDir, float damage, bool heavy = false );
void RVB_GlassOnExplosion( RVBGlassInstance_t *pInst, CRVBBase *pVeh, const Vector &worldPos, float radius );
void RVB_GlassOnCrash( RVBGlassInstance_t *pInst, CRVBBase *pVeh, const Vector &worldPos, float speedMs );
bool RVB_GlassRepairAll( RVBGlassInstance_t *pInst, CRVBBase *pVeh );
void RVB_GlassSendSnapshot( RVBGlassInstance_t *pInst, CRVBBase *pVeh, CBasePlayer *pPlayer );
#endif

#endif // RVB_GLASS_SHARED_H
