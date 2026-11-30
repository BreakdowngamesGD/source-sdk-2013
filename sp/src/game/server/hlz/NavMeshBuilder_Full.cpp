#include "cbase.h"
#include "NavMeshBuilder_Full.h"
#include "NavMeshManager.h"

#include <string.h>
#include <float.h>
#include <math.h>
#include <vector>

#include "Recast.h"
#include "DetourNavMesh.h"
#include "DetourNavMeshBuilder.h"
#include "DetourTileCache.h"
#include "DetourTileCacheBuilder.h"
#include "DetourCommon.h"
#include "NavMeshBuilder_Node.h"   // EZ2_NAV_AREA_*, EZ2_NAV_FLAG_*

// Source filesystem & console output helpers
#include "filesystem.h"
#include "tier0/dbg.h"
#include "tier1/strtools.h"
#include "tier1/convar.h"

extern IFileSystem* filesystem;

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

// Defined in navmesh_coverbake.cpp
int BakeFullMeshCoverHints(const dtNavMesh* pNavMesh, std::vector<EZ2_NavHint_t>& outHints);
// Defined in navmesh_jumpbake.cpp
int BakeFullMeshJumpLinks(const dtNavMesh* pNavMesh, std::vector<FullNavJumpLink_t>& out);

namespace
{
	inline void SourceVecToRecast(const Vector& src, float dst[3])
	{
		dst[0] = src.x;
		dst[1] = src.z;
		dst[2] = -src.y;
	}

	class CRecastBuildContext : public rcContext
	{
	protected:
		virtual void doLog(const rcLogCategory category, const char* msg, const int len) override
		{
			NOTE_UNUSED(category);
			NOTE_UNUSED(len);
			if (msg && msg[0])
			{
				DevMsg("[Recast] %s\n", msg);
			}
		}
	};

	struct BakedTileCacheLayer_t
	{
		unsigned char* data;
		int size;
	};

	static void FreeBakedLayers(std::vector<BakedTileCacheLayer_t>& layers)
	{
		for (size_t i = 0; i < layers.size(); ++i)
		{
			if (layers[i].data)
				dtFree(layers[i].data);
		}
		layers.clear();
	}

	static void FreeMeshBuffers(float*& pVerts, int*& pTris, unsigned char*& pTriAreas)
	{
		delete[] pVerts;
		delete[] pTris;
		delete[] pTriAreas;
		pVerts = NULL;
		pTris = NULL;
		pTriAreas = NULL;
	}

	static bool TriOverlapsXZBox(
		const float* r0, const float* r1, const float* r2,
		float minX, float maxX, float minZ, float maxZ
	)
	{
		const float triMinX = MIN(r0[0], MIN(r1[0], r2[0]));
		const float triMaxX = MAX(r0[0], MAX(r1[0], r2[0]));
		if (triMaxX < minX || triMinX > maxX)
			return false;

		const float triMinZ = MIN(r0[2], MIN(r1[2], r2[2]));
		const float triMaxZ = MAX(r0[2], MAX(r1[2], r2[2]));
		if (triMaxZ < minZ || triMinZ > maxZ)
			return false;

		return true;
	}
}

bool BuildAndSaveFullSoloNavMesh(
	const char* pszMapName,
	const std::vector<FullNavTriangle_t>& triangles,
	const FullNavBuildConfig_t& config,
	bool bAttachImmediately,
	const FullNavExtras_t* pExtras,
	bool bSaveToDisk,
	const char* pszFileSuffix
)
{
	if (!pszMapName || !pszMapName[0] || triangles.empty())
		return false;

	const int totalTriCount = static_cast<int>(triangles.size());
	const int totalVertCount = totalTriCount * 3;

	float* pAllVerts = new float[totalVertCount * 3];
	int* pAllTris = new int[totalTriCount * 3];
	if (!pAllVerts || !pAllTris)
	{
		delete[] pAllVerts;
		delete[] pAllTris;
		return false;
	}

	float bmin[3] = { FLT_MAX, FLT_MAX, FLT_MAX };
	float bmax[3] = { -FLT_MAX, -FLT_MAX, -FLT_MAX };

	for (int i = 0; i < totalTriCount; ++i)
	{
		const FullNavTriangle_t& tri = triangles[i];
		float r0[3], r1[3], r2[3];
		SourceVecToRecast(tri.v0, r0);
		SourceVecToRecast(tri.v1, r1);
		SourceVecToRecast(tri.v2, r2);

		const float* pts[3] = { r0, r1, r2 };
		for (int k = 0; k < 3; ++k)
		{
			const int vIdx = (i * 3 + k) * 3;
			pAllVerts[vIdx + 0] = pts[k][0];
			pAllVerts[vIdx + 1] = pts[k][1];
			pAllVerts[vIdx + 2] = pts[k][2];

			for (int c = 0; c < 3; ++c)
			{
				if (pts[k][c] < bmin[c]) bmin[c] = pts[k][c];
				if (pts[k][c] > bmax[c]) bmax[c] = pts[k][c];
			}
		}

		pAllTris[i * 3 + 0] = i * 3 + 0;
		pAllTris[i * 3 + 1] = i * 3 + 1;
		pAllTris[i * 3 + 2] = i * 3 + 2;
	}

	// Pad bounds slightly around agent radius/height
	bmin[0] -= config.agentRadius;
	bmax[0] += config.agentRadius;
	bmin[2] -= config.agentRadius;
	bmax[2] += config.agentRadius;
	bmin[1] -= config.agentHeight;
	bmax[1] += config.agentHeight;

	const float spanX = bmax[0] - bmin[0];
	const float spanZ = bmax[2] - bmin[2];

	// dtTileCacheLayerHeader stores width/height in unsigned char (<= 255 cells after stripping borders)
	const int borderSize = MAX(1, static_cast<int>(ceilf(config.agentRadius / config.cellSize))) + 3;
	const float padXZ = borderSize * config.cellSize;

	ConVarRef tileSizeVar("ez2_nav_tile_size");
	const float reqTileSize = (tileSizeVar.IsValid() && tileSizeVar.GetFloat() > 0.0f) ? tileSizeVar.GetFloat() : 384.0f;
	int tileCells = clamp(static_cast<int>(floorf(reqTileSize / config.cellSize + 0.5f)), 16, 255);

	int gwTotal = 0, ghTotal = 0;
	rcCalcGridSize(bmin, bmax, config.cellSize, &gwTotal, &ghTotal);
	int gw = MAX(1, (gwTotal + tileCells - 1) / tileCells);
	int gh = MAX(1, (ghTotal + tileCells - 1) / tileCells);

	// Auto-widen tiles on huge maps so multi-layer tile count stays cleanly within dtNavMesh limits
	while (gw * gh > 1536 && tileCells < 255)
	{
		tileCells = MIN(255, tileCells + 32);
		gw = MAX(1, (gwTotal + tileCells - 1) / tileCells);
		gh = MAX(1, (ghTotal + tileCells - 1) / tileCells);
	}

	const float tileWorldSize = tileCells * config.cellSize;

	dtTileCacheCompressor* pCompressor = g_EZ2NavMeshManager.GetTileCacheCompressor();
	dtTileCacheAlloc* pTcAlloc = g_EZ2NavMeshManager.GetTileCacheAlloc();
	dtTileCacheMeshProcess* pMeshProc = g_EZ2NavMeshManager.GetTileCacheMeshProcess();

	CRecastBuildContext ctx;
	std::vector<BakedTileCacheLayer_t> bakedLayers;
	std::vector<int> tileTris;
	tileTris.reserve(totalTriCount / MAX(1, gw * gh) + 64);

	for (int ty = 0; ty < gh; ++ty)
	{
		for (int tx = 0; tx < gw; ++tx)
		{
			float tbmin[3], tbmax[3];
			tbmin[0] = bmin[0] + tx * tileWorldSize;
			tbmin[1] = bmin[1];
			tbmin[2] = bmin[2] + ty * tileWorldSize;

			tbmax[0] = tbmin[0] + tileWorldSize;
			tbmax[1] = bmax[1];
			tbmax[2] = tbmin[2] + tileWorldSize;

			const float qMinX = tbmin[0] - padXZ;
			const float qMaxX = tbmax[0] + padXZ;
			const float qMinZ = tbmin[2] - padXZ;
			const float qMaxZ = tbmax[2] + padXZ;

			tileTris.clear();
			for (int i = 0; i < totalTriCount; ++i)
			{
				const float* r0 = &pAllVerts[pAllTris[i * 3 + 0] * 3];
				const float* r1 = &pAllVerts[pAllTris[i * 3 + 1] * 3];
				const float* r2 = &pAllVerts[pAllTris[i * 3 + 2] * 3];
				if (TriOverlapsXZBox(r0, r1, r2, qMinX, qMaxX, qMinZ, qMaxZ))
					tileTris.push_back(i);
			}

			if (tileTris.empty())
				continue;

			const int tTriCount = static_cast<int>(tileTris.size());
			const int tVertCount = tTriCount * 3;
			float* pTVerts = new float[tVertCount * 3];
			int* pTTris = new int[tTriCount * 3];
			unsigned char* pTTriAreas = new unsigned char[tTriCount];

			if (!pTVerts || !pTTris || !pTTriAreas)
			{
				FreeMeshBuffers(pTVerts, pTTris, pTTriAreas);
				continue;
			}

			for (int i = 0; i < tTriCount; ++i)
			{
				const int srcTri = tileTris[i];
				for (int k = 0; k < 3; ++k)
				{
					const int srcV = pAllTris[srcTri * 3 + k] * 3;
					const int dstV = (i * 3 + k) * 3;
					pTVerts[dstV + 0] = pAllVerts[srcV + 0];
					pTVerts[dstV + 1] = pAllVerts[srcV + 1];
					pTVerts[dstV + 2] = pAllVerts[srcV + 2];
					pTTris[i * 3 + k] = i * 3 + k;
				}
				pTTriAreas[i] = 0;
			}

			rcConfig cfg;
			memset(&cfg, 0, sizeof(cfg));
			cfg.cs = config.cellSize;
			cfg.ch = config.cellHeight;
			cfg.walkableSlopeAngle = config.agentMaxSlopeDeg;
			cfg.walkableHeight = static_cast<int>(ceilf(config.agentHeight / cfg.ch));
			cfg.walkableClimb = static_cast<int>(ceilf(config.agentMaxClimb / cfg.ch));
			cfg.walkableRadius = static_cast<int>(ceilf(config.agentRadius / cfg.cs));
			cfg.maxEdgeLen = static_cast<int>((config.agentRadius * 8.0f) / cfg.cs);
			cfg.maxSimplificationError = 1.3f;
			cfg.minRegionArea = static_cast<int>(rcSqr(8));
			cfg.mergeRegionArea = static_cast<int>(rcSqr(20));
			cfg.maxVertsPerPoly = 6;
			cfg.detailSampleDist = cfg.cs * 6.0f;
			cfg.detailSampleMaxError = cfg.ch * 1.0f;
			cfg.tileSize = tileCells;
			cfg.borderSize = borderSize;
			cfg.width = tileCells + borderSize * 2;
			cfg.height = tileCells + borderSize * 2;

			cfg.bmin[0] = qMinX;
			cfg.bmin[1] = tbmin[1];
			cfg.bmin[2] = qMinZ;
			cfg.bmax[0] = qMaxX;
			cfg.bmax[1] = tbmax[1];
			cfg.bmax[2] = qMaxZ;

			rcHeightfield* pSolid = rcAllocHeightfield();
			if (!pSolid || !rcCreateHeightfield(&ctx, *pSolid, cfg.width, cfg.height, cfg.bmin, cfg.bmax, cfg.cs, cfg.ch))
			{
				rcFreeHeightField(pSolid);
				FreeMeshBuffers(pTVerts, pTTris, pTTriAreas);
				continue;
			}

			rcMarkWalkableTriangles(&ctx, cfg.walkableSlopeAngle, pTVerts, tVertCount, pTTris, tTriCount, pTTriAreas);
			if (!rcRasterizeTriangles(&ctx, pTVerts, tVertCount, pTTris, pTTriAreas, tTriCount, *pSolid, cfg.walkableClimb))
			{
				rcFreeHeightField(pSolid);
				FreeMeshBuffers(pTVerts, pTTris, pTTriAreas);
				continue;
			}

			delete[] pTVerts;
			delete[] pTTris;
			pTVerts = NULL;
			pTTris = NULL;

			rcFilterLowHangingWalkableObstacles(&ctx, cfg.walkableClimb, *pSolid);
			rcFilterLedgeSpans(&ctx, cfg.walkableHeight, cfg.walkableClimb, *pSolid);
			rcFilterWalkableLowHeightSpans(&ctx, cfg.walkableHeight, *pSolid);

			rcCompactHeightfield* pCHF = rcAllocCompactHeightfield();
			if (!pCHF || !rcBuildCompactHeightfield(&ctx, cfg.walkableHeight, cfg.walkableClimb, *pSolid, *pCHF))
			{
				rcFreeHeightField(pSolid);
				rcFreeCompactHeightfield(pCHF);
				delete[] pTTriAreas;
				continue;
			}

			rcFreeHeightField(pSolid);
			pSolid = NULL;

			delete[] pTTriAreas;
			pTTriAreas = NULL;

			if (!rcErodeWalkableArea(&ctx, cfg.walkableRadius, *pCHF))
			{
				rcFreeCompactHeightfield(pCHF);
				continue;
			}

			rcHeightfieldLayerSet* pLSet = rcAllocHeightfieldLayerSet();
			if (!pLSet || !rcBuildHeightfieldLayers(&ctx, *pCHF, cfg.borderSize, cfg.walkableHeight, *pLSet))
			{
				rcFreeCompactHeightfield(pCHF);
				rcFreeHeightfieldLayerSet(pLSet);
				continue;
			}

			rcFreeCompactHeightfield(pCHF);

			for (int layerIdx = 0; layerIdx < pLSet->nlayers; ++layerIdx)
			{
				const rcHeightfieldLayer* layer = &pLSet->layers[layerIdx];
				if (layer->width <= 0 || layer->height <= 0 || layer->width > 255 || layer->height > 255)
					continue;

				dtTileCacheLayerHeader tcHeader;
				memset(&tcHeader, 0, sizeof(tcHeader));
				tcHeader.magic = DT_TILECACHE_MAGIC;
				tcHeader.version = DT_TILECACHE_VERSION;
				tcHeader.tx = tx;
				tcHeader.ty = ty;
				tcHeader.tlayer = layerIdx;
				dtVcopy(tcHeader.bmin, layer->bmin);
				dtVcopy(tcHeader.bmax, layer->bmax);
				tcHeader.width = static_cast<unsigned char>(layer->width);
				tcHeader.height = static_cast<unsigned char>(layer->height);
				tcHeader.minx = static_cast<unsigned char>(layer->minx);
				tcHeader.maxx = static_cast<unsigned char>(layer->maxx);
				tcHeader.miny = static_cast<unsigned char>(layer->miny);
				tcHeader.maxy = static_cast<unsigned char>(layer->maxy);
				tcHeader.hmin = static_cast<unsigned short>(layer->hmin);
				tcHeader.hmax = static_cast<unsigned short>(layer->hmax);

				unsigned char* pLayerData = NULL;
				int layerDataSize = 0;
				if (dtStatusSucceed(dtBuildTileCacheLayer(pCompressor, &tcHeader,
					layer->heights, layer->areas, layer->cons, &pLayerData, &layerDataSize)) &&
					pLayerData && layerDataSize > 0)
				{
					BakedTileCacheLayer_t baked;
					baked.data = pLayerData;
					baked.size = layerDataSize;
					bakedLayers.push_back(baked);
				}
				else if (pLayerData)
				{
					dtFree(pLayerData);
				}
			}

			rcFreeHeightfieldLayerSet(pLSet);
		}
	}

	delete[] pAllVerts;
	delete[] pAllTris;

	if (bakedLayers.empty())
	{
		Warning("[EZ2 NavMesh] No tile-cache layers produced (tris=%d, bounds %.0f x %.0f). Run 'developer 1' for [Recast] errors.\n",
			totalTriCount, spanX, spanZ);
		return false;
	}

	const int actualLayerCount = static_cast<int>(bakedLayers.size());
	const unsigned int maxTilesPot = dtNextPow2(static_cast<unsigned int>(MAX(64, actualLayerCount + actualLayerCount / 4 + 16)));
	if (maxTilesPot > 4096u)
	{
		Warning("[EZ2 NavMesh] Too many tile-cache layers (%d > 4096 max). Increase ez2_nav_tile_size or ez2_nav_cell_size.\n", actualLayerCount);
		FreeBakedLayers(bakedLayers);
		return false;
	}

	// dtNavMesh::init enforces m_saltBits >= 10 -> m_tileBits + m_polyBits <= 22
	const unsigned int tileBits = dtIlog2(maxTilesPot);
	const unsigned int polyBits = dtMin(static_cast<unsigned int>(12), static_cast<unsigned int>(22 - tileBits));

	dtNavMesh* pNavMesh = dtAllocNavMesh();
	if (!pNavMesh)
	{
		FreeBakedLayers(bakedLayers);
		return false;
	}

	dtNavMeshParams meshParams;
	memset(&meshParams, 0, sizeof(meshParams));
	rcVcopy(meshParams.orig, bmin);
	meshParams.tileWidth = tileWorldSize;
	meshParams.tileHeight = tileWorldSize;
	meshParams.maxTiles = static_cast<int>(maxTilesPot);
	meshParams.maxPolys = 1 << polyBits;

	const dtStatus stMesh = pNavMesh->init(&meshParams);
	if (dtStatusFailed(stMesh))
	{
		Warning("[EZ2 NavMesh] dtNavMesh::init failed (status 0x%x, maxTiles=%u, maxPolys=%d)\n",
			(unsigned)stMesh, maxTilesPot, meshParams.maxPolys);
		dtFreeNavMesh(pNavMesh);
		FreeBakedLayers(bakedLayers);
		return false;
	}

	dtTileCacheParams tcParams;
	memset(&tcParams, 0, sizeof(tcParams));
	rcVcopy(tcParams.orig, bmin);
	tcParams.cs = config.cellSize;
	tcParams.ch = config.cellHeight;
	tcParams.width = tileCells;
	tcParams.height = tileCells;
	tcParams.walkableHeight = config.agentHeight;
	tcParams.walkableRadius = config.agentRadius;
	tcParams.walkableClimb = config.agentMaxClimb;
	tcParams.maxSimplificationError = 1.3f;
	tcParams.maxTiles = static_cast<int>(maxTilesPot);
	tcParams.maxObstacles = 512;

	dtTileCache* pTileCache = dtAllocTileCache();
	if (!pTileCache)
	{
		dtFreeNavMesh(pNavMesh);
		FreeBakedLayers(bakedLayers);
		return false;
	}

	const dtStatus stTC = pTileCache->init(&tcParams, pTcAlloc, pCompressor, pMeshProc);
	if (dtStatusFailed(stTC))
	{
		Warning("[EZ2 NavMesh] dtTileCache::init failed (status 0x%x)\n", (unsigned)stTC);
		dtFreeTileCache(pTileCache);
		dtFreeNavMesh(pNavMesh);
		FreeBakedLayers(bakedLayers);
		return false;
	}

	for (size_t i = 0; i < bakedLayers.size(); ++i)
	{
		if (dtStatusFailed(pTileCache->addTile(bakedLayers[i].data, bakedLayers[i].size, DT_COMPRESSEDTILE_FREE_DATA, NULL)))
		{
			for (size_t k = i; k < bakedLayers.size(); ++k)
				dtFree(bakedLayers[k].data);
			bakedLayers.clear();
			dtFreeTileCache(pTileCache);
			dtFreeNavMesh(pNavMesh);
			return false;
		}
		bakedLayers[i].data = NULL;
	}
	bakedLayers.clear();

	static const std::vector<EZ2_NavClimb_t> s_NoClimbs;
	static const std::vector<FullNavJumpLink_t> s_NoJumps;
	const float jumpRadius = pExtras ? pExtras->jumpRadius : 48.0f;

	if (!g_EZ2NavMeshManager.SetTileCacheNavMesh(pNavMesh, pTileCache, EZ2_NAV_PROFILE_FULL))
		return false;

	g_EZ2NavMeshManager.SetNavClimbs(pExtras ? pExtras->climbs : s_NoClimbs);
	g_EZ2NavMeshManager.SetNavJumps(s_NoJumps, jumpRadius);

	// Pass 1: build base ground polys + climb links
	if (!g_EZ2NavMeshManager.RebuildAllTileCacheTiles())
	{
		g_EZ2NavMeshManager.UnloadMap();
		return false;
	}

	// Pass 2: bake jump links from the multi-tile mesh, then rebuild tiles with them embedded
	std::vector<FullNavJumpLink_t> jumps;
	BakeFullMeshJumpLinks(pNavMesh, jumps);
	if (pExtras && !pExtras->jumps.empty())
		jumps.insert(jumps.end(), pExtras->jumps.begin(), pExtras->jumps.end());

	if (!jumps.empty())
	{
		g_EZ2NavMeshManager.SetNavJumps(jumps, jumpRadius);
		if (!g_EZ2NavMeshManager.RebuildAllTileCacheTiles())
		{
			g_EZ2NavMeshManager.UnloadMap();
			return false;
		}
	}

	std::vector<EZ2_NavHint_t> coverHints;
	const int nCover = BakeFullMeshCoverHints(pNavMesh, coverHints);
	if (pExtras && !pExtras->entityHints.empty())
		coverHints.insert(coverHints.end(), pExtras->entityHints.begin(), pExtras->entityHints.end());
	g_EZ2NavMeshManager.SetNavHints(coverHints);

	int boundHints = 0;
	const std::vector<EZ2_NavHint_t>& snapped = g_EZ2NavMeshManager.GetNavHints();
	for (size_t i = 0; i < snapped.size(); ++i)
	{
		if (snapped[i].polyRef != 0)
			++boundHints;
	}

	if (!bSaveToDisk)
	{
		if (!bAttachImmediately)
			g_EZ2NavMeshManager.UnloadMap();
		return true;
	}

	char szModPath[MAX_PATH];
	Q_snprintf(szModPath, sizeof(szModPath), "maps/%s_full%s.nav", pszMapName,
		(pszFileSuffix && pszFileSuffix[0]) ? pszFileSuffix : "");

	const bool bSaved = g_EZ2NavMeshManager.SaveSoloNavMesh(szModPath, pNavMesh, EZ2_NAV_PROFILE_FULL);
	if (bSaved)
	{
		Msg("[EZ2 NavMesh] Saved full tile-cache navmesh to '%s' (%d tiles in %dx%d grid, tileSize=%.0f, %d jumps, %d cover hints baked, %d bound to polys)\n",
			szModPath, actualLayerCount, gw, gh, tileWorldSize, (int)jumps.size(), nCover, boundHints);
	}
	else
	{
		Warning("[EZ2 NavMesh] Failed saving '%s'\n", szModPath);
	}

	if (!bAttachImmediately)
		g_EZ2NavMeshManager.UnloadMap();

	return bSaved;
}