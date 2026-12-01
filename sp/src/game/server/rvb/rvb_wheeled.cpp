//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Server-side wheeled & tracked vehicle simulation (CRVBWheeled).
//          Full port of RVB's 4-substep Pacejka tire, unsprung mass suspension,
//          ARB, torque converter, CVT, auto/manual transmission, differentials,
//          skid-steer tracks, countersteer, and tire/wheel damage.
//
// Fixed for Entropy: Zero 2 (Source SDK 2013 SP):
//   - Added networked m_flWheelComp [0..1] and m_flWheelOffsetZ (bind-pose Z
//     delta in inches) updated every net tick in VehicleThink()
//   - Converted pPhys->GetInertia() from Source kg*in^2 to kg*m^2 before passing
//     to RVB_EffectiveMass()
//   - Added startsolid / child-entity raycast fallback from wheel hub pos
//   - Added safety unit guards in WheelRadiusOf() and TireState() for specs
//     whose defaults remained in inches
//   - Added fast 20 Hz net sync during post-spawn suspension settling
//
//=============================================================================//
#include "cbase.h"
#include "rvb_wheeled.h"
#include "rvb_engineclass.h"
#include "rvb_tracefilter.h"
#include "te_effect_dispatch.h"
#include "physics_saverestore.h"

#include "tier0/memdbgon.h"

#define RPM2RAD ( 2.0f * M_PI / 60.0f )
#define RAD2RPM ( 60.0f / ( 2.0f * M_PI ) )
#define RVB_CAP_CORNER 0.45f
#define RVB_CAP_TOTAL  0.90f

extern ConVar rvb_substeps;
extern ConVar rvb_spring_scale;
extern ConVar rvb_damper_scale;
extern ConVar rvb_gravity;
extern ConVar rvb_steer_assist;
extern ConVar rvb_tc;
extern ConVar rvb_wreck_time;
extern IPhysicsSurfaceProps* physprops;

static inline float SignF(float x) { return x > 0.0f ? 1.0f : (x < 0.0f ? -1.0f : 0.0f); }

// Effective mass along world-unit axis d (in vehicle-local space) at arm r (m)
static float RVB_EffectiveMass(float mass, const Vector& inertia, const Vector& r, const Vector& d)
{
	Vector c = r.Cross(d);
	float inv = (1.0f / MAX(mass, 1.0f))
		+ (c.x * c.x) / MAX(inertia.x, 1.0f)
		+ (c.y * c.y) / MAX(inertia.y, 1.0f)
		+ (c.z * c.z) / MAX(inertia.z, 1.0f);
	return (inv > 0.0f) ? (1.0f / inv) : mass;
}

static void RVB_CoupleWheels(RVBWheelRuntime_t* W, const CUtlVector<int>& sideA, const CUtlVector<int>& sideB, float frac)
{
	if (frac <= 0.0f) return;
	float Ia = 0.0f, Ib = 0.0f, La = 0.0f, Lb = 0.0f;
	for (int k = 0; k < sideA.Count(); ++k)
	{
		const RVBWheelRuntime_t& w = W[sideA[k]];
		if (!w.off) { Ia += w.inertia; La += w.inertia * w.omega; }
	}
	for (int k = 0; k < sideB.Count(); ++k)
	{
		const RVBWheelRuntime_t& w = W[sideB[k]];
		if (!w.off) { Ib += w.inertia; Lb += w.inertia * w.omega; }
	}
	if (Ia <= 0.0f || Ib <= 0.0f) return;
	float wa = La / Ia;
	float wb = Lb / Ib;
	float J = frac * (Ia * Ib / (Ia + Ib)) * (wa - wb);
	for (int k = 0; k < sideA.Count(); ++k)
	{
		RVBWheelRuntime_t& w = W[sideA[k]];
		if (!w.off) w.omega -= J / Ia;
	}
	for (int k = 0; k < sideB.Count(); ++k)
	{
		RVBWheelRuntime_t& w = W[sideB[k]];
		if (!w.off) w.omega += J / Ib;
	}
}

static int RVB_ScheduleGear(int cur, const RVBEngineSpec_t& eng, const RVBTransSpec_t& trans, float ws, float thr, float rangeRatio, float engRPM, bool useEngRPM)
{
	float frac = thr;
	float upRPM = Lerp(frac, eng.redlineRPM * 0.42f, eng.redlineRPM * 0.90f);
	float downRPM = Lerp(frac, eng.idleRPM * 1.15f, eng.redlineRPM * 0.56f);

	int maxG = trans.numGears;
	if (cur < maxG)
	{
		float nextR = trans.gears[cur] * trans.finalRatio * rangeRatio; // cur is 1-based -> gears[cur] is gear cur+1
		float nextRPM = ws * nextR * RAD2RPM;
		float curR = trans.gears[cur - 1] * trans.finalRatio * rangeRatio;
		float curRPM = ws * curR * RAD2RPM;
		if (curRPM > upRPM || (useEngRPM && engRPM > eng.redlineRPM * 0.95f && thr > 0.5f))
		{
			if (nextRPM > eng.idleRPM * 1.05f)
				return cur + 1;
		}
	}
	if (cur > 1)
	{
		float curR = trans.gears[cur - 1] * trans.finalRatio * rangeRatio;
		float curRPM = ws * curR * RAD2RPM;
		if (curRPM < downRPM)
			return cur - 1;
	}
	return cur;
}

//-----------------------------------------------------------------------------
// Network table & DataDesc
//-----------------------------------------------------------------------------
IMPLEMENT_SERVERCLASS_ST(CRVBWheeled, DT_RVBWheeled)
SendPropArray3(SENDINFO_ARRAY3(m_flWheelOmega), SendPropFloat(SENDINFO_ARRAY(m_flWheelOmega), 12, SPROP_NOSCALE)),
SendPropArray3(SENDINFO_ARRAY3(m_flWheelSlip), SendPropFloat(SENDINFO_ARRAY(m_flWheelSlip), 10, SPROP_NOSCALE)),
SendPropArray3(SENDINFO_ARRAY3(m_flWheelPressure), SendPropFloat(SENDINFO_ARRAY(m_flWheelPressure), 8, SPROP_ROUNDDOWN, 0.0f, 1.0f)),
SendPropArray3(SENDINFO_ARRAY3(m_flWheelSusp), SendPropFloat(SENDINFO_ARRAY(m_flWheelSusp), 8, SPROP_ROUNDDOWN, 0.0f, 1.0f)),
SendPropArray3(SENDINFO_ARRAY3(m_flWheelComp), SendPropFloat(SENDINFO_ARRAY(m_flWheelComp), 10, SPROP_ROUNDDOWN, 0.0f, 1.0f)),
SendPropArray3(SENDINFO_ARRAY3(m_flWheelOffsetZ), SendPropFloat(SENDINFO_ARRAY(m_flWheelOffsetZ), 12, SPROP_NOSCALE)),
SendPropArray3(SENDINFO_ARRAY3(m_flWheelToe), SendPropFloat(SENDINFO_ARRAY(m_flWheelToe), 10, SPROP_NOSCALE)),
SendPropArray3(SENDINFO_ARRAY3(m_nWheelMatType), SendPropInt(SENDINFO_ARRAY(m_nWheelMatType), 10, SPROP_UNSIGNED)),
SendPropInt(SENDINFO(m_nWheelOffBits), 16, SPROP_UNSIGNED),
SendPropInt(SENDINFO(m_nWheelBlownBits), 16, SPROP_UNSIGNED),
END_SEND_TABLE()

BEGIN_DATADESC(CRVBWheeled)
DEFINE_PHYSPTR(m_pMotionController),
END_DATADESC()

LINK_ENTITY_TO_CLASS(rvb_wheeled, CRVBWheeled);

CRVBWheeled::CRVBWheeled()
{
	m_pMotionController = NULL;
	V_memset(m_W, 0, sizeof(m_W));
	m_nNumWheels = 0;
	V_memset(m_Tracks, 0, sizeof(m_Tracks));
	m_nNumTracks = 0;
	m_nNumDrivenAxles = 0;

	m_flEngOmega = 0.0f;
	m_flCVTRatio = 1.0f;
	m_flClutch = 0.0f;
	m_bTCLock = false;
	m_nGearState = 0;
	m_nPendingGear = 0;
	m_bHasPendingGear = false;
	m_flShiftTimer = 0.0f;
	m_flShiftCooldown = 0.0f;
	m_flRevTimer = 0.0f;
	m_flNextAutoStart = 0.0f;
	m_bPrevAtt1 = false;
	m_bPrevAtt2 = false;
	m_bLimiterCut = false;
	m_flTCFactor = 1.0f;

	m_flThrottleIn = 0.0f;
	m_flThrottleOut = 0.0f;
	m_flBrakeIn = 0.0f;
	m_flHandIn = 1.0f;
	m_flClutchIn = 0.0f;
	m_flSteerIn = 0.0f;
	m_flCounterDeg = 0.0f;
	m_flSteerDeg = 0.0f;
	m_flSlideThrottle = 1.0f;
	m_flLastSlipR = 0.0f;
	m_flSlipRate = 0.0f;
	m_bLaunch = false;

	m_flFsusSum = 0.0f;
	m_flStaticG = -1.0f;
	m_flStaticKS = -1.0f;
	m_vecCGLocal.Zero();
	m_flOORUpAt = 0.0f;
	m_flOORBlockUntil = 0.0f;
	m_flStillTime = 0.0f;
	m_flNetNextTime = 0.0f;

	m_nWheelOffBits = 0;
	m_nWheelBlownBits = 0;
	for (int i = 0; i < RVB_MAX_WHEELS; ++i)
	{
		m_flWheelPressure.Set(i, 1.0f);
		m_flWheelSusp.Set(i, 1.0f);
		m_flWheelComp.Set(i, 0.0f);
		m_flWheelOffsetZ.Set(i, 0.0f);
	}
}

CRVBWheeled::~CRVBWheeled()
{
	if (m_pMotionController)
	{
		physenv->DestroyMotionController(m_pMotionController);
		m_pMotionController = NULL;
	}
}

void CRVBWheeled::UpdateOnRemove()
{
	if (m_pMotionController)
	{
		physenv->DestroyMotionController(m_pMotionController);
		m_pMotionController = NULL;
	}
	for (int i = 0; i < m_nNumWheels; ++i)
	{
		if (m_W[i].gib.Get())
			UTIL_Remove(m_W[i].gib.Get());
	}
	BaseClass::UpdateOnRemove();
}

float CRVBWheeled::WheelRadiusOf(int i) const
{
	if (!m_pSpec || i < 0 || i >= m_pSpec->numWheels)
		return 0.35f;
	const RVBWheelSpec_t& wc = m_pSpec->wheels[i];
	float r = (wc.radiusOverride > 0.0f) ? wc.radiusOverride : m_pSpec->wheelRadius;
	// Guard against legacy inch defaults (e.g., 16.0f inches instead of 0.4064 m)
	if (r > 2.5f)
		r *= RVB_UNIT;
	return r * m_Tune.wheelScale;
}

Vector CRVBWheeled::GetWheelLocal(int i) const
{
	if (!m_pSpec || i < 0 || i >= m_pSpec->numWheels)
		return vec3_origin;
	Vector p = m_pSpec->wheels[i].pos;
	if (m_Tune.wheelOffset != 0.0f)
		p.y += SignF(p.y) * m_Tune.wheelOffset;
	return p;
}

void CRVBWheeled::InitVehicle(IPhysicsObject* pPhys)
{
	if (!m_pSpec || !pPhys)
		return;

	m_nNumWheels = MIN(m_pSpec->numWheels, RVB_MAX_WHEELS);
	for (int a = 0; a < RVB_MAX_AXLES; ++a)
		m_AxleWheels[a].RemoveAll();

	for (int i = 0; i < m_nNumWheels; ++i)
	{
		RVBWheelRuntime_t& w = m_W[i];
		V_memset(&w, 0, sizeof(w));
		w.index = i;
		w.cfg = &m_pSpec->wheels[i];
		w.axle = clamp(w.cfg->axle - 1, 0, MAX(0, m_pSpec->numAxles - 1));
		w.ax = &m_pSpec->axles[w.axle];
		w.pos = GetWheelLocal(i);
		w.radius = WheelRadiusOf(i);
		w.inertia = 0.7f * m_pSpec->wheelMass * w.radius * w.radius;
		w.y = w.ax->travelDown;
		w.comp = w.y;
		w.total = w.ax->travelUp + w.ax->travelDown;
		w.yv = 0.0f;
		w.omega = 0.0f;
		w.pressure = 1.0f;
		w.tireHP = m_pSpec->tireHealth > 0.0f ? m_pSpec->tireHealth : 120.0f;
		w.wheelHP = m_pSpec->wheelHealth > 0.0f ? m_pSpec->wheelHealth : 300.0f;
		w.susp = 1.0f;
		w.absF = 1.0f;
		w.surf = RVB_GetSurfaceDef(physprops->GetSurfaceIndex("concrete"));

		float compFrac = (w.total > 1e-4f) ? clamp(w.comp / w.total, 0.0f, 1.0f) : 0.0f;
		m_flWheelComp.Set(i, compFrac);
		m_flWheelOffsetZ.Set(i, 0.0f);
		m_flWheelSusp.Set(i, 1.0f);

		m_AxleWheels[w.axle].AddToTail(i);
	}

	// Tracks
	m_nNumTracks = MIN(m_pSpec->numTracks, RVB_MAX_TRACKS);
	for (int t = 0; t < m_nNumTracks; ++t)
	{
		m_Tracks[t].numWheels = MIN(m_pSpec->tracks[t].numWheels, RVB_MAX_WHEELS);
		for (int k = 0; k < m_Tracks[t].numWheels; ++k)
			m_Tracks[t].wheels[k] = clamp(m_pSpec->tracks[t].wheels[k] - 1, 0, MAX(0, m_nNumWheels - 1));
	}

	if (m_pSpec->transmission.cvt.enabled)
		m_flCVTRatio = m_pSpec->transmission.cvt.maxRatio;
	m_nRange = clamp(m_pSpec->transmission.defaultRange, 1, MAX(1, m_pSpec->transmission.numRanges));

	UpdateDriveSplit();
	ComputeCornerMasses(pPhys);

	if (!m_pMotionController)
		m_pMotionController = physenv->CreateMotionController(this);
	if (m_pMotionController)
		m_pMotionController->AttachObject(pPhys, true);

	UpdatePoseParameters();
}

void CRVBWheeled::UpdateDriveSplit()
{
	if (!m_pSpec) return;
	m_nNumDrivenAxles = 0;
	float totalShare = 0.0f;
	for (int a = 0; a < m_pSpec->numAxles; ++a)
	{
		const RVBAxleSpec_t& ax = m_pSpec->axles[a];
		bool driven = ax.drive || (ax.awdToggle && m_bAWD);
		if (driven && m_AxleWheels[a].Count() > 0)
		{
			m_DrivenAxles[m_nNumDrivenAxles].RemoveAll();
			for (int k = 0; k < m_AxleWheels[a].Count(); ++k)
				m_DrivenAxles[m_nNumDrivenAxles].AddToTail(m_AxleWheels[a][k]);
			m_nNumDrivenAxles++;
			totalShare += (ax.driveShare > 0.0f) ? ax.driveShare : 1.0f;
		}
	}

	for (int i = 0; i < m_nNumWheels; ++i)
	{
		const RVBAxleSpec_t& ax = *m_W[i].ax;
		bool driven = ax.drive || (ax.awdToggle && m_bAWD);
		if (driven && totalShare > 0.0f && !m_W[i].off)
		{
			float axShare = ((ax.driveShare > 0.0f) ? ax.driveShare : 1.0f) / totalShare;
			m_W[i].driveW = axShare / MAX(1, m_AxleWheels[m_W[i].axle].Count());
		}
		else
		{
			m_W[i].driveW = 0.0f;
		}
	}
}

void CRVBWheeled::ToggleAWD()
{
	if (m_bDestroyed) return;
	m_bAWD = !m_bAWD;
	UpdateDriveSplit();
	EmitSound("buttons/lightswitch2.wav");
}

void CRVBWheeled::ToggleDiffLock()
{
	if (m_bDestroyed) return;
	m_bDiffLock = !m_bDiffLock;
	EmitSound("buttons/lightswitch2.wav");
}

void CRVBWheeled::ToggleRange()
{
	if (!m_pSpec || m_pSpec->transmission.numRanges < 2 || m_bDestroyed) return;
	if (GetAbsVelocity().Length() * RVB_UNIT > 1.5f) return;
	m_nRange = (m_nRange % m_pSpec->transmission.numRanges) + 1;
	EmitSound("buttons/lever7.wav");
}

void CRVBWheeled::ComputeCornerMasses(IPhysicsObject* pPhys)
{
	if (!m_pSpec || !pPhys) return;
	float mass = pPhys->GetMass();
	Vector cg = pPhys->GetMassCenterLocalSpace();
	cg *= RVB_UNIT;

	int nAx = m_pSpec->numAxles;
	float share[RVB_MAX_AXLES];
	if (nAx == 2 && m_AxleWheels[0].Count() > 0 && m_AxleWheels[1].Count() > 0)
	{
		float x0 = 0.0f, x1 = 0.0f;
		for (int k = 0; k < m_AxleWheels[0].Count(); ++k) x0 += m_W[m_AxleWheels[0][k]].pos.x * RVB_UNIT;
		x0 /= m_AxleWheels[0].Count();
		for (int k = 0; k < m_AxleWheels[1].Count(); ++k) x1 += m_W[m_AxleWheels[1][k]].pos.x * RVB_UNIT;
		x1 /= m_AxleWheels[1].Count();
		int f = (x0 > x1) ? 0 : 1;
		int r = 1 - f;
		float xf = (f == 0) ? x0 : x1;
		float xr = (r == 0) ? x0 : x1;
		float sf = clamp((cg.x - xr) / MAX(fabsf(xf - xr), 0.1f), 0.1f, 0.9f);
		share[f] = sf;
		share[r] = 1.0f - sf;
	}
	else
	{
		for (int a = 0; a < nAx; ++a)
			share[a] = 1.0f / MAX(1, nAx);
	}

	for (int a = 0; a < nAx; ++a)
	{
		const RVBAxleSpec_t& ax = m_pSpec->axles[a];
		int count = MAX(1, m_AxleWheels[a].Count());
		for (int k = 0; k < m_AxleWheels[a].Count(); ++k)
		{
			RVBWheelRuntime_t& w = m_W[m_AxleWheels[a][k]];
			float cm = mass * share[a] / (float)count;
			float kRate = cm * (2.0f * M_PI * ax.springHz) * (2.0f * M_PI * ax.springHz) * m_Tune.spring;
			float crit = 2.0f * sqrtf(MAX(1.0f, kRate * cm)) * m_Tune.damp;
			w.cm = cm;
			w.k = kRate;
			w.cBump = ax.dampBump * crit;
			w.cReb = ax.dampRebound * crit;
			w.mu = (m_pSpec->unsprungMass > 0.0f) ? m_pSpec->unsprungMass : (m_pSpec->wheelMass * 1.7f);
			w.kt = m_pSpec->tireStiffness > 0.0f ? m_pSpec->tireStiffness : 160000.0f;
			w.ct = 2.0f * (m_pSpec->tireDamping > 0.0f ? m_pSpec->tireDamping : 0.2f) * sqrtf(w.kt * w.mu);
		}
	}

	m_vecCGLocal = pPhys->GetMassCenterLocalSpace();
	m_flStaticG = -1.0f;
}

void CRVBWheeled::UpdatePreload(float g)
{
	float ks = rvb_spring_scale.GetFloat();
	if (fabsf(m_flStaticG - g) < 1e-4f && fabsf(m_flStaticKS - ks) < 1e-4f)
		return;
	m_flStaticG = g;
	m_flStaticKS = ks;

	for (int i = 0; i < m_nNumWheels; ++i)
	{
		RVBWheelRuntime_t& w = m_W[i];
		w.preload = (w.cm * g) / MAX(w.k * ks, 1.0f) - w.ax->travelDown;
		w.dStatic = (w.cm * g) / MAX(w.kt, 1.0f);
	}
}

void CRVBWheeled::OnTuneChanged()
{
	for (int i = 0; i < m_nNumWheels; ++i)
	{
		m_W[i].pos = GetWheelLocal(i);
		m_W[i].radius = WheelRadiusOf(i);
		m_W[i].inertia = 0.7f * m_pSpec->wheelMass * m_W[i].radius * m_W[i].radius;
	}
	IPhysicsObject* pPhys = VPhysicsGetObject();
	if (pPhys)
	{
		ComputeCornerMasses(pPhys);
		pPhys->Wake();
	}
}

void CRVBWheeled::GetSteerGeometry(float& outWheelbase, float& outTrackWidth, float& outRefX) const
{
	float minX = FLT_MAX, maxX = -FLT_MAX, maxY = 0.0f;
	float rearSumX = 0.0f;
	int rearCnt = 0;
	for (int i = 0; i < m_nNumWheels; ++i)
	{
		minX = MIN(minX, m_W[i].pos.x);
		maxX = MAX(maxX, m_W[i].pos.x);
		maxY = MAX(maxY, fabsf(m_W[i].pos.y));
		if (m_W[i].ax->steer == 0.0f)
		{
			rearSumX += m_W[i].pos.x;
			rearCnt++;
		}
	}
	outWheelbase = MAX(40.0f, maxX - minX);
	outTrackWidth = MAX(20.0f, maxY * 2.0f);
	outRefX = (rearCnt > 0) ? (rearSumX / rearCnt) : minX;
}

float CRVBWheeled::WheelSteerAngle(int i, float steerDeg) const
{
	float axSteer = m_W[i].ax->steer;
	if (axSteer == 0.0f || fabsf(steerDeg) < 0.01f)
		return 0.0f;

	float ang = steerDeg * axSteer;
	float ack = m_pSpec->steering.ackermann;
	if (ack > 0.0f)
	{
		float L, T, refX;
		GetSteerGeometry(L, T, refX);
		float R = L / MAX(fabsf(tanf(DEG2RAD(fabsf(ang)))), 1e-4f);
		bool isInside = (ang > 0.0f) ? (m_W[i].pos.y > 0.0f) : (m_W[i].pos.y < 0.0f);
		float radInner = atanf(L / MAX(R - T * 0.5f, 10.0f));
		float radOuter = atanf(L / MAX(R + T * 0.5f, 10.0f));
		float ackAng = SignF(ang) * RAD2DEG(isInside ? radInner : radOuter);
		ang = Lerp(ack, ang, ackAng);
	}
	return ang;
}

bool CRVBWheeled::IsCVT() const { return m_pSpec && m_pSpec->transmission.type == RVB_TRANS_CVT; }
int  CRVBWheeled::MaxGear() const { return IsCVT() ? 1 : MAX(1, m_pSpec->transmission.numGears); }

float CRVBWheeled::RangeRatio() const
{
	if (!m_pSpec || m_pSpec->transmission.numRanges <= 0) return 1.0f;
	int idx = clamp(m_nRange - 1, 0, m_pSpec->transmission.numRanges - 1);
	return m_pSpec->transmission.ranges[idx].ratio;
}

float CRVBWheeled::GearRatio(int g) const
{
	if (g == 0 || !m_pSpec) return 0.0f;
	const RVBTransSpec_t& t = m_pSpec->transmission;
	if (IsCVT())
	{
		float r = m_flCVTRatio * RangeRatio() * t.finalRatio;
		return (g < 0) ? -r : r;
	}
	float rr = RangeRatio();
	if (g < 0) return -t.reverse * t.finalRatio * rr;
	int gi = clamp(g - 1, 0, MAX(0, t.numGears - 1));
	return t.gears[gi] * t.finalRatio * rr;
}

void CRVBWheeled::RequestGear(int targetGear)
{
	if (targetGear == m_nGearState || m_bHasPendingGear)
		return;
	targetGear = clamp(targetGear, -1, MaxGear());
	if (CompFrac(RVB_COMP_TRANSMISSION) <= 0.0f && targetGear != 0)
		return;
	m_nPendingGear = targetGear;
	m_bHasPendingGear = true;
	m_flShiftTimer = (m_pSpec->transmission.shiftTime > 0.0f) ? m_pSpec->transmission.shiftTime : 0.3f;
	m_flShiftCooldown = 0.6f;
}

void CRVBWheeled::OnEngineStarted()
{
	m_flEngOmega = MAX(m_flEngOmega, m_pSpec->engine.idleRPM * RPM2RAD);
}

void CRVBWheeled::ProcessInput(float dt, float vx, IPhysicsObject* pPhys)
{
	const RVBDriverKeys_t& k = m_Keys;
	float thr = 0.0f, brk = 0.0f;

	if (k.present)
	{
		if (k.manual)
		{
			thr = k.fwd ? 1.0f : 0.0f;
			brk = k.back ? 1.0f : 0.0f;
			if (k.att1 && !m_bPrevAtt1) RequestGear(m_nGearState + 1);
			if (k.att2 && !m_bPrevAtt2) RequestGear(m_nGearState - 1);
		}
		else
		{
			int g = m_bHasPendingGear ? m_nPendingGear : m_nGearState;
			if (g > 0)
			{
				thr = k.fwd ? 1.0f : 0.0f;
				brk = k.back ? 1.0f : 0.0f;
				if (k.back && !k.fwd && vx < 0.6f)
				{
					m_flRevTimer += dt;
					if (m_flRevTimer > 0.25f) { RequestGear(-1); m_flRevTimer = 0.0f; }
				}
				else m_flRevTimer = 0.0f;
			}
			else if (g < 0)
			{
				thr = k.back ? 1.0f : 0.0f;
				brk = k.fwd ? 1.0f : 0.0f;
				if (k.fwd && !k.back && vx > -0.6f)
				{
					m_flRevTimer += dt;
					if (m_flRevTimer > 0.25f) { RequestGear(1); m_flRevTimer = 0.0f; }
				}
				else m_flRevTimer = 0.0f;
			}
			else
			{
				if (k.fwd) RequestGear(1);
				else if (k.back) RequestGear(-1);
			}
		}

		if (m_pSpec->autoStart && (k.fwd || k.back) && !m_bEngineOn && !m_bStarting && gpGlobals->curtime > m_flNextAutoStart)
		{
			m_flNextAutoStart = gpGlobals->curtime + 3.0f;
			StartEngine();
		}
	}
	m_bPrevAtt1 = k.att1;
	m_bPrevAtt2 = k.att2;

	m_bLaunch = (k.present && k.speed && !k.manual);
	const RVBEngineClassSpec_t& ecs = RVB_GetEngineClassSpec(m_pSpec->engineClass);
	float ramp = (thr > m_flThrottleIn) ? (m_bLaunch ? 20.0f : ecs.throttleRise) : ecs.throttleFall;
	m_flThrottleIn = RVB_Approach(m_flThrottleIn, thr, ramp * dt);

	m_flBrakeIn = RVB_Approach(m_flBrakeIn, brk, ((brk > m_flBrakeIn) ? 4.0f : 12.0f) * dt);
	m_flHandIn = k.jump ? 1.0f : 0.0f;
	m_flClutchIn = (k.manual && k.speed) ? 1.0f : 0.0f;

	const RVBSteeringSpec_t& s = m_pSpec->steering;
	float target = (k.left ? 1.0f : 0.0f) - (k.right ? 1.0f : 0.0f);
	float rate = (target == 0.0f || SignF(target) != SignF(m_flSteerIn)) ? s.returnRate : s.rate;
	m_flSteerIn = RVB_Approach(m_flSteerIn, target, rate * dt);

	float lock = s.maxAngle * m_Tune.steer * (0.4f + 0.6f * CompFrac(RVB_COMP_STEERING));
	bool assistOn = (k.assist && rvb_steer_assist.GetBool());
	if (assistOn && fabsf(vx) > 2.0f)
	{
		float L, T, refX;
		GetSteerGeometry(L, T, refX);
		float latG = m_pSpec->tireConfig.mu * 0.9f * RVB_GRAVITY;
		float useful = RAD2DEG(atanf((L * RVB_UNIT) * latG / (vx * vx)))
			+ RAD2DEG(m_pSpec->tireConfig.peakAngleRad) * (s.assistSlip > 0.0f ? s.assistSlip : 1.1f);
		lock = MIN(lock, useful);
	}
	float steer = m_flSteerIn * lock;

	m_flSlideThrottle = 1.0f;
	float counter = 0.0f;
	float slipR = 0.0f;
	if (assistOn && vx > 3.0f && pPhys)
	{
		float L, T, refX;
		GetSteerGeometry(L, T, refX);
		Vector wp, velAt;
		EntityToWorldSpace(Vector(refX, 0, 0), &wp);
		pPhys->GetVelocityAtPoint(wp, &velAt);
		Vector vr;
		VectorIRotate(velAt, EntityToWorldTransform(), vr);
		slipR = RAD2DEG(atanf(vr.y / MAX(vr.x, 1.0f)));

		float rateS = (slipR - m_flLastSlipR) / MAX(dt, 1e-3f) * SignF(slipR);
		m_flSlipRate = Lerp(MIN(1.0f, dt * 15.0f), m_flSlipRate, rateS);
		float thrAngle = RAD2DEG(m_pSpec->tireConfig.peakAngleRad) * 0.9f;
		float over = fabsf(slipR) - thrAngle + 0.12f * m_flSlipRate;
		if (over > 0.0f)
		{
			counter = SignF(slipR) * over * (s.counterGain > 0.0f ? s.counterGain : 0.9f);
			if (!m_bLaunch)
				m_flSlideThrottle = clamp(1.0f - over / (thrAngle * 2.0f), 0.3f, 1.0f);
		}
	}
	m_flLastSlipR = slipR;

	bool unwinding = (fabsf(counter) < fabsf(m_flCounterDeg) || SignF(counter) != SignF(m_flCounterDeg));
	m_flCounterDeg = RVB_Approach(m_flCounterDeg, counter, (unwinding ? 200.0f : 120.0f) * dt);
	m_flSteerDeg = clamp(steer + m_flCounterDeg, -s.maxAngle * m_Tune.steer, s.maxAngle * m_Tune.steer);

	if (m_nNumTracks > 0)
	{
		m_flSteerDeg = 0.0f;
		m_flCounterDeg = 0.0f;
		m_flSlideThrottle = 1.0f;
	}
}

void CRVBWheeled::TrackSubstep(float h, bool engineOn)
{
	for (int t = 0; t < m_nNumTracks; ++t)
	{
		float sumI = 0.0f, sumL = 0.0f;
		for (int k = 0; k < m_Tracks[t].numWheels; ++k)
		{
			const RVBWheelRuntime_t& w = m_W[m_Tracks[t].wheels[k]];
			if (!w.off) { sumI += w.inertia; sumL += w.inertia * w.omega; }
		}
		m_Tracks[t].I = sumI;
		m_Tracks[t].omega = (sumI > 0.0f) ? (sumL / sumI) : 0.0f;
	}

	if (m_nNumTracks >= 2 && m_Tracks[0].I > 0.0f && m_Tracks[1].I > 0.0f)
	{
		const RVBTrackSteerSpec_t& ts = m_pSpec->trackSteer;
		float r = (m_pSpec->wheelRadius > 2.5f) ? (m_pSpec->wheelRadius * RVB_UNIT) : m_pSpec->wheelRadius;
		float wm = (m_Tracks[0].omega + m_Tracks[1].omega) * 0.5f;
		float target = m_flSteerIn * (fabsf(wm) * ts.ratio + ts.pivotSpeed / MAX(r, 0.1f));
		float need = target - (m_Tracks[1].omega - m_Tracks[0].omega);
		float Ieff = m_Tracks[0].I * m_Tracks[1].I / (m_Tracks[0].I + m_Tracks[1].I);
		float maxJ = ts.torque * (engineOn ? 1.0f : 0.15f) * h;
		float J = clamp(need * Ieff, -maxJ, maxJ);
		m_Tracks[1].omega += J / m_Tracks[1].I;
		m_Tracks[0].omega -= J / m_Tracks[0].I;
	}

	for (int t = 0; t < m_nNumTracks; ++t)
	{
		for (int k = 0; k < m_Tracks[t].numWheels; ++k)
		{
			RVBWheelRuntime_t& w = m_W[m_Tracks[t].wheels[k]];
			if (!w.off) w.omega = m_Tracks[t].omega;
		}
	}
}

void CRVBWheeled::TireState(const RVBWheelRuntime_t& w, float& outR, float& outGrip, float& outRR) const
{
	if (w.off)
	{
		float hubR = m_pSpec->hubRadius;
		if (hubR > 1.5f)
			hubR *= RVB_UNIT; // guard against legacy inch defaults (e.g. 7.0f -> 0.1778 m)
		outR = (hubR > 0.0f) ? MIN(hubR, w.radius * 0.85f) : (w.radius * 0.35f);
		outGrip = 0.45f;
		outRR = 6.0f;
		return;
	}
	float p = w.pressure;
	if (m_pSpec->tireRunFlat)
		p = MAX(p, w.blown ? 0.35f : 0.6f);

	outGrip = Lerp(p, 0.55f, 1.0f);
	outRR = 1.0f + (1.0f - p) * 3.0f;
	if (w.blown)
	{
		outGrip *= 0.8f;
		outRR *= 1.5f;
	}
	outR = w.radius * Lerp(p, 0.86f, 1.0f);
}

static bool IsVehicleSelfEntity(const CRVBBase* pVeh, const CBaseEntity* pHitConst)
{
	if (!pHitConst || !pVeh)
		return false;

	CBaseEntity* pHit = const_cast<CBaseEntity*>(pHitConst);
	if (pHit == (const CBaseEntity*)pVeh)
		return true;
	if (pHit->GetMoveParent() == pVeh || pHit->GetRootMoveParent() == pVeh)
		return true;
	if (pHit->GetOwnerEntity() == pVeh)
		return true;
	return false;
}

IMotionEvent::simresult_e CRVBWheeled::Simulate(IPhysicsMotionController* pController, IPhysicsObject* pPhys, float dt, Vector& linear, AngularImpulse& angular)
{
	if (dt <= 0.0f || !pPhys || !m_pSpec)
		return SIM_NOTHING;

	float mass = pPhys->GetMass();
	Vector gv;
	physenv->GetGravity(&gv);
	float gWorld = gv.Length() * RVB_UNIT;
	bool realG = rvb_gravity.GetBool();
	float g = realG ? MIN(gWorld, RVB_GRAVITY) : gWorld;
	if (g <= 0.1f) g = RVB_GRAVITY;

	UpdatePreload(g);

	Vector worldFwd, worldRight, worldUp;
	GetVectors(&worldFwd, &worldRight, &worldUp);
	Vector vel;
	pPhys->GetVelocity(&vel, NULL);
	float vx = DotProduct(vel, worldFwd) * RVB_UNIT;

	ProcessInput(dt, vx, pPhys);

	bool destroyed = m_bDestroyed;
	bool engineOn = m_bEngineOn && !destroyed;

	// Gear shift timer
	if (m_flShiftTimer > 0.0f)
	{
		m_flShiftTimer -= dt;
		if (m_flShiftTimer <= 0.0f && m_bHasPendingGear)
		{
			m_nGearState = m_nPendingGear;
			m_bHasPendingGear = false;
		}
	}
	m_flShiftCooldown = MAX(0.0f, m_flShiftCooldown - dt);

	float tfrac = CompFrac(RVB_COMP_TRANSMISSION);
	if (m_nGearState != 0 && tfrac < 0.5f && RandomFloat(0.0f, 1.0f) < (0.5f - tfrac) * 0.25f * dt)
		m_nGearState = 0;
	if (tfrac <= 0.0f)
		m_nGearState = 0;
	bool shifting = (m_flShiftTimer > 0.0f);

	// Pass 1: Suspension raycasts
	CRVBVehicleTraceFilter filter(this, static_cast<const IHandleEntity*>(this));
	for (int i = 0; i < m_nNumWheels; ++i)
	{
		RVBWheelRuntime_t& w = m_W[i];
		const RVBAxleSpec_t& ax = *w.ax;
		TireState(w, w.rEff, w.gripMul, w.rrMul);
		if (w.leak > 0.0f && !w.off)
			w.pressure = MAX(0.0f, w.pressure - w.leak * dt);

		float total = ax.travelUp + ax.travelDown;
		float rFree = w.off ? w.rEff : (w.rEff + w.dStatic);
		float len = total + rFree;

		Vector start;
		EntityToWorldSpace(w.pos + Vector(0, 0, ax.travelUp * RVB_M2U), &start);
		UTIL_TraceLine(start, start - worldUp * (len * RVB_M2U), MASK_SOLID, &filter, &w.tr);

		w.anchor = start;
		w.total = total;

		float distDownM = w.tr.fraction * len;
		bool validHit = w.tr.DidHit() && !w.tr.startsolid;
		if (validHit && w.tr.m_pEnt && (w.tr.m_pEnt->IsPlayer() || w.tr.m_pEnt->IsNPC() || IsVehicleSelfEntity(this, w.tr.m_pEnt)))
			validHit = false;

		// If the strut-top point clipped inside an overhang/fender, re-trace from the wheel hub center
		if (!validHit && w.tr.startsolid)
		{
			Vector hubStart;
			EntityToWorldSpace(w.pos, &hubStart);
			float hubLen = ax.travelDown + rFree;
			trace_t hubTr;
			UTIL_TraceLine(hubStart, hubStart - worldUp * (hubLen * RVB_M2U), MASK_SOLID, &filter, &hubTr);
			if (hubTr.DidHit() && !hubTr.startsolid && !(hubTr.m_pEnt && (hubTr.m_pEnt->IsPlayer() || hubTr.m_pEnt->IsNPC() || IsVehicleSelfEntity(this, hubTr.m_pEnt))))
			{
				w.tr = hubTr;
				distDownM = ax.travelUp + hubTr.fraction * hubLen;
				validHit = true;
			}
		}

		if (validHit)
		{
			w.gc = total - (distDownM - rFree);
			w.contact = true;
			m_nWheelMatType.Set(i, w.tr.surface.surfaceProps);
		}
		else
		{
			w.contact = false;
		}
	}

	// Pass 2: Wheel hop & suspension spring/damper substeps
	float ks = rvb_spring_scale.GetFloat();
	float ds = rvb_damper_scale.GetFloat();
	// Convert Source VPhysics inertia (kg*in^2) to SI (kg*m^2) for RVB_EffectiveMass
	Vector inertia = (m_pSpec && !m_pSpec->inertia.IsZero()) ? m_pSpec->inertia : (pPhys->GetInertia() * (RVB_UNIT * RVB_UNIT));
	int NS = clamp(rvb_substeps.GetInt(), 1, 16);
	float hs = dt / (float)NS;
	float bodyAcc = m_flFsusSum / MAX(mass, 1.0f);

	for (int a = 0; a < m_pSpec->numAxles; ++a)
	{
		float arb = m_pSpec->axles[a].arb;
		if (m_AxleWheels[a].Count() == 2)
		{
			RVBWheelRuntime_t& wl = m_W[m_AxleWheels[a][0]];
			RVBWheelRuntime_t& wr = m_W[m_AxleWheels[a][1]];
			float F = arb * (wl.y - wr.y);
			wl.arbF = F;
			wr.arbF = -F;
		}
		else
		{
			for (int k = 0; k < m_AxleWheels[a].Count(); ++k)
				m_W[m_AxleWheels[a][k]].arbF = 0.0f;
		}
	}

	float fsusSum = 0.0f;
	for (int i = 0; i < m_nNumWheels; ++i)
	{
		RVBWheelRuntime_t& w = m_W[i];
		float total = w.total;
		float k = w.k * ks * (0.15f + 0.85f * w.susp);
		float cB = w.cBump * ds;
		float cR = w.cReb * ds;
		float Fmax = w.cm * g * 8.0f;
		float zone = MAX(w.ax->travelUp * 0.3f, 0.01f);
		float rubberStart = total - zone;
		float kt = w.off ? (w.kt * 3.0f) : (w.kt * (0.4f + 0.6f * w.pressure));
		float ct = w.ct, mu = w.mu;

		Vector vAnchor;
		pPhys->GetVelocityAtPoint(w.anchor, &vAnchor);
		if (w.contact && w.tr.m_pEnt && !w.tr.m_pEnt->IsWorld())
		{
			IPhysicsObject* op = w.tr.m_pEnt->VPhysicsGetObject();
			if (op)
			{
				Vector vo;
				op->GetVelocityAtPoint(w.tr.endpos, &vo);
				vAnchor -= vo;
			}
		}
		float vB = -DotProduct(vAnchor, worldUp) * RVB_UNIT;
		float y = w.y, yv = w.yv;
		float sumB = 0.0f, sumT = 0.0f, t = 0.0f;
		bool onStop = false;

		for (int s = 0; s < NS; ++s)
		{
			t += hs;
			float Ft = 0.0f;
			if (w.contact)
			{
				float d = w.gc + vB * t - y;
				if (d > 0.0f) Ft = MAX(0.0f, kt * d + ct * (vB - yv));
			}
			float Fs = k * (y + w.preload) + w.arbF + clamp(yv * (yv > 0.0f ? cB : cR), -Fmax, Fmax);
			float x = y - rubberStart;
			if (x > 0.0f) Fs += w.k * 3.0f * x * x / zone + MAX(yv, 0.0f) * cB;
			if (Fs < 0.0f) Fs = 0.0f;

			yv += ((Ft - Fs) / mu - bodyAcc) * hs;
			y += yv * hs;
			float Fb = Fs;
			if (y >= total)
			{
				y = total;
				if (yv > 0.0f) { Fb += yv * mu / hs; yv = 0.0f; }
				if (Ft > Fb) Fb = Ft;
				onStop = true;
			}
			else if (y <= 0.0f)
			{
				y = 0.0f;
				if (yv < 0.0f) yv = 0.0f;
				if (Ft < Fb) Fb = Ft;
			}
			sumB += Fb;
			sumT += Ft;
		}

		float Fb = sumB / (float)NS;
		if (onStop && w.contact && vB > 0.0f)
		{
			Vector localA;
			WorldToEntitySpace(w.anchor, &localA);
			Vector rA = (localA - m_vecCGLocal) * RVB_UNIT;
			Fb += vB * RVB_EffectiveMass(mass, inertia, rA, Vector(0, 0, 1)) * RVB_CAP_CORNER / dt;
		}
		w.y = y;
		w.yv = yv;
		w.comp = y;
		w.Fsus = clamp(Fb, 0.0f, w.cm * g * 15.0f);
		w.Fz = clamp(sumT / (float)NS, 0.0f, w.cm * g * 12.0f);
		fsusSum += w.Fsus;
	}
	m_flFsusSum = fsusSum;

	// Contact frames
	float steerFrac = CompFrac(RVB_COMP_STEERING);
	int nContact = 0;
	for (int i = 0; i < m_nNumWheels; ++i) if (m_W[i].contact) nContact++;
	float capW = MIN(RVB_CAP_CORNER, RVB_CAP_TOTAL / (float)MAX(nContact, 1));

	for (int i = 0; i < m_nNumWheels; ++i)
	{
		RVBWheelRuntime_t& w = m_W[i];
		if (w.contact)
		{
			Vector n = w.tr.plane.normal;
			float steerRad = DEG2RAD(WheelSteerAngle(i, m_flSteerDeg) + w.toe + (w.ax->steer != 0.0f ? (1.0f - steerFrac) * 2.5f : 0.0f));
			Vector wfLocal(cosf(steerRad), sinf(steerRad), 0.0f);
			Vector wf;
			VectorRotate(wfLocal, EntityToWorldTransform(), wf);
			wf -= n * DotProduct(wf, n);
			wf.NormalizeInPlace();
			Vector wr = wf.Cross(n);
			w.wf = wf;
			w.wr = wr;

			Vector vPatch;
			pPhys->GetVelocityAtPoint(w.tr.endpos, &vPatch);
			if (w.tr.m_pEnt && !w.tr.m_pEnt->IsWorld())
			{
				IPhysicsObject* op = w.tr.m_pEnt->VPhysicsGetObject();
				if (op)
				{
					Vector vo;
					op->GetVelocityAtPoint(w.tr.endpos, &vo);
					vPatch -= vo;
				}
			}
			w.vx = DotProduct(vPatch, wf) * RVB_UNIT;
			w.vy = DotProduct(vPatch, wr) * RVB_UNIT;

			w.at = w.tr.endpos + worldUp * (w.ax->rollCenter * RVB_M2U);
			Vector localAt;
			WorldToEntitySpace(w.at, &localAt);
			Vector r = (localAt - m_vecCGLocal) * RVB_UNIT;

			Vector wfLocalAxis, wrLocalAxis;
			VectorIRotate(wf, EntityToWorldTransform(), wfLocalAxis);
			VectorIRotate(wr, EntityToWorldTransform(), wrLocalAxis);
			w.mx = RVB_EffectiveMass(mass, inertia, r, wfLocalAxis);
			w.my = RVB_EffectiveMass(mass, inertia, r, wrLocalAxis);

			w.surf = RVB_GetSurfaceDef(w.tr.surface.surfaceProps);
			float dig = w.dig;
			w.grip = w.surf->mu * (w.surf->loose ? m_pSpec->tireConfig.looseMul : m_pSpec->tireConfig.hardMul)
				* w.gripMul * (0.4f + 0.6f * w.susp) * (1.0f - 0.3f * dig);
			w.rr = w.surf->rr * m_pSpec->tireConfig.rrMul * w.rrMul + dig * (w.surf->loose ? 0.1f : 0.0f) * 0.25f;
		}
		w.FxAcc = 0.0f;
		w.FyAcc = 0.0f;
	}

	// Pedals & brakes
	float brakeIn = destroyed ? 0.3f : m_flBrakeIn;
	const RVBTransSpec_t& trans = m_pSpec->transmission;
	const RVBTorqueConverterSpec_t& tcv = trans.torqueConverter;
	float thrIn = 0.0f;
	if (engineOn)
	{
		thrIn = m_flThrottleIn * m_flSlideThrottle;
		if (shifting) thrIn = tcv.enabled ? (thrIn * tcv.shiftTorque) : 0.0f;
	}

	bool hold = (m_pSpec->hillHold && !m_Keys.manual && m_Keys.present && thrIn == 0.0f && fabsf(vx) < 0.4f && m_nGearState != 0 && !(m_nNumTracks > 0 && fabsf(m_flSteerIn) > 0.05f));
	bool tcActive = (m_pSpec->tractionControl || (m_Keys.tc && rvb_tc.GetBool()));

	for (int i = 0; i < m_nNumWheels; ++i)
	{
		RVBWheelRuntime_t& w = m_W[i];
		const RVBAxleSpec_t& ax = *w.ax;
		float b = ax.brake * m_Tune.brake * brakeIn;

		if ((m_pSpec->absEnabled || tcActive) && brakeIn > 0.0f && w.contact && fabsf(w.vx) > 1.5f)
		{
			float lock = (fabsf(w.vx) - fabsf(w.omega * w.rEff)) / fabsf(w.vx);
			if (lock > m_pSpec->tireConfig.peakSlip * 1.2f)
				w.absF = MAX(0.15f, w.absF - 10.0f * dt);
			else
				w.absF = MIN(1.0f, w.absF + 5.0f * dt);
			b *= w.absF;
		}
		else
		{
			w.absF = 1.0f;
		}
		if (hold) b = MAX(b, ax.brake * 0.5f);
		float hbBase = (ax.handbrake > 0.0f) ? ax.handbrake : (m_Keys.present ? 0.0f : ax.brake * 0.6f);
		w.brakeT = b + hbBase * m_Tune.brake * m_flHandIn;
	}

	// Engine controls
	const RVBEngineSpec_t& eng = m_pSpec->engine;
	const RVBEngineClassSpec_t& ecs = RVB_GetEngineClassSpec(m_pSpec->engineClass);
	float rpm = m_flEngOmega * RAD2RPM;
	float thrEff = thrIn;
	float engFrac = CompFrac(RVB_COMP_ENGINE);

	if (engineOn)
	{
		float idleThr = clamp((eng.idleRPM - rpm) / 350.0f, 0.0f, 1.0f) * 0.45f;
		thrEff = MAX(thrEff, idleThr);
		if (ecs.hasGovernor)
		{
			thrEff *= clamp((eng.limiterRPM - rpm) / MAX(eng.limiterRPM - eng.redlineRPM, 50.0f), 0.0f, 1.0f);
		}
		else
		{
			if (rpm > eng.limiterRPM) m_bLimiterCut = true;
			else if (rpm < eng.limiterRPM - 250.0f) m_bLimiterCut = false;
			if (m_bLimiterCut) thrEff = 0.0f;
		}
		if (engFrac < 0.4f && RandomFloat(0.0f, 1.0f) < (0.4f - engFrac) * 0.8f)
			thrEff = 0.0f;

		if (tcActive && !m_bLaunch)
		{
			float sum = 0.0f, load = 0.0f;
			for (int i = 0; i < m_nNumWheels; ++i)
			{
				const RVBWheelRuntime_t& w = m_W[i];
				if (w.driveW > 0.0f && w.contact)
				{
					float s = fabsf(w.omega * w.rEff - w.vx) / MAX(fabsf(w.vx), 1.0f);
					sum += s * w.Fz;
					load += w.Fz;
				}
			}
			float tcSlip = (m_Keys.tc && !m_pSpec->tractionControl) ? 1.7f : m_pSpec->tcSlip;
			float tcMin = (m_Keys.tc && !m_pSpec->tractionControl) ? 0.35f : m_pSpec->tcMin;
			float excess = (load > 0.0f) ? (sum / load - m_pSpec->tireConfig.peakSlip * tcSlip) : 0.0f;
			if (excess > 0.0f)
				m_flTCFactor = MAX(tcMin, m_flTCFactor - clamp(excess * 15.0f, 1.5f, 8.0f) * dt);
			else
				m_flTCFactor = MIN(1.0f, m_flTCFactor + 5.0f * dt);
			thrEff *= m_flTCFactor;
		}
	}
	else
	{
		thrEff = 0.0f;
	}

	float temp = m_flEngineTemp;
	float powerMul = m_Tune.power * (0.35f + 0.65f * engFrac) * (temp > 110.0f ? clamp(1.0f - (temp - 110.0f) / 40.0f, 0.3f, 1.0f) : 1.0f);

	float wds = 0.0f;
	for (int i = 0; i < m_nNumWheels; ++i) wds += m_W[i].driveW * m_W[i].omega;

	if (IsCVT())
	{
		float targetRPM = Lerp(m_flThrottleIn, trans.engageRPM + 500.0f, trans.cvt.targetRPM);
		if (m_bLaunch && m_flThrottleIn > 0.5f) targetRPM = trans.cvt.targetRPM;
		float want = clamp(targetRPM * RPM2RAD / (MAX(fabsf(wds), 0.5f) * RangeRatio() * trans.finalRatio), trans.cvt.minRatio, trans.cvt.maxRatio);
		float rate = 1.6f;
		if (m_flThrottleIn > 0.5f && rpm < targetRPM * 0.88f)
		{
			want = clamp(want * targetRPM / MAX(rpm, 1.0f), trans.cvt.minRatio, trans.cvt.maxRatio);
			rate *= 1.8f;
		}
		m_flCVTRatio = RVB_Approach(m_flCVTRatio, want, rate * dt);
	}

	float G = GearRatio(m_nGearState);
	float clutchTarget = 0.0f;
	if (G != 0.0f && !shifting)
	{
		float e1 = clamp((rpm - eng.idleRPM * 1.05f) / MAX(trans.engageRPM - eng.idleRPM * 1.05f, 50.0f), 0.0f, 1.0f);
		float e2 = clamp((fabsf(G * wds) * RAD2RPM - eng.idleRPM * 0.95f) / MAX(eng.idleRPM * 0.3f, 10.0f), 0.0f, 1.0f);
		clutchTarget = MAX(e1, e2);
		if (m_flClutchIn > 0.0f) clutchTarget = 0.0f;
	}
	m_flClutch = RVB_Approach(m_flClutch, clutchTarget, dt * 5.0f);

	bool convert = false;
	float tcK = 0.0f, tcStall = 1.0f;
	if (tcv.enabled && G != 0.0f)
	{
		float sr = fabsf(G * wds) / MAX(m_flEngOmega, 1.0f);
		int lg = tcv.lockupGear > 0 ? tcv.lockupGear : 2;
		float lk = tcv.lockup > 0.0f ? tcv.lockup : 0.8f;
		if (m_bTCLock)
		{
			if (shifting || m_nGearState < lg || sr < lk - 0.12f) m_bTCLock = false;
		}
		else if (!shifting && m_nGearState >= lg && sr > lk)
		{
			m_bTCLock = true;
		}
		if (m_bTCLock) m_flClutch = 1.0f;
		else convert = true;

		float peakT = 0.0f;
		for (int p = 0; p < eng.numTorquePts; ++p) peakT = MAX(peakT, eng.torque[p].torqueNm);
		float srRad = ((tcv.stallRPM > 0.0f ? tcv.stallRPM : 1800.0f) * RPM2RAD);
		tcK = peakT / MAX(srRad * srRad, 1.0f);
		tcStall = tcv.stallRatio > 0.0f ? tcv.stallRatio : 2.0f;
	}
	else
	{
		m_bTCLock = false;
	}

	float cl = m_flClutch;
	float clutchCap = trans.clutchTorque * cl * cl * (3.0f - 2.0f * cl) * (0.5f + 0.5f * tfrac);

	// Substeps
	float h = dt / (float)NS;
	float invIe = 1.0f / MAX(eng.inertia, 0.05f);
	float Iw = 0.0f;
	for (int i = 0; i < m_nNumWheels; ++i)
	{
		if (m_W[i].driveW > 0.0f)
			Iw += (m_W[i].driveW * m_W[i].driveW) / MAX(m_W[i].inertia, 0.05f);
	}
	float powerAcc = 0.0f;

	for (int sub = 0; sub < NS; ++sub)
	{
		wds = 0.0f;
		for (int i = 0; i < m_nNumWheels; ++i) wds += m_W[i].driveW * m_W[i].omega;

		float Tc = 0.0f, TR = 1.0f;
		if (convert)
		{
			float we = m_flEngOmega, wt = G * wds;
			float sr = wt / MAX(we, 1.0f);
			if (we >= wt)
			{
				float s = clamp(sr, 0.0f, 1.0f);
				Tc = tcK * we * we * (1.0f - s * s * s);
				TR = 1.0f + (tcStall - 1.0f) * MAX(0.0f, 1.0f - s / 0.85f);
			}
			else
			{
				Tc = -tcK * we * we * MIN(1.0f, (wt - we) / MAX(we, 1.0f) * 4.0f);
			}
			float lim = tcK * 3.0f * (eng.limiterRPM * RPM2RAD) * (eng.limiterRPM * RPM2RAD);
			Tc = clamp(Tc, -lim, lim);
		}
		else if (G != 0.0f && clutchCap > 0.0f)
		{
			Tc = clamp((m_flEngOmega - G * wds) / (h * (invIe + G * G * Iw)), -clutchCap, clutchCap);
		}

		float erpm = m_flEngOmega * RAD2RPM;
		float Te = engineOn ? thrEff * RVB_Curve(eng.torque, eng.numTorquePts, erpm) * powerMul : 0.0f;
		if (m_bStarting) Te = eng.starterTorque;
		float Tf = (m_flEngOmega > 0.0f) ? (eng.frictionBase + eng.frictionRPM * erpm) * (1.0f - thrEff) : 0.0f;
		m_flEngOmega = MAX(0.0f, m_flEngOmega + (Te - Tf - Tc) * invIe * h);
		powerAcc += Te * m_flEngOmega;

		float Tds = Tc * TR * G;
		for (int i = 0; i < m_nNumWheels; ++i)
		{
			RVBWheelRuntime_t& w = m_W[i];
			if (w.driveW > 0.0f)
				w.omega += Tds * w.driveW / w.inertia * h;

			float Tb = w.brakeT;
			if (Tb > 0.0f)
			{
				float dw = Tb / w.inertia * h;
				if (fabsf(w.omega) <= dw) w.omega = 0.0f;
				else w.omega -= dw * SignF(w.omega);
			}

			if (w.contact)
			{
				float r = w.rEff;
				float wvx = w.vx;
				// Base surface friction (loose/hard multiplier is applied inside the solver)
				float surfMu = w.surf->mu * w.gripMul * (0.4f + 0.6f * w.susp) * (1.0f - 0.3f * w.dig);
				RVBTireOutput_t tout;
				RVB_SolveTireForces(w.omega, r, wvx, w.vy, w.Fz, surfMu, w.surf->loose, w.blown, m_pSpec->tireConfig, tout);
				float Fx = tout.fx, Fy = tout.fy;
				float D = w.grip * w.Fz;	// friction-circle limit used by the stationary-brake clamp

				if (w.off)
				{
					w.omega = 0.0f;
					float capX = capW * w.mx * fabsf(wvx) / dt;
					Fx = clamp(Fx, -capX, capX);
				}
				else if (w.omega == 0.0f && Tb > 0.0f && fabsf(wvx) < 1.0f)
				{
					Fx = clamp(-wvx * capW * w.mx / dt, -D, D);
					Fx = clamp(Fx, -Tb / r, Tb / r);
				}
				else
				{
					float slipV = fabsf(w.omega * r - wvx);
					float maxF = MIN(slipV * w.inertia / (h * r * r), capW * w.mx * slipV / dt);
					if (fabsf(Fx) > maxF) Fx = maxF * SignF(Fx);
					w.omega -= Fx * r / w.inertia * h;
				}
				float Frr = w.rr * w.Fz * clamp(wvx / 0.5f, -1.0f, 1.0f);
				w.FxAcc += Fx - Frr;
				w.FyAcc += Fy;
			}
			else
			{
				w.omega *= (1.0f - 0.3f * h);
			}
		}

		// Differentials
		for (int a = 0; a < m_pSpec->numAxles; ++a)
		{
			const RVBAxleSpec_t& ax = m_pSpec->axles[a];
			float lock = (ax.lockToggle && m_bDiffLock) ? 1.0f : ax.diffLock;
			if (lock > 0.0f && m_AxleWheels[a].Count() == 2)
			{
				CUtlVector<int> sA, sB;
				sA.AddToTail(m_AxleWheels[a][0]);
				sB.AddToTail(m_AxleWheels[a][1]);
				RVB_CoupleWheels(m_W, sA, sB, lock);
			}
		}
		if (m_pSpec->centerDiffLock > 0.0f && m_nNumDrivenAxles >= 2)
		{
			for (int j = 1; j < m_nNumDrivenAxles; ++j)
				RVB_CoupleWheels(m_W, m_DrivenAxles[0], m_DrivenAxles[j], m_pSpec->centerDiffLock);
		}
		if (m_nNumTracks > 0)
			TrackSubstep(h, engineOn);
	}

	m_flEnginePowerKW = powerAcc / (float)NS / 1000.0f;
	m_flThrottleOut = thrEff;

	if (engineOn && !m_bStarting && m_flEngOmega * RAD2RPM < eng.stallRPM)
		StopEngine(true);

	// Apply forces
	float dtU = dt * RVB_M2U;
	for (int i = 0; i < m_nNumWheels; ++i)
	{
		RVBWheelRuntime_t& w = m_W[i];
		if (w.contact)
		{
			float Fx = w.FxAcc / (float)NS;
			float Fy = w.FyAcc / (float)NS;
			float capY = capW * w.my * fabsf(w.vy) / dt;
			Fy = clamp(Fy, -capY, capY);

			Vector F = worldUp * w.Fsus + w.wf * Fx + w.wr * Fy;
			pPhys->ApplyForceOffset(F * dtU, w.at);
			if (w.tr.m_pEnt && !w.tr.m_pEnt->IsWorld())
			{
				IPhysicsObject* op = w.tr.m_pEnt->VPhysicsGetObject();
				if (op && op->IsMoveable())
					op->ApplyForceOffset(F * -dtU, w.tr.endpos);
			}

			w.slipSpeed = sqrtf((w.omega * w.rEff - w.vx) * (w.omega * w.rEff - w.vx) + w.vy * w.vy);
			float digRate = (!w.off && w.surf->loose) ? 0.5f : 0.0f;
			if (digRate > 0.0f)
			{
				float sr = fabsf(w.omega * w.rEff - w.vx) / MAX(fabsf(w.vx), 1.0f);
				if (sr > m_pSpec->tireConfig.peakSlip * 2.0f)
					w.dig = MIN(1.0f, w.dig + MIN(sr, 3.0f) * 0.35f * digRate * dt);
				else
					w.dig = MAX(0.0f, w.dig - (fabsf(w.vx) > 0.5f ? 0.6f : 0.15f) * dt);
			}
			else
			{
				w.dig = 0.0f;
			}
		}
		else
		{
			w.slipSpeed = 0.0f;
			if (w.Fsus > 0.0f)
				pPhys->ApplyForceOffset(worldUp * (w.Fsus * dtU), w.anchor);
		}
	}

	// Aero drag & real gravity
	Vector vm = vel * RVB_UNIT;
	float sp = vm.Length();
	if (sp > 0.5f)
		pPhys->ApplyForceCenter(vm * (-0.5f * 1.225f * m_pSpec->aero.CdA * sp) * dtU);

	if (realG && gWorld > RVB_GRAVITY)
	{
		Vector gDir = gv;
		gDir.NormalizeInPlace();
		pPhys->ApplyForceCenter(gDir * (-(gWorld - RVB_GRAVITY) * mass) * dtU);
	}

	// Auto gearbox
	if (!m_Keys.manual && !IsCVT() && m_nGearState > 0 && !m_bHasPendingGear && m_flShiftCooldown <= 0.0f && (m_flClutch > 0.95f || tcv.enabled))
	{
		float ws = 0.0f;
		for (int i = 0; i < m_nNumWheels; ++i) ws += m_W[i].driveW * m_W[i].omega;
		float now = gpGlobals->curtime;
		bool allowOOR = (now >= m_flOORBlockUntil);
		float erpm = m_flEngOmega * RAD2RPM;
		int g = RVB_ScheduleGear(m_nGearState, eng, trans, fabsf(ws), m_flThrottleIn, RangeRatio(), erpm, allowOOR);
		if (g != m_nGearState)
		{
			bool up = (g > m_nGearState);
			if (up)
			{
				int plain = RVB_ScheduleGear(m_nGearState, eng, trans, fabsf(ws), m_flThrottleIn, RangeRatio(), erpm, false);
				if (plain <= m_nGearState) m_flOORUpAt = now;
			}
			else if (m_flOORUpAt > 0.0f && now - m_flOORUpAt < 2.5f)
			{
				m_flOORBlockUntil = now + 20.0f;
				m_flOORUpAt = 0.0f;
			}
			RequestGear(m_nGearState + (up ? 1 : -1));
		}
	}

	return SIM_NOTHING;
}

void CRVBWheeled::UpdatePoseParameters()
{
	if (!GetModelPtr() || !m_pSpec)
		return;

	float steerNorm = (m_pSpec->steering.maxAngle > 0.1f) ? clamp(m_flSteerDeg / m_pSpec->steering.maxAngle, -1.0f, 1.0f) : 0.0f;
	if (LookupPoseParameter("vehicle_steer") >= 0)
		SetPoseParameter("vehicle_steer", steerNorm);
}

void CRVBWheeled::VehicleThink(float dt)
{
	IPhysicsObject* pPhys = VPhysicsGetObject();
	if (!pPhys) return;

	bool moving = (GetAbsVelocity().LengthSqr() > 4.0f);
	if (GetDriver() != NULL || m_bEngineOn || m_bStarting || moving)
	{
		m_flStillTime = 0.0f;
		if (pPhys->IsAsleep()) pPhys->Wake();
	}
	else
	{
		m_flStillTime += dt;
		if (m_flStillTime > 3.0f && !pPhys->IsAsleep())
		{
			bool grounded = true;
			for (int i = 0; i < m_nNumWheels; ++i) { if (!m_W[i].contact) { grounded = false; break; } }
			if (grounded)
			{
				for (int i = 0; i < m_nNumWheels; ++i) m_W[i].omega = 0.0f;
				pPhys->Sleep();
			}
		}
	}

	if (pPhys->IsAsleep())
	{
		m_flEngOmega = 0.0f;
		m_flEnginePowerKW = 0.0f;
	}

	UpdatePoseParameters();

	float now = gpGlobals->curtime;
	if (now < m_flNetNextTime) return;
	bool activeNet = (GetDriver() != NULL || moving || m_flStillTime < 1.5f);
	m_flNetNextTime = now + (activeNet ? 0.05f : 0.2f);

	m_nEngineRPM = (int)RVB_Quantize(m_flEngOmega * RAD2RPM, 0.0f, 15000.0f, 10);
	m_flThrottle = m_flThrottleOut;
	m_nGear = m_nGearState;
	m_flSteer = m_flSteerDeg;

	bool stopped = (GetAbsVelocity().LengthSqr() < 400.0f && m_flThrottleIn < 0.05f);
	m_bBraking = m_Keys.present && (m_flBrakeIn > 0.05f || stopped);

	for (int i = 0; i < m_nNumWheels; ++i)
	{
		const RVBWheelRuntime_t& w = m_W[i];
		m_flWheelOmega.Set(i, w.omega);
		m_flWheelSlip.Set(i, w.slipSpeed);
		m_flWheelPressure.Set(i, w.pressure);

		float compFrac = (w.total > 1e-4f) ? clamp(w.comp / w.total, 0.0f, 1.0f) : 0.0f;
		m_flWheelComp.Set(i, compFrac);

		// Vertical offset in inches relative to the .mdl bind pose (where neutral static rest = travelDown)
		float neutralComp = w.ax ? w.ax->travelDown : (w.total * 0.5f);
		m_flWheelOffsetZ.Set(i, (w.comp - neutralComp) * RVB_M2U);
	}
}

void CRVBWheeled::DamageWheelsAt(const Vector& lp, float amount, const char* kind)
{
	bool pointHit = (!V_stricmp(kind, "bullet") || !V_stricmp(kind, "heavy"));
	bool isHeavy = !V_stricmp(kind, "heavy");
	bool isMelee = !V_stricmp(kind, "melee");
	bool isBlast = !V_stricmp(kind, "blast");
	bool isCrash = !V_stricmp(kind, "crash");

	for (int i = 0; i < m_nNumWheels; ++i)
	{
		RVBWheelRuntime_t& w = m_W[i];
		float rU = w.radius * RVB_M2U;
		float d = lp.DistTo(w.pos);
		float maxReach = rU * 2.5f;
		if (d <= maxReach)
		{
			if (pointHit)
			{
				if (d < rU + 2.0f)
				{
					if (d > rU * 0.55f || isHeavy)
					{
						w.leak += isHeavy ? 0.4f : 0.15f;
						DamageTire(w, amount * (isHeavy ? 1.5f : 0.8f));
					}
					if (isHeavy) DamageWheel(w, amount * 0.5f);
				}
			}
			else if (isMelee)
			{
				if (d < rU + 2.0f) DamageTire(w, amount * 0.5f);
			}
			else if (isBlast)
			{
				float f = clamp(1.0f - d / 220.0f, 0.0f, 1.0f);
				if (f > 0.0f)
				{
					w.leak += f * 0.3f;
					DamageTire(w, amount * f * 1.5f);
					DamageSuspension(w, amount * f / 250.0f);
					DamageWheel(w, amount * f * 0.9f);
				}
			}
			else if (isCrash)
			{
				float f = clamp(1.0f - d / (rU * 2.5f), 0.0f, 1.0f);
				if (f > 0.0f)
				{
					DamageSuspension(w, amount * f / 300.0f);
					DamageWheel(w, amount * f * 0.8f);
					if (amount * f > 120.0f) DamageTire(w, amount * f * 0.4f);
				}
			}
		}
	}
}

void CRVBWheeled::DamageTire(RVBWheelRuntime_t& w, float amount)
{
	if (w.blown || w.off || amount <= 0.0f) return;
	w.tireHP -= amount;
	if (w.tireHP <= 0.0f) BlowTire(w);
}

void CRVBWheeled::BlowTire(RVBWheelRuntime_t& w)
{
	if (w.blown) return;
	w.blown = true;
	w.tireHP = 0.0f;
	w.pressure = 0.0f;
	w.leak = 0.0f;
	m_nWheelBlownBits |= (1 << w.index);
	m_flWheelPressure.Set(w.index, 0.0f);
	EmitSound("weapons/shotgun/shotgun_fire6.wav");
}

void CRVBWheeled::DamageWheel(RVBWheelRuntime_t& w, float amount)
{
	if (w.off || amount <= 0.0f) return;
	w.wheelHP -= amount;
	if (w.wheelHP <= 0.0f) DetachWheel(w);
}

void CRVBWheeled::DetachWheel(RVBWheelRuntime_t& w)
{
	if (w.off) return;
	w.off = true;
	w.wheelHP = 0.0f;
	w.susp = 0.0f;
	w.y = w.ax->travelUp + w.ax->travelDown;
	w.comp = w.y;
	w.yv = 0.0f;
	m_nWheelOffBits |= (1 << w.index);
	m_flWheelSusp.Set(w.index, 0.0f);
	m_flWheelComp.Set(w.index, 1.0f);
	m_flWheelOffsetZ.Set(w.index, (w.comp - w.ax->travelDown) * RVB_M2U);
	UpdateDriveSplit();
	EmitSound("physics/metal/metal_box_break1.wav");

	if (m_pSpec->wheelGibModel && m_pSpec->wheelGibModel[0])
	{
		Vector wp;
		EntityToWorldSpace(w.pos, &wp);
		CBaseEntity* pGib = CreateEntityByName("prop_physics");
		if (pGib)
		{
			pGib->SetModel(m_pSpec->wheelGibModel);
			pGib->SetAbsOrigin(wp);
			pGib->SetCollisionGroup(COLLISION_GROUP_DEBRIS);
			DispatchSpawn(pGib);
			IPhysicsObject* gp = pGib->VPhysicsGetObject();
			if (gp)
			{
				gp->SetMass(MAX(m_pSpec->wheelMass, 5.0f));
				Vector vel = GetAbsVelocity() + Vector(0, 0, 80.0f);
				gp->SetVelocity(&vel, NULL);
			}
			w.gib = pGib;
		}
	}
}

void CRVBWheeled::ReattachWheel(RVBWheelRuntime_t& w)
{
	if (!w.off) return;
	w.off = false;
	w.y = w.ax->travelDown;
	w.comp = w.y;
	w.yv = 0.0f;
	w.omega = 0.0f;
	w.blown = false;
	w.tireHP = m_pSpec->tireHealth > 0.0f ? m_pSpec->tireHealth : 120.0f;
	w.pressure = 1.0f;
	w.leak = 0.0f;
	m_nWheelOffBits &= ~(1 << w.index);
	m_nWheelBlownBits &= ~(1 << w.index);
	m_flWheelComp.Set(w.index, (w.total > 1e-4f) ? clamp(w.comp / w.total, 0.0f, 1.0f) : 0.0f);
	m_flWheelOffsetZ.Set(w.index, 0.0f);
	UpdateDriveSplit();
	if (w.gib.Get())
	{
		UTIL_Remove(w.gib.Get());
		w.gib = NULL;
	}
}

void CRVBWheeled::DamageSuspension(RVBWheelRuntime_t& w, float frac)
{
	if (frac <= 0.0f) return;
	w.susp = MAX(0.0f, w.susp - frac);
	if (w.toeDir == 0.0f) w.toeDir = (RandomFloat(0.0f, 1.0f) < 0.5f) ? -1.0f : 1.0f;
	w.toe = w.toeDir * (1.0f - w.susp) * 7.0f;
	m_flWheelSusp.Set(w.index, w.susp);
	m_flWheelToe.Set(w.index, w.toe);
}

bool CRVBWheeled::RepairWheels(float amount)
{
	bool any = false;
	float maxW = m_pSpec->wheelHealth > 0.0f ? m_pSpec->wheelHealth : 300.0f;
	float maxT = m_pSpec->tireHealth > 0.0f ? m_pSpec->tireHealth : 120.0f;
	for (int i = 0; i < m_nNumWheels; ++i)
	{
		RVBWheelRuntime_t& w = m_W[i];
		if (w.off)
		{
			w.wheelHP = MIN(maxW, w.wheelHP + amount * maxW / 200.0f);
			if (w.wheelHP >= maxW * 0.5f) ReattachWheel(w);
			any = true;
		}
		else if (w.wheelHP < maxW)
		{
			w.wheelHP = MIN(maxW, w.wheelHP + amount * maxW / 200.0f);
			any = true;
		}

		if (w.blown || w.tireHP < maxT)
		{
			w.tireHP = MIN(maxT, MAX(w.tireHP, 0.0f) + amount * maxT / 100.0f);
			if (w.blown && w.tireHP >= maxT * 0.5f)
			{
				w.blown = false;
				m_nWheelBlownBits &= ~(1 << i);
			}
			any = true;
		}

		if (!w.blown && (w.pressure < 1.0f || w.leak > 0.0f))
		{
			w.pressure = MIN(1.0f, w.pressure + amount / 100.0f);
			w.leak = 0.0f;
			m_flWheelPressure.Set(i, w.pressure);
			any = true;
		}

		if (w.susp < 1.0f)
		{
			w.susp = MIN(1.0f, w.susp + amount / 300.0f);
			w.toe = (w.toeDir != 0.0f ? w.toeDir : 1.0f) * (1.0f - w.susp) * 7.0f;
			m_flWheelSusp.Set(i, w.susp);
			m_flWheelToe.Set(i, w.toe);
			any = true;
		}
	}
	return any;
}

void CRVBWheeled::OnDestroyed()
{
	for (int i = 0; i < m_nNumWheels; ++i)
		m_W[i].leak = 0.05f;
}
