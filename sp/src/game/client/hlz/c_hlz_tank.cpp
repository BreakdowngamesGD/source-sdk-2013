//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Client-side Unified Armored & Armed Vehicle Framework (c_hlz_tank)
//          Implements C_PropVehicleTankBase, C_NPC_TankBase, TextureScroll
//          track UV controller, and concrete client vehicle/NPC bindings for
//          M1A1 Abrams, BMP-1, BMP-2, and HMMWV (T-72/T-72I stay in c_vehicle_t72.cpp).
//
//=============================================================================//

#include "cbase.h"
#include "c_hlz_tank.h"
#include "hud.h"
#include <Color.h>
#include "view.h"
#include "usercmd.h"
#include "engine/ivmodelinfo.h"
#include "materialsystem/imaterial.h"
#include "materialsystem/imaterialvar.h"
#include "mathlib/vmatrix.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

int ScreenTransform( const Vector &point, Vector &screen );

ConVar cl_hlz_track_scroll_scale( "cl_hlz_track_scroll_scale", "0.008", FCVAR_CLIENTDLL, "UV TextureScroll scale for armored vehicle tracks (UV units per inch traveled)." );
ConVar cl_hlz_track_scroll_axis( "cl_hlz_track_scroll_axis", "1", FCVAR_CLIENTDLL, "Primary UV scroll axis for armored vehicle tracks (0 = U, 1 = V)." );

//=============================================================================
// CTankTrackScrollHelper
//=============================================================================
CTankTrackScrollHelper::CTankTrackScrollHelper()
{
	m_flLeftTrackUV = 0.0f;
	m_flRightTrackUV = 0.0f;
	m_flSharedTrackUV = 0.0f;
	m_nLastScrollFrame = -1;
}

void CTankTrackScrollHelper::ApplyAndStepScroll( C_BaseAnimating *pEntity, float flLeftSpeed, float flRightSpeed )
{
	if ( !pEntity )
		return;

	const model_t *pModel = pEntity->GetModel();
	if ( !pModel )
		return;

	// Step UV integration once per rendered frame so shadow/reflection passes do not double-scroll
	if ( m_nLastScrollFrame != gpGlobals->framecount )
	{
		m_nLastScrollFrame = gpGlobals->framecount;

		float flDt = clamp( gpGlobals->frametime, 0.0f, 0.1f );
		float flScale = cl_hlz_track_scroll_scale.GetFloat();

		m_flLeftTrackUV = fmodf( m_flLeftTrackUV + flLeftSpeed * flScale * flDt, 1.0f );
		m_flRightTrackUV = fmodf( m_flRightTrackUV + flRightSpeed * flScale * flDt, 1.0f );

		// Shared tread fallback (e.g. T-72 t72_tread*, M1A1, BMP-1/BMP-2 single track sheet):
		// linear drive scrolls forward/reverse; in-place pivot scrolls by turn differential.
		float flSum = flLeftSpeed + flRightSpeed;
		float flDiff = flRightSpeed - flLeftSpeed;
		float flSharedSpeed = ( fabsf( flSum ) >= fabsf( flDiff ) ) ? ( flSum * 0.5f ) : ( flDiff * 0.5f );
		m_flSharedTrackUV = fmodf( m_flSharedTrackUV + flSharedSpeed * flScale * flDt, 1.0f );
	}

	int nTotalMaterials = modelinfo->GetModelMaterialCount( pModel );
	if ( nTotalMaterials <= 0 )
		return;

	const int MAX_TANK_MATERIALS = 128;
	IMaterial *pMaterials[MAX_TANK_MATERIALS];
	int nFetchCount = MIN( nTotalMaterials, MAX_TANK_MATERIALS );
	modelinfo->GetModelMaterials( pModel, nFetchCount, pMaterials );

	bool bScrollU = ( cl_hlz_track_scroll_axis.GetInt() == 0 );

	for ( int i = 0; i < nFetchCount; ++i )
	{
		IMaterial *pMat = pMaterials[i];
		if ( !pMat || pMat->IsErrorMaterial() )
			continue;

		const char *pszMatName = pMat->GetName();
		if ( !pszMatName || pszMatName[0] == '\0' )
			continue;

		float flUV = 0.0f;
		bool bIsTrackMat = false;

		if ( Q_stristr( pszMatName, "track_left" ) != NULL || Q_stristr( pszMatName, "track_l" ) != NULL )
		{
			flUV = m_flLeftTrackUV;
			bIsTrackMat = true;
		}
		else if ( Q_stristr( pszMatName, "track_right" ) != NULL || Q_stristr( pszMatName, "track_r" ) != NULL )
		{
			flUV = m_flRightTrackUV;
			bIsTrackMat = true;
		}
		else if ( Q_stristr( pszMatName, "track" ) != NULL || Q_stristr( pszMatName, "tread" ) != NULL )
		{
			flUV = m_flSharedTrackUV;
			bIsTrackMat = true;
		}

		if ( !bIsTrackMat )
			continue;

		bool bFound = false;
		IMaterialVar *pTransformVar = pMat->FindVar( "$basetexturetransform", &bFound, false );
		if ( bFound && pTransformVar && pTransformVar->GetType() == MATERIAL_VAR_TYPE_MATRIX )
		{
			VMatrix matTransform;
			MatrixBuildTranslation( matTransform, bScrollU ? flUV : 0.0f, bScrollU ? 0.0f : flUV, 0.0f );
			pTransformVar->SetMatrixValue( matTransform );
		}
	}
}

//=============================================================================
// C_PropVehicleTankBase (RecvTable matches server DT_TankDriveableBase)
//=============================================================================
IMPLEMENT_CLIENTCLASS_DT( C_PropVehicleTankBase, DT_TankDriveableBase, CTankDriveableBase )
	RecvPropFloat( RECVINFO( m_flTurretYaw ) ),
	RecvPropFloat( RECVINFO( m_flTurretPitch ) ),
	RecvPropFloat( RECVINFO( m_flLeftTrackSpeed ) ),
	RecvPropFloat( RECVINFO( m_flRightTrackSpeed ) ),
	RecvPropTime( RECVINFO( m_flNextCannonTime ) ),
	RecvPropFloat( RECVINFO( m_flCannonReloadDuration ) ),
	RecvPropBool( RECVINFO( m_bCannonReady ) ),
	RecvPropTime( RECVINFO( m_flNextSecondaryTime ) ),
	RecvPropFloat( RECVINFO( m_flSecondaryReloadDuration ) ),
	RecvPropBool( RECVINFO( m_bSecondaryReady ) ),
	RecvPropInt( RECVINFO( m_iSecondaryModeNet ) ),
END_RECV_TABLE()

C_PropVehicleTankBase::C_PropVehicleTankBase()
{
	m_flTurretYaw = 0.0f;
	m_flTurretPitch = 0.0f;
	m_flLeftTrackSpeed = 0.0f;
	m_flRightTrackSpeed = 0.0f;
	m_flNextCannonTime = 0.0f;
	m_flCannonReloadDuration = 3.5f;
	m_bCannonReady = true;
	m_flNextSecondaryTime = 0.0f;
	m_flSecondaryReloadDuration = 0.085f;
	m_bSecondaryReady = true;
	m_iSecondaryModeNet = CLIENT_TANK_SEC_MG;
	m_hHudFont = vgui::INVALID_FONT;
	m_flFOV = 82.0f;
}

C_PropVehicleTankBase::~C_PropVehicleTankBase()
{
}

int C_PropVehicleTankBase::DrawModel( int flags )
{
	m_TrackScroll.ApplyAndStepScroll( this, m_flLeftTrackSpeed, m_flRightTrackSpeed );
	return BaseClass::DrawModel( flags );
}

void C_PropVehicleTankBase::UpdateViewAngles( C_BasePlayer *pLocalPlayer, CUserCmd *pCmd )
{
	// Bypass C_PropVehicleDriveable::RestrictView so 360-degree turret rotation is unrestricted
	pCmd->viewangles.x = clamp( AngleNormalize( pCmd->viewangles.x ), GetViewPitchMin(), GetViewPitchMax() );
	pCmd->viewangles.z = 0.0f;
}

void C_PropVehicleTankBase::GetVehicleViewPosition( int nRole, Vector *pOrigin, QAngle *pAngles, float *pFOV )
{
	C_BasePlayer *pPlayer = ToBasePlayer( GetPassenger( nRole ) );
	if ( !pPlayer )
	{
		pPlayer = C_BasePlayer::GetLocalPlayer();
	}

	Vector vecUp;
	AngleVectors( GetAbsAngles(), NULL, NULL, &vecUp );
	Vector vecEyeOrigin = GetAbsOrigin() + vecUp * GetCameraHeightFallback();

	const char *pszPrimaryEye = GetPrimaryEyeAttachmentName();
	const char *pszSecondaryEye = GetSecondaryEyeAttachmentName();
	int nEyeAttach = ( pszPrimaryEye && pszPrimaryEye[0] ) ? LookupAttachment( pszPrimaryEye ) : -1;
	if ( nEyeAttach <= 0 && pszSecondaryEye && pszSecondaryEye[0] )
	{
		nEyeAttach = LookupAttachment( pszSecondaryEye );
	}

	if ( nEyeAttach > 0 )
	{
		QAngle angDummy;
		GetAttachment( nEyeAttach, vecEyeOrigin, angDummy );
	}
	else
	{
		int nTurretBone = LookupBone( "turret_yaw" );
		if ( nTurretBone < 0 )
		{
			nTurretBone = LookupBone( "cannon_yaw" );
		}
		if ( nTurretBone >= 0 )
		{
			Vector vecTurretPos;
			QAngle angDummy;
			GetBonePosition( nTurretBone, vecTurretPos, angDummy );
			vecEyeOrigin = vecTurretPos + vecUp * GetCupolaHeightOffset();
		}
	}

	if ( pOrigin )
	{
		*pOrigin = vecEyeOrigin;
	}

	if ( pAngles )
	{
		*pAngles = pPlayer ? pPlayer->EyeAngles() : GetAbsAngles();
	}

	if ( pFOV )
	{
		*pFOV = GetViewFOV();
	}
}

void C_PropVehicleTankBase::DampenEyePosition( Vector &vecVehicleEyePos, QAngle &vecVehicleEyeAngles )
{
	// Stabilized gunner optics; no extra camera jitter
}

void C_PropVehicleTankBase::GetVehicleClipPlanes( float &flZNear, float &flZFar ) const
{
	flZNear = 8.0f;
	flZFar = 16384.0f;
}

vgui::HFont C_PropVehicleTankBase::GetHudFont( void )
{
	if ( m_hHudFont == vgui::INVALID_FONT && vgui::scheme() )
	{
		vgui::IScheme *pScheme = vgui::scheme()->GetIScheme( vgui::scheme()->GetDefaultScheme() );
		if ( pScheme )
		{
			m_hHudFont = pScheme->GetFont( "HudDefault", true );
			if ( m_hHudFont == vgui::INVALID_FONT )
			{
				m_hHudFont = pScheme->GetFont( "Default", true );
			}
		}
	}
	return m_hHudFont;
}

void C_PropVehicleTankBase::DrawHudElements( void )
{
	int nScrW = ScreenWidth();
	int nScrH = ScreenHeight();
	int nCenterX = nScrW / 2;
	int nCenterY = nScrH / 2;

	// 1. Center view pip (gunner desired aim)
	vgui::surface()->DrawSetColor( Color( 255, 220, 120, 170 ) );
	vgui::surface()->DrawOutlinedRect( nCenterX - 3, nCenterY - 3, nCenterX + 3, nCenterY + 3 );

	// 2. Projected actual weapon impact reticle (m_vecGunCrosshair)
	int nAimX = nCenterX;
	int nAimY = nCenterY;
	Vector vecScreen;
	if ( !ScreenTransform( m_vecGunCrosshair, vecScreen ) )
	{
		nAimX = (int)( 0.5f * ( 1.0f + vecScreen[0] ) * nScrW );
		nAimY = (int)( 0.5f * ( 1.0f - vecScreen[1] ) * nScrH );
	}

	Color clrReticle = m_bCannonReady ? Color( 130, 255, 130, 230 ) : Color( 255, 180, 60, 230 );
	vgui::surface()->DrawSetColor( clrReticle );

	const int nGap = 8;
	const int nLen = 14;
	vgui::surface()->DrawLine( nAimX - nGap - nLen, nAimY, nAimX - nGap, nAimY );
	vgui::surface()->DrawLine( nAimX + nGap, nAimY, nAimX + nGap + nLen, nAimY );
	vgui::surface()->DrawLine( nAimX, nAimY - nGap - nLen, nAimX, nAimY - nGap );
	vgui::surface()->DrawLine( nAimX, nAimY + nGap, nAimX, nAimY + nGap + nLen );

	// 3. Primary weapon readiness / reload bar
	int nBarW = 168;
	int nBarH = 8;
	int nBarX = nCenterX - ( nBarW / 2 );
	int nBarY = nScrH - 96;

	vgui::surface()->DrawSetColor( Color( 12, 16, 18, 190 ) );
	vgui::surface()->DrawFilledRect( nBarX - 2, nBarY - 2, nBarX + nBarW + 2, nBarY + nBarH + 2 );

	float flDuration = MAX( 0.05f, m_flCannonReloadDuration );
	float flRemaining = MAX( 0.0f, m_flNextCannonTime - gpGlobals->curtime );
	float flProgress = m_bCannonReady ? 1.0f : clamp( 1.0f - ( flRemaining / flDuration ), 0.0f, 1.0f );

	vgui::surface()->DrawSetColor( m_bCannonReady ? Color( 100, 235, 120, 235 ) : Color( 245, 165, 50, 235 ) );
	vgui::surface()->DrawFilledRect( nBarX, nBarY, nBarX + (int)( nBarW * flProgress ), nBarY + nBarH );

	vgui::surface()->DrawSetColor( Color( 200, 215, 200, 140 ) );
	vgui::surface()->DrawOutlinedRect( nBarX - 2, nBarY - 2, nBarX + nBarW + 2, nBarY + nBarH + 2 );

	// Optional secondary ATGM readiness sub-bar (BMP-1 / BMP-2)
	bool bHasATGM = ( m_iSecondaryModeNet == CLIENT_TANK_SEC_ATGM );
	float flSecRemaining = MAX( 0.0f, m_flNextSecondaryTime - gpGlobals->curtime );
	if ( bHasATGM )
	{
		int nSecY = nBarY + nBarH + 6;
		int nSecH = 5;

		vgui::surface()->DrawSetColor( Color( 12, 16, 18, 190 ) );
		vgui::surface()->DrawFilledRect( nBarX - 2, nSecY - 1, nBarX + nBarW + 2, nSecY + nSecH + 1 );

		float flSecDur = MAX( 0.5f, m_flSecondaryReloadDuration );
		float flSecProg = m_bSecondaryReady ? 1.0f : clamp( 1.0f - ( flSecRemaining / flSecDur ), 0.0f, 1.0f );

		vgui::surface()->DrawSetColor( m_bSecondaryReady ? Color( 90, 200, 255, 235 ) : Color( 235, 130, 55, 235 ) );
		vgui::surface()->DrawFilledRect( nBarX, nSecY, nBarX + (int)( nBarW * flSecProg ), nSecY + nSecH );

		vgui::surface()->DrawSetColor( Color( 180, 205, 220, 120 ) );
		vgui::surface()->DrawOutlinedRect( nBarX - 2, nSecY - 1, nBarX + nBarW + 2, nSecY + nSecH + 1 );
	}

	// 4. Status text readout
	vgui::HFont hFont = GetHudFont();
	if ( hFont != vgui::INVALID_FONT )
	{
		wchar_t wszPrimary[64];
		if ( m_bCannonReady )
		{
			V_snwprintf( wszPrimary, ARRAYSIZE( wszPrimary ), L"%ls: READY", GetPrimaryWeaponLabel() );
		}
		else
		{
			V_snwprintf( wszPrimary, ARRAYSIZE( wszPrimary ), L"%ls: %.1fs", GetPrimaryWeaponLabel(), flRemaining );
		}

		wchar_t wszSecondary[64];
		wszSecondary[0] = L'\0';
		if ( bHasATGM )
		{
			if ( m_bSecondaryReady )
			{
				V_snwprintf( wszSecondary, ARRAYSIZE( wszSecondary ), L"  |  %ls: READY", GetSecondaryWeaponLabel() );
			}
			else
			{
				V_snwprintf( wszSecondary, ARRAYSIZE( wszSecondary ), L"  |  %ls: %.1fs", GetSecondaryWeaponLabel(), flSecRemaining );
			}
		}

		wchar_t wszText[192];
		V_snwprintf(
			wszText,
			ARRAYSIZE( wszText ),
			L"%ls  |  %ls%ls  |  ARMOR: %d  |  SPD: %d MPH",
			GetHudLabel(),
			wszPrimary,
			wszSecondary,
			MAX( 0, GetHealth() ),
			m_nSpeed );

		int nTextW = 0;
		int nTextH = 0;
		vgui::surface()->GetTextSize( hFont, wszText, nTextW, nTextH );

		vgui::surface()->DrawSetTextFont( hFont );
		vgui::surface()->DrawSetTextColor( m_bCannonReady ? Color( 185, 255, 185, 240 ) : Color( 255, 210, 115, 240 ) );
		vgui::surface()->DrawSetTextPos( nCenterX - ( nTextW / 2 ), nBarY - nTextH - 6 );
		vgui::surface()->DrawPrintText( wszText, wcslen( wszText ) );
	}
}

//=============================================================================
// C_NPC_TankBase (RecvTable matches server DT_NPC_TankBase)
//=============================================================================
IMPLEMENT_CLIENTCLASS_DT( C_NPC_TankBase, DT_NPC_TankBase, CNPC_TankBase )
	RecvPropFloat( RECVINFO( m_flLeftTrackSpeed ) ),
	RecvPropFloat( RECVINFO( m_flRightTrackSpeed ) ),
END_RECV_TABLE()

C_NPC_TankBase::C_NPC_TankBase()
{
	m_flLeftTrackSpeed = 0.0f;
	m_flRightTrackSpeed = 0.0f;
}

int C_NPC_TankBase::DrawModel( int flags )
{
	m_TrackScroll.ApplyAndStepScroll( this, m_flLeftTrackSpeed, m_flRightTrackSpeed );
	return BaseClass::DrawModel( flags );
}

//=============================================================================
// M1A1 Abrams Client Bindings (prop_vehicle_m1a1 & npc_m1a1)
//=============================================================================
class C_PropVehicleM1A1 : public C_PropVehicleTankBase
{
	DECLARE_CLASS( C_PropVehicleM1A1, C_PropVehicleTankBase );

public:
	DECLARE_CLIENTCLASS();

	virtual const wchar_t	*GetHudLabel( void ) const { return L"M1A1 ABRAMS"; }
	virtual const wchar_t	*GetPrimaryWeaponLabel( void ) const { return L"120MM"; }
	virtual const char		*GetPrimaryEyeAttachmentName( void ) const { return "gunner_view"; }
	virtual const char		*GetSecondaryEyeAttachmentName( void ) const { return "m2_view"; }
	virtual float			GetCameraHeightFallback( void ) const { return 126.0f; }
	virtual float			GetViewPitchMin( void ) const { return -25.0f; }
	virtual float			GetViewPitchMax( void ) const { return 25.0f; }
};

IMPLEMENT_CLIENTCLASS_DT( C_PropVehicleM1A1, DT_PropVehicleM1A1, CPropVehicleM1A1 )
END_RECV_TABLE()

LINK_ENTITY_TO_CLASS( prop_vehicle_m1a1, C_PropVehicleM1A1 );

class C_NPC_M1A1 : public C_NPC_TankBase
{
	DECLARE_CLASS( C_NPC_M1A1, C_NPC_TankBase );

public:
	DECLARE_CLIENTCLASS();
};

IMPLEMENT_CLIENTCLASS_DT( C_NPC_M1A1, DT_NPC_M1A1, CNPC_M1A1 )
END_RECV_TABLE()

LINK_ENTITY_TO_CLASS( npc_m1a1, C_NPC_M1A1 );

//=============================================================================
// BMP-1 IFV Client Bindings (prop_vehicle_bmp1 & npc_bmp1)
//=============================================================================
class C_PropVehicleBMP1 : public C_PropVehicleTankBase
{
	DECLARE_CLASS( C_PropVehicleBMP1, C_PropVehicleTankBase );

public:
	DECLARE_CLIENTCLASS();

	virtual const wchar_t	*GetHudLabel( void ) const { return L"BMP-1"; }
	virtual const wchar_t	*GetPrimaryWeaponLabel( void ) const { return L"73MM HEAT"; }
	virtual const wchar_t	*GetSecondaryWeaponLabel( void ) const { return L"ATGM"; }
	virtual const char		*GetPrimaryEyeAttachmentName( void ) const { return NULL; }
	virtual float			GetCameraHeightFallback( void ) const { return 114.0f; }
	virtual float			GetCupolaHeightOffset( void ) const { return 48.0f; }
	virtual float			GetViewPitchMin( void ) const { return -75.0f; }
	virtual float			GetViewPitchMax( void ) const { return 20.0f; }
};

IMPLEMENT_CLIENTCLASS_DT( C_PropVehicleBMP1, DT_PropVehicleBMP1, CPropVehicleBMP1 )
END_RECV_TABLE()

LINK_ENTITY_TO_CLASS( prop_vehicle_bmp1, C_PropVehicleBMP1 );

class C_NPC_BMP1 : public C_NPC_TankBase
{
	DECLARE_CLASS( C_NPC_BMP1, C_NPC_TankBase );

public:
	DECLARE_CLIENTCLASS();
};

IMPLEMENT_CLIENTCLASS_DT( C_NPC_BMP1, DT_NPC_BMP1, CNPC_BMP1 )
END_RECV_TABLE()

LINK_ENTITY_TO_CLASS( npc_bmp1, C_NPC_BMP1 );

//=============================================================================
// BMP-2 IFV Client Bindings (prop_vehicle_bmp2 & npc_bmp2)
//=============================================================================
class C_PropVehicleBMP2 : public C_PropVehicleTankBase
{
	DECLARE_CLASS( C_PropVehicleBMP2, C_PropVehicleTankBase );

public:
	DECLARE_CLIENTCLASS();

	virtual const wchar_t	*GetHudLabel( void ) const { return L"BMP-2"; }
	virtual const wchar_t	*GetPrimaryWeaponLabel( void ) const { return L"30MM"; }
	virtual const wchar_t	*GetSecondaryWeaponLabel( void ) const { return L"ATGM"; }
	virtual const char		*GetPrimaryEyeAttachmentName( void ) const { return NULL; }
	virtual float			GetCameraHeightFallback( void ) const { return 114.0f; }
	virtual float			GetCupolaHeightOffset( void ) const { return 48.0f; }
	virtual float			GetViewPitchMin( void ) const { return -75.0f; }
	virtual float			GetViewPitchMax( void ) const { return 20.0f; }
};

IMPLEMENT_CLIENTCLASS_DT( C_PropVehicleBMP2, DT_PropVehicleBMP2, CPropVehicleBMP2 )
END_RECV_TABLE()

LINK_ENTITY_TO_CLASS( prop_vehicle_bmp2, C_PropVehicleBMP2 );

class C_NPC_BMP2 : public C_NPC_TankBase
{
	DECLARE_CLASS( C_NPC_BMP2, C_NPC_TankBase );

public:
	DECLARE_CLIENTCLASS();
};

IMPLEMENT_CLIENTCLASS_DT( C_NPC_BMP2, DT_NPC_BMP2, CNPC_BMP2 )
END_RECV_TABLE()

LINK_ENTITY_TO_CLASS( npc_bmp2, C_NPC_BMP2 );

//=============================================================================
// Armed Humvee Client Bindings (prop_vehicle_humvee & npc_humvee)
//=============================================================================
class C_PropVehicleHumvee : public C_PropVehicleTankBase
{
	DECLARE_CLASS( C_PropVehicleHumvee, C_PropVehicleTankBase );

public:
	DECLARE_CLIENTCLASS();

	virtual const wchar_t	*GetHudLabel( void ) const { return L"HMMWV .50 CAL"; }
	virtual const wchar_t	*GetPrimaryWeaponLabel( void ) const { return L".50 CAL"; }
	virtual const char		*GetPrimaryEyeAttachmentName( void ) const { return NULL; }
	virtual float			GetCameraHeightFallback( void ) const { return 118.0f; }
	virtual float			GetCupolaHeightOffset( void ) const { return 36.0f; }
	virtual float			GetViewPitchMin( void ) const { return -75.0f; }
	virtual float			GetViewPitchMax( void ) const { return 25.0f; }
};

IMPLEMENT_CLIENTCLASS_DT( C_PropVehicleHumvee, DT_PropVehicleHumvee, CPropVehicleHumvee )
END_RECV_TABLE()

LINK_ENTITY_TO_CLASS( prop_vehicle_humvee, C_PropVehicleHumvee );

class C_NPC_Humvee : public C_NPC_TankBase
{
	DECLARE_CLASS( C_NPC_Humvee, C_NPC_TankBase );

public:
	DECLARE_CLIENTCLASS();
};

IMPLEMENT_CLIENTCLASS_DT( C_NPC_Humvee, DT_NPC_Humvee, CNPC_Humvee )
END_RECV_TABLE()

LINK_ENTITY_TO_CLASS( npc_humvee, C_NPC_Humvee );
