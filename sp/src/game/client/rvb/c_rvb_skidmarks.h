//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Client-side tire skidmark ring buffer (dynamic IMesh quads).
//          Ported from lua/rvb/cl_skidmarks.lua.
//
//=============================================================================//
#ifndef C_RVB_SKIDMARKS_H
#define C_RVB_SKIDMARKS_H
#ifdef _WIN32
#pragma once
#endif

#include "mathlib/vector.h"

class C_BaseEntity;

void RVB_EmitSkidmark( C_BaseEntity *pVeh, int wheelIdx, const Vector &pos, const Vector &normal, const Vector &fwd, float width, float intensity );
void RVB_BreakSkidmark( C_BaseEntity *pVeh, int wheelIdx );
void RVB_DrawSkidmarks();
void RVB_ClearSkidmarks();

#endif // C_RVB_SKIDMARKS_H
