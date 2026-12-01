//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Client-side RVB boat (C_RVBBoat). Handles bow spray, transom wake,
//          prop wash, wave slam splash/sound, water loops, motor/prop/wheel
//          bone animation, bow light & swiveling passenger searchlight.
//
//=============================================================================//
#ifndef C_RVB_BOAT_H
#define C_RVB_BOAT_H
#ifdef _WIN32
#pragma once
#endif

#include "c_rvb_base.h"

class C_RVBBoat : public C_RVBBase
{
	DECLARE_CLASS( C_RVBBoat, C_RVBBase );
	DECLARE_CLIENTCLASS();
public:
	C_RVBBoat();
	virtual ~C_RVBBoat();

	virtual void OnVehicleClientThink( float dt, int lod );
	virtual void OnVehicleClientDrawTranslucent();
	virtual void BuildTransformations( CStudioHdr *pStudioHdr, Vector *pos, Quaternion q[], const matrix3x4_t &cameraTransform, int boneMask, CBoneBitList &boneComputed );

	float GetSubmerged() const { return m_flSubmerged; }
	float GetWaterZ() const { return m_flWaterZ; }
	bool  GetFrontLightOn() const { return m_bFrontLightOn; }
	bool  GetSearchLightOn() const { return m_bSearchLightOn; }
	float GetSearchLightYaw() const { return m_flSearchLightYaw; }
	float GetSearchLightPitch() const { return m_flSearchLightPitch; }
	int   GetAbilitySel() const { return m_nAbilitySel; }
	void  CycleAbilitySel( int delta );

protected:
	void UpdateBoatWaterFX( float dt, const Vector &velLocal, float speedMS );
	void UpdateBoatLightsFX();

public:
	float m_flSubmerged;
	float m_flWaterZ;
	bool  m_bFrontLightOn;
	bool  m_bSearchLightOn;
	float m_flSearchLightYaw;
	float m_flSearchLightPitch;

protected:
	float m_flSteerCL;
	float m_flPropRate;
	float m_flPropAng;
	float m_flNextBoatFX;
	float m_flNextSlap;
	float m_flLastVZ;
	bool  m_bWasDry;
	int   m_nAbilitySel;
};

#endif // C_RVB_BOAT_H
