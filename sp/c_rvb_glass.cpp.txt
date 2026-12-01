//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Client-side breakable vehicle glass usermessage handlers, mesh
//          drawing, spiderweb marks, and glass break sound/shard FX.
//
//=============================================================================//
#include "cbase.h"
#include "c_rvb_glass.h"
#include "c_rvb_base.h"
#include "hud_macros.h"
#include "usermessages.h"
#include "particles_simple.h"
#include "engine/IEngineSound.h"
#include "materialsystem/imaterial.h"
#include "materialsystem/imesh.h"
#include "KeyValues.h"

#include "tier0/memdbgon.h"

static CMaterialReference s_MatGlassClean;
static CMaterialReference s_MatGlassCrack;
static CMaterialReference s_MatGlassHit[5];
static bool s_GlassMatsInit = false;

static const char *s_GlassFlecks[3] = {
	"effects/fleck_glass1",
	"effects/fleck_glass2",
	"effects/fleck_glass3"
};

static void EnsureGlassMaterials()
{
	if ( s_GlassMatsInit )
		return;
	s_GlassMatsInit = true;

	{
		KeyValues *kv = new KeyValues( "UnlitGeneric" );
		kv->SetString( "$basetexture", "color/white" );
		kv->SetInt( "$translucent", 1 );
		kv->SetInt( "$vertexcolor", 1 );
		kv->SetInt( "$vertexalpha", 1 );
		kv->SetString( "$envmap", "env_cubemap" );
		kv->SetString( "$envmaptint", "[0.12 0.13 0.13]" );
		kv->SetInt( "$envmapfresnel", 1 );
		kv->SetInt( "$nocull", 1 );
		s_MatGlassClean.Init( "rvb_glass_clean_mat", TEXTURE_GROUP_CLIENT_EFFECTS, kv );
	}
	{
		KeyValues *kv = new KeyValues( "UnlitGeneric" );
		kv->SetString( "$basetexture", "glass/glasswindowbreak070b" );
		kv->SetInt( "$translucent", 1 );
		kv->SetInt( "$vertexcolor", 1 );
		kv->SetInt( "$vertexalpha", 1 );
		kv->SetInt( "$nocull", 1 );
		s_MatGlassCrack.Init( "rvb_glass_crack_mat", TEXTURE_GROUP_CLIENT_EFFECTS, kv );
	}
	for ( int k = 0; k < 5; ++k )
	{
		char tex[64], name[64];
		Q_snprintf( tex, sizeof( tex ), "decals/glass/shot%d", k + 1 );
		Q_snprintf( name, sizeof( name ), "rvb_glass_hit_%d", k + 1 );
		KeyValues *kv = new KeyValues( "Modulate" );
		kv->SetString( "$basetexture", tex );
		kv->SetInt( "$mod2x", 1 );
		kv->SetInt( "$nocull", 1 );
		s_MatGlassHit[k].Init( name, TEXTURE_GROUP_CLIENT_EFFECTS, kv );
	}
}

void RVB_GlassClientInit( C_RVBBase *pVeh, RVBGlassClientState_t &state, const char *modelName )
{
	state.pModel = RVB_GetBuiltGlassModel( modelName );
	state.hits.RemoveAll();
	state.paneCells.RemoveAll();
	if ( !state.pModel )
		return;

	int nPanes = state.pModel->panes.Count();
	state.paneCells.SetSize( nPanes );
	for ( int pi = 0; pi < nPanes; ++pi )
	{
		int nCells = state.pModel->panes[pi].cells.Count();
		state.paneCells[pi].SetSize( nCells );
		Q_memset( state.paneCells[pi].Base(), RVB_GLASS_INTACT, nCells );
	}
}

static void EmitGlassFlecks( C_RVBBase *pVeh, const Vector &worldPos, const Vector &worldNormal, int count, float minSz, float maxSz, float minLife, float maxLife )
{
	if ( RVB_GetEffectsLevel() <= 0 )
		return;

	CSmartPtr<CSimpleEmitter> pEm = CSimpleEmitter::Create( "rvb_glass_fleck" );
	if ( !pEm.IsValid() )
		return;
	pEm->SetSortOrigin( worldPos );

	Vector vehVel = pVeh->GetAbsVelocity();
	for ( int i = 0; i < count; ++i )
	{
		PMaterialHandle hMat = pEm->GetPMaterial( s_GlassFlecks[RandomInt( 0, 2 )] );
		SimpleParticle *p = (SimpleParticle *)pEm->AddParticle( sizeof( SimpleParticle ), hMat, worldPos );
		if ( p )
		{
			p->m_Pos = worldPos;
			p->m_vecVelocity = vehVel + worldNormal * RandomFloat( -60.0f, 60.0f ) + RandomVector( -50.0f, 50.0f ) + Vector( 0, 0, RandomFloat( 10.0f, 60.0f ) );
			p->m_flDieTime = RandomFloat( minLife, maxLife );
			p->m_flLifetime = 0.0f;
			p->m_uchStartAlpha = 255;
			p->m_uchEndAlpha = 0;
			float sz = RandomFloat( minSz, maxSz );
			p->m_uchStartSize = (byte)clamp( sz * 4.0f, 1.0f, 255.0f );
			p->m_uchEndSize = p->m_uchStartSize;
			p->m_flRoll = RandomFloat( 0.0f, 360.0f );
			p->m_flRollDelta = RandomFloat( -8.0f, 8.0f );
			p->m_uchColor[0] = 220;
			p->m_uchColor[1] = 235;
			p->m_uchColor[2] = 235;
			p->m_iFlags = 0;
		}
	}
}

static void SpawnPaneBreakFX( C_RVBBase *pVeh, const RVBGlassBuiltModel_t *pModel, int pi, const CUtlVector<byte> &oldCells, const CUtlVector<byte> &newCells, int kind )
{
	if ( kind == RVB_GLASS_KIND_REPAIR || kind == RVB_GLASS_KIND_SYNC )
		return;

	const RVBGlassBuiltPane_t &pane = pModel->panes[pi];
	int gone = 0, cracked = 0;
	Vector sum = vec3_origin;

	for ( int k = 0; k < pane.cells.Count(); ++k )
	{
		byte b = ( k < oldCells.Count() ) ? oldCells[k] : RVB_GLASS_INTACT;
		byte a = ( k < newCells.Count() ) ? newCells[k] : RVB_GLASS_INTACT;
		if ( a == RVB_GLASS_GONE && b != RVB_GLASS_GONE )
		{
			gone++;
			sum += pane.cells[k].center;
		}
		else if ( a == RVB_GLASS_CRACKED && b == RVB_GLASS_INTACT )
		{
			cracked++;
		}
	}

	if ( gone == 0 && cracked == 0 )
		return;

	Vector localCtr = ( gone > 0 ) ? ( sum / (float)gone ) : pane.center;
	Vector wp;
	pVeh->EntityToWorldSpace( localCtr, &wp );

	CLocalPlayerFilter filter;
	char snd[96];
	if ( gone > (int)( pane.cells.Count() * 0.4f ) )
	{
		Q_snprintf( snd, sizeof( snd ), "physics/glass/glass_largesheet_break%d.wav", RandomInt( 1, 3 ) );
		C_BaseEntity::EmitSound( filter, SOUND_FROM_WORLD, snd, &wp );
	}
	else if ( gone > 0 )
	{
		Q_snprintf( snd, sizeof( snd ), "physics/glass/glass_impact_bullet%d.wav", RandomInt( 1, 4 ) );
		C_BaseEntity::EmitSound( filter, SOUND_FROM_WORLD, snd, &wp );
	}
	else
	{
		Q_snprintf( snd, sizeof( snd ), "physics/glass/glass_impact_bullet%d.wav", RandomInt( 1, 4 ) );
		C_BaseEntity::EmitSound( filter, SOUND_FROM_WORLD, snd, &wp );
	}

	if ( gone > 0 )
	{
		Vector worldNrm;
		VectorRotate( pane.normal, pVeh->EntityToWorldTransform(), worldNrm );
		int shards = MIN( gone, 24 );
		EmitGlassFlecks( pVeh, wp, worldNrm, shards, 0.8f, 2.0f, 1.0f, 2.2f );
	}
}

void RVB_GlassClientDraw( C_RVBBase *pVeh, RVBGlassClientState_t &state )
{
	if ( !rvb_glass.GetBool() || !pVeh || !state.pModel || pVeh->IsDormant() )
		return;

	EnsureGlassMaterials();

	float now = gpGlobals->curtime;
	if ( now >= state.nextLitTime )
	{
		state.nextLitTime = now + 0.25f;
		// Approximate ambient lighting around cab roof
		Vector light = engine->GetLightForPoint( pVeh->WorldSpaceCenter() + Vector( 0, 0, 30.0f ), true );
		float avg = ( light.x + light.y + light.z ) * ( 1.0f / 3.0f );
		state.cachedLit = clamp( 0.35f + avg * 1.25f, 0.3f, 0.95f );
	}

	byte litMod = (byte)( state.cachedLit * 255.0f );
	const matrix3x4_t &xform = pVeh->EntityToWorldTransform();

	CMatRenderContextPtr pRenderContext( materials );
	pRenderContext->MatrixMode( MATERIAL_MODEL );
	pRenderContext->PushMatrix();
	pRenderContext->LoadMatrix( xform );

	// 1. Clean tinted glass triangles (all intact or cracked cells)
	int cleanTris = 0;
	int crackTris = 0;
	for ( int pi = 0; pi < state.pModel->panes.Count(); ++pi )
	{
		const RVBGlassBuiltPane_t &pane = state.pModel->panes[pi];
		const CUtlVector<byte> *pCells = ( pi < state.paneCells.Count() ) ? &state.paneCells[pi] : NULL;
		for ( int ci = 0; ci < pane.cells.Count(); ++ci )
		{
			byte v = ( pCells && ci < pCells->Count() ) ? (*pCells)[ci] : RVB_GLASS_INTACT;
			if ( v != RVB_GLASS_GONE )
				cleanTris++;
			if ( v == RVB_GLASS_CRACKED )
				crackTris++;
		}
	}

	if ( cleanTris > 0 && s_MatGlassClean.IsValid() )
	{
		pRenderContext->Bind( s_MatGlassClean );
		IMesh *pMesh = pRenderContext->GetDynamicMesh( true );
		CMeshBuilder mb;
		mb.Begin( pMesh, MATERIAL_TRIANGLES, cleanTris );

		byte r = (byte)( ( 42 * litMod ) / 255 );
		byte g = (byte)( ( 50 * litMod ) / 255 );
		byte b = (byte)( ( 48 * litMod ) / 255 );
		byte a = 120;

		for ( int pi = 0; pi < state.pModel->panes.Count(); ++pi )
		{
			const RVBGlassBuiltPane_t &pane = state.pModel->panes[pi];
			const CUtlVector<byte> *pCells = ( pi < state.paneCells.Count() ) ? &state.paneCells[pi] : NULL;
			for ( int ci = 0; ci < pane.cells.Count(); ++ci )
			{
				byte v = ( pCells && ci < pCells->Count() ) ? (*pCells)[ci] : RVB_GLASS_INTACT;
				if ( v == RVB_GLASS_GONE )
					continue;
				const RVBGlassCell_t &cl = pane.cells[ci];
				const Vector pts[3] = { cl.a, cl.b, cl.c };
				for ( int k = 0; k < 3; ++k )
				{
					mb.Position3fv( pts[k].Base() );
					mb.TexCoord2f( 0, pts[k].Dot( pane.e1 ) / 40.0f, pts[k].Dot( pane.e2 ) / 40.0f );
					mb.Color4ub( r, g, b, a );
					mb.AdvanceVertex();
				}
			}
		}

		mb.End();
		pMesh->Draw();
	}

	// 2. Cracked glass overlay
	if ( crackTris > 0 && s_MatGlassCrack.IsValid() )
	{
		pRenderContext->Bind( s_MatGlassCrack );
		IMesh *pMesh = pRenderContext->GetDynamicMesh( true );
		CMeshBuilder mb;
		mb.Begin( pMesh, MATERIAL_TRIANGLES, crackTris );

		byte r = (byte)( ( 150 * litMod ) / 255 );
		byte g = (byte)( ( 158 * litMod ) / 255 );
		byte b = (byte)( ( 156 * litMod ) / 255 );
		byte a = 205;

		for ( int pi = 0; pi < state.pModel->panes.Count(); ++pi )
		{
			const RVBGlassBuiltPane_t &pane = state.pModel->panes[pi];
			const CUtlVector<byte> *pCells = ( pi < state.paneCells.Count() ) ? &state.paneCells[pi] : NULL;
			for ( int ci = 0; ci < pane.cells.Count(); ++ci )
			{
				byte v = ( pCells && ci < pCells->Count() ) ? (*pCells)[ci] : RVB_GLASS_INTACT;
				if ( v != RVB_GLASS_CRACKED )
					continue;
				const RVBGlassCell_t &cl = pane.cells[ci];
				const Vector pts[3] = { cl.a, cl.b, cl.c };
				for ( int k = 0; k < 3; ++k )
				{
					mb.Position3fv( pts[k].Base() );
					mb.TexCoord2f( 0, pts[k].Dot( pane.e1 ) / 40.0f, pts[k].Dot( pane.e2 ) / 40.0f );
					mb.Color4ub( r, g, b, a );
					mb.AdvanceVertex();
				}
			}
		}

		mb.End();
		pMesh->Draw();
	}

	// 3. Bullet marks on bulletproof panes
	for ( int hi = 0; hi < state.hits.Count(); ++hi )
	{
		const RVBGlassClientHit_t &hit = state.hits[hi];
		int pi = hit.paneIdx1Based - 1;
		if ( pi < 0 || pi >= state.pModel->panes.Count() )
			continue;
		const RVBGlassBuiltPane_t &pane = state.pModel->panes[pi];
		if ( !s_MatGlassHit[hit.matIdx].IsValid() )
			continue;

		float half = hit.size * 0.5f;
		float rad = DEG2RAD( hit.rot );
		float c = cosf( rad ), s = sinf( rad );
		Vector u = pane.e1 * c + pane.e2 * s;
		Vector v = pane.e2 * c - pane.e1 * s;
		Vector center = hit.localPos + pane.normal * 0.08f;

		pRenderContext->Bind( s_MatGlassHit[hit.matIdx] );
		IMesh *pMesh = pRenderContext->GetDynamicMesh( true );
		CMeshBuilder mb;
		mb.Begin( pMesh, MATERIAL_QUADS, 1 );

		Vector corners[4] = {
			center - u * half - v * half,
			center + u * half - v * half,
			center + u * half + v * half,
			center - u * half + v * half
		};
		float uvs[4][2] = { {0,0}, {1,0}, {1,1}, {0,1} };
		for ( int k = 0; k < 4; ++k )
		{
			mb.Position3fv( corners[k].Base() );
			mb.TexCoord2f( 0, uvs[k][0], uvs[k][1] );
			mb.Color4ub( 255, 255, 255, 255 );
			mb.AdvanceVertex();
		}

		mb.End();
		pMesh->Draw();
	}

	pRenderContext->PopMatrix();
}

void RVB_GlassClientDrawAll()
{
	const CUtlVector<C_RVBBase *> &vehs = C_RVBBase::GetAllClientVehicles();
	for ( int i = 0; i < vehs.Count(); ++i )
	{
		C_RVBBase *pVeh = vehs[i];
		if ( pVeh && pVeh->GetLOD() <= 2 )
			RVB_GlassClientDraw( pVeh, pVeh->GetGlassClientState() );
	}
}

//-----------------------------------------------------------------------------
// UserMessages from Server
//-----------------------------------------------------------------------------
void __MsgFunc_RVBGlassHit( bf_read &msg )
{
	int entIdx = msg.ReadShort();
	int pi = msg.ReadByte();
	Vector lp;
	msg.ReadBitVec3Coord( lp );

	C_RVBBase *pVeh = dynamic_cast<C_RVBBase *>( ClientEntityList().GetEnt( entIdx ) );
	if ( !pVeh )
		return;

	RVBGlassClientState_t &st = pVeh->GetGlassClientState();
	if ( pi == 0 )
	{
		st.hits.RemoveAll();
		return;
	}

	if ( st.hits.Count() >= RVB_MAX_GLASS_HITS )
		st.hits.Remove( 0 );

	RVBGlassClientHit_t h;
	h.paneIdx1Based = pi;
	h.localPos = lp;
	h.matIdx = RandomInt( 0, 4 );
	h.size = RandomFloat( 3.5f, 5.0f );
	h.rot = RandomFloat( 0.0f, 360.0f );
	st.hits.AddToTail( h );

	Vector wp;
	pVeh->EntityToWorldSpace( lp, &wp );
	CLocalPlayerFilter filter;
	char snd[96];
	Q_snprintf( snd, sizeof( snd ), "physics/glass/glass_impact_bullet%d.wav", RandomInt( 1, 4 ) );
	C_BaseEntity::EmitSound( filter, SOUND_FROM_WORLD, snd, &wp );
	EmitGlassFlecks( pVeh, wp, Vector( 0, 0, 1 ), 4, 0.4f, 1.0f, 0.6f, 1.2f );
}

void __MsgFunc_RVBGlassPane( bf_read &msg )
{
	int entIdx = msg.ReadShort();
	int pi1Based = msg.ReadByte();
	int kind = msg.ReadByte();
	int totalCells = msg.ReadShort();
	int byteOffset = msg.ReadShort();
	int chunkLen = msg.ReadByte();

	byte buf[256];
	int readLen = MIN( chunkLen, (int)sizeof( buf ) );
	for ( int k = 0; k < readLen; ++k )
		buf[k] = (byte)msg.ReadByte();

	C_RVBBase *pVeh = dynamic_cast<C_RVBBase *>( ClientEntityList().GetEnt( entIdx ) );
	if ( !pVeh )
		return;

	RVBGlassClientState_t &st = pVeh->GetGlassClientState();
	if ( !st.pModel && pVeh->GetSpec() )
		RVB_GlassClientInit( pVeh, st, pVeh->GetSpec()->model );
	if ( !st.pModel )
		return;

	int pi = pi1Based - 1;
	if ( pi < 0 || pi >= st.pModel->panes.Count() || pi >= st.paneCells.Count() )
		return;

	CUtlVector<byte> before;
	before.CopyArray( st.paneCells[pi].Base(), st.paneCells[pi].Count() );

	if ( st.paneCells[pi].Count() != totalCells )
		st.paneCells[pi].SetSize( totalCells );

	for ( int b = 0; b < readLen; ++b )
	{
		for ( int sub = 0; sub < 4; ++sub )
		{
			int ci = ( byteOffset + b ) * 4 + sub;
			if ( ci >= totalCells )
				break;
			byte val = ( buf[b] >> ( sub * 2 ) ) & 0x03;
			st.paneCells[pi][ci] = val;
		}
	}

	SpawnPaneBreakFX( pVeh, st.pModel, pi, before, st.paneCells[pi], kind );
}

class CRVBGlassMsgRegister : public CAutoGameSystem
{
public:
	CRVBGlassMsgRegister() : CAutoGameSystem( "CRVBGlassMsgRegister" ) {}
	virtual bool Init()
	{
		HOOK_MESSAGE( RVBGlassHit );
		HOOK_MESSAGE( RVBGlassPane );
		return true;
	}
};
static CRVBGlassMsgRegister s_RVBGlassMsgRegister;
