//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Pacejka combined-slip tire force solver (ported from lua/rvb/sh_tire.lua).
//
//=============================================================================//
#ifndef RVB_TIRE_H
#define RVB_TIRE_H
#ifdef _WIN32
#pragma once
#endif

#include "rvb_shareddefs.h"

struct RVBTireOutput_t
{
	float fx;				// Longitudinal force (N)
	float fy;				// Lateral force (N)
	float longSlip;			// Normalized longitudinal slip ratio
	float latAngle;			// Slip angle (rad)
	float combinedUtil;		// Combined friction utilization [0..1+]
};

void RVB_SolveTireForces(
	float wheelOmega,
	float wheelRadius,
	float vx,
	float vy,
	float normalLoad,
	float surfMu,
	bool surfLoose,
	bool blown,
	const RVBTireConfig_t &cfg,
	RVBTireOutput_t &out );

#endif // RVB_TIRE_H
