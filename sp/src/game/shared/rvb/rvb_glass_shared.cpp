//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Shared breakable vehicle glass subdivision, raycasting, and damage.
//
//=============================================================================//
#include "cbase.h"
#include "rvb_glass_shared.h"
#include "utlstring.h"

#ifndef CLIENT_DLL
#include "rvb/rvb_base.h"
#include "recipientfilter.h"
#endif

#include "tier0/memdbgon.h"

static CUtlVector<RVBGlassBuiltModel_t *> s_BuiltGlassCache;

static void SubdivideTriangle( CUtlVector<RVBGlassCell_t> &out, const Vector &a, const Vector &b, const Vector &c, int depth = 0 )
{
	float ab = a.DistToSqr( b );
	float bc = b.DistToSqr( c );
	float ca = c.DistToSqr( a );
	float m = MAX( ab, MAX( bc, ca ) );
	if ( m <= ( RVB_GLASS_CELL_MAX_EDGE * RVB_GLASS_CELL_MAX_EDGE ) || depth >= 8 )
	{
		RVBGlassCell_t cell;
		cell.a = a;
		cell.b = b;
		cell.c = c;
		cell.center = ( a + b + c ) * ( 1.0f / 3.0f );
		out.AddToTail( cell );
		return;
	}
	if ( m == ab )
	{
		Vector p = ( a + b ) * 0.5f;
		SubdivideTriangle( out, a, p, c, depth + 1 );
		SubdivideTriangle( out, p, b, c, depth + 1 );
	}
	else if ( m == bc )
	{
		Vector p = ( b + c ) * 0.5f;
		SubdivideTriangle( out, a, b, p, depth + 1 );
		SubdivideTriangle( out, a, p, c, depth + 1 );
	}
	else
	{
		Vector p = ( c + a ) * 0.5f;
		SubdivideTriangle( out, a, b, p, depth + 1 );
		SubdivideTriangle( out, p, b, c, depth + 1 );
	}
}

const RVBGlassBuiltModel_t *RVB_GetBuiltGlassModel( const char *modelName )
{
	if ( !rvb_glass.GetBool() || !modelName || !modelName[0] )
		return NULL;

	for ( int i = 0; i < s_BuiltGlassCache.Count(); ++i )
	{
		if ( !Q_stricmp( s_BuiltGlassCache[i]->modelName, modelName ) )
			return s_BuiltGlassCache[i];
	}

	const RVBGlassRawModel_t *pSrc = NULL;
	for ( int i = 0; i < g_nRVBGlassModelCount; ++i )
	{
		if ( !Q_stricmp( g_RVBGlassModels[i].modelName, modelName ) )
		{
			pSrc = &g_RVBGlassModels[i];
			break;
		}
	}
	if ( !pSrc )
		return NULL;

	RVBGlassBuiltModel_t *pBuilt = new RVBGlassBuiltModel_t;
	Q_strncpy( pBuilt->modelName, pSrc->modelName, sizeof( pBuilt->modelName ) );
	pBuilt->armored = pSrc->armored;
	pBuilt->panes.SetSize( pSrc->numPanes );

	for ( int pi = 0; pi < pSrc->numPanes; ++pi )
	{
		const RVBGlassRawPane_t &srcPane = pSrc->panes[pi];
		RVBGlassBuiltPane_t &dstPane = pBuilt->panes[pi];

		if ( srcPane.grid )
		{
			dstPane.hasGrid = true;
			dstPane.grid = *srcPane.grid;
			Vector o( srcPane.grid->o[0], srcPane.grid->o[1], srcPane.grid->o[2] );
			Vector e1( srcPane.grid->e1[0], srcPane.grid->e1[1], srcPane.grid->e1[2] );
			Vector e2( srcPane.grid->e2[0], srcPane.grid->e2[1], srcPane.grid->e2[2] );
			float r = srcPane.grid->res;

			for ( int j = 0; j < srcPane.grid->numRows; ++j )
			{
				const char *row = srcPane.grid->rows[j];
				int rowLen = Q_strlen( row );
				for ( int i = 0; i < rowLen; ++i )
				{
					if ( row[i] == '1' )
					{
						Vector c00 = o + e1 * ( i * r ) + e2 * ( j * r );
						Vector c10 = c00 + e1 * r;
						Vector c01 = c00 + e2 * r;
						Vector c11 = c10 + e2 * r;

						RVBGlassCell_t t1 = { c00, c10, c11, ( c00 + c10 + c11 ) * ( 1.0f / 3.0f ) };
						RVBGlassCell_t t2 = { c00, c11, c01, ( c00 + c11 + c01 ) * ( 1.0f / 3.0f ) };
						dstPane.cells.AddToTail( t1 );
						dstPane.cells.AddToTail( t2 );
					}
				}
			}

			dstPane.normal = e1.Cross( e2 );
			dstPane.normal.NormalizeInPlace();
			dstPane.e1 = e1;
			dstPane.e2 = e2;
		}
		else
		{
			dstPane.hasGrid = false;
			Vector n = vec3_origin;
			for ( int ti = 0; ti < srcPane.numTris; ++ti )
			{
				const RVBGlassRawTri_t &rt = srcPane.tris[ti];
				dstPane.origTris.AddToTail( rt );
				Vector a( rt.a[0], rt.a[1], rt.a[2] );
				Vector b( rt.b[0], rt.b[1], rt.b[2] );
				Vector c( rt.c[0], rt.c[1], rt.c[2] );
				Vector tn = ( b - a ).Cross( c - a );
				if ( n.LengthSqr() > 0.0f && tn.Dot( n ) < 0.0f )
					tn = -tn;
				n += tn;
				SubdivideTriangle( dstPane.cells, a, b, c );
			}
			n.NormalizeInPlace();
			dstPane.normal = n;
			Vector up = ( fabsf( n.z ) < 0.9f ) ? Vector( 0, 0, 1 ) : Vector( 1, 0, 0 );
			dstPane.e1 = n.Cross( up );
			dstPane.e1.NormalizeInPlace();
			dstPane.e2 = n.Cross( dstPane.e1 );
		}

		Vector avg = vec3_origin;
		for ( int ci = 0; ci < dstPane.cells.Count(); ++ci )
			avg += dstPane.cells[ci].center;
		dstPane.center = ( dstPane.cells.Count() > 0 ) ? ( avg / (float)dstPane.cells.Count() ) : vec3_origin;
	}

	s_BuiltGlassCache.AddToTail( pBuilt );
	return pBuilt;
}

int RVB_RayGlassPane( const RVBGlassBuiltModel_t *pGlass, const Vector &localOrigin, const Vector &localDir, float maxT, Vector &outLocalHit )
{
	if ( !pGlass )
		return -1;

	int bestPane = -1;
	float bestT = maxT;
	Vector bestPt = vec3_origin;

	for ( int pi = 0; pi < pGlass->panes.Count(); ++pi )
	{
		const RVBGlassBuiltPane_t &pane = pGlass->panes[pi];
		if ( pane.hasGrid )
		{
			float den = localDir.Dot( pane.normal );
			if ( fabsf( den ) > 1e-6f )
			{
				Vector o( pane.grid.o[0], pane.grid.o[1], pane.grid.o[2] );
				float tt = ( o - localOrigin ).Dot( pane.normal ) / den;
				if ( tt > 0.0f && tt < bestT )
				{
					Vector p = localOrigin + localDir * tt;
					Vector rel = p - o;
					int i = (int)floorf( rel.Dot( pane.e1 ) / pane.grid.res );
					int j = (int)floorf( rel.Dot( pane.e2 ) / pane.grid.res );
					if ( j >= 0 && j < pane.grid.numRows )
					{
						const char *row = pane.grid.rows[j];
						if ( i >= 0 && i < Q_strlen( row ) && row[i] == '1' )
						{
							bestPane = pi;
							bestT = tt;
							bestPt = p;
						}
					}
				}
			}
		}
		else
		{
			for ( int ti = 0; ti < pane.origTris.Count(); ++ti )
			{
				const RVBGlassRawTri_t &rt = pane.origTris[ti];
				Vector a( rt.a[0], rt.a[1], rt.a[2] );
				Vector b( rt.b[0], rt.b[1], rt.b[2] );
				Vector c( rt.c[0], rt.c[1], rt.c[2] );
				Vector e1 = b - a;
				Vector e2 = c - a;
				Vector h = localDir.Cross( e2 );
				float det = e1.Dot( h );
				if ( fabsf( det ) < 1e-6f )
					continue;
				float inv = 1.0f / det;
				Vector s = localOrigin - a;
				float u = inv * s.Dot( h );
				if ( u < 0.0f || u > 1.0f )
					continue;
				Vector q = s.Cross( e1 );
				float v = inv * localDir.Dot( q );
				if ( v < 0.0f || ( u + v ) > 1.0f )
					continue;
				float tt = inv * e2.Dot( q );
				if ( tt > 0.0f && tt < bestT )
				{
					bestPane = pi;
					bestT = tt;
					bestPt = localOrigin + localDir * tt;
				}
			}
		}
	}

	if ( bestPane >= 0 )
		outLocalHit = bestPt;
	return bestPane;
}

#ifndef CLIENT_DLL
static void SendGlassHitMsg( CRVBBase *pVeh, int paneIdx1Based, const Vector &localPos, CBasePlayer *pTo )
{
	CRecipientFilter filter;
	if ( pTo )
		filter.AddRecipient( pTo );
	else
		filter.AddAllPlayers();
	filter.MakeReliable();

	UserMessageBegin( filter, "RVBGlassHit" );
		WRITE_SHORT( pVeh->entindex() );
		WRITE_BYTE( paneIdx1Based );
		WRITE_VEC3COORD( const_cast<Vector &>( localPos ) );
	MessageEnd();
}

static void SendGlassPaneMsg( CRVBBase *pVeh, int paneIdx, RVBGlassBreakKind_t kind, const CUtlVector<byte> &cells, CBasePlayer *pTo )
{
	CRecipientFilter filter;
	if ( pTo )
		filter.AddRecipient( pTo );
	else
		filter.AddAllPlayers();
	filter.MakeReliable();

	int n = cells.Count();
	int byteLen = ( n + 3 ) / 4;
	CUtlVector<byte> packed;
	packed.SetSize( byteLen );
	Q_memset( packed.Base(), 0, byteLen );
	for ( int i = 0; i < n; ++i )
	{
		byte st = cells[i] & 0x03;
		packed[i >> 2] |= ( st << ( ( i & 3 ) * 2 ) );
	}

	int chunkSize = 200;
	for ( int off = 0; off < byteLen; off += chunkSize )
	{
		int len = MIN( chunkSize, byteLen - off );
		UserMessageBegin( filter, "RVBGlassPane" );
			WRITE_SHORT( pVeh->entindex() );
			WRITE_BYTE( paneIdx + 1 );
			WRITE_BYTE( (byte)kind );
			WRITE_SHORT( n );
			WRITE_SHORT( off );
			WRITE_BYTE( len );
			for ( int k = 0; k < len; ++k )
				WRITE_BYTE( packed[off + k] );
		MessageEnd();
	}
}

static void BreakGlassPaneCells( RVBGlassInstance_t *pInst, int pi, const Vector &localPos, float radius )
{
	if ( !pInst || !pInst->pModel || pi < 0 || pi >= pInst->pModel->panes.Count() )
		return;

	const RVBGlassBuiltPane_t &pane = pInst->pModel->panes[pi];
	CUtlVector<byte> &cells = pInst->paneCells[pi];
	float rHole = radius;
	float rCrack = radius * 2.2f;

	for ( int k = 0; k < pane.cells.Count(); ++k )
	{
		float d = pane.cells[k].center.DistTo( localPos );
		if ( d <= rHole )
		{
			cells[k] = RVB_GLASS_GONE;
		}
		else if ( d <= rCrack && cells[k] == RVB_GLASS_INTACT )
		{
			cells[k] = RVB_GLASS_CRACKED;
		}
	}
}

void RVB_GlassInit( RVBGlassInstance_t *pInst, const char *modelName, bool armored )
{
	if ( !pInst )
		return;

	pInst->pModel = RVB_GetBuiltGlassModel( modelName );
	pInst->armored = pInst->pModel ? ( pInst->pModel->armored || armored ) : armored;
	pInst->spiderHits.RemoveAll();
	pInst->paneCells.RemoveAll();

	if ( pInst->pModel )
	{
		int nPanes = pInst->pModel->panes.Count();
		pInst->paneCells.SetSize( nPanes );
		for ( int pi = 0; pi < nPanes; ++pi )
		{
			int nCells = pInst->pModel->panes[pi].cells.Count();
			pInst->paneCells[pi].SetSize( nCells );
			Q_memset( pInst->paneCells[pi].Base(), RVB_GLASS_INTACT, nCells );
		}
	}
}

void RVB_GlassShootOut( CBaseEntity *pVehEnt, const Vector &worldSrc, const Vector &worldDir )
{
	CRVBBase *pVeh = dynamic_cast<CRVBBase *>( pVehEnt );
	if ( !pVeh )
		return;
	RVB_GlassOnBulletImpact( pVeh->GetGlassInstance(), pVeh, worldSrc, worldDir, 35.0f, false );
}

void RVB_GlassOnBulletImpact( RVBGlassInstance_t *pInst, CRVBBase *pVeh, const Vector &worldPos, const Vector &worldDir, float damage, bool heavy )
{
	if ( !pInst || !pInst->pModel || !pVeh )
		return;

	Vector localOrigin, localDir;
	pVeh->WorldToEntitySpace( worldPos, &localOrigin );
	VectorIRotate( worldDir, pVeh->EntityToWorldTransform(), localDir );
	localDir.NormalizeInPlace();

	Vector localHit;
	int pi = RVB_RayGlassPane( pInst->pModel, localOrigin - localDir * 8.0f, localDir, 320.0f, localHit );
	if ( pi < 0 )
		return;

	bool isBulletproof = pInst->armored;
	if ( isBulletproof && !heavy && damage < 70.0f )
	{
		if ( pInst->spiderHits.Count() >= RVB_MAX_GLASS_HITS )
			pInst->spiderHits.Remove( 0 );
		RVBGlassHitRecord_t rec = { pi + 1, localHit };
		pInst->spiderHits.AddToTail( rec );
		SendGlassHitMsg( pVeh, pi + 1, localHit, NULL );
		return;
	}

	BreakGlassPaneCells( pInst, pi, localHit, 6.5f );
	SendGlassPaneMsg( pVeh, pi, RVB_GLASS_KIND_BULLET, pInst->paneCells[pi], NULL );
}

void RVB_GlassOnExplosion( RVBGlassInstance_t *pInst, CRVBBase *pVeh, const Vector &worldPos, float radius )
{
	if ( !pInst || !pInst->pModel || !pVeh )
		return;

	Vector localPos;
	pVeh->WorldToEntitySpace( worldPos, &localPos );
	for ( int pi = 0; pi < pInst->pModel->panes.Count(); ++pi )
	{
		if ( pInst->pModel->panes[pi].center.DistTo( localPos ) <= radius + 80.0f )
		{
			BreakGlassPaneCells( pInst, pi, localPos, radius * 0.65f );
			SendGlassPaneMsg( pVeh, pi, RVB_GLASS_KIND_BLAST, pInst->paneCells[pi], NULL );
		}
	}
}

void RVB_GlassOnCrash( RVBGlassInstance_t *pInst, CRVBBase *pVeh, const Vector &worldPos, float speedMs )
{
	if ( !pInst || !pInst->pModel || !pVeh || speedMs < 6.0f )
		return;

	Vector localPos;
	pVeh->WorldToEntitySpace( worldPos, &localPos );
	float hitRadius = clamp( speedMs * 2.5f, 18.0f, 70.0f );
	for ( int pi = 0; pi < pInst->pModel->panes.Count(); ++pi )
	{
		if ( pInst->pModel->panes[pi].center.DistTo( localPos ) <= hitRadius + 30.0f )
		{
			BreakGlassPaneCells( pInst, pi, localPos, hitRadius );
			SendGlassPaneMsg( pVeh, pi, RVB_GLASS_KIND_BLOW, pInst->paneCells[pi], NULL );
		}
	}
}

bool RVB_GlassRepairAll( RVBGlassInstance_t *pInst, CRVBBase *pVeh )
{
	if ( !pInst || !pInst->pModel || !pVeh )
		return false;

	bool any = ( pInst->spiderHits.Count() > 0 );
	for ( int pi = 0; pi < pInst->paneCells.Count(); ++pi )
	{
		bool paneDamaged = false;
		for ( int ci = 0; ci < pInst->paneCells[pi].Count(); ++ci )
		{
			if ( pInst->paneCells[pi][ci] != RVB_GLASS_INTACT )
			{
				pInst->paneCells[pi][ci] = RVB_GLASS_INTACT;
				paneDamaged = true;
				any = true;
			}
		}
		if ( paneDamaged )
		{
			SendGlassPaneMsg( pVeh, pi, RVB_GLASS_KIND_REPAIR, pInst->paneCells[pi], NULL );
		}
	}
	if ( pInst->spiderHits.Count() > 0 )
	{
		pInst->spiderHits.RemoveAll();
		SendGlassHitMsg( pVeh, 0, vec3_origin, NULL );
	}
	return any;
}

void RVB_GlassSendSnapshot( RVBGlassInstance_t *pInst, CRVBBase *pVeh, CBasePlayer *pPlayer )
{
	if ( !pInst || !pInst->pModel || !pVeh )
		return;

	for ( int pi = 0; pi < pInst->paneCells.Count(); ++pi )
	{
		bool damaged = false;
		for ( int ci = 0; ci < pInst->paneCells[pi].Count(); ++ci )
		{
			if ( pInst->paneCells[pi][ci] != RVB_GLASS_INTACT )
			{
				damaged = true;
				break;
			}
		}
		if ( damaged )
		{
			SendGlassPaneMsg( pVeh, pi, RVB_GLASS_KIND_SYNC, pInst->paneCells[pi], pPlayer );
		}
	}

	for ( int hi = 0; hi < pInst->spiderHits.Count(); ++hi )
	{
		SendGlassHitMsg( pVeh, pInst->spiderHits[hi].paneIdx1Based, pInst->spiderHits[hi].localPos, pPlayer );
	}
}
#endif
