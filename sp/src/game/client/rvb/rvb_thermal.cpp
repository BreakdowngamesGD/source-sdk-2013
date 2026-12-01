//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Client-side FLIR white-hot thermal optics screen pass & warm entity
//          highlight pass (players, NPCs, active engines, burning wrecks, flares).
//
//=============================================================================//
#include "cbase.h"
#include "rvb_thermal.h"
#include "c_rvb_base.h"
#include "c_rvb_heli.h"
#include "rvb_camera.h"
#include "materialsystem/imaterial.h"
#include "materialsystem/imaterialsystem.h"
#include "materialsystem/imesh.h"
#include "rendertexture.h"
#include "studio.h"
#include "istudiorender.h"
#include "view.h"
#include "KeyValues.h"

#include "tier0/memdbgon.h"

#ifndef STUDIO_RENDER
#define STUDIO_RENDER 0x00000001
#endif

static bool s_bThermalOn = false;
static CMaterialReference s_MatDebugWhite;
static CMaterialReference s_MatThermalCM;
static bool s_bThermalInit = false;

static void EnsureThermalMaterials()
{
	if ( s_bThermalInit )
		return;
	s_bThermalInit = true;

	s_MatDebugWhite.Init( "models/debug/debugwhite", TEXTURE_GROUP_CLIENT_EFFECTS );

	KeyValues *kv = new KeyValues( "UnlitGeneric" );
	kv->SetString( "$basetexture", "color/white" );
	kv->SetInt( "$vertexcolor", 1 );
	kv->SetInt( "$vertexalpha", 1 );
	kv->SetInt( "$translucent", 1 );
	kv->SetInt( "$ignorez", 1 );
	s_MatThermalCM.Init( "rvb_thermal_overlay", TEXTURE_GROUP_CLIENT_EFFECTS, kv );
}

bool RVB_IsThermalActive()
{
	if ( !s_bThermalOn || RVB_IsThirdPersonCamera() )
		return false;
	C_BasePlayer *pLP = C_BasePlayer::GetLocalPlayer();
	C_RVBBase *pVeh = RVB_GetClientPlayerVehicle( pLP );
	int idx = RVB_GetClientPlayerSeatIndex( pLP );
	if ( !pVeh || !pVeh->GetSpec() ) return false;

	int wIdx = pVeh->GetGunnerHUDWeaponIndex( idx );
	if ( wIdx < 0 || wIdx >= pVeh->GetSpec()->numWeapons ) return false;
	return pVeh->GetSpec()->weapons[wIdx].thermal;
}

void RVB_SetThermalActive( bool active )
{
	s_bThermalOn = active;
}

void RVB_ToggleThermal()
{
	C_BasePlayer *pLP = C_BasePlayer::GetLocalPlayer();
	C_RVBBase *pVeh = RVB_GetClientPlayerVehicle( pLP );
	int idx = RVB_GetClientPlayerSeatIndex( pLP );
	if ( !pVeh || !pVeh->GetSpec() ) return;
	int wIdx = pVeh->GetGunnerHUDWeaponIndex( idx );
	if ( wIdx < 0 || wIdx >= pVeh->GetSpec()->numWeapons || !pVeh->GetSpec()->weapons[wIdx].thermal )
		return;

	s_bThermalOn = !s_bThermalOn;
	CLocalPlayerFilter filter;
	C_BaseEntity::EmitSound( filter, SOUND_FROM_LOCAL_PLAYER, s_bThermalOn ? "buttons/button17.wav" : "buttons/button16.wav" );
}

CON_COMMAND( rvb_thermal, "Toggle gunner FLIR thermal sight" )
{
	RVB_ToggleThermal();
}

void RVB_RenderThermalWorldPass()
{
	if ( !RVB_IsThermalActive() )
		return;

	EnsureThermalMaterials();
	if ( !s_MatDebugWhite.IsValid() )
		return;

	C_BasePlayer *pLP = C_BasePlayer::GetLocalPlayer();
	C_RVBBase *pOwnVeh = RVB_GetClientPlayerVehicle( pLP );
	Vector eye = MainViewOrigin();

	CMatRenderContextPtr pRC( materials );
	modelrender->SuppressEngineLighting( true );
	modelrender->ForcedMaterialOverride( s_MatDebugWhite );

	for ( int i = 0; i < ClientEntityList().GetHighestEntityIndex(); ++i )
	{
		C_BaseEntity *pEnt = ClientEntityList().GetBaseEntity( i );
		if ( !pEnt || pEnt == pLP || pEnt == pOwnVeh || pEnt->IsDormant() )
			continue;
		if ( pEnt->GetAbsOrigin().DistToSqr( eye ) > 1.6e8f )
			continue;

		float heat = -1.0f;
		if ( pEnt->IsPlayer() )
		{
			C_BasePlayer *pPl = ToBasePlayer( pEnt );
			if ( pPl && pPl->IsAlive() )
			{
				C_RVBBase *pPlVeh = RVB_GetClientPlayerVehicle( pPl );
				if ( !pPlVeh || !pPlVeh->GetSpec() || !pPlVeh->GetSpec()->hideOccupants )
					heat = 1.0f;
			}
		}
		else if ( pEnt->IsNPC() )
		{
			heat = 1.0f;
		}
		else if ( dynamic_cast<C_RVBFlare *>( pEnt ) != NULL )
		{
			heat = 1.0f;
		}
		else if ( C_RVBBase *pVeh = dynamic_cast<C_RVBBase *>( pEnt ) )
		{
			if ( pVeh->GetDestroyed() )
				heat = pVeh->GetBurning() ? 1.0f : 0.30f;
			else
				heat = pVeh->GetEngineOn() ? 0.78f : 0.40f;
		}
		else if ( pEnt->GetClientVehicle() != NULL )
		{
			heat = 0.55f;
		}

		if ( heat > 0.0f )
		{
			float col[3] = { heat, heat, heat };
			render->SetColorModulation( col );
			pEnt->DrawModel( STUDIO_RENDER );
		}
	}

	float one[3] = { 1.0f, 1.0f, 1.0f };
	render->SetColorModulation( one );
	modelrender->ForcedMaterialOverride( NULL );
	modelrender->SuppressEngineLighting( false );
}

void RVB_RenderThermalScreenPass( int x, int y, int w, int h )
{
	if ( !RVB_IsThermalActive() )
		return;

	EnsureThermalMaterials();
	if ( !s_MatThermalCM.IsValid() )
		return;

	// Subtle cool-charcoal contrast tint + dark vignette border simulating FLIR housing
	CMatRenderContextPtr pRC( materials );
	pRC->MatrixMode( MATERIAL_VIEW );
	pRC->PushMatrix();
	pRC->LoadIdentity();

	pRC->MatrixMode( MATERIAL_PROJECTION );
	pRC->PushMatrix();
	pRC->LoadIdentity();
	pRC->Ortho( (float)x, (float)( y + h ), (float)( x + w ), (float)y, -1.0f, 1.0f );

	pRC->Bind( s_MatThermalCM );
	IMesh *pMesh = pRC->GetDynamicMesh( true );
	CMeshBuilder mb;
	mb.Begin( pMesh, MATERIAL_QUADS, 1 );
	mb.Position3f( (float)x, (float)y, 0.0f ); mb.Color4ub( 12, 16, 18, 52 ); mb.AdvanceVertex();
	mb.Position3f( (float)( x + w ), (float)y, 0.0f ); mb.Color4ub( 12, 16, 18, 52 ); mb.AdvanceVertex();
	mb.Position3f( (float)( x + w ), (float)( y + h ), 0.0f ); mb.Color4ub( 12, 16, 18, 52 ); mb.AdvanceVertex();
	mb.Position3f( (float)x, (float)( y + h ), 0.0f ); mb.Color4ub( 12, 16, 18, 52 ); mb.AdvanceVertex();
	mb.End();
	pMesh->Draw();

	pRC->PopMatrix();
	pRC->MatrixMode( MATERIAL_VIEW );
	pRC->PopMatrix();
}
