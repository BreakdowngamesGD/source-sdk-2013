//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Server-side RVB repair wrench & refuel/restock tool (weapon_rvb_repair).
//
//=============================================================================//
#include "cbase.h"
#include "basehlcombatweapon.h"
#include "rvb_base.h"
#include "te_effect_dispatch.h"
#include "in_buttons.h"

#include "tier0/memdbgon.h"

class CWeaponRVBRepair : public CBaseHLCombatWeapon
{
	DECLARE_CLASS( CWeaponRVBRepair, CBaseHLCombatWeapon );
public:
	DECLARE_DATADESC();

	CWeaponRVBRepair();

	virtual void Precache();
	virtual void PrimaryAttack();
	virtual void SecondaryAttack();
	virtual void ItemPostFrame();
};

BEGIN_DATADESC( CWeaponRVBRepair )
END_DATADESC()

LINK_ENTITY_TO_CLASS( weapon_rvb_repair, CWeaponRVBRepair );

CWeaponRVBRepair::CWeaponRVBRepair()
{
}

void CWeaponRVBRepair::Precache()
{
	BaseClass::Precache();
	PrecacheSound( "physics/metal/metal_solid_impact_soft1.wav" );
	PrecacheSound( "ambient/water/water_splash1.wav" );
}

void CWeaponRVBRepair::ItemPostFrame()
{
	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( !pOwner ) return;

	if ( ( pOwner->m_nButtons & IN_ATTACK ) && gpGlobals->curtime >= m_flNextPrimaryAttack )
	{
		PrimaryAttack();
	}
	else if ( ( pOwner->m_nButtons & IN_ATTACK2 ) && gpGlobals->curtime >= m_flNextSecondaryAttack )
	{
		SecondaryAttack();
	}
}

void CWeaponRVBRepair::PrimaryAttack()
{
	m_flNextPrimaryAttack = gpGlobals->curtime + 0.25f;
	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( !pOwner ) return;

	Vector fwd;
	AngleVectors( pOwner->EyeAngles(), &fwd );
	Vector src = pOwner->EyePosition();

	trace_t tr;
	UTIL_TraceLine( src, src + fwd * 120.0f, MASK_SHOT, pOwner, COLLISION_GROUP_NONE, &tr );
	CRVBBase *pVeh = tr.DidHit() ? dynamic_cast<CRVBBase *>( tr.m_pEnt ) : NULL;
	if ( pVeh )
	{
		if ( pVeh->Repair( 25.0f ) )
		{
			CEffectData e;
			e.m_vOrigin = tr.endpos;
			e.m_vNormal = tr.plane.normal;
			e.m_flMagnitude = 1.0f;
			e.m_flScale = 1.0f;
			DispatchEffect( "Sparks", e );
			EmitSound( "physics/metal/metal_solid_impact_soft1.wav" );
		}
	}
}

void CWeaponRVBRepair::SecondaryAttack()
{
	m_flNextSecondaryAttack = gpGlobals->curtime + 0.5f;
	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( !pOwner ) return;

	Vector fwd;
	AngleVectors( pOwner->EyeAngles(), &fwd );
	Vector src = pOwner->EyePosition();

	trace_t tr;
	UTIL_TraceLine( src, src + fwd * 120.0f, MASK_SHOT, pOwner, COLLISION_GROUP_NONE, &tr );
	CRVBBase *pVeh = tr.DidHit() ? dynamic_cast<CRVBBase *>( tr.m_pEnt ) : NULL;
	if ( pVeh )
	{
		if ( pVeh->Refuel( 4.0f ) )
		{
			EmitSound( "ambient/water/water_splash1.wav" );
		}
	}
}
