//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Shared server trace filter that ignores a vehicle, its children,
//          seated occupants, debris, and registered trace-filter entities.
//
//=============================================================================//
#ifndef RVB_TRACEFILTER_H
#define RVB_TRACEFILTER_H
#ifdef _WIN32
#pragma once
#endif

#include "rvb_base.h"
#include "rvb_seat.h"

class CRVBVehicleTraceFilter : public CTraceFilterSimple
{
public:
	CRVBVehicleTraceFilter(const IHandleEntity* passentity, CRVBBase* pVehicle, int collisionGroup = COLLISION_GROUP_NONE)
		: CTraceFilterSimple(passentity, collisionGroup), m_pVehicle(pVehicle)
	{
	}

	CRVBVehicleTraceFilter(CRVBBase* pVehicle, const IHandleEntity* passentity = NULL, int collisionGroup = COLLISION_GROUP_NONE)
		: CTraceFilterSimple(passentity, collisionGroup), m_pVehicle(pVehicle)
	{
	}

	virtual bool ShouldHitEntity(IHandleEntity* pHandleEntity, int contentsMask)
	{
		if (!CTraceFilterSimple::ShouldHitEntity(pHandleEntity, contentsMask))
			return false;

		CBaseEntity* pEnt = EntityFromEntityHandle(pHandleEntity);
		if (!pEnt || !m_pVehicle)
			return true;

		if (pEnt == m_pVehicle)
			return false;

		// Ignore anything parented to or owned by this vehicle (seats, weapon proxies, lights, glass)
		if (pEnt->GetMoveParent() == m_pVehicle ||
			pEnt->GetRootMoveParent() == m_pVehicle ||
			pEnt->GetOwnerEntity() == m_pVehicle)
		{
			return false;
		}

		// Ignore seats & vehicle-tracked entities registered in m_hTraceFilter
		for (int i = 0; i < m_pVehicle->m_hTraceFilter.Count(); ++i)
		{
			if (m_pVehicle->m_hTraceFilter[i].Get() == pEnt)
				return false;
		}

		// Ignore players/NPCs currently seated in this vehicle
		for (int i = 0; i < RVB_MAX_SEATS; ++i)
		{
			CRVBSeat* pSeat = m_pVehicle->GetSeat(i + 1);
			if (pSeat)
			{
				if (pEnt == pSeat || pEnt == pSeat->GetDriver())
					return false;
			}
		}

		// Do not bounce suspension off debris (detached wheels, brass, small props)
		int cg = pEnt->GetCollisionGroup();
		if (cg == COLLISION_GROUP_DEBRIS || cg == COLLISION_GROUP_DEBRIS_TRIGGER)
			return false;

		return true;
	}

private:
	CRVBBase* m_pVehicle;
};

#endif // RVB_TRACEFILTER_H