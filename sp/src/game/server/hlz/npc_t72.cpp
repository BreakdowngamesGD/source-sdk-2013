//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: AI-controlled T-72 (npc_t72) and T-72I (npc_t72i) Main Battle
//          Tank implementations built on CNPC_TankBase.
//
//=============================================================================//

#include "cbase.h"
#include "npc_t72.h"
#include "vehicle_t72.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

LINK_ENTITY_TO_CLASS( npc_t72, CNPC_T72 );
LINK_ENTITY_TO_CLASS( npc_t72i, CNPC_T72I );

IMPLEMENT_SERVERCLASS_ST( CNPC_T72, DT_NPC_T72 )
END_SEND_TABLE();

IMPLEMENT_SERVERCLASS_ST( CNPC_T72I, DT_NPC_T72I )
END_SEND_TABLE();

int CNPC_T72::GetMaxArmorHealth( void ) const
{
	return sk_t72_health.GetInt();
}

float CNPC_T72::GetPrimaryCooldown( void ) const
{
	return sk_t72_cannon_reload.GetFloat();
}

float CNPC_T72::GetPrimaryDamage( void ) const
{
	return sk_t72_cannon_damage.GetFloat();
}

void CNPC_T72::GetWreckageConfig( TankWreckageConfig_t &cfg ) const
{
	cfg.pszChassisModel = "models/vehicles/t72_destroyed_chasis.mdl";
	cfg.pszTurretModel = "models/vehicles/t72_destroyed_turret.mdl";
	cfg.pszScorchModel = "models/vehicles/t72_destroyed_scorch.mdl";
	cfg.pszWheelModel = NULL;
	cfg.flTurretUpOffset = 68.0f;
	cfg.flExplosionDamage = 300.0f;
	cfg.flExplosionRadius = 320.0f;
}

void CNPC_T72::Precache( void )
{
	PrecacheModel( "models/vehicles/t72_chasis.mdl" );
	PrecacheModel( "models/vehicles/t72_turret.mdl" );
	BaseClass::Precache();
}
