//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Client-side FLIR white-hot thermal gunner optics pass.
//          Ported from thermal sight logic in lua/rvb/sh_mbt.lua.
//
//=============================================================================//
#ifndef RVB_THERMAL_H
#define RVB_THERMAL_H
#ifdef _WIN32
#pragma once
#endif

bool RVB_IsThermalActive();
void RVB_SetThermalActive( bool active );
void RVB_ToggleThermal();
void RVB_RenderThermalWorldPass();
void RVB_RenderThermalScreenPass( int x, int y, int w, int h );

#endif // RVB_THERMAL_H
