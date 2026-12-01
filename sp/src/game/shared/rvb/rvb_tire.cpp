//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Pacejka Magic Formula combined-slip tire model (ported from sh_tire.lua).
//
//=============================================================================//
#include "cbase.h"
#include "rvb_tire.h"
#include <math.h>

#include "tier0/memdbgon.h"

static float PacejkaCurve( float x, float peakX, float shape, float peakVal )
{
	if ( fabsf( x ) < 1e-6f )
		return 0.0f;
	float s = x / MAX( peakX, 1e-4f );
	// Standard simplified Magic Formula normalized to peak=1 at s=1
	float b = 1.6f;
	float c = shape;
	float arg = b * s;
	float d = sinf( c * atanf( arg ) );
	float denom = sinf( c * atanf( b ) );
	float norm = ( fabsf( denom ) > 1e-5f ) ? ( d / denom ) : 0.0f;
	return norm * peakVal;
}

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
	RVBTireOutput_t &out )
{
	out.fx = 0.0f;
	out.fy = 0.0f;
	out.longSlip = 0.0f;
	out.latAngle = 0.0f;
	out.combinedUtil = 0.0f;

	if ( normalLoad <= 1.0f || wheelRadius <= 1e-4f )
		return;

	float vWheel = wheelOmega * wheelRadius;
	float vRef = MAX( fabsf( vx ), 0.6f );
	float longSlip = clamp( ( vWheel - vx ) / vRef, -1.5f, 1.5f );

	// Lateral slip angle
	float latAngle = atan2f( -vy, MAX( fabsf( vx ), 0.5f ) );
	if ( fabsf( vx ) < 0.35f && fabsf( vy ) < 0.35f )
	{
		// Low-speed viscous stabilization to prevent jitter at rest
		latAngle = -vy * 0.4f;
	}

	float loadRatio = ( cfg.nominalLoad > 1.0f ) ? ( normalLoad / cfg.nominalLoad ) : 1.0f;
	float loadFactor = 1.0f - cfg.loadSens * ( loadRatio - 1.0f );
	loadFactor = clamp( loadFactor, 0.55f, 1.30f );

	float surfMul = surfLoose ? cfg.looseMul : cfg.hardMul;
	float muEff = cfg.mu * surfMu * surfMul * loadFactor;
	if ( blown )
	{
		muEff *= 0.38f;
	}

	float peakForce = normalLoad * muEff;
	float latMul = ( cfg.latMul > 0.0f ) ? cfg.latMul : 1.0f;

	float fxRaw = PacejkaCurve( longSlip, cfg.peakSlip, cfg.shape, peakForce );
	float fyRaw = PacejkaCurve( latAngle, cfg.peakAngleRad, cfg.shape, peakForce * latMul );

	// Friction circle (combined slip) clamping
	float nx = longSlip / MAX( cfg.peakSlip, 1e-4f );
	float ny = latAngle / MAX( cfg.peakAngleRad, 1e-4f );
	float comb = sqrtf( nx * nx + ny * ny );
	if ( comb > 1.0f )
	{
		float inv = 1.0f / comb;
		float mag = sqrtf( fxRaw * fxRaw + fyRaw * fyRaw );
		float maxMag = peakForce * MAX( 1.0f, latMul );
		if ( mag > maxMag && mag > 1e-4f )
		{
			float scale = ( maxMag / mag );
			fxRaw *= scale;
			fyRaw *= scale;
		}
		else
		{
			// Blend toward combined direction
			float targetF = PacejkaCurve( comb * cfg.peakSlip, cfg.peakSlip, cfg.shape, peakForce );
			fxRaw = ( nx * inv ) * targetF;
			fyRaw = ( ny * inv ) * targetF * latMul;
		}
	}

	out.fx = fxRaw;
	out.fy = fyRaw;
	out.longSlip = longSlip;
	out.latAngle = latAngle;
	out.combinedUtil = clamp( sqrtf( fxRaw * fxRaw + fyRaw * fyRaw ) / MAX( peakForce, 1.0f ), 0.0f, 1.5f );
}
