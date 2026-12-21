//========= Dev Overlay (F1-F12), Hot-Reload, Fixed-Timestep & OpenAL/HRTF ===//
// Zero-external-dependency immediate-mode VGUI overlay & frame-time profiler,
// in-place VMT/script/config hot-reload, fixed-timestep simulation pacing,
// and dynamic OpenAL Soft / HRTF spatial audio hooks.
//=============================================================================//
#ifndef CLIENT_DEV_OVERLAY_H
#define CLIENT_DEV_OVERLAY_H
#pragma once

#include "tier0/platform.h"
#include "tier1/convar.h"
#include "tier1/strtools.h"
#include "inputsystem/iinputsystem.h"
#include "inputsystem/ButtonCode.h"
#include "materialsystem/imaterialsystem.h"
#include "materialsystem/itexture.h"
#include "SoundEmitterSystem/isoundemittersystembase.h"
#include "VGuiMatSurface/IMatSystemSurface.h"
#include "vgui/IScheme.h"
#include "vgui/ISurface.h"
#include "vgui_controls/Panel.h"
#include "cdll_int.h"
#include "view_shared.h"
#include "iviewrender.h"

#ifdef _WIN32
#include "winlite.h"
#ifdef CreateEvent
#undef CreateEvent
#endif
#ifdef PostMessage
#undef PostMessage
#endif
#ifdef SendMessage
#undef SendMessage
#endif
#ifdef GetMessage
#undef GetMessage
#endif
#ifdef PlaySound
#undef PlaySound
#endif
#ifdef GetObject
#undef GetObject
#endif
#endif

namespace ClientDev
{

//-----------------------------------------------------------------------------
// ConVars (defined in cdll_client_int.cpp TU via this single-include header)
//-----------------------------------------------------------------------------
static ConVar dev_overlay_hotkeys( "dev_overlay_hotkeys", "1", FCVAR_ARCHIVE, "Enable F1-F12 dev overlay/profiler/hot-reload hotkeys." );
static ConVar cl_fixed_timestep( "cl_fixed_timestep", "1", FCVAR_ARCHIVE, "Enable fixed-timestep client simulation pacing & hitch spike clamping." );
static ConVar cl_fixed_timestep_hz( "cl_fixed_timestep_hz", "60", FCVAR_ARCHIVE, "Target fixed-timestep rate in Hz (30-240).", true, 30.0f, true, 240.0f );
static ConVar cl_fixed_timestep_max_dt( "cl_fixed_timestep_max_dt", "0.05", FCVAR_ARCHIVE, "Max clamped delta-time per frame in seconds (prevents physics spikes).", true, 0.01f, true, 0.25f );
static ConVar snd_hrtf_enable( "snd_hrtf_enable", "1", FCVAR_ARCHIVE, "Enable OpenAL/HRTF spatial audio hook." );
static ConVar snd_hrtf_crossfeed( "snd_hrtf_crossfeed", "0.35", FCVAR_ARCHIVE, "Spatial audio binaural crossfeed amount (0.0-1.0).", true, 0.0f, true, 1.0f );

//-----------------------------------------------------------------------------
// Frame-time profiler state (120-frame ring buffer, zero heap allocations)
//-----------------------------------------------------------------------------
static const int kProfSamples = 120;

struct ProfilerState_t
{
	float frameMs[kProfSamples];
	int writeIdx;
	int sampleCount;
	double lastFrameStartSec;
	double hudStartSec;
	double viewStartSec;
	double netStartSec;
	float lastHudMs;
	float lastViewMs;
	float lastNetMs;
	float lastTotalMs;
	float avgMs;
	float minMs;
	float maxMs;
	float p99Ms;
};

static ProfilerState_t s_Prof = {};

//-----------------------------------------------------------------------------
// Fixed-timestep simulation pacing state
//-----------------------------------------------------------------------------
struct SimPacingState_t
{
	double accumulatorSec;
	float fixedDtSec;
	float alpha;
	int lastSubsteps;
	int clampedSpikes;
	float lastRawDtMs;
	float lastClampedDtMs;
};

static SimPacingState_t s_Sim = { 0.0, 1.0f / 60.0f, 0.0f, 0, 0, 0.0f, 0.0f };

//-----------------------------------------------------------------------------
// OpenAL / HRTF spatial audio hook state (dynamically probed, zero hard dep)
//-----------------------------------------------------------------------------
struct SpatialAudioState_t
{
	bool bInitialized;
	bool bUsingOpenAL;
	bool bHrtfSupported;
	char szBackend[64];
	char szDeviceName[128];
	Vector lastListenerPos;
	QAngle lastListenerAng;
#ifdef _WIN32
	HMODULE hOalDll;
	void *pDevice;
	void *pContext;
	typedef void *(__cdecl *PFN_alcOpenDevice)( const char * );
	typedef void *(__cdecl *PFN_alcCreateContext)( void *, const int * );
	typedef char (__cdecl *PFN_alcMakeContextCurrent)( void * );
	typedef void (__cdecl *PFN_alcDestroyContext)( void * );
	typedef char (__cdecl *PFN_alcCloseDevice)( void * );
	typedef const char *(__cdecl *PFN_alcGetString)( void *, int );
	typedef char (__cdecl *PFN_alcIsExtensionPresent)( void *, const char * );
	typedef void (__cdecl *PFN_alListener3f)( int, float, float, float );
	typedef void (__cdecl *PFN_alListenerfv)( int, const float * );
	PFN_alcDestroyContext pfnDestroyContext;
	PFN_alcCloseDevice pfnCloseDevice;
	PFN_alListener3f pfnListener3f;
	PFN_alListenerfv pfnListenerfv;
#endif
};

static SpatialAudioState_t s_Audio = {};

//-----------------------------------------------------------------------------
// Overlay & Toast state
//-----------------------------------------------------------------------------
struct OverlayState_t
{
	bool bShowHelp;      // F1
	bool bShowProfiler;  // F2
	bool bShowInspector; // F3
	bool bShowToggles;   // F4
	bool prevKeyDown[12];
	char szToast[256];
	double toastExpireSec;
};

static OverlayState_t s_Overlay = {};

inline void ShowToast( const char *pszMsg, double durationSec = 3.0 )
{
	V_strncpy( s_Overlay.szToast, pszMsg ? pszMsg : "", sizeof( s_Overlay.szToast ) );
	s_Overlay.toastExpireSec = Plat_FloatTime() + durationSec;
}

//-----------------------------------------------------------------------------
// Profiler hooks (ultra-cheap Plat_FloatTime timestamps)
//-----------------------------------------------------------------------------
inline void Prof_BeginFrame()
{
	double now = Plat_FloatTime();
	if ( s_Prof.lastFrameStartSec > 0.0 )
	{
		float dtMs = (float)( ( now - s_Prof.lastFrameStartSec ) * 1000.0 );
		if ( dtMs < 0.0f ) dtMs = 0.0f;
		if ( dtMs > 500.0f ) dtMs = 500.0f;

		s_Prof.lastTotalMs = dtMs;
		s_Prof.frameMs[s_Prof.writeIdx] = dtMs;
		s_Prof.writeIdx = ( s_Prof.writeIdx + 1 ) % kProfSamples;
		if ( s_Prof.sampleCount < kProfSamples )
			++s_Prof.sampleCount;

		// Compute rolling stats only when overlay is visible (zero cost otherwise)
		if ( s_Overlay.bShowProfiler || s_Overlay.bShowHelp )
		{
			float sum = 0.0f, mn = 9999.0f, mx = 0.0f;
			for ( int i = 0; i < s_Prof.sampleCount; ++i )
			{
				float v = s_Prof.frameMs[i];
				sum += v;
				if ( v < mn ) mn = v;
				if ( v > mx ) mx = v;
			}
			s_Prof.avgMs = ( s_Prof.sampleCount > 0 ) ? ( sum / s_Prof.sampleCount ) : 0.0f;
			s_Prof.minMs = ( s_Prof.sampleCount > 0 ) ? mn : 0.0f;
			s_Prof.maxMs = mx;
			s_Prof.p99Ms = mx; // upper bound without sorting overhead
		}
	}
	s_Prof.lastFrameStartSec = now;
}

inline void Prof_BeginHud()  { s_Prof.hudStartSec = Plat_FloatTime(); }
inline void Prof_EndHud()    { s_Prof.lastHudMs   = (float)( ( Plat_FloatTime() - s_Prof.hudStartSec ) * 1000.0 ); }
inline void Prof_BeginView() { s_Prof.viewStartSec = Plat_FloatTime(); }
inline void Prof_EndView()   { s_Prof.lastViewMs   = (float)( ( Plat_FloatTime() - s_Prof.viewStartSec ) * 1000.0 ); }
inline void Prof_BeginNet()  { s_Prof.netStartSec = Plat_FloatTime(); }
inline void Prof_EndNet()    { s_Prof.lastNetMs   = (float)( ( Plat_FloatTime() - s_Prof.netStartSec ) * 1000.0 ); }

//-----------------------------------------------------------------------------
// Fixed-Timestep Simulation Pacing
//-----------------------------------------------------------------------------
inline void SimPacing_Step( CGlobalVarsBase *pGlobals )
{
	if ( !pGlobals )
		return;

	float rawDt = pGlobals->frametime;
	s_Sim.lastRawDtMs = rawDt * 1000.0f;

	if ( !cl_fixed_timestep.GetBool() )
	{
		s_Sim.lastClampedDtMs = s_Sim.lastRawDtMs;
		s_Sim.lastSubsteps = 1;
		s_Sim.alpha = 1.0f;
		return;
	}

	float maxDt = cl_fixed_timestep_max_dt.GetFloat();
	float hz = cl_fixed_timestep_hz.GetFloat();
	if ( hz < 30.0f ) hz = 30.0f;
	if ( hz > 240.0f ) hz = 240.0f;
	s_Sim.fixedDtSec = 1.0f / hz;

	float clampedDt = rawDt;
	if ( clampedDt > maxDt )
	{
		clampedDt = maxDt;
		pGlobals->frametime = clampedDt;
		++s_Sim.clampedSpikes;
	}
	else if ( clampedDt < 0.0f )
	{
		clampedDt = 0.0f;
	}
	s_Sim.lastClampedDtMs = clampedDt * 1000.0f;

	s_Sim.accumulatorSec += (double)clampedDt;
	int substeps = 0;
	while ( s_Sim.accumulatorSec >= (double)s_Sim.fixedDtSec && substeps < 8 )
	{
		s_Sim.accumulatorSec -= (double)s_Sim.fixedDtSec;
		++substeps;
	}
	if ( substeps >= 8 )
	{
		s_Sim.accumulatorSec = 0.0;
	}
	s_Sim.lastSubsteps = substeps;
	s_Sim.alpha = (float)( s_Sim.accumulatorSec / (double)s_Sim.fixedDtSec );
}

//-----------------------------------------------------------------------------
// OpenAL / HRTF Spatial Audio Hooks
//-----------------------------------------------------------------------------
inline void SpatialAudio_ApplySourceFallback( bool bEnable )
{
	if ( !cvar )
		return;
	if ( ConVar *pEnhance = cvar->FindVar( "dsp_enhance_stereo" ) )
		pEnhance->SetValue( bEnable ? 1 : 0 );
	if ( ConVar *pRR = cvar->FindVar( "snd_spatialize_roundrobin" ) )
		pRR->SetValue( 0 );
	if ( ConVar *pMix = cvar->FindVar( "snd_mixahead" ) )
	{
		if ( bEnable && pMix->GetFloat() > 0.06f )
			pMix->SetValue( 0.05f );
	}
}

inline void SpatialAudio_Init()
{
	if ( s_Audio.bInitialized )
		return;
	s_Audio.bInitialized = true;
	V_strncpy( s_Audio.szBackend, "source_spatial_hrtf", sizeof( s_Audio.szBackend ) );
	V_strncpy( s_Audio.szDeviceName, "Source Native Spatial", sizeof( s_Audio.szDeviceName ) );

#ifdef _WIN32
	s_Audio.hOalDll = LoadLibraryA( "soft_oal.dll" );
	if ( !s_Audio.hOalDll )
		s_Audio.hOalDll = LoadLibraryA( "OpenAL32.dll" );

	if ( s_Audio.hOalDll )
	{
		auto pfnOpen = (SpatialAudioState_t::PFN_alcOpenDevice)GetProcAddress( s_Audio.hOalDll, "alcOpenDevice" );
		auto pfnCreate = (SpatialAudioState_t::PFN_alcCreateContext)GetProcAddress( s_Audio.hOalDll, "alcCreateContext" );
		auto pfnMakeCur = (SpatialAudioState_t::PFN_alcMakeContextCurrent)GetProcAddress( s_Audio.hOalDll, "alcMakeContextCurrent" );
		auto pfnGetStr = (SpatialAudioState_t::PFN_alcGetString)GetProcAddress( s_Audio.hOalDll, "alcGetString" );
		auto pfnExt = (SpatialAudioState_t::PFN_alcIsExtensionPresent)GetProcAddress( s_Audio.hOalDll, "alcIsExtensionPresent" );
		s_Audio.pfnDestroyContext = (SpatialAudioState_t::PFN_alcDestroyContext)GetProcAddress( s_Audio.hOalDll, "alcDestroyContext" );
		s_Audio.pfnCloseDevice = (SpatialAudioState_t::PFN_alcCloseDevice)GetProcAddress( s_Audio.hOalDll, "alcCloseDevice" );
		s_Audio.pfnListener3f = (SpatialAudioState_t::PFN_alListener3f)GetProcAddress( s_Audio.hOalDll, "alListener3f" );
		s_Audio.pfnListenerfv = (SpatialAudioState_t::PFN_alListenerfv)GetProcAddress( s_Audio.hOalDll, "alListenerfv" );

		if ( pfnOpen && pfnCreate && pfnMakeCur )
		{
			s_Audio.pDevice = pfnOpen( NULL );
			if ( s_Audio.pDevice )
			{
				// ALC_HRTF_SOFT = 0x1992, ALC_TRUE = 1
				const int attribs[] = { 0x1992, snd_hrtf_enable.GetBool() ? 1 : 0, 0 };
				s_Audio.bHrtfSupported = ( pfnExt && pfnExt( s_Audio.pDevice, "ALC_SOFT_HRTF" ) != 0 );
				s_Audio.pContext = pfnCreate( s_Audio.pDevice, s_Audio.bHrtfSupported ? attribs : NULL );
				if ( s_Audio.pContext && pfnMakeCur( s_Audio.pContext ) )
				{
					s_Audio.bUsingOpenAL = true;
					V_strncpy( s_Audio.szBackend, s_Audio.bHrtfSupported ? "openal_soft_hrtf" : "openal_3d", sizeof( s_Audio.szBackend ) );
					if ( pfnGetStr )
					{
						const char *pszDev = pfnGetStr( s_Audio.pDevice, 0x1005 /* ALC_DEVICE_SPECIFIER */ );
						if ( pszDev && pszDev[0] )
							V_strncpy( s_Audio.szDeviceName, pszDev, sizeof( s_Audio.szDeviceName ) );
					}
				}
			}
		}
	}
#endif

	SpatialAudio_ApplySourceFallback( snd_hrtf_enable.GetBool() );
	Msg( "[SpatialAudio] Backend=%s Device='%s' HRTF=%s\n",
		s_Audio.szBackend, s_Audio.szDeviceName, snd_hrtf_enable.GetBool() ? "ON" : "OFF" );
}

inline void SpatialAudio_UpdateListener( const Vector &origin, const QAngle &angles )
{
	s_Audio.lastListenerPos = origin;
	s_Audio.lastListenerAng = angles;
#ifdef _WIN32
	if ( s_Audio.bUsingOpenAL && snd_hrtf_enable.GetBool() && s_Audio.pfnListener3f && s_Audio.pfnListenerfv )
	{
		// Convert Source inches (Z-up) to meters (OpenAL right-handed)
		const float kInchToMeter = 0.0254f;
		s_Audio.pfnListener3f( 0x1004 /* AL_POSITION */, origin.x * kInchToMeter, origin.z * kInchToMeter, -origin.y * kInchToMeter );
		Vector fwd, right, up;
		AngleVectors( angles, &fwd, &right, &up );
		float orient[6] = { fwd.x, fwd.z, -fwd.y, up.x, up.z, -up.y };
		s_Audio.pfnListenerfv( 0x100F /* AL_ORIENTATION */, orient );
	}
#endif
}

inline void SpatialAudio_Shutdown()
{
#ifdef _WIN32
	if ( s_Audio.pContext && s_Audio.pfnDestroyContext )
	{
		s_Audio.pfnDestroyContext( s_Audio.pContext );
		s_Audio.pContext = NULL;
	}
	if ( s_Audio.pDevice && s_Audio.pfnCloseDevice )
	{
		s_Audio.pfnCloseDevice( s_Audio.pDevice );
		s_Audio.pDevice = NULL;
	}
	if ( s_Audio.hOalDll )
	{
		FreeLibrary( s_Audio.hOalDll );
		s_Audio.hOalDll = NULL;
	}
#endif
	s_Audio.bUsingOpenAL = false;
	s_Audio.bInitialized = false;
}

//-----------------------------------------------------------------------------
// Asset Hot-Reload (VMTs / Scripts / Configs without map restart)
//-----------------------------------------------------------------------------
inline void HotReload_Materials( const char *pszSubstr = NULL )
{
	double t0 = Plat_FloatTime();
	if ( materials )
	{
		materials->ReloadMaterials( ( pszSubstr && pszSubstr[0] ) ? pszSubstr : NULL );
		materials->CacheUsedMaterials();
	}
	double ms = ( Plat_FloatTime() - t0 ) * 1000.0;
	char szMsg[192];
	V_snprintf( szMsg, sizeof( szMsg ), "[HotReload] VMTs/Materials reloaded (%s) in %.1f ms",
		( pszSubstr && pszSubstr[0] ) ? pszSubstr : "ALL", ms );
	Msg( "%s\n", szMsg );
	ShowToast( szMsg );
}

inline void HotReload_Scripts()
{
	double t0 = Plat_FloatTime();
	if ( vgui::scheme() )
	{
		vgui::scheme()->ReloadSchemes();
	}
	if ( engine )
	{
		engine->ClientCmd_Unrestricted( "soundemitter_flush; hud_reloadscheme\n" );
	}
	double ms = ( Plat_FloatTime() - t0 ) * 1000.0;
	char szMsg[192];
	V_snprintf( szMsg, sizeof( szMsg ), "[HotReload] Scripts/Soundscripts/HUD scheme reloaded in %.1f ms", ms );
	Msg( "%s\n", szMsg );
	ShowToast( szMsg );
}

inline void HotReload_Configs( const char *pszCfg = NULL )
{
	double t0 = Plat_FloatTime();
	const char *pszTarget = ( pszCfg && pszCfg[0] ) ? pszCfg : "autoexec.cfg";
	if ( engine )
	{
		char szCmd[192];
		V_snprintf( szCmd, sizeof( szCmd ), "exec %s\n", pszTarget );
		engine->ClientCmd_Unrestricted( szCmd );
	}
	double ms = ( Plat_FloatTime() - t0 ) * 1000.0;
	char szMsg[192];
	V_snprintf( szMsg, sizeof( szMsg ), "[HotReload] Config '%s' executed in %.1f ms", pszTarget, ms );
	Msg( "%s\n", szMsg );
	ShowToast( szMsg );
}

inline void HotReload_All()
{
	double t0 = Plat_FloatTime();
	if ( materials )
	{
		materials->ReloadMaterials( NULL );
		materials->CacheUsedMaterials();
	}
	if ( vgui::scheme() )
		vgui::scheme()->ReloadSchemes();
	if ( engine )
		engine->ClientCmd_Unrestricted( "soundemitter_flush; hud_reloadscheme; exec autoexec.cfg\n" );
	double ms = ( Plat_FloatTime() - t0 ) * 1000.0;
	char szMsg[192];
	V_snprintf( szMsg, sizeof( szMsg ), "[HotReload] ALL (VMTs + Scripts + Configs) reloaded in %.1f ms", ms );
	Msg( "%s\n", szMsg );
	ShowToast( szMsg );
}

//-----------------------------------------------------------------------------
// F1-F12 Hotkey Polling
//-----------------------------------------------------------------------------
inline void PollHotkeys()
{
	if ( !dev_overlay_hotkeys.GetBool() || !g_pInputSystem )
		return;

	static const ButtonCode_t s_FKeys[12] = {
		KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6,
		KEY_F7, KEY_F8, KEY_F9, KEY_F10, KEY_F11, KEY_F12
	};

	for ( int i = 0; i < 12; ++i )
	{
		bool bDown = g_pInputSystem->IsButtonDown( s_FKeys[i] );
		bool bPressed = bDown && !s_Overlay.prevKeyDown[i];
		s_Overlay.prevKeyDown[i] = bDown;
		if ( !bPressed )
			continue;

		switch ( i )
		{
		case 0: // F1
			s_Overlay.bShowHelp = !s_Overlay.bShowHelp;
			break;
		case 1: // F2
			s_Overlay.bShowProfiler = !s_Overlay.bShowProfiler;
			break;
		case 2: // F3
			s_Overlay.bShowInspector = !s_Overlay.bShowInspector;
			break;
		case 3: // F4
			s_Overlay.bShowToggles = !s_Overlay.bShowToggles;
			break;
		case 4: // F5
			HotReload_Materials();
			break;
		case 5: // F6
			HotReload_Scripts();
			break;
		case 6: // F7
			HotReload_Configs();
			break;
		case 7: // F8
			HotReload_All();
			break;
		case 8: // F9
			cl_fixed_timestep.SetValue( cl_fixed_timestep.GetBool() ? 0 : 1 );
			ShowToast( cl_fixed_timestep.GetBool() ? "[SimPacing] Fixed-Timestep ON" : "[SimPacing] Fixed-Timestep OFF" );
			break;
		case 9: // F10
			snd_hrtf_enable.SetValue( snd_hrtf_enable.GetBool() ? 0 : 1 );
			SpatialAudio_ApplySourceFallback( snd_hrtf_enable.GetBool() );
			ShowToast( snd_hrtf_enable.GetBool() ? "[SpatialAudio] HRTF ON" : "[SpatialAudio] HRTF OFF" );
			break;
		case 10: // F11
			if ( cvar )
			{
				if ( ConVar *pWF = cvar->FindVar( "mat_wireframe" ) )
				{
					int next = pWF->GetInt() ? 0 : 1;
					pWF->SetValue( next );
					ShowToast( next ? "[Toggle] Wireframe ON" : "[Toggle] Wireframe OFF" );
				}
			}
			break;
		case 11: // F12
			Msg( "[HealthSnapshot] avg=%.2fms min=%.2fms max=%.2fms hud=%.2fms view=%.2fms net=%.2fms sim_spikes=%d audio=%s\n",
				s_Prof.avgMs, s_Prof.minMs, s_Prof.maxMs, s_Prof.lastHudMs, s_Prof.lastViewMs, s_Prof.lastNetMs,
				s_Sim.clampedSpikes, s_Audio.szBackend );
			ShowToast( "[HealthSnapshot] Logged profiler & RT status to console" );
			break;
		}
	}
}

//-----------------------------------------------------------------------------
// Immediate-Mode VGUI Overlay Panel
//-----------------------------------------------------------------------------
class CDevOverlayPanel : public vgui::Panel
{
	DECLARE_CLASS_SIMPLE( CDevOverlayPanel, vgui::Panel );
public:
	CDevOverlayPanel( vgui::VPANEL parent ) : BaseClass( NULL, "DevOverlayPanel" ), m_hFont( 0 )
	{
		SetParent( parent );
		SetVisible( true );
		SetCursor( NULL );
		SetPaintBackgroundEnabled( false );
		SetKeyBoardInputEnabled( false );
		SetMouseInputEnabled( false );
		int w = 1280, h = 720;
		if ( engine ) engine->GetScreenSize( w, h );
		SetBounds( 0, 0, w, h );
	}

	virtual void ApplySchemeSettings( vgui::IScheme *pScheme )
	{
		BaseClass::ApplySchemeSettings( pScheme );
		m_hFont = pScheme->GetFont( "DefaultFixedOutline" );
		if ( !m_hFont )
			m_hFont = pScheme->GetFont( "Default" );
	}

	void DrawBox( int x, int y, int w, int h, int r, int g, int b, int a )
	{
		g_pMatSystemSurface->DrawSetColor( r, g, b, a );
		g_pMatSystemSurface->DrawFilledRect( x, y, x + w, y + h );
		g_pMatSystemSurface->DrawSetColor( 90, 140, 210, 200 );
		g_pMatSystemSurface->DrawOutlinedRect( x, y, x + w, y + h );
	}

	virtual void Paint()
	{
		if ( !g_pMatSystemSurface || !m_hFont )
			return;

		bool bToast = ( s_Overlay.szToast[0] && Plat_FloatTime() < s_Overlay.toastExpireSec );
		if ( !s_Overlay.bShowHelp && !s_Overlay.bShowProfiler && !s_Overlay.bShowInspector && !s_Overlay.bShowToggles && !bToast )
			return;

		int sw = 1280, sh = 720;
		if ( engine ) engine->GetScreenSize( sw, sh );
		SetBounds( 0, 0, sw, sh );

		const int lh = 16;
		int curY = 12;

		// Toast banner
		if ( bToast )
		{
			DrawBox( 12, curY, 540, 24, 20, 35, 25, 220 );
			g_pMatSystemSurface->DrawColoredText( m_hFont, 20, curY + 4, 120, 255, 160, 255, "%s", s_Overlay.szToast );
			curY += 30;
		}

		// F1: Help / Keybind bar
		if ( s_Overlay.bShowHelp )
		{
			DrawBox( 12, curY, 640, 56, 15, 18, 24, 215 );
			g_pMatSystemSurface->DrawColoredText( m_hFont, 20, curY + 4, 130, 210, 255, 255,
				"EZ2/HL2 x64 Dev Overlay  [F1:Help  F2:Profiler  F3:ConVar/RT  F4:Toggles]" );
			g_pMatSystemSurface->DrawColoredText( m_hFont, 20, curY + 20, 220, 220, 220, 255,
				"Hot-Reload: [F5:VMTs  F6:Scripts  F7:Configs  F8:All]  Quick: [F9:FixedStep  F10:HRTF  F11:Wire  F12:Snap]" );
			g_pMatSystemSurface->DrawColoredText( m_hFont, 20, curY + 36, 180, 240, 180, 255,
				"Map: %s | FixedStep: %s (%.0fHz) | Audio: %s (%s)",
				( engine && engine->GetLevelName()[0] ) ? engine->GetLevelName() : "<menu>",
				cl_fixed_timestep.GetBool() ? "ON" : "OFF", cl_fixed_timestep_hz.GetFloat(),
				s_Audio.szBackend, snd_hrtf_enable.GetBool() ? "HRTF ON" : "OFF" );
			curY += 64;
		}

		// F2: Frame-time profiler + bar graph
		if ( s_Overlay.bShowProfiler )
		{
			DrawBox( 12, curY, 420, 148, 15, 18, 24, 215 );
			float fps = ( s_Prof.avgMs > 0.01f ) ? ( 1000.0f / s_Prof.avgMs ) : 0.0f;
			g_pMatSystemSurface->DrawColoredText( m_hFont, 20, curY + 4, 255, 220, 120, 255,
				"Frame Profiler (120f)  %.1f FPS  avg %.2fms  min %.2fms  max %.2fms",
				fps, s_Prof.avgMs, s_Prof.minMs, s_Prof.maxMs );
			float otherMs = s_Prof.lastTotalMs - ( s_Prof.lastHudMs + s_Prof.lastViewMs + s_Prof.lastNetMs );
			if ( otherMs < 0.0f ) otherMs = 0.0f;
			g_pMatSystemSurface->DrawColoredText( m_hFont, 20, curY + 22, 200, 230, 255, 255,
				"Phases: View=%.2fms | Hud=%.2fms | Net=%.2fms | Engine/Wait=%.2fms",
				s_Prof.lastViewMs, s_Prof.lastHudMs, s_Prof.lastNetMs, otherMs );
			g_pMatSystemSurface->DrawColoredText( m_hFont, 20, curY + 38, 180, 255, 190, 255,
				"SimPacing: raw=%.2fms clamped=%.2fms substeps=%d spikes=%d alpha=%.2f",
				s_Sim.lastRawDtMs, s_Sim.lastClampedDtMs, s_Sim.lastSubsteps, s_Sim.clampedSpikes, s_Sim.alpha );

			// Frame-time bar graph (scale: 0..33.3ms)
			int gx = 20, gy = curY + 60, gw = 360, gh = 78;
			g_pMatSystemSurface->DrawSetColor( 8, 10, 14, 220 );
			g_pMatSystemSurface->DrawFilledRect( gx, gy, gx + gw, gy + gh );
			// 16.6ms (60fps) reference line
			int line60 = gy + gh / 2;
			g_pMatSystemSurface->DrawSetColor( 80, 160, 80, 140 );
			g_pMatSystemSurface->DrawFilledRect( gx, line60, gx + gw, line60 + 1 );

			for ( int i = 0; i < s_Prof.sampleCount && i < kProfSamples; ++i )
			{
				int idx = ( s_Prof.writeIdx - s_Prof.sampleCount + i + kProfSamples ) % kProfSamples;
				float ms = s_Prof.frameMs[idx];
				int bh = (int)( ( ms / 33.3f ) * gh );
				if ( bh > gh ) bh = gh;
				if ( bh < 1 ) bh = 1;
				if ( ms <= 16.7f )      g_pMatSystemSurface->DrawSetColor( 80, 220, 120, 230 );
				else if ( ms <= 33.3f ) g_pMatSystemSurface->DrawSetColor( 240, 200, 70, 230 );
				else                    g_pMatSystemSurface->DrawSetColor( 240, 75, 75, 230 );
				int bx = gx + i * 3;
				g_pMatSystemSurface->DrawFilledRect( bx, gy + gh - bh, bx + 2, gy + gh );
			}
			curY += 156;
		}

		// F3: ConVar & RT Inspector
		if ( s_Overlay.bShowInspector )
		{
			DrawBox( 12, curY, 460, 220, 15, 18, 24, 215 );
			int y = curY + 4;
			g_pMatSystemSurface->DrawColoredText( m_hFont, 20, y, 130, 210, 255, 255, "RenderTarget & ConVar Inspector" );
			y += lh + 2;

			static const char *s_RTs[] = { "_rt_FullFrameFB", "_rt_SmallFB0", "_rt_SmallFB1", "_rt_WaterReflection", "_rt_WaterRefraction" };
			for ( int i = 0; i < ARRAYSIZE( s_RTs ); ++i )
			{
				ITexture *pTex = materials ? materials->FindTexture( s_RTs[i], TEXTURE_GROUP_RENDER_TARGET, false ) : NULL;
				if ( pTex && !pTex->IsError() )
					g_pMatSystemSurface->DrawColoredText( m_hFont, 24, y, 140, 240, 150, 255, "RT %-20s %4dx%-4d OK", s_RTs[i], pTex->GetActualWidth(), pTex->GetActualHeight() );
				else
					g_pMatSystemSurface->DrawColoredText( m_hFont, 24, y, 255, 120, 120, 255, "RT %-20s MISSING/ERR", s_RTs[i] );
				y += lh;
			}
			y += 4;
			static const char *s_CVars[] = { "game_mode", "mat_hdr_level", "mat_vsync", "fps_max", "cl_fixed_timestep", "snd_hrtf_enable" };
			for ( int i = 0; i < ARRAYSIZE( s_CVars ); ++i )
			{
				ConVar *pVar = cvar ? cvar->FindVar( s_CVars[i] ) : NULL;
				g_pMatSystemSurface->DrawColoredText( m_hFont, 24, y, 220, 220, 220, 255, "CV %-20s = %s",
					s_CVars[i], pVar ? pVar->GetString() : "<n/a>" );
				y += lh;
			}
			curY += 228;
		}

		// F4: Quick toggles panel
		if ( s_Overlay.bShowToggles )
		{
			DrawBox( 12, curY, 360, 88, 15, 18, 24, 215 );
			int y = curY + 4;
			ConVar *pWF = cvar ? cvar->FindVar( "mat_wireframe" ) : NULL;
			g_pMatSystemSurface->DrawColoredText( m_hFont, 20, y, 255, 200, 130, 255, "Quick Toggles (F5-F11)" ); y += lh;
			g_pMatSystemSurface->DrawColoredText( m_hFont, 24, y, 220, 220, 220, 255, "[F9 ] Fixed-Timestep : %s (%.0fHz)", cl_fixed_timestep.GetBool() ? "ON" : "OFF", cl_fixed_timestep_hz.GetFloat() ); y += lh;
			g_pMatSystemSurface->DrawColoredText( m_hFont, 24, y, 220, 220, 220, 255, "[F10] Spatial HRTF   : %s (%s)", snd_hrtf_enable.GetBool() ? "ON" : "OFF", s_Audio.szBackend ); y += lh;
			g_pMatSystemSurface->DrawColoredText( m_hFont, 24, y, 220, 220, 220, 255, "[F11] Wireframe      : %s", ( pWF && pWF->GetInt() ) ? "ON" : "OFF" ); y += lh;
			g_pMatSystemSurface->DrawColoredText( m_hFont, 24, y, 180, 220, 255, 255, "[F5/F6/F7/F8] Reload VMT / Scripts / Cfg / All" );
		}
	}

private:
	vgui::HFont m_hFont;
};

static CDevOverlayPanel *s_pOverlayPanel = NULL;

inline void CreateOverlayPanel( vgui::VPANEL parent )
{
	if ( !s_pOverlayPanel && parent )
	{
		s_pOverlayPanel = new CDevOverlayPanel( parent );
	}
}

inline void DestroyOverlayPanel()
{
	if ( s_pOverlayPanel )
	{
		s_pOverlayPanel->SetParent( (vgui::Panel *)NULL );
		delete s_pOverlayPanel;
		s_pOverlayPanel = NULL;
	}
}

//-----------------------------------------------------------------------------
// Console Commands
//-----------------------------------------------------------------------------
CON_COMMAND( dev_overlay, "Toggle F1 Dev Overlay help panel." )      { s_Overlay.bShowHelp = !s_Overlay.bShowHelp; }
CON_COMMAND( dev_profiler, "Toggle F2 Frame-Time Profiler." )        { s_Overlay.bShowProfiler = !s_Overlay.bShowProfiler; }
CON_COMMAND( dev_inspector, "Toggle F3 ConVar/RT Inspector." )       { s_Overlay.bShowInspector = !s_Overlay.bShowInspector; }
CON_COMMAND( dev_reload_materials, "In-place reload VMTs/materials." ) { HotReload_Materials( args.ArgC() > 1 ? args[1] : NULL ); }
CON_COMMAND( dev_reload_scripts, "In-place reload soundscripts/HUD." ) { HotReload_Scripts(); }
CON_COMMAND( dev_reload_configs, "In-place reload cfg file." )       { HotReload_Configs( args.ArgC() > 1 ? args[1] : NULL ); }
CON_COMMAND( dev_reload_assets, "In-place reload VMTs, scripts, and configs." ) { HotReload_All(); }
CON_COMMAND( dev_hrtf_status, "Print spatial audio / OpenAL HRTF hook status." )
{
	Msg( "[SpatialAudio] Backend=%s Device='%s' OpenAL=%s HRTF_Ext=%s Enabled=%s\n",
		s_Audio.szBackend, s_Audio.szDeviceName,
		s_Audio.bUsingOpenAL ? "YES" : "NO",
		s_Audio.bHrtfSupported ? "YES" : "NO",
		snd_hrtf_enable.GetBool() ? "ON" : "OFF" );
}

} // namespace ClientDev

#endif // CLIENT_DEV_OVERLAY_H
