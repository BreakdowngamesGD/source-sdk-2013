#ifndef EZ2_NAVMESH_BUILDER_FULL_H
#define EZ2_NAVMESH_BUILDER_FULL_H
#if defined( _WIN32 )
#pragma once
#endif

#include <vector>
#include "mathlib/vector.h"
#include "NavMeshManager.h"   // EZ2_NavHint_t, EZ2_NavClimb_t, FullNavJumpLink_t

class dtNavMesh;

struct FullNavTriangle_t
{
	Vector v0;
	Vector v1;
	Vector v2;
};

struct FullNavObstacle_t
{
	std::vector<Vector> footprint;
	float zMin;
	float zMax;
};

struct FullNavExtras_t
{
	std::vector<FullNavObstacle_t> obstacles;
	std::vector<FullNavJumpLink_t> jumps;
	std::vector<EZ2_NavHint_t> entityHints;
	std::vector<EZ2_NavClimb_t> climbs;
	float jumpRadius;

	FullNavExtras_t() : jumpRadius(48.0f) {}
};

struct FullNavBuildConfig_t
{
	float cellSize;
	float cellHeight;
	float agentHeight;
	float agentRadius;
	float agentMaxClimb;
	float agentMaxSlopeDeg;
	float tileSize;

	FullNavBuildConfig_t()
		: cellSize(8.0f)
		, cellHeight(4.0f)
		, agentHeight(72.0f)
		, agentRadius(16.0f)
		, agentMaxClimb(18.0f)
		, agentMaxSlopeDeg(45.0f)
		, tileSize(384.0f)
	{
	}
};

bool BuildAndSaveFullSoloNavMesh(
	const char* pszMapName,
	const std::vector<FullNavTriangle_t>& triangles,
	const FullNavBuildConfig_t& config,
	bool bAttachImmediately = true,
	const FullNavExtras_t* pExtras = NULL,
	bool bSaveToDisk = true,
	const char* pszCustomSuffix = NULL
);

#endif // EZ2_NAVMESH_BUILDER_FULL_H