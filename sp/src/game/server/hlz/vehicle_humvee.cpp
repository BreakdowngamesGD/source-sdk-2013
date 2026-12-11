//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Armed HMMWV (Humvee) Tactical 4x4 (npc_humvee & prop_vehicle_humvee)
//          Model: models/avx/humvee.mdl (-X forward orientation) + 4x animated
//          models/avx/humvee_wheel.mdl props driven by speed & Ackermann steer.
//          Weapon: .50 cal M2HB turret (pose parameters "turret_yaw" /
//          "turret_pitch" [-76..0], attachment "mg_muzzle").
//          Destroyed wreckage uses models/vehicles/humvee_crashed.mdl +
//          detached flying wheels + t72_destroyed_scorch.mdl.
//
//=============================================================================//

#include "cbase.h"
#include "hlz_tank.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

ConVar sk_humvee_health( "sk_humvee_health", "450", FCVAR_CHEAT, "Maximum health of the armed Humvee." );
ConVar sk_humvee_mg_damage( "sk_humvee_mg_damage", "18", FCVAR_CHEAT, "Damage per .50 cal bullet fired by the Humvee turret." );
ConVar sk_humvee_mg_rate( "sk_humvee_mg_rate", "0.095", FCVAR_CHEAT, "Interval in seconds between Humvee .50 cal rounds." );

ConVar sv_humvee_wheel_front_x( "sv_humvee_wheel_front_x", "68.0", FCVAR_GAMEDLL, "Forward offset for Humvee front wheels." );
ConVar sv_humvee_wheel_rear_x( "sv_humvee_wheel_rear_x", "-68.0", FCVAR_GAMEDLL, "Forward offset for Humvee rear wheels." );
ConVar sv_humvee_wheel_half_width( "sv_humvee_wheel_half_width", "44.0", FCVAR_GAMEDLL, "Lateral half-track offset for Humvee wheels." );
ConVar sv_humvee_wheel_z( "sv_humvee_wheel_z", "20.0", FCVAR_GAMEDLL, "Vertical hub height for Humvee wheels." );
ConVar sv_humvee_wheel_yaw_left( "sv_humvee_wheel_yaw_left", "90.0", FCVAR_GAMEDLL, "Yaw alignment offset for left Humvee wheel prop." );
ConVar sv_humvee_wheel_yaw_right( "sv_humvee_wheel_yaw_right", "-90.0", FCVAR_GAMEDLL, "Yaw alignment offset for right Humvee wheel prop." );

static void Humvee_FillWheelLayout( TankWheelLayout_t &layout )
{
	float flFrontX = sv_humvee_wheel_front_x.GetFloat();
	float flRearX = sv_humvee_wheel_rear_x.GetFloat();
	float flHalfW = sv_humvee_wheel_half_width.GetFloat();
	float flZ = sv_humvee_wheel_z.GetFloat();

	layout.pszWheelModel = "models/avx/humvee_wheel.mdl";
	layout.vecOffsets[0] = Vector( flFrontX, -flHalfW, flZ ); // Front-Left
	layout.vecOffsets[1] = Vector( flFrontX,  flHalfW, flZ ); // Front-Right
	layout.vecOffsets[2] = Vector( flRearX,  -flHalfW, flZ ); // Rear-Left
	layout.vecOffsets[3] = Vector( flRearX,   flHalfW, flZ ); // Rear-Right
	layout.flWheelRadius = 20.0f;
	layout.flMaxSteerAngle = 32.0f;
	layout.flYawOffsetLeft = sv_humvee_wheel_yaw_left.GetFloat();
	layout.flYawOffsetRight = sv_humvee_wheel_yaw_right.GetFloat();
}

static void Humvee_FillWreckageConfig( TankWreckageConfig_t &cfg )
{
	cfg.pszChassisModel = "models/vehicles/humvee_crashed.mdl";
	cfg.pszTurretModel = NULL;
	cfg.pszScorchModel = "models/vehicles/t72_destroyed_scorch.mdl";
	cfg.pszWheelModel = "models/avx/humvee_wheel.mdl";
	cfg.flTurretUpOffset = 0.0f;
	cfg.flExplosionDamage = 180.0f;
	cfg.flExplosionRadius = 240.0f;
}

//-----------------------------------------------------------------------------
// Purpose: Player-drivable Humvee (prop_vehicle_humvee)
//-----------------------------------------------------------------------------
class CPropVehicleHumvee : public CTankDriveableBase
{
	DECLARE_CLASS( CPropVehicleHumvee, CTankDriveableBase );
	DECLARE_SERVERCLASS();

public:
	virtual const char			*GetHudLabel( void ) const { return "HMMWV .50 CAL"; }
	virtual TankForwardAxis_t	GetForwardAxis( void ) const { return TANK_AXIS_NEG_X; }
	virtual TankMobilityMode_t	GetMobilityMode( void ) const { return TANK_MOBILITY_WHEELED_4X4; }
	virtual TankPrimaryMode_t	GetPrimaryWeaponMode( void ) const { return TANK_PRI_MG_ONLY; }
	virtual TankSecondaryMode_t	GetSecondaryWeaponMode( void ) const { return TANK_SEC_NONE; }

	virtual const char			*GetDefaultModelName( void ) const { return "models/avx/humvee.mdl"; }
	virtual const char			*GetDefaultVehicleScript( void ) const { return "scripts/vehicles/humvee.txt"; }
	virtual const char			*GetPairedNPCClassname( void ) const { return "npc_humvee"; }
	virtual int					GetMaxArmorHealth( void ) const { return sk_humvee_health.GetInt(); }
	virtual int					GetSuspensionCount( void ) const { return 0; }

	virtual const char			*GetTurretBoneName( void ) const { return "turret_yaw"; }
	virtual const char			*GetCannonYawPoseName( void ) const { return "turret_yaw"; }
	virtual const char			*GetCannonPitchPoseName( void ) const { return "turret_pitch"; }
	virtual const char			*GetCannonAttachmentName( void ) const { return "mg_muzzle"; }
	virtual const char			*GetCoaxAttachmentName( void ) const { return "mg_muzzle"; }
	virtual const char			*GetRoofAttachmentName( void ) const { return "mg_muzzle"; }
	virtual const char			*GetMGYawPoseName( void ) const { return NULL; }
	virtual const char			*GetMGPitchPoseName( void ) const { return NULL; }
	virtual const char			*GetDriverEyeAttachmentName( void ) const { return NULL; }
	virtual float				GetEyeHeightOffset( void ) const { return 118.0f; }

	// In avx/humvee.mdl, "turret_pitch" runs -76 (up) to 0 (level)
	virtual float				GetCannonPitchMin( void ) const { return -76.0f; }
	virtual float				GetCannonPitchMax( void ) const { return 0.0f; }
	virtual float				GetTurretYawSpeed( void ) const { return 120.0f; }
	virtual float				GetTurretPitchSpeed( void ) const { return 75.0f; }
	virtual float				GetPrimaryCooldown( void ) const { return sk_humvee_mg_rate.GetFloat(); }
	virtual float				GetPrimaryDamage( void ) const { return sk_humvee_mg_damage.GetFloat(); }
	virtual bool				TakesSmallArmsDamage( void ) const { return true; }

	virtual float				GetMaxForwardSpeed( void ) const { return 720.0f; }
	virtual float				GetMaxBoostSpeed( void ) const { return 920.0f; }
	virtual float				GetMaxReverseSpeed( void ) const { return 340.0f; }
	virtual float				GetAccelRate( void ) const { return 520.0f; }
	virtual float				GetBoostAccelRate( void ) const { return 720.0f; }
	virtual float				GetStationaryTurnRate( void ) const { return 0.0f; }
	virtual float				GetMovingTurnRate( void ) const { return 85.0f; }
	virtual float				GetWheelBaseFront( void ) const { return fabsf( sv_humvee_wheel_front_x.GetFloat() ); }
	virtual float				GetWheelBaseRear( void ) const { return fabsf( sv_humvee_wheel_rear_x.GetFloat() ); }
	virtual float				GetTrackHalfWidth( void ) const { return sv_humvee_wheel_half_width.GetFloat(); }
	virtual float				GetExitSideOffset( void ) const { return 104.0f; }
	virtual float				GetExitRearOffset( void ) const { return 155.0f; }
	virtual float				GetExitFrontOffset( void ) const { return 165.0f; }
	virtual bool				HasBarrelShadowCollider( void ) const { return false; }

	virtual const char			*GetPrimaryFireSound( void ) const { return "Humvee.FireMG"; }
	virtual const char			*GetSecondaryFireSound( void ) const { return "Humvee.FireMG"; }
	virtual const char			*GetPrimaryReloadSound( void ) const { return NULL; }
	virtual const char			*GetEngineStartSound( void ) const { return "Humvee.EngineStart"; }
	virtual const char			*GetEngineIdleSound( void ) const { return "Humvee.EngineIdle"; }
	virtual const char			*GetEngineMoveSound( void ) const { return "Humvee.EngineMove"; }
	virtual const char			*GetEngineSlowdownSound( void ) const { return "Humvee.EngineSlowdown"; }
	virtual const char			*GetEngineStopSound( void ) const { return "Humvee.EngineStop"; }

	virtual void				GetWreckageConfig( TankWreckageConfig_t &cfg ) const { Humvee_FillWreckageConfig( cfg ); }
	virtual bool				GetWheelLayout( TankWheelLayout_t &layout ) const { Humvee_FillWheelLayout( layout ); return true; }

	virtual void				Precache( void );

protected:
	virtual void				OnAdditionalWeaponsAim( const Vector &vecWorldTarget, float flDesiredYaw, float flDesiredPitch, float flFrameTime );
};

LINK_ENTITY_TO_CLASS( prop_vehicle_humvee, CPropVehicleHumvee );

IMPLEMENT_SERVERCLASS_ST( CPropVehicleHumvee, DT_PropVehicleHumvee )
END_SEND_TABLE();

void CPropVehicleHumvee::Precache( void )
{
	PrecacheModel( "models/vehicles/humvee_prop.mdl" );
	BaseClass::Precache();
}

void CPropVehicleHumvee::OnAdditionalWeaponsAim( const Vector &vecWorldTarget, float flDesiredYaw, float flDesiredPitch, float flFrameTime )
{
	// Flip positive world elevation pitch into the Humvee QC's [-76..0] turret_pitch range
	float flInvertedTarget = clamp( -flDesiredPitch, -76.0f, 0.0f );
	m_flMGPitch = Approach( flInvertedTarget, m_flMGPitch, GetTurretPitchSpeed() * flFrameTime );
	if ( m_nPoseCannonPitch >= 0 )
	{
		SetPoseParameter( m_nPoseCannonPitch, m_flMGPitch );
	}
}

//-----------------------------------------------------------------------------
// Purpose: AI Armed Humvee (npc_humvee)
//-----------------------------------------------------------------------------
class CNPC_Humvee : public CNPC_TankBase
{
	DECLARE_CLASS( CNPC_Humvee, CNPC_TankBase );
	DECLARE_SERVERCLASS();

public:
	virtual TankForwardAxis_t	GetForwardAxis( void ) const { return TANK_AXIS_NEG_X; }
	virtual TankMobilityMode_t	GetMobilityMode( void ) const { return TANK_MOBILITY_WHEELED_4X4; }
	virtual TankPrimaryMode_t	GetPrimaryWeaponMode( void ) const { return TANK_PRI_MG_ONLY; }
	virtual TankSecondaryMode_t	GetSecondaryWeaponMode( void ) const { return TANK_SEC_NONE; }

	virtual const char			*GetDefaultModelName( void ) const { return "models/avx/humvee.mdl"; }
	virtual const char			*GetDefaultVehicleScript( void ) const { return "scripts/vehicles/humvee.txt"; }
	virtual const char			*GetPairedVehicleClassname( void ) const { return "prop_vehicle_humvee"; }
	virtual int					GetMaxArmorHealth( void ) const { return sk_humvee_health.GetInt(); }
	virtual int					GetSuspensionCount( void ) const { return 0; }
	virtual Vector				GetHullMinsSize( void ) const { return Vector( -52.0f, -52.0f, 0.0f ); }
	virtual Vector				GetHullMaxsSize( void ) const { return Vector( 52.0f, 52.0f, 96.0f ); }

	virtual const char			*GetTurretBoneName( void ) const { return "turret_yaw"; }
	virtual const char			*GetCannonYawPoseName( void ) const { return "turret_yaw"; }
	virtual const char			*GetCannonPitchPoseName( void ) const { return "turret_pitch"; }
	virtual const char			*GetCannonAttachmentName( void ) const { return "mg_muzzle"; }
	virtual const char			*GetCoaxAttachmentName( void ) const { return "mg_muzzle"; }
	virtual const char			*GetRoofAttachmentName( void ) const { return "mg_muzzle"; }
	virtual const char			*GetMGYawPoseName( void ) const { return NULL; }
	virtual const char			*GetMGPitchPoseName( void ) const { return NULL; }

	virtual float				GetCannonPitchMin( void ) const { return -76.0f; }
	virtual float				GetCannonPitchMax( void ) const { return 0.0f; }
	virtual float				GetTurretYawSpeed( void ) const { return 120.0f; }
	virtual float				GetTurretPitchSpeed( void ) const { return 75.0f; }
	virtual float				GetPrimaryMinRange( void ) const { return 64.0f; }
	virtual float				GetPrimaryMaxRange( void ) const { return 3600.0f; }
	virtual float				GetPrimaryCooldown( void ) const { return sk_humvee_mg_rate.GetFloat(); }
	virtual float				GetPrimaryDamage( void ) const { return sk_humvee_mg_damage.GetFloat(); }
	virtual bool				TakesSmallArmsDamage( void ) const { return true; }

	virtual float				GetAIMaxSpeed( void ) const { return 340.0f; }
	virtual float				GetAIReverseSpeed( void ) const { return 165.0f; }
	virtual float				GetAIStationaryYawSpeed( void ) const { return 0.0f; }
	virtual float				GetAIMovingYawSpeed( void ) const { return 75.0f; }
	virtual float				GetSlopeFrontDist( void ) const { return fabsf( sv_humvee_wheel_front_x.GetFloat() ); }
	virtual float				GetSlopeRearDist( void ) const { return fabsf( sv_humvee_wheel_rear_x.GetFloat() ); }
	virtual float				GetSlopeSideDist( void ) const { return sv_humvee_wheel_half_width.GetFloat(); }
	virtual float				GetTrackHalfWidth( void ) const { return sv_humvee_wheel_half_width.GetFloat(); }
	virtual float				GetEyeHeightOffset( void ) const { return 74.0f; }
	virtual bool				HasBarrelShadowCollider( void ) const { return false; }

	virtual const char			*GetPrimaryFireSound( void ) const { return "Humvee.FireMG"; }
	virtual const char			*GetSecondaryFireSound( void ) const { return "Humvee.FireMG"; }
	virtual const char			*GetEngineIdleSound( void ) const { return "Humvee.EngineIdle"; }

	virtual void				GetWreckageConfig( TankWreckageConfig_t &cfg ) const { Humvee_FillWreckageConfig( cfg ); }
	virtual bool				GetWheelLayout( TankWheelLayout_t &layout ) const { Humvee_FillWheelLayout( layout ); return true; }

	virtual void				Precache( void );

protected:
	virtual void				OnAdditionalWeaponsAim( const Vector &vecWorldTarget, float flDesiredYaw, float flDesiredPitch, float flInterval );
};

LINK_ENTITY_TO_CLASS( npc_humvee, CNPC_Humvee );

IMPLEMENT_SERVERCLASS_ST( CNPC_Humvee, DT_NPC_Humvee )
END_SEND_TABLE();

void CNPC_Humvee::Precache( void )
{
	PrecacheModel( "models/vehicles/humvee_prop.mdl" );
	BaseClass::Precache();
}

void CNPC_Humvee::OnAdditionalWeaponsAim( const Vector &vecWorldTarget, float flDesiredYaw, float flDesiredPitch, float flInterval )
{
	float flInvertedTarget = clamp( -flDesiredPitch, -76.0f, 0.0f );
	m_flMGPitch = Approach( flInvertedTarget, m_flMGPitch, GetTurretPitchSpeed() * flInterval );
	if ( m_nPoseCannonPitch >= 0 )
	{
		SetPoseParameter( m_nPoseCannonPitch, m_flMGPitch );
	}
}
