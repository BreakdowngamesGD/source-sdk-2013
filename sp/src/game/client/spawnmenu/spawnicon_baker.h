//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: One-time asynchronous 3D-to-VTF/VMT spawnicon baker for .mdl files.
//
//=============================================================================//

#ifndef SPAWNICON_BAKER_H
#define SPAWNICON_BAKER_H

#ifdef _WIN32
#pragma once
#endif

#include "tier1/utlstring.h"
#include "tier1/utlvector.h"
#include "materialsystem/MaterialSystemUtil.h"

class ITexture;

#define SPAWNICON_RENDER_SIZE 256
#define SPAWNICON_RT_NAME "_rt_SpawnIconBake"
#define SPAWNICON_DEFAULT_FOV 28.0f

//-----------------------------------------------------------------------------
// Purpose: Listener notified when a queued model finishes baking to disk.
//-----------------------------------------------------------------------------
abstract_class ISpawnIconBakeListener
{
public:
	virtual void OnSpawnIconBaked( const char *pszModelPath, const char *pszMaterialName, bool bSuccess ) = 0;
};

//-----------------------------------------------------------------------------
// Purpose: Queues missing model spawnicons and renders 1-2 per frame during
//          ClientMode::PostRender into _rt_SpawnIconBake, exporting VTF + VMT.
//-----------------------------------------------------------------------------
class CSpawnIconBaker
{
public:
	CSpawnIconBaker();
	~CSpawnIconBaker();

	// Lifecycle hooks (call from ClientModeShared::Init / LevelShutdown / Shutdown / PostRender)
	void Init();
	void Shutdown();
	void ProcessQueue(); // Call ONLY inside a valid 3D render hook (PostRender)

	// Path helpers
	// "models/foo/bar.mdl" -> "spawnicons/models/foo/bar"
	static void GetMaterialNameForModel( const char *pszModelPath, char *pszOut, int nOutSize );
	// "models/foo/bar.mdl" -> "materials/spawnicons/models/foo/bar.vmt"
	static void GetVMTPathForModel( const char *pszModelPath, char *pszOut, int nOutSize );
	// "models/foo/bar.mdl" -> "materials/spawnicons/models/foo/bar.vtf"
	static void GetVTFPathForModel( const char *pszModelPath, char *pszOut, int nOutSize );

	// Checks g_pFullFileSystem->FileExists("materials/spawnicons/<model>.vmt", "MOD")
	bool HasCachedIcon( const char *pszModelPath ) const;

	// Enqueues a model to be baked; if bForceRebuild is true, overwrites existing VTF/VMT
	void RequestIconBake( const char *pszModelPath, ISpawnIconBakeListener *pListener, bool bForceRebuild = false );
	void UnregisterListener( ISpawnIconBakeListener *pListener );

	// Clears queue and re-queues all registered listeners or a supplied list of models
	void ClearQueue();
	void RebuildAllActiveIcons();

	int GetPendingCount() const { return m_Queue.Count(); }

private:
	struct BakeRequest_t
	{
		char szModelPath[MAX_PATH];
		bool bForceRebuild;
		int nRetryFrames;
		CUtlVector< ISpawnIconBakeListener * > Listeners;

		BakeRequest_t()
		{
			szModelPath[0] = '\0';
			bForceRebuild = false;
			nRetryFrames = 0;
		}
	};

	bool EnsureRenderTarget();
	void ReleaseRenderTarget();
	bool BakeModelToDisk( const char *pszModelPath, bool &bOutStillLoading );
	void NotifyListeners( BakeRequest_t &req, const char *pszMaterialName, bool bSuccess );

	CTextureReference m_RenderTarget;
	bool m_bInitialized;
	bool m_bRenderTargetFailed;

	CUtlVector< BakeRequest_t > m_Queue;
	CUtlVector< ISpawnIconBakeListener * > m_ActiveListeners;
};

CSpawnIconBaker &SpawnIconBaker();

#endif // SPAWNICON_BAKER_H
