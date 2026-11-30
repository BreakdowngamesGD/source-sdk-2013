//=============================================================================
// navmesh_dynamic.cpp
// Runtime state layered over the baked navmesh:
//   - door state      -> per-polyRef CLEAR / DOOR (cost) / BLOCKED (impassable)
//   - danger zones    -> extra path cost near grenades etc.
//   - hint state      -> CAI_Hint enabled/disabled mirrored onto baked hints
//   - prop obstacles  -> resting physics props & solid dynamic props added as
//                        dtTileCache box obstacles (dynamic tile rebuilds)
//   - failed jumps    -> off-mesh jump links an NPC couldn't make are skipped
// Works across multi-tile dtTileCache full meshes and solo _node.nav meshes.
//=============================================================================
#include "cbase.h"
#include "NavMeshDynamic.h"
#include "ai_basenpc.h"
#include "NavMeshManager.h"
#include "NavMeshBuilder_Node.h"   // EZ2_NAV_AREA_*
#include "DetourNavMesh.h"
#include "DetourTileCache.h"
#include "DetourCommon.h"
#include "ai_hint.h"
#include "ai_dynamiclink.h"
#include "ai_link.h"
#include "ai_node.h"
#include "ai_network.h"
#include "basetoggle.h"
#include "props.h"
#include "collisionproperty.h"
#include "igamesystem.h"
#include "BasePropDoor.h"
#include "NavMeshCover.h"
#include <vector>
#include <map>
#include <float.h>
#include "vphysics_interface.h"
// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

static ConVar ez2_nav_door_penalty("ez2_nav_door_penalty", "150", 0, "Path cost (~units of detour) for passing through a closed, openable door");
static ConVar ez2_nav_func_door_blocks("ez2_nav_func_door_blocks", "1", 0, "1 = closed func_door/func_door_rotating are impassable (NPCs can't open them), 0 = treat like openable doors");
static ConVar ez2_nav_prop_carve("ez2_nav_prop_carve", "1", 0, "Avoid resting physics props via dtTileCache dynamic obstacles");
static ConVar ez2_nav_prop_carve_minheight("ez2_nav_prop_carve_minheight", "20", 0, "Resting physics props shorter than this (world AABB height) never count as nav obstacles");
static ConVar ez2_nav_prop_carve_minmass("ez2_nav_prop_carve_minmass", "0", 0, "Resting physics props lighter than this (kg) never count as nav obstacles (0 = no mass filter)");
static ConVar ez2_nav_prop_carve_pad("ez2_nav_prop_carve_pad", "0", 0, "Extra horizontal padding (units, beyond baked walkableRadius) around dynamic prop obstacles");

namespace
{
	struct DoorRec_t
	{
		EHANDLE                hDoor;
		std::vector<dtPolyRef> polys;
		bool                   bMapped;
		DoorRec_t() : bMapped(false) {}
	};

	struct Danger_t
	{
		Vector pos;
		float  radius;
		float  penalty;
		float  expire;
	};

	struct BlockedZone_t
	{
		Vector pos;
		float  radius;
		float  expire;
	};

	struct DangerSrc_t { const char* pszClass; float radius; float penalty; };
	static const DangerSrc_t s_DangerSrc[] =
	{
		{ "npc_grenade_frag",  192.0f, 8.0f },
		{ "grenade_ar2",       160.0f, 6.0f },
		{ "prop_combine_ball", 128.0f, 6.0f },
	};

	static const int MAX_DANGERS = 32;
	static const int MAX_FAILED_JUMPS = 64;
	static const int MAX_BLOCKED_ZONES = 64;

	// A jump link (either direction) that an NPC failed or couldn't make
	struct FailedJump_t
	{
		Vector a;
		Vector b;
		float  expire;
	};

	// Tracked dynamic obstacle registered with dtTileCache
	struct PropObstacle_t
	{
		EHANDLE       hProp;
		Vector        origin;
		QAngle        angles;
		dtObstacleRef obRef;
		bool          bSeenThisPass;

		PropObstacle_t() : origin(vec3_origin), angles(vec3_angle), obRef(0), bSeenThisPass(false) {}
	};

	static dtNavMesh* s_pMesh = NULL;
	static std::map<dtPolyRef, unsigned char>            s_PolyState;
	static std::map<dtPolyRef, float>                    s_PolyBlockUntil;
	static std::vector<BlockedZone_t>                    s_BlockedZones;
	static std::vector<DoorRec_t>                        s_Doors;
	static std::vector<Danger_t>                         s_ManualDangers;
	static std::vector<Danger_t>                         s_AutoDangers;
	static std::vector<FailedJump_t>                     s_FailedJumps;
	static std::map<CAI_DynamicLink*, std::vector<dtPolyRef> > s_LinkPolys;
	static std::vector<PropObstacle_t>                   s_PropObstacles;
	static std::vector<PropObstacle_t>                   s_DynPropObstacles;
	static float                                         s_flNextFast = 0.0f;
	static float                                         s_flNextHints = 0.0f;

	inline void DetourToSrc(const float* p, Vector& out)
	{
		out.x = p[0];
		out.y = -p[2];
		out.z = p[1];
	}

	inline void SrcToDetour(const Vector& in, float out[3])
	{
		out[0] = in.x;
		out[1] = in.z;
		out[2] = -in.y;
	}

	// True if a link between a and b (either direction) is currently blacklisted
	bool IsJumpRecentlyFailed(const Vector& a, const Vector& b)
	{
		if (s_FailedJumps.empty())
			return false;

		const float r2 = 64.0f * 64.0f;
		const float now = gpGlobals->curtime;
		for (size_t i = 0; i < s_FailedJumps.size(); ++i)
		{
			const FailedJump_t& f = s_FailedJumps[i];
			if (f.expire <= now)
				continue;
			if ((f.a.DistToSqr(a) < r2 && f.b.DistToSqr(b) < r2) ||
				(f.a.DistToSqr(b) < r2 && f.b.DistToSqr(a) < r2))
				return true;
		}
		return false;
	}

	// Closed + openable = DOOR, closed + locked/unopenable = BLOCKED, open/not a door = CLEAR
	int GetDoorBlockState(CBaseEntity* pEnt)
	{
		if (FClassnameIs(pEnt, "prop_door_rotating"))
		{
			CBasePropDoor* pDoor = dynamic_cast<CBasePropDoor*>(pEnt);
			if (!pDoor || !pDoor->IsDoorClosed())
				return EZ2_NAVDYN_CLEAR;
			return pDoor->IsDoorLocked() ? EZ2_NAVDYN_BLOCKED : EZ2_NAVDYN_DOOR;
		}

		CBaseToggle* pToggle = dynamic_cast<CBaseToggle*>(pEnt);
		if (!pToggle || pToggle->m_toggle_state != TS_AT_BOTTOM)
			return EZ2_NAVDYN_CLEAR;

		return ez2_nav_func_door_blocks.GetBool() ? EZ2_NAVDYN_BLOCKED : EZ2_NAVDYN_DOOR;
	}

	// Which polys does the (closed) door footprint overlap? Scanned across all tiles.
	void MapDoorPolys(const dtNavMesh* pMesh, const Vector& mins, const Vector& maxs, std::vector<dtPolyRef>& out)
	{
		out.clear();
		if (!pMesh)
			return;

		const float pad = 24.0f;
		const float fp[12] =
		{
			mins.x - pad, 0.0f, -(mins.y - pad),
			maxs.x + pad, 0.0f, -(mins.y - pad),
			maxs.x + pad, 0.0f, -(maxs.y + pad),
			mins.x - pad, 0.0f, -(maxs.y + pad)
		};

		const float dMinX = mins.x - pad, dMaxX = maxs.x + pad;
		const float dMinZ = -(maxs.y + pad), dMaxZ = -(mins.y - pad);
		const float dMinY = mins.z - 24.0f, dMaxY = maxs.z;

		for (int t = 0; t < pMesh->getMaxTiles(); ++t)
		{
			const dtMeshTile* pTile = pMesh->getTile(t);
			if (!pTile || !pTile->header)
				continue;

			if (pTile->header->bmax[0] < dMinX || pTile->header->bmin[0] > dMaxX ||
				pTile->header->bmax[2] < dMinZ || pTile->header->bmin[2] > dMaxZ ||
				pTile->header->bmax[1] < dMinY || pTile->header->bmin[1] > dMaxY)
			{
				continue;
			}

			const dtPolyRef base = pMesh->getPolyRefBase(pTile);
			for (int i = 0; i < pTile->header->polyCount; ++i)
			{
				const dtPoly* p = &pTile->polys[i];
				if (p->getType() != DT_POLYTYPE_GROUND)
					continue;

				float pv[DT_VERTS_PER_POLYGON * 3];
				float minX = FLT_MAX, maxX = -FLT_MAX, minZ = FLT_MAX, maxZ = -FLT_MAX, sumY = 0.0f;
				for (int v = 0; v < p->vertCount; ++v)
				{
					const float* src = &pTile->verts[p->verts[v] * 3];
					pv[v * 3 + 0] = src[0];
					pv[v * 3 + 1] = src[1];
					pv[v * 3 + 2] = src[2];
					minX = MIN(minX, src[0]); maxX = MAX(maxX, src[0]);
					minZ = MIN(minZ, src[2]); maxZ = MAX(maxZ, src[2]);
					sumY += src[1];
				}

				const float cy = sumY / (float)p->vertCount;   // Detour Y == Source Z
				if (cy < dMinY || cy > dMaxY)
					continue;

				// Huge polys spanning a doorway would penalise a whole room; skip them
				if ((maxX - minX) > 256.0f || (maxZ - minZ) > 256.0f)
					continue;

				if (dtOverlapPolyPoly2D(fp, 4, pv, p->vertCount))
					out.push_back(base | (dtPolyRef)i);
			}
		}
	}

	// Polys of the node mesh that were baked as DYNLINK corridors along this link
	void MapLinkPolys(const dtNavMesh* pMesh, const Vector& a, const Vector& b, std::vector<dtPolyRef>& out)
	{
		out.clear();
		if (!pMesh)
			return;

		const float pa[3] = { a.x, a.z, -a.y }, pb[3] = { b.x, b.z, -b.y };
		const float sMinX = MIN(pa[0], pb[0]) - 64.0f, sMaxX = MAX(pa[0], pb[0]) + 64.0f;
		const float sMinZ = MIN(pa[2], pb[2]) - 64.0f, sMaxZ = MAX(pa[2], pb[2]) + 64.0f;

		for (int ti = 0; ti < pMesh->getMaxTiles(); ++ti)
		{
			const dtMeshTile* t = pMesh->getTile(ti);
			if (!t || !t->header)
				continue;

			if (t->header->bmax[0] < sMinX || t->header->bmin[0] > sMaxX ||
				t->header->bmax[2] < sMinZ || t->header->bmin[2] > sMaxZ)
			{
				continue;
			}

			const dtPolyRef base = pMesh->getPolyRefBase(t);
			for (int i = 0; i < t->header->polyCount; ++i)
			{
				const dtPoly* p = &t->polys[i];
				if (p->getType() != DT_POLYTYPE_GROUND || p->getArea() != EZ2_NAV_AREA_DYNLINK)
					continue;

				float c[3] = { 0, 0, 0 };
				for (int v = 0; v < p->vertCount; ++v)
					for (int k = 0; k < 3; ++k)
						c[k] += t->verts[p->verts[v] * 3 + k] / (float)p->vertCount;

				float tt;
				if (dtDistancePtSegSqr2D(c, pa, pb, tt) > 48.0f * 48.0f)
					continue;
				if (fabsf(c[1] - (pa[1] + (pb[1] - pa[1]) * tt)) > 64.0f)
					continue;
				out.push_back(base | (dtPolyRef)i);
			}
		}
	}

	void ApplyBlockedZoneToMesh(const BlockedZone_t& z)
	{
		dtNavMeshQuery* pQuery = g_EZ2NavMeshManager.GetNavMeshQuery();
		if (!pQuery)
			return;

		const float c[3] = { z.pos.x, z.pos.z, -z.pos.y };
		const float ext[3] = { z.radius, 48.0f, z.radius };
		dtQueryFilter f;
		dtPolyRef refs[32];
		int n = 0;
		if (dtStatusFailed(pQuery->queryPolygons(c, ext, &f, refs, &n, 32)))
			return;

		for (int i = 0; i < n; ++i)
		{
			std::map<dtPolyRef, float>::iterator it = s_PolyBlockUntil.find(refs[i]);
			if (it == s_PolyBlockUntil.end() || it->second < z.expire)
				s_PolyBlockUntil[refs[i]] = z.expire;
		}
	}

	void RebuildBlockedPolys()
	{
		s_PolyBlockUntil.clear();
		if (!gpGlobals)
			return;
		const float now = gpGlobals->curtime;
		for (int i = (int)s_BlockedZones.size() - 1; i >= 0; --i)
		{
			if (s_BlockedZones[i].expire <= now)
				s_BlockedZones.erase(s_BlockedZones.begin() + i);
		}
		for (size_t i = 0; i < s_BlockedZones.size(); ++i)
			ApplyBlockedZoneToMesh(s_BlockedZones[i]);
	}

	// Live state of info_node_link / link controllers: OFF (and not NPC-restricted) = impassable
	void UpdateDynamicLinks(const dtNavMesh* pMesh)
	{
		if (!g_pBigAINet || !pMesh)
			return;

		for (CAI_DynamicLink* p = CAI_DynamicLink::m_pAllDynamicLinks; p; p = p->m_pNextDynamicLink)
		{
			if (p->m_nLinkState != LINK_OFF || p->m_strAllowUse != NULL_STRING)
				continue;
			if (p->m_nSrcID == NO_NODE || p->m_nDestID == NO_NODE)
				continue;

			std::map<CAI_DynamicLink*, std::vector<dtPolyRef> >::iterator it = s_LinkPolys.find(p);
			if (it == s_LinkPolys.end())
			{
				std::vector<dtPolyRef> polys;
				CAI_Node* a = g_pBigAINet->GetNode(p->m_nSrcID, false);
				CAI_Node* b = g_pBigAINet->GetNode(p->m_nDestID, false);
				if (a && b)
					MapLinkPolys(pMesh, a->GetOrigin(), b->GetOrigin(), polys);
				it = s_LinkPolys.insert(std::make_pair(p, polys)).first;
			}

			for (size_t k = 0; k < it->second.size(); ++k)
				s_PolyState[it->second[k]] = (unsigned char)EZ2_NAVDYN_BLOCKED;
		}
	}

	// At rest = asleep (or motion-disabled) and resting on world geometry
	bool PropIsAtRest(CBaseEntity* pEnt)
	{
		IPhysicsObject* pPhys = pEnt->VPhysicsGetObject();
		if (!pPhys)
			return false;
		if (pPhys->IsMoveable() && !pPhys->IsAsleep())
			return false;

		Vector mins, maxs;
		pEnt->CollisionProp()->WorldSpaceAABB(&mins, &maxs);
		const Vector c = pEnt->WorldSpaceCenter();

		trace_t tr;
		UTIL_TraceLine(Vector(c.x, c.y, mins.z + 2.0f), Vector(c.x, c.y, mins.z - 6.0f),
			MASK_NPCSOLID_BRUSHONLY, pEnt, COLLISION_GROUP_NONE, &tr);
		return tr.DidHit() && tr.plane.normal.z > 0.7f;
	}

	bool PoseClose(const PropObstacle_t& rec, CBaseEntity* pEnt)
	{
		if (rec.hProp.Get() != pEnt)
			return false;
		if (rec.origin.DistToSqr(pEnt->GetAbsOrigin()) > 1.0f)
			return false;
		const QAngle& ang = pEnt->GetAbsAngles();
		return fabsf(AngleDiff(rec.angles.x, ang.x)) <= 2.0f &&
			fabsf(AngleDiff(rec.angles.y, ang.y)) <= 2.0f &&
			fabsf(AngleDiff(rec.angles.z, ang.z)) <= 2.0f;
	}

	// Computes an oriented box obstacle in Detour coordinates, inflated by walkableRadius
	// horizontally (dtTileCache applies obstacles AFTER erosion) and padded in Z to catch floor spans.
	bool AddPropBoxObstacle(dtTileCache* pTileCache, CBaseEntity* pEnt, dtObstacleRef* outRef)
	{
		if (!pTileCache || !pEnt || !outRef)
			return false;

		*outRef = 0;
		CCollisionProperty* pCol = pEnt->CollisionProp();
		if (!pCol)
			return false;

		const Vector obbMin = pCol->OBBMins();
		const Vector obbMax = pCol->OBBMaxs();
		const Vector localHalf = (obbMax - obbMin) * 0.5f;
		if (localHalf.x <= 0.5f || localHalf.y <= 0.5f || localHalf.z <= 0.5f)
			return false;

		Vector wmin, wmax;
		pCol->WorldSpaceAABB(&wmin, &wmax);

		const float zLow = wmin.z - 24.0f;
		const float zHigh = wmax.z + 4.0f;
		const float centerZ = 0.5f * (zLow + zHigh);
		const float halfZ = 0.5f * (zHigh - zLow);

		const dtTileCacheParams* pParams = pTileCache->getParams();
		const float padXZ = (pParams ? pParams->walkableRadius : 16.0f) + MAX(0.0f, ez2_nav_prop_carve_pad.GetFloat());

		const matrix3x4_t& colToWorld = pCol->CollisionToWorldTransform();
		const QAngle ang = pCol->GetCollisionAngles();
		const float pitch = fabsf(AngleNormalize(ang.x));
		const float roll = fabsf(AngleNormalize(ang.z));

		Vector srcCenter;
		Vector srcHalfExt;
		float yawDeg = ang.y;

		if (pitch <= 5.0f && roll <= 5.0f)
		{
			const Vector localCenter = 0.5f * (obbMin + obbMax);
			Vector worldCenter;
			VectorTransform(localCenter, colToWorld, worldCenter);
			srcCenter = Vector(worldCenter.x, worldCenter.y, centerZ);
			srcHalfExt = Vector(localHalf.x + padXZ, localHalf.y + padXZ, halfZ);
		}
		else
		{
			// Tilted prop: find minimum-area 2D oriented box enclosing all 8 OBB corners in XY
			Vector corners[8];
			for (int i = 0; i < 8; ++i)
			{
				const Vector lc((i & 1) ? obbMax.x : obbMin.x,
					(i & 2) ? obbMax.y : obbMin.y,
					(i & 4) ? obbMax.z : obbMin.z);
				VectorTransform(lc, colToWorld, corners[i]);
			}

			float bestArea = FLT_MAX;
			float bestTheta = 0.0f;
			float bestMinU = 0.0f, bestMaxU = 0.0f, bestMinV = 0.0f, bestMaxV = 0.0f;

			for (int k = 0; k < 16; ++k)
			{
				const float theta = (k * M_PI * 0.5f) / 16.0f;
				const float ux = cosf(theta), uy = sinf(theta);
				const float vx = -uy, vy = ux;

				float minU = FLT_MAX, maxU = -FLT_MAX, minV = FLT_MAX, maxV = -FLT_MAX;
				for (int c = 0; c < 8; ++c)
				{
					const float u = corners[c].x * ux + corners[c].y * uy;
					const float v = corners[c].x * vx + corners[c].y * vy;
					minU = MIN(minU, u); maxU = MAX(maxU, u);
					minV = MIN(minV, v); maxV = MAX(maxV, v);
				}

				const float area = (maxU - minU) * (maxV - minV);
				if (area < bestArea)
				{
					bestArea = area;
					bestTheta = theta;
					bestMinU = minU; bestMaxU = maxU;
					bestMinV = minV; bestMaxV = maxV;
				}
			}

			const float cu = 0.5f * (bestMinU + bestMaxU);
			const float cv = 0.5f * (bestMinV + bestMaxV);
			const float ux = cosf(bestTheta), uy = sinf(bestTheta);
			srcCenter = Vector(ux * cu - uy * cv, uy * cu + ux * cv, centerZ);
			srcHalfExt = Vector(0.5f * (bestMaxU - bestMinU) + padXZ,
				0.5f * (bestMaxV - bestMinV) + padXZ,
				halfZ);
			yawDeg = RAD2DEG(bestTheta);
		}

		float dtCenter[3] = { srcCenter.x, srcCenter.z, -srcCenter.y };
		float dtHalf[3] = { srcHalfExt.x, srcHalfExt.z, srcHalfExt.y };

		// Skip adding obstacles outside the tile-cache grid (prevents orphaned obstacle slots)
		const float maxr = 1.41f * MAX(dtHalf[0], dtHalf[2]);
		const float qmin[3] = { dtCenter[0] - maxr, dtCenter[1] - dtHalf[1], dtCenter[2] - maxr };
		const float qmax[3] = { dtCenter[0] + maxr, dtCenter[1] + dtHalf[1], dtCenter[2] + maxr };
		dtCompressedTileRef hitTiles[1];
		int nHit = 0;
		if (dtStatusFailed(pTileCache->queryTiles(qmin, qmax, hitTiles, &nHit, 1)) || nHit <= 0)
			return false;

		return dtStatusSucceed(pTileCache->addBoxObstacle(dtCenter, dtHalf, DEG2RAD(yawDeg), outRef)) && (*outRef != 0);
	}

	bool UpdatePropObstacles(dtTileCache* pTileCache)
	{
		if (!pTileCache)
			return false;

		bool bAnyRebuilt = false;
		int pendingOps = 0;

		auto FlushBatchIfNeeded = [&](bool bForce)
			{
				if ((bForce && pendingOps > 0) || pendingOps >= 32)
				{
					bool bStepRebuilt = false;
					g_EZ2NavMeshManager.FlushTileCache(&bStepRebuilt);
					if (bStepRebuilt)
						bAnyRebuilt = true;
					pendingOps = 0;
				}
			};

		// Prune destroyed dynamic-prop obstacles
		for (int i = (int)s_DynPropObstacles.size() - 1; i >= 0; --i)
		{
			if (!s_DynPropObstacles[i].hProp.Get())
			{
				pTileCache->removeObstacle(s_DynPropObstacles[i].obRef);
				++pendingOps;
				s_DynPropObstacles.erase(s_DynPropObstacles.begin() + i);
				FlushBatchIfNeeded(false);
			}
		}

		for (size_t i = 0; i < s_PropObstacles.size(); ++i)
			s_PropObstacles[i].bSeenThisPass = false;

		if (ez2_nav_prop_carve.GetBool())
		{
			static const char* s_PropClasses[] =
			{
				"prop_physics", "prop_physics_multiplayer", "prop_physics_override",
				"prop_physics_respawnable", "physics_prop"
			};

			for (int c = 0; c < ARRAYSIZE(s_PropClasses); ++c)
			{
				for (CBaseEntity* pEnt = gEntList.FindEntityByClassname(NULL, s_PropClasses[c]); pEnt;
					pEnt = gEntList.FindEntityByClassname(pEnt, s_PropClasses[c]))
				{
					if (pEnt->IsSolidFlagSet(FSOLID_NOT_SOLID) || pEnt->IsEffectActive(EF_NODRAW) ||
						pEnt->GetCollisionGroup() == COLLISION_GROUP_DEBRIS)
						continue;

					Vector pmin, pmax;
					pEnt->CollisionProp()->WorldSpaceAABB(&pmin, &pmax);
					if (pmax.z - pmin.z < ez2_nav_prop_carve_minheight.GetFloat())
						continue;

					IPhysicsObject* pPropPhys = pEnt->VPhysicsGetObject();
					if (pPropPhys && pPropPhys->GetMass() < ez2_nav_prop_carve_minmass.GetFloat())
						continue;

					if (!PropIsAtRest(pEnt))
						continue;

					int existingIdx = -1;
					for (size_t k = 0; k < s_PropObstacles.size(); ++k)
					{
						if (s_PropObstacles[k].hProp.Get() == pEnt)
						{
							existingIdx = (int)k;
							break;
						}
					}

					if (existingIdx >= 0)
					{
						PropObstacle_t& rec = s_PropObstacles[existingIdx];
						if (PoseClose(rec, pEnt))
						{
							rec.bSeenThisPass = true;
							continue;
						}

						pTileCache->removeObstacle(rec.obRef);
						++pendingOps;
						FlushBatchIfNeeded(false);

						dtObstacleRef newRef = 0;
						if (AddPropBoxObstacle(pTileCache, pEnt, &newRef))
						{
							rec.origin = pEnt->GetAbsOrigin();
							rec.angles = pEnt->GetAbsAngles();
							rec.obRef = newRef;
							rec.bSeenThisPass = true;
							++pendingOps;
							FlushBatchIfNeeded(false);
						}
						else
						{
							s_PropObstacles.erase(s_PropObstacles.begin() + existingIdx);
						}
					}
					else
					{
						dtObstacleRef newRef = 0;
						if (AddPropBoxObstacle(pTileCache, pEnt, &newRef))
						{
							PropObstacle_t rec;
							rec.hProp = pEnt;
							rec.origin = pEnt->GetAbsOrigin();
							rec.angles = pEnt->GetAbsAngles();
							rec.obRef = newRef;
							rec.bSeenThisPass = true;
							s_PropObstacles.push_back(rec);
							++pendingOps;
							FlushBatchIfNeeded(false);
						}
					}
				}
			}
		}

		// Remove obstacles for props that woke up, moved, broke, or when ez2_nav_prop_carve == 0
		for (int i = (int)s_PropObstacles.size() - 1; i >= 0; --i)
		{
			if (!s_PropObstacles[i].bSeenThisPass)
			{
				pTileCache->removeObstacle(s_PropObstacles[i].obRef);
				s_PropObstacles.erase(s_PropObstacles.begin() + i);
				++pendingOps;
				FlushBatchIfNeeded(false);
			}
		}

		FlushBatchIfNeeded(true);
		return bAnyRebuilt;
	}

	void UpdateDoors(dtNavMesh* pMesh, bool bForceRemap)
	{
		if (!pMesh)
			return;

		if (pMesh != s_pMesh)
		{
			s_pMesh = pMesh;
			s_Doors.clear();
			s_PolyState.clear();
			s_PolyBlockUntil.clear();
			s_BlockedZones.clear();
			s_LinkPolys.clear();
			s_FailedJumps.clear();   // new mesh: old link positions may no longer exist
			s_PropObstacles.clear();
			s_DynPropObstacles.clear();
			bForceRemap = true;
		}
		else if (bForceRemap)
		{
			for (size_t i = 0; i < s_Doors.size(); ++i)
			{
				s_Doors[i].bMapped = false;
				s_Doors[i].polys.clear();
			}
			s_LinkPolys.clear();
			RebuildBlockedPolys();
		}

		for (int i = (int)s_Doors.size() - 1; i >= 0; --i)
		{
			if (!s_Doors[i].hDoor.Get())
				s_Doors.erase(s_Doors.begin() + i);
		}

		static const char* s_Classes[] = { "prop_door_rotating", "func_door", "func_door_rotating" };
		for (int c = 0; c < 3; ++c)
		{
			for (CBaseEntity* pEnt = gEntList.FindEntityByClassname(NULL, s_Classes[c]); pEnt; pEnt = gEntList.FindEntityByClassname(pEnt, s_Classes[c]))
			{
				bool bKnown = false;
				for (size_t i = 0; i < s_Doors.size(); ++i)
				{
					if (s_Doors[i].hDoor.Get() == pEnt) { bKnown = true; break; }
				}
				if (!bKnown)
				{
					DoorRec_t rec;
					rec.hDoor = pEnt;
					s_Doors.push_back(rec);
				}
			}
		}

		s_PolyState.clear();

		for (size_t i = 0; i < s_Doors.size(); ++i)
		{
			DoorRec_t& rec = s_Doors[i];
			CBaseEntity* pDoor = rec.hDoor.Get();
			if (!pDoor)
				continue;

			const int state = GetDoorBlockState(pDoor);
			if (state == EZ2_NAVDYN_CLEAR)
				continue;

			// Map polys the first time we see the door at rest/closed (bounds are valid then)
			if (!rec.bMapped)
			{
				Vector mins, maxs;
				pDoor->CollisionProp()->WorldSpaceSurroundingBounds(&mins, &maxs);
				MapDoorPolys(pMesh, mins, maxs, rec.polys);
				rec.bMapped = true;
			}

			for (size_t k = 0; k < rec.polys.size(); ++k)
			{
				const dtPolyRef ref = rec.polys[k];
				std::map<dtPolyRef, unsigned char>::iterator it = s_PolyState.find(ref);
				if (it == s_PolyState.end() || it->second < (unsigned char)state)
					s_PolyState[ref] = (unsigned char)state;
			}
		}
		UpdateDynamicLinks(pMesh);
	}

	void UpdateDangers()
	{
		const float now = gpGlobals->curtime;

		for (int i = (int)s_ManualDangers.size() - 1; i >= 0; --i)
		{
			if (s_ManualDangers[i].expire <= now)
				s_ManualDangers.erase(s_ManualDangers.begin() + i);
		}

		// Drop expired jump blacklist entries
		for (int i = (int)s_FailedJumps.size() - 1; i >= 0; --i)
		{
			if (s_FailedJumps[i].expire <= now)
				s_FailedJumps.erase(s_FailedJumps.begin() + i);
		}

		s_AutoDangers.clear();
		for (int c = 0; c < ARRAYSIZE(s_DangerSrc); ++c)
		{
			for (CBaseEntity* pEnt = gEntList.FindEntityByClassname(NULL, s_DangerSrc[c].pszClass); pEnt; pEnt = gEntList.FindEntityByClassname(pEnt, s_DangerSrc[c].pszClass))
			{
				if ((int)s_AutoDangers.size() >= MAX_DANGERS)
					return;

				Danger_t d;
				d.pos = pEnt->GetAbsOrigin();
				d.radius = s_DangerSrc[c].radius;
				d.penalty = s_DangerSrc[c].penalty;
				d.expire = 0.0f;
				s_AutoDangers.push_back(d);
			}
		}
	}

	// Mirror CAI_Hint enabled/disabled state onto baked hints (matched by Hammer ID)
	void UpdateHints()
	{
		std::vector<EZ2_NavHint_t>& hints = g_EZ2NavMeshManager.AccessNavHints();
		if (hints.empty())
			return;

		std::map<int, CAI_Hint*> live;
		AIHintIter_t it;
		for (CAI_Hint* p = CAI_HintManager::GetFirstHint(&it); p; p = CAI_HintManager::GetNextHint(&it))
			live[p->GetWCId()] = p;

		for (size_t i = 0; i < hints.size(); ++i)
		{
			EZ2_NavHint_t& h = hints[i];
			if (h.sourceWCNodeID <= 0)
				continue;   // generated cover hints have no source entity

			std::map<int, CAI_Hint*>::const_iterator f = live.find(h.sourceWCNodeID);
			if (f == live.end())
			{
				h.bDisabled = true;   // entity gone
				continue;
			}

			CAI_Hint* pHint = f->second;
			h.bDisabled = pHint->IsDisabled();

			// Follow the entity if it moved (e.g. parented to a physics prop)
			const Vector org = pHint->GetAbsOrigin();
			if (h.vecLiveOrigin == vec3_invalid)
			{
				h.vecLiveOrigin = org;   // first sight: baked position is still valid
				continue;
			}
			if (org.DistToSqr(h.vecLiveOrigin) < 4.0f)
				continue;

			h.vecLiveOrigin = org;

			Vector pos;
			pHint->GetPosition(HULL_HUMAN, &pos);
			trace_t tr;
			UTIL_TraceLine(pos + Vector(0, 0, 16), pos - Vector(0, 0, 64), MASK_NPCSOLID_BRUSHONLY, NULL, COLLISION_GROUP_NONE, &tr);
			h.vecPos = tr.DidHit() ? tr.endpos : pos;
			h.flYaw = pHint->Yaw();
			g_EZ2NavMeshManager.SnapHintToMesh(h);   // polyRef == 0 => skipped by queries until it lands on mesh again
		}
	}

	void ResetAll()
	{
		s_pMesh = NULL;
		s_PolyState.clear();
		s_PolyBlockUntil.clear();
		s_BlockedZones.clear();
		s_Doors.clear();
		s_ManualDangers.clear();
		s_AutoDangers.clear();
		s_FailedJumps.clear();
		s_flNextFast = 0.0f;
		s_flNextHints = 0.0f;
		s_LinkPolys.clear();
		s_PropObstacles.clear();
		s_DynPropObstacles.clear();
	}
} // end anonymous namespace

//-----------------------------------------------------------------------------
// Public API
//-----------------------------------------------------------------------------
bool EZ2_NavIsPointWalkable(const Vector& p, float maxDistXZ)
{
	dtNavMeshQuery* q = g_EZ2NavMeshManager.GetNavMeshQuery();
	if (!q)
		return true;

	const float c[3] = { p.x, p.z, -p.y };
	const float ext[3] = { MAX(maxDistXZ, 16.0f), 48.0f, MAX(maxDistXZ, 16.0f) };
	dtQueryFilter f;
	dtPolyRef ref = 0;
	float nearest[3] = { 0, 0, 0 };
	if (dtStatusFailed(q->findNearestPoly(c, ext, &f, &ref, nearest)) || !ref)
		return false;

	const float dx = nearest[0] - c[0];
	const float dz = nearest[2] - c[2];
	if ((dx * dx + dz * dz) > (maxDistXZ * maxDistXZ))
		return false;

	return (EZ2_NavGetDynState((unsigned int)ref) != EZ2_NAVDYN_BLOCKED);
}

void EZ2_NavUpdatePropObstacle(CBaseEntity* pProp)
{
	if (!pProp || !gpGlobals)
		return;

	if (dynamic_cast<CPhysicsProp*>(pProp) != NULL)
		return;

	const bool bShouldBlock = !pProp->IsEffectActive(EF_NODRAW) && !pProp->IsSolidFlagSet(FSOLID_NOT_SOLID);

	dtTileCache* pTileCache = g_EZ2NavMeshManager.GetTileCache();
	dtNavMesh* pMesh = g_EZ2NavMeshManager.GetNavMesh();
	if (pTileCache && pMesh)
	{
		if (pMesh != s_pMesh)
			UpdateDoors(pMesh, true);

		int idx = -1;
		for (size_t i = 0; i < s_DynPropObstacles.size(); ++i)
		{
			if (s_DynPropObstacles[i].hProp.Get() == pProp)
			{
				idx = (int)i;
				break;
			}
		}

		bool bChanged = false;
		if (!bShouldBlock)
		{
			if (idx >= 0)
			{
				pTileCache->removeObstacle(s_DynPropObstacles[idx].obRef);
				s_DynPropObstacles.erase(s_DynPropObstacles.begin() + idx);
				bChanged = true;
			}
		}
		else
		{
			Vector pmin, pmax;
			pProp->CollisionProp()->WorldSpaceAABB(&pmin, &pmax);
			const float maxXY = MAX(pmax.x - pmin.x, pmax.y - pmin.y) * 0.5f;
			if (maxXY >= 16.0f && (pmax.z - pmin.z) >= ez2_nav_prop_carve_minheight.GetFloat())
			{
				if (idx >= 0)
				{
					if (!PoseClose(s_DynPropObstacles[idx], pProp))
					{
						pTileCache->removeObstacle(s_DynPropObstacles[idx].obRef);
						dtObstacleRef newRef = 0;
						if (AddPropBoxObstacle(pTileCache, pProp, &newRef))
						{
							s_DynPropObstacles[idx].origin = pProp->GetAbsOrigin();
							s_DynPropObstacles[idx].angles = pProp->GetAbsAngles();
							s_DynPropObstacles[idx].obRef = newRef;
						}
						else
						{
							s_DynPropObstacles.erase(s_DynPropObstacles.begin() + idx);
						}
						bChanged = true;
					}
				}
				else
				{
					dtObstacleRef newRef = 0;
					if (AddPropBoxObstacle(pTileCache, pProp, &newRef))
					{
						PropObstacle_t rec;
						rec.hProp = pProp;
						rec.origin = pProp->GetAbsOrigin();
						rec.angles = pProp->GetAbsAngles();
						rec.obRef = newRef;
						s_DynPropObstacles.push_back(rec);
						bChanged = true;
					}
				}
			}
		}

		if (bChanged)
		{
			bool bRebuilt = false;
			g_EZ2NavMeshManager.FlushTileCache(&bRebuilt);
			if (bRebuilt)
				UpdateDoors(pMesh, true);
		}
		return;
	}

	// Solo _node.nav fallback (no dtTileCache)
	if (!bShouldBlock)
		return;

	const Vector mins = pProp->WorldAlignMins();
	const Vector maxs = pProp->WorldAlignMaxs();
	const Vector center = pProp->WorldSpaceCenter();
	const Vector ext = (maxs - mins) * 0.5f;
	const float radius = MAX(ext.x, ext.y);
	if (radius < 16.0f)
		return;

	EZ2_NavMarkBlocked(center, radius, 3600.0f);
}

void EZ2_NavCollectDynamicCoverAroundOrigin(const Vector& origin, float radius, std::vector<EZ2_NavDynCoverSpot_t>& outSpots, const Vector* pThreat)
{
	outSpots.clear();

	std::vector<EZ2_CoverSpot_t> rawSpots;
	const Vector vecThreat = pThreat ? *pThreat : origin + Vector(256.0f, 0.0f, 0.0f);
	FindCoverSpotsAroundOrigin(origin, vecThreat, radius, 64, rawSpots, false);

	outSpots.reserve(rawSpots.size());
	for (size_t i = 0; i < rawSpots.size(); ++i)
	{
		const EZ2_CoverSpot_t& src = rawSpots[i];
		EZ2_NavDynCoverSpot_t dst;
		dst.vecPos = src.vecPos;
		dst.vecCoverDir = src.vecCoverNormal;
		dst.flYaw = UTIL_VecToYaw(src.vecCoverNormal);
		dst.flHeight = src.flObstacleHeight;
		dst.bCrouchOnly = (src.kind == EZ2_COVER_LOW_SHORT);
		dst.hSourceEnt = NULL;
		outSpots.push_back(dst);
	}
}

int EZ2_NavGetDynState(unsigned int polyRef)
{
	if (!polyRef)
		return EZ2_NAVDYN_CLEAR;

	if (!s_PolyBlockUntil.empty() && gpGlobals)
	{
		std::map<dtPolyRef, float>::const_iterator itB = s_PolyBlockUntil.find((dtPolyRef)polyRef);
		if (itB != s_PolyBlockUntil.end() && itB->second > gpGlobals->curtime)
			return EZ2_NAVDYN_BLOCKED;
	}

	if (!s_PolyState.empty())
	{
		std::map<dtPolyRef, unsigned char>::const_iterator itS = s_PolyState.find((dtPolyRef)polyRef);
		if (itS != s_PolyState.end())
			return itS->second;
	}

	return EZ2_NAVDYN_CLEAR;
}

CBaseEntity* EZ2_NavGetDoorForPoly(unsigned int polyRef)
{
	if (!polyRef)
		return NULL;

	for (size_t i = 0; i < s_Doors.size(); ++i)
	{
		CBaseEntity* pDoor = s_Doors[i].hDoor.Get();
		if (!pDoor || !s_Doors[i].bMapped || GetDoorBlockState(pDoor) != EZ2_NAVDYN_DOOR)
			continue;
		for (size_t k = 0; k < s_Doors[i].polys.size(); ++k)
		{
			if (s_Doors[i].polys[k] == (dtPolyRef)polyRef)
				return pDoor;
		}
	}
	return NULL;
}

void EZ2_NavMarkBlocked(const Vector& pos, float radius, float duration)
{
	if (!gpGlobals || !g_EZ2NavMeshManager.GetNavMeshQuery())
		return;

	if ((int)s_BlockedZones.size() >= MAX_BLOCKED_ZONES)
		s_BlockedZones.erase(s_BlockedZones.begin());

	BlockedZone_t z;
	z.pos = pos;
	z.radius = radius;
	z.expire = gpGlobals->curtime + duration;
	s_BlockedZones.push_back(z);

	ApplyBlockedZoneToMesh(z);
}

// Blacklists one jump link (matched in either direction) so path queries skip it until it expires.
// This works on the link itself rather than the polys near it, so ground routes to the same spot stay open.
void EZ2_NavMarkJumpFailed(const Vector& a, const Vector& b, float duration)
{
	if (!gpGlobals)
		return;

	const float now = gpGlobals->curtime;

	// Refresh an existing entry instead of stacking duplicates
	const float r2 = 64.0f * 64.0f;
	for (size_t i = 0; i < s_FailedJumps.size(); ++i)
	{
		FailedJump_t& f = s_FailedJumps[i];
		if ((f.a.DistToSqr(a) < r2 && f.b.DistToSqr(b) < r2) ||
			(f.a.DistToSqr(b) < r2 && f.b.DistToSqr(a) < r2))
		{
			f.expire = MAX(f.expire, now + duration);
			return;
		}
	}

	for (int i = (int)s_FailedJumps.size() - 1; i >= 0; --i)
	{
		if (s_FailedJumps[i].expire <= now)
			s_FailedJumps.erase(s_FailedJumps.begin() + i);
	}

	if ((int)s_FailedJumps.size() >= MAX_FAILED_JUMPS)
		s_FailedJumps.erase(s_FailedJumps.begin());

	FailedJump_t f;
	f.a = a;
	f.b = b;
	f.expire = now + duration;
	s_FailedJumps.push_back(f);
}

int EZ2_NavGetDynStateByRef(unsigned int polyRef)
{
	return EZ2_NavGetDynState(polyRef);
}

void EZ2_NavAddDanger(const Vector& pos, float radius, float duration, float penalty)
{
	if ((int)s_ManualDangers.size() >= MAX_DANGERS)
		s_ManualDangers.erase(s_ManualDangers.begin());

	Danger_t d;
	d.pos = pos;
	d.radius = MAX(radius, 1.0f);
	d.penalty = penalty;
	d.expire = gpGlobals->curtime + duration;
	s_ManualDangers.push_back(d);
}

//-----------------------------------------------------------------------------
// Query filter
//-----------------------------------------------------------------------------
CEZ2_NavFilter::CEZ2_NavFilter(bool bCanOpenDoors, bool bCanJump, CAI_BaseNPC* pNPC, bool bCanClimb)
	: m_bCanOpenDoors(bCanOpenDoors)
	, m_bCanJump(bCanJump)
	, m_bCanClimb(bCanClimb)
	, m_pNPC(pNPC)
{
	setAreaCost(EZ2_NAV_AREA_DYNLINK, 3.0f);
	setAreaCost(EZ2_NAV_AREA_JUMP, 2.0f);
	setAreaCost(EZ2_NAV_AREA_CLIMB, 2.0f);   // matches CAI_Navigator::MovementCost doubling jump/climb
}

bool CEZ2_NavFilter::passFilter(const dtPolyRef ref, const dtMeshTile* tile, const dtPoly* poly) const
{
	if (!dtQueryFilter::passFilter(ref, tile, poly))
		return false;

	const bool bOffMesh = (poly->getType() == DT_POLYTYPE_OFFMESH_CONNECTION);
	const bool bClimb = bOffMesh && poly->getArea() == EZ2_NAV_AREA_CLIMB;

	if (bClimb && !m_bCanClimb)
		return false;
	if (!bClimb && !m_bCanJump && (bOffMesh || poly->getArea() == EZ2_NAV_AREA_JUMP))
		return false;

	if (bOffMesh)
	{
		const int idx = (int)(poly - tile->polys) - tile->header->offMeshBase;
		if (idx >= 0 && idx < tile->header->offMeshConCount)
		{
			const dtOffMeshConnection* con = &tile->offMeshCons[idx];
			Vector a, b;
			DetourToSrc(&con->pos[0], a);
			DetourToSrc(&con->pos[3], b);

			// Failed ladders share the blacklist with failed jumps
			if (IsJumpRecentlyFailed(a, b))
				return false;

			// Jump reach limits only apply to jumps, not ladders
			if (!bClimb && m_pNPC && !m_pNPC->IsJumpLegal(a, b, b) && !m_pNPC->IsJumpLegal(b, a, a))
				return false;
		}
	}

	const int state = EZ2_NavGetDynState((unsigned int)ref);
	if (state == EZ2_NAVDYN_BLOCKED)
		return false;
	if (state == EZ2_NAVDYN_DOOR && !m_bCanOpenDoors)
		return false;

	return true;
}

float CEZ2_NavFilter::getCost(const float* pa, const float* pb,
	const dtPolyRef prevRef, const dtMeshTile* prevTile, const dtPoly* prevPoly,
	const dtPolyRef curRef, const dtMeshTile* curTile, const dtPoly* curPoly,
	const dtPolyRef nextRef, const dtMeshTile* nextTile, const dtPoly* nextPoly) const
{
	float cost = dtQueryFilter::getCost(pa, pb, prevRef, prevTile, prevPoly, curRef, curTile, curPoly, nextRef, nextTile, nextPoly);

	if (curTile && curPoly && EZ2_NavGetDynState((unsigned int)curRef) == EZ2_NAVDYN_DOOR)
		cost += ez2_nav_door_penalty.GetFloat();

	if (!s_ManualDangers.empty() || !s_AutoDangers.empty())
	{
		const float mid[3] = { (pa[0] + pb[0]) * 0.5f, (pa[1] + pb[1]) * 0.5f, (pa[2] + pb[2]) * 0.5f };
		Vector vecMid;
		DetourToSrc(mid, vecMid);
		const float len = dtVdist(pa, pb);

		for (int pass = 0; pass < 2; ++pass)
		{
			const std::vector<Danger_t>& list = pass ? s_AutoDangers : s_ManualDangers;
			for (size_t i = 0; i < list.size(); ++i)
			{
				const float d = vecMid.DistTo(list[i].pos);
				if (d < list[i].radius)
					cost += len * list[i].penalty * (1.0f - d / list[i].radius);
			}
		}
	}

	return cost;
}

//-----------------------------------------------------------------------------
// Per-frame refresh
//-----------------------------------------------------------------------------
class CEZ2_NavDynamicSystem : public CAutoGameSystemPerFrame
{
public:
	CEZ2_NavDynamicSystem() : CAutoGameSystemPerFrame("EZ2_NavDynamic") {}

	virtual void LevelShutdownPostEntity() OVERRIDE { ResetAll(); }

	virtual void FrameUpdatePostEntityThink() OVERRIDE
	{
		if (!g_EZ2NavMeshManager.IsReady())
			return;

		dtNavMesh* pMesh = g_EZ2NavMeshManager.GetNavMesh();
		const float now = gpGlobals->curtime;

		if (now >= s_flNextFast)
		{
			s_flNextFast = now + 0.25f;

			// Ensure per-map state is reset if a fresh mesh was loaded/rebuilt before polling props
			if (pMesh != s_pMesh)
				UpdateDoors(pMesh, true);

			// Update dtTileCache obstacles first; any rebuilt tiles must remap door & link polyRefs
			const bool bTilesRebuilt = UpdatePropObstacles(g_EZ2NavMeshManager.GetTileCache());
			UpdateDoors(pMesh, bTilesRebuilt);
			UpdateDangers();
		}

		if (now >= s_flNextHints)
		{
			s_flNextHints = now + 1.0f;
			UpdateHints();
		}
	}
};

static CEZ2_NavDynamicSystem s_EZ2NavDynamicSystem;

CON_COMMAND(ez2_nav_danger_add, "Adds a temporary danger zone at the crosshair: ez2_nav_danger_add [radius] [seconds] [penalty]")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer)
		pPlayer = UTIL_GetLocalPlayer();
	if (!pPlayer)
		return;

	Vector vecForward;
	pPlayer->EyeVectors(&vecForward);

	trace_t tr;
	UTIL_TraceLine(pPlayer->EyePosition(), pPlayer->EyePosition() + vecForward * 4096.0f, MASK_SOLID, pPlayer, COLLISION_GROUP_NONE, &tr);

	const float radius = (args.ArgC() >= 2) ? atof(args[1]) : 192.0f;
	const float secs = (args.ArgC() >= 3) ? atof(args[2]) : 20.0f;
	const float penalty = (args.ArgC() >= 4) ? atof(args[3]) : 8.0f;

	EZ2_NavAddDanger(tr.endpos, radius, secs, penalty);
	Msg("[EZ2 NavMesh] Danger zone at (%.0f, %.0f, %.0f) r=%.0f for %.0fs\n", tr.endpos.x, tr.endpos.y, tr.endpos.z, radius, secs);
}

CON_COMMAND(ez2_nav_jump_blacklist_clear, "Clears the list of jump links NPCs have failed")
{
	s_FailedJumps.clear();
}