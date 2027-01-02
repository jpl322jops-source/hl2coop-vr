//========= Half-Life 2 Co-op VR Mod ==========================================//
//
// Purpose: Cross-platform OpenVR implementation of ISourceVirtualReality
//          with 6DoF HMD and motion controller tracking.
//
//=============================================================================//

#include "cbase.h"
#include "hl2coop_vr/hl2coop_vr.h"
#include "hl2coop_vr/hl2coop_vr_hands.h"
#include "hl2coop_vr/hl2coop_vr_input.h"
#include "hl2coop_vr/hl2coop_vr_menu.h"
#include "hl2coop_vr/hl2coop_vr_scope.h"

#include "materialsystem/imaterialsystem.h"
#include "materialsystem/itexture.h"
#include "convar.h"
#include "tier0/icommandline.h"
#include "tier1/strtools.h"
#include "usercmd.h"
#include "in_buttons.h"
#include "cdll_client_int.h"
#include "baseclientrendertargets.h"
#include "view.h"
#include "ienginevgui.h"
#include "engine/IEngineTrace.h"
#include "materialsystem/imaterialsystemhardwareconfig.h"
#include "igamesystem.h"

#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d9.h>
#include <d3d11.h>
#include <dxgi.h>
#else
#include <dlfcn.h>
#include <stdlib.h>
#endif

// Include OpenVR C API (C ABI is compiler-independent across GCC/Clang/MSVC)
#include "openvr_capi.h"

// memdbgon must be the last include file in a .cpp file!
#include "tier0/memdbgon.h"

CHl2CoopVR g_Hl2CoopVR;

static ConVar hl2vr_debug( "hl2vr_debug", "0", 0, "Log VR render-stage pixel probes + view state to /tmp/hl2coop_vr.log (~every 120 frames)." );
static ConVar hl2vr_scale( "hl2vr_scale", "0.8", FCVAR_ARCHIVE, "VR render target resolution scale." );
ConVar hl2vr_brightness( "hl2vr_brightness", "1.15", FCVAR_ARCHIVE, "VR scene brightness / tone-mapping scale (0.5 - 2.5)." );
static ConVar hl2vr_mirror( "hl2vr_mirror", "1", FCVAR_ARCHIVE, "Mirror left VR eye to desktop window after submitting both eyes to SteamVR." );
static ConVar hl2vr_hand_aim( "hl2vr_hand_aim", "1", FCVAR_ARCHIVE, "Use 6DoF right VR controller for aiming and viewmodel." );
static ConVar hl2vr_turn_speed( "hl2vr_turn_speed", "120.0", FCVAR_ARCHIVE, "Smooth turn speed in degrees per second." );
static ConVar hl2vr_deadzone( "hl2vr_deadzone", "0.18", FCVAR_ARCHIVE, "Thumbstick deadzone." );
static ConVar hl2vr_quest_pad( "hl2vr_quest_pad", "1", FCVAR_ARCHIVE, "Orient free hands along the Quest button face instead of the handle." );
static ConVar hl2vr_quest_pad_pitch( "hl2vr_quest_pad_pitch", "35", FCVAR_ARCHIVE, "Quest button face pitch relative to the tracked frame, in degrees.", true, -90, true, 90 );
static ConVar hl2vr_left_pitch( "hl2vr_left_pitch", "0", FCVAR_ARCHIVE, "Left palm pitch in degrees." );
static ConVar hl2vr_left_yaw( "hl2vr_left_yaw", "-10", FCVAR_ARCHIVE, "Left palm yaw in degrees; negative turns inward." );
static ConVar hl2vr_left_roll( "hl2vr_left_roll", "0", FCVAR_ARCHIVE, "Left palm roll in degrees." );
static ConVar hl2vr_hand_pitch_offset( "hl2vr_hand_pitch_offset", "35.0", FCVAR_ARCHIVE, "Pitch offset (deg) to align weapon barrel with VR controller grip." );
ConVar hl2vr_use_custom_proj( "hl2vr_use_custom_proj", "1", FCVAR_ARCHIVE, "Use OpenVR off-center projection matrix override (1) or Source FOV projection (0)." );
static ConVar hl2vr_flip_proj_x( "hl2vr_flip_proj_x", "0", 0, "Flip horizontal off-center optical axis sign (m[0][2]) in VR projection matrix." );
static ConVar hl2vr_flip_proj_y( "hl2vr_flip_proj_y", "0", 0, "Flip vertical off-center optical axis sign (m[1][2]) in VR projection matrix." );
static ConVar hl2vr_eye_height_inches( "hl2vr_eye_height_inches", "64.0", FCVAR_ARCHIVE, "Standing eye height offset (inches) subtracted from room-scale HMD Z so camera stays at Gordon's eye level instead of inside the ceiling." );

CON_COMMAND( hl2vr_status, "Print HL2 Co-op VR runtime and tracking status." )
{
	g_Hl2CoopVR.PrintStatus();
}

CON_COMMAND( hl2vr_calibrate_height, "Calibrate standing VR eye height from current live HMD height." )
{
	g_Hl2CoopVR.CalibrateHeight();
}

//-----------------------------------------------------------------------------
// Dynamic OpenVR entry points
//-----------------------------------------------------------------------------
typedef intptr_t ( *PFN_VR_InitInternal )( EVRInitError *peError, EVRApplicationType eType );
typedef void     ( *PFN_VR_ShutdownInternal )();
typedef intptr_t ( *PFN_VR_GetGenericInterface )( const char *pchInterfaceVersion, EVRInitError *peError );
typedef bool     ( *PFN_VR_IsHmdPresent )();

static PFN_VR_InitInternal         s_pfnVR_InitInternal = NULL;
static PFN_VR_ShutdownInternal     s_pfnVR_ShutdownInternal = NULL;
static PFN_VR_GetGenericInterface  s_pfnVR_GetGenericInterface = NULL;
static PFN_VR_IsHmdPresent         s_pfnVR_IsHmdPresent = NULL;

static void VRLog( const char *fmt, ... )
{
	FILE *f = fopen( "/tmp/hl2coop_vr.log", "a" );
	if ( !f )
		return;
	va_list ap;
	va_start( ap, fmt );
	vfprintf( f, fmt, ap );
	va_end( ap );
	fputc( '\n', f );
	fclose( f );
}

#ifdef _WIN32
//-----------------------------------------------------------------------------
// Windows x64 Native VR Bridge:
//   1. Auto-discovers 64-bit openvr_api.dll next to client.dll or from SteamVR
//      via %LOCALAPPDATA%\openvr\openvrpaths.vrpath (zero manual DLL copying).
//   2. Bridges Source's D3D9Ex eye render targets to D3D11 shared textures via
//      GPU StretchRect so IVRCompositor::Submit(TextureType_DirectX) runs natively.
//-----------------------------------------------------------------------------
static int s_WinVRModuleAnchor = 0;

typedef HRESULT ( WINAPI *PFN_D3D11CreateDevice )(
	IDXGIAdapter *pAdapter,
	D3D_DRIVER_TYPE DriverType,
	HMODULE Software,
	UINT Flags,
	const D3D_FEATURE_LEVEL *pFeatureLevels,
	UINT FeatureLevels,
	UINT SDKVersion,
	ID3D11Device **ppDevice,
	D3D_FEATURE_LEVEL *pFeatureLevel,
	ID3D11DeviceContext **ppImmediateContext );

typedef HRESULT ( WINAPI *PFN_CreateDXGIFactory1 )( REFIID riid, void **ppFactory );

struct WinVRBridge_t
{
	HMODULE hD3D11Lib;
	HMODULE hDXGILib;
	ID3D11Device *pD3D11Dev;
	ID3D11DeviceContext *pD3D11Ctx;
	IDirect3DDevice9 *pLastD3D9;
	IDirect3DQuery9 *pEventQuery;
	IDirect3DTexture9 *pD3D9Tex[2];
	IDirect3DSurface9 *pD3D9Surf[2];
	ID3D11Texture2D *pD3D11Tex[2];
	UINT nWidth[2];
	UINT nHeight[2];
	D3DFORMAT nFmt[2];
	bool bLoggedInitError;
};

static WinVRBridge_t s_WinVR = {};

static void WinVR_ReleaseSharedEyes()
{
	for ( int i = 0; i < 2; ++i )
	{
		if ( s_WinVR.pD3D9Surf[i] ) { s_WinVR.pD3D9Surf[i]->Release(); s_WinVR.pD3D9Surf[i] = NULL; }
		if ( s_WinVR.pD3D9Tex[i] )  { s_WinVR.pD3D9Tex[i]->Release();  s_WinVR.pD3D9Tex[i] = NULL; }
		if ( s_WinVR.pD3D11Tex[i] ) { s_WinVR.pD3D11Tex[i]->Release(); s_WinVR.pD3D11Tex[i] = NULL; }
		s_WinVR.nWidth[i] = 0;
		s_WinVR.nHeight[i] = 0;
		s_WinVR.nFmt[i] = D3DFMT_UNKNOWN;
	}
	if ( s_WinVR.pEventQuery )
	{
		s_WinVR.pEventQuery->Release();
		s_WinVR.pEventQuery = NULL;
	}
}

static void WinVR_Shutdown()
{
	WinVR_ReleaseSharedEyes();
	if ( s_WinVR.pD3D11Ctx ) { s_WinVR.pD3D11Ctx->Release(); s_WinVR.pD3D11Ctx = NULL; }
	if ( s_WinVR.pD3D11Dev ) { s_WinVR.pD3D11Dev->Release(); s_WinVR.pD3D11Dev = NULL; }
	if ( s_WinVR.hDXGILib )  { FreeLibrary( s_WinVR.hDXGILib );  s_WinVR.hDXGILib = NULL; }
	if ( s_WinVR.hD3D11Lib ) { FreeLibrary( s_WinVR.hD3D11Lib ); s_WinVR.hD3D11Lib = NULL; }
	s_WinVR.pLastD3D9 = NULL;
	s_WinVR.bLoggedInitError = false;
}

static bool WinVR_EnsureD3D11( IDirect3DDevice9 *pD3D9 )
{
	if ( !pD3D9 )
		return false;

	if ( s_WinVR.pLastD3D9 != pD3D9 )
	{
		WinVR_ReleaseSharedEyes();
		s_WinVR.pLastD3D9 = pD3D9;
	}

	if ( !s_WinVR.pEventQuery )
	{
		pD3D9->CreateQuery( D3DQUERYTYPE_EVENT, &s_WinVR.pEventQuery );
	}

	if ( s_WinVR.pD3D11Dev )
		return true;

	if ( !s_WinVR.hD3D11Lib )
		s_WinVR.hD3D11Lib = LoadLibraryA( "d3d11.dll" );
	if ( !s_WinVR.hD3D11Lib )
	{
		if ( !s_WinVR.bLoggedInitError )
		{
			VRLog( "WinVR: Failed to load d3d11.dll" );
			s_WinVR.bLoggedInitError = true;
		}
		return false;
	}

	PFN_D3D11CreateDevice pfnCreate = (PFN_D3D11CreateDevice)GetProcAddress( s_WinVR.hD3D11Lib, "D3D11CreateDevice" );
	if ( !pfnCreate )
		return false;

	// Match the exact GPU adapter LUID used by Source's D3D9Ex device (important on dual-GPU laptops)
	IDXGIAdapter1 *pMatchedAdapter = NULL;
	IDirect3DDevice9Ex *pD3D9Ex = NULL;
	if ( SUCCEEDED( pD3D9->QueryInterface( __uuidof( IDirect3DDevice9Ex ), (void **)&pD3D9Ex ) ) && pD3D9Ex )
	{
		D3DDEVICE_CREATION_PARAMETERS cp = {};
		IDirect3D9Ex *pD3DExObj = NULL;
		if ( SUCCEEDED( pD3D9Ex->GetCreationParameters( &cp ) ) &&
			 SUCCEEDED( pD3D9Ex->GetDirect3D( &pD3DExObj ) ) && pD3DExObj )
		{
			LUID luid = {};
			if ( SUCCEEDED( pD3DExObj->GetAdapterLUID( cp.AdapterOrdinal, &luid ) ) )
			{
				if ( !s_WinVR.hDXGILib )
					s_WinVR.hDXGILib = LoadLibraryA( "dxgi.dll" );
				PFN_CreateDXGIFactory1 pfnFactory = s_WinVR.hDXGILib
					? (PFN_CreateDXGIFactory1)GetProcAddress( s_WinVR.hDXGILib, "CreateDXGIFactory1" )
					: NULL;
				IDXGIFactory1 *pFactory = NULL;
				if ( pfnFactory && SUCCEEDED( pfnFactory( __uuidof( IDXGIFactory1 ), (void **)&pFactory ) ) && pFactory )
				{
					for ( UINT idx = 0; ; ++idx )
					{
						IDXGIAdapter1 *pCand = NULL;
						if ( FAILED( pFactory->EnumAdapters1( idx, &pCand ) ) || !pCand )
							break;
						DXGI_ADAPTER_DESC1 desc = {};
						if ( SUCCEEDED( pCand->GetDesc1( &desc ) ) &&
							 desc.AdapterLuid.LowPart == luid.LowPart &&
							 desc.AdapterLuid.HighPart == luid.HighPart )
						{
							pMatchedAdapter = pCand;
							break;
						}
						pCand->Release();
					}
					pFactory->Release();
				}
			}
			pD3DExObj->Release();
		}
		pD3D9Ex->Release();
	}

	const bool bHasMatched = ( pMatchedAdapter != NULL );
	const D3D_FEATURE_LEVEL levels[2] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1 };
	D3D_FEATURE_LEVEL chosen = D3D_FEATURE_LEVEL_11_0;
	HRESULT hr = pfnCreate(
		pMatchedAdapter,
		pMatchedAdapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE,
		NULL,
		D3D11_CREATE_DEVICE_BGRA_SUPPORT,
		levels, 2,
		D3D11_SDK_VERSION,
		&s_WinVR.pD3D11Dev,
		&chosen,
		&s_WinVR.pD3D11Ctx );

	if ( pMatchedAdapter )
		pMatchedAdapter->Release();

	if ( FAILED( hr ) || !s_WinVR.pD3D11Dev )
	{
		if ( !s_WinVR.bLoggedInitError )
		{
			VRLog( "WinVR: D3D11CreateDevice failed hr=0x%08x", (unsigned int)hr );
			s_WinVR.bLoggedInitError = true;
		}
		return false;
	}

	VRLog( "WinVR: D3D11 bridge initialized (featureLevel=0x%x matchedAdapter=%d)",
		(unsigned int)chosen, bHasMatched ? 1 : 0 );
	return true;
}

static bool WinVR_EnsureSharedEye( IDirect3DDevice9 *pD3D9, int eyeIdx, UINT w, UINT h, D3DFORMAT srcFmt )
{
	if ( !WinVR_EnsureD3D11( pD3D9 ) || w == 0 || h == 0 )
		return false;

	D3DFORMAT d3d9Fmt = D3DFMT_A8R8G8B8;
	DXGI_FORMAT dxgiFmt = DXGI_FORMAT_B8G8R8A8_UNORM;
	if ( srcFmt == D3DFMT_A8B8G8R8 || srcFmt == D3DFMT_X8B8G8R8 )
	{
		d3d9Fmt = D3DFMT_A8B8G8R8;
		dxgiFmt = DXGI_FORMAT_R8G8B8A8_UNORM;
	}

	if ( s_WinVR.pD3D9Surf[eyeIdx] && s_WinVR.pD3D11Tex[eyeIdx] &&
		 s_WinVR.nWidth[eyeIdx] == w && s_WinVR.nHeight[eyeIdx] == h && s_WinVR.nFmt[eyeIdx] == d3d9Fmt )
	{
		return true;
	}

	if ( s_WinVR.pD3D9Surf[eyeIdx] ) { s_WinVR.pD3D9Surf[eyeIdx]->Release(); s_WinVR.pD3D9Surf[eyeIdx] = NULL; }
	if ( s_WinVR.pD3D9Tex[eyeIdx] )  { s_WinVR.pD3D9Tex[eyeIdx]->Release();  s_WinVR.pD3D9Tex[eyeIdx] = NULL; }
	if ( s_WinVR.pD3D11Tex[eyeIdx] ) { s_WinVR.pD3D11Tex[eyeIdx]->Release(); s_WinVR.pD3D11Tex[eyeIdx] = NULL; }

	IDirect3DTexture9 *pTex9 = NULL;
	ID3D11Texture2D *pTex11 = NULL;

	// Path A: D3D9Ex creates shared RT texture -> D3D11 opens shared handle (preferred for StretchRect)
	HANDLE hShared = NULL;
	HRESULT hr9 = pD3D9->CreateTexture( w, h, 1, D3DUSAGE_RENDERTARGET, d3d9Fmt, D3DPOOL_DEFAULT, &pTex9, &hShared );
	if ( SUCCEEDED( hr9 ) && pTex9 && hShared )
	{
		HRESULT hr11 = s_WinVR.pD3D11Dev->OpenSharedResource( hShared, __uuidof( ID3D11Texture2D ), (void **)&pTex11 );
		if ( FAILED( hr11 ) || !pTex11 )
		{
			VRLog( "WinVR: OpenSharedResource(eye=%d) failed hr=0x%08x; trying D3D11->D3D9 fallback", eyeIdx, (unsigned int)hr11 );
			pTex9->Release();
			pTex9 = NULL;
		}
	}
	else if ( pTex9 )
	{
		pTex9->Release();
		pTex9 = NULL;
	}

	// Path B: fallback — D3D11 creates shared texture -> D3D9 opens shared handle
	if ( !pTex9 || !pTex11 )
	{
		D3D11_TEXTURE2D_DESC td = {};
		td.Width = w;
		td.Height = h;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = dxgiFmt;
		td.SampleDesc.Count = 1;
		td.Usage = D3D11_USAGE_DEFAULT;
		td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
		td.MiscFlags = D3D11_RESOURCE_MISC_SHARED;

		if ( SUCCEEDED( s_WinVR.pD3D11Dev->CreateTexture2D( &td, NULL, &pTex11 ) ) && pTex11 )
		{
			IDXGIResource *pRes = NULL;
			HANDLE hFrom11 = NULL;
			if ( SUCCEEDED( pTex11->QueryInterface( __uuidof( IDXGIResource ), (void **)&pRes ) ) && pRes )
			{
				pRes->GetSharedHandle( &hFrom11 );
				pRes->Release();
			}
			if ( hFrom11 )
			{
				hr9 = pD3D9->CreateTexture( w, h, 1, D3DUSAGE_RENDERTARGET, d3d9Fmt, D3DPOOL_DEFAULT, &pTex9, &hFrom11 );
				if ( FAILED( hr9 ) || !pTex9 )
				{
					pTex11->Release();
					pTex11 = NULL;
				}
			}
			else
			{
				pTex11->Release();
				pTex11 = NULL;
			}
		}
	}

	if ( !pTex9 || !pTex11 )
	{
		if ( pTex9 ) pTex9->Release();
		if ( pTex11 ) pTex11->Release();
		VRLog( "WinVR: Failed to create shared eye texture %d (%ux%u fmt=%u)", eyeIdx, w, h, (unsigned int)srcFmt );
		return false;
	}

	IDirect3DSurface9 *pSurf9 = NULL;
	if ( FAILED( pTex9->GetSurfaceLevel( 0, &pSurf9 ) ) || !pSurf9 )
	{
		pTex9->Release();
		pTex11->Release();
		return false;
	}

	s_WinVR.pD3D9Tex[eyeIdx] = pTex9;
	s_WinVR.pD3D9Surf[eyeIdx] = pSurf9;
	s_WinVR.pD3D11Tex[eyeIdx] = pTex11;
	s_WinVR.nWidth[eyeIdx] = w;
	s_WinVR.nHeight[eyeIdx] = h;
	s_WinVR.nFmt[eyeIdx] = d3d9Fmt;

	VRLog( "WinVR: Shared eye[%d] ready (%ux%u d3d9Fmt=%u)", eyeIdx, w, h, (unsigned int)d3d9Fmt );
	return true;
}

static bool WinVR_ReadSteamVRRuntimeDir( char *pOutDir, size_t nOutSize )
{
	if ( !pOutDir || nOutSize == 0 )
		return false;
	pOutDir[0] = '\0';

	char localAppData[MAX_PATH] = {};
	if ( GetEnvironmentVariableA( "LOCALAPPDATA", localAppData, sizeof( localAppData ) ) == 0 )
		return false;

	char vrPathFile[MAX_PATH * 2];
	V_snprintf( vrPathFile, sizeof( vrPathFile ), "%s\\openvr\\openvrpaths.vrpath", localAppData );
	FILE *f = fopen( vrPathFile, "rb" );
	if ( !f )
		return false;

	char buf[8192];
	size_t nRead = fread( buf, 1, sizeof( buf ) - 1, f );
	fclose( f );
	buf[nRead] = '\0';

	const char *pKey = strstr( buf, "\"runtime\"" );
	if ( !pKey )
		return false;
	const char *pBracket = strchr( pKey, '[' );
	if ( !pBracket )
		return false;
	const char *pQ1 = strchr( pBracket, '"' );
	if ( !pQ1 )
		return false;
	++pQ1;

	size_t outLen = 0;
	while ( *pQ1 && *pQ1 != '"' && outLen + 1 < nOutSize )
	{
		if ( *pQ1 == '\\' && ( pQ1[1] == '\\' || pQ1[1] == '/' ) )
		{
			pOutDir[outLen++] = '\\';
			pQ1 += 2;
		}
		else
		{
			pOutDir[outLen++] = *pQ1++;
		}
	}
	pOutDir[outLen] = '\0';
	return outLen > 0;
}
#else
// OpenGL FBO query for zero-copy texture submission on Linux (ToGL/OpenGL, launch with -gl)
typedef void *( *PFN_SDL_GL_GetProcAddress )( const char *proc );
typedef void ( *PFN_glGetIntegerv )( unsigned int pname, int *data );
typedef void ( *PFN_glGetFramebufferAttachmentParameteriv )( unsigned int target, unsigned int attachment, unsigned int pname, int *params );
typedef void ( *PFN_glFlush )( void );
typedef void ( *PFN_glBindFramebuffer )( unsigned int target, unsigned int framebuffer );
typedef void ( *PFN_glBlitFramebuffer )( int srcX0, int srcY0, int srcX1, int srcY1, int dstX0, int dstY0, int dstX1, int dstY1, unsigned int mask, unsigned int filter );
typedef unsigned int ( *PFN_glCheckFramebufferStatus )( unsigned int target );
typedef void ( *PFN_glReadPixels )( int x, int y, int width, int height, unsigned int format, unsigned int type, void *data );
typedef void ( *PFN_glActiveTexture )( unsigned int texture );
typedef void ( *PFN_glBindTexture )( unsigned int target, unsigned int texture );
typedef unsigned char ( *PFN_glIsEnabled )( unsigned int cap );
typedef void ( *PFN_glEnable )( unsigned int cap );
typedef void ( *PFN_glDisable )( unsigned int cap );
typedef unsigned char ( *PFN_glIsTexture )( unsigned int texture );
typedef unsigned char ( *PFN_glIsFramebuffer )( unsigned int framebuffer );
typedef void ( *PFN_glGetTexLevelParameteriv )( unsigned int target, int level, unsigned int pname, int *params );
static PFN_glGetIntegerv s_pfnGlGetIntegerv = NULL;
static PFN_glGetFramebufferAttachmentParameteriv s_pfnGlGetFBAttachmentParam = NULL;
static PFN_glFlush s_pfnGlFlush = NULL;
static PFN_glBindFramebuffer s_pfnGlBindFramebuffer = NULL;
static PFN_glBlitFramebuffer s_pfnGlBlitFramebuffer = NULL;
static PFN_glCheckFramebufferStatus s_pfnGlCheckFBStatus = NULL;
static PFN_glReadPixels s_pfnGlReadPixels = NULL;
static PFN_glActiveTexture s_pfnGlActiveTexture = NULL;
static PFN_glBindTexture s_pfnGlBindTexture = NULL;
static PFN_glIsEnabled s_pfnGlIsEnabled = NULL;
static PFN_glEnable s_pfnGlEnable = NULL;
static PFN_glDisable s_pfnGlDisable = NULL;
static PFN_glIsTexture s_pfnGlIsTexture = NULL;
static PFN_glIsFramebuffer s_pfnGlIsFramebuffer = NULL;
static PFN_glGetTexLevelParameteriv s_pfnGlGetTexLevelParameteriv = NULL;
static bool s_bGLProcsResolved = false;

static void *ResolveGLProc( const char *name )
{
	static PFN_SDL_GL_GetProcAddress s_sdlGetProc = NULL;
	static void *s_glLib = NULL;
	static bool s_init = false;
	if ( !s_init )
	{
		s_init = true;
		s_sdlGetProc = (PFN_SDL_GL_GetProcAddress)dlsym( RTLD_DEFAULT, "SDL_GL_GetProcAddress" );
		if ( !s_sdlGetProc )
		{
			void *sdlLib = dlopen( "libSDL2-2.0.so.0", RTLD_LAZY | RTLD_NOLOAD );
			if ( sdlLib )
				s_sdlGetProc = (PFN_SDL_GL_GetProcAddress)dlsym( sdlLib, "SDL_GL_GetProcAddress" );
		}
		s_glLib = dlopen( "libGL.so.1", RTLD_LAZY | RTLD_NOLOAD );
		if ( !s_glLib )
			s_glLib = dlopen( "libGL.so.1", RTLD_LAZY | RTLD_LOCAL );
		VRLog( "ResolveGLProc init: sdlGetProc=%p glLib=%p", (void *)s_sdlGetProc, s_glLib );
	}
	void *p = NULL;
	if ( s_sdlGetProc )
		p = s_sdlGetProc( name );
	if ( !p && s_glLib )
		p = dlsym( s_glLib, name );
	if ( !p )
		p = dlsym( RTLD_DEFAULT, name );
	return p;
}

static const unsigned int HL2VR_GL_VIEWPORT = 0x0BA2;
static const unsigned int HL2VR_GL_TEXTURE_2D = 0x0DE1;
static const unsigned int HL2VR_GL_SCISSOR_TEST = 0x0C11;
static const unsigned int HL2VR_GL_TEXTURE_BINDING_2D = 0x8069;
static const unsigned int HL2VR_GL_ACTIVE_TEXTURE = 0x84E0;
static const unsigned int HL2VR_GL_DRAW_FRAMEBUFFER_BINDING = 0x8CA6;
static const unsigned int HL2VR_GL_READ_FRAMEBUFFER = 0x8CA8;
static const unsigned int HL2VR_GL_DRAW_FRAMEBUFFER = 0x8CA9;
static const unsigned int HL2VR_GL_READ_FRAMEBUFFER_BINDING = 0x8CAA;
static const unsigned int HL2VR_GL_FRAMEBUFFER = 0x8D40;
static const unsigned int HL2VR_GL_COLOR_ATTACHMENT0 = 0x8CE0;
static const unsigned int HL2VR_GL_DEPTH_ATTACHMENT = 0x8D00;
static const unsigned int HL2VR_GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE = 0x8CD0;
static const unsigned int HL2VR_GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME = 0x8CD1;
static const unsigned int HL2VR_GL_COLOR_BUFFER_BIT = 0x00004000;
static const unsigned int HL2VR_GL_LINEAR = 0x2601;
static const unsigned int HL2VR_GL_TEXTURE_INTERNAL_FORMAT = 0x1003;
static const unsigned int HL2VR_GL_SRGB8_ALPHA8 = 0x8C43;

static void EnsureGLProcs()
{
	if ( s_bGLProcsResolved )
		return;
	s_bGLProcsResolved = true;
	s_pfnGlGetIntegerv = (PFN_glGetIntegerv)ResolveGLProc( "glGetIntegerv" );
	s_pfnGlGetFBAttachmentParam = (PFN_glGetFramebufferAttachmentParameteriv)ResolveGLProc( "glGetFramebufferAttachmentParameteriv" );
	s_pfnGlFlush = (PFN_glFlush)ResolveGLProc( "glFlush" );
	s_pfnGlBindFramebuffer = (PFN_glBindFramebuffer)ResolveGLProc( "glBindFramebuffer" );
	s_pfnGlBlitFramebuffer = (PFN_glBlitFramebuffer)ResolveGLProc( "glBlitFramebuffer" );
	s_pfnGlCheckFBStatus = (PFN_glCheckFramebufferStatus)ResolveGLProc( "glCheckFramebufferStatus" );
	s_pfnGlReadPixels = (PFN_glReadPixels)ResolveGLProc( "glReadPixels" );
	s_pfnGlActiveTexture = (PFN_glActiveTexture)ResolveGLProc( "glActiveTexture" );
	s_pfnGlBindTexture = (PFN_glBindTexture)ResolveGLProc( "glBindTexture" );
	s_pfnGlIsEnabled = (PFN_glIsEnabled)ResolveGLProc( "glIsEnabled" );
	s_pfnGlEnable = (PFN_glEnable)ResolveGLProc( "glEnable" );
	s_pfnGlDisable = (PFN_glDisable)ResolveGLProc( "glDisable" );
	s_pfnGlIsTexture = (PFN_glIsTexture)ResolveGLProc( "glIsTexture" );
	s_pfnGlIsFramebuffer = (PFN_glIsFramebuffer)ResolveGLProc( "glIsFramebuffer" );
	s_pfnGlGetTexLevelParameteriv = (PFN_glGetTexLevelParameteriv)ResolveGLProc( "glGetTexLevelParameteriv" );
	VRLog( "GL procs: getInt=%p getFB=%p flush=%p bindFB=%p blitFB=%p readPx=%p activeTex=%p bindTex=%p",
		(void *)s_pfnGlGetIntegerv, (void *)s_pfnGlGetFBAttachmentParam,
		(void *)s_pfnGlFlush, (void *)s_pfnGlBindFramebuffer, (void *)s_pfnGlBlitFramebuffer,
		(void *)s_pfnGlReadPixels, (void *)s_pfnGlActiveTexture, (void *)s_pfnGlBindTexture );
}
#endif

//-----------------------------------------------------------------------------
// Coordinate conversion: OpenVR (Y-up, -Z forward, meters) -> Source (Z-up, +X forward, inches)
// Basis change P: src = (-vr.z, -vr.x, vr.y), det(P) = +1
// M_src = P * M_vr * P^T
//-----------------------------------------------------------------------------
static const float kMetersToInches = 39.3700787f;

static VMatrix OpenVRMatrix34ToSource( const HmdMatrix34_t &m )
{
	const int idx[3] = { 2, 0, 1 };
	const float sgn[3] = { -1.0f, -1.0f, 1.0f };

	VMatrix out;
	out.Identity();

	for ( int r = 0; r < 3; ++r )
	{
		for ( int c = 0; c < 3; ++c )
		{
			out.m[r][c] = sgn[r] * sgn[c] * m.m[idx[r]][idx[c]];
		}
		out.m[r][3] = sgn[r] * m.m[idx[r]][3] * kMetersToInches;
	}

	return out;
}

static VMatrix OpenVRMatrix44ToSource( const HmdMatrix44_t &m )
{
	VMatrix out;
	for ( int r = 0; r < 4; ++r )
	{
		for ( int c = 0; c < 4; ++c )
		{
			out.m[r][c] = m.m[r][c];
		}
	}
	return out;
}

//-----------------------------------------------------------------------------
// Constructor / Destructor
//-----------------------------------------------------------------------------
CHl2CoopVR::CHl2CoopVR()
	: m_pOpenVRLib( NULL )
	, m_pVRSystem( NULL )
	, m_pVRCompositor( NULL )
	, m_pVROverlay( NULL )
	, m_ulLoadingOverlay( 0 )
	, m_bLoadingOverlayVisible( false )
	, m_bInLevelTransition( false )
	, m_bLevelReadyForFadeIn( false )
	, m_nPostLoadStableFrames( 0 )
	, m_bHasLastRawHmdMat( false )
	, m_bInitialized( false )
	, m_bSessionOpen( false )
	, m_bActive( false )
	, m_bForceVR( false )
	, m_nRenderWidth( 1440 )
	, m_nRenderHeight( 1600 )
	, m_flRawHmdHeightInches( 64.0f )
	, m_bHasRawHmdHeight( false )
	, m_bLastWorldHandAimValid( false )
	, m_nLastWgpErr( 0 )
	, m_bLoggedFirstSubmit( false )
	, m_bNativeSystemTable( false )
	, m_bPosesValidForFrame( false )
	, m_pMatSystem( NULL )
{
	m_nProbeCounter[0] = m_nProbeCounter[1] = 0;
	m_bProbeActive[0] = m_bProbeActive[1] = false;
	m_matMideyePose.Identity();
	memset( m_Hands, 0, sizeof( m_Hands ) );
	m_gripDevice[0] = m_gripDevice[1] = k_unTrackedDeviceIndexInvalid;
	m_hasGrip[0] = m_hasGrip[1] = false;
	m_Hands[0].matPose.Identity();
	m_Hands[1].matPose.Identity();
	m_vecLastWorldHandOrigin.Init();
	m_angLastWorldHandAngles.Init();
	m_nLastGLFbo[0] = m_nLastGLFbo[1] = 0;
	m_nLastGLTex[0] = m_nLastGLTex[1] = 0;
	m_nLastSubmitErr[0] = m_nLastSubmitErr[1] = -1;
	m_nCachedGLFbo[0] = m_nCachedGLFbo[1] = 0;
	m_nCachedGLTex[0] = m_nCachedGLTex[1] = 0;
	m_nCachedGLTexFmt[0] = m_nCachedGLTexFmt[1] = 0;
	m_pCachedEyeRT[0] = m_pCachedEyeRT[1] = NULL;
	m_bEyeSubmitted[0] = m_bEyeSubmitted[1] = false;
	m_nConsecutiveInvalidTex[0] = m_nConsecutiveInvalidTex[1] = 0;
	memset( m_aLastRawHmdMat, 0, sizeof( m_aLastRawHmdMat ) );
	m_aLastRawHmdMat[0][0] = 1.0f;
	m_aLastRawHmdMat[1][1] = 1.0f;
	m_aLastRawHmdMat[2][2] = 1.0f;
	m_aLastRawHmdMat[1][3] = 1.6f;
}

CHl2CoopVR::~CHl2CoopVR()
{
	Shutdown();
}

//-----------------------------------------------------------------------------
// OpenVR dynamic library loader
//-----------------------------------------------------------------------------
bool CHl2CoopVR::LoadOpenVRRuntime()
{
	if ( m_pOpenVRLib )
		return true;

#ifdef _WIN32
	char modDirPath[MAX_PATH * 2] = {};
	char modDirWin64Path[MAX_PATH * 2] = {};
	char clientDirPath[MAX_PATH * 2] = {};
	char steamVrRuntimePath[MAX_PATH * 2] = {};

	// 1. Check right next to client.dll (e.g. sourcemods\hl2coop_vr\bin\x64\openvr_api.dll)
	HMODULE hSelf = NULL;
	if ( GetModuleHandleExA( GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		(LPCSTR)&s_WinVRModuleAnchor, &hSelf ) && hSelf )
	{
		char selfPath[MAX_PATH * 2] = {};
		if ( GetModuleFileNameA( hSelf, selfPath, sizeof( selfPath ) ) > 0 )
		{
			char *slash = strrchr( selfPath, '\\' );
			if ( slash )
			{
				*slash = '\0';
				V_snprintf( clientDirPath, sizeof( clientDirPath ), "%s\\openvr_api.dll", selfPath );
			}
		}
	}

	// 2. Auto-discover SteamVR's own 64-bit openvr_api.dll via %LOCALAPPDATA%\openvr\openvrpaths.vrpath
	char steamVrDir[MAX_PATH * 2] = {};
	if ( WinVR_ReadSteamVRRuntimeDir( steamVrDir, sizeof( steamVrDir ) ) )
	{
		V_snprintf( steamVrRuntimePath, sizeof( steamVrRuntimePath ), "%s\\bin\\win64\\openvr_api.dll", steamVrDir );
	}

	// 3. Check relative to engine->GetGameDirectory()
	const char *pszGameDir = engine ? engine->GetGameDirectory() : NULL;
	if ( pszGameDir && pszGameDir[0] )
	{
		V_snprintf( modDirPath, sizeof( modDirPath ), "%s\\bin\\x64\\openvr_api.dll", pszGameDir );
		V_snprintf( modDirWin64Path, sizeof( modDirWin64Path ), "%s\\bin\\win64\\openvr_api.dll", pszGameDir );
	}

	const char *candidates[] = {
		clientDirPath[0] ? clientDirPath : NULL,
		steamVrRuntimePath[0] ? steamVrRuntimePath : NULL,
		modDirPath[0] ? modDirPath : NULL,
		modDirWin64Path[0] ? modDirWin64Path : NULL,
		"openvr_api.dll",
		"bin\\x64\\openvr_api.dll",
		"bin\\win64\\openvr_api.dll",
		"bin\\openvr_api.dll",
		"C:\\Program Files (x86)\\Steam\\steamapps\\common\\SteamVR\\bin\\win64\\openvr_api.dll",
		"C:\\Program Files (x86)\\Steam\\steamapps\\common\\Half-Life 2 VR\\bin\\x64\\openvr_api.dll"
	};
	for ( size_t i = 0; i < sizeof( candidates ) / sizeof( candidates[0] ); ++i )
	{
		if ( !candidates[i] )
			continue;
		m_pOpenVRLib = (void *)LoadLibraryA( candidates[i] );
		if ( m_pOpenVRLib )
		{
			Msg( "[HL2CoopVR] Loaded OpenVR runtime: %s\n", candidates[i] );
			VRLog( "Loaded OpenVR runtime: %s", candidates[i] );
			break;
		}
	}
	if ( !m_pOpenVRLib )
	{
		Warning( "[HL2CoopVR] Failed to load openvr_api.dll (checked mod bin/x64, SteamVR vrpath, and PATH)\n" );
		VRLog( "Failed to load openvr_api.dll (clientDir='%s' vrpath='%s')", clientDirPath, steamVrRuntimePath );
		return false;
	}
	s_pfnVR_InitInternal        = (PFN_VR_InitInternal)GetProcAddress( (HMODULE)m_pOpenVRLib, "VR_InitInternal" );
	s_pfnVR_ShutdownInternal    = (PFN_VR_ShutdownInternal)GetProcAddress( (HMODULE)m_pOpenVRLib, "VR_ShutdownInternal" );
	s_pfnVR_GetGenericInterface = (PFN_VR_GetGenericInterface)GetProcAddress( (HMODULE)m_pOpenVRLib, "VR_GetGenericInterface" );
	s_pfnVR_IsHmdPresent        = (PFN_VR_IsHmdPresent)GetProcAddress( (HMODULE)m_pOpenVRLib, "VR_IsHmdPresent" );
#else
	char steamVrPath[MAX_PATH] = {};
	const char *home = getenv( "HOME" );
	if ( home && home[0] )
	{
		V_snprintf( steamVrPath, sizeof( steamVrPath ), "%s/.local/share/Steam/steamapps/common/SteamVR/bin/linux64/libopenvr_api.so", home );
	}

	const char *candidates[] = {
		"libopenvr_api.so",
		"./bin/linux64/libopenvr_api.so",
		steamVrPath[0] ? steamVrPath : NULL
	};
	for ( size_t i = 0; i < sizeof( candidates ) / sizeof( candidates[0] ); ++i )
	{
		if ( !candidates[i] )
			continue;
		m_pOpenVRLib = dlopen( candidates[i], RTLD_NOW | RTLD_LOCAL );
		if ( m_pOpenVRLib )
		{
			Msg( "[HL2CoopVR] Loaded OpenVR runtime: %s\n", candidates[i] );
			break;
		}
	}
	if ( !m_pOpenVRLib )
	{
		Warning( "[HL2CoopVR] Failed to load libopenvr_api.so: %s\n", dlerror() );
		return false;
	}
	s_pfnVR_InitInternal        = (PFN_VR_InitInternal)dlsym( m_pOpenVRLib, "VR_InitInternal" );
	s_pfnVR_ShutdownInternal    = (PFN_VR_ShutdownInternal)dlsym( m_pOpenVRLib, "VR_ShutdownInternal" );
	s_pfnVR_GetGenericInterface = (PFN_VR_GetGenericInterface)dlsym( m_pOpenVRLib, "VR_GetGenericInterface" );
	s_pfnVR_IsHmdPresent        = (PFN_VR_IsHmdPresent)dlsym( m_pOpenVRLib, "VR_IsHmdPresent" );
#endif

	if ( !s_pfnVR_InitInternal || !s_pfnVR_ShutdownInternal || !s_pfnVR_GetGenericInterface )
	{
		Warning( "[HL2CoopVR] OpenVR library is missing required C API symbols.\n" );
		UnloadOpenVRRuntime();
		return false;
	}

	return true;
}

void CHl2CoopVR::UnloadOpenVRRuntime()
{
	if ( m_pOpenVRLib )
	{
#ifdef _WIN32
		FreeLibrary( (HMODULE)m_pOpenVRLib );
#else
		dlclose( m_pOpenVRLib );
#endif
		m_pOpenVRLib = NULL;
	}
	s_pfnVR_InitInternal = NULL;
	s_pfnVR_ShutdownInternal = NULL;
	s_pfnVR_GetGenericInterface = NULL;
	s_pfnVR_IsHmdPresent = NULL;
}

bool CHl2CoopVR::InitOpenVRSession()
{
	if ( m_pVRSystem && m_pVRCompositor )
		return true;

	if ( !LoadOpenVRRuntime() )
		return false;

	EVRInitError err = EVRInitError_VRInitError_None;
	s_pfnVR_InitInternal( &err, EVRApplicationType_VRApplication_Scene );
	if ( err != EVRInitError_VRInitError_None )
	{
		Warning( "[HL2CoopVR] VR_InitInternal failed with error %d\n", (int)err );
		return false;
	}

	m_gripDevice[0] = m_gripDevice[1] = k_unTrackedDeviceIndexInvalid;
	m_bSessionOpen = true;
	char ifaceBuf[128];
	V_snprintf( ifaceBuf, sizeof( ifaceBuf ), "FnTable:%s", IVRSystem_Version );
	m_pVRSystem = (VR_IVRSystem_FnTable *)s_pfnVR_GetGenericInterface( ifaceBuf, &err );
	m_bNativeSystemTable = m_pVRSystem && err == EVRInitError_VRInitError_None;
	if ( !m_bNativeSystemTable )
	{
		m_pVRSystem = (VR_IVRSystem_FnTable *)s_pfnVR_GetGenericInterface( "FnTable:IVRSystem_022", &err );
	}

	V_snprintf( ifaceBuf, sizeof( ifaceBuf ), "FnTable:%s", IVRCompositor_Version );
	m_pVRCompositor = (VR_IVRCompositor_FnTable *)s_pfnVR_GetGenericInterface( ifaceBuf, &err );
	if ( !m_pVRCompositor || err != EVRInitError_VRInitError_None )
	{
		m_pVRCompositor = (VR_IVRCompositor_FnTable *)s_pfnVR_GetGenericInterface( "FnTable:IVRCompositor_027", &err );
	}

	if ( !m_pVRSystem || !m_pVRCompositor )
	{
		Warning( "[HL2CoopVR] Failed to acquire OpenVR System/Compositor interfaces (err=%d)\n", (int)err );
		ShutdownOpenVRSession();
		return false;
	}

	// Acquire optional IVROverlay for native 90Hz HL:Alyx-style level transition cards
	V_snprintf( ifaceBuf, sizeof( ifaceBuf ), "FnTable:%s", IVROverlay_Version );
	m_pVROverlay = (VR_IVROverlay_FnTable *)s_pfnVR_GetGenericInterface( ifaceBuf, &err );
	if ( !m_pVROverlay || err != EVRInitError_VRInitError_None )
	{
		m_pVROverlay = (VR_IVROverlay_FnTable *)s_pfnVR_GetGenericInterface( "FnTable:IVROverlay_027", &err );
	}
	if ( !m_pVROverlay || err != EVRInitError_VRInitError_None )
	{
		m_pVROverlay = (VR_IVROverlay_FnTable *)s_pfnVR_GetGenericInterface( "FnTable:IVROverlay_025", &err );
	}
	if ( m_pVROverlay )
	{
		InitLoadingOverlay();
	}

	uint32_t w = 0, h = 0;
	m_pVRSystem->GetRecommendedRenderTargetSize( &w, &h );
	if ( w > 0 && h > 0 )
	{
		float scale = clamp( hl2vr_scale.GetFloat(), 0.5f, 2.0f );
		m_nRenderWidth = (uint32)( w * scale );
		m_nRenderHeight = (uint32)( h * scale );
	}

	Msg( "[HL2CoopVR] OpenVR session initialized (%ux%u per eye)\n", m_nRenderWidth, m_nRenderHeight );
	g_Hl2CoopVRInput.Init( (void *)s_pfnVR_GetGenericInterface, engine ? engine->GetGameDirectory() : NULL );
	return true;
}

void CHl2CoopVR::ShutdownOpenVRSession()
{
	// Deactivate and client shutdown can both run for the same session.
	if ( !m_bSessionOpen )
		return;
	m_bSessionOpen = false;
	ShutdownLoadingOverlay();
	if ( m_pVRCompositor && m_bInLevelTransition )
	{
		if ( m_pVRCompositor->FadeGrid )
			m_pVRCompositor->FadeGrid( 0.0f, false );
		if ( m_pVRCompositor->FadeToColor )
			m_pVRCompositor->FadeToColor( 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false );
	}
	m_bInLevelTransition = false;
	m_bLevelReadyForFadeIn = false;
	m_nPostLoadStableFrames = 0;
	g_Hl2CoopVRInput.Shutdown();
	m_pVROverlay = NULL;
	m_pVRSystem = NULL;
	m_pVRCompositor = NULL;
	if ( s_pfnVR_ShutdownInternal )
	{
		s_pfnVR_ShutdownInternal();
	}
}

//-----------------------------------------------------------------------------
// IAppSystem
//-----------------------------------------------------------------------------
bool CHl2CoopVR::Connect( CreateInterfaceFn factory )
{
	return true;
}

void CHl2CoopVR::Disconnect()
{
}

void *CHl2CoopVR::QueryInterface( const char *pInterfaceName )
{
	if ( V_stricmp( pInterfaceName, SOURCE_VIRTUAL_REALITY_INTERFACE_VERSION ) == 0 )
		return static_cast<ISourceVirtualReality *>( this );
	return NULL;
}

InitReturnVal_t CHl2CoopVR::Init()
{
	if ( m_bInitialized )
		return INIT_OK;

	LoadOpenVRRuntime();
	m_bInitialized = true;
	return INIT_OK;
}

void CHl2CoopVR::Shutdown()
{
	if ( !m_bInitialized && !m_pOpenVRLib )
		return;
	HL2VRMenu_Shutdown();
	Deactivate();
	ShutdownRenderTargets();
#ifdef _WIN32
	WinVR_Shutdown();
#endif
	ShutdownOpenVRSession();
	UnloadOpenVRRuntime();
	m_bInitialized = false;
}

//-----------------------------------------------------------------------------
// ISourceVirtualReality
//-----------------------------------------------------------------------------
bool CHl2CoopVR::ShouldRunInVR()
{
	return m_bActive && m_pVRSystem != NULL && m_pVRCompositor != NULL;
}

bool CHl2CoopVR::IsHmdConnected()
{
	if ( !m_pOpenVRLib && !LoadOpenVRRuntime() )
		return false;
	return s_pfnVR_IsHmdPresent ? s_pfnVR_IsHmdPresent() : false;
}

void CHl2CoopVR::GetViewportBounds( VREye eEye, int *pnX, int *pnY, int *pnWidth, int *pnHeight )
{
	if ( pnX ) *pnX = 0;
	if ( pnY ) *pnY = 0;
	if ( pnWidth ) *pnWidth = (int)m_nRenderWidth;
	if ( pnHeight ) *pnHeight = (int)m_nRenderHeight;
}

bool CHl2CoopVR::DoDistortionProcessing( VREye eEye )
{
	if ( !ShouldRunInVR() || !m_pMatSystem )
		return false;

	int eyeIdx = ( eEye == VREye_Left ) ? 0 : 1;

	// Enforce strict WaitGetPoses <-> Submit(L/R) pairing to avoid WgpOutOfOrder
	if ( !m_bPosesValidForFrame || m_bEyeSubmitted[eyeIdx] )
		return false;

	ITexture *pEyeRT = m_EyeColorRT[eyeIdx];
	if ( !pEyeRT || pEyeRT->IsError() )
	{
		if ( !m_bLoggedFirstSubmit )
		{
			VRLog( "DoDistortionProcessing eye=%d: pEyeRT=%p isError=%d", eyeIdx, (void *)pEyeRT, pEyeRT ? (int)pEyeRT->IsError() : -1 );
			m_bLoggedFirstSubmit = true;
		}
		return false;
	}

#ifdef _WIN32
	IDirect3DDevice9 *pD3D9 = static_cast<IDirect3DDevice9 *>( m_pMatSystem->GetD3DDevice() );
	if ( !pD3D9 )
	{
		if ( !m_bLoggedFirstSubmit )
		{
			VRLog( "WinVR: IMaterialSystem::GetD3DDevice() returned NULL" );
			m_bLoggedFirstSubmit = true;
		}
		return false;
	}

	CMatRenderContextPtr pRenderContext( m_pMatSystem );
	pRenderContext->Flush( true );
	pRenderContext->PushRenderTargetAndViewport( pEyeRT );
	pRenderContext->Flush( true );
	IDirect3DSurface9 *pSrcSurf = NULL;
	HRESULT hrRT = pD3D9->GetRenderTarget( 0, &pSrcSurf );
	pRenderContext->PopRenderTargetAndViewport();

	if ( FAILED( hrRT ) || !pSrcSurf )
	{
		if ( !m_bLoggedFirstSubmit )
		{
			VRLog( "WinVR: GetRenderTarget(0) failed hr=0x%08x", (unsigned int)hrRT );
			m_bLoggedFirstSubmit = true;
		}
		return false;
	}

	D3DSURFACE_DESC desc = {};
	pSrcSurf->GetDesc( &desc );

	bool bSubmittedOk = false;
	if ( WinVR_EnsureSharedEye( pD3D9, eyeIdx, desc.Width, desc.Height, desc.Format ) )
	{
		HRESULT hrCopy = pD3D9->StretchRect( pSrcSurf, NULL, s_WinVR.pD3D9Surf[eyeIdx], NULL, D3DTEXF_NONE );

		// Flush D3D9 GPU commands so the shared D3D11 texture has the latest frame before SteamVR reads it
		if ( s_WinVR.pEventQuery )
		{
			s_WinVR.pEventQuery->Issue( D3DISSUE_END );
			s_WinVR.pEventQuery->GetData( NULL, 0, D3DGETDATA_FLUSH );
		}

		Texture_t vrTex;
		vrTex.handle = (void *)s_WinVR.pD3D11Tex[eyeIdx];
		vrTex.eType = ETextureType_TextureType_DirectX;
		vrTex.eColorSpace = EColorSpace_ColorSpace_Auto;

		VRTextureBounds_t bounds = { 0.0f, 0.0f, 1.0f, 1.0f };
		EVREye ovrEye = ( eEye == VREye_Left ) ? EVREye_Eye_Left : EVREye_Eye_Right;
		EVRCompositorError submitErr = m_pVRCompositor->Submit( ovrEye, &vrTex, &bounds, EVRSubmitFlags_Submit_Default );

		bool bErrChanged = ( submitErr != EVRCompositorError_VRCompositorError_None && (int)submitErr != m_nLastSubmitErr[eyeIdx] );
		m_nLastSubmitErr[eyeIdx] = (int)submitErr;

		if ( submitErr == EVRCompositorError_VRCompositorError_InvalidTexture ||
			 submitErr == EVRCompositorError_VRCompositorError_TextureIsOnWrongDevice )
		{
			WinVR_ReleaseSharedEyes();
		}

		m_bEyeSubmitted[eyeIdx] = true;
		if ( eEye == VREye_Right || ( m_bEyeSubmitted[0] && m_bEyeSubmitted[1] ) )
		{
			m_bPosesValidForFrame = false;
			if ( m_bInLevelTransition )
			{
				const bool stereoReady = m_bEyeSubmitted[0] && m_bEyeSubmitted[1] &&
					m_nLastSubmitErr[0] == 0 && m_nLastSubmitErr[1] == 0;
				if ( !stereoReady || !( m_bLevelReadyForFadeIn || ( engine && engine->IsInGame() ) ) )
					m_nPostLoadStableFrames = 0;
				else if ( ++m_nPostLoadStableFrames >= 3 )
					FinishLevelTransition();
			}
		}

		// Desktop mirror of left eye after both eyes are submitted
		if ( eEye == VREye_Right && hl2vr_mirror.GetBool() && s_WinVR.pD3D9Surf[0] )
		{
			IDirect3DSurface9 *pBackBuf = NULL;
			if ( SUCCEEDED( pD3D9->GetBackBuffer( 0, 0, D3DBACKBUFFER_TYPE_MONO, &pBackBuf ) ) && pBackBuf )
			{
				pD3D9->StretchRect( s_WinVR.pD3D9Surf[0], NULL, pBackBuf, NULL, D3DTEXF_LINEAR );
				pBackBuf->Release();
			}
		}

		if ( !m_bLoggedFirstSubmit || bErrChanged )
		{
			VRLog( "WinVR Submit: eye=%d %ux%u fmt=%u copyHr=0x%08x submitErr=%d",
				eyeIdx, desc.Width, desc.Height, (unsigned int)desc.Format, (unsigned int)hrCopy, (int)submitErr );
			m_bLoggedFirstSubmit = true;
		}

		bSubmittedOk = ( submitErr == EVRCompositorError_VRCompositorError_None );
	}

	pSrcSurf->Release();
	return bSubmittedOk;
#else
	EnsureGLProcs();

	if ( s_pfnGlGetIntegerv && s_pfnGlGetFBAttachmentParam )
	{
		CMatRenderContextPtr pRenderContext( m_pMatSystem );

		int fboId = 0;
		int objType = 0;
		int glTexId = 0;

		// Resolve and cache GL FBO + texture handle once per RT lifetime to avoid
		// redundant PushRenderTargetAndViewport + double Flush(true) stalls every frame.
		// Validate cached handles with glIsFramebuffer/glIsTexture so a level change or
		// ToGL internal FBO/texture rebuild never wedges Submit() with err=102 (InvalidTexture).
		bool bCacheValid = ( m_pCachedEyeRT[eyeIdx] == pEyeRT && m_nCachedGLFbo[eyeIdx] != 0 && m_nCachedGLTex[eyeIdx] > 0 );
		if ( bCacheValid && s_pfnGlIsFramebuffer && !s_pfnGlIsFramebuffer( (unsigned int)m_nCachedGLFbo[eyeIdx] ) )
		{
			bCacheValid = false;
		}
		if ( bCacheValid && s_pfnGlIsTexture && !s_pfnGlIsTexture( (unsigned int)m_nCachedGLTex[eyeIdx] ) )
		{
			bCacheValid = false;
		}

		if ( bCacheValid )
		{
			pRenderContext->Flush( false );
			fboId = m_nCachedGLFbo[eyeIdx];
			glTexId = m_nCachedGLTex[eyeIdx];
		}
		else
		{
			if ( m_nCachedGLFbo[eyeIdx] != 0 || m_nCachedGLTex[eyeIdx] > 0 )
			{
				VRLog( "Re-resolving stale GL cache for eye=%d (old fbo=%d tex=%d)", eyeIdx, m_nCachedGLFbo[eyeIdx], m_nCachedGLTex[eyeIdx] );
			}
			m_pCachedEyeRT[eyeIdx] = NULL;
			m_nCachedGLFbo[eyeIdx] = 0;
			m_nCachedGLTex[eyeIdx] = 0;

			pRenderContext->Flush( true );
			pRenderContext->PushRenderTargetAndViewport( pEyeRT );
			pRenderContext->Flush( true );
			s_pfnGlGetIntegerv( HL2VR_GL_DRAW_FRAMEBUFFER_BINDING, &fboId );
			if ( fboId != 0 )
			{
				s_pfnGlGetFBAttachmentParam(
					HL2VR_GL_FRAMEBUFFER,
					HL2VR_GL_COLOR_ATTACHMENT0,
					HL2VR_GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE,
					&objType );
				s_pfnGlGetFBAttachmentParam(
					HL2VR_GL_FRAMEBUFFER,
					HL2VR_GL_COLOR_ATTACHMENT0,
					HL2VR_GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME,
					&glTexId );
			}
			pRenderContext->PopRenderTargetAndViewport();
			if ( fboId != 0 && glTexId > 0 )
			{
				int texInternalFmt = 0;
				if ( s_pfnGlBindTexture && s_pfnGlGetTexLevelParameteriv )
				{
					int savedTex2D = 0;
					s_pfnGlGetIntegerv( HL2VR_GL_TEXTURE_BINDING_2D, &savedTex2D );
					s_pfnGlBindTexture( HL2VR_GL_TEXTURE_2D, (unsigned int)glTexId );
					s_pfnGlGetTexLevelParameteriv( HL2VR_GL_TEXTURE_2D, 0, HL2VR_GL_TEXTURE_INTERNAL_FORMAT, &texInternalFmt );
					s_pfnGlBindTexture( HL2VR_GL_TEXTURE_2D, (unsigned int)savedTex2D );
				}
				m_pCachedEyeRT[eyeIdx] = pEyeRT;
				m_nCachedGLFbo[eyeIdx] = fboId;
				m_nCachedGLTex[eyeIdx] = glTexId;
				m_nCachedGLTexFmt[eyeIdx] = texInternalFmt;
			}
		}

		// Save GL state mutated by mirror blit and OpenVR GL->Vulkan Submit interop
		int prevDrawFbo = 0;
		int prevReadFbo = 0;
		int prevActiveTex = 0;
		int prevTex2D = 0;
		unsigned char prevScissor = 0;
		s_pfnGlGetIntegerv( HL2VR_GL_DRAW_FRAMEBUFFER_BINDING, &prevDrawFbo );
		s_pfnGlGetIntegerv( HL2VR_GL_READ_FRAMEBUFFER_BINDING, &prevReadFbo );
		s_pfnGlGetIntegerv( HL2VR_GL_ACTIVE_TEXTURE, &prevActiveTex );
		s_pfnGlGetIntegerv( HL2VR_GL_TEXTURE_BINDING_2D, &prevTex2D );
		if ( s_pfnGlIsEnabled )
		{
			prevScissor = s_pfnGlIsEnabled( HL2VR_GL_SCISSOR_TEST );
		}

		static int s_nFrameLogCounter = 0;
		bool bShouldLog = !m_bLoggedFirstSubmit || ( hl2vr_debug.GetBool() && eyeIdx == 0 && ( ( s_nFrameLogCounter + 1 ) % 180 ) == 0 );
		unsigned int fbStatus = 0;
		int depthObjType = 0;
		unsigned char px[4] = { 0, 0, 0, 0 };
		int nonBlack = 0;
		unsigned int maxRGB = 0;

		if ( bShouldLog && fboId != 0 && s_pfnGlBindFramebuffer )
		{
			s_pfnGlBindFramebuffer( HL2VR_GL_FRAMEBUFFER, (unsigned int)fboId );
			if ( s_pfnGlCheckFBStatus )
			{
				fbStatus = s_pfnGlCheckFBStatus( HL2VR_GL_FRAMEBUFFER );
			}
			s_pfnGlGetFBAttachmentParam(
				HL2VR_GL_FRAMEBUFFER,
				HL2VR_GL_DEPTH_ATTACHMENT,
				HL2VR_GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE,
				&depthObjType );
			if ( s_pfnGlReadPixels )
			{
				int rw = pEyeRT->GetActualWidth();
				int rh = pEyeRT->GetActualHeight();
				for ( int gy = 1; gy <= 3; ++gy )
				{
					for ( int gx = 1; gx <= 3; ++gx )
					{
						unsigned char sample[4] = { 0, 0, 0, 0 };
						s_pfnGlReadPixels( ( rw * gx ) / 4, ( rh * gy ) / 4, 1, 1, 0x1908 /*GL_RGBA*/, 0x1401 /*GL_UNSIGNED_BYTE*/, sample );
						if ( gx == 2 && gy == 2 )
						{
							memcpy( px, sample, 4 );
						}
						unsigned int m = ( sample[0] > sample[1] ) ? sample[0] : sample[1];
						if ( sample[2] > m ) m = sample[2];
						if ( m > maxRGB ) maxRGB = m;
						if ( m > 0 ) ++nonBlack;
					}
				}
			}
		}

		m_nLastGLFbo[eyeIdx] = fboId;
		m_nLastGLTex[eyeIdx] = glTexId;

		bool bSubmittedOk = false;
		if ( glTexId > 0 )
		{
			// Unbind FBO so glTexId is not attached to the active framebuffer during
			// SteamVR's OpenGL->Vulkan interop copy, then flush rendering commands.
			if ( s_pfnGlBindFramebuffer )
			{
				s_pfnGlBindFramebuffer( HL2VR_GL_FRAMEBUFFER, 0 );
			}
			if ( s_pfnGlFlush )
			{
				s_pfnGlFlush();
			}

			Texture_t vrTex;
			vrTex.handle = (void *)(uintptr_t)glTexId;
			vrTex.eType = ETextureType_TextureType_OpenGL;
			// If ToGL created a real GL_SRGB8_ALPHA8 surface, hardware GL_FRAMEBUFFER_SRGB
			// already encoded shaders' linear output to sRGB (ColorSpace_Auto).
			// If ToGL fell back to GL_RGBA8, pixel values are linear: pass ColorSpace_Linear
			// so SteamVR's Vulkan compositor encodes Linear->sRGB instead of double-darkening.
			vrTex.eColorSpace = ( m_nCachedGLTexFmt[eyeIdx] == (int)HL2VR_GL_SRGB8_ALPHA8 )
				? EColorSpace_ColorSpace_Auto
				: EColorSpace_ColorSpace_Linear;

			VRTextureBounds_t bounds = { 0.0f, 1.0f, 1.0f, 0.0f };
			EVREye ovrEye = ( eEye == VREye_Left ) ? EVREye_Eye_Left : EVREye_Eye_Right;
			EVRCompositorError submitErr = m_pVRCompositor->Submit( ovrEye, &vrTex, &bounds, EVRSubmitFlags_Submit_Default );

			// CRITICAL: Flush AFTER Submit so glSignalSemaphoreEXT is submitted to the
			// GPU driver immediately and vrcompositor never blocks in Flush waiting on
			// an unflushed external semaphore. Do NOT call PostPresentHandoff here;
			// Source still finishes PostRender + desktop SwapBuffers after this call.
			if ( s_pfnGlFlush )
			{
				s_pfnGlFlush();
			}

			bool bErrChanged = ( submitErr != EVRCompositorError_VRCompositorError_None && (int)submitErr != m_nLastSubmitErr[eyeIdx] );
			m_nLastSubmitErr[eyeIdx] = (int)submitErr;

			// Self-heal immediately if OpenVR reports InvalidTexture (102) or
			// TextureIsOnWrongDevice (104) after a map transition / GL FBO rebuild.
			if ( submitErr == EVRCompositorError_VRCompositorError_InvalidTexture ||
				 submitErr == EVRCompositorError_VRCompositorError_TextureIsOnWrongDevice )
			{
				m_pCachedEyeRT[eyeIdx] = NULL;
				m_nCachedGLFbo[eyeIdx] = 0;
				m_nCachedGLTex[eyeIdx] = 0;
				m_nLastGLFbo[eyeIdx] = 0;
				m_nLastGLTex[eyeIdx] = 0;
				++m_nConsecutiveInvalidTex[eyeIdx];

				// If re-resolving the GL handle still fails twice in a row (e.g. ToGL
				// deleted the backing texture on level change), recreate the VR RTs cleanly.
				if ( m_nConsecutiveInvalidTex[eyeIdx] == 3 && m_pMatSystem )
				{
					VRLog( "Persistent Submit err=%d on eye=%d -> forcing VR RT recreate", (int)submitErr, eyeIdx );
					ShutdownRenderTargets();
					CreateRenderTargets( m_pMatSystem );
				}
			}
			else if ( submitErr == EVRCompositorError_VRCompositorError_None )
			{
				m_nConsecutiveInvalidTex[eyeIdx] = 0;
			}

			m_bEyeSubmitted[eyeIdx] = true;
			if ( eEye == VREye_Right || ( m_bEyeSubmitted[0] && m_bEyeSubmitted[1] ) )
			{
				m_bPosesValidForFrame = false;
				if ( m_bInLevelTransition )
				{
					const bool stereoReady = m_bEyeSubmitted[0] && m_bEyeSubmitted[1] &&
						m_nLastSubmitErr[0] == 0 && m_nLastSubmitErr[1] == 0;
					if ( !stereoReady || !( m_bLevelReadyForFadeIn || ( engine && engine->IsInGame() ) ) )
						m_nPostLoadStableFrames = 0;
					else if ( ++m_nPostLoadStableFrames >= 3 )
						FinishLevelTransition();
				}
			}

			// Mirror left eye onto desktop window AFTER both eyes have been submitted & flushed
			// to SteamVR so the HMD presentation path is never delayed by the desktop blit.
			if ( eEye == VREye_Right && hl2vr_mirror.GetBool()
				&& m_nLastGLFbo[0] != 0 && m_EyeColorRT[0].IsValid() && !m_EyeColorRT[0]->IsError()
				&& s_pfnGlBindFramebuffer && s_pfnGlBlitFramebuffer )
			{
				int winW = 0, winH = 0;
				m_pMatSystem->GetBackBufferDimensions( winW, winH );
				if ( winW > 0 && winH > 0 )
				{
					if ( prevScissor && s_pfnGlDisable )
					{
						s_pfnGlDisable( HL2VR_GL_SCISSOR_TEST );
					}
					s_pfnGlBindFramebuffer( HL2VR_GL_READ_FRAMEBUFFER, (unsigned int)m_nLastGLFbo[0] );
					s_pfnGlBindFramebuffer( HL2VR_GL_DRAW_FRAMEBUFFER, 0 );
					s_pfnGlBlitFramebuffer(
						0, 0, m_EyeColorRT[0]->GetActualWidth(), m_EyeColorRT[0]->GetActualHeight(),
						0, 0, winW, winH,
						HL2VR_GL_COLOR_BUFFER_BIT, HL2VR_GL_LINEAR );
					if ( prevScissor && s_pfnGlEnable )
					{
						s_pfnGlEnable( HL2VR_GL_SCISSOR_TEST );
					}
				}
			}

			if ( eyeIdx == 0 )
			{
				++s_nFrameLogCounter;
			}
			if ( bShouldLog || bErrChanged )
			{
				Vector hmdPos = m_matMideyePose.GetTranslation();
				VRLog( "Submit[%d]: eye=%d rt=%dx%d fbo=%d fbStatus=0x%x tex=%d texFmt=0x%x cs=%d depthType=0x%x centerRGBA=(%u,%u,%u,%u) nonBlack=%d/9 maxRGB=%u ingame=%d gameUI=%d hmd=(%.1f,%.1f,%.1f) err=%d",
					s_nFrameLogCounter, eyeIdx, pEyeRT->GetActualWidth(), pEyeRT->GetActualHeight(), fboId, fbStatus, glTexId, m_nCachedGLTexFmt[eyeIdx], (int)vrTex.eColorSpace, depthObjType,
					px[0], px[1], px[2], px[3], nonBlack, maxRGB,
					engine ? (int)engine->IsInGame() : -1,
					enginevgui ? (int)enginevgui->IsGameUIVisible() : -1,
					hmdPos.x, hmdPos.y, hmdPos.z, (int)submitErr );
				m_bLoggedFirstSubmit = true;
			}

			bSubmittedOk = ( submitErr == EVRCompositorError_VRCompositorError_None );
		}
		else if ( !m_bLoggedFirstSubmit )
		{
			VRLog( "OpenGL FBO/Tex NOT bound: eye=%d rt=%dx%d fbo=%d objType=0x%x tex=%d",
				eyeIdx, pEyeRT->GetActualWidth(), pEyeRT->GetActualHeight(), fboId, objType, glTexId );
			Warning( "[HL2CoopVR] OpenGL FBO/Texture not bound (fbo=%d, tex=%d). Make sure to launch with -gl and mat_queue_mode 0!\n", fboId, glTexId );
			m_bLoggedFirstSubmit = true;
		}

		// Restore GL state so ToGL's cached bindings stay synchronized
		if ( s_pfnGlActiveTexture && prevActiveTex != 0 )
		{
			s_pfnGlActiveTexture( (unsigned int)prevActiveTex );
		}
		if ( s_pfnGlBindTexture )
		{
			s_pfnGlBindTexture( HL2VR_GL_TEXTURE_2D, (unsigned int)prevTex2D );
		}
		if ( s_pfnGlBindFramebuffer )
		{
			s_pfnGlBindFramebuffer( HL2VR_GL_DRAW_FRAMEBUFFER, (unsigned int)prevDrawFbo );
			s_pfnGlBindFramebuffer( HL2VR_GL_READ_FRAMEBUFFER, (unsigned int)prevReadFbo );
		}

		return bSubmittedOk;
	}
#endif

	return false;
}

bool CHl2CoopVR::CompositeHud( VREye eEye, float ndcHudBounds[4], bool bDoUndistort, bool bBlackout, bool bTranslucent )
{
	return false;
}

VMatrix CHl2CoopVR::GetMideyePose()
{
	return m_matMideyePose;
}

// Query the rigid grip attachment once per controller, not once per eye.
// Keep the gameplay pose (aim, movement and networking) in the raw frame.
void CHl2CoopVR::ResolveGrip( HL2VRHand_t hand, uint32 deviceIndex )
{
	m_gripDevice[hand] = deviceIndex;
	m_hasGrip[hand] = false;
	if ( !m_bNativeSystemTable || !s_pfnVR_GetGenericInterface )
		return;

	char model[256] = {};
	ETrackedPropertyError propErr;
	uint32 length = m_pVRSystem->GetStringTrackedDeviceProperty( deviceIndex,
		ETrackedDeviceProperty_Prop_RenderModelName_String, model, sizeof( model ), &propErr );
	if ( propErr != ETrackedPropertyError_TrackedProp_Success || length <= 1 || length > sizeof( model ) )
		return;

	EVRInitError err = EVRInitError_VRInitError_None;
	char iface[128];
	V_snprintf( iface, sizeof( iface ), "FnTable:%s", IVRRenderModels_Version );
	VR_IVRRenderModels_FnTable *models = (VR_IVRRenderModels_FnTable *)s_pfnVR_GetGenericInterface( iface, &err );
	if ( !models || err != EVRInitError_VRInitError_None || !models->GetComponentState )
		return;

	VRControllerState_t buttons = {};
	RenderModel_ControllerMode_State_t mode = {};
	RenderModel_ComponentState_t grip = {};
	char component[] = "handgrip";
	if ( !models->GetComponentState( model, component, &buttons, &mode, &grip ) )
	{
		VRLog( "No handgrip attachment for %s, using tracked pose", model );
		return;
	}

	VMatrix pose = OpenVRMatrix34ToSource( grip.mTrackingToComponentLocal );
	const Vector pos = pose.GetTranslation();
	if ( !pos.IsValid() || pos.LengthSqr() > 16.0f * 16.0f || !pose.IsRotationMatrix() )
		return;
	m_questPad[hand] = V_stristr( model, "oculus_quest_plus_controller_" ) ||
		V_stristr( model, "oculus_quest2_controller_" );
	m_rawFromGrip[hand] = pose;
	m_hasGrip[hand] = true;
	VRLog( "Handgrip %s: %.2f %.2f %.2f", model, pos.x, pos.y, pos.z );
}

bool CHl2CoopVR::GetGripTransform( HL2VRHand_t hand, VMatrix &rawFromGrip ) const
{
	if ( !m_hasGrip[hand] )
	{
		rawFromGrip.Identity();
		return false;
	}
	// The tangent of the Quest 2 / Touch Plus thumbstick deck points
	// ~35 degrees down in Source's tracked frame. Keep the grip centre.
	if ( m_questPad[hand] && hl2vr_quest_pad.GetBool() )
		rawFromGrip.SetupMatrixOrgAngles( m_rawFromGrip[hand].GetTranslation(),
			QAngle( hl2vr_quest_pad_pitch.GetFloat(), 0, 0 ) );
	else
		rawFromGrip = m_rawFromGrip[hand];
	return true;
}

void CHl2CoopVR::UpdateControllerHand( HL2VRHand_t hand, uint32 deviceIndex, const void *pTrackedPosesPtr )
{
	HL2VRHandState_t &state = m_Hands[hand];
	state.bValid = false;

	if ( !m_pVRSystem || deviceIndex >= k_unMaxTrackedDeviceCount )
		return;

	const TrackedDevicePose_t *poses = (const TrackedDevicePose_t *)pTrackedPosesPtr;
	const TrackedDevicePose_t &pose = poses[deviceIndex];
	if ( !pose.bDeviceIsConnected || !pose.bPoseIsValid )
		return;

	if ( m_gripDevice[hand] != deviceIndex )
		ResolveGrip( hand, deviceIndex );

	state.matPose = OpenVRMatrix34ToSource( pose.mDeviceToAbsoluteTracking );
	state.matPose.m[2][3] -= GetEyeHeightSubtractInches();
	state.vecOrigin = state.matPose.GetTranslation();
	MatrixAngles( state.matPose.As3x4(), state.angAngles );
	state.bValid = true;

	VRControllerState_t ctrlState;
	memset( &ctrlState, 0, sizeof( ctrlState ) );
	if ( m_pVRSystem->GetControllerState( deviceIndex, &ctrlState, sizeof( ctrlState ) ) )
	{
		state.ulButtonsPressed = ctrlState.ulButtonPressed;
		// Axis 0 is usually touchpad/thumbstick, axis 1 is trigger, axis 2 can be thumbstick on some bindings
		float sx = ctrlState.rAxis[0].x;
		float sy = ctrlState.rAxis[0].y;
		if ( fabsf( sx ) < 0.01f && fabsf( sy ) < 0.01f && ( fabsf( ctrlState.rAxis[2].x ) > 0.01f || fabsf( ctrlState.rAxis[2].y ) > 0.01f ) )
		{
			sx = ctrlState.rAxis[2].x;
			sy = ctrlState.rAxis[2].y;
		}
		state.flThumbstickX = sx;
		state.flThumbstickY = sy;
		state.flTrigger = ctrlState.rAxis[1].x;
	}
}

bool CHl2CoopVR::SampleTrackingState( float PlayerGameFov, float fPredictionSeconds )
{
	if ( !ShouldRunInVR() )
		return false;

	// Avoid duplicate WaitGetPoses calls within the same frame (e.g. SetUpViews + DrawMainMenu)
	if ( m_bPosesValidForFrame && !m_bEyeSubmitted[0] && !m_bEyeSubmitted[1] )
		return true;

	TrackedDevicePose_t poses[k_unMaxTrackedDeviceCount];
	memset( poses, 0, sizeof( poses ) );

	EVRCompositorError compErr = m_pVRCompositor->WaitGetPoses( poses, k_unMaxTrackedDeviceCount, NULL, 0 );
	if ( compErr != EVRCompositorError_VRCompositorError_None )
	{
		if ( (int)compErr != m_nLastWgpErr )
		{
			VRLog( "WaitGetPoses error: %d", (int)compErr );
			m_nLastWgpErr = (int)compErr;
		}
		m_bPosesValidForFrame = false;
		return false;
	}

	m_nLastWgpErr = 0;
	m_bPosesValidForFrame = true;
	m_bEyeSubmitted[0] = m_bEyeSubmitted[1] = false;

	if ( poses[k_unTrackedDeviceIndex_Hmd].bPoseIsValid )
	{
		memcpy( m_aLastRawHmdMat, poses[k_unTrackedDeviceIndex_Hmd].mDeviceToAbsoluteTracking.m, sizeof( m_aLastRawHmdMat ) );
		m_bHasLastRawHmdMat = true;
		m_matMideyePose = OpenVRMatrix34ToSource( poses[k_unTrackedDeviceIndex_Hmd].mDeviceToAbsoluteTracking );
		m_flRawHmdHeightInches = m_matMideyePose.m[2][3];
		m_bHasRawHmdHeight = true;
		// OpenVR Standing universe has Z=0 on the floor (~64in below eyes), whereas
		// CClientVirtualReality adds GetMideyePose() relative to player EyePosition() (Z=64in).
		// Subtract (128 - hl2vr_eye_height_inches):
		//   at default 64in -> subtracts 64in -> 1:1 true real-world height!
		//   increasing hl2vr_eye_height_inches (+) raises the camera; decreasing (-) lowers it.
		m_matMideyePose.m[2][3] -= GetEyeHeightSubtractInches();
	}

	// Pump SteamVR events each frame so controller driver/binding changes (e.g. Steam Link) take effect
	if ( m_pVRSystem && m_pVRSystem->PollNextEvent )
	{
		VREvent_t vrEvent;
		int nMaxEvents = 16;
		while ( nMaxEvents-- > 0 && m_pVRSystem->PollNextEvent( &vrEvent, sizeof( vrEvent ) ) )
		{
			if ( vrEvent.eventType == EVREventType_VREvent_TrackedDeviceActivated ||
				 vrEvent.eventType == EVREventType_VREvent_TrackedDeviceUpdated )
			{
				for ( int i = 0; i < HL2VR_HAND_COUNT; ++i )
					if ( m_gripDevice[i] == vrEvent.trackedDeviceIndex )
						m_gripDevice[i] = k_unTrackedDeviceIndexInvalid;
			}
		}
	}

	uint32 leftIdx  = m_pVRSystem->GetTrackedDeviceIndexForControllerRole( ETrackedControllerRole_TrackedControllerRole_LeftHand );
	uint32 rightIdx = m_pVRSystem->GetTrackedDeviceIndexForControllerRole( ETrackedControllerRole_TrackedControllerRole_RightHand );
	UpdateControllerHand( HL2VR_HAND_LEFT, leftIdx, poses );
	UpdateControllerHand( HL2VR_HAND_RIGHT, rightIdx, poses );

	g_Hl2CoopVRInput.Update( gpGlobals ? gpGlobals->frametime : 0.011f, &m_Hands[HL2VR_HAND_LEFT], &m_Hands[HL2VR_HAND_RIGHT] );

	return true;
}

bool CHl2CoopVR::IsSteamVRDrawingControllers() const
{
	// Do not call a newer interface slot through the legacy IVRSystem_022 fallback.
	return m_bNativeSystemTable && m_pVRSystem && m_pVRSystem->IsSteamVRDrawingControllers &&
		m_pVRSystem->IsSteamVRDrawingControllers();
}

bool CHl2CoopVR::GetWorldHandTransform( HL2VRHand_t hand, const VMatrix &worldFromMidEye, VMatrix &outWorldFromHand, bool alignPalm ) const
{
	if ( !hl2vr_hand_aim.GetBool() || !m_Hands[hand].bValid )
		return false;

	VMatrix hmdFromPlayspace = m_matMideyePose.InverseTR();
	VMatrix worldFromPlayspace = worldFromMidEye * hmdFromPlayspace;
	outWorldFromHand = worldFromPlayspace * m_Hands[hand].matPose;

	// Return the tracked grip before applying either hand's aim correction.
	if ( !alignPalm )
		return true;

	if ( hand == HL2VR_HAND_LEFT )
	{
		VMatrix correction;
		correction.SetupMatrixOrgAngles( vec3_origin, QAngle( hl2vr_left_pitch.GetFloat(),
			hl2vr_left_yaw.GetFloat(), hl2vr_left_roll.GetFloat() ) );
		outWorldFromHand = outWorldFromHand * correction;
		return true;
	}

	// Apply ergonomic weapon grip pitch alignment
	float pitchOff = hl2vr_hand_pitch_offset.GetFloat();
	if ( fabsf( pitchOff ) > 0.01f )
	{
		VMatrix matPitch;
		matPitch.SetupMatrixOrgAngles( vec3_origin, QAngle( pitchOff, 0.0f, 0.0f ) );
		outWorldFromHand = outWorldFromHand * matPitch;
	}
	return true;
}

void CHl2CoopVR::SetLastWorldHandAim( const Vector &origin, const QAngle &angles, bool bValid )
{
	m_bLastWorldHandAimValid = bValid;
	m_vecLastWorldHandOrigin = origin;
	m_angLastWorldHandAngles = angles;
}

bool CHl2CoopVR::GetLastWorldHandAim( Vector &outOrigin, QAngle &outAngles ) const
{
	if ( !m_bLastWorldHandAimValid || !hl2vr_hand_aim.GetBool() )
		return false;
	outOrigin = m_vecLastWorldHandOrigin;
	outAngles = m_angLastWorldHandAngles;
	return true;
}

void CHl2CoopVR::ApplyControllerInput( float frametime, CUserCmd *cmd )
{
	if ( !ShouldRunInVR() || !cmd )
		return;

	bool bMenuOpen = ( enginevgui && enginevgui->IsGameUIVisible() );
	g_Hl2CoopVRInput.ApplyToUserCmd( frametime, cmd, bMenuOpen );
}

bool CHl2CoopVR::GetDisplayBounds( VRRect_t *pRect )
{
	if ( !pRect )
		return false;
	pRect->nX = 0;
	pRect->nY = 0;
	pRect->nWidth = (int32)m_nRenderWidth;
	pRect->nHeight = (int32)m_nRenderHeight;
	return true;
}

bool CHl2CoopVR::GetEyeProjectionMatrix( VMatrix *pResult, VREye eEye, float zNear, float zFar, float fovScale )
{
	if ( !pResult || !m_pVRSystem )
		return false;

	EVREye ovrEye = ( eEye == VREye_Left ) ? EVREye_Eye_Left : EVREye_Eye_Right;
	float pfLeft = -1.0f, pfRight = 1.0f, pfTop = -1.0f, pfBottom = 1.0f;
	m_pVRSystem->GetProjectionRaw( ovrEye, &pfLeft, &pfRight, &pfTop, &pfBottom );

	// Use OpenVR's GetProjectionMatrix directly so off-center optical axis (especially m[1][2]
	// vertical asymmetry on Quest 3S: -0.0352 vs +0.0352) matches the HMD distortion mesh.
	bool bUsedOvr = false;
	if ( m_pVRSystem->GetProjectionMatrix )
	{
		HmdMatrix44_t ovrP = m_pVRSystem->GetProjectionMatrix( ovrEye, zNear, zFar );
		for ( int r = 0; r < 4; ++r )
		{
			for ( int c = 0; c < 4; ++c )
			{
				pResult->m[r][c] = ovrP.m[r][c];
			}
		}
		bUsedOvr = true;
	}
	else
	{
		float idx = 1.0f / ( pfRight - pfLeft );
		float idy = 1.0f / ( pfBottom - pfTop );
		pResult->Init(
			2.0f * idx, 0.0f,       ( pfLeft + pfRight ) * idx, 0.0f,
			0.0f,       2.0f * idy, ( pfBottom + pfTop ) * idy, 0.0f,
			0.0f,       0.0f,       0.0f,                       0.0f,
			0.0f,       0.0f,      -1.0f,                       0.0f );
	}

	if ( fovScale > 0.0f && fabsf( fovScale - 1.0f ) > 0.001f )
	{
		pResult->m[0][0] *= fovScale;
		pResult->m[1][1] *= fovScale;
	}

	if ( hl2vr_flip_proj_x.GetBool() )
		pResult->m[0][2] = -pResult->m[0][2];
	if ( hl2vr_flip_proj_y.GetBool() )
		pResult->m[1][2] = -pResult->m[1][2];

	MatrixBuildPerspectiveZRange( *pResult, zNear, zFar );

	static bool s_bLoggedProj[2] = { false, false };
	const int eyeIdx = ( eEye == VREye_Left ) ? 0 : 1;
	if ( !s_bLoggedProj[eyeIdx] )
	{
		s_bLoggedProj[eyeIdx] = true;
		VRLog( "GetEyeProjectionMatrix[eye=%d]: src=%s raw=(%.3f, %.3f, %.3f, %.3f) zNear=%.2f zFar=%.1f mat=(m00=%.4f m02=%.4f m11=%.4f m12=%.4f m22=%.4f m23=%.3f m32=%.1f)",
			eyeIdx, bUsedOvr ? "ovr" : "raw", pfLeft, pfRight, pfTop, pfBottom, zNear, zFar,
			pResult->m[0][0], pResult->m[0][2], pResult->m[1][1], pResult->m[1][2], pResult->m[2][2], pResult->m[2][3], pResult->m[3][2] );
	}
	return true;
}

VMatrix CHl2CoopVR::GetMidEyeFromEye( VREye eEye )
{
	if ( !m_pVRSystem )
	{
		VMatrix id;
		id.Identity();
		return id;
	}
	EVREye ovrEye = ( eEye == VREye_Left ) ? EVREye_Eye_Left : EVREye_Eye_Right;
	HmdMatrix34_t eyeToHead = m_pVRSystem->GetEyeToHeadTransform( ovrEye );
	return OpenVRMatrix34ToSource( eyeToHead );
}

int CHl2CoopVR::GetVRModeAdapter()
{
	return 0;
}

bool CHl2CoopVR::WillDriftInYaw()
{
	return false;
}

void CHl2CoopVR::CreateRenderTargets( IMaterialSystem *pMaterialSystem )
{
	if ( !pMaterialSystem )
		return;

	m_pMatSystem = pMaterialSystem;
	if ( m_EyeColorRT[0].IsValid() && m_EyeColorRT[1].IsValid() && m_HudRT.IsValid() )
		return;

	// Query HMD resolution early if OpenVR is available, otherwise use sensible default
	if ( !m_pVRSystem && ( CommandLine()->CheckParm( "-hl2vr" ) || CommandLine()->CheckParm( "-vr" ) ) )
	{
		InitOpenVRSession();
	}
	if ( m_pVRSystem )
	{
		uint32_t w = 0, h = 0;
		m_pVRSystem->GetRecommendedRenderTargetSize( &w, &h );
		if ( w > 0 && h > 0 )
		{
			float scale = clamp( hl2vr_scale.GetFloat(), 0.5f, 2.0f );
			m_nRenderWidth = (uint32)( w * scale );
			m_nRenderHeight = (uint32)( h * scale );
		}
	}

	m_nCachedGLFbo[0] = m_nCachedGLFbo[1] = 0;
	m_nCachedGLTex[0] = m_nCachedGLTex[1] = 0;
	m_nCachedGLTexFmt[0] = m_nCachedGLTexFmt[1] = 0;
	m_pCachedEyeRT[0] = m_pCachedEyeRT[1] = NULL;

	const char *rtNames[2] = { "_rt_hl2vr_left", "_rt_hl2vr_right" };
	for ( int i = 0; i < 2; ++i )
	{
		// Use MATERIAL_RT_DEPTH_SEPARATE so materialsystem allocates a native
		// renderable depth-stencil surface matching the eye RT dimensions in
		// m_pTextureHandles[1] (works cleanly on both ToGL/OpenGL and D3D9).
		// Include TEXTUREFLAGS_SRGB so ToGL/D3D9 allocates GL_SRGB8_ALPHA8 and
		// honors Source shaders' SRGBWriteEnable (prevents dark linear-in-sRGB image).
		m_EyeColorRT[i].Init( pMaterialSystem->CreateNamedRenderTargetTextureEx2(
			rtNames[i],
			(int)m_nRenderWidth,
			(int)m_nRenderHeight,
			RT_SIZE_LITERAL,
			IMAGE_FORMAT_RGBA8888,
			MATERIAL_RT_DEPTH_SEPARATE,
			TEXTUREFLAGS_RENDERTARGET | TEXTUREFLAGS_SRGB | TEXTUREFLAGS_CLAMPS | TEXTUREFLAGS_CLAMPT | TEXTUREFLAGS_NOMIP,
			0 ) );
	}

	// In-world HUD/menu target. vgui/inworldui*.vmt use $basetexture _rt_gui; if it does not
	// exist the quad shows the pink/black error texture. 4:3 matches ForceScreenSizeOverride(640,480).
	m_HudRT.Init( pMaterialSystem->CreateNamedRenderTargetTextureEx2(
		"_rt_gui",
		1024,
		768,
		RT_SIZE_LITERAL,
		IMAGE_FORMAT_RGBA8888,
		MATERIAL_RT_DEPTH_SEPARATE,
		TEXTUREFLAGS_RENDERTARGET | TEXTUREFLAGS_CLAMPS | TEXTUREFLAGS_CLAMPT | TEXTUREFLAGS_NOMIP,
		0 ) );

	HL2VRScope_CreateRenderTarget( pMaterialSystem );

	VRLog( "CreateRenderTargets(%ux%u): eye0=%p(err=%d) eye1=%p(err=%d) hud=%p(err=%d,%dx%d)",
		m_nRenderWidth, m_nRenderHeight,
		(void *)(ITexture *)m_EyeColorRT[0], m_EyeColorRT[0].IsValid() ? (int)m_EyeColorRT[0]->IsError() : -1,
		(void *)(ITexture *)m_EyeColorRT[1], m_EyeColorRT[1].IsValid() ? (int)m_EyeColorRT[1]->IsError() : -1,
		(void *)(ITexture *)m_HudRT, m_HudRT.IsValid() ? (int)m_HudRT->IsError() : -1,
		m_HudRT.IsValid() ? m_HudRT->GetActualWidth() : 0,
		m_HudRT.IsValid() ? m_HudRT->GetActualHeight() : 0 );
}

void CHl2CoopVR::InvalidateGLCache()
{
#ifdef _WIN32
	WinVR_ReleaseSharedEyes();
#endif
	m_nCachedGLFbo[0] = m_nCachedGLFbo[1] = 0;
	m_nCachedGLTex[0] = m_nCachedGLTex[1] = 0;
	m_nCachedGLTexFmt[0] = m_nCachedGLTexFmt[1] = 0;
	m_pCachedEyeRT[0] = m_pCachedEyeRT[1] = NULL;
	m_nLastGLFbo[0] = m_nLastGLFbo[1] = 0;
	m_nLastGLTex[0] = m_nLastGLTex[1] = 0;
	m_nConsecutiveInvalidTex[0] = m_nConsecutiveInvalidTex[1] = 0;
}

//-----------------------------------------------------------------------------
// HL:Alyx-style native 90Hz OpenVR level-transition fade & 3D loading card
//-----------------------------------------------------------------------------
static float DistToSegment2D( float px, float py, float ax, float ay, float bx, float by )
{
	float vx = bx - ax, vy = by - ay;
	float wx = px - ax, wy = py - ay;
	float c1 = vx * wx + vy * wy;
	if ( c1 <= 0.0f )
		return sqrtf( wx * wx + wy * wy );
	float c2 = vx * vx + vy * vy;
	if ( c2 <= c1 )
		return sqrtf( ( px - bx ) * ( px - bx ) + ( py - by ) * ( py - by ) );
	float t = c1 / c2;
	float dx = px - ( ax + t * vx );
	float dy = py - ( ay + t * vy );
	return sqrtf( dx * dx + dy * dy );
}

static void BlitGlyph5x7( unsigned char *rgba, int w, int h, int x0, int y0, int scale, char ch,
	unsigned char r, unsigned char g, unsigned char b, unsigned char a )
{
	static const struct { char c; unsigned char rows[7]; } kFont[] = {
		{ 'A', { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 } },
		{ 'C', { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E } },
		{ 'D', { 0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E } },
		{ 'E', { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F } },
		{ 'F', { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10 } },
		{ 'G', { 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0E } },
		{ 'H', { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 } },
		{ 'I', { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E } },
		{ 'L', { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F } },
		{ 'N', { 0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11 } },
		{ 'O', { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E } },
		{ 'P', { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10 } },
		{ 'R', { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 } },
		{ 'S', { 0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E } },
		{ 'T', { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 } },
		{ 'V', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04 } },
		{ 'X', { 0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11 } },
		{ '2', { 0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F } },
		{ '-', { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 } },
		{ '.', { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C } },
	};
	const unsigned char *rows = NULL;
	for ( size_t i = 0; i < sizeof( kFont ) / sizeof( kFont[0] ); ++i )
	{
		if ( kFont[i].c == ch ) { rows = kFont[i].rows; break; }
	}
	if ( !rows )
		return;

	for ( int ry = 0; ry < 7; ++ry )
	{
		for ( int rx = 0; rx < 5; ++rx )
		{
			if ( !( rows[ry] & ( 1u << ( 4 - rx ) ) ) )
				continue;
			for ( int sy = 0; sy < scale; ++sy )
			{
				int py = y0 + ry * scale + sy;
				if ( py < 0 || py >= h ) continue;
				for ( int sx = 0; sx < scale; ++sx )
				{
					int px = x0 + rx * scale + sx;
					if ( px < 0 || px >= w ) continue;
					unsigned char *dst = &rgba[( py * w + px ) * 4];
					float fa = a / 255.0f;
					dst[0] = (unsigned char)clamp( dst[0] * ( 1.0f - fa ) + r * fa, 0.0f, 255.0f );
					dst[1] = (unsigned char)clamp( dst[1] * ( 1.0f - fa ) + g * fa, 0.0f, 255.0f );
					dst[2] = (unsigned char)clamp( dst[2] * ( 1.0f - fa ) + b * fa, 0.0f, 255.0f );
					dst[3] = (unsigned char)Max( (int)dst[3], (int)a );
				}
			}
		}
	}
}

static void BlitText5x7( unsigned char *rgba, int w, int h, int x0, int y0, int scale, const char *psz,
	unsigned char r, unsigned char g, unsigned char b, unsigned char a )
{
	int x = x0;
	for ( const char *p = psz; *p; ++p )
	{
		if ( *p != ' ' )
			BlitGlyph5x7( rgba, w, h, x, y0, scale, *p, r, g, b, a );
		x += 6 * scale;
	}
}

void CHl2CoopVR::InitLoadingOverlay()
{
	if ( !m_pVROverlay || !m_pVROverlay->CreateOverlay || m_ulLoadingOverlay != 0 )
		return;

	VROverlayHandle_t hOverlay = 0;
	EVROverlayError err = m_pVROverlay->CreateOverlay(
		const_cast<char *>( "hl2coop_vr.loading_card" ),
		const_cast<char *>( "HL2 Co-op VR Loading" ),
		&hOverlay );
	if ( err != EVROverlayError_VROverlayError_None || hOverlay == 0 )
	{
		VRLog( "InitLoadingOverlay: CreateOverlay failed (err=%d)", (int)err );
		return;
	}

	m_ulLoadingOverlay = (uint64)hOverlay;
	m_bLoadingOverlayVisible = false;

	if ( m_pVROverlay->SetOverlayWidthInMeters )
		m_pVROverlay->SetOverlayWidthInMeters( hOverlay, 1.35f );
	if ( m_pVROverlay->SetOverlayAlpha )
		m_pVROverlay->SetOverlayAlpha( hOverlay, 0.96f );

	// Generate sleek 768x320 HL:Alyx-inspired glass loading card in memory
	const int kW = 768;
	const int kH = 320;
	unsigned char *buf = (unsigned char *)malloc( kW * kH * 4 );
	if ( buf )
	{
		const float cx = 148.0f, cy = 160.0f;
		for ( int y = 0; y < kH; ++y )
		{
			for ( int x = 0; x < kW; ++x )
			{
				// Rounded card SDF
				float rx = fabsf( (float)x - kW * 0.5f ) - ( kW * 0.5f - 22.0f );
				float ry = fabsf( (float)y - kH * 0.5f ) - ( kH * 0.5f - 22.0f );
				float outD = sqrtf( Max( rx, 0.0f ) * Max( rx, 0.0f ) + Max( ry, 0.0f ) * Max( ry, 0.0f ) ) + Min( Max( rx, ry ), 0.0f ) - 18.0f;

				unsigned char *px = &buf[( y * kW + x ) * 4];
				if ( outD > 1.5f )
				{
					px[0] = px[1] = px[2] = px[3] = 0;
					continue;
				}

				float cardCov = clamp( 0.5f - outD, 0.0f, 1.0f );
				float fy = (float)y / (float)kH;
				float r = 11.0f + 10.0f * ( 1.0f - fy );
				float g = 16.0f + 14.0f * ( 1.0f - fy );
				float b = 26.0f + 18.0f * ( 1.0f - fy );
				float a = 232.0f * cardCov;

				// Subtle radial amber glow behind Lambda emblem
				float dx = (float)x - cx, dy = (float)y - cy;
				float distC = sqrtf( dx * dx + dy * dy );
				float glow = expf( -( distC * distC ) / ( 115.0f * 115.0f ) );
				r += glow * 52.0f;
				g += glow * 30.0f;
				b += glow * 6.0f;

				// Crisp outer cyan-steel border + top/bottom amber accent rails
				if ( outD > -3.0f )
				{
					bool bAccent = ( y < 6 || y > kH - 7 ) && ( x > 28 && x < kW - 28 );
					r = bAccent ? 255.0f : 72.0f;
					g = bAccent ? 162.0f : 128.0f;
					b = bAccent ? 28.0f  : 170.0f;
					a = 248.0f * cardCov;
				}

				// Smooth SDF Lambda emblem inside glowing ring
				float ringD = fabsf( distC - 74.0f ) - 4.0f;
				float d1 = DistToSegment2D( (float)x, (float)y, cx - 22.0f, cy - 36.0f, cx - 4.0f,  cy - 36.0f );
				float d2 = DistToSegment2D( (float)x, (float)y, cx - 4.0f,  cy - 36.0f, cx + 26.0f, cy + 40.0f );
				float d3 = DistToSegment2D( (float)x, (float)y, cx + 26.0f, cy + 40.0f, cx + 40.0f, cy + 34.0f );
				float d4 = DistToSegment2D( (float)x, (float)y, cx + 4.0f,  cy - 6.0f,  cx - 32.0f, cy + 42.0f );
				float lamD = Min( Min( d1, d2 ), Min( d3, d4 ) ) - 6.2f;
				float embD = Min( ringD, lamD );
				if ( embD < 1.5f )
				{
					float cov = clamp( 0.75f - embD * 0.65f, 0.0f, 1.0f );
					r = r * ( 1.0f - cov ) + 255.0f * cov;
					g = g * ( 1.0f - cov ) + 166.0f * cov;
					b = b * ( 1.0f - cov ) + 32.0f  * cov;
					a = Max( a, 250.0f * cov );
				}

				// Sleek HL:Alyx-style segmented progress bar (bottom right)
				if ( x >= 268 && x <= 712 && y >= 232 && y <= 246 )
				{
					float t = (float)( x - 268 ) / ( 712.0f - 268.0f );
					if ( y == 232 || y == 246 || x == 268 || x == 712 )
					{
						r = 82.0f; g = 140.0f; b = 182.0f; a = 230.0f;
					}
					else if ( ( ( x - 268 ) % 22 ) < 16 )
					{
						r = 255.0f * ( 0.45f + 0.55f * ( 1.0f - t ) );
						g = 158.0f + 56.0f * t;
						b = 32.0f + 195.0f * t;
						a = 240.0f;
					}
				}

				px[0] = (unsigned char)clamp( r, 0.0f, 255.0f );
				px[1] = (unsigned char)clamp( g, 0.0f, 255.0f );
				px[2] = (unsigned char)clamp( b, 0.0f, 255.0f );
				px[3] = (unsigned char)clamp( a, 0.0f, 255.0f );
			}
		}

		// Crisp titles on the right side of the card
		BlitText5x7( buf, kW, kH, 268, 76,  6, "HALF-LIFE 2", 246, 249, 255, 255 );
		BlitText5x7( buf, kW, kH, 270, 134, 4, "CO-OP VR",     92, 214, 246, 255 );
		BlitText5x7( buf, kW, kH, 270, 186, 3, "LOADING NEXT AREA...", 255, 178, 56, 245 );

		if ( m_pVROverlay->SetOverlayRaw )
		{
			m_pVROverlay->SetOverlayRaw( hOverlay, buf, kW, kH, 4 );
		}
		free( buf );
	}
}

void CHl2CoopVR::ShutdownLoadingOverlay()
{
	if ( m_pVROverlay && m_ulLoadingOverlay != 0 )
	{
		if ( m_pVROverlay->HideOverlay )
			m_pVROverlay->HideOverlay( (VROverlayHandle_t)m_ulLoadingOverlay );
		if ( m_pVROverlay->DestroyOverlay )
			m_pVROverlay->DestroyOverlay( (VROverlayHandle_t)m_ulLoadingOverlay );
	}
	m_ulLoadingOverlay = 0;
	m_bLoadingOverlayVisible = false;
}

void CHl2CoopVR::ShowLoadingOverlay()
{
	if ( !m_pVROverlay || m_ulLoadingOverlay == 0 )
		return;

	// Place the 3D loading card 2.2m in front of the player's current head yaw in standing space
	float hx = 0.0f, hy = 1.6f, hz = 0.0f;
	float fwdX = 0.0f, fwdZ = -1.0f;
	if ( m_bHasLastRawHmdMat )
	{
		hx = m_aLastRawHmdMat[0][3];
		hy = m_aLastRawHmdMat[1][3];
		hz = m_aLastRawHmdMat[2][3];
		// OpenVR HMD forward is -Z column
		fwdX = -m_aLastRawHmdMat[0][2];
		fwdZ = -m_aLastRawHmdMat[2][2];
		float len = sqrtf( fwdX * fwdX + fwdZ * fwdZ );
		if ( len > 0.01f )
		{
			fwdX /= len;
			fwdZ /= len;
		}
		else
		{
			fwdX = 0.0f;
			fwdZ = -1.0f;
		}
	}

	// Overlay local +Z faces toward the viewer (-fwd), +X is viewer's right
	float zX = -fwdX, zZ = -fwdZ;
	float xX = zZ,    xZ = -zX;
	const float dist = 2.2f;

	HmdMatrix34_t mat;
	memset( &mat, 0, sizeof( mat ) );
	mat.m[0][0] = xX;   mat.m[0][1] = 0.0f; mat.m[0][2] = zX;   mat.m[0][3] = hx + fwdX * dist;
	mat.m[1][0] = 0.0f; mat.m[1][1] = 1.0f; mat.m[1][2] = 0.0f; mat.m[1][3] = hy - 0.05f;
	mat.m[2][0] = xZ;   mat.m[2][1] = 0.0f; mat.m[2][2] = zZ;   mat.m[2][3] = hz + fwdZ * dist;

	if ( m_pVROverlay->SetOverlayTransformAbsolute )
	{
		m_pVROverlay->SetOverlayTransformAbsolute(
			(VROverlayHandle_t)m_ulLoadingOverlay,
			ETrackingUniverseOrigin_TrackingUniverseStanding,
			&mat );
	}
	if ( m_pVROverlay->ShowOverlay )
	{
		m_pVROverlay->ShowOverlay( (VROverlayHandle_t)m_ulLoadingOverlay );
		m_bLoadingOverlayVisible = true;
	}
}

void CHl2CoopVR::HideLoadingOverlay()
{
	if ( m_pVROverlay && m_ulLoadingOverlay != 0 && m_bLoadingOverlayVisible )
	{
		if ( m_pVROverlay->HideOverlay )
			m_pVROverlay->HideOverlay( (VROverlayHandle_t)m_ulLoadingOverlay );
	}
	m_bLoadingOverlayVisible = false;
}

void CHl2CoopVR::BeginLevelTransition()
{
	OnLevelTransition();
	if ( !m_bActive || !m_pVRCompositor )
		return;

	m_bInLevelTransition = true;
	m_bLevelReadyForFadeIn = false;
	m_nPostLoadStableFrames = 0;

	// Smooth HL:Alyx-style fade-out into SteamVR's 90Hz 3D space with floating Lambda card
	if ( m_pVRCompositor->FadeToColor )
		m_pVRCompositor->FadeToColor( 0.45f, 0.02f, 0.03f, 0.05f, 1.0f, false );
	if ( m_pVRCompositor->FadeGrid )
		m_pVRCompositor->FadeGrid( 0.45f, true );
	ShowLoadingOverlay();
}

void CHl2CoopVR::NotifyLevelLoaded()
{
	InvalidateGLCache();
	m_bLevelReadyForFadeIn = true;
	m_nPostLoadStableFrames = 0;
}

void CHl2CoopVR::FinishLevelTransition()
{
	if ( !m_bInLevelTransition )
		return;

	m_bInLevelTransition = false;
	m_bLevelReadyForFadeIn = false;
	m_nPostLoadStableFrames = 0;

	HideLoadingOverlay();
	VRLog( "Transition complete: three stereo frames, submit=%d/%d", m_nLastSubmitErr[0], m_nLastSubmitErr[1] );
	if ( m_pVRCompositor )
	{
		if ( m_pVRCompositor->FadeGrid )
			m_pVRCompositor->FadeGrid( 0.65f, false );
		if ( m_pVRCompositor->FadeToColor )
			m_pVRCompositor->FadeToColor( 0.65f, 0.0f, 0.0f, 0.0f, 0.0f, false );
	}
}

void CHl2CoopVR::OnLevelTransition()
{
	InvalidateGLCache();
	HL2VRHands_OnLevelTransition();
	m_bPosesValidForFrame = false;
	m_bEyeSubmitted[0] = m_bEyeSubmitted[1] = false;
	m_nLastSubmitErr[0] = m_nLastSubmitErr[1] = -1;
	m_nLastWgpErr = 0;
	if ( m_bActive )
	{
		VRLog( "OnLevelTransition: invalidated GL FBO/tex cache and reset WaitGetPoses/Submit state" );
	}
}

void CHl2CoopVR::ShutdownRenderTargets()
{
	InvalidateGLCache();
	for ( int i = 0; i < 2; ++i )
	{
		m_EyeColorRT[i].Shutdown();
	}
	m_HudRT.Shutdown();
	HL2VRScope_ShutdownRenderTarget();
}

void CHl2CoopVR::DebugProbe( const char *pszStage, int nEyeIdx, const Vector &origin, const QAngle &angles, float flFov )
{
	if ( !hl2vr_debug.GetBool() || nEyeIdx != 0 || !m_pMatSystem )
		return;

	if ( V_strcmp( pszStage, "begin" ) == 0 )
	{
		int frameNum = m_nProbeCounter[0]++;
		m_bProbeActive[0] = ( frameNum == 0 || frameNum == 1 || frameNum == 5 || ( frameNum % 120 ) == 0 );
	}
	if ( !m_bProbeActive[0] )
		return;

	ITexture *pRT = m_EyeColorRT[0];
	if ( !pRT || pRT->IsError() )
		return;

	CMatRenderContextPtr pRenderContext( m_pMatSystem );
	ITexture *pCurRT = pRenderContext->GetRenderTarget();
	int curW = 0, curH = 0, vpX = 0, vpY = 0;
	pRenderContext->GetViewport( vpX, vpY, curW, curH );

	int fboId = 0;
	unsigned int fbStatus = 0;
	int glVp[4] = { 0, 0, 0, 0 };
	unsigned char centerPx[4] = { 0, 0, 0, 0 };
	int nonBlack = -1;
	unsigned int maxRGB = 0;

#ifndef _WIN32
	EnsureGLProcs();
	pRenderContext->Flush( true );
	if ( s_pfnGlGetIntegerv )
	{
		s_pfnGlGetIntegerv( HL2VR_GL_DRAW_FRAMEBUFFER_BINDING, &fboId );
		s_pfnGlGetIntegerv( HL2VR_GL_VIEWPORT, glVp );
	}
	if ( pCurRT == pRT && fboId != 0 )
	{
		if ( s_pfnGlCheckFBStatus )
		{
			fbStatus = s_pfnGlCheckFBStatus( HL2VR_GL_FRAMEBUFFER );
		}
		if ( s_pfnGlReadPixels )
		{
			nonBlack = 0;
			int rw = pRT->GetActualWidth();
			int rh = pRT->GetActualHeight();
			for ( int gy = 1; gy <= 3; ++gy )
			{
				for ( int gx = 1; gx <= 3; ++gx )
				{
					unsigned char sample[4] = { 0, 0, 0, 0 };
					s_pfnGlReadPixels( ( rw * gx ) / 4, ( rh * gy ) / 4, 1, 1, 0x1908 /*GL_RGBA*/, 0x1401 /*GL_UNSIGNED_BYTE*/, sample );
					if ( gx == 2 && gy == 2 )
					{
						memcpy( centerPx, sample, 4 );
					}
					unsigned int m = ( sample[0] > sample[1] ) ? sample[0] : sample[1];
					if ( sample[2] > m ) m = sample[2];
					if ( m > maxRGB ) maxRGB = m;
					if ( m > 0 ) ++nonBlack;
				}
			}
		}
	}
#endif

	int contents = enginetrace ? enginetrace->GetPointContents( origin ) : -1;
	C_BasePlayer *pPlayer = C_BasePlayer::GetLocalPlayer();
	Vector eyePos = pPlayer ? pPlayer->EyePosition() : vec3_origin;
	static ConVarRef mat_hdr_level( "mat_hdr_level" );
	VRLog( "Probe[%s] f=%d curRT=%s(eyeRT=%d) fbo=%d fb=0x%x srcVP=(%d,%d,%d,%d) glVP=(%d,%d,%d,%d) center=(%u,%u,%u,%u) nonBlack=%d/9 maxRGB=%u origin=(%.1f,%.1f,%.1f) ang=(%.1f,%.1f,%.1f) fov=%.1f contents=0x%x ingame=%d player=%d eyePos=(%.1f,%.1f,%.1f) hdrType=%d hdrLevel=%d gameUI=%d",
		pszStage, m_nProbeCounter[0] - 1, pCurRT ? pCurRT->GetName() : "BACKBUFFER", pCurRT == pRT ? 1 : 0,
		fboId, fbStatus, vpX, vpY, curW, curH, glVp[0], glVp[1], glVp[2], glVp[3],
		centerPx[0], centerPx[1], centerPx[2], centerPx[3], nonBlack, maxRGB,
		origin.x, origin.y, origin.z, angles.x, angles.y, angles.z, flFov, contents,
		engine ? (int)engine->IsInGame() : -1, pPlayer ? 1 : 0, eyePos.x, eyePos.y, eyePos.z,
		g_pMaterialSystemHardwareConfig ? (int)g_pMaterialSystemHardwareConfig->GetHDRType() : -1,
		mat_hdr_level.IsValid() ? mat_hdr_level.GetInt() : -1,
		enginevgui ? (int)enginevgui->IsGameUIVisible() : -1 );
}

ITexture *CHl2CoopVR::GetRenderTarget( VREye eEye, EWhichRenderTarget eWhich )
{
	int eyeIdx = ( eEye == VREye_Left ) ? 0 : 1;
	if ( eWhich == RT_Color )
		return m_EyeColorRT[eyeIdx];
	// Returning NULL causes CTexture::SetRenderTarget to bind m_EyeColorRT[eyeIdx]'s
	// own MATERIAL_RT_DEPTH_SEPARATE depth-stencil surface instead of a separate
	// non-renderable depth texture handle.
	return NULL;
}

void CHl2CoopVR::GetRenderTargetFrameBufferDimensions( int &nWidth, int &nHeight )
{
	nWidth = (int)m_nRenderWidth;
	nHeight = (int)m_nRenderHeight;
}

bool CHl2CoopVR::Activate()
{
	if ( m_bActive )
		return true;

	if ( !InitOpenVRSession() )
		return false;

	// Ensure single-threaded rendering so OpenGL FBO handles are accessible on client thread
	if ( g_pCVar )
	{
		ConVar *pQueueMode = g_pCVar->FindVar( "mat_queue_mode" );
		if ( pQueueMode && pQueueMode->GetInt() != 0 )
		{
			pQueueMode->SetValue( 0 );
		}
		ConVar *pWorldModel = g_pCVar->FindVar( "vr_first_person_uses_world_model" );
		if ( pWorldModel )
		{
			pWorldModel->SetValue( 0 );
		}
		ConVar *pAntiAlias = g_pCVar->FindVar( "mat_antialias" );
		if ( pAntiAlias && pAntiAlias->GetInt() != 0 )
		{
			pAntiAlias->SetValue( 0 );
		}
		// Render _rt_gui in 3D stereo via RenderHUDQuad() instead of CompositeHud()
		ConVar *pHudNeverOverlay = g_pCVar->FindVar( "vr_hud_never_overlay" );
		if ( pHudNeverOverlay && pHudNeverOverlay->GetInt() != 1 )
		{
			pHudNeverOverlay->SetValue( 1 );
		}
		// Use mode 0 (HMM_SHOOTFACE_MOVEFACE) so right-stick smooth/snap turning
		// rotates torso immediately without a 10-degree reticle deadzone.
		ConVar *pMoveAimMode = g_pCVar->FindVar( "vr_moveaim_mode" );
		if ( pMoveAimMode && pMoveAimMode->GetInt() != 0 )
		{
			pMoveAimMode->SetValue( 0 );
		}
		// Disable motion blur & VSync in VR to eliminate frame/input latency
		ConVar *pMotionBlur = g_pCVar->FindVar( "mat_motion_blur_enabled" );
		if ( pMotionBlur && pMotionBlur->GetInt() != 0 )
		{
			pMotionBlur->SetValue( 0 );
		}
		ConVar *pVsync = g_pCVar->FindVar( "mat_vsync" );
		if ( pVsync && pVsync->GetInt() != 0 )
		{
			pVsync->SetValue( 0 );
		}
		// Enable instant weapon switching for VR right-stick up/down
		ConVar *pFastSwitch = g_pCVar->FindVar( "hud_fastswitch" );
		if ( pFastSwitch && pFastSwitch->GetInt() != 1 )
		{
			pFastSwitch->SetValue( 1 );
		}
	}

	if ( materials && !m_pMatSystem )
	{
		m_pMatSystem = materials;
	}

	if ( m_pMatSystem )
	{
		m_pMatSystem->SetRenderTargetFrameBufferSizeOverrides( (int)m_nRenderWidth, (int)m_nRenderHeight );
	}

	m_bLoggedFirstSubmit = false;
	m_nLastWgpErr = 0;
	m_nLastSubmitErr[0] = m_nLastSubmitErr[1] = -1;
	InvalidateGLCache();
	m_bPosesValidForFrame = false;
	m_bEyeSubmitted[0] = m_bEyeSubmitted[1] = false;
	m_bActive = true;
	VRLog( "Activate() OK: render=%ux%u eye0=%p(err=%d) eye1=%p(err=%d)",
		m_nRenderWidth, m_nRenderHeight,
		(void *)(ITexture *)m_EyeColorRT[0], m_EyeColorRT[0].IsValid() ? (int)m_EyeColorRT[0]->IsError() : -1,
		(void *)(ITexture *)m_EyeColorRT[1], m_EyeColorRT[1].IsValid() ? (int)m_EyeColorRT[1]->IsError() : -1 );
	Msg( "[HL2CoopVR] VR mode activated.\n" );
	return true;
}

void CHl2CoopVR::Deactivate()
{
	if ( !m_bActive )
		return;

	m_bActive = false;
	m_bPosesValidForFrame = false;
	m_bEyeSubmitted[0] = m_bEyeSubmitted[1] = false;
	InvalidateGLCache();
	if ( m_pMatSystem )
	{
		m_pMatSystem->SetRenderTargetFrameBufferSizeOverrides( 0, 0 );
	}
	ShutdownOpenVRSession();
	Msg( "[HL2CoopVR] VR mode deactivated.\n" );
}

bool CHl2CoopVR::ShouldForceVRMode()
{
	return m_bForceVR;
}

void CHl2CoopVR::SetShouldForceVRMode()
{
	m_bForceVR = true;
}

float CHl2CoopVR::GetEyeHeightSubtractInches() const
{
	// hl2vr_eye_height_inches: 64.0 = 1:1 real-world height (subtracts 64in).
	// Increasing value raises player height (+), decreasing lowers it (-).
	float flSetting = clamp( hl2vr_eye_height_inches.GetFloat(), 30.0f, 96.0f );
	return 128.0f - flSetting;
}

void CHl2CoopVR::CalibrateHeight()
{
	if ( !m_bHasRawHmdHeight )
	{
		Warning( "[HL2CoopVR] Cannot calibrate height yet: no valid HMD pose received.\n" );
		return;
	}

	// Set hl2vr_eye_height_inches so the player's current HMD height maps directly
	// to Gordon's 64in eye level (matching NPC eye height whether standing or seated).
	float flCalibrated = clamp( 128.0f - m_flRawHmdHeightInches, 30.0f, 96.0f );
	hl2vr_eye_height_inches.SetValue( flCalibrated );
	m_matMideyePose.m[2][3] = m_flRawHmdHeightInches - GetEyeHeightSubtractInches();
	Msg( "[HL2CoopVR] Calibrated height (HMD=%.1fin -> setting=%.1fin, world eye Z=64.0in).\n",
		m_flRawHmdHeightInches, flCalibrated );
}

void CHl2CoopVR::PrintStatus() const
{
	Msg( "[HL2CoopVR] Initialized=%d Active=%d Render=%ux%u\n",
		m_bInitialized ? 1 : 0, m_bActive ? 1 : 0, m_nRenderWidth, m_nRenderHeight );
	Msg( "  Submit L: fbo=%d tex=%d err=%d | R: fbo=%d tex=%d err=%d\n",
		m_nLastGLFbo[0], m_nLastGLTex[0], m_nLastSubmitErr[0],
		m_nLastGLFbo[1], m_nLastGLTex[1], m_nLastSubmitErr[1] );
	Vector hmdPos = m_matMideyePose.GetTranslation();
	Msg( "  HMD pos: (%.1f, %.1f, %.1f)\n", hmdPos.x, hmdPos.y, hmdPos.z );
	for ( int i = 0; i < HL2VR_HAND_COUNT; ++i )
	{
		const HL2VRHandState_t &h = m_Hands[i];
		Msg( "  Hand[%s]: valid=%d pos=(%.1f, %.1f, %.1f) trigger=%.2f stick=(%.2f, %.2f) btns=0x%llx\n",
			i == 0 ? "L" : "R", h.bValid ? 1 : 0,
			h.vecOrigin.x, h.vecOrigin.y, h.vecOrigin.z,
			h.flTrigger, h.flThumbstickX, h.flThumbstickY,
			(unsigned long long)h.ulButtonsPressed );
	}
	g_Hl2CoopVRInput.PrintStatus();
}

//-----------------------------------------------------------------------------
// Expose IClientRenderTargets so the engine allocates our VR eye RTs
// during materialsystem startup and mat_reset_rendertargets.
//-----------------------------------------------------------------------------
class CHL2CoopVRRenderTargets : public CBaseClientRenderTargets
{
	DECLARE_CLASS_GAMEROOT( CHL2CoopVRRenderTargets, CBaseClientRenderTargets );
public:
	virtual void InitClientRenderTargets( IMaterialSystem *pMaterialSystem, IMaterialSystemHardwareConfig *pHardwareConfig ) OVERRIDE
	{
		BaseClass::InitClientRenderTargets( pMaterialSystem, pHardwareConfig );
		g_Hl2CoopVR.CreateRenderTargets( pMaterialSystem );
	}

	virtual void ShutdownClientRenderTargets() OVERRIDE
	{
		g_Hl2CoopVR.ShutdownRenderTargets();
		BaseClass::ShutdownClientRenderTargets();
	}
};

static CHL2CoopVRRenderTargets g_HL2CoopVRRenderTargets;
EXPOSE_SINGLE_INTERFACE_GLOBALVAR( CHL2CoopVRRenderTargets, IClientRenderTargets, CLIENTRENDERTARGETS_INTERFACE_VERSION, g_HL2CoopVRRenderTargets );

//-----------------------------------------------------------------------------
// Automatically invalidate cached OpenGL FBO/texture handles and per-frame
// OpenVR WaitGetPoses/Submit pairing on every map load / changelevel so
// SteamVR never stalls on stale handles after engine->ChangeLevel().
//-----------------------------------------------------------------------------
class CHL2CoopVRLevelListener : public CAutoGameSystem
{
public:
	CHL2CoopVRLevelListener() : CAutoGameSystem( "CHL2CoopVRLevelListener" ) {}

	virtual void LevelInitPreEntity() OVERRIDE
	{
		g_Hl2CoopVR.OnLevelTransition();
	}

	virtual void LevelInitPostEntity() OVERRIDE
	{
		g_Hl2CoopVR.NotifyLevelLoaded();
	}

	virtual void LevelShutdownPreEntity() OVERRIDE
	{
		g_Hl2CoopVR.BeginLevelTransition();
	}
};

static CHL2CoopVRLevelListener g_HL2CoopVRLevelListener;
