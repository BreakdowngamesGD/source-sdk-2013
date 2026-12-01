//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Server-side wheeled & tracked vehicle simulation (CRVBWheeled)
//          using custom IPhysicsMotionController matching RVB math:
//          unsprung mass suspension substeps, ARB, Pacejka combined-slip tire
//          solver, torque converter, CVT, auto/manual transmission, differentials,
//          tracked skid-steer, countersteer, and wheel/tire damage.
//
// Fixed for Entropy: Zero 2 (Source SDK 2013 SP):
//   - Added networked m_flWheelComp (normalized 0..1 compression) and
//     m_flWheelOffsetZ (bind-pose relative Z travel in inches) so wheels and
//     track road-wheels animate to real ground contact instead of reading
//     m_flWheelSusp (damage health = 1.0) as full bump compression.
//   - Added UpdatePoseParameters() declaration.
//
//=============================================================================//
#ifndef RVB_WHEELED_H
#define RVB_WHEELED_H
#ifdef _WIN32
#pragma once
#endif

#include "rvb_base.h"
#include "rvb_tire.h"
#include "vphysics_interface.h"

struct RVBWheelRuntime_t
{
	int		index;				// 0-based
	int		axle;				// 0-based
	const RVBWheelSpec_t* cfg;
	const RVBAxleSpec_t* ax;

	Vector	pos;				// Model-space inches
	float	radius;				// meters
	float	inertia;			// kg * m^2
	float	cm;					// corner mass (kg)
	float	k;					// spring N/m
	float	cBump;				// N*s/m
	float	cReb;				// N*s/m
	float	mu;					// unsprung mass (kg)
	float	kt;					// tire vertical spring (N/m)
	float	ct;					// tire vertical damper (N*s/m)
	float	preload;			// meters
	float	dStatic;			// meters

	// Dynamic state
	float	y;					// suspension compression (m)
	float	yv;					// suspension velocity (m/s)
	float	comp;				// reported compression (m)
	float	omega;				// wheel angular speed (rad/s)
	float	arbF;				// anti-roll bar force (N)
	float	Fsus;				// spring+damper force on body (N)
	float	Fz;					// tire normal load (N)

	bool	contact;
	trace_t	tr;
	Vector	anchor;				// world-space strut top
	Vector	at;					// world-space force application point (roll center)
	Vector	wf;					// world wheel forward
	Vector	wr;					// world wheel right
	float	gc;					// ground compression offset (m)
	float	total;				// total travel (m)
	float	vx;					// patch forward speed (m/s)
	float	vy;					// patch lateral speed (m/s)
	float	mx;					// longitudinal effective mass (kg)
	float	my;					// lateral effective mass (kg)
	float	rEff;				// effective radius (m)
	float	gripMul;
	float	rrMul;
	float	grip;
	float	rr;
	float	brakeT;				// N*m
	float	absF;				// ABS modulation factor
	float	driveW;				// driveshaft share
	float	FxAcc;
	float	FyAcc;
	float	slipSpeed;			// m/s
	float	dig;				// mud dig-in [0..1]

	// Damage
	float	pressure;			// [0..1]
	float	leak;				// rate /s
	float	tireHP;
	float	wheelHP;
	float	susp;				// [0..1] suspension health
	float	toe;				// degrees
	float	toeDir;				// -1 or +1
	bool	blown;
	bool	off;
	EHANDLE	gib;
	const RVBSurfaceDef_t* surf;
};

struct RVBTrackRuntime_t
{
	int		wheels[RVB_MAX_WHEELS];
	int		numWheels;
	float	I;
	float	omega;
};

class CRVBWheeled : public CRVBBase, public IMotionEvent
{
	DECLARE_CLASS(CRVBWheeled, CRVBBase);
	DECLARE_SERVERCLASS();
	DECLARE_DATADESC();

public:
	CRVBWheeled();
	virtual ~CRVBWheeled();

	virtual const char* GetVehicleClassName() const { return "rvb_wheeled"; }
	virtual void	UpdateOnRemove();

	virtual void	InitVehicle(IPhysicsObject* pPhys);
	virtual void	VehicleThink(float dt);
	virtual void	OnEngineStarted();
	virtual void	DamageWheelsAt(const Vector& localPos, float amount, const char* kind);
	virtual bool	RepairWheels(float amount);
	virtual void	OnTuneChanged();
	virtual void	OnDestroyed();

	// IMotionEvent
	virtual simresult_e Simulate(IPhysicsMotionController* pController, IPhysicsObject* pObject, float deltaTime, Vector& linear, AngularImpulse& angular);

	// Drivetrain / assist actions
	void			ToggleAWD();
	void			ToggleDiffLock();
	void			ToggleRange();
	void			RequestGear(int targetGear);

	// Networked wheel arrays
	CNetworkArray(float, m_flWheelOmega, RVB_MAX_WHEELS);
	CNetworkArray(float, m_flWheelSlip, RVB_MAX_WHEELS);
	CNetworkArray(float, m_flWheelPressure, RVB_MAX_WHEELS);
	CNetworkArray(float, m_flWheelSusp, RVB_MAX_WHEELS);
	CNetworkArray(float, m_flWheelComp, RVB_MAX_WHEELS);
	CNetworkArray(float, m_flWheelOffsetZ, RVB_MAX_WHEELS);
	CNetworkArray(float, m_flWheelToe, RVB_MAX_WHEELS);
	CNetworkArray(int, m_nWheelMatType, RVB_MAX_WHEELS);
	CNetworkVar(int, m_nWheelOffBits);
	CNetworkVar(int, m_nWheelBlownBits);

private:
	void			ComputeCornerMasses(IPhysicsObject* pPhys);
	void			UpdatePreload(float g);
	void			UpdateDriveSplit();
	void			UpdatePoseParameters();
	float			WheelRadiusOf(int i) const;
	Vector			GetWheelLocal(int i) const;
	void			GetSteerGeometry(float& outWheelbase, float& outTrackWidth, float& outRefX) const;
	float			WheelSteerAngle(int wheelIdx, float steerDeg) const;

	bool			IsCVT() const;
	int				MaxGear() const;
	float			GearRatio(int g) const;
	float			RangeRatio() const;

	void			ProcessInput(float dt, float vx, IPhysicsObject* pPhys);
	void			TrackSubstep(float h, bool engineOn);
	void			TireState(const RVBWheelRuntime_t& w, float& outR, float& outGrip, float& outRR) const;
	void			DamageTire(RVBWheelRuntime_t& w, float amount);
	void			BlowTire(RVBWheelRuntime_t& w);
	void			DamageWheel(RVBWheelRuntime_t& w, float amount);
	void			DetachWheel(RVBWheelRuntime_t& w);
	void			ReattachWheel(RVBWheelRuntime_t& w);
	void			DamageSuspension(RVBWheelRuntime_t& w, float frac);

	IPhysicsMotionController* m_pMotionController;
	RVBWheelRuntime_t m_W[RVB_MAX_WHEELS];
	int				m_nNumWheels;
	RVBTrackRuntime_t m_Tracks[RVB_MAX_TRACKS];
	int				m_nNumTracks;

	CUtlVector<int>	m_AxleWheels[RVB_MAX_AXLES];
	CUtlVector<int> m_DrivenAxles[RVB_MAX_AXLES];
	int				m_nNumDrivenAxles;

	float			m_flEngOmega;
	float			m_flCVTRatio;
	float			m_flClutch;
	bool			m_bTCLock;
	int				m_nGearState;
	int				m_nPendingGear;
	bool			m_bHasPendingGear;
	float			m_flShiftTimer;
	float			m_flShiftCooldown;
	float			m_flRevTimer;
	float			m_flNextAutoStart;
	bool			m_bPrevAtt1;
	bool			m_bPrevAtt2;
	bool			m_bLimiterCut;
	float			m_flTCFactor;

	float			m_flThrottleIn;
	float			m_flThrottleOut;
	float			m_flBrakeIn;
	float			m_flHandIn;
	float			m_flClutchIn;
	float			m_flSteerIn;
	float			m_flCounterDeg;
	float			m_flSteerDeg;
	float			m_flSlideThrottle;
	float			m_flLastSlipR;
	float			m_flSlipRate;
	bool			m_bLaunch;

	float			m_flFsusSum;
	float			m_flStaticG;
	float			m_flStaticKS;
	Vector			m_vecCGLocal;
	float			m_flOORUpAt;
	float			m_flOORBlockUntil;
	float			m_flStillTime;
	float			m_flNetNextTime;
};

#endif // RVB_WHEELED_H
