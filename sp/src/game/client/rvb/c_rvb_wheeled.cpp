//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Client-side wheeled & tracked vehicle visuals, wheel bone transforms,
//          dust clouds, tire smoke, skidmarks, and track UV scroll proxy.
//
//=============================================================================//
#include "cbase.h"
#include "c_rvb_wheeled.h"
#include "c_rvb_skidmarks.h"
#include "materialsystem/imaterialvar.h"
#include "materialsystem/imaterialproxy.h"
#include "proxyentity.h"
#include "decals.h"
#include "bone_setup.h"
#include "view.h"

#include "tier0/memdbgon.h"

// Max visual camber (degrees) applied from suspension DAMAGE (m_flWheelSusp = health 1..0).
#define RVB_MAX_DAMAGE_CAMBER	6.0f

// NOTE: m_flWheelComp and m_flWheelOffsetZ must also be declared in c_rvb_wheeled.h:
//     float m_flWheelComp[RVB_MAX_WHEELS];
//     float m_flWheelOffsetZ[RVB_MAX_WHEELS];
IMPLEMENT_CLIENTCLASS_DT(C_RVBWheeled, DT_RVBWheeled, CRVBWheeled)
RecvPropArray3(RECVINFO_ARRAY(m_flWheelOmega), RecvPropFloat(RECVINFO(m_flWheelOmega[0]))),
RecvPropArray3(RECVINFO_ARRAY(m_flWheelSlip), RecvPropFloat(RECVINFO(m_flWheelSlip[0]))),
RecvPropArray3(RECVINFO_ARRAY(m_flWheelPressure), RecvPropFloat(RECVINFO(m_flWheelPressure[0]))),
RecvPropArray3(RECVINFO_ARRAY(m_flWheelSusp), RecvPropFloat(RECVINFO(m_flWheelSusp[0]))),
RecvPropArray3(RECVINFO_ARRAY(m_flWheelComp), RecvPropFloat(RECVINFO(m_flWheelComp[0]))),
RecvPropArray3(RECVINFO_ARRAY(m_flWheelOffsetZ), RecvPropFloat(RECVINFO(m_flWheelOffsetZ[0]))),
RecvPropArray3(RECVINFO_ARRAY(m_flWheelToe), RecvPropFloat(RECVINFO(m_flWheelToe[0]))),
RecvPropArray3(RECVINFO_ARRAY(m_nWheelMatType), RecvPropInt(RECVINFO(m_nWheelMatType[0]))),
RecvPropInt(RECVINFO(m_nWheelOffBits)),
RecvPropInt(RECVINFO(m_nWheelBlownBits)),
END_RECV_TABLE()

C_RVBWheeled::C_RVBWheeled()
{
	m_nWheelOffBits = 0;
	m_nWheelBlownBits = 0;
	m_flTrackScroll[0] = m_flTrackScroll[1] = 0.0f;
	m_flTrackSpinAng[0] = m_flTrackSpinAng[1] = 0.0f;
	m_bWheelsInit = false;
	for (int i = 0; i < RVB_MAX_WHEELS; ++i)
	{
		m_flWheelOmega[i] = 0.0f;
		m_flWheelSlip[i] = 0.0f;
		m_flWheelPressure[i] = 1.0f;
		m_flWheelSusp[i] = 1.0f;	// health: 1 = healthy (NOT compression)
		m_flWheelComp[i] = 0.0f;
		m_flWheelOffsetZ[i] = 0.0f;
		m_flWheelToe[i] = 0.0f;
		m_nWheelMatType[i] = CHAR_TEX_CONCRETE;
	}
}

C_RVBWheeled::~C_RVBWheeled()
{
	for (int i = 0; i < RVB_MAX_WHEELS; ++i)
		RVB_BreakSkidmark(this, i);
}

void C_RVBWheeled::UpdateOnRemove()
{
	for (int i = 0; i < RVB_MAX_WHEELS; ++i)
		RVB_BreakSkidmark(this, i);
	BaseClass::UpdateOnRemove();
}

void C_RVBWheeled::OnDataChanged(DataUpdateType_t updateType)
{
	BaseClass::OnDataChanged(updateType);
	if (m_pSpec && !m_bWheelsInit)
		InitClientWheels();
}

void C_RVBWheeled::InitClientWheels()
{
	if (!m_pSpec) return;
	m_bWheelsInit = true;
	for (int i = 0; i < m_pSpec->numWheels && i < RVB_MAX_WHEELS; ++i)
		m_WheelsCL[i].wobblePhase = RandomFloat(0.0f, M_PI * 2.0f);
}

//-----------------------------------------------------------------------------
// Networked bind-pose Z delta (inches) for a wheel, clamped to the axle's travel.
// Negative = droop toward ground, positive = compress upward.
// Replaces the old (wrong) use of m_flWheelSusp, which is suspension HEALTH.
//-----------------------------------------------------------------------------
static float RVB_ClampWheelOffsetZ(float zInches, bool wheelOff, const RVBAxleSpec_t& ax)
{
	if (wheelOff)
		return 0.0f;
	float maxUp = ax.travelUp * RVB_M2U;
	float maxDown = ax.travelDown * RVB_M2U;
	return clamp(zInches, -maxDown, maxUp);
}

static Vector GetMapDustWind()
{
	const char* mapName = engine->GetLevelName();
	unsigned int h = 0;
	if (mapName)
	{
		for (const char* p = mapName; *p; ++p)
			h = h * 31 + (unsigned char)*p;
	}
	float a = DEG2RAD((float)(h % 360));
	return Vector(cosf(a) * 10.0f, sinf(a) * 10.0f, 2.5f);
}

void C_RVBWheeled::EmitDustCloud(float dt, float speedMS, const Vector& vel, bool full)
{
	if (!m_pSpec || speedMS < 2.5f || RVB_GetEffectsLevel() <= 0)
		return;

	float spacing = full ? 110.0f : 220.0f;
	Vector fwd;
	AngleVectors(GetAbsAngles(), &fwd);

	for (int i = 0; i < m_pSpec->numWheels && i < RVB_MAX_WHEELS; ++i)
	{
		RVBClientWheel_t& w = m_WheelsCL[i];
		if (!w.onGround) { w.dustAcc = 0.0f; continue; }
		const RVBSurfaceDef_t* sd = RVB_GetSurfaceDef(w.matType);
		if (!sd || !sd->loose || sd->dustAlpha <= 0.0f) { w.dustAcc = 0.0f; continue; }

		w.dustAcc += speedMS * RVB_M2U * dt;
		int n = 0;
		while (w.dustAcc >= spacing && n < 3)
		{
			w.dustAcc -= spacing;
			n++;

			float amt = clamp(speedMS / 15.0f, 0.35f, 1.0f) * sd->dustAlpha;
			Vector pos = w.lastHitPos + w.lastHitNormal * 20.0f - fwd * 30.0f + RandomVector(-10.0f, 10.0f);

			CSmartPtr<CSimpleEmitter> pEm = CSimpleEmitter::Create("rvb_dust_cloud");
			if (pEm.IsValid())
			{
				pEm->SetSortOrigin(pos);
				PMaterialHandle hMat = pEm->GetPMaterial("particle/particle_smokegrenade");
				SimpleParticle* p = (SimpleParticle*)pEm->AddParticle(sizeof(SimpleParticle), hMat, pos);
				if (p)
				{
					Vector lc = engine->GetLightForPoint(pos, true);
					float light = clamp((lc.x + lc.y + lc.z) * 0.9f + 0.35f, 0.35f, 1.1f) * RandomFloat(0.92f, 1.05f);
					p->m_Pos = pos;
					p->m_vecVelocity = vel * 0.2f + RandomVector(-25.0f, 25.0f) + w.lastHitNormal * RandomFloat(15.0f, 35.0f);
					p->m_flDieTime = RandomFloat(5.5f, 9.0f) * (0.7f + 0.4f * amt);
					p->m_flLifetime = 0.0f;
					p->m_uchStartAlpha = (byte)MIN(150.0f, 50.0f + 100.0f * amt);
					p->m_uchEndAlpha = 0;
					p->m_uchStartSize = (byte)clamp(RandomFloat(45.0f, 65.0f) * (0.7f + 0.3f * amt), 8.0f, 250.0f);
					p->m_uchEndSize = (byte)clamp((160.0f + 90.0f * amt) * RandomFloat(0.85f, 1.15f), 16.0f, 255.0f);
					p->m_uchColor[0] = (byte)MIN(255.0f, sd->dustR * light);
					p->m_uchColor[1] = (byte)MIN(255.0f, sd->dustG * light);
					p->m_uchColor[2] = (byte)MIN(255.0f, sd->dustB * light);
					p->m_flRoll = RandomFloat(0.0f, 360.0f);
					p->m_flRollDelta = RandomFloat(-0.12f, 0.12f);
					p->m_iFlags = 0;
				}
			}
		}
	}
}

void C_RVBWheeled::EmitWheelSlipFX(int i, const Vector& pos, const Vector& normal, const RVBSurfaceDef_t* sd, float slip, const Vector& vel, bool full)
{
	if (RVB_GetEffectsLevel() <= 0)
		return;

	CSmartPtr<CSimpleEmitter> pEm = CSimpleEmitter::Create("rvb_wheel_slip");
	if (!pEm.IsValid())
		return;
	pEm->SetSortOrigin(pos);

	if (sd->loose && slip > 1.5f)
	{
		float amount = clamp((slip - 1.5f) / 6.0f, 0.0f, 1.0f);
		if (RandomFloat(0.0f, 1.0f) < amount + 0.15f)
		{
			PMaterialHandle hSmoke = pEm->GetPMaterial("particle/particle_smokegrenade");
			SimpleParticle* p = (SimpleParticle*)pEm->AddParticle(sizeof(SimpleParticle), hSmoke, pos);
			if (p)
			{
				p->m_Pos = pos + RandomVector(-4.0f, 4.0f);
				p->m_vecVelocity = -vel * 0.15f + normal * RandomFloat(15.0f, 40.0f) + RandomVector(-20.0f, 20.0f);
				p->m_flDieTime = RandomFloat(1.2f, 3.0f) * (0.6f + amount);
				p->m_flLifetime = 0.0f;
				p->m_uchStartAlpha = (byte)clamp(70.0f * amount + 20.0f, 10.0f, 255.0f);
				p->m_uchEndAlpha = 0;
				p->m_uchStartSize = 8;
				p->m_uchEndSize = (byte)MIN(250.0f, 40.0f + 60.0f * amount);
				p->m_uchColor[0] = (byte)sd->dustR;
				p->m_uchColor[1] = (byte)sd->dustG;
				p->m_uchColor[2] = (byte)sd->dustB;
				p->m_flRoll = RandomFloat(0.0f, 360.0f);
				p->m_flRollDelta = RandomFloat(-0.5f, 0.5f);
				p->m_iFlags = 0;
			}
		}
		if (full && slip > 3.0f && RandomFloat(0.0f, 1.0f) < 0.5f)
		{
			const char* fmat = RandomInt(0, 1) ? "effects/fleck_cement1" : "effects/fleck_cement2";
			PMaterialHandle hFleck = pEm->GetPMaterial(fmat);
			SimpleParticle* p = (SimpleParticle*)pEm->AddParticle(sizeof(SimpleParticle), hFleck, pos);
			if (p)
			{
				Vector fwd; AngleVectors(GetAbsAngles(), &fwd);
				p->m_Pos = pos;
				p->m_vecVelocity = -fwd * slip * 25.0f + normal * RandomFloat(40.0f, 120.0f) + RandomVector(-30.0f, 30.0f);
				p->m_flDieTime = 1.0f;
				p->m_flLifetime = 0.0f;
				p->m_uchStartAlpha = 255;
				p->m_uchEndAlpha = 255;
				p->m_uchStartSize = 2;
				p->m_uchEndSize = 1;
				p->m_uchColor[0] = (byte)(sd->dustR * 0.6f);
				p->m_uchColor[1] = (byte)(sd->dustG * 0.6f);
				p->m_uchColor[2] = (byte)(sd->dustB * 0.6f);
				p->m_flRoll = RandomFloat(0.0f, 360.0f);
				p->m_flRollDelta = RandomFloat(-4.0f, 4.0f);
				p->m_iFlags = 0;
			}
		}
	}
	else if (!sd->loose && slip > 6.0f)
	{
		PMaterialHandle hSmoke = pEm->GetPMaterial("particle/particle_smokegrenade");
		SimpleParticle* p = (SimpleParticle*)pEm->AddParticle(sizeof(SimpleParticle), hSmoke, pos);
		if (p)
		{
			float a = clamp((slip - 6.0f) / 10.0f, 0.0f, 1.0f);
			p->m_Pos = pos;
			p->m_vecVelocity = -vel * 0.1f + RandomVector(-25.0f, 25.0f) + Vector(0, 0, 20.0f);
			p->m_flDieTime = RandomFloat(1.5f, 3.0f);
			p->m_flLifetime = 0.0f;
			p->m_uchStartAlpha = (byte)clamp(90.0f * a + 20.0f, 10.0f, 255.0f);
			p->m_uchEndAlpha = 0;
			p->m_uchStartSize = 10;
			p->m_uchEndSize = 80;
			p->m_uchColor[0] = p->m_uchColor[1] = p->m_uchColor[2] = 215;
			p->m_flRoll = RandomFloat(0.0f, 360.0f);
			p->m_flRollDelta = RandomFloat(-0.5f, 0.5f);
			p->m_iFlags = 0;
		}
	}
}

void C_RVBWheeled::UpdateWheelVisuals(float dt, int lod)
{
	if (!m_pSpec) return;

	Vector fwd, up;
	AngleVectors(GetAbsAngles(), &fwd, NULL, &up);
	Vector vel = GetAbsVelocity();
	float speedMS = vel.Length() * RVB_UNIT;
	bool fullFX = (lod == 0 && RVB_GetEffectsLevel() >= 2);

	float maxSkid = 0.0f;
	const char* bestSkidSnd = NULL;

	for (int i = 0; i < m_pSpec->numWheels && i < RVB_MAX_WHEELS; ++i)
	{
		const RVBWheelSpec_t& ws = m_pSpec->wheels[i];
		int axIdx = clamp(ws.axle - 1, 0, MAX(0, m_pSpec->numAxles - 1));
		const RVBAxleSpec_t& ax = m_pSpec->axles[axIdx];

		RVBClientWheel_t& cw = m_WheelsCL[i];
		cw.off = (m_nWheelOffBits & (1 << i)) != 0;
		cw.blown = (m_nWheelBlownBits & (1 << i)) != 0;
		cw.susp = m_flWheelSusp[i];		// suspension HEALTH: camber/toe visuals only
		cw.pressure = m_flWheelPressure[i];
		cw.toe = m_flWheelToe[i];
		cw.matType = m_nWheelMatType[i];

		float spinDeg = RAD2DEG(m_flWheelOmega[i]) * dt;
		cw.spin = fmodf(cw.spin + spinDeg, 360.0f);
		cw.steer = m_flSteer * m_pSpec->steering.maxAngle * ax.steer;

		float rad = (ws.radiusOverride > 0.0f) ? ws.radiusOverride : m_pSpec->wheelRadius;
		float zOffset = RVB_ClampWheelOffsetZ(m_flWheelOffsetZ[i], cw.off, ax);
		Vector hubWorld;
		EntityToWorldSpace(ws.pos + Vector(0, 0, zOffset), &hubWorld);

		if (lod <= 1 && !cw.off)
		{
			trace_t tr;
			UTIL_TraceLine(hubWorld, hubWorld - up * (rad * RVB_M2U + 4.0f), MASK_SOLID_BRUSHONLY, this, COLLISION_GROUP_NONE, &tr);
			cw.onGround = tr.DidHit();
			if (tr.DidHit())
			{
				cw.lastHitPos = tr.endpos;
				cw.lastHitNormal = tr.plane.normal;
				const RVBSurfaceDef_t* sd = RVB_GetSurfaceDef(cw.matType);

				float slip = m_flWheelSlip[i];
				if (slip > 1.5f)
				{
					EmitWheelSlipFX(i, tr.endpos + tr.plane.normal * 3.0f, tr.plane.normal, sd, slip, vel, fullFX);
				}

				if (sd->mark && slip > 4.0f)
				{
					float wWidth = (ws.widthOverride > 0.0f) ? ws.widthOverride : m_pSpec->wheelWidth;
					float intensity = clamp((slip - 4.0f) / 12.0f, 0.0f, 1.0f);
					RVB_EmitSkidmark(this, i, tr.endpos, tr.plane.normal, fwd, wWidth * RVB_M2U * 0.85f, intensity);
				}
				else
				{
					RVB_BreakSkidmark(this, i);
				}

				if (slip > maxSkid)
				{
					maxSkid = slip;
					bestSkidSnd = sd->loose ? m_pSpec->sounds.skidLoose : m_pSpec->sounds.skid;
					if (!bestSkidSnd || !bestSkidSnd[0])
						bestSkidSnd = sd->skidSound;
				}
			}
			else
			{
				RVB_BreakSkidmark(this, i);
			}
		}
		else
		{
			cw.onGround = false;
			RVB_BreakSkidmark(this, i);
		}
	}

	// Track UV scroll for tanks/tracked APCs
	for (int t = 0; t < m_pSpec->numTracks && t < 2; ++t)
	{
		const RVBTrackSpec_t& tr = m_pSpec->tracks[t];
		if (tr.numWheels > 0)
		{
			int w0 = clamp(tr.wheels[0] - 1, 0, MAX(0, m_pSpec->numWheels - 1));
			float r0 = (m_pSpec->wheels[w0].radiusOverride > 0.0f) ? m_pSpec->wheels[w0].radiusOverride : m_pSpec->wheelRadius;
			float vLin = m_flWheelOmega[w0] * r0 * RVB_M2U;
			m_flTrackScroll[t] = fmodf(m_flTrackScroll[t] + vLin * m_pSpec->trackTexPerUnit * dt, 1.0f);
			m_flTrackSpinAng[t] = fmodf(m_flTrackSpinAng[t] + RAD2DEG(m_flWheelOmega[w0]) * dt, 360.0f);
		}
	}

	if (lod <= 1)
	{
		EmitDustCloud(dt, speedMS, vel, fullFX);
	}

	bool playSkid = (maxSkid > 4.5f && lod <= 1 && !m_bDestroyed);
	float skidVol = playSkid ? clamp((maxSkid - 4.5f) / 12.0f, 0.0f, 0.85f) : 0.0f;
	LoopSound("skid", bestSkidSnd ? bestSkidSnd : "vehicles/v8/skid_normalfriction.wav", playSkid, skidVol, 95.0f + MIN(maxSkid * 1.5f, 25.0f), 80);
}

void C_RVBWheeled::OnVehicleClientThink(float dt, int lod)
{
	UpdateWheelVisuals(dt, lod);
}

void C_RVBWheeled::BuildTransformations(CStudioHdr* pStudioHdr, Vector* pos, Quaternion q[], const matrix3x4_t& cameraTransform, int boneMask, CBoneBitList& boneComputed)
{
	if (m_pSpec && pStudioHdr)
	{
		for (int i = 0; i < m_pSpec->numWheels && i < RVB_MAX_WHEELS; ++i)
		{
			const RVBWheelSpec_t& ws = m_pSpec->wheels[i];
			const RVBClientWheel_t& cw = m_WheelsCL[i];
			int axIdx = clamp(ws.axle - 1, 0, MAX(0, m_pSpec->numAxles - 1));
			const RVBAxleSpec_t& ax = m_pSpec->axles[axIdx];

			// Real networked bind-pose Z delta (inches), clamped to axle travel.
			float zOffset = RVB_ClampWheelOffsetZ(m_flWheelOffsetZ[i], cw.off, ax);

			if (ws.suspBone && ws.suspBone[0])
			{
				int sb = LookupBone(ws.suspBone);
				if (sb >= 0)
				{
					Vector off(0, 0, zOffset);
					RotateBoneLocal(pStudioHdr, pos, q, sb, vec3_angle, &off);
				}
			}

			if (ws.bone && ws.bone[0])
			{
				int wb = LookupBone(ws.bone);
				if (wb >= 0)
				{
					if (cw.off)
					{
						pos[wb] = Vector(0, 0, -9999.0f);
					}
					else
					{
						float wobble = cw.blown ? sinf(gpGlobals->curtime * 18.0f + cw.wobblePhase) * 6.0f : 0.0f;

						// Suspension damage -> camber (angular only, never vertical).
						float damage = 1.0f - clamp(cw.susp, 0.0f, 1.0f);
						float camber = (ws.pos.y >= 0.0f ? 1.0f : -1.0f) * damage * RVB_MAX_DAMAGE_CAMBER;

						QAngle ang(cw.spin, cw.steer + cw.toe, wobble + camber);
						Vector off(0, 0, zOffset);
						RotateBoneLocal(pStudioHdr, pos, q, wb, ang, &off);
					}
				}
			}
		}

		for (int t = 0; t < m_pSpec->numTracks && t < 2; ++t)
		{
			const RVBTrackSpec_t& tr = m_pSpec->tracks[t];
			for (int s = 0; s < tr.numSpin; ++s)
			{
				if (tr.spin[s].bone && tr.spin[s].bone[0])
				{
					int sb = LookupBone(tr.spin[s].bone);
					if (sb >= 0)
						RotateBoneLocal(pStudioHdr, pos, q, sb, QAngle(m_flTrackSpinAng[t], 0.0f, 0.0f));
				}
			}
		}
	}

	BaseClass::BuildTransformations(pStudioHdr, pos, q, cameraTransform, boneMask, boneComputed);
}

//-----------------------------------------------------------------------------
// Material proxy scrolling tank track VMT textures ("RVBTrackScroll")
//-----------------------------------------------------------------------------
class CRVBTrackScrollProxy : public CEntityMaterialProxy
{
public:
	CRVBTrackScrollProxy() : m_pTexTransformVar(NULL), m_nTrackSide(0) {}

	virtual bool Init(IMaterial* pMaterial, KeyValues* pKeyValues)
	{
		bool found = false;
		m_pTexTransformVar = pMaterial->FindVar("$basetexturetransform", &found, false);
		m_nTrackSide = pKeyValues->GetInt("side", 0);
		return found;
	}

	virtual void OnBind(C_BaseEntity* pEntity)
	{
		if (!m_pTexTransformVar || !pEntity)
			return;
		C_RVBWheeled* pVeh = dynamic_cast<C_RVBWheeled*>(pEntity);
		if (!pVeh)
			return;

		VMatrix mat;
		MatrixBuildTranslation(mat, pVeh->GetTrackScroll(m_nTrackSide), 0.0f, 0.0f);
		m_pTexTransformVar->SetMatrixValue(mat);
	}

	virtual IMaterial* GetMaterial()
	{
		return m_pTexTransformVar ? m_pTexTransformVar->GetOwningMaterial() : NULL;
	}

private:
	IMaterialVar* m_pTexTransformVar;
	int m_nTrackSide;
};

EXPOSE_INTERFACE(CRVBTrackScrollProxy, IMaterialProxy, "RVBTrackScroll" IMATERIAL_PROXY_INTERFACE_VERSION);