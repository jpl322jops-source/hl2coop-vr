//========= Half-Life 2 Co-op VR Mod ==========================================//
//
// Purpose: 3D Picture-in-Picture (PiP) optical scope lens for the Crossbow
//          in VR mode, replacing nauseating camera FOV zoom while preserving
//          desktop PC zoom unchanged.
//
//=============================================================================//

#include "cbase.h"
#include "hl2coop_vr/hl2coop_vr_scope.h"
#include "hl2coop_vr/hl2coop_vr.h"
#include "hl2coop_vr/hl2coop_vr_hands.h"
#include "client_virtualreality.h"
#include "c_baseplayer.h"
#include "c_basecombatweapon.h"
#include "c_baseanimating.h"
#include "view_shared.h"
#include "viewrender.h"
#include "iviewrender.h"
#include "ienginevgui.h"
#include "filesystem.h"
#include "KeyValues.h"
#include "igamesystem.h"
#include "materialsystem/imaterialsystem.h"
#include "materialsystem/imaterial.h"
#include "materialsystem/imesh.h"
#include "materialsystem/itexture.h"
#include "materialsystem/MaterialSystemUtil.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

ConVar hl2vr_scope_enabled( "hl2vr_scope_enabled", "1", FCVAR_ARCHIVE, "Enable 3D Picture-in-Picture optical scope lens on the Crossbow in VR." );
ConVar hl2vr_scope_fov( "hl2vr_scope_fov", "20.0", FCVAR_ARCHIVE, "Crossbow VR PiP scope default FOV in degrees (~3.5x magnification).", true, 6.0f, true, 60.0f );
ConVar hl2vr_scope_fov_high( "hl2vr_scope_fov_high", "10.0", FCVAR_ARCHIVE, "Crossbow VR PiP scope high-zoom FOV in degrees (~6x magnification, toggled with alt-fire).", true, 4.0f, true, 45.0f );
ConVar hl2vr_scope_radius( "hl2vr_scope_radius", "1.0", FCVAR_ARCHIVE, "Crossbow VR PiP scope lens radius scale multiplier (1.0 = exact model eyepiece fit).", true, 0.5f, true, 2.0f );
ConVar hl2vr_scope_offset_x( "hl2vr_scope_offset_x", "0.0", FCVAR_ARCHIVE, "Fine-tune Crossbow VR PiP scope lens forward/back offset (inches)." );
ConVar hl2vr_scope_offset_y( "hl2vr_scope_offset_y", "0.0", FCVAR_ARCHIVE, "Fine-tune Crossbow VR PiP scope lens left/right offset (inches)." );
ConVar hl2vr_scope_offset_z( "hl2vr_scope_offset_z", "0.0", FCVAR_ARCHIVE, "Fine-tune Crossbow VR PiP scope lens up/down offset (inches)." );

static const int HL2VR_SCOPE_RT_SIZE = 512;
static const int HL2VR_SCOPE_SEGMENTS = 24;

// Verified rear ocular lens geometry (bone[0].poseToBone -> inv(att['grip'])):
// - vr_crossbow.mdl (AppID 658920):
//     vr_crossbow_rtscope = grip (-4.074, -0.065, +6.201), radius = 1.903"
//     vr_crossbow_lens    = grip (-4.383, -0.065, +6.201), radius = 1.903"
//     rear metal bell lip = grip (-4.527, -0.065, +6.201), innerR = 1.893", outerR = 2.287"
//     -> glass placed at -4.42" with radius 1.92" + opaque bezel 1.84"..2.26" + inner sleeve
//        completely covers the 1.903" white/reflective stock lens with zero gaps!
// - w_crossbow.mdl (hl2_misc_dir.vpk fallback, QAngle(0,-90,0) + (3.5, 1.6, 2.0)):
//     rear eyepiece center in controller space = (-0.05, +1.50, +6.15), radius = 1.08".
static const Vector kVRCrossbowScopeAttToEyepiece( -27.77f, -0.065f, 3.722f );
static const Vector kVRCrossbowGripToEyepiece( -3.17f, 1.485f, 6.101f );
static const float  kVRCrossbowBaseRadius = 1.92f;
static const Vector kWCrossbowGripToEyepiece( -0.05f, 1.50f, 6.15f );
static const float  kWCrossbowBaseRadius = 1.08f;

static CTextureReference s_ScopeRT;
static IMaterial *s_pScopeLensMat = NULL;
static IMaterial *s_pScopeBezelMat = NULL;
static IMaterial *s_pScopeOverlayMat = NULL;

static bool s_bRenderingScope = false;
static bool s_bScopeValidThisFrame = false;
static int  s_nScopeRenderedFrame = -1;

// Optional live 'scope' attachment pose fed by weapon renderer (valid for current frame)
static bool s_bLiveScopeAttValid = false;
static bool s_bLiveScopeIsVRCrossbow = false;
static int  s_nLiveScopeAttFrame = -1;
static matrix3x4_t s_matLiveScopeAtt;

// Cached check for optional HL2:VR vr_crossbow.mdl presence
static int s_nHasVRCrossbowMdl = -1;

//-----------------------------------------------------------------------------
// Material & RenderTarget lifecycle
//-----------------------------------------------------------------------------

static void ReleaseScopeMaterials( void )
{
	if ( s_pScopeLensMat )
	{
		s_pScopeLensMat->DecrementReferenceCount();
		s_pScopeLensMat = NULL;
	}
	if ( s_pScopeBezelMat )
	{
		s_pScopeBezelMat->DecrementReferenceCount();
		s_pScopeBezelMat = NULL;
	}
	if ( s_pScopeOverlayMat )
	{
		s_pScopeOverlayMat->DecrementReferenceCount();
		s_pScopeOverlayMat = NULL;
	}
}

static bool EnsureScopeMaterials( void )
{
	if ( !materials )
		return false;

	if ( !s_pScopeLensMat )
	{
		KeyValues *pKV = new KeyValues( "UnlitGeneric" );
		pKV->SetString( "$basetexture", "_rt_hl2vr_scope" );
		pKV->SetInt( "$vertexcolor", 1 );
		pKV->SetInt( "$nocull", 1 );
		pKV->SetInt( "$ignorez", 0 );
		pKV->SetInt( "$translucent", 0 );
		s_pScopeLensMat = materials->CreateMaterial( "__hl2vr_scope_lens", pKV );
		if ( s_pScopeLensMat )
		{
			s_pScopeLensMat->IncrementReferenceCount();
		}
	}

	if ( !s_pScopeBezelMat )
	{
		KeyValues *pKV = new KeyValues( "UnlitGeneric" );
		pKV->SetString( "$basetexture", "vgui/white" );
		pKV->SetInt( "$vertexcolor", 1 );
		pKV->SetInt( "$translucent", 0 );
		pKV->SetInt( "$nocull", 1 );
		pKV->SetInt( "$ignorez", 0 );
		s_pScopeBezelMat = materials->CreateMaterial( "__hl2vr_scope_bezel", pKV );
		if ( s_pScopeBezelMat )
		{
			s_pScopeBezelMat->IncrementReferenceCount();
		}
	}

	if ( !s_pScopeOverlayMat )
	{
		KeyValues *pKV = new KeyValues( "UnlitGeneric" );
		pKV->SetString( "$basetexture", "vgui/white" );
		pKV->SetInt( "$vertexcolor", 1 );
		pKV->SetInt( "$vertexalpha", 1 );
		pKV->SetInt( "$translucent", 1 );
		pKV->SetInt( "$nocull", 1 );
		pKV->SetInt( "$ignorez", 0 );
		s_pScopeOverlayMat = materials->CreateMaterial( "__hl2vr_scope_overlay", pKV );
		if ( s_pScopeOverlayMat )
		{
			s_pScopeOverlayMat->IncrementReferenceCount();
		}
	}

	return ( s_pScopeLensMat && !s_pScopeLensMat->IsErrorMaterial() &&
			 s_pScopeBezelMat && !s_pScopeBezelMat->IsErrorMaterial() &&
			 s_pScopeOverlayMat && !s_pScopeOverlayMat->IsErrorMaterial() );
}

class CHl2CoopVRScopeSystem : public CAutoGameSystem
{
public:
	CHl2CoopVRScopeSystem() : CAutoGameSystem( "CHl2CoopVRScopeSystem" ) {}

	virtual void LevelInitPreEntity( void ) OVERRIDE
	{
		s_bScopeValidThisFrame = false;
		s_nScopeRenderedFrame = -1;
		s_bLiveScopeAttValid = false;
		s_nLiveScopeAttFrame = -1;
	}

	virtual void Shutdown( void ) OVERRIDE
	{
		HL2VRScope_ShutdownRenderTarget();
	}
};

static CHl2CoopVRScopeSystem s_Hl2CoopVRScopeSystem;

void HL2VRScope_CreateRenderTarget( IMaterialSystem *pMaterialSystem )
{
	if ( !pMaterialSystem || s_ScopeRT.IsValid() )
		return;

	s_ScopeRT.Init( pMaterialSystem->CreateNamedRenderTargetTextureEx2(
		"_rt_hl2vr_scope",
		HL2VR_SCOPE_RT_SIZE,
		HL2VR_SCOPE_RT_SIZE,
		RT_SIZE_LITERAL,
		IMAGE_FORMAT_RGBA8888,
		MATERIAL_RT_DEPTH_SEPARATE,
		TEXTUREFLAGS_RENDERTARGET | TEXTUREFLAGS_CLAMPS | TEXTUREFLAGS_CLAMPT | TEXTUREFLAGS_NOMIP,
		0 ) );
}

void HL2VRScope_ShutdownRenderTarget( void )
{
	ReleaseScopeMaterials();
	s_ScopeRT.Shutdown();
	s_bRenderingScope = false;
	s_bScopeValidThisFrame = false;
	s_nScopeRenderedFrame = -1;
	s_bLiveScopeAttValid = false;
	s_nLiveScopeAttFrame = -1;
}

ITexture *HL2VRScope_GetRenderTarget( void )
{
	return ( s_ScopeRT.IsValid() && !s_ScopeRT->IsError() ) ? (ITexture *)s_ScopeRT : NULL;
}

bool HL2VRScope_IsRendering( void )
{
	return s_bRenderingScope;
}

//-----------------------------------------------------------------------------
// Weapon / model helpers
//-----------------------------------------------------------------------------

static bool IsCrossbowWeapon( C_BaseCombatWeapon *pWeapon )
{
	if ( !pWeapon )
		return false;

	const char *pszClass = pWeapon->GetClassname();
	if ( pszClass && Q_stricmp( pszClass, "weapon_crossbow" ) == 0 )
		return true;

	const char *pszName = pWeapon->GetName();
	if ( pszName && Q_stricmp( pszName, "weapon_crossbow" ) == 0 )
		return true;

	return false;
}

static bool IsUsingHL2VRCrossbowModel( void )
{
	if ( !hl2vr_use_hl2vr_models.GetBool() )
		return false;

	if ( s_nHasVRCrossbowMdl < 0 )
	{
		s_nHasVRCrossbowMdl = ( filesystem && filesystem->FileExists( "models/weapons/vr_crossbow.mdl", "GAME" ) ) ? 1 : 0;
	}
	return ( s_nHasVRCrossbowMdl != 0 );
}

void HL2VRScope_SetLiveScopeAttachment( const matrix3x4_t &worldFromScopeAtt, bool bIsVRCrossbow )
{
	s_matLiveScopeAtt = worldFromScopeAtt;
	s_bLiveScopeIsVRCrossbow = bIsVRCrossbow;
	s_bLiveScopeAttValid = true;
	s_nLiveScopeAttFrame = gpGlobals ? gpGlobals->framecount : 0;
}

void HL2VRScope_UpdateFromCrossbowModel( C_BaseAnimating *pCrossbowModel, bool bIsVRCrossbow )
{
	if ( !pCrossbowModel )
		return;

	int iScopeAtt = pCrossbowModel->LookupAttachment( "scope" );
	if ( iScopeAtt <= 0 )
		return;

	matrix3x4_t matAtt;
	if ( pCrossbowModel->GetAttachment( iScopeAtt, matAtt ) )
	{
		HL2VRScope_SetLiveScopeAttachment( matAtt, bIsVRCrossbow );
	}
}

static void ComputeScopeLensPose(
	const VMatrix &worldFromRightHand,
	C_BaseCombatWeapon *pWeapon,
	Vector &outLensCenter,
	Vector &outFwd,
	Vector &outRight,
	Vector &outUp,
	float &outRadius )
{
	const float flRadiusScale = clamp( hl2vr_scope_radius.GetFloat(), 0.5f, 2.0f );

	// 1. Prefer live rear-eyepiece pose from hl2coop_vr_hands (exact vr_crossbow.mdl eyepiece).
	Vector vHandsScopePos, vHandsScopeFwd, vHandsScopeRight, vHandsScopeUp;
	if ( HL2VRHands_GetActiveWeaponScopeAttachment( vHandsScopePos, vHandsScopeFwd, vHandsScopeRight, vHandsScopeUp ) )
	{
		outLensCenter = vHandsScopePos;
		outFwd = vHandsScopeFwd;
		outRight = vHandsScopeRight;
		outUp = vHandsScopeUp;
		VectorNormalize( outFwd );
		VectorNormalize( outRight );
		VectorNormalize( outUp );
		outRadius = ( IsUsingHL2VRCrossbowModel() ? kVRCrossbowBaseRadius : kWCrossbowBaseRadius ) * flRadiusScale;
	}
	// 2. Or explicit live 'scope' attachment matrix if pushed directly.
	else if ( s_bLiveScopeAttValid && gpGlobals && ( gpGlobals->framecount - s_nLiveScopeAttFrame ) <= 1 )
	{
		Vector vAttPos, vAttFwd, vAttLeft, vAttUp;
		MatrixGetColumn( s_matLiveScopeAtt, 3, vAttPos );
		MatrixGetColumn( s_matLiveScopeAtt, 0, vAttFwd );
		MatrixGetColumn( s_matLiveScopeAtt, 1, vAttLeft );
		MatrixGetColumn( s_matLiveScopeAtt, 2, vAttUp );

		float flScale = vAttFwd.Length();
		if ( flScale < 0.05f )
			flScale = 1.0f;

		VectorNormalize( vAttFwd );
		VectorNormalize( vAttLeft );
		VectorNormalize( vAttUp );

		outFwd = vAttFwd;
		outRight = -vAttLeft;
		outUp = vAttUp;

		if ( s_bLiveScopeIsVRCrossbow )
		{
			outLensCenter = vAttPos
				+ vAttFwd * ( kVRCrossbowScopeAttToEyepiece.x * flScale )
				+ vAttLeft * ( kVRCrossbowScopeAttToEyepiece.y * flScale )
				+ vAttUp * ( kVRCrossbowScopeAttToEyepiece.z * flScale );
			outRadius = kVRCrossbowBaseRadius * flRadiusScale * flScale;
		}
		else
		{
			outLensCenter = vAttPos;
			outRadius = kWCrossbowBaseRadius * flRadiusScale * flScale;
		}
	}
	else
	{
		// 3. Controller-space fallback (supports both vr_crossbow.mdl and w_crossbow.mdl).
		Vector vAimStart, vAimDir;
		QAngle angAim;
		ComputeWeaponAimRay( worldFromRightHand, vAimStart, vAimDir, angAim, pWeapon );
		AngleVectors( angAim, &outFwd, &outRight, &outUp );

		Vector vHandPos = worldFromRightHand.GetTranslation();
		Vector vHandFwd = worldFromRightHand.GetForward();
		Vector vHandLeft = worldFromRightHand.GetLeft();
		Vector vHandUp = worldFromRightHand.GetUp();

		bool bUseVRModel = IsUsingHL2VRCrossbowModel();
		const Vector &vecLocalOffset = bUseVRModel ? kVRCrossbowGripToEyepiece : kWCrossbowGripToEyepiece;

		outLensCenter = vHandPos
			+ vHandFwd * vecLocalOffset.x
			+ vHandLeft * vecLocalOffset.y
			+ vHandUp * vecLocalOffset.z;
		outRadius = ( bUseVRModel ? kVRCrossbowBaseRadius : kWCrossbowBaseRadius ) * flRadiusScale;
	}

	// Apply live console tuning offsets in the scope's own (Forward, Left, Up) frame.
	outLensCenter += outFwd * hl2vr_scope_offset_x.GetFloat()
		- outRight * hl2vr_scope_offset_y.GetFloat()
		+ outUp * hl2vr_scope_offset_z.GetFloat();
}

//-----------------------------------------------------------------------------
// PiP Scope Render Pass (once per frame before VR stereo eye loop)
//-----------------------------------------------------------------------------

void HL2VRScope_RenderView( CViewRender *pViewRender, const CViewSetup &baseView )
{
	if ( s_bRenderingScope )
		return;

	s_bScopeValidThisFrame = false;

	if ( !pViewRender || !UseVR() || g_pSourceVR != &g_Hl2CoopVR || !hl2vr_scope_enabled.GetBool() )
		return;

	if ( !s_ScopeRT.IsValid() || s_ScopeRT->IsError() )
		return;

	if ( enginevgui && enginevgui->IsGameUIVisible() )
		return;

	C_BasePlayer *pPlayer = C_BasePlayer::GetLocalPlayer();
	if ( !pPlayer || !pPlayer->IsAlive() || pPlayer->IsObserver() )
		return;

	C_BaseCombatWeapon *pWeapon = pPlayer->GetActiveWeapon();
	if ( !IsCrossbowWeapon( pWeapon ) )
		return;

	VMatrix matWorldRightHand;
	if ( !g_Hl2CoopVR.GetWorldHandTransform( HL2VR_HAND_RIGHT, g_ClientVirtualReality.GetWorldFromMidEye(), matWorldRightHand ) )
		return;

	Vector vecAimStart, vecAimDir;
	QAngle angAim;
	ComputeWeaponAimRay( matWorldRightHand, vecAimStart, vecAimDir, angAim, pWeapon );

	Vector vecLensCenter, vScopeFwd, vScopeRight, vScopeUp;
	float flRadius = 1.05f;
	ComputeScopeLensPose( matWorldRightHand, pWeapon, vecLensCenter, vScopeFwd, vScopeRight, vScopeUp, flRadius );

	// Place camera along the exact aiming ray ahead of the scope tube (pulled back from walls
	// so sticking the crossbow barrel into geometry never clips through solid brushes).
	Vector vecCamOrigin = vecLensCenter + vecAimDir * 14.0f;
	trace_t tr;
	UTIL_TraceLine( vecLensCenter, vecCamOrigin, MASK_SOLID_BRUSHONLY, pPlayer, COLLISION_GROUP_NONE, &tr );
	if ( tr.fraction < 1.0f )
	{
		float flSafeDist = MAX( tr.fraction * 14.0f - 1.0f, 0.5f );
		vecCamOrigin = vecLensCenter + vecAimDir * flSafeDist;
	}

	const bool bHighZoom = HL2VR_IsCrossbowZoomed( pWeapon );
	const float flScopeFov = bHighZoom
		? clamp( hl2vr_scope_fov_high.GetFloat(), 4.0f, 45.0f )
		: clamp( hl2vr_scope_fov.GetFloat(), 6.0f, 60.0f );

	CViewSetup scopeView = baseView;
	scopeView.x = 0;
	scopeView.y = 0;
	scopeView.width = s_ScopeRT->GetActualWidth();
	scopeView.height = s_ScopeRT->GetActualHeight();
	scopeView.m_nUnscaledX = 0;
	scopeView.m_nUnscaledY = 0;
	scopeView.m_nUnscaledWidth = scopeView.width;
	scopeView.m_nUnscaledHeight = scopeView.height;
	scopeView.m_eStereoEye = STEREO_EYE_MONO;
	scopeView.m_bViewToProjectionOverride = false;
	scopeView.m_bOffCenter = false;
	scopeView.m_bOrtho = false;
	scopeView.m_flAspectRatio = 1.0f;
	scopeView.m_bDoBloomAndToneMapping = false;
	scopeView.origin = vecCamOrigin;
	scopeView.angles = angAim;
	scopeView.fov = flScopeFov;
	scopeView.fovViewmodel = flScopeFov;
	scopeView.zNear = 3.0f;

	s_bRenderingScope = true;
	pViewRender->RenderView(
		scopeView,
		VIEW_CLEAR_COLOR | VIEW_CLEAR_DEPTH | VIEW_CLEAR_STENCIL,
		RENDERVIEW_SUPPRESSMONITORRENDERING );
	s_bRenderingScope = false;

	s_bScopeValidThisFrame = true;
	s_nScopeRenderedFrame = gpGlobals ? gpGlobals->framecount : 0;
}

//-----------------------------------------------------------------------------
// 3D Optical Lens Disc, Bezel Ring & Illuminated Reticle Rendering
//-----------------------------------------------------------------------------

static void EmitQuadTriPair(
	CMeshBuilder &mb,
	const Vector &p0,
	const Vector &p1,
	const Vector &p2,
	const Vector &p3,
	unsigned char r,
	unsigned char g,
	unsigned char b,
	unsigned char a )
{
	mb.Position3fv( p0.Base() ); mb.Color4ub( r, g, b, a ); mb.TexCoord2f( 0, 0.0f, 0.0f ); mb.AdvanceVertex();
	mb.Position3fv( p1.Base() ); mb.Color4ub( r, g, b, a ); mb.TexCoord2f( 0, 1.0f, 0.0f ); mb.AdvanceVertex();
	mb.Position3fv( p2.Base() ); mb.Color4ub( r, g, b, a ); mb.TexCoord2f( 0, 1.0f, 1.0f ); mb.AdvanceVertex();

	mb.Position3fv( p0.Base() ); mb.Color4ub( r, g, b, a ); mb.TexCoord2f( 0, 0.0f, 0.0f ); mb.AdvanceVertex();
	mb.Position3fv( p2.Base() ); mb.Color4ub( r, g, b, a ); mb.TexCoord2f( 0, 1.0f, 1.0f ); mb.AdvanceVertex();
	mb.Position3fv( p3.Base() ); mb.Color4ub( r, g, b, a ); mb.TexCoord2f( 0, 0.0f, 1.0f ); mb.AdvanceVertex();
}

static void EmitReticleBar(
	CMeshBuilder &mb,
	const Vector &vecOrigin,
	const Vector &vRight,
	const Vector &vUp,
	float x0, float y0,
	float x1, float y1,
	unsigned char r,
	unsigned char g,
	unsigned char b,
	unsigned char a )
{
	Vector p0 = vecOrigin + vRight * x0 + vUp * y0;
	Vector p1 = vecOrigin + vRight * x1 + vUp * y0;
	Vector p2 = vecOrigin + vRight * x1 + vUp * y1;
	Vector p3 = vecOrigin + vRight * x0 + vUp * y1;
	EmitQuadTriPair( mb, p0, p1, p2, p3, r, g, b, a );
}

void HL2VRScope_DrawLens( const VMatrix &worldFromRightHand, C_BaseCombatWeapon *pWeapon )
{
	if ( s_bRenderingScope || !hl2vr_scope_enabled.GetBool() )
		return;

	if ( !s_bScopeValidThisFrame || !s_ScopeRT.IsValid() || s_ScopeRT->IsError() )
		return;

	if ( !IsCrossbowWeapon( pWeapon ) )
		return;

	if ( !EnsureScopeMaterials() )
		return;

	Vector vecCenter, vFwd, vRight, vUp;
	float flRadius = 1.05f;
	ComputeScopeLensPose( worldFromRightHand, pWeapon, vecCenter, vFwd, vRight, vUp, flRadius );

	const bool bHighZoom = HL2VR_IsCrossbowZoomed( pWeapon );

	CMatRenderContextPtr pRenderContext( materials );

	// 1. Draw 24-segment circular optical glass disc bound to _rt_hl2vr_scope.
	{
		pRenderContext->Bind( s_pScopeLensMat );
		IMesh *pMesh = pRenderContext->GetDynamicMesh( true );
		if ( pMesh )
		{
			CMeshBuilder mb;
			mb.Begin( pMesh, MATERIAL_TRIANGLES, HL2VR_SCOPE_SEGMENTS );

			for ( int i = 0; i < HL2VR_SCOPE_SEGMENTS; ++i )
			{
				float a0 = ( 2.0f * M_PI_F * (float)i ) / (float)HL2VR_SCOPE_SEGMENTS;
				float a1 = ( 2.0f * M_PI_F * (float)( i + 1 ) ) / (float)HL2VR_SCOPE_SEGMENTS;

				float c0 = cosf( a0 ), s0 = sinf( a0 );
				float c1 = cosf( a1 ), s1 = sinf( a1 );

				Vector p1 = vecCenter + vRight * ( c0 * flRadius ) + vUp * ( s0 * flRadius );
				Vector p2 = vecCenter + vRight * ( c1 * flRadius ) + vUp * ( s1 * flRadius );

				// Center vertex (full brightness) -> perimeter vertices (subtle optical rim vignette).
				mb.Position3fv( vecCenter.Base() );
				mb.Color4ub( 255, 255, 255, 255 );
				mb.TexCoord2f( 0, 0.5f, 0.5f );
				mb.AdvanceVertex();

				mb.Position3fv( p1.Base() );
				mb.Color4ub( 185, 195, 205, 255 );
				mb.TexCoord2f( 0, 0.5f + 0.5f * c0, 0.5f - 0.5f * s0 );
				mb.AdvanceVertex();

				mb.Position3fv( p2.Base() );
				mb.Color4ub( 185, 195, 205, 255 );
				mb.TexCoord2f( 0, 0.5f + 0.5f * c1, 0.5f - 0.5f * s1 );
				mb.AdvanceVertex();
			}

			mb.End();
			pMesh->Draw();
		}
	}

	// 2. Draw opaque dark gunmetal bezel ring + inner light-baffle sleeve (depth-writing)
	//    so the scope rim seals completely against the tube interior with zero white gaps.
	{
		pRenderContext->Bind( s_pScopeBezelMat );
		IMesh *pMesh = pRenderContext->GetDynamicMesh( true );
		if ( pMesh )
		{
			// Front bezel face (24*2) + inner light-baffle sleeve into tube (24*2)
			const int nBezelTris = HL2VR_SCOPE_SEGMENTS * 4;
			CMeshBuilder mb;
			mb.Begin( pMesh, MATERIAL_TRIANGLES, nBezelTris );

			const Vector vecBezelOrigin = vecCenter - vFwd * 0.025f;
			const Vector vecSleeveBack  = vecCenter + vFwd * 0.30f;
			const float rInner = flRadius * 0.95f;
			const float rOuter = flRadius * 1.18f;

			for ( int i = 0; i < HL2VR_SCOPE_SEGMENTS; ++i )
			{
				float a0 = ( 2.0f * M_PI_F * (float)i ) / (float)HL2VR_SCOPE_SEGMENTS;
				float a1 = ( 2.0f * M_PI_F * (float)( i + 1 ) ) / (float)HL2VR_SCOPE_SEGMENTS;

				float c0 = cosf( a0 ), s0 = sinf( a0 );
				float c1 = cosf( a1 ), s1 = sinf( a1 );

				Vector dir0 = vRight * c0 + vUp * s0;
				Vector dir1 = vRight * c1 + vUp * s1;

				// 2a. Front opaque gunmetal bezel annulus (seals rInner..rOuter against scope housing)
				Vector in0  = vecBezelOrigin + dir0 * rInner;
				Vector out0 = vecBezelOrigin + dir0 * rOuter;
				Vector out1 = vecBezelOrigin + dir1 * rOuter;
				Vector in1  = vecBezelOrigin + dir1 * rInner;

				mb.Position3fv( in0.Base() );  mb.Color4ub( 42, 46, 52, 255 ); mb.TexCoord2f( 0, 0.0f, 0.0f ); mb.AdvanceVertex();
				mb.Position3fv( out0.Base() ); mb.Color4ub( 18, 20, 24, 255 ); mb.TexCoord2f( 0, 1.0f, 0.0f ); mb.AdvanceVertex();
				mb.Position3fv( out1.Base() ); mb.Color4ub( 18, 20, 24, 255 ); mb.TexCoord2f( 0, 1.0f, 1.0f ); mb.AdvanceVertex();

				mb.Position3fv( in0.Base() );  mb.Color4ub( 42, 46, 52, 255 ); mb.TexCoord2f( 0, 0.0f, 0.0f ); mb.AdvanceVertex();
				mb.Position3fv( out1.Base() ); mb.Color4ub( 18, 20, 24, 255 ); mb.TexCoord2f( 0, 1.0f, 1.0f ); mb.AdvanceVertex();
				mb.Position3fv( in1.Base() );  mb.Color4ub( 42, 46, 52, 255 ); mb.TexCoord2f( 0, 0.0f, 1.0f ); mb.AdvanceVertex();

				// 2b. Cylindrical dark light-baffle sleeve extending 0.30" forward into the tube
				Vector back0 = vecSleeveBack + dir0 * rOuter;
				Vector back1 = vecSleeveBack + dir1 * rOuter;
				EmitQuadTriPair( mb, out0, back0, back1, out1, 14, 16, 19, 255 );
			}

			mb.End();
			pMesh->Draw();
		}
	}

	// 3. Draw crisp translucent illuminated crosshair reticle slightly in front of the glass.
	{
		pRenderContext->Bind( s_pScopeOverlayMat );
		IMesh *pMesh = pRenderContext->GetDynamicMesh( true );
		if ( pMesh )
		{
			const int nDotSegs = 8;
			const int nHighZoomArcSegs = bHighZoom ? 6 : 0;
			// 4 outer posts (8) + 4 inner hairlines (8) + 3 mil-dot ticks (6) + dot (8) + zoom arc
			const int nTotalTris = 8 + 8 + 6 + nDotSegs + ( nHighZoomArcSegs * 2 );

			CMeshBuilder mb;
			mb.Begin( pMesh, MATERIAL_TRIANGLES, nTotalTris );

			// 3a. Illuminated optical reticle
			const Vector vecRetOrigin = vecCenter - vFwd * 0.04f;
			const float flOuterPostHalf = flRadius * 0.022f;
			const float flInnerHairHalf = flRadius * 0.0085f;
			const float flGap = flRadius * 0.07f;
			const float flMid = flRadius * 0.45f;
			const float flRim = flRadius * 0.96f;

			// Dark outer stadia posts
			EmitReticleBar( mb, vecRetOrigin, vRight, vUp, -flRim, -flOuterPostHalf, -flMid, flOuterPostHalf, 16, 18, 20, 225 );
			EmitReticleBar( mb, vecRetOrigin, vRight, vUp,  flMid, -flOuterPostHalf,  flRim, flOuterPostHalf, 16, 18, 20, 225 );
			EmitReticleBar( mb, vecRetOrigin, vRight, vUp, -flOuterPostHalf, -flRim,  flOuterPostHalf, -flMid, 16, 18, 20, 225 );
			EmitReticleBar( mb, vecRetOrigin, vRight, vUp, -flOuterPostHalf,  flMid,  flOuterPostHalf,  flRim, 16, 18, 20, 225 );

			// Illuminated inner hairlines (amber in 3.5x normal mode, crimson-orange in 6x high-zoom)
			const unsigned char retR = 255;
			const unsigned char retG = bHighZoom ? 70 : 155;
			const unsigned char retB = bHighZoom ? 30 : 35;
			const unsigned char retA = bHighZoom ? 245 : 225;

			EmitReticleBar( mb, vecRetOrigin, vRight, vUp, -flMid, -flInnerHairHalf, -flGap, flInnerHairHalf, retR, retG, retB, retA );
			EmitReticleBar( mb, vecRetOrigin, vRight, vUp,  flGap, -flInnerHairHalf,  flMid, flInnerHairHalf, retR, retG, retB, retA );
			EmitReticleBar( mb, vecRetOrigin, vRight, vUp, -flInnerHairHalf, -flMid,  flInnerHairHalf, -flGap, retR, retG, retB, retA );
			EmitReticleBar( mb, vecRetOrigin, vRight, vUp, -flInnerHairHalf,  flGap,  flInnerHairHalf,  flMid, retR, retG, retB, retA );

			// 3 mil-dot drop ticks along the lower vertical stadia for leading bolts at distance
			const float flTickHalfH = flRadius * 0.008f;
			const float flTickY[3] = { -flRadius * 0.20f, -flRadius * 0.34f, -flRadius * 0.48f };
			const float flTickW[3] = {  flRadius * 0.07f,  flRadius * 0.11f,  flRadius * 0.15f };
			for ( int t = 0; t < 3; ++t )
			{
				EmitReticleBar( mb, vecRetOrigin, vRight, vUp,
					-flTickW[t], flTickY[t] - flTickHalfH,
					 flTickW[t], flTickY[t] + flTickHalfH,
					retR, retG, retB, retA );
			}

			// Glowing center aiming dot
			const float flDotR = flRadius * 0.028f;
			for ( int i = 0; i < nDotSegs; ++i )
			{
				float a0 = ( 2.0f * M_PI_F * (float)i ) / (float)nDotSegs;
				float a1 = ( 2.0f * M_PI_F * (float)( i + 1 ) ) / (float)nDotSegs;
				Vector p1 = vecRetOrigin + vRight * ( cosf( a0 ) * flDotR ) + vUp * ( sinf( a0 ) * flDotR );
				Vector p2 = vecRetOrigin + vRight * ( cosf( a1 ) * flDotR ) + vUp * ( sinf( a1 ) * flDotR );

				mb.Position3fv( vecRetOrigin.Base() ); mb.Color4ub( 255, bHighZoom ? 80 : 185, 45, 255 ); mb.TexCoord2f( 0, 0.5f, 0.5f ); mb.AdvanceVertex();
				mb.Position3fv( p1.Base() );           mb.Color4ub( retR, retG, retB, 255 );              mb.TexCoord2f( 0, 0.5f, 0.5f ); mb.AdvanceVertex();
				mb.Position3fv( p2.Base() );           mb.Color4ub( retR, retG, retB, 255 );              mb.TexCoord2f( 0, 0.5f, 0.5f ); mb.AdvanceVertex();
			}

			// Subtle 6x high-magnification status arc on top bezel rim
			if ( bHighZoom )
			{
				const float rArcIn = flRadius * 1.00f;
				const float rArcOut = flRadius * 1.08f;
				const float aStart = DEG2RAD( 65.0f );
				const float aEnd = DEG2RAD( 115.0f );
				for ( int i = 0; i < nHighZoomArcSegs; ++i )
				{
					float a0 = aStart + ( aEnd - aStart ) * ( (float)i / (float)nHighZoomArcSegs );
					float a1 = aStart + ( aEnd - aStart ) * ( (float)( i + 1 ) / (float)nHighZoomArcSegs );
					Vector in0  = vecRetOrigin + vRight * ( cosf( a0 ) * rArcIn )  + vUp * ( sinf( a0 ) * rArcIn );
					Vector out0 = vecRetOrigin + vRight * ( cosf( a0 ) * rArcOut ) + vUp * ( sinf( a0 ) * rArcOut );
					Vector out1 = vecRetOrigin + vRight * ( cosf( a1 ) * rArcOut ) + vUp * ( sinf( a1 ) * rArcOut );
					Vector in1  = vecRetOrigin + vRight * ( cosf( a1 ) * rArcIn )  + vUp * ( sinf( a1 ) * rArcIn );
					EmitQuadTriPair( mb, in0, out0, out1, in1, 255, 85, 35, 240 );
				}
			}

			mb.End();
			pMesh->Draw();
		}
	}
}

void HL2VRScope_DrawLensForLocalPlayer( const VMatrix &worldFromMidEye )
{
	if ( s_bRenderingScope || !UseVR() || g_pSourceVR != &g_Hl2CoopVR || !hl2vr_scope_enabled.GetBool() )
		return;

	C_BasePlayer *pPlayer = C_BasePlayer::GetLocalPlayer();
	if ( !pPlayer || !pPlayer->IsAlive() || pPlayer->IsObserver() )
		return;

	C_BaseCombatWeapon *pWeapon = pPlayer->GetActiveWeapon();
	if ( !IsCrossbowWeapon( pWeapon ) )
		return;

	VMatrix matWorldRightHand;
	if ( !g_Hl2CoopVR.GetWorldHandTransform( HL2VR_HAND_RIGHT, worldFromMidEye, matWorldRightHand ) )
		return;

	HL2VRScope_DrawLens( matWorldRightHand, pWeapon );
}
