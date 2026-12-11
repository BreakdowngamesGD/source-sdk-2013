//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: BMP-2 Infantry Fighting Vehicle (npc_bmp2 & prop_vehicle_bmp2)
//          Model: models/avx/bmp2.mdl (+X forward orientation, 6-wheel
//          suspension, 30mm 2A42 rapid autocannon + 9M113 Konkurs ATGM).
//          Destroyed wreckage uses models/vehicles/bmp2_body.mdl + popped
//          bmp2_turret.mdl + t72_destroyed_scorch.mdl.
//
//=============================================================================//

#include "cbase.h"
#include "hlz_tank.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

ConVar sk_bmp2_health( "sk_bmp2_health", "950", FCVAR_CHEAT, "Maximum health of the BMP-2 IFV." );
ConVar sk_bmp2_autocannon_rate( "sk_bmp2_autocannon_rate", "0.13", FCVAR_CHEAT, "Seconds between 30mm autocannon rounds on the BMP-2." );
ConVar sk_bmp2_autocannon_damage( "sk_bmp2_autocannon_damage", "55", FCVAR_CHEAT, "Damage of each BMP-2 30mm HE autocannon round." );
ConVar sk_bmp2_atgm_reload( "sk_bmp2_atgm_reload", "6.0", FCVAR_CHEAT, "Reload time in seconds for the BMP-2 guided ATGM." );
ConVar sk_bmp2_atgm_damage( "sk_bmp2_atgm_damage", "340", FCVAR_CHEAT, "Damage of the BMP-2 guided ATGM." );

static void BMP2_FillWreckageConfig( TankWreckageConfig_t &cfg )
{
	cfg.pszChassisModel = "models/vehicles/bmp2_body.mdl";
	cfg.pszTurretModel = "models/vehicles/bmp2_turret.mdl";
	cfg.pszScorchModel = "models/vehicles/t72_destroyed_scorch.mdl";
	cfg.pszWheelModel = NULL;
	cfg.flTurretUpOffset = 64.0f;
	cfg.flExplosionDamage = 260.0f;
	cfg.flExplosionRadius = 290.0f;
}

//-----------------------------------------------------------------------------
// Purpose: Player-drivable BMP-2 IFV (prop_vehicle_bmp2)
//-----------------------------------------------------------------------------
class CPropVehicleBMP2 : public CTankDriveableBase
{
	DECLARE_CLASS( CPropVehicleBMP2, CTankDriveableBase );
	DECLARE_SERVERCLASS();

public:
	virtual const char			*GetHudLabel( void ) const { return "BMP-2"; }
	virtual TankForwardAxis_t	GetForwardAxis( void ) const { return TANK_AXIS_POS_X; }
	virtual TankMobilityMode_t	GetMobilityMode( void ) const { return TANK_MOBILITY_TRACKED; }
	virtual TankPrimaryMode_t	GetPrimaryWeaponMode( void ) const { return TANK_PRI_AUTOCANNON; }
	virtual TankSecondaryMode_t	GetSecondaryWeaponMode( void ) const { return TANK_SEC_ATGM; }

	virtual const char			*GetDefaultModelName( void ) const { return "models/avx/bmp2.mdl"; }
	virtual const char			*GetDefaultVehicleScript( void ) const { return "scripts/vehicles/bmp2.txt"; }
	virtual const char			*GetPairedNPCClassname( void ) const { return "npc_bmp2"; }
	virtual int					GetMaxArmorHealth( void ) const { return sk_bmp2_health.GetInt(); }
	virtual int					GetSuspensionCount( void ) const { return 6; }

	virtual const char			*GetTurretBoneName( void ) const { return "turret_yaw"; }
	virtual const char			*GetCannonYawPoseName( void ) const { return "cannon_aim_yaw"; }
	virtual const char			*GetCannonPitchPoseName( void ) const { return "cannon_aim_pitch"; }
	virtual const char			*GetCannonAttachmentName( void ) const { return "muzzle_cannon"; }
	virtual const char			*GetCoaxAttachmentName( void ) const { return NULL; }
	virtual const char			*GetRoofAttachmentName( void ) const { return NULL; }
	virtual const char			*GetSecondaryMissileAttachmentName( void ) const { return "muzzle_missile"; }
	virtual const char			*GetMGYawPoseName( void ) const { return NULL; }
	virtual const char			*GetMGPitchPoseName( void ) const { return NULL; }
	virtual const char			*GetDriverEyeAttachmentName( void ) const { return NULL; }
	virtual float				GetEyeHeightOffset( void ) const { return 114.0f; }

	virtual float				GetCannonPitchMin( void ) const { return -5.0f; }
	virtual float				GetCannonPitchMax( void ) const { return 75.0f; }
	virtual float				GetTurretYawSpeed( void ) const { return 85.0f; }
	virtual float				GetTurretPitchSpeed( void ) const { return 55.0f; }
	virtual float				GetPrimaryCooldown( void ) const { return sk_bmp2_autocannon_rate.GetFloat(); }
	virtual float				GetPrimaryDamage( void ) const { return sk_bmp2_autocannon_damage.GetFloat(); }
	virtual float				GetPrimarySplashRadius( void ) const { return 110.0f; }
	virtual float				GetPrimaryProjectileSpeed( void ) const { return 4200.0f; }
	virtual float				GetPrimaryProjectileGravity( void ) const { return 0.04f; }
	virtual float				GetSecondaryCooldown( void ) const { return sk_bmp2_atgm_reload.GetFloat(); }
	virtual float				GetSecondaryDamage( void ) const { return sk_bmp2_atgm_damage.GetFloat(); }
	virtual float				GetSecondarySplashRadius( void ) const { return 240.0f; }
	virtual float				GetSecondaryMissileSpeed( void ) const { return 1850.0f; }

	virtual float				GetMaxForwardSpeed( void ) const { return 480.0f; }
	virtual float				GetMaxBoostSpeed( void ) const { return 620.0f; }
	virtual float				GetMaxReverseSpeed( void ) const { return 250.0f; }
	virtual float				GetAccelRate( void ) const { return 380.0f; }
	virtual float				GetBoostAccelRate( void ) const { return 540.0f; }
	virtual float				GetStationaryTurnRate( void ) const { return 36.0f; }
	virtual float				GetMovingTurnRate( void ) const { return 26.0f; }
	virtual float				GetWheelBaseFront( void ) const { return 84.0f; }
	virtual float				GetWheelBaseRear( void ) const { return 74.0f; }
	virtual float				GetTrackHalfWidth( void ) const { return 48.0f; }
	virtual float				GetDefaultSuspensionMin( void ) const { return 0.0f; }
	virtual float				GetDefaultSuspensionMax( void ) const { return 25.0f; }

	virtual const char			*GetPrimaryFireSound( void ) const { return "BMP2.FireAutocannon"; }
	virtual const char			*GetSecondaryFireSound( void ) const { return "BMP2.FireATGM"; }
	virtual const char			*GetPrimaryReloadSound( void ) const { return NULL; }
	virtual const char			*GetPrimaryImpactSound( void ) const { return "T72.CannonImpact"; }
	virtual const char			*GetEngineStartSound( void ) const { return "BMP2.EngineStart"; }
	virtual const char			*GetEngineIdleSound( void ) const { return "BMP2.EngineIdle"; }
	virtual const char			*GetEngineMoveSound( void ) const { return "BMP2.EngineMove"; }
	virtual const char			*GetEngineSlowdownSound( void ) const { return "BMP2.EngineSlowdown"; }
	virtual const char			*GetEngineStopSound( void ) const { return "BMP2.EngineStop"; }

	virtual void				GetWreckageConfig( TankWreckageConfig_t &cfg ) const { BMP2_FillWreckageConfig( cfg ); }
};

LINK_ENTITY_TO_CLASS( prop_vehicle_bmp2, CPropVehicleBMP2 );

IMPLEMENT_SERVERCLASS_ST( CPropVehicleBMP2, DT_PropVehicleBMP2 )
END_SEND_TABLE();

//-----------------------------------------------------------------------------
// Purpose: AI BMP-2 Infantry Fighting Vehicle (npc_bmp2)
//-----------------------------------------------------------------------------
class CNPC_BMP2 : public CNPC_TankBase
{
	DECLARE_CLASS( CNPC_BMP2, CNPC_TankBase );
	DECLARE_SERVERCLASS();

public:
	virtual TankForwardAxis_t	GetForwardAxis( void ) const { return TANK_AXIS_POS_X; }
	virtual TankMobilityMode_t	GetMobilityMode( void ) const { return TANK_MOBILITY_TRACKED; }
	virtual TankPrimaryMode_t	GetPrimaryWeaponMode( void ) const { return TANK_PRI_AUTOCANNON; }
	virtual TankSecondaryMode_t	GetSecondaryWeaponMode( void ) const { return TANK_SEC_ATGM; }

	virtual const char			*GetDefaultModelName( void ) const { return "models/avx/bmp2.mdl"; }
	virtual const char			*GetDefaultVehicleScript( void ) const { return "scripts/vehicles/bmp2.txt"; }
	virtual const char			*GetPairedVehicleClassname( void ) const { return "prop_vehicle_bmp2"; }
	virtual int					GetMaxArmorHealth( void ) const { return sk_bmp2_health.GetInt(); }
	virtual int					GetSuspensionCount( void ) const { return 6; }
	virtual Vector				GetHullMinsSize( void ) const { return Vector( -64.0f, -64.0f, 0.0f ); }
	virtual Vector				GetHullMaxsSize( void ) const { return Vector( 64.0f, 64.0f, 108.0f ); }

	virtual const char			*GetTurretBoneName( void ) const { return "turret_yaw"; }
	virtual const char			*GetCannonYawPoseName( void ) const { return "cannon_aim_yaw"; }
	virtual const char			*GetCannonPitchPoseName( void ) const { return "cannon_aim_pitch"; }
	virtual const char			*GetCannonAttachmentName( void ) const { return "muzzle_cannon"; }
	virtual const char			*GetCoaxAttachmentName( void ) const { return NULL; }
	virtual const char			*GetRoofAttachmentName( void ) const { return NULL; }
	virtual const char			*GetSecondaryMissileAttachmentName( void ) const { return "muzzle_missile"; }
	virtual const char			*GetMGYawPoseName( void ) const { return NULL; }
	virtual const char			*GetMGPitchPoseName( void ) const { return NULL; }

	virtual float				GetCannonPitchMin( void ) const { return -5.0f; }
	virtual float				GetCannonPitchMax( void ) const { return 75.0f; }
	virtual float				GetTurretYawSpeed( void ) const { return 85.0f; }
	virtual float				GetTurretPitchSpeed( void ) const { return 55.0f; }
	virtual float				GetPrimaryMinRange( void ) const { return 80.0f; }
	virtual float				GetPrimaryCooldown( void ) const { return sk_bmp2_autocannon_rate.GetFloat(); }
	virtual float				GetPrimaryDamage( void ) const { return sk_bmp2_autocannon_damage.GetFloat(); }
	virtual float				GetPrimarySplashRadius( void ) const { return 110.0f; }
	virtual float				GetPrimaryProjectileSpeed( void ) const { return 4200.0f; }
	virtual float				GetPrimaryProjectileGravity( void ) const { return 0.04f; }
	virtual float				GetSecondaryMaxRange( void ) const { return 4500.0f; }
	virtual float				GetSecondaryCooldown( void ) const { return sk_bmp2_atgm_reload.GetFloat(); }
	virtual float				GetSecondaryDamage( void ) const { return sk_bmp2_atgm_damage.GetFloat(); }
	virtual float				GetSecondarySplashRadius( void ) const { return 240.0f; }
	virtual float				GetSecondaryMissileSpeed( void ) const { return 1850.0f; }

	virtual float				GetAIMaxSpeed( void ) const { return 240.0f; }
	virtual float				GetAIReverseSpeed( void ) const { return 135.0f; }
	virtual float				GetAIStationaryYawSpeed( void ) const { return 36.0f; }
	virtual float				GetAIMovingYawSpeed( void ) const { return 26.0f; }
	virtual float				GetSlopeFrontDist( void ) const { return 84.0f; }
	virtual float				GetSlopeRearDist( void ) const { return 74.0f; }
	virtual float				GetSlopeSideDist( void ) const { return 46.0f; }
	virtual float				GetTrackHalfWidth( void ) const { return 48.0f; }
	virtual float				GetEyeHeightOffset( void ) const { return 64.0f; }
	virtual float				GetDefaultSuspensionMin( void ) const { return 0.0f; }
	virtual float				GetDefaultSuspensionMax( void ) const { return 25.0f; }

	virtual const char			*GetPrimaryFireSound( void ) const { return "BMP2.FireAutocannon"; }
	virtual const char			*GetSecondaryFireSound( void ) const { return "BMP2.FireATGM"; }
	virtual const char			*GetPrimaryImpactSound( void ) const { return "T72.CannonImpact"; }
	virtual const char			*GetEngineIdleSound( void ) const { return "BMP2.EngineIdle"; }

	virtual void				GetWreckageConfig( TankWreckageConfig_t &cfg ) const { BMP2_FillWreckageConfig( cfg ); }
};

LINK_ENTITY_TO_CLASS( npc_bmp2, CNPC_BMP2 );

IMPLEMENT_SERVERCLASS_ST( CNPC_BMP2, DT_NPC_BMP2 )
END_SEND_TABLE();
