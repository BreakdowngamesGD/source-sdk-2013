//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Client-side RVB base vehicle (C_RVBBase) and seat (C_RVBSeat).
//          Handles networked telemetry, LOD budgeting, acoustic DSP mixing,
//          engine RPM layer crossfading, headlights/sprites, emergency lights,
//          exhaust/fire/blowout particles, weapon bone traverse/muzzle FX,
//          and breakable glass rendering.
//
//=============================================================================//
#ifndef C_RVB_BASE_H
#define C_RVB_BASE_H
#ifdef _WIN32
#pragma once
#endif

#include "cbase.h"
#include "iclientvehicle.h"
#include "rvb/rvb_shareddefs.h"
#include "rvb/rvb_vehicle_registry.h"
#include "rvb/rvb_tune_shared.h"
#include "c_rvb_glass.h"
#include "soundenvelope.h"
#include "particles_simple.h"
#include "dlight.h"
#include "iefx.h"
#include "view.h"
#include "rvb/rvb_weapons_shared.h"

//-----------------------------------------------------------------------------
// Client compat helpers
//-----------------------------------------------------------------------------
bool  RVB_EvalEmergencyLight(RVBEmergencyPattern_t pattern, float rate, int group, float timeSec);
Color RVB_GetEmergencyColor(const char* name);

// Which strobe group (1 or 2) is lit right now, 0 = none
inline int RVB_EmergencyActiveGroup(RVBEmergencyPattern_t pattern, float rate, float t)
{
	if (RVB_EvalEmergencyLight(pattern, rate, 1, t)) return 1;
	if (RVB_EvalEmergencyLight(pattern, rate, 2, t)) return 2;
	return 0;
}
inline int RVB_EmergencyActiveGroup(const RVBEmergencySpec_t& e, float t)
{
	return RVB_EmergencyActiveGroup(e.pattern, e.rate, t);
}
inline Color RVB_EmergencyColorByName(const char* name) { return RVB_GetEmergencyColor(name); }

// First weapon (0-based) that lists this 1-based seat, or -1
static inline int RVB_FindWeaponForSeat(const RVBVehicleSpec_t& spec, int seatIdx1Based, bool = false)
{
	for (int i = 0; i < spec.numWeapons; ++i)
		if (RVB_WeaponHasSeat(spec.weapons[i], seatIdx1Based))
			return i;
	return -1;
}

inline Vector RVB_ViewRight() { Vector r; AngleVectors(MainViewAngles(), NULL, &r, NULL); return r; }
inline Vector RVB_ViewUp() { Vector u; AngleVectors(MainViewAngles(), NULL, NULL, &u); return u; }

class C_RVBBase;

//-----------------------------------------------------------------------------
// Client seat entity receiving DT_RVBSeat
//-----------------------------------------------------------------------------
class C_RVBSeat : public C_BaseAnimating, public IClientVehicle
{
	DECLARE_CLASS( C_RVBSeat, C_BaseAnimating );
	DECLARE_CLIENTCLASS();
public:
	C_RVBSeat();
	virtual ~C_RVBSeat();

	virtual IClientVehicle *GetClientVehicle() { return this; }

	// IClientVehicle implementation
	virtual void GetVehicleViewPosition( int nRole, Vector *pOrigin, QAngle *pAngles, float *pFOV = NULL );
	virtual void GetVehicleFOV( float &flFOV );
	virtual void DrawHudElements() {}
	virtual bool IsPassengerUsingStandardWeapons( int nRole = VEHICLE_ROLE_DRIVER );
	virtual void UpdateViewAngles( C_BasePlayer *pLocalPlayer, CUserCmd *pCmd );
	virtual C_BaseCombatCharacter *GetPassenger( int nRole );
	virtual int GetPassengerRole( C_BaseCombatCharacter *pPassenger );
	virtual void GetVehicleClipPlanes( float &flZNear, float &flZFar ) const;
	virtual int GetPrimaryAmmoType() const { return -1; }
	virtual int GetPrimaryAmmoCount() const { return -1; }
	virtual int GetPrimaryAmmoClip() const { return -1; }
	virtual bool PrimaryAmmoUsesClips() const { return false; }
	virtual void SetupMove( C_BasePlayer *player, CUserCmd *ucmd, IMoveHelper *pHelper, CMoveData *move ) {}
	virtual void ProcessMovement( C_BasePlayer *pPlayer, CMoveData *pMoveData ) {}
	virtual void FinishMove( C_BasePlayer *player, CUserCmd *ucmd, CMoveData *move ) {}
	virtual C_BaseEntity *GetVehicleEnt() { return this; }

	virtual void ItemPostFrame(C_BasePlayer* pPlayer) {}
	virtual bool IsPredicted() const { return false; }
	virtual int  GetJoystickResponseCurve() const { return 0; }

	C_RVBBase *GetParentVehicle() const { return m_hParentVehicle.Get(); }
	int GetSeatIndex() const { return m_nSeatIndex; }
	C_BasePlayer *GetDriverPlayer() const { return m_hDriver.Get(); }

public:
	CHandle<C_RVBBase> m_hParentVehicle;
	CHandle<C_BasePlayer> m_hDriver;
	int m_nSeatIndex;
};

//-----------------------------------------------------------------------------
// Acoustic DSP evaluation & sound loop channel entry
//-----------------------------------------------------------------------------
struct RVBLoopSoundEntry_t
{
	char key[32];
	char path[MAX_PATH];
	CSoundPatch *pDry;
	CSoundPatch *pWet;
	int wetDSP;
	bool active;
};

struct RVBWeaponFXState_t
{
	float yaw;
	float pitch;
	float prevPitch;
	float nextFx;
	int shots;
	int fxShot;
	int shownRounds;
	bool initialized;
	CSoundPatch *pTravSound;

	RVBWeaponFXState_t() : yaw( 0 ), pitch( 0 ), prevPitch( 0 ), nextFx( 0 ), shots( -1 ), fxShot( 0 ), shownRounds( -1 ), initialized( false ), pTravSound( NULL ) {}
};

//-----------------------------------------------------------------------------
// C_RVBBase
//-----------------------------------------------------------------------------
class C_RVBBase : public C_BaseAnimating
{
	DECLARE_CLASS( C_RVBBase, C_BaseAnimating );
	DECLARE_CLIENTCLASS();
public:
	C_RVBBase();
	virtual ~C_RVBBase();

	virtual void OnDataChanged( DataUpdateType_t updateType );
	virtual void ClientThink();
	virtual int DrawModel( int flags );
	virtual void BuildTransformations( CStudioHdr *pStudioHdr, Vector *pos, Quaternion q[], const matrix3x4_t &cameraTransform, int boneMask, CBoneBitList &boneComputed );
	virtual void UpdateOnRemove();

	// Subclass hooks
	virtual void OnVehicleClientThink( float dt, int lod ) {}
	virtual void OnVehicleClientDrawTranslucent() {}
	virtual bool CalcCustomView( C_RVBSeat *pSeat, C_BasePlayer *pPlayer, Vector &origin, QAngle &angles, float &fov ) { return false; }
	virtual int  GetGunnerHUDWeaponIndex( int seatIdx ) const;
	virtual const char *GetGunnerHintOverride( int seatIdx, int weaponIdx ) const { return NULL; }

	// Helpers
	const RVBVehicleSpec_t *GetSpec() const { return m_pSpec; }
	RVBGlassClientState_t &GetGlassClientState() { return m_Glass; }
	int GetLOD() const { return m_nLOD; }
	void SetLOD( int lod, float distSqr ) { m_nLOD = lod; m_flDistSqr = distSqr; }
	float GetDistSqr() const { return m_flDistSqr; }
	void SetHeadlightAllowed( bool allow ) { m_bPTAllowed = allow; }
	bool IsHeadlightAllowed() const { return m_bPTAllowed; }

	bool AttachmentLocalClient( const char *name, Vector &outPos, QAngle &outAng ) const;
	void LoopSound( const char *key, const char *path, bool play, float vol, float pitch, int level );
	void KillLoop( const char *key );
	void StopAllLoops();
	void EmitOneShotSound( const char *path, int level = 80, int pitch = 100, float vol = 1.0f );

	// State getters
	bool GetEngineOn() const { return m_bEngineOn; }
	bool GetStarting() const { return m_bStarting; }
	bool GetDestroyed() const { return m_bDestroyed; }
	bool GetBurning() const { return m_bBurning; }
	bool GetHorn() const { return m_bHorn; }
	bool GetBraking() const { return m_bBraking; }
	bool GetOccupied() const { return m_bOccupied; }
	bool GetLocked() const { return m_bLocked; }
	bool GetAWD() const { return m_bAWD; }
	bool GetDiffLock() const { return m_bDiffLock; }
	bool GetDriverTurretOff() const { return m_bDriverTurretOff; }
	bool GetEmergencyOn() const { return m_bEmergencyOn; }
	int  GetSirenIndex() const { return m_nSirenIndex; }
	int  GetEngineRPM() const { return m_nEngineRPM; }
	float GetThrottle() const { return m_flThrottle; }
	float GetSteer() const { return m_flSteer; }
	int  GetGear() const { return m_nGear; }
	int  GetRange() const { return m_nRange; }
	int  GetLightMode() const { return m_nLightMode; }
	float GetHealthFrac() const { return m_flHealthFrac; }
	float GetFuel() const { return m_flFuel; }
	float GetEngineTemp() const { return m_flEngineTemp; }
	float GetComponentFrac( RVBComponentType_t c ) const { return m_flCompHealth[c]; }
	bool IsLightBroken( int idx ) const { return ( m_nBrokenLightsBits & ( 1 << idx ) ) != 0; }
	bool IsReversing() const { return m_nGear < 0; }

	// Weapon state getters
	float GetWeaponYaw( int i ) const { return ( i >= 0 && i < RVB_MAX_WEAPONS ) ? m_flWpnYaw[i] : 0.0f; }
	float GetWeaponPitch( int i ) const { return ( i >= 0 && i < RVB_MAX_WEAPONS ) ? m_flWpnPitch[i] : 0.0f; }
	int   GetWeaponAmmo( int i ) const { return ( i >= 0 && i < RVB_MAX_WEAPONS ) ? m_nWpnAmmo[i] : 0; }
	int   GetWeaponSpares( int i ) const { return ( i >= 0 && i < RVB_MAX_WEAPONS ) ? m_nWpnSpares[i] : 0; }
	int   GetWeaponAmmoType( int i ) const { return ( i >= 0 && i < RVB_MAX_WEAPONS ) ? m_nWpnAmmoType[i] : 0; }
	float GetWeaponReloadEnd( int i ) const { return ( i >= 0 && i < RVB_MAX_WEAPONS ) ? m_flWpnReloadEnd[i] : 0.0f; }
	float GetWeaponRefillAt( int i ) const { return ( i >= 0 && i < RVB_MAX_WEAPONS ) ? m_flWpnRefillAt[i] : 0.0f; }
	int   GetWeaponShots( int i ) const { return ( i >= 0 && i < RVB_MAX_WEAPONS ) ? m_nWpnShots[i] : 0; }
	int   GetWeaponCtrlSeat( int i ) const { return ( i >= 0 && i < RVB_MAX_WEAPONS ) ? m_nWpnCtrlSeat[i] : 0; }
	bool  IsWeaponFiring( int i ) const { return ( m_nWpnFiringBits & ( 1 << i ) ) != 0; }
	int   GetSeatCount() const;
	C_RVBSeat *GetSeat( int idx1Based ) const;

	static const CUtlVector<C_RVBBase *> &GetAllClientVehicles();

protected:
	void UpdateSoundLoops( float dt );
	void UpdateHeadlightsAndSprites();
	void UpdateEmergencyLights();
	void UpdateParticlesAndExhaust();
	void UpdateBlowoutFX( float now );
	void UpdateWeaponsFX( float now, float dt );
	void SpawnWeaponShotFX( int wIdx, const RVBWeaponSpec_t &w, int barrelIdx );

	void MountMuzzleCL(const RVBWeaponSpec_t& w, float yaw, float pitch, int barrelIdx, Vector& outPos, Vector& outDir) const
	{
		const RVBBarrelSpec_t* pBarrel = (barrelIdx >= 0 && barrelIdx < w.numBarrels) ? &w.barrels[barrelIdx] : NULL;
		if (m_pSpec && &w >= m_pSpec->weapons && &w < m_pSpec->weapons + m_pSpec->numWeapons)
			RVB_MountMuzzle(*m_pSpec, m_flWpnYaw, (int)(&w - m_pSpec->weapons), yaw, pitch, pBarrel, outPos, outDir);
		else
			RVB_TurretMuzzle(w, yaw, pitch, pBarrel, outPos, outDir);
	}

	void RotateBoneLocal( CStudioHdr *pStudioHdr, Vector *pos, Quaternion q[], int boneIdx, const QAngle &deltaAng, const Vector *pOffset = NULL, const Vector *pScale = NULL );

public:
	// Networked state matching DT_RVBBase
	char m_iszSpecName[128];
	float m_flHealthFrac;
	float m_flFuel;
	float m_flEngineTemp;
	int m_nEngineRPM;
	float m_flThrottle;
	float m_flSteer;
	int m_nGear;
	int m_nRange;
	int m_nLightMode;
	bool m_bEngineOn;
	bool m_bStarting;
	bool m_bDestroyed;
	bool m_bBurning;
	bool m_bHorn;
	bool m_bBraking;
	bool m_bOccupied;
	bool m_bLocked;
	bool m_bAWD;
	bool m_bDiffLock;
	bool m_bDriverTurretOff;
	bool m_bEmergencyOn;
	int m_nSirenIndex;
	float m_flBlowoutTime;
	int m_nHeadlightStyle;
	CHandle<C_BasePlayer> m_hDriver;

	float m_flCompHealth[RVB_MAX_COMPONENTS];
	int m_nBrokenLightsBits;
	int m_nERALeft[5];
	CHandle<C_RVBSeat> m_hSeats[RVB_MAX_SEATS];

	float m_flWpnYaw[RVB_MAX_WEAPONS];
	float m_flWpnPitch[RVB_MAX_WEAPONS];
	int m_nWpnAmmo[RVB_MAX_WEAPONS];
	int m_nWpnSpares[RVB_MAX_WEAPONS];
	int m_nWpnAmmoType[RVB_MAX_WEAPONS];
	float m_flWpnReloadEnd[RVB_MAX_WEAPONS];
	float m_flWpnRefillAt[RVB_MAX_WEAPONS];
	int m_nWpnShots[RVB_MAX_WEAPONS];
	int m_nWpnCtrlSeat[RVB_MAX_WEAPONS];
	int m_nWpnFiringBits;
	int m_nSmokeSalvos;
	float m_flSmokeReloadEnd;

	float m_flTuneValues[5];
	int m_nTuneWheelIdx;
	float m_flTuneWheelOff;
	float m_flTuneWheelScale;
	bool m_bFlipModel;

protected:
	const RVBVehicleSpec_t *m_pSpec;
	RVBGlassClientState_t m_Glass;
	CUtlVector<RVBLoopSoundEntry_t> m_LoopSounds;
	RVBWeaponFXState_t m_WpnFX[RVB_MAX_WEAPONS];

	int m_nLOD;
	float m_flDistSqr;
	bool m_bPTAllowed;
	float m_flLastCLThink;
	float m_flNextFXTime;
	float m_flNextBlowoutFX;
	bool m_bWasEngineOn;
	bool m_bWasStarting;
	char m_szLastHorn[MAX_PATH];
	int m_nLastSirenIdx;
	bool m_bRegistered;
};

// Client globals & helpers
int RVB_GetEffectsLevel();
C_RVBBase *RVB_GetClientPlayerVehicle( C_BasePlayer *pPlayer );
int RVB_GetClientPlayerSeatIndex( C_BasePlayer *pPlayer );
C_RVBSeat *RVB_GetClientPlayerSeat( C_BasePlayer *pPlayer );
void RVB_EvaluateAcoustics( const Vector &src, bool inside, int &outDSP, float &outDry, float &outWet );
void RVB_FlushAcousticsCache();

#endif // C_RVB_BASE_H
