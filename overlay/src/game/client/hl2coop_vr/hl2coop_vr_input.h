//========= Half-Life 2 Co-op VR Mod ==========================================//
//
// Purpose: SteamVR Input (IVRInput) action system with per-action legacy
//          controller fallback, 5-finger capacitive/analog curl, and
//          3D VR laser pointer for VGUI / Esc menus.
//
//=============================================================================//

#ifndef HL2COOP_VR_INPUT_H
#define HL2COOP_VR_INPUT_H

#ifdef _WIN32
#pragma once
#endif

#include <stdint.h>
#include "tier0/basetypes.h"
#include "mathlib/vector.h"
#include "mathlib/vmatrix.h"
#include "hl2coop_vr/hl2coop_vr.h"

struct VR_IVRInput_FnTable;
class CUserCmd;

struct HL2VRFingerCurl_t
{
	float flThumb;		// 0=up/open, 0.6=touching button/stick, 1.0=pressed
	float flIndex;		// 0=pointing/off trigger, 0.35=resting on trigger, 0.35..1.0=pulling trigger
	float flMiddle;		// 0..1 from analog grip
	float flRing;		// 0..1 from analog grip (slightly cascaded)
	float flPinky;		// 0..1 from analog grip (slightly cascaded)
};

struct HL2VRInputState_t
{
	bool		bUsingIVRInput;		// True when SteamVR IVRInput returned active action data

	// Analog axes (post-preset)
	float		flMoveX;			// -1..1 (left/right strafe)
	float		flMoveY;			// -1..1 (back/forward)
	float		flTurnX;			// -1..1 (left/right turn)
	float		flTurnY;			// -1..1 (down/up right stick)
	float		flFireAnalog;		// 0..1 active fire trigger
	float		flAltFireAnalog;	// 0..1 active alt-fire trigger

	// Raw physical capacitive touch & analog grip (pre-preset, for hand finger animation)
	float		flLeftGripAnalog;	// 0..1
	float		flRightGripAnalog;	// 0..1
	bool		bLeftThumbTouch;
	bool		bRightThumbTouch;
	bool		bLeftIndexTouch;
	bool		bRightIndexTouch;

	// Digital held states (post-preset)
	bool		bFire;
	bool		bAltFire;
	bool		bJump;
	bool		bReload;
	bool		bUse;
	bool		bSprint;
	bool		bDuck;
	bool		bFlashlight;
	bool		bWeaponNext;
	bool		bWeaponPrev;
	bool		bMenu;

	// Rising / falling edges (updated in Update())
	bool		bFireJustPressed;
	bool		bFireJustReleased;
	bool		bAltFireJustPressed;
	bool		bAltFireJustReleased;
	bool		bJumpJustPressed;
	bool		bReloadJustPressed;
	bool		bUseJustPressed;
	bool		bSprintJustPressed;
	bool		bDuckJustPressed;
	bool		bFlashlightJustPressed;
	bool		bWeaponNextJustPressed;
	bool		bWeaponPrevJustPressed;
	bool		bMenuJustPressed;

	// Optional IVRInput pose actions (Source playspace coordinates, Z-up, inches)
	bool		bLeftPoseValid;
	bool		bRightPoseValid;
	VMatrix		matLeftPose;
	VMatrix		matRightPose;
};

class CHl2CoopVRInput
{
public:
	CHl2CoopVRInput();
	~CHl2CoopVRInput();

	// Initialize SteamVR IVRInput interface and load <moddir>/vr_actions/actions.json.
	// pGetGenericInterfaceFn: pointer to OpenVR VR_GetGenericInterface C API symbol.
	// pszModDir: mod directory path (if NULL/empty, falls back to engine->GetGameDirectory()).
	bool Init( void *pGetGenericInterfaceFn, const char *pszModDir );
	void Shutdown();

	// Poll SteamVR Input actions (with per-action fallback to legacy HL2VRHandState_t
	// if IVRInput is unavailable or an action is unbound).
	// If pLegacyLeft / pLegacyRight are NULL, reads them from g_Hl2CoopVR.GetHandState().
	void Update( float frametime, const HL2VRHandState_t *pLegacyLeft = NULL, const HL2VRHandState_t *pLegacyRight = NULL );

	// Apply locomotion, turning, buttons, and edge-triggered commands to CUserCmd.
	// When bGameUIVisible is true, world movement/firing are suppressed and Menu closes UI.
	void ApplyToUserCmd( float frametime, CUserCmd *cmd, bool bGameUIVisible );

	// Ray-cast right VR hand against the 3D HUD/menu quad and drive VGUI cursor & clicks.
	// Returns true when bGameUIVisible is active and the ray hits the quad (writing *pOutHitPos).
	bool UpdateVRMenuPointer(
		const Vector &handOrigin,
		const Vector &handForward,
		const Vector &hudUL,
		const Vector &hudUR,
		const Vector &hudLL,
		const Vector &hudLR,
		bool bGameUIVisible,
		Vector *pOutHitPos );

	bool IsInitialized() const { return m_bInitialized; }
	bool IsUsingIVRInput() const { return m_State.bUsingIVRInput; }
	const HL2VRInputState_t &GetState() const { return m_State; }

	// Smoothly interpolated per-finger curl (0..1) from capacitive touch + analog trigger/grip.
	const HL2VRFingerCurl_t &GetFingerCurl( HL2VRHand_t hand ) const;

	// Cached menu pointer hit result from the most recent UpdateVRMenuPointer() call
	// (convenient for laser sight rendering).
	bool IsMenuPointerActive() const { return m_bMenuPointerHit; }
	const Vector &GetLastMenuHitPos() const { return m_vecMenuPointerHitPos; }

	void PrintStatus() const;

private:
	bool ResolveManifestPath( const char *pszModDir, char *pOutPath, size_t nOutSize ) const;
	void UpdateFingerCurls(
		float frametime,
		const HL2VRHandState_t *pLeft,
		const HL2VRHandState_t *pRight,
		float rawLeftTrig, bool rawLeftTrigDigital,
		float rawRightTrig, bool rawRightTrigDigital,
		float rawLeftGrip, bool rawLeftGripDigital,
		float rawRightGrip, bool rawRightGripDigital,
		bool rawLeftThumbPressed, bool rawRightThumbPressed,
		float rawLeftStickX, float rawLeftStickY,
		float rawRightStickX, float rawRightStickY );
	void ApplyBindingPreset();
	void ComputeEdges( const HL2VRInputState_t &prevState );
	void HandleMenuToggle( bool bGameUIVisible );
	void ReleaseMenuMouseIfHeld();

	VR_IVRInput_FnTable *m_pVRInput;
	bool m_bInitialized;
	bool m_bManifestLoaded;
	bool m_bLoggedFirstActiveInput;
	bool m_bEnforcedFastSwitch;
	uint32 m_nLastActiveMask;
	int m_nLastUpdateErr;
	char m_szInterfaceVersion[64];
	char m_szManifestPath[512];

	// Cached OpenVR action set & action handles (uint64_t matches VRActionHandle_t)
	uint64_t m_hActionSetMain;
	uint64_t m_hMove;
	uint64_t m_hTurn;
	uint64_t m_hFire;
	uint64_t m_hFireAnalog;
	uint64_t m_hAltFire;
	uint64_t m_hAltFireAnalog;
	uint64_t m_hJump;
	uint64_t m_hReload;
	uint64_t m_hUse;
	uint64_t m_hSprint;
	uint64_t m_hDuck;
	uint64_t m_hFlashlight;
	uint64_t m_hWeaponNext;
	uint64_t m_hWeaponPrev;
	uint64_t m_hMenu;
	uint64_t m_hLeftThumbTouch;
	uint64_t m_hRightThumbTouch;
	uint64_t m_hLeftIndexTouch;
	uint64_t m_hRightIndexTouch;
	uint64_t m_hLeftGripAnalog;
	uint64_t m_hRightGripAnalog;
	uint64_t m_hLeftHandPose;
	uint64_t m_hRightHandPose;

	HL2VRInputState_t m_State;
	HL2VRFingerCurl_t m_FingerCurl[HL2VR_HAND_COUNT];

	// Hysteresis & latched edge states (prevents missed/duplicate edges across frame vs tick rates)
	bool m_bAnalogFireLatched;
	bool m_bAnalogAltFireLatched;
	bool m_bSnapTurnLatched;
	bool m_bStickWeaponSwitchLatched;
	bool m_bSprintToggled;
	bool m_bDuckToggled;
	bool m_bPendingWeaponNext;
	bool m_bPendingWeaponPrev;
	bool m_bPendingFlashlight;
	bool m_bPendingMenuToggle;
	bool m_bMenuClickPhysicalRight;

	// VGUI laser pointer state
	bool m_bMenuPointerHit;
	Vector m_vecMenuPointerHitPos;
	int m_nLastCursorX;
	int m_nLastCursorY;
	bool m_bMenuMouseLeftDown;
	float m_flMenuScrollAccum;
};

extern CHl2CoopVRInput g_Hl2CoopVRInput;

#endif // HL2COOP_VR_INPUT_H
