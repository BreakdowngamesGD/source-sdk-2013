#include "cbase.h"
#include "ai_basenpc.h"
#include "ai_motor.h"
#include "ai_hull.h"
#include "ndebugoverlay.h"
#include "hlz/NavMeshCrowd.h"
#include "hlz/NavMeshManager.h"
#include "DetourCommon.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

ConVar ez2_nav_crowd_enable("ez2_nav_crowd_enable", "1", FCVAR_CHEAT, "Enables DetourCrowd RVO2 local obstacle avoidance for NPCs.");
ConVar ez2_nav_crowd_draw("ez2_nav_crowd_draw", "0", FCVAR_CHEAT, "Visualizes DetourCrowd steering vectors (Green: Avoidance, Blue: Desired).");
ConVar ez2_nav_crowd_separation("ez2_nav_crowd_separation", "2.5", FCVAR_CHEAT, "Separation weight applied between crowd agents.");

CEZ2_CrowdManager g_EZ2CrowdManager;

namespace
{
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
}

CEZ2_CrowdManager::CEZ2_CrowdManager() : m_pCrowd(NULL), m_flLastUpdate(0.0f)
{
}

CEZ2_CrowdManager::~CEZ2_CrowdManager()
{
	Shutdown();
}

bool CEZ2_CrowdManager::Init(dtNavMesh* pNavMesh)
{
	Shutdown();

	if (!pNavMesh)
		return false;

	m_pCrowd = dtAllocCrowd();
	if (!m_pCrowd)
		return false;

	// Max 64 agents, maximum agent radius 48.0 (covers Large Hunters/Antlions)
	if (!m_pCrowd->init(MAX_CROWD_AGENTS, 48.0f, pNavMesh))
	{
		Shutdown();
		return false;
	}

	// Configure default adaptive avoidance query (Index 3: High quality)
	dtObstacleAvoidanceParams params;
	memset(&params, 0, sizeof(params));
	params.velBias = 0.5f;
	params.weightDesVel = 2.0f;
	params.weightCurVel = 0.75f;
	params.weightSide = 0.75f;
	params.weightToi = 2.5f;
	params.horizTime = 2.5f;
	params.gridSize = 33;
	params.adaptiveDivs = 7;
	params.adaptiveRings = 2;
	params.adaptiveDepth = 5;
	m_pCrowd->setObstacleAvoidanceParams(3, &params);

	DevMsg("[EZ2 Crowd] Initialized DetourCrowd manager (%d max agents).\n", MAX_CROWD_AGENTS);
	return true;
}

void CEZ2_CrowdManager::Shutdown()
{
	if (m_pCrowd)
	{
		dtFreeCrowd(m_pCrowd);
		m_pCrowd = NULL;
	}

	for (int i = 0; i < MAX_CROWD_AGENTS; ++i)
	{
		m_Slots[i].hNPC = NULL;
		m_Slots[i].agentIdx = -1;
	}
}

int CEZ2_CrowdManager::FindSlotForNPC(CAI_BaseNPC* pNPC) const
{
	if (!pNPC) return -1;
	for (int i = 0; i < MAX_CROWD_AGENTS; ++i)
	{
		if (m_Slots[i].hNPC.Get() == pNPC && m_Slots[i].agentIdx >= 0)
			return i;
	}
	return -1;
}

int CEZ2_CrowdManager::FindFreeSlot() const
{
	for (int i = 0; i < MAX_CROWD_AGENTS; ++i)
	{
		if (m_Slots[i].hNPC.Get() == NULL || m_Slots[i].agentIdx < 0)
			return i;
	}
	return -1;
}

bool CEZ2_CrowdManager::RegisterAgent(CAI_BaseNPC* pNPC)
{
	if (!m_pCrowd || !pNPC || !ez2_nav_crowd_enable.GetBool())
		return false;

	int slot = FindSlotForNPC(pNPC);
	if (slot >= 0)
		return true; // Already registered

	slot = FindFreeSlot();
	if (slot < 0)
		return false; // Crowd full

	const Vector vecOrigin = pNPC->GetAbsOrigin();
	float dPos[3];
	SourceToDetour(vecOrigin, dPos);

	dtCrowdAgentParams params;
	memset(&params, 0, sizeof(params));
	params.radius = MAX(10.0f, NAI_Hull::Width(pNPC->GetHullType()) * 0.5f);
	params.height = MAX(20.0f, NAI_Hull::Height(pNPC->GetHullType()));
	params.maxAcceleration = 600.0f;
	params.maxSpeed = MAX(100.0f, pNPC->GetIdealSpeed());
	params.collisionQueryRange = params.radius * 8.0f;
	params.pathOptimizationRange = params.radius * 12.0f;
	params.separationWeight = ez2_nav_crowd_separation.GetFloat();
	params.updateFlags = DT_CROWD_OBSTACLE_AVOIDANCE | DT_CROWD_SEPARATION;
	params.obstacleAvoidanceType = 3;
	params.userData = pNPC;

	int idx = m_pCrowd->addAgent(dPos, &params);
	if (idx < 0)
		return false;

	m_Slots[slot].hNPC = pNPC;
	m_Slots[slot].agentIdx = idx;
	m_Slots[slot].vecDesiredVel = Vector(0, 0, 0);
	m_Slots[slot].vecAvoidVel = Vector(0, 0, 0);
	m_Slots[slot].vecLastPos = vecOrigin;
	m_Slots[slot].flLastTime = gpGlobals->curtime;

	return true;
}

void CEZ2_CrowdManager::UnregisterAgent(CAI_BaseNPC* pNPC)
{
	if (!pNPC) return;
	int slot = FindSlotForNPC(pNPC);
	if (slot >= 0)
	{
		if (m_pCrowd && m_Slots[slot].agentIdx >= 0)
		{
			m_pCrowd->removeAgent(m_Slots[slot].agentIdx);
		}
		m_Slots[slot].hNPC = NULL;
		m_Slots[slot].agentIdx = -1;
	}
}

void CEZ2_CrowdManager::Update(float flDeltaTime)
{
	if (!m_pCrowd || !ez2_nav_crowd_enable.GetBool())
		return;

	flDeltaTime = clamp(flDeltaTime, 0.001f, 0.1f);

	// Synchronize positions of alive NPCs with DetourCrowd agents
	for (int i = 0; i < MAX_CROWD_AGENTS; ++i)
	{
		if (m_Slots[i].agentIdx < 0)
			continue;

		CAI_BaseNPC* pNPC = m_Slots[i].hNPC.Get();
		if (!pNPC || !pNPC->IsAlive())
		{
			m_pCrowd->removeAgent(m_Slots[i].agentIdx);
			m_Slots[i].hNPC = NULL;
			m_Slots[i].agentIdx = -1;
			continue;
		}

		dtCrowdAgent* ag = m_pCrowd->getEditableAgent(m_Slots[i].agentIdx);
		if (ag && ag->active)
		{
			float dPos[3];
			SourceToDetour(pNPC->GetAbsOrigin(), dPos);
			dtVcopy(ag->npos, dPos);

			// Synchronize speed settings
			ag->params.maxSpeed = MAX(80.0f, pNPC->GetIdealSpeed());
		}
	}

	// Tick RVO2 crowd simulation
	m_pCrowd->update(flDeltaTime, NULL);

	// Retrieve computed avoidance velocities
	for (int i = 0; i < MAX_CROWD_AGENTS; ++i)
	{
		if (m_Slots[i].agentIdx < 0)
			continue;

		const dtCrowdAgent* ag = m_pCrowd->getAgent(m_Slots[i].agentIdx);
		if (ag && ag->active)
		{
			DetourToSource(ag->nvel, m_Slots[i].vecAvoidVel);
		}
	}

	if (ez2_nav_crowd_draw.GetBool())
	{
		DrawDebug();
	}
}

bool CEZ2_CrowdManager::GetSteeringVelocity(CAI_BaseNPC* pNPC, const Vector& vecDesiredVel, Vector& vecOutAvoidVel)
{
	if (!m_pCrowd || !pNPC || !ez2_nav_crowd_enable.GetBool())
		return false;

	int slot = FindSlotForNPC(pNPC);
	if (slot < 0)
	{
		if (!RegisterAgent(pNPC))
			return false;
		slot = FindSlotForNPC(pNPC);
		if (slot < 0)
			return false;
	}

	m_Slots[slot].vecDesiredVel = vecDesiredVel;

	float dVel[3];
	SourceToDetour(vecDesiredVel, dVel);
	m_pCrowd->requestMoveVelocity(m_Slots[slot].agentIdx, dVel);

	if (m_Slots[slot].vecAvoidVel.Length2DSqr() > 1.0f)
	{
		vecOutAvoidVel = m_Slots[slot].vecAvoidVel;
		return true;
	}

	vecOutAvoidVel = vecDesiredVel;
	return true;
}

int CEZ2_CrowdManager::GetActiveAgentCount() const
{
	int count = 0;
	for (int i = 0; i < MAX_CROWD_AGENTS; ++i)
	{
		if (m_Slots[i].agentIdx >= 0 && m_Slots[i].hNPC.Get() != NULL)
			count++;
	}
	return count;
}

void CEZ2_CrowdManager::DrawDebug()
{
	for (int i = 0; i < MAX_CROWD_AGENTS; ++i)
	{
		if (m_Slots[i].agentIdx < 0)
			continue;

		CAI_BaseNPC* pNPC = m_Slots[i].hNPC.Get();
		if (!pNPC)
			continue;

		const Vector vecOrigin = pNPC->GetAbsOrigin();
		const float radius = NAI_Hull::Width(pNPC->GetHullType()) * 0.5f;

		// Blue arrow = Desired Velocity
		if (m_Slots[i].vecDesiredVel.Length2DSqr() > 1.0f)
		{
			NDebugOverlay::HorzArrow(vecOrigin + Vector(0, 0, 10), vecOrigin + Vector(0, 0, 10) + m_Slots[i].vecDesiredVel * 0.3f, 4.0f, 0, 100, 255, 255, true, 0.1f);
		}

		// Green arrow = Avoidance Steering Velocity (nvel)
		if (m_Slots[i].vecAvoidVel.Length2DSqr() > 1.0f)
		{
			NDebugOverlay::HorzArrow(vecOrigin + Vector(0, 0, 12), vecOrigin + Vector(0, 0, 12) + m_Slots[i].vecAvoidVel * 0.3f, 5.0f, 0, 255, 50, 255, true, 0.1f);
		}

		// Proximity circle
		NDebugOverlay::Circle(vecOrigin + Vector(0, 0, 2), QAngle(90, 0, 0), radius, 255, 200, 0, 180, false, 0.1f);
	}
}

bool EZ2_CrowdIsActive()
{
	return g_EZ2CrowdManager.IsActive();
}

bool EZ2_CrowdRegister(CAI_BaseNPC* pNPC)
{
	return g_EZ2CrowdManager.RegisterAgent(pNPC);
}

void EZ2_CrowdUnregister(CAI_BaseNPC* pNPC)
{
	g_EZ2CrowdManager.UnregisterAgent(pNPC);
}

bool EZ2_CrowdGetSteeringVelocity(CAI_BaseNPC* pNPC, const Vector& vecDesiredVel, Vector& vecOutAvoidVel)
{
	return g_EZ2CrowdManager.GetSteeringVelocity(pNPC, vecDesiredVel, vecOutAvoidVel);
}