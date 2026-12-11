//=============================================================================
// INSURGENCY: MODERN INFANTRY COMBAT -> ENTROPY: ZERO 2 (SOURCE 2013 SP)
// UNIFIED C++ PORT BUNDLE (22 SWEPs, 5 Entities, Client Stubs, Soundscripts, WeaponData)
//=============================================================================
//
// Target Architecture : Entropy: Zero 2 / Mapbase (Source SDK 2013 Singleplayer)
// Base Weapon Classes : CHLSelectFireMachineGun -> CBaseHLCombatWeapon
// Ammo Policy         : Strictly uses existing EZ2 CSS & HL2 ammo definitions
//                       ("45acp", "9mm", "556mm", "762mm", "Buckshot",
//                        "SMG1_Grenade", "RPG_Round", "Grenade").
//                       NO custom Lua ammo registrations are emitted.
//
// TABLE OF CONTENTS:
//   SECTION 0 : Integration Header, Activity Aliases & EZ2 Ammo Mapping Macros
//   SECTION 1 : Shared Base Classes & Client 2D Scope HUD
//   SECTION 2 : Projectile & Grenade Entities (5 Classes)
//   SECTION 3 : Firearm & Launcher SWEP Classes (19 Classes)
//               3A. Pistols (1911, M9, Makarov)
//               3B. Assault & Battle Rifles (AK-47, AKS-74U, L1A1/FN FAL, M16A4,
//                   M16A4 M203, M4A1 Aimpoint, M4A1 Vert Grip, SKS)
//               3C. Light Machine Guns (M249 SAW, RPK-74)
//               3D. Shotguns (M1014, TOZ)
//               3E. Precision & Scoped Rifles (L42A1, M14 DMR, SVD)
//               3F. Anti-Armor Launcher (RPG-7)
//   SECTION 4 : Throwable Grenade SWEP Classes (M18, M67, RGD-5)
//   SECTION 5 : Client Weapon Stubs (c_weapon__stubs_hl2.cpp)
//   SECTION 6 : Source Soundscripts (scripts/game_sounds_ins.txt - 17 Modules)
//   SECTION 7 : Weapon Data Scripts (scripts/weapon_ins_*.txt - 22 Files)
//=============================================================================


//=============================================================================
// SECTION 0: INTEGRATION HEADER, ACTIVITY ALIASES & EZ2 AMMO MAPPING MACROS
//=============================================================================
// Add this file to both server_ez2 and client_ez2 projects as insurgency_weapons.cpp.
// Register "game_sounds_ins.txt" and "game_sounds_t72.txt" in scripts/game_sounds_manifest.txt.

#include "cbase.h"

#ifndef CLIENT_DLL
#include "basehlcombatweapon.h"
#include "npcevent.h"
#include "basecombatcharacter.h"
#include "ai_basenpc.h"
#include "player.h"
#include "hl2_player.h"
#include "game.h"
#include "in_buttons.h"
#include "ai_memory.h"
#include "soundent.h"
#include "rumble_shared.h"
#include "gamestats.h"
#include "te_effect_dispatch.h"
#include "smoke_trail.h"
#include "explode.h"
#include "vphysics_interface.h"
#include "engine/IEngineSound.h"
#else
#include "c_weapon__stubs.h"
#include "basehlcombatweapon_shared.h"
#include "c_basehlcombatweapon.h"
#include "hudelement.h"
#include "hud_macros.h"
#include "iclientmode.h"
#include "vgui/ISurface.h"
#include "vgui_controls/Panel.h"
#include <vgui/IScheme.h>
#include <vgui_controls/Controls.h>
#include "hud.h"
#include <Color.h>
#include "mathlib/vmatrix.h"
#include "filesystem.h"
#include "KeyValues.h"
#endif

// memdbgon must be the last include file in a .cpp file!
#include "tier0/memdbgon.h"

// ----------------------------------------------------------------------------
// 0.1 Native EZ2 CSS & HL2 Ammo Mapping (Configurable Macros)
// ----------------------------------------------------------------------------
// Re-uses existing EZ2 ammodef registrations from hl2_gamerules.cpp / css_weapons.
#define INS_AMMO_45ACP          "45acp"         // weapon_ins_1911
#define INS_AMMO_9MM            "9mm"           // weapon_ins_m9, weapon_ins_makarov
#define INS_AMMO_556MM          "556mm"         // M4, M4Med, M16A4, M16M203, M249, AKS74U
#define INS_AMMO_762MM          "762mm"         // AK47, RPK, SKS, FNFAL, M14, SVD, L42A1
#define INS_AMMO_BUCKSHOT       "Buckshot"      // weapon_ins_m1014, weapon_ins_toz
#define INS_AMMO_SMG1_GRENADE   "SMG1_Grenade"  // weapon_ins_m16m203 (Secondary)
#define INS_AMMO_RPG_ROUND      "RPG_Round"     // weapon_ins_rpg7
#define INS_AMMO_GRENADE        "Grenade"       // weapon_ins_m18, weapon_ins_m67, weapon_ins_rgd5

// ----------------------------------------------------------------------------
// 0.2 Walk Speed Constants (Matching Garry's Mod SetWalkSpeed 100 / 200)
// ----------------------------------------------------------------------------
#define INS_SPEED_NORMAL        200.0f
#define INS_SPEED_IRONSIGHT     100.0f

// ----------------------------------------------------------------------------
// 0.3 Scope Reticle Type Identifiers
// ----------------------------------------------------------------------------
enum INSScopeType_t
{
    INS_SCOPE_NONE = 0,
    INS_SCOPE_L42A1,
    INS_SCOPE_M14,
    INS_SCOPE_SVD
};

// ----------------------------------------------------------------------------
// 0.4 Activity Aliases / Guards for Viewmodel Sequences
// ----------------------------------------------------------------------------
// If your mod's ai_activity.h omits extended VM sequence enums used by the
// Insurgency: MIC viewmodels, map them cleanly or add them to activitylist.cpp.
#ifndef ACT_VM_PRIMARYATTACK_1
#define ACT_VM_PRIMARYATTACK_1              ACT_VM_RECOIL1
#endif
#ifndef ACT_VM_PRIMARYATTACK_2
#define ACT_VM_PRIMARYATTACK_2              ACT_VM_RECOIL2
#endif
#ifndef ACT_VM_PRIMARYATTACK_3
#define ACT_VM_PRIMARYATTACK_3              ACT_VM_RECOIL3
#endif
#ifndef ACT_VM_PRIMARYATTACK_4
#define ACT_VM_PRIMARYATTACK_4              ACT_VM_SECONDARYATTACK
#endif
#ifndef ACT_VM_PRIMARYATTACK_DEPLOYED_1
#define ACT_VM_PRIMARYATTACK_DEPLOYED_1     ACT_VM_PRIMARYATTACK_DEPLOYED
#endif
#ifndef ACT_VM_PRIMARYATTACK_DEPLOYED_2
#define ACT_VM_PRIMARYATTACK_DEPLOYED_2     ACT_VM_PRIMARYATTACK_DEPLOYED
#endif
#ifndef ACT_VM_PRIMARYATTACK_DEPLOYED_3
#define ACT_VM_PRIMARYATTACK_DEPLOYED_3     ACT_VM_PRIMARYATTACK_DEPLOYED
#endif
#ifndef ACT_VM_PRIMARYATTACK_DEPLOYED_5
#define ACT_VM_PRIMARYATTACK_DEPLOYED_5     ACT_VM_PRIMARYATTACK_DEPLOYED
#endif
#ifndef ACT_VM_DRYFIRE_LEFT
#define ACT_VM_DRYFIRE_LEFT                 ACT_VM_DRYFIRE
#endif
#ifndef ACT_VM_SPRINT_IDLE
#define ACT_VM_SPRINT_IDLE                  ACT_VM_SPRINT_ENTER
#endif
#ifndef ACT_VM_SPRINT_LEAVE
#define ACT_VM_SPRINT_LEAVE                 ACT_VM_IDLE_LOWERED
#endif
#ifndef ACT_VM_IDLE_DEPLOYED_1
#define ACT_VM_IDLE_DEPLOYED_1              ACT_VM_IDLE_DEPLOYED
#endif
#ifndef ACT_VM_IDLE_DEPLOYED_2
#define ACT_VM_IDLE_DEPLOYED_2              ACT_VM_IDLE_DEPLOYED
#endif
#ifndef ACT_VM_DEPLOY_1
#define ACT_VM_DEPLOY_1                     ACT_VM_DEPLOY
#endif
#ifndef ACT_VM_DEPLOY_2
#define ACT_VM_DEPLOY_2                     ACT_VM_DEPLOY
#endif
#ifndef ACT_VM_UNDEPLOY_1
#define ACT_VM_UNDEPLOY_1                   ACT_VM_UNDEPLOY
#endif
#ifndef ACT_VM_UNDEPLOY_2
#define ACT_VM_UNDEPLOY_2                   ACT_VM_UNDEPLOY
#endif
#ifndef ACT_VM_DRAW_DEPLOYED
#define ACT_VM_DRAW_DEPLOYED                ACT_VM_DRAW
#endif
#ifndef ACT_VM_RELOAD_DEPLOYED
#define ACT_VM_RELOAD_DEPLOYED              ACT_VM_RELOAD
#endif


#ifndef CLIENT_DLL

//=============================================================================
// SECTION 1: SHARED BASE CLASSES & MECHANICS (SERVER)
//=============================================================================

// Helper for random float spread within [-r, r]
static inline float INSRandRange( float flMin, float flMax )
{
    return random->RandomFloat( flMin, flMax );
}

// Helper for toggling first-person viewmodel visibility when scoped
static inline void INSSetViewModelVisible( CBasePlayer *pPlayer, bool bVisible )
{
    if ( !pPlayer )
        return;
    CBaseViewModel *pVM = pPlayer->GetViewModel();
    if ( pVM )
    {
        if ( bVisible )
            pVM->RemoveEffects( EF_NODRAW );
        else
            pVM->AddEffects( EF_NODRAW );
    }
}

//-----------------------------------------------------------------------------
// Purpose: Spec descriptor struct defining per-weapon Insurgency parameters
//-----------------------------------------------------------------------------
struct INSWeaponConfig_t
{
    const char  *pszPrintName;
    const char  *pszViewModel;
    const char  *pszWorldModel;
    const char  *pszPrimaryAmmo;
    const char  *pszSecondaryAmmo;
    const char  *pszSingleSound;
    const char  *pszEchoSound;
    const char  *pszEmptySound;

    int         iSlot;
    int         iWeight;
    int         iClipSize;
    int         iDefaultClip;
    int         iNumShots;
    float       flDamage;
    float       flDelay;
    float       flSpreadHip;
    float       flSpreadIron;
    float       flForce;
    bool        bAutomatic;
    bool        bSelectFire;        // +USE + +RELOAD toggles FireMode
    bool        bThreeRoundBurst;   // True on M16A4 / M16M203

    float       flFirstDrawTime;
    float       flDrawTime;
    float       flReloadTime;
    float       flReloadEmptyTime;
    bool        bEmptyReloadOnly;   // SKS, RPG-7

    float       flIronFOV;
    float       flScopeFOV;         // 0 if not a 2D scoped rifle
    INSScopeType_t eScopeType;
    bool        bUnscopeOnFire;     // True on bolt-action L42A1

    float       flEyeKickPitch;     // SetEyeAngles pitch delta (negative = up)
    float       flEyeKickYaw;       // +/- random yaw delta
    float       flViewPunchPitch;   // ViewPunch pitch delta (0 = none)
    float       flViewPunchYaw;     // +/- random yaw delta

    bool        bUsesDrawEmpty;
    bool        bUsesIronDryfire;   // ACT_VM_DRYFIRE_LEFT when m_bIronSights
    bool        bUsesHipDryfireAnim;// True for most rifles/pistols; false on AKS74U? (AKS74U uses hip dryfire only)
    bool        bHasDryfireAnim;    // False on M249, RPK, M1014, SVD, RPG7
    bool        bEmptyFireAnim;     // True if last round plays ACT_VM_PRIMARYATTACK_EMPTY
    bool        bSprintEmptyAlt;    // True if clip <= 0 plays ACT_VM_SPRINT_LEAVE when sprinting
};

//-----------------------------------------------------------------------------
// Base Class: CWeaponINSBase
//-----------------------------------------------------------------------------
class CWeaponINSBase : public CHLSelectFireMachineGun
{
    DECLARE_CLASS( CWeaponINSBase, CHLSelectFireMachineGun );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();

public:
    CWeaponINSBase();

    virtual const INSWeaponConfig_t &GetINSConfig() const = 0;

    virtual void    Spawn( void );
    virtual void    Precache( void );
    virtual bool    Deploy( void );
    virtual bool    Holster( CBaseCombatWeapon *pSwitchingTo = NULL );
    virtual void    Drop( const Vector &vecVelocity );

    virtual void    ItemPostFrame( void );
    virtual void    PrimaryAttack( void );
    virtual void    SecondaryAttack( void );
    virtual bool    Reload( void );
    virtual void    WeaponIdle( void );

    virtual float   GetFireRate( void ) { return GetINSConfig().flDelay; }
    virtual const Vector &GetBulletSpread( void );
    virtual void    AddViewKick( void ) {} // Handled explicitly in ShootEffects()

    virtual bool    IsIronsighted( void ) const { return m_bIronSights; }
    virtual float   GetBobSwayScale( void ) const { return m_flBobSway; }

protected:
    virtual void    FirePrimaryBullet( CBasePlayer *pPlayer );
    virtual void    PlayDryFire( CBasePlayer *pPlayer );
    virtual void    ShootEffects( CBasePlayer *pPlayer );
    virtual void    FinishReloadCustom( void );
    virtual void    ToggleFireMode( CBasePlayer *pPlayer );
    virtual void    SetIronsights( bool bEnable, CBasePlayer *pPlayer );
    virtual void    EnterSprint( CBasePlayer *pPlayer );
    virtual void    LeaveSprint( CBasePlayer *pPlayer );
    virtual void    UpdateWalkSprintBob( CBasePlayer *pPlayer );
    virtual void    UpdateIdleAnimation( CBasePlayer *pPlayer );
    virtual void    HandleReloadTimer( CBasePlayer *pPlayer );
    virtual void    HandleBurstThink( CBasePlayer *pPlayer );
    virtual void    EmitINSSound( CBasePlayer *pPlayer, const char *pszSoundName );
    virtual void    OnPostFireRound( CBasePlayer *pPlayer ) {}
    virtual void    OnReloadMidpoint( CBasePlayer *pPlayer ) {}

    bool            PlayViewModelAnimWithFallback( Activity iActivity, const char * const *ppszSeqFallbacks, int nFallbacks );
    bool            PlayIronsightIdleAnim( void );
    bool            PlayIronsightFireAnim( int nRecoilStage );
    float           GetActiveViewModelDuration( void );

    // Networked variables synced to client HUD / sensitivity
    CNetworkVar( bool,  m_bIronSights );
    CNetworkVar( float, m_flBobSway );
    CNetworkVar( float, m_flMouseSensitivity );
    CNetworkVar( int,   m_nScopeAlpha );
    CNetworkVar( int,   m_iScopeType );

    // Server-side state machines mirroring Lua SWEP fields
    bool    m_bFirstTime;
    bool    m_bReloading;
    int     m_iReloadStage;     // 0=none, 1=reloading, 2=special/interrupted, 3=finish
    float   m_flReloadingTimer;
    bool    m_bSprinting;
    int     m_iBobStage;
    float   m_flBobTimer;
    int     m_iRecoilStage;
    float   m_flRecoilTimer;
    bool    m_bIdleQueued;
    float   m_flIdleTimer;
    int     m_iFireMode;        // 0 = primary mode (Auto or Burst), 1 = Semi
    float   m_flFireModeTimer;
    int     m_iBurstStage;      // 0 = idle, 1 = shot 2 pending, 2 = shot 3 pending
    float   m_flBurstTimer;
    float   m_flIronTimer;
    bool    m_bScopedIn;
    bool    m_bAutomaticActive;
    Vector  m_vecDynamicSpread;
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSBase, DT_WeaponINSBase )
    SendPropBool( SENDINFO( m_bIronSights ) ),
    SendPropFloat( SENDINFO( m_flBobSway ) ),
    SendPropFloat( SENDINFO( m_flMouseSensitivity ) ),
    SendPropInt( SENDINFO( m_nScopeAlpha ), 9, SPROP_UNSIGNED ),
    SendPropInt( SENDINFO( m_iScopeType ), 4, SPROP_UNSIGNED ),
END_SEND_TABLE()

BEGIN_DATADESC( CWeaponINSBase )
    DEFINE_FIELD( m_bIronSights,        FIELD_BOOLEAN ),
    DEFINE_FIELD( m_flBobSway,          FIELD_FLOAT ),
    DEFINE_FIELD( m_flMouseSensitivity, FIELD_FLOAT ),
    DEFINE_FIELD( m_nScopeAlpha,        FIELD_INTEGER ),
    DEFINE_FIELD( m_iScopeType,         FIELD_INTEGER ),
    DEFINE_FIELD( m_bFirstTime,         FIELD_BOOLEAN ),
    DEFINE_FIELD( m_bReloading,         FIELD_BOOLEAN ),
    DEFINE_FIELD( m_iReloadStage,       FIELD_INTEGER ),
    DEFINE_FIELD( m_flReloadingTimer,   FIELD_TIME ),
    DEFINE_FIELD( m_bSprinting,         FIELD_BOOLEAN ),
    DEFINE_FIELD( m_iBobStage,          FIELD_INTEGER ),
    DEFINE_FIELD( m_flBobTimer,         FIELD_TIME ),
    DEFINE_FIELD( m_iRecoilStage,       FIELD_INTEGER ),
    DEFINE_FIELD( m_flRecoilTimer,      FIELD_TIME ),
    DEFINE_FIELD( m_bIdleQueued,        FIELD_BOOLEAN ),
    DEFINE_FIELD( m_flIdleTimer,        FIELD_TIME ),
    DEFINE_FIELD( m_iFireMode,          FIELD_INTEGER ),
    DEFINE_FIELD( m_flFireModeTimer,    FIELD_TIME ),
    DEFINE_FIELD( m_iBurstStage,        FIELD_INTEGER ),
    DEFINE_FIELD( m_flBurstTimer,       FIELD_TIME ),
    DEFINE_FIELD( m_flIronTimer,        FIELD_TIME ),
    DEFINE_FIELD( m_bScopedIn,          FIELD_BOOLEAN ),
    DEFINE_FIELD( m_bAutomaticActive,   FIELD_BOOLEAN ),
    DEFINE_FIELD( m_vecDynamicSpread,   FIELD_VECTOR ),
END_DATADESC()

//-----------------------------------------------------------------------------
CWeaponINSBase::CWeaponINSBase()
{
    m_bFirstTime        = true;
    m_bIronSights       = false;
    m_flBobSway         = 1.0f;
    m_flMouseSensitivity = 1.0f;
    m_nScopeAlpha       = 0;
    m_iScopeType        = INS_SCOPE_NONE;
    m_bReloading        = false;
    m_iReloadStage      = 0;
    m_flReloadingTimer  = 0.0f;
    m_bSprinting        = false;
    m_iBobStage         = 0;
    m_flBobTimer        = 0.0f;
    m_iRecoilStage      = 0;
    m_flRecoilTimer     = 0.0f;
    m_bIdleQueued       = false;
    m_flIdleTimer       = 0.0f;
    m_iFireMode         = 0;
    m_flFireModeTimer   = 0.0f;
    m_iBurstStage       = 0;
    m_flBurstTimer      = 0.0f;
    m_flIronTimer       = 0.0f;
    m_bScopedIn         = false;
    m_bAutomaticActive  = false;
    m_bAltFiresUnderwater = true;
    m_fMinRange1        = 0.0f;
    m_fMaxRange1        = 2400.0f;
}

//-----------------------------------------------------------------------------
void CWeaponINSBase::Spawn( void )
{
    const INSWeaponConfig_t &cfg = GetINSConfig();
    m_bFirstTime       = true;
    m_bAutomaticActive = cfg.bAutomatic;
    m_iScopeType       = cfg.eScopeType;

    BaseClass::Spawn();

    if ( cfg.iClipSize > 0 )
    {
        m_iClip1 = cfg.iDefaultClip;
    }
}

//-----------------------------------------------------------------------------
void CWeaponINSBase::Precache( void )
{
    const INSWeaponConfig_t &cfg = GetINSConfig();
    if ( cfg.pszViewModel && cfg.pszViewModel[0] )
        PrecacheModel( cfg.pszViewModel );
    if ( cfg.pszWorldModel && cfg.pszWorldModel[0] )
        PrecacheModel( cfg.pszWorldModel );

    if ( cfg.pszSingleSound && cfg.pszSingleSound[0] )
        PrecacheScriptSound( cfg.pszSingleSound );
    if ( cfg.pszEchoSound && cfg.pszEchoSound[0] )
        PrecacheScriptSound( cfg.pszEchoSound );
    if ( cfg.pszEmptySound && cfg.pszEmptySound[0] )
        PrecacheScriptSound( cfg.pszEmptySound );

    PrecacheScriptSound( "Universal_INS.IronIn" );
    PrecacheScriptSound( "Universal_INS.IronOut" );
    PrecacheScriptSound( "Universal_INS.Draw" );

    BaseClass::Precache();
}

//-----------------------------------------------------------------------------
void CWeaponINSBase::EmitINSSound( CBasePlayer *pPlayer, const char *pszSoundName )
{
    if ( !pszSoundName || !pszSoundName[0] )
        return;

    CBaseEntity *pEmitter = pPlayer ? (CBaseEntity *)pPlayer : (CBaseEntity *)this;
    CPASAttenuationFilter filter( pEmitter, pszSoundName );
    CBaseEntity::EmitSound( filter, pEmitter->entindex(), pszSoundName );
}

//-----------------------------------------------------------------------------
const Vector &CWeaponINSBase::GetBulletSpread( void )
{
    const INSWeaponConfig_t &cfg = GetINSConfig();
    float flSpread = m_bIronSights ? cfg.flSpreadIron : cfg.flSpreadHip;
    m_vecDynamicSpread.Init( flSpread, flSpread, 0.0f );
    return m_vecDynamicSpread;
}

//-----------------------------------------------------------------------------
bool CWeaponINSBase::Deploy( void )
{
    const INSWeaponConfig_t &cfg = GetINSConfig();
    CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );

    bool bSuccess = DefaultDeploy( (char *)cfg.pszViewModel, (char *)cfg.pszWorldModel,
                                   ACT_VM_DRAW, (char *)GetAnimPrefix() );
    if ( !bSuccess )
        return false;

    if ( m_bFirstTime )
    {
        SendWeaponAnim( ACT_DEPLOY );
        m_flNextPrimaryAttack   = gpGlobals->curtime + cfg.flFirstDrawTime;
        m_flNextSecondaryAttack = gpGlobals->curtime + cfg.flFirstDrawTime;
        m_flReloadingTimer      = gpGlobals->curtime + cfg.flFirstDrawTime;
        m_bFirstTime = false;
    }
    else
    {
        if ( cfg.bUsesDrawEmpty && m_iClip1 <= 0 )
            SendWeaponAnim( ACT_VM_DRAW_EMPTY );
        else
            SendWeaponAnim( ACT_VM_DRAW );

        m_flNextPrimaryAttack   = gpGlobals->curtime + cfg.flDrawTime;
        m_flNextSecondaryAttack = gpGlobals->curtime + cfg.flDrawTime;
        m_flReloadingTimer      = gpGlobals->curtime + cfg.flDrawTime;
    }

    m_bIronSights       = false;
    m_bScopedIn         = false;
    m_flIronTimer       = gpGlobals->curtime;
    m_bReloading        = false;
    m_iReloadStage      = 0;
    m_bSprinting        = false;
    m_iBobStage         = 0;
    m_flBobTimer        = gpGlobals->curtime;
    m_bIdleQueued       = true;
    m_flIdleTimer       = gpGlobals->curtime + SequenceDuration();
    m_iBurstStage       = 0;
    m_flBurstTimer      = gpGlobals->curtime;
    m_flFireModeTimer   = gpGlobals->curtime + 1.0f;
    m_flBobSway         = 1.0f;
    m_flMouseSensitivity = 1.0f;
    m_nScopeAlpha       = 0;

    if ( pPlayer )
    {
        pPlayer->SetMaxSpeed( INS_SPEED_NORMAL );
        pPlayer->SetFOV( this, 0, 0.2f );
        INSSetViewModelVisible( pPlayer, true );
        OnPostFireRound( pPlayer ); // Syncs M249 belt bodygroup on draw
    }

    return true;
}

//-----------------------------------------------------------------------------
bool CWeaponINSBase::Holster( CBaseCombatWeapon *pSwitchingTo )
{
    m_bIronSights       = false;
    m_bScopedIn         = false;
    m_flIronTimer       = gpGlobals->curtime;
    m_bReloading        = false;
    m_iReloadStage      = 0;
    m_flReloadingTimer  = gpGlobals->curtime;
    m_bSprinting        = false;
    m_iBobStage         = 0;
    m_flBobTimer        = gpGlobals->curtime;
    m_bIdleQueued       = false;
    m_flIdleTimer       = gpGlobals->curtime;
    m_iBurstStage       = 0;
    m_flBurstTimer      = gpGlobals->curtime;
    m_flFireModeTimer   = gpGlobals->curtime;
    m_flBobSway         = 1.0f;
    m_flMouseSensitivity = 1.0f;
    m_nScopeAlpha       = 0;

    CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
    if ( pPlayer )
    {
        pPlayer->SetMaxSpeed( INS_SPEED_NORMAL );
        pPlayer->SetFOV( this, 0, 0.2f );
        INSSetViewModelVisible( pPlayer, true );
    }

    return BaseClass::Holster( pSwitchingTo );
}

//-----------------------------------------------------------------------------
void CWeaponINSBase::Drop( const Vector &vecVelocity )
{
    CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
    if ( pPlayer )
    {
        pPlayer->SetMaxSpeed( INS_SPEED_NORMAL );
        pPlayer->SetFOV( this, 0, 0.0f );
        INSSetViewModelVisible( pPlayer, true );
    }
    BaseClass::Drop( vecVelocity );
}

//-----------------------------------------------------------------------------
void CWeaponINSBase::PlayDryFire( CBasePlayer *pPlayer )
{
    const INSWeaponConfig_t &cfg = GetINSConfig();
    EmitINSSound( pPlayer, cfg.pszEmptySound );

    if ( cfg.bHasDryfireAnim )
    {
        if ( m_bIronSights && cfg.bUsesIronDryfire )
            SendWeaponAnim( ACT_VM_DRYFIRE_LEFT );
        else if ( !m_bIronSights || !cfg.bUsesIronDryfire )
            SendWeaponAnim( ACT_VM_DRYFIRE );
    }

    m_flNextPrimaryAttack = gpGlobals->curtime + 0.2f;
    m_bIdleQueued = true;
    m_flIdleTimer = gpGlobals->curtime + SequenceDuration();
}

//-----------------------------------------------------------------------------
void CWeaponINSBase::FirePrimaryBullet( CBasePlayer *pPlayer )
{
    const INSWeaponConfig_t &cfg = GetINSConfig();

    FireBulletsInfo_t info;
    info.m_iShots       = cfg.iNumShots;
    info.m_vecSrc       = pPlayer->Weapon_ShootPosition();
    info.m_vecDirShooting = pPlayer->GetAutoaimVector( AUTOAIM_SCALE_DEFAULT );
    info.m_vecSpread    = GetBulletSpread();
    info.m_flDistance   = MAX_TRACE_LENGTH;
    info.m_iAmmoType    = m_iPrimaryAmmoType;
    info.m_iTracerFreq  = 1;
    info.m_flDamage     = cfg.flDamage;
    info.m_iPlayerDamage = (int)cfg.flDamage;
    info.m_pAttacker    = pPlayer;

    pPlayer->FireBullets( info );
}

//-----------------------------------------------------------------------------
void CWeaponINSBase::ShootEffects( CBasePlayer *pPlayer )
{
    const INSWeaponConfig_t &cfg = GetINSConfig();

    EmitINSSound( this->GetOwner() ? ToBasePlayer( GetOwner() ) : NULL, cfg.pszSingleSound );
    EmitINSSound( pPlayer, cfg.pszEchoSound );

    // Viewmodel recoil sequence cycling (matches Lua Recoil = 0 / 1 / 2)
    if ( m_iClip1 <= 1 && cfg.bEmptyFireAnim )
    {
        if ( m_bIronSights )
        {
            static const char * const s_pIronFireEmptySeqs[] = { "iron_fire_empty", "iron_shoot_empty", "fire_iron_empty" };
            if ( !PlayViewModelAnimWithFallback( ACT_VM_PRIMARYATTACK_DEPLOYED_EMPTY, s_pIronFireEmptySeqs, ARRAYSIZE( s_pIronFireEmptySeqs ) ) )
            {
                PlayIronsightFireAnim( m_iRecoilStage );
            }
        }
        else
        {
            SendWeaponAnim( ACT_VM_PRIMARYATTACK_EMPTY );
        }
    }
    else
    {
        if ( !m_bIronSights )
        {
            if ( m_iRecoilStage == 0 )
            {
                SendWeaponAnim( ACT_VM_PRIMARYATTACK );
                m_iRecoilStage = 1;
            }
            else if ( m_iRecoilStage == 1 )
            {
                SendWeaponAnim( ACT_VM_PRIMARYATTACK_1 );
                m_iRecoilStage = 2;
            }
            else
            {
                SendWeaponAnim( ACT_VM_PRIMARYATTACK_2 );
            }
        }
        else
        {
            PlayIronsightFireAnim( m_iRecoilStage );
            if ( m_iRecoilStage == 0 )
                m_iRecoilStage = 1;
            else if ( m_iRecoilStage == 1 )
                m_iRecoilStage = 2;
        }
        m_flRecoilTimer = gpGlobals->curtime + cfg.flDelay * 2.0f;
    }

    pPlayer->SetAnimation( PLAYER_ATTACK1 );
    pPlayer->DoMuzzleFlash();
    pPlayer->SetMuzzleFlashTime( gpGlobals->curtime + 0.5f );

    // Eye angle kick (mirrors Owner:SetEyeAngles)
    if ( cfg.flEyeKickPitch != 0.0f || cfg.flEyeKickYaw != 0.0f )
    {
        QAngle angEye = pPlayer->EyeAngles();
        angEye.x += cfg.flEyeKickPitch;
        angEye.y += INSRandRange( -cfg.flEyeKickYaw, cfg.flEyeKickYaw );
        pPlayer->SnapEyeAngles( angEye );
    }

    // ViewPunch kick (mirrors ViewPunchReset + ViewPunch)
    if ( cfg.flViewPunchPitch != 0.0f || cfg.flViewPunchYaw != 0.0f )
    {
        pPlayer->ViewPunchReset();
        pPlayer->ViewPunch( QAngle( cfg.flViewPunchPitch,
                                    INSRandRange( -cfg.flViewPunchYaw, cfg.flViewPunchYaw ),
                                    0.0f ) );
    }

    CSoundEnt::InsertSound( SOUND_COMBAT | SOUND_CONTEXT_GUNFIRE, GetAbsOrigin(),
                            SOUNDENT_VOLUME_MACHINEGUN, 0.2f, pPlayer );
}

//-----------------------------------------------------------------------------
void CWeaponINSBase::PrimaryAttack( void )
{
    CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
    if ( !pPlayer )
        return;

    if ( m_bReloading || m_iReloadStage != 0 )
        return;
    if ( m_bSprinting )
        return;

    const INSWeaponConfig_t &cfg = GetINSConfig();

    if ( m_iClip1 <= 0 || ( !m_bFiresUnderwater && pPlayer->GetWaterLevel() == 3 ) )
    {
        PlayDryFire( pPlayer );
        return;
    }

    FirePrimaryBullet( pPlayer );
    ShootEffects( pPlayer );

    m_iClip1 -= 1;
    OnPostFireRound( pPlayer );

    if ( cfg.bThreeRoundBurst && m_iFireMode == 0 )
    {
        if ( m_iBurstStage == 0 )
        {
            m_flNextPrimaryAttack   = gpGlobals->curtime + cfg.flDelay * 6.0f;
            m_flNextSecondaryAttack = gpGlobals->curtime + cfg.flDelay * 6.0f;
            m_iBurstStage           = 1;
            m_flBurstTimer          = gpGlobals->curtime + cfg.flDelay;
        }
    }
    else
    {
        m_flNextPrimaryAttack   = gpGlobals->curtime + cfg.flDelay;
        m_flNextSecondaryAttack = gpGlobals->curtime + cfg.flDelay;
    }

    // Bolt-action unscope on fire (L42A1)
    if ( cfg.bUnscopeOnFire && m_bIronSights )
    {
        pPlayer->SetFOV( this, 0, 0.2f );
        pPlayer->SetMaxSpeed( INS_SPEED_NORMAL );
        INSSetViewModelVisible( pPlayer, true );
        m_bIronSights        = false;
        m_bScopedIn          = false;
        m_flMouseSensitivity = 1.0f;
        m_nScopeAlpha        = 0;
        m_flBobSway          = 1.0f;
    }

    m_bIdleQueued = true;
    m_flIdleTimer = gpGlobals->curtime + GetActiveViewModelDuration();
    gamestats->Event_WeaponFired( pPlayer, true, GetClassname() );
}

//-----------------------------------------------------------------------------
float CWeaponINSBase::GetActiveViewModelDuration( void )
{
    CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
    CBaseViewModel *pVM = pPlayer ? pPlayer->GetViewModel( m_nViewModelIndex ) : NULL;
    if ( pVM )
        return pVM->SequenceDuration();
    return SequenceDuration();
}

//-----------------------------------------------------------------------------
bool CWeaponINSBase::PlayViewModelAnimWithFallback( Activity iActivity, const char * const *ppszSeqFallbacks, int nFallbacks )
{
    CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
    CBaseViewModel *pVM = pPlayer ? pPlayer->GetViewModel( m_nViewModelIndex ) : NULL;
    if ( !pVM )
        return false;

    int nSeq = pVM->SelectWeightedSequence( iActivity );
    if ( nSeq != ACTIVITY_NOT_AVAILABLE )
    {
        return SendWeaponAnim( iActivity );
    }

    if ( ppszSeqFallbacks && nFallbacks > 0 )
    {
        for ( int i = 0; i < nFallbacks; ++i )
        {
            if ( !ppszSeqFallbacks[i] || !ppszSeqFallbacks[i][0] )
                continue;
            int nLookup = pVM->LookupSequence( ppszSeqFallbacks[i] );
            if ( nLookup >= 0 )
            {
                pVM->SendViewModelMatchingSequence( nLookup );
                SetWeaponIdleTime( gpGlobals->curtime + pVM->SequenceDuration( nLookup ) );
                return true;
            }
        }
    }
    return false;
}

//-----------------------------------------------------------------------------
bool CWeaponINSBase::PlayIronsightIdleAnim( void )
{
    CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
    CBaseViewModel *pVM = pPlayer ? pPlayer->GetViewModel( m_nViewModelIndex ) : NULL;
    if ( !pVM )
        return false;

    const INSWeaponConfig_t &cfg = GetINSConfig();
    int nHipIdleSeq = pVM->SelectWeightedSequence( ACT_VM_IDLE );

    Activity actIronIdle = ( cfg.bUsesDrawEmpty && m_iClip1 <= 0 ) ? ACT_VM_IDLE_DEPLOYED_EMPTY : ACT_VM_IDLE_DEPLOYED;
    int nSeq = pVM->SelectWeightedSequence( actIronIdle );
    if ( nSeq != ACTIVITY_NOT_AVAILABLE && nSeq != nHipIdleSeq )
    {
        return SendWeaponAnim( actIronIdle );
    }

    if ( actIronIdle == ACT_VM_IDLE_DEPLOYED_EMPTY )
    {
        int nFallbackAct = pVM->SelectWeightedSequence( ACT_VM_IDLE_DEPLOYED );
        if ( nFallbackAct != ACTIVITY_NOT_AVAILABLE && nFallbackAct != nHipIdleSeq )
        {
            return SendWeaponAnim( ACT_VM_IDLE_DEPLOYED );
        }
    }

    static const char * const s_pIronIdleEmptySeqs[] = { "iron_idle_empty", "idle_iron_empty", "iron_empty_idle" };
    static const char * const s_pIronIdleSeqs[] = {
        "iron_idle", "idle_iron", "idle_deployed", "deployed_idle",
        "aim_idle", "idle_aim", "sighted_idle", "idle_sighted", "iidle"
    };

    if ( cfg.bUsesDrawEmpty && m_iClip1 <= 0 )
    {
        for ( int i = 0; i < ARRAYSIZE( s_pIronIdleEmptySeqs ); ++i )
        {
            int nLookup = pVM->LookupSequence( s_pIronIdleEmptySeqs[i] );
            if ( nLookup >= 0 && nLookup != nHipIdleSeq )
            {
                pVM->SendViewModelMatchingSequence( nLookup );
                SetWeaponIdleTime( gpGlobals->curtime + pVM->SequenceDuration( nLookup ) );
                return true;
            }
        }
    }

    for ( int i = 0; i < ARRAYSIZE( s_pIronIdleSeqs ); ++i )
    {
        int nLookup = pVM->LookupSequence( s_pIronIdleSeqs[i] );
        if ( nLookup >= 0 && nLookup != nHipIdleSeq )
        {
            pVM->SendViewModelMatchingSequence( nLookup );
            SetWeaponIdleTime( gpGlobals->curtime + pVM->SequenceDuration( nLookup ) );
            return true;
        }
    }

    // No distinct ironsight idle sequence exists in this .mdl: hold the end of deploy/fire instead of reverting to ACT_VM_IDLE!
    SetWeaponIdleTime( gpGlobals->curtime + 10.0f );
    return false;
}

//-----------------------------------------------------------------------------
bool CWeaponINSBase::PlayIronsightFireAnim( int nRecoilStage )
{
    CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
    CBaseViewModel *pVM = pPlayer ? pPlayer->GetViewModel( m_nViewModelIndex ) : NULL;
    if ( !pVM )
        return false;

    int nHipFireSeq = pVM->SelectWeightedSequence( ACT_VM_PRIMARYATTACK );

    Activity actDesired = ACT_VM_PRIMARYATTACK_DEPLOYED;
    if ( nRecoilStage == 1 )
        actDesired = ACT_VM_PRIMARYATTACK_DEPLOYED_1;
    else if ( nRecoilStage >= 2 )
        actDesired = ACT_VM_PRIMARYATTACK_DEPLOYED_2;

    int nSeq = pVM->SelectWeightedSequence( actDesired );
    if ( nSeq != ACTIVITY_NOT_AVAILABLE && nSeq != nHipFireSeq )
    {
        return SendWeaponAnim( actDesired );
    }

    nSeq = pVM->SelectWeightedSequence( ACT_VM_PRIMARYATTACK_DEPLOYED );
    if ( nSeq != ACTIVITY_NOT_AVAILABLE && nSeq != nHipFireSeq )
    {
        return SendWeaponAnim( ACT_VM_PRIMARYATTACK_DEPLOYED );
    }

    static const char * const s_pIronFireSeqs[] = {
        "iron_fire", "iron_fire_1", "iron_fire_2", "iron_shoot", "fire_iron"
    };
    for ( int i = 0; i < ARRAYSIZE( s_pIronFireSeqs ); ++i )
    {
        int nLookup = pVM->LookupSequence( s_pIronFireSeqs[i] );
        if ( nLookup >= 0 && nLookup != nHipFireSeq )
        {
            pVM->SendViewModelMatchingSequence( nLookup );
            SetWeaponIdleTime( gpGlobals->curtime + pVM->SequenceDuration( nLookup ) );
            return true;
        }
    }

    SetWeaponIdleTime( gpGlobals->curtime + 10.0f );
    return false;
}

//-----------------------------------------------------------------------------
void CWeaponINSBase::SetIronsights( bool bEnable, CBasePlayer *pPlayer )
{
    const INSWeaponConfig_t &cfg = GetINSConfig();
    if ( bEnable == m_bIronSights )
        return;

    if ( bEnable )
    {
        static const char * const s_pDeployEmptySeqs[] = { "iron_in_empty", "idle_to_iron_empty", "iron_deploy_empty" };
        static const char * const s_pDeploySeqs[]      = { "iron_in", "idle_to_iron", "iron_deploy", "aim_in", "sighted_in" };

        bool bPlayedDeploy = false;
        if ( cfg.bUsesDrawEmpty && m_iClip1 <= 0 )
            bPlayedDeploy = PlayViewModelAnimWithFallback( ACT_VM_DEPLOY_EMPTY, s_pDeployEmptySeqs, ARRAYSIZE( s_pDeployEmptySeqs ) );
        if ( !bPlayedDeploy )
            bPlayedDeploy = PlayViewModelAnimWithFallback( ACT_VM_DEPLOY, s_pDeploySeqs, ARRAYSIZE( s_pDeploySeqs ) );

        m_bIronSights   = true;
        m_flIronTimer   = gpGlobals->curtime + 0.25f;
        m_bScopedIn     = false;
        m_flBobSway     = 0.1f;

        pPlayer->SetFOV( this, (int)cfg.flIronFOV, 0.2f );
        pPlayer->SetMaxSpeed( INS_SPEED_IRONSIGHT );

        if ( bPlayedDeploy )
        {
            m_bIdleQueued = true;
            m_flIdleTimer = gpGlobals->curtime + GetActiveViewModelDuration();
        }
        else
        {
            m_bIdleQueued = false;
            PlayIronsightIdleAnim();
        }
    }
    else
    {
        static const char * const s_pUndeployEmptySeqs[] = { "iron_out_empty", "iron_to_idle_empty", "iron_undeploy_empty" };
        static const char * const s_pUndeploySeqs[]      = { "iron_out", "iron_to_idle", "iron_undeploy", "aim_out", "sighted_out" };

        bool bPlayedUndeploy = false;
        if ( cfg.bUsesDrawEmpty && m_iClip1 <= 0 )
            bPlayedUndeploy = PlayViewModelAnimWithFallback( ACT_VM_UNDEPLOY_EMPTY, s_pUndeployEmptySeqs, ARRAYSIZE( s_pUndeployEmptySeqs ) );
        if ( !bPlayedUndeploy )
            bPlayedUndeploy = PlayViewModelAnimWithFallback( ACT_VM_UNDEPLOY, s_pUndeploySeqs, ARRAYSIZE( s_pUndeploySeqs ) );

        if ( !bPlayedUndeploy )
            SendWeaponAnim( ( cfg.bUsesDrawEmpty && m_iClip1 <= 0 ) ? ACT_VM_IDLE_EMPTY : ACT_VM_IDLE );

        m_bIronSights        = false;
        m_bScopedIn          = false;
        m_flBobSway          = 1.0f;
        m_flMouseSensitivity = 1.0f;
        m_nScopeAlpha        = 0;

        pPlayer->SetFOV( this, 0, 0.2f );
        pPlayer->SetMaxSpeed( INS_SPEED_NORMAL );
        INSSetViewModelVisible( pPlayer, true );

        m_bIdleQueued = bPlayedUndeploy;
        m_flIdleTimer = gpGlobals->curtime + GetActiveViewModelDuration();
    }

    m_flNextPrimaryAttack   = gpGlobals->curtime + 0.25f;
    m_flNextSecondaryAttack = gpGlobals->curtime + 0.25f;
}

//-----------------------------------------------------------------------------
void CWeaponINSBase::SecondaryAttack( void )
{
    CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
    if ( !pPlayer )
        return;
    if ( m_iBurstStage != 0 || m_bReloading || m_iReloadStage != 0 || m_bSprinting )
        return;

    SetIronsights( !m_bIronSights, pPlayer );
}

//-----------------------------------------------------------------------------
void CWeaponINSBase::ToggleFireMode( CBasePlayer *pPlayer )
{
    if ( m_flFireModeTimer > gpGlobals->curtime || m_bReloading || m_iBurstStage != 0 )
        return;

    SendWeaponAnim( m_bIronSights ? ACT_VM_PRIMARYATTACK_DEPLOYED_3 : ACT_VM_PRIMARYATTACK_3 );
    m_flNextPrimaryAttack   = gpGlobals->curtime + 0.5f;
    m_flNextSecondaryAttack = gpGlobals->curtime + 0.5f;
    m_flFireModeTimer       = gpGlobals->curtime + 0.5f;
    m_iFireMode             = ( m_iFireMode == 0 ) ? 1 : 0;

    if ( !GetINSConfig().bThreeRoundBurst )
        m_bAutomaticActive = ( m_iFireMode == 0 );

    m_bIdleQueued = true;
    m_flIdleTimer = gpGlobals->curtime + SequenceDuration();
}

//-----------------------------------------------------------------------------
bool CWeaponINSBase::Reload( void )
{
    CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
    if ( !pPlayer )
        return false;

    const INSWeaponConfig_t &cfg = GetINSConfig();

    // +USE + +RELOAD toggles FireMode on select-fire weapons
    if ( cfg.bSelectFire && ( pPlayer->m_nButtons & IN_USE ) )
    {
        ToggleFireMode( pPlayer );
        return false;
    }

    if ( m_bReloading || m_iReloadStage != 0 || m_iBurstStage != 0 )
        return false;
    if ( m_flReloadingTimer > gpGlobals->curtime )
        return false;

    if ( cfg.bEmptyReloadOnly && m_iClip1 > 0 )
        return false;
    if ( m_iClip1 >= cfg.iClipSize || pPlayer->GetAmmoCount( m_iPrimaryAmmoType ) <= 0 )
        return false;

    if ( m_iClip1 > 0 )
    {
        SendWeaponAnim( ACT_VM_RELOAD );
        m_flReloadingTimer = gpGlobals->curtime + cfg.flReloadTime;
    }
    else
    {
        SendWeaponAnim( cfg.bEmptyReloadOnly && cfg.flReloadEmptyTime <= 0.0f ? ACT_VM_RELOAD : ACT_VM_RELOAD_EMPTY );
        m_flReloadingTimer = gpGlobals->curtime + ( cfg.flReloadEmptyTime > 0.0f ? cfg.flReloadEmptyTime : cfg.flReloadTime );
    }

    pPlayer->SetAnimation( PLAYER_RELOAD );
    float flSeqDur = SequenceDuration();
    m_flNextPrimaryAttack   = gpGlobals->curtime + flSeqDur;
    m_flNextSecondaryAttack = gpGlobals->curtime + flSeqDur;

    m_bIronSights        = false;
    m_bScopedIn          = false;
    m_flIronTimer        = gpGlobals->curtime;
    m_bSprinting         = false;
    m_iBobStage          = 0;
    m_flBobTimer         = gpGlobals->curtime;
    m_bReloading         = true;
    m_iReloadStage       = 1;
    m_bIdleQueued        = true;
    m_flIdleTimer        = gpGlobals->curtime + flSeqDur;
    m_flBobSway          = 1.0f;
    m_flMouseSensitivity = 1.0f;
    m_nScopeAlpha        = 0;

    pPlayer->SetFOV( this, 0, 0.2f );
    pPlayer->SetMaxSpeed( INS_SPEED_NORMAL );
    INSSetViewModelVisible( pPlayer, true );
    return true;
}

//-----------------------------------------------------------------------------
void CWeaponINSBase::FinishReloadCustom( void )
{
    CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
    if ( !pPlayer )
        return;

    const INSWeaponConfig_t &cfg = GetINSConfig();
    int iAmmo = pPlayer->GetAmmoCount( m_iPrimaryAmmoType );
    int iNeeded = cfg.iClipSize - m_iClip1;

    if ( iAmmo >= iNeeded )
    {
        pPlayer->RemoveAmmo( iNeeded, m_iPrimaryAmmoType );
        m_iClip1 = cfg.iClipSize;
    }
    else
    {
        m_iClip1 += iAmmo;
        pPlayer->RemoveAmmo( iAmmo, m_iPrimaryAmmoType );
    }

    OnPostFireRound( pPlayer );
    m_bReloading   = false;
    m_iReloadStage = 0;
}

//-----------------------------------------------------------------------------
void CWeaponINSBase::HandleReloadTimer( CBasePlayer *pPlayer )
{
    if ( !m_bReloading )
        return;

    OnReloadMidpoint( pPlayer );

    if ( m_flReloadingTimer <= gpGlobals->curtime )
        FinishReloadCustom();
}

//-----------------------------------------------------------------------------
void CWeaponINSBase::HandleBurstThink( CBasePlayer *pPlayer )
{
    const INSWeaponConfig_t &cfg = GetINSConfig();
    if ( !cfg.bThreeRoundBurst || m_iBurstStage == 0 )
        return;

    if ( m_iBurstStage == 1 && m_flBurstTimer <= gpGlobals->curtime )
    {
        if ( m_iClip1 > 0 )
            PrimaryAttack();
        m_iBurstStage  = 2;
        m_flBurstTimer = gpGlobals->curtime + cfg.flDelay;
    }
    else if ( m_iBurstStage == 2 && m_flBurstTimer <= gpGlobals->curtime )
    {
        if ( m_iClip1 > 0 )
            PrimaryAttack();
        m_iBurstStage  = 0;
        m_flBurstTimer = gpGlobals->curtime;
    }
}

//-----------------------------------------------------------------------------
void CWeaponINSBase::EnterSprint( CBasePlayer *pPlayer )
{
    const INSWeaponConfig_t &cfg = GetINSConfig();
    if ( cfg.bSprintEmptyAlt && m_iClip1 <= 0 )
        SendWeaponAnim( ACT_VM_SPRINT_LEAVE );
    else
        SendWeaponAnim( ACT_VM_SPRINT_IDLE );

    m_bIronSights        = false;
    m_bScopedIn          = false;
    m_flIronTimer        = gpGlobals->curtime;
    m_bSprinting         = true;
    m_iBobStage          = 1;
    m_flBobTimer         = gpGlobals->curtime;
    m_bIdleQueued        = false;
    m_flIdleTimer        = gpGlobals->curtime;
    m_flBobSway          = 1.0f;
    m_flMouseSensitivity = 1.0f;
    m_nScopeAlpha        = 0;

    pPlayer->SetFOV( this, 0, 0.2f );
    pPlayer->SetMaxSpeed( INS_SPEED_NORMAL );
    INSSetViewModelVisible( pPlayer, true );
}

//-----------------------------------------------------------------------------
void CWeaponINSBase::LeaveSprint( CBasePlayer *pPlayer )
{
    const INSWeaponConfig_t &cfg = GetINSConfig();
    if ( cfg.bUsesDrawEmpty && m_iClip1 <= 0 )
        SendWeaponAnim( ACT_VM_IDLE_EMPTY );
    else
        SendWeaponAnim( ACT_VM_IDLE );

    m_flNextPrimaryAttack   = gpGlobals->curtime + 0.2f;
    m_flNextSecondaryAttack = gpGlobals->curtime + 0.2f;
    m_bSprinting            = false;
    m_iBobStage             = 0;
    m_flBobTimer            = gpGlobals->curtime;
    m_bIdleQueued           = true;
    m_flIdleTimer           = gpGlobals->curtime + 0.2f;
}

//-----------------------------------------------------------------------------
void CWeaponINSBase::UpdateWalkSprintBob( CBasePlayer *pPlayer )
{
    const bool bMoving = ( pPlayer->m_nButtons & ( IN_FORWARD | IN_BACK | IN_MOVELEFT | IN_MOVERIGHT ) ) != 0;
    const bool bSpeed  = ( pPlayer->m_nButtons & IN_SPEED ) != 0;

    // Walking ViewPunch bob (4-step 0.2s cadence)
    if ( !m_bSprinting )
    {
        if ( m_iBobStage == 0 && bMoving )
        {
            m_flBobTimer = gpGlobals->curtime;
            m_iBobStage  = 1;
        }
        if ( m_iBobStage > 0 && m_flBobTimer <= gpGlobals->curtime )
        {
            switch ( m_iBobStage )
            {
            case 1: pPlayer->ViewPunch( QAngle( -0.1f, -0.15f, -0.05f ) ); m_iBobStage = 2; break;
            case 2: pPlayer->ViewPunch( QAngle(  0.05f,  0.0f,   0.0f ) ); m_iBobStage = 3; break;
            case 3: pPlayer->ViewPunch( QAngle( -0.1f,  0.15f,  0.05f ) ); m_iBobStage = 4; break;
            case 4: pPlayer->ViewPunch( QAngle(  0.05f,  0.0f,   0.0f ) ); m_iBobStage = 1; break;
            }
            m_flBobTimer = gpGlobals->curtime + 0.2f;
        }
        if ( !bMoving )
        {
            m_iBobStage  = 0;
            m_flBobTimer = gpGlobals->curtime;
        }
    }

    // Sprint transition & 2x ViewPunch sprint bob
    if ( !m_bReloading && m_iReloadStage == 0 && m_iBurstStage == 0 && m_flReloadingTimer <= gpGlobals->curtime )
    {
        if ( !m_bSprinting && bSpeed && bMoving )
        {
            EnterSprint( pPlayer );
        }
        else if ( m_bSprinting )
        {
            if ( m_flBobTimer <= gpGlobals->curtime )
            {
                switch ( m_iBobStage )
                {
                case 1: pPlayer->ViewPunch( QAngle( -0.2f, -0.3f, -0.1f ) ); m_iBobStage = 2; break;
                case 2: pPlayer->ViewPunch( QAngle(  0.1f,  0.0f,  0.0f ) ); m_iBobStage = 3; break;
                case 3: pPlayer->ViewPunch( QAngle( -0.2f,  0.3f,  0.1f ) ); m_iBobStage = 4; break;
                case 4: pPlayer->ViewPunch( QAngle(  0.1f,  0.0f,  0.0f ) ); m_iBobStage = 1; break;
                default: m_iBobStage = 1; break;
                }
                m_flBobTimer = gpGlobals->curtime + 0.2f;
            }

            if ( !bSpeed || !bMoving )
                LeaveSprint( pPlayer );
        }
    }
}

//-----------------------------------------------------------------------------
void CWeaponINSBase::UpdateIdleAnimation( CBasePlayer *pPlayer )
{
    if ( !m_bIdleQueued || m_flIdleTimer > gpGlobals->curtime )
        return;

    if ( !m_bSprinting && !m_bReloading && m_iReloadStage == 0 )
    {
        const INSWeaponConfig_t &cfg = GetINSConfig();
        if ( !m_bIronSights )
            SendWeaponAnim( ( cfg.bUsesDrawEmpty && m_iClip1 <= 0 ) ? ACT_VM_IDLE_EMPTY : ACT_VM_IDLE );
        else
            PlayIronsightIdleAnim();
    }
    m_bIdleQueued = false;
}

//-----------------------------------------------------------------------------
void CWeaponINSBase::WeaponIdle( void )
{
    if ( m_bReloading || m_iReloadStage != 0 )
        return;

    if ( !HasWeaponIdleTimeElapsed() )
        return;

    const INSWeaponConfig_t &cfg = GetINSConfig();

    if ( m_bSprinting )
    {
        if ( cfg.bSprintEmptyAlt && m_iClip1 <= 0 )
            SendWeaponAnim( ACT_VM_SPRINT_LEAVE );
        else
            SendWeaponAnim( ACT_VM_SPRINT_IDLE );
        return;
    }

    if ( m_bIronSights )
    {
        PlayIronsightIdleAnim();
        return;
    }

    SendWeaponAnim( ( cfg.bUsesDrawEmpty && m_iClip1 <= 0 ) ? ACT_VM_IDLE_EMPTY : ACT_VM_IDLE );
}

//-----------------------------------------------------------------------------
void CWeaponINSBase::ItemPostFrame( void )
{
    CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
    if ( !pPlayer )
        return;

    const INSWeaponConfig_t &cfg = GetINSConfig();

    // Two-stage 2D Scope Zoom activation (mirrors Lua IronTimer window)
    if ( cfg.flScopeFOV > 0.0f && m_bIronSights && !m_bScopedIn && gpGlobals->curtime >= m_flIronTimer )
    {
        m_bScopedIn          = true;
        m_flMouseSensitivity = 0.1f;
        m_nScopeAlpha        = 255;
        pPlayer->SetFOV( this, (int)cfg.flScopeFOV, 0.0f );
        INSSetViewModelVisible( pPlayer, false );
    }

    if ( m_iRecoilStage != 0 && m_flRecoilTimer <= gpGlobals->curtime )
        m_iRecoilStage = 0;

    HandleBurstThink( pPlayer );
    UpdateWalkSprintBob( pPlayer );
    UpdateIdleAnimation( pPlayer );
    HandleReloadTimer( pPlayer );

    // Input dispatch (semi-auto gating via m_afButtonPressed when !m_bAutomaticActive)
    if ( ( pPlayer->m_nButtons & IN_RELOAD ) )
        Reload();

    if ( ( pPlayer->m_afButtonPressed & IN_ATTACK2 ) && m_flNextSecondaryAttack <= gpGlobals->curtime )
        SecondaryAttack();

    const bool bPrimaryHeld    = ( pPlayer->m_nButtons & IN_ATTACK ) != 0;
    const bool bPrimaryPressed = ( pPlayer->m_afButtonPressed & IN_ATTACK ) != 0;
    if ( ( ( m_bAutomaticActive && bPrimaryHeld ) || ( !m_bAutomaticActive && bPrimaryPressed ) )
         && m_flNextPrimaryAttack <= gpGlobals->curtime )
    {
        PrimaryAttack();
    }

    WeaponIdle();
}


//-----------------------------------------------------------------------------
// Base Class: CWeaponINSShotgunBase (Interruptible Single-Round / Shell Reload)
//-----------------------------------------------------------------------------
class CWeaponINSShotgunBase : public CWeaponINSBase
{
    DECLARE_CLASS( CWeaponINSShotgunBase, CWeaponINSBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();

public:
    CWeaponINSShotgunBase();

    virtual void    PrimaryAttack( void );
    virtual bool    Reload( void );

protected:
    virtual float   GetInsertTime( bool bWasEmpty ) const { return bWasEmpty ? 1.7f : 0.7f; }
    virtual float   GetStartTime( void ) const { return 0.5f; }
    virtual float   GetFinishTime( void ) const { return 0.5f; }
    virtual bool    UsesEmptyStartAnim( void ) const { return false; }

    virtual void    HandleReloadTimer( CBasePlayer *pPlayer );

    bool    m_bReloadingFromEmpty;
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSShotgunBase, DT_WeaponINSShotgunBase )
END_SEND_TABLE()

BEGIN_DATADESC( CWeaponINSShotgunBase )
    DEFINE_FIELD( m_bReloadingFromEmpty, FIELD_BOOLEAN ),
END_DATADESC()

CWeaponINSShotgunBase::CWeaponINSShotgunBase()
{
    m_bReloadingFromEmpty = false;
}

void CWeaponINSShotgunBase::PrimaryAttack( void )
{
    // Interrupt active single-shell reload (mirrors Lua self.Reloading == 1 -> 2)
    if ( m_iReloadStage == 1 )
    {
        m_iReloadStage = 2;
        return;
    }
    BaseClass::PrimaryAttack();
}

bool CWeaponINSShotgunBase::Reload( void )
{
    CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
    if ( !pPlayer )
        return false;

    const INSWeaponConfig_t &cfg = GetINSConfig();
    if ( m_iReloadStage != 0 || m_flReloadingTimer > gpGlobals->curtime )
        return false;
    if ( m_iClip1 >= cfg.iClipSize || pPlayer->GetAmmoCount( m_iPrimaryAmmoType ) <= 0 )
        return false;

    m_bReloadingFromEmpty = ( m_iClip1 <= 0 );
    if ( UsesEmptyStartAnim() && m_bReloadingFromEmpty )
        SendWeaponAnim( ACT_RELOAD_START );
    else
        SendWeaponAnim( ACT_SHOTGUN_RELOAD_START );

    pPlayer->SetAnimation( PLAYER_RELOAD );
    float flStart = GetStartTime();
    m_flNextPrimaryAttack   = gpGlobals->curtime + flStart + 0.1f;
    m_flNextSecondaryAttack = gpGlobals->curtime + flStart + 0.1f;
    m_flReloadingTimer      = gpGlobals->curtime + flStart;

    m_bIronSights        = false;
    m_bScopedIn          = false;
    m_flIronTimer        = gpGlobals->curtime;
    m_bSprinting         = false;
    m_iBobStage          = 0;
    m_flBobTimer         = gpGlobals->curtime;
    m_bReloading         = true;
    m_iReloadStage       = 1;
    m_bIdleQueued        = true;
    m_flIdleTimer        = gpGlobals->curtime + SequenceDuration();
    m_flBobSway          = 1.0f;
    m_flMouseSensitivity = 1.0f;
    m_nScopeAlpha        = 0;

    pPlayer->SetFOV( this, 0, 0.2f );
    pPlayer->SetMaxSpeed( INS_SPEED_NORMAL );
    INSSetViewModelVisible( pPlayer, true );
    return true;
}

void CWeaponINSShotgunBase::HandleReloadTimer( CBasePlayer *pPlayer )
{
    const INSWeaponConfig_t &cfg = GetINSConfig();
    if ( m_iClip1 <= 0 )
        m_bReloadingFromEmpty = true;

    if ( m_iReloadStage == 1 )
    {
        if ( m_flReloadingTimer <= gpGlobals->curtime && m_iClip1 < cfg.iClipSize && pPlayer->GetAmmoCount( m_iPrimaryAmmoType ) > 0 )
        {
            const bool bEmptyInsert = ( m_iClip1 <= 0 );
            SendWeaponAnim( bEmptyInsert ? ACT_VM_RELOAD_EMPTY : ACT_VM_RELOAD );
            m_flReloadingTimer = gpGlobals->curtime + GetInsertTime( bEmptyInsert );

            m_iClip1 += 1;
            pPlayer->RemoveAmmo( 1, m_iPrimaryAmmoType );
            m_bIdleQueued = false;
            return;
        }

        if ( m_flReloadingTimer <= gpGlobals->curtime &&
             ( m_iClip1 >= cfg.iClipSize || ( m_iClip1 > 0 && pPlayer->GetAmmoCount( m_iPrimaryAmmoType ) <= 0 ) ) )
        {
            SendWeaponAnim( m_bReloadingFromEmpty ? ACT_RELOAD_FINISH : ACT_SHOTGUN_RELOAD_FINISH );
            m_bReloadingFromEmpty = false;

            float flFin = GetFinishTime();
            m_flNextPrimaryAttack   = gpGlobals->curtime + flFin;
            m_flNextSecondaryAttack = gpGlobals->curtime + flFin;
            m_flReloadingTimer      = gpGlobals->curtime + flFin;
            m_bReloading            = false;
            m_iReloadStage          = 0;
            m_bIdleQueued           = true;
            m_flIdleTimer           = gpGlobals->curtime + SequenceDuration();
        }
    }
    else if ( m_iReloadStage == 2 && m_flReloadingTimer <= gpGlobals->curtime )
    {
        SendWeaponAnim( m_bReloadingFromEmpty ? ACT_RELOAD_FINISH : ACT_SHOTGUN_RELOAD_FINISH );
        m_bReloadingFromEmpty = false;

        float flFin = GetFinishTime();
        m_flNextPrimaryAttack   = gpGlobals->curtime + flFin;
        m_flNextSecondaryAttack = gpGlobals->curtime + flFin;
        m_flReloadingTimer      = gpGlobals->curtime + flFin;
        m_iReloadStage          = 3;
        m_bIdleQueued           = true;
        m_flIdleTimer           = gpGlobals->curtime + SequenceDuration();
    }
    else if ( m_iReloadStage == 3 && m_flReloadingTimer <= gpGlobals->curtime )
    {
        m_bReloading   = false;
        m_iReloadStage = 0;
    }
}


//-----------------------------------------------------------------------------
// Base Class: CWeaponINSGrenadeBase (Overhand / Underhand Throwable SWEPs)
//-----------------------------------------------------------------------------
class CWeaponINSGrenadeBase : public CWeaponINSBase
{
    DECLARE_CLASS( CWeaponINSGrenadeBase, CWeaponINSBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();

public:
    CWeaponINSGrenadeBase();

    virtual const char *GetGrenadeEntityName( void ) const = 0;

    virtual bool    Deploy( void );
    virtual bool    Holster( CBaseCombatWeapon *pSwitchingTo = NULL );
    virtual void    PrimaryAttack( void );
    virtual void    SecondaryAttack( void );
    virtual bool    Reload( void ) { return false; }
    virtual void    ItemPostFrame( void );

protected:
    void    ThrowGrenadeEntity( CBasePlayer *pPlayer, float flSpeed );

    int     m_iThrowStage; // 0=idle, 1=pullback overhand, 2=redraw, 3=pullback underhand
    float   m_flThrowTimer;
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSGrenadeBase, DT_WeaponINSGrenadeBase )
END_SEND_TABLE()

BEGIN_DATADESC( CWeaponINSGrenadeBase )
    DEFINE_FIELD( m_iThrowStage,  FIELD_INTEGER ),
    DEFINE_FIELD( m_flThrowTimer, FIELD_TIME ),
END_DATADESC()

CWeaponINSGrenadeBase::CWeaponINSGrenadeBase()
{
    m_iThrowStage  = 0;
    m_flThrowTimer = 0.0f;
}

bool CWeaponINSGrenadeBase::Deploy( void )
{
    const INSWeaponConfig_t &cfg = GetINSConfig();
    CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );

    if ( !DefaultDeploy( (char *)cfg.pszViewModel, (char *)cfg.pszWorldModel,
                         ACT_VM_DRAW, (char *)GetAnimPrefix() ) )
        return false;

    SendWeaponAnim( ACT_VM_DRAW );
    m_flNextPrimaryAttack   = gpGlobals->curtime + 0.5f;
    m_flNextSecondaryAttack = gpGlobals->curtime + 0.5f;
    m_iThrowStage  = 0;
    m_flThrowTimer = gpGlobals->curtime;
    m_bSprinting   = false;
    m_iBobStage    = 0;
    m_flBobTimer   = gpGlobals->curtime;
    m_bIdleQueued  = true;
    m_flIdleTimer  = gpGlobals->curtime + SequenceDuration();

    if ( pPlayer && pPlayer->GetAmmoCount( m_iPrimaryAmmoType ) <= 0 )
    {
        pPlayer->Weapon_Drop( this, NULL, NULL );
        UTIL_Remove( this );
        return false;
    }

    return true;
}

bool CWeaponINSGrenadeBase::Holster( CBaseCombatWeapon *pSwitchingTo )
{
    m_iThrowStage  = 0;
    m_flThrowTimer = gpGlobals->curtime;
    m_bSprinting   = false;
    m_iBobStage    = 0;
    m_flBobTimer   = gpGlobals->curtime;
    m_bIdleQueued  = false;
    m_flIdleTimer  = gpGlobals->curtime;

    CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
    if ( pPlayer && pPlayer->GetAmmoCount( m_iPrimaryAmmoType ) <= 0 )
    {
        pPlayer->Weapon_Drop( this, NULL, NULL );
        UTIL_Remove( this );
        return true;
    }

    return BaseClass::Holster( pSwitchingTo );
}

void CWeaponINSGrenadeBase::PrimaryAttack( void )
{
    CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
    if ( !pPlayer || m_iThrowStage != 0 || m_bSprinting )
        return;
    if ( pPlayer->GetAmmoCount( m_iPrimaryAmmoType ) <= 0 )
        return;

    SendWeaponAnim( ACT_VM_PULLBACK_HIGH );
    m_flNextPrimaryAttack   = gpGlobals->curtime + 0.75f;
    m_flNextSecondaryAttack = gpGlobals->curtime + 0.75f;
    m_iThrowStage  = 1;
    m_flThrowTimer = gpGlobals->curtime + 0.75f;
    m_bIdleQueued  = false;
}

void CWeaponINSGrenadeBase::SecondaryAttack( void )
{
    CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
    if ( !pPlayer || m_iThrowStage != 0 || m_bSprinting )
        return;
    if ( pPlayer->GetAmmoCount( m_iPrimaryAmmoType ) <= 0 )
        return;

    SendWeaponAnim( ACT_VM_PULLBACK_LOW );
    m_flNextPrimaryAttack   = gpGlobals->curtime + 0.75f;
    m_flNextSecondaryAttack = gpGlobals->curtime + 0.75f;
    m_iThrowStage  = 3;
    m_flThrowTimer = gpGlobals->curtime + 0.75f;
    m_bIdleQueued  = false;
}

void CWeaponINSGrenadeBase::ThrowGrenadeEntity( CBasePlayer *pPlayer, float flSpeed )
{
    Vector vecForward, vecRight, vecUp;
    QAngle angEyes = pPlayer->EyeAngles();
    AngleVectors( angEyes, &vecForward, &vecRight, &vecUp );

    Vector vecPos = pPlayer->Weapon_ShootPosition() + vecForward * 4.0f + vecRight * 8.0f;
    CBaseEntity *pGrenade = Create( GetGrenadeEntityName(), vecPos, angEyes, pPlayer );
    if ( pGrenade )
    {
        IPhysicsObject *pPhys = pGrenade->VPhysicsGetObject();
        Vector vecVel = vecForward * flSpeed;
        if ( pPhys )
            pPhys->SetVelocity( &vecVel, NULL );
        else
            pGrenade->SetAbsVelocity( vecVel );
    }

    pPlayer->SetAnimation( PLAYER_ATTACK1 );
    pPlayer->RemoveAmmo( 1, m_iPrimaryAmmoType );
}

void CWeaponINSGrenadeBase::ItemPostFrame( void )
{
    CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
    if ( !pPlayer )
        return;

    if ( !( pPlayer->m_nButtons & IN_ATTACK ) && m_iThrowStage == 1 && m_flThrowTimer <= gpGlobals->curtime )
    {
        ThrowGrenadeEntity( pPlayer, 1000.0f );
        SendWeaponAnim( ACT_VM_PRIMARYATTACK );
        m_iThrowStage  = 2;
        m_flThrowTimer = gpGlobals->curtime + 0.5f;
        m_bIdleQueued  = true;
        m_flIdleTimer  = gpGlobals->curtime + SequenceDuration();
    }
    else if ( !( pPlayer->m_nButtons & IN_ATTACK2 ) && m_iThrowStage == 3 && m_flThrowTimer <= gpGlobals->curtime )
    {
        ThrowGrenadeEntity( pPlayer, 500.0f );
        SendWeaponAnim( ACT_VM_SECONDARYATTACK );
        m_iThrowStage  = 2;
        m_flThrowTimer = gpGlobals->curtime + 0.5f;
        m_bIdleQueued  = true;
        m_flIdleTimer  = gpGlobals->curtime + SequenceDuration();
    }

    if ( m_iThrowStage == 2 && m_flThrowTimer <= gpGlobals->curtime )
    {
        if ( pPlayer->GetAmmoCount( m_iPrimaryAmmoType ) > 0 )
        {
            SendWeaponAnim( ACT_VM_DRAW );
            m_flNextPrimaryAttack   = gpGlobals->curtime + 0.5f;
            m_flNextSecondaryAttack = gpGlobals->curtime + 0.5f;
            m_iThrowStage  = 0;
            m_flThrowTimer = gpGlobals->curtime;
            m_bIdleQueued  = true;
            m_flIdleTimer  = gpGlobals->curtime + SequenceDuration();
        }
        else
        {
            pPlayer->Weapon_Drop( this, NULL, NULL );
            UTIL_Remove( this );
            return;
        }
    }

    UpdateWalkSprintBob( pPlayer );
    if ( m_bIdleQueued && m_flIdleTimer <= gpGlobals->curtime )
    {
        if ( !m_bSprinting && m_iThrowStage == 0 )
            SendWeaponAnim( ACT_VM_IDLE );
        m_bIdleQueued = false;
    }

    if ( m_iThrowStage == 0 )
    {
        if ( ( pPlayer->m_afButtonPressed & IN_ATTACK ) && m_flNextPrimaryAttack <= gpGlobals->curtime )
            PrimaryAttack();
        else if ( ( pPlayer->m_afButtonPressed & IN_ATTACK2 ) && m_flNextSecondaryAttack <= gpGlobals->curtime )
            SecondaryAttack();
    }
}

#else // CLIENT_DLL

//=============================================================================
// SECTION 1 (CLIENT): SHARED VIEWMODEL OFFSETS (.TXT), LIVE EDITOR & SCOPE HUD
//=============================================================================

#define INS_VM_OFFSETS_FILE "scripts/ins_viewmodel_offsets.txt"

struct INSViewModelOffsetEntry_t
{
    char    szWeapon[64];
    Vector  vecPos;
    QAngle  angAng;
    Vector  vecIronPos;
    QAngle  angIronAng;
    float   flIronBlendTime;
};

static void INSParseVector3( const char *pszStr, Vector &vecOut )
{
    float x = 0.0f, y = 0.0f, z = 0.0f;
    if ( pszStr && pszStr[0] != '\0' )
    {
        sscanf( pszStr, "%f %f %f", &x, &y, &z );
    }
    vecOut.Init( x, y, z );
}

static void INSParseQAngle3( const char *pszStr, QAngle &angOut )
{
    float p = 0.0f, y = 0.0f, r = 0.0f;
    if ( pszStr && pszStr[0] != '\0' )
    {
        sscanf( pszStr, "%f %f %f", &p, &y, &r );
    }
    angOut.Init( p, y, r );
}

class CINSViewModelOffsetManager
{
public:
    CINSViewModelOffsetManager()
        : m_bLoaded( false )
        , m_lLastFileTime( 0 )
        , m_flNextFileCheckTime( 0.0f )
    {
        InitDefaultEntry( m_DefaultEntry );
    }

    static void InitDefaultEntry( INSViewModelOffsetEntry_t &entry )
    {
        Q_strncpy( entry.szWeapon, "default", sizeof( entry.szWeapon ) );
        entry.vecPos.Init( 0.0f, 0.0f, 0.0f );
        entry.angAng.Init( 0.0f, 0.0f, 0.0f );
        entry.vecIronPos.Init( 0.0f, 0.0f, 0.0f );
        entry.angIronAng.Init( 0.0f, 0.0f, 0.0f );
        entry.flIronBlendTime = 0.20f;
    }

    void EnsureLoaded( void )
    {
        if ( !m_bLoaded )
        {
            LoadFromFile();
        }
    }

    void CheckHotReload( void )
    {
        if ( !filesystem )
            return;

        if ( gpGlobals->realtime < m_flNextFileCheckTime )
            return;
        m_flNextFileCheckTime = gpGlobals->realtime + 0.5f;

        long lTime = filesystem->GetFileTime( INS_VM_OFFSETS_FILE, "MOD" );
        if ( lTime != 0 && lTime != m_lLastFileTime )
        {
            LoadFromFile();
        }
    }

    bool LoadFromFile( void )
    {
        m_bLoaded = true;
        InitDefaultEntry( m_DefaultEntry );
        m_Entries.RemoveAll();

        if ( !filesystem )
            return false;

        KeyValues *pRoot = new KeyValues( "INSViewModelOffsets" );
        if ( !pRoot->LoadFromFile( filesystem, INS_VM_OFFSETS_FILE, "MOD" ) )
        {
            pRoot->deleteThis();
            m_lLastFileTime = 0;
            return false;
        }

        m_lLastFileTime = filesystem->GetFileTime( INS_VM_OFFSETS_FILE, "MOD" );

        for ( KeyValues *pSub = pRoot->GetFirstTrueSubKey(); pSub != NULL; pSub = pSub->GetNextTrueSubKey() )
        {
            const char *pszName = pSub->GetName();
            if ( !pszName || !pszName[0] )
                continue;

            INSViewModelOffsetEntry_t entry;
            InitDefaultEntry( entry );
            Q_strncpy( entry.szWeapon, pszName, sizeof( entry.szWeapon ) );

            INSParseVector3( pSub->GetString( "pos", "0 0 0" ), entry.vecPos );
            INSParseQAngle3( pSub->GetString( "ang", "0 0 0" ), entry.angAng );
            INSParseVector3( pSub->GetString( "iron_pos", "0 0 0" ), entry.vecIronPos );
            INSParseQAngle3( pSub->GetString( "iron_ang", "0 0 0" ), entry.angIronAng );
            entry.flIronBlendTime = clamp( pSub->GetFloat( "iron_blend_time", 0.20f ), 0.01f, 2.0f );

            if ( Q_stricmp( pszName, "default" ) == 0 )
            {
                m_DefaultEntry = entry;
            }
            else
            {
                SetEntryInMemory( entry );
            }
        }

        pRoot->deleteThis();
        return true;
    }

    const INSViewModelOffsetEntry_t &GetEntry( const char *pszWeapon )
    {
        EnsureLoaded();
        if ( pszWeapon && pszWeapon[0] )
        {
            for ( int i = 0; i < m_Entries.Count(); ++i )
            {
                if ( Q_stricmp( m_Entries[i].szWeapon, pszWeapon ) == 0 )
                    return m_Entries[i];
            }
        }
        return m_DefaultEntry;
    }

    void SetEntryInMemory( const INSViewModelOffsetEntry_t &entry )
    {
        if ( Q_stricmp( entry.szWeapon, "default" ) == 0 )
        {
            m_DefaultEntry = entry;
            return;
        }

        for ( int i = 0; i < m_Entries.Count(); ++i )
        {
            if ( Q_stricmp( m_Entries[i].szWeapon, entry.szWeapon ) == 0 )
            {
                m_Entries[i] = entry;
                return;
            }
        }
        m_Entries.AddToTail( entry );
    }

    bool SaveToFile( void )
    {
        if ( !filesystem )
            return false;

        EnsureLoaded();
        filesystem->CreateDirHierarchy( "scripts", "MOD" );

        KeyValues *pRoot = new KeyValues( "INSViewModelOffsets" );

        WriteEntryToKeyValues( pRoot, m_DefaultEntry );
        for ( int i = 0; i < m_Entries.Count(); ++i )
        {
            WriteEntryToKeyValues( pRoot, m_Entries[i] );
        }

        bool bSaved = pRoot->SaveToFile( filesystem, INS_VM_OFFSETS_FILE, "MOD" );
        pRoot->deleteThis();

        if ( bSaved )
        {
            m_lLastFileTime = filesystem->GetFileTime( INS_VM_OFFSETS_FILE, "MOD" );
        }
        return bSaved;
    }

private:
    static void WriteEntryToKeyValues( KeyValues *pRoot, const INSViewModelOffsetEntry_t &e )
    {
        KeyValues *pSub = pRoot->FindKey( e.szWeapon, true );
        if ( !pSub )
            return;
        char szBuf[128];
        Q_snprintf( szBuf, sizeof( szBuf ), "%.2f %.2f %.2f", e.vecPos.x, e.vecPos.y, e.vecPos.z );
        pSub->SetString( "pos", szBuf );
        Q_snprintf( szBuf, sizeof( szBuf ), "%.2f %.2f %.2f", e.angAng.x, e.angAng.y, e.angAng.z );
        pSub->SetString( "ang", szBuf );
        Q_snprintf( szBuf, sizeof( szBuf ), "%.2f %.2f %.2f", e.vecIronPos.x, e.vecIronPos.y, e.vecIronPos.z );
        pSub->SetString( "iron_pos", szBuf );
        Q_snprintf( szBuf, sizeof( szBuf ), "%.2f %.2f %.2f", e.angIronAng.x, e.angIronAng.y, e.angIronAng.z );
        pSub->SetString( "iron_ang", szBuf );
        pSub->SetFloat( "iron_blend_time", clamp( e.flIronBlendTime, 0.01f, 2.0f ) );
    }

    CUtlVector<INSViewModelOffsetEntry_t> m_Entries;
    INSViewModelOffsetEntry_t m_DefaultEntry;
    bool    m_bLoaded;
    long    m_lLastFileTime;
    float   m_flNextFileCheckTime;
};

static CINSViewModelOffsetManager g_INSVMOffsets;
static char g_szINSEditingWeapon[64] = "";

static void OnINSVMEditChanged( IConVar *var, const char *pOldValue, float flOldValue );

ConVar ins_vm_edit( "ins_vm_edit", "0", 0, "Enable live in-game viewmodel & ironsight positioning editor for Insurgency weapons (0/1).", OnINSVMEditChanged );
ConVar ins_vm_pos_x( "ins_vm_pos_x", "0", 0, "Live hipfire viewmodel Right (+)/Left (-) offset." );
ConVar ins_vm_pos_y( "ins_vm_pos_y", "0", 0, "Live hipfire viewmodel Forward (+)/Back (-) offset." );
ConVar ins_vm_pos_z( "ins_vm_pos_z", "0", 0, "Live hipfire viewmodel Up (+)/Down (-) offset." );
ConVar ins_vm_ang_x( "ins_vm_ang_x", "0", 0, "Live hipfire viewmodel Pitch angle offset (deg)." );
ConVar ins_vm_ang_y( "ins_vm_ang_y", "0", 0, "Live hipfire viewmodel Yaw angle offset (deg)." );
ConVar ins_vm_ang_z( "ins_vm_ang_z", "0", 0, "Live hipfire viewmodel Roll angle offset (deg)." );
ConVar ins_vm_iron_pos_x( "ins_vm_iron_pos_x", "0", 0, "Live ironsight viewmodel Right (+)/Left (-) offset." );
ConVar ins_vm_iron_pos_y( "ins_vm_iron_pos_y", "0", 0, "Live ironsight viewmodel Forward (+)/Back (-) offset." );
ConVar ins_vm_iron_pos_z( "ins_vm_iron_pos_z", "0", 0, "Live ironsight viewmodel Up (+)/Down (-) offset." );
ConVar ins_vm_iron_ang_x( "ins_vm_iron_ang_x", "0", 0, "Live ironsight viewmodel Pitch angle offset (deg)." );
ConVar ins_vm_iron_ang_y( "ins_vm_iron_ang_y", "0", 0, "Live ironsight viewmodel Yaw angle offset (deg)." );
ConVar ins_vm_iron_ang_z( "ins_vm_iron_ang_z", "0", 0, "Live ironsight viewmodel Roll angle offset (deg)." );
ConVar ins_vm_iron_blend( "ins_vm_iron_blend", "0.20", 0, "Live ironsight transition duration in seconds." );

class C_WeaponINSBase : public C_HLSelectFireMachineGun
{
    DECLARE_CLASS( C_WeaponINSBase, C_HLSelectFireMachineGun );
    DECLARE_CLIENTCLASS();

public:
    C_WeaponINSBase()
        : m_bIronSights( false )
        , m_flBobSway( 1.0f )
        , m_flMouseSensitivity( 1.0f )
        , m_nScopeAlpha( 0 )
        , m_iScopeType( INS_SCOPE_NONE )
        , m_flIronBlend( 0.0f )
    {}

    virtual void OverrideMouseInput( float *x, float *y )
    {
        if ( m_flMouseSensitivity < 0.999f )
        {
            if ( x ) *x *= m_flMouseSensitivity;
            if ( y ) *y *= m_flMouseSensitivity;
        }
    }

    virtual bool ShouldDrawCrosshair( void )
    {
        if ( m_bIronSights || m_nScopeAlpha > 0 )
            return false;
        return BaseClass::ShouldDrawCrosshair();
    }

    virtual void AddViewmodelBob( CBaseViewModel *viewmodel, Vector &origin, QAngle &angles );

    bool  m_bIronSights;
    float m_flBobSway;
    float m_flMouseSensitivity;
    int   m_nScopeAlpha;
    int   m_iScopeType;
    float m_flIronBlend;
};

static const char *INSGetClientWeaponKey( C_WeaponINSBase *pWeapon )
{
    if ( !pWeapon )
        return "default";

    const char *pszClass = pWeapon->GetClassname();
    if ( pszClass && Q_strnicmp( pszClass, "weapon_ins_", 11 ) == 0 )
        return pszClass;

    const char *pszName = pWeapon->GetName();
    if ( pszName && Q_strnicmp( pszName, "weapon_ins_", 11 ) == 0 )
        return pszName;

    return ( pszClass && pszClass[0] ) ? pszClass : "default";
}

static C_WeaponINSBase *INSGetLocalActiveWeapon( void )
{
    C_BasePlayer *pPlayer = C_BasePlayer::GetLocalPlayer();
    if ( !pPlayer )
        return NULL;
    return dynamic_cast<C_WeaponINSBase *>( pPlayer->GetActiveWeapon() );
}

static void INSLoadWeaponEntryIntoConVars( C_WeaponINSBase *pWeapon )
{
    if ( !pWeapon )
        return;

    const char *pszKey = INSGetClientWeaponKey( pWeapon );
    Q_strncpy( g_szINSEditingWeapon, pszKey, sizeof( g_szINSEditingWeapon ) );

    const INSViewModelOffsetEntry_t &e = g_INSVMOffsets.GetEntry( pszKey );
    ins_vm_pos_x.SetValue( e.vecPos.x );
    ins_vm_pos_y.SetValue( e.vecPos.y );
    ins_vm_pos_z.SetValue( e.vecPos.z );
    ins_vm_ang_x.SetValue( e.angAng.x );
    ins_vm_ang_y.SetValue( e.angAng.y );
    ins_vm_ang_z.SetValue( e.angAng.z );

    ins_vm_iron_pos_x.SetValue( e.vecIronPos.x );
    ins_vm_iron_pos_y.SetValue( e.vecIronPos.y );
    ins_vm_iron_pos_z.SetValue( e.vecIronPos.z );
    ins_vm_iron_ang_x.SetValue( e.angIronAng.x );
    ins_vm_iron_ang_y.SetValue( e.angIronAng.y );
    ins_vm_iron_ang_z.SetValue( e.angIronAng.z );
    ins_vm_iron_blend.SetValue( e.flIronBlendTime );
}

static void OnINSVMEditChanged( IConVar *var, const char *pOldValue, float flOldValue )
{
    if ( ins_vm_edit.GetBool() )
    {
        g_INSVMOffsets.LoadFromFile();
        C_WeaponINSBase *pWeapon = INSGetLocalActiveWeapon();
        if ( pWeapon )
        {
            INSLoadWeaponEntryIntoConVars( pWeapon );
            Msg( "[INS VM] Live editor enabled for %s (mode: %s).\n",
                 g_szINSEditingWeapon, pWeapon->m_bIronSights ? "IRONSIGHTS" : "HIPFIRE" );
        }
    }
    else
    {
        g_szINSEditingWeapon[0] = '\0';
    }
}

static void INSPrintCurrentOffsets( C_WeaponINSBase *pWeapon )
{
    const char *pszKey = INSGetClientWeaponKey( pWeapon );
    if ( pWeapon->m_bIronSights )
    {
        Msg( "[INS VM] %s [IRONSIGHTS] iron_pos: %.2f %.2f %.2f | iron_ang: %.2f %.2f %.2f\n",
             pszKey,
             ins_vm_iron_pos_x.GetFloat(), ins_vm_iron_pos_y.GetFloat(), ins_vm_iron_pos_z.GetFloat(),
             ins_vm_iron_ang_x.GetFloat(), ins_vm_iron_ang_y.GetFloat(), ins_vm_iron_ang_z.GetFloat() );
    }
    else
    {
        Msg( "[INS VM] %s [HIPFIRE] pos: %.2f %.2f %.2f | ang: %.2f %.2f %.2f\n",
             pszKey,
             ins_vm_pos_x.GetFloat(), ins_vm_pos_y.GetFloat(), ins_vm_pos_z.GetFloat(),
             ins_vm_ang_x.GetFloat(), ins_vm_ang_y.GetFloat(), ins_vm_ang_z.GetFloat() );
    }
}

static void INSEnsureEditActiveForWeapon( C_WeaponINSBase *pWeapon )
{
    if ( !ins_vm_edit.GetBool() )
    {
        ins_vm_edit.SetValue( 1 );
    }
    else if ( pWeapon && Q_stricmp( g_szINSEditingWeapon, INSGetClientWeaponKey( pWeapon ) ) != 0 )
    {
        INSLoadWeaponEntryIntoConVars( pWeapon );
    }
}

CON_COMMAND( ins_vm_toggle, "Toggle live viewmodel positioning mode for the active Insurgency weapon." )
{
    ins_vm_edit.SetValue( ins_vm_edit.GetBool() ? 0 : 1 );
}

CON_COMMAND( ins_vm_nudge, "Nudge active mode (hip or ironsights) position: ins_vm_nudge <right> <forward> <up>" )
{
    C_WeaponINSBase *pWeapon = INSGetLocalActiveWeapon();
    if ( !pWeapon )
    {
        Msg( "[INS VM] Hold an Insurgency weapon first.\n" );
        return;
    }
    if ( args.ArgC() < 4 )
    {
        Msg( "Usage: ins_vm_nudge <right> <forward> <up>\n" );
        return;
    }

    INSEnsureEditActiveForWeapon( pWeapon );

    float dx = Q_atof( args[1] );
    float dy = Q_atof( args[2] );
    float dz = Q_atof( args[3] );

    if ( pWeapon->m_bIronSights )
    {
        ins_vm_iron_pos_x.SetValue( ins_vm_iron_pos_x.GetFloat() + dx );
        ins_vm_iron_pos_y.SetValue( ins_vm_iron_pos_y.GetFloat() + dy );
        ins_vm_iron_pos_z.SetValue( ins_vm_iron_pos_z.GetFloat() + dz );
    }
    else
    {
        ins_vm_pos_x.SetValue( ins_vm_pos_x.GetFloat() + dx );
        ins_vm_pos_y.SetValue( ins_vm_pos_y.GetFloat() + dy );
        ins_vm_pos_z.SetValue( ins_vm_pos_z.GetFloat() + dz );
    }

    INSPrintCurrentOffsets( pWeapon );
}

CON_COMMAND( ins_vm_nudge_ang, "Nudge active mode (hip or ironsights) angles: ins_vm_nudge_ang <pitch> <yaw> <roll>" )
{
    C_WeaponINSBase *pWeapon = INSGetLocalActiveWeapon();
    if ( !pWeapon )
    {
        Msg( "[INS VM] Hold an Insurgency weapon first.\n" );
        return;
    }
    if ( args.ArgC() < 4 )
    {
        Msg( "Usage: ins_vm_nudge_ang <pitch> <yaw> <roll>\n" );
        return;
    }

    INSEnsureEditActiveForWeapon( pWeapon );

    float dp = Q_atof( args[1] );
    float dy = Q_atof( args[2] );
    float dr = Q_atof( args[3] );

    if ( pWeapon->m_bIronSights )
    {
        ins_vm_iron_ang_x.SetValue( ins_vm_iron_ang_x.GetFloat() + dp );
        ins_vm_iron_ang_y.SetValue( ins_vm_iron_ang_y.GetFloat() + dy );
        ins_vm_iron_ang_z.SetValue( ins_vm_iron_ang_z.GetFloat() + dr );
    }
    else
    {
        ins_vm_ang_x.SetValue( ins_vm_ang_x.GetFloat() + dp );
        ins_vm_ang_y.SetValue( ins_vm_ang_y.GetFloat() + dy );
        ins_vm_ang_z.SetValue( ins_vm_ang_z.GetFloat() + dr );
    }

    INSPrintCurrentOffsets( pWeapon );
}

CON_COMMAND( ins_vm_setpos, "Set active mode (hip or ironsights) position: ins_vm_setpos <right> <forward> <up>" )
{
    C_WeaponINSBase *pWeapon = INSGetLocalActiveWeapon();
    if ( !pWeapon )
    {
        Msg( "[INS VM] Hold an Insurgency weapon first.\n" );
        return;
    }
    if ( args.ArgC() < 4 )
    {
        Msg( "Usage: ins_vm_setpos <right> <forward> <up>\n" );
        return;
    }

    INSEnsureEditActiveForWeapon( pWeapon );

    float x = Q_atof( args[1] );
    float y = Q_atof( args[2] );
    float z = Q_atof( args[3] );

    if ( pWeapon->m_bIronSights )
    {
        ins_vm_iron_pos_x.SetValue( x );
        ins_vm_iron_pos_y.SetValue( y );
        ins_vm_iron_pos_z.SetValue( z );
    }
    else
    {
        ins_vm_pos_x.SetValue( x );
        ins_vm_pos_y.SetValue( y );
        ins_vm_pos_z.SetValue( z );
    }

    INSPrintCurrentOffsets( pWeapon );
}

CON_COMMAND( ins_vm_setang, "Set active mode (hip or ironsights) angles: ins_vm_setang <pitch> <yaw> <roll>" )
{
    C_WeaponINSBase *pWeapon = INSGetLocalActiveWeapon();
    if ( !pWeapon )
    {
        Msg( "[INS VM] Hold an Insurgency weapon first.\n" );
        return;
    }
    if ( args.ArgC() < 4 )
    {
        Msg( "Usage: ins_vm_setang <pitch> <yaw> <roll>\n" );
        return;
    }

    INSEnsureEditActiveForWeapon( pWeapon );

    float p = Q_atof( args[1] );
    float y = Q_atof( args[2] );
    float r = Q_atof( args[3] );

    if ( pWeapon->m_bIronSights )
    {
        ins_vm_iron_ang_x.SetValue( p );
        ins_vm_iron_ang_y.SetValue( y );
        ins_vm_iron_ang_z.SetValue( r );
    }
    else
    {
        ins_vm_ang_x.SetValue( p );
        ins_vm_ang_y.SetValue( y );
        ins_vm_ang_z.SetValue( r );
    }

    INSPrintCurrentOffsets( pWeapon );
}

CON_COMMAND( ins_vm_reset, "Reset active mode offsets to 0 0 0 (pass 'all' to reset both hip and ironsights)." )
{
    C_WeaponINSBase *pWeapon = INSGetLocalActiveWeapon();
    if ( !pWeapon )
        return;

    INSEnsureEditActiveForWeapon( pWeapon );
    bool bAll = ( args.ArgC() >= 2 && Q_stricmp( args[1], "all" ) == 0 );

    if ( bAll || !pWeapon->m_bIronSights )
    {
        ins_vm_pos_x.SetValue( 0.0f );
        ins_vm_pos_y.SetValue( 0.0f );
        ins_vm_pos_z.SetValue( 0.0f );
        ins_vm_ang_x.SetValue( 0.0f );
        ins_vm_ang_y.SetValue( 0.0f );
        ins_vm_ang_z.SetValue( 0.0f );
    }
    if ( bAll || pWeapon->m_bIronSights )
    {
        ins_vm_iron_pos_x.SetValue( 0.0f );
        ins_vm_iron_pos_y.SetValue( 0.0f );
        ins_vm_iron_pos_z.SetValue( 0.0f );
        ins_vm_iron_ang_x.SetValue( 0.0f );
        ins_vm_iron_ang_y.SetValue( 0.0f );
        ins_vm_iron_ang_z.SetValue( 0.0f );
    }

    INSPrintCurrentOffsets( pWeapon );
}

CON_COMMAND( ins_vm_save, "Save current weapon's hipfire and ironsight offsets into scripts/ins_viewmodel_offsets.txt." )
{
    C_WeaponINSBase *pWeapon = INSGetLocalActiveWeapon();
    if ( !pWeapon )
    {
        Msg( "[INS VM] Hold an Insurgency weapon first.\n" );
        return;
    }

    INSEnsureEditActiveForWeapon( pWeapon );

    INSViewModelOffsetEntry_t entry;
    Q_strncpy( entry.szWeapon, INSGetClientWeaponKey( pWeapon ), sizeof( entry.szWeapon ) );
    entry.vecPos.Init( ins_vm_pos_x.GetFloat(), ins_vm_pos_y.GetFloat(), ins_vm_pos_z.GetFloat() );
    entry.angAng.Init( ins_vm_ang_x.GetFloat(), ins_vm_ang_y.GetFloat(), ins_vm_ang_z.GetFloat() );
    entry.vecIronPos.Init( ins_vm_iron_pos_x.GetFloat(), ins_vm_iron_pos_y.GetFloat(), ins_vm_iron_pos_z.GetFloat() );
    entry.angIronAng.Init( ins_vm_iron_ang_x.GetFloat(), ins_vm_iron_ang_y.GetFloat(), ins_vm_iron_ang_z.GetFloat() );
    entry.flIronBlendTime = clamp( ins_vm_iron_blend.GetFloat(), 0.01f, 2.0f );

    g_INSVMOffsets.SetEntryInMemory( entry );
    if ( g_INSVMOffsets.SaveToFile() )
    {
        Msg( "[INS VM] Saved %s to %s\n", entry.szWeapon, INS_VM_OFFSETS_FILE );
        INSPrintCurrentOffsets( pWeapon );
    }
    else
    {
        Warning( "[INS VM] Failed to write %s\n", INS_VM_OFFSETS_FILE );
    }
}

CON_COMMAND( ins_vm_reload, "Reload scripts/ins_viewmodel_offsets.txt from disk immediately." )
{
    if ( g_INSVMOffsets.LoadFromFile() )
    {
        Msg( "[INS VM] Reloaded %s\n", INS_VM_OFFSETS_FILE );
        if ( ins_vm_edit.GetBool() )
        {
            C_WeaponINSBase *pWeapon = INSGetLocalActiveWeapon();
            if ( pWeapon )
            {
                INSLoadWeaponEntryIntoConVars( pWeapon );
            }
        }
    }
    else
    {
        Warning( "[INS VM] Could not load %s (using 0 0 0 defaults).\n", INS_VM_OFFSETS_FILE );
    }
}

void C_WeaponINSBase::AddViewmodelBob( CBaseViewModel *viewmodel, Vector &origin, QAngle &angles )
{
    Vector vecOrigPos = origin;
    QAngle angOrigAng = angles;

    BaseClass::AddViewmodelBob( viewmodel, origin, angles );

    if ( m_flBobSway < 0.999f )
    {
        origin = vecOrigPos + ( origin - vecOrigPos ) * m_flBobSway;
        angles = angOrigAng + ( angles - angOrigAng ) * m_flBobSway;
    }

    const char *pszKey = INSGetClientWeaponKey( this );
    bool bUseLiveConVars = false;

    if ( ins_vm_edit.GetBool() && INSGetLocalActiveWeapon() == this )
    {
        if ( Q_stricmp( g_szINSEditingWeapon, pszKey ) != 0 )
        {
            g_INSVMOffsets.EnsureLoaded();
            INSLoadWeaponEntryIntoConVars( this );
        }
        bUseLiveConVars = true;
    }
    else
    {
        g_INSVMOffsets.EnsureLoaded();
        g_INSVMOffsets.CheckHotReload();
    }

    Vector vecHipPos, vecIronPos;
    QAngle angHipAng, angIronAng;
    float flBlendDur = 0.20f;

    if ( bUseLiveConVars )
    {
        vecHipPos.Init( ins_vm_pos_x.GetFloat(), ins_vm_pos_y.GetFloat(), ins_vm_pos_z.GetFloat() );
        angHipAng.Init( ins_vm_ang_x.GetFloat(), ins_vm_ang_y.GetFloat(), ins_vm_ang_z.GetFloat() );
        vecIronPos.Init( ins_vm_iron_pos_x.GetFloat(), ins_vm_iron_pos_y.GetFloat(), ins_vm_iron_pos_z.GetFloat() );
        angIronAng.Init( ins_vm_iron_ang_x.GetFloat(), ins_vm_iron_ang_y.GetFloat(), ins_vm_iron_ang_z.GetFloat() );
        flBlendDur = clamp( ins_vm_iron_blend.GetFloat(), 0.01f, 2.0f );
    }
    else
    {
        const INSViewModelOffsetEntry_t &e = g_INSVMOffsets.GetEntry( pszKey );
        vecHipPos  = e.vecPos;
        angHipAng  = e.angAng;
        vecIronPos = e.vecIronPos;
        angIronAng = e.angIronAng;
        flBlendDur = clamp( e.flIronBlendTime, 0.01f, 2.0f );
    }

    float flTarget = m_bIronSights ? 1.0f : 0.0f;
    float flStep = ( gpGlobals->frametime > 0.0f ) ? ( gpGlobals->frametime / flBlendDur ) : 1.0f;
    if ( m_flIronBlend < flTarget )
        m_flIronBlend = MIN( flTarget, m_flIronBlend + flStep );
    else if ( m_flIronBlend > flTarget )
        m_flIronBlend = MAX( flTarget, m_flIronBlend - flStep );

    float flSmooth = m_flIronBlend * m_flIronBlend * ( 3.0f - 2.0f * m_flIronBlend );
    Vector vecPos = vecHipPos + ( vecIronPos - vecHipPos ) * flSmooth;
    QAngle vecAng = angHipAng + ( angIronAng - angHipAng ) * flSmooth;

    if ( vecAng.x != 0.0f || vecAng.y != 0.0f || vecAng.z != 0.0f )
    {
        matrix3x4_t matView, matLocal, matOut;
        AngleMatrix( angles, matView );
        AngleMatrix( vecAng, matLocal );
        ConcatTransforms( matView, matLocal, matOut );
        MatrixAngles( matOut, angles );
    }

    if ( vecPos.x != 0.0f || vecPos.y != 0.0f || vecPos.z != 0.0f )
    {
        Vector vecForward, vecRight, vecUp;
        AngleVectors( angles, &vecForward, &vecRight, &vecUp );
        origin += vecRight * vecPos.x + vecForward * vecPos.y + vecUp * vecPos.z;
    }
}

IMPLEMENT_CLIENTCLASS_DT( C_WeaponINSBase, DT_WeaponINSBase, CWeaponINSBase )
    RecvPropBool( RECVINFO( m_bIronSights ) ),
    RecvPropFloat( RECVINFO( m_flBobSway ) ),
    RecvPropFloat( RECVINFO( m_flMouseSensitivity ) ),
    RecvPropInt( RECVINFO( m_nScopeAlpha ) ),
    RecvPropInt( RECVINFO( m_iScopeType ) ),
END_RECV_TABLE()

class C_WeaponINSShotgunBase : public C_WeaponINSBase
{
public:
    DECLARE_CLASS( C_WeaponINSShotgunBase, C_WeaponINSBase );
    DECLARE_CLIENTCLASS();
};

IMPLEMENT_CLIENTCLASS_DT( C_WeaponINSShotgunBase, DT_WeaponINSShotgunBase, CWeaponINSShotgunBase )
END_RECV_TABLE()

class C_WeaponINSGrenadeBase : public C_WeaponINSBase
{
public:
    DECLARE_CLASS( C_WeaponINSGrenadeBase, C_WeaponINSBase );
    DECLARE_CLIENTCLASS();
};

IMPLEMENT_CLIENTCLASS_DT( C_WeaponINSGrenadeBase, DT_WeaponINSGrenadeBase, CWeaponINSGrenadeBase )
END_RECV_TABLE()

class CHudINSScope : public CHudElement, public vgui::Panel
{
    DECLARE_CLASS_SIMPLE( CHudINSScope, vgui::Panel );

public:
    CHudINSScope( const char *pElementName );
    virtual void Init( void );
    virtual void VidInit( void );
    virtual bool ShouldDraw( void );
    virtual void Paint( void );

private:
    int m_nTexL42A1;
    int m_nTexM14;
    int m_nTexSVD;
    int m_nTexBlack;
    vgui::HFont m_hEditFont;
};

DECLARE_HUDELEMENT( CHudINSScope );

CHudINSScope::CHudINSScope( const char *pElementName )
    : CHudElement( pElementName ), BaseClass( NULL, "HudINSScope" )
{
    SetParent( g_pClientMode->GetViewport() );
    SetHiddenBits( HIDEHUD_PLAYERDEAD );
    m_nTexL42A1 = m_nTexM14 = m_nTexSVD = m_nTexBlack = 0;
    m_hEditFont = vgui::INVALID_FONT;
}

void CHudINSScope::Init( void ) {}

void CHudINSScope::VidInit( void )
{
    m_nTexL42A1 = vgui::surface()->CreateNewTextureID();
    vgui::surface()->DrawSetTextureFile( m_nTexL42A1, "ins/models/weapons/lense/crosshair_l42a1", true, false );

    m_nTexM14 = vgui::surface()->CreateNewTextureID();
    vgui::surface()->DrawSetTextureFile( m_nTexM14, "ins/models/weapons/lense/crosshair_m14", true, false );

    m_nTexSVD = vgui::surface()->CreateNewTextureID();
    vgui::surface()->DrawSetTextureFile( m_nTexSVD, "ins/models/weapons/lense/lense_svd", true, false );

    m_nTexBlack = vgui::surface()->CreateNewTextureID();
    vgui::surface()->DrawSetTextureFile( m_nTexBlack, "ins/models/weapons/lense/black", true, false );

    if ( vgui::scheme() )
    {
        vgui::IScheme *pScheme = vgui::scheme()->GetIScheme( vgui::scheme()->GetDefaultScheme() );
        if ( pScheme )
        {
            m_hEditFont = pScheme->GetFont( "DefaultFixedOutline", true );
            if ( m_hEditFont == vgui::INVALID_FONT )
                m_hEditFont = pScheme->GetFont( "HudDefault", true );
            if ( m_hEditFont == vgui::INVALID_FONT )
                m_hEditFont = pScheme->GetFont( "Default", true );
        }
    }
}

bool CHudINSScope::ShouldDraw( void )
{
    C_BasePlayer *pPlayer = C_BasePlayer::GetLocalPlayer();
    if ( !pPlayer || !CHudElement::ShouldDraw() )
        return false;

    C_WeaponINSBase *pWeapon = dynamic_cast<C_WeaponINSBase *>( pPlayer->GetActiveWeapon() );
    if ( !pWeapon )
        return false;

    return ( ( pWeapon->m_nScopeAlpha > 0 && pWeapon->m_iScopeType != INS_SCOPE_NONE ) || ins_vm_edit.GetBool() );
}

void CHudINSScope::Paint( void )
{
    C_BasePlayer *pPlayer = C_BasePlayer::GetLocalPlayer();
    if ( !pPlayer )
        return;

    C_WeaponINSBase *pWeapon = dynamic_cast<C_WeaponINSBase *>( pPlayer->GetActiveWeapon() );
    if ( !pWeapon )
        return;

    int scrW, scrH;
    vgui::surface()->GetScreenSize( scrW, scrH );

    if ( pWeapon->m_nScopeAlpha > 0 && pWeapon->m_iScopeType != INS_SCOPE_NONE )
    {
        const int barW = ( scrW - scrH ) / 2;

        int tex = m_nTexL42A1;
        if ( pWeapon->m_iScopeType == INS_SCOPE_M14 ) tex = m_nTexM14;
        else if ( pWeapon->m_iScopeType == INS_SCOPE_SVD ) tex = m_nTexSVD;

        vgui::surface()->DrawSetColor( 255, 255, 255, pWeapon->m_nScopeAlpha );
        vgui::surface()->DrawSetTexture( tex );
        vgui::surface()->DrawTexturedRect( barW, 0, barW + scrH, scrH );

        if ( barW > 0 )
        {
            vgui::surface()->DrawSetTexture( m_nTexBlack );
            vgui::surface()->DrawTexturedRect( 0, 0, barW, scrH );
            vgui::surface()->DrawTexturedRect( scrH + barW, 0, scrW, scrH );
        }
    }

    if ( ins_vm_edit.GetBool() )
    {
        vgui::surface()->DrawSetColor( 16, 20, 24, 210 );
        vgui::surface()->DrawFilledRect( 16, 16, 560, 118 );
        vgui::surface()->DrawSetColor( 120, 210, 140, 220 );
        vgui::surface()->DrawOutlinedRect( 16, 16, 560, 118 );

        if ( m_hEditFont != vgui::INVALID_FONT )
        {
            const bool bIron = pWeapon->m_bIronSights;
            float px = bIron ? ins_vm_iron_pos_x.GetFloat() : ins_vm_pos_x.GetFloat();
            float py = bIron ? ins_vm_iron_pos_y.GetFloat() : ins_vm_pos_y.GetFloat();
            float pz = bIron ? ins_vm_iron_pos_z.GetFloat() : ins_vm_pos_z.GetFloat();
            float ax = bIron ? ins_vm_iron_ang_x.GetFloat() : ins_vm_ang_x.GetFloat();
            float ay = bIron ? ins_vm_iron_ang_y.GetFloat() : ins_vm_ang_y.GetFloat();
            float az = bIron ? ins_vm_iron_ang_z.GetFloat() : ins_vm_ang_z.GetFloat();

            wchar_t wszLine1[160], wszLine2[160], wszLine3[160], wszLine4[160];
            V_snwprintf( wszLine1, ARRAYSIZE( wszLine1 ), L"INS VM EDITOR: %S  [%ls]",
                         INSGetClientWeaponKey( pWeapon ), bIron ? L"IRONSIGHTS" : L"HIPFIRE" );
            V_snwprintf( wszLine2, ARRAYSIZE( wszLine2 ), L"POS (R / F / U):  %.2f   %.2f   %.2f", px, py, pz );
            V_snwprintf( wszLine3, ARRAYSIZE( wszLine3 ), L"ANG (P / Y / R):  %.2f   %.2f   %.2f", ax, ay, az );
            V_snwprintf( wszLine4, ARRAYSIZE( wszLine4 ), L"ins_vm_nudge <r f u> | ins_vm_nudge_ang <p y r> | ins_vm_save | ins_vm_reload" );

            vgui::surface()->DrawSetTextFont( m_hEditFont );
            vgui::surface()->DrawSetTextColor( 140, 255, 160, 255 );
            vgui::surface()->DrawSetTextPos( 26, 24 );
            vgui::surface()->DrawPrintText( wszLine1, wcslen( wszLine1 ) );

            vgui::surface()->DrawSetTextColor( 235, 240, 245, 255 );
            vgui::surface()->DrawSetTextPos( 26, 46 );
            vgui::surface()->DrawPrintText( wszLine2, wcslen( wszLine2 ) );

            vgui::surface()->DrawSetTextPos( 26, 66 );
            vgui::surface()->DrawPrintText( wszLine3, wcslen( wszLine3 ) );

            vgui::surface()->DrawSetTextColor( 185, 200, 215, 230 );
            vgui::surface()->DrawSetTextPos( 26, 90 );
            vgui::surface()->DrawPrintText( wszLine4, wcslen( wszLine4 ) );
        }
    }
}

#endif // !CLIENT_DLL


#ifndef CLIENT_DLL

//=============================================================================
// SECTION 2: PROJECTILE & GRENADE ENTITIES (5 ENTITIES)
//=============================================================================

// ----------------------------------------------------------------------------
// 2.1 ent_ins_m18 : M18 Smoke Grenade Entity (2.0s fuse, 20s smoke cloud)
// ----------------------------------------------------------------------------
class CEntInsM18 : public CBaseAnimating
{
    DECLARE_CLASS( CEntInsM18, CBaseAnimating );
    DECLARE_DATADESC();

public:
    void    Precache( void );
    void    Spawn( void );
    void    Think( void );
    void    VPhysicsCollision( int index, gamevcollisionevent_t *pEvent );

private:
    bool    m_bExploded;
    float   m_flExplodeTime;
};

LINK_ENTITY_TO_CLASS( ent_ins_m18, CEntInsM18 );

BEGIN_DATADESC( CEntInsM18 )
    DEFINE_FIELD( m_bExploded, FIELD_BOOLEAN ),
    DEFINE_FIELD( m_flExplodeTime, FIELD_TIME ),
END_DATADESC()

void CEntInsM18::Precache( void )
{
    PrecacheModel( "models/ins/weapons/w_gren_m18.mdl" );
    PrecacheScriptSound( "BaseSmokeEffect.Sound" );
    PrecacheScriptSound( "Grenade_INS.Bounce" );
    BaseClass::Precache();
}

void CEntInsM18::Spawn( void )
{
    Precache();
    SetModel( "models/ins/weapons/w_gren_m18.mdl" );
    SetMoveType( MOVETYPE_VPHYSICS );
    SetSolid( SOLID_VPHYSICS );
    VPhysicsInitNormal( SOLID_VPHYSICS, 0, false );
    SetCollisionGroup( COLLISION_GROUP_WEAPON );
    AddEffects( EF_NOSHADOW );

    m_bExploded     = false;
    m_flExplodeTime = gpGlobals->curtime + 2.0f;
    SetNextThink( gpGlobals->curtime );
}

void CEntInsM18::Think( void )
{
    if ( !m_bExploded )
    {
        for ( int i = 0; i < 6; ++i )
        {
            CBaseEntity *pSmoke = CreateEntityByName( "env_smoketrail" );
            if ( pSmoke )
            {
                pSmoke->KeyValue( "startsize", "8" );
                pSmoke->KeyValue( "endsize", "5" );
                pSmoke->KeyValue( "spawnradius", "4" );
                pSmoke->KeyValue( "opacity", "1" );
                pSmoke->KeyValue( "spawnrate", "5" );
                pSmoke->KeyValue( "lifetime", "0.5" );
                pSmoke->SetAbsOrigin( GetAbsOrigin() );
                pSmoke->SetParent( this );
                DispatchSpawn( pSmoke );
                pSmoke->SetNextThink( gpGlobals->curtime + 0.5f );
                UTIL_Remove( pSmoke );
            }
        }

        if ( m_flExplodeTime <= gpGlobals->curtime )
        {
            EmitSound( "BaseSmokeEffect.Sound" );
            for ( int i = 0; i < 6; ++i )
            {
                SmokeTrail *pTrail = SmokeTrail::CreateSmokeTrail();
                if ( pTrail )
                {
                    pTrail->m_SpawnRate     = 10.0f;
                    pTrail->m_ParticleLifetime = 20.0f;
                    pTrail->m_StartSize     = 640.0f;
                    pTrail->m_EndSize       = 512.0f;
                    pTrail->m_SpawnRadius   = 196.0f;
                    pTrail->m_Opacity       = 1.0f;
                    pTrail->FollowEntity( this );
                    pTrail->SetLifetime( 20.0f );
                }
            }
            m_bExploded = true;
        }
    }
    SetNextThink( gpGlobals->curtime + 0.1f );
}

void CEntInsM18::VPhysicsCollision( int index, gamevcollisionevent_t *pEvent )
{
    EmitSound( "Grenade_INS.Bounce" );
    BaseClass::VPhysicsCollision( index, pEvent );
}

// ----------------------------------------------------------------------------
// 2.2 ent_ins_m203_projectile : 40mm M203 Grenade Round (Impact + Water Dud)
// ----------------------------------------------------------------------------
class CEntInsM203Projectile : public CBaseAnimating
{
    DECLARE_CLASS( CEntInsM203Projectile, CBaseAnimating );
    DECLARE_DATADESC();

public:
    void    Precache( void );
    void    Spawn( void );
    void    Think( void );
    void    VPhysicsCollision( int index, gamevcollisionevent_t *pEvent );
    void    UpdateOnRemove( void );

private:
    bool    m_bRemoving;
};

LINK_ENTITY_TO_CLASS( ent_ins_m203_projectile, CEntInsM203Projectile );

BEGIN_DATADESC( CEntInsM203Projectile )
    DEFINE_FIELD( m_bRemoving, FIELD_BOOLEAN ),
END_DATADESC()

void CEntInsM203Projectile::Precache( void )
{
    PrecacheModel( "models/ins/weapons/w_projectile_m203.mdl" );
    BaseClass::Precache();
}

void CEntInsM203Projectile::Spawn( void )
{
    Precache();
    SetModel( "models/ins/weapons/w_projectile_m203.mdl" );
    SetMoveType( MOVETYPE_VPHYSICS );
    SetSolid( SOLID_VPHYSICS );
    VPhysicsInitNormal( SOLID_VPHYSICS, 0, false );
    SetCollisionGroup( COLLISION_GROUP_INTERACTIVE );
    AddEffects( EF_NOSHADOW );

    m_bRemoving = false;
    SetNextThink( gpGlobals->curtime );
}

void CEntInsM203Projectile::Think( void )
{
    if ( GetWaterLevel() > 0 && !m_bRemoving )
    {
        m_bRemoving = true;
        UTIL_Remove( this );
        return;
    }
    SetNextThink( gpGlobals->curtime + 0.05f );
}

void CEntInsM203Projectile::VPhysicsCollision( int index, gamevcollisionevent_t *pEvent )
{
    if ( m_bRemoving )
        return;
    m_bRemoving = true;
    SetMoveType( MOVETYPE_NONE );
    SetSolid( SOLID_NONE );
    SetCollisionGroup( COLLISION_GROUP_NONE );
    UTIL_Remove( this );
}

void CEntInsM203Projectile::UpdateOnRemove( void )
{
    ExplosionCreate( GetAbsOrigin(), GetAbsAngles(), GetOwnerEntity(), 150, 512,
                     SF_ENVEXPLOSION_NOSPARKS, 0.0f, this );
    BaseClass::UpdateOnRemove();
}

// ----------------------------------------------------------------------------
// 2.3 ent_ins_m67 : M67 Frag Grenade (4.0s fuse, 150 dmg / 512 radius)
// ----------------------------------------------------------------------------
class CEntInsM67 : public CBaseAnimating
{
    DECLARE_CLASS( CEntInsM67, CBaseAnimating );
    DECLARE_DATADESC();

public:
    void    Precache( void );
    void    Spawn( void );
    void    Think( void );
    void    VPhysicsCollision( int index, gamevcollisionevent_t *pEvent );
    void    UpdateOnRemove( void );

private:
    float   m_flExplodeTime;
};

LINK_ENTITY_TO_CLASS( ent_ins_m67, CEntInsM67 );

BEGIN_DATADESC( CEntInsM67 )
    DEFINE_FIELD( m_flExplodeTime, FIELD_TIME ),
END_DATADESC()

void CEntInsM67::Precache( void )
{
    PrecacheModel( "models/ins/weapons/w_gren_m67.mdl" );
    PrecacheScriptSound( "Grenade_INS.Bounce" );
    BaseClass::Precache();
}

void CEntInsM67::Spawn( void )
{
    Precache();
    SetModel( "models/ins/weapons/w_gren_m67.mdl" );
    SetMoveType( MOVETYPE_VPHYSICS );
    SetSolid( SOLID_VPHYSICS );
    VPhysicsInitNormal( SOLID_VPHYSICS, 0, false );
    SetCollisionGroup( COLLISION_GROUP_WEAPON );
    AddEffects( EF_NOSHADOW );

    m_flExplodeTime = gpGlobals->curtime + 4.0f;
    SetNextThink( gpGlobals->curtime );
}

void CEntInsM67::Think( void )
{
    SmokeTrail *pTrail = SmokeTrail::CreateSmokeTrail();
    if ( pTrail )
    {
        pTrail->m_SpawnRate        = 5.0f;
        pTrail->m_ParticleLifetime = 0.5f;
        pTrail->m_StartSize        = 8.0f;
        pTrail->m_EndSize          = 5.0f;
        pTrail->m_SpawnRadius      = 4.0f;
        pTrail->m_Opacity          = 1.0f;
        pTrail->FollowEntity( this );
        pTrail->SetLifetime( 0.5f );
    }

    if ( m_flExplodeTime <= gpGlobals->curtime )
    {
        UTIL_Remove( this );
        return;
    }
    SetNextThink( gpGlobals->curtime + 0.1f );
}

void CEntInsM67::VPhysicsCollision( int index, gamevcollisionevent_t *pEvent )
{
    EmitSound( "Grenade_INS.Bounce" );
    BaseClass::VPhysicsCollision( index, pEvent );
}

void CEntInsM67::UpdateOnRemove( void )
{
    ExplosionCreate( GetAbsOrigin(), GetAbsAngles(), GetOwnerEntity(), 150, 512,
                     0, 0.0f, this );
    BaseClass::UpdateOnRemove();
}

// ----------------------------------------------------------------------------
// 2.4 ent_ins_rgd5 : RGD-5 Frag Grenade (3.2s fuse, 150 dmg / 512 radius)
// ----------------------------------------------------------------------------
class CEntInsRGD5 : public CBaseAnimating
{
    DECLARE_CLASS( CEntInsRGD5, CBaseAnimating );
    DECLARE_DATADESC();

public:
    void    Precache( void );
    void    Spawn( void );
    void    Think( void );
    void    VPhysicsCollision( int index, gamevcollisionevent_t *pEvent );
    void    UpdateOnRemove( void );

private:
    float   m_flExplodeTime;
};

LINK_ENTITY_TO_CLASS( ent_ins_rgd5, CEntInsRGD5 );

BEGIN_DATADESC( CEntInsRGD5 )
    DEFINE_FIELD( m_flExplodeTime, FIELD_TIME ),
END_DATADESC()

void CEntInsRGD5::Precache( void )
{
    PrecacheModel( "models/ins/weapons/w_gren_rgd5.mdl" );
    PrecacheScriptSound( "Grenade_INS.Bounce" );
    BaseClass::Precache();
}

void CEntInsRGD5::Spawn( void )
{
    Precache();
    SetModel( "models/ins/weapons/w_gren_rgd5.mdl" );
    SetMoveType( MOVETYPE_VPHYSICS );
    SetSolid( SOLID_VPHYSICS );
    VPhysicsInitNormal( SOLID_VPHYSICS, 0, false );
    SetCollisionGroup( COLLISION_GROUP_WEAPON );
    AddEffects( EF_NOSHADOW );

    m_flExplodeTime = gpGlobals->curtime + 3.2f;
    SetNextThink( gpGlobals->curtime );
}

void CEntInsRGD5::Think( void )
{
    SmokeTrail *pTrail = SmokeTrail::CreateSmokeTrail();
    if ( pTrail )
    {
        pTrail->m_SpawnRate        = 10.0f;
        pTrail->m_ParticleLifetime = 0.5f;
        pTrail->m_StartSize        = 8.0f;
        pTrail->m_EndSize          = 5.0f;
        pTrail->m_SpawnRadius      = 4.0f;
        pTrail->m_Opacity          = 1.0f;
        pTrail->FollowEntity( this );
        pTrail->SetLifetime( 0.5f );
    }

    if ( m_flExplodeTime <= gpGlobals->curtime )
    {
        UTIL_Remove( this );
        return;
    }
    SetNextThink( gpGlobals->curtime + 0.1f );
}

void CEntInsRGD5::VPhysicsCollision( int index, gamevcollisionevent_t *pEvent )
{
    EmitSound( "Grenade_INS.Bounce" );
    BaseClass::VPhysicsCollision( index, pEvent );
}

void CEntInsRGD5::UpdateOnRemove( void )
{
    ExplosionCreate( GetAbsOrigin(), GetAbsAngles(), GetOwnerEntity(), 150, 512,
                     0, 0.0f, this );
    BaseClass::UpdateOnRemove();
}

// ----------------------------------------------------------------------------
// 2.5 ent_ins_rpg7_projectile : PG-7V Rocket Warhead (Impact Detonation)
// ----------------------------------------------------------------------------
class CEntInsRPG7Projectile : public CBaseAnimating
{
    DECLARE_CLASS( CEntInsRPG7Projectile, CBaseAnimating );
    DECLARE_DATADESC();

public:
    void    Precache( void );
    void    Spawn( void );
    void    Think( void );
    void    VPhysicsCollision( int index, gamevcollisionevent_t *pEvent );
    void    UpdateOnRemove( void );
};

LINK_ENTITY_TO_CLASS( ent_ins_rpg7_projectile, CEntInsRPG7Projectile );

BEGIN_DATADESC( CEntInsRPG7Projectile )
END_DATADESC()

void CEntInsRPG7Projectile::Precache( void )
{
    PrecacheModel( "models/ins/weapons/w_projectile_rpg7.mdl" );
    BaseClass::Precache();
}

void CEntInsRPG7Projectile::Spawn( void )
{
    Precache();
    SetModel( "models/ins/weapons/w_projectile_rpg7.mdl" );
    SetMoveType( MOVETYPE_VPHYSICS );
    SetSolid( SOLID_VPHYSICS );
    VPhysicsInitNormal( SOLID_VPHYSICS, 0, false );
    SetCollisionGroup( COLLISION_GROUP_INTERACTIVE );
    AddEffects( EF_NOSHADOW );
    SetNextThink( gpGlobals->curtime );
}

void CEntInsRPG7Projectile::Think( void )
{
    SmokeTrail *pTrail = SmokeTrail::CreateSmokeTrail();
    if ( pTrail )
    {
        pTrail->m_SpawnRate        = 10.0f;
        pTrail->m_ParticleLifetime = 1.0f;
        pTrail->m_StartSize        = 16.0f;
        pTrail->m_EndSize          = 12.0f;
        pTrail->m_SpawnRadius      = 8.0f;
        pTrail->m_Opacity          = 1.0f;
        pTrail->FollowEntity( this );
        pTrail->SetLifetime( 1.0f );
    }
    SetNextThink( gpGlobals->curtime + 0.05f );
}

void CEntInsRPG7Projectile::VPhysicsCollision( int index, gamevcollisionevent_t *pEvent )
{
    SetMoveType( MOVETYPE_NONE );
    SetSolid( SOLID_NONE );
    SetCollisionGroup( COLLISION_GROUP_NONE );
    UTIL_Remove( this );
}

void CEntInsRPG7Projectile::UpdateOnRemove( void )
{
    ExplosionCreate( GetAbsOrigin(), GetAbsAngles(), GetOwnerEntity(), 150, 512,
                     0, 0.0f, this );
    BaseClass::UpdateOnRemove();
}


//=============================================================================
// SECTION 3: FIREARM & LAUNCHER SWEP CLASSES (19 WEAPONS)
//=============================================================================

// ----------------------------------------------------------------------------
// SECTION 3A: PISTOLS (weapon_ins_1911, weapon_ins_m9, weapon_ins_makarov)
// ----------------------------------------------------------------------------

// === 1. weapon_ins_1911 : MEU SOC 1911 =====================================
class CWeaponINS1911 : public CWeaponINSBase
{
    DECLARE_CLASS( CWeaponINS1911, CWeaponINSBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();
    DECLARE_ACTTABLE();

public:
    virtual const INSWeaponConfig_t &GetINSConfig() const
    {
        static const INSWeaponConfig_t cfg = {
            "MEU SOC 1911",
            "models/ins/weapons/v_pist_1911.mdl",
            "models/ins/weapons/w_pist_1911.mdl",
            INS_AMMO_45ACP, "none",
            "Weapon_INS_1911.Single", "Weapon_INS_1911.Echo", "Weapon_INS_1911.Empty",
            1, 5, 30, 31, 1, 35.0f, 0.1f, 0.01f, 0.0f, 1.0f, true, false, false,
            2.5f, 0.5f, 1.9f, 2.9f, false,
            80.0f, 0.0f, INS_SCOPE_NONE, false,
            -2.5f, 0.1f, -1.25f, 0.1f,
            true, true, true, true, true, true
        };
        return cfg;
    }
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINS1911, DT_WeaponINS1911 )
END_SEND_TABLE()
LINK_ENTITY_TO_CLASS( weapon_ins_1911, CWeaponINS1911 );
PRECACHE_WEAPON_REGISTER( weapon_ins_1911 );
BEGIN_DATADESC( CWeaponINS1911 )
END_DATADESC()
acttable_t CWeaponINS1911::m_acttable[] = {
    { ACT_RANGE_ATTACK1, ACT_RANGE_ATTACK_PISTOL, true },
    { ACT_RELOAD, ACT_RELOAD_PISTOL, true },
    { ACT_IDLE, ACT_IDLE_PISTOL, true },
    { ACT_IDLE_ANGRY, ACT_IDLE_ANGRY_PISTOL, true },
    { ACT_WALK, ACT_WALK_PISTOL, true },
    { ACT_WALK_AIM, ACT_WALK_AIM_PISTOL, true },
    { ACT_RUN, ACT_RUN_PISTOL, true },
    { ACT_RUN_AIM, ACT_RUN_AIM_PISTOL, true },
    { ACT_GESTURE_RANGE_ATTACK1, ACT_GESTURE_RANGE_ATTACK_PISTOL, true },
    { ACT_GESTURE_RELOAD, ACT_GESTURE_RELOAD_PISTOL, true },
};
IMPLEMENT_ACTTABLE( CWeaponINS1911 );

// === 2. weapon_ins_m9 : M9 PISTOL ==========================================
class CWeaponINSM9 : public CWeaponINSBase
{
    DECLARE_CLASS( CWeaponINSM9, CWeaponINSBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();
    DECLARE_ACTTABLE();

public:
    virtual const INSWeaponConfig_t &GetINSConfig() const
    {
        static const INSWeaponConfig_t cfg = {
            "M9 PISTOL",
            "models/ins/weapons/v_pist_m9.mdl",
            "models/ins/weapons/w_pist_m9.mdl",
            INS_AMMO_9MM, "none",
            "Weapon_INS_M9.Single", "Weapon_INS_M9.Echo", "Weapon_INS_M9.Empty",
            1, 5, 15, 15, 1, 40.0f, 0.1f, 0.01f, 0.0f, 1.0f, false, false, false,
            2.5f, 0.5f, 1.9f, 2.9f, false,
            80.0f, 0.0f, INS_SCOPE_NONE, false,
            -4.0f, 0.1f, -2.0f, 0.1f,
            true, true, true, true, true, true
        };
        return cfg;
    }
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSM9, DT_WeaponINSM9 )
END_SEND_TABLE()
LINK_ENTITY_TO_CLASS( weapon_ins_m9, CWeaponINSM9 );
PRECACHE_WEAPON_REGISTER( weapon_ins_m9 );
BEGIN_DATADESC( CWeaponINSM9 )
END_DATADESC()
acttable_t CWeaponINSM9::m_acttable[] = {
    { ACT_RANGE_ATTACK1, ACT_RANGE_ATTACK_PISTOL, true },
    { ACT_RELOAD, ACT_RELOAD_PISTOL, true },
    { ACT_IDLE, ACT_IDLE_PISTOL, true },
    { ACT_IDLE_ANGRY, ACT_IDLE_ANGRY_PISTOL, true },
    { ACT_WALK, ACT_WALK_PISTOL, true },
    { ACT_RUN, ACT_RUN_PISTOL, true },
    { ACT_GESTURE_RANGE_ATTACK1, ACT_GESTURE_RANGE_ATTACK_PISTOL, true },
    { ACT_GESTURE_RELOAD, ACT_GESTURE_RELOAD_PISTOL, true },
};
IMPLEMENT_ACTTABLE( CWeaponINSM9 );

// === 3. weapon_ins_makarov : MAKAROV PM ====================================
class CWeaponINSMakarov : public CWeaponINSBase
{
    DECLARE_CLASS( CWeaponINSMakarov, CWeaponINSBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();
    DECLARE_ACTTABLE();

public:
    virtual const INSWeaponConfig_t &GetINSConfig() const
    {
        static const INSWeaponConfig_t cfg = {
            "MAKAROV PM",
            "models/ins/weapons/v_pist_makarov.mdl",
            "models/ins/weapons/w_pist_makarov.mdl",
            INS_AMMO_9MM, "none",
            "Weapon_INS_Makarov.Single", "Weapon_INS_Makarov.Echo", "Weapon_INS_Makarov.Empty",
            1, 5, 10, 10, 1, 40.0f, 0.1f, 0.01f, 0.0f, 1.0f, false, false, false,
            2.5f, 0.5f, 1.9f, 2.8f, false,
            80.0f, 0.0f, INS_SCOPE_NONE, false,
            -4.0f, 0.1f, -3.0f, 0.1f,
            true, true, true, true, true, true
        };
        return cfg;
    }
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSMakarov, DT_WeaponINSMakarov )
END_SEND_TABLE()
LINK_ENTITY_TO_CLASS( weapon_ins_makarov, CWeaponINSMakarov );
PRECACHE_WEAPON_REGISTER( weapon_ins_makarov );
BEGIN_DATADESC( CWeaponINSMakarov )
END_DATADESC()
acttable_t CWeaponINSMakarov::m_acttable[] = {
    { ACT_RANGE_ATTACK1, ACT_RANGE_ATTACK_PISTOL, true },
    { ACT_RELOAD, ACT_RELOAD_PISTOL, true },
    { ACT_IDLE, ACT_IDLE_PISTOL, true },
    { ACT_IDLE_ANGRY, ACT_IDLE_ANGRY_PISTOL, true },
    { ACT_WALK, ACT_WALK_PISTOL, true },
    { ACT_RUN, ACT_RUN_PISTOL, true },
    { ACT_GESTURE_RANGE_ATTACK1, ACT_GESTURE_RANGE_ATTACK_PISTOL, true },
    { ACT_GESTURE_RELOAD, ACT_GESTURE_RELOAD_PISTOL, true },
};
IMPLEMENT_ACTTABLE( CWeaponINSMakarov );


// ----------------------------------------------------------------------------
// SECTION 3B: ASSAULT & BATTLE RIFLES
// (ak47, aks74u, fnfal, m16a4, m16m203, m4, m4med, sks)
// ----------------------------------------------------------------------------

// === 4. weapon_ins_ak47 : AK-47 ============================================
class CWeaponINSAK47 : public CWeaponINSBase
{
    DECLARE_CLASS( CWeaponINSAK47, CWeaponINSBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();
    DECLARE_ACTTABLE();

public:
    virtual const INSWeaponConfig_t &GetINSConfig() const
    {
        static const INSWeaponConfig_t cfg = {
            "AK-47",
            "models/ins/weapons/v_rif_ak47.mdl",
            "models/ins/weapons/w_rif_ak47.mdl",
            INS_AMMO_762MM, "none",
            "Weapon_INS_AK47.Single", "Weapon_INS_AK47.Echo", "Weapon_INS_AK47.Empty",
            2, 25, 30, 30, 1, 35.0f, 0.1f, 0.0185f, 0.0f, 1.0f, true, true, false,
            3.5f, 1.0f, 2.6f, 3.8f, false,
            73.0f, 0.0f, INS_SCOPE_NONE, false,
            -1.0f, 0.2f, 0.0f, 0.0f,
            false, true, true, true, true, false
        };
        return cfg;
    }
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSAK47, DT_WeaponINSAK47 )
END_SEND_TABLE()
LINK_ENTITY_TO_CLASS( weapon_ins_ak47, CWeaponINSAK47 );
PRECACHE_WEAPON_REGISTER( weapon_ins_ak47 );
BEGIN_DATADESC( CWeaponINSAK47 )
END_DATADESC()
acttable_t CWeaponINSAK47::m_acttable[] = {
    { ACT_RANGE_ATTACK1, ACT_RANGE_ATTACK_AR2, true },
    { ACT_RELOAD, ACT_RELOAD_SMG1, true },
    { ACT_IDLE, ACT_IDLE_RPG, true },
    { ACT_IDLE_ANGRY, ACT_IDLE_ANGRY_SMG1, true },
    { ACT_WALK, ACT_WALK_RIFLE, true },
    { ACT_WALK_AIM, ACT_WALK_AIM_RIFLE, true },
    { ACT_RUN, ACT_RUN_RIFLE, true },
    { ACT_RUN_AIM, ACT_RUN_AIM_RIFLE, true },
    { ACT_GESTURE_RANGE_ATTACK1, ACT_GESTURE_RANGE_ATTACK_AR2, true },
    { ACT_GESTURE_RELOAD, ACT_GESTURE_RELOAD_SMG1, true },
};
IMPLEMENT_ACTTABLE( CWeaponINSAK47 );

// === 5. weapon_ins_aks74u : AKS-74U ========================================
class CWeaponINSAKS74U : public CWeaponINSBase
{
    DECLARE_CLASS( CWeaponINSAKS74U, CWeaponINSBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();
    DECLARE_ACTTABLE();

public:
    virtual const INSWeaponConfig_t &GetINSConfig() const
    {
        static const INSWeaponConfig_t cfg = {
            "AKS-74U",
            "models/ins/weapons/v_rif_aks74u.mdl",
            "models/ins/weapons/w_rif_aks74u.mdl",
            INS_AMMO_556MM, "none",
            "Weapon_INS_AKS74U.Single", "Weapon_INS_AKS74U.Echo", "Weapon_INS_AK47.Empty",
            2, 25, 30, 30, 1, 55.0f, 0.092f, 0.02f, 0.0f, 1.0f, true, true, false,
            3.0f, 1.0f, 2.6f, 4.0f, false,
            72.0f, 0.0f, INS_SCOPE_NONE, false,
            -2.2f, 0.1f, -0.5f, 0.1f,
            false, false, true, true, true, false
        };
        return cfg;
    }
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSAKS74U, DT_WeaponINSAKS74U )
END_SEND_TABLE()
LINK_ENTITY_TO_CLASS( weapon_ins_aks74u, CWeaponINSAKS74U );
PRECACHE_WEAPON_REGISTER( weapon_ins_aks74u );
BEGIN_DATADESC( CWeaponINSAKS74U )
END_DATADESC()
acttable_t CWeaponINSAKS74U::m_acttable[] = {
    { ACT_RANGE_ATTACK1, ACT_RANGE_ATTACK_AR2, true },
    { ACT_RELOAD, ACT_RELOAD_SMG1, true },
    { ACT_IDLE, ACT_IDLE_RPG, true },
    { ACT_IDLE_ANGRY, ACT_IDLE_ANGRY_SMG1, true },
    { ACT_WALK, ACT_WALK_RIFLE, true },
    { ACT_WALK_AIM, ACT_WALK_AIM_RIFLE, true },
    { ACT_RUN, ACT_RUN_RIFLE, true },
    { ACT_RUN_AIM, ACT_RUN_AIM_RIFLE, true },
    { ACT_GESTURE_RANGE_ATTACK1, ACT_GESTURE_RANGE_ATTACK_AR2, true },
    { ACT_GESTURE_RELOAD, ACT_GESTURE_RELOAD_SMG1, true },
};
IMPLEMENT_ACTTABLE( CWeaponINSAKS74U );

// === 6. weapon_ins_fnfal : L1A1 / FN FAL ===================================
class CWeaponINSFNFAL : public CWeaponINSBase
{
    DECLARE_CLASS( CWeaponINSFNFAL, CWeaponINSBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();
    DECLARE_ACTTABLE();

public:
    virtual const INSWeaponConfig_t &GetINSConfig() const
    {
        static const INSWeaponConfig_t cfg = {
            "L1A1",
            "models/ins/weapons/v_rif_fnfal.mdl",
            "models/ins/weapons/w_rif_fnfal.mdl",
            INS_AMMO_762MM, "none",
            "Weapon_INS_FAL.Single", "Weapon_INS_FAL.Echo", "Weapon_INS_AK47.Empty",
            2, 25, 20, 20, 1, 75.0f, 0.092f, 0.0175f, 0.0f, 1.0f, false, false, false,
            3.0f, 0.5f, 1.8f, 2.8f, false,
            72.0f, 0.0f, INS_SCOPE_NONE, false,
            -2.5f, 0.1f, -0.5f, 0.1f,
            false, true, true, true, true, false
        };
        return cfg;
    }
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSFNFAL, DT_WeaponINSFNFAL )
END_SEND_TABLE()
LINK_ENTITY_TO_CLASS( weapon_ins_fnfal, CWeaponINSFNFAL );
PRECACHE_WEAPON_REGISTER( weapon_ins_fnfal );
BEGIN_DATADESC( CWeaponINSFNFAL )
END_DATADESC()
acttable_t CWeaponINSFNFAL::m_acttable[] = {
    { ACT_RANGE_ATTACK1, ACT_RANGE_ATTACK_AR2, true },
    { ACT_RELOAD, ACT_RELOAD_SMG1, true },
    { ACT_IDLE, ACT_IDLE_RPG, true },
    { ACT_IDLE_ANGRY, ACT_IDLE_ANGRY_SMG1, true },
    { ACT_WALK, ACT_WALK_RIFLE, true },
    { ACT_RUN, ACT_RUN_RIFLE, true },
    { ACT_GESTURE_RANGE_ATTACK1, ACT_GESTURE_RANGE_ATTACK_AR2, true },
    { ACT_GESTURE_RELOAD, ACT_GESTURE_RELOAD_SMG1, true },
};
IMPLEMENT_ACTTABLE( CWeaponINSFNFAL );

// === 7. weapon_ins_m16a4 : M16A4 (3-Round Burst / Semi Toggle) =============
class CWeaponINSM16A4 : public CWeaponINSBase
{
    DECLARE_CLASS( CWeaponINSM16A4, CWeaponINSBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();
    DECLARE_ACTTABLE();

public:
    virtual const INSWeaponConfig_t &GetINSConfig() const
    {
        static const INSWeaponConfig_t cfg = {
            "M16A4",
            "models/ins/weapons/v_rif_m16a4.mdl",
            "models/ins/weapons/w_rif_m16a4.mdl",
            INS_AMMO_556MM, "none",
            "Weapon_INS_M16A4.Single", "Weapon_INS_M16A4.Echo", "Weapon_INS_M16A4.Empty",
            2, 25, 30, 30, 1, 55.0f, 0.086f, 0.0165f, 0.0f, 1.0f, false, true, true,
            3.0f, 1.0f, 2.2f, 3.4f, false,
            75.0f, 0.0f, INS_SCOPE_NONE, false,
            -2.7f, 0.1f, -0.75f, 0.1f,
            false, true, true, true, true, false
        };
        return cfg;
    }
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSM16A4, DT_WeaponINSM16A4 )
END_SEND_TABLE()
LINK_ENTITY_TO_CLASS( weapon_ins_m16a4, CWeaponINSM16A4 );
PRECACHE_WEAPON_REGISTER( weapon_ins_m16a4 );
BEGIN_DATADESC( CWeaponINSM16A4 )
END_DATADESC()
acttable_t CWeaponINSM16A4::m_acttable[] = {
    { ACT_RANGE_ATTACK1, ACT_RANGE_ATTACK_AR2, true },
    { ACT_RELOAD, ACT_RELOAD_SMG1, true },
    { ACT_IDLE, ACT_IDLE_RPG, true },
    { ACT_IDLE_ANGRY, ACT_IDLE_ANGRY_SMG1, true },
    { ACT_WALK, ACT_WALK_RIFLE, true },
    { ACT_RUN, ACT_RUN_RIFLE, true },
    { ACT_GESTURE_RANGE_ATTACK1, ACT_GESTURE_RANGE_ATTACK_AR2, true },
    { ACT_GESTURE_RELOAD, ACT_GESTURE_RELOAD_SMG1, true },
};
IMPLEMENT_ACTTABLE( CWeaponINSM16A4 );

// === 8. weapon_ins_m16m203 : M16A4 M203 (+USE + ATTACK2 Launcher Mode) =====
class CWeaponINSM16M203 : public CWeaponINSBase
{
    DECLARE_CLASS( CWeaponINSM16M203, CWeaponINSBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();
    DECLARE_ACTTABLE();

public:
    CWeaponINSM16M203();

    virtual const INSWeaponConfig_t &GetINSConfig() const
    {
        static const INSWeaponConfig_t cfg = {
            "M16A4 M203",
            "models/ins/weapons/v_rif_m16m203.mdl",
            "models/ins/weapons/w_rif_m16m203.mdl",
            INS_AMMO_556MM, INS_AMMO_SMG1_GRENADE,
            "Weapon_INS_M16A4.Single", "Weapon_INS_M16A4.Echo", "Weapon_INS_M16A4.Empty",
            2, 25, 30, 30, 1, 55.0f, 0.086f, 0.0165f, 0.0f, 1.0f, false, true, true,
            3.0f, 1.0f, 2.2f, 3.4f, false,
            73.0f, 0.0f, INS_SCOPE_NONE, false,
            -2.5f, 0.1f, -0.75f, 0.1f,
            false, true, true, true, true, false
        };
        return cfg;
    }

    virtual void    Precache( void );
    virtual bool    Deploy( void );
    virtual bool    Holster( CBaseCombatWeapon *pSwitchingTo = NULL );
    virtual void    PrimaryAttack( void );
    virtual void    SecondaryAttack( void );
    virtual bool    Reload( void );
    virtual void    WeaponIdle( void );

protected:
    virtual void    EnterSprint( CBasePlayer *pPlayer );
    virtual void    LeaveSprint( CBasePlayer *pPlayer );
    virtual void    UpdateIdleAnimation( CBasePlayer *pPlayer );
    virtual void    HandleReloadTimer( CBasePlayer *pPlayer );

    bool    m_bM203Active;
    bool    m_bM203Loaded;
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSM16M203, DT_WeaponINSM16M203 )
END_SEND_TABLE()
LINK_ENTITY_TO_CLASS( weapon_ins_m16m203, CWeaponINSM16M203 );
PRECACHE_WEAPON_REGISTER( weapon_ins_m16m203 );

BEGIN_DATADESC( CWeaponINSM16M203 )
    DEFINE_FIELD( m_bM203Active, FIELD_BOOLEAN ),
    DEFINE_FIELD( m_bM203Loaded, FIELD_BOOLEAN ),
END_DATADESC()

acttable_t CWeaponINSM16M203::m_acttable[] = {
    { ACT_RANGE_ATTACK1, ACT_RANGE_ATTACK_AR2, true },
    { ACT_RELOAD, ACT_RELOAD_SMG1, true },
    { ACT_IDLE, ACT_IDLE_RPG, true },
    { ACT_IDLE_ANGRY, ACT_IDLE_ANGRY_SMG1, true },
    { ACT_WALK, ACT_WALK_RIFLE, true },
    { ACT_RUN, ACT_RUN_RIFLE, true },
    { ACT_GESTURE_RANGE_ATTACK1, ACT_GESTURE_RANGE_ATTACK_AR2, true },
    { ACT_GESTURE_RELOAD, ACT_GESTURE_RELOAD_SMG1, true },
};
IMPLEMENT_ACTTABLE( CWeaponINSM16M203 );

CWeaponINSM16M203::CWeaponINSM16M203()
{
    m_bM203Active = false;
    m_bM203Loaded = true;
}

void CWeaponINSM16M203::Precache( void )
{
    UTIL_PrecacheOther( "ent_ins_m203_projectile" );
    PrecacheScriptSound( "Weapon_INS_M16A4.M203" );
    PrecacheScriptSound( "Weapon_INS_M16A4.M203_Echo" );
    BaseClass::Precache();
}

bool CWeaponINSM16M203::Deploy( void )
{
    bool bWasFirst = m_bFirstTime;
    if ( !BaseClass::Deploy() )
        return false;

    if ( !bWasFirst && m_bM203Active )
    {
        SendWeaponAnim( ACT_VM_DRAW_DEPLOYED );
        m_flNextPrimaryAttack   = gpGlobals->curtime + 0.5f;
        m_flNextSecondaryAttack = gpGlobals->curtime + 0.5f;
        m_flReloadingTimer      = gpGlobals->curtime + 0.5f;
        m_flIdleTimer           = gpGlobals->curtime + SequenceDuration();
    }
    return true;
}

bool CWeaponINSM16M203::Holster( CBaseCombatWeapon *pSwitchingTo )
{
    return BaseClass::Holster( pSwitchingTo );
}

void CWeaponINSM16M203::PrimaryAttack( void )
{
    if ( !m_bM203Active )
    {
        // Clean single-ammo-take fix vs Lua double TakePrimaryAmmo quirk
        BaseClass::PrimaryAttack();
        return;
    }

    CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
    if ( !pPlayer || m_iReloadStage != 0 || m_bSprinting )
        return;

    if ( !m_bM203Loaded || pPlayer->GetAmmoCount( m_iSecondaryAmmoType ) <= 0 )
        return;

    Vector vecForward, vecRight, vecUp;
    QAngle angEyes = pPlayer->EyeAngles();
    AngleVectors( angEyes, &vecForward, &vecRight, &vecUp );

    Vector vecPos = m_bIronSights
        ? ( pPlayer->Weapon_ShootPosition() + vecForward * 4.0f + vecUp * -4.0f )
        : ( pPlayer->Weapon_ShootPosition() + vecForward * 4.0f + vecRight * 4.0f + vecUp * -4.0f );

    CBaseEntity *pGrenade = Create( "ent_ins_m203_projectile", vecPos, angEyes, pPlayer );
    if ( pGrenade )
    {
        IPhysicsObject *pPhys = pGrenade->VPhysicsGetObject();
        Vector vecVel = vecForward * 2000.0f;
        if ( pPhys )
            pPhys->SetVelocity( &vecVel, NULL );
        else
            pGrenade->SetAbsVelocity( vecVel );
    }

    EmitINSSound( pPlayer, "Weapon_INS_M16A4.M203" );
    EmitINSSound( pPlayer, "Weapon_INS_M16A4.M203_Echo" );
    SendWeaponAnim( m_bIronSights ? ACT_VM_PRIMARYATTACK_DEPLOYED_5 : ACT_VM_PRIMARYATTACK_4 );

    pPlayer->DoMuzzleFlash();
    QAngle angKick = pPlayer->EyeAngles();
    angKick.x -= 2.5f;
    angKick.y += INSRandRange( -0.1f, 0.1f );
    pPlayer->SnapEyeAngles( angKick );
    pPlayer->ViewPunchReset();
    pPlayer->ViewPunch( QAngle( -0.75f, INSRandRange( -0.1f, 0.1f ), 0.0f ) );

    pPlayer->RemoveAmmo( 1, m_iSecondaryAmmoType );
    m_bM203Loaded           = false;
    m_flNextPrimaryAttack   = gpGlobals->curtime + 0.086f;
    m_flNextSecondaryAttack = gpGlobals->curtime + 0.086f;
    m_bIdleQueued           = true;
    m_flIdleTimer           = gpGlobals->curtime + SequenceDuration();
}

void CWeaponINSM16M203::SecondaryAttack( void )
{
    CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
    if ( !pPlayer || m_iBurstStage != 0 || m_bReloading || m_iReloadStage != 0 || m_bSprinting )
        return;

    // +USE + +ATTACK2 toggles M203 launcher mode
    if ( pPlayer->m_nButtons & IN_USE )
    {
        m_bM203Active = !m_bM203Active;
        SendWeaponAnim( m_bM203Active ? ACT_VM_DEPLOY_1 : ACT_VM_UNDEPLOY_1 );

        m_flNextPrimaryAttack   = gpGlobals->curtime + 1.0f;
        m_flNextSecondaryAttack = gpGlobals->curtime + 1.0f;
        m_bIronSights           = false;
        m_flBobSway             = 1.0f;
        m_bIdleQueued           = true;
        m_flIdleTimer           = gpGlobals->curtime + GetActiveViewModelDuration();

        pPlayer->SetFOV( this, 0, 0.2f );
        pPlayer->SetMaxSpeed( INS_SPEED_NORMAL );
        return;
    }

    if ( !m_bM203Active )
    {
        SetIronsights( !m_bIronSights, pPlayer );
        return;
    }

    // M203 Leaf Sight
    m_bIronSights = !m_bIronSights;
    if ( m_bIronSights )
    {
        SendWeaponAnim( ACT_VM_DEPLOY_2 );
        pPlayer->SetFOV( this, 73, 0.2f );
        pPlayer->SetMaxSpeed( INS_SPEED_IRONSIGHT );
        m_flBobSway = 0.1f;
    }
    else
    {
        SendWeaponAnim( ACT_VM_UNDEPLOY_2 );
        pPlayer->SetFOV( this, 0, 0.2f );
        pPlayer->SetMaxSpeed( INS_SPEED_NORMAL );
        m_flBobSway = 1.0f;
    }

    m_flNextPrimaryAttack   = gpGlobals->curtime + 0.25f;
    m_flNextSecondaryAttack = gpGlobals->curtime + 0.25f;
    m_bIdleQueued           = true;
    m_flIdleTimer           = gpGlobals->curtime + GetActiveViewModelDuration();
}

bool CWeaponINSM16M203::Reload( void )
{
    CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
    if ( !pPlayer )
        return false;

    if ( !m_bM203Active )
        return BaseClass::Reload();

    // M203 Tube Reload
    if ( !m_bM203Loaded && m_iReloadStage == 0 && m_flReloadingTimer <= gpGlobals->curtime
         && !( pPlayer->m_nButtons & IN_USE ) && pPlayer->GetAmmoCount( m_iSecondaryAmmoType ) > 0 )
    {
        SendWeaponAnim( ACT_VM_RELOAD_DEPLOYED );
        pPlayer->SetAnimation( PLAYER_RELOAD );
        float flSeqDur = SequenceDuration();
        m_flNextPrimaryAttack   = gpGlobals->curtime + flSeqDur;
        m_flNextSecondaryAttack = gpGlobals->curtime + flSeqDur;
        m_bIronSights           = false;
        m_bReloading            = true;
        m_iReloadStage          = 2;
        m_flReloadingTimer      = gpGlobals->curtime + 2.0f;
        m_bSprinting            = false;
        m_iBobStage             = 0;
        m_bIdleQueued           = true;
        m_flIdleTimer           = gpGlobals->curtime + flSeqDur;
        m_flBobSway             = 1.0f;
        pPlayer->SetFOV( this, 0, 0.2f );
        pPlayer->SetMaxSpeed( INS_SPEED_NORMAL );
        return true;
    }
    return false;
}

void CWeaponINSM16M203::EnterSprint( CBasePlayer *pPlayer )
{
    BaseClass::EnterSprint( pPlayer );
    if ( m_bM203Active )
        SendWeaponAnim( ACT_VM_SPRINT_LEAVE );
}

void CWeaponINSM16M203::LeaveSprint( CBasePlayer *pPlayer )
{
    BaseClass::LeaveSprint( pPlayer );
    if ( m_bM203Active )
        SendWeaponAnim( ACT_VM_IDLE_DEPLOYED_1 );
}

void CWeaponINSM16M203::UpdateIdleAnimation( CBasePlayer *pPlayer )
{
    if ( !m_bM203Active )
    {
        BaseClass::UpdateIdleAnimation( pPlayer );
        return;
    }
    if ( !m_bIdleQueued || m_flIdleTimer > gpGlobals->curtime )
        return;
    if ( !m_bSprinting && m_iReloadStage == 0 )
        SendWeaponAnim( m_bIronSights ? ACT_VM_IDLE_DEPLOYED_2 : ACT_VM_IDLE_DEPLOYED_1 );
    m_bIdleQueued = false;
}

void CWeaponINSM16M203::WeaponIdle( void )
{
    if ( !m_bM203Active )
    {
        BaseClass::WeaponIdle();
        return;
    }

    if ( m_bReloading || m_iReloadStage != 0 || !HasWeaponIdleTimeElapsed() )
        return;

    if ( m_bSprinting )
    {
        SendWeaponAnim( ACT_VM_SPRINT_LEAVE );
        return;
    }

    SendWeaponAnim( m_bIronSights ? ACT_VM_IDLE_DEPLOYED_2 : ACT_VM_IDLE_DEPLOYED_1 );
}

void CWeaponINSM16M203::HandleReloadTimer( CBasePlayer *pPlayer )
{
    if ( m_iReloadStage == 2 && m_flReloadingTimer <= gpGlobals->curtime )
    {
        m_bM203Loaded  = true;
        m_bReloading   = false;
        m_iReloadStage = 0;
        return;
    }
    BaseClass::HandleReloadTimer( pPlayer );
}

// === 9. weapon_ins_m4 : M4A1 AIMPOINT ======================================
class CWeaponINSM4 : public CWeaponINSBase
{
    DECLARE_CLASS( CWeaponINSM4, CWeaponINSBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();
    DECLARE_ACTTABLE();

public:
    virtual const INSWeaponConfig_t &GetINSConfig() const
    {
        static const INSWeaponConfig_t cfg = {
            "M4A1 AIMPOINT",
            "models/ins/weapons/v_rif_m4.mdl",
            "models/ins/weapons/w_rif_m4.mdl",
            INS_AMMO_556MM, "none",
            "Weapon_INS_M4.Single", "Weapon_INS_M4.Echo", "Weapon_INS_M16A4.Empty",
            2, 25, 30, 30, 1, 45.0f, 0.086f, 0.014f, 0.0f, 1.0f, true, true, false,
            3.0f, 1.0f, 2.2f, 3.4f, false,
            72.0f, 0.0f, INS_SCOPE_NONE, false,
            -2.1f, 0.1f, -0.4f, 0.1f,
            false, true, true, true, true, false
        };
        return cfg;
    }
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSM4, DT_WeaponINSM4 )
END_SEND_TABLE()
LINK_ENTITY_TO_CLASS( weapon_ins_m4, CWeaponINSM4 );
PRECACHE_WEAPON_REGISTER( weapon_ins_m4 );
BEGIN_DATADESC( CWeaponINSM4 )
END_DATADESC()
acttable_t CWeaponINSM4::m_acttable[] = {
    { ACT_RANGE_ATTACK1, ACT_RANGE_ATTACK_AR2, true },
    { ACT_RELOAD, ACT_RELOAD_SMG1, true },
    { ACT_IDLE, ACT_IDLE_RPG, true },
    { ACT_IDLE_ANGRY, ACT_IDLE_ANGRY_SMG1, true },
    { ACT_WALK, ACT_WALK_RIFLE, true },
    { ACT_RUN, ACT_RUN_RIFLE, true },
    { ACT_GESTURE_RANGE_ATTACK1, ACT_GESTURE_RANGE_ATTACK_AR2, true },
    { ACT_GESTURE_RELOAD, ACT_GESTURE_RELOAD_SMG1, true },
};
IMPLEMENT_ACTTABLE( CWeaponINSM4 );

// === 10. weapon_ins_m4med : M4A1 VERT GRIP =================================
class CWeaponINSM4Med : public CWeaponINSBase
{
    DECLARE_CLASS( CWeaponINSM4Med, CWeaponINSBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();
    DECLARE_ACTTABLE();

public:
    virtual const INSWeaponConfig_t &GetINSConfig() const
    {
        static const INSWeaponConfig_t cfg = {
            "M4A1 VERT GRIP",
            "models/ins/weapons/v_rif_m4med.mdl",
            "models/ins/weapons/w_rif_m4med.mdl",
            INS_AMMO_556MM, "none",
            "Weapon_INS_M4.Single", "Weapon_INS_M4.Echo", "Weapon_INS_M16A4.Empty",
            2, 25, 30, 30, 1, 45.0f, 0.086f, 0.0155f, 0.0f, 1.0f, true, true, false,
            3.0f, 1.0f, 2.2f, 3.4f, false,
            73.0f, 0.0f, INS_SCOPE_NONE, false,
            -1.8f, 0.1f, -0.4f, 0.1f,
            false, true, true, true, true, false
        };
        return cfg;
    }
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSM4Med, DT_WeaponINSM4Med )
END_SEND_TABLE()
LINK_ENTITY_TO_CLASS( weapon_ins_m4med, CWeaponINSM4Med );
PRECACHE_WEAPON_REGISTER( weapon_ins_m4med );
BEGIN_DATADESC( CWeaponINSM4Med )
END_DATADESC()
acttable_t CWeaponINSM4Med::m_acttable[] = {
    { ACT_RANGE_ATTACK1, ACT_RANGE_ATTACK_SMG1, true },
    { ACT_RELOAD, ACT_RELOAD_SMG1, true },
    { ACT_IDLE, ACT_IDLE_SMG1, true },
    { ACT_IDLE_ANGRY, ACT_IDLE_ANGRY_SMG1, true },
    { ACT_WALK, ACT_WALK_RIFLE, true },
    { ACT_RUN, ACT_RUN_RIFLE, true },
    { ACT_GESTURE_RANGE_ATTACK1, ACT_GESTURE_RANGE_ATTACK_SMG1, true },
    { ACT_GESTURE_RELOAD, ACT_GESTURE_RELOAD_SMG1, true },
};
IMPLEMENT_ACTTABLE( CWeaponINSM4Med );

// === 11. weapon_ins_sks : SKS (Empty-Only Stripper Clip Reload) ============
class CWeaponINSSKS : public CWeaponINSBase
{
    DECLARE_CLASS( CWeaponINSSKS, CWeaponINSBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();
    DECLARE_ACTTABLE();

public:
    virtual const INSWeaponConfig_t &GetINSConfig() const
    {
        static const INSWeaponConfig_t cfg = {
            "SKS",
            "models/ins/weapons/v_rif_sks.mdl",
            "models/ins/weapons/w_rif_sks.mdl",
            INS_AMMO_762MM, "none",
            "Weapon_INS_SKS.Single", "Weapon_INS_SKS.Echo", "Weapon_INS_AK47.Empty",
            2, 25, 10, 10, 1, 85.0f, 0.353f, 0.015f, 0.0f, 1.0f, false, false, false,
            6.0f, 0.75f, 5.0f, 5.0f, true,
            75.0f, 0.0f, INS_SCOPE_NONE, false,
            -2.5f, 0.1f, -0.4f, 0.1f,
            true, true, true, true, true, true
        };
        return cfg;
    }
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSSKS, DT_WeaponINSSKS )
END_SEND_TABLE()
LINK_ENTITY_TO_CLASS( weapon_ins_sks, CWeaponINSSKS );
PRECACHE_WEAPON_REGISTER( weapon_ins_sks );
BEGIN_DATADESC( CWeaponINSSKS )
END_DATADESC()
acttable_t CWeaponINSSKS::m_acttable[] = {
    { ACT_RANGE_ATTACK1, ACT_RANGE_ATTACK_AR2, true },
    { ACT_RELOAD, ACT_RELOAD_SMG1, true },
    { ACT_IDLE, ACT_IDLE_RPG, true },
    { ACT_IDLE_ANGRY, ACT_IDLE_ANGRY_SMG1, true },
    { ACT_WALK, ACT_WALK_RIFLE, true },
    { ACT_RUN, ACT_RUN_RIFLE, true },
    { ACT_GESTURE_RANGE_ATTACK1, ACT_GESTURE_RANGE_ATTACK_AR2, true },
    { ACT_GESTURE_RELOAD, ACT_GESTURE_RELOAD_SMG1, true },
};
IMPLEMENT_ACTTABLE( CWeaponINSSKS );


// ----------------------------------------------------------------------------
// SECTION 3C: LIGHT MACHINE GUNS (weapon_ins_m249, weapon_ins_rpk)
// ----------------------------------------------------------------------------

// === 12. weapon_ins_m249 : M249 SAW (ViewModel Bodygroup 2 Belt Links) =====
class CWeaponINSM249 : public CWeaponINSBase
{
    DECLARE_CLASS( CWeaponINSM249, CWeaponINSBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();
    DECLARE_ACTTABLE();

public:
    virtual const INSWeaponConfig_t &GetINSConfig() const
    {
        static const INSWeaponConfig_t cfg = {
            "M249 SAW",
            "models/ins/weapons/v_mach_m249.mdl",
            "models/ins/weapons/w_mach_m249.mdl",
            INS_AMMO_556MM, "none",
            "Weapon_INS_M249.Single", "Weapon_INS_M249.Echo", "Weapon_INS_M249.Empty",
            2, 25, 200, 200, 1, 60.0f, 0.083f, 0.023f, 0.0f, 1.0f, true, false, false,
            7.0f, 0.5f, 5.0f, 6.25f, false,
            78.0f, 0.0f, INS_SCOPE_NONE, false,
            -3.5f, 0.1f, -0.2f, 0.1f,
            false, false, false, false, false, false
        };
        return cfg;
    }

protected:
    void UpdateBeltBodygroup( CBasePlayer *pPlayer, int iEffectiveRounds )
    {
        if ( !pPlayer )
            return;
        CBaseViewModel *pVM = pPlayer->GetViewModel();
        if ( !pVM )
            return;
        int iGroup = ( iEffectiveRounds > 8 ) ? 0 : clamp( 9 - iEffectiveRounds, 0, 9 );
        pVM->SetBodygroup( 2, iGroup );
    }

    virtual void OnPostFireRound( CBasePlayer *pPlayer )
    {
        UpdateBeltBodygroup( pPlayer, m_iClip1 );
    }

    virtual void OnReloadMidpoint( CBasePlayer *pPlayer )
    {
        if ( m_flReloadingTimer > gpGlobals->curtime + 1.5f &&
             m_flReloadingTimer < gpGlobals->curtime + 1.6f )
        {
            int iTotal = m_iClip1 + pPlayer->GetAmmoCount( m_iPrimaryAmmoType );
            UpdateBeltBodygroup( pPlayer, iTotal > 8 ? 9 : m_iClip1 );
        }
    }
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSM249, DT_WeaponINSM249 )
END_SEND_TABLE()
LINK_ENTITY_TO_CLASS( weapon_ins_m249, CWeaponINSM249 );
PRECACHE_WEAPON_REGISTER( weapon_ins_m249 );
BEGIN_DATADESC( CWeaponINSM249 )
END_DATADESC()
acttable_t CWeaponINSM249::m_acttable[] = {
    { ACT_RANGE_ATTACK1, ACT_RANGE_ATTACK_AR2, true },
    { ACT_RELOAD, ACT_RELOAD_SMG1, true },
    { ACT_IDLE, ACT_IDLE_RPG, true },
    { ACT_IDLE_ANGRY, ACT_IDLE_ANGRY_SMG1, true },
    { ACT_WALK, ACT_WALK_RIFLE, true },
    { ACT_RUN, ACT_RUN_RIFLE, true },
    { ACT_GESTURE_RANGE_ATTACK1, ACT_GESTURE_RANGE_ATTACK_AR2, true },
    { ACT_GESTURE_RELOAD, ACT_GESTURE_RELOAD_SMG1, true },
};
IMPLEMENT_ACTTABLE( CWeaponINSM249 );

// === 13. weapon_ins_rpk : RPK-74 ===========================================
class CWeaponINSRPK : public CWeaponINSBase
{
    DECLARE_CLASS( CWeaponINSRPK, CWeaponINSBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();
    DECLARE_ACTTABLE();

public:
    virtual const INSWeaponConfig_t &GetINSConfig() const
    {
        static const INSWeaponConfig_t cfg = {
            "RPK-74",
            "models/ins/weapons/v_mach_rpk47.mdl",
            "models/ins/weapons/w_mach_rpk47.mdl",
            INS_AMMO_762MM, "none",
            "Weapon_INS_RPK.Single", "Weapon_INS_RPK.Echo", "Weapon_INS_RPK.Empty",
            2, 25, 75, 75, 1, 80.0f, 0.1f, 0.023f, 0.0f, 1.0f, true, true, false,
            4.0f, 1.5f, 5.0f, 5.0f, false,
            78.0f, 0.0f, INS_SCOPE_NONE, false,
            -3.5f, 0.1f, -0.3f, 0.1f,
            false, false, false, false, true, false
        };
        return cfg;
    }
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSRPK, DT_WeaponINSRPK )
END_SEND_TABLE()
LINK_ENTITY_TO_CLASS( weapon_ins_rpk, CWeaponINSRPK );
PRECACHE_WEAPON_REGISTER( weapon_ins_rpk );
BEGIN_DATADESC( CWeaponINSRPK )
END_DATADESC()
acttable_t CWeaponINSRPK::m_acttable[] = {
    { ACT_RANGE_ATTACK1, ACT_RANGE_ATTACK_AR2, true },
    { ACT_RELOAD, ACT_RELOAD_SMG1, true },
    { ACT_IDLE, ACT_IDLE_RPG, true },
    { ACT_IDLE_ANGRY, ACT_IDLE_ANGRY_SMG1, true },
    { ACT_WALK, ACT_WALK_RIFLE, true },
    { ACT_RUN, ACT_RUN_RIFLE, true },
    { ACT_GESTURE_RANGE_ATTACK1, ACT_GESTURE_RANGE_ATTACK_AR2, true },
    { ACT_GESTURE_RELOAD, ACT_GESTURE_RELOAD_SMG1, true },
};
IMPLEMENT_ACTTABLE( CWeaponINSRPK );


// ----------------------------------------------------------------------------
// SECTION 3D: SHOTGUNS (weapon_ins_m1014, weapon_ins_toz)
// ----------------------------------------------------------------------------

// === 14. weapon_ins_m1014 : M1014 ==========================================
class CWeaponINSM1014 : public CWeaponINSShotgunBase
{
    DECLARE_CLASS( CWeaponINSM1014, CWeaponINSShotgunBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();
    DECLARE_ACTTABLE();

public:
    virtual const INSWeaponConfig_t &GetINSConfig() const
    {
        static const INSWeaponConfig_t cfg = {
            "M1014",
            "models/ins/weapons/v_shot_m1014.mdl",
            "models/ins/weapons/w_shot_m1014.mdl",
            INS_AMMO_BUCKSHOT, "none",
            "Weapon_INS_M1014.Single", "Weapon_INS_M1014.Echo", "Weapon_INS_AK47.Empty",
            2, 25, 7, 7, 8, 20.0f, 0.3f, 0.16f, 0.16f, 1.0f, false, false, false,
            2.0f, 0.3f, 0.7f, 1.7f, false,
            75.0f, 0.0f, INS_SCOPE_NONE, false,
            -5.0f, 0.1f, -0.5f, 0.1f,
            false, false, false, false, true, false
        };
        return cfg;
    }
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSM1014, DT_WeaponINSM1014 )
END_SEND_TABLE()
LINK_ENTITY_TO_CLASS( weapon_ins_m1014, CWeaponINSM1014 );
PRECACHE_WEAPON_REGISTER( weapon_ins_m1014 );
BEGIN_DATADESC( CWeaponINSM1014 )
END_DATADESC()
acttable_t CWeaponINSM1014::m_acttable[] = {
    { ACT_RANGE_ATTACK1, ACT_RANGE_ATTACK_SHOTGUN, true },
    { ACT_RELOAD, ACT_RELOAD_SHOTGUN, true },
    { ACT_IDLE, ACT_IDLE_SMG1, true },
    { ACT_IDLE_ANGRY, ACT_IDLE_ANGRY_SHOTGUN, true },
    { ACT_WALK, ACT_WALK_RIFLE, true },
    { ACT_RUN, ACT_RUN_RIFLE, true },
    { ACT_GESTURE_RANGE_ATTACK1, ACT_GESTURE_RANGE_ATTACK_SHOTGUN, true },
};
IMPLEMENT_ACTTABLE( CWeaponINSM1014 );

// === 15. weapon_ins_toz : TOZ ==============================================
class CWeaponINSTOZ : public CWeaponINSShotgunBase
{
    DECLARE_CLASS( CWeaponINSTOZ, CWeaponINSShotgunBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();
    DECLARE_ACTTABLE();

public:
    virtual const INSWeaponConfig_t &GetINSConfig() const
    {
        static const INSWeaponConfig_t cfg = {
            "TOZ",
            "models/ins/weapons/v_shot_toz.mdl",
            "models/ins/weapons/w_shot_toz.mdl",
            INS_AMMO_BUCKSHOT, "none",
            "Weapon_INS_TOZ.Single", "Weapon_INS_TOZ.Echo", "Weapon_INS_AK47.Empty",
            2, 25, 6, 6, 8, 20.0f, 0.3f, 0.16f, 0.16f, 1.0f, false, false, false,
            1.5f, 0.3f, 0.7f, 1.7f, false,
            75.0f, 0.0f, INS_SCOPE_NONE, false,
            -5.0f, 0.1f, -0.5f, 0.1f,
            false, true, true, true, true, false
        };
        return cfg;
    }
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSTOZ, DT_WeaponINSTOZ )
END_SEND_TABLE()
LINK_ENTITY_TO_CLASS( weapon_ins_toz, CWeaponINSTOZ );
PRECACHE_WEAPON_REGISTER( weapon_ins_toz );
BEGIN_DATADESC( CWeaponINSTOZ )
END_DATADESC()
acttable_t CWeaponINSTOZ::m_acttable[] = {
    { ACT_RANGE_ATTACK1, ACT_RANGE_ATTACK_SHOTGUN, true },
    { ACT_RELOAD, ACT_RELOAD_SHOTGUN, true },
    { ACT_IDLE, ACT_IDLE_SMG1, true },
    { ACT_IDLE_ANGRY, ACT_IDLE_ANGRY_SHOTGUN, true },
    { ACT_WALK, ACT_WALK_RIFLE, true },
    { ACT_RUN, ACT_RUN_RIFLE, true },
    { ACT_GESTURE_RANGE_ATTACK1, ACT_GESTURE_RANGE_ATTACK_SHOTGUN, true },
};
IMPLEMENT_ACTTABLE( CWeaponINSTOZ );


// ----------------------------------------------------------------------------
// SECTION 3E: PRECISION & SCOPED RIFLES
// (weapon_ins_l42a1, weapon_ins_m14, weapon_ins_svd)
// ----------------------------------------------------------------------------

// === 16. weapon_ins_l42a1 : ENFIELD L42A1 (Single-Round + Bolt Unscope) ===
class CWeaponINSL42A1 : public CWeaponINSShotgunBase
{
    DECLARE_CLASS( CWeaponINSL42A1, CWeaponINSShotgunBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();
    DECLARE_ACTTABLE();

public:
    virtual const INSWeaponConfig_t &GetINSConfig() const
    {
        static const INSWeaponConfig_t cfg = {
            "ENFIELD L42A1",
            "models/ins/weapons/v_sr_l42a1.mdl",
            "models/ins/weapons/w_sr_l42a1.mdl",
            INS_AMMO_762MM, "none",
            "Weapon_INS_L42A1.Single", "Weapon_INS_L42A1.Echo", "Weapon_INS_L42A1.Empty",
            2, 25, 10, 10, 1, 200.0f, 2.0f, 0.095f, 0.0f, 1.0f, false, false, false,
            1.5f, 0.5f, 1.0f, 1.0f, false,
            80.0f, 10.0f, INS_SCOPE_L42A1, true,
            -2.5f, 0.1f, -0.5f, 0.1f,
            true, false, true, true, true, false
        };
        return cfg;
    }

protected:
    virtual float GetInsertTime( bool bWasEmpty ) const { return 1.0f; }
    virtual float GetStartTime( void ) const { return 1.5f; }
    virtual float GetFinishTime( void ) const { return 0.75f; }
    virtual bool  UsesEmptyStartAnim( void ) const { return true; }
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSL42A1, DT_WeaponINSL42A1 )
END_SEND_TABLE()
LINK_ENTITY_TO_CLASS( weapon_ins_l42a1, CWeaponINSL42A1 );
PRECACHE_WEAPON_REGISTER( weapon_ins_l42a1 );
BEGIN_DATADESC( CWeaponINSL42A1 )
END_DATADESC()
acttable_t CWeaponINSL42A1::m_acttable[] = {
    { ACT_RANGE_ATTACK1, ACT_RANGE_ATTACK_AR2, true },
    { ACT_RELOAD, ACT_RELOAD_SMG1, true },
    { ACT_IDLE, ACT_IDLE_RPG, true },
    { ACT_IDLE_ANGRY, ACT_IDLE_ANGRY_SMG1, true },
    { ACT_WALK, ACT_WALK_RIFLE, true },
    { ACT_RUN, ACT_RUN_RIFLE, true },
    { ACT_GESTURE_RANGE_ATTACK1, ACT_GESTURE_RANGE_ATTACK_AR2, true },
};
IMPLEMENT_ACTTABLE( CWeaponINSL42A1 );

// === 17. weapon_ins_m14 : M14 DMR ==========================================
class CWeaponINSM14 : public CWeaponINSBase
{
    DECLARE_CLASS( CWeaponINSM14, CWeaponINSBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();
    DECLARE_ACTTABLE();

public:
    virtual const INSWeaponConfig_t &GetINSConfig() const
    {
        static const INSWeaponConfig_t cfg = {
            "M14 DMR",
            "models/ins/weapons/v_sr_m14.mdl",
            "models/ins/weapons/w_sr_m14.mdl",
            INS_AMMO_762MM, "none",
            "Weapon_INS_M14.Single", "Weapon_INS_M14.Echo", "Weapon_INS_M16A4.Empty",
            2, 25, 20, 20, 1, 100.0f, 0.207f, 0.095f, 0.0f, 1.0f, false, false, false,
            3.0f, 0.75f, 2.5f, 4.2f, false,
            80.0f, 8.0f, INS_SCOPE_M14, false,
            -2.5f, 0.1f, -1.0f, 0.1f,
            false, false, true, true, true, false
        };
        return cfg;
    }
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSM14, DT_WeaponINSM14 )
END_SEND_TABLE()
LINK_ENTITY_TO_CLASS( weapon_ins_m14, CWeaponINSM14 );
PRECACHE_WEAPON_REGISTER( weapon_ins_m14 );
BEGIN_DATADESC( CWeaponINSM14 )
END_DATADESC()
acttable_t CWeaponINSM14::m_acttable[] = {
    { ACT_RANGE_ATTACK1, ACT_RANGE_ATTACK_AR2, true },
    { ACT_RELOAD, ACT_RELOAD_SMG1, true },
    { ACT_IDLE, ACT_IDLE_RPG, true },
    { ACT_IDLE_ANGRY, ACT_IDLE_ANGRY_SMG1, true },
    { ACT_WALK, ACT_WALK_RIFLE, true },
    { ACT_RUN, ACT_RUN_RIFLE, true },
    { ACT_GESTURE_RANGE_ATTACK1, ACT_GESTURE_RANGE_ATTACK_AR2, true },
};
IMPLEMENT_ACTTABLE( CWeaponINSM14 );

// === 18. weapon_ins_svd : AL-KADESHIAH (SVD) ===============================
class CWeaponINSSVD : public CWeaponINSBase
{
    DECLARE_CLASS( CWeaponINSSVD, CWeaponINSBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();
    DECLARE_ACTTABLE();

public:
    virtual const INSWeaponConfig_t &GetINSConfig() const
    {
        static const INSWeaponConfig_t cfg = {
            "AL-KADESHIAH",
            "models/ins/weapons/v_snip_svd.mdl",
            "models/ins/weapons/w_snip_svd.mdl",
            INS_AMMO_762MM, "none",
            "Weapon_INS_SVD.Single", "Weapon_INS_SVD.Echo", "Weapon_INS_M16A4.Empty",
            2, 25, 40, 40, 1, 150.0f, 0.353f, 0.095f, 0.0f, 1.0f, true, false, false,
            3.0f, 0.75f, 2.2f, 4.2f, false,
            69.0f, 6.0f, INS_SCOPE_SVD, false,
            -2.5f, 0.1f, -1.0f, 0.1f,
            false, false, false, false, true, false
        };
        return cfg;
    }
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSSVD, DT_WeaponINSSVD )
END_SEND_TABLE()
LINK_ENTITY_TO_CLASS( weapon_ins_svd, CWeaponINSSVD );
PRECACHE_WEAPON_REGISTER( weapon_ins_svd );
BEGIN_DATADESC( CWeaponINSSVD )
END_DATADESC()
acttable_t CWeaponINSSVD::m_acttable[] = {
    { ACT_RANGE_ATTACK1, ACT_RANGE_ATTACK_AR2, true },
    { ACT_RELOAD, ACT_RELOAD_SMG1, true },
    { ACT_IDLE, ACT_IDLE_RPG, true },
    { ACT_IDLE_ANGRY, ACT_IDLE_ANGRY_SMG1, true },
    { ACT_WALK, ACT_WALK_RIFLE, true },
    { ACT_RUN, ACT_RUN_RIFLE, true },
    { ACT_GESTURE_RANGE_ATTACK1, ACT_GESTURE_RANGE_ATTACK_AR2, true },
};
IMPLEMENT_ACTTABLE( CWeaponINSSVD );


// ----------------------------------------------------------------------------
// SECTION 3F: ANTI-ARMOR LAUNCHER (weapon_ins_rpg7)
// ----------------------------------------------------------------------------

// === 19. weapon_ins_rpg7 : RPG-7 ===========================================
class CWeaponINSRPG7 : public CWeaponINSBase
{
    DECLARE_CLASS( CWeaponINSRPG7, CWeaponINSBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();
    DECLARE_ACTTABLE();

public:
    virtual const INSWeaponConfig_t &GetINSConfig() const
    {
        static const INSWeaponConfig_t cfg = {
            "RPG-7",
            "models/ins/weapons/v_at_rpg7.mdl",
            "models/ins/weapons/w_at_rpg7.mdl",
            INS_AMMO_RPG_ROUND, "none",
            "Weapon_INS_RPG7.Single", "Weapon_INS_RPG7.Echo", "Weapon_INS_RPG7.Empty",
            3, 20, 1, 1, 1, 150.0f, 0.5f, 0.0f, 0.0f, 1.0f, false, false, false,
            4.0f, 0.75f, 3.0f, 3.0f, true,
            75.0f, 0.0f, INS_SCOPE_NONE, false,
            0.0f, 0.0f, -0.2f, 0.1f,
            true, false, false, false, false, true
        };
        return cfg;
    }

    virtual void Precache( void )
    {
        UTIL_PrecacheOther( "ent_ins_rpg7_projectile" );
        BaseClass::Precache();
    }

protected:
    virtual void FirePrimaryBullet( CBasePlayer *pPlayer )
    {
        Vector vecForward, vecRight, vecUp;
        QAngle angEyes = pPlayer->EyeAngles();
        AngleVectors( angEyes, &vecForward, &vecRight, &vecUp );

        Vector vecPos = m_bIronSights
            ? ( pPlayer->Weapon_ShootPosition() + vecForward * 4.0f + vecUp * -4.0f )
            : ( pPlayer->Weapon_ShootPosition() + vecForward * 4.0f + vecRight * 8.0f + vecUp * -4.0f );

        CBaseEntity *pRocket = Create( "ent_ins_rpg7_projectile", vecPos, angEyes, pPlayer );
        if ( pRocket )
        {
            IPhysicsObject *pPhys = pRocket->VPhysicsGetObject();
            Vector vecVel = vecForward * 9999.0f;
            if ( pPhys )
                pPhys->SetVelocity( &vecVel, NULL );
            else
                pRocket->SetAbsVelocity( vecVel );
        }
    }
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSRPG7, DT_WeaponINSRPG7 )
END_SEND_TABLE()
LINK_ENTITY_TO_CLASS( weapon_ins_rpg7, CWeaponINSRPG7 );
PRECACHE_WEAPON_REGISTER( weapon_ins_rpg7 );
BEGIN_DATADESC( CWeaponINSRPG7 )
END_DATADESC()
acttable_t CWeaponINSRPG7::m_acttable[] = {
    { ACT_RANGE_ATTACK1, ACT_RANGE_ATTACK_RPG, true },
    { ACT_RELOAD, ACT_RELOAD_SMG1, true },
    { ACT_IDLE, ACT_IDLE_RPG, true },
    { ACT_IDLE_ANGRY, ACT_IDLE_ANGRY_RPG, true },
    { ACT_WALK, ACT_WALK_RPG, true },
    { ACT_RUN, ACT_RUN_RPG, true },
    { ACT_GESTURE_RANGE_ATTACK1, ACT_GESTURE_RANGE_ATTACK_RPG, true },
};
IMPLEMENT_ACTTABLE( CWeaponINSRPG7 );


//=============================================================================
// SECTION 4: THROWABLE GRENADE SWEP CLASSES (3 WEAPONS)
//=============================================================================

// === 20. weapon_ins_m18 : M18 SMOKE GRENADE ================================
class CWeaponINSM18 : public CWeaponINSGrenadeBase
{
    DECLARE_CLASS( CWeaponINSM18, CWeaponINSGrenadeBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();
    DECLARE_ACTTABLE();

public:
    virtual const char *GetGrenadeEntityName( void ) const { return "ent_ins_m18"; }
    virtual void Precache( void )
    {
        UTIL_PrecacheOther( "ent_ins_m18" );
        BaseClass::Precache();
    }
    virtual const INSWeaponConfig_t &GetINSConfig() const
    {
        static const INSWeaponConfig_t cfg = {
            "M18 SMOKE GRENADE",
            "models/ins/weapons/v_gren_m18.mdl",
            "models/ins/weapons/w_gren_m18.mdl",
            INS_AMMO_GRENADE, "none", "", "", "",
            4, 0, -1, 1, 1, 0.0f, 0.75f, 0.0f, 0.0f, 1.0f, false, false, false,
            0.5f, 0.5f, 0.0f, 0.0f, false,
            0.0f, 0.0f, INS_SCOPE_NONE, false,
            0.0f, 0.0f, 0.0f, 0.0f,
            false, false, false, false, false, false
        };
        return cfg;
    }
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSM18, DT_WeaponINSM18 )
END_SEND_TABLE()
LINK_ENTITY_TO_CLASS( weapon_ins_m18, CWeaponINSM18 );
PRECACHE_WEAPON_REGISTER( weapon_ins_m18 );
BEGIN_DATADESC( CWeaponINSM18 )
END_DATADESC()
acttable_t CWeaponINSM18::m_acttable[] = {
    { ACT_RANGE_ATTACK1, ACT_RANGE_ATTACK_THROW, true },
    { ACT_IDLE, ACT_IDLE_RPG, true },
    { ACT_WALK, ACT_WALK_RPG, true },
    { ACT_RUN, ACT_RUN_RPG, true },
};
IMPLEMENT_ACTTABLE( CWeaponINSM18 );

// === 21. weapon_ins_m67 : M67 FRAG GRENADE =================================
class CWeaponINSM67 : public CWeaponINSGrenadeBase
{
    DECLARE_CLASS( CWeaponINSM67, CWeaponINSGrenadeBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();
    DECLARE_ACTTABLE();

public:
    virtual const char *GetGrenadeEntityName( void ) const { return "ent_ins_m67"; }
    virtual void Precache( void )
    {
        UTIL_PrecacheOther( "ent_ins_m67" );
        BaseClass::Precache();
    }
    virtual const INSWeaponConfig_t &GetINSConfig() const
    {
        static const INSWeaponConfig_t cfg = {
            "M67 FRAG GRENADE",
            "models/ins/weapons/v_gren_m67.mdl",
            "models/ins/weapons/w_gren_m67.mdl",
            INS_AMMO_GRENADE, "none", "", "", "",
            4, 0, -1, 1, 1, 150.0f, 0.75f, 0.0f, 0.0f, 1.0f, false, false, false,
            0.5f, 0.5f, 0.0f, 0.0f, false,
            0.0f, 0.0f, INS_SCOPE_NONE, false,
            0.0f, 0.0f, 0.0f, 0.0f,
            false, false, false, false, false, false
        };
        return cfg;
    }
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSM67, DT_WeaponINSM67 )
END_SEND_TABLE()
LINK_ENTITY_TO_CLASS( weapon_ins_m67, CWeaponINSM67 );
PRECACHE_WEAPON_REGISTER( weapon_ins_m67 );
BEGIN_DATADESC( CWeaponINSM67 )
END_DATADESC()
acttable_t CWeaponINSM67::m_acttable[] = {
    { ACT_RANGE_ATTACK1, ACT_RANGE_ATTACK_THROW, true },
    { ACT_IDLE, ACT_IDLE_RPG, true },
    { ACT_WALK, ACT_WALK_RPG, true },
    { ACT_RUN, ACT_RUN_RPG, true },
};
IMPLEMENT_ACTTABLE( CWeaponINSM67 );

// === 22. weapon_ins_rgd5 : RGD-5 FRAG GRENADE ==============================
class CWeaponINSRGD5 : public CWeaponINSGrenadeBase
{
    DECLARE_CLASS( CWeaponINSRGD5, CWeaponINSGrenadeBase );
    DECLARE_DATADESC();
    DECLARE_SERVERCLASS();
    DECLARE_ACTTABLE();

public:
    virtual const char *GetGrenadeEntityName( void ) const { return "ent_ins_rgd5"; }
    virtual void Precache( void )
    {
        UTIL_PrecacheOther( "ent_ins_rgd5" );
        BaseClass::Precache();
    }
    virtual const INSWeaponConfig_t &GetINSConfig() const
    {
        static const INSWeaponConfig_t cfg = {
            "RGD-5 FRAG GRENADE",
            "models/ins/weapons/v_gren_rgd5.mdl",
            "models/ins/weapons/w_gren_rgd5.mdl",
            INS_AMMO_GRENADE, "none", "", "", "",
            4, 0, -1, 1, 1, 150.0f, 0.75f, 0.0f, 0.0f, 1.0f, false, false, false,
            0.5f, 0.5f, 0.0f, 0.0f, false,
            0.0f, 0.0f, INS_SCOPE_NONE, false,
            0.0f, 0.0f, 0.0f, 0.0f,
            false, false, false, false, false, false
        };
        return cfg;
    }
};

IMPLEMENT_SERVERCLASS_ST( CWeaponINSRGD5, DT_WeaponINSRGD5 )
END_SEND_TABLE()
LINK_ENTITY_TO_CLASS( weapon_ins_rgd5, CWeaponINSRGD5 );
PRECACHE_WEAPON_REGISTER( weapon_ins_rgd5 );
BEGIN_DATADESC( CWeaponINSRGD5 )
END_DATADESC()
acttable_t CWeaponINSRGD5::m_acttable[] = {
    { ACT_RANGE_ATTACK1, ACT_RANGE_ATTACK_THROW, true },
    { ACT_IDLE, ACT_IDLE_RPG, true },
    { ACT_WALK, ACT_WALK_RPG, true },
    { ACT_RUN, ACT_RUN_RPG, true },
};
IMPLEMENT_ACTTABLE( CWeaponINSRGD5 );

#endif // !CLIENT_DLL


//=============================================================================
// SECTION 5: CLIENT WEAPON STUBS (c_weapon__stubs_hl2.cpp)
//=============================================================================
// All 22 SWEP classes bind to C_WeaponINSBase on client_ez2 so networked
// m_bIronSights, m_flBobSway, m_flMouseSensitivity, and scope HUD data work
// out-of-the-box without duplicating 22 empty client weapon classes.

#ifdef CLIENT_DLL

STUB_WEAPON_CLASS( weapon_ins_1911,    WeaponINS1911,    C_WeaponINSBase );
STUB_WEAPON_CLASS( weapon_ins_m9,      WeaponINSM9,      C_WeaponINSBase );
STUB_WEAPON_CLASS( weapon_ins_makarov, WeaponINSMakarov, C_WeaponINSBase );
STUB_WEAPON_CLASS( weapon_ins_ak47,    WeaponINSAK47,    C_WeaponINSBase );
STUB_WEAPON_CLASS( weapon_ins_aks74u,  WeaponINSAKS74U,  C_WeaponINSBase );
STUB_WEAPON_CLASS( weapon_ins_fnfal,   WeaponINSFNFAL,   C_WeaponINSBase );
STUB_WEAPON_CLASS( weapon_ins_m16a4,   WeaponINSM16A4,   C_WeaponINSBase );
STUB_WEAPON_CLASS( weapon_ins_m16m203, WeaponINSM16M203, C_WeaponINSBase );
STUB_WEAPON_CLASS( weapon_ins_m4,      WeaponINSM4,      C_WeaponINSBase );
STUB_WEAPON_CLASS( weapon_ins_m4med,   WeaponINSM4Med,   C_WeaponINSBase );
STUB_WEAPON_CLASS( weapon_ins_sks,     WeaponINSSKS,     C_WeaponINSBase );
STUB_WEAPON_CLASS( weapon_ins_m249,    WeaponINSM249,    C_WeaponINSBase );
STUB_WEAPON_CLASS( weapon_ins_rpk,     WeaponINSRPK,     C_WeaponINSBase );
STUB_WEAPON_CLASS( weapon_ins_m1014,   WeaponINSM1014,   C_WeaponINSShotgunBase );
STUB_WEAPON_CLASS( weapon_ins_toz,     WeaponINSTOZ,     C_WeaponINSShotgunBase );
STUB_WEAPON_CLASS( weapon_ins_l42a1,   WeaponINSL42A1,   C_WeaponINSShotgunBase );
STUB_WEAPON_CLASS( weapon_ins_m14,     WeaponINSM14,     C_WeaponINSBase );
STUB_WEAPON_CLASS( weapon_ins_svd,     WeaponINSSVD,     C_WeaponINSBase );
STUB_WEAPON_CLASS( weapon_ins_rpg7,    WeaponINSRPG7,    C_WeaponINSBase );
STUB_WEAPON_CLASS( weapon_ins_m18,     WeaponINSM18,     C_WeaponINSGrenadeBase );
STUB_WEAPON_CLASS( weapon_ins_m67,     WeaponINSM67,     C_WeaponINSGrenadeBase );
STUB_WEAPON_CLASS( weapon_ins_rgd5,    WeaponINSRGD5,    C_WeaponINSGrenadeBase );

#endif // CLIENT_DLL

//=============================================================================
// SECTION 6: SOURCE SOUNDSCRIPTS (scripts/game_sounds_ins.txt - ALL 20 MODULES)
//=============================================================================
// Extract the block inside #if 0 ... #endif to scripts/game_sounds_ins.txt
// and append `"precache_file" "scripts/game_sounds_ins.txt"` to game_sounds_manifest.txt.

#if 0

// ----------------------------------------------------------------------------
// 6.1 ins_1911_sounds.lua -> MEU SOC 1911
// ----------------------------------------------------------------------------
"Weapon_INS_1911.Single"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"75"
	"pitch"			"90, 100"
	"wave"			"ins/weapons/1911/1911-1.wav"
}
"Weapon_INS_1911.Echo"
{
	"channel"		"CHAN_STATIC"
	"volume"		"1.0"
	"soundlevel"	"130"
	"pitch"			"90, 100"
	"wave"			"ins/weapons/1911/1911-1_echo.wav"
}
"Weapon_INS_1911.Clipin"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/1911/1911-magin.wav"
}
"Weapon_INS_1911.Clipout"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/1911/1911-magout.wav"
}
"Weapon_INS_1911.slideforward"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/1911/1911-slideforward.wav"
}
"Weapon_INS_1911.slideback"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/1911/1911-slideback.wav"
}
"Weapon_INS_1911.safety"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/1911/1911-safety.wav"
}
"Weapon_INS_1911.Empty"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m9/m9-empty.wav"
}

// ----------------------------------------------------------------------------
// 6.2 ins_ak47_sounds.lua -> AK-47
// ----------------------------------------------------------------------------
"Weapon_INS_AK47.Single"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"75"
	"rndwave"
	{
		"wave"		"ins/weapons/aK47/ak47-1.wav"
		"wave"		"ins/weapons/aK47/ak47-2.wav"
	}
}
"Weapon_INS_AK47.Echo"
{
	"channel"		"CHAN_STATIC"
	"volume"		"1.0"
	"soundlevel"	"150"
	"rndwave"
	{
		"wave"		"ins/weapons/aK47/ak47-1_echo.wav"
		"wave"		"ins/weapons/aK47/ak47-2_echo.wav"
	}
}
"Weapon_INS_AK47.Magin"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/aK47/ak47-magin.wav"
}
"Weapon_INS_AK47.Magout"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/aK47/ak47-magout.wav"
}
"Weapon_INS_AK47.Empty"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/aK47/ak47-empty.wav"
}
"Weapon_INS_AK47.Boltback"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/aK47/ak47-boltback.wav"
}
"Weapon_INS_AK47.Boltrelease"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/aK47/ak47-boltrelease.wav"
}
"Weapon_INS_AK47.ROF"
{
	"channel"		"CHAN_ITEM"
	"volume"		"0.6"
	"soundlevel"	"75"
	"rndwave"
	{
		"wave"		"ins/weapons/aK47/ak47-selectordown.wav"
		"wave"		"ins/weapons/aK47/ak47-selectorup.wav"
	}
}

// ----------------------------------------------------------------------------
// 6.3 ins_aks74u_sounds.lua -> AKS-74U
// ----------------------------------------------------------------------------
"Weapon_INS_AKS74U.Single"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"75"
	"pitch"			"95, 100"
	"wave"			"ins/weapons/aks74u/aks74u-fire.wav"
}
"Weapon_INS_AKS74U.Echo"
{
	"channel"		"CHAN_STATIC"
	"volume"		"1.0"
	"soundlevel"	"150"
	"pitch"			"95, 100"
	"wave"			"ins/weapons/aks74u/aks74u-fire_echo.wav"
}

// ----------------------------------------------------------------------------
// 6.4 ins_fnfal_sounds.lua -> L1A1 / FN FAL
// ----------------------------------------------------------------------------
"Weapon_INS_FAL.Single"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"75"
	"pitch"			"95, 100"
	"rndwave"
	{
		"wave"		"ins/weapons/fnfal/fal-01.wav"
		"wave"		"ins/weapons/fnfal/fal-02.wav"
	}
}
"Weapon_INS_FAL.Echo"
{
	"channel"		"CHAN_STATIC"
	"volume"		"1.0"
	"soundlevel"	"150"
	"pitch"			"95, 100"
	"rndwave"
	{
		"wave"		"ins/weapons/fnfal/fal-01_echo.wav"
		"wave"		"ins/weapons/fnfal/fal-02_echo.wav"
	}
}
"Weapon_INS_FAL.Magin"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/fnfal/fal_clip_in.wav"
}
"Weapon_INS_FAL.Magout"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/fnfal/fal_clip_out.wav"
}
"Weapon_INS_FAL.Chamber"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/fnfal/fal_chamber.wav"
}

// ----------------------------------------------------------------------------
// 6.5 ins_l42a1_sounds.lua -> ENFIELD L42A1
// ----------------------------------------------------------------------------
"Weapon_INS_L42A1.Single"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"75"
	"rndwave"
	{
		"wave"		"ins/weapons/enfield/enfield-01.wav"
		"wave"		"ins/weapons/enfield/enfield-02.wav"
	}
}
"Weapon_INS_L42A1.Echo"
{
	"channel"		"CHAN_STATIC"
	"volume"		"1.0"
	"soundlevel"	"140"
	"rndwave"
	{
		"wave"		"ins/weapons/enfield/enfield-01_echo.wav"
		"wave"		"ins/weapons/enfield/enfield-02_echo.wav"
	}
}
"Weapon_INS_L42A1.Roundin"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/enfield/enfield-roundin.wav"
}
"Weapon_INS_L42A1.Roundout"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/enfield/enfield-roundout.wav"
}
"Weapon_INS_L42A1.Boltback"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/enfield/enfield-boltback.wav"
}
"Weapon_INS_L42A1.Boltforward"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/enfield/enfield-boltforward.wav"
}
"Weapon_INS_L42A1.Empty"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/enfield/enfield-empty.wav"
}

// ----------------------------------------------------------------------------
// 6.6 ins_m1014_sounds.lua -> M1014
// ----------------------------------------------------------------------------
"Weapon_INS_M1014.Single"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"75"
	"pitch"			"95, 100"
	"rndwave"
	{
		"wave"		"ins/weapons/m1014/m1014-01.wav"
		"wave"		"ins/weapons/m1014/m1014-02.wav"
	}
}
"Weapon_INS_M1014.Echo"
{
	"channel"		"CHAN_STATIC"
	"volume"		"1.0"
	"soundlevel"	"150"
	"pitch"			"95, 100"
	"rndwave"
	{
		"wave"		"ins/weapons/m1014/m1014-01_echo.wav"
		"wave"		"ins/weapons/m1014/m1014-02_echo.wav"
	}
}
"Weapon_INS_M1014.BoltBack"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m1014/m1014-pumpback.wav"
}
"Weapon_INS_M1014.BoltRelease"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m1014/m1014-pumpforward.wav"
}
"Weapon_INS_M1014.StockExtend"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m1014/m1014-stockextend.wav"
}
"Weapon_INS_M1014.StockCollapse"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m1014/m1014-stockcollapse.wav"
}
"Weapon_INS_M1014.ShellInsert"
{
	"channel"		"CHAN_ITEM"
	"volume"		"0.7"
	"soundlevel"	"75"
	"rndwave"
	{
		"wave"		"ins/weapons/m1014/m1014-shell-insert1.wav"
		"wave"		"ins/weapons/m1014/m1014-shell-insert2.wav"
		"wave"		"ins/weapons/m1014/m1014-shell-insert3.wav"
		"wave"		"ins/weapons/m1014/m1014-shell-insert4.wav"
		"wave"		"ins/weapons/m1014/m1014-shell-insert5.wav"
	}
}

// ----------------------------------------------------------------------------
// 6.7 ins_m14_sounds.lua -> M14 DMR
// ----------------------------------------------------------------------------
"Weapon_INS_M14.Single"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"75"
	"rndwave"
	{
		"wave"		"ins/weapons/m14/m14-01.wav"
		"wave"		"ins/weapons/m14/m14-02.wav"
	}
}
"Weapon_INS_M14.Echo"
{
	"channel"		"CHAN_STATIC"
	"volume"		"1.0"
	"soundlevel"	"140"
	"rndwave"
	{
		"wave"		"ins/weapons/m14/m14-01_echo.wav"
		"wave"		"ins/weapons/m14/m14-02_echo.wav"
	}
}
"Weapon_INS_M14.Clipin"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m14/m14-magin.wav"
}
"Weapon_INS_M14.Clipout"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m14/m14-magout.wav"
}
"Weapon_INS_M14.Boltback"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m14/m14-boltback.wav"
}
"Weapon_INS_M14.Boltforward"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m14/m14-boltforward.wav"
}
"Weapon_INS_M14.Hit"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m14/m14-hit.wav"
}

// ----------------------------------------------------------------------------
// 6.8 ins_base_sounds.lua & ins_m16a4_sounds.lua -> M16A4 & M203
// ----------------------------------------------------------------------------
"Weapon_INS_M16A4.Single"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"75"
	"pitch"			"95, 100"
	"rndwave"
	{
		"wave"		"ins/weapons/m16A4/m16a4-1.wav"
		"wave"		"ins/weapons/m16A4/m16a4-2.wav"
	}
}
"Weapon_INS_M16A4.Echo"
{
	"channel"		"CHAN_STATIC"
	"volume"		"1.0"
	"soundlevel"	"150"
	"pitch"			"95, 100"
	"rndwave"
	{
		"wave"		"ins/weapons/m16A4/m16a4-1_echo.wav"
		"wave"		"ins/weapons/m16A4/m16a4-2_echo.wav"
	}
}
"Weapon_INS_M16A4.Magin"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m16A4/m16a4-magin.wav"
}
"Weapon_INS_M16A4.Magout"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m16A4/m16a4-magout.wav"
}
"Weapon_INS_M16A4.Boltback"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m16A4/m16a4-boltback.wav"
}
"Weapon_INS_M16A4.Boltrelease"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m16A4/m16a4-boltrelease.wav"
}
"Weapon_INS_M16A4.Hit"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m16A4/m16a4-hit.wav"
}
"Weapon_INS_M16A4.ROF"
{
	"channel"		"CHAN_ITEM"
	"volume"		"0.5"
	"soundlevel"	"75"
	"rndwave"
	{
		"wave"		"ins/weapons/m16A4/m16A4-selectordown.wav"
		"wave"		"ins/weapons/m16A4/m16A4-selectorup.wav"
	}
}
"Weapon_INS_M16A4.Empty"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m16A4/m16a4-empty.wav"
}
"Weapon_INS_M16A4.M203"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"75"
	"pitch"			"95, 100"
	"wave"			"ins/weapons/m16A4/m203-1.wav"
}
"Weapon_INS_M16A4.M203_Echo"
{
	"channel"		"CHAN_STATIC"
	"volume"		"1.0"
	"soundlevel"	"150"
	"pitch"			"95, 100"
	"wave"			"ins/weapons/m16A4/m203-1_echo.wav"
}
"Weapon_INS_M16A4.Open"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m16A4/m203-open.wav"
}
"Weapon_INS_M16A4.Close"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m16A4/m203-close.wav"
}
"Weapon_INS_M16A4.Load"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m16A4/m203-load.wav"
}
"Weapon_INS_M16A4.Sightup"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/ak47/ak47-selectorup.wav"
}
"Weapon_INS_M16A4.Sightdown"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/ak47/ak47-selectordown.wav"
}
"Weapon_INS_M203.Open"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m16A4/m203-open.wav"
}
"Weapon_INS_M203.Close"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m16A4/m203-close.wav"
}
"Weapon_INS_M203.Load"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m16A4/m203-load.wav"
}
"Weapon_INS_M203.Sightup"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/ak47/ak47-selectorup.wav"
}
"Weapon_INS_M203.Sightdown"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/ak47/ak47-selectordown.wav"
}

// ----------------------------------------------------------------------------
// 6.9 ins_m249_sounds.lua -> M249 SAW
// ----------------------------------------------------------------------------
"Weapon_INS_M249.Single"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"75"
	"pitch"			"95, 105"
	"wave"			"ins/weapons/m249/m249-1.wav"
}
"Weapon_INS_M249.Echo"
{
	"channel"		"CHAN_STATIC"
	"volume"		"1.0"
	"soundlevel"	"150"
	"pitch"			"95, 105"
	"wave"			"ins/weapons/m249/m249-1_echo.wav"
}
"Weapon_INS_M249.BulletsLoad"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m249/m249-beltin.wav"
}
"Weapon_INS_M249.BulletsUnload"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m249/m249-beltout.wav"
}
"Weapon_INS_M249.OpenLid"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m249/m249-open.wav"
}
"Weapon_INS_M249.CloseLid"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m249/m249-close.wav"
}
"Weapon_INS_M249.BoxIn"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m249/m249-boxin.wav"
}
"Weapon_INS_M249.BoxOut"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m249/m249-boxout.wav"
}
"Weapon_INS_M249.Empty"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m249/m249-empty.wav"
}
"Weapon_INS_M249.Boltpull"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m249/m249-boltback.wav"
}

// ----------------------------------------------------------------------------
// 6.10 ins_m4_sounds.lua -> M4A1 Aimpoint / M4A1 Vert Grip
// ----------------------------------------------------------------------------
"Weapon_INS_M4.Single"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"75"
	"pitch"			"95, 100"
	"rndwave"
	{
		"wave"		"ins/weapons/M4/M4-1.wav"
		"wave"		"ins/weapons/M4/M4-2.wav"
	}
}
"Weapon_INS_M4.Echo"
{
	"channel"		"CHAN_STATIC"
	"volume"		"1.0"
	"soundlevel"	"150"
	"pitch"			"95, 100"
	"rndwave"
	{
		"wave"		"ins/weapons/M4/M4-1_echo.wav"
		"wave"		"ins/weapons/M4/M4-2_echo.wav"
	}
}

// ----------------------------------------------------------------------------
// 6.11 ins_m67_sounds.lua -> Grenades & Bounce Physics
// ----------------------------------------------------------------------------
"Weapon_INS_M67.Pin"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"70"
	"wave"			"ins/weapons/m67/pullpin.wav"
}
"Weapon_INS_M67.Spoon"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"70"
	"wave"			"ins/weapons/m67/spoon.wav"
}
"Weapon_INS_M67.Throw"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"70"
	"wave"			"ins/weapons/m67/throw.wav"
}
"Grenade_INS.Bounce"
{
	"channel"		"CHAN_ITEM"
	"volume"		"0.7"
	"soundlevel"	"75"
	"rndwave"
	{
		"wave"		"ins/weapons/m67/roll1.wav"
		"wave"		"ins/weapons/m67/roll2.wav"
		"wave"		"ins/weapons/m67/roll3.wav"
		"wave"		"ins/weapons/m67/roll4.wav"
		"wave"		"ins/weapons/m67/roll5.wav"
		"wave"		"ins/weapons/m67/roll6.wav"
	}
}

// ----------------------------------------------------------------------------
// 6.12 ins_m9_sounds.lua -> M9 Pistol
// ----------------------------------------------------------------------------
"Weapon_INS_M9.Single"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"75"
	"pitch"			"90, 100"
	"wave"			"ins/weapons/m9/m9-1.wav"
}
"Weapon_INS_M9.Echo"
{
	"channel"		"CHAN_STATIC"
	"volume"		"1.0"
	"soundlevel"	"140"
	"pitch"			"90, 100"
	"wave"			"ins/weapons/m9/m9-1_echo.wav"
}
"Weapon_INS_M9.Clipin"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m9/m9-magin.wav"
}
"Weapon_INS_M9.Clipout"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m9/m9-magout.wav"
}
"Weapon_INS_M9.slideforward"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m9/m9-slideforward.wav"
}
"Weapon_INS_M9.slideback"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m9/m9-slideback.wav"
}
"Weapon_INS_M9.safety"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m9/m9-safety.wav"
}
"Weapon_INS_M9.Empty"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/m9/m9-empty.wav"
}

// ----------------------------------------------------------------------------
// 6.13 ins_makarov_sounds.lua -> Makarov PM
// ----------------------------------------------------------------------------
"Weapon_INS_Makarov.Single"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/makarov/makarov-01.wav"
}
"Weapon_INS_Makarov.Echo"
{
	"channel"		"CHAN_STATIC"
	"volume"		"1.0"
	"soundlevel"	"150"
	"wave"			"ins/weapons/makarov/makarov-01_echo.wav"
}
"Weapon_INS_Makarov.Magin"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/makarov/makarov-magin.wav"
}
"Weapon_INS_Makarov.Magout"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/makarov/makarov-magout.wav"
}
"Weapon_INS_Makarov.SlideForward"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/makarov/makarov-slideforward.wav"
}
"Weapon_INS_Makarov.SlideBack"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/makarov/makarov-slideback.wav"
}
"Weapon_INS_Makarov.Safety"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/makarov/makarov-slideback.wav"
}
"Weapon_INS_Makarov.Empty"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/makarov/makarov-empty.wav"
}

// ----------------------------------------------------------------------------
// 6.14 ins_rpg7_sounds.lua -> RPG-7
// ----------------------------------------------------------------------------
"Weapon_INS_RPG7.Single"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"75"
	"pitch"			"90, 100"
	"wave"			"ins/weapons/rpg7/rpg7-fire.wav"
}
"Weapon_INS_RPG7.Echo"
{
	"channel"		"CHAN_STATIC"
	"volume"		"1.0"
	"soundlevel"	"140"
	"pitch"			"90, 100"
	"wave"			"ins/weapons/rpg7/rpg7-fire_echo.wav"
}
"Weapon_INS_RPG7.Empty"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/rpg7/rpg7-empty.wav"
}
"Weapon_INS_RPG7.Reload"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/rpg7/rpg7-reload.wav"
}
"Weapon_INS_RPG7.Load"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/rpg7/rpg7-load.wav"
}
"Weapon_INS_RPG7.Unload"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/rpg7/rpg7-unload.wav"
}

// ----------------------------------------------------------------------------
// 6.15 ins_rpk_sounds.lua -> RPK-74
// ----------------------------------------------------------------------------
"Weapon_INS_RPK.Single"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"75"
	"rndwave"
	{
		"wave"		"ins/weapons/rpk/rpk-1.wav"
		"wave"		"ins/weapons/rpk/rpk-2.wav"
	}
}
"Weapon_INS_RPK.Echo"
{
	"channel"		"CHAN_STATIC"
	"volume"		"1.0"
	"soundlevel"	"150"
	"rndwave"
	{
		"wave"		"ins/weapons/rpk/rpk-1_echo.wav"
		"wave"		"ins/weapons/rpk/rpk-2_echo.wav"
	}
}
"Weapon_INS_RPK.Clipin"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/fnfal/fal_clip_in.wav"
}
"Weapon_INS_RPK.Clipout"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/rpk/rpk-magout.wav"
}
"Weapon_INS_RPK.BoltPull"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/rpk/rpk-cock.wav"
}
"Weapon_INS_RPK.Ironsight"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/rpk/rpk-ironsight.wav"
}
"Weapon_INS_RPK.Empty"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/rpk/rpk-empty.wav"
}

// ----------------------------------------------------------------------------
// 6.16 ins_sks_sounds.lua -> SKS
// ----------------------------------------------------------------------------
"Weapon_INS_SKS.Single"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/sks/SKS_01.wav"
}
"Weapon_INS_SKS.Echo"
{
	"channel"		"CHAN_STATIC"
	"volume"		"1.0"
	"soundlevel"	"150"
	"wave"			"ins/weapons/sks/SKS_01_echo.wav"
}
"Weapon_INS_SKS.Magin"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/sks/sks_clipin.wav"
}
"Weapon_INS_SKS.Magin2"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/sks/sks_clipin2.wav"
}
"Weapon_INS_SKS.StripperOff"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/sks/sks_stripper_off.wav"
}
"Weapon_INS_SKS.Boltrelease"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/sks/sks_bolt_close.wav"
}
"Weapon_INS_SKS.Boltback"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/sks/sks_bolt_back.wav"
}

// ----------------------------------------------------------------------------
// 6.17 ins_svd_sounds.lua -> AL-KADESHIAH (SVD)
// ----------------------------------------------------------------------------
"Weapon_INS_SVD.Single"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/svd/svd-fire.wav"
}
"Weapon_INS_SVD.Echo"
{
	"channel"		"CHAN_STATIC"
	"volume"		"1.0"
	"soundlevel"	"150"
	"wave"			"ins/weapons/svd/svd-fire_echo.wav"
}
"Weapon_INS_SVD.Clipin1"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/svd/svd-clipin1.wav"
}
"Weapon_INS_SVD.Clipin2"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/svd/svd-clipin2.wav"
}
"Weapon_INS_SVD.Clipout"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/svd/svd-clipout.wav"
}
"Weapon_INS_SVD.Boltback"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/svd/svd-boltback.wav"
}
"Weapon_INS_SVD.Boltforward"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"75"
	"wave"			"ins/weapons/svd/svd-boltforward.wav"
}

// ----------------------------------------------------------------------------
// 6.18 ins_toz_sounds.lua -> TOZ Shotgun
// ----------------------------------------------------------------------------
"Weapon_INS_TOZ.Single"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"75"
	"pitch"			"95, 100"
	"rndwave"
	{
		"wave"		"ins/weapons/toz_shotgun/toz_01.wav"
		"wave"		"ins/weapons/toz_shotgun/toz_02.wav"
	}
}
"Weapon_INS_TOZ.Echo"
{
	"channel"		"CHAN_STATIC"
	"volume"		"1.0"
	"soundlevel"	"150"
	"pitch"			"95, 100"
	"rndwave"
	{
		"wave"		"ins/weapons/toz_shotgun/toz_01_echo.wav"
		"wave"		"ins/weapons/toz_shotgun/toz_02_echo.wav"
	}
}

// ----------------------------------------------------------------------------
// 6.19 ins_universal_sounds.lua -> Universal Foley
// ----------------------------------------------------------------------------
"Universal_INS.IronIn"
{
	"channel"		"CHAN_ITEM"
	"volume"		"0.7"
	"soundlevel"	"75"
	"pitch"			"95, 100"
	"wave"			"ins/weapons/universal/uni-ironin.wav"
}
"Universal_INS.IronOut"
{
	"channel"		"CHAN_ITEM"
	"volume"		"0.7"
	"soundlevel"	"75"
	"pitch"			"95, 100"
	"wave"			"ins/weapons/universal/uni-ironout.wav"
}
"Universal_INS.Draw"
{
	"channel"		"CHAN_ITEM"
	"volume"		"0.7"
	"soundlevel"	"75"
	"pitch"			"95, 108"
	"wave"			"ins/weapons/universal/uni-draw.wav"
}

#endif // SECTION 6 SOUNDSCRIPTS


//=============================================================================
// SECTION 7: WEAPON DATA SCRIPTS (scripts/weapon_ins_*.txt - ALL 22 FILES)
//=============================================================================
// Save each WeaponData block to scripts/weapon_ins_<name>.txt.
// Every primary_ammo and secondary_ammo maps to existing EZ2 CSS / HL2 ammo.

#if 0

// --- scripts/weapon_ins_1911.txt ---
WeaponData
{
	"printname"				"MEU SOC 1911"
	"viewmodel"				"models/ins/weapons/v_pist_1911.mdl"
	"playermodel"			"models/ins/weapons/w_pist_1911.mdl"
	"anim_prefix"			"pistol"
	"bucket"				"1"
	"bucket_position"		"0"
	"clip_size"				"30"
	"default_clip"			"31"
	"primary_ammo"			"45acp"
	"secondary_ammo"		"None"
	"weight"				"5"
	"BuiltRightHanded"		"1"
	"AllowFlipping"			"0"
	"viewmodel_fov"			"62"
	SoundData { "single_shot" "Weapon_INS_1911.Single" "empty" "Weapon_INS_1911.Empty" }
}

// --- scripts/weapon_ins_m9.txt ---
WeaponData
{
	"printname"				"M9 PISTOL"
	"viewmodel"				"models/ins/weapons/v_pist_m9.mdl"
	"playermodel"			"models/ins/weapons/w_pist_m9.mdl"
	"anim_prefix"			"pistol"
	"bucket"				"1"
	"bucket_position"		"1"
	"clip_size"				"15"
	"default_clip"			"15"
	"primary_ammo"			"9mm"
	"secondary_ammo"		"None"
	"weight"				"5"
	"BuiltRightHanded"		"1"
	"AllowFlipping"			"0"
	"viewmodel_fov"			"62"
	SoundData { "single_shot" "Weapon_INS_M9.Single" "empty" "Weapon_INS_M9.Empty" }
}

// --- scripts/weapon_ins_makarov.txt ---
WeaponData
{
	"printname"				"MAKAROV PM"
	"viewmodel"				"models/ins/weapons/v_pist_makarov.mdl"
	"playermodel"			"models/ins/weapons/w_pist_makarov.mdl"
	"anim_prefix"			"pistol"
	"bucket"				"1"
	"bucket_position"		"2"
	"clip_size"				"10"
	"default_clip"			"10"
	"primary_ammo"			"9mm"
	"secondary_ammo"		"None"
	"weight"				"5"
	"BuiltRightHanded"		"1"
	"AllowFlipping"			"0"
	"viewmodel_fov"			"65"
	SoundData { "single_shot" "Weapon_INS_Makarov.Single" "empty" "Weapon_INS_Makarov.Empty" }
}

// --- scripts/weapon_ins_ak47.txt ---
WeaponData
{
	"printname"				"AK-47"
	"viewmodel"				"models/ins/weapons/v_rif_ak47.mdl"
	"playermodel"			"models/ins/weapons/w_rif_ak47.mdl"
	"anim_prefix"			"ar2"
	"bucket"				"2"
	"bucket_position"		"0"
	"clip_size"				"30"
	"default_clip"			"30"
	"primary_ammo"			"762mm"
	"secondary_ammo"		"None"
	"weight"				"25"
	"BuiltRightHanded"		"1"
	"AllowFlipping"			"0"
	"viewmodel_fov"			"65"
	SoundData { "single_shot" "Weapon_INS_AK47.Single" "empty" "Weapon_INS_AK47.Empty" }
}

// --- scripts/weapon_ins_aks74u.txt ---
WeaponData
{
	"printname"				"AKS-74U"
	"viewmodel"				"models/ins/weapons/v_rif_aks74u.mdl"
	"playermodel"			"models/ins/weapons/w_rif_aks74u.mdl"
	"anim_prefix"			"ar2"
	"bucket"				"2"
	"bucket_position"		"1"
	"clip_size"				"30"
	"default_clip"			"30"
	"primary_ammo"			"556mm"
	"secondary_ammo"		"None"
	"weight"				"25"
	"BuiltRightHanded"		"1"
	"AllowFlipping"			"0"
	"viewmodel_fov"			"65"
	SoundData { "single_shot" "Weapon_INS_AKS74U.Single" "empty" "Weapon_INS_AK47.Empty" }
}

// --- scripts/weapon_ins_fnfal.txt ---
WeaponData
{
	"printname"				"L1A1"
	"viewmodel"				"models/ins/weapons/v_rif_fnfal.mdl"
	"playermodel"			"models/ins/weapons/w_rif_fnfal.mdl"
	"anim_prefix"			"ar2"
	"bucket"				"2"
	"bucket_position"		"2"
	"clip_size"				"20"
	"default_clip"			"20"
	"primary_ammo"			"762mm"
	"secondary_ammo"		"None"
	"weight"				"25"
	"BuiltRightHanded"		"1"
	"AllowFlipping"			"0"
	"viewmodel_fov"			"65"
	SoundData { "single_shot" "Weapon_INS_FAL.Single" "empty" "Weapon_INS_AK47.Empty" }
}

// --- scripts/weapon_ins_m16a4.txt ---
WeaponData
{
	"printname"				"M16A4"
	"viewmodel"				"models/ins/weapons/v_rif_m16a4.mdl"
	"playermodel"			"models/ins/weapons/w_rif_m16a4.mdl"
	"anim_prefix"			"ar2"
	"bucket"				"2"
	"bucket_position"		"3"
	"clip_size"				"30"
	"default_clip"			"30"
	"primary_ammo"			"556mm"
	"secondary_ammo"		"None"
	"weight"				"25"
	"BuiltRightHanded"		"1"
	"AllowFlipping"			"0"
	"viewmodel_fov"			"65"
	SoundData { "single_shot" "Weapon_INS_M16A4.Single" "empty" "Weapon_INS_M16A4.Empty" }
}

// --- scripts/weapon_ins_m16m203.txt ---
WeaponData
{
	"printname"				"M16A4 M203"
	"viewmodel"				"models/ins/weapons/v_rif_m16m203.mdl"
	"playermodel"			"models/ins/weapons/w_rif_m16m203.mdl"
	"anim_prefix"			"ar2"
	"bucket"				"2"
	"bucket_position"		"4"
	"clip_size"				"30"
	"default_clip"			"30"
	"clip2_size"			"-1"
	"default_clip2"			"1"
	"primary_ammo"			"556mm"
	"secondary_ammo"		"SMG1_Grenade"
	"weight"				"25"
	"BuiltRightHanded"		"1"
	"AllowFlipping"			"0"
	"viewmodel_fov"			"65"
	SoundData { "single_shot" "Weapon_INS_M16A4.Single" "double_shot" "Weapon_INS_M16A4.M203" "empty" "Weapon_INS_M16A4.Empty" }
}

// --- scripts/weapon_ins_m4.txt ---
WeaponData
{
	"printname"				"M4A1 AIMPOINT"
	"viewmodel"				"models/ins/weapons/v_rif_m4.mdl"
	"playermodel"			"models/ins/weapons/w_rif_m4.mdl"
	"anim_prefix"			"ar2"
	"bucket"				"2"
	"bucket_position"		"5"
	"clip_size"				"30"
	"default_clip"			"30"
	"primary_ammo"			"556mm"
	"secondary_ammo"		"None"
	"weight"				"25"
	"BuiltRightHanded"		"1"
	"AllowFlipping"			"0"
	"viewmodel_fov"			"65"
	SoundData { "single_shot" "Weapon_INS_M4.Single" "empty" "Weapon_INS_M16A4.Empty" }
}

// --- scripts/weapon_ins_m4med.txt ---
WeaponData
{
	"printname"				"M4A1 VERT GRIP"
	"viewmodel"				"models/ins/weapons/v_rif_m4med.mdl"
	"playermodel"			"models/ins/weapons/w_rif_m4med.mdl"
	"anim_prefix"			"smg2"
	"bucket"				"2"
	"bucket_position"		"6"
	"clip_size"				"30"
	"default_clip"			"30"
	"primary_ammo"			"556mm"
	"secondary_ammo"		"None"
	"weight"				"25"
	"BuiltRightHanded"		"1"
	"AllowFlipping"			"0"
	"viewmodel_fov"			"65"
	SoundData { "single_shot" "Weapon_INS_M4.Single" "empty" "Weapon_INS_M16A4.Empty" }
}

// --- scripts/weapon_ins_sks.txt ---
WeaponData
{
	"printname"				"SKS"
	"viewmodel"				"models/ins/weapons/v_rif_sks.mdl"
	"playermodel"			"models/ins/weapons/w_rif_sks.mdl"
	"anim_prefix"			"ar2"
	"bucket"				"2"
	"bucket_position"		"7"
	"clip_size"				"10"
	"default_clip"			"10"
	"primary_ammo"			"762mm"
	"secondary_ammo"		"None"
	"weight"				"25"
	"BuiltRightHanded"		"1"
	"AllowFlipping"			"0"
	"viewmodel_fov"			"62"
	SoundData { "single_shot" "Weapon_INS_SKS.Single" "empty" "Weapon_INS_AK47.Empty" }
}

// --- scripts/weapon_ins_m249.txt ---
WeaponData
{
	"printname"				"M249 SAW"
	"viewmodel"				"models/ins/weapons/v_mach_m249.mdl"
	"playermodel"			"models/ins/weapons/w_mach_m249.mdl"
	"anim_prefix"			"ar2"
	"bucket"				"2"
	"bucket_position"		"8"
	"clip_size"				"200"
	"default_clip"			"200"
	"primary_ammo"			"556mm"
	"secondary_ammo"		"None"
	"weight"				"25"
	"BuiltRightHanded"		"1"
	"AllowFlipping"			"0"
	"viewmodel_fov"			"65"
	SoundData { "single_shot" "Weapon_INS_M249.Single" "empty" "Weapon_INS_M249.Empty" }
}

// --- scripts/weapon_ins_rpk.txt ---
WeaponData
{
	"printname"				"RPK-74"
	"viewmodel"				"models/ins/weapons/v_mach_rpk47.mdl"
	"playermodel"			"models/ins/weapons/w_mach_rpk47.mdl"
	"anim_prefix"			"ar2"
	"bucket"				"2"
	"bucket_position"		"9"
	"clip_size"				"75"
	"default_clip"			"75"
	"primary_ammo"			"762mm"
	"secondary_ammo"		"None"
	"weight"				"25"
	"BuiltRightHanded"		"1"
	"AllowFlipping"			"0"
	"viewmodel_fov"			"68"
	SoundData { "single_shot" "Weapon_INS_RPK.Single" "empty" "Weapon_INS_RPK.Empty" }
}

// --- scripts/weapon_ins_m1014.txt ---
WeaponData
{
	"printname"				"M1014"
	"viewmodel"				"models/ins/weapons/v_shot_m1014.mdl"
	"playermodel"			"models/ins/weapons/w_shot_m1014.mdl"
	"anim_prefix"			"shotgun"
	"bucket"				"2"
	"bucket_position"		"10"
	"clip_size"				"7"
	"default_clip"			"7"
	"primary_ammo"			"Buckshot"
	"secondary_ammo"		"None"
	"weight"				"25"
	"BuiltRightHanded"		"1"
	"AllowFlipping"			"0"
	"viewmodel_fov"			"65"
	SoundData { "single_shot" "Weapon_INS_M1014.Single" "empty" "Weapon_INS_AK47.Empty" }
}

// --- scripts/weapon_ins_toz.txt ---
WeaponData
{
	"printname"				"TOZ"
	"viewmodel"				"models/ins/weapons/v_shot_toz.mdl"
	"playermodel"			"models/ins/weapons/w_shot_toz.mdl"
	"anim_prefix"			"shotgun"
	"bucket"				"2"
	"bucket_position"		"11"
	"clip_size"				"6"
	"default_clip"			"6"
	"primary_ammo"			"Buckshot"
	"secondary_ammo"		"None"
	"weight"				"25"
	"BuiltRightHanded"		"1"
	"AllowFlipping"			"0"
	"viewmodel_fov"			"65"
	SoundData { "single_shot" "Weapon_INS_TOZ.Single" "empty" "Weapon_INS_AK47.Empty" }
}

// --- scripts/weapon_ins_l42a1.txt ---
WeaponData
{
	"printname"				"ENFIELD L42A1"
	"viewmodel"				"models/ins/weapons/v_sr_l42a1.mdl"
	"playermodel"			"models/ins/weapons/w_sr_l42a1.mdl"
	"anim_prefix"			"ar2"
	"bucket"				"2"
	"bucket_position"		"12"
	"clip_size"				"10"
	"default_clip"			"10"
	"primary_ammo"			"762mm"
	"secondary_ammo"		"None"
	"weight"				"25"
	"BuiltRightHanded"		"1"
	"AllowFlipping"			"0"
	"viewmodel_fov"			"65"
	SoundData { "single_shot" "Weapon_INS_L42A1.Single" "empty" "Weapon_INS_L42A1.Empty" }
}

// --- scripts/weapon_ins_m14.txt ---
WeaponData
{
	"printname"				"M14 DMR"
	"viewmodel"				"models/ins/weapons/v_sr_m14.mdl"
	"playermodel"			"models/ins/weapons/w_sr_m14.mdl"
	"anim_prefix"			"ar2"
	"bucket"				"2"
	"bucket_position"		"13"
	"clip_size"				"20"
	"default_clip"			"20"
	"primary_ammo"			"762mm"
	"secondary_ammo"		"None"
	"weight"				"25"
	"BuiltRightHanded"		"1"
	"AllowFlipping"			"0"
	"viewmodel_fov"			"65"
	SoundData { "single_shot" "Weapon_INS_M14.Single" "empty" "Weapon_INS_M16A4.Empty" }
}

// --- scripts/weapon_ins_svd.txt ---
WeaponData
{
	"printname"				"AL-KADESHIAH"
	"viewmodel"				"models/ins/weapons/v_snip_svd.mdl"
	"playermodel"			"models/ins/weapons/w_snip_svd.mdl"
	"anim_prefix"			"ar2"
	"bucket"				"2"
	"bucket_position"		"14"
	"clip_size"				"40"
	"default_clip"			"40"
	"primary_ammo"			"762mm"
	"secondary_ammo"		"None"
	"weight"				"25"
	"BuiltRightHanded"		"1"
	"AllowFlipping"			"0"
	"viewmodel_fov"			"65"
	SoundData { "single_shot" "Weapon_INS_SVD.Single" "empty" "Weapon_INS_M16A4.Empty" }
}

// --- scripts/weapon_ins_rpg7.txt ---
WeaponData
{
	"printname"				"RPG-7"
	"viewmodel"				"models/ins/weapons/v_at_rpg7.mdl"
	"playermodel"			"models/ins/weapons/w_at_rpg7.mdl"
	"anim_prefix"			"missile launcher"
	"bucket"				"3"
	"bucket_position"		"0"
	"clip_size"				"1"
	"default_clip"			"1"
	"primary_ammo"			"RPG_Round"
	"secondary_ammo"		"None"
	"weight"				"20"
	"BuiltRightHanded"		"1"
	"AllowFlipping"			"0"
	"viewmodel_fov"			"65"
	SoundData { "single_shot" "Weapon_INS_RPG7.Single" "empty" "Weapon_INS_RPG7.Empty" }
}

// --- scripts/weapon_ins_m18.txt ---
WeaponData
{
	"printname"				"M18 SMOKE GRENADE"
	"viewmodel"				"models/ins/weapons/v_gren_m18.mdl"
	"playermodel"			"models/ins/weapons/w_gren_m18.mdl"
	"anim_prefix"			"Grenade"
	"bucket"				"4"
	"bucket_position"		"0"
	"clip_size"				"-1"
	"default_clip"			"1"
	"primary_ammo"			"Grenade"
	"secondary_ammo"		"None"
	"weight"				"0"
	"BuiltRightHanded"		"1"
	"AllowFlipping"			"0"
	"viewmodel_fov"			"65"
}

// --- scripts/weapon_ins_m67.txt ---
WeaponData
{
	"printname"				"M67 FRAG GRENADE"
	"viewmodel"				"models/ins/weapons/v_gren_m67.mdl"
	"playermodel"			"models/ins/weapons/w_gren_m67.mdl"
	"anim_prefix"			"Grenade"
	"bucket"				"4"
	"bucket_position"		"1"
	"clip_size"				"-1"
	"default_clip"			"1"
	"primary_ammo"			"Grenade"
	"secondary_ammo"		"None"
	"weight"				"0"
	"BuiltRightHanded"		"1"
	"AllowFlipping"			"0"
	"viewmodel_fov"			"65"
}

// --- scripts/weapon_ins_rgd5.txt ---
WeaponData
{
	"printname"				"RGD-5 FRAG GRENADE"
	"viewmodel"				"models/ins/weapons/v_gren_rgd5.mdl"
	"playermodel"			"models/ins/weapons/w_gren_rgd5.mdl"
	"anim_prefix"			"Grenade"
	"bucket"				"4"
	"bucket_position"		"2"
	"clip_size"				"-1"
	"default_clip"			"1"
	"primary_ammo"			"Grenade"
	"secondary_ammo"		"None"
	"weight"				"0"
	"BuiltRightHanded"		"1"
	"AllowFlipping"			"0"
	"viewmodel_fov"			"65"
}

#endif // SECTION 7 WEAPON DATA SCRIPTS


//=============================================================================
// SECTION 10: VEHICLE SOUNDSCRIPTS (scripts/game_sounds_t72.txt)
//=============================================================================
// Extract the block inside #if 0 ... #endif to scripts/game_sounds_t72.txt
// and append `"precache_file" "scripts/game_sounds_t72.txt"` to game_sounds_manifest.txt.

#if 0

// T-72 / T-72I Main Battle Tank Soundscripts
// Add "precache_file" "scripts/game_sounds_t72.txt" to scripts/game_sounds_manifest.txt

//-----------------------------------------------------------------------------
// T-72 (models/t72.mdl) & T-72I (models/avx/t72.mdl) Weapon & Engine Sounds
//-----------------------------------------------------------------------------
"T72.FireCannon"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_140dB"
	"pitch"			"90, 110"

	"wave"			"^simulated_vehicles/weapons/t90ms_cannon.wav"
}

"T72.FireMG"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_110dB"
	"pitch"			"90, 100"

	"rndwave"
	{
		"wave"		"^simulated_vehicles/weapons/leopard_mg1.wav"
		"wave"		"^simulated_vehicles/weapons/leopard_mg2.wav"
		"wave"		"^simulated_vehicles/weapons/leopard_mg3.wav"
	}
}

"T72.CannonReloaded"
{
	"channel"		"CHAN_STREAM"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_70dB"
	"pitch"			"90, 110"

	"wave"			"simulated_vehicles/weapons/t90ms_reload.wav"
}

"T72I.FireCannon"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_140dB"
	"pitch"			"90, 110"

	"wave"			"^simulated_vehicles/weapons/t90ms_cannon.wav"
}

"T72I.FireMG"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_110dB"
	"pitch"			"90, 110"

	"rndwave"
	{
		"wave"		"^simulated_vehicles/weapons/tiger_mg1.wav"
		"wave"		"^simulated_vehicles/weapons/tiger_mg2.wav"
		"wave"		"^simulated_vehicles/weapons/tiger_mg3.wav"
	}
}

"T72I.CannonReloaded"
{
	"channel"		"CHAN_STREAM"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_70dB"
	"pitch"			"90, 110"

	"wave"			"simulated_vehicles/weapons/t90ms_reload.wav"
}

"T72.CannonImpact"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_140dB"
	"pitch"			"88, 102"

	"rndwave"
	{
		"wave"		"^weapons/explode3.wav"
		"wave"		"^weapons/explode4.wav"
		"wave"		"^weapons/explode5.wav"
	}
}

"T72.EngineStart"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.9"
	"soundlevel"	"SNDLVL_95dB"
	"pitch"			"82"

	"wave"			"vehicles/apc/apc_start_loop3.wav"
}

"T72.EngineIdle"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.75"
	"soundlevel"	"SNDLVL_85dB"
	"pitch"			"84"

	"wave"			"vehicles/apc/apc_idle1.wav"
}

"T72.EngineMove"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.9"
	"soundlevel"	"SNDLVL_95dB"
	"pitch"			"80, 96"

	"wave"			"vehicles/apc/apc_firstgear_loop1.wav"
}

"T72.EngineSlowdown"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.8"
	"soundlevel"	"SNDLVL_95dB"
	"pitch"			"85"

	"wave"			"vehicles/apc/apc_slowdown_fast_loop5.wav"
}

"T72.EngineStop"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.9"
	"soundlevel"	"SNDLVL_95dB"
	"pitch"			"82"

	"wave"			"vehicles/apc/apc_shutdown.wav"
}

//-----------------------------------------------------------------------------
// Armed Vehicles Sound Entries (ported from armedvehicles_handler.lua)
//-----------------------------------------------------------------------------
"apc_fire"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_110dB"
	"pitch"			"90, 110"

	"wave"			"^simulated_vehicles/weapons/apc_fire.wav"
}

"tiger_fire"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_140dB"
	"pitch"			"90, 110"

	"wave"			"^simulated_vehicles/weapons/tiger_cannon.wav"
}

"leopard_fire"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_140dB"
	"pitch"			"90, 110"

	"wave"			"^simulated_vehicles/weapons/leopard_cannon.wav"
}

"leopard_fire_mg"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_110dB"
	"pitch"			"90, 100"

	"rndwave"
	{
		"wave"		"^simulated_vehicles/weapons/leopard_mg1.wav"
		"wave"		"^simulated_vehicles/weapons/leopard_mg2.wav"
		"wave"		"^simulated_vehicles/weapons/leopard_mg3.wav"
	}
}

"t90ms_fire"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_140dB"
	"pitch"			"90, 110"

	"wave"			"^simulated_vehicles/weapons/t90ms_cannon.wav"
}

"tiger_fire_mg"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_110dB"
	"pitch"			"90, 110"

	"wave"			"^simulated_vehicles/weapons/tiger_mg.wav"
}

"tiger_fire_mg_new"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_110dB"
	"pitch"			"90, 110"

	"rndwave"
	{
		"wave"		"^simulated_vehicles/weapons/tiger_mg1.wav"
		"wave"		"^simulated_vehicles/weapons/tiger_mg2.wav"
		"wave"		"^simulated_vehicles/weapons/tiger_mg3.wav"
	}
}

"tiger_reload"
{
	"channel"		"CHAN_STREAM"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_70dB"
	"pitch"			"90, 110"

	"wave"			"simulated_vehicles/weapons/tiger_reload.wav"
}

"sherman_fire"
{
	"channel"		"CHAN_ITEM"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_140dB"
	"pitch"			"90, 110"

	"wave"			"^simulated_vehicles/weapons/sherman_cannon.wav"
}

"sherman_fire_mg"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_110dB"
	"pitch"			"90, 110"

	"wave"			"^simulated_vehicles/weapons/sherman_mg.wav"
}

"sherman_reload"
{
	"channel"		"CHAN_STREAM"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_70dB"
	"pitch"			"90, 110"

	"wave"			"simulated_vehicles/weapons/sherman_reload.wav"
}

"t90ms_reload"
{
	"channel"		"CHAN_STREAM"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_70dB"
	"pitch"			"90, 110"

	"wave"			"simulated_vehicles/weapons/t90ms_reload.wav"
}

"taucannon_fire"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_80dB"
	"pitch"			"95, 105"

	"wave"			"weapons/gauss/fire1.wav"
}

//-----------------------------------------------------------------------------
// M1A1 Abrams Weapon & Gas Turbine Engine Sounds
//-----------------------------------------------------------------------------
"M1A1.FireCannon"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_140dB"
	"pitch"			"90, 108"

	"wave"			"^simulated_vehicles/weapons/leopard_cannon.wav"
}

"M1A1.FireMG"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_110dB"
	"pitch"			"92, 108"

	"rndwave"
	{
		"wave"		"^simulated_vehicles/weapons/tiger_mg1.wav"
		"wave"		"^simulated_vehicles/weapons/tiger_mg2.wav"
		"wave"		"^simulated_vehicles/weapons/tiger_mg3.wav"
	}
}

"M1A1.CannonReloaded"
{
	"channel"		"CHAN_STREAM"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_70dB"
	"pitch"			"94, 106"

	"wave"			"simulated_vehicles/weapons/tiger_reload.wav"
}

"M1A1.EngineStart"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.9"
	"soundlevel"	"SNDLVL_95dB"
	"pitch"			"108"

	"wave"			"vehicles/apc/apc_start_loop3.wav"
}

"M1A1.EngineIdle"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.75"
	"soundlevel"	"SNDLVL_85dB"
	"pitch"			"112"

	"wave"			"vehicles/apc/apc_idle1.wav"
}

"M1A1.EngineMove"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.9"
	"soundlevel"	"SNDLVL_95dB"
	"pitch"			"105, 122"

	"wave"			"vehicles/apc/apc_firstgear_loop1.wav"
}

"M1A1.EngineSlowdown"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.8"
	"soundlevel"	"SNDLVL_95dB"
	"pitch"			"108"

	"wave"			"vehicles/apc/apc_slowdown_fast_loop5.wav"
}

"M1A1.EngineStop"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.9"
	"soundlevel"	"SNDLVL_95dB"
	"pitch"			"105"

	"wave"			"vehicles/apc/apc_shutdown.wav"
}

//-----------------------------------------------------------------------------
// BMP-1 IFV Weapon & Engine Sounds
//-----------------------------------------------------------------------------
"BMP1.FireCannon"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_140dB"
	"pitch"			"92, 110"

	"wave"			"^simulated_vehicles/weapons/sherman_cannon.wav"
}

"BMP1.FireATGM"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_120dB"
	"pitch"			"95, 108"

	"wave"			"^weapons/rpg/rocketfire1.wav"
}

"BMP1.CannonReloaded"
{
	"channel"		"CHAN_STREAM"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_70dB"
	"pitch"			"90, 110"

	"wave"			"simulated_vehicles/weapons/sherman_reload.wav"
}

"BMP1.EngineStart"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.85"
	"soundlevel"	"SNDLVL_90dB"
	"pitch"			"92"

	"wave"			"vehicles/apc/apc_start_loop3.wav"
}

"BMP1.EngineIdle"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.72"
	"soundlevel"	"SNDLVL_85dB"
	"pitch"			"94"

	"wave"			"vehicles/apc/apc_idle1.wav"
}

"BMP1.EngineMove"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.88"
	"soundlevel"	"SNDLVL_95dB"
	"pitch"			"90, 105"

	"wave"			"vehicles/apc/apc_firstgear_loop1.wav"
}

"BMP1.EngineSlowdown"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.8"
	"soundlevel"	"SNDLVL_90dB"
	"pitch"			"92"

	"wave"			"vehicles/apc/apc_slowdown_fast_loop5.wav"
}

"BMP1.EngineStop"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.85"
	"soundlevel"	"SNDLVL_90dB"
	"pitch"			"92"

	"wave"			"vehicles/apc/apc_shutdown.wav"
}

//-----------------------------------------------------------------------------
// BMP-2 IFV Weapon & Engine Sounds
//-----------------------------------------------------------------------------
"BMP2.FireAutocannon"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_115dB"
	"pitch"			"94, 108"

	"wave"			"^simulated_vehicles/weapons/apc_fire.wav"
}

"BMP2.FireATGM"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_120dB"
	"pitch"			"95, 108"

	"wave"			"^weapons/rpg/rocketfire1.wav"
}

"BMP2.EngineStart"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.85"
	"soundlevel"	"SNDLVL_90dB"
	"pitch"			"96"

	"wave"			"vehicles/apc/apc_start_loop3.wav"
}

"BMP2.EngineIdle"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.72"
	"soundlevel"	"SNDLVL_85dB"
	"pitch"			"98"

	"wave"			"vehicles/apc/apc_idle1.wav"
}

"BMP2.EngineMove"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.88"
	"soundlevel"	"SNDLVL_95dB"
	"pitch"			"94, 108"

	"wave"			"vehicles/apc/apc_firstgear_loop1.wav"
}

"BMP2.EngineSlowdown"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.8"
	"soundlevel"	"SNDLVL_90dB"
	"pitch"			"96"

	"wave"			"vehicles/apc/apc_slowdown_fast_loop5.wav"
}

"BMP2.EngineStop"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.85"
	"soundlevel"	"SNDLVL_90dB"
	"pitch"			"96"

	"wave"			"vehicles/apc/apc_shutdown.wav"
}

//-----------------------------------------------------------------------------
// Armed HMMWV (Humvee) Weapon & V8 Engine Sounds
//-----------------------------------------------------------------------------
"Humvee.FireMG"
{
	"channel"		"CHAN_WEAPON"
	"volume"		"1.0"
	"soundlevel"	"SNDLVL_110dB"
	"pitch"			"92, 108"

	"wave"			"^simulated_vehicles/weapons/sherman_mg.wav"
}

"Humvee.EngineStart"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.85"
	"soundlevel"	"SNDLVL_85dB"
	"pitch"			"88"

	"wave"			"vehicles/v8/v8_start_loop1.wav"
}

"Humvee.EngineIdle"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.7"
	"soundlevel"	"SNDLVL_80dB"
	"pitch"			"86"

	"wave"			"vehicles/v8/v8_idle_loop1.wav"
}

"Humvee.EngineMove"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.85"
	"soundlevel"	"SNDLVL_90dB"
	"pitch"			"86, 108"

	"wave"			"vehicles/v8/v8_firstgear_rev_loop1.wav"
}

"Humvee.EngineSlowdown"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.75"
	"soundlevel"	"SNDLVL_85dB"
	"pitch"			"90"

	"wave"			"vehicles/v8/v8_throttle_off_slow_loop2.wav"
}

"Humvee.EngineStop"
{
	"channel"		"CHAN_STATIC"
	"volume"		"0.85"
	"soundlevel"	"SNDLVL_85dB"
	"pitch"			"88"

	"wave"			"vehicles/v8/v8_stop1.wav"
}

#endif // SECTION 10 VEHICLE SOUNDSCRIPTS


//=============================================================================
// SECTION 11: VEHICLE PHYSICS SCRIPTS (scripts/vehicles/*.txt)
//=============================================================================
// Extract each block below into scripts/vehicles/<name>.txt.

#if 0

// --- scripts/vehicles/t72.txt ---
// T-72 Main Battle Tank Vehicle Script (Entropy: Zero 2)
// Model: models/t72.mdl (+Y forward orientation)

"vehicle"
{
	"wheelsperaxle"	"2"
	"body"
	{
		"countertorquefactor"	"0.8"
		"massCenterOverride"	"0 -15 16"
		"massoverride"			"6000"		// kg (matches t-72.qc $mass)
		"addgravity"			"0.65"
		"maxAngularVelocity"	"90"
	}
	"engine"
	{
		"horsepower"			"1200"
		"maxrpm"				"3200"
		"maxspeed"				"24"		// mph
		"maxReverseSpeed"		"12"		// mph
		"autobrakeSpeedGain"	"1.05"
		"autobrakeSpeedFactor"	"3.5"
		"autotransmission"		"1"
		"axleratio"				"4.56"
		"gear"					"3.4"
		"gear"					"2.4"
		"gear"					"1.6"
		"gear"					"1.1"
		"gear"					"0.85"
		"shiftuprpm"			"2900"
		"shiftdownrpm"			"1100"

		"boost"
		{
			"force"			"1.4"
			"duration"		"3.0"
			"delay"			"3.0"
			"torqueboost"	"1"
			"maxspeed"		"32"
		}
	}
	"steering"
	{
		"degreesSlow"					"55"
		"degreesFast"					"32"
		"degreesBoost"					"22"
		"steeringExponent"				"1.2"
		"slowcarspeed"					"8"
		"fastcarspeed"					"20"
		"slowSteeringRate"				"4.5"
		"fastSteeringRate"				"2.5"
		"steeringRestRateSlow"			"4.5"
		"steeringRestRateFast"			"2.5"
		"turnThrottleReduceSlow"		"0.05"
		"turnThrottleReduceFast"		"1.2"
		"brakeSteeringRateFactor"		"5"
		"throttleSteeringRestRateFactor" "2"
		"boostSteeringRestRateFactor"	"1.5"
		"boostSteeringRateFactor"		"1.5"
		"powerSlideAccel"				"180"
		"skidallowed"					"1"
		"dustcloud"						"1"
	}

	// Front axle fallback params
	"axle"
	{
		"wheel"
		{
			"radius"		"20"
			"mass"			"250"
			"damping"		"0"
			"rotdamping"	"0.0"
			"material"		"jeeptire"
			"skidmaterial"	"slidingrubbertire"
			"brakematerial"	"brakingrubbertire"
		}
		"suspension"
		{
			"springConstant"			"60"
			"springDamping"				"1.5"
			"stabilizerConstant"		"16"
			"springDampingCompression"	"9"
			"maxBodyForce"				"18"
		}
		"torquefactor"	"0.45"
		"brakefactor"	"0.5"
	}

	// Rear axle fallback params
	"axle"
	{
		"wheel"
		{
			"radius"		"20"
			"mass"			"250"
			"damping"		"0"
			"rotdamping"	"0.0"
			"material"		"jeeptire"
			"skidmaterial"	"slidingrubbertire"
			"brakematerial"	"brakingrubbertire"
		}
		"suspension"
		{
			"springConstant"			"60"
			"springDamping"				"1.5"
			"stabilizerConstant"		"16"
			"springDampingCompression"	"9"
			"maxBodyForce"				"18"
		}
		"torquefactor"	"0.55"
		"brakefactor"	"0.5"
	}
}

"vehicle_sounds"
{
	"gear"
	{
		"max_speed"				"0.25"
		"speed_approach_factor"	"1.0"
	}
	"gear"
	{
		"max_speed"				"0.55"
		"speed_approach_factor"	"0.06"
	}
	"gear"
	{
		"max_speed"				"0.85"
		"speed_approach_factor"	"0.05"
	}
	"gear"
	{
		"max_speed"				"1.20"
		"speed_approach_factor"	"0.04"
	}

	"state"
	{
		"name"		"SS_START_WATER"
		"sound"		"ATV_start_in_water"
	}
	"state"
	{
		"name"		"SS_START_IDLE"
		"sound"		"T72.EngineStart"
		"min_time"	"3.0"
	}
	"state"
	{
		"name"		"SS_SHUTDOWN_WATER"
		"sound"		"ATV_stall_in_water"
	}
	"state"
	{
		"name"		"SS_IDLE"
		"sound"		"T72.EngineIdle"
	}
	"state"
	{
		"name"		"SS_REVERSE"
		"sound"		"T72.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_0"
		"sound"		"T72.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_0_RESUME"
		"sound"		"T72.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_1"
		"sound"		"T72.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_1_RESUME"
		"sound"		"T72.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_2"
		"sound"		"T72.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_2_RESUME"
		"sound"		"T72.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_3"
		"sound"		"T72.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_3_RESUME"
		"sound"		"T72.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_4"
		"sound"		"T72.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_4_RESUME"
		"sound"		"T72.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_SLOWDOWN_HIGHSPEED"
		"sound"		"T72.EngineSlowdown"
		"min_time"	"1.5"
	}
	"state"
	{
		"name"		"SS_SLOWDOWN"
		"sound"		"T72.EngineSlowdown"
		"min_time"	"1.5"
	}
	"state"
	{
		"name"		"SS_TURBO"
		"sound"		"T72.EngineMove"
		"min_time"	"1.5"
	}
	"state"
	{
		"name"		"SS_SHUTDOWN"
		"sound"		"T72.EngineStop"
	}

	"crashsound"
	{
		"min_speed"			"300"
		"min_speed_change"	"200"
		"sound"				"ATV_impact_medium"
		"gear_limit"		"1"
	}
	"crashsound"
	{
		"min_speed"			"420"
		"min_speed_change"	"300"
		"sound"				"ATV_impact_heavy"
	}

	"skid_lowfriction"		"ATV_skid_lowfriction"
	"skid_normalfriction"	"ATV_skid_normalfriction"
	"skid_highfriction"		"ATV_skid_highfriction"
}

// --- scripts/vehicles/t72i.txt ---
// T-72I Main Battle Tank Vehicle Script (Entropy: Zero 2)
// Model: models/avx/t72.mdl (-X forward orientation)

"vehicle"
{
	"wheelsperaxle"	"2"
	"body"
	{
		"countertorquefactor"	"0.8"
		"massCenterOverride"	"0 0 18"
		"massoverride"			"30000"		// kg (matches avx/t72.qc $mass)
		"addgravity"			"0.65"
		"maxAngularVelocity"	"90"
	}
	"engine"
	{
		"horsepower"			"1400"
		"maxrpm"				"3200"
		"maxspeed"				"24"		// mph
		"maxReverseSpeed"		"12"		// mph
		"autobrakeSpeedGain"	"1.05"
		"autobrakeSpeedFactor"	"3.5"
		"autotransmission"		"1"
		"axleratio"				"4.56"
		"gear"					"3.4"
		"gear"					"2.4"
		"gear"					"1.6"
		"gear"					"1.1"
		"gear"					"0.85"
		"shiftuprpm"			"2900"
		"shiftdownrpm"			"1100"

		"boost"
		{
			"force"			"1.4"
			"duration"		"3.0"
			"delay"			"3.0"
			"torqueboost"	"1"
			"maxspeed"		"32"
		}
	}
	"steering"
	{
		"degreesSlow"					"55"
		"degreesFast"					"32"
		"degreesBoost"					"22"
		"steeringExponent"				"1.2"
		"slowcarspeed"					"8"
		"fastcarspeed"					"20"
		"slowSteeringRate"				"4.5"
		"fastSteeringRate"				"2.5"
		"steeringRestRateSlow"			"4.5"
		"steeringRestRateFast"			"2.5"
		"turnThrottleReduceSlow"		"0.05"
		"turnThrottleReduceFast"		"1.2"
		"brakeSteeringRateFactor"		"5"
		"throttleSteeringRestRateFactor" "2"
		"boostSteeringRestRateFactor"	"1.5"
		"boostSteeringRateFactor"		"1.5"
		"powerSlideAccel"				"180"
		"skidallowed"					"1"
		"dustcloud"						"1"
	}

	// Front axle fallback params
	"axle"
	{
		"wheel"
		{
			"radius"		"20"
			"mass"			"400"
			"damping"		"0"
			"rotdamping"	"0.0"
			"material"		"jeeptire"
			"skidmaterial"	"slidingrubbertire"
			"brakematerial"	"brakingrubbertire"
		}
		"suspension"
		{
			"springConstant"			"60"
			"springDamping"				"1.5"
			"stabilizerConstant"		"16"
			"springDampingCompression"	"9"
			"maxBodyForce"				"18"
		}
		"torquefactor"	"0.45"
		"brakefactor"	"0.5"
	}

	// Rear axle fallback params
	"axle"
	{
		"wheel"
		{
			"radius"		"20"
			"mass"			"400"
			"damping"		"0"
			"rotdamping"	"0.0"
			"material"		"jeeptire"
			"skidmaterial"	"slidingrubbertire"
			"brakematerial"	"brakingrubbertire"
		}
		"suspension"
		{
			"springConstant"			"60"
			"springDamping"				"1.5"
			"stabilizerConstant"		"16"
			"springDampingCompression"	"9"
			"maxBodyForce"				"18"
		}
		"torquefactor"	"0.55"
		"brakefactor"	"0.5"
	}
}

"vehicle_sounds"
{
	"gear"
	{
		"max_speed"				"0.25"
		"speed_approach_factor"	"1.0"
	}
	"gear"
	{
		"max_speed"				"0.55"
		"speed_approach_factor"	"0.06"
	}
	"gear"
	{
		"max_speed"				"0.85"
		"speed_approach_factor"	"0.05"
	}
	"gear"
	{
		"max_speed"				"1.20"
		"speed_approach_factor"	"0.04"
	}

	"state"
	{
		"name"		"SS_START_WATER"
		"sound"		"ATV_start_in_water"
	}
	"state"
	{
		"name"		"SS_START_IDLE"
		"sound"		"T72.EngineStart"
		"min_time"	"3.0"
	}
	"state"
	{
		"name"		"SS_SHUTDOWN_WATER"
		"sound"		"ATV_stall_in_water"
	}
	"state"
	{
		"name"		"SS_IDLE"
		"sound"		"T72.EngineIdle"
	}
	"state"
	{
		"name"		"SS_REVERSE"
		"sound"		"T72.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_0"
		"sound"		"T72.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_0_RESUME"
		"sound"		"T72.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_1"
		"sound"		"T72.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_1_RESUME"
		"sound"		"T72.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_2"
		"sound"		"T72.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_2_RESUME"
		"sound"		"T72.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_3"
		"sound"		"T72.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_3_RESUME"
		"sound"		"T72.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_4"
		"sound"		"T72.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_4_RESUME"
		"sound"		"T72.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_SLOWDOWN_HIGHSPEED"
		"sound"		"T72.EngineSlowdown"
		"min_time"	"1.5"
	}
	"state"
	{
		"name"		"SS_SLOWDOWN"
		"sound"		"T72.EngineSlowdown"
		"min_time"	"1.5"
	}
	"state"
	{
		"name"		"SS_TURBO"
		"sound"		"T72.EngineMove"
		"min_time"	"1.5"
	}
	"state"
	{
		"name"		"SS_SHUTDOWN"
		"sound"		"T72.EngineStop"
	}

	"crashsound"
	{
		"min_speed"			"300"
		"min_speed_change"	"200"
		"sound"				"ATV_impact_medium"
		"gear_limit"		"1"
	}
	"crashsound"
	{
		"min_speed"			"420"
		"min_speed_change"	"300"
		"sound"				"ATV_impact_heavy"
	}

	"skid_lowfriction"		"ATV_skid_lowfriction"
	"skid_normalfriction"	"ATV_skid_normalfriction"
	"skid_highfriction"		"ATV_skid_highfriction"
}

// --- scripts/vehicles/m1a1.txt ---
// M1A1 Abrams Main Battle Tank Vehicle Script (Entropy: Zero 2)
// Model: models/avx/m1a1.mdl (-X forward orientation)

"vehicle"
{
	"wheelsperaxle"	"2"
	"body"
	{
		"countertorquefactor"	"0.85"
		"massCenterOverride"	"0 0 18"
		"massoverride"			"30000"		// kg heavy MBT chassis
		"addgravity"			"0.7"
		"maxAngularVelocity"	"95"
	}
	"engine"
	{
		"horsepower"			"1500"		// AGT1500 gas turbine
		"maxrpm"				"3400"
		"maxspeed"				"26"		// mph
		"maxReverseSpeed"		"13"		// mph
		"autobrakeSpeedGain"	"1.05"
		"autobrakeSpeedFactor"	"3.5"
		"autotransmission"		"1"
		"axleratio"				"4.40"
		"gear"					"3.3"
		"gear"					"2.3"
		"gear"					"1.55"
		"gear"					"1.05"
		"gear"					"0.82"
		"shiftuprpm"			"3000"
		"shiftdownrpm"			"1150"

		"boost"
		{
			"force"			"1.45"
			"duration"		"3.2"
			"delay"			"2.8"
			"torqueboost"	"1"
			"maxspeed"		"35"
		}
	}
	"steering"
	{
		"degreesSlow"					"55"
		"degreesFast"					"34"
		"degreesBoost"					"24"
		"steeringExponent"				"1.2"
		"slowcarspeed"					"8"
		"fastcarspeed"					"22"
		"slowSteeringRate"				"4.5"
		"fastSteeringRate"				"2.6"
		"steeringRestRateSlow"			"4.5"
		"steeringRestRateFast"			"2.6"
		"turnThrottleReduceSlow"		"0.05"
		"turnThrottleReduceFast"		"1.1"
		"brakeSteeringRateFactor"		"5"
		"throttleSteeringRestRateFactor" "2"
		"boostSteeringRestRateFactor"	"1.5"
		"boostSteeringRateFactor"		"1.5"
		"powerSlideAccel"				"190"
		"skidallowed"					"1"
		"dustcloud"						"1"
	}

	// Front axle fallback params
	"axle"
	{
		"wheel"
		{
			"radius"		"21"
			"mass"			"420"
			"damping"		"0"
			"rotdamping"	"0.0"
			"material"		"jeeptire"
			"skidmaterial"	"slidingrubbertire"
			"brakematerial"	"brakingrubbertire"
		}
		"suspension"
		{
			"springConstant"			"65"
			"springDamping"				"1.6"
			"stabilizerConstant"		"18"
			"springDampingCompression"	"9"
			"maxBodyForce"				"20"
		}
		"torquefactor"	"0.45"
		"brakefactor"	"0.5"
	}

	// Rear axle fallback params
	"axle"
	{
		"wheel"
		{
			"radius"		"21"
			"mass"			"420"
			"damping"		"0"
			"rotdamping"	"0.0"
			"material"		"jeeptire"
			"skidmaterial"	"slidingrubbertire"
			"brakematerial"	"brakingrubbertire"
		}
		"suspension"
		{
			"springConstant"			"65"
			"springDamping"				"1.6"
			"stabilizerConstant"		"18"
			"springDampingCompression"	"9"
			"maxBodyForce"				"20"
		}
		"torquefactor"	"0.55"
		"brakefactor"	"0.5"
	}
}

"vehicle_sounds"
{
	"gear"
	{
		"max_speed"				"0.25"
		"speed_approach_factor"	"1.0"
	}
	"gear"
	{
		"max_speed"				"0.55"
		"speed_approach_factor"	"0.06"
	}
	"gear"
	{
		"max_speed"				"0.85"
		"speed_approach_factor"	"0.05"
	}
	"gear"
	{
		"max_speed"				"1.20"
		"speed_approach_factor"	"0.04"
	}

	"state"
	{
		"name"		"SS_START_WATER"
		"sound"		"ATV_start_in_water"
	}
	"state"
	{
		"name"		"SS_START_IDLE"
		"sound"		"M1A1.EngineStart"
		"min_time"	"3.0"
	}
	"state"
	{
		"name"		"SS_SHUTDOWN_WATER"
		"sound"		"ATV_stall_in_water"
	}
	"state"
	{
		"name"		"SS_IDLE"
		"sound"		"M1A1.EngineIdle"
	}
	"state"
	{
		"name"		"SS_REVERSE"
		"sound"		"M1A1.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_0"
		"sound"		"M1A1.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_0_RESUME"
		"sound"		"M1A1.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_1"
		"sound"		"M1A1.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_1_RESUME"
		"sound"		"M1A1.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_2"
		"sound"		"M1A1.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_2_RESUME"
		"sound"		"M1A1.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_3"
		"sound"		"M1A1.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_3_RESUME"
		"sound"		"M1A1.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_4"
		"sound"		"M1A1.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_4_RESUME"
		"sound"		"M1A1.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_SLOWDOWN_HIGHSPEED"
		"sound"		"M1A1.EngineSlowdown"
		"min_time"	"1.5"
	}
	"state"
	{
		"name"		"SS_SLOWDOWN"
		"sound"		"M1A1.EngineSlowdown"
		"min_time"	"1.5"
	}
	"state"
	{
		"name"		"SS_TURBO"
		"sound"		"M1A1.EngineMove"
		"min_time"	"1.5"
	}
	"state"
	{
		"name"		"SS_SHUTDOWN"
		"sound"		"M1A1.EngineStop"
	}

	"crashsound"
	{
		"min_speed"			"300"
		"min_speed_change"	"200"
		"sound"				"ATV_impact_medium"
		"gear_limit"		"1"
	}
	"crashsound"
	{
		"min_speed"			"420"
		"min_speed_change"	"300"
		"sound"				"ATV_impact_heavy"
	}

	"skid_lowfriction"		"ATV_skid_lowfriction"
	"skid_normalfriction"	"ATV_skid_normalfriction"
	"skid_highfriction"		"ATV_skid_highfriction"
}

// --- scripts/vehicles/bmp1.txt ---
// BMP-1 Infantry Fighting Vehicle Script (Entropy: Zero 2)
// Model: models/avx/bmp1.mdl (+X forward orientation)

"vehicle"
{
	"wheelsperaxle"	"2"
	"body"
	{
		"countertorquefactor"	"0.75"
		"massCenterOverride"	"0 0 15"
		"massoverride"			"20000"		// kg IFV hull
		"addgravity"			"0.6"
		"maxAngularVelocity"	"100"
	}
	"engine"
	{
		"horsepower"			"1100"
		"maxrpm"				"3400"
		"maxspeed"				"28"		// mph
		"maxReverseSpeed"		"14"		// mph
		"autobrakeSpeedGain"	"1.05"
		"autobrakeSpeedFactor"	"3.5"
		"autotransmission"		"1"
		"axleratio"				"4.25"
		"gear"					"3.2"
		"gear"					"2.2"
		"gear"					"1.5"
		"gear"					"1.0"
		"gear"					"0.78"
		"shiftuprpm"			"3000"
		"shiftdownrpm"			"1150"

		"boost"
		{
			"force"			"1.45"
			"duration"		"3.0"
			"delay"			"2.5"
			"torqueboost"	"1"
			"maxspeed"		"36"
		}
	}
	"steering"
	{
		"degreesSlow"					"58"
		"degreesFast"					"36"
		"degreesBoost"					"26"
		"steeringExponent"				"1.2"
		"slowcarspeed"					"8"
		"fastcarspeed"					"24"
		"slowSteeringRate"				"5.0"
		"fastSteeringRate"				"3.0"
		"steeringRestRateSlow"			"5.0"
		"steeringRestRateFast"			"3.0"
		"turnThrottleReduceSlow"		"0.05"
		"turnThrottleReduceFast"		"1.0"
		"brakeSteeringRateFactor"		"5"
		"throttleSteeringRestRateFactor" "2"
		"boostSteeringRestRateFactor"	"1.5"
		"boostSteeringRateFactor"		"1.5"
		"powerSlideAccel"				"200"
		"skidallowed"					"1"
		"dustcloud"						"1"
	}

	// Front axle fallback params
	"axle"
	{
		"wheel"
		{
			"radius"		"18"
			"mass"			"300"
			"damping"		"0"
			"rotdamping"	"0.0"
			"material"		"jeeptire"
			"skidmaterial"	"slidingrubbertire"
			"brakematerial"	"brakingrubbertire"
		}
		"suspension"
		{
			"springConstant"			"58"
			"springDamping"				"1.4"
			"stabilizerConstant"		"15"
			"springDampingCompression"	"9"
			"maxBodyForce"				"17"
		}
		"torquefactor"	"0.45"
		"brakefactor"	"0.5"
	}

	// Rear axle fallback params
	"axle"
	{
		"wheel"
		{
			"radius"		"18"
			"mass"			"300"
			"damping"		"0"
			"rotdamping"	"0.0"
			"material"		"jeeptire"
			"skidmaterial"	"slidingrubbertire"
			"brakematerial"	"brakingrubbertire"
		}
		"suspension"
		{
			"springConstant"			"58"
			"springDamping"				"1.4"
			"stabilizerConstant"		"15"
			"springDampingCompression"	"9"
			"maxBodyForce"				"17"
		}
		"torquefactor"	"0.55"
		"brakefactor"	"0.5"
	}
}

"vehicle_sounds"
{
	"gear"
	{
		"max_speed"				"0.25"
		"speed_approach_factor"	"1.0"
	}
	"gear"
	{
		"max_speed"				"0.55"
		"speed_approach_factor"	"0.06"
	}
	"gear"
	{
		"max_speed"				"0.85"
		"speed_approach_factor"	"0.05"
	}
	"gear"
	{
		"max_speed"				"1.20"
		"speed_approach_factor"	"0.04"
	}

	"state"
	{
		"name"		"SS_START_WATER"
		"sound"		"ATV_start_in_water"
	}
	"state"
	{
		"name"		"SS_START_IDLE"
		"sound"		"BMP1.EngineStart"
		"min_time"	"3.0"
	}
	"state"
	{
		"name"		"SS_SHUTDOWN_WATER"
		"sound"		"ATV_stall_in_water"
	}
	"state"
	{
		"name"		"SS_IDLE"
		"sound"		"BMP1.EngineIdle"
	}
	"state"
	{
		"name"		"SS_REVERSE"
		"sound"		"BMP1.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_0"
		"sound"		"BMP1.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_0_RESUME"
		"sound"		"BMP1.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_1"
		"sound"		"BMP1.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_1_RESUME"
		"sound"		"BMP1.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_2"
		"sound"		"BMP1.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_2_RESUME"
		"sound"		"BMP1.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_3"
		"sound"		"BMP1.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_3_RESUME"
		"sound"		"BMP1.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_4"
		"sound"		"BMP1.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_4_RESUME"
		"sound"		"BMP1.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_SLOWDOWN_HIGHSPEED"
		"sound"		"BMP1.EngineSlowdown"
		"min_time"	"1.5"
	}
	"state"
	{
		"name"		"SS_SLOWDOWN"
		"sound"		"BMP1.EngineSlowdown"
		"min_time"	"1.5"
	}
	"state"
	{
		"name"		"SS_TURBO"
		"sound"		"BMP1.EngineMove"
		"min_time"	"1.5"
	}
	"state"
	{
		"name"		"SS_SHUTDOWN"
		"sound"		"BMP1.EngineStop"
	}

	"crashsound"
	{
		"min_speed"			"300"
		"min_speed_change"	"200"
		"sound"				"ATV_impact_medium"
		"gear_limit"		"1"
	}
	"crashsound"
	{
		"min_speed"			"420"
		"min_speed_change"	"300"
		"sound"				"ATV_impact_heavy"
	}

	"skid_lowfriction"		"ATV_skid_lowfriction"
	"skid_normalfriction"	"ATV_skid_normalfriction"
	"skid_highfriction"		"ATV_skid_highfriction"
}

// --- scripts/vehicles/bmp2.txt ---
// BMP-2 Infantry Fighting Vehicle Script (Entropy: Zero 2)
// Model: models/avx/bmp2.mdl (+X forward orientation)

"vehicle"
{
	"wheelsperaxle"	"2"
	"body"
	{
		"countertorquefactor"	"0.75"
		"massCenterOverride"	"0 0 15"
		"massoverride"			"20000"		// kg IFV hull
		"addgravity"			"0.6"
		"maxAngularVelocity"	"100"
	}
	"engine"
	{
		"horsepower"			"1150"
		"maxrpm"				"3400"
		"maxspeed"				"28"		// mph
		"maxReverseSpeed"		"14"		// mph
		"autobrakeSpeedGain"	"1.05"
		"autobrakeSpeedFactor"	"3.5"
		"autotransmission"		"1"
		"axleratio"				"4.25"
		"gear"					"3.2"
		"gear"					"2.2"
		"gear"					"1.5"
		"gear"					"1.0"
		"gear"					"0.78"
		"shiftuprpm"			"3000"
		"shiftdownrpm"			"1150"

		"boost"
		{
			"force"			"1.45"
			"duration"		"3.0"
			"delay"			"2.5"
			"torqueboost"	"1"
			"maxspeed"		"36"
		}
	}
	"steering"
	{
		"degreesSlow"					"58"
		"degreesFast"					"36"
		"degreesBoost"					"26"
		"steeringExponent"				"1.2"
		"slowcarspeed"					"8"
		"fastcarspeed"					"24"
		"slowSteeringRate"				"5.0"
		"fastSteeringRate"				"3.0"
		"steeringRestRateSlow"			"5.0"
		"steeringRestRateFast"			"3.0"
		"turnThrottleReduceSlow"		"0.05"
		"turnThrottleReduceFast"		"1.0"
		"brakeSteeringRateFactor"		"5"
		"throttleSteeringRestRateFactor" "2"
		"boostSteeringRestRateFactor"	"1.5"
		"boostSteeringRateFactor"		"1.5"
		"powerSlideAccel"				"200"
		"skidallowed"					"1"
		"dustcloud"						"1"
	}

	// Front axle fallback params
	"axle"
	{
		"wheel"
		{
			"radius"		"18"
			"mass"			"300"
			"damping"		"0"
			"rotdamping"	"0.0"
			"material"		"jeeptire"
			"skidmaterial"	"slidingrubbertire"
			"brakematerial"	"brakingrubbertire"
		}
		"suspension"
		{
			"springConstant"			"58"
			"springDamping"				"1.4"
			"stabilizerConstant"		"15"
			"springDampingCompression"	"9"
			"maxBodyForce"				"17"
		}
		"torquefactor"	"0.45"
		"brakefactor"	"0.5"
	}

	// Rear axle fallback params
	"axle"
	{
		"wheel"
		{
			"radius"		"18"
			"mass"			"300"
			"damping"		"0"
			"rotdamping"	"0.0"
			"material"		"jeeptire"
			"skidmaterial"	"slidingrubbertire"
			"brakematerial"	"brakingrubbertire"
		}
		"suspension"
		{
			"springConstant"			"58"
			"springDamping"				"1.4"
			"stabilizerConstant"		"15"
			"springDampingCompression"	"9"
			"maxBodyForce"				"17"
		}
		"torquefactor"	"0.55"
		"brakefactor"	"0.5"
	}
}

"vehicle_sounds"
{
	"gear"
	{
		"max_speed"				"0.25"
		"speed_approach_factor"	"1.0"
	}
	"gear"
	{
		"max_speed"				"0.55"
		"speed_approach_factor"	"0.06"
	}
	"gear"
	{
		"max_speed"				"0.85"
		"speed_approach_factor"	"0.05"
	}
	"gear"
	{
		"max_speed"				"1.20"
		"speed_approach_factor"	"0.04"
	}

	"state"
	{
		"name"		"SS_START_WATER"
		"sound"		"ATV_start_in_water"
	}
	"state"
	{
		"name"		"SS_START_IDLE"
		"sound"		"BMP2.EngineStart"
		"min_time"	"3.0"
	}
	"state"
	{
		"name"		"SS_SHUTDOWN_WATER"
		"sound"		"ATV_stall_in_water"
	}
	"state"
	{
		"name"		"SS_IDLE"
		"sound"		"BMP2.EngineIdle"
	}
	"state"
	{
		"name"		"SS_REVERSE"
		"sound"		"BMP2.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_0"
		"sound"		"BMP2.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_0_RESUME"
		"sound"		"BMP2.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_1"
		"sound"		"BMP2.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_1_RESUME"
		"sound"		"BMP2.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_2"
		"sound"		"BMP2.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_2_RESUME"
		"sound"		"BMP2.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_3"
		"sound"		"BMP2.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_3_RESUME"
		"sound"		"BMP2.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_4"
		"sound"		"BMP2.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_GEAR_4_RESUME"
		"sound"		"BMP2.EngineMove"
		"min_time"	"0.5"
	}
	"state"
	{
		"name"		"SS_SLOWDOWN_HIGHSPEED"
		"sound"		"BMP2.EngineSlowdown"
		"min_time"	"1.5"
	}
	"state"
	{
		"name"		"SS_SLOWDOWN"
		"sound"		"BMP2.EngineSlowdown"
		"min_time"	"1.5"
	}
	"state"
	{
		"name"		"SS_TURBO"
		"sound"		"BMP2.EngineMove"
		"min_time"	"1.5"
	}
	"state"
	{
		"name"		"SS_SHUTDOWN"
		"sound"		"BMP2.EngineStop"
	}

	"crashsound"
	{
		"min_speed"			"300"
		"min_speed_change"	"200"
		"sound"				"ATV_impact_medium"
		"gear_limit"		"1"
	}
	"crashsound"
	{
		"min_speed"			"420"
		"min_speed_change"	"300"
		"sound"				"ATV_impact_heavy"
	}

	"skid_lowfriction"		"ATV_skid_lowfriction"
	"skid_normalfriction"	"ATV_skid_normalfriction"
	"skid_highfriction"		"ATV_skid_highfriction"
}

// --- scripts/vehicles/humvee.txt ---
// Armed HMMWV (Humvee) Tactical 4x4 Vehicle Script (Entropy: Zero 2)
// Model: models/avx/humvee.mdl (-X forward orientation)

"vehicle"
{
	"wheelsperaxle"	"2"
	"body"
	{
		"countertorquefactor"	"0.7"
		"massCenterOverride"	"0 0 12"
		"massoverride"			"3200"		// kg tactical 4x4
		"addgravity"			"0.55"
		"maxAngularVelocity"	"140"
	}
	"engine"
	{
		"horsepower"			"550"
		"maxrpm"				"4200"
		"maxspeed"				"45"		// mph
		"maxReverseSpeed"		"20"		// mph
		"autobrakeSpeedGain"	"1.1"
		"autobrakeSpeedFactor"	"2.0"
		"autotransmission"		"1"
		"axleratio"				"3.73"
		"gear"					"3.4"
		"gear"					"2.2"
		"gear"					"1.45"
		"gear"					"1.0"
		"gear"					"0.74"
		"shiftuprpm"			"3800"
		"shiftdownrpm"			"1400"

		"boost"
		{
			"force"			"1.5"
			"duration"		"3.5"
			"delay"			"2.0"
			"torqueboost"	"1"
			"maxspeed"		"58"
		}
	}
	"steering"
	{
		"degreesSlow"					"40"
		"degreesFast"					"22"
		"degreesBoost"					"16"
		"steeringExponent"				"1.35"
		"slowcarspeed"					"14"
		"fastcarspeed"					"38"
		"slowSteeringRate"				"6.0"
		"fastSteeringRate"				"3.5"
		"steeringRestRateSlow"			"6.0"
		"steeringRestRateFast"			"3.5"
		"turnThrottleReduceSlow"		"0.05"
		"turnThrottleReduceFast"		"0.45"
		"brakeSteeringRateFactor"		"5"
		"throttleSteeringRestRateFactor" "2"
		"boostSteeringRestRateFactor"	"1.5"
		"boostSteeringRateFactor"		"1.5"
		"powerSlideAccel"				"240"
		"skidallowed"					"1"
		"dustcloud"						"1"
	}

	// Front axle fallback params
	"axle"
	{
		"wheel"
		{
			"radius"		"20"
			"mass"			"140"
			"damping"		"0"
			"rotdamping"	"0.0"
			"material"		"jeeptire"
			"skidmaterial"	"slidingrubbertire"
			"brakematerial"	"brakingrubbertire"
		}
		"suspension"
		{
			"springConstant"			"50"
			"springDamping"				"1.2"
			"stabilizerConstant"		"14"
			"springDampingCompression"	"8"
			"maxBodyForce"				"15"
		}
		"torquefactor"	"0.45"
		"brakefactor"	"0.5"
	}

	// Rear axle fallback params
	"axle"
	{
		"wheel"
		{
			"radius"		"20"
			"mass"			"140"
			"damping"		"0"
			"rotdamping"	"0.0"
			"material"		"jeeptire"
			"skidmaterial"	"slidingrubbertire"
			"brakematerial"	"brakingrubbertire"
		}
		"suspension"
		{
			"springConstant"			"50"
			"springDamping"				"1.2"
			"stabilizerConstant"		"14"
			"springDampingCompression"	"8"
			"maxBodyForce"				"15"
		}
		"torquefactor"	"0.55"
		"brakefactor"	"0.5"
	}
}

"vehicle_sounds"
{
	"gear"
	{
		"max_speed"				"0.25"
		"speed_approach_factor"	"1.0"
	}
	"gear"
	{
		"max_speed"				"0.55"
		"speed_approach_factor"	"0.06"
	}
	"gear"
	{
		"max_speed"				"0.85"
		"speed_approach_factor"	"0.05"
	}
	"gear"
	{
		"max_speed"				"1.20"
		"speed_approach_factor"	"0.04"
	}

	"state"
	{
		"name"		"SS_START_WATER"
		"sound"		"ATV_start_in_water"
	}
	"state"
	{
		"name"		"SS_START_IDLE"
		"sound"		"Humvee.EngineStart"
		"min_time"	"2.0"
	}
	"state"
	{
		"name"		"SS_SHUTDOWN_WATER"
		"sound"		"ATV_stall_in_water"
	}
	"state"
	{
		"name"		"SS_IDLE"
		"sound"		"Humvee.EngineIdle"
	}
	"state"
	{
		"name"		"SS_REVERSE"
		"sound"		"Humvee.EngineMove"
		"min_time"	"0.4"
	}
	"state"
	{
		"name"		"SS_GEAR_0"
		"sound"		"Humvee.EngineMove"
		"min_time"	"0.4"
	}
	"state"
	{
		"name"		"SS_GEAR_0_RESUME"
		"sound"		"Humvee.EngineMove"
		"min_time"	"0.4"
	}
	"state"
	{
		"name"		"SS_GEAR_1"
		"sound"		"Humvee.EngineMove"
		"min_time"	"0.4"
	}
	"state"
	{
		"name"		"SS_GEAR_1_RESUME"
		"sound"		"Humvee.EngineMove"
		"min_time"	"0.4"
	}
	"state"
	{
		"name"		"SS_GEAR_2"
		"sound"		"Humvee.EngineMove"
		"min_time"	"0.4"
	}
	"state"
	{
		"name"		"SS_GEAR_2_RESUME"
		"sound"		"Humvee.EngineMove"
		"min_time"	"0.4"
	}
	"state"
	{
		"name"		"SS_GEAR_3"
		"sound"		"Humvee.EngineMove"
		"min_time"	"0.4"
	}
	"state"
	{
		"name"		"SS_GEAR_3_RESUME"
		"sound"		"Humvee.EngineMove"
		"min_time"	"0.4"
	}
	"state"
	{
		"name"		"SS_GEAR_4"
		"sound"		"Humvee.EngineMove"
		"min_time"	"0.4"
	}
	"state"
	{
		"name"		"SS_GEAR_4_RESUME"
		"sound"		"Humvee.EngineMove"
		"min_time"	"0.4"
	}
	"state"
	{
		"name"		"SS_SLOWDOWN_HIGHSPEED"
		"sound"		"Humvee.EngineSlowdown"
		"min_time"	"1.0"
	}
	"state"
	{
		"name"		"SS_SLOWDOWN"
		"sound"		"Humvee.EngineSlowdown"
		"min_time"	"1.0"
	}
	"state"
	{
		"name"		"SS_TURBO"
		"sound"		"Humvee.EngineMove"
		"min_time"	"1.0"
	}
	"state"
	{
		"name"		"SS_SHUTDOWN"
		"sound"		"Humvee.EngineStop"
	}

	"crashsound"
	{
		"min_speed"			"300"
		"min_speed_change"	"200"
		"sound"				"ATV_impact_medium"
		"gear_limit"		"1"
	}
	"crashsound"
	{
		"min_speed"			"420"
		"min_speed_change"	"300"
		"sound"				"ATV_impact_heavy"
	}

	"skid_lowfriction"		"ATV_skid_lowfriction"
	"skid_normalfriction"	"ATV_skid_normalfriction"
	"skid_highfriction"		"ATV_skid_highfriction"
}

#endif // SECTION 11 VEHICLE SCRIPTS


//=============================================================================
// SECTION 12: HAMMER FGD (t72_tank.fgd)
//=============================================================================
// Extract the block below into t72_tank.fgd and load it in Hammer.

#if 0

//=============================================================================
//
// T-72 & T-72I Main Battle Tank FGD (Entropy: Zero 2 / Source SDK 2013)
// Add this file to Hammer's Game Data Files alongside ez2.fgd / halflife2.fgd.
//
//=============================================================================

@NPCClass base(BaseNPC) studio("models/t72.mdl") = npc_t72 :
	"AI-controlled T-72 Main Battle Tank. Ground-navigates info_node graphs (+Y forward), engages targets with a 125mm main cannon and coaxial/roof machine guns, and swaps seamlessly to prop_vehicle_t72 when a player presses +use."
[
	model(studio) : "World model" : "models/t72.mdl"
	skin(integer) : "Skin" : 0 : "0=Default, 1=Woodland, 2=Afghan, 3=Chinese, 4=Desert, 5=Woodland Desert, 6=Afghan Desert"
	VehicleScript(string) : "Vehicle Script" : "scripts/vehicles/t72.txt" : "Vehicle script applied when a player enters the tank."

	Drivable(choices) : "Drivable by Player" : 1 =
	[
		0 : "No"
		1 : "Yes"
	]
	FriendlyToPlayer(choices) : "Friendly to Player" : 1 =
	[
		0 : "No"
		1 : "Yes"
	]
	StartFiringDisabled(choices) : "Start Firing Disabled" : 0 =
	[
		0 : "No"
		1 : "Yes"
	]
	FactionClass(choices) : "Faction Class" : 11 : "Controls AI relationships when not overridden by ai_relationship." =
	[
		0 : "Auto (Friendly -> Player Ally, Hostile -> Combine)"
		2 : "Player Ally (CLASS_PLAYER_ALLY)"
		11 : "Combine (CLASS_COMBINE)"
		13 : "Conscript / Rebel (CLASS_CONSCRIPT)"
		18 : "Military (CLASS_MILITARY)"
	]

	spawnflags(Flags) =
	[
		65536 : "Disable Main Cannon" : 0
		131072 : "Disable Machine Gun" : 0
		262144 : "Not Drivable (+use disabled)" : 0
		524288 : "Friendly to Player" : 0
	]

	// Inputs
	input EnableFiring(void) : "Allow the tank AI to fire its weapons."
	input DisableFiring(void) : "Prevent the tank AI from firing its weapons."
	input EnableDrivable(void) : "Allow players to enter the tank with +use."
	input DisableDrivable(void) : "Prevent players from entering the tank."
	input FireCannonAt(target_destination) : "Force the tank to aim at and fire its 125mm cannon at a named target."
	input EnterVehicle(void) : "Force the player into this tank (swapping to prop_vehicle_t72)."

	// Outputs
	output OnFiredCannon(void) : "Fired whenever the 125mm main cannon shoots."
	output OnFiredMG(void) : "Fired whenever the coaxial/roof machine gun shoots."
	output OnPlayerEnter(void) : "Fired when a player enters the tank and swaps it to prop_vehicle_t72."
]

@PointClass base(Targetname, Origin, Angles, Parentname) studio("models/t72.mdl") = prop_vehicle_t72 :
	"Player-drivable T-72 Main Battle Tank with skid-steer/neutral-turn tracked physics, 125mm main cannon (+attack), coaxial/roof machine gun (+attack2), and optional NPC swap on exit."
[
	model(studio) : "World model" : "models/t72.mdl"
	skin(integer) : "Skin" : 0 : "0=Default, 1=Woodland, 2=Afghan, 3=Chinese, 4=Desert, 5=Woodland Desert, 6=Afghan Desert"
	vehiclescript(string) : "Vehicle Script" : "scripts/vehicles/t72.txt"

	VehicleLocked(choices) : "Start Locked" : 0 =
	[
		0 : "No"
		1 : "Yes"
	]
	Drivable(choices) : "Drivable" : 1 =
	[
		0 : "No"
		1 : "Yes"
	]
	SwapToNPCOnExit(choices) : "Swap Back to AI NPC on Exit" : 0 =
	[
		0 : "No (stay prop_vehicle_t72)"
		1 : "Yes (spawn npc_t72 on exit)"
	]
	FactionClass(choices) : "Faction Class (for NPC swap)" : 11 =
	[
		2 : "Player Ally (CLASS_PLAYER_ALLY)"
		11 : "Combine (CLASS_COMBINE)"
		13 : "Conscript / Rebel (CLASS_CONSCRIPT)"
		18 : "Military (CLASS_MILITARY)"
	]

	spawnflags(Flags) =
	[
		65536 : "Not Drivable" : 0
		131072 : "Swap to npc_t72 on Exit" : 0
	]

	// Inputs
	input Lock(void) : "Prevent the player from entering or exiting the tank."
	input Unlock(void) : "Allow the player to enter or exit the tank."
	input TurnOn(void) : "Start the tank engine."
	input TurnOff(void) : "Shut down and lock the tank engine."
	input EnableGun(bool) : "Enable or disable tank weapons."
	input EnterVehicle(void) : "Force the player into the tank."
	input ExitVehicle(void) : "Force the player to exit the tank."
	input Destroy(void) : "Detonate and destroy the tank into burning wreckage."
	input FireCannonAt(target_destination) : "Aim the turret and fire a 125mm shell at a named target."
	input SwapToNPC(void) : "Eject any driver and convert this tank into an AI npc_t72."

	// Outputs
	output OnDeath(void) : "Fired when the tank is destroyed."
	output OnFiredCannon(void) : "Fired whenever the 125mm cannon shoots."
	output OnFiredMG(void) : "Fired whenever the machine gun shoots."
	output OnDamaged(void) : "Fired when the tank takes penetrating explosive damage."
	output OnDamagedByPlayer(void) : "Fired when damaged by the player."
	output PlayerOn(void) : "Fired when a player enters the tank."
	output PlayerOff(void) : "Fired when a player exits the tank."
	output PressedAttack(void) : "Fired when the driver presses +attack."
	output PressedAttack2(void) : "Fired when the driver presses +attack2."
]

//-----------------------------------------------------------------------------
// T-72I Variant (models/avx/t72.mdl)
//-----------------------------------------------------------------------------
@NPCClass base(BaseNPC) studio("models/avx/t72.mdl") = npc_t72i :
	"AI-controlled T-72I Main Battle Tank (models/avx/t72.mdl). Ground-navigates info_node graphs, engages targets with a 125mm main cannon and NSVT heavy machine gun, and swaps seamlessly to prop_vehicle_t72i when a player presses +use."
[
	model(studio) : "World model" : "models/avx/t72.mdl"
	skin(choices) : "Skin" : 0 : "Select camo finish for models/avx/t72.mdl" =
	[
		0 : "Sand (Desert)"
		1 : "T-72 Generic (Olive)"
	]
	VehicleScript(string) : "Vehicle Script" : "scripts/vehicles/t72i.txt" : "Vehicle script applied when a player enters the tank."

	Drivable(choices) : "Drivable by Player" : 1 =
	[
		0 : "No"
		1 : "Yes"
	]
	FriendlyToPlayer(choices) : "Friendly to Player" : 1 =
	[
		0 : "No"
		1 : "Yes"
	]
	StartFiringDisabled(choices) : "Start Firing Disabled" : 0 =
	[
		0 : "No"
		1 : "Yes"
	]
	FactionClass(choices) : "Faction Class" : 11 : "Controls AI relationships when not overridden by ai_relationship." =
	[
		0 : "Auto (Friendly -> Player Ally, Hostile -> Combine)"
		2 : "Player Ally (CLASS_PLAYER_ALLY)"
		11 : "Combine (CLASS_COMBINE)"
		13 : "Conscript / Rebel (CLASS_CONSCRIPT)"
		18 : "Military (CLASS_MILITARY)"
	]

	spawnflags(Flags) =
	[
		65536 : "Disable Main Cannon" : 0
		131072 : "Disable Machine Gun" : 0
		262144 : "Not Drivable (+use disabled)" : 0
		524288 : "Friendly to Player" : 0
	]

	// Inputs
	input EnableFiring(void) : "Allow the tank AI to fire its weapons."
	input DisableFiring(void) : "Prevent the tank AI from firing its weapons."
	input EnableDrivable(void) : "Allow players to enter the tank with +use."
	input DisableDrivable(void) : "Prevent players from entering the tank."
	input FireCannonAt(target_destination) : "Force the tank to aim at and fire its 125mm cannon at a named target."
	input EnterVehicle(void) : "Force the player into this tank (swapping to prop_vehicle_t72i)."

	// Outputs
	output OnFiredCannon(void) : "Fired whenever the 125mm main cannon shoots."
	output OnFiredMG(void) : "Fired whenever the NSVT machine gun shoots."
	output OnPlayerEnter(void) : "Fired when a player enters the tank and swaps it to prop_vehicle_t72i."
]

@PointClass base(Targetname, Origin, Angles, Parentname) studio("models/avx/t72.mdl") = prop_vehicle_t72i :
	"Player-drivable T-72I Main Battle Tank (models/avx/t72.mdl) with skid-steer/neutral-turn tracked physics, 125mm main cannon (+attack), NSVT machine gun (+attack2), and optional NPC swap on exit."
[
	model(studio) : "World model" : "models/avx/t72.mdl"
	skin(choices) : "Skin" : 0 : "Select camo finish for models/avx/t72.mdl" =
	[
		0 : "Sand (Desert)"
		1 : "T-72 Generic (Olive)"
	]
	vehiclescript(string) : "Vehicle Script" : "scripts/vehicles/t72i.txt"

	VehicleLocked(choices) : "Start Locked" : 0 =
	[
		0 : "No"
		1 : "Yes"
	]
	Drivable(choices) : "Drivable" : 1 =
	[
		0 : "No"
		1 : "Yes"
	]
	SwapToNPCOnExit(choices) : "Swap Back to AI NPC on Exit" : 0 =
	[
		0 : "No (stay prop_vehicle_t72i)"
		1 : "Yes (spawn npc_t72i on exit)"
	]
	FactionClass(choices) : "Faction Class (for NPC swap)" : 11 =
	[
		2 : "Player Ally (CLASS_PLAYER_ALLY)"
		11 : "Combine (CLASS_COMBINE)"
		13 : "Conscript / Rebel (CLASS_CONSCRIPT)"
		18 : "Military (CLASS_MILITARY)"
	]

	spawnflags(Flags) =
	[
		65536 : "Not Drivable" : 0
		131072 : "Swap to npc_t72i on Exit" : 0
	]

	// Inputs
	input Lock(void) : "Prevent the player from entering or exiting the tank."
	input Unlock(void) : "Allow the player to enter or exit the tank."
	input TurnOn(void) : "Start the tank engine."
	input TurnOff(void) : "Shut down and lock the tank engine."
	input EnableGun(bool) : "Enable or disable tank weapons."
	input EnterVehicle(void) : "Force the player into the tank."
	input ExitVehicle(void) : "Force the player to exit the tank."
	input Destroy(void) : "Detonate and destroy the tank into burning wreckage."
	input FireCannonAt(target_destination) : "Aim the turret and fire a 125mm shell at a named target."
	input SwapToNPC(void) : "Eject any driver and convert this tank into an AI npc_t72i."

	// Outputs
	output OnDeath(void) : "Fired when the tank is destroyed."
	output OnFiredCannon(void) : "Fired whenever the 125mm cannon shoots."
	output OnFiredMG(void) : "Fired whenever the NSVT machine gun shoots."
	output OnDamaged(void) : "Fired when the tank takes penetrating explosive damage."
	output OnDamagedByPlayer(void) : "Fired when damaged by the player."
	output PlayerOn(void) : "Fired when a player enters the tank."
	output PlayerOff(void) : "Fired when a player exits the tank."
	output PressedAttack(void) : "Fired when the driver presses +attack."
	output PressedAttack2(void) : "Fired when the driver presses +attack2."
]

//-----------------------------------------------------------------------------
// M1A1 Abrams Main Battle Tank (models/avx/m1a1.mdl)
//-----------------------------------------------------------------------------
@NPCClass base(BaseNPC) studio("models/avx/m1a1.mdl") = npc_m1a1 :
	"AI-controlled M1A1 Abrams Main Battle Tank (models/avx/m1a1.mdl). Features 7-wheel torsion suspension, 120mm smoothbore cannon, coaxial MG, M2 .50 cal, and M240 loader MG, and swaps seamlessly to prop_vehicle_m1a1 when a player presses +use."
[
	model(studio) : "World model" : "models/avx/m1a1.mdl"
	skin(choices) : "Skin" : 0 : "Select camo finish for models/avx/m1a1.mdl" =
	[
		0 : "Abrams Sand (Desert)"
		1 : "Abrams Generic (Olive)"
	]
	VehicleScript(string) : "Vehicle Script" : "scripts/vehicles/m1a1.txt" : "Vehicle script applied when a player enters the tank."

	Drivable(choices) : "Drivable by Player" : 1 =
	[
		0 : "No"
		1 : "Yes"
	]
	FriendlyToPlayer(choices) : "Friendly to Player" : 1 =
	[
		0 : "No"
		1 : "Yes"
	]
	StartFiringDisabled(choices) : "Start Firing Disabled" : 0 =
	[
		0 : "No"
		1 : "Yes"
	]
	FactionClass(choices) : "Faction Class" : 11 =
	[
		0 : "Auto (Friendly -> Player Ally, Hostile -> Combine)"
		2 : "Player Ally (CLASS_PLAYER_ALLY)"
		11 : "Combine (CLASS_COMBINE)"
		13 : "Conscript / Rebel (CLASS_CONSCRIPT)"
		18 : "Military (CLASS_MILITARY)"
	]

	spawnflags(Flags) =
	[
		65536 : "Disable Main Cannon" : 0
		131072 : "Disable Machine Guns" : 0
		262144 : "Not Drivable (+use disabled)" : 0
		524288 : "Friendly to Player" : 0
	]

	input EnableFiring(void) : "Allow the tank AI to fire its weapons."
	input DisableFiring(void) : "Prevent the tank AI from firing its weapons."
	input EnableDrivable(void) : "Allow players to enter the tank with +use."
	input DisableDrivable(void) : "Prevent players from entering the tank."
	input FireCannonAt(target_destination) : "Force the tank to aim at and fire its 120mm cannon at a named target."
	input EnterVehicle(void) : "Force the player into this tank (swapping to prop_vehicle_m1a1)."

	output OnFiredCannon(void) : "Fired whenever the 120mm main cannon shoots."
	output OnFiredMG(void) : "Fired whenever the machine guns shoot."
	output OnPlayerEnter(void) : "Fired when a player enters the tank and swaps it to prop_vehicle_m1a1."
]

@PointClass base(Targetname, Origin, Angles, Parentname) studio("models/avx/m1a1.mdl") = prop_vehicle_m1a1 :
	"Player-drivable M1A1 Abrams Main Battle Tank (models/avx/m1a1.mdl) with 120mm cannon (+attack) and coax/M2/M240 machine guns (+attack2)."
[
	model(studio) : "World model" : "models/avx/m1a1.mdl"
	skin(choices) : "Skin" : 0 : "Select camo finish for models/avx/m1a1.mdl" =
	[
		0 : "Abrams Sand (Desert)"
		1 : "Abrams Generic (Olive)"
	]
	vehiclescript(string) : "Vehicle Script" : "scripts/vehicles/m1a1.txt"

	VehicleLocked(choices) : "Start Locked" : 0 =
	[
		0 : "No"
		1 : "Yes"
	]
	Drivable(choices) : "Drivable" : 1 =
	[
		0 : "No"
		1 : "Yes"
	]
	SwapToNPCOnExit(choices) : "Swap Back to AI NPC on Exit" : 0 =
	[
		0 : "No (stay prop_vehicle_m1a1)"
		1 : "Yes (spawn npc_m1a1 on exit)"
	]
	FactionClass(choices) : "Faction Class (for NPC swap)" : 11 =
	[
		2 : "Player Ally (CLASS_PLAYER_ALLY)"
		11 : "Combine (CLASS_COMBINE)"
		13 : "Conscript / Rebel (CLASS_CONSCRIPT)"
		18 : "Military (CLASS_MILITARY)"
	]

	spawnflags(Flags) =
	[
		65536 : "Not Drivable" : 0
		131072 : "Swap to npc_m1a1 on Exit" : 0
	]

	input Lock(void) : "Prevent the player from entering or exiting the tank."
	input Unlock(void) : "Allow the player to enter or exit the tank."
	input TurnOn(void) : "Start the turbine engine."
	input TurnOff(void) : "Shut down and lock the turbine engine."
	input EnableGun(bool) : "Enable or disable tank weapons."
	input EnterVehicle(void) : "Force the player into the tank."
	input ExitVehicle(void) : "Force the player to exit the tank."
	input Destroy(void) : "Detonate and destroy the tank into burning wreckage."
	input FireCannonAt(target_destination) : "Aim the turret and fire a 120mm shell at a named target."
	input SwapToNPC(void) : "Eject any driver and convert this tank into an AI npc_m1a1."

	output OnDeath(void) : "Fired when the tank is destroyed."
	output OnFiredCannon(void) : "Fired whenever the 120mm cannon shoots."
	output OnFiredMG(void) : "Fired whenever the machine guns shoot."
	output OnDamaged(void) : "Fired when the tank takes penetrating explosive damage."
	output OnDamagedByPlayer(void) : "Fired when damaged by the player."
	output PlayerOn(void) : "Fired when a player enters the tank."
	output PlayerOff(void) : "Fired when a player exits the tank."
	output PressedAttack(void) : "Fired when the driver presses +attack."
	output PressedAttack2(void) : "Fired when the driver presses +attack2."
]

//-----------------------------------------------------------------------------
// BMP-1 Infantry Fighting Vehicle (models/avx/bmp1.mdl)
//-----------------------------------------------------------------------------
@NPCClass base(BaseNPC) studio("models/avx/bmp1.mdl") = npc_bmp1 :
	"AI-controlled BMP-1 IFV (models/avx/bmp1.mdl) armed with a 73mm Grom HEAT cannon and guided ATGM launcher. Swaps seamlessly to prop_vehicle_bmp1 on +use."
[
	model(studio) : "World model" : "models/avx/bmp1.mdl"
	skin(choices) : "Skin" : 0 : "Select camo finish for models/avx/bmp1.mdl" =
	[
		0 : "BMP Base (Sand)"
		1 : "BMP Generic (Olive)"
	]
	VehicleScript(string) : "Vehicle Script" : "scripts/vehicles/bmp1.txt"

	Drivable(choices) : "Drivable by Player" : 1 =
	[
		0 : "No"
		1 : "Yes"
	]
	FriendlyToPlayer(choices) : "Friendly to Player" : 1 =
	[
		0 : "No"
		1 : "Yes"
	]
	StartFiringDisabled(choices) : "Start Firing Disabled" : 0 =
	[
		0 : "No"
		1 : "Yes"
	]
	FactionClass(choices) : "Faction Class" : 11 =
	[
		0 : "Auto (Friendly -> Player Ally, Hostile -> Combine)"
		2 : "Player Ally (CLASS_PLAYER_ALLY)"
		11 : "Combine (CLASS_COMBINE)"
		13 : "Conscript / Rebel (CLASS_CONSCRIPT)"
		18 : "Military (CLASS_MILITARY)"
	]

	spawnflags(Flags) =
	[
		65536 : "Disable 73mm Cannon" : 0
		131072 : "Disable ATGM" : 0
		262144 : "Not Drivable (+use disabled)" : 0
		524288 : "Friendly to Player" : 0
	]

	input EnableFiring(void) : "Allow the IFV AI to fire its weapons."
	input DisableFiring(void) : "Prevent the IFV AI from firing its weapons."
	input EnableDrivable(void) : "Allow players to enter the IFV with +use."
	input DisableDrivable(void) : "Prevent players from entering the IFV."
	input FireCannonAt(target_destination) : "Force the IFV to aim and fire its 73mm cannon at a named target."
	input EnterVehicle(void) : "Force the player into this IFV (swapping to prop_vehicle_bmp1)."

	output OnFiredCannon(void) : "Fired whenever the 73mm cannon shoots."
	output OnFiredMG(void) : "Fired whenever the ATGM launches."
	output OnPlayerEnter(void) : "Fired when a player enters the IFV."
]

@PointClass base(Targetname, Origin, Angles, Parentname) studio("models/avx/bmp1.mdl") = prop_vehicle_bmp1 :
	"Player-drivable BMP-1 IFV (models/avx/bmp1.mdl) armed with a 73mm Grom HEAT cannon (+attack) and guided ATGM (+attack2)."
[
	model(studio) : "World model" : "models/avx/bmp1.mdl"
	skin(choices) : "Skin" : 0 : "Select camo finish for models/avx/bmp1.mdl" =
	[
		0 : "BMP Base (Sand)"
		1 : "BMP Generic (Olive)"
	]
	vehiclescript(string) : "Vehicle Script" : "scripts/vehicles/bmp1.txt"

	VehicleLocked(choices) : "Start Locked" : 0 =
	[
		0 : "No"
		1 : "Yes"
	]
	Drivable(choices) : "Drivable" : 1 =
	[
		0 : "No"
		1 : "Yes"
	]
	SwapToNPCOnExit(choices) : "Swap Back to AI NPC on Exit" : 0 =
	[
		0 : "No (stay prop_vehicle_bmp1)"
		1 : "Yes (spawn npc_bmp1 on exit)"
	]
	FactionClass(choices) : "Faction Class (for NPC swap)" : 11 =
	[
		2 : "Player Ally (CLASS_PLAYER_ALLY)"
		11 : "Combine (CLASS_COMBINE)"
		13 : "Conscript / Rebel (CLASS_CONSCRIPT)"
		18 : "Military (CLASS_MILITARY)"
	]

	spawnflags(Flags) =
	[
		65536 : "Not Drivable" : 0
		131072 : "Swap to npc_bmp1 on Exit" : 0
	]

	input Lock(void) : "Prevent the player from entering or exiting."
	input Unlock(void) : "Allow the player to enter or exit."
	input TurnOn(void) : "Start the engine."
	input TurnOff(void) : "Shut down the engine."
	input EnableGun(bool) : "Enable or disable weapons."
	input EnterVehicle(void) : "Force the player into the IFV."
	input ExitVehicle(void) : "Force the player to exit."
	input Destroy(void) : "Detonate and destroy the IFV into burning wreckage."
	input FireCannonAt(target_destination) : "Aim and fire a 73mm HEAT shell at a named target."
	input SwapToNPC(void) : "Eject any driver and convert into npc_bmp1."

	output OnDeath(void) : "Fired when destroyed."
	output OnFiredCannon(void) : "Fired whenever the 73mm cannon shoots."
	output OnFiredMG(void) : "Fired whenever the ATGM launches."
	output OnDamaged(void) : "Fired when damaged by penetrating ordnance."
	output OnDamagedByPlayer(void) : "Fired when damaged by the player."
	output PlayerOn(void) : "Fired when a player enters."
	output PlayerOff(void) : "Fired when a player exits."
	output PressedAttack(void) : "Fired on +attack."
	output PressedAttack2(void) : "Fired on +attack2."
]

//-----------------------------------------------------------------------------
// BMP-2 Infantry Fighting Vehicle (models/avx/bmp2.mdl)
//-----------------------------------------------------------------------------
@NPCClass base(BaseNPC) studio("models/avx/bmp2.mdl") = npc_bmp2 :
	"AI-controlled BMP-2 IFV (models/avx/bmp2.mdl) armed with a rapid 30mm 2A42 autocannon and Konkurs ATGM launcher. Swaps seamlessly to prop_vehicle_bmp2 on +use."
[
	model(studio) : "World model" : "models/avx/bmp2.mdl"
	skin(choices) : "Skin" : 0 : "Select camo finish for models/avx/bmp2.mdl" =
	[
		0 : "BMP Base (Sand)"
		1 : "BMP Generic (Olive)"
	]
	VehicleScript(string) : "Vehicle Script" : "scripts/vehicles/bmp2.txt"

	Drivable(choices) : "Drivable by Player" : 1 =
	[
		0 : "No"
		1 : "Yes"
	]
	FriendlyToPlayer(choices) : "Friendly to Player" : 1 =
	[
		0 : "No"
		1 : "Yes"
	]
	StartFiringDisabled(choices) : "Start Firing Disabled" : 0 =
	[
		0 : "No"
		1 : "Yes"
	]
	FactionClass(choices) : "Faction Class" : 11 =
	[
		0 : "Auto (Friendly -> Player Ally, Hostile -> Combine)"
		2 : "Player Ally (CLASS_PLAYER_ALLY)"
		11 : "Combine (CLASS_COMBINE)"
		13 : "Conscript / Rebel (CLASS_CONSCRIPT)"
		18 : "Military (CLASS_MILITARY)"
	]

	spawnflags(Flags) =
	[
		65536 : "Disable 30mm Autocannon" : 0
		131072 : "Disable ATGM" : 0
		262144 : "Not Drivable (+use disabled)" : 0
		524288 : "Friendly to Player" : 0
	]

	input EnableFiring(void) : "Allow the IFV AI to fire its weapons."
	input DisableFiring(void) : "Prevent the IFV AI from firing its weapons."
	input EnableDrivable(void) : "Allow players to enter the IFV with +use."
	input DisableDrivable(void) : "Prevent players from entering the IFV."
	input FireCannonAt(target_destination) : "Force the IFV to aim and fire its 30mm autocannon at a named target."
	input EnterVehicle(void) : "Force the player into this IFV (swapping to prop_vehicle_bmp2)."

	output OnFiredCannon(void) : "Fired whenever the 30mm autocannon shoots."
	output OnFiredMG(void) : "Fired whenever the ATGM launches."
	output OnPlayerEnter(void) : "Fired when a player enters the IFV."
]

@PointClass base(Targetname, Origin, Angles, Parentname) studio("models/avx/bmp2.mdl") = prop_vehicle_bmp2 :
	"Player-drivable BMP-2 IFV (models/avx/bmp2.mdl) armed with a rapid 30mm 2A42 autocannon (+attack) and Konkurs ATGM (+attack2)."
[
	model(studio) : "World model" : "models/avx/bmp2.mdl"
	skin(choices) : "Skin" : 0 : "Select camo finish for models/avx/bmp2.mdl" =
	[
		0 : "BMP Base (Sand)"
		1 : "BMP Generic (Olive)"
	]
	vehiclescript(string) : "Vehicle Script" : "scripts/vehicles/bmp2.txt"

	VehicleLocked(choices) : "Start Locked" : 0 =
	[
		0 : "No"
		1 : "Yes"
	]
	Drivable(choices) : "Drivable" : 1 =
	[
		0 : "No"
		1 : "Yes"
	]
	SwapToNPCOnExit(choices) : "Swap Back to AI NPC on Exit" : 0 =
	[
		0 : "No (stay prop_vehicle_bmp2)"
		1 : "Yes (spawn npc_bmp2 on exit)"
	]
	FactionClass(choices) : "Faction Class (for NPC swap)" : 11 =
	[
		2 : "Player Ally (CLASS_PLAYER_ALLY)"
		11 : "Combine (CLASS_COMBINE)"
		13 : "Conscript / Rebel (CLASS_CONSCRIPT)"
		18 : "Military (CLASS_MILITARY)"
	]

	spawnflags(Flags) =
	[
		65536 : "Not Drivable" : 0
		131072 : "Swap to npc_bmp2 on Exit" : 0
	]

	input Lock(void) : "Prevent the player from entering or exiting."
	input Unlock(void) : "Allow the player to enter or exit."
	input TurnOn(void) : "Start the engine."
	input TurnOff(void) : "Shut down the engine."
	input EnableGun(bool) : "Enable or disable weapons."
	input EnterVehicle(void) : "Force the player into the IFV."
	input ExitVehicle(void) : "Force the player to exit."
	input Destroy(void) : "Detonate and destroy the IFV into burning wreckage."
	input FireCannonAt(target_destination) : "Aim and fire a 30mm shell at a named target."
	input SwapToNPC(void) : "Eject any driver and convert into npc_bmp2."

	output OnDeath(void) : "Fired when destroyed."
	output OnFiredCannon(void) : "Fired whenever the 30mm autocannon shoots."
	output OnFiredMG(void) : "Fired whenever the ATGM launches."
	output OnDamaged(void) : "Fired when damaged by penetrating ordnance."
	output OnDamagedByPlayer(void) : "Fired when damaged by the player."
	output PlayerOn(void) : "Fired when a player enters."
	output PlayerOff(void) : "Fired when a player exits."
	output PressedAttack(void) : "Fired on +attack."
	output PressedAttack2(void) : "Fired on +attack2."
]

//-----------------------------------------------------------------------------
// Armed HMMWV / Humvee Tactical 4x4 (models/avx/humvee.mdl)
//-----------------------------------------------------------------------------
@NPCClass base(BaseNPC) studio("models/avx/humvee.mdl") = npc_humvee :
	"AI-controlled Armed HMMWV / Humvee (models/avx/humvee.mdl) with 4x4 Ackermann steering, rotating .50 cal M2HB turret, and animated wheel props (avx/humvee_wheel.mdl). Swaps seamlessly to prop_vehicle_humvee on +use."
[
	model(studio) : "World model" : "models/avx/humvee.mdl"
	skin(integer) : "Skin" : 0
	VehicleScript(string) : "Vehicle Script" : "scripts/vehicles/humvee.txt"

	Drivable(choices) : "Drivable by Player" : 1 =
	[
		0 : "No"
		1 : "Yes"
	]
	FriendlyToPlayer(choices) : "Friendly to Player" : 1 =
	[
		0 : "No"
		1 : "Yes"
	]
	StartFiringDisabled(choices) : "Start Firing Disabled" : 0 =
	[
		0 : "No"
		1 : "Yes"
	]
	FactionClass(choices) : "Faction Class" : 11 =
	[
		0 : "Auto (Friendly -> Player Ally, Hostile -> Combine)"
		2 : "Player Ally (CLASS_PLAYER_ALLY)"
		11 : "Combine (CLASS_COMBINE)"
		13 : "Conscript / Rebel (CLASS_CONSCRIPT)"
		18 : "Military (CLASS_MILITARY)"
	]

	spawnflags(Flags) =
	[
		65536 : "Disable .50 Cal Turret" : 0
		131072 : "Disable Secondary Fire" : 0
		262144 : "Not Drivable (+use disabled)" : 0
		524288 : "Friendly to Player" : 0
	]

	input EnableFiring(void) : "Allow the Humvee AI to fire."
	input DisableFiring(void) : "Prevent the Humvee AI from firing."
	input EnableDrivable(void) : "Allow players to enter with +use."
	input DisableDrivable(void) : "Prevent players from entering."
	input FireCannonAt(target_destination) : "Force the turret to engage a named target."
	input EnterVehicle(void) : "Force the player into this Humvee (swapping to prop_vehicle_humvee)."

	output OnFiredCannon(void) : "Fired when the .50 cal turret fires."
	output OnFiredMG(void) : "Fired when firing."
	output OnPlayerEnter(void) : "Fired when a player enters."
]

@PointClass base(Targetname, Origin, Angles, Parentname) studio("models/avx/humvee.mdl") = prop_vehicle_humvee :
	"Player-drivable Armed HMMWV / Humvee (models/avx/humvee.mdl) with 4x4 Ackermann steering, .50 cal M2HB turret (+attack), and animated wheel props."
[
	model(studio) : "World model" : "models/avx/humvee.mdl"
	skin(integer) : "Skin" : 0
	vehiclescript(string) : "Vehicle Script" : "scripts/vehicles/humvee.txt"

	VehicleLocked(choices) : "Start Locked" : 0 =
	[
		0 : "No"
		1 : "Yes"
	]
	Drivable(choices) : "Drivable" : 1 =
	[
		0 : "No"
		1 : "Yes"
	]
	SwapToNPCOnExit(choices) : "Swap Back to AI NPC on Exit" : 0 =
	[
		0 : "No (stay prop_vehicle_humvee)"
		1 : "Yes (spawn npc_humvee on exit)"
	]
	FactionClass(choices) : "Faction Class (for NPC swap)" : 11 =
	[
		2 : "Player Ally (CLASS_PLAYER_ALLY)"
		11 : "Combine (CLASS_COMBINE)"
		13 : "Conscript / Rebel (CLASS_CONSCRIPT)"
		18 : "Military (CLASS_MILITARY)"
	]

	spawnflags(Flags) =
	[
		65536 : "Not Drivable" : 0
		131072 : "Swap to npc_humvee on Exit" : 0
	]

	input Lock(void) : "Prevent the player from entering or exiting."
	input Unlock(void) : "Allow the player to enter or exit."
	input TurnOn(void) : "Start the V8 engine."
	input TurnOff(void) : "Shut down the V8 engine."
	input EnableGun(bool) : "Enable or disable the .50 cal turret."
	input EnterVehicle(void) : "Force the player into the Humvee."
	input ExitVehicle(void) : "Force the player to exit."
	input Destroy(void) : "Detonate and destroy the Humvee into humvee_crashed wreckage."
	input FireCannonAt(target_destination) : "Aim and fire the .50 cal turret at a named target."
	input SwapToNPC(void) : "Eject any driver and convert into npc_humvee."

	output OnDeath(void) : "Fired when destroyed."
	output OnFiredCannon(void) : "Fired when the .50 cal fires."
	output OnFiredMG(void) : "Fired when firing."
	output OnDamaged(void) : "Fired when damaged."
	output OnDamagedByPlayer(void) : "Fired when damaged by the player."
	output PlayerOn(void) : "Fired when a player enters."
	output PlayerOff(void) : "Fired when a player exits."
	output PressedAttack(void) : "Fired on +attack."
	output PressedAttack2(void) : "Fired on +attack2."
]

//=============================================================================
// Insurgency Weapons (weapon_ins_*)
//=============================================================================

@PointClass base(Weapon) studio("models/ins/weapons/w_pist_1911.mdl") = weapon_ins_1911 : "MEU SOC 1911 (.45 ACP Pistol)" []
@PointClass base(Weapon) studio("models/ins/weapons/w_pist_m9.mdl") = weapon_ins_m9 : "M9 Pistol (9mm)" []
@PointClass base(Weapon) studio("models/ins/weapons/w_pist_makarov.mdl") = weapon_ins_makarov : "Makarov PM (9mm Pistol)" []

@PointClass base(Weapon) studio("models/ins/weapons/w_rif_ak47.mdl") = weapon_ins_ak47 : "AK-47 Assault Rifle" []
@PointClass base(Weapon) studio("models/ins/weapons/w_rif_aks74u.mdl") = weapon_ins_aks74u : "AKS-74U Carbine" []
@PointClass base(Weapon) studio("models/ins/weapons/w_rif_fnfal.mdl") = weapon_ins_fnfal : "L1A1 / FN FAL Battle Rifle" []
@PointClass base(Weapon) studio("models/ins/weapons/w_rif_m16a4.mdl") = weapon_ins_m16a4 : "M16A4 Assault Rifle" []
@PointClass base(Weapon) studio("models/ins/weapons/w_rif_m16m203.mdl") = weapon_ins_m16m203 : "M16A4 with M203 Grenade Launcher" []
@PointClass base(Weapon) studio("models/ins/weapons/w_rif_m4.mdl") = weapon_ins_m4 : "M4A1 Aimpoint Carbine" []
@PointClass base(Weapon) studio("models/ins/weapons/w_rif_m4med.mdl") = weapon_ins_m4med : "M4A1 Vertical Grip Carbine" []
@PointClass base(Weapon) studio("models/ins/weapons/w_rif_sks.mdl") = weapon_ins_sks : "SKS Semi-Automatic Carbine" []

@PointClass base(Weapon) studio("models/ins/weapons/w_mach_m249.mdl") = weapon_ins_m249 : "M249 SAW Light Machine Gun" []
@PointClass base(Weapon) studio("models/ins/weapons/w_mach_rpk47.mdl") = weapon_ins_rpk : "RPK-74 Light Machine Gun" []

@PointClass base(Weapon) studio("models/ins/weapons/w_shot_m1014.mdl") = weapon_ins_m1014 : "M1014 Semi-Automatic Shotgun" []
@PointClass base(Weapon) studio("models/ins/weapons/w_shot_toz.mdl") = weapon_ins_toz : "TOZ-194 Pump Shotgun" []

@PointClass base(Weapon) studio("models/ins/weapons/w_sr_l42a1.mdl") = weapon_ins_l42a1 : "Enfield L42A1 Sniper Rifle" []
@PointClass base(Weapon) studio("models/ins/weapons/w_sr_m14.mdl") = weapon_ins_m14 : "M14 Designated Marksman Rifle" []
@PointClass base(Weapon) studio("models/ins/weapons/w_snip_svd.mdl") = weapon_ins_svd : "Al-Kadeshiah (SVD) Sniper Rifle" []

@PointClass base(Weapon) studio("models/ins/weapons/w_at_rpg7.mdl") = weapon_ins_rpg7 : "RPG-7 Rocket Launcher" []

@PointClass base(Weapon) studio("models/ins/weapons/w_gren_m18.mdl") = weapon_ins_m18 : "M18 Smoke Grenade" []
@PointClass base(Weapon) studio("models/ins/weapons/w_gren_m67.mdl") = weapon_ins_m67 : "M67 Frag Grenade" []
@PointClass base(Weapon) studio("models/ins/weapons/w_gren_rgd5.mdl") = weapon_ins_rgd5 : "RGD-5 Frag Grenade" []

#endif // SECTION 12 HAMMER FGD
