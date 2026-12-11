//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Client-side Insurgency Weapon Base, Shared Viewmodel Offsets (.txt),
//          Live In-Game Viewmodel Positioning Editor, 2D Scope HUD, and Client
//          Weapon Stubs for all 22 weapon_ins_* entities.
//
//=============================================================================//

#include "cbase.h"
#include "c_insurgency_weapons.h"
#include "c_weapon__stubs.h"
#include "hud_macros.h"
#include "iclientmode.h"
#include "hud.h"
#include <Color.h>
#include "mathlib/vmatrix.h"
#include "filesystem.h"
#include "KeyValues.h"

// memdbgon must be the last include file in a .cpp file!
#include "tier0/memdbgon.h"

//=============================================================================
// SHARED VIEWMODEL OFFSETS (.TXT) & LIVE EDITOR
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

//=============================================================================
// CLIENT WEAPON CLASSES
//=============================================================================

C_WeaponINSBase::C_WeaponINSBase()
    : m_bIronSights( false )
    , m_flBobSway( 1.0f )
    , m_flMouseSensitivity( 1.0f )
    , m_nScopeAlpha( 0 )
    , m_iScopeType( INS_SCOPE_NONE )
    , m_flIronBlend( 0.0f )
{
}

void C_WeaponINSBase::OverrideMouseInput( float *x, float *y )
{
    if ( m_flMouseSensitivity < 0.999f )
    {
        if ( x ) *x *= m_flMouseSensitivity;
        if ( y ) *y *= m_flMouseSensitivity;
    }
}

bool C_WeaponINSBase::ShouldDrawCrosshair( void )
{
    if ( m_bIronSights || m_nScopeAlpha > 0 )
        return false;
    return BaseClass::ShouldDrawCrosshair();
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

IMPLEMENT_CLIENTCLASS_DT( C_WeaponINSShotgunBase, DT_WeaponINSShotgunBase, CWeaponINSShotgunBase )
END_RECV_TABLE()

IMPLEMENT_CLIENTCLASS_DT( C_WeaponINSGrenadeBase, DT_WeaponINSGrenadeBase, CWeaponINSGrenadeBase )
END_RECV_TABLE()

//=============================================================================
// 2D SCOPE & LIVE VIEWMODEL EDITOR HUD ELEMENT
//=============================================================================

DECLARE_HUDELEMENT( CHudINSScope );

CHudINSScope::CHudINSScope( const char *pElementName )
    : CHudElement( pElementName ), BaseClass( NULL, "HudINSScope" )
{
    SetParent( g_pClientMode->GetViewport() );
    SetHiddenBits( HIDEHUD_PLAYERDEAD );
    m_nTexL42A1 = m_nTexM14 = m_nTexSVD = m_nTexBlack = 0;
    m_hEditFont = vgui::INVALID_FONT;
}

void CHudINSScope::Init( void )
{
}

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

//=============================================================================
// CLIENT WEAPON STUBS (22 weapon_ins_* ENTITIES)
//=============================================================================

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
