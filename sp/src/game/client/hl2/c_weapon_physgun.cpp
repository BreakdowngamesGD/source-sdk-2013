//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Garry's Mod-style Physics Gun (weapon_physgun) - Client
//
//=============================================================================//

#include "cbase.h"
#include "hud.h"
#include "in_buttons.h"
#include "beamdraw.h"
#include "ClientEffectPrecacheSystem.h"
#include "input.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

CLIENTEFFECT_REGISTER_BEGIN(PrecacheEffectPhysGun)
CLIENTEFFECT_MATERIAL("sprites/physbeam")
CLIENTEFFECT_REGISTER_END()

class C_WeaponPhysGun;

//-----------------------------------------------------------------------------
// Purpose: Client-side quadratic Bezier beam from muzzle to held prop point
//-----------------------------------------------------------------------------
class C_BeamQuadratic : public CDefaultClientRenderable
{
public:
	C_BeamQuadratic();
	void			Update(C_WeaponPhysGun* pWeapon);

	matrix3x4_t z;
	const matrix3x4_t& RenderableToWorldTransform()
	{
		return z;
	}

	// IClientRenderable
	virtual const Vector& GetRenderOrigin(void) { return m_worldPosition; }
	virtual const QAngle& GetRenderAngles(void) { return vec3_angle; }
	virtual bool					ShouldDraw(void) { return m_bShouldDraw; }
	virtual bool					IsTransparent(void) { return true; }
	virtual bool					ShouldReceiveProjectedTextures(int flags) { return false; }
	virtual int						DrawModel(int flags);

	virtual void GetRenderBounds(Vector& mins, Vector& maxs)
	{
		mins = m_vecRenderMins;
		maxs = m_vecRenderMaxs;
	}

	C_WeaponPhysGun* m_pWeapon;
	bool				m_bShouldDraw;
	Vector				m_startPosition;
	Vector				m_controlPosition;
	Vector				m_worldPosition;
	Vector				m_endPosition;
	Vector				m_vecRenderMins;
	Vector				m_vecRenderMaxs;
};

//-----------------------------------------------------------------------------
// Purpose: Client representation of weapon_physgun
//-----------------------------------------------------------------------------
class C_WeaponPhysGun : public C_BaseCombatWeapon
{
	DECLARE_CLASS(C_WeaponPhysGun, C_BaseCombatWeapon);
public:
	DECLARE_CLIENTCLASS();

	C_WeaponPhysGun();
	virtual ~C_WeaponPhysGun();

	virtual void	OnDataChanged(DataUpdateType_t updateType);
	virtual void	UpdateOnRemove(void);
	virtual void	ClientThink(void);

	bool			IsHoldingObject(void) const { return (m_bActive && m_hObject.Get() != NULL); }
	bool			IsBeamActive(void) const { return m_bActive != 0; }

	bool			GetBeamEndpoints(Vector& startPos, Vector& controlPos, Vector& endPos);

private:
	void			AddBeamRenderable(void);
	void			RemoveBeamRenderable(void);

public:
	Vector			m_targetPosition;
	Vector			m_worldPosition;
	EHANDLE			m_hObject;
	Vector			m_vecLocalHitPos;
	int				m_bActive;
	int				m_viewModelIndex;

private:
	C_BeamQuadratic	m_beam;
	bool			m_bBeamAdded;
};

IMPLEMENT_CLIENTCLASS_DT(C_WeaponPhysGun, DT_WeaponPhysGun, CWeaponPhysGun)
RecvPropVector(RECVINFO(m_targetPosition)),
RecvPropVector(RECVINFO(m_worldPosition)),
RecvPropEHandle(RECVINFO(m_hObject)),
RecvPropVector(RECVINFO(m_vecLocalHitPos)),
RecvPropInt(RECVINFO(m_bActive)),
RecvPropInt(RECVINFO(m_viewModelIndex)),
END_RECV_TABLE()

LINK_ENTITY_TO_CLASS(weapon_physgun, C_WeaponPhysGun);

//-----------------------------------------------------------------------------
// Purpose: Query helper for CInput (in_main.cpp) without needing a shared header
//-----------------------------------------------------------------------------
bool Physgun_IsHoldingObject(C_BasePlayer* pPlayer)
{
	if (!pPlayer)
		return false;

	C_BaseCombatWeapon* pWeapon = pPlayer->GetActiveWeapon();
	if (!pWeapon)
		return false;

	ClientClass* pClientClass = pWeapon->GetClientClass();
	if (!pClientClass || !pClientClass->m_pNetworkName)
		return false;

	if (Q_strcmp(pClientClass->m_pNetworkName, "CWeaponPhysGun") != 0)
		return false;

	C_WeaponPhysGun* pPhysGun = static_cast<C_WeaponPhysGun*>(pWeapon);
	return pPhysGun->IsHoldingObject();
}

//-----------------------------------------------------------------------------
// C_BeamQuadratic implementation
//-----------------------------------------------------------------------------
C_BeamQuadratic::C_BeamQuadratic()
{
	SetIdentityMatrix(z);
	m_pWeapon = NULL;
	m_bShouldDraw = false;
	m_startPosition.Init();
	m_controlPosition.Init();
	m_worldPosition.Init();
	m_endPosition.Init();
	m_vecRenderMins.Init(-32, -32, -32);
	m_vecRenderMaxs.Init(32, 32, 32);
}

void C_BeamQuadratic::Update(C_WeaponPhysGun* pWeapon)
{
	m_pWeapon = pWeapon;
	if (!pWeapon || !pWeapon->IsBeamActive())
	{
		m_bShouldDraw = false;
		return;
	}

	if (!pWeapon->GetBeamEndpoints(m_startPosition, m_controlPosition, m_endPosition))
	{
		m_bShouldDraw = false;
		return;
	}

	m_worldPosition = m_startPosition;
	m_bShouldDraw = true;

	// Compute render bounds relative to m_worldPosition covering all 3 Bezier points
	Vector pts[3] = { m_startPosition, m_controlPosition, m_endPosition };
	m_vecRenderMins.Init(-32, -32, -32);
	m_vecRenderMaxs.Init(32, 32, 32);
	for (int i = 0; i < 3; i++)
	{
		Vector rel = pts[i] - m_worldPosition;
		m_vecRenderMins.x = MIN(m_vecRenderMins.x, rel.x - 32.0f);
		m_vecRenderMins.y = MIN(m_vecRenderMins.y, rel.y - 32.0f);
		m_vecRenderMins.z = MIN(m_vecRenderMins.z, rel.z - 32.0f);
		m_vecRenderMaxs.x = MAX(m_vecRenderMaxs.x, rel.x + 32.0f);
		m_vecRenderMaxs.y = MAX(m_vecRenderMaxs.y, rel.y + 32.0f);
		m_vecRenderMaxs.z = MAX(m_vecRenderMaxs.z, rel.z + 32.0f);
	}
}

int C_BeamQuadratic::DrawModel(int flags)
{
	if (!m_bShouldDraw || !m_pWeapon)
		return 0;

	// Recompute live endpoints right before drawing for zero-lag frame interpolation
	Vector startPos, controlPos, endPos;
	if (!m_pWeapon->GetBeamEndpoints(startPos, controlPos, endPos))
		return 0;

	IMaterial* pMat = materials->FindMaterial("sprites/physbeam", TEXTURE_GROUP_CLIENT_EFFECTS);
	if (!pMat)
		return 0;

	CMatRenderContextPtr pRenderContext(materials);
	pRenderContext->Bind(pMat);

	bool bLocked = (m_pWeapon->m_hObject.Get() != NULL);
	Vector color = bLocked ? Vector(0.25f, 0.75f, 1.0f) : Vector(0.15f, 0.45f, 1.0f);
	float width = bLocked ? 6.0f : 3.5f;
	float scrollOffset = gpGlobals->curtime * -3.0f;

	DrawBeamQuadratic(startPos, controlPos, endPos, width, color, scrollOffset);

	return 1;
}

//-----------------------------------------------------------------------------
// C_WeaponPhysGun implementation
//-----------------------------------------------------------------------------
C_WeaponPhysGun::C_WeaponPhysGun()
{
	m_targetPosition.Init();
	m_worldPosition.Init();
	m_vecLocalHitPos.Init();
	m_bActive = 0;
	m_viewModelIndex = 0;
	m_bBeamAdded = false;
}

C_WeaponPhysGun::~C_WeaponPhysGun()
{
	RemoveBeamRenderable();
}

void C_WeaponPhysGun::AddBeamRenderable(void)
{
	if (!m_bBeamAdded)
	{
		ClientLeafSystem()->AddRenderable(&m_beam, RENDER_GROUP_TRANSLUCENT_ENTITY);
		m_bBeamAdded = true;
	}
}

void C_WeaponPhysGun::RemoveBeamRenderable(void)
{
	if (m_bBeamAdded)
	{
		ClientLeafSystem()->RemoveRenderable(m_beam.RenderHandle());
		m_bBeamAdded = false;
	}
}

void C_WeaponPhysGun::UpdateOnRemove(void)
{
	RemoveBeamRenderable();
	BaseClass::UpdateOnRemove();
}

void C_WeaponPhysGun::OnDataChanged(DataUpdateType_t updateType)
{
	BaseClass::OnDataChanged(updateType);

	if (m_bActive)
	{
		AddBeamRenderable();
		m_beam.Update(this);
		SetNextClientThink(CLIENT_THINK_ALWAYS);
	}
	else
	{
		m_beam.Update(this);
		RemoveBeamRenderable();
		SetNextClientThink(CLIENT_THINK_NEVER);
	}
}

void C_WeaponPhysGun::ClientThink(void)
{
	if (!m_bActive)
	{
		RemoveBeamRenderable();
		SetNextClientThink(CLIENT_THINK_NEVER);
		return;
	}

	m_beam.Update(this);
	if (m_bBeamAdded && m_beam.RenderHandle() != INVALID_CLIENT_RENDER_HANDLE)
	{
		ClientLeafSystem()->RenderableChanged(m_beam.RenderHandle());
	}
}

bool C_WeaponPhysGun::GetBeamEndpoints(Vector& startPos, Vector& controlPos, Vector& endPos)
{
	C_BasePlayer* pOwner = ToBasePlayer(GetOwner());
	if (!pOwner)
		return false;

	QAngle muzzleAngles = pOwner->EyeAngles();
	Vector forward;
	AngleVectors(muzzleAngles, &forward);

	bool bGotMuzzle = false;
	if (pOwner->IsLocalPlayer() && pOwner->InFirstPersonView())
	{
		C_BaseViewModel* vm = pOwner->GetViewModel();
		if (vm && vm->GetAttachment(1, startPos, muzzleAngles))
		{
			bGotMuzzle = true;
		}
	}

	if (!bGotMuzzle)
	{
		if (!GetAttachment(1, startPos, muzzleAngles))
		{
			startPos = pOwner->Weapon_ShootPosition();
		}
	}

	C_BaseEntity* pHeld = m_hObject.Get();
	if (pHeld)
	{
		// Exact world-space grab point using client-interpolated entity transform
		pHeld->EntityToWorldSpace(m_vecLocalHitPos, &endPos);
	}
	else
	{
		endPos = m_targetPosition;
	}

	float dist = (endPos - startPos).Length();
	controlPos = startPos + forward * (dist * 0.5f);

	return true;
}
