//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Client-side tire skidmark ring buffer rendered as unlit translucent
//          decal quads in DrawTranslucentRenderables.
//
//=============================================================================//
#include "cbase.h"
#include "c_rvb_skidmarks.h"
#include "rvb/rvb_shareddefs.h"
#include "materialsystem/imaterial.h"
#include "materialsystem/imesh.h"
#include "materialsystem/imaterialsystem.h"
#include "KeyValues.h"

#include "tier0/memdbgon.h"

#define RVB_MAX_SKID_SEGMENTS	3000
#define RVB_SKID_LIFETIME		60.0f
#define RVB_SKID_MIN_STEP		6.0f

struct RVBSkidSeg_t
{
	Vector p1, p2, p3, p4;
	float a1, a2;
	float time;
};

struct RVBSkidLast_t
{
	int key;
	Vector pos;
	Vector l, r;
	float a;
};

static RVBSkidSeg_t s_SkidSegs[RVB_MAX_SKID_SEGMENTS];
static int s_nSkidHead = 0;
static int s_nSkidCount = 0;
static CUtlVector<RVBSkidLast_t> s_SkidLast;
static CMaterialReference s_SkidMaterial;

static void EnsureSkidMaterial()
{
	if ( s_SkidMaterial.IsValid() )
		return;

	KeyValues *kv = new KeyValues( "UnlitGeneric" );
	kv->SetString( "$basetexture", "color/white" );
	kv->SetInt( "$vertexcolor", 1 );
	kv->SetInt( "$vertexalpha", 1 );
	kv->SetInt( "$translucent", 1 );
	kv->SetInt( "$decal", 1 );
	s_SkidMaterial.Init( "rvb_skidmark_mat", TEXTURE_GROUP_CLIENT_EFFECTS, kv );
}

static int MakeSkidKey( C_BaseEntity *pVeh, int wheelIdx )
{
	return ( pVeh ? pVeh->entindex() : 0 ) * 32 + wheelIdx;
}

static int FindLastSkidIdx( int key )
{
	for ( int i = 0; i < s_SkidLast.Count(); ++i )
	{
		if ( s_SkidLast[i].key == key )
			return i;
	}
	return -1;
}

void RVB_BreakSkidmark( C_BaseEntity *pVeh, int wheelIdx )
{
	int idx = FindLastSkidIdx( MakeSkidKey( pVeh, wheelIdx ) );
	if ( idx >= 0 )
		s_SkidLast.Remove( idx );
}

void RVB_EmitSkidmark( C_BaseEntity *pVeh, int wheelIdx, const Vector &pos, const Vector &normal, const Vector &fwd, float width, float intensity )
{
	if ( !rvb_skidmarks.GetBool() || !pVeh )
		return;

	int key = MakeSkidKey( pVeh, wheelIdx );
	int idx = FindLastSkidIdx( key );

	Vector dir = fwd;
	bool hasPrev = false;
	if ( idx >= 0 )
	{
		Vector d = pos - s_SkidLast[idx].pos;
		float d2 = d.LengthSqr();
		if ( d2 < ( RVB_SKID_MIN_STEP * RVB_SKID_MIN_STEP ) )
			return;
		if ( d2 <= ( 200.0f * 200.0f ) )
		{
			dir = d;
			dir.NormalizeInPlace();
			hasPrev = true;
		}
	}

	Vector side = dir.Cross( normal );
	if ( side.LengthSqr() < 1e-6f )
		side = Vector( 0, 1, 0 );
	side.NormalizeInPlace();
	side *= ( width * 0.5f );

	Vector raised = pos + normal * 0.35f;
	Vector l = raised - side;
	Vector r = raised + side;

	if ( hasPrev && idx >= 0 )
	{
		RVBSkidSeg_t &seg = s_SkidSegs[s_nSkidHead];
		seg.p1 = s_SkidLast[idx].l;
		seg.p2 = s_SkidLast[idx].r;
		seg.p3 = r;
		seg.p4 = l;
		seg.a1 = s_SkidLast[idx].a;
		seg.a2 = intensity;
		seg.time = gpGlobals->curtime;

		s_nSkidHead = ( s_nSkidHead + 1 ) % RVB_MAX_SKID_SEGMENTS;
		if ( s_nSkidCount < RVB_MAX_SKID_SEGMENTS )
			s_nSkidCount++;
	}

	if ( idx < 0 )
		idx = s_SkidLast.AddToTail();
	s_SkidLast[idx].key = key;
	s_SkidLast[idx].pos = pos;
	s_SkidLast[idx].l = l;
	s_SkidLast[idx].r = r;
	s_SkidLast[idx].a = intensity;
}

void RVB_DrawSkidmarks()
{
	if ( !rvb_skidmarks.GetBool() || s_nSkidCount <= 0 )
		return;

	EnsureSkidMaterial();
	if ( !s_SkidMaterial.IsValid() )
		return;

	float now = gpGlobals->curtime;
	int liveCount = 0;
	for ( int i = 0; i < s_nSkidCount; ++i )
	{
		if ( ( now - s_SkidSegs[i].time ) < RVB_SKID_LIFETIME )
			liveCount++;
	}
	if ( liveCount <= 0 )
		return;

	CMatRenderContextPtr pRenderContext( materials );
	pRenderContext->Bind( s_SkidMaterial );

	IMesh *pMesh = pRenderContext->GetDynamicMesh( true );
	CMeshBuilder meshBuilder;
	meshBuilder.Begin( pMesh, MATERIAL_QUADS, liveCount );

	for ( int i = 0; i < s_nSkidCount; ++i )
	{
		const RVBSkidSeg_t &s = s_SkidSegs[i];
		float age = now - s.time;
		if ( age >= RVB_SKID_LIFETIME )
			continue;

		float f = 1.0f - age / RVB_SKID_LIFETIME;
		byte a1 = (byte)clamp( 170.0f * s.a1 * f, 0.0f, 255.0f );
		byte a2 = (byte)clamp( 170.0f * s.a2 * f, 0.0f, 255.0f );

		meshBuilder.Position3fv( s.p1.Base() );
		meshBuilder.Color4ub( 15, 15, 15, a1 );
		meshBuilder.AdvanceVertex();

		meshBuilder.Position3fv( s.p2.Base() );
		meshBuilder.Color4ub( 15, 15, 15, a1 );
		meshBuilder.AdvanceVertex();

		meshBuilder.Position3fv( s.p3.Base() );
		meshBuilder.Color4ub( 15, 15, 15, a2 );
		meshBuilder.AdvanceVertex();

		meshBuilder.Position3fv( s.p4.Base() );
		meshBuilder.Color4ub( 15, 15, 15, a2 );
		meshBuilder.AdvanceVertex();
	}

	meshBuilder.End();
	pMesh->Draw();
}

void RVB_ClearSkidmarks()
{
	s_nSkidHead = 0;
	s_nSkidCount = 0;
	s_SkidLast.RemoveAll();
}

CON_COMMAND( rvb_clear_skidmarks, "Clear all RVB tire skidmarks" )
{
	RVB_ClearSkidmarks();
}
