//========= Half-Life 2 Co-op VR Mod ==========================================//
//
// Purpose: Cross-platform OpenVR implementation of ISourceVirtualReality
//          with 6DoF HMD and motion controller tracking.
//
//=============================================================================//

#ifndef HL2COOP_VR_H
#define HL2COOP_VR_H

#ifdef _WIN32
#pragma once
#endif

#include "sourcevr/isourcevirtualreality.h"
#include "mathlib/vector.h"
#include "mathlib/vmatrix.h"
#include "materialsystem/itexture.h"
#include "materialsystem/MaterialSystemUtil.h"

struct VR_IVRSystem_FnTable;
struct VR_IVRCompositor_FnTable;
struct VR_IVROverlay_FnTable;
class CUserCmd;

enum HL2VRHand_t
{
	HL2VR_HAND_LEFT = 0,
	HL2VR_HAND_RIGHT = 1,
	HL2VR_HAND_COUNT = 2
};

struct HL2VRHandState_t
{
	bool		bValid;
	Vector		vecOrigin;		// Local to playspace (Source inches, Z-up)
	QAngle		angAngles;		// Local to playspace (Source Euler)
	VMatrix		matPose;
	float		flTrigger;		// 0..1
	float		flThumbstickX;	// -1..1
	float		flThumbstickY;	// -1..1
	uint64		ulButtonsPressed;
};

class CHl2CoopVR : public ISourceVirtualReality
{
public:
	CHl2CoopVR();
	virtual ~CHl2CoopVR();

	// IAppSystem
	virtual bool Connect( CreateInterfaceFn factory ) OVERRIDE;
	virtual void Disconnect() OVERRIDE;
	virtual void *QueryInterface( const char *pInterfaceName ) OVERRIDE;
	virtual InitReturnVal_t Init() OVERRIDE;
	virtual void Shutdown() OVERRIDE;

	// ISourceVirtualReality
	virtual bool ShouldRunInVR() OVERRIDE;
	virtual bool IsHmdConnected() OVERRIDE;
	virtual void GetViewportBounds( VREye eEye, int *pnX, int *pnY, int *pnWidth, int *pnHeight ) OVERRIDE;
	virtual bool DoDistortionProcessing( VREye eEye ) OVERRIDE;
	virtual bool CompositeHud( VREye eEye, float ndcHudBounds[4], bool bDoUndistort, bool bBlackout, bool bTranslucent ) OVERRIDE;

	virtual VMatrix GetMideyePose() OVERRIDE;
	virtual bool SampleTrackingState( float PlayerGameFov, float fPredictionSeconds ) OVERRIDE;

	virtual bool GetDisplayBounds( VRRect_t *pRect ) OVERRIDE;
	virtual bool GetEyeProjectionMatrix( VMatrix *pResult, VREye eEye, float zNear, float zFar, float fovScale ) OVERRIDE;
	virtual VMatrix GetMidEyeFromEye( VREye eEye ) OVERRIDE;
	virtual int GetVRModeAdapter() OVERRIDE;
	virtual bool WillDriftInYaw() OVERRIDE;

	virtual void CreateRenderTargets( IMaterialSystem *pMaterialSystem ) OVERRIDE;
	virtual void ShutdownRenderTargets() OVERRIDE;
	virtual ITexture *GetRenderTarget( VREye eEye, EWhichRenderTarget eWhich ) OVERRIDE;
	virtual void GetRenderTargetFrameBufferDimensions( int &nWidth, int &nHeight ) OVERRIDE;

	virtual bool Activate() OVERRIDE;
	virtual void Deactivate() OVERRIDE;
	virtual bool ShouldForceVRMode() OVERRIDE;
	virtual void SetShouldForceVRMode() OVERRIDE;

	// HL2 Co-op VR extensions (6DoF hands & controller input)
	const HL2VRHandState_t &GetHandState( HL2VRHand_t hand ) const { return m_Hands[hand]; }
	bool IsSteamVRDrawingControllers() const;
	bool GetGripTransform( HL2VRHand_t hand, VMatrix &rawFromGrip ) const;
	bool GetWorldHandTransform( HL2VRHand_t hand, const VMatrix &worldFromMidEye, VMatrix &outWorldFromHand, bool alignPalm = true ) const;
	void SetLastWorldHandAim( const Vector &origin, const QAngle &angles, bool bValid );
	bool GetLastWorldHandAim( Vector &outOrigin, QAngle &outAngles ) const;
	void ApplyControllerInput( float frametime, CUserCmd *cmd );
	void CalibrateHeight();
	float GetEyeHeightSubtractInches() const;
	bool HasRawHmdHeight() const { return m_bHasRawHmdHeight; }
	float GetRawHmdHeightInches() const { return m_flRawHmdHeightInches; }
	void PrintStatus() const;

	// Render-stage pixel probe (hl2vr_debug 1): logs eye RT samples + view state every ~120 frames.
	void DebugProbe( const char *pszStage, int nEyeIdx, const Vector &origin, const QAngle &angles, float flFov );

	// Invalidate cached OpenGL FBO/texture handles and per-frame WaitGetPoses/Submit
	// pairing (must be called on level transitions and RT/device resets).
	void InvalidateGLCache();
	void OnLevelTransition();
	void BeginLevelTransition();
	void NotifyLevelLoaded();
	void FinishLevelTransition();

private:
	bool LoadOpenVRRuntime();
	void UnloadOpenVRRuntime();
	bool InitOpenVRSession();
	void ShutdownOpenVRSession();
	void InitLoadingOverlay();
	void ShutdownLoadingOverlay();
	void ShowLoadingOverlay();
	void HideLoadingOverlay();
	void UpdateControllerHand( HL2VRHand_t hand, uint32 deviceIndex, const void *pTrackedPoses );

	void *m_pOpenVRLib;
	VR_IVRSystem_FnTable *m_pVRSystem;
	VR_IVRCompositor_FnTable *m_pVRCompositor;
	VR_IVROverlay_FnTable *m_pVROverlay;
	uint64 m_ulLoadingOverlay;
	bool m_bLoadingOverlayVisible;
	bool m_bInLevelTransition;
	bool m_bLevelReadyForFadeIn;
	int m_nPostLoadStableFrames;
	float m_aLastRawHmdMat[3][4];
	bool m_bHasLastRawHmdMat;

	bool m_bInitialized;
	bool m_bSessionOpen;
	bool m_bActive;
	bool m_bForceVR;

	uint32 m_nRenderWidth;
	uint32 m_nRenderHeight;

	VMatrix m_matMideyePose;
	float m_flRawHmdHeightInches;
	bool m_bHasRawHmdHeight;
	HL2VRHandState_t m_Hands[HL2VR_HAND_COUNT];
	uint32 m_gripDevice[HL2VR_HAND_COUNT];
	bool m_hasGrip[HL2VR_HAND_COUNT];
	bool m_questPad[HL2VR_HAND_COUNT];
	VMatrix m_rawFromGrip[HL2VR_HAND_COUNT];
	void ResolveGrip( HL2VRHand_t hand, uint32 deviceIndex );

	bool m_bLastWorldHandAimValid;
	Vector m_vecLastWorldHandOrigin;
	QAngle m_angLastWorldHandAngles;

	// Submit & OpenVR frame state
	int m_nLastGLFbo[2];
	int m_nLastGLTex[2];
	int m_nLastSubmitErr[2];
	int m_nLastWgpErr;
	bool m_bLoggedFirstSubmit;

	// Cached GL handles (invalidated on RT recreate/shutdown/activate/deactivate/level change)
	int m_nCachedGLFbo[2];
	int m_nCachedGLTex[2];
	int m_nCachedGLTexFmt[2];
	ITexture *m_pCachedEyeRT[2];

	// Strict WaitGetPoses <-> Submit(L/R) pairing per frame
	bool m_bNativeSystemTable;
	bool m_bPosesValidForFrame;
	bool m_bEyeSubmitted[2];
	int m_nConsecutiveInvalidTex[2];

	CTextureReference m_EyeColorRT[2];
	CTextureReference m_HudRT;		// _rt_gui: in-world HUD/menu render target used by vgui/inworldui*.vmt
	int m_nProbeCounter[2];
	bool m_bProbeActive[2];
	IMaterialSystem *m_pMatSystem;
};

extern CHl2CoopVR g_Hl2CoopVR;

#endif // HL2COOP_VR_H
