//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Engine thermal/blowout classes (petrol, heavy_diesel, sport).
//          Ported from lua/rvb/sh_engineclass.lua.
//
//=============================================================================//
#ifndef RVB_ENGINECLASS_H
#define RVB_ENGINECLASS_H
#ifdef _WIN32
#pragma once
#endif

#include "rvb_shareddefs.h"

struct RVBEngineClassDef_t
{
	const char *name;
	float normalTemp;
	float warnTemp;
	float boilTemp;
	float seizureTemp;
	float heatRate;
	float coolRate;
	float stumbleChance;
	float fireChance;
};

const RVBEngineClassDef_t* RVB_GetEngineClassDef(RVBEngineClass_t cls);

// Drivetrain response characteristics per engine class
struct RVBEngineClassSpec_t
{
	float throttleRise;		// throttle ramp-up rate (1/s)
	float throttleFall;		// throttle ramp-down rate (1/s)
	bool  hasGovernor;		// smooth governor instead of hard rev limiter
};

inline const RVBEngineClassSpec_t& RVB_GetEngineClassSpec(RVBEngineClass_t cls)
{
	static const RVBEngineClassSpec_t s_Petrol = { 5.0f, 7.0f, false };
	static const RVBEngineClassSpec_t s_Sport = { 8.0f, 10.0f, false };
	static const RVBEngineClassSpec_t s_Diesel = { 2.5f, 4.0f, true };

	const RVBEngineClassDef_t* pDef = RVB_GetEngineClassDef(cls);
	if (pDef && pDef->name)
	{
		if (!V_stricmp(pDef->name, "heavy_diesel"))
			return s_Diesel;
		if (!V_stricmp(pDef->name, "sport"))
			return s_Sport;
	}
	return s_Petrol;
}

#endif // RVB_ENGINECLASS_H