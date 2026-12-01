//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Server-side NPC targeting integration for occupied RVB vehicles.
//          Marks occupied vehicles FL_OBJECT, mirrors worst disposition among
//          occupants onto nearby NPCs, updates enemy memory unless obscured
//          by MBT smoke clouds, and clears relationships when vacated/wrecked.
//
//=============================================================================//
#include "cbase.h"
#include "rvb_npc.h"
#include "rvb_base.h"
#include "rvb_weapons_sv.h"
#include "ai_basenpc.h"
#include "ai_memory.h"

#include "tier0/memdbgon.h"

ConVar rvb_npc_target("rvb_npc_target", "1", FCVAR_ARCHIVE | FCVAR_NOTIFY, "NPCs see and attack vehicles with hostile players aboard");
ConVar rvb_npc_range("rvb_npc_range", "12000", FCVAR_ARCHIVE, "Max distance (units) at which NPCs are told about occupied vehicles");

CRVBNPCTargetManager g_RVBNPCTargetManager("CRVBNPCTargetManager");

static int DispositionRank(Disposition_t d)
{
	switch (d)
	{
	case D_HT: return 4;
	case D_FR: return 3;
	case D_NU: return 1;
	case D_LI: return 0;
	default:   return 1;
	}
}

CRVBNPCTargetManager::CRVBNPCTargetManager(char const* name) : CAutoGameSystemPerFrame(name)
{
	m_flNextUpdate = 0.0f;
}

void CRVBNPCTargetManager::LevelInitPostEntity()
{
	m_TrackedVehicles.RemoveAll();
	m_flNextUpdate = gpGlobals->curtime + 1.0f;
}

void CRVBNPCTargetManager::LevelShutdownPreEntity()
{
	m_TrackedVehicles.RemoveAll();
}

void CRVBNPCTargetManager::ForceUpdateSoon()
{
	m_flNextUpdate = 0.0f;
}

void CRVBNPCTargetManager::ReleaseVehicle(CRVBBase* pVeh)
{
	if (!pVeh)
		return;
	pVeh->RemoveFlag(FL_OBJECT);

	CAI_BaseNPC** ppAIs = g_AI_Manager.AccessAIs();
	int nAIs = g_AI_Manager.NumAIs();
	for (int i = 0; i < nAIs; ++i)
	{
		CAI_BaseNPC* pNPC = ppAIs[i];
		if (!pNPC || !pNPC->IsAlive())
			continue;
		pNPC->AddEntityRelationship(pVeh, D_NU, 0);
		if (pNPC->GetEnemy() == pVeh)
			pNPC->SetEnemy(NULL);
		if (pNPC->GetEnemies())
			pNPC->GetEnemies()->ClearMemory(pVeh);
	}
}

void CRVBNPCTargetManager::FrameUpdatePostEntityThink()
{
	if (gpGlobals->curtime < m_flNextUpdate)
		return;
	m_flNextUpdate = gpGlobals->curtime + 1.0f;
	UpdateTargets();
}

void CRVBNPCTargetManager::UpdateTargets()
{
	struct VehOcc_t
	{
		CRVBBase* pVeh;
		CUtlVector<CBasePlayer*> players;
	};
	CUtlVector<VehOcc_t> occupiedList;

	if (rvb_npc_target.GetBool())
	{
		for (int i = 1; i <= gpGlobals->maxClients; ++i)
		{
			CBasePlayer* pPl = UTIL_PlayerByIndex(i);
			if (!pPl || !pPl->IsAlive() || (pPl->GetFlags() & FL_NOTARGET))
				continue;
			CRVBBase* pVeh = dynamic_cast<CRVBBase*>(RVB_GetPlayerVehicle(pPl));
			if (!pVeh || pVeh->GetDestroyed())
				continue;

			int foundIdx = -1;
			for (int k = 0; k < occupiedList.Count(); ++k)
			{
				if (occupiedList[k].pVeh == pVeh) { foundIdx = k; break; }
			}
			if (foundIdx < 0)
			{
				foundIdx = occupiedList.AddToTail();
				occupiedList[foundIdx].pVeh = pVeh;
			}
			occupiedList[foundIdx].players.AddToTail(pPl);
		}
	}

	// Release previously tracked vehicles no longer occupied
	for (int i = m_TrackedVehicles.Count() - 1; i >= 0; --i)
	{
		CRVBBase* pTracked = m_TrackedVehicles[i].Get();
		bool stillOcc = false;
		if (pTracked)
		{
			for (int k = 0; k < occupiedList.Count(); ++k)
			{
				if (occupiedList[k].pVeh == pTracked) { stillOcc = true; break; }
			}
		}
		if (!stillOcc)
		{
			if (pTracked) ReleaseVehicle(pTracked);
			m_TrackedVehicles.Remove(i);
		}
	}

	if (occupiedList.Count() == 0)
		return;

	float maxRangeSqr = rvb_npc_range.GetFloat() * rvb_npc_range.GetFloat();

	for (int k = 0; k < occupiedList.Count(); ++k)
	{
		CRVBBase* pVeh = occupiedList[k].pVeh;
		bool alreadyTracked = false;
		for (int t = 0; t < m_TrackedVehicles.Count(); ++t)
		{
			if (m_TrackedVehicles[t].Get() == pVeh) { alreadyTracked = true; break; }
		}
		if (!alreadyTracked)
		{
			pVeh->AddFlag(FL_OBJECT);
			if (pVeh->GetHealth() <= 0) pVeh->SetHealth(1000);
			m_TrackedVehicles.AddToTail(pVeh);
		}

		Vector vp = pVeh->GetAbsOrigin();
		Vector center = pVeh->WorldSpaceCenter();

		CAI_BaseNPC** ppAIs = g_AI_Manager.AccessAIs();
		int nAIs = g_AI_Manager.NumAIs();
		for (int i = 0; i < nAIs; ++i)
		{
			CAI_BaseNPC* pNPC = ppAIs[i];
			if (!pNPC || pNPC->GetHealth() <= 0 || pNPC->Classify() == CLASS_BULLSEYE)
				continue;
			if (pNPC->GetAbsOrigin().DistToSqr(vp) > maxRangeSqr)
				continue;

			Disposition_t bestDisp = D_LI;
			int bestRank = -1;
			for (int p = 0; p < occupiedList[k].players.Count(); ++p)
			{
				Disposition_t d = pNPC->IRelationType(occupiedList[k].players[p]);
				int r = DispositionRank(d);
				if (r > bestRank) { bestRank = r; bestDisp = d; }
			}

			if (pNPC->IRelationType(pVeh) != bestDisp)
			{
				pNPC->AddEntityRelationship(pVeh, bestDisp, (bestDisp == D_HT) ? 80 : 0);
				if (bestDisp != D_HT && pNPC->GetEnemy() == pVeh)
					pNPC->SetEnemy(NULL);
			}

			if (bestDisp == D_HT)
			{
				CBaseEntity* pCurEnemy = pNPC->GetEnemy();
				bool isSameVeh = (pCurEnemy == pVeh);
				if (!isSameVeh && pCurEnemy && pCurEnemy->IsPlayer())
					isSameVeh = (RVB_GetPlayerVehicle(ToBasePlayer(pCurEnemy)) == pVeh);

				if (!pCurEnemy || isSameVeh)
				{
					Vector eye = pNPC->EyePosition();
					if (!RVB_IsLineInSmokeCloud(eye, center))
					{
						trace_t tr;
						UTIL_TraceLine(eye, center, MASK_SHOT, pNPC, COLLISION_GROUP_NONE, &tr);
						if (!tr.DidHit() || tr.m_pEnt == pVeh || (tr.m_pEnt && tr.m_pEnt->GetMoveParent() == pVeh))
						{
							if (pCurEnemy != pVeh)
								pNPC->SetEnemy(pVeh);
							pNPC->UpdateEnemyMemory(pVeh, vp);
						}
					}
				}
			}
		}
	}
}