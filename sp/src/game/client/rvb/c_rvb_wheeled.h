//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Client-side wheeled & tracked RVB vehicle (C_RVBWheeled).
//          Handles wheel spin/steer/suspension/blown/detached bone transforms,
//          tracked tread UV scroll proxy, tire dust clouds, wheel spin spray,
//          skidmarks, and surface skid sound loops.
//
//=============================================================================//
#ifndef C_RVB_WHEELED_H
#define C_RVB_WHEELED_H
#ifdef _WIN32
#pragma once
#endif

#include "c_rvb_base.h"

struct RVBClientWheel_t
{
	float spin;
	float susp;
	float steer;
	float pressure;
	float toe;
	float wobblePhase;
	float dustAcc;
	int matType;
	bool off;
	bool blown;
	Vector lastHitPos;
	Vector lastHitNormal;
	bool onGround;

	RVBClientWheel_t()
		: spin( 0 ), susp( 0 ), steer( 0 ), pressure( 1 ), toe( 0 ), wobblePhase( 0 ),
		  dustAcc( 0 ), matType( 0 ), off( false ), blown( false ),
		  lastHitPos( vec3_origin ), lastHitNormal( 0, 0, 1 ), onGround( false ) {}
};

class C_RVBWheeled : public C_RVBBase
{
	DECLARE_CLASS( C_RVBWheeled, C_RVBBase );
	DECLARE_CLIENTCLASS();
public:
	C_RVBWheeled();
	virtual ~C_RVBWheeled();

	virtual void OnDataChanged( DataUpdateType_t updateType );
	virtual void UpdateOnRemove();
	virtual void OnVehicleClientThink( float dt, int lod );
	virtual void BuildTransformations( CStudioHdr *pStudioHdr, Vector *pos, Quaternion q[], const matrix3x4_t &cameraTransform, int boneMask, CBoneBitList &boneComputed );

	float GetTrackScroll( int side ) const { return ( side >= 0 && side < 2 ) ? m_flTrackScroll[side] : 0.0f; }
	const RVBClientWheel_t &GetClientWheel( int i ) const { return m_WheelsCL[i]; }

protected:
	void InitClientWheels();
	void UpdateWheelVisuals( float dt, int lod );
	void EmitDustCloud( float dt, float speedMS, const Vector &vel, bool full );
	void EmitWheelSlipFX( int i, const Vector &pos, const Vector &normal, const RVBSurfaceDef_t *sd, float slip, const Vector &vel, bool full );

public:
	// Networked state matching DT_RVBWheeled
	float m_flWheelOmega[RVB_MAX_WHEELS];
	float m_flWheelSlip[RVB_MAX_WHEELS];
	float m_flWheelPressure[RVB_MAX_WHEELS];
	float m_flWheelSusp[RVB_MAX_WHEELS];
	float m_flWheelToe[RVB_MAX_WHEELS];
	float m_flWheelComp[RVB_MAX_WHEELS];
	float m_flWheelOffsetZ[RVB_MAX_WHEELS];
	int   m_nWheelMatType[RVB_MAX_WHEELS];
	int   m_nWheelOffBits;
	int   m_nWheelBlownBits;

protected:
	RVBClientWheel_t m_WheelsCL[RVB_MAX_WHEELS];
	float m_flTrackScroll[2];
	float m_flTrackSpinAng[2];
	bool m_bWheelsInit;
};

#endif // C_RVB_WHEELED_H
