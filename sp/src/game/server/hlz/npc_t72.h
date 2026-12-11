//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: AI-controlled T-72 (npc_t72) and T-72I (npc_t72i) Main Battle
//          Tanks built on the unified HLZ armored vehicle framework
//          (hlz_tank). Keeps both T-72 & T-72I variants together.
//
//=============================================================================//

#ifndef NPC_T72_H
#define NPC_T72_H

#ifdef _WIN32
#pragma once
#endif

#include "hlz_tank.h"

//-----------------------------------------------------------------------------
// Purpose: AI T-72 Main Battle Tank (npc_t72 -> models/t72.mdl)
//-----------------------------------------------------------------------------
class CNPC_T72 : public CNPC_TankBase
{
	DECLARE_CLASS( CNPC_T72, CNPC_TankBase );
	DECLARE_SERVERCLASS();

public:
	virtual TankForwardAxis_t	GetForwardAxis( void ) const { return TANK_AXIS_POS_Y; }
	virtual TankMobilityMode_t	GetMobilityMode( void ) const { return TANK_MOBILITY_TRACKED; }
	virtual TankPrimaryMode_t	GetPrimaryWeaponMode( void ) const { return TANK_PRI_CANNON; }
	virtual TankSecondaryMode_t	GetSecondaryWeaponMode( void ) const { return TANK_SEC_MG; }

	virtual const char			*GetDefaultModelName( void ) const { return "models/t72.mdl"; }
	virtual const char			*GetDefaultVehicleScript( void ) const { return "scripts/vehicles/t72.txt"; }
	virtual const char			*GetPairedVehicleClassname( void ) const { return "prop_vehicle_t72"; }
	virtual int					GetMaxArmorHealth( void ) const;
	virtual int					GetSuspensionCount( void ) const { return 6; }

	virtual float				GetPrimaryCooldown( void ) const;
	virtual float				GetPrimaryDamage( void ) const;
	virtual float				GetPrimarySplashRadius( void ) const { return 260.0f; }
	virtual float				GetPrimaryProjectileSpeed( void ) const { return 3200.0f; }

	virtual void				GetWreckageConfig( TankWreckageConfig_t &cfg ) const;
	virtual void				Precache( void );
};

//-----------------------------------------------------------------------------
// Purpose: AI T-72I Variant (npc_t72i -> models/avx/t72.mdl, -X forward)
//-----------------------------------------------------------------------------
class CNPC_T72I : public CNPC_T72
{
	DECLARE_CLASS( CNPC_T72I, CNPC_T72 );
	DECLARE_SERVERCLASS();

public:
	virtual TankForwardAxis_t	GetForwardAxis( void ) const { return TANK_AXIS_NEG_X; }

	virtual const char			*GetDefaultModelName( void ) const { return "models/avx/t72.mdl"; }
	virtual const char			*GetDefaultVehicleScript( void ) const { return "scripts/vehicles/t72i.txt"; }
	virtual const char			*GetPairedVehicleClassname( void ) const { return "prop_vehicle_t72i"; }

	virtual const char			*GetTurretBoneName( void ) const { return "turret_yaw"; }
	virtual const char			*GetCannonAttachmentName( void ) const { return "muzzle_cannon"; }
	virtual const char			*GetCoaxAttachmentName( void ) const { return "muzzle_nsvt"; }
	virtual const char			*GetRoofAttachmentName( void ) const { return "muzzle_nsvt"; }
	virtual const char			*GetMGYawPoseName( void ) const { return "nsvt_aim_yaw"; }
	virtual const char			*GetMGPitchPoseName( void ) const { return "nsvt_aim_pitch"; }

	virtual float				GetCannonPitchMin( void ) const { return -15.0f; }
	virtual float				GetCannonPitchMax( void ) const { return 15.0f; }
	virtual float				GetMGPitchMin( void ) const { return -30.0f; }
	virtual float				GetMGPitchMax( void ) const { return 80.0f; }
	virtual float				GetDefaultSuspensionMin( void ) const { return 0.0f; }
	virtual float				GetDefaultSuspensionMax( void ) const { return 25.0f; }

	virtual const char			*GetPrimaryFireSound( void ) const { return "T72I.FireCannon"; }
	virtual const char			*GetSecondaryFireSound( void ) const { return "T72I.FireMG"; }
};

#endif // NPC_T72_H
