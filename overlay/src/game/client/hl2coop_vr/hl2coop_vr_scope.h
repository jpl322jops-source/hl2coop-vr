//========= Half-Life 2 Co-op VR Mod ==========================================//
//
// Purpose: 3D Picture-in-Picture (PiP) optical scope lens for the Crossbow
//          in VR mode, replacing nauseating camera FOV zoom while preserving
//          desktop PC zoom unchanged.
//
//=============================================================================//

#ifndef HL2COOP_VR_SCOPE_H
#define HL2COOP_VR_SCOPE_H

#ifdef _WIN32
#pragma once
#endif

#include "mathlib/vector.h"
#include "mathlib/vmatrix.h"
#include "convar.h"

class IMaterialSystem;
class ITexture;
class CViewRender;
class CViewSetup;
class C_BaseCombatWeapon;
class C_BaseAnimating;

extern ConVar hl2vr_scope_enabled;
extern ConVar hl2vr_scope_fov;
extern ConVar hl2vr_scope_fov_high;
extern ConVar hl2vr_scope_radius;
extern ConVar hl2vr_scope_offset_x;
extern ConVar hl2vr_scope_offset_y;
extern ConVar hl2vr_scope_offset_z;

// Render target lifecycle (call from CHl2CoopVR::CreateRenderTargets / ShutdownRenderTargets).
void HL2VRScope_CreateRenderTarget( IMaterialSystem *pMaterialSystem );
void HL2VRScope_ShutdownRenderTarget( void );
ITexture *HL2VRScope_GetRenderTarget( void );

// True while HL2VRScope_RenderView is executing (used by SetupMain3DView and DrawViewModels).
bool HL2VRScope_IsRendering( void );

// Renders the magnified mono scene into _rt_hl2vr_scope once per frame before the VR stereo eye loop.
// Early-outs safely when not in VR, menu is open, or local player is not holding weapon_crossbow.
void HL2VRScope_RenderView( CViewRender *pViewRender, const CViewSetup &baseView );

// Optional live pose hooks: if the weapon renderer passes the active crossbow's 'scope' attachment
// matrix (or studio entity), the 3D PiP lens snaps directly to vr_crossbow.mdl's eyepiece.
// Automatically falls back to grip-relative vr_crossbow.mdl / w_crossbow.mdl offsets when unset.
void HL2VRScope_SetLiveScopeAttachment( const matrix3x4_t &worldFromScopeAtt, bool bIsVRCrossbow );
void HL2VRScope_UpdateFromCrossbowModel( C_BaseAnimating *pCrossbowModel, bool bIsVRCrossbow );

// Renders the 3D circular PiP optical lens, gunmetal bezel ring, and illuminated reticle
// directly onto the Crossbow's rear eyepiece (full depth range 0..1).
void HL2VRScope_DrawLens( const VMatrix &worldFromRightHand, C_BaseCombatWeapon *pWeapon );

// 1-line convenience wrapper for CViewRender::DrawViewModels (queries local player & right hand).
void HL2VRScope_DrawLensForLocalPlayer( const VMatrix &worldFromMidEye );

// Defined in weapon_crossbow.cpp (CLIENT_DLL): returns true when crossbow m_bInZoom is active.
bool HL2VR_IsCrossbowZoomed( C_BaseCombatWeapon *pWeapon );

#endif // HL2COOP_VR_SCOPE_H
