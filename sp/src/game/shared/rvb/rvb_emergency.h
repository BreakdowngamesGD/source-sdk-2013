//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Emergency vehicle lightbars & sirens (ported from sh_emergency.lua).
//
//=============================================================================//
#ifndef RVB_EMERGENCY_H
#define RVB_EMERGENCY_H
#ifdef _WIN32
#pragma once
#endif

#include "rvb_shareddefs.h"

bool RVB_EvalEmergencyLight( RVBEmergencyPattern_t pattern, float rate, int group, float timeSec );
Color RVB_GetEmergencyColor( const char *name );

#endif // RVB_EMERGENCY_H
