//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Drivable T-72 (prop_vehicle_t72) and T-72I (prop_vehicle_t72i)
//          Main Battle Tank implementations built on CTankDriveableBase.
//
//=============================================================================//

#include "cbase.h"
#include "vehicle_t72.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

ConVar sk_t72_health( "sk_t72_health", "1500", FCVAR_CHEAT, "Maximum health of the T-72 Main Battle Tank." );
ConVar sk_t72_cannon_reload( "sk_t72_cannon_reload", "3.5", FCVAR_CHEAT, "Reload time in seconds for the T-72 125mm cannon." );
ConVar sk_t72_cannon_damage( "sk_t72_cannon_damage", "350", FCVAR_CHEAT, "Damage of the T-72 125mm cannon shell." );

LINK_ENTITY_TO_CLASS( prop_vehicle_t72, CPropVehicleT72 );
LINK_ENTITY_TO_CLASS( prop_vehicle_t72i, CPropVehicleT72I );

IMPLEMENT_SERVERCLASS_ST( CPropVehicleT72, DT_PropVehicleT72 )
END_SEND_TABLE();

IMPLEMENT_SERVERCLASS_ST( CPropVehicleT72I, DT_PropVehicleT72I )
END_SEND_TABLE();

void CPropVehicleT72::GetWreckageConfig( TankWreckageConfig_t &cfg ) const
{
	cfg.pszChassisModel = "models/vehicles/t72_destroyed_chasis.mdl";
	cfg.pszTurretModel = "models/vehicles/t72_destroyed_turret.mdl";
	cfg.pszScorchModel = "models/vehicles/t72_destroyed_scorch.mdl";
	cfg.pszWheelModel = NULL;
	cfg.flTurretUpOffset = 68.0f;
	cfg.flExplosionDamage = 300.0f;
	cfg.flExplosionRadius = 320.0f;
}

void CPropVehicleT72::Precache( void )
{
	PrecacheModel( "models/vehicles/t72_chasis.mdl" );
	PrecacheModel( "models/vehicles/t72_turret.mdl" );
	BaseClass::Precache();
}
