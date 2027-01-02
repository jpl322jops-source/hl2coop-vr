//========= Half-Life 2 Co-op VR Mod ==========================================//
//
// Purpose: Multiplayer VR head and 6DoF L/R hand pose synchronization
//          shared protocol, validation, and client throttled sender.
//
//=============================================================================//

#include "cbase.h"
#include "hl2coop_vr_net.h"
#include "convar.h"

#ifdef CLIENT_DLL
#include "c_baseplayer.h"
#include "sourcevr/isourcevirtualreality.h"
#include "hl2coop_vr/hl2coop_vr.h"
#include "hl2coop_vr/hl2coop_vr_input.h"
#endif

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

//-----------------------------------------------------------------------------
// Shared validation & command parsing
//-----------------------------------------------------------------------------

bool HL2VRNet_IsFiniteVector( const Vector &v )
{
	return IsFinite( v.x ) && IsFinite( v.y ) && IsFinite( v.z );
}

bool HL2VRNet_IsFiniteAngles( const QAngle &a )
{
	return IsFinite( a.x ) && IsFinite( a.y ) && IsFinite( a.z );
}

void HL2VRNet_SanitizePose( HL2VRNetPose_t &pose )
{
	if ( !HL2VRNet_IsFiniteVector( pose.vecHeadOffset ) )
		pose.vecHeadOffset.Init( 0.0f, 0.0f, 64.0f );
	if ( !HL2VRNet_IsFiniteAngles( pose.angHeadAngles ) )
		pose.angHeadAngles.Init();
	if ( !HL2VRNet_IsFiniteVector( pose.vecLeftHandOffset ) )
		pose.vecLeftHandOffset.Init();
	if ( !HL2VRNet_IsFiniteAngles( pose.angLeftHandAngles ) )
		pose.angLeftHandAngles.Init();
	if ( !HL2VRNet_IsFiniteVector( pose.vecRightHandOffset ) )
		pose.vecRightHandOffset.Init();
	if ( !HL2VRNet_IsFiniteAngles( pose.angRightHandAngles ) )
		pose.angRightHandAngles.Init();

	pose.vecHeadOffset.x = clamp( pose.vecHeadOffset.x, -HL2VR_NET_MAX_XY_OFFSET, HL2VR_NET_MAX_XY_OFFSET );
	pose.vecHeadOffset.y = clamp( pose.vecHeadOffset.y, -HL2VR_NET_MAX_XY_OFFSET, HL2VR_NET_MAX_XY_OFFSET );
	pose.vecHeadOffset.z = clamp( pose.vecHeadOffset.z, HL2VR_NET_MIN_HEAD_Z_OFFSET, HL2VR_NET_MAX_HEAD_Z_OFFSET );

	pose.angHeadAngles.x = clamp( AngleNormalize( pose.angHeadAngles.x ), -89.0f, 89.0f );
	pose.angHeadAngles.y = AngleNormalize( pose.angHeadAngles.y );
	pose.angHeadAngles.z = clamp( AngleNormalize( pose.angHeadAngles.z ), -89.0f, 89.0f );

	pose.vecLeftHandOffset.x = clamp( pose.vecLeftHandOffset.x, -HL2VR_NET_MAX_XY_OFFSET, HL2VR_NET_MAX_XY_OFFSET );
	pose.vecLeftHandOffset.y = clamp( pose.vecLeftHandOffset.y, -HL2VR_NET_MAX_XY_OFFSET, HL2VR_NET_MAX_XY_OFFSET );
	pose.vecLeftHandOffset.z = clamp( pose.vecLeftHandOffset.z, HL2VR_NET_MIN_HAND_Z_OFFSET, HL2VR_NET_MAX_HAND_Z_OFFSET );

	pose.angLeftHandAngles.x = AngleNormalize( pose.angLeftHandAngles.x );
	pose.angLeftHandAngles.y = AngleNormalize( pose.angLeftHandAngles.y );
	pose.angLeftHandAngles.z = AngleNormalize( pose.angLeftHandAngles.z );

	pose.vecRightHandOffset.x = clamp( pose.vecRightHandOffset.x, -HL2VR_NET_MAX_XY_OFFSET, HL2VR_NET_MAX_XY_OFFSET );
	pose.vecRightHandOffset.y = clamp( pose.vecRightHandOffset.y, -HL2VR_NET_MAX_XY_OFFSET, HL2VR_NET_MAX_XY_OFFSET );
	pose.vecRightHandOffset.z = clamp( pose.vecRightHandOffset.z, HL2VR_NET_MIN_HAND_Z_OFFSET, HL2VR_NET_MAX_HAND_Z_OFFSET );

	pose.angRightHandAngles.x = AngleNormalize( pose.angRightHandAngles.x );
	pose.angRightHandAngles.y = AngleNormalize( pose.angRightHandAngles.y );
	pose.angRightHandAngles.z = AngleNormalize( pose.angRightHandAngles.z );
}

static bool ParseFiniteFloatArg( const CCommand &args, int nIndex, float &flOut )
{
	if ( nIndex < 0 || nIndex >= args.ArgC() )
		return false;

	const char *pszArg = args[nIndex];
	if ( !pszArg || !pszArg[0] )
		return false;

	float flVal = static_cast<float>( atof( pszArg ) );
	if ( !IsFinite( flVal ) )
		return false;

	flOut = flVal;
	return true;
}

bool HL2VRNet_ParsePoseCommand( const CCommand &args, HL2VRNetPose_t &outPose )
{
	if ( args.ArgC() < 2 )
		return false;

	int nVRMode = atoi( args[1] );
	if ( nVRMode == 0 )
	{
		outPose.bVRMode = false;
		outPose.vecHeadOffset.Init( 0.0f, 0.0f, 64.0f );
		outPose.angHeadAngles.Init();
		outPose.vecLeftHandOffset.Init();
		outPose.angLeftHandAngles.Init();
		outPose.vecRightHandOffset.Init();
		outPose.angRightHandAngles.Init();
		outPose.nGripMask = 0;
		return true;
	}

	if ( args.ArgC() < 20 )
		return false;

	HL2VRNetPose_t parsed;
	parsed.bVRMode = true;
	parsed.nGripMask = ( args.ArgC() >= 21 ) ? ( atoi( args[20] ) & 0x3 ) : 0;

	if ( !ParseFiniteFloatArg( args, 2, parsed.vecHeadOffset.x ) ||
		 !ParseFiniteFloatArg( args, 3, parsed.vecHeadOffset.y ) ||
		 !ParseFiniteFloatArg( args, 4, parsed.vecHeadOffset.z ) ||
		 !ParseFiniteFloatArg( args, 5, parsed.angHeadAngles.x ) ||
		 !ParseFiniteFloatArg( args, 6, parsed.angHeadAngles.y ) ||
		 !ParseFiniteFloatArg( args, 7, parsed.angHeadAngles.z ) ||
		 !ParseFiniteFloatArg( args, 8, parsed.vecLeftHandOffset.x ) ||
		 !ParseFiniteFloatArg( args, 9, parsed.vecLeftHandOffset.y ) ||
		 !ParseFiniteFloatArg( args, 10, parsed.vecLeftHandOffset.z ) ||
		 !ParseFiniteFloatArg( args, 11, parsed.angLeftHandAngles.x ) ||
		 !ParseFiniteFloatArg( args, 12, parsed.angLeftHandAngles.y ) ||
		 !ParseFiniteFloatArg( args, 13, parsed.angLeftHandAngles.z ) ||
		 !ParseFiniteFloatArg( args, 14, parsed.vecRightHandOffset.x ) ||
		 !ParseFiniteFloatArg( args, 15, parsed.vecRightHandOffset.y ) ||
		 !ParseFiniteFloatArg( args, 16, parsed.vecRightHandOffset.z ) ||
		 !ParseFiniteFloatArg( args, 17, parsed.angRightHandAngles.x ) ||
		 !ParseFiniteFloatArg( args, 18, parsed.angRightHandAngles.y ) ||
		 !ParseFiniteFloatArg( args, 19, parsed.angRightHandAngles.z ) )
	{
		return false;
	}

	HL2VRNet_SanitizePose( parsed );
	outPose = parsed;
	return true;
}

//-----------------------------------------------------------------------------
// Client-side throttled VR pose sender
//-----------------------------------------------------------------------------
#ifdef CLIENT_DLL

static ConVar hl2vr_net_rate( "hl2vr_net_rate", "60", FCVAR_ARCHIVE, "VR multiplayer pose sync send rate in Hz (10-66).", true, 10.0f, true, 66.0f );
static ConVar hl2vr_net_enable( "hl2vr_net_enable", "1", FCVAR_ARCHIVE, "Enable sending local VR head and hand poses to multiplayer server." );

static bool s_bLastSentVRMode = false;
static bool s_bHasSentPose = false;
static float s_flLastSendRealtime = 0.0f;
static HL2VRNetPose_t s_LastSentPose;

static bool HasPoseChangedSignificantly( const HL2VRNetPose_t &a, const HL2VRNetPose_t &b )
{
	const float flPosEpsSqr = 0.06f * 0.06f; // 0.06 inches
	const float flAngEps = 0.2f;             // 0.2 degrees

	if ( ( a.vecHeadOffset - b.vecHeadOffset ).LengthSqr() > flPosEpsSqr ||
		 ( a.vecLeftHandOffset - b.vecLeftHandOffset ).LengthSqr() > flPosEpsSqr ||
		 ( a.vecRightHandOffset - b.vecRightHandOffset ).LengthSqr() > flPosEpsSqr )
	{
		return true;
	}

	if ( fabsf( AngleDiff( a.angHeadAngles.x, b.angHeadAngles.x ) ) > flAngEps ||
		 fabsf( AngleDiff( a.angHeadAngles.y, b.angHeadAngles.y ) ) > flAngEps ||
		 fabsf( AngleDiff( a.angHeadAngles.z, b.angHeadAngles.z ) ) > flAngEps ||
		 fabsf( AngleDiff( a.angLeftHandAngles.x, b.angLeftHandAngles.x ) ) > flAngEps ||
		 fabsf( AngleDiff( a.angLeftHandAngles.y, b.angLeftHandAngles.y ) ) > flAngEps ||
		 fabsf( AngleDiff( a.angLeftHandAngles.z, b.angLeftHandAngles.z ) ) > flAngEps ||
		 fabsf( AngleDiff( a.angRightHandAngles.x, b.angRightHandAngles.x ) ) > flAngEps ||
		 fabsf( AngleDiff( a.angRightHandAngles.y, b.angRightHandAngles.y ) ) > flAngEps ||
		 fabsf( AngleDiff( a.angRightHandAngles.z, b.angRightHandAngles.z ) ) > flAngEps ||
		 a.nGripMask != b.nGripMask )
	{
		return true;
	}

	return false;
}

void HL2VRNet_ResetLocalSender( void )
{
	s_bLastSentVRMode = false;
	s_bHasSentPose = false;
	s_flLastSendRealtime = 0.0f;
}

void HL2VRNet_NotifyDeactivated( void )
{
	if ( !s_bLastSentVRMode )
		return;

	if ( engine && engine->IsConnected() && engine->IsInGame() )
	{
		engine->ServerCmd( HL2VR_NET_POSE_CMD " 0", true );
	}

	s_bLastSentVRMode = false;
	s_bHasSentPose = false;
	s_flLastSendRealtime = gpGlobals ? gpGlobals->realtime : 0.0f;
}

void HL2VRNet_CheckLocalDeactivated( void )
{
	if ( !engine || !engine->IsConnected() || !engine->IsInGame() )
	{
		HL2VRNet_ResetLocalSender();
		return;
	}

	if ( !UseVR() || !hl2vr_net_enable.GetBool() )
	{
		HL2VRNet_NotifyDeactivated();
	}
}

void HL2VRNet_SendLocalPose(
	bool bVRMode,
	const Vector &vecHeadWorldPos,
	const QAngle &angHeadWorld,
	bool bLeftValid,
	const Vector &vecLeftWorldPos,
	const QAngle &angLeftWorld,
	bool bRightValid,
	const Vector &vecRightWorldPos,
	const QAngle &angRightWorld )
{
	if ( !engine || !engine->IsConnected() || !engine->IsInGame() )
	{
		HL2VRNet_ResetLocalSender();
		return;
	}

	if ( !bVRMode || !hl2vr_net_enable.GetBool() )
	{
		HL2VRNet_NotifyDeactivated();
		return;
	}

	C_BasePlayer *pLocalPlayer = C_BasePlayer::GetLocalPlayer();
	if ( !pLocalPlayer )
		return;

	const Vector &vecPlayerOrigin = pLocalPlayer->GetAbsOrigin();

	HL2VRNetPose_t pose;
	pose.bVRMode = true;
	pose.vecHeadOffset = vecHeadWorldPos - vecPlayerOrigin;
	pose.angHeadAngles = angHeadWorld;
	pose.nGripMask = 0;
	{
		const HL2VRInputState_t &inp = g_Hl2CoopVRInput.GetState();
		if ( inp.flLeftGripAnalog >= 0.55f )
			pose.nGripMask |= 1;
		if ( inp.flRightGripAnalog >= 0.55f )
			pose.nGripMask |= 2;
	}

	// Build natural torso-relative fallback hand positions if a motion controller
	// is temporarily offline/sleeping so hands never snap to feet (0,0,0).
	Vector vecHeadFwd, vecHeadRight;
	QAngle angYawOnly( 0.0f, angHeadWorld.y, 0.0f );
	AngleVectors( angYawOnly, &vecHeadFwd, &vecHeadRight, NULL );

	if ( bLeftValid && HL2VRNet_IsFiniteVector( vecLeftWorldPos ) && HL2VRNet_IsFiniteAngles( angLeftWorld ) )
	{
		pose.vecLeftHandOffset = vecLeftWorldPos - vecPlayerOrigin;
		pose.angLeftHandAngles = angLeftWorld;
	}
	else
	{
		pose.vecLeftHandOffset = pose.vecHeadOffset + vecHeadFwd * 10.0f - vecHeadRight * 10.0f - Vector( 0.0f, 0.0f, 16.0f );
		pose.angLeftHandAngles = QAngle( 15.0f, angHeadWorld.y, 0.0f );
	}

	if ( bRightValid && HL2VRNet_IsFiniteVector( vecRightWorldPos ) && HL2VRNet_IsFiniteAngles( angRightWorld ) )
	{
		pose.vecRightHandOffset = vecRightWorldPos - vecPlayerOrigin;
		pose.angRightHandAngles = angRightWorld;
	}
	else
	{
		pose.vecRightHandOffset = pose.vecHeadOffset + vecHeadFwd * 12.0f + vecHeadRight * 10.0f - Vector( 0.0f, 0.0f, 14.0f );
		pose.angRightHandAngles = QAngle( angHeadWorld.x, angHeadWorld.y, 0.0f );
	}

	HL2VRNet_SanitizePose( pose );

	float flNow = gpGlobals->realtime;
	if ( flNow < s_flLastSendRealtime )
	{
		s_flLastSendRealtime = 0.0f;
	}

	float flRate = clamp( hl2vr_net_rate.GetFloat(), 10.0f, 66.0f );
	if ( ( pLocalPlayer->m_Local.m_iHideHUD & HIDEHUD_WEAPONSELECTION ) != 0 || pose.nGripMask != 0 )
	{
		// Keep held-prop & wall-climb hand tracking snappy at 60Hz
		flRate = Max( flRate, 60.0f );
	}

	// Never exceed server's sv_quota_stringcmdspersecond (prevents #GameUI_Disconnect_TooManyCommands)
	static ConVarRef s_cmdQuota( "sv_quota_stringcmdspersecond" );
	if ( s_cmdQuota.IsValid() && s_cmdQuota.GetInt() > 0 )
	{
		float flSafeMax = Max( 10.0f, (float)s_cmdQuota.GetInt() - 10.0f );
		if ( flRate > flSafeMax )
		{
			flRate = flSafeMax;
		}
	}
	float flMinInterval = 1.0f / flRate;
	float flElapsed = flNow - s_flLastSendRealtime;

	if ( s_bHasSentPose && s_bLastSentVRMode )
	{
		if ( flElapsed < flMinInterval )
			return;

		// Skip redundant packets when stationary, with a 1s heartbeat for late joiners / packet loss.
		if ( flElapsed < 1.0f && !HasPoseChangedSignificantly( pose, s_LastSentPose ) )
			return;
	}

	char szCmd[256];
	Q_snprintf(
		szCmd,
		sizeof( szCmd ),
		HL2VR_NET_POSE_CMD " 1 %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %d",
		pose.vecHeadOffset.x, pose.vecHeadOffset.y, pose.vecHeadOffset.z,
		pose.angHeadAngles.x, pose.angHeadAngles.y, pose.angHeadAngles.z,
		pose.vecLeftHandOffset.x, pose.vecLeftHandOffset.y, pose.vecLeftHandOffset.z,
		pose.angLeftHandAngles.x, pose.angLeftHandAngles.y, pose.angLeftHandAngles.z,
		pose.vecRightHandOffset.x, pose.vecRightHandOffset.y, pose.vecRightHandOffset.z,
		pose.angRightHandAngles.x, pose.angRightHandAngles.y, pose.angRightHandAngles.z,
		pose.nGripMask );

	// First activation packet is reliable so the server immediately switches m_bVRMode on;
	// continuous high-rate updates are unreliable so they never overflow the reliable channel.
	bool bReliable = !s_bLastSentVRMode;
	engine->ServerCmd( szCmd, bReliable );

	s_bLastSentVRMode = true;
	s_bHasSentPose = true;
	s_flLastSendRealtime = flNow;
	s_LastSentPose = pose;
}

void HL2VRNet_SendLocalPose( const VMatrix &worldFromMidEye )
{
	if ( !UseVR() )
	{
		HL2VRNet_CheckLocalDeactivated();
		return;
	}

	Vector vecHeadWorldPos = worldFromMidEye.GetTranslation();
	QAngle angHeadWorld;
	MatrixAngles( worldFromMidEye.As3x4(), angHeadWorld );

	bool bLeftValid = false;
	Vector vecLeftWorldPos = vec3_origin;
	QAngle angLeftWorld = vec3_angle;

	bool bRightValid = false;
	Vector vecRightWorldPos = vec3_origin;
	QAngle angRightWorld = vec3_angle;

	if ( g_pSourceVR == &g_Hl2CoopVR )
	{
		VMatrix matWorldLeftHand;
		if ( g_Hl2CoopVR.GetWorldHandTransform( HL2VR_HAND_LEFT, worldFromMidEye, matWorldLeftHand ) )
		{
			bLeftValid = true;
			vecLeftWorldPos = matWorldLeftHand.GetTranslation();
			MatrixAngles( matWorldLeftHand.As3x4(), angLeftWorld );
		}

		VMatrix matWorldRightHand;
		if ( g_Hl2CoopVR.GetWorldHandTransform( HL2VR_HAND_RIGHT, worldFromMidEye, matWorldRightHand ) )
		{
			bRightValid = true;
			vecRightWorldPos = matWorldRightHand.GetTranslation();
			MatrixAngles( matWorldRightHand.As3x4(), angRightWorld );
		}
	}

	HL2VRNet_SendLocalPose(
		true,
		vecHeadWorldPos, angHeadWorld,
		bLeftValid, vecLeftWorldPos, angLeftWorld,
		bRightValid, vecRightWorldPos, angRightWorld );
}

#endif // CLIENT_DLL
