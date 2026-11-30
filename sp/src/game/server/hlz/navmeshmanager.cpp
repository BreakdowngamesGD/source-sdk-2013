#include "cbase.h"          // must be first

#include "NavMeshManager.h"

#include <string.h>
#include <math.h>
#include <vector>

#include "DetourNavMesh.h"
#include "DetourNavMeshQuery.h"
#include "DetourNavMeshBuilder.h"
#include "DetourCommon.h"
#include "DetourTileCache.h"
#include "DetourTileCacheBuilder.h"
#include "NavMeshBuilder_Node.h"
#include "NavMeshBuilder_Full.h"
#include "filesystem.h"
#include "NavMeshDynamic.h"

// memdbgon must be the last include file in a .cpp file
#include "tier0/memdbgon.h"

CEZ2_NavMeshManager g_EZ2NavMeshManager;

// ConVars for quick runtime testing and hybrid switching
static ConVar ez2_nav_mode(
	"ez2_nav_mode",
	"0",
	FCVAR_ARCHIVE,
	"Navigation mode: 0 = CAI_Network nodegraph, 1 = Full-geometry navmesh, 2 = Nodegraph-derived navmesh"
);

static ConVar ez2_nav_fallback_to_nodegraph(
	"ez2_nav_fallback_to_nodegraph",
	"1",
	FCVAR_ARCHIVE,
	"If 1, fall back to CAI_Network when no .nav file exists or navmesh load fails"
);

namespace
{
	static const unsigned int EZ2_NAV_MAGIC = 0x325A454E; // "NEZ2"
	static const int EZ2_NAV_VERSION = 4;

#pragma pack(push, 1)
	struct SoloNavFileHeader_t
	{
		unsigned int magic;
		int version;
		int profile;      // EZ2_NavProfile_t
		int tileDataSize; // Byte size of solo tile (v1-3) or compressed tile count (v4+)
		int hintCount;    // Number of EZ2_SerializedNavHint_t records following tile data (v2+)
	};
#pragma pack(pop)

	inline void SourceToDetour(const Vector& in, float out[3])
	{
		out[0] = in.x;
		out[1] = in.z;
		out[2] = -in.y;
	}

	inline void DetourToSource(const float in[3], Vector& out)
	{
		out.x = in[0];
		out.y = -in[2];
		out.z = in[1];
	}

	static unsigned int ComputeNavMeshSaltSignature(const dtNavMesh* pMesh)
	{
		if (!pMesh)
			return 0;

		unsigned int sig = 2166136261u;
		for (int i = 0; i < pMesh->getMaxTiles(); ++i)
		{
			const dtMeshTile* pT = pMesh->getTile(i);
			if (!pT || !pT->header)
				continue;

			sig ^= static_cast<unsigned int>(pMesh->getTileRef(pT));
			sig *= 16777619u;
			sig ^= static_cast<unsigned int>(pT->salt);
			sig *= 16777619u;
		}
		return sig;
	}

	// tier0/memdbgon.h #defines free(p) -> g_pMemAlloc->Free(p), which mangles the
	// virtual method name dtTileCacheAlloc::free. Hide the macro for this class only.
#pragma push_macro("free")
#undef free
	class CEZ2_TileCacheAlloc : public dtTileCacheAlloc
	{
	public:
		virtual void* alloc(const size_t size) override
		{
			return dtAlloc(size, DT_ALLOC_TEMP);
		}

		virtual void free(void* ptr) override
		{
			dtFree(ptr);
		}
	};
#pragma pop_macro("free")

	class CEZ2_TileCacheCompressor : public dtTileCacheCompressor
	{
	public:
		virtual int maxCompressedSize(const int bufferSize) override
		{
			return bufferSize;
		}

		virtual dtStatus compress(const unsigned char* buffer, const int bufferSize,
			unsigned char* compressed, const int maxCompressedSize, int* compressedSize) override
		{
			if (!buffer || !compressed || !compressedSize || maxCompressedSize < bufferSize)
				return DT_FAILURE;

			memcpy(compressed, buffer, static_cast<size_t>(bufferSize));
			*compressedSize = bufferSize;
			return DT_SUCCESS;
		}

		virtual dtStatus decompress(const unsigned char* compressed, const int compressedSize,
			unsigned char* buffer, const int maxBufferSize, int* bufferSize) override
		{
			if (!compressed || !buffer || !bufferSize || maxBufferSize < compressedSize)
				return DT_FAILURE;

			memcpy(buffer, compressed, static_cast<size_t>(compressedSize));
			*bufferSize = compressedSize;
			return DT_SUCCESS;
		}
	};

	class CEZ2_TileCacheMeshProcess : public dtTileCacheMeshProcess
	{
	public:
		explicit CEZ2_TileCacheMeshProcess(CEZ2_NavMeshManager* pMgr)
			: m_pMgr(pMgr)
		{
		}

		virtual void process(struct dtNavMeshCreateParams* params, unsigned char* polyAreas, unsigned short* polyFlags) override
		{
			// Convert Recast/TileCache default walkable area (63) into EZ2 ground area + walk flag
			for (int i = 0; i < params->polyCount; ++i)
			{
				if (polyAreas[i] == DT_TILECACHE_WALKABLE_AREA)
				{
					polyAreas[i] = EZ2_NAV_AREA_GROUND;
					polyFlags[i] = EZ2_NAV_FLAG_WALK;
				}
			}

			m_OffVerts.clear();
			m_OffRad.clear();
			m_OffDir.clear();
			m_OffAreas.clear();
			m_OffFlags.clear();
			m_OffIds.clear();
			params->offMeshConCount = 0;

			if (!m_pMgr)
				return;

			const std::vector<FullNavJumpLink_t>& jumps = m_pMgr->GetNavJumps();
			const std::vector<EZ2_NavClimb_t>& climbs = m_pMgr->GetNavClimbs();
			const float jumpRad = m_pMgr->GetJumpRadius();
			const float pad = jumpRad + 32.0f;

			auto AddOffMeshLink = [&](const Vector& srcA, const Vector& srcB, bool bBidir,
				unsigned char area, unsigned short flags, unsigned int userId)
				{
					float da[3], db[3];
					SourceToDetour(srcA, da);
					SourceToDetour(srcB, db);

					// dtCreateNavMeshData inserts off-mesh links whose start endpoint lies inside this tile's bounds
					if (da[0] < params->bmin[0] - pad || da[0] > params->bmax[0] + pad ||
						da[2] < params->bmin[2] - pad || da[2] > params->bmax[2] + pad ||
						da[1] < params->bmin[1] - 64.0f || da[1] > params->bmax[1] + 64.0f)
					{
						return;
					}

					m_OffVerts.push_back(da[0]);
					m_OffVerts.push_back(da[1]);
					m_OffVerts.push_back(da[2]);
					m_OffVerts.push_back(db[0]);
					m_OffVerts.push_back(db[1]);
					m_OffVerts.push_back(db[2]);
					m_OffRad.push_back(jumpRad);
					m_OffDir.push_back(bBidir ? DT_OFFMESH_CON_BIDIR : 0);
					m_OffAreas.push_back(area);
					m_OffFlags.push_back(flags);
					m_OffIds.push_back(userId);
				};

			for (size_t j = 0; j < jumps.size(); ++j)
			{
				AddOffMeshLink(
					jumps[j].a, jumps[j].b, jumps[j].bBidir,
					EZ2_NAV_AREA_JUMP, EZ2_NAV_FLAG_WALK | EZ2_NAV_FLAG_JUMP,
					static_cast<unsigned int>(j)
				);
			}

			for (size_t c = 0; c < climbs.size(); ++c)
			{
				AddOffMeshLink(
					climbs[c].base, climbs[c].top, true,
					EZ2_NAV_AREA_CLIMB, EZ2_NAV_FLAG_WALK | EZ2_NAV_FLAG_CLIMB,
					EZ2_NAV_CLIMB_USERID_FLAG | static_cast<unsigned int>(c)
				);
			}

			const int nOff = static_cast<int>(m_OffRad.size());
			if (nOff > 0)
			{
				params->offMeshConVerts = &m_OffVerts[0];
				params->offMeshConRad = &m_OffRad[0];
				params->offMeshConDir = &m_OffDir[0];
				params->offMeshConAreas = &m_OffAreas[0];
				params->offMeshConFlags = &m_OffFlags[0];
				params->offMeshConUserID = &m_OffIds[0];
				params->offMeshConCount = nOff;
			}
		}

	private:
		CEZ2_NavMeshManager* m_pMgr;
		std::vector<float>          m_OffVerts;
		std::vector<float>          m_OffRad;
		std::vector<unsigned char>  m_OffDir;
		std::vector<unsigned char>  m_OffAreas;
		std::vector<unsigned short> m_OffFlags;
		std::vector<unsigned int>   m_OffIds;
	};
}

CEZ2_NavMeshManager::CEZ2_NavMeshManager()
	: m_pNavMesh(NULL)
	, m_pNavQuery(NULL)
	, m_pTileCache(NULL)
	, m_pTileCacheAlloc(NULL)
	, m_pTileCacheCompressor(NULL)
	, m_pTileCacheMeshProcess(NULL)
	, m_LoadedProfile(EZ2_NAV_PROFILE_FULL)
	, m_flJumpRadius(48.0f)
{
	m_szLoadedMap[0] = '\0';
}

CEZ2_NavMeshManager::~CEZ2_NavMeshManager()
{
	Shutdown();
}

void CEZ2_NavMeshManager::Init()
{
	// Ready for map loads; query is initialized when a navmesh is loaded
}

void CEZ2_NavMeshManager::Shutdown()
{
	UnloadMap();
	delete m_pTileCacheMeshProcess;
	m_pTileCacheMeshProcess = NULL;
	delete m_pTileCacheCompressor;
	m_pTileCacheCompressor = NULL;
	delete m_pTileCacheAlloc;
	m_pTileCacheAlloc = NULL;
}

void CEZ2_NavMeshManager::EnsureTileCacheHelpers()
{
	if (!m_pTileCacheAlloc)
		m_pTileCacheAlloc = new CEZ2_TileCacheAlloc();
	if (!m_pTileCacheCompressor)
		m_pTileCacheCompressor = new CEZ2_TileCacheCompressor();
	if (!m_pTileCacheMeshProcess)
		m_pTileCacheMeshProcess = new CEZ2_TileCacheMeshProcess(this);
}

dtTileCacheAlloc* CEZ2_NavMeshManager::GetTileCacheAlloc()
{
	EnsureTileCacheHelpers();
	return m_pTileCacheAlloc;
}

dtTileCacheCompressor* CEZ2_NavMeshManager::GetTileCacheCompressor()
{
	EnsureTileCacheHelpers();
	return m_pTileCacheCompressor;
}

dtTileCacheMeshProcess* CEZ2_NavMeshManager::GetTileCacheMeshProcess()
{
	EnsureTileCacheHelpers();
	return m_pTileCacheMeshProcess;
}

void CEZ2_NavMeshManager::FreeQueryOnly()
{
	if (m_pNavQuery)
	{
		dtFreeNavMeshQuery(m_pNavQuery);
		m_pNavQuery = NULL;
	}
}

void CEZ2_NavMeshManager::FreeTileCacheOnly()
{
	if (m_pTileCache)
	{
		dtFreeTileCache(m_pTileCache);
		m_pTileCache = NULL;
	}
}

void CEZ2_NavMeshManager::FreeNavMeshOnly()
{
	if (m_pNavMesh)
	{
		dtFreeNavMesh(m_pNavMesh);
		m_pNavMesh = NULL;
	}
}

void CEZ2_NavMeshManager::UnloadMap()
{
	FreeQueryOnly();
	FreeTileCacheOnly();
	FreeNavMeshOnly();
	m_NavClimbs.clear();
	m_NavJumps.clear();
	m_flJumpRadius = 48.0f;
	m_NavHints.clear();
	m_szLoadedMap[0] = '\0';
}

void CEZ2_NavMeshManager::SetNavHints(const std::vector<EZ2_NavHint_t>& hints)
{
	m_NavHints = hints;
	ResnapLoadedHintsToMesh();
}

void CEZ2_NavMeshManager::SnapHintToMesh(EZ2_NavHint_t& h)
{
	h.polyRef = 0;
	if (!m_pNavQuery)
		return;

	dtQueryFilter filter;
	const float halfExtents[3] = { 32.0f, 64.0f, 32.0f };
	float dPos[3], nearest[3];
	SourceToDetour(h.vecPos, dPos);

	dtPolyRef polyRef = 0;
	if (dtStatusSucceed(m_pNavQuery->findNearestPoly(dPos, halfExtents, &filter, &polyRef, nearest)) && polyRef)
		h.polyRef = static_cast<unsigned int>(polyRef);
}

void CEZ2_NavMeshManager::ResnapLoadedHintsToMesh()
{
	for (size_t i = 0; i < m_NavHints.size(); ++i)
		SnapHintToMesh(m_NavHints[i]);
}

bool CEZ2_NavMeshManager::SetNavMesh(dtNavMesh* pNavMesh, EZ2_NavProfile_t profile, int maxSearchNodes)
{
	return SetTileCacheNavMesh(pNavMesh, NULL, profile, maxSearchNodes);
}

bool CEZ2_NavMeshManager::SetTileCacheNavMesh(dtNavMesh* pNavMesh, dtTileCache* pTileCache, EZ2_NavProfile_t profile, int maxSearchNodes)
{
	FreeQueryOnly();
	FreeTileCacheOnly();
	FreeNavMeshOnly();

	if (!pNavMesh)
	{
		if (pTileCache)
			dtFreeTileCache(pTileCache);
		return false;
	}

	dtNavMeshQuery* pQuery = dtAllocNavMeshQuery();
	if (!pQuery)
	{
		if (pTileCache)
			dtFreeTileCache(pTileCache);
		dtFreeNavMesh(pNavMesh);
		return false;
	}

	if (dtStatusFailed(pQuery->init(pNavMesh, maxSearchNodes)))
	{
		dtFreeNavMeshQuery(pQuery);
		if (pTileCache)
			dtFreeTileCache(pTileCache);
		dtFreeNavMesh(pNavMesh);
		return false;
	}

	m_pNavMesh = pNavMesh;
	m_pTileCache = pTileCache;
	m_pNavQuery = pQuery;
	m_LoadedProfile = profile;
	return true;
}

bool CEZ2_NavMeshManager::RebuildAllTileCacheTiles()
{
	if (!m_pTileCache || !m_pNavMesh)
		return false;

	const int count = m_pTileCache->getTileCount();
	for (int i = 0; i < count; ++i)
	{
		const dtCompressedTile* pTile = m_pTileCache->getTile(i);
		if (!pTile || !pTile->header)
			continue;

		dtStatus st = m_pTileCache->buildNavMeshTile(m_pTileCache->getTileRef(pTile), m_pNavMesh);
		if (dtStatusFailed(st))
		{
			Warning("[EZ2 NavMesh] dtTileCache::buildNavMeshTile failed on (%d,%d layer %d): 0x%x\n",
				pTile->header->tx, pTile->header->ty, pTile->header->tlayer, (unsigned)st);
			return false;
		}
	}

	ResnapLoadedHintsToMesh();
	return true;
}

bool CEZ2_NavMeshManager::FlushTileCache(bool* pbRebuiltTiles)
{
	if (pbRebuiltTiles)
		*pbRebuiltTiles = false;

	if (!m_pTileCache || !m_pNavMesh)
		return false;

	const unsigned int saltBefore = ComputeNavMeshSaltSignature(m_pNavMesh);
	bool upToDate = false;
	const int maxIters = MAX(256, m_pTileCache->getTileCount() * 2);

	for (int iter = 0; !upToDate && iter < maxIters; ++iter)
	{
		dtStatus st = m_pTileCache->update(0.0f, m_pNavMesh, &upToDate);
		if (dtStatusFailed(st))
			return false;
	}

	const bool bRebuilt = (ComputeNavMeshSaltSignature(m_pNavMesh) != saltBefore);
	if (bRebuilt)
		ResnapLoadedHintsToMesh();

	if (pbRebuiltTiles)
		*pbRebuiltTiles = bRebuilt;

	return upToDate;
}

EZ2_NavMode_t CEZ2_NavMeshManager::GetActiveModeForMap(const char* pszMapName) const
{
	// Hook per-map overrides here if needed (e.g. force nodegraph on specific campaign maps)
	NOTE_UNUSED(pszMapName);

	int mode = ez2_nav_mode.GetInt();
	if (mode < EZ2_NAV_NODEGRAPH || mode > EZ2_NAV_MESH_NODEGRAPH)
		return EZ2_NAV_NODEGRAPH;

	return static_cast<EZ2_NavMode_t>(mode);
}

bool CEZ2_NavMeshManager::ShouldUseNavMesh(const char* pszMapName) const
{
	const char* pMap = pszMapName ? pszMapName : m_szLoadedMap;
	EZ2_NavMode_t mode = GetActiveModeForMap(pMap);

	if (mode == EZ2_NAV_NODEGRAPH)
		return false;

	if (!IsReady())
		return false;

	EZ2_NavProfile_t desiredProfile = (mode == EZ2_NAV_MESH_FULL)
		? EZ2_NAV_PROFILE_FULL
		: EZ2_NAV_PROFILE_NODEGRAPH;

	return (m_LoadedProfile == desiredProfile);
}

bool CEZ2_NavMeshManager::LoadForMap(const char* pszMapName, EZ2_NavProfile_t profile)
{
	UnloadMap();

	if (!pszMapName || !pszMapName[0])
		return false;

	Q_strncpy(m_szLoadedMap, pszMapName, sizeof(m_szLoadedMap));

	const char* pszSuffix = (profile == EZ2_NAV_PROFILE_FULL) ? "_full.nav" : "_node.nav";
	char szModPath[MAX_PATH];
	Q_snprintf(szModPath, sizeof(szModPath), "maps/%s%s", pszMapName, pszSuffix);

	if (!LoadSoloNavMesh(szModPath, profile))
	{
		DevMsg("[EZ2 NavMesh] No/invalid navmesh at '%s' (using nodegraph fallback: %s)\n",
			szModPath, ez2_nav_fallback_to_nodegraph.GetBool() ? "yes" : "no");
		return false;
	}

	DevMsg("[EZ2 NavMesh] Loaded '%s' for map '%s' (%d hints)\n", szModPath, pszMapName, GetNavHintCount());
	return true;
}

bool CEZ2_NavMeshManager::SaveSoloNavMesh(const char* pszFilePath, const dtNavMesh* pNavMesh, EZ2_NavProfile_t profile)
{
	if (!pszFilePath || !pNavMesh || !filesystem)
		return false;

	const dtNavMeshParams* pParams = pNavMesh->getParams();
	if (!pParams)
		return false;

	const bool bUseTileCache = (m_pTileCache != NULL && m_pNavMesh == pNavMesh);

	std::vector<const dtCompressedTile*> tcTiles;
	const dtMeshTile* pSoloTile = NULL;

	if (bUseTileCache)
	{
		const int tcCount = m_pTileCache->getTileCount();
		for (int i = 0; i < tcCount; ++i)
		{
			const dtCompressedTile* pT = m_pTileCache->getTile(i);
			if (pT && pT->header && pT->data && pT->dataSize > 0)
				tcTiles.push_back(pT);
		}
		if (tcTiles.empty())
			return false;
	}
	else
	{
		pSoloTile = pNavMesh->getTileAt(0, 0, 0);
		if (!pSoloTile || !pSoloTile->data || pSoloTile->dataSize <= 0)
			return false;
	}

	FileHandle_t fh = filesystem->Open(pszFilePath, "wb", "MOD");
	if (!fh)
		return false;

	int hintCount = static_cast<int>(m_NavHints.size());

	SoloNavFileHeader_t header;
	header.magic = EZ2_NAV_MAGIC;
	header.version = bUseTileCache ? EZ2_NAV_VERSION : 3;
	header.profile = static_cast<int>(profile);
	header.tileDataSize = bUseTileCache ? static_cast<int>(tcTiles.size()) : pSoloTile->dataSize;
	header.hintCount = hintCount;

	bool ok =
		(filesystem->Write(&header, sizeof(header), fh) == sizeof(header)) &&
		(filesystem->Write(pParams, sizeof(dtNavMeshParams), fh) == sizeof(dtNavMeshParams));

	if (ok && bUseTileCache)
	{
		const dtTileCacheParams* pTcParams = m_pTileCache->getParams();
		ok = (pTcParams != NULL) &&
			(filesystem->Write(pTcParams, sizeof(dtTileCacheParams), fh) == sizeof(dtTileCacheParams));
		for (size_t i = 0; i < tcTiles.size() && ok; ++i)
		{
			const int sz = tcTiles[i]->dataSize;
			ok = (filesystem->Write(&sz, sizeof(int), fh) == sizeof(int)) &&
				(filesystem->Write(tcTiles[i]->data, sz, fh) == sz);
		}
	}
	else if (ok)
	{
		ok = (filesystem->Write(pSoloTile->data, pSoloTile->dataSize, fh) == pSoloTile->dataSize);
	}

	if (ok && hintCount > 0)
	{
		for (int i = 0; i < hintCount; ++i)
		{
			const EZ2_NavHint_t& src = m_NavHints[i];
			EZ2_SerializedNavHint_t diskHint;
			diskHint.x = src.vecPos.x;
			diskHint.y = src.vecPos.y;
			diskHint.z = src.vecPos.z;
			diskHint.yaw = src.flYaw;
			diskHint.fovCos = src.flFovCos;
			diskHint.radius = src.flRadius;
			diskHint.weight = src.flWeight;
			diskHint.navHintType = static_cast<int>(src.navHintType);
			diskHint.sourceHintType = src.sourceHintType;
			diskHint.sourceWCNodeID = src.sourceWCNodeID;
			diskHint.polyRef = src.polyRef;

			if (filesystem->Write(&diskHint, sizeof(diskHint), fh) != sizeof(diskHint))
			{
				ok = false;
				break;
			}
		}
	}

	if (ok)
	{
		int climbCount = static_cast<int>(m_NavClimbs.size());
		ok = (filesystem->Write(&climbCount, sizeof(int), fh) == sizeof(int));
		for (int i = 0; i < climbCount && ok; ++i)
		{
			const EZ2_NavClimb_t& c = m_NavClimbs[i];
			const float ends[6] = { c.base.x, c.base.y, c.base.z, c.top.x, c.top.y, c.top.z };
			const int nPts = static_cast<int>(c.points.size());
			ok = (filesystem->Write(ends, sizeof(ends), fh) == sizeof(ends)) &&
				(filesystem->Write(&nPts, sizeof(int), fh) == sizeof(int));
			for (int p = 0; p < nPts && ok; ++p)
			{
				const float pt[4] = { c.points[p].pos.x, c.points[p].pos.y, c.points[p].pos.z, c.points[p].yaw };
				ok = (filesystem->Write(pt, sizeof(pt), fh) == sizeof(pt));
			}
		}
	}

	if (ok && bUseTileCache)
	{
		const int jumpCount = static_cast<int>(m_NavJumps.size());
		ok = (filesystem->Write(&m_flJumpRadius, sizeof(float), fh) == sizeof(float)) &&
			(filesystem->Write(&jumpCount, sizeof(int), fh) == sizeof(int));
		for (int j = 0; j < jumpCount && ok; ++j)
		{
			const FullNavJumpLink_t& jl = m_NavJumps[j];
			const float pts[6] = { jl.a.x, jl.a.y, jl.a.z, jl.b.x, jl.b.y, jl.b.z };
			const unsigned char bidir = jl.bBidir ? 1 : 0;
			ok = (filesystem->Write(pts, sizeof(pts), fh) == sizeof(pts)) &&
				(filesystem->Write(&bidir, sizeof(unsigned char), fh) == sizeof(unsigned char));
		}
	}

	filesystem->Close(fh);
	return ok;
}

bool CEZ2_NavMeshManager::LoadSoloNavMesh(const char* pszFilePath, EZ2_NavProfile_t expectedProfile)
{
	if (!pszFilePath || !filesystem)
		return false;

	FileHandle_t fh = filesystem->Open(pszFilePath, "rb", "MOD");
	if (!fh)
		return false;

	unsigned int magic = 0;
	int version = 0;
	int profile = 0;
	int tileDataSize = 0;
	int hintCount = 0;

	if (filesystem->Read(&magic, sizeof(magic), fh) != sizeof(magic) ||
		filesystem->Read(&version, sizeof(version), fh) != sizeof(version) ||
		filesystem->Read(&profile, sizeof(profile), fh) != sizeof(profile) ||
		filesystem->Read(&tileDataSize, sizeof(tileDataSize), fh) != sizeof(tileDataSize))
	{
		filesystem->Close(fh);
		return false;
	}

	if (version >= 2)
	{
		if (filesystem->Read(&hintCount, sizeof(hintCount), fh) != sizeof(hintCount) || hintCount < 0)
		{
			filesystem->Close(fh);
			return false;
		}
	}

	dtNavMeshParams params;
	if (filesystem->Read(&params, sizeof(params), fh) != sizeof(params))
	{
		filesystem->Close(fh);
		return false;
	}

	if (magic != EZ2_NAV_MAGIC ||
		version < 1 || version > EZ2_NAV_VERSION ||
		profile != static_cast<int>(expectedProfile) ||
		tileDataSize <= 0)
	{
		filesystem->Close(fh);
		return false;
	}

	unsigned char* pTileData = NULL;
	dtTileCacheParams tcParams;
	memset(&tcParams, 0, sizeof(tcParams));
	std::vector<unsigned char*> tcTileData;
	std::vector<int> tcTileSizes;

	auto FreeReadBuffers = [&]()
		{
			if (pTileData)
			{
				dtFree(pTileData);
				pTileData = NULL;
			}
			for (size_t i = 0; i < tcTileData.size(); ++i)
			{
				if (tcTileData[i])
					dtFree(tcTileData[i]);
			}
			tcTileData.clear();
			tcTileSizes.clear();
		};

	if (version >= 4)
	{
		if (tileDataSize > 65536 ||
			filesystem->Read(&tcParams, sizeof(tcParams), fh) != sizeof(tcParams))
		{
			filesystem->Close(fh);
			return false;
		}

		tcTileData.reserve(static_cast<size_t>(tileDataSize));
		tcTileSizes.reserve(static_cast<size_t>(tileDataSize));
		for (int i = 0; i < tileDataSize; ++i)
		{
			int sz = 0;
			if (filesystem->Read(&sz, sizeof(int), fh) != sizeof(int) || sz <= 0)
			{
				FreeReadBuffers();
				filesystem->Close(fh);
				return false;
			}
			unsigned char* pBuf = static_cast<unsigned char*>(dtAlloc(static_cast<size_t>(sz), DT_ALLOC_PERM));
			if (!pBuf || filesystem->Read(pBuf, sz, fh) != sz)
			{
				if (pBuf) dtFree(pBuf);
				FreeReadBuffers();
				filesystem->Close(fh);
				return false;
			}
			tcTileData.push_back(pBuf);
			tcTileSizes.push_back(sz);
		}
	}
	else
	{
		// Detour frees buffers added with DT_TILE_FREE_DATA via dtFree(), so allocate with dtAlloc()
		pTileData = static_cast<unsigned char*>(dtAlloc(static_cast<size_t>(tileDataSize), DT_ALLOC_PERM));
		if (!pTileData)
		{
			filesystem->Close(fh);
			return false;
		}

		if (filesystem->Read(pTileData, tileDataSize, fh) != tileDataSize)
		{
			FreeReadBuffers();
			filesystem->Close(fh);
			return false;
		}
	}

	std::vector<EZ2_NavHint_t> loadedHints;
	if (version >= 2 && hintCount > 0)
	{
		loadedHints.reserve(static_cast<size_t>(hintCount));
		for (int i = 0; i < hintCount; ++i)
		{
			EZ2_SerializedNavHint_t diskHint;
			if (filesystem->Read(&diskHint, sizeof(diskHint), fh) != sizeof(diskHint))
				break;

			EZ2_NavHint_t hint;
			hint.vecPos = Vector(diskHint.x, diskHint.y, diskHint.z);
			hint.flYaw = diskHint.yaw;
			hint.flFovCos = diskHint.fovCos;
			hint.flRadius = diskHint.radius;
			hint.flWeight = diskHint.weight;
			hint.navHintType = static_cast<EZ2_NavHintType_t>(diskHint.navHintType);
			hint.sourceHintType = diskHint.sourceHintType;
			hint.sourceWCNodeID = diskHint.sourceWCNodeID;
			hint.polyRef = diskHint.polyRef;
			loadedHints.push_back(hint);
		}
	}

	std::vector<EZ2_NavClimb_t> loadedClimbs;
	bool bExtrasOk = true;
	if (version >= 3)
	{
		int climbCount = 0;
		if (filesystem->Read(&climbCount, sizeof(int), fh) != sizeof(int) || climbCount < 0 || climbCount > 65536)
			bExtrasOk = false;

		for (int i = 0; bExtrasOk && i < climbCount; ++i)
		{
			float ends[6];
			int nPts = 0;
			if (filesystem->Read(ends, sizeof(ends), fh) != sizeof(ends) ||
				filesystem->Read(&nPts, sizeof(int), fh) != sizeof(int) || nPts < 0 || nPts > 4096)
			{
				bExtrasOk = false;
				break;
			}

			EZ2_NavClimb_t c;
			c.base = Vector(ends[0], ends[1], ends[2]);
			c.top = Vector(ends[3], ends[4], ends[5]);
			for (int p = 0; p < nPts; ++p)
			{
				float pt[4];
				if (filesystem->Read(pt, sizeof(pt), fh) != sizeof(pt))
				{
					bExtrasOk = false;
					break;
				}
				EZ2_NavClimbPoint_t cp;
				cp.pos = Vector(pt[0], pt[1], pt[2]);
				cp.yaw = pt[3];
				c.points.push_back(cp);
			}
			if (bExtrasOk)
				loadedClimbs.push_back(c);
		}
	}

	std::vector<FullNavJumpLink_t> loadedJumps;
	float jumpRadius = 48.0f;
	if (bExtrasOk && version >= 4)
	{
		int jumpCount = 0;
		if (filesystem->Read(&jumpRadius, sizeof(float), fh) != sizeof(float) ||
			filesystem->Read(&jumpCount, sizeof(int), fh) != sizeof(int) ||
			jumpCount < 0 || jumpCount > 65536)
		{
			bExtrasOk = false;
		}
		else
		{
			loadedJumps.reserve(static_cast<size_t>(jumpCount));
			for (int j = 0; j < jumpCount; ++j)
			{
				float pts[6];
				unsigned char bidir = 1;
				if (filesystem->Read(pts, sizeof(pts), fh) != sizeof(pts) ||
					filesystem->Read(&bidir, sizeof(unsigned char), fh) != sizeof(unsigned char))
				{
					bExtrasOk = false;
					break;
				}
				FullNavJumpLink_t jl;
				jl.a = Vector(pts[0], pts[1], pts[2]);
				jl.b = Vector(pts[3], pts[4], pts[5]);
				jl.bBidir = (bidir != 0);
				loadedJumps.push_back(jl);
			}
		}
	}

	filesystem->Close(fh);

	if (!bExtrasOk)
	{
		FreeReadBuffers();
		return false;
	}

	dtNavMesh* pNavMesh = dtAllocNavMesh();
	if (!pNavMesh)
	{
		FreeReadBuffers();
		return false;
	}

	if (dtStatusFailed(pNavMesh->init(&params)))
	{
		FreeReadBuffers();
		dtFreeNavMesh(pNavMesh);
		return false;
	}

	if (version >= 4)
	{
		dtTileCache* pTileCache = dtAllocTileCache();
		if (!pTileCache || dtStatusFailed(pTileCache->init(&tcParams, GetTileCacheAlloc(), GetTileCacheCompressor(), GetTileCacheMeshProcess())))
		{
			if (pTileCache) dtFreeTileCache(pTileCache);
			FreeReadBuffers();
			dtFreeNavMesh(pNavMesh);
			return false;
		}

		for (size_t i = 0; i < tcTileData.size(); ++i)
		{
			if (dtStatusFailed(pTileCache->addTile(tcTileData[i], tcTileSizes[i], DT_COMPRESSEDTILE_FREE_DATA, NULL)))
			{
				for (size_t k = i; k < tcTileData.size(); ++k)
					dtFree(tcTileData[k]);
				tcTileData.clear();
				tcTileSizes.clear();
				dtFreeTileCache(pTileCache);
				dtFreeNavMesh(pNavMesh);
				return false;
			}
			tcTileData[i] = NULL;
		}

		SetNavClimbs(loadedClimbs);
		SetNavJumps(loadedJumps, jumpRadius);

		if (!SetTileCacheNavMesh(pNavMesh, pTileCache, expectedProfile))
			return false;

		if (!RebuildAllTileCacheTiles())
		{
			UnloadMap();
			return false;
		}

		SetNavHints(loadedHints);
		return true;
	}

	if (dtStatusFailed(pNavMesh->addTile(pTileData, tileDataSize, DT_TILE_FREE_DATA, 0, NULL)))
	{
		FreeReadBuffers();
		dtFreeNavMesh(pNavMesh);
		return false;
	}
	pTileData = NULL; // ownership transferred to the navmesh

	if (!SetNavMesh(pNavMesh, expectedProfile))
		return false;

	if (expectedProfile == EZ2_NAV_PROFILE_FULL)
		Warning("[EZ2 NavMesh] '%s' is legacy v%d (no dtTileCache). Re-run ez2_nav_build_full for dynamic prop avoidance.\n", pszFilePath, version);

	SetNavHints(loadedHints);
	SetNavClimbs(loadedClimbs);
	return true;
}

const EZ2_NavClimb_t* CEZ2_NavMeshManager::FindNavClimbNear(const Vector& pos, float radius) const
{
	const EZ2_NavClimb_t* pBest = NULL;
	float flBest = radius * radius;
	for (size_t i = 0; i < m_NavClimbs.size(); ++i)
	{
		const EZ2_NavClimb_t& c = m_NavClimbs[i];
		float d = MIN(pos.DistToSqr(c.base), pos.DistToSqr(c.top));
		for (size_t p = 0; p < c.points.size(); ++p)
			d = MIN(d, pos.DistToSqr(c.points[p].pos));
		if (d < flBest)
		{
			flBest = d;
			pBest = &c;
		}
	}
	return pBest;
}

EZ2_NavHint_t* CEZ2_NavMeshManager::FindBestNavHint(
	CBaseEntity* pClaimant,
	const Vector& vecOrigin,
	EZ2_NavHintType_t desiredType,
	float flMaxDist,
	const Vector* pThreatPos,
	bool bCanJump
)
{
	if (!IsReady() || m_NavHints.empty())
		return NULL;

	EZ2_NavHint_t* pBest = NULL;
	float flBestScore = -1e9f;
	const float flMaxDistSqr = flMaxDist * flMaxDist;

	for (size_t i = 0; i < m_NavHints.size(); ++i)
	{
		EZ2_NavHint_t& hint = m_NavHints[i];

		if (!bCanJump && hint.navHintType == EZ2_NAVHINT_JUMP_OR_CLIMB)
			continue;

		if (desiredType != EZ2_NAVHINT_NONE && hint.navHintType != desiredType)
			continue;

		CBaseEntity* pOwner = hint.hClaimedBy.Get();
		if (pOwner && pOwner != pClaimant)
			continue;

		if (pOwner == NULL && gpGlobals->curtime < hint.flNextAvailableTime)
			continue;

		if (hint.polyRef == 0 || hint.bDisabled)
			continue;

		if (!EZ2_NavIsPointWalkable(hint.vecPos, 8.0f))
			continue;

		if (EZ2_NavGetDynStateByRef(hint.polyRef) == EZ2_NAVDYN_BLOCKED)
			continue;

		float flDistSqr = vecOrigin.DistToSqr(hint.vecPos);
		if (flMaxDist > 0.0f && flDistSqr > flMaxDistSqr)
			continue;

		if (pThreatPos && hint.flFovCos < 0.999f)
		{
			Vector vecDir = *pThreatPos - hint.vecPos;
			vecDir.z = 0.0f;
			if (vecDir.LengthSqr() > 1.0f)
			{
				vecDir.NormalizeInPlace();
				Vector vecForward = UTIL_YawToVector(hint.flYaw);
				if (DotProduct(vecForward, vecDir) < hint.flFovCos)
					continue;
			}
		}

		float flDist = sqrtf(flDistSqr);
		float flWeight = (hint.flWeight > 0.01f) ? hint.flWeight : 1.0f;
		float flScore = (1000.0f * flWeight) - flDist;

		if (flScore > flBestScore)
		{
			flBestScore = flScore;
			pBest = &hint;
		}
	}

	return pBest;
}

bool CEZ2_NavMeshManager::ClaimNavHint(EZ2_NavHint_t* pHint, CBaseEntity* pClaimant)
{
	if (!pHint)
		return false;

	CBaseEntity* pOwner = pHint->hClaimedBy.Get();
	if (pOwner && pOwner != pClaimant)
		return false;

	pHint->hClaimedBy = pClaimant;
	return true;
}

void CEZ2_NavMeshManager::ReleaseNavHint(EZ2_NavHint_t* pHint, float flCooldown)
{
	if (!pHint)
		return;

	pHint->hClaimedBy = NULL;
	pHint->flNextAvailableTime = gpGlobals->curtime + flCooldown;
}

bool CEZ2_NavMeshManager::FindStraightPathSimple(const Vector& vecStart, const Vector& vecEnd, Vector& vecOutNextPoint, const dtQueryFilter* pFilter)
{
	if (!IsReady())
		return false;

	float startPos[3], endPos[3];
	SourceToDetour(vecStart, startPos);
	SourceToDetour(vecEnd, endPos);

	float halfExtents[3] = { 32.0f, 64.0f, 32.0f };
	dtQueryFilter filter;                       // plain: endpoint snapping only
	CEZ2_NavFilter defaultFilter;
	const dtQueryFilter* pPathFilter = pFilter ? pFilter : &defaultFilter;

	dtPolyRef startRef = 0, endRef = 0;
	float nearestStart[3], nearestEnd[3];

	if (dtStatusFailed(m_pNavQuery->findNearestPoly(startPos, halfExtents, &filter, &startRef, nearestStart)) || !startRef)
		return false;

	if (dtStatusFailed(m_pNavQuery->findNearestPoly(endPos, halfExtents, &filter, &endRef, nearestEnd)) || !endRef)
		return false;

	static const int MAX_POLYS = 256;
	dtPolyRef polyPath[MAX_POLYS];
	int polyCount = 0;

	if (dtStatusFailed(m_pNavQuery->findPath(startRef, endRef, nearestStart, nearestEnd, pPathFilter, polyPath, &polyCount, MAX_POLYS)) || polyCount <= 0)
		return false;

	static const int MAX_STRAIGHT = 64;
	float straightPath[MAX_STRAIGHT * 3];
	unsigned char straightFlags[MAX_STRAIGHT];
	dtPolyRef straightPolys[MAX_STRAIGHT];
	int straightCount = 0;

	if (dtStatusFailed(m_pNavQuery->findStraightPath(
		nearestStart, nearestEnd, polyPath, polyCount,
		straightPath, straightFlags, straightPolys, &straightCount, MAX_STRAIGHT)) || straightCount <= 0)
	{
		return false;
	}

	// straightPath[0..2] is the start point; index 1 (if present) is the next steering waypoint
	const float* pTarget = (straightCount > 1) ? &straightPath[3] : &straightPath[0];
	DetourToSource(pTarget, vecOutNextPoint);
	return true;
}

// Automatic level-shutdown cleanup so navmeshes never leak across map changes
static void EZ2_NavLoadCurrentMap()
{
	const int mode = ez2_nav_mode.GetInt();
	if (mode <= EZ2_NAV_NODEGRAPH || !gpGlobals || gpGlobals->mapname == NULL_STRING)
		return;

	g_EZ2NavMeshManager.LoadForMap(STRING(gpGlobals->mapname),
		(mode == EZ2_NAV_MESH_FULL) ? EZ2_NAV_PROFILE_FULL : EZ2_NAV_PROFILE_NODEGRAPH);
}

class CEZ2_NavMeshAutoGameSystem : public CAutoGameSystem
{
public:
	CEZ2_NavMeshAutoGameSystem() : CAutoGameSystem("EZ2_NavMeshAutoGameSystem") {}

	virtual void LevelInitPostEntity() OVERRIDE { EZ2_NavLoadCurrentMap(); }
	virtual void LevelShutdownPostEntity() OVERRIDE { g_EZ2NavMeshManager.UnloadMap(); }
};

static CEZ2_NavMeshAutoGameSystem s_EZ2NavMeshAutoGameSystem;

CON_COMMAND(ez2_nav_reload, "Reloads the navmesh for the current map using ez2_nav_mode")
{
	g_EZ2NavMeshManager.UnloadMap();
	EZ2_NavLoadCurrentMap();
}

CON_COMMAND(ez2_nav_status, "Prints current EZ2 hybrid navigation / navmesh status")
{
	const char* pszMap = (gpGlobals && gpGlobals->mapname != NULL_STRING) ? STRING(gpGlobals->mapname) : "<none>";
	EZ2_NavMode_t mode = g_EZ2NavMeshManager.GetActiveModeForMap(pszMap);

	const char* pszModeName = "nodegraph (CAI_Network)";
	if (mode == EZ2_NAV_MESH_FULL)
		pszModeName = "navmesh_full";
	else if (mode == EZ2_NAV_MESH_NODEGRAPH)
		pszModeName = "navmesh_nodegraph";

	const char* pszProfileName = (g_EZ2NavMeshManager.GetLoadedProfile() == EZ2_NAV_PROFILE_FULL)
		? "full"
		: "nodegraph_derived";

	Msg("[EZ2 NavMesh] Map: %s | Mode: %s | Ready: %s | Loaded Profile: %s | Hints: %d | Fallback: %s\n",
		pszMap,
		pszModeName,
		g_EZ2NavMeshManager.IsReady() ? "yes" : "no",
		g_EZ2NavMeshManager.IsReady() ? pszProfileName : "none",
		g_EZ2NavMeshManager.GetNavHintCount(),
		ez2_nav_fallback_to_nodegraph.GetBool() ? "yes" : "no"
	);

	const dtNavMesh* pStatusMesh = g_EZ2NavMeshManager.GetNavMesh();
	const dtMeshTile* pStatusTile = NULL;
	int activeTiles = 0;
	if (pStatusMesh)
	{
		for (int i = 0; i < pStatusMesh->getMaxTiles(); ++i)
		{
			const dtMeshTile* pT = pStatusMesh->getTile(i);
			if (pT && pT->header)
			{
				if (!pStatusTile)
					pStatusTile = pT;
				++activeTiles;
			}
		}
	}
	if (pStatusTile && pStatusTile->header)
	{
		const dtTileCache* pTC = g_EZ2NavMeshManager.GetTileCache();
		int activeObstacles = 0;
		if (pTC)
		{
			for (int i = 0; i < pTC->getObstacleCount(); ++i)
			{
				if (pTC->getObstacle(i)->state != DT_OBSTACLE_EMPTY)
					++activeObstacles;
			}
		}
		Msg("[EZ2 NavMesh] Baked agent: radius %.1f, height %.1f, climb %.1f | Tiles: %d | TileCache: %s (%d obstacles) | Ladder links: %d\n",
			pStatusTile->header->walkableRadius, pStatusTile->header->walkableHeight,
			pStatusTile->header->walkableClimb, activeTiles,
			pTC ? "yes" : "no", activeObstacles,
			(int)g_EZ2NavMeshManager.GetNavClimbs().size());
	}
}

CON_COMMAND(ez2_nav_test_path, "Tests Detour path from player to the ground spot you are looking at")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer)
	{
		Warning("[EZ2 NavMesh] No player found for ez2_nav_test_path.\n");
		return;
	}

	if (!g_EZ2NavMeshManager.IsReady())
	{
		Warning("[EZ2 NavMesh] No navmesh is currently loaded/ready.\n");
		return;
	}

	Vector vecEye = pPlayer->EyePosition();
	Vector vecForward;
	pPlayer->EyeVectors(&vecForward);

	Vector vecTraceEnd = vecEye + vecForward * 4096.0f;

	trace_t tr;
	UTIL_TraceLine(vecEye, vecTraceEnd, MASK_SOLID, pPlayer, COLLISION_GROUP_NONE, &tr);

	if (tr.fraction >= 1.0f)
	{
		Warning("[EZ2 NavMesh] Aim ray did not hit any solid surface.\n");
		return;
	}

	// Snap slightly down to ensure we land right on the floor surface
	trace_t groundTr;
	UTIL_TraceLine(tr.endpos + Vector(0, 0, 8.0f), tr.endpos - Vector(0, 0, 64.0f), MASK_SOLID, pPlayer, COLLISION_GROUP_NONE, &groundTr);

	Vector vecGoal = groundTr.DidHit() ? groundTr.endpos : tr.endpos;
	Vector vecStart = pPlayer->GetAbsOrigin();
	Vector vecNext(vec3_origin);

	if (g_EZ2NavMeshManager.FindStraightPathSimple(vecStart, vecGoal, vecNext))
	{
		Msg("[EZ2 NavMesh] Start: (%.1f, %.1f, %.1f) -> Goal: (%.1f, %.1f, %.1f) | Next: (%.1f, %.1f, %.1f)\n",
			vecStart.x, vecStart.y, vecStart.z,
			vecGoal.x, vecGoal.y, vecGoal.z,
			vecNext.x, vecNext.y, vecNext.z);
	}
	else
	{
		Warning("[EZ2 NavMesh] Path query failed from (%.1f, %.1f, %.1f) to ground spot (%.1f, %.1f, %.1f).\n",
			vecStart.x, vecStart.y, vecStart.z,
			vecGoal.x, vecGoal.y, vecGoal.z);
	}
}