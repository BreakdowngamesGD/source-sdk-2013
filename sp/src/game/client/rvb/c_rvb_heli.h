//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Client-side RVB helicopter (C_RVBHeli), countermeasures flare
//          (C_RVBFlare), and SACLOS/wire missile (C_RVBMissile).
//          Handles retarded-time Doppler rotor acoustics, rotor/tail/ramp/gear
//          bone transforms, rotor wash particles, wreck plume & sparks, nav/strobe
//          lights, spotlight, and pilot ability selection.
//
//=============================================================================//
#ifndef C_RVB_HELI_H
#define C_RVB_HELI_H
#ifdef _WIN32
#pragma once
#endif

#include "c_rvb_base.h"

struct RVBHeliHistPoint_t
{
	float t;
	Vector pos;
	Vector vel;
	float rotorFrac;
	float collective;
	float slip;
};

class C_RVBFlare : public C_BaseAnimating
{
	DECLARE_CLASS( C_RVBFlare, C_BaseAnimating );
	DECLARE_CLIENTCLASS();
public:
	C_RVBFlare();
	virtual void ClientThink();
	virtual void OnDataChanged( DataUpdateType_t updateType );
private:
	float m_flNextTrail;
};

class C_RVBMissile : public C_BaseAnimating
{
	DECLARE_CLASS( C_RVBMissile, C_BaseAnimating );
	DECLARE_CLIENTCLASS();
public:
	C_RVBMissile();
	virtual void ClientThink();
	virtual void OnDataChanged( DataUpdateType_t updateType );
	bool m_bGuided;
private:
	float m_flNextTrail;
};

class C_RVBHeli : public C_RVBBase
{
	DECLARE_CLASS( C_RVBHeli, C_RVBBase );
	DECLARE_CLIENTCLASS();
public:
	C_RVBHeli();
	virtual ~C_RVBHeli();

	virtual void OnVehicleClientThink( float dt, int lod );
	virtual void OnVehicleClientDrawTranslucent();
	virtual void BuildTransformations( CStudioHdr *pStudioHdr, Vector *pos, Quaternion q[], const matrix3x4_t &cameraTransform, int boneMask, CBoneBitList &boneComputed );
	virtual int  GetGunnerHUDWeaponIndex( int seatIdx ) const;
	virtual const char *GetGunnerHintOverride( int seatIdx, int weaponIdx ) const;

	float GetRotorFrac() const { return m_flRotorFrac; }
	float GetCollective() const { return m_flCollective; }
	float GetPedal() const { return m_flPedal; }
	bool  GetRotorBroken() const { return m_bRotorBroken; }
	bool  GetTailBroken() const { return m_bTailBroken; }
	bool  GetNavLightsOn() const { return m_bNavLightsOn; }
	bool  GetSpotlightOn() const { return m_bSpotlightOn; }
	bool  GetRampOpen() const { return m_bRampOpen; }
	bool  GetGearUp() const { return m_bGearUp; }
	bool  GetGunFiring() const { return m_bGunFiring; }
	int   GetFlaresLeft() const { return m_nFlaresLeft; }
	int   GetAbilityAmmo( int idx ) const { return ( idx >= 0 && idx < RVB_MAX_HELI_ABILITIES ) ? m_nAbilityAmmo[idx] : 0; }
	float GetAbilityReload( int idx ) const { return ( idx >= 0 && idx < RVB_MAX_HELI_ABILITIES ) ? m_flAbilityReload[idx] : 0.0f; }
	int   GetAbilitySel() const { return m_nAbilitySel; }
	void  CycleAbilitySel( int delta );

protected:
	void RecordHistory( float now );
	bool EvaluateRetarded( float now, Vector &outVel, float &outRf, float &outColl, float &outSlip, float &outDist ) const;
	void UpdateHeliSound( float now, float dt );
	void UpdateRotorWash( float now, int lod );
	void UpdateWreckFX( float now, int lod );
	void UpdateHeliWeaponFX( float dt, int lod );

public:
	// Networked state matching DT_RVBHeli
	float m_flRotorFrac;
	float m_flCollective;
	float m_flPedal;
	float m_flStickP;
	float m_flStickR;
	bool  m_bRotorBroken;
	bool  m_bTailBroken;
	bool  m_bNavLightsOn;
	bool  m_bSpotlightOn;
	bool  m_bRampOpen;
	bool  m_bGearUp;
	bool  m_bGunFiring;
	int   m_nFlaresLeft;
	int   m_nAbilityAmmo[RVB_MAX_HELI_ABILITIES];
	float m_flAbilityReload[RVB_MAX_HELI_ABILITIES];

protected:
	CUtlVector<RVBHeliHistPoint_t> m_History;
	float m_flRotorAng;
	float m_flTailAng;
	float m_flBarrelRate;
	float m_flBarrelAng;
	float m_flGearFrac;
	float m_flRampFrac;
	float m_flNextWash;
	float m_flNextPlume;
	float m_flNextSpark;
	float m_flNextGunFX;
	float m_flEnvAtten;
	bool  m_bHeardOn;
	int   m_nAbilitySel;
};

#endif // C_RVB_HELI_H
