//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Server-side boat physics simulation (CRVBBoat) using custom
//          IPhysicsMotionController: multi-float buoyancy, wave swell,
//          outboard thrust, hydrodynamic hull drag/keel/rudder/planing lift/bank,
//          and bow/passenger searchlights.
//
//=============================================================================//
#ifndef RVB_BOAT_H
#define RVB_BOAT_H
#ifdef _WIN32
#pragma once
#endif

#include "rvb_base.h"
#include "vphysics_interface.h"

class CRVBBoat : public CRVBBase, public IMotionEvent
{
	DECLARE_CLASS( CRVBBoat, CRVBBase );
	DECLARE_SERVERCLASS();
	DECLARE_DATADESC();

public:
	CRVBBoat();
	virtual ~CRVBBoat();

	virtual const char *GetVehicleClassName() const { return "rvb_boat"; }
	virtual void	UpdateOnRemove();

	virtual void	InitVehicle( IPhysicsObject *pPhys );
	virtual void	VehicleThink( float dt );
	virtual void	OnEngineStarted();
	virtual void	CycleLights();

	// IMotionEvent
	virtual simresult_e Simulate( IPhysicsMotionController *pController, IPhysicsObject *pObject, float deltaTime, Vector &linear, AngularImpulse &angular );

	void			UseBoatAbility( int abilityIdx1Based, CBasePlayer *pPlayer );

	CNetworkVar( float, m_flSubmerged );
	CNetworkVar( float, m_flWaterZ );
	CNetworkVar( bool,  m_bFrontLightOn );
	CNetworkVar( bool,  m_bSearchLightOn );
	CNetworkVar( float, m_flSearchLightYaw );
	CNetworkVar( float, m_flSearchLightPitch );

private:
	bool			FindWater( float &outWaterZ );
	float			Swell( const Vector &worldPos, float now ) const;
	void			SearchlightThink( float dt );

	IPhysicsMotionController *m_pMotionController;
	float			m_flEngineRPM;
	float			m_flThrottleState;
	float			m_flSteerIn;
	float			m_flSteerDeg;
	float			m_flSub;
	float			m_flCurWaterZ;
	bool			m_bHasWater;
	bool			m_bPropInWater;
	float			m_flSLYaw;
	float			m_flSLPitch;
	float			m_flNetNext;
	float			m_flNextAbilityTime;
};

#endif // RVB_BOAT_H
