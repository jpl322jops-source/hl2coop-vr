//========= Half-Life 2 Co-op VR Mod ==========================================//
//
// Purpose: SteamVR Input (IVRInput) action system with per-action legacy
//          controller fallback, 5-finger capacitive/analog curl, and
//          3D VR laser pointer for VGUI / Esc menus.
//
//=============================================================================//

#include "cbase.h"
#include "hl2coop_vr/hl2coop_vr_input.h"
#include "hl2coop_vr/hl2coop_vr.h"
#include "client_virtualreality.h"

#include "convar.h"
#include "tier1/strtools.h"
#include "usercmd.h"
#include "in_buttons.h"
#include "cdll_client_int.h"
#include "ienginevgui.h"
#include "vgui/ISurface.h"
#include "vgui/IInput.h"
#include "vgui/IInputInternal.h"
#include "vgui_controls/Controls.h"

#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <limits.h>
#include <unistd.h>
#endif

// Include OpenVR C API (C ABI is compiler-independent across GCC/Clang/MSVC)
#include "openvr_capi.h"

// memdbgon must be the last include file in a .cpp file!
#include "tier0/memdbgon.h"

extern vgui::IInputInternal *g_InputInternal;

CHl2CoopVRInput g_Hl2CoopVRInput;

static ConVar hl2vr_snap_turn( "hl2vr_snap_turn", "1", FCVAR_ARCHIVE, "1 = snap turn on right thumbstick (default), 0 = smooth turn." );
static ConVar hl2vr_snap_turn_angle( "hl2vr_snap_turn_angle", "45.0", FCVAR_ARCHIVE, "Snap turn angle in degrees when hl2vr_snap_turn is 1." );
static ConVar hl2vr_binding_preset( "hl2vr_binding_preset", "0", FCVAR_ARCHIVE, "VR controller preset: 0 = Quest Standard, 1 = Swap Jump/Duck, 2 = Swap Grip Use/Sprint, 3 = Left-Handed Swap." );
// Custom per-action physical controller button bindings (used when hl2vr_custom_binds is 1):
// 0=L-Grip, 1=R-Grip, 2=Btn A, 3=Btn B, 4=Btn X, 5=L-Stick Click, 6=L-Trigger, 7=R-Trigger
static ConVar hl2vr_custom_binds( "hl2vr_custom_binds", "0", FCVAR_ARCHIVE, "1 = use per-action custom VR button bindings (hl2vr_bind_*), 0 = use preset." );
static ConVar hl2vr_bind_fire( "hl2vr_bind_fire", "7", FCVAR_ARCHIVE, "VR button ID for Primary Fire (default 7 = Right Trigger)." );
static ConVar hl2vr_bind_altfire( "hl2vr_bind_altfire", "6", FCVAR_ARCHIVE, "VR button ID for Secondary Fire / Gravity Pull (default 6 = Left Trigger)." );
static ConVar hl2vr_bind_use( "hl2vr_bind_use", "1", FCVAR_ARCHIVE, "VR button ID for Use / Grab Prop (default 1 = Right Grip)." );
static ConVar hl2vr_bind_jump( "hl2vr_bind_jump", "2", FCVAR_ARCHIVE, "VR button ID for Jump (default 2 = Button A)." );
static ConVar hl2vr_bind_reload( "hl2vr_bind_reload", "3", FCVAR_ARCHIVE, "VR button ID for Reload (default 3 = Button B)." );
static ConVar hl2vr_bind_duck( "hl2vr_bind_duck", "0", FCVAR_ARCHIVE, "VR button ID for Crouch (default 0 = Left Grip)." );
static ConVar hl2vr_bind_sprint( "hl2vr_bind_sprint", "5", FCVAR_ARCHIVE, "VR button ID for Sprint (default 5 = Left Stick Click)." );
static ConVar hl2vr_bind_flashlight( "hl2vr_bind_flashlight", "4", FCVAR_ARCHIVE, "VR button ID for Flashlight (default 4 = Button X)." );
static ConVar hl2vr_move_direction( "hl2vr_move_direction", "0", FCVAR_ARCHIVE, "VR locomotion reference: 0 = HMD look direction, 1 = Left hand direction." );
static ConVar hl2vr_move_speed( "hl2vr_move_speed", "450.0", FCVAR_ARCHIVE, "Base VR thumbstick forward/side movement scale." );
static ConVar hl2vr_trigger_threshold( "hl2vr_trigger_threshold", "0.5", FCVAR_ARCHIVE, "Analog trigger activation threshold (0..1)." );
static ConVar hl2vr_sprint_toggle( "hl2vr_sprint_toggle", "1", FCVAR_ARCHIVE, "1 = Sprint button toggles sprint (auto-stops when movement stick is released), 0 = hold to sprint." );
static ConVar hl2vr_duck_toggle( "hl2vr_duck_toggle", "1", FCVAR_ARCHIVE, "1 = Duck button toggles crouch, 0 = hold to crouch." );
static ConVar hl2vr_menu_pointer( "hl2vr_menu_pointer", "1", FCVAR_ARCHIVE, "Enable right VR controller laser pointer for Esc/VGUI menus." );

CON_COMMAND( hl2vr_input_status, "Print HL2 Co-op VR SteamVR Input status and live action values." )
{
	g_Hl2CoopVRInput.PrintStatus();
}

typedef intptr_t ( *PFN_VR_GetGenericInterface_Input )( const char *pchInterfaceVersion, EVRInitError *peError );

static void VRInputLog( const char *fmt, ... )
{
#ifdef _WIN32
	FILE *f = fopen( "hl2coop_vr.log", "a" );
#else
	FILE *f = fopen( "/tmp/hl2coop_vr.log", "a" );
#endif
	if ( !f )
		return;
	fputs( "[VRInput] ", f );
	va_list ap;
	va_start( ap, fmt );
	vfprintf( f, fmt, ap );
	va_end( ap );
	fputc( '\n', f );
	fclose( f );
}

static bool FileExistsReadable( const char *pszPath )
{
	if ( !pszPath || !pszPath[0] )
		return false;
	FILE *f = fopen( pszPath, "rb" );
	if ( !f )
		return false;
	fclose( f );
	return true;
}

static bool MakeAbsolutePath( const char *pszIn, char *pOut, size_t nOutSize )
{
	if ( !pszIn || !pszIn[0] || !pOut || nOutSize == 0 )
		return false;

#ifdef _WIN32
	char szFull[MAX_PATH * 2];
	if ( _fullpath( szFull, pszIn, sizeof( szFull ) ) != NULL )
	{
		V_strncpy( pOut, szFull, (int)nOutSize );
		return true;
	}
#else
	char szReal[PATH_MAX];
	if ( realpath( pszIn, szReal ) != NULL )
	{
		V_strncpy( pOut, szReal, (int)nOutSize );
		return true;
	}
#endif
	V_strncpy( pOut, pszIn, (int)nOutSize );
	return true;
}

static const float kVRInputMetersToInches = 39.3700787f;

static VMatrix OpenVRPose34ToSource( const HmdMatrix34_t &m, float flEyeHeightInches )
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
		out.m[r][3] = sgn[r] * m.m[idx[r]][3] * kVRInputMetersToInches;
	}

	out.m[2][3] -= flEyeHeightInches;
	return out;
}

//-----------------------------------------------------------------------------
// Constructor / Destructor
//-----------------------------------------------------------------------------
CHl2CoopVRInput::CHl2CoopVRInput()
	: m_pVRInput( NULL )
	, m_bInitialized( false )
	, m_bManifestLoaded( false )
	, m_bLoggedFirstActiveInput( false )
	, m_bEnforcedFastSwitch( false )
	, m_nLastActiveMask( 0 )
	, m_nLastUpdateErr( 0 )
	, m_hActionSetMain( k_ulInvalidActionSetHandle )
	, m_hMove( k_ulInvalidActionHandle )
	, m_hTurn( k_ulInvalidActionHandle )
	, m_hFire( k_ulInvalidActionHandle )
	, m_hFireAnalog( k_ulInvalidActionHandle )
	, m_hAltFire( k_ulInvalidActionHandle )
	, m_hAltFireAnalog( k_ulInvalidActionHandle )
	, m_hJump( k_ulInvalidActionHandle )
	, m_hReload( k_ulInvalidActionHandle )
	, m_hUse( k_ulInvalidActionHandle )
	, m_hSprint( k_ulInvalidActionHandle )
	, m_hDuck( k_ulInvalidActionHandle )
	, m_hFlashlight( k_ulInvalidActionHandle )
	, m_hWeaponNext( k_ulInvalidActionHandle )
	, m_hWeaponPrev( k_ulInvalidActionHandle )
	, m_hMenu( k_ulInvalidActionHandle )
	, m_hLeftThumbTouch( k_ulInvalidActionHandle )
	, m_hRightThumbTouch( k_ulInvalidActionHandle )
	, m_hLeftIndexTouch( k_ulInvalidActionHandle )
	, m_hRightIndexTouch( k_ulInvalidActionHandle )
	, m_hLeftGripAnalog( k_ulInvalidActionHandle )
	, m_hRightGripAnalog( k_ulInvalidActionHandle )
	, m_hLeftHandPose( k_ulInvalidActionHandle )
	, m_hRightHandPose( k_ulInvalidActionHandle )
	, m_bAnalogFireLatched( false )
	, m_bAnalogAltFireLatched( false )
	, m_bSnapTurnLatched( false )
	, m_bStickWeaponSwitchLatched( false )
	, m_bDuckToggled( false )
	, m_bPendingWeaponNext( false )
	, m_bPendingWeaponPrev( false )
	, m_bPendingFlashlight( false )
	, m_bPendingMenuToggle( false )
	, m_bMenuClickPhysicalRight( false )
	, m_bMenuPointerHit( false )
	, m_nLastCursorX( -1 )
	, m_nLastCursorY( -1 )
	, m_bMenuMouseLeftDown( false )
	, m_flMenuScrollAccum( 0.0f )
{
	m_szInterfaceVersion[0] = '\0';
	m_szManifestPath[0] = '\0';
	memset( &m_State, 0, sizeof( m_State ) );
	m_State.matLeftPose.Identity();
	m_State.matRightPose.Identity();
	memset( m_FingerCurl, 0, sizeof( m_FingerCurl ) );
	m_vecMenuPointerHitPos.Init();
}

CHl2CoopVRInput::~CHl2CoopVRInput()
{
	Shutdown();
}

const HL2VRFingerCurl_t &CHl2CoopVRInput::GetFingerCurl( HL2VRHand_t hand ) const
{
	int idx = ( hand == HL2VR_HAND_RIGHT ) ? HL2VR_HAND_RIGHT : HL2VR_HAND_LEFT;
	return m_FingerCurl[idx];
}

//-----------------------------------------------------------------------------
// Resolve absolute path to <moddir>/vr_actions/actions.json
//-----------------------------------------------------------------------------
bool CHl2CoopVRInput::ResolveManifestPath( const char *pszModDir, char *pOutPath, size_t nOutSize ) const
{
	const char *pszBaseDir = ( pszModDir && pszModDir[0] )
		? pszModDir
		: ( engine ? engine->GetGameDirectory() : NULL );

	char szCandidate[1024];

	// 1. Primary path: <moddir>/vr_actions/actions.json
	if ( pszBaseDir && pszBaseDir[0] )
	{
		V_snprintf( szCandidate, sizeof( szCandidate ), "%s%cvr_actions%cactions.json",
			pszBaseDir, CORRECT_PATH_SEPARATOR, CORRECT_PATH_SEPARATOR );
		V_FixSlashes( szCandidate );
		if ( FileExistsReadable( szCandidate ) )
		{
			return MakeAbsolutePath( szCandidate, pOutPath, nOutSize );
		}
	}

	// 2. Fallback relative paths (useful during dev/testing launches)
	const char *fallbacks[] = {
		"vr_actions/actions.json",
		"mod_hl2mp/vr_actions/actions.json",
		"hl2coop_vr/vr_actions/actions.json"
	};
	for ( size_t i = 0; i < sizeof( fallbacks ) / sizeof( fallbacks[0] ); ++i )
	{
		V_strncpy( szCandidate, fallbacks[i], sizeof( szCandidate ) );
		V_FixSlashes( szCandidate );
		if ( FileExistsReadable( szCandidate ) )
		{
			return MakeAbsolutePath( szCandidate, pOutPath, nOutSize );
		}
	}

#ifndef _WIN32
	// 3. Linux Steam sourcemods fallback
	const char *pszHome = getenv( "HOME" );
	if ( pszHome && pszHome[0] )
	{
		V_snprintf( szCandidate, sizeof( szCandidate ),
			"%s/.local/share/Steam/steamapps/sourcemods/hl2coop_vr/vr_actions/actions.json",
			pszHome );
		if ( FileExistsReadable( szCandidate ) )
		{
			return MakeAbsolutePath( szCandidate, pOutPath, nOutSize );
		}
	}
#endif

	// Even if file wasn't found yet, populate expected primary path for logging
	if ( pszBaseDir && pszBaseDir[0] )
	{
		V_snprintf( szCandidate, sizeof( szCandidate ), "%s%cvr_actions%cactions.json",
			pszBaseDir, CORRECT_PATH_SEPARATOR, CORRECT_PATH_SEPARATOR );
		V_FixSlashes( szCandidate );
		MakeAbsolutePath( szCandidate, pOutPath, nOutSize );
	}
	else
	{
		pOutPath[0] = '\0';
	}
	return false;
}

//-----------------------------------------------------------------------------
// Init / Shutdown
//-----------------------------------------------------------------------------
bool CHl2CoopVRInput::Init( void *pGetGenericInterfaceFn, const char *pszModDir )
{
	Shutdown();

	// Ensure fast weapon switching is enabled in VR so right-stick up/down switches immediately
	static ConVarRef s_fastSwitch( "hud_fastswitch" );
	if ( s_fastSwitch.IsValid() )
	{
		s_fastSwitch.SetValue( 1 );
		m_bEnforcedFastSwitch = true;
	}

	if ( !pGetGenericInterfaceFn )
	{
		VRInputLog( "Init failed: pGetGenericInterfaceFn is NULL (legacy fallback will be used)" );
		return false;
	}

	PFN_VR_GetGenericInterface_Input pfnGetInterface =
		(PFN_VR_GetGenericInterface_Input)pGetGenericInterfaceFn;

	// Only probe ABI-compatible IVRInput versions whose slots 0..9 match openvr_capi.h
	char szPrimary[64];
	V_snprintf( szPrimary, sizeof( szPrimary ), "FnTable:%s", IVRInput_Version );
	const char *candidates[] = {
		szPrimary,
		"FnTable:IVRInput_010",
		"FnTable:IVRInput_007"
	};

	EVRInitError initErr = EVRInitError_VRInitError_None;
	for ( size_t i = 0; i < sizeof( candidates ) / sizeof( candidates[0] ); ++i )
	{
		initErr = EVRInitError_VRInitError_None;
		VR_IVRInput_FnTable *pTable = (VR_IVRInput_FnTable *)pfnGetInterface( candidates[i], &initErr );
		if ( pTable && initErr == EVRInitError_VRInitError_None )
		{
			m_pVRInput = pTable;
			V_strncpy( m_szInterfaceVersion, candidates[i], sizeof( m_szInterfaceVersion ) );
			break;
		}
	}

	if ( !m_pVRInput )
	{
		VRInputLog( "Init: failed to acquire IVRInput interface (lastErr=%d); legacy fallback active", (int)initErr );
		Warning( "[HL2CoopVR] Failed to acquire OpenVR IVRInput interface (err=%d); using legacy controller fallback.\n", (int)initErr );
		return false;
	}

	bool bFoundFile = ResolveManifestPath( pszModDir, m_szManifestPath, sizeof( m_szManifestPath ) );
	if ( !bFoundFile || !m_szManifestPath[0] )
	{
		VRInputLog( "Init: actions.json NOT FOUND (checked modDir='%s', expected='%s'); legacy fallback active",
			pszModDir ? pszModDir : "(null)", m_szManifestPath );
		Warning( "[HL2CoopVR] SteamVR action manifest not found at '%s'; using legacy controller fallback.\n", m_szManifestPath );
		m_bInitialized = true;
		m_bManifestLoaded = false;
		return false;
	}

	EVRInputError manifestErr = m_pVRInput->SetActionManifestPath( m_szManifestPath );
	if ( manifestErr != EVRInputError_VRInputError_None )
	{
		VRInputLog( "Init: SetActionManifestPath('%s') failed with err=%d (iface=%s)",
			m_szManifestPath, (int)manifestErr, m_szInterfaceVersion );
		Warning( "[HL2CoopVR] SetActionManifestPath('%s') failed (err=%d).\n", m_szManifestPath, (int)manifestErr );
		m_bInitialized = true;
		m_bManifestLoaded = false;
		return false;
	}

	m_bManifestLoaded = true;

	EVRInputError setErr = m_pVRInput->GetActionSetHandle( const_cast<char *>( "/actions/main" ), &m_hActionSetMain );
	m_pVRInput->GetActionHandle( const_cast<char *>( "/actions/main/in/move" ), &m_hMove );
	m_pVRInput->GetActionHandle( const_cast<char *>( "/actions/main/in/turn" ), &m_hTurn );
	m_pVRInput->GetActionHandle( const_cast<char *>( "/actions/main/in/fire" ), &m_hFire );
	m_pVRInput->GetActionHandle( const_cast<char *>( "/actions/main/in/fireanalog" ), &m_hFireAnalog );
	m_pVRInput->GetActionHandle( const_cast<char *>( "/actions/main/in/altfire" ), &m_hAltFire );
	m_pVRInput->GetActionHandle( const_cast<char *>( "/actions/main/in/altfireanalog" ), &m_hAltFireAnalog );
	m_pVRInput->GetActionHandle( const_cast<char *>( "/actions/main/in/jump" ), &m_hJump );
	m_pVRInput->GetActionHandle( const_cast<char *>( "/actions/main/in/reload" ), &m_hReload );
	m_pVRInput->GetActionHandle( const_cast<char *>( "/actions/main/in/use" ), &m_hUse );
	m_pVRInput->GetActionHandle( const_cast<char *>( "/actions/main/in/sprint" ), &m_hSprint );
	m_pVRInput->GetActionHandle( const_cast<char *>( "/actions/main/in/duck" ), &m_hDuck );
	m_pVRInput->GetActionHandle( const_cast<char *>( "/actions/main/in/flashlight" ), &m_hFlashlight );
	m_pVRInput->GetActionHandle( const_cast<char *>( "/actions/main/in/weaponnext" ), &m_hWeaponNext );
	m_pVRInput->GetActionHandle( const_cast<char *>( "/actions/main/in/weaponprev" ), &m_hWeaponPrev );
	m_pVRInput->GetActionHandle( const_cast<char *>( "/actions/main/in/menu" ), &m_hMenu );
	m_pVRInput->GetActionHandle( const_cast<char *>( "/actions/main/in/left_thumb_touch" ), &m_hLeftThumbTouch );
	m_pVRInput->GetActionHandle( const_cast<char *>( "/actions/main/in/right_thumb_touch" ), &m_hRightThumbTouch );
	m_pVRInput->GetActionHandle( const_cast<char *>( "/actions/main/in/left_index_touch" ), &m_hLeftIndexTouch );
	m_pVRInput->GetActionHandle( const_cast<char *>( "/actions/main/in/right_index_touch" ), &m_hRightIndexTouch );
	m_pVRInput->GetActionHandle( const_cast<char *>( "/actions/main/in/left_grip_analog" ), &m_hLeftGripAnalog );
	m_pVRInput->GetActionHandle( const_cast<char *>( "/actions/main/in/right_grip_analog" ), &m_hRightGripAnalog );
	m_pVRInput->GetActionHandle( const_cast<char *>( "/actions/main/in/lefthandpose" ), &m_hLeftHandPose );
	m_pVRInput->GetActionHandle( const_cast<char *>( "/actions/main/in/righthandpose" ), &m_hRightHandPose );

	m_bInitialized = true;
	VRInputLog( "Init OK: iface=%s manifest='%s' setMain=0x%llx(err=%d) move=0x%llx turn=0x%llx fire=0x%llx menu=0x%llx fingers=0x%llx/0x%llx",
		m_szInterfaceVersion,
		m_szManifestPath,
		(unsigned long long)m_hActionSetMain,
		(int)setErr,
		(unsigned long long)m_hMove,
		(unsigned long long)m_hTurn,
		(unsigned long long)m_hFire,
		(unsigned long long)m_hMenu,
		(unsigned long long)m_hLeftThumbTouch,
		(unsigned long long)m_hRightThumbTouch );
	Msg( "[HL2CoopVR] SteamVR Input initialized (%s, manifest: %s)\n", m_szInterfaceVersion, m_szManifestPath );

	return ( setErr == EVRInputError_VRInputError_None && m_hActionSetMain != k_ulInvalidActionSetHandle );
}

void CHl2CoopVRInput::Shutdown()
{
	ReleaseMenuMouseIfHeld();

	m_pVRInput = NULL;
	m_bInitialized = false;
	m_bManifestLoaded = false;
	m_bLoggedFirstActiveInput = false;
	m_bEnforcedFastSwitch = false;
	m_nLastActiveMask = 0;
	m_nLastUpdateErr = 0;
	m_szInterfaceVersion[0] = '\0';
	m_szManifestPath[0] = '\0';

	m_hActionSetMain = k_ulInvalidActionSetHandle;
	m_hMove = k_ulInvalidActionHandle;
	m_hTurn = k_ulInvalidActionHandle;
	m_hFire = k_ulInvalidActionHandle;
	m_hFireAnalog = k_ulInvalidActionHandle;
	m_hAltFire = k_ulInvalidActionHandle;
	m_hAltFireAnalog = k_ulInvalidActionHandle;
	m_hJump = k_ulInvalidActionHandle;
	m_hReload = k_ulInvalidActionHandle;
	m_hUse = k_ulInvalidActionHandle;
	m_hSprint = k_ulInvalidActionHandle;
	m_hDuck = k_ulInvalidActionHandle;
	m_hFlashlight = k_ulInvalidActionHandle;
	m_hWeaponNext = k_ulInvalidActionHandle;
	m_hWeaponPrev = k_ulInvalidActionHandle;
	m_hMenu = k_ulInvalidActionHandle;
	m_hLeftThumbTouch = k_ulInvalidActionHandle;
	m_hRightThumbTouch = k_ulInvalidActionHandle;
	m_hLeftIndexTouch = k_ulInvalidActionHandle;
	m_hRightIndexTouch = k_ulInvalidActionHandle;
	m_hLeftGripAnalog = k_ulInvalidActionHandle;
	m_hRightGripAnalog = k_ulInvalidActionHandle;
	m_hLeftHandPose = k_ulInvalidActionHandle;
	m_hRightHandPose = k_ulInvalidActionHandle;

	memset( &m_State, 0, sizeof( m_State ) );
	m_State.matLeftPose.Identity();
	m_State.matRightPose.Identity();
	memset( m_FingerCurl, 0, sizeof( m_FingerCurl ) );

	m_bAnalogFireLatched = false;
	m_bAnalogAltFireLatched = false;
	m_bSnapTurnLatched = false;
	m_bStickWeaponSwitchLatched = false;
	m_bSprintToggled = false;
	m_bDuckToggled = false;
	m_bPendingWeaponNext = false;
	m_bPendingWeaponPrev = false;
	m_bPendingFlashlight = false;
	m_bPendingMenuToggle = false;
	m_bMenuClickPhysicalRight = false;
	m_bMenuPointerHit = false;
	m_vecMenuPointerHitPos.Init();
	m_nLastCursorX = -1;
	m_nLastCursorY = -1;
	m_flMenuScrollAccum = 0.0f;
}

//-----------------------------------------------------------------------------
// Smooth 5-finger capacitive touch & analog grip/trigger animation
//-----------------------------------------------------------------------------
void CHl2CoopVRInput::UpdateFingerCurls(
	float frametime,
	const HL2VRHandState_t *pLeft,
	const HL2VRHandState_t *pRight,
	float rawLeftTrig, bool rawLeftTrigDigital,
	float rawRightTrig, bool rawRightTrigDigital,
	float rawLeftGrip, bool rawLeftGripDigital,
	float rawRightGrip, bool rawRightGripDigital,
	bool rawLeftThumbPressed, bool rawRightThumbPressed,
	float rawLeftStickX, float rawLeftStickY,
	float rawRightStickX, float rawRightStickY )
{
	const float dt = clamp( ( frametime > 0.0f ) ? frametime : 0.011f, 0.001f, 0.1f );
	const float alpha = 1.0f - expf( -18.0f * dt );

	const HL2VRHandState_t *pHands[HL2VR_HAND_COUNT] = { pLeft, pRight };
	const float trigAnalogs[HL2VR_HAND_COUNT] = { rawLeftTrig, rawRightTrig };
	const bool trigDigitals[HL2VR_HAND_COUNT] = { rawLeftTrigDigital, rawRightTrigDigital };
	const float gripAnalogs[HL2VR_HAND_COUNT] = { rawLeftGrip, rawRightGrip };
	const bool gripDigitals[HL2VR_HAND_COUNT] = { rawLeftGripDigital, rawRightGripDigital };
	const bool thumbTouches[HL2VR_HAND_COUNT] = { m_State.bLeftThumbTouch, m_State.bRightThumbTouch };
	const bool indexTouches[HL2VR_HAND_COUNT] = { m_State.bLeftIndexTouch, m_State.bRightIndexTouch };
	const bool thumbPressed[HL2VR_HAND_COUNT] = { rawLeftThumbPressed, rawRightThumbPressed };
	const float stickMag[HL2VR_HAND_COUNT] = {
		sqrtf( rawLeftStickX * rawLeftStickX + rawLeftStickY * rawLeftStickY ),
		sqrtf( rawRightStickX * rawRightStickX + rawRightStickY * rawRightStickY )
	};

	for ( int h = 0; h < HL2VR_HAND_COUNT; ++h )
	{
		const HL2VRHandState_t *pLegacy = pHands[h];

		// 1. Thumb: 0 = up/open, 0.6 = capacitive touch on stick/buttons/thumbrest, 1.0 = pressed
		float targetThumb = 0.0f;
		bool bLegacyThumbPress = ( pLegacy && pLegacy->bValid &&
			( ( pLegacy->ulButtonsPressed & ( ( 1ULL << EVRButtonId_k_EButton_A ) |
			                                  ( 1ULL << EVRButtonId_k_EButton_ApplicationMenu ) |
			                                  ( 1ULL << EVRButtonId_k_EButton_SteamVR_Touchpad ) ) ) != 0 ) );
		if ( thumbPressed[h] || bLegacyThumbPress )
		{
			targetThumb = 1.0f;
		}
		else if ( thumbTouches[h] || stickMag[h] > 0.15f )
		{
			targetThumb = 0.6f;
		}

		// 2. Index: 0 = extended/pointing, 0.35 = touching trigger, 0.35..1.0 = pulling trigger
		float trig = clamp( trigAnalogs[h], 0.0f, 1.0f );
		if ( trig < 0.02f && trigDigitals[h] )
		{
			trig = 1.0f;
		}
		float targetIndex = 0.0f;
		if ( trig > 0.02f )
		{
			targetIndex = 0.35f + 0.65f * trig;
		}
		else if ( indexTouches[h] )
		{
			targetIndex = 0.35f;
		}

		// 3. Middle / Ring / Pinky: 0..1 from analog grip with slight natural cascade
		float grip = clamp( gripAnalogs[h], 0.0f, 1.0f );
		if ( grip < 0.02f && gripDigitals[h] )
		{
			grip = 1.0f;
		}
		float targetMiddle = clamp( grip * 1.00f, 0.0f, 1.0f );
		float targetRing   = clamp( grip * 1.08f, 0.0f, 1.0f );
		float targetPinky  = clamp( grip * 1.15f, 0.0f, 1.0f );

		HL2VRFingerCurl_t &cur = m_FingerCurl[h];
		cur.flThumb  += ( targetThumb  - cur.flThumb  ) * alpha;
		cur.flIndex  += ( targetIndex  - cur.flIndex  ) * alpha;
		cur.flMiddle += ( targetMiddle - cur.flMiddle ) * alpha;
		cur.flRing   += ( targetRing   - cur.flRing   ) * alpha;
		cur.flPinky  += ( targetPinky  - cur.flPinky  ) * alpha;
	}
}

//-----------------------------------------------------------------------------
// Apply user-selected button preset (hl2vr_binding_preset)
//   0 = Quest Standard
//   1 = Swap Jump / Duck
//   2 = Swap Grip Use / Sprint
//   3 = Left-Handed Swap (move<->turn, fire<->altfire, use<->duck)
//-----------------------------------------------------------------------------
void CHl2CoopVRInput::ApplyBindingPreset()
{
	int preset = hl2vr_binding_preset.GetInt();
	if ( hl2vr_custom_binds.GetBool() )
	{
		// Snapshot physical controller inputs before remapping
		const bool rawBtns[8] = {
			m_State.bDuck,       // 0: Left Grip
			m_State.bUse,        // 1: Right Grip
			m_State.bJump,       // 2: Button A / Right Stick Click
			m_State.bReload,     // 3: Button B
			m_State.bFlashlight, // 4: Button X
			m_State.bSprint,     // 5: Left Stick Click
			m_State.bAltFire,    // 6: Left Trigger
			m_State.bFire        // 7: Right Trigger
		};

		if ( preset == 3 )
		{
			float tmpX = m_State.flMoveX;
			float tmpY = m_State.flMoveY;
			m_State.flMoveX = m_State.flTurnX;
			m_State.flMoveY = m_State.flTurnY;
			m_State.flTurnX = tmpX;
			m_State.flTurnY = tmpY;
		}

		auto readBind = [&]( const ConVar &cv ) -> bool
		{
			int idx = clamp( cv.GetInt(), 0, 7 );
			return rawBtns[idx];
		};

		m_State.bFire       = readBind( hl2vr_bind_fire );
		m_State.bAltFire    = readBind( hl2vr_bind_altfire );
		m_State.bUse        = readBind( hl2vr_bind_use );
		m_State.bJump       = readBind( hl2vr_bind_jump );
		m_State.bReload     = readBind( hl2vr_bind_reload );
		m_State.bDuck       = readBind( hl2vr_bind_duck );
		m_State.bSprint     = readBind( hl2vr_bind_sprint );
		m_State.bFlashlight = readBind( hl2vr_bind_flashlight );
		return;
	}

	if ( preset == 1 )
	{
		bool tmp = m_State.bJump;
		m_State.bJump = m_State.bDuck;
		m_State.bDuck = tmp;
	}
	else if ( preset == 2 )
	{
		bool tmp = m_State.bUse;
		m_State.bUse = m_State.bSprint;
		m_State.bSprint = tmp;
	}
	else if ( preset == 3 )
	{
		float tmpX = m_State.flMoveX;
		float tmpY = m_State.flMoveY;
		m_State.flMoveX = m_State.flTurnX;
		m_State.flMoveY = m_State.flTurnY;
		m_State.flTurnX = tmpX;
		m_State.flTurnY = tmpY;

		bool tmpFire = m_State.bFire;
		m_State.bFire = m_State.bAltFire;
		m_State.bAltFire = tmpFire;

		float tmpFireAna = m_State.flFireAnalog;
		m_State.flFireAnalog = m_State.flAltFireAnalog;
		m_State.flAltFireAnalog = tmpFireAna;

		bool tmpUse = m_State.bUse;
		m_State.bUse = m_State.bDuck;
		m_State.bDuck = tmpUse;
	}
}

void CHl2CoopVRInput::ComputeEdges( const HL2VRInputState_t &prev )
{
	m_State.bFireJustPressed        = (  m_State.bFire        && !prev.bFire );
	m_State.bFireJustReleased       = ( !m_State.bFire        &&  prev.bFire );
	m_State.bAltFireJustPressed     = (  m_State.bAltFire     && !prev.bAltFire );
	m_State.bAltFireJustReleased    = ( !m_State.bAltFire     &&  prev.bAltFire );
	m_State.bJumpJustPressed        = (  m_State.bJump        && !prev.bJump );
	m_State.bReloadJustPressed      = (  m_State.bReload      && !prev.bReload );
	m_State.bUseJustPressed         = (  m_State.bUse         && !prev.bUse );
	m_State.bSprintJustPressed      = (  m_State.bSprint      && !prev.bSprint );
	m_State.bDuckJustPressed        = (  m_State.bDuck        && !prev.bDuck );
	m_State.bFlashlightJustPressed  = (  m_State.bFlashlight  && !prev.bFlashlight );
	m_State.bWeaponNextJustPressed  = (  m_State.bWeaponNext  && !prev.bWeaponNext );
	m_State.bWeaponPrevJustPressed  = (  m_State.bWeaponPrev  && !prev.bWeaponPrev );
	m_State.bMenuJustPressed        = (  m_State.bMenu        && !prev.bMenu );

	if ( m_State.bWeaponNextJustPressed )
		m_bPendingWeaponNext = true;
	if ( m_State.bWeaponPrevJustPressed )
		m_bPendingWeaponPrev = true;
	if ( m_State.bFlashlightJustPressed )
		m_bPendingFlashlight = true;
	if ( m_State.bMenuJustPressed )
		m_bPendingMenuToggle = true;
	if ( m_State.bSprintJustPressed && hl2vr_sprint_toggle.GetBool() )
		m_bSprintToggled = !m_bSprintToggled;
	if ( m_State.bDuckJustPressed && hl2vr_duck_toggle.GetBool() )
		m_bDuckToggled = !m_bDuckToggled;
}

void CHl2CoopVRInput::HandleMenuToggle( bool bGameUIVisible )
{
	if ( !m_bPendingMenuToggle )
		return;
	m_bPendingMenuToggle = false;

	if ( !engine )
		return;

	if ( bGameUIVisible )
	{
		if ( engine->IsInGame() )
		{
			engine->ClientCmd_Unrestricted( "gameui_hide\n" );
		}
	}
	else
	{
		engine->ClientCmd_Unrestricted( "gameui_activate\n" );
	}
}

//-----------------------------------------------------------------------------
// Per-frame SteamVR Input update
//-----------------------------------------------------------------------------
void CHl2CoopVRInput::Update( float frametime, const HL2VRHandState_t *pLegacyLeft, const HL2VRHandState_t *pLegacyRight )
{
	HL2VRInputState_t prevState = m_State;

	memset( &m_State, 0, sizeof( m_State ) );
	m_State.matLeftPose.Identity();
	m_State.matRightPose.Identity();

	if ( !engine || !engine->IsInGame() )
	{
		m_bSprintToggled = false;
		m_bDuckToggled = false;
	}

	bool bGotActiveIVRInput = false;
	uint32 activeMask = 0;

	bool bMoveAct = false, bTurnAct = false;
	bool bFireAct = false, bFireAnaAct = false;
	bool bAltFireAct = false, bAltFireAnaAct = false;
	bool bJumpAct = false, bReloadAct = false, bUseAct = false;
	bool bSprintAct = false, bDuckAct = false, bFlashAct = false;
	bool bNextAct = false, bPrevAct = false, bMenuAct = false;
	bool bLThumbTouchAct = false, bRThumbTouchAct = false;
	bool bLIndexTouchAct = false, bRIndexTouchAct = false;
	bool bLGripAnaAct = false, bRGripAnaAct = false;

	if ( m_pVRInput && m_bManifestLoaded && m_hActionSetMain != k_ulInvalidActionSetHandle )
	{
		VRActiveActionSet_t activeSet;
		memset( &activeSet, 0, sizeof( activeSet ) );
		activeSet.ulActionSet = m_hActionSetMain;
		activeSet.ulRestrictedToDevice = k_ulInvalidInputValueHandle;
		activeSet.ulSecondaryActionSet = k_ulInvalidActionSetHandle;
		activeSet.nPriority = 0;

		EVRInputError updErr = m_pVRInput->UpdateActionState( &activeSet, sizeof( VRActiveActionSet_t ), 1 );
		if ( updErr == EVRInputError_VRInputError_None )
		{
			m_nLastUpdateErr = 0;

			auto readAnalog = [&]( uint64_t hAction, InputAnalogActionData_t &outData ) -> bool
			{
				memset( &outData, 0, sizeof( outData ) );
				if ( hAction == k_ulInvalidActionHandle )
					return false;
				EVRInputError e = m_pVRInput->GetAnalogActionData( hAction, &outData, sizeof( outData ), k_ulInvalidInputValueHandle );
				if ( e == EVRInputError_VRInputError_None && outData.bActive )
				{
					bGotActiveIVRInput = true;
					return true;
				}
				return false;
			};

			auto readDigital = [&]( uint64_t hAction, bool *pOutActive = NULL ) -> bool
			{
				if ( pOutActive ) *pOutActive = false;
				if ( hAction == k_ulInvalidActionHandle )
					return false;
				InputDigitalActionData_t data;
				memset( &data, 0, sizeof( data ) );
				EVRInputError e = m_pVRInput->GetDigitalActionData( hAction, &data, sizeof( data ), k_ulInvalidInputValueHandle );
				if ( e == EVRInputError_VRInputError_None && data.bActive )
				{
					bGotActiveIVRInput = true;
					if ( pOutActive ) *pOutActive = true;
					return data.bState;
				}
				return false;
			};

			InputAnalogActionData_t moveData, turnData, fireAnalogData, altFireAnalogData;
			InputAnalogActionData_t leftGripAnalogData, rightGripAnalogData;

			if ( ( bMoveAct = readAnalog( m_hMove, moveData ) ) )
			{
				m_State.flMoveX = moveData.x;
				m_State.flMoveY = moveData.y;
				activeMask |= ( 1u << 0 );
			}
			if ( ( bTurnAct = readAnalog( m_hTurn, turnData ) ) )
			{
				m_State.flTurnX = turnData.x;
				m_State.flTurnY = turnData.y;
				activeMask |= ( 1u << 1 );
			}
			if ( ( bFireAnaAct = readAnalog( m_hFireAnalog, fireAnalogData ) ) )
			{
				m_State.flFireAnalog = fireAnalogData.x;
				activeMask |= ( 1u << 2 );
			}
			if ( ( bAltFireAnaAct = readAnalog( m_hAltFireAnalog, altFireAnalogData ) ) )
			{
				m_State.flAltFireAnalog = altFireAnalogData.x;
				activeMask |= ( 1u << 3 );
			}
			if ( ( bLGripAnaAct = readAnalog( m_hLeftGripAnalog, leftGripAnalogData ) ) )
			{
				m_State.flLeftGripAnalog = leftGripAnalogData.x;
				activeMask |= ( 1u << 17 );
			}
			if ( ( bRGripAnaAct = readAnalog( m_hRightGripAnalog, rightGripAnalogData ) ) )
			{
				m_State.flRightGripAnalog = rightGripAnalogData.x;
				activeMask |= ( 1u << 18 );
			}

			// Hysteresis on analog trigger fallback so clicks never chatter
			const float flPressThresh = clamp( hl2vr_trigger_threshold.GetFloat(), 0.15f, 0.95f );
			const float flReleaseThresh = Max( 0.05f, flPressThresh - 0.20f );
			if ( m_bAnalogFireLatched )
				m_bAnalogFireLatched = ( m_State.flFireAnalog >= flReleaseThresh );
			else
				m_bAnalogFireLatched = ( m_State.flFireAnalog >= flPressThresh );

			if ( m_bAnalogAltFireLatched )
				m_bAnalogAltFireLatched = ( m_State.flAltFireAnalog >= flReleaseThresh );
			else
				m_bAnalogAltFireLatched = ( m_State.flAltFireAnalog >= flPressThresh );

			bool bFireDigital = readDigital( m_hFire, &bFireAct );
			bool bAltFireDigital = readDigital( m_hAltFire, &bAltFireAct );
			m_State.bFire = bFireDigital || m_bAnalogFireLatched;
			m_State.bAltFire = bAltFireDigital || m_bAnalogAltFireLatched;
			if ( bFireAct ) activeMask |= ( 1u << 4 );
			if ( bAltFireAct ) activeMask |= ( 1u << 5 );

			m_State.bJump       = readDigital( m_hJump, &bJumpAct );
			m_State.bReload     = readDigital( m_hReload, &bReloadAct );
			m_State.bUse        = readDigital( m_hUse, &bUseAct );
			m_State.bSprint     = readDigital( m_hSprint, &bSprintAct );
			m_State.bDuck       = readDigital( m_hDuck, &bDuckAct );
			m_State.bFlashlight = readDigital( m_hFlashlight, &bFlashAct );
			m_State.bWeaponNext = readDigital( m_hWeaponNext, &bNextAct );
			m_State.bWeaponPrev = readDigital( m_hWeaponPrev, &bPrevAct );
			m_State.bMenu       = readDigital( m_hMenu, &bMenuAct );

			m_State.bLeftThumbTouch  = readDigital( m_hLeftThumbTouch, &bLThumbTouchAct );
			m_State.bRightThumbTouch = readDigital( m_hRightThumbTouch, &bRThumbTouchAct );
			m_State.bLeftIndexTouch  = readDigital( m_hLeftIndexTouch, &bLIndexTouchAct );
			m_State.bRightIndexTouch = readDigital( m_hRightIndexTouch, &bRIndexTouchAct );

			if ( bJumpAct )        activeMask |= ( 1u << 6 );
			if ( bReloadAct )      activeMask |= ( 1u << 7 );
			if ( bUseAct )         activeMask |= ( 1u << 8 );
			if ( bSprintAct )      activeMask |= ( 1u << 9 );
			if ( bDuckAct )        activeMask |= ( 1u << 10 );
			if ( bFlashAct )       activeMask |= ( 1u << 11 );
			if ( bNextAct )        activeMask |= ( 1u << 12 );
			if ( bPrevAct )        activeMask |= ( 1u << 13 );
			if ( bMenuAct )        activeMask |= ( 1u << 14 );
			if ( bLThumbTouchAct ) activeMask |= ( 1u << 19 );
			if ( bRThumbTouchAct ) activeMask |= ( 1u << 20 );
			if ( bLIndexTouchAct ) activeMask |= ( 1u << 21 );
			if ( bRIndexTouchAct ) activeMask |= ( 1u << 22 );

			// Optional pose actions
			const float flEyeHeightSub = g_Hl2CoopVR.GetEyeHeightSubtractInches();

			if ( m_hLeftHandPose != k_ulInvalidActionHandle && m_pVRInput->GetPoseActionDataForNextFrame )
			{
				InputPoseActionData_t poseData;
				memset( &poseData, 0, sizeof( poseData ) );
				if ( m_pVRInput->GetPoseActionDataForNextFrame(
					m_hLeftHandPose,
					ETrackingUniverseOrigin_TrackingUniverseStanding,
					&poseData, sizeof( poseData ), k_ulInvalidInputValueHandle ) == EVRInputError_VRInputError_None
					&& poseData.bActive && poseData.pose.bPoseIsValid )
				{
					m_State.bLeftPoseValid = true;
					m_State.matLeftPose = OpenVRPose34ToSource( poseData.pose.mDeviceToAbsoluteTracking, flEyeHeightSub );
					activeMask |= ( 1u << 15 );
				}
			}

			if ( m_hRightHandPose != k_ulInvalidActionHandle && m_pVRInput->GetPoseActionDataForNextFrame )
			{
				InputPoseActionData_t poseData;
				memset( &poseData, 0, sizeof( poseData ) );
				if ( m_pVRInput->GetPoseActionDataForNextFrame(
					m_hRightHandPose,
					ETrackingUniverseOrigin_TrackingUniverseStanding,
					&poseData, sizeof( poseData ), k_ulInvalidInputValueHandle ) == EVRInputError_VRInputError_None
					&& poseData.bActive && poseData.pose.bPoseIsValid )
				{
					m_State.bRightPoseValid = true;
					m_State.matRightPose = OpenVRPose34ToSource( poseData.pose.mDeviceToAbsoluteTracking, flEyeHeightSub );
					activeMask |= ( 1u << 16 );
				}
			}
		}
		else if ( (int)updErr != m_nLastUpdateErr )
		{
			m_nLastUpdateErr = (int)updErr;
			VRInputLog( "UpdateActionState failed: err=%d (falling back to legacy controller state)", (int)updErr );
		}
	}

	m_State.bUsingIVRInput = bGotActiveIVRInput;

	if ( activeMask != m_nLastActiveMask )
	{
		m_nLastActiveMask = activeMask;
		m_bLoggedFirstActiveInput = ( activeMask != 0 );
		VRInputLog( "SteamVR IVRInput activeMask=0x%06x (move=%d turn=%d fire=%d/%d alt=%d/%d jump=%d reload=%d use=%d sprint=%d duck=%d flash=%d menu=%d touch=%d%d%d%d grip=%d%d poses=%d/%d)",
			activeMask, (int)bMoveAct, (int)bTurnAct, (int)bFireAct, (int)bFireAnaAct,
			(int)bAltFireAct, (int)bAltFireAnaAct, (int)bJumpAct, (int)bReloadAct,
			(int)bUseAct, (int)bSprintAct, (int)bDuckAct, (int)bFlashAct, (int)bMenuAct,
			(int)bLThumbTouchAct, (int)bRThumbTouchAct, (int)bLIndexTouchAct, (int)bRIndexTouchAct,
			(int)bLGripAnaAct, (int)bRGripAnaAct,
			(int)m_State.bLeftPoseValid, (int)m_State.bRightPoseValid );
	}

	// Per-action legacy fallback: any individual action unbound by SteamVR (e.g. during
	// Steam Link controller driver handoff) still falls back cleanly to HL2VRHandState_t.
	const HL2VRHandState_t *pL = pLegacyLeft ? pLegacyLeft : &g_Hl2CoopVR.GetHandState( HL2VR_HAND_LEFT );
	const HL2VRHandState_t *pR = pLegacyRight ? pLegacyRight : &g_Hl2CoopVR.GetHandState( HL2VR_HAND_RIGHT );
	const float flLegacyTrigThresh = clamp( hl2vr_trigger_threshold.GetFloat(), 0.1f, 0.95f );

	if ( pL && pL->bValid )
	{
		if ( !bMoveAct )
		{
			m_State.flMoveX = pL->flThumbstickX;
			m_State.flMoveY = pL->flThumbstickY;
		}
		if ( !bAltFireAnaAct )
		{
			m_State.flAltFireAnalog = pL->flTrigger;
		}
		if ( !bAltFireAct && !bAltFireAnaAct )
		{
			m_State.bAltFire = ( pL->flTrigger > flLegacyTrigThresh );
		}
		if ( !bDuckAct )
		{
			m_State.bDuck = ( ( pL->ulButtonsPressed & ( 1ULL << EVRButtonId_k_EButton_Grip ) ) != 0 );
		}
		if ( !bLGripAnaAct )
		{
			m_State.flLeftGripAnalog = m_State.bDuck ? 1.0f : 0.0f;
		}
		if ( !bSprintAct )
		{
			m_State.bSprint = ( ( pL->ulButtonsPressed & ( 1ULL << EVRButtonId_k_EButton_SteamVR_Touchpad ) ) != 0 );
		}
		if ( !bFlashAct )
		{
			m_State.bFlashlight = ( ( pL->ulButtonsPressed & ( 1ULL << EVRButtonId_k_EButton_A ) ) != 0 );
		}
		if ( !bMenuAct )
		{
			m_State.bMenu = ( ( pL->ulButtonsPressed & ( ( 1ULL << EVRButtonId_k_EButton_ApplicationMenu ) | ( 1ULL << EVRButtonId_k_EButton_System ) ) ) != 0 );
		}
	}

	if ( pR && pR->bValid )
	{
		if ( !bTurnAct )
		{
			m_State.flTurnX = pR->flThumbstickX;
			m_State.flTurnY = pR->flThumbstickY;
		}
		if ( !bFireAnaAct )
		{
			m_State.flFireAnalog = pR->flTrigger;
		}
		if ( !bFireAct && !bFireAnaAct )
		{
			m_State.bFire = ( pR->flTrigger > flLegacyTrigThresh );
		}
		if ( !bUseAct )
		{
			m_State.bUse = ( ( pR->ulButtonsPressed & ( 1ULL << EVRButtonId_k_EButton_Grip ) ) != 0 );
		}
		if ( !bRGripAnaAct )
		{
			m_State.flRightGripAnalog = m_State.bUse ? 1.0f : 0.0f;
		}
		if ( !bJumpAct )
		{
			m_State.bJump = ( ( pR->ulButtonsPressed & ( ( 1ULL << EVRButtonId_k_EButton_A ) | ( 1ULL << EVRButtonId_k_EButton_SteamVR_Touchpad ) ) ) != 0 );
		}
		if ( !bReloadAct )
		{
			m_State.bReload = ( ( pR->ulButtonsPressed & ( 1ULL << EVRButtonId_k_EButton_ApplicationMenu ) ) != 0 );
		}
	}

	// Capture physical right trigger for menu pointer clicks (independent of left-handed preset)
	m_bMenuClickPhysicalRight = m_State.bFire;

	// Update per-finger capacitive touch & analog curl from physical controller state (pre-preset)
	const bool rawLeftThumbPressed  = ( m_State.bSprint || m_State.bFlashlight || m_State.bMenu );
	const bool rawRightThumbPressed = ( m_State.bJump || m_State.bReload );
	UpdateFingerCurls(
		frametime,
		pL, pR,
		m_State.flAltFireAnalog, m_State.bAltFire,
		m_State.flFireAnalog, m_State.bFire,
		m_State.flLeftGripAnalog, m_State.bDuck,
		m_State.flRightGripAnalog, m_State.bUse,
		rawLeftThumbPressed, rawRightThumbPressed,
		m_State.flMoveX, m_State.flMoveY,
		m_State.flTurnX, m_State.flTurnY );

	// Apply user-selected button preset (hl2vr_binding_preset)
	ApplyBindingPreset();

	// Always read turn-stick Y axis directly for reliable weapon switching (invnext / invprev).
	// Runs alongside dedicated weaponnext/weaponprev digital actions so Quest right-stick U/D always works.
	{
		const float flAbsX = fabsf( m_State.flTurnX );
		const float flAbsY = fabsf( m_State.flTurnY );
		if ( m_bStickWeaponSwitchLatched )
		{
			if ( flAbsY < 0.30f )
			{
				m_bStickWeaponSwitchLatched = false;
			}
		}
		else if ( flAbsY > 0.65f && flAbsY > flAbsX )
		{
			m_bStickWeaponSwitchLatched = true;
			if ( m_State.flTurnY > 0.0f )
				m_State.bWeaponNext = true;
			else
				m_State.bWeaponPrev = true;
		}
	}

	ComputeEdges( prevState );

	// Handle Esc menu toggle right here too so closing a paused menu works even when CreateMove isn't ticking
	if ( m_bPendingMenuToggle && enginevgui && enginevgui->IsGameUIVisible() )
	{
		HandleMenuToggle( true );
	}
}

//-----------------------------------------------------------------------------
// Apply decoded VR input to Source CUserCmd
//-----------------------------------------------------------------------------
void CHl2CoopVRInput::ApplyToUserCmd( float frametime, CUserCmd *cmd, bool bGameUIVisible )
{
	if ( !cmd )
		return;

	// Ensure hud_fastswitch 1 once on first gameplay tick so invnext/invprev switch weapons immediately
	if ( !m_bEnforcedFastSwitch )
	{
		static ConVarRef s_fastSwitch( "hud_fastswitch" );
		if ( s_fastSwitch.IsValid() )
		{
			s_fastSwitch.SetValue( 1 );
			m_bEnforcedFastSwitch = true;
		}
	}

	// Allow Menu button to toggle Esc menu in both states
	HandleMenuToggle( bGameUIVisible );

	if ( bGameUIVisible )
	{
		// Suppress world movement and weapon firing while interacting with Esc/VGUI menus
		cmd->buttons &= ~( IN_ATTACK | IN_ATTACK2 );
		m_bPendingWeaponNext = false;
		m_bPendingWeaponPrev = false;
		m_bPendingFlashlight = false;
		return;
	}

	static ConVarRef s_deadzone( "hl2vr_deadzone" );
	static ConVarRef s_turnSpeed( "hl2vr_turn_speed" );
	const float dz = clamp( s_deadzone.IsValid() ? s_deadzone.GetFloat() : 0.18f, 0.05f, 0.5f );
	const float flTurnSpeed = s_turnSpeed.IsValid() ? s_turnSpeed.GetFloat() : 120.0f;
	const float flMoveScale = clamp( hl2vr_move_speed.GetFloat(), 100.0f, 1000.0f );

	C_BasePlayer *player = C_BasePlayer::GetLocalPlayer();
	if ( player && player->GetVehicle() )
	{
		// Steering and throttle stay in seat space even when looking sideways.
		// The crane reads buttons, while wheeled vehicles also sample analog axes.
		const float x = m_State.flMoveX, y = m_State.flMoveY;
		if ( fabsf( x ) > dz )
		{
			cmd->sidemove += copysignf( 450.0f * clamp( ( fabsf( x ) - dz ) / ( 1.0f - dz ), 0.0f, 1.0f ), x );
			cmd->buttons |= x > 0 ? IN_MOVERIGHT : IN_MOVELEFT;
		}
		if ( fabsf( y ) > dz )
		{
			cmd->forwardmove += copysignf( 450.0f * clamp( ( fabsf( y ) - dz ) / ( 1.0f - dz ), 0.0f, 1.0f ), y );
			cmd->buttons |= y > 0 ? IN_FORWARD : IN_BACK;
		}
		m_bPendingWeaponNext = m_bPendingWeaponPrev = false;
		m_bSnapTurnLatched = fabsf( m_State.flTurnX ) > 0.30f;
		m_bSprintToggled = false;
		m_bDuckToggled = false;
	}
	else
	{
		// 1. Turning (right thumbstick X: 45-deg snap turn default or smooth turn).
		// Apply directly to CClientVirtualReality torso yaw so hand aiming never drifts torso.
		float turnX = m_State.flTurnX;
		float turnY = m_State.flTurnY;
		float flTurnDelta = 0.0f;
		if ( hl2vr_snap_turn.GetBool() )
		{
			if ( m_bSnapTurnLatched )
			{
				if ( fabsf( turnX ) < 0.30f )
				{
					m_bSnapTurnLatched = false;
				}
			}
			else if ( fabsf( turnX ) > 0.65f && fabsf( turnX ) >= fabsf( turnY ) )
			{
				m_bSnapTurnLatched = true;
				float snapDeg = clamp( hl2vr_snap_turn_angle.GetFloat(), 5.0f, 90.0f );
				flTurnDelta = ( turnX > 0.0f ) ? -snapDeg : snapDeg;
			}
		}
		else
		{
			if ( fabsf( turnX ) > dz && fabsf( turnX ) >= fabsf( turnY ) * 0.5f )
			{
				float sign = ( turnX >= 0.0f ) ? 1.0f : -1.0f;
				float scaledTurn = clamp( ( fabsf( turnX ) - dz ) / ( 1.0f - dz ), 0.0f, 1.0f );
				flTurnDelta = -sign * scaledTurn * flTurnSpeed * frametime;
			}
		}
		if ( fabsf( flTurnDelta ) > 1e-4f )
		{
			g_ClientVirtualReality.AddTorsoYaw( flTurnDelta );
		}

		// 2. Locomotion (left thumbstick with radial deadzone, or keyboard WASD fallback).
		// Rotate once cleanly from refYaw (HMD or left hand) into the final cmd->viewangles yaw
		// (right-hand aim yaw) so walking forward/back/left/right never double-rotates or slides.
		float moveX = m_State.flMoveX;
		float moveY = m_State.flMoveY;
		float moveMag = sqrtf( moveX * moveX + moveY * moveY );

		float localFwd = 0.0f;
		float localRight = 0.0f;
		bool bStickMoving = ( moveMag > dz );
		if ( bStickMoving )
		{
			float scaledMag = clamp( ( moveMag - dz ) / ( 1.0f - dz ), 0.0f, 1.0f );
			float invMag = 1.0f / moveMag;
			localFwd   = ( moveY * invMag ) * scaledMag * flMoveScale;
			localRight = ( moveX * invMag ) * scaledMag * flMoveScale;
		}
		else
		{
			// Auto-cancel toggled sprint when player stops moving the stick (unless pressing WASD)
			if ( fabsf( cmd->forwardmove ) < 1.0f && fabsf( cmd->sidemove ) < 1.0f )
			{
				m_bSprintToggled = false;
			}
			localFwd = cmd->forwardmove;
			localRight = cmd->sidemove;
		}

		if ( fabsf( localFwd ) > 1.0f || fabsf( localRight ) > 1.0f )
		{
			auto extractFlatYaw = []( const VMatrix &mat ) -> float
			{
				Vector vFwd = mat.GetForward();
				vFwd.z = 0.0f;
				if ( vFwd.LengthSqr() > 0.01f )
				{
					return RAD2DEG( atan2f( vFwd.y, vFwd.x ) );
				}
				Vector vUp = mat.GetUp();
				vUp.z = 0.0f;
				if ( vUp.LengthSqr() > 0.01f )
				{
					// Looking straight down: +up points forward; straight up: -up points forward
					if ( mat.GetForward().z > 0.0f )
						vUp = -vUp;
					return RAD2DEG( atan2f( vUp.y, vUp.x ) );
				}
				QAngle ang;
				MatrixAngles( mat.As3x4(), ang );
				return ang.y;
			};

			const VMatrix &worldFromMidEye = g_ClientVirtualReality.GetWorldFromMidEye();
			float refYaw = extractFlatYaw( worldFromMidEye );

			if ( bStickMoving && hl2vr_move_direction.GetInt() == 1 )
			{
				VMatrix worldFromLeftHand;
				if ( g_Hl2CoopVR.GetWorldHandTransform( HL2VR_HAND_LEFT, worldFromMidEye, worldFromLeftHand, false ) )
				{
					refYaw = extractFlatYaw( worldFromLeftHand );
				}
			}

			// Must match the exact yaw that in_main.cpp writes into cmd->viewangles (with roll=0)!
			float aimYaw = refYaw;
			Vector vHandOrigin;
			QAngle angHandAngles;
			if ( g_Hl2CoopVR.GetLastWorldHandAim( vHandOrigin, angHandAngles ) )
			{
				aimYaw = AngleNormalize( angHandAngles.y );
			}
			else
			{
				QAngle hmdAngles;
				MatrixAngles( worldFromMidEye.As3x4(), hmdAngles );
				aimYaw = AngleNormalize( hmdAngles.y );
			}

			float deltaRad = DEG2RAD( AngleDiff( refYaw, aimYaw ) );
			float c = cosf( deltaRad );
			float s = sinf( deltaRad );
			float outFwd   =  localFwd * c + localRight * s;
			float outRight = -localFwd * s + localRight * c;

			cmd->forwardmove = outFwd;
			cmd->sidemove    = outRight;

			// Mirror stick intent into directional buttons only for ladder movement
			if ( bStickMoving )
			{
				cmd->buttons &= ~( IN_FORWARD | IN_BACK | IN_MOVELEFT | IN_MOVERIGHT );
				if ( localFwd > 10.0f )
					cmd->buttons |= IN_FORWARD;
				else if ( localFwd < -10.0f )
					cmd->buttons |= IN_BACK;
				if ( localRight > 10.0f )
					cmd->buttons |= IN_MOVERIGHT;
				else if ( localRight < -10.0f )
					cmd->buttons |= IN_MOVELEFT;
			}
		}
		else if ( m_State.bUsingIVRInput )
		{
			cmd->forwardmove = 0.0f;
			cmd->sidemove = 0.0f;
		}
	}

	// 3. Held digital gameplay actions
	if ( m_State.bFire )
		cmd->buttons |= IN_ATTACK;
	if ( m_State.bAltFire )
		cmd->buttons |= IN_ATTACK2;
	if ( m_State.bJump )
		cmd->buttons |= IN_JUMP;
	if ( m_State.bReload )
		cmd->buttons |= IN_RELOAD;
	if ( m_State.bUse )
		cmd->buttons |= IN_USE;

	if ( hl2vr_sprint_toggle.GetBool() )
	{
		if ( m_bSprintToggled )
			cmd->buttons |= IN_SPEED;
	}
	else if ( m_State.bSprint )
	{
		cmd->buttons |= IN_SPEED;
	}

	if ( hl2vr_duck_toggle.GetBool() )
	{
		if ( m_bDuckToggled )
			cmd->buttons |= IN_DUCK;
	}
	else if ( m_State.bDuck )
	{
		cmd->buttons |= IN_DUCK;
	}

	// 4. Edge-triggered console actions
	if ( engine )
	{
		if ( m_bPendingWeaponNext )
		{
			m_bPendingWeaponNext = false;
			engine->ClientCmd_Unrestricted( "invnext\n" );
		}
		if ( m_bPendingWeaponPrev )
		{
			m_bPendingWeaponPrev = false;
			engine->ClientCmd_Unrestricted( "invprev\n" );
		}
		if ( m_bPendingFlashlight )
		{
			m_bPendingFlashlight = false;
			engine->ClientCmd_Unrestricted( "impulse 100\n" );
		}
	}
}

//-----------------------------------------------------------------------------
// VGUI Menu Laser Pointer (Right VR hand ray -> 3D HUD quad -> VGUI cursor/clicks)
//-----------------------------------------------------------------------------
void CHl2CoopVRInput::ReleaseMenuMouseIfHeld()
{
	if ( !m_bMenuMouseLeftDown )
		return;

	m_bMenuMouseLeftDown = false;
	if ( g_InputInternal )
	{
		g_InputInternal->SetMouseCodeState( MOUSE_LEFT, vgui::BUTTON_RELEASED );
		g_InputInternal->InternalMouseReleased( MOUSE_LEFT );
	}
}

bool CHl2CoopVRInput::UpdateVRMenuPointer(
	const Vector &handOrigin,
	const Vector &handForward,
	const Vector &hudUL,
	const Vector &hudUR,
	const Vector &hudLL,
	const Vector &hudLR,
	bool bGameUIVisible,
	Vector *pOutHitPos )
{
	(void)hudLR;

	const bool bMenuClickHeld = ( m_bMenuClickPhysicalRight || m_State.bFire );

	if ( !bGameUIVisible || !hl2vr_menu_pointer.GetBool() )
	{
		m_bMenuPointerHit = false;
		m_flMenuScrollAccum = 0.0f;
		ReleaseMenuMouseIfHeld();
		return false;
	}

	// Normalize hand forward direction
	Vector rayDir = handForward;
	float dirLen = rayDir.Length();
	if ( dirLen < 1e-4f )
	{
		m_bMenuPointerHit = false;
		if ( !bMenuClickHeld )
			ReleaseMenuMouseIfHeld();
		return false;
	}
	rayDir /= dirLen;

	// Quad basis vectors from top-left corner:
	//   hudUL -> hudUR corresponds to texture U in [0, 1] (left -> right)
	//   hudUL -> hudLL corresponds to texture V in [0, 1] (top  -> bottom)
	Vector edgeRight = hudUR - hudUL;
	Vector edgeDown  = hudLL - hudUL;
	float lenRightSq = DotProduct( edgeRight, edgeRight );
	float lenDownSq  = DotProduct( edgeDown, edgeDown );
	if ( lenRightSq < 1e-4f || lenDownSq < 1e-4f )
	{
		m_bMenuPointerHit = false;
		if ( !bMenuClickHeld )
			ReleaseMenuMouseIfHeld();
		return false;
	}

	Vector planeNormal = CrossProduct( edgeRight, edgeDown );
	float denom = DotProduct( rayDir, planeNormal );
	if ( fabsf( denom ) < 1e-6f )
	{
		m_bMenuPointerHit = false;
		if ( !bMenuClickHeld )
			ReleaseMenuMouseIfHeld();
		return false;
	}

	float t = DotProduct( hudUL - handOrigin, planeNormal ) / denom;
	if ( t <= 0.0f )
	{
		m_bMenuPointerHit = false;
		if ( !bMenuClickHeld )
			ReleaseMenuMouseIfHeld();
		return false;
	}

	Vector hitPos = handOrigin + rayDir * t;
	Vector rel = hitPos - hudUL;
	float u = DotProduct( rel, edgeRight ) / lenRightSq;
	float v = DotProduct( rel, edgeDown ) / lenDownSq;

	if ( u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f )
	{
		m_bMenuPointerHit = false;
		if ( !bMenuClickHeld )
			ReleaseMenuMouseIfHeld();
		return false;
	}

	// Hit the HUD/menu quad!
	m_bMenuPointerHit = true;
	m_vecMenuPointerHitPos = hitPos;
	if ( pOutHitPos )
	{
		*pOutHitPos = hitPos;
	}

	// Map (u, v) in [0..1] to VGUI surface space (typically 640x480 in VR mode)
	int screenW = 640;
	int screenH = 480;
	if ( vgui::surface() )
	{
		int sw = 0, sh = 0;
		vgui::surface()->GetScreenSize( sw, sh );
		if ( sw > 0 && sh > 0 )
		{
			screenW = sw;
			screenH = sh;
		}
	}

	int px = clamp( (int)( u * (float)screenW + 0.5f ), 0, screenW - 1 );
	int py = clamp( (int)( v * (float)screenH + 0.5f ), 0, screenH - 1 );

	if ( px != m_nLastCursorX || py != m_nLastCursorY )
	{
		m_nLastCursorX = px;
		m_nLastCursorY = py;

		if ( vgui::surface() )
		{
			vgui::surface()->SurfaceSetCursorPos( px, py );
		}
		if ( g_InputInternal )
		{
			g_InputInternal->UpdateCursorPosInternal( px, py );
			g_InputInternal->InternalCursorMoved( px, py );
		}
		else if ( vgui::input() )
		{
			vgui::input()->SetCursorPos( px, py );
		}
	}

	// Drive MOUSE_LEFT click from right trigger (idempotent even if called twice per frame)
	if ( bMenuClickHeld && !m_bMenuMouseLeftDown )
	{
		m_bMenuMouseLeftDown = true;
		if ( g_InputInternal )
		{
			g_InputInternal->UpdateCursorPosInternal( px, py );
			g_InputInternal->SetMouseCodeState( MOUSE_LEFT, vgui::BUTTON_PRESSED );
			g_InputInternal->InternalMousePressed( MOUSE_LEFT );
		}
	}
	else if ( !bMenuClickHeld && m_bMenuMouseLeftDown )
	{
		ReleaseMenuMouseIfHeld();
	}

	// Optional scroll-wheel support from right thumbstick Y for Options / Map / Server lists
	if ( g_InputInternal && fabsf( m_State.flTurnY ) > 0.5f )
	{
		m_flMenuScrollAccum += m_State.flTurnY * 0.15f;
		if ( m_flMenuScrollAccum >= 1.0f )
		{
			m_flMenuScrollAccum -= 1.0f;
			g_InputInternal->InternalMouseWheeled( 1 );
		}
		else if ( m_flMenuScrollAccum <= -1.0f )
		{
			m_flMenuScrollAccum += 1.0f;
			g_InputInternal->InternalMouseWheeled( -1 );
		}
	}
	else
	{
		m_flMenuScrollAccum = 0.0f;
	}

	return true;
}

//-----------------------------------------------------------------------------
// Console diagnostics
//-----------------------------------------------------------------------------
void CHl2CoopVRInput::PrintStatus() const
{
	Msg( "[HL2CoopVRInput] Init=%d ManifestLoaded=%d ActiveIVRInput=%d Preset=%d Snap=%d(%.0fdeg) Iface=%s\n",
		m_bInitialized ? 1 : 0,
		m_bManifestLoaded ? 1 : 0,
		m_State.bUsingIVRInput ? 1 : 0,
		hl2vr_binding_preset.GetInt(),
		hl2vr_snap_turn.GetBool() ? 1 : 0,
		hl2vr_snap_turn_angle.GetFloat(),
		m_szInterfaceVersion[0] ? m_szInterfaceVersion : "(none)" );
	Msg( "  Manifest: %s\n", m_szManifestPath[0] ? m_szManifestPath : "(none)" );
	Msg( "  Move=(%.2f, %.2f) Turn=(%.2f, %.2f) Trig=(R:%.2f L:%.2f) Grip=(L:%.2f R:%.2f)\n",
		m_State.flMoveX, m_State.flMoveY,
		m_State.flTurnX, m_State.flTurnY,
		m_State.flFireAnalog, m_State.flAltFireAnalog,
		m_State.flLeftGripAnalog, m_State.flRightGripAnalog );
	Msg( "  Touch: LThumb=%d LIdx=%d RThumb=%d RIdx=%d | Curl L=(%.2f,%.2f,%.2f,%.2f,%.2f) R=(%.2f,%.2f,%.2f,%.2f,%.2f)\n",
		m_State.bLeftThumbTouch ? 1 : 0, m_State.bLeftIndexTouch ? 1 : 0,
		m_State.bRightThumbTouch ? 1 : 0, m_State.bRightIndexTouch ? 1 : 0,
		m_FingerCurl[0].flThumb, m_FingerCurl[0].flIndex, m_FingerCurl[0].flMiddle, m_FingerCurl[0].flRing, m_FingerCurl[0].flPinky,
		m_FingerCurl[1].flThumb, m_FingerCurl[1].flIndex, m_FingerCurl[1].flMiddle, m_FingerCurl[1].flRing, m_FingerCurl[1].flPinky );
	Msg( "  Btns: Fire=%d Alt=%d Jump=%d Reload=%d Use=%d Sprint=%d Duck=%d(tog=%d) Flash=%d Next=%d Prev=%d Menu=%d\n",
		m_State.bFire ? 1 : 0, m_State.bAltFire ? 1 : 0,
		m_State.bJump ? 1 : 0, m_State.bReload ? 1 : 0,
		m_State.bUse ? 1 : 0, m_State.bSprint ? 1 : 0,
		m_State.bDuck ? 1 : 0, m_bDuckToggled ? 1 : 0,
		m_State.bFlashlight ? 1 : 0,
		m_State.bWeaponNext ? 1 : 0, m_State.bWeaponPrev ? 1 : 0,
		m_State.bMenu ? 1 : 0 );
	Msg( "  MenuPointer: hit=%d cursor=(%d,%d) clickHeld=%d\n",
		m_bMenuPointerHit ? 1 : 0, m_nLastCursorX, m_nLastCursorY, m_bMenuMouseLeftDown ? 1 : 0 );
}
