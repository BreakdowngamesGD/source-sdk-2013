//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: One-time asynchronous 3D-to-VTF/VMT spawnicon baker for .mdl files.
//
//=============================================================================//

#include "cbase.h"
#include "spawnicon_baker.h"

#include "tier1/strtools.h"
#include "tier1/utlbuffer.h"
#include "tier1/KeyValues.h"
#include "filesystem.h"
#include "materialsystem/imaterialsystem.h"
#include "materialsystem/itexture.h"
#include "materialsystem/imaterial.h"
#include "istudiorender.h"
#include "engine/ivmodelinfo.h"
#include "datacache/imdlcache.h"
#include "vtf/vtf.h"
#include "studio.h"
#include "mathlib/vmatrix.h"
#include "mathlib/lightdesc.h"
#include "bone_setup.h"
#include "convar.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

static ConVar gm_spawnicon_bakes_per_frame( "gm_spawnicon_bakes_per_frame", "2", FCVAR_ARCHIVE, "Maximum number of spawnicons baked per frame inside PostRender.", true, 1, true, 4 );
static ConVar gm_spawnicon_fov( "gm_spawnicon_fov", "28.0", FCVAR_ARCHIVE, "Horizontal/vertical FOV in degrees used when baking 3D spawnicons." );

static CSpawnIconBaker g_SpawnIconBaker;

CSpawnIconBaker &SpawnIconBaker()
{
	return g_SpawnIconBaker;
}

//-----------------------------------------------------------------------------
// Purpose: Normalize slashes and strip leading/trailing junk on model paths.
//-----------------------------------------------------------------------------
static void NormalizeModelPath( const char *pszIn, char *pszOut, int nOutSize )
{
	if ( !pszIn || !pszIn[0] )
	{
		pszOut[0] = '\0';
		return;
	}

	V_strncpy( pszOut, pszIn, nOutSize );
	V_FixSlashes( pszOut, '/' );
	V_strlower( pszOut );
}

static void StripExtensionSafe( const char *pszIn, char *pszOut, int nOutSize )
{
	V_strncpy( pszOut, pszIn, nOutSize );
	V_StripExtension( pszOut, pszOut, nOutSize );
}

//-----------------------------------------------------------------------------
// Purpose: Constructor / Destructor
//-----------------------------------------------------------------------------
CSpawnIconBaker::CSpawnIconBaker()
	: m_bInitialized( false ),
	  m_bRenderTargetFailed( false )
{
}

CSpawnIconBaker::~CSpawnIconBaker()
{
	Shutdown();
}

void CSpawnIconBaker::Init()
{
	m_bInitialized = true;
	m_bRenderTargetFailed = false;
}

void CSpawnIconBaker::Shutdown()
{
	ClearQueue();
	m_ActiveListeners.Purge();
	ReleaseRenderTarget();
	m_bInitialized = false;
}

void CSpawnIconBaker::ClearQueue()
{
	m_Queue.Purge();
}

//-----------------------------------------------------------------------------
// Purpose: Path construction helpers
//-----------------------------------------------------------------------------
void CSpawnIconBaker::GetMaterialNameForModel( const char *pszModelPath, char *pszOut, int nOutSize )
{
	char szClean[MAX_PATH];
	NormalizeModelPath( pszModelPath, szClean, sizeof( szClean ) );

	char szNoExt[MAX_PATH];
	StripExtensionSafe( szClean, szNoExt, sizeof( szNoExt ) );

	Q_snprintf( pszOut, nOutSize, "spawnicons/%s", szNoExt );
}

void CSpawnIconBaker::GetVMTPathForModel( const char *pszModelPath, char *pszOut, int nOutSize )
{
	char szMatName[MAX_PATH];
	GetMaterialNameForModel( pszModelPath, szMatName, sizeof( szMatName ) );
	Q_snprintf( pszOut, nOutSize, "materials/%s.vmt", szMatName );
}

void CSpawnIconBaker::GetVTFPathForModel( const char *pszModelPath, char *pszOut, int nOutSize )
{
	char szMatName[MAX_PATH];
	GetMaterialNameForModel( pszModelPath, szMatName, sizeof( szMatName ) );
	Q_snprintf( pszOut, nOutSize, "materials/%s.vtf", szMatName );
}

bool CSpawnIconBaker::HasCachedIcon( const char *pszModelPath ) const
{
	if ( !pszModelPath || !pszModelPath[0] || !g_pFullFileSystem )
		return false;

	char szVmtPath[MAX_PATH];
	GetVMTPathForModel( pszModelPath, szVmtPath, sizeof( szVmtPath ) );

	return g_pFullFileSystem->FileExists( szVmtPath, "MOD" );
}

//-----------------------------------------------------------------------------
// Purpose: Enqueues a model path for off-screen baking if not already cached.
//-----------------------------------------------------------------------------
void CSpawnIconBaker::RequestIconBake( const char *pszModelPath, ISpawnIconBakeListener *pListener, bool bForceRebuild )
{
	if ( !pszModelPath || !pszModelPath[0] )
		return;

	if ( pListener && m_ActiveListeners.Find( pListener ) == -1 )
	{
		m_ActiveListeners.AddToTail( pListener );
	}

	char szNormPath[MAX_PATH];
	NormalizeModelPath( pszModelPath, szNormPath, sizeof( szNormPath ) );

	if ( !bForceRebuild && HasCachedIcon( szNormPath ) )
	{
		if ( pListener )
		{
			char szMatName[MAX_PATH];
			GetMaterialNameForModel( szNormPath, szMatName, sizeof( szMatName ) );
			pListener->OnSpawnIconBaked( szNormPath, szMatName, true );
		}
		return;
	}

	// Coalesce duplicate requests already waiting in the queue
	for ( int i = 0; i < m_Queue.Count(); ++i )
	{
		if ( Q_stricmp( m_Queue[i].szModelPath, szNormPath ) == 0 )
		{
			if ( bForceRebuild )
			{
				m_Queue[i].bForceRebuild = true;
			}
			if ( pListener && m_Queue[i].Listeners.Find( pListener ) == -1 )
			{
				m_Queue[i].Listeners.AddToTail( pListener );
			}
			return;
		}
	}

	int nIdx = m_Queue.AddToTail();
	BakeRequest_t &req = m_Queue[nIdx];
	V_strncpy( req.szModelPath, szNormPath, sizeof( req.szModelPath ) );
	req.bForceRebuild = bForceRebuild;
	req.nRetryFrames = 0;
	if ( pListener )
	{
		req.Listeners.AddToTail( pListener );
	}
}

void CSpawnIconBaker::UnregisterListener( ISpawnIconBakeListener *pListener )
{
	if ( !pListener )
		return;

	m_ActiveListeners.FindAndRemove( pListener );

	for ( int i = 0; i < m_Queue.Count(); ++i )
	{
		m_Queue[i].Listeners.FindAndRemove( pListener );
	}
}

void CSpawnIconBaker::NotifyListeners( BakeRequest_t &req, const char *pszMaterialName, bool bSuccess )
{
	for ( int i = 0; i < req.Listeners.Count(); ++i )
	{
		ISpawnIconBakeListener *pListener = req.Listeners[i];
		if ( pListener && m_ActiveListeners.Find( pListener ) != -1 )
		{
			pListener->OnSpawnIconBaked( req.szModelPath, pszMaterialName, bSuccess );
		}
	}
}

//-----------------------------------------------------------------------------
// Purpose: Allocate dedicated 256x256 BGRA8888 render target with separate depth
//-----------------------------------------------------------------------------
bool CSpawnIconBaker::EnsureRenderTarget()
{
	if ( m_bRenderTargetFailed )
		return false;

	if ( !materials )
		return false;

	if ( m_RenderTarget.IsValid() && !IsErrorTexture( m_RenderTarget ) )
		return true;

	ITexture *pExisting = materials->FindTexture( SPAWNICON_RT_NAME, TEXTURE_GROUP_RENDER_TARGET, false );
	if ( pExisting && !IsErrorTexture( pExisting ) )
	{
		m_RenderTarget.Init( pExisting );
		return true;
	}

	materials->BeginRenderTargetAllocation();
	ITexture *pRT = materials->CreateNamedRenderTargetTextureEx(
		SPAWNICON_RT_NAME,
		SPAWNICON_RENDER_SIZE,
		SPAWNICON_RENDER_SIZE,
		RT_SIZE_OFFSCREEN,
		IMAGE_FORMAT_BGRA8888,
		MATERIAL_RT_DEPTH_SEPARATE,
		TEXTUREFLAGS_CLAMPS | TEXTUREFLAGS_CLAMPT | TEXTUREFLAGS_NOMIP,
		0
	);
	materials->EndRenderTargetAllocation();

	if ( !pRT || IsErrorTexture( pRT ) )
	{
		Warning( "CSpawnIconBaker: Failed to allocate render target %s (%dx%d).\n",
			SPAWNICON_RT_NAME, SPAWNICON_RENDER_SIZE, SPAWNICON_RENDER_SIZE );
		m_bRenderTargetFailed = true;
		return false;
	}

	m_RenderTarget.Init( pRT );
	return true;
}

void CSpawnIconBaker::ReleaseRenderTarget()
{
	m_RenderTarget.Shutdown();
}

//-----------------------------------------------------------------------------
// Purpose: Processes up to 1-2 queued icons per frame inside PostRender
//-----------------------------------------------------------------------------
void CSpawnIconBaker::ProcessQueue()
{
	if ( m_Queue.Count() == 0 )
		return;

	if ( !materials || !g_pStudioRender || !modelinfo || !mdlcache || !g_pFullFileSystem )
		return;

	if ( !EnsureRenderTarget() )
		return;

	int nMaxBakes = clamp( gm_spawnicon_bakes_per_frame.GetInt(), 1, 4 );
	int nBakedThisFrame = 0;

	while ( m_Queue.Count() > 0 && nBakedThisFrame < nMaxBakes )
	{
		BakeRequest_t& req = m_Queue[0];

		if ( !req.bForceRebuild && HasCachedIcon( req.szModelPath ) )
		{
			char szMatName[MAX_PATH];
			GetMaterialNameForModel( req.szModelPath, szMatName, sizeof( szMatName ) );
			NotifyListeners( req, szMatName, true );
			m_Queue.Remove( 0 );
			continue;
		}

		bool bStillLoading = false;
		bool bSuccess = BakeModelToDisk( req.szModelPath, bStillLoading );

		if (bStillLoading && req.nRetryFrames < 60)
		{
			// Model is asynchronously streaming in; rotate to back of queue and retry next frame
			req.nRetryFrames++;
			if (m_Queue.Count() > 1)
			{
				// Rebuild the request at the tail (CUtlVector can't be copied), then drop the head
				int nNew = m_Queue.AddToTail();
				BakeRequest_t& moved = m_Queue[nNew];
				BakeRequest_t& head = m_Queue[0];
				V_strncpy(moved.szModelPath, head.szModelPath, sizeof(moved.szModelPath));
				moved.bForceRebuild = head.bForceRebuild;
				moved.nRetryFrames = head.nRetryFrames;
				moved.Listeners.AddVectorToTail(head.Listeners);
				m_Queue.Remove(0);
			}
			break;
		}

		char szMatName[MAX_PATH];
		GetMaterialNameForModel( req.szModelPath, szMatName, sizeof( szMatName ) );

		if ( bSuccess )
		{
			materials->ReloadMaterials( szMatName );
		}

		NotifyListeners( req, szMatName, bSuccess );
		m_Queue.Remove( 0 );
		++nBakedThisFrame;
	}
}

//-----------------------------------------------------------------------------
// Purpose: Renders one studio model offscreen and writes .vtf + .vmt to disk
//-----------------------------------------------------------------------------
bool CSpawnIconBaker::BakeModelToDisk( const char *pszModelPath, bool &bOutStillLoading )
{
	bOutStillLoading = false;

	int nDynamicIdx = -1;
	const model_t *pModel = modelinfo->FindOrLoadModel( pszModelPath );
	if ( !pModel )
	{
		nDynamicIdx = modelinfo->RegisterDynamicModel( pszModelPath, true );
		if ( nDynamicIdx == -1 )
		{
			Warning( "CSpawnIconBaker: Unable to find or register model '%s'.\n", pszModelPath );
			return false;
		}

		if ( modelinfo->IsDynamicModelLoading( nDynamicIdx ) )
		{
			bOutStillLoading = true;
			modelinfo->ReleaseDynamicModel( nDynamicIdx );
			return false;
		}

		pModel = modelinfo->GetModel( nDynamicIdx );
	}

	if ( !pModel )
	{
		if ( nDynamicIdx != -1 )
			modelinfo->ReleaseDynamicModel( nDynamicIdx );
		return false;
	}

	MDLCACHE_CRITICAL_SECTION();

	studiohdr_t *pStudioHdr = modelinfo->GetStudiomodel( pModel );
	MDLHandle_t hMdl = modelinfo->GetCacheHandle( pModel );
	studiohwdata_t *pHardwareData = ( hMdl != MDLHANDLE_INVALID ) ? mdlcache->GetHardwareData( hMdl ) : NULL;

	if ( !pStudioHdr || !pHardwareData || pStudioHdr->numbones <= 0 )
	{
		if ( nDynamicIdx != -1 )
			modelinfo->ReleaseDynamicModel( nDynamicIdx );
		return false;
	}

	// Compute bounding sphere from model render bounds
	Vector vecMins, vecMaxs;
	modelinfo->GetModelRenderBounds( pModel, vecMins, vecMaxs );

	Vector vecCenter = ( vecMins + vecMaxs ) * 0.5f;
	Vector vecHalfExtents = ( vecMaxs - vecMins ) * 0.5f;
	float flRadius = vecHalfExtents.Length();
	if ( flRadius < 1.0f )
	{
		flRadius = 16.0f;
	}

	// Auto-frame camera so bounding sphere fills ~85% of the frame at FOV = 28 deg
	float flFovDeg = clamp( gm_spawnicon_fov.GetFloat(), 10.0f, 60.0f );
	float flHalfFovRad = DEG2RAD( flFovDeg * 0.5f );
	float flSinHalf = sinf( flHalfFovRad );
	if ( flSinHalf < 0.05f )
		flSinHalf = 0.05f;

	float flDistance = flRadius / ( 0.85f * flSinHalf );
	float flZNear = MAX( 1.0f, flDistance - flRadius * 2.5f );
	float flZFar = flDistance + flRadius * 3.0f;

	// Clean 3/4 isometric camera angle looking toward model center
	QAngle angCamera( 24.0f, 225.0f, 0.0f );
	Vector vecForward, vecRight, vecUp;
	AngleVectors( angCamera, &vecForward, &vecRight, &vecUp );
	Vector vecCamPos = vecCenter - vecForward * flDistance;

	// Build World-to-View matrix (X=Right, Y=Up, Z=-Forward)
	VMatrix matView;
	matView.Identity();
	matView.m[0][0] = vecRight.x;   matView.m[0][1] = vecRight.y;   matView.m[0][2] = vecRight.z;   matView.m[0][3] = -DotProduct( vecRight, vecCamPos );
	matView.m[1][0] = vecUp.x;      matView.m[1][1] = vecUp.y;      matView.m[1][2] = vecUp.z;      matView.m[1][3] = -DotProduct( vecUp, vecCamPos );
	matView.m[2][0] = -vecForward.x; matView.m[2][1] = -vecForward.y; matView.m[2][2] = -vecForward.z; matView.m[2][3] = DotProduct( vecForward, vecCamPos );
	matView.m[3][0] = 0.0f;         matView.m[3][1] = 0.0f;         matView.m[3][2] = 0.0f;         matView.m[3][3] = 1.0f;

	// Build bind-pose bone-to-world matrices from studiohdr_t hierarchy
	int nBoneCount = MIN( pStudioHdr->numbones, MAXSTUDIOBONES );
	matrix3x4_t boneToWorld[MAXSTUDIOBONES];
	for ( int i = 0; i < nBoneCount; ++i )
	{
		const mstudiobone_t *pBone = pStudioHdr->pBone( i );
		matrix3x4_t localTransform;
		QuaternionMatrix( pBone->quat, pBone->pos, localTransform );

		if ( pBone->parent == -1 || pBone->parent >= i )
		{
			MatrixCopy( localTransform, boneToWorld[i] );
		}
		else
		{
			ConcatTransforms( boneToWorld[pBone->parent], localTransform, boneToWorld[i] );
		}
	}

	// Prepare DrawModelInfo_t + 3-point neutral studio lighting
	DrawModelInfo_t drawInfo;
	memset( &drawInfo, 0, sizeof( drawInfo ) );
	drawInfo.m_pStudioHdr = pStudioHdr;
	drawInfo.m_pHardwareData = pHardwareData;
	drawInfo.m_Decals = STUDIORENDER_DECAL_INVALID;
	drawInfo.m_Skin = 0;
	drawInfo.m_Body = 0;
	drawInfo.m_HitboxSet = 0;
	drawInfo.m_pClientEntity = NULL;
	drawInfo.m_Lod = 0;
	drawInfo.m_pColorMeshes = NULL;
	drawInfo.m_bStaticLighting = false;

	// Neutral ambient cube: +X, -X, +Y, -Y, +Z, -Z
	drawInfo.m_vecAmbientCube[0].Init( 0.28f, 0.28f, 0.30f );
	drawInfo.m_vecAmbientCube[1].Init( 0.24f, 0.24f, 0.26f );
	drawInfo.m_vecAmbientCube[2].Init( 0.26f, 0.26f, 0.28f );
	drawInfo.m_vecAmbientCube[3].Init( 0.22f, 0.22f, 0.24f );
	drawInfo.m_vecAmbientCube[4].Init( 0.36f, 0.37f, 0.39f );
	drawInfo.m_vecAmbientCube[5].Init( 0.16f, 0.16f, 0.18f );

	// 3-point studio lighting (Key, Fill, Rim) initialized in-place on m_LocalLightDescs
	drawInfo.m_nLocalLightCount = 3;

	// 1. Key Light: warm neutral from upper front-right
	LightDesc_t &keyLight = drawInfo.m_LocalLightDescs[0];
	keyLight.m_Type = MATERIAL_LIGHT_DIRECTIONAL;
	keyLight.m_Color.Init( 0.95f, 0.93f, 0.90f );
	keyLight.m_Position.Init( 0.0f, 0.0f, 0.0f );
	keyLight.m_Direction.Init( 0.55f, -0.55f, -0.63f );
	VectorNormalize( keyLight.m_Direction );
	keyLight.m_Range = 0.0f;
	keyLight.m_Falloff = 1.0f;
	keyLight.m_Attenuation0 = 1.0f;
	keyLight.m_Attenuation1 = 0.0f;
	keyLight.m_Attenuation2 = 0.0f;
	keyLight.m_Theta = 0.0f;
	keyLight.m_Phi = 0.0f;
	keyLight.m_Flags = LIGHTTYPE_OPTIMIZATIONFLAGS_HAS_ATTENUATION0;
	keyLight.RecalculateDerivedValues();

	// 2. Fill Light: soft cool tint from opposite side
	LightDesc_t &fillLight = drawInfo.m_LocalLightDescs[1];
	fillLight.m_Type = MATERIAL_LIGHT_DIRECTIONAL;
	fillLight.m_Color.Init( 0.42f, 0.48f, 0.56f );
	fillLight.m_Position.Init( 0.0f, 0.0f, 0.0f );
	fillLight.m_Direction.Init( -0.75f, 0.45f, -0.35f );
	VectorNormalize( fillLight.m_Direction );
	fillLight.m_Range = 0.0f;
	fillLight.m_Falloff = 1.0f;
	fillLight.m_Attenuation0 = 1.0f;
	fillLight.m_Attenuation1 = 0.0f;
	fillLight.m_Attenuation2 = 0.0f;
	fillLight.m_Theta = 0.0f;
	fillLight.m_Phi = 0.0f;
	fillLight.m_Flags = LIGHTTYPE_OPTIMIZATIONFLAGS_HAS_ATTENUATION0;
	fillLight.RecalculateDerivedValues();

	// 3. Rim Light: crisp backlight separation
	LightDesc_t &rimLight = drawInfo.m_LocalLightDescs[2];
	rimLight.m_Type = MATERIAL_LIGHT_DIRECTIONAL;
	rimLight.m_Color.Init( 0.65f, 0.68f, 0.74f );
	rimLight.m_Position.Init( 0.0f, 0.0f, 0.0f );
	rimLight.m_Direction.Init( -0.40f, -0.60f, 0.68f );
	VectorNormalize( rimLight.m_Direction );
	rimLight.m_Range = 0.0f;
	rimLight.m_Falloff = 1.0f;
	rimLight.m_Attenuation0 = 1.0f;
	rimLight.m_Attenuation1 = 0.0f;
	rimLight.m_Attenuation2 = 0.0f;
	rimLight.m_Theta = 0.0f;
	rimLight.m_Phi = 0.0f;
	rimLight.m_Flags = LIGHTTYPE_OPTIMIZATIONFLAGS_HAS_ATTENUATION0;
	rimLight.RecalculateDerivedValues();

	// Render off-screen into _rt_SpawnIconBake
	CUtlVector< unsigned char > rgbaPixels;
	rgbaPixels.SetCount( SPAWNICON_RENDER_SIZE * SPAWNICON_RENDER_SIZE * 4 );

	{
		CMatRenderContextPtr pRenderContext( materials );

		Vector vecSavedToneMap = pRenderContext->GetToneMappingScaleLinear();
		MaterialFogMode_t savedFogMode = pRenderContext->GetFogMode();

		pRenderContext->PushRenderTargetAndViewport( m_RenderTarget, 0, 0, SPAWNICON_RENDER_SIZE, SPAWNICON_RENDER_SIZE );

		pRenderContext->ClearColor4ub( 0, 0, 0, 0 );
		pRenderContext->ClearBuffers( true, true, true );

		pRenderContext->FogMode( MATERIAL_FOG_NONE );
		pRenderContext->SetToneMappingScaleLinear( Vector( 1.0f, 1.0f, 1.0f ) );
		pRenderContext->DepthRange( 0.0f, 1.0f );
		pRenderContext->OverrideDepthEnable( false, true );
		pRenderContext->OverrideAlphaWriteEnable( true, true );
		pRenderContext->CullMode( MATERIAL_CULLMODE_CCW );

		pRenderContext->MatrixMode( MATERIAL_PROJECTION );
		pRenderContext->PushMatrix();
		pRenderContext->LoadIdentity();
		pRenderContext->PerspectiveX( flFovDeg, 1.0, flZNear, flZFar );

		pRenderContext->MatrixMode( MATERIAL_VIEW );
		pRenderContext->PushMatrix();
		pRenderContext->LoadMatrix( matView );

		pRenderContext->MatrixMode( MATERIAL_MODEL );
		pRenderContext->PushMatrix();
		pRenderContext->LoadIdentity();

		g_pStudioRender->SetViewState( vecCamPos, vecRight, vecUp, vecForward );
		g_pStudioRender->SetAmbientLightColors( drawInfo.m_vecAmbientCube );
		g_pStudioRender->SetLocalLights( drawInfo.m_nLocalLightCount, drawInfo.m_LocalLightDescs );

		static const float s_ColorWhite[3] = { 1.0f, 1.0f, 1.0f };
		g_pStudioRender->SetColorModulation( s_ColorWhite );
		g_pStudioRender->SetAlphaModulation( 1.0f );
		g_pStudioRender->ForcedMaterialOverride( NULL );

		DrawModelResults_t results;
		g_pStudioRender->DrawModel(
			&results,
			drawInfo,
			boneToWorld,
			NULL,
			NULL,
			vec3_origin,
			STUDIORENDER_DRAW_ENTIRE_MODEL | STUDIORENDER_DRAW_NO_SHADOWS
		);

		pRenderContext->OverrideAlphaWriteEnable( false, false );
		pRenderContext->ReadPixels( 0, 0, SPAWNICON_RENDER_SIZE, SPAWNICON_RENDER_SIZE, rgbaPixels.Base(), IMAGE_FORMAT_RGBA8888 );

		pRenderContext->MatrixMode( MATERIAL_MODEL );
		pRenderContext->PopMatrix();
		pRenderContext->MatrixMode( MATERIAL_VIEW );
		pRenderContext->PopMatrix();
		pRenderContext->MatrixMode( MATERIAL_PROJECTION );
		pRenderContext->PopMatrix();

		pRenderContext->SetToneMappingScaleLinear( vecSavedToneMap );
		pRenderContext->FogMode( savedFogMode );

		pRenderContext->PopRenderTargetAndViewport();
	}

	if ( nDynamicIdx != -1 )
	{
		modelinfo->ReleaseDynamicModel( nDynamicIdx );
	}

	// Pack RGBA8888 pixels into an IVTFTexture and serialize to disk
	IVTFTexture *pVTF = CreateVTFTexture();
	if ( !pVTF )
		return false;

	const int nVtfFlags = TEXTUREFLAGS_CLAMPS | TEXTUREFLAGS_CLAMPT | TEXTUREFLAGS_NOMIP | TEXTUREFLAGS_EIGHTBITALPHA;
	if ( !pVTF->Init( SPAWNICON_RENDER_SIZE, SPAWNICON_RENDER_SIZE, 1, IMAGE_FORMAT_RGBA8888, nVtfFlags, 1 ) )
	{
		DestroyVTFTexture( pVTF );
		return false;
	}

	unsigned char *pDstPixels = pVTF->ImageData( 0, 0, 0 );
	if ( !pDstPixels )
	{
		DestroyVTFTexture( pVTF );
		return false;
	}

	Q_memcpy( pDstPixels, rgbaPixels.Base(), SPAWNICON_RENDER_SIZE * SPAWNICON_RENDER_SIZE * 4 );
	pVTF->ComputeReflectivity();

	CUtlBuffer vtfBuffer;
	bool bSerialized = pVTF->Serialize( vtfBuffer );
	DestroyVTFTexture( pVTF );

	if ( !bSerialized )
		return false;

	char szVtfPath[MAX_PATH];
	char szVmtPath[MAX_PATH];
	char szMatName[MAX_PATH];
	GetVTFPathForModel( pszModelPath, szVtfPath, sizeof( szVtfPath ) );
	GetVMTPathForModel( pszModelPath, szVmtPath, sizeof( szVmtPath ) );
	GetMaterialNameForModel( pszModelPath, szMatName, sizeof( szMatName ) );

	char szDir[MAX_PATH];
	V_ExtractFilePath( szVtfPath, szDir, sizeof( szDir ) );
	g_pFullFileSystem->CreateDirHierarchy( szDir, "MOD" );

	if ( !g_pFullFileSystem->WriteFile( szVtfPath, "MOD", vtfBuffer ) )
	{
		Warning( "CSpawnIconBaker: Failed writing VTF '%s'.\n", szVtfPath );
		return false;
	}

	// Write UnlitGeneric $translucent 1 .vmt
	char szVmtText[1024];
	Q_snprintf( szVmtText, sizeof( szVmtText ),
		"\"UnlitGeneric\"\n"
		"{\n"
		"\t\"$basetexture\"\t\t\"%s\"\n"
		"\t\"$translucent\"\t\t1\n"
		"\t\"$vertexcolor\"\t\t1\n"
		"\t\"$vertexalpha\"\t\t1\n"
		"\t\"$nolod\"\t\t\t1\n"
		"\t\"$ignorez\"\t\t\t1\n"
		"}\n",
		szMatName
	);

	CUtlBuffer vmtBuffer( 0, 0, CUtlBuffer::TEXT_BUFFER );
	vmtBuffer.PutString( szVmtText );

	if ( !g_pFullFileSystem->WriteFile( szVmtPath, "MOD", vmtBuffer ) )
	{
		Warning( "CSpawnIconBaker: Failed writing VMT '%s'.\n", szVmtPath );
		return false;
	}

	return true;
}

void CSpawnIconBaker::RebuildAllActiveIcons()
{
	CUtlVector< ISpawnIconBakeListener * > listenersCopy;
	listenersCopy.AddVectorToTail( m_ActiveListeners );

	for ( int i = 0; i < listenersCopy.Count(); ++i )
	{
		// Listeners re-request with bForceRebuild = true via gm_rebuild_spawnicons notification
		listenersCopy[i]->OnSpawnIconBaked( "", "", false );
	}
}
