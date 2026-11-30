#ifndef EZ2_NAVMESH_CROWD_H
#define EZ2_NAVMESH_CROWD_H

#if defined( _WIN32 )
#pragma once
#endif

#include "mathlib/vector.h"
#include "ehandle.h"
#include "DetourCrowd.h"
#include "hlz/NavMeshManager.h"

class CAI_BaseNPC;

struct EZ2_CrowdAgentSlot_t
{
	CHandle<CAI_BaseNPC> hNPC;
	int                  agentIdx;
	Vector               vecDesiredVel;
	Vector               vecAvoidVel;
	Vector               vecLastPos;
	float                flLastTime;

	EZ2_CrowdAgentSlot_t() : agentIdx(-1), vecDesiredVel(0, 0, 0), vecAvoidVel(0, 0, 0), vecLastPos(0, 0, 0), flLastTime(0.0f) {}
};

class CEZ2_CrowdManager
{
public:
	static const int MAX_CROWD_AGENTS = 64;

	CEZ2_CrowdManager();
	~CEZ2_CrowdManager();

	bool Init(dtNavMesh* pNavMesh);
	void Shutdown();
	void Update(float flDeltaTime);

	bool RegisterAgent(CAI_BaseNPC* pNPC);
	void UnregisterAgent(CAI_BaseNPC* pNPC);

	bool GetSteeringVelocity(CAI_BaseNPC* pNPC, const Vector& vecDesiredVel, Vector& vecOutAvoidVel);

	bool IsActive() const { return (m_pCrowd != NULL); }
	int  GetActiveAgentCount() const;

	void DrawDebug();

private:
	int FindSlotForNPC(CAI_BaseNPC* pNPC) const;
	int FindFreeSlot() const;

	dtCrowd*              m_pCrowd;
	EZ2_CrowdAgentSlot_t  m_Slots[MAX_CROWD_AGENTS];
	float                 m_flLastUpdate;
};

extern CEZ2_CrowdManager g_EZ2CrowdManager;

// Convenience global API
bool EZ2_CrowdIsActive();
bool EZ2_CrowdRegister(CAI_BaseNPC* pNPC);
void EZ2_CrowdUnregister(CAI_BaseNPC* pNPC);
bool EZ2_CrowdGetSteeringVelocity(CAI_BaseNPC* pNPC, const Vector& vecDesiredVel, Vector& vecOutAvoidVel);

#endif // EZ2_NAVMESH_CROWD_H