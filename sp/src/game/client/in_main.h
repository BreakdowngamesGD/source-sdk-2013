//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: 
//
// $NoKeywords: $
//=============================================================================//

#ifndef IN_MAIN_H
#define IN_MAIN_H
#ifdef _WIN32
#pragma once
#endif


#include "kbutton.h"


extern kbutton_t in_commandermousemove;
extern kbutton_t in_ducktoggle;

// RVB helicopter mouse cyclic filter (implemented in rvb_camera.cpp)
extern bool RVB_IsHeliMouseActive();
extern void RVB_FilterHeliMouseInput( float &dx, float &dy );

#endif // IN_MAIN_H
