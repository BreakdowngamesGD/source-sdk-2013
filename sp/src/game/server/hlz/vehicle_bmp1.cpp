//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: BMP-1 Infantry Fighting Vehicle (npc_bmp1 & prop_vehicle_bmp1)
//          Model: models/avx/bmp1.mdl (+X forward orientation, 6-wheel
//          suspension, 73mm 2A28 Grom HEAT cannon + 9M14 Malyutka ATGM).
//          Destroyed wreckage uses models/vehicles/bmp2_body.mdl + popped
//          bmp2_turret.mdl + t72_destroyed_scorch.mdl.
//
//=============================================================================//

#include "cbase.h"
#include "hlz_tank.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

ConVar sk_bmp1_health( "sk_bmp1_health", "850", FCVAR_CHEAT, "Maximum health of the BMP-1 IFV." );
ConVar sk_bmp1_cannon_reload( "sk_bmp1_cannon_reload", "2.6", FCVAR_CHEAT, "Reload time in seconds for the BMP-1 73mm HEAT cannon." );
ConVar sk_bmp1_cannon_damage( "sk_bmp1_cannon_damage", "240", FCVAR_CHEAT, "Damage of the BMP-1 73mm HEAT shell." );
ConVar sk_bmp1_atgm_reload( "sk_bmp1_atgm_reload", "6.0", FCVAR_CHEAT, "Reload time in seconds for the BMP-1 guided ATGM." );
ConVar sk_bmp1_atgm_damage( "sk_bmp1_atgm_damage", "320", FCVAR_CHEAT, "Damage of the BMP-1 guided ATGM." );

static void BMP1_FillWreckageConfig( TankWreckageConfig_t &cfg )
{
	cfg.pszChassisModel = "models/vehicles/bmp2_body.mdl";
	cfg.pszTurretModel = "models/vehicles/bmp2_turret.mdl";
	cfg.pszScorchModel = "models/vehicles/t72_destroyed_scorch.mdl";
	cfg.pszWheelModel = NULL;
	cfg.flTurretUpOffset = 64.0f;
	cfg.flExplosionDamage = 240.0f;
	cfg.flExplosionRadius = 280.0f;
}

//-----------------------------------------------------------------------------
// Purpose: Player-drivable BMP-1 IFV (prop_vehicle_bmp1)
//-----------------------------------------------------------------------------
class CPropVehicleBMP1 : public CTankDriveableBase
{
	DECLARE_CLASS( CPropVehicleBMP1, CTankDriveableBase );
	DECLARE_SERVERCLASS();

public:
	virtual const char			*GetHudLabel( void ) const { return "BMP-1"; }
	virtual TankForwardAxis_t	GetForwardAxis( void ) const { return TANK_AXIS_POS_X; }
	virtual TankMobilityMode_t	GetMobilityMode( void ) const { return TANK_MOBILITY_TRACKED; }
	virtual TankPrimaryMode_t	GetPrimaryWeaponMode( void ) const { return TANK_PRI_CANNON; }
	virtual TankSecondaryMode_t	GetSecondaryWeaponMode( void ) const { return TANK_SEC_ATGM; }

	virtual const char			*GetDefaultModelName( void ) const { return "models/avx/bmp1.mdl"; }
	virtual const char			*GetDefaultVehicleScript( void ) const { return "scripts/vehicles/bmp1.txt"; }
	virtual const char			*GetPairedNPCClassname( void ) const { return "npc_bmp1"; }
	virtual int					GetMaxArmorHealth( void ) const { return sk_bmp1_health.GetInt(); }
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
	virtual float				GetTurretYawSpeed( void ) const { return 70.0f; }
	virtual float				GetTurretPitchSpeed( void ) const { return 42.0f; }
	virtual float				GetPrimaryCooldown( void ) const { return sk_bmp1_cannon_reload.GetFloat(); }
	virtual float				GetPrimaryDamage( void ) const { return sk_bmp1_cannon_damage.GetFloat(); }
	virtual float				GetPrimarySplashRadius( void ) const { return 200.0f; }
	virtual float				GetPrimaryProjectileSpeed( void ) const { return 2200.0f; }
	virtual float				GetPrimaryProjectileGravity( void ) const { return 0.24f; }
	virtual float				GetSecondaryCooldown( void ) const { return sk_bmp1_atgm_reload.GetFloat(); }
	virtual float				GetSecondaryDamage( void ) const { return sk_bmp1_atgm_damage.GetFloat(); }
	virtual float				GetSecondarySplashRadius( void ) const { return 240.0f; }
	virtual float				GetSecondaryMissileSpeed( void ) const { return 1550.0f; }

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

	virtual const char			*GetPrimaryFireSound( void ) const { return "BMP1.FireCannon"; }
	virtual const char			*GetSecondaryFireSound( void ) const { return "BMP1.FireATGM"; }
	virtual const char			*GetPrimaryReloadSound( void ) const { return "BMP1.CannonReloaded"; }
	virtual const char			*GetPrimaryImpactSound( void ) const { return "T72.CannonImpact"; }
	virtual const char			*GetEngineStartSound( void ) const { return "BMP1.EngineStart"; }
	virtual const char			*GetEngineIdleSound( void ) const { return "BMP1.EngineIdle"; }
	virtual const char			*GetEngineMoveSound( void ) const { return "BMP1.EngineMove"; }
	virtual const char			*GetEngineSlowdownSound( void ) const { return "BMP1.EngineSlowdown"; }
	virtual const char			*GetEngineStopSound( void ) const { return "BMP1.EngineStop"; }

	virtual void				GetWreckageConfig( TankWreckageConfig_t &cfg ) const { BMP1_FillWreckageConfig( cfg ); }
};

LINK_ENTITY_TO_CLASS( prop_vehicle_bmp1, CPropVehicleBMP1 );

IMPLEMENT_SERVERCLASS_ST( CPropVehicleBMP1, DT_PropVehicleBMP1 )
END_SEND_TABLE();

//-----------------------------------------------------------------------------
// Purpose: AI BMP-1 Infantry Fighting Vehicle (npc_bmp1)
//-----------------------------------------------------------------------------
class CNPC_BMP1 : public CNPC_TankBase
{
	DECLARE_CLASS( CNPC_BMP1, CNPC_TankBase );
	DECLARE_SERVERCLASS();

public:
	virtual TankForwardAxis_t	GetForwardAxis( void ) const { return TANK_AXIS_POS_X; }
	virtual TankMobilityMode_t	GetMobilityMode( void ) const { return TANK_MOBILITY_TRACKED; }
	virtual TankPrimaryMode_t	GetPrimaryWeaponMode( void ) const { return TANK_PRI_CANNON; }
	virtual TankSecondaryMode_t	GetSecondaryWeaponMode( void ) const { return TANK_SEC_ATGM; }

	virtual const char			*GetDefaultModelName( void ) const { return "models/avx/bmp1.mdl"; }
	virtual const char			*GetDefaultVehicleScript( void ) const { return "scripts/vehicles/bmp1.txt"; }
	virtual const char			*GetPairedVehicleClassname( void ) const { return "prop_vehicle_bmp1"; }
	virtual int					GetMaxArmorHealth( void ) const { return sk_bmp1_health.GetInt(); }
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
	virtual float				GetTurretYawSpeed( void ) const { return 70.0f; }
	virtual float				GetTurretPitchSpeed( void ) const { return 42.0f; }
	virtual float				GetPrimaryCooldown( void ) const { return sk_bmp1_cannon_reload.GetFloat(); }
	virtual float				GetPrimaryDamage( void ) const { return sk_bmp1_cannon_damage.GetFloat(); }
	virtual float				GetPrimarySplashRadius( void ) const { return 200.0f; }
	virtual float				GetPrimaryProjectileSpeed( void ) const { return 2200.0f; }
	virtual float				GetPrimaryProjectileGravity( void ) const { return 0.24f; }
	virtual float				GetSecondaryMaxRange( void ) const { return 4500.0f; }
	virtual float				GetSecondaryCooldown( void ) const { return sk_bmp1_atgm_reload.GetFloat(); }
	virtual float				GetSecondaryDamage( void ) const { return sk_bmp1_atgm_damage.GetFloat(); }
	virtual float				GetSecondarySplashRadius( void ) const { return 240.0f; }
	virtual float				GetSecondaryMissileSpeed( void ) const { return 1550.0f; }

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

	virtual const char			*GetPrimaryFireSound( void ) const { return "BMP1.FireCannon"; }
	virtual const char			*GetSecondaryFireSound( void ) const { return "BMP1.FireATGM"; }
	virtual const char			*GetPrimaryImpactSound( void ) const { return "T72.CannonImpact"; }
	virtual const char			*GetEngineIdleSound( void ) const { return "BMP1.EngineIdle"; }

	virtual void				GetWreckageConfig( TankWreckageConfig_t &cfg ) const { BMP1_FillWreckageConfig( cfg ); }
};

LINK_ENTITY_TO_CLASS( npc_bmp1, CNPC_BMP1 );

IMPLEMENT_SERVERCLASS_ST( CNPC_BMP1, DT_NPC_BMP1 )
END_SEND_TABLE();
