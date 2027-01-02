//========= Half-Life 2 Co-op VR Mod ==========================================//
//
// Purpose: Real 3D 6DoF HEV hands (models/weapons/v_hands.mdl bone-isolated
//          Left & Right hands with 30 articulated fingers), full 360-degree
//          w_*.mdl world-model weapons seated in the right VR hand for
//          iron-sight aiming, and cyan 3D laser pointer for Esc/VGUI menus.
//
//=============================================================================//

#ifndef HL2COOP_VR_HANDS_H
#define HL2COOP_VR_HANDS_H

#ifdef _WIN32
#pragma once
#endif

#include "mathlib/vector.h"
#include "mathlib/vmatrix.h"
#include "convar.h"

class C_BaseCombatWeapon;
class CViewSetup;

// 0 = iron-sight aiming (no gameplay laser; cyan menu pointer still active for Esc/VGUI menus)
extern ConVar hl2vr_laser_sight;

// 0 = hide legacy 2D crosshair and HL2 QuickInfo brackets in VR
extern ConVar hl2vr_2d_crosshair;

// 1 = hide hollow v_*.mdl viewmodels in VR and render full 360-degree w_*.mdl weapons in the right hand
extern ConVar hl2vr_worldmodel_weapons;

// 1 = automatically wrap right HEV hand fingers around each held weapon's handle shape
extern ConVar hl2vr_weapon_hand_pose;

// 1 = use HD 360-degree HL2:VR weapon models (models/weapons/vr_*.mdl) when mounted, else stock w_*.mdl
extern ConVar hl2vr_use_hl2vr_models;

// Returns the live world-space "scope" rear eyepiece transform of the currently rendered crossbow
// (e.g. vr_crossbow.mdl when mounted) so the 3D PiP scope lens can align directly to it.
bool HL2VRHands_GetActiveWeaponScopeAttachment(
	Vector &outPos,
	Vector &outFwd,
	Vector &outRight,
	Vector &outUp );

// Returns the exact live world-space muzzle origin & orientation of the currently rendered
// 3D VR weapon (vr_*.mdl or w_*.mdl) so muzzle flashes, tracers, and beams spawn at the barrel.
bool HL2VRHands_GetActiveWeaponMuzzle( Vector &outPos, QAngle &outAngles );
bool HL2VRHands_GetActiveWeaponMuzzle( matrix3x4_t &outMatrix );

// Returns a live world-space attachment from the currently rendered 3D VR weapon by name
// (maps stock v_physcannon "core"/"fork1m..3t" names to vr_physcannon "muzzle"/"prong_a..c" automatically)
// or by 1-based attachment index (index 1 returns the active muzzle).
bool HL2VRHands_GetActiveWeaponAttachment( const char *pszAttachmentName, Vector &outPos, QAngle &outAngles );
bool HL2VRHands_GetActiveWeaponAttachment( int iAttachment, Vector &outPos, QAngle &outAngles );

// Computes legacy viewmodel origin/angles when hl2vr_worldmodel_weapons is 0.
void ComputeWeaponViewModelTransform(
	C_BaseCombatWeapon *pWeapon,
	const VMatrix &worldFromRightHand,
	Vector &outOrigin,
	QAngle &outAngles );

// Computes the muzzle-aligned world-space aim ray and aiming angles from the right VR controller
// (uses live w_*.mdl muzzle attachment when available so shots match iron sights).
void ComputeWeaponAimRay(
	const VMatrix &worldFromRightHand,
	Vector &outStart,
	Vector &outDir,
	QAngle &outAngles,
	C_BaseCombatWeapon *pWeapon = NULL );

// Renders real 3D separate Left & Right HEV hands (models/weapons/v_hands.mdl),
// full 360-degree active w_*.mdl weapon in the right hand, and the cyan 3D menu laser pointer
// (or optional gameplay laser when hl2vr_laser_sight > 0).
void RenderVRHandsAndLaser(
	const CViewSetup &view,
	const VMatrix &worldFromMidEye,
	bool bMenuPointerActive,
	const Vector &menuHitPos );

// Resets cached model/studiohdr/attachment pointers across level transitions.
void HL2VRHands_OnLevelTransition();

#endif // HL2COOP_VR_HANDS_H
