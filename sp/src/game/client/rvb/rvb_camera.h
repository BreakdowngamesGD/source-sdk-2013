//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Client-side RVB vehicle camera, first/third-person orbit view,
//          gunner optic FOV/eye alignment, MBT turret stabilizer, seat cone
//          clamping, and helicopter pilot mouse cyclic / aim sync.
//
//=============================================================================//
#ifndef RVB_CAMERA_H
#define RVB_CAMERA_H
#ifdef _WIN32
#pragma once
#endif

class CViewSetup;
class CUserCmd;
class C_BasePlayer;

bool RVB_IsThirdPersonCamera();
void RVB_SetThirdPersonCamera( bool bThird );
bool RVB_OverrideView( CViewSetup *pSetup );
void RVB_ClientCreateMove( float flInputSampleTime, CUserCmd *pCmd );
bool RVB_IsHeliMouseActive();
void RVB_FilterHeliMouseInput( float &dx, float &dy );
bool RVB_IsInFirstPersonSight();

#endif // RVB_CAMERA_H
