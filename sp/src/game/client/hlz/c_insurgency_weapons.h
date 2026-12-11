//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Client-side Insurgency Weapon Base Classes & 2D Scope / VM Editor HUD
//          Matches server DataTables (DT_WeaponINSBase, DT_WeaponINSShotgunBase,
//          DT_WeaponINSGrenadeBase) in server/hlz/insurgency_weapons.cpp.
//
//=============================================================================//

#ifndef C_INSURGENCY_WEAPONS_H
#define C_INSURGENCY_WEAPONS_H

#ifdef _WIN32
#pragma once
#endif

#include "basehlcombatweapon_shared.h"
#include "c_basehlcombatweapon.h"
#include "hudelement.h"
#include "vgui_controls/Panel.h"
#include <vgui/IScheme.h>
#include <vgui/ISurface.h>
#include <vgui_controls/Controls.h>

//-----------------------------------------------------------------------------
// Scope Reticle Type Identifiers (must match INSScopeType_t on server)
//-----------------------------------------------------------------------------
enum INSScopeType_t
{
    INS_SCOPE_NONE = 0,
    INS_SCOPE_L42A1,
    INS_SCOPE_M14,
    INS_SCOPE_SVD
};

//-----------------------------------------------------------------------------
// Client Base Class: C_WeaponINSBase
//-----------------------------------------------------------------------------
class C_WeaponINSBase : public C_HLSelectFireMachineGun
{
    DECLARE_CLASS(C_WeaponINSBase, C_HLSelectFireMachineGun);
    DECLARE_CLIENTCLASS();

public:
    C_WeaponINSBase();

    // Server (server/hlz/insurgency_weapons.cpp) drives all Insurgency animations,
    // firing, reloading, and ironsights. Suppress client prediction so CBaseHLCombatWeapon
    // does not force ACT_VM_IDLE and snap ironsights back to the hipfire corner.
    virtual bool ShouldPredict(void) { return false; }
    virtual void ItemPostFrame(void) {}
    virtual void PrimaryAttack(void) {}
    virtual void SecondaryAttack(void) {}
    virtual bool Reload(void) { return false; }
    virtual void WeaponIdle(void) {}
    virtual void AddViewKick(void) {}

    virtual void OverrideMouseInput(float* x, float* y);
    virtual bool ShouldDrawCrosshair(void);
    virtual void AddViewmodelBob(CBaseViewModel* viewmodel, Vector& origin, QAngle& angles);

    bool    m_bIronSights;
    float   m_flBobSway;
    float   m_flMouseSensitivity;
    int     m_nScopeAlpha;
    int     m_iScopeType;
    float   m_flIronBlend;
};

//-----------------------------------------------------------------------------
// Client Base Classes for Shotgun & Grenade Weapon Families
//-----------------------------------------------------------------------------
class C_WeaponINSShotgunBase : public C_WeaponINSBase
{
public:
    DECLARE_CLASS(C_WeaponINSShotgunBase, C_WeaponINSBase);
    DECLARE_CLIENTCLASS();
};

class C_WeaponINSGrenadeBase : public C_WeaponINSBase
{
public:
    DECLARE_CLASS(C_WeaponINSGrenadeBase, C_WeaponINSBase);
    DECLARE_CLIENTCLASS();
};

//-----------------------------------------------------------------------------
// Scope & Live Viewmodel Positioning Editor HUD Element
//-----------------------------------------------------------------------------
class CHudINSScope : public CHudElement, public vgui::Panel
{
    DECLARE_CLASS_SIMPLE(CHudINSScope, vgui::Panel);

public:
    CHudINSScope(const char* pElementName);
    virtual void Init(void);
    virtual void VidInit(void);
    virtual bool ShouldDraw(void);
    virtual void Paint(void);

private:
    int         m_nTexL42A1;
    int         m_nTexM14;
    int         m_nTexSVD;
    int         m_nTexBlack;
    vgui::HFont m_hEditFont;
};

#endif // C_INSURGENCY_WEAPONS_H
