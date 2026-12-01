//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Client-side vehicle view override, chase cam orbit, seat view
//          limits, gun stabilizer, and helicopter mouse cyclic/aim input.
//
//=============================================================================//
#include "cbase.h"
#include "rvb_camera.h"
#include "c_rvb_base.h"
#include "c_rvb_heli.h"
#include "c_rvb_boat.h"
#include "rvb/rvb_weapons_shared.h"
#include "view_shared.h"
#include "view.h"
#include "in_buttons.h"
#include "inputsystem/iinputsystem.h"

#include "tier0/memdbgon.h"

ConVar rvb_speed_fov( "rvb_speed_fov", "12", FCVAR_ARCHIVE, "Extra FOV at high speed, degrees (0=off)", true, 0.0f, true, 30.0f );
ConVar rvb_cam_dist( "rvb_cam_dist", "1.0", FCVAR_ARCHIVE, "Third-person camera distance multiplier", true, 0.4f, true, 2.5f );
ConVar rvb_cam_height( "rvb_cam_height", "0", FCVAR_ARCHIVE, "Third-person camera height offset, units", true, -100.0f, true, 100.0f );

static bool s_bThirdPerson = false;
static float s_flFovAdd = 0.0f;
static float s_flGunFov = 75.0f;
static bool s_bGunFovInit = false;
static Vector s_vecCamOffset = vec3_origin;
static bool s_bCamOffsetInit = false;
static float s_flPivotZ = 0.0f;
static bool s_bPivotZInit = false;
static C_RVBBase *s_pCamVeh = NULL;
static QAngle s_angAimLocal = vec3_angle;
static C_RVBBase *s_pAimVeh = NULL;

// Stabilizer state
static C_RVBSeat *s_pStabSeat = NULL;
static QAngle s_angStabLastLocal = vec3_angle;
static QAngle s_angStabWorld = vec3_angle;

// Pilot aim throttle
static float s_flNextHeliAimSend = 0.0f;
static float s_flNextHeliMouseSend = 0.0f;

bool RVB_IsThirdPersonCamera() { return s_bThirdPerson; }
void RVB_SetThirdPersonCamera( bool bThird ) { s_bThirdPerson = bThird; }

CON_COMMAND( rvb_camera, "Toggle the RVB vehicle third-person camera" )
{
	s_bThirdPerson = !s_bThirdPerson;
}

bool RVB_IsInFirstPersonSight()
{
	C_BasePlayer *pLP = C_BasePlayer::GetLocalPlayer();
	if ( !pLP ) return false;
	C_RVBBase *pVeh = RVB_GetClientPlayerVehicle( pLP );
	int idx = RVB_GetClientPlayerSeatIndex( pLP );
	if ( !pVeh || !pVeh->GetSpec() || s_bThirdPerson ) return false;
	int wIdx = pVeh->GetGunnerHUDWeaponIndex( idx );
	return ( wIdx >= 0 && wIdx < pVeh->GetSpec()->numWeapons );
}

bool RVB_OverrideView( CViewSetup *pSetup )
{
	if ( !pSetup ) return false;
	C_BasePlayer *pLP = C_BasePlayer::GetLocalPlayer();
	C_RVBSeat *pSeat = RVB_GetClientPlayerSeat( pLP );
	C_RVBBase *pVeh = pSeat ? pSeat->GetParentVehicle() : NULL;
	if ( !pVeh || !pVeh->GetSpec() )
	{
		s_pCamVeh = NULL;
		s_bCamOffsetInit = false;
		s_bPivotZInit = false;
		s_bGunFovInit = false;
		return false;
	}

	const RVBVehicleSpec_t *pSpec = pVeh->GetSpec();
	float ft = clamp( gpGlobals->frametime, 0.001f, 0.1f );
	float spd = pVeh->GetAbsVelocity().Length() * RVB_UNIT;
	float targetFovAdd = clamp( ( spd - 6.0f ) / 30.0f, 0.0f, 1.0f ) * rvb_speed_fov.GetFloat();
	s_flFovAdd = Lerp( MIN( ft * 2.5f, 1.0f ), s_flFovAdd, targetFovAdd );

	// Smooth eye direction in vehicle local space to avoid tick stair-stepping
	QAngle raw = pSetup->angles;
	raw.z = 0.0f;

	matrix3x4_t invVeh, rawMat, laMat;
	MatrixInvert( pVeh->EntityToWorldTransform(), invVeh );
	AngleMatrix( raw, rawMat );
	ConcatTransforms( invVeh, rawMat, laMat );
	QAngle la;
	MatrixAngles( laMat, la );

	if ( s_pAimVeh != pVeh )
	{
		s_angAimLocal = la;
		s_pAimVeh = pVeh;
	}
	float k = MIN( ft * 22.0f, 1.0f );
	s_angAimLocal.x = AngleNormalize( s_angAimLocal.x + RVB_AngleDiff( la.x, s_angAimLocal.x ) * k );
	s_angAimLocal.y = AngleNormalize( s_angAimLocal.y + RVB_AngleDiff( la.y, s_angAimLocal.y ) * k );
	s_angAimLocal.z = 0.0f;

	matrix3x4_t smMat, wMat;
	AngleMatrix( s_angAimLocal, smMat );
	ConcatTransforms( pVeh->EntityToWorldTransform(), smMat, wMat );
	QAngle ang;
	MatrixAngles( wMat, ang );
	ang.z = 0.0f;

	if ( fabsf( RVB_AngleDiff( ang.y, raw.y ) ) > 25.0f || fabsf( RVB_AngleDiff( ang.x, raw.x ) ) > 25.0f )
	{
		s_angAimLocal = la;
		ang = raw;
	}

	int seatIdx = pSeat->GetSeatIndex();
	int wIdx = pVeh->GetGunnerHUDWeaponIndex( seatIdx );
	const RVBWeaponSpec_t *pW = ( wIdx >= 0 && wIdx < pSpec->numWeapons ) ? &pSpec->weapons[wIdx] : NULL;
	const RVBSeatSpec_t *pSeatSpec = ( seatIdx >= 1 && seatIdx <= pSpec->numSeats ) ? &pSpec->seats[seatIdx - 1] : NULL;

	if ( !s_bThirdPerson )
	{
		s_bCamOffsetInit = false;
		s_bPivotZInit = false;

		float fov = ( rvb_fov.GetFloat() > 1.0f ? rvb_fov.GetFloat() : pSetup->fov ) + s_flFovAdd;
		Vector origin = pSetup->origin;

		if ( pW && pSeatSpec && !pSeatSpec->sightView )
		{
			bool zoom = ( pLP->m_nButtons & IN_ATTACK2 ) != 0;
			float want = zoom ? pW->zoomFov : fov;
			s_flGunFov = s_bGunFovInit ? Lerp( MIN( ft * 10.0f, 1.0f ), s_flGunFov, want ) : want;
			s_bGunFovInit = true;
			fov = s_flGunFov;
		}
		else if ( pW )
		{
			Vector localEye = RVB_TurretEye( *pW, pVeh->GetWeaponYaw( wIdx ) );
			pVeh->EntityToWorldSpace( localEye, &origin );
			bool zoom = ( pLP->m_nButtons & IN_ATTACK2 ) != 0;
			float want = zoom ? pW->zoomFov : ( pW->fov > 0.0f ? pW->fov : 75.0f );
			s_flGunFov = s_bGunFovInit ? Lerp( MIN( ft * 10.0f, 1.0f ), s_flGunFov, want ) : want;
			s_bGunFovInit = true;
			fov = s_flGunFov;
		}
		else
		{
			s_bGunFovInit = false;
			if ( pSeatSpec && pSeatSpec->view && pSeatSpec->view[0] )
			{
				Vector lp; QAngle laDummy;
				if ( pVeh->AttachmentLocalClient( pSeatSpec->view, lp, laDummy ) )
					pVeh->EntityToWorldSpace( lp, &origin );
			}
			else
			{
				origin = pSeat->GetAbsOrigin() + Vector( 0, 0, 28.0f );
			}
		}

		pSetup->origin = origin;
		pSetup->angles = ang;
		pSetup->fov = fov;
		return true;
	}

	s_bGunFovInit = false;

	// Third-person chase camera
	Vector mins = pVeh->CollisionProp()->OBBMins();
	Vector maxs = pVeh->CollisionProp()->OBBMaxs();
	Vector size = maxs - mins;

	float baseDist = ( pSpec->cameraDistance > 0.0f ) ? pSpec->cameraDistance : ( MAX( size.x, size.y ) * 1.35f + 60.0f );
	float dist = baseDist * 0.75f * rvb_cam_dist.GetFloat();
	Vector center;
	pVeh->EntityToWorldSpace( pVeh->CollisionProp()->OBBCenter(), &center );
	float roofZ = center.z + ( maxs.z - pVeh->CollisionProp()->OBBCenter().z );
	float baseHeight = ( pSpec->cameraHeight > 0.0f ) ? pSpec->cameraHeight : 16.0f;
	float wantZ = roofZ + baseHeight * 0.4f + rvb_cam_height.GetFloat();

	if ( s_pCamVeh != pVeh || !s_bPivotZInit || fabsf( s_flPivotZ - wantZ ) > 60.0f )
		s_flPivotZ = wantZ;
	s_pCamVeh = pVeh;
	s_bPivotZInit = true;
	s_flPivotZ = Lerp( MIN( ft * 5.0f, 1.0f ), s_flPivotZ, wantZ );

	Vector pivot( center.x, center.y, s_flPivotZ );
	Vector fwd;
	AngleVectors( ang, &fwd );

	trace_t tr;
	UTIL_TraceHull( pivot, pivot - fwd * dist, Vector( -6, -6, -6 ), Vector( 6, 6, 6 ), MASK_SOLID_BRUSHONLY, pVeh, COLLISION_GROUP_NONE, &tr );

	Vector off = tr.endpos - pivot;
	if ( !s_bCamOffsetInit )
	{
		s_vecCamOffset = off;
		s_bCamOffsetInit = true;
	}
	else
	{
		s_vecCamOffset = Lerp( MIN( ft * 12.0f, 1.0f ), s_vecCamOffset, off );
		if ( off.LengthSqr() < s_vecCamOffset.LengthSqr() )
			s_vecCamOffset = off;
	}

	Vector origin = pivot + s_vecCamOffset;
	Vector lo;
	pVeh->WorldToEntitySpace( origin, &lo );
	if ( lo.x > mins.x - 8.0f && lo.x < maxs.x + 8.0f && lo.y > mins.y - 8.0f && lo.y < maxs.y + 8.0f && lo.z < maxs.z + 8.0f )
	{
		lo.z = maxs.z + 8.0f;
		pVeh->EntityToWorldSpace( lo, &origin );
	}

	pSetup->origin = origin;
	pSetup->angles = ang;
	pSetup->fov = pSetup->fov + s_flFovAdd;
	return true;
}

bool RVB_IsHeliMouseActive()
{
	C_BasePlayer *pLP = C_BasePlayer::GetLocalPlayer();
	if ( !pLP ) return false;
	C_RVBSeat *pSeat = RVB_GetClientPlayerSeat( pLP );
	C_RVBHeli *pHeli = pSeat ? dynamic_cast<C_RVBHeli *>( pSeat->GetParentVehicle() ) : NULL;
	if ( !pHeli || pSeat->GetSeatIndex() != 1 || pHeli->GetDestroyed() )
		return false;
	return ( pLP->m_nButtons & IN_WALK ) == 0;
}

void RVB_FilterHeliMouseInput( float &dx, float &dy )
{
	C_BasePlayer *pLP = C_BasePlayer::GetLocalPlayer();
	C_RVBSeat *pSeat = RVB_GetClientPlayerSeat( pLP );
	C_RVBHeli *pHeli = pSeat ? dynamic_cast<C_RVBHeli *>( pSeat->GetParentVehicle() ) : NULL;
	if ( !pHeli || pSeat->GetSeatIndex() != 1 || pHeli->GetDestroyed() )
		return;

	// Hold ALT (IN_WALK) for free head-look / turret aim without sending cyclic mouse input
	if ( pLP->m_nButtons & IN_WALK )
		return;

	float sens = rvb_heli_sens.GetFloat();
	float mx = clamp( dx * 0.015f * sens, -1.0f, 1.0f );
	float my = clamp( dy * 0.015f * sens, -1.0f, 1.0f );
	if ( gpGlobals->curtime >= s_flNextHeliMouseSend && ( fabsf( mx ) > 0.005f || fabsf( my ) > 0.005f ) )
	{
		s_flNextHeliMouseSend = gpGlobals->curtime + 0.015f;
		char cmd[64];
		Q_snprintf( cmd, sizeof( cmd ), "rvb_heli_mouse %.3f %.3f", mx, my );
		engine->ClientCmd_Unrestricted( cmd );
	}

	// Lock view movement into cockpit forward unless ALT is held
	dx = 0.0f;
	dy = 0.0f;
}

void RVB_ClientCreateMove( float flInputSampleTime, CUserCmd *pCmd )
{
	if ( !pCmd ) return;
	C_BasePlayer *pLP = C_BasePlayer::GetLocalPlayer();
	C_RVBSeat *pSeat = RVB_GetClientPlayerSeat( pLP );
	C_RVBBase *pVeh = pSeat ? pSeat->GetParentVehicle() : NULL;
	if ( !pVeh || !pVeh->GetSpec() )
	{
		s_pStabSeat = NULL;
		return;
	}

	int idx = pSeat->GetSeatIndex();
	const RVBVehicleSpec_t *pSpec = pVeh->GetSpec();
	int wIdx = pVeh->GetGunnerHUDWeaponIndex( idx );
	const RVBWeaponSpec_t *pW = ( wIdx >= 0 && wIdx < pSpec->numWeapons ) ? &pSpec->weapons[wIdx] : NULL;

	// Gunner turret 2-axis stabilizer
	if ( pW && pW->stabilized && !pVeh->GetDestroyed() )
	{
		QAngle va = pCmd->viewangles;
		matrix3x4_t sm, wm;
		AngleMatrix( va, sm );
		ConcatTransforms( pSeat->EntityToWorldTransform(), sm, wm );

		if ( s_pStabSeat != pSeat )
		{
			s_pStabSeat = pSeat;
			s_angStabLastLocal = va;
			MatrixAngles( wm, s_angStabWorld );
			s_angStabWorld.z = 0.0f;
		}
		else
		{
			float dp = RVB_AngleDiff( va.x, s_angStabLastLocal.x );
			float dy = RVB_AngleDiff( va.y, s_angStabLastLocal.y );
			s_angStabWorld.x = clamp( s_angStabWorld.x + dp, -89.0f, 89.0f );
			s_angStabWorld.y = AngleNormalize( s_angStabWorld.y + dy );
			s_angStabWorld.z = 0.0f;

			matrix3x4_t invSeat, wMat, outMat;
			MatrixInvert( pSeat->EntityToWorldTransform(), invSeat );
			AngleMatrix( s_angStabWorld, wMat );
			ConcatTransforms( invSeat, wMat, outMat );
			QAngle out;
			MatrixAngles( outMat, out );
			out.z = 0.0f;
			pCmd->viewangles = out;
			s_angStabLastLocal = out;
		}
	}
	else
	{
		s_pStabSeat = NULL;
	}

	// Seat view cone clamping in first person
	if ( !s_bThirdPerson && !pW && idx >= 1 && idx <= pSpec->numSeats )
	{
		const RVBSeatSpec_t &ss = pSpec->seats[idx - 1];
		if ( ss.viewLimit.enabled )
		{
			float centerYaw = 0.0f, centerPitch = 0.0f;
			if ( ss.view && ss.view[0] )
			{
				Vector lp; QAngle la;
				if ( pVeh->AttachmentLocalClient( ss.view, lp, la ) )
				{
					centerYaw = la.y;
					centerPitch = la.x;
				}
			}

			QAngle va = pCmd->viewangles;
			float dy = clamp( RVB_AngleDiff( va.y, centerYaw ), -ss.viewLimit.yaw, ss.viewLimit.yaw );
			float dp = clamp( RVB_AngleDiff( va.x, centerPitch ), -ss.viewLimit.up, ss.viewLimit.down );
			pCmd->viewangles.x = centerPitch + dp;
			pCmd->viewangles.y = AngleNormalize( centerYaw + dy );
			pCmd->viewangles.z = 0.0f;
		}
	}

	// Helicopter pilot aim point sync (20 Hz)
	C_RVBHeli *pHeli = dynamic_cast<C_RVBHeli *>( pVeh );
	if ( pHeli && idx == 1 && gpGlobals->curtime >= s_flNextHeliAimSend )
	{
		s_flNextHeliAimSend = gpGlobals->curtime + 0.05f;
		Vector org = MainViewOrigin();
		Vector fwd;
		AngleVectors( MainViewAngles(), &fwd );
		trace_t tr;
		UTIL_TraceLine( org, org + fwd * 40000.0f, MASK_SHOT, pHeli, COLLISION_GROUP_NONE, &tr );
		char cmd[96];
		Q_snprintf( cmd, sizeof( cmd ), "rvb_heli_aim %.1f %.1f %.1f", tr.endpos.x, tr.endpos.y, tr.endpos.z );
		engine->ClientCmd_Unrestricted( cmd );
	}
}
