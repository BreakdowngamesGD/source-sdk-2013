//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Client-side T-72 (prop_vehicle_t72 / npc_t72) and T-72I
//          (prop_vehicle_t72i / npc_t72i) Main Battle Tanks built on
//          the unified client framework in c_hlz_tank.h/.cpp.
//          Keeps both T-72 and T-72I variants in the same file.
//
//=============================================================================//

#include "cbase.h"
#include "c_hlz_tank.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

//-----------------------------------------------------------------------------
// Purpose: Client-side entity for prop_vehicle_t72 (models/t72.mdl)
//-----------------------------------------------------------------------------
class C_PropVehicleT72 : public C_PropVehicleTankBase
{
	DECLARE_CLASS( C_PropVehicleT72, C_PropVehicleTankBase );

public:
	DECLARE_CLIENTCLASS();

	virtual const wchar_t	*GetHudLabel( void ) const { return L"T-72"; }
	virtual const wchar_t	*GetPrimaryWeaponLabel( void ) const { return L"125MM"; }
	virtual float			GetCameraHeightFallback( void ) const { return 124.0f; }
	virtual float			GetCupolaHeightOffset( void ) const { return 62.0f; }
	virtual float			GetViewPitchMin( void ) const { return -30.0f; }
	virtual float			GetViewPitchMax( void ) const { return 35.0f; }
};

IMPLEMENT_CLIENTCLASS_DT( C_PropVehicleT72, DT_PropVehicleT72, CPropVehicleT72 )
END_RECV_TABLE()

LINK_ENTITY_TO_CLASS( prop_vehicle_t72, C_PropVehicleT72 );

//-----------------------------------------------------------------------------
// Purpose: Client-side entity for prop_vehicle_t72i (models/avx/t72.mdl)
//-----------------------------------------------------------------------------
class C_PropVehicleT72I : public C_PropVehicleT72
{
	DECLARE_CLASS( C_PropVehicleT72I, C_PropVehicleT72 );

public:
	DECLARE_CLIENTCLASS();

	virtual const wchar_t *GetHudLabel( void ) const { return L"T-72I"; }
};

IMPLEMENT_CLIENTCLASS_DT( C_PropVehicleT72I, DT_PropVehicleT72I, CPropVehicleT72I )
END_RECV_TABLE()

LINK_ENTITY_TO_CLASS( prop_vehicle_t72i, C_PropVehicleT72I );

//-----------------------------------------------------------------------------
// Purpose: Client-side entity for npc_t72 (models/t72.mdl)
//-----------------------------------------------------------------------------
class C_NPC_T72 : public C_NPC_TankBase
{
	DECLARE_CLASS( C_NPC_T72, C_NPC_TankBase );

public:
	DECLARE_CLIENTCLASS();
};

IMPLEMENT_CLIENTCLASS_DT( C_NPC_T72, DT_NPC_T72, CNPC_T72 )
END_RECV_TABLE()

LINK_ENTITY_TO_CLASS( npc_t72, C_NPC_T72 );

//-----------------------------------------------------------------------------
// Purpose: Client-side entity for npc_t72i (models/avx/t72.mdl)
//-----------------------------------------------------------------------------
class C_NPC_T72I : public C_NPC_T72
{
	DECLARE_CLASS( C_NPC_T72I, C_NPC_T72 );

public:
	DECLARE_CLIENTCLASS();
};

IMPLEMENT_CLIENTCLASS_DT( C_NPC_T72I, DT_NPC_T72I, CNPC_T72I )
END_RECV_TABLE()

LINK_ENTITY_TO_CLASS( npc_t72i, C_NPC_T72I );
