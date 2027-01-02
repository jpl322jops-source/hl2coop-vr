//========= Half-Life 2 Co-op VR Mod ==========================================//
//
// Purpose: Multiplayer VR head and 6DoF L/R hand pose synchronization
//          shared protocol, validation, and client throttled sender.
//
//=============================================================================//

#ifndef HL2COOP_VR_NET_H
#define HL2COOP_VR_NET_H

#ifdef _WIN32
#pragma once
#endif

#include "mathlib/vector.h"
#include "mathlib/vmatrix.h"

class CCommand;

// Lightweight client->server pose sync command name.
// Syntax:
//   hl2vr_pose 0
//   hl2vr_pose 1 <hx> <hy> <hz> <hp> <hyaw> <hr> <lx> <ly> <lz> <lp> <lyaw> <lr> <rx> <ry> <rz> <rp> <ryaw> <rr>
// Positions are player-origin-relative offsets (Source inches) for smooth
// network interpolation; angles are world-space Source QAngles (degrees).
#define HL2VR_NET_POSE_CMD				"hl2vr_pose"

// Clamping & rate-limit bounds (shared between client and server).
#define HL2VR_NET_MAX_XY_OFFSET			96.0f
#define HL2VR_NET_MIN_HEAD_Z_OFFSET		-16.0f
#define HL2VR_NET_MAX_HEAD_Z_OFFSET		96.0f
#define HL2VR_NET_MIN_HAND_Z_OFFSET		-32.0f
#define HL2VR_NET_MAX_HAND_Z_OFFSET		112.0f
#define HL2VR_NET_SERVER_MIN_INTERVAL	( 1.0f / 70.0f )

struct HL2VRNetPose_t
{
	bool	bVRMode;
	Vector	vecHeadOffset;
	QAngle	angHeadAngles;
	Vector	vecLeftHandOffset;
	QAngle	angLeftHandAngles;
	Vector	vecRightHandOffset;
	QAngle	angRightHandAngles;
	int		nGripMask; // bit 0 = left grip held, bit 1 = right grip held (for VR wall climbing)
};

// Shared validation & command parsing helpers.
bool HL2VRNet_IsFiniteVector( const Vector &v );
bool HL2VRNet_IsFiniteAngles( const QAngle &a );
void HL2VRNet_SanitizePose( HL2VRNetPose_t &pose );
bool HL2VRNet_ParsePoseCommand( const CCommand &args, HL2VRNetPose_t &outPose );

#ifdef CLIENT_DLL
// 1-line convenience sender for CClientVirtualReality::OverrideView:
// queries UseVR() + g_Hl2CoopVR 6DoF hand transforms and sends throttled pose updates.
void HL2VRNet_SendLocalPose( const VMatrix &worldFromMidEye );

// Explicit world-space pose sender (converts to player-origin-relative offsets,
// throttles at hl2vr_net_rate Hz, skips unchanged poses, sends vr=0 once on exit).
void HL2VRNet_SendLocalPose(
	bool bVRMode,
	const Vector &vecHeadWorldPos,
	const QAngle &angHeadWorld,
	bool bLeftValid,
	const Vector &vecLeftWorldPos,
	const QAngle &angLeftWorld,
	bool bRightValid,
	const Vector &vecRightWorldPos,
	const QAngle &angRightWorld );

// Sends hl2vr_pose 0 reliably once if VR mode was previously sent as active.
void HL2VRNet_NotifyDeactivated( void );

// Polled from local player think so deactivating VR still notifies the server
// even when OverrideView is no longer invoked.
void HL2VRNet_CheckLocalDeactivated( void );

// Resets local sender cache (called automatically when disconnected / not in-game).
void HL2VRNet_ResetLocalSender( void );
#endif // CLIENT_DLL

#endif // HL2COOP_VR_NET_H
