//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: AI/NPC target tracking system for occupied RVB vehicles.
//
//=============================================================================//
#ifndef RVB_NPC_H
#define RVB_NPC_H
#ifdef _WIN32
#pragma once
#endif

#include "cbase.h"
#include "igamesystem.h"

class CRVBBase;

class CRVBNPCTargetManager : public CAutoGameSystemPerFrame
{
public:
	CRVBNPCTargetManager( char const *name );

	virtual void LevelInitPostEntity();
	virtual void LevelShutdownPreEntity();
	virtual void FrameUpdatePostEntityThink();

	void ForceUpdateSoon();

private:
	void UpdateTargets();
	void ReleaseVehicle( CRVBBase *pVeh );

	float m_flNextUpdate;
	CUtlVector<CHandle<CRVBBase> > m_TrackedVehicles;
};

extern CRVBNPCTargetManager g_RVBNPCTargetManager;

#endif // RVB_NPC_H
