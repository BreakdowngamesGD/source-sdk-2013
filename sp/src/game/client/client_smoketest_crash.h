//========= Structured Client Crash Reporter & -smoketest CLI =================//
// Minimal, zero-per-frame-allocation crash context + minidump capture, and
// -smoketest automated boot/map/RT/shader validation with clean exit codes.
//=============================================================================//
#ifndef CLIENT_SMOKETEST_CRASH_H
#define CLIENT_SMOKETEST_CRASH_H
#ifdef _WIN32
#pragma once

#include "winlite.h"
#pragma warning( push )
#pragma warning( disable : 4091 )
#include <dbghelp.h>
#pragma warning( pop )

// Prevent Win32 macro collisions with Source interfaces (e.g., IGameEventManager2::CreateEvent)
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

#include "tier0/dbg.h"
#include "tier0/icommandline.h"
#include "tier1/strtools.h"
#include "materialsystem/imaterialsystem.h"
#include "materialsystem/imaterial.h"
#include "materialsystem/itexture.h"
#include "cdll_int.h"

namespace ClientDiag
{

struct CrashContext_t
{
	char szMap[128];
	const char *pszPass;
	char szMaterial[128];
	char szShader[64];
	int nFrame;
	bool bInLevel;
	bool bSmokeTest;
};

static CrashContext_t s_CrashCtx = { "", "PreInit", "", "", 0, false, false };
static LPTOP_LEVEL_EXCEPTION_FILTER s_pPrevExceptionFilter = NULL;
static bool s_bCrashHandlerInstalled = false;
static volatile LONG s_nInCrashHandler = 0;

struct SmokeTestState_t
{
	bool bActive;
	bool bMapCmdIssued;
	bool bLevelLoaded;
	bool bFinished;
	char szTargetMap[128];
	char szLogPath[MAX_PATH];
	int nTargetFrames;
	int nBootFrames;
	int nLevelFrames;
	int nCriticalErrors;
	DWORD dwTimeoutMs;
	ULONGLONG uStartTickMs;
	SpewOutputFunc_t pPrevSpewFunc;
	bool bSpewHooked;
};

static SmokeTestState_t s_Smoke = {};

//-----------------------------------------------------------------------------
// Low-level Win32 append helper (safe under PROTECTED_THINGS_ENABLE & crashes)
//-----------------------------------------------------------------------------
static void AppendLineToFileA( const char *pszPath, const char *pszText )
{
	if ( !pszPath || !pszPath[0] || !pszText )
		return;

	CreateDirectoryA( "logs", NULL );
	HANDLE hFile = CreateFileA(
		pszPath,
		FILE_APPEND_DATA,
		FILE_SHARE_READ | FILE_SHARE_WRITE,
		NULL,
		OPEN_ALWAYS,
		FILE_ATTRIBUTE_NORMAL,
		NULL );
	if ( hFile == INVALID_HANDLE_VALUE )
		return;

	DWORD dwWritten = 0;
	DWORD dwLen = (DWORD)Q_strlen( pszText );
	if ( dwLen > 0 )
	{
		WriteFile( hFile, pszText, dwLen, &dwWritten, NULL );
	}
	FlushFileBuffers( hFile );
	CloseHandle( hFile );
}

static void FormatTimestampA( char *pOut, int nOutSize )
{
	SYSTEMTIME st;
	GetLocalTime( &st );
	V_snprintf( pOut, nOutSize, "%04u%02u%02u_%02u%02u%02u",
		st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond );
}

static void EscapeJsonStringA( const char *pszIn, char *pOut, int nOutSize )
{
	if ( nOutSize <= 0 )
		return;
	if ( !pszIn )
	{
		pOut[0] = '\0';
		return;
	}
	int o = 0;
	for ( int i = 0; pszIn[i] && o < nOutSize - 2; ++i )
	{
		char c = pszIn[i];
		if ( c == '\\' || c == '"' )
		{
			if ( o + 2 >= nOutSize )
				break;
			pOut[o++] = '\\';
			pOut[o++] = c;
		}
		else if ( c == '\n' || c == '\r' || c == '\t' )
		{
			pOut[o++] = ' ';
		}
		else if ( (unsigned char)c >= 0x20 )
		{
			pOut[o++] = c;
		}
	}
	pOut[o] = '\0';
}

//-----------------------------------------------------------------------------
// Crash context setters (near-zero overhead)
//-----------------------------------------------------------------------------
inline void SetPass( const char *pszPass )
{
	s_CrashCtx.pszPass = pszPass ? pszPass : "Unknown";
}

inline void SetMap( const char *pszMap )
{
	V_strncpy( s_CrashCtx.szMap, pszMap ? pszMap : "", sizeof( s_CrashCtx.szMap ) );
}

inline void SetMaterialAndShader( const char *pszMaterial, const char *pszShader )
{
	V_strncpy( s_CrashCtx.szMaterial, pszMaterial ? pszMaterial : "", sizeof( s_CrashCtx.szMaterial ) );
	V_strncpy( s_CrashCtx.szShader, pszShader ? pszShader : "", sizeof( s_CrashCtx.szShader ) );
}

//-----------------------------------------------------------------------------
// Structured crash & minidump handler
//-----------------------------------------------------------------------------
typedef BOOL (WINAPI *PFN_MiniDumpWriteDump)(
	HANDLE hProcess,
	DWORD ProcessId,
	HANDLE hFile,
	MINIDUMP_TYPE DumpType,
	PMINIDUMP_EXCEPTION_INFORMATION ExceptionParam,
	PMINIDUMP_USER_STREAM_INFORMATION UserStreamParam,
	PMINIDUMP_CALLBACK_INFORMATION CallbackParam );

static LONG WINAPI UnhandledExceptionFilterFn( EXCEPTION_POINTERS *pExInfo )
{
	if ( InterlockedExchange( &s_nInCrashHandler, 1 ) != 0 )
		return EXCEPTION_CONTINUE_SEARCH;

	CreateDirectoryA( "logs", NULL );

	char szTs[32];
	FormatTimestampA( szTs, sizeof( szTs ) );

	char szDumpPath[MAX_PATH];
	char szReportPath[MAX_PATH];
	V_snprintf( szDumpPath, sizeof( szDumpPath ), "logs\\crash_client_%s.dmp", szTs );
	V_snprintf( szReportPath, sizeof( szReportPath ), "logs\\crash_client_%s.json", szTs );

	bool bDumpOk = false;
	HMODULE hDbgHelp = LoadLibraryA( "dbghelp.dll" );
	if ( hDbgHelp )
	{
		PFN_MiniDumpWriteDump pfnDump = (PFN_MiniDumpWriteDump)GetProcAddress( hDbgHelp, "MiniDumpWriteDump" );
		if ( pfnDump )
		{
			HANDLE hDump = CreateFileA( szDumpPath, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL );
			if ( hDump != INVALID_HANDLE_VALUE )
			{
				MINIDUMP_EXCEPTION_INFORMATION mdei;
				mdei.ThreadId = GetCurrentThreadId();
				mdei.ExceptionPointers = pExInfo;
				mdei.ClientPointers = FALSE;
				bDumpOk = ( pfnDump( GetCurrentProcess(), GetCurrentProcessId(), hDump, MiniDumpNormal, &mdei, NULL, NULL ) != FALSE );
				CloseHandle( hDump );
			}
		}
		FreeLibrary( hDbgHelp );
	}

	DWORD dwExCode = ( pExInfo && pExInfo->ExceptionRecord ) ? pExInfo->ExceptionRecord->ExceptionCode : 0;
	void *pExAddr = ( pExInfo && pExInfo->ExceptionRecord ) ? pExInfo->ExceptionRecord->ExceptionAddress : NULL;

	char szModPath[MAX_PATH] = "unknown";
	UINT64 uModOffset = 0;
	HMODULE hFaultMod = NULL;
	if ( pExAddr && GetModuleHandleExA( GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)pExAddr, &hFaultMod ) )
	{
		GetModuleFileNameA( hFaultMod, szModPath, sizeof( szModPath ) );
		uModOffset = (UINT64)((BYTE *)pExAddr - (BYTE *)hFaultMod);
	}

	UINT64 uRip = 0, uRsp = 0, uRbp = 0;
#ifdef _M_X64
	if ( pExInfo && pExInfo->ContextRecord )
	{
		uRip = pExInfo->ContextRecord->Rip;
		uRsp = pExInfo->ContextRecord->Rsp;
		uRbp = pExInfo->ContextRecord->Rbp;
	}
#endif

	char szEscMap[256], szEscPass[128], szEscMat[256], szEscShader[128], szEscMod[512], szEscDump[512];
	EscapeJsonStringA( s_CrashCtx.szMap, szEscMap, sizeof( szEscMap ) );
	EscapeJsonStringA( s_CrashCtx.pszPass, szEscPass, sizeof( szEscPass ) );
	EscapeJsonStringA( s_CrashCtx.szMaterial, szEscMat, sizeof( szEscMat ) );
	EscapeJsonStringA( s_CrashCtx.szShader, szEscShader, sizeof( szEscShader ) );
	EscapeJsonStringA( szModPath, szEscMod, sizeof( szEscMod ) );
	EscapeJsonStringA( szDumpPath, szEscDump, sizeof( szEscDump ) );

	char szJson[2048];
	V_snprintf( szJson, sizeof( szJson ),
		"{\n"
		"  \"timestamp\": \"%s\",\n"
		"  \"pid\": %u,\n"
		"  \"tid\": %u,\n"
		"  \"exception_code\": \"0x%08X\",\n"
		"  \"exception_address\": \"0x%016llX\",\n"
		"  \"module\": \"%s\",\n"
		"  \"module_offset\": \"0x%llX\",\n"
		"  \"rip\": \"0x%016llX\",\n"
		"  \"rsp\": \"0x%016llX\",\n"
		"  \"rbp\": \"0x%016llX\",\n"
		"  \"context\": {\n"
		"    \"map\": \"%s\",\n"
		"    \"pass\": \"%s\",\n"
		"    \"material\": \"%s\",\n"
		"    \"shader\": \"%s\",\n"
		"    \"frame\": %d,\n"
		"    \"in_level\": %s,\n"
		"    \"smoketest\": %s\n"
		"  },\n"
		"  \"minidump\": \"%s\",\n"
		"  \"minidump_ok\": %s\n"
		"}\n",
		szTs,
		(unsigned)GetCurrentProcessId(),
		(unsigned)GetCurrentThreadId(),
		(unsigned)dwExCode,
		(unsigned long long)(uintptr_t)pExAddr,
		szEscMod,
		(unsigned long long)uModOffset,
		(unsigned long long)uRip,
		(unsigned long long)uRsp,
		(unsigned long long)uRbp,
		szEscMap,
		szEscPass,
		szEscMat,
		szEscShader,
		s_CrashCtx.nFrame,
		s_CrashCtx.bInLevel ? "true" : "false",
		s_CrashCtx.bSmokeTest ? "true" : "false",
		szEscDump,
		bDumpOk ? "true" : "false" );

	AppendLineToFileA( szReportPath, szJson );

	if ( s_Smoke.bActive && s_Smoke.szLogPath[0] )
	{
		char szLine[512];
		V_snprintf( szLine, sizeof( szLine ),
			"[SMOKETEST] FAIL (CRASH 0x%08X) map='%s' pass='%s' mat='%s' shader='%s' frame=%d report='%s' dump='%s'\r\n",
			(unsigned)dwExCode, s_CrashCtx.szMap, s_CrashCtx.pszPass ? s_CrashCtx.pszPass : "",
			s_CrashCtx.szMaterial, s_CrashCtx.szShader, s_CrashCtx.nFrame, szReportPath, szDumpPath );
		AppendLineToFileA( s_Smoke.szLogPath, szLine );
		TerminateProcess( GetCurrentProcess(), 3 );
	}

	if ( s_pPrevExceptionFilter )
		return s_pPrevExceptionFilter( pExInfo );

	return EXCEPTION_CONTINUE_SEARCH;
}

inline void InstallCrashHandler()
{
	if ( s_bCrashHandlerInstalled )
		return;
	s_pPrevExceptionFilter = SetUnhandledExceptionFilter( UnhandledExceptionFilterFn );
	s_bCrashHandlerInstalled = true;
}

inline void UninstallCrashHandler()
{
	if ( !s_bCrashHandlerInstalled )
		return;
	SetUnhandledExceptionFilter( s_pPrevExceptionFilter );
	s_pPrevExceptionFilter = NULL;
	s_bCrashHandlerInstalled = false;
}

//-----------------------------------------------------------------------------
// -smoketest CLI support
//-----------------------------------------------------------------------------
static void SmokeLog( const char *pszMsg )
{
	if ( !s_Smoke.bActive || !pszMsg )
		return;
	AppendLineToFileA( s_Smoke.szLogPath, pszMsg );
}

static bool IsCriticalSpewError( SpewType_t spewType, const char *pMsg )
{
	if ( !pMsg || !pMsg[0] )
		return false;

	if ( spewType == SPEW_ERROR || spewType == SPEW_ASSERT )
		return true;

	if ( spewType == SPEW_WARNING || spewType == SPEW_MESSAGE )
	{
		if ( Q_stristr( pMsg, "Host_Error" ) ||
			 Q_stristr( pMsg, "Engine Error" ) ||
			 Q_stristr( pMsg, "CreateRenderTarget" ) ||
			 Q_stristr( pMsg, "D3DERR_" ) ||
			 Q_stristr( pMsg, "Failed to load shader" ) ||
			 Q_stristr( pMsg, "Could not load shader" ) ||
			 Q_stristr( pMsg, "Missing shader" ) ||
			 Q_stristr( pMsg, "CMapLoadHelper" ) ||
			 Q_stristr( pMsg, "Couldn't load map" ) ||
			 Q_stristr( pMsg, "Map load failed" ) ||
			 Q_stristr( pMsg, "Out of memory" ) )
		{
			return true;
		}
	}
	return false;
}

static SpewRetval_t SmokeTest_SpewFilter( SpewType_t spewType, const tchar *pMsg )
{
	if ( s_Smoke.bActive && IsCriticalSpewError( spewType, pMsg ) )
	{
		++s_Smoke.nCriticalErrors;
		if ( s_Smoke.nCriticalErrors <= 64 )
		{
			char szBuf[512];
			V_snprintf( szBuf, sizeof( szBuf ), "[SMOKETEST] CRITICAL_SPEW (%d): %s\r\n", s_Smoke.nCriticalErrors, pMsg );
			SmokeLog( szBuf );
		}
	}

	if ( s_Smoke.pPrevSpewFunc )
		return s_Smoke.pPrevSpewFunc( spewType, pMsg );

	return SPEW_CONTINUE;
}

static void SmokeTest_Finish( int nExitCode, const char *pszReason )
{
	if ( !s_Smoke.bActive || s_Smoke.bFinished )
		return;
	s_Smoke.bFinished = true;

	ULONGLONG uElapsed = GetTickCount64() - s_Smoke.uStartTickMs;
	char szSummary[512];
	V_snprintf( szSummary, sizeof( szSummary ),
		"[SMOKETEST] %s (%s) exit=%d errors=%d map='%s' boot_frames=%d level_frames=%d elapsed_ms=%llu\r\n",
		( nExitCode == 0 ) ? "PASS" : "FAIL",
		pszReason ? pszReason : "",
		nExitCode,
		s_Smoke.nCriticalErrors,
		s_CrashCtx.szMap,
		s_Smoke.nBootFrames,
		s_Smoke.nLevelFrames,
		(unsigned long long)uElapsed );
	SmokeLog( szSummary );

	if ( s_Smoke.bSpewHooked )
	{
		SpewOutputFunc( s_Smoke.pPrevSpewFunc );
		s_Smoke.bSpewHooked = false;
	}

	TerminateProcess( GetCurrentProcess(), (UINT)nExitCode );
}

static void SmokeTest_ProbeRenderTargetsAndMaterials( const char *pszStage )
{
	if ( !s_Smoke.bActive || !materials )
		return;

	char szLine[256];
	V_snprintf( szLine, sizeof( szLine ), "[SMOKETEST] Probing RTs & core materials (%s)...\r\n", pszStage );
	SmokeLog( szLine );

	static const char *s_CriticalRTs[] = {
		"_rt_FullFrameFB"
	};
	for ( int i = 0; i < ARRAYSIZE( s_CriticalRTs ); ++i )
	{
		SetMaterialAndShader( s_CriticalRTs[i], "RenderTarget" );
		ITexture *pTex = materials->FindTexture( s_CriticalRTs[i], TEXTURE_GROUP_RENDER_TARGET, false );
		if ( !pTex || pTex->IsError() )
		{
			++s_Smoke.nCriticalErrors;
			V_snprintf( szLine, sizeof( szLine ), "[SMOKETEST] CRITICAL_RT_ERROR: '%s' missing or error texture (%s)\r\n", s_CriticalRTs[i], pszStage );
			SmokeLog( szLine );
		}
		else
		{
			V_snprintf( szLine, sizeof( szLine ), "[SMOKETEST] RT_OK: '%s' %dx%d\r\n", s_CriticalRTs[i], pTex->GetActualWidth(), pTex->GetActualHeight() );
			SmokeLog( szLine );
		}
	}

	static const char *s_CoreMaterials[] = {
		"debug/debugempty",
		"vgui/white"
	};
	for ( int i = 0; i < ARRAYSIZE( s_CoreMaterials ); ++i )
	{
		IMaterial *pMat = materials->FindMaterial( s_CoreMaterials[i], TEXTURE_GROUP_OTHER, false );
		const char *pszShader = ( pMat && !pMat->IsErrorMaterial() ) ? pMat->GetShaderName() : "ERROR";
		SetMaterialAndShader( s_CoreMaterials[i], pszShader );
		if ( !pMat || pMat->IsErrorMaterial() )
		{
			++s_Smoke.nCriticalErrors;
			V_snprintf( szLine, sizeof( szLine ), "[SMOKETEST] CRITICAL_MAT_ERROR: '%s' failed to load (%s)\r\n", s_CoreMaterials[i], pszStage );
			SmokeLog( szLine );
		}
		else
		{
			V_snprintf( szLine, sizeof( szLine ), "[SMOKETEST] MAT_OK: '%s' shader='%s'\r\n", s_CoreMaterials[i], pszShader ? pszShader : "" );
			SmokeLog( szLine );
		}
	}
}

inline void SmokeTest_OnInit()
{
	if ( CommandLine()->FindParm( "-smoketest" ) == 0 )
		return;

	s_Smoke.bActive = true;
	s_CrashCtx.bSmokeTest = true;
	s_Smoke.uStartTickMs = GetTickCount64();
	V_strncpy( s_Smoke.szLogPath, "logs\\smoketest_client.log", sizeof( s_Smoke.szLogPath ) );

	// Resolve optional map: `-smoketest <map>` or fallback to `+map <map>`
	const char *pszMapArg = CommandLine()->ParmValue( "-smoketest", "" );
	if ( pszMapArg && pszMapArg[0] && pszMapArg[0] != '-' && pszMapArg[0] != '+' )
	{
		V_strncpy( s_Smoke.szTargetMap, pszMapArg, sizeof( s_Smoke.szTargetMap ) );
	}
	else
	{
		const char *pszPlusMap = CommandLine()->ParmValue( "+map", "" );
		if ( pszPlusMap && pszPlusMap[0] && pszPlusMap[0] != '-' && pszPlusMap[0] != '+' )
		{
			V_strncpy( s_Smoke.szTargetMap, pszPlusMap, sizeof( s_Smoke.szTargetMap ) );
			s_Smoke.bMapCmdIssued = true; // engine already handles +map
		}
	}

	int nDefaultFrames = s_Smoke.szTargetMap[0] ? 30 : 15;
	s_Smoke.nTargetFrames = CommandLine()->ParmValue( "-smoketest_frames", nDefaultFrames );
	if ( s_Smoke.nTargetFrames < 1 )
		s_Smoke.nTargetFrames = 1;

	int nTimeoutSec = CommandLine()->ParmValue( "-smoketest_timeout", 60 );
	if ( nTimeoutSec < 5 )
		nTimeoutSec = 5;
	s_Smoke.dwTimeoutMs = (DWORD)nTimeoutSec * 1000;

	s_Smoke.pPrevSpewFunc = GetSpewOutputFunc();
	SpewOutputFunc( SmokeTest_SpewFilter );
	s_Smoke.bSpewHooked = true;

	char szTs[32];
	FormatTimestampA( szTs, sizeof( szTs ) );
	char szBanner[512];
	V_snprintf( szBanner, sizeof( szBanner ),
		"\r\n[SMOKETEST] START ts=%s target_map='%s' target_frames=%d timeout_sec=%d\r\n",
		szTs, s_Smoke.szTargetMap, s_Smoke.nTargetFrames, nTimeoutSec );
	SmokeLog( szBanner );
}

inline void SmokeTest_OnPostInit()
{
	if ( !s_Smoke.bActive )
		return;
	SmokeTest_ProbeRenderTargetsAndMaterials( "PostInit" );
}

inline void SmokeTest_OnLevelInitPreEntity( const char *pMapName )
{
	SetMap( pMapName );
	s_CrashCtx.bInLevel = true;
	if ( !s_Smoke.bActive )
		return;
	char szLine[256];
	V_snprintf( szLine, sizeof( szLine ), "[SMOKETEST] LevelInitPreEntity map='%s'\r\n", pMapName ? pMapName : "" );
	SmokeLog( szLine );
}

inline void SmokeTest_OnLevelInitPostEntity()
{
	if ( !s_Smoke.bActive )
		return;
	s_Smoke.bLevelLoaded = true;
	SmokeLog( "[SMOKETEST] LevelInitPostEntity\r\n" );
	SmokeTest_ProbeRenderTargetsAndMaterials( "LevelInitPostEntity" );
}

inline void SmokeTest_OnLevelShutdown()
{
	s_CrashCtx.bInLevel = false;
	SetMap( "" );
	if ( !s_Smoke.bActive )
		return;
	s_Smoke.bLevelLoaded = false;
	SmokeLog( "[SMOKETEST] LevelShutdown\r\n" );
}

inline void SmokeTest_OnFrame()
{
	++s_CrashCtx.nFrame;
	if ( !s_Smoke.bActive || s_Smoke.bFinished )
		return;

	++s_Smoke.nBootFrames;
	if ( s_Smoke.bLevelLoaded )
	{
		++s_Smoke.nLevelFrames;
	}

	// Issue map load after a few boot frames if specified via `-smoketest <map>`
	if ( s_Smoke.szTargetMap[0] && !s_Smoke.bMapCmdIssued && s_Smoke.nBootFrames >= 5 && engine )
	{
		s_Smoke.bMapCmdIssued = true;
		char szCmd[192];
		V_snprintf( szCmd, sizeof( szCmd ), "map %s\n", s_Smoke.szTargetMap );
		engine->ClientCmd_Unrestricted( szCmd );

		char szLine[256];
		V_snprintf( szLine, sizeof( szLine ), "[SMOKETEST] Issued command: map %s\r\n", s_Smoke.szTargetMap );
		SmokeLog( szLine );
	}

	// Timeout check
	ULONGLONG uElapsed = GetTickCount64() - s_Smoke.uStartTickMs;
	if ( uElapsed >= (ULONGLONG)s_Smoke.dwTimeoutMs )
	{
		SmokeTest_Finish( 2, "TIMEOUT" );
		return;
	}

	// Completion check
	bool bDone = s_Smoke.szTargetMap[0]
		? ( s_Smoke.bLevelLoaded && s_Smoke.nLevelFrames >= s_Smoke.nTargetFrames )
		: ( s_Smoke.nBootFrames >= s_Smoke.nTargetFrames );

	if ( bDone )
	{
		SmokeTest_Finish( ( s_Smoke.nCriticalErrors > 0 ) ? 1 : 0,
			( s_Smoke.nCriticalErrors > 0 ) ? "CRITICAL_ERRORS" : "OK" );
	}
}

inline void SmokeTest_OnShutdown()
{
	if ( s_Smoke.bActive && !s_Smoke.bFinished )
	{
		SmokeTest_Finish( ( s_Smoke.nCriticalErrors > 0 ) ? 1 : 0, "SHUTDOWN" );
	}
	else if ( s_Smoke.bSpewHooked )
	{
		SpewOutputFunc( s_Smoke.pPrevSpewFunc );
		s_Smoke.bSpewHooked = false;
	}
}

} // namespace ClientDiag

#else
namespace ClientDiag
{
inline void SetPass( const char * ) {}
inline void SetMap( const char * ) {}
inline void SetMaterialAndShader( const char *, const char * ) {}
inline void InstallCrashHandler() {}
inline void UninstallCrashHandler() {}
inline void SmokeTest_OnInit() {}
inline void SmokeTest_OnPostInit() {}
inline void SmokeTest_OnLevelInitPreEntity( const char * ) {}
inline void SmokeTest_OnLevelInitPostEntity() {}
inline void SmokeTest_OnLevelShutdown() {}
inline void SmokeTest_OnFrame() {}
inline void SmokeTest_OnShutdown() {}
}
#endif // _WIN32

#endif // CLIENT_SMOKETEST_CRASH_H
