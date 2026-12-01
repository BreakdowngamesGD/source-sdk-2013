//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Central registry of all RVB vehicle specifications (all 32 concrete
//          vehicles + base defaults). Shared between server entities, client HUD,
//          spawnmenu VGUI panel, and Hammer entity spawning.
//
//=============================================================================//
#ifndef RVB_VEHICLE_REGISTRY_H
#define RVB_VEHICLE_REGISTRY_H
#ifdef _WIN32
#pragma once
#endif

#include "rvb_shareddefs.h"

const RVBVehicleSpec_t *RVB_FindVehicleSpec( const char *classname );
const RVBVehicleSpec_t *RVB_GetVehicleSpecByIndex( int index );
int RVB_GetVehicleSpecCount();
void RVB_InitVehicleDefaults( RVBVehicleSpec_t &spec, RVBVehicleKind_t kind );

#endif // RVB_VEHICLE_REGISTRY_H
