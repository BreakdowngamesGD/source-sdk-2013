//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: M1A1 Abrams Main Battle Tank (npc_m1a1 & prop_vehicle_m1a1)
//          Model: models/avx/m1a1.mdl (-X forward orientation, 7-wheel
//          torsion-bar suspension, 120mm cannon + coax + M2 .50 cal + M240).
//          Destroyed wreckage uses models/vehicles/m1a1abrams_chasis.mdl +
//          popped m1a1abrams_turret.mdl + t72_destroyed_scorch.mdl.
//
//=============================================================================//

#include "cbase.h"
#include "hlz_tank.h"
#include "ammodef.h"
#include "soundent.h"
#include "effect_dispatch_data.h"
#include "te_effect_dispatch.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

ConVar sk_m1a1_health( "sk_m1a1_health", "1800", FCVAR_CHEAT, "Maximum health of the M1A1 Abrams Main Battle Tank." );
ConVar sk_m1a1_cannon_reload( "sk_m1a1_cannon_reload", "3.2", FCVAR_CHEAT, "Reload time in seconds for the M1A1 120mm smoothbore cannon." );
ConVar sk_m1a1_cannon_damage( "sk_m1a1_cannon_damage", "380", FCVAR_CHEAT, "Damage of the M1A1 120mm cannon shell." );

//-----------------------------------------------------------------------------
// Purpose: Shared M1A1 multi-MG & wreckage configuration helpers
//-----------------------------------------------------------------------------
static void M1A1_FillWreckageConfig( TankWreckageConfig_t &cfg )
{
	cfg.pszChassisModel = "models/vehicles/m1a1abrams_chasis.mdl";
	cfg.pszTurretModel = "models/vehicles/m1a1abrams_turret.mdl";
	cfg.pszScorchModel = "models/vehicles/t72_destroyed_scorch.mdl";
	cfg.pszWheelModel = NULL;
	cfg.flTurretUpOffset = 74.0f;
	cfg.flExplosionDamage = 320.0f;
	cfg.flExplosionRadius = 340.0f;
}

static void M1A1_FireAuxMGs(
	CBaseAnimating *pTank,
	CBaseEntity *pAttacker,
	int nRoofM2Attach,
	int nLoaderM240Attach,
	int nAmmoType,
	float flM2Damage,
	float flM240Damage )
{
	if ( !pTank || nAmmoType < 0 )
		return;

	int attachments[2] = { nRoofM2Attach, nLoaderM240Attach };
	float damages[2] = { flM2Damage, flM240Damage };

	for ( int i = 0; i < 2; i++ )
	{
		if ( attachments[i] <= 0 )
			continue;

		Vector vecPos;
		Vector vecDir;
		pTank->GetAttachment( attachments[i], vecPos, &vecDir );

		FireBulletsInfo_t info( 1, vecPos + vecDir * 10.0f, vecDir, VECTOR_CONE_3DEGREES, MAX_TRACE_LENGTH, nAmmoType );
		info.m_flDamage = damages[i];
		info.m_iTracerFreq = 2;
		info.m_pAttacker = pAttacker ? pAttacker : pTank;
		info.m_pAdditionalIgnoreEnt = pTank;
		pTank->FireBullets( info );

		CEffectData data;
		data.m_nEntIndex = pTank->entindex();
		data.m_nAttachmentIndex = attachments[i];
		data.m_flScale = ( i == 0 ) ? 0.9f : 0.6f;
		DispatchEffect( "ChopperMuzzleFlash", data );
	}
}

//-----------------------------------------------------------------------------
// Purpose: Player-drivable M1A1 Abrams (prop_vehicle_m1a1)
//-----------------------------------------------------------------------------
class CPropVehicleM1A1 : public CTankDriveableBase
{
	DECLARE_CLASS( CPropVehicleM1A1, CTankDriveableBase );
	DECLARE_SERVERCLASS();
	DECLARE_DATADESC();

public:
	CPropVehicleM1A1();

	virtual const char			*GetHudLabel( void ) const { return "M1A1 ABRAMS"; }
	virtual TankForwardAxis_t	GetForwardAxis( void ) const { return TANK_AXIS_NEG_X; }
	virtual TankMobilityMode_t	GetMobilityMode( void ) const { return TANK_MOBILITY_TRACKED; }
	virtual TankPrimaryMode_t	GetPrimaryWeaponMode( void ) const { return TANK_PRI_CANNON; }
	virtual TankSecondaryMode_t	GetSecondaryWeaponMode( void ) const { return TANK_SEC_MG; }

	virtual const char			*GetDefaultModelName( void ) const { return "models/avx/m1a1.mdl"; }
	virtual const char			*GetDefaultVehicleScript( void ) const { return "scripts/vehicles/m1a1.txt"; }
	virtual const char			*GetPairedNPCClassname( void ) const { return "npc_m1a1"; }
	virtual int					GetMaxArmorHealth( void ) const { return sk_m1a1_health.GetInt(); }
	virtual int					GetSuspensionCount( void ) const { return 7; }

	virtual const char			*GetTurretBoneName( void ) const { return "turret_yaw"; }
	virtual const char			*GetCannonYawPoseName( void ) const { return "cannon_aim_yaw"; }
	virtual const char			*GetCannonPitchPoseName( void ) const { return "cannon_aim_pitch"; }
	virtual const char			*GetCannonAttachmentName( void ) const { return "muzzle_cannon"; }
	virtual const char			*GetCoaxAttachmentName( void ) const { return "muzzle_coax"; }
	virtual const char			*GetRoofAttachmentName( void ) const { return "muzzle_m2"; }
	virtual const char			*GetMGYawPoseName( void ) const { return "m2_aim_yaw"; }
	virtual const char			*GetMGPitchPoseName( void ) const { return "m2_aim_pitch"; }
	virtual const char			*GetDriverEyeAttachmentName( void ) const { return "gunner_view"; }
	virtual const char			*GetSecondaryEyeAttachmentName( void ) const { return "m2_view"; }
	virtual float				GetEyeHeightOffset( void ) const { return 126.0f; }

	virtual float				GetCannonPitchMin( void ) const { return -15.0f; }
	virtual float				GetCannonPitchMax( void ) const { return 20.0f; }
	virtual float				GetMGPitchMin( void ) const { return -25.0f; }
	virtual float				GetMGPitchMax( void ) const { return 90.0f; }
	virtual float				GetTurretYawSpeed( void ) const { return 62.0f; }
	virtual float				GetTurretPitchSpeed( void ) const { return 34.0f; }
	virtual float				GetPrimaryCooldown( void ) const { return sk_m1a1_cannon_reload.GetFloat(); }
	virtual float				GetPrimaryDamage( void ) const { return sk_m1a1_cannon_damage.GetFloat(); }
	virtual float				GetPrimarySplashRadius( void ) const { return 270.0f; }
	virtual float				GetPrimaryProjectileSpeed( void ) const { return 3500.0f; }
	virtual float				GetSecondaryCooldown( void ) const { return 0.08f; }

	virtual float				GetMaxForwardSpeed( void ) const { return 460.0f; }
	virtual float				GetMaxBoostSpeed( void ) const { return 610.0f; }
	virtual float				GetMaxReverseSpeed( void ) const { return 230.0f; }
	virtual float				GetWheelBaseFront( void ) const { return 105.0f; }
	virtual float				GetWheelBaseRear( void ) const { return 96.0f; }
	virtual float				GetTrackHalfWidth( void ) const { return 62.0f; }
	virtual float				GetDefaultSuspensionMin( void ) const { return 0.0f; }
	virtual float				GetDefaultSuspensionMax( void ) const { return 25.0f; }

	virtual const char			*GetPrimaryFireSound( void ) const { return "M1A1.FireCannon"; }
	virtual const char			*GetSecondaryFireSound( void ) const { return "M1A1.FireMG"; }
	virtual const char			*GetPrimaryReloadSound( void ) const { return "M1A1.CannonReloaded"; }
	virtual const char			*GetPrimaryImpactSound( void ) const { return "T72.CannonImpact"; }
	virtual const char			*GetEngineStartSound( void ) const { return "M1A1.EngineStart"; }
	virtual const char			*GetEngineIdleSound( void ) const { return "M1A1.EngineIdle"; }
	virtual const char			*GetEngineMoveSound( void ) const { return "M1A1.EngineMove"; }
	virtual const char			*GetEngineSlowdownSound( void ) const { return "M1A1.EngineSlowdown"; }
	virtual const char			*GetEngineStopSound( void ) const { return "M1A1.EngineStop"; }

	virtual void				GetWreckageConfig( TankWreckageConfig_t &cfg ) const { M1A1_FillWreckageConfig( cfg ); }

protected:
	virtual void				InitAttachmentsAndPoseParams( void );
	virtual void				OnAdditionalWeaponsAim( const Vector &vecWorldTarget, float flDesiredYaw, float flDesiredPitch, float flFrameTime );
	virtual void				FireExtraMGs( CBaseEntity *pAttacker );

private:
	int		m_nM240Attachment;
	int		m_nPoseM240Pivot;
	int		m_nPoseM240Yaw;
	int		m_nPoseM240Pitch;
	float	m_flM2RelYaw;
	float	m_flM240Yaw;
	float	m_flM240Pitch;
};

LINK_ENTITY_TO_CLASS( prop_vehicle_m1a1, CPropVehicleM1A1 );

IMPLEMENT_SERVERCLASS_ST( CPropVehicleM1A1, DT_PropVehicleM1A1 )
END_SEND_TABLE();

BEGIN_DATADESC( CPropVehicleM1A1 )
	DEFINE_FIELD( m_nM240Attachment, FIELD_INTEGER ),
	DEFINE_FIELD( m_nPoseM240Pivot, FIELD_INTEGER ),
	DEFINE_FIELD( m_nPoseM240Yaw, FIELD_INTEGER ),
	DEFINE_FIELD( m_nPoseM240Pitch, FIELD_INTEGER ),
	DEFINE_FIELD( m_flM2RelYaw, FIELD_FLOAT ),
	DEFINE_FIELD( m_flM240Yaw, FIELD_FLOAT ),
	DEFINE_FIELD( m_flM240Pitch, FIELD_FLOAT ),
END_DATADESC()

CPropVehicleM1A1::CPropVehicleM1A1()
{
	m_nM240Attachment = -1;
	m_nPoseM240Pivot = -1;
	m_nPoseM240Yaw = -1;
	m_nPoseM240Pitch = -1;
	m_flM2RelYaw = 0.0f;
	m_flM240Yaw = 0.0f;
	m_flM240Pitch = 0.0f;
}

void CPropVehicleM1A1::InitAttachmentsAndPoseParams( void )
{
	BaseClass::InitAttachmentsAndPoseParams();
	m_nM240Attachment = LookupAttachment( "muzzle_m240" );
	m_nPoseM240Pivot = LookupPoseParameter( "m240_aim_pivot" );
	m_nPoseM240Yaw = LookupPoseParameter( "m240_aim_yaw" );
	m_nPoseM240Pitch = LookupPoseParameter( "m240_aim_pitch" );
}

void CPropVehicleM1A1::OnAdditionalWeaponsAim( const Vector &vecWorldTarget, float flDesiredYaw, float flDesiredPitch, float flFrameTime )
{
	// m2_yaw & m240_pivot are children of turret_yaw, so convert desired hull-relative yaw into turret-relative yaw
	float flRelYaw = AngleNormalize( flDesiredYaw - GetTurretYaw() );
	m_flM2RelYaw = UTIL_ApproachAngle( flRelYaw, m_flM2RelYaw, 150.0f * flFrameTime );
	if ( m_flM2RelYaw > 180.0f )
		m_flM2RelYaw -= 360.0f;
	else if ( m_flM2RelYaw < -180.0f )
		m_flM2RelYaw += 360.0f;

	if ( m_nPoseMGYaw >= 0 )
	{
		SetPoseParameter( m_nPoseMGYaw, m_flM2RelYaw );
	}

	m_flM240Yaw = m_flM2RelYaw;
	m_flM240Pitch = Approach( clamp( flDesiredPitch, -34.0f, 70.0f ), m_flM240Pitch, 110.0f * flFrameTime );

	if ( m_nPoseM240Pivot >= 0 )
		SetPoseParameter( m_nPoseM240Pivot, 0.0f );
	if ( m_nPoseM240Yaw >= 0 )
		SetPoseParameter( m_nPoseM240Yaw, m_flM240Yaw );
	if ( m_nPoseM240Pitch >= 0 )
		SetPoseParameter( m_nPoseM240Pitch, m_flM240Pitch );
}

void CPropVehicleM1A1::FireExtraMGs( CBaseEntity *pAttacker )
{
	if ( m_nAmmoTypeMG < 0 )
	{
		m_nAmmoTypeMG = GetAmmoDef()->Index( "AR2" );
	}
	M1A1_FireAuxMGs( this, pAttacker, m_nRoofMuzzleAttachment, m_nM240Attachment, m_nAmmoTypeMG, 14.0f, 9.0f );
}

//-----------------------------------------------------------------------------
// Purpose: AI M1A1 Abrams Main Battle Tank (npc_m1a1)
//-----------------------------------------------------------------------------
class CNPC_M1A1 : public CNPC_TankBase
{
	DECLARE_CLASS( CNPC_M1A1, CNPC_TankBase );
	DECLARE_SERVERCLASS();
	DECLARE_DATADESC();

public:
	CNPC_M1A1();

	virtual TankForwardAxis_t	GetForwardAxis( void ) const { return TANK_AXIS_NEG_X; }
	virtual TankMobilityMode_t	GetMobilityMode( void ) const { return TANK_MOBILITY_TRACKED; }
	virtual TankPrimaryMode_t	GetPrimaryWeaponMode( void ) const { return TANK_PRI_CANNON; }
	virtual TankSecondaryMode_t	GetSecondaryWeaponMode( void ) const { return TANK_SEC_MG; }

	virtual const char			*GetDefaultModelName( void ) const { return "models/avx/m1a1.mdl"; }
	virtual const char			*GetDefaultVehicleScript( void ) const { return "scripts/vehicles/m1a1.txt"; }
	virtual const char			*GetPairedVehicleClassname( void ) const { return "prop_vehicle_m1a1"; }
	virtual int					GetMaxArmorHealth( void ) const { return sk_m1a1_health.GetInt(); }
	virtual int					GetSuspensionCount( void ) const { return 7; }
	virtual Vector				GetHullMinsSize( void ) const { return Vector( -76.0f, -76.0f, 0.0f ); }
	virtual Vector				GetHullMaxsSize( void ) const { return Vector( 76.0f, 76.0f, 134.0f ); }

	virtual const char			*GetTurretBoneName( void ) const { return "turret_yaw"; }
	virtual const char			*GetCannonYawPoseName( void ) const { return "cannon_aim_yaw"; }
	virtual const char			*GetCannonPitchPoseName( void ) const { return "cannon_aim_pitch"; }
	virtual const char			*GetCannonAttachmentName( void ) const { return "muzzle_cannon"; }
	virtual const char			*GetCoaxAttachmentName( void ) const { return "muzzle_coax"; }
	virtual const char			*GetRoofAttachmentName( void ) const { return "muzzle_m2"; }
	virtual const char			*GetMGYawPoseName( void ) const { return "m2_aim_yaw"; }
	virtual const char			*GetMGPitchPoseName( void ) const { return "m2_aim_pitch"; }

	virtual float				GetCannonPitchMin( void ) const { return -15.0f; }
	virtual float				GetCannonPitchMax( void ) const { return 20.0f; }
	virtual float				GetMGPitchMin( void ) const { return -25.0f; }
	virtual float				GetMGPitchMax( void ) const { return 90.0f; }
	virtual float				GetTurretYawSpeed( void ) const { return 62.0f; }
	virtual float				GetTurretPitchSpeed( void ) const { return 34.0f; }
	virtual float				GetPrimaryCooldown( void ) const { return sk_m1a1_cannon_reload.GetFloat(); }
	virtual float				GetPrimaryDamage( void ) const { return sk_m1a1_cannon_damage.GetFloat(); }
	virtual float				GetPrimarySplashRadius( void ) const { return 270.0f; }
	virtual float				GetPrimaryProjectileSpeed( void ) const { return 3500.0f; }
	virtual float				GetSecondaryCooldown( void ) const { return 0.08f; }

	virtual float				GetAIMaxSpeed( void ) const { return 215.0f; }
	virtual float				GetAIReverseSpeed( void ) const { return 120.0f; }
	virtual float				GetSlopeFrontDist( void ) const { return 105.0f; }
	virtual float				GetSlopeRearDist( void ) const { return 96.0f; }
	virtual float				GetSlopeSideDist( void ) const { return 58.0f; }
	virtual float				GetTrackHalfWidth( void ) const { return 62.0f; }
	virtual float				GetDefaultSuspensionMin( void ) const { return 0.0f; }
	virtual float				GetDefaultSuspensionMax( void ) const { return 25.0f; }

	virtual const char			*GetPrimaryFireSound( void ) const { return "M1A1.FireCannon"; }
	virtual const char			*GetSecondaryFireSound( void ) const { return "M1A1.FireMG"; }
	virtual const char			*GetPrimaryImpactSound( void ) const { return "T72.CannonImpact"; }
	virtual const char			*GetEngineIdleSound( void ) const { return "M1A1.EngineIdle"; }

	virtual void				GetWreckageConfig( TankWreckageConfig_t &cfg ) const { M1A1_FillWreckageConfig( cfg ); }

protected:
	virtual void				InitAttachmentsAndPoseParams( void );
	virtual void				OnAdditionalWeaponsAim( const Vector &vecWorldTarget, float flDesiredYaw, float flDesiredPitch, float flInterval );
	virtual void				FireExtraMGs( void );

private:
	int		m_nM240Attachment;
	int		m_nPoseM240Pivot;
	int		m_nPoseM240Yaw;
	int		m_nPoseM240Pitch;
	float	m_flM2RelYaw;
	float	m_flM240Yaw;
	float	m_flM240Pitch;
};

LINK_ENTITY_TO_CLASS( npc_m1a1, CNPC_M1A1 );

IMPLEMENT_SERVERCLASS_ST( CNPC_M1A1, DT_NPC_M1A1 )
END_SEND_TABLE();

BEGIN_DATADESC( CNPC_M1A1 )
	DEFINE_FIELD( m_nM240Attachment, FIELD_INTEGER ),
	DEFINE_FIELD( m_nPoseM240Pivot, FIELD_INTEGER ),
	DEFINE_FIELD( m_nPoseM240Yaw, FIELD_INTEGER ),
	DEFINE_FIELD( m_nPoseM240Pitch, FIELD_INTEGER ),
	DEFINE_FIELD( m_flM2RelYaw, FIELD_FLOAT ),
	DEFINE_FIELD( m_flM240Yaw, FIELD_FLOAT ),
	DEFINE_FIELD( m_flM240Pitch, FIELD_FLOAT ),
END_DATADESC()

CNPC_M1A1::CNPC_M1A1()
{
	m_nM240Attachment = -1;
	m_nPoseM240Pivot = -1;
	m_nPoseM240Yaw = -1;
	m_nPoseM240Pitch = -1;
	m_flM2RelYaw = 0.0f;
	m_flM240Yaw = 0.0f;
	m_flM240Pitch = 0.0f;
}

void CNPC_M1A1::InitAttachmentsAndPoseParams( void )
{
	BaseClass::InitAttachmentsAndPoseParams();
	m_nM240Attachment = LookupAttachment( "muzzle_m240" );
	m_nPoseM240Pivot = LookupPoseParameter( "m240_aim_pivot" );
	m_nPoseM240Yaw = LookupPoseParameter( "m240_aim_yaw" );
	m_nPoseM240Pitch = LookupPoseParameter( "m240_aim_pitch" );
}

void CNPC_M1A1::OnAdditionalWeaponsAim( const Vector &vecWorldTarget, float flDesiredYaw, float flDesiredPitch, float flInterval )
{
	float flRelYaw = AngleNormalize( flDesiredYaw - GetTurretYaw() );
	m_flM2RelYaw = UTIL_ApproachAngle( flRelYaw, m_flM2RelYaw, 150.0f * flInterval );
	if ( m_flM2RelYaw > 180.0f )
		m_flM2RelYaw -= 360.0f;
	else if ( m_flM2RelYaw < -180.0f )
		m_flM2RelYaw += 360.0f;

	if ( m_nPoseMGYaw >= 0 )
	{
		SetPoseParameter( m_nPoseMGYaw, m_flM2RelYaw );
	}

	m_flM240Yaw = m_flM2RelYaw;
	m_flM240Pitch = Approach( clamp( flDesiredPitch, -34.0f, 70.0f ), m_flM240Pitch, 110.0f * flInterval );

	if ( m_nPoseM240Pivot >= 0 )
		SetPoseParameter( m_nPoseM240Pivot, 0.0f );
	if ( m_nPoseM240Yaw >= 0 )
		SetPoseParameter( m_nPoseM240Yaw, m_flM240Yaw );
	if ( m_nPoseM240Pitch >= 0 )
		SetPoseParameter( m_nPoseM240Pitch, m_flM240Pitch );
}

void CNPC_M1A1::FireExtraMGs( void )
{
	if ( m_nAmmoTypeMG < 0 )
	{
		m_nAmmoTypeMG = GetAmmoDef()->Index( "AR2" );
	}
	M1A1_FireAuxMGs( this, this, m_nRoofMuzzleAttachment, m_nM240Attachment, m_nAmmoTypeMG, 14.0f, 9.0f );
}
