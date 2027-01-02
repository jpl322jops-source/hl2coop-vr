//========= Half-Life 2 Co-op VR Mod ==========================================//
//
// Purpose: Real 3D 6DoF HEV hands (models/weapons/v_hands.mdl bone-isolated
//          Left & Right hands with 30 articulated fingers), full 360-degree
//          w_*.mdl world-model weapons seated in the right VR hand for
//          iron-sight aiming, and cyan 3D laser pointer for Esc/VGUI menus.
//
//=============================================================================//

#include "cbase.h"
#include "hl2coop_vr/hl2coop_vr_hands.h"
#include "hl2coop_vr/hl2coop_vr.h"
#include "hl2coop_vr/hl2coop_vr_input.h"

#include "c_baseplayer.h"
#include "c_basecombatweapon.h"
#include "view_shared.h"
#include "igamesystem.h"
#include "iclientrenderable.h"
#include "engine/ivmodelinfo.h"
#include "engine/ivmodelrender.h"
#include "engine/IEngineTrace.h"
#include "cdll_client_int.h"
#include "model_types.h"
#include "istudiorender.h"
#include "studio.h"
#include "materialsystem/imaterialsystem.h"
#include "materialsystem/imesh.h"
#include "materialsystem/imaterial.h"
#include "materialsystem/MaterialSystemUtil.h"
#include "tier1/KeyValues.h"
#include "tier1/strtools.h"
#include "filesystem.h"

#include <math.h>
#include <string.h>

// memdbgon must be the last include file in a .cpp file!
#include "tier0/memdbgon.h"

//-----------------------------------------------------------------------------
// ConVars for VR hands, 360-degree worldmodel weapons, iron sights & menu laser
//-----------------------------------------------------------------------------
ConVar hl2vr_laser_sight( "hl2vr_laser_sight", "0", FCVAR_ARCHIVE, "3D VR gameplay laser sight: 0=off (iron sights, menu laser still active), 1=all weapons, 2=ranged only." );
ConVar hl2vr_2d_crosshair( "hl2vr_2d_crosshair", "0", FCVAR_ARCHIVE, "Show legacy 2D crosshair and quickinfo brackets in VR (0=hidden)." );
ConVar hl2vr_worldmodel_weapons( "hl2vr_worldmodel_weapons", "1", FCVAR_ARCHIVE, "Render full 360-degree w_*.mdl weapons in the VR right hand instead of hollow v_*.mdl viewmodels." );
ConVar hl2vr_weapon_hand_pose( "hl2vr_weapon_hand_pose", "1", FCVAR_ARCHIVE, "Wrap right HEV hand fingers to match each held weapon's handle shape (0=free raw controller fingers)." );
ConVar hl2vr_use_hl2vr_models( "hl2vr_use_hl2vr_models", "1", FCVAR_ARCHIVE, "Use HD 360-degree HL2:VR weapon models (models/weapons/vr_*.mdl) when mounted, falling back automatically to w_*.mdl." );

static ConVar hl2vr_laser_length( "hl2vr_laser_length", "2048.0", FCVAR_ARCHIVE, "Max 3D laser sight trace distance in inches." );
static ConVar hl2vr_laser_width( "hl2vr_laser_width", "0.24", FCVAR_ARCHIVE, "3D laser sight beam width in inches." );

static ConVar hl2vr_vm_offset_x( "hl2vr_vm_offset_x", "0.0", FCVAR_ARCHIVE, "Additive forward/back weapon grip offset (inches) in right-hand space." );
static ConVar hl2vr_vm_offset_y( "hl2vr_vm_offset_y", "0.0", FCVAR_ARCHIVE, "Additive right/left weapon grip offset (inches) in right-hand space." );
static ConVar hl2vr_vm_offset_z( "hl2vr_vm_offset_z", "0.0", FCVAR_ARCHIVE, "Additive up/down weapon grip offset (inches) in right-hand space." );
static ConVar hl2vr_vm_pitch( "hl2vr_vm_pitch", "0.0", FCVAR_ARCHIVE, "Additive weapon pitch offset (degrees)." );
static ConVar hl2vr_vm_yaw( "hl2vr_vm_yaw", "0.0", FCVAR_ARCHIVE, "Additive weapon yaw offset (degrees)." );
static ConVar hl2vr_vm_roll( "hl2vr_vm_roll", "0.0", FCVAR_ARCHIVE, "Additive weapon roll offset (degrees)." );

static ConVar hl2vr_show_left_hand( "hl2vr_show_left_hand", "1", FCVAR_ARCHIVE, "Render real 3D 6DoF Left HEV hand." );
static ConVar hl2vr_show_right_hand( "hl2vr_show_right_hand", "1", FCVAR_ARCHIVE, "Render real 3D 6DoF Right HEV hand." );
static ConVar hl2vr_hand_scale( "hl2vr_hand_scale", "1.0", FCVAR_ARCHIVE, "Scale factor for 3D VR HEV hands." );
static const char *const kHEVGloves = "models/hl2vr_hev/player.mdl";
static ConVar hl2vr_hand_model( "hl2vr_hand_model", "auto", FCVAR_ARCHIVE, "auto: mounted HL2:VR bare hands before the HEV suit, mounted HEV gloves with suit. Specify a ValveBiped .mdl to override." );
static ConVar hl2vr_right_pitch( "hl2vr_right_pitch", "0", FCVAR_ARCHIVE, "Free right palm pitch in degrees, independent of weapon aim." );
static ConVar hl2vr_right_yaw( "hl2vr_right_yaw", "10", FCVAR_ARCHIVE, "Free right palm yaw in degrees; positive turns inward." );
static ConVar hl2vr_right_roll( "hl2vr_right_roll", "0", FCVAR_ARCHIVE, "Free right palm roll in degrees." );
static ConVar hl2vr_palm_forward( "hl2vr_palm_forward", "0", FCVAR_ARCHIVE, "Free palm forward trim in inches." );
static ConVar hl2vr_palm_outward( "hl2vr_palm_outward", "0.55", FCVAR_ARCHIVE, "Free wrist offset from grip toward the back of each hand, inches." );
static ConVar hl2vr_palm_up( "hl2vr_palm_up", "0", FCVAR_ARCHIVE, "Free palm height trim in inches." );
static ConVar hl2vr_free_hand_scale( "hl2vr_free_hand_scale", "0.94", FCVAR_ARCHIVE, "Size multiplier for free hands only, leaving weapon sights and grip fixed." );

//-----------------------------------------------------------------------------
// Per-weapon articulated right-hand grip poses (Half-Life: Alyx / HL2:VR style)
//-----------------------------------------------------------------------------
struct HL2VRHandGripPose_t
{
	float flThumbBase;        // Base thumb curl around grip side/top (0..1)
	float flThumbRollDeg;     // Extra thumb wrap roll around grip (degrees)
	float flIndexRest;        // Trigger discipline (off trigger) or fixed fist curl
	float flIndexTouch;       // Index resting gently on trigger (when bLiveTriggerIndex)
	float flIndexPull;        // Index fully squeezing trigger
	bool  bLiveTriggerIndex;  // true = trigger discipline + live trigger pull; false = gripped fist/cup
	float flMiddleBase;       // Middle finger wrap around handle (0..1)
	float flRingBase;         // Ring finger wrap around handle (0..1)
	float flPinkyBase;        // Pinky finger wrap around handle (0..1)
	float flFingerSpreadDeg;  // Subtle finger spread (deg) for chunky handles / throwables
	Vector vecHandSeatOffset; // Fine hand-to-handle seating offset for bone-snapped w_*.mdl (inches)
};

//-----------------------------------------------------------------------------
// Per-weapon profiles for full 360-degree VR weapons:
//   Priority 1: Optional HD HL2:VR models (models/weapons/vr_*.mdl + subparts)
//               aligned via their exact "grip" attachment inside the curled right
//               HEV grip pocket (X=[0.2..2.5], Y=[0.8..2.6], Z=[-1.6..1.2]).
//   Priority 2: Stock w_*.mdl bone-snapped (ValveBiped.Bip01_R_Hand) or root-bone
//               offsets verified directly against hl2_misc / hl2mp_pak VPK vertices.
//   Priority 3: Legacy v_*.mdl fallback offsets when hl2vr_worldmodel_weapons == 0.
//-----------------------------------------------------------------------------
struct HL2VRWeaponProfile_t
{
	const char *pszName;
	const char *pszFallbackWorldModel;
	// Optional HD HL2:VR model (AppID 658920) + up to 3 bone-merged subparts
	const char *pszHL2VRModel;
	const char *pszHL2VRSubparts[3];
	Vector vecHL2VRGripOffset;    // Where "grip" attachment lands in right controller space
	QAngle angHL2VROffset;        // Barrel alignment tweak for vr_*.mdl
	// Bone-snapped w_*.mdl offsets in controller space (+X fwd, +Y left, +Z up)
	Vector vecBonePosOffset;
	QAngle angBoneOffset;
	// Root-bone w_*.mdl offsets in controller space (+X fwd, +Y left, +Z up)
	Vector vecRootPosOffset;
	QAngle angRootOffset;
	Vector vecMuzzleOffset;       // fallback muzzle offset from right controller
	// Legacy v_*.mdl fallback offsets when hl2vr_worldmodel_weapons == 0
	Vector vecLegacyVMOffset;
	bool bRangedLaser;
	HL2VRHandGripPose_t gripPose;
};

static const HL2VRWeaponProfile_t s_WeaponProfiles[] =
{
	// Gravity Gun: HL2:VR quaternion C-grip seated flush on palm/web + zero F1-F4 poke-through
	//   vr_physcannon: (+2.40,+2.00,+0.90) -> F1-F4=0, muzzle=(24.1,1.50,2.91)
	{ "weapon_physcannon", "models/weapons/w_physics.mdl",
	  "models/weapons/vr_physcannon.mdl", { NULL, NULL, NULL },
	  Vector(  2.40f,  2.00f,  0.90f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector(  1.10f, -0.95f, -0.40f ), QAngle(  4.0f,  11.5f, 0.0f ),
	  Vector(  2.90f,  2.30f,  0.40f ), QAngle(  0.0f,  90.0f, 0.0f ),
	  Vector( 24.1f,   1.50f,  2.91f ), Vector( -28.0f, -6.5f, 7.0f ), true,
	  { 0.65f,  0.0f, 0.14f, 0.34f, 0.60f, true,  0.38f, 0.40f, 0.40f, 0.0f, Vector( 0.0f, 0.0f, 0.0f ) } },
	{ "weapon_gravitygun", "models/weapons/w_physics.mdl",
	  "models/weapons/vr_physcannon.mdl", { NULL, NULL, NULL },
	  Vector(  2.40f,  2.00f,  0.90f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector(  1.10f, -0.95f, -0.40f ), QAngle(  4.0f,  11.5f, 0.0f ),
	  Vector(  2.90f,  2.30f,  0.40f ), QAngle(  0.0f,  90.0f, 0.0f ),
	  Vector( 24.1f,   1.50f,  2.91f ), Vector( -28.0f, -6.5f, 7.0f ), true,
	  { 0.65f,  0.0f, 0.14f, 0.34f, 0.60f, true,  0.38f, 0.40f, 0.40f, 0.0f, Vector( 0.0f, 0.0f, 0.0f ) } },

	// Sidearms: grip shifted -X into thumb-index web & -Y flush on palm so fingertips clear left (+Y) panel
	//   vr_pistol: (+1.65,+1.60,+1.15), pitch=2.0 -> backX=-0.31, rightY=+1.00, leftY=+2.20, F1-F4=0, thumb wraps forward
	{ "weapon_pistol",     "models/weapons/w_pistol.mdl",
	  "models/weapons/vr_pistol.mdl", { "models/weapons/vr_pistol_slide.mdl", "models/weapons/vr_pistol_clip.mdl", NULL },
	  Vector(  1.65f,  1.60f,  1.15f ), QAngle(  2.0f,   0.0f, 0.0f ),
	  Vector(  0.00f,  0.00f,  0.00f ), QAngle(  4.5f,  -1.2f, 0.0f ),
	  Vector(  1.70f,  2.10f,  0.60f ), QAngle(  0.0f, -90.0f, 0.0f ),
	  Vector(  9.0f,   1.60f,  2.48f ), Vector( -15.5f, -5.2f, 6.2f ), true,
	  { 0.78f,  0.0f, 0.14f, 0.34f, 0.60f, true,  0.40f, 0.42f, 0.42f, 0.0f, Vector( 0.0f, 0.0f, 0.0f ) } },
	{ "weapon_alyxgun",    "models/weapons/w_alyx_gun.mdl",
	  NULL, { NULL, NULL, NULL },
	  Vector(  1.70f,  2.15f,  0.75f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector(  0.00f,  0.20f,  0.00f ), QAngle(  0.0f,  -9.6f, 0.0f ),
	  Vector(  1.70f,  2.10f,  0.60f ), QAngle(  0.0f, -90.0f, 0.0f ),
	  Vector(  8.5f,   2.10f,  2.90f ), Vector( -15.5f, -5.2f, 6.2f ), true,
	  { 0.78f,  0.0f, 0.14f, 0.34f, 0.60f, true,  0.40f, 0.42f, 0.42f, 0.0f, Vector( 0.0f, 0.0f, 0.0f ) } },
	// .357 Revolver: vr_357 (+1.35,+1.60,+1.25) -> backX=-0.34, rightY=+1.07, leftY=+2.13, tot=3 (T:1, P:2, F1-F4=0)
	{ "weapon_357",        "models/weapons/w_357.mdl",
	  "models/weapons/vr_357.mdl", { NULL, NULL, NULL },
	  Vector(  1.35f,  1.60f,  1.25f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector(  0.50f,  0.20f,  0.00f ), QAngle( -0.5f,   0.5f, 0.0f ),
	  Vector(  4.80f,  2.00f,  2.80f ), QAngle( 90.0f, -90.0f, 0.0f ),
	  Vector( 13.3f,   1.60f,  4.77f ), Vector( -15.5f, -5.5f, 6.2f ), true,
	  { 0.76f,  0.0f, 0.14f, 0.34f, 0.62f, true,  0.38f, 0.40f, 0.40f, 0.0f, Vector( 0.0f, 0.0f, 0.0f ) } },

	// Automatic & Heavy Weapons: flush palm C-grip + wrapped thumb + live trigger discipline
	//   vr_smg: (+1.55,+1.55,+1.35) -> T/F1/F2/F3=0, F4=8
	{ "weapon_smg1",       "models/weapons/w_smg1.mdl",
	  "models/weapons/vr_smg.mdl", { "models/weapons/vr_smg_foregrip.mdl", "models/weapons/vr_smg_clip.mdl", "models/weapons/vr_smg_charginghandle.mdl" },
	  Vector(  1.55f,  1.55f,  1.35f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector( -0.80f,  0.20f, -0.30f ), QAngle(  9.0f,  -0.3f, 0.0f ),
	  Vector(  1.70f,  2.10f,  0.60f ), QAngle(  0.0f, -90.0f, 0.0f ),
	  Vector( 14.1f,   1.55f,  5.05f ), Vector( -16.5f, -6.0f, 6.5f ), true,
	  { 0.76f,  0.0f, 0.14f, 0.34f, 0.62f, true,  0.38f, 0.40f, 0.40f, 0.0f, Vector( 0.0f, 0.0f, 0.0f ) } },
	//   vr_irifle: (+1.55,+1.60,+1.20) -> tot=0
	{ "weapon_ar2",        "models/weapons/w_irifle.mdl",
	  "models/weapons/vr_irifle.mdl", { NULL, NULL, NULL },
	  Vector(  1.55f,  1.60f,  1.20f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector( -0.40f,  0.60f, -0.30f ), QAngle( 13.0f,  -0.4f, 0.0f ),
	  Vector(  1.80f,  2.20f,  0.60f ), QAngle(  0.0f, -90.0f, 0.0f ),
	  Vector( 23.5f,   1.60f,  5.66f ), Vector( -18.0f, -6.5f, 7.0f ), true,
	  { 0.78f,  0.0f, 0.14f, 0.34f, 0.62f, true,  0.40f, 0.42f, 0.42f, 0.0f, Vector( 0.0f, 0.0f, 0.0f ) } },
	// vr_shotgun: (+1.55,+1.65,+1.00) + pitch +6.0 -> F1-F4=0
	{ "weapon_shotgun",    "models/weapons/w_shotgun.mdl",
	  "models/weapons/vr_shotgun.mdl", { "models/weapons/vr_shotgun_foregrip.mdl", NULL, NULL },
	  Vector(  1.55f,  1.65f,  1.00f ), QAngle(  6.0f,   0.0f, 0.0f ),
	  Vector( -0.60f,  0.40f, -0.40f ), QAngle(  4.0f,  -0.4f, 0.0f ),
	  Vector(  1.75f,  2.20f,  0.60f ), QAngle(  0.0f, -90.0f, 0.0f ),
	  Vector( 31.0f,   1.65f,  3.07f ), Vector( -17.5f, -6.5f, 7.0f ), true,
	  { 0.76f,  0.0f, 0.14f, 0.34f, 0.62f, true,  0.38f, 0.40f, 0.40f, 0.0f, Vector( 0.0f, 0.0f, 0.0f ) } },
	{ "weapon_annabelle",  "models/weapons/w_annabelle.mdl",
	  NULL, { NULL, NULL, NULL },
	  Vector(  1.75f,  2.20f,  0.85f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector( -0.30f,  0.10f,  0.00f ), QAngle(  4.0f,  -0.4f, 0.0f ),
	  Vector(  1.75f,  2.20f,  0.60f ), QAngle(  0.0f, -90.0f, 0.0f ),
	  Vector( 29.0f,   2.10f,  4.50f ), Vector( -17.5f, -6.5f, 7.0f ), true,
	  { 0.76f,  0.0f, 0.14f, 0.34f, 0.62f, true,  0.38f, 0.40f, 0.40f, 0.0f, Vector( 0.0f, 0.0f, 0.0f ) } },
	// vr_crossbow: (+1.65,+1.65,+1.10) -> tot=0; rear scope eyepiece follows matWorldFromGrip
	{ "weapon_crossbow",   "models/weapons/w_crossbow.mdl",
	  "models/weapons/vr_crossbow.mdl", { "models/weapons/vr_crossbow_rebar.mdl", NULL, NULL },
	  Vector(  1.65f,  1.65f,  1.10f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector( -0.40f, -0.10f,  0.00f ), QAngle(  1.5f,  10.0f, 0.0f ),
	  Vector(  3.70f,  2.10f,  2.30f ), QAngle(  0.0f, -90.0f, 0.0f ),
	  Vector( 23.0f,   1.65f,  3.80f ), Vector( -17.0f, -6.0f, 6.5f ), true,
	  { 0.76f,  0.0f, 0.14f, 0.34f, 0.62f, true,  0.42f, 0.44f, 0.44f, 0.0f, Vector( 0.0f, 0.0f, 0.0f ) } },
	// vr_rocket_launcher: (+1.80,+1.75,+0.90) -> F1-F4=0
	{ "weapon_rpg",        "models/weapons/w_rocket_launcher.mdl",
	  "models/weapons/vr_rocket_launcher.mdl", { NULL, NULL, NULL },
	  Vector(  1.80f,  1.75f,  0.90f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector(  0.00f,  0.40f,  0.50f ), QAngle( 13.0f,  -0.4f, 0.0f ),
	  Vector(  1.75f,  2.10f,  0.60f ), QAngle(  0.0f, -90.0f, 0.0f ),
	  Vector( 22.8f,   1.75f, -0.60f ), Vector( -18.0f, -7.5f, 6.2f ), true,
	  { 0.76f,  0.0f, 0.14f, 0.34f, 0.62f, true,  0.38f, 0.40f, 0.40f, 0.0f, Vector( 0.0f, 0.0f, 0.0f ) } },

	// Melee: HL2:VR curved cylindrical power fist around the shaft
	//   vr_crowbar: (+1.20,+1.30,-0.10) -> tot=0
	{ "weapon_crowbar",    "models/weapons/w_crowbar.mdl",
	  "models/weapons/vr_crowbar.mdl", { NULL, NULL, NULL },
	  Vector(  1.20f,  1.30f, -0.10f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector(  0.00f,  0.00f,  0.00f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector(  1.55f,  2.05f,  0.00f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector( 10.0f,   2.05f,  0.50f ), Vector( -14.0f, -6.5f, 6.5f ), false,
	  { 0.76f,  0.0f, 0.58f, 0.64f, 0.72f, false, 0.62f, 0.66f, 0.68f, 0.0f, Vector( 0.0f, 0.0f, 0.0f ) } },
	{ "weapon_stunstick",  "models/weapons/w_stunbaton.mdl",
	  NULL, { NULL, NULL, NULL },
	  Vector(  1.55f,  2.05f,  0.00f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector(  0.00f,  0.00f,  0.00f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector(  1.55f,  2.05f,  0.00f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector( 10.0f,   2.05f,  0.50f ), Vector( -14.0f, -6.5f, 6.5f ), false,
	  { 0.76f,  0.0f, 0.58f, 0.64f, 0.72f, false, 0.62f, 0.66f, 0.68f, 0.0f, Vector( 0.0f, 0.0f, 0.0f ) } },

	// Throwables: rounded cupped palm grasp (tightens when pulling trigger to arm/throw)
	//   vr_grenade: (+2.30,+1.60,+0.20) -> tot=0
	{ "weapon_frag",       "models/weapons/w_grenade.mdl",
	  "models/weapons/vr_grenade.mdl", { "models/weapons/vr_grenade_handle.mdl", "models/weapons/vr_grenade_pin.mdl", NULL },
	  Vector(  2.30f,  1.60f,  0.20f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector(  0.00f,  0.00f,  0.00f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector(  2.00f,  2.40f,  0.10f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector(  5.0f,   2.40f,  0.50f ), Vector( -13.5f, -5.5f, 5.8f ), false,
	  { 0.40f,  0.0f, 0.30f, 0.38f, 0.50f, false, 0.34f, 0.36f, 0.38f, 0.0f, Vector( 0.0f, 0.0f, 0.0f ) } },
	{ "weapon_slam",       "models/weapons/w_slam.mdl",
	  NULL, { NULL, NULL, NULL },
	  Vector(  1.80f,  2.20f, -0.10f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector(  0.00f,  0.00f,  0.00f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector(  1.80f,  2.20f, -0.10f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector(  5.0f,   2.20f,  0.50f ), Vector( -13.5f, -5.5f, 6.0f ), false,
	  { 0.40f,  0.0f, 0.28f, 0.36f, 0.48f, false, 0.34f, 0.36f, 0.38f, 0.0f, Vector( 0.0f, 0.0f, 0.0f ) } },
	//   vr_bugbait: (+1.60,+2.40,+0.60)
	{ "weapon_bugbait",    "models/weapons/w_bugbait.mdl",
	  "models/weapons/vr_bugbait.mdl", { NULL, NULL, NULL },
	  Vector(  1.60f,  2.40f,  0.60f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector(  0.00f,  0.00f,  0.00f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector(  2.40f,  2.60f,  0.00f ), QAngle(  0.0f,   0.0f, 0.0f ),
	  Vector(  5.0f,   2.40f,  0.50f ), Vector( -13.0f, -5.5f, 5.5f ), false,
	  { 0.40f,  0.0f, 0.28f, 0.36f, 0.46f, false, 0.32f, 0.34f, 0.36f, 0.0f, Vector( 0.0f, 0.0f, 0.0f ) } },
};

static const HL2VRWeaponProfile_t s_DefaultWeaponProfile =
{
	"default",
	NULL,
	NULL, { NULL, NULL, NULL },
	Vector(  1.60f,  1.65f,  1.10f ), QAngle( 0.0f, 0.0f, 0.0f ),
	Vector(  0.00f,  0.00f,  0.00f ), QAngle( 0.0f, 0.0f, 0.0f ),
	Vector(  1.70f,  2.15f,  0.60f ), QAngle( 0.0f, 0.0f, 0.0f ),
	Vector( 10.0f,   1.65f,  2.20f ),
	Vector( -16.0f, -6.0f,   6.50f ),
	true,
	{ 0.76f, 0.0f, 0.14f, 0.34f, 0.62f, true, 0.40f, 0.42f, 0.42f, 0.0f, Vector( 0.0f, 0.0f, 0.0f ) }
};

static const char *GetWeaponLookupName( C_BaseCombatWeapon *pWeapon )
{
	if ( !pWeapon )
		return NULL;

	const char *pszName = pWeapon->GetName();
	if ( pszName && pszName[0] )
		return pszName;

	pszName = pWeapon->GetClassname();
	if ( pszName && pszName[0] )
		return pszName;

	return NULL;
}

static const HL2VRWeaponProfile_t &FindWeaponProfile( C_BaseCombatWeapon *pWeapon )
{
	const char *pszName = GetWeaponLookupName( pWeapon );
	if ( pszName )
	{
		const size_t nCount = sizeof( s_WeaponProfiles ) / sizeof( s_WeaponProfiles[0] );
		for ( size_t i = 0; i < nCount; ++i )
		{
			if ( V_stricmp( pszName, s_WeaponProfiles[i].pszName ) == 0 )
				return s_WeaponProfiles[i];
		}
	}
	return s_DefaultWeaponProfile;
}

// Cached live muzzle, scope, and all weapon attachments from the rendered 360-degree weapon
static bool s_bCachedWeaponMuzzleValid = false;
static int s_nCachedWeaponMuzzleFrame = -1;
static Vector s_vecCachedWeaponMuzzlePos( 0.0f, 0.0f, 0.0f );
static Vector s_vecCachedWeaponMuzzleDir( 1.0f, 0.0f, 0.0f );
static matrix3x4_t s_matCachedWeaponMuzzle;

static const int kMaxCachedWeaponAtts = 16;
static int s_nCachedWeaponAttCount = 0;
static int s_nCachedWeaponAttFrame = -1;
static char s_szCachedWeaponAttNames[kMaxCachedWeaponAtts][32];
static matrix3x4_t s_matCachedWeaponAtts[kMaxCachedWeaponAtts];

static bool s_bCachedScopeAttValid = false;
static int s_nCachedScopeAttFrame = -1;
static Vector s_vecCachedScopePos( 0.0f, 0.0f, 0.0f );
static Vector s_vecCachedScopeFwd( 1.0f, 0.0f, 0.0f );
static Vector s_vecCachedScopeRight( 0.0f, -1.0f, 0.0f );
static Vector s_vecCachedScopeUp( 0.0f, 0.0f, 1.0f );

bool HL2VRHands_GetActiveWeaponScopeAttachment(
	Vector &outPos,
	Vector &outFwd,
	Vector &outRight,
	Vector &outUp )
{
	if ( !s_bCachedScopeAttValid || !gpGlobals || ( gpGlobals->framecount - s_nCachedScopeAttFrame ) > 2 )
		return false;

	outPos = s_vecCachedScopePos;
	outFwd = s_vecCachedScopeFwd;
	outRight = s_vecCachedScopeRight;
	outUp = s_vecCachedScopeUp;
	return true;
}

bool HL2VRHands_GetActiveWeaponMuzzle( matrix3x4_t &outMatrix )
{
	if ( !UseVR() || !hl2vr_worldmodel_weapons.GetBool() )
		return false;

	if ( s_bCachedWeaponMuzzleValid && gpGlobals && ( gpGlobals->framecount - s_nCachedWeaponMuzzleFrame ) <= 2 )
	{
		outMatrix = s_matCachedWeaponMuzzle;
		return true;
	}

	Vector vecOrigin;
	QAngle angAim;
	if ( g_Hl2CoopVR.GetLastWorldHandAim( vecOrigin, angAim ) )
	{
		AngleMatrix( angAim, vecOrigin, outMatrix );
		return true;
	}

	return false;
}

bool HL2VRHands_GetActiveWeaponMuzzle( Vector &outPos, QAngle &outAngles )
{
	matrix3x4_t mat;
	if ( !HL2VRHands_GetActiveWeaponMuzzle( mat ) )
		return false;

	MatrixAngles( mat, outAngles, outPos );
	return true;
}

static const matrix3x4_t *FindCachedAttachmentMatrix( const char *pszName )
{
	if ( !pszName || !pszName[0] || !gpGlobals || ( gpGlobals->framecount - s_nCachedWeaponAttFrame ) > 2 )
		return NULL;

	for ( int i = 0; i < s_nCachedWeaponAttCount; ++i )
	{
		if ( V_stricmp( s_szCachedWeaponAttNames[i], pszName ) == 0 )
			return &s_matCachedWeaponAtts[i];
	}

	// Transparent alias mapping between stock v_physcannon attachments and HL2:VR vr_physcannon attachments
	static const char *const kAliases[][2] =
	{
		{ "core",   "muzzle"    },
		{ "fork1m", "prong_a_m" },
		{ "fork1t", "prong_a_t" },
		{ "fork2m", "prong_b_m" },
		{ "fork2t", "prong_b_t" },
		{ "fork3m", "prong_c_m" },
		{ "fork3t", "prong_c_t" },
		{ "1",      "shelleject" },
	};
	for ( size_t a = 0; a < sizeof( kAliases ) / sizeof( kAliases[0] ); ++a )
	{
		if ( V_stricmp( pszName, kAliases[a][0] ) == 0 )
		{
			for ( int i = 0; i < s_nCachedWeaponAttCount; ++i )
			{
				if ( V_stricmp( s_szCachedWeaponAttNames[i], kAliases[a][1] ) == 0 )
					return &s_matCachedWeaponAtts[i];
			}
		}
	}

	return NULL;
}

bool HL2VRHands_GetActiveWeaponAttachment( const char *pszAttachmentName, Vector &outPos, QAngle &outAngles )
{
	if ( !UseVR() || !hl2vr_worldmodel_weapons.GetBool() )
		return false;

	const matrix3x4_t *pMat = FindCachedAttachmentMatrix( pszAttachmentName );
	if ( pMat )
	{
		MatrixAngles( *pMat, outAngles, outPos );
		return true;
	}

	if ( !pszAttachmentName || V_stricmp( pszAttachmentName, "muzzle" ) == 0 || V_stricmp( pszAttachmentName, "core" ) == 0 )
	{
		return HL2VRHands_GetActiveWeaponMuzzle( outPos, outAngles );
	}

	return false;
}

bool HL2VRHands_GetActiveWeaponAttachment( int iAttachment, Vector &outPos, QAngle &outAngles )
{
	if ( !UseVR() || !hl2vr_worldmodel_weapons.GetBool() )
		return false;

	if ( iAttachment <= 1 )
		return HL2VRHands_GetActiveWeaponMuzzle( outPos, outAngles );

	if ( gpGlobals && ( gpGlobals->framecount - s_nCachedWeaponAttFrame ) <= 2 )
	{
		int idx = iAttachment - 1;
		if ( idx >= 0 && idx < s_nCachedWeaponAttCount )
		{
			MatrixAngles( s_matCachedWeaponAtts[idx], outAngles, outPos );
			return true;
		}
	}

	return HL2VRHands_GetActiveWeaponMuzzle( outPos, outAngles );
}

// Light procedural recoil for w_*.mdl weapons when firing
static float s_flWeaponRecoil = 0.0f;
static float s_flLastWeaponAttackTime = 0.0f;
static int s_nLastRecoilFrame = -1;

//-----------------------------------------------------------------------------
// Build the ValveBiped.Bip01_{L,R}_Hand bone matrix in world space.
//
// Verified from models/weapons/v_hands.mdl & w_pistol/w_smg1/w_shotgun/w_irifle:
// - Bone +X points wrist -> fingertips (along controller +X forward).
// - For L_Hand: +Z points toward thumb/index (controller +Z up), +Y back of hand (controller +Y left) -> roll 0 deg.
// - For R_Hand: -Z points toward thumb/index (controller +Z up), +Y back of hand (controller -Y right) -> roll 180 deg.
// - Shifting -2.5" along controller +X seats the palm/grip center directly on the VR controller grip.
//-----------------------------------------------------------------------------
static void BuildValveBipedHandMatrix(
	HL2VRHand_t hand,
	const VMatrix &worldFromHand,
	float flScale,
	matrix3x4_t &outBoneMat )
{
	const float flRoll = ( hand == HL2VR_HAND_RIGHT ) ? 180.0f : 0.0f;

	VMatrix matHandBasis;
	matHandBasis.SetupMatrixOrgAngles( Vector( -2.5f * flScale, 0.0f, 0.0f ), QAngle( 0.0f, 0.0f, flRoll ) );

	VMatrix matWorldHand = worldFromHand * matHandBasis;
	outBoneMat = matWorldHand.As3x4();

	if ( fabsf( flScale - 1.0f ) > 0.001f )
	{
		for ( int r = 0; r < 3; ++r )
		{
			outBoneMat[r][0] *= flScale;
			outBoneMat[r][1] *= flScale;
			outBoneMat[r][2] *= flScale;
		}
	}
}

CON_COMMAND( hl2vr_vm_info, "Print current VR weapon worldmodel/grip profile and live offset ConVars." )
{
	C_BasePlayer *pPlayer = C_BasePlayer::GetLocalPlayer();
	C_BaseCombatWeapon *pWeapon = pPlayer ? pPlayer->GetActiveWeapon() : NULL;
	const char *pszName = GetWeaponLookupName( pWeapon );
	const HL2VRWeaponProfile_t &prof = FindWeaponProfile( pWeapon );
	const char *pszWM = pWeapon ? pWeapon->GetWorldModel() : NULL;

	Msg( "[HL2CoopVR] Active weapon: %s (profile: %s, worldModel: %s, mode=%s)\n",
		pszName ? pszName : "<none>",
		prof.pszName,
		( pszWM && pszWM[0] ) ? pszWM : ( prof.pszFallbackWorldModel ? prof.pszFallbackWorldModel : "<none>" ),
		hl2vr_worldmodel_weapons.GetBool() ? "360-deg w_*.mdl" : "legacy v_*.mdl" );
	Msg( "  Bone-snap offset   : pos=(%.2f, %.2f, %.2f) ang=(%.2f, %.2f, %.2f)\n",
		prof.vecBonePosOffset.x, prof.vecBonePosOffset.y, prof.vecBonePosOffset.z,
		prof.angBoneOffset.x, prof.angBoneOffset.y, prof.angBoneOffset.z );
	Msg( "  Root-bone offset   : pos=(%.2f, %.2f, %.2f) ang=(%.2f, %.2f, %.2f)\n",
		prof.vecRootPosOffset.x, prof.vecRootPosOffset.y, prof.vecRootPosOffset.z,
		prof.angRootOffset.x, prof.angRootOffset.y, prof.angRootOffset.z );
	Msg( "  Live ConVar offset : pos=(%.2f, %.2f, %.2f) ang=(%.2f, %.2f, %.2f)\n",
		hl2vr_vm_offset_x.GetFloat(), hl2vr_vm_offset_y.GetFloat(), hl2vr_vm_offset_z.GetFloat(),
		hl2vr_vm_pitch.GetFloat(), hl2vr_vm_yaw.GetFloat(), hl2vr_vm_roll.GetFloat() );
}

//-----------------------------------------------------------------------------
// 1. Legacy ViewModel Alignment (used only when hl2vr_worldmodel_weapons 0)
//-----------------------------------------------------------------------------
void ComputeWeaponViewModelTransform(
	C_BaseCombatWeapon *pWeapon,
	const VMatrix &worldFromRightHand,
	Vector &outOrigin,
	QAngle &outAngles )
{
	const HL2VRWeaponProfile_t &prof = FindWeaponProfile( pWeapon );

	QAngle angLocalOffset(
		hl2vr_vm_pitch.GetFloat(),
		hl2vr_vm_yaw.GetFloat(),
		hl2vr_vm_roll.GetFloat() );

	VMatrix matWorldFromVM = worldFromRightHand;
	if ( fabsf( angLocalOffset.x ) > 0.001f ||
		 fabsf( angLocalOffset.y ) > 0.001f ||
		 fabsf( angLocalOffset.z ) > 0.001f )
	{
		VMatrix matLocalRot;
		matLocalRot.SetupMatrixOrgAngles( vec3_origin, angLocalOffset );
		matWorldFromVM = worldFromRightHand * matLocalRot;
	}

	MatrixAngles( matWorldFromVM.As3x4(), outAngles );

	Vector vFwd, vRight, vUp;
	AngleVectors( outAngles, &vFwd, &vRight, &vUp );

	const float ox = prof.vecLegacyVMOffset.x + hl2vr_vm_offset_x.GetFloat();
	const float oy = prof.vecLegacyVMOffset.y + hl2vr_vm_offset_y.GetFloat();
	const float oz = prof.vecLegacyVMOffset.z + hl2vr_vm_offset_z.GetFloat();

	outOrigin = worldFromRightHand.GetTranslation() + vFwd * ox + vRight * oy + vUp * oz;
}

//-----------------------------------------------------------------------------
// 2. Muzzle-Aligned Weapon Aim Ray (for iron-sight shooting & Esc menu pointer)
//-----------------------------------------------------------------------------
void ComputeWeaponAimRay(
	const VMatrix &worldFromRightHand,
	Vector &outStart,
	Vector &outDir,
	QAngle &outAngles,
	C_BaseCombatWeapon *pWeapon )
{
	if ( !pWeapon && engine && engine->IsInGame() )
	{
		C_BasePlayer *pPlayer = C_BasePlayer::GetLocalPlayer();
		if ( pPlayer && pPlayer->IsAlive() )
		{
			pWeapon = pPlayer->GetActiveWeapon();
		}
	}

	const HL2VRWeaponProfile_t &prof = FindWeaponProfile( pWeapon );

	QAngle angLocalOffset(
		hl2vr_vm_pitch.GetFloat(),
		hl2vr_vm_yaw.GetFloat(),
		hl2vr_vm_roll.GetFloat() );

	VMatrix matWorldFromAim = worldFromRightHand;
	if ( fabsf( angLocalOffset.x ) > 0.001f ||
		 fabsf( angLocalOffset.y ) > 0.001f ||
		 fabsf( angLocalOffset.z ) > 0.001f )
	{
		VMatrix matLocalRot;
		matLocalRot.SetupMatrixOrgAngles( vec3_origin, angLocalOffset );
		matWorldFromAim = worldFromRightHand * matLocalRot;
	}

	MatrixAngles( matWorldFromAim.As3x4(), outAngles );

	Vector vFwd, vRight, vUp;
	AngleVectors( outAngles, &vFwd, &vRight, &vUp );
	vFwd.NormalizeInPlace();
	outDir = vFwd;

	// If we have a fresh muzzle transform from the rendered 360-degree w_*.mdl, use its
	// exact barrel origin (and barrel direction when consistent with controller forward)
	// so bullets and the RPG laser dot track the physical iron sights 1:1.
	if ( pWeapon && hl2vr_worldmodel_weapons.GetBool() && s_bCachedWeaponMuzzleValid
		&& gpGlobals && ( gpGlobals->framecount - s_nCachedWeaponMuzzleFrame ) <= 2 )
	{
		outStart = s_vecCachedWeaponMuzzlePos;
		if ( s_vecCachedWeaponMuzzleDir.Dot( vFwd ) > 0.85f )
		{
			outDir = s_vecCachedWeaponMuzzleDir;
			VectorAngles( outDir, outAngles );
		}
		return;
	}

	Vector vecMuzzle = pWeapon ? prof.vecMuzzleOffset : Vector( 3.2f, 0.0f, 0.6f );
	outStart = worldFromRightHand.GetTranslation()
		+ vFwd * vecMuzzle.x
		+ vRight * vecMuzzle.y
		+ vUp * vecMuzzle.z;
}

//-----------------------------------------------------------------------------
// Laser Material Management (auto-cleaned on client shutdown)
//-----------------------------------------------------------------------------
class CHL2VRLaserMaterials : public CAutoGameSystem
{
public:
	CHL2VRLaserMaterials()
		: CAutoGameSystem( "CHL2VRLaserMaterials" )
	{
	}

	virtual void Shutdown() OVERRIDE
	{
		m_MatLaserWorld.Shutdown();
		m_MatLaserMenu.Shutdown();
	}

	IMaterial *GetLaserMaterial( bool bIgnoreZ )
	{
		if ( !materials )
			return NULL;

		CMaterialReference &ref = bIgnoreZ ? m_MatLaserMenu : m_MatLaserWorld;
		if ( !ref.IsValid() || ref->IsErrorMaterial() )
		{
			KeyValues *pKV = new KeyValues( "UnlitGeneric" );
			pKV->SetInt( "$vertexcolor", 1 );
			pKV->SetInt( "$vertexalpha", 1 );
			pKV->SetInt( "$translucent", 1 );
			pKV->SetInt( "$nocull", 1 );
			pKV->SetInt( "$nofog", 1 );
			pKV->SetInt( "$ignorez", bIgnoreZ ? 1 : 0 );
			ref.Init( bIgnoreZ ? "__hl2vr_laser_menu" : "__hl2vr_laser_world", pKV );

			if ( !ref.IsValid() || ref->IsErrorMaterial() )
			{
				ref.Init( "vgui/white", TEXTURE_GROUP_VGUI, false );
			}
		}
		return ( ref.IsValid() && !ref->IsErrorMaterial() ) ? (IMaterial *)ref : NULL;
	}

private:
	CMaterialReference m_MatLaserWorld;
	CMaterialReference m_MatLaserMenu;
};

static CHL2VRLaserMaterials s_VRLaserMaterials;

//-----------------------------------------------------------------------------
// HL2:VR exact finger pose quaternions (derived mathematically from
// player_hand_animation.mdl @hands_open / @hands_close; ValveBiped skeleton is
// identical to stock models/weapons/v_hands.mdl with max pos diff 0.00010").
// Layout: [hand: 0=L, 1=R][finger: 0=Thumb..4=Pinky][seg: 0..2][x, y, z, w]
//-----------------------------------------------------------------------------
static const float s_qHandsOpen[2][5][3][4] =
{
	// HL2VR_HAND_LEFT (@hands_open)
	{
		{ { -0.525203f, -0.161873f, -0.436089f, +0.712591f }, { -0.005863f, -0.041214f, -0.140754f, +0.989169f }, { +0.004347f, -0.040182f, -0.010097f, +0.999132f } },
		{ { +0.144807f, -0.169559f, +0.062665f, +0.972807f }, { +0.000099f, +0.002040f, +0.051969f, +0.998647f }, { +0.000099f, +0.001293f, +0.090001f, +0.995941f } },
		{ { +0.042146f, -0.040841f, +0.073463f, +0.995570f }, { -0.000150f, +0.002759f, +0.053705f, +0.998553f }, { -0.000089f, +0.001541f, +0.057606f, +0.998338f } },
		{ { -0.072917f, +0.084280f, +0.074492f, +0.990975f }, { +0.000000f, +0.000006f, +0.025064f, +0.999686f }, { +0.000002f, -0.000005f, +0.012597f, +0.999921f } },
		{ { -0.230989f, +0.238680f, +0.139621f, +0.932835f }, { +0.000107f, -0.033374f, +0.003251f, +0.999438f }, { -0.000003f, +0.000002f, -0.041763f, +0.999128f } },
	},
	// HL2VR_HAND_RIGHT (@hands_open)
	{
		{ { +0.525203f, +0.161873f, -0.436089f, +0.712591f }, { +0.005863f, +0.041214f, -0.140754f, +0.989169f }, { -0.004347f, +0.040181f, -0.010096f, +0.999132f } },
		{ { -0.144806f, +0.169559f, +0.062665f, +0.972807f }, { -0.000099f, -0.002041f, +0.051970f, +0.998647f }, { -0.000099f, -0.001291f, +0.090001f, +0.995941f } },
		{ { -0.042146f, +0.040842f, +0.073463f, +0.995570f }, { +0.000150f, -0.002759f, +0.053705f, +0.998553f }, { +0.000089f, -0.001540f, +0.057606f, +0.998338f } },
		{ { +0.072917f, -0.084279f, +0.074492f, +0.990975f }, { +0.000000f, +0.000004f, +0.025060f, +0.999686f }, { +0.000001f, -0.000004f, +0.012601f, +0.999921f } },
		{ { +0.230989f, -0.238680f, +0.139620f, +0.932836f }, { +0.000110f, -0.033373f, +0.003254f, +0.999438f }, { -0.000005f, +0.000002f, -0.041762f, +0.999128f } },
	}
};

static const float s_qHandsClose[2][5][3][4] =
{
	// HL2VR_HAND_LEFT (@hands_close)
	{
		{ { -0.472865f, +0.143499f, -0.314733f, +0.810401f }, { -0.043051f, +0.136000f, +0.087346f, +0.985911f }, { +0.058755f, -0.006044f, +0.523025f, +0.850269f } },
		{ { +0.119965f, -0.012411f, -0.697717f, +0.706149f }, { +0.028237f, +0.024008f, -0.795697f, +0.604560f }, { -0.000925f, +0.000909f, -0.862391f, +0.506242f } },
		{ { +0.071046f, -0.005707f, -0.672753f, +0.736426f }, { +0.020722f, +0.028415f, -0.861998f, +0.505691f }, { -0.001284f, +0.000858f, -0.931301f, +0.364247f } },
		{ { +0.012115f, +0.040492f, -0.704180f, +0.708763f }, { +0.037907f, +0.115291f, -0.718908f, +0.684428f }, { +0.000004f, -0.000001f, -0.953852f, +0.300278f } },
		{ { +0.130136f, -0.056010f, -0.681676f, +0.717806f }, { +0.128297f, -0.151086f, -0.747128f, +0.634438f }, { -0.000004f, -0.000002f, -0.908704f, +0.417441f } },
	},
	// HL2VR_HAND_RIGHT (@hands_close)
	{
		{ { +0.472865f, -0.143499f, -0.314733f, +0.810401f }, { +0.043051f, -0.136000f, +0.087346f, +0.985911f }, { -0.058755f, +0.006044f, +0.523025f, +0.850269f } },
		{ { -0.119552f, +0.011999f, -0.697725f, +0.706217f }, { +0.029471f, +0.022387f, -0.795741f, +0.604505f }, { -0.001816f, -0.001064f, -0.862388f, +0.506244f } },
		{ { -0.040639f, +0.019124f, -0.672385f, +0.738838f }, { -0.003439f, -0.002017f, -0.862753f, +0.505610f }, { -0.002081f, -0.000815f, -0.931297f, +0.364253f } },
		{ { -0.009832f, +0.018447f, -0.705098f, +0.708802f }, { -0.016728f, -0.015182f, -0.740299f, +0.671898f }, { -0.000002f, -0.000002f, -0.919170f, +0.393860f } },
		{ { +0.008328f, -0.002822f, -0.683854f, +0.729566f }, { -0.066674f, +0.078515f, -0.758195f, +0.643840f }, { -0.059098f, -0.012815f, -0.975483f, +0.211604f } },
	}
};

//-----------------------------------------------------------------------------
// Controller-space palm adjustments. Keep the weapon, muzzle and optics fixed.
// Bend the middle joints around the front edge before curling the fingertips.
enum GripShape { GRIP_TRIGGER, GRIP_SHAFT, GRIP_ROUND, GRIP_BOX };
struct GripFit
{
	const char *name;
	GripShape shape;
	float x, y, z, pitch;
	float bend;
	float indexPitch; // Degrees at the knuckle, positive raises the fingertip.
};

static const GripFit *FindGripFit( const HL2VRWeaponProfile_t &profile )
{
	static const GripFit fits[] = {
		//                            X      Y      Z    pitch   extra curl   index lift
		{ "weapon_pistol", GRIP_TRIGGER, -0.34f, 0.08f,-0.91f,  1.f, 0.00f, 0.f },
		{ "weapon_alyxgun",GRIP_TRIGGER, -0.18f, 0.10f,-0.35f,  0.f, 0.00f, 0.f },
		{ "weapon_357",    GRIP_TRIGGER, -0.09f, 0.08f, 0.12f,  1.f, 0.04f, -4.f },
		{ "weapon_smg1",   GRIP_TRIGGER,  0.15f, 0.06f, 0.30f,  0.f,-0.02f, 10.f },
		{ "weapon_ar2",    GRIP_TRIGGER, -0.18f, 0.10f, 0.26f, -3.f, 0.02f, 8.f },
		{ "weapon_shotgun",GRIP_TRIGGER, -0.24f, 0.07f,-0.66f,  0.f, 0.00f, -7.f },
		{ "weapon_crossbow",GRIP_TRIGGER,-0.27f, 0.14f,-0.90f,  0.f, 0.02f, 0.f },
		{ "weapon_rpg",    GRIP_TRIGGER, -0.18f, 0.19f,-0.75f,  0.f, 0.01f, 0.f },
		{ "weapon_physcannon",GRIP_SHAFT,-0.50f, 0.35f,-0.77f, 70.f,-0.04f, 0.f },
		{ "weapon_gravitygun",GRIP_SHAFT,-0.50f, 0.35f,-0.77f, 70.f,-0.04f, 0.f },
		{ "weapon_stunstick", GRIP_SHAFT,-1.81f, 0.13f,-0.26f, 14.f, 0.00f, 0.f },
		{ "weapon_crowbar",   GRIP_SHAFT,-0.12f, 0.00f, 0.00f,  0.f, 0.02f, 0.f },
		{ "weapon_frag",      GRIP_ROUND, 0.50f,-0.32f, 0.12f,  0.f, 0.00f, 0.f },
		{ "weapon_slam",      GRIP_BOX,   3.72f,-2.62f, 0.00f,  0.f, 0.00f, 0.f }
	};
	for ( int i = 0; i < ARRAYSIZE( fits ); ++i )
		if ( profile.pszName && !V_stricmp( profile.pszName, fits[i].name ) )
			return &fits[i];
	return NULL;
}

static float GripJointCurl( const GripFit &fit, int finger, int segment, float curl )
{
	if ( finger == 0 )
		return fit.shape == GRIP_BOX ? curl + 0.22f : curl;
	if ( finger == 1 && fit.shape == GRIP_TRIGGER )
	{
		// Keep the first phalanx outside the guard as the tip approaches the trigger.
		const float weight[] = { 0.63f, 1.23f, 0.72f };
		return curl * weight[segment];
	}
	// Rows: index to pinky. Columns: MCP, PIP and DIP.
	static const float handle[4][3] = {
		{ .45f,.69f,.41f }, { .39f,.67f,.40f },
		{ .43f,.74f,.41f }, { .50f,.62f,.26f }
	};
	static const float shaft[4][3] = {
		{ .54f,.80f,.49f }, { .56f,.78f,.44f },
		{ .59f,.84f,.44f }, { .63f,.80f,.37f }
	};
	static const float cup[4][3] = {
		{ .21f,.48f,.35f }, { .22f,.47f,.34f },
		{ .25f,.54f,.36f }, { .31f,.54f,.34f }
	};
	static const float box[4][3] = {
		{ .16f,.48f,.43f }, { .17f,.51f,.44f },
		{ .21f,.58f,.46f }, { .25f,.55f,.38f }
	};
	const float (*pose)[3] = fit.shape == GRIP_SHAFT ? shaft :
		fit.shape == GRIP_ROUND ? cup : fit.shape == GRIP_BOX ? box : handle;
	const float squeeze = finger == 1 ? ( curl - 0.45f ) * 0.18f : ( curl - 0.4f ) * 0.12f;
	return pose[finger-1][segment] + fit.bend + squeeze;
}

// Open animation spreads and hyperextends the digits. Rest between the animation
// endpoints, and limit distal flexion to avoid curling tips back through the palm.
// Keep a pointing index straight when the other fingers hold the grip.
static float FreeHandJointCurl( int finger, int segment, float input, float grip )
{
	static const float rest[5] = { 0.15f, 0.13f, 0.18f, 0.21f, 0.24f };
	static const float maxCurl[3] = { 0.91f, 0.83f, 0.56f };
	float relaxed = rest[finger];
	if ( finger == 1 )
		relaxed *= 1.0f - clamp( grip, 0.0f, 1.0f );
	const float closed = finger == 0 ? 0.87f : maxCurl[segment];
	return relaxed + ( closed - relaxed ) * clamp( input, 0.0f, 1.0f );
}

// Real 3D Bone-Isolated HEV Hand Renderable (models/weapons/v_hands.mdl)
//
// Isolates ValveBiped.Bip01_L_Hand (or R_Hand) + its 15 articulated finger
// bones, collapsing all torso/arm/other-hand bones to degenerate zero-scale
// matrices right at the wrist so genuine Valve HEV Mark V gloves render cleanly
// in 6DoF with live finger curl and full Source lighting.
//-----------------------------------------------------------------------------
class CVRHEVHandRenderable : public CDefaultClientRenderable
{
public:
	CVRHEVHandRenderable()
		: m_pModel( NULL )
		, m_eHand( HL2VR_HAND_LEFT )
		, m_flScale( 1.0f )
		, m_flThumbRollDeg( 0.0f )
		, m_flFingerSpreadDeg( 0.0f )
		, m_pGripFit( NULL )
		, m_bFreeHand( true )
	{
		m_vecOrigin.Init();
		m_angAngles.Init();
		SetIdentityMatrix( m_matHandBone );
		memset( &m_FingerCurl, 0, sizeof( m_FingerCurl ) );
	}

	void SetState(
		const model_t *pModel,
		HL2VRHand_t eHand,
		const matrix3x4_t &matHandBone,
		float flScale,
		const HL2VRFingerCurl_t &fingerCurl,
		float flThumbRollDeg,
		float flFingerSpreadDeg, const GripFit *pFit, bool bFreeHand = true )
	{
		m_pModel = pModel;
		m_eHand = eHand;
		m_matHandBone = matHandBone;
		m_flScale = flScale;
		m_FingerCurl = fingerCurl;
		m_flThumbRollDeg = flThumbRollDeg;
		m_flFingerSpreadDeg = flFingerSpreadDeg;
		m_pGripFit = pFit;
		m_bFreeHand = bFreeHand;
		MatrixAngles( m_matHandBone, m_angAngles, m_vecOrigin );
	}

	virtual const Vector &GetRenderOrigin( void ) OVERRIDE { return m_vecOrigin; }
	virtual const QAngle &GetRenderAngles( void ) OVERRIDE { return m_angAngles; }
	virtual const matrix3x4_t &RenderableToWorldTransform() OVERRIDE { return m_matHandBone; }
	virtual bool ShouldDraw( void ) OVERRIDE { return m_pModel != NULL; }
	virtual bool IsTransparent( void ) OVERRIDE { return false; }
	virtual const model_t *GetModel( void ) const OVERRIDE { return m_pModel; }

	virtual void GetRenderBounds( Vector &mins, Vector &maxs ) OVERRIDE
	{
		mins.Init( -16.0f, -16.0f, -16.0f );
		maxs.Init(  16.0f,  16.0f,  16.0f );
	}

	virtual bool SetupBones( matrix3x4_t *pBoneToWorldOut, int nMaxBones, int boneMask, float currentTime ) OVERRIDE
	{
		if ( !pBoneToWorldOut || nMaxBones <= 0 || !m_pModel || !modelinfo )
			return false;

		studiohdr_t *pHdr = modelinfo->GetStudiomodel( m_pModel );
		if ( !pHdr || pHdr->numbones <= 0 )
		{
			pBoneToWorldOut[0] = m_matHandBone;
			return true;
		}

		int nBones = pHdr->numbones;
		if ( nBones > nMaxBones )
			nBones = nMaxBones;
		if ( nBones > MAXSTUDIOBONES )
			nBones = MAXSTUDIOBONES;

		const char *pszTargetBone = ( m_eHand == HL2VR_HAND_LEFT )
			? "ValveBiped.Bip01_L_Hand"
			: "ValveBiped.Bip01_R_Hand";

		int nHandBone = -1;
		for ( int i = 0; i < nBones; ++i )
		{
			const mstudiobone_t *pBone = pHdr->pBone( i );
			if ( pBone && V_stricmp( pBone->pszName(), pszTargetBone ) == 0 )
			{
				nHandBone = i;
				break;
			}
		}

		// Fallback for custom single-hand models that do not carry ValveBiped hand bones
		if ( nHandBone < 0 )
		{
			for ( int i = 0; i < nBones; ++i )
			{
				const mstudiobone_t *pBone = pHdr->pBone( i );
				matrix3x4_t matLocal;
				QuaternionMatrix( pBone->quat, pBone->pos, matLocal );
				if ( pBone->parent >= 0 && pBone->parent < i )
					ConcatTransforms( pBoneToWorldOut[pBone->parent], matLocal, pBoneToWorldOut[i] );
				else
					ConcatTransforms( m_matHandBone, matLocal, pBoneToWorldOut[i] );
			}
			return true;
		}

		// The mounted HEV mesh weights its cuff to the forearm. Retain the
		// bind offset from this wrist without drawing the opposite sleeve.
		const int cuff = !V_stricmp( modelinfo->GetModelName( m_pModel ), kHEVGloves )
			? pHdr->pBone( nHandBone )->parent : -1;

		// Degenerate zero-scale matrix placed right at the wrist collapses torso/arms/other hand cleanly
		matrix3x4_t matZero;
		memset( &matZero, 0, sizeof( matZero ) );
		matZero[0][3] = m_vecOrigin.x;
		matZero[1][3] = m_vecOrigin.y;
		matZero[2][3] = m_vecOrigin.z;

		bool bInSubtree[MAXSTUDIOBONES];
		memset( bInSubtree, 0, sizeof( bInSubtree ) );

		for ( int i = 0; i < nBones; ++i )
		{
			const mstudiobone_t *pBone = pHdr->pBone( i );
			if ( i == nHandBone )
			{
				bInSubtree[i] = true;
				pBoneToWorldOut[i] = m_matHandBone;
			}
			else if ( pBone->parent >= 0 && pBone->parent < i && bInSubtree[pBone->parent] )
			{
				bInSubtree[i] = true;

				// Start from bind-pose local transform; finger bones override orientation via
				// HL2:VR hands_open -> hands_close QuaternionSlerp for a natural curved C-grip.
				matrix3x4_t matLocal;
				bool bLocalSet = false;

				const char *pszName = pBone->pszName();
				float flExtraPitchDeg = 0.0f;
				float flExtraRollDeg = 0.0f;
				if ( pszName )
				{
					const char *pF = V_stristr( pszName, "Finger" );
					if ( pF && pF[6] >= '0' && pF[6] <= '4' )
					{
						const int nFinger = pF[6] - '0';
						int nSeg = 0;
						if ( pF[7] == '1' )
							nSeg = 1;
						else if ( pF[7] == '2' )
							nSeg = 2;

						float c = 0.0f;
						switch ( nFinger )
						{
						case 0: c = m_FingerCurl.flThumb;  break;
						case 1: c = m_FingerCurl.flIndex;  break;
						case 2: c = m_FingerCurl.flMiddle; break;
						case 3: c = m_FingerCurl.flRing;   break;
						case 4: c = m_FingerCurl.flPinky;  break;
						default: break;
						}
						if ( m_pGripFit )
							c = GripJointCurl( *m_pGripFit, nFinger, nSeg, c );
						else if ( m_bFreeHand )
							c = FreeHandJointCurl( nFinger, nSeg, c, m_FingerCurl.flMiddle );
						c = clamp( c, 0.0f, 1.0f );

						const int hIdx = ( m_eHand == HL2VR_HAND_LEFT ) ? 0 : 1;
						const float *pOpen = s_qHandsOpen[hIdx][nFinger][nSeg];
						const float *pClose = s_qHandsClose[hIdx][nFinger][nSeg];
						Quaternion qOpen( pOpen[0], pOpen[1], pOpen[2], pOpen[3] );
						Quaternion qClose( pClose[0], pClose[1], pClose[2], pClose[3] );
						Quaternion qInterp;
						QuaternionSlerp( qOpen, qClose, c, qInterp );
						QuaternionMatrix( qInterp, pBone->pos, matLocal );
						bLocalSet = true;

						const float flSide = ( m_eHand == HL2VR_HAND_LEFT ) ? 1.0f : -1.0f;
						if ( nFinger == 0 && nSeg == 0 && fabsf( m_flThumbRollDeg ) > 0.05f )
						{
							flExtraRollDeg = m_flThumbRollDeg * ( -flSide );
						}
						else if ( nFinger >= 1 && nSeg == 0 && fabsf( m_flFingerSpreadDeg ) > 0.05f )
						{
							float flSpreadWeight = 0.0f;
							if ( nFinger == 1 )      flSpreadWeight =  1.0f;
							else if ( nFinger == 2 ) flSpreadWeight =  0.15f;
							else if ( nFinger == 3 ) flSpreadWeight = -0.55f;
							else if ( nFinger == 4 ) flSpreadWeight = -1.0f;
							flExtraPitchDeg = m_flFingerSpreadDeg * flSpreadWeight * ( -flSide );
						}
						if ( m_pGripFit && nFinger == 1 && nSeg == 0 )
							flExtraPitchDeg += m_pGripFit->indexPitch;
					}
				}

				if ( !bLocalSet )
				{
					QuaternionMatrix( pBone->quat, pBone->pos, matLocal );
				}

				if ( fabsf( flExtraPitchDeg ) > 0.05f || fabsf( flExtraRollDeg ) > 0.05f )
				{
					matrix3x4_t matCurl, matCombined;
					AngleMatrix( QAngle( flExtraPitchDeg, 0.0f, flExtraRollDeg ), matCurl );
					ConcatTransforms( matLocal, matCurl, matCombined );
					ConcatTransforms( pBoneToWorldOut[pBone->parent], matCombined, pBoneToWorldOut[i] );
				}
				else
				{
					ConcatTransforms( pBoneToWorldOut[pBone->parent], matLocal, pBoneToWorldOut[i] );
				}
			}
			else if ( i == cuff )
			{
				const mstudiobone_t *wrist = pHdr->pBone( nHandBone );
				matrix3x4_t local, inverse;
				QuaternionMatrix( wrist->quat, wrist->pos, local );
				MatrixInvert( local, inverse );
				ConcatTransforms( m_matHandBone, inverse, pBoneToWorldOut[i] );
			}
			else
			{
				pBoneToWorldOut[i] = matZero;
			}
		}

		return true;
	}

private:
	const model_t *m_pModel;
	HL2VRHand_t m_eHand;
	matrix3x4_t m_matHandBone;
	Vector m_vecOrigin;
	QAngle m_angAngles;
	float m_flScale;
	HL2VRFingerCurl_t m_FingerCurl;
	float m_flThumbRollDeg;
	float m_flFingerSpreadDeg;
	const GripFit *m_pGripFit;
	bool m_bFreeHand;
};

static CVRHEVHandRenderable s_VRHandRenderable[2];

// Smoothly interpolated right-hand weapon grip pose state (updated once per frame so L/R stereo eyes match 100%)
static bool s_bSmoothedRightPoseInit = false;
static int s_nLastRightPoseFrame = -1;
static HL2VRFingerCurl_t s_SmoothedRightCurl = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
static float s_flSmoothedRightThumbRoll = 0.0f;
static float s_flSmoothedRightSpread = 0.0f;

static void ComputeRightHandFingerPose(
	C_BaseCombatWeapon *pWeapon,
	bool bHoldingWeapon,
	HL2VRFingerCurl_t &outCurl,
	float &outThumbRollDeg,
	float &outSpreadDeg )
{
	const HL2VRFingerCurl_t &raw = g_Hl2CoopVRInput.GetFingerCurl( HL2VR_HAND_RIGHT );

	HL2VRFingerCurl_t targetCurl = raw;
	float flTargetThumbRoll = 0.0f;
	float flTargetSpread = 0.0f;

	if ( bHoldingWeapon && pWeapon && hl2vr_weapon_hand_pose.GetBool() )
	{
		const HL2VRWeaponProfile_t &prof = FindWeaponProfile( pWeapon );
		const HL2VRHandGripPose_t &gp = prof.gripPose;

		// The profile is the contact pose. Thumb input can relax it slightly.
		targetCurl.flThumb = gp.flThumbBase - 0.025f * ( 1.0f - clamp( raw.flThumb, 0.0f, 1.0f ) );
		flTargetThumbRoll = gp.flThumbRollDeg;
		flTargetSpread = gp.flFingerSpreadDeg;

		if ( gp.bLiveTriggerIndex )
		{
			// Live trigger discipline:
			//   raw.flIndex == 0.00 (off trigger) -> gp.flIndexRest (extended along receiver/guard)
			//   raw.flIndex == 0.35 (touching trigger) -> gp.flIndexTouch (resting on trigger)
			//   raw.flIndex 0.35..1.00 (pulling trigger) -> gp.flIndexTouch..gp.flIndexPull
			const float idxRaw = clamp( raw.flIndex, 0.0f, 1.0f );
			if ( idxRaw <= 0.35f )
			{
				const float t = idxRaw / 0.35f;
				targetCurl.flIndex = gp.flIndexRest + ( gp.flIndexTouch - gp.flIndexRest ) * t;
			}
			else
			{
				const float t = ( idxRaw - 0.35f ) / 0.65f;
				targetCurl.flIndex = gp.flIndexTouch + ( gp.flIndexPull - gp.flIndexTouch ) * t;
			}
		}
		else
		{
			// Melee fist or throwable cup grasp: firmly curled, tightening when trigger is pulled
			const float trigExtra = clamp( raw.flIndex, 0.0f, 1.0f );
			targetCurl.flIndex = clamp( gp.flIndexRest + ( gp.flIndexPull - gp.flIndexRest ) * trigExtra, 0.0f, 1.0f );
		}

		// Keep the fingers on the handle even when the grip doubles as Use.
		// A squeeze takes up the small resting clearance, never closes through the grip.
		const float flTension = gp.bLiveTriggerIndex ? 0.0f : clamp( raw.flIndex, 0.0f, 1.0f );
		const float flSlack = 0.018f * ( 1.0f - flTension );
		targetCurl.flMiddle = gp.flMiddleBase - flSlack * ( 1.0f - clamp( raw.flMiddle, 0.0f, 1.0f ) );
		targetCurl.flRing = gp.flRingBase - flSlack * ( 1.0f - clamp( raw.flRing, 0.0f, 1.0f ) );
		targetCurl.flPinky = gp.flPinkyBase - flSlack * ( 1.0f - clamp( raw.flPinky, 0.0f, 1.0f ) );
	}

	// Smoothly transition between weapons / armed <-> unarmed / menu once per frame (~16/s)
	const int nFrame = gpGlobals ? gpGlobals->framecount : 0;
	if ( !s_bSmoothedRightPoseInit )
	{
		s_bSmoothedRightPoseInit = true;
		s_nLastRightPoseFrame = nFrame;
		s_SmoothedRightCurl = targetCurl;
		s_flSmoothedRightThumbRoll = flTargetThumbRoll;
		s_flSmoothedRightSpread = flTargetSpread;
	}
	else if ( s_nLastRightPoseFrame != nFrame )
	{
		s_nLastRightPoseFrame = nFrame;
		const float dt = gpGlobals ? clamp( gpGlobals->frametime, 0.001f, 0.05f ) : 0.011f;
		const float alpha = 1.0f - expf( -16.0f * dt );

		s_SmoothedRightCurl.flThumb  += ( targetCurl.flThumb  - s_SmoothedRightCurl.flThumb  ) * alpha;
		s_SmoothedRightCurl.flIndex  += ( targetCurl.flIndex  - s_SmoothedRightCurl.flIndex  ) * alpha;
		s_SmoothedRightCurl.flMiddle += ( targetCurl.flMiddle - s_SmoothedRightCurl.flMiddle ) * alpha;
		s_SmoothedRightCurl.flRing   += ( targetCurl.flRing   - s_SmoothedRightCurl.flRing   ) * alpha;
		s_SmoothedRightCurl.flPinky  += ( targetCurl.flPinky  - s_SmoothedRightCurl.flPinky  ) * alpha;
		s_flSmoothedRightThumbRoll   += ( flTargetThumbRoll   - s_flSmoothedRightThumbRoll   ) * alpha;
		s_flSmoothedRightSpread      += ( flTargetSpread      - s_flSmoothedRightSpread      ) * alpha;
	}

	outCurl = s_SmoothedRightCurl;
	outThumbRollDeg = s_flSmoothedRightThumbRoll;
	outSpreadDeg = s_flSmoothedRightSpread;
}

// Cache only availability, never a studio pointer across level loads.
static int s_nMountedBareHands = -1;
static bool s_bMountedHEV = false;
static char s_szLastHandModel[MAX_PATH] = {};
static const model_t *GetVRHandModel()
{
	const char *path = hl2vr_hand_model.GetString();
	const char *stock = "models/weapons/v_hands.mdl";
	if ( !path || !path[0] || !V_stricmp( path, "auto" ) )
	{
		if ( s_nMountedBareHands < 0 && filesystem )
		{
			// Use a private alias. The base game already owns models/player.mdl.
			s_bMountedHEV = filesystem->FileExists( kHEVGloves, "GAME" )
				&& filesystem->FileExists( "models/hl2vr_hev/player.vvd", "GAME" )
				&& filesystem->FileExists( "models/hl2vr_hev/player.dx90.vtx", "GAME" )
				&& filesystem->FileExists( "materials/models/player/player.vmt", "GAME" )
				&& filesystem->FileExists( "materials/models/player/player_diffuse.vtf", "GAME" )
				&& filesystem->FileExists( "materials/models/player/player_normal.vtf", "GAME" );
			s_nMountedBareHands = filesystem->FileExists( "models/player_alt.mdl", "GAME" )
				&& filesystem->FileExists( "models/player_alt.vvd", "GAME" )
				&& filesystem->FileExists( "models/player_alt.dx90.vtx", "GAME" )
				&& filesystem->FileExists( "materials/models/player/player_alt.vmt", "GAME" )
				&& filesystem->FileExists( "materials/models/player/player_alt.vtf", "GAME" );
		}
		C_BasePlayer *player = C_BasePlayer::GetLocalPlayer();
		if ( player && player->IsSuitEquipped() )
			path = s_bMountedHEV ? kHEVGloves : stock;
		else
			path = player && s_nMountedBareHands == 1 ? "models/player_alt.mdl" : stock;
	}

	const model_t *model = modelinfo->FindOrLoadModel( path );
	if ( !model || modelinfo->GetModelType( model ) != mod_studio ||
		!V_stricmp( modelinfo->GetModelName( model ), "models/error.mdl" ) )
		model = modelinfo->FindOrLoadModel( stock );
	if ( model && modelinfo->GetModelType( model ) == mod_studio )
	{
		const char *actual = modelinfo->GetModelName( model );
		if ( actual && V_stricmp( actual, s_szLastHandModel ) )
		{
			V_strncpy( s_szLastHandModel, actual, sizeof( s_szLastHandModel ) );
			C_BasePlayer *local = C_BasePlayer::GetLocalPlayer();
			Msg( "[HL2VR] Hand model: %s (selected=%s, mounted=%d, suit=%d)\n",
				s_szLastHandModel, path, s_nMountedBareHands, local ? (int)local->IsSuitEquipped() : -1 );
		}
	}
	return model;
}

static void DrawRealHEVHand(
	HL2VRHand_t hand,
	const VMatrix &worldFromHand,
	C_BaseCombatWeapon *pWeapon,
	bool bHoldingWeapon,
	const matrix3x4_t *pOverrideHandBoneMat = NULL,
	matrix3x4_t *pOutHandBoneMat = NULL )
{
	const float freeScale = bHoldingWeapon ? 1.0f : clamp( hl2vr_free_hand_scale.GetFloat(), 0.7f, 1.3f );
	const float flScale = clamp( hl2vr_hand_scale.GetFloat() * freeScale, 0.5f, 2.0f );
	matrix3x4_t matHandBone;
	if ( pOverrideHandBoneMat )
	{
		matHandBone = *pOverrideHandBoneMat;
	}
	else
	{
		// At the centre of player_alt's palm the skin spans roughly -1.65..+0.57
		// along bone Y. Centre the volume on the grip, mirroring the wrist offset.
		const float side = hand == HL2VR_HAND_LEFT ? 1.0f : -1.0f;
		VMatrix trim;
		trim.SetupMatrixOrgAngles( Vector( hl2vr_palm_forward.GetFloat(),
			side * hl2vr_palm_outward.GetFloat() * flScale, hl2vr_palm_up.GetFloat() ), vec3_angle );
		BuildValveBipedHandMatrix( hand, worldFromHand * trim, flScale, matHandBone );
	}
	if ( pOutHandBoneMat )
	{
		*pOutHandBoneMat = matHandBone;
	}

	if ( !modelinfo || !modelrender )
		return;

	const model_t *pModel = GetVRHandModel();
	if ( !pModel || modelinfo->GetModelType( pModel ) != mod_studio )
		return;

	HL2VRFingerCurl_t fingerCurl;
	float flThumbRollDeg = 0.0f;
	float flSpreadDeg = 0.0f;

	if ( hand == HL2VR_HAND_RIGHT )
	{
		ComputeRightHandFingerPose( pWeapon, bHoldingWeapon, fingerCurl, flThumbRollDeg, flSpreadDeg );
	}
	else
	{
		// Left hand stays 100% free capacitive Quest Touch animation
		fingerCurl = g_Hl2CoopVRInput.GetFingerCurl( HL2VR_HAND_LEFT );
	}

	int idx = ( hand == HL2VR_HAND_LEFT ) ? 0 : 1;
	const GripFit *fit = hand == HL2VR_HAND_RIGHT && bHoldingWeapon && pWeapon && hl2vr_weapon_hand_pose.GetBool()
		? FindGripFit( FindWeaponProfile( pWeapon ) ) : NULL;
	if ( fit )
	{
		// Right wrist basis is rolled 180 degrees. Rotate about the palm, not the wrist.
		const Vector pivot( 3.9f, -1.5f, 0.0f );
		matrix3x4_t local, seated;
		// Keep the wrist neutral for the SLAM and hold the outer corner.
		const QAngle seatAngles( -fit->pitch, 0, 0 );
		AngleMatrix( seatAngles, local );
		Vector rotated;
		VectorRotate( pivot, local, rotated );
		MatrixSetColumn( pivot - rotated + Vector( fit->x, -fit->y, -fit->z ), 3, local );
		ConcatTransforms( matHandBone, local, seated );
		matHandBone = seated;
	}
	s_VRHandRenderable[idx].SetState( pModel, hand, matHandBone, flScale, fingerCurl, flThumbRollDeg, flSpreadDeg, fit, !bHoldingWeapon );

	ModelRenderInfo_t info;
	info.flags = STUDIO_RENDER;
	info.pRenderable = &s_VRHandRenderable[idx];
	info.instance = MODEL_INSTANCE_INVALID;
	info.entity_index = -1;
	info.pModel = pModel;
	info.origin = s_VRHandRenderable[idx].GetRenderOrigin();
	info.angles = s_VRHandRenderable[idx].GetRenderAngles();
	info.pModelToWorld = &s_VRHandRenderable[idx].RenderableToWorldTransform();
	info.skin = 0;
	info.body = 0;
	info.hitboxset = 0;

	modelrender->SetupLighting( info.origin );
	modelrender->DrawModelEx( info );
}

//-----------------------------------------------------------------------------
// Full 360-Degree World-Model Weapon Renderable (w_*.mdl seated in Right Hand)
//-----------------------------------------------------------------------------
class CVRWorldWeaponRenderable : public CDefaultClientRenderable
{
public:
	CVRWorldWeaponRenderable()
		: m_pModel( NULL )
		, m_bUseRHandBoneSnap( false )
		, m_nRHandBoneIdx( -1 )
		, m_bHasMuzzle( false )
		, m_bHasScope( false )
		, m_nCachedBoneCount( 0 )
		, m_pCachedHdr( NULL )
	{
		m_vecOrigin.Init();
		m_angAngles.Init();
		SetIdentityMatrix( m_matTarget );
		m_vecMuzzlePos.Init();
		m_vecMuzzleDir.Init( 1.0f, 0.0f, 0.0f );
		m_vecScopePos.Init();
		m_vecScopeFwd.Init( 1.0f, 0.0f, 0.0f );
		m_vecScopeRight.Init( 0.0f, -1.0f, 0.0f );
		m_vecScopeUp.Init( 0.0f, 0.0f, 1.0f );
	}

	void SetState(
		const model_t *pModel,
		const matrix3x4_t &matTarget,
		bool bUseRHandBoneSnap,
		int nRHandBoneIdx )
	{
		m_pModel = pModel;
		m_matTarget = matTarget;
		m_bUseRHandBoneSnap = bUseRHandBoneSnap;
		m_nRHandBoneIdx = nRHandBoneIdx;
		m_bHasMuzzle = false;
		m_bHasScope = false;
		m_nCachedBoneCount = 0;
		m_nCachedAttCount = 0;
		m_pCachedHdr = NULL;
		SetIdentityMatrix( m_matMuzzle );
		MatrixAngles( m_matTarget, m_angAngles, m_vecOrigin );
	}

	bool GetMuzzle( Vector &outPos, Vector &outDir, matrix3x4_t *pOutMat = NULL ) const
	{
		if ( !m_bHasMuzzle )
			return false;
		outPos = m_vecMuzzlePos;
		outDir = m_vecMuzzleDir;
		if ( pOutMat )
			*pOutMat = m_matMuzzle;
		return true;
	}

	int GetCachedAttachmentCount() const { return m_nCachedAttCount; }
	const char *GetCachedAttachmentName( int i ) const { return m_szCachedAttNames[i]; }
	const matrix3x4_t &GetCachedAttachmentMatrix( int i ) const { return m_matCachedAtts[i]; }

	bool GetScope( Vector &outPos, Vector &outFwd, Vector &outRight, Vector &outUp ) const
	{
		if ( !m_bHasScope )
			return false;
		outPos = m_vecScopePos;
		outFwd = m_vecScopeFwd;
		outRight = m_vecScopeRight;
		outUp = m_vecScopeUp;
		return true;
	}

	const matrix3x4_t *FindCachedBoneByName( const char *pszBoneName ) const
	{
		if ( !pszBoneName || !pszBoneName[0] || !m_pCachedHdr || m_nCachedBoneCount <= 0 )
			return NULL;
		for ( int i = 0; i < m_nCachedBoneCount; ++i )
		{
			const mstudiobone_t *pBone = m_pCachedHdr->pBone( i );
			if ( pBone && V_stricmp( pBone->pszName(), pszBoneName ) == 0 )
				return &m_CachedBones[i];
		}
		return NULL;
	}

	const matrix3x4_t &GetTargetMatrix() const { return m_matTarget; }

	virtual const Vector &GetRenderOrigin( void ) OVERRIDE { return m_vecOrigin; }
	virtual const QAngle &GetRenderAngles( void ) OVERRIDE { return m_angAngles; }
	virtual const matrix3x4_t &RenderableToWorldTransform() OVERRIDE { return m_matTarget; }
	virtual bool ShouldDraw( void ) OVERRIDE { return m_pModel != NULL; }
	virtual bool IsTransparent( void ) OVERRIDE { return false; }
	virtual const model_t *GetModel( void ) const OVERRIDE { return m_pModel; }

	virtual void GetRenderBounds( Vector &mins, Vector &maxs ) OVERRIDE
	{
		mins.Init( -48.0f, -48.0f, -48.0f );
		maxs.Init(  48.0f,  48.0f,  48.0f );
	}

	virtual bool SetupBones( matrix3x4_t *pBoneToWorldOut, int nMaxBones, int boneMask, float currentTime ) OVERRIDE
	{
		if ( !pBoneToWorldOut || nMaxBones <= 0 || !m_pModel || !modelinfo )
			return false;

		studiohdr_t *pHdr = modelinfo->GetStudiomodel( m_pModel );
		if ( !pHdr || pHdr->numbones <= 0 )
		{
			pBoneToWorldOut[0] = m_matTarget;
			return true;
		}

		int nBones = pHdr->numbones;
		if ( nBones > nMaxBones )
			nBones = nMaxBones;
		if ( nBones > MAXSTUDIOBONES )
			nBones = MAXSTUDIOBONES;

		if ( m_bUseRHandBoneSnap && m_nRHandBoneIdx >= 0 && m_nRHandBoneIdx < nBones )
		{
			// Bone-based w_*.mdl (pistol, smg1, shotgun, irifle, rocket_launcher, crowbar, stunbaton):
			// place ValveBiped.Bip01_R_Hand directly on the right HEV hand matrix and propagate children.
			for ( int i = 0; i < nBones; ++i )
			{
				const mstudiobone_t *pBone = pHdr->pBone( i );
				if ( i == m_nRHandBoneIdx )
				{
					pBoneToWorldOut[i] = m_matTarget;
				}
				else if ( pBone->parent >= 0 && pBone->parent < i )
				{
					matrix3x4_t matLocal;
					QuaternionMatrix( pBone->quat, pBone->pos, matLocal );
					ConcatTransforms( pBoneToWorldOut[pBone->parent], matLocal, pBoneToWorldOut[i] );
				}
				else
				{
					pBoneToWorldOut[i] = m_matTarget;
				}
			}
		}
		else
		{
			// Root-bone w_*.mdl (w_physics, w_357, w_crossbow, w_grenade, w_slam):
			// compute bind-pose boneToModel and premultiply by m_matTarget so
			// boneToWorld * poseToBone == m_matTarget (transforms model-space vertices directly).
			matrix3x4_t bindModel[MAXSTUDIOBONES];
			for ( int i = 0; i < nBones; ++i )
			{
				const mstudiobone_t *pBone = pHdr->pBone( i );
				matrix3x4_t matLocal;
				QuaternionMatrix( pBone->quat, pBone->pos, matLocal );
				if ( pBone->parent >= 0 && pBone->parent < i )
					ConcatTransforms( bindModel[pBone->parent], matLocal, bindModel[i] );
				else
					bindModel[i] = matLocal;

				ConcatTransforms( m_matTarget, bindModel[i], pBoneToWorldOut[i] );
			}
		}

		// Cache computed bone matrices so bone-merged HL2:VR subparts (slide/clip/foregrip/rebar) snap 1:1
		m_pCachedHdr = pHdr;
		m_nCachedBoneCount = nBones;
		for ( int i = 0; i < nBones; ++i )
		{
			m_CachedBones[i] = pBoneToWorldOut[i];
		}

		// Extract live "muzzle" (or Gravity Gun "core"), Crossbow "scope", and all weapon attachments in world space
		m_nCachedAttCount = 0;
		for ( int a = 0; a < pHdr->numlocalattachments; ++a )
		{
			const mstudioattachment_t *pAtt = pHdr->pLocalAttachment( a );
			if ( !pAtt )
				continue;
			const char *pszAttName = pAtt->pszName();
			if ( !pszAttName )
				continue;

			int boneIdx = pAtt->localbone;
			if ( boneIdx < 0 || boneIdx >= nBones )
				continue;

			matrix3x4_t worldAtt;
			ConcatTransforms( pBoneToWorldOut[boneIdx], pAtt->local, worldAtt );

			if ( m_nCachedAttCount < kMaxCachedWeaponAtts )
			{
				V_strncpy( m_szCachedAttNames[m_nCachedAttCount], pszAttName, sizeof( m_szCachedAttNames[0] ) );
				m_matCachedAtts[m_nCachedAttCount] = worldAtt;
				++m_nCachedAttCount;
			}

			if ( !m_bHasMuzzle && ( V_stricmp( pszAttName, "muzzle" ) == 0 || V_stricmp( pszAttName, "core" ) == 0 || V_stricmp( pszAttName, "rebar" ) == 0 ) )
			{
				m_matMuzzle = worldAtt;
				MatrixGetColumn( worldAtt, 3, m_vecMuzzlePos );
				MatrixGetColumn( worldAtt, 0, m_vecMuzzleDir );
				m_vecMuzzleDir.NormalizeInPlace();
				m_bHasMuzzle = true;
			}
			else if ( !m_bHasScope && V_stricmp( pszAttName, "scope" ) == 0 )
			{
				Vector vLeft;
				MatrixGetColumn( worldAtt, 3, m_vecScopePos );
				MatrixGetColumn( worldAtt, 0, m_vecScopeFwd );
				MatrixGetColumn( worldAtt, 1, vLeft );
				MatrixGetColumn( worldAtt, 2, m_vecScopeUp );
				m_vecScopeFwd.NormalizeInPlace();
				m_vecScopeRight = -vLeft;
				m_vecScopeRight.NormalizeInPlace();
				m_vecScopeUp.NormalizeInPlace();
				m_bHasScope = true;
			}
		}

		return true;
	}

private:
	const model_t *m_pModel;
	matrix3x4_t m_matTarget;
	Vector m_vecOrigin;
	QAngle m_angAngles;
	bool m_bUseRHandBoneSnap;
	int m_nRHandBoneIdx;
	bool m_bHasMuzzle;
	Vector m_vecMuzzlePos;
	Vector m_vecMuzzleDir;
	matrix3x4_t m_matMuzzle;
	bool m_bHasScope;
	Vector m_vecScopePos;
	Vector m_vecScopeFwd;
	Vector m_vecScopeRight;
	Vector m_vecScopeUp;
	int m_nCachedBoneCount;
	studiohdr_t *m_pCachedHdr;
	matrix3x4_t m_CachedBones[MAXSTUDIOBONES];
	int m_nCachedAttCount;
	char m_szCachedAttNames[kMaxCachedWeaponAtts][32];
	matrix3x4_t m_matCachedAtts[kMaxCachedWeaponAtts];
};

static CVRWorldWeaponRenderable s_VRWorldWeaponRenderable;

//-----------------------------------------------------------------------------
// Bone-Merged Subpart Renderable for HD HL2:VR Weapons (slide/clip/foregrip/rebar)
//-----------------------------------------------------------------------------
class CVRWeaponSubpartRenderable : public CDefaultClientRenderable
{
public:
	CVRWeaponSubpartRenderable()
		: m_pModel( NULL )
		, m_pParent( NULL )
	{
		m_vecOrigin.Init();
		m_angAngles.Init();
		SetIdentityMatrix( m_matWorld );
	}

	void SetState( const model_t *pModel, const CVRWorldWeaponRenderable *pParent )
	{
		m_pModel = pModel;
		m_pParent = pParent;
		if ( pParent )
		{
			m_matWorld = pParent->GetTargetMatrix();
			MatrixAngles( m_matWorld, m_angAngles, m_vecOrigin );
		}
	}

	virtual const Vector &GetRenderOrigin( void ) OVERRIDE { return m_vecOrigin; }
	virtual const QAngle &GetRenderAngles( void ) OVERRIDE { return m_angAngles; }
	virtual const matrix3x4_t &RenderableToWorldTransform() OVERRIDE { return m_matWorld; }
	virtual bool ShouldDraw( void ) OVERRIDE { return m_pModel != NULL && m_pParent != NULL; }
	virtual bool IsTransparent( void ) OVERRIDE { return false; }
	virtual const model_t *GetModel( void ) const OVERRIDE { return m_pModel; }

	virtual void GetRenderBounds( Vector &mins, Vector &maxs ) OVERRIDE
	{
		mins.Init( -48.0f, -48.0f, -48.0f );
		maxs.Init(  48.0f,  48.0f,  48.0f );
	}

	virtual bool SetupBones( matrix3x4_t *pBoneToWorldOut, int nMaxBones, int boneMask, float currentTime ) OVERRIDE
	{
		if ( !pBoneToWorldOut || nMaxBones <= 0 || !m_pModel || !m_pParent || !modelinfo )
			return false;

		studiohdr_t *pHdr = modelinfo->GetStudiomodel( m_pModel );
		if ( !pHdr || pHdr->numbones <= 0 )
		{
			pBoneToWorldOut[0] = m_matWorld;
			return true;
		}

		int nBones = pHdr->numbones;
		if ( nBones > nMaxBones )
			nBones = nMaxBones;
		if ( nBones > MAXSTUDIOBONES )
			nBones = MAXSTUDIOBONES;

		for ( int i = 0; i < nBones; ++i )
		{
			const mstudiobone_t *pBone = pHdr->pBone( i );
			const matrix3x4_t *pMerged = pBone ? m_pParent->FindCachedBoneByName( pBone->pszName() ) : NULL;
			if ( pMerged )
			{
				pBoneToWorldOut[i] = *pMerged;
			}
			else if ( pBone && pBone->parent >= 0 && pBone->parent < i )
			{
				matrix3x4_t matLocal;
				QuaternionMatrix( pBone->quat, pBone->pos, matLocal );
				ConcatTransforms( pBoneToWorldOut[pBone->parent], matLocal, pBoneToWorldOut[i] );
			}
			else
			{
				matrix3x4_t matLocal;
				if ( pBone )
					QuaternionMatrix( pBone->quat, pBone->pos, matLocal );
				else
					SetIdentityMatrix( matLocal );
				ConcatTransforms( m_matWorld, matLocal, pBoneToWorldOut[i] );
			}
		}

		return true;
	}

private:
	const model_t *m_pModel;
	const CVRWorldWeaponRenderable *m_pParent;
	matrix3x4_t m_matWorld;
	Vector m_vecOrigin;
	QAngle m_angAngles;
};

static CVRWeaponSubpartRenderable s_VRWeaponSubpartRenderable;

static bool ComputeModelGripAttachmentMatrix( studiohdr_t *pHdr, matrix3x4_t &outGripInModel )
{
	if ( !pHdr || pHdr->numbones <= 0 || pHdr->numlocalattachments <= 0 )
		return false;

	int nBones = pHdr->numbones;
	if ( nBones > MAXSTUDIOBONES )
		nBones = MAXSTUDIOBONES;

	matrix3x4_t bindModel[MAXSTUDIOBONES];
	for ( int i = 0; i < nBones; ++i )
	{
		const mstudiobone_t *pBone = pHdr->pBone( i );
		matrix3x4_t matLocal;
		QuaternionMatrix( pBone->quat, pBone->pos, matLocal );
		if ( pBone->parent >= 0 && pBone->parent < i )
			ConcatTransforms( bindModel[pBone->parent], matLocal, bindModel[i] );
		else
			bindModel[i] = matLocal;
	}

	for ( int a = 0; a < pHdr->numlocalattachments; ++a )
	{
		const mstudioattachment_t *pAtt = pHdr->pLocalAttachment( a );
		if ( !pAtt || !pAtt->pszName() )
			continue;
		if ( V_stricmp( pAtt->pszName(), "grip" ) == 0 )
		{
			if ( pAtt->localbone >= 0 && pAtt->localbone < nBones )
			{
				ConcatTransforms( bindModel[pAtt->localbone], pAtt->local, outGripInModel );
				return true;
			}
		}
	}

	return false;
}

struct VRPreparedWeapon_t
{
	const model_t *pModel;
	const HL2VRWeaponProfile_t *pProfile;
	matrix3x4_t matTarget;
	matrix3x4_t matSeatedHandBone;
	bool bUseRHandBoneSnap;
	bool bUseHL2VRModel;
	int nRHandBoneIdx;
};

static bool PrepareVRWorldModelWeapon(
	C_BaseCombatWeapon *pWeapon,
	const VMatrix &worldFromRightHand,
	VRPreparedWeapon_t &outPrep )
{
	memset( &outPrep, 0, sizeof( outPrep ) );
	outPrep.nRHandBoneIdx = -1;

	if ( !pWeapon || !modelinfo || !modelrender )
		return false;

	const HL2VRWeaponProfile_t &prof = FindWeaponProfile( pWeapon );
	outPrep.pProfile = &prof;

	// Update subtle procedural recoil kickback once per frame when weapon fires
	if ( gpGlobals && s_nLastRecoilFrame != gpGlobals->framecount )
	{
		s_nLastRecoilFrame = gpGlobals->framecount;
		if ( pWeapon->m_flNextPrimaryAttack > s_flLastWeaponAttackTime + 0.01f && pWeapon->m_flNextPrimaryAttack > gpGlobals->curtime )
		{
			s_flLastWeaponAttackTime = pWeapon->m_flNextPrimaryAttack;
			s_flWeaponRecoil = clamp( s_flWeaponRecoil + 1.0f, 0.0f, 1.5f );
		}
		else
		{
			float dt = clamp( gpGlobals->frametime, 0.0f, 0.05f );
			s_flWeaponRecoil = Max( 0.0f, s_flWeaponRecoil - dt * 7.5f );
		}
	}

	const float flHandScale = clamp( hl2vr_hand_scale.GetFloat(), 0.5f, 2.0f );

	// Apply recoil once about the wrist so the relative grip stays rigid.
	VMatrix matRecoil;
	matRecoil.SetupMatrixOrgAngles( Vector( -s_flWeaponRecoil * 0.85f, 0.0f, 0.0f ), QAngle( -s_flWeaponRecoil * 4.5f, 0.0f, 0.0f ) );
	const VMatrix matRecoilWorld = worldFromRightHand * matRecoil;

	// Priority 1: Optional HD 360-degree HL2:VR Mod weapon models (models/weapons/vr_*.mdl)
	// mounted from AppID 658920, aligned via their exact "grip" attachment into the curled right HEV palm.
	if ( hl2vr_use_hl2vr_models.GetBool() && prof.pszHL2VRModel && prof.pszHL2VRModel[0]
		&& filesystem && filesystem->FileExists( prof.pszHL2VRModel, "GAME" ) )
	{
		const model_t *pHDModel = modelinfo->FindOrLoadModel( prof.pszHL2VRModel );
		studiohdr_t *pHDHdr = ( pHDModel && modelinfo->GetModelType( pHDModel ) == mod_studio )
			? modelinfo->GetStudiomodel( pHDModel ) : NULL;

		matrix3x4_t matGripInModel;
		if ( pHDHdr && ComputeModelGripAttachmentMatrix( pHDHdr, matGripInModel ) )
		{
			matrix3x4_t matModelFromGrip;
			MatrixInvert( matGripInModel, matModelFromGrip );

			const Vector vecGripPos(
				prof.vecHL2VRGripOffset.x + hl2vr_vm_offset_x.GetFloat(),
				prof.vecHL2VRGripOffset.y + hl2vr_vm_offset_y.GetFloat(),
				prof.vecHL2VRGripOffset.z + hl2vr_vm_offset_z.GetFloat() );
			const QAngle angGripRot(
				prof.angHL2VROffset.x + hl2vr_vm_pitch.GetFloat(),
				prof.angHL2VROffset.y + hl2vr_vm_yaw.GetFloat(),
				prof.angHL2VROffset.z + hl2vr_vm_roll.GetFloat() );

			VMatrix matLocalGrip;
			matLocalGrip.SetupMatrixOrgAngles( vecGripPos, angGripRot );
			VMatrix matWorldFromGrip = matRecoilWorld * matLocalGrip;

			ConcatTransforms( matWorldFromGrip.As3x4(), matModelFromGrip, outPrep.matTarget );

			// For vr_crossbow.mdl, cache the exact rear optical eyepiece center in world space
			// (verified against vr_crossbow_rtscope / vr_crossbow_lens rear lip: grip (-4.42, -0.065, +6.201), radius ~1.90")
			if ( V_stristr( prof.pszHL2VRModel, "vr_crossbow" ) != NULL )
			{
				Vector vFwd, vLeft, vUp;
				MatrixGetColumn( matWorldFromGrip.As3x4(), 0, vFwd );
				MatrixGetColumn( matWorldFromGrip.As3x4(), 1, vLeft );
				MatrixGetColumn( matWorldFromGrip.As3x4(), 2, vUp );
				vFwd.NormalizeInPlace();
				vLeft.NormalizeInPlace();
				vUp.NormalizeInPlace();

				s_bCachedScopeAttValid = true;
				s_nCachedScopeAttFrame = gpGlobals ? gpGlobals->framecount : 0;
				s_vecCachedScopePos = matWorldFromGrip.GetTranslation() + vFwd * ( -4.42f ) + vLeft * ( -0.065f ) + vUp * 6.201f;
				s_vecCachedScopeFwd = vFwd;
				s_vecCachedScopeRight = -vLeft;
				s_vecCachedScopeUp = vUp;
			}

			BuildValveBipedHandMatrix( HL2VR_HAND_RIGHT, matRecoilWorld, flHandScale, outPrep.matSeatedHandBone );

			outPrep.pModel = pHDModel;
			outPrep.bUseRHandBoneSnap = false;
			outPrep.bUseHL2VRModel = true;
			outPrep.nRHandBoneIdx = -1;
			return true;
		}
	}

	// Priority 2 / 3: Client-only models/vr_weapons/<basename> override or stock w_*.mdl
	const char *pszWorldModel = pWeapon->GetWorldModel();
	if ( !pszWorldModel || !pszWorldModel[0] )
		pszWorldModel = prof.pszFallbackWorldModel;
	if ( !pszWorldModel || !pszWorldModel[0] )
		return false;

	char szVROverride[MAX_PATH];
	const char *pszBaseName = V_UnqualifiedFileName( pszWorldModel );
	if ( pszBaseName && pszBaseName[0] && filesystem )
	{
		V_snprintf( szVROverride, sizeof( szVROverride ), "models/vr_weapons/%s", pszBaseName );
		if ( filesystem->FileExists( szVROverride, "GAME" ) )
		{
			pszWorldModel = szVROverride;
		}
	}

	const model_t *pModel = modelinfo->FindOrLoadModel( pszWorldModel );
	if ( !pModel || modelinfo->GetModelType( pModel ) != mod_studio )
		return false;

	studiohdr_t *pHdr = modelinfo->GetStudiomodel( pModel );
	if ( !pHdr )
		return false;

	// Determine whether this w_*.mdl uses ValveBiped.Bip01_R_Hand as its grip/ancestor bone
	int nRHandBoneIdx = -1;
	bool bUseRHandBoneSnap = false;
	for ( int i = 0; i < pHdr->numbones; ++i )
	{
		const mstudiobone_t *pBone = pHdr->pBone( i );
		if ( pBone && V_stricmp( pBone->pszName(), "ValveBiped.Bip01_R_Hand" ) == 0 )
		{
			nRHandBoneIdx = i;
			break;
		}
	}
	if ( nRHandBoneIdx >= 0 )
	{
		if ( pHdr->numbones == 1 || nRHandBoneIdx == 0 )
		{
			bUseRHandBoneSnap = true;
		}
		else
		{
			for ( int i = 0; i < pHdr->numbones; ++i )
			{
				if ( pHdr->pBone( i )->parent == nRHandBoneIdx )
				{
					bUseRHandBoneSnap = true;
					break;
				}
			}
		}
	}

	// Select bone-snapped vs root-bone profile offsets based on the actual mounted w_*.mdl
	const Vector &vecBasePos = bUseRHandBoneSnap ? prof.vecBonePosOffset : prof.vecRootPosOffset;
	const QAngle &angBaseRot = bUseRHandBoneSnap ? prof.angBoneOffset : prof.angRootOffset;

	// Apply live user ConVar offsets + subtle recoil kickback in controller space
	const Vector vecUserPos(
		vecBasePos.x + hl2vr_vm_offset_x.GetFloat(),
		vecBasePos.y + hl2vr_vm_offset_y.GetFloat(),
		vecBasePos.z + hl2vr_vm_offset_z.GetFloat() );
	const QAngle angUserRot(
		angBaseRot.x + hl2vr_vm_pitch.GetFloat(),
		angBaseRot.y + hl2vr_vm_yaw.GetFloat(),
		angBaseRot.z + hl2vr_vm_roll.GetFloat() );

	if ( bUseRHandBoneSnap )
	{
		// Compute shared ValveBiped.Bip01_R_Hand matrix so BOTH weapon and Right HEV glove stay locked 1:1
		VMatrix matCtrlTweak;
		matCtrlTweak.SetupMatrixOrgAngles( vecUserPos, angUserRot );
		VMatrix matAdjustedHand = matRecoilWorld * matCtrlTweak;
		BuildValveBipedHandMatrix( HL2VR_HAND_RIGHT, matAdjustedHand, flHandScale, outPrep.matTarget );

		// Apply optional fine hand-to-handle seating offset (keeps palm flush against SMG/AR2/Shotgun/RPG grips)
		const Vector &seatOff = prof.gripPose.vecHandSeatOffset;
		if ( hl2vr_weapon_hand_pose.GetBool() && seatOff.LengthSqr() > 1e-4f )
		{
			VMatrix matSeat;
			matSeat.SetupMatrixOrgAngles( seatOff, vec3_angle );
			VMatrix matSeatedHand = matAdjustedHand * matSeat;
			BuildValveBipedHandMatrix( HL2VR_HAND_RIGHT, matSeatedHand, flHandScale, outPrep.matSeatedHandBone );
		}
		else
		{
			outPrep.matSeatedHandBone = outPrep.matTarget;
		}
	}
	else
	{
		// Root-bone w_*.mdl: orient model-space geometry directly into curled right HEV palm pocket
		VMatrix matLocal;
		matLocal.SetupMatrixOrgAngles( vecUserPos, angUserRot );
		VMatrix matWorld = matRecoilWorld * matLocal;
		outPrep.matTarget = matWorld.As3x4();

		BuildValveBipedHandMatrix( HL2VR_HAND_RIGHT, matRecoilWorld, flHandScale, outPrep.matSeatedHandBone );
	}

	outPrep.pModel = pModel;
	outPrep.bUseRHandBoneSnap = bUseRHandBoneSnap;
	outPrep.bUseHL2VRModel = false;
	outPrep.nRHandBoneIdx = nRHandBoneIdx;
	return true;
}

static bool DrawPreparedVRWorldModelWeapon(
	C_BaseCombatWeapon *pWeapon,
	const VRPreparedWeapon_t &prep )
{
	if ( !pWeapon || !prep.pModel || !modelrender )
		return false;

	s_VRWorldWeaponRenderable.SetState( prep.pModel, prep.matTarget, prep.bUseRHandBoneSnap, prep.nRHandBoneIdx );

	ModelRenderInfo_t info;
	info.flags = STUDIO_RENDER;
	info.pRenderable = &s_VRWorldWeaponRenderable;
	info.instance = MODEL_INSTANCE_INVALID;
	info.entity_index = -1;
	info.pModel = prep.pModel;
	info.origin = s_VRWorldWeaponRenderable.GetRenderOrigin();
	info.angles = s_VRWorldWeaponRenderable.GetRenderAngles();
	info.pModelToWorld = &s_VRWorldWeaponRenderable.RenderableToWorldTransform();
	info.skin = pWeapon->m_nSkin;
	info.body = pWeapon->m_nBody;
	info.hitboxset = 0;

	modelrender->SetupLighting( info.origin );
	modelrender->DrawModelEx( info );

	const int nFrame = gpGlobals ? gpGlobals->framecount : 0;

	Vector muzzlePos, muzzleDir;
	matrix3x4_t muzzleMat;
	if ( s_VRWorldWeaponRenderable.GetMuzzle( muzzlePos, muzzleDir, &muzzleMat ) )
	{
		s_bCachedWeaponMuzzleValid = true;
		s_nCachedWeaponMuzzleFrame = nFrame;
		s_vecCachedWeaponMuzzlePos = muzzlePos;
		s_vecCachedWeaponMuzzleDir = muzzleDir;
		s_matCachedWeaponMuzzle = muzzleMat;
	}

	s_nCachedWeaponAttCount = s_VRWorldWeaponRenderable.GetCachedAttachmentCount();
	s_nCachedWeaponAttFrame = nFrame;
	for ( int i = 0; i < s_nCachedWeaponAttCount; ++i )
	{
		V_strncpy( s_szCachedWeaponAttNames[i], s_VRWorldWeaponRenderable.GetCachedAttachmentName( i ), sizeof( s_szCachedWeaponAttNames[0] ) );
		s_matCachedWeaponAtts[i] = s_VRWorldWeaponRenderable.GetCachedAttachmentMatrix( i );
	}

	if ( !prep.bUseHL2VRModel )
	{
		Vector scopePos, scopeFwd, scopeRight, scopeUp;
		if ( s_VRWorldWeaponRenderable.GetScope( scopePos, scopeFwd, scopeRight, scopeUp ) )
		{
			s_bCachedScopeAttValid = true;
			s_nCachedScopeAttFrame = gpGlobals ? gpGlobals->framecount : 0;
			s_vecCachedScopePos = scopePos;
			s_vecCachedScopeFwd = scopeFwd;
			s_vecCachedScopeRight = scopeRight;
			s_vecCachedScopeUp = scopeUp;
		}
	}

	// Render any bone-merged subparts for HD HL2:VR weapons (pistol slide/clip, SMG foregrip/clip/charging handle, shotgun pump, grenade lever/pin, crossbow rebar)
	if ( prep.bUseHL2VRModel && prep.pProfile && modelinfo && filesystem )
	{
		for ( int s = 0; s < 3; ++s )
		{
			const char *pszSub = prep.pProfile->pszHL2VRSubparts[s];
			if ( !pszSub || !pszSub[0] || !filesystem->FileExists( pszSub, "GAME" ) )
				continue;

			const model_t *pSubModel = modelinfo->FindOrLoadModel( pszSub );
			if ( !pSubModel || modelinfo->GetModelType( pSubModel ) != mod_studio )
				continue;

			s_VRWeaponSubpartRenderable.SetState( pSubModel, &s_VRWorldWeaponRenderable );

			ModelRenderInfo_t subInfo;
			subInfo.flags = STUDIO_RENDER;
			subInfo.pRenderable = &s_VRWeaponSubpartRenderable;
			subInfo.instance = MODEL_INSTANCE_INVALID;
			subInfo.entity_index = -1;
			subInfo.pModel = pSubModel;
			subInfo.origin = s_VRWeaponSubpartRenderable.GetRenderOrigin();
			subInfo.angles = s_VRWeaponSubpartRenderable.GetRenderAngles();
			subInfo.pModelToWorld = &s_VRWeaponSubpartRenderable.RenderableToWorldTransform();
			subInfo.skin = 0;
			subInfo.body = 0;
			subInfo.hitboxset = 0;

			modelrender->DrawModelEx( subInfo );
		}
	}

	return true;
}

//-----------------------------------------------------------------------------
// 3D Laser Pointer (Cyan for 3D Esc/VGUI menus; optional red in gameplay if hl2vr_laser_sight > 0)
//-----------------------------------------------------------------------------
static void RenderLaserBeamAndDot(
	IMatRenderContext *pRenderContext,
	const Vector &eyeOrigin,
	const Vector &vecStart,
	const Vector &vecEnd,
	const Vector &vecHitNormal,
	bool bDrawHitDot,
	bool bMenuMode,
	bool bTargetHighlight )
{
	IMaterial *pLaserMat = s_VRLaserMaterials.GetLaserMaterial( bMenuMode );
	if ( !pLaserMat )
		return;

	Vector vecDelta = vecEnd - vecStart;
	float flLen = vecDelta.Length();
	if ( flLen < 0.25f )
		return;

	Vector vecDir = vecDelta / flLen;
	Vector vecMid = ( vecStart + vecEnd ) * 0.5f;
	Vector vecToEye = eyeOrigin - vecMid;
	Vector vecSide = CrossProduct( vecDir, vecToEye );
	if ( vecSide.LengthSqr() < 1e-6f )
	{
		vecSide = CrossProduct( vecDir, Vector( 0.0f, 0.0f, 1.0f ) );
		if ( vecSide.LengthSqr() < 1e-6f )
			vecSide.Init( 0.0f, 1.0f, 0.0f );
	}
	vecSide.NormalizeInPlace();

	const float flBaseWidth = clamp( hl2vr_laser_width.GetFloat(), 0.05f, 2.0f );
	const float flOuterHalfW = flBaseWidth * ( bMenuMode ? 0.65f : 0.55f );
	const float flInnerHalfW = flBaseWidth * 0.20f;

	unsigned char outerR, outerG, outerB, outerA;
	unsigned char innerR, innerG, innerB, innerA;
	unsigned char dotOuterR, dotOuterG, dotOuterB, dotOuterA;

	if ( bMenuMode )
	{
		outerR = 0;   outerG = 205; outerB = 255; outerA = 175;
		innerR = 215; innerG = 250; innerB = 255; innerA = 250;
		dotOuterR = 40; dotOuterG = 230; dotOuterB = 255; dotOuterA = 255;
	}
	else if ( bTargetHighlight )
	{
		outerR = 255; outerG = 60;  outerB = 20;  outerA = 130;
		innerR = 255; innerG = 220; innerB = 160; innerA = 240;
		dotOuterR = 255; dotOuterG = 75; dotOuterB = 25; dotOuterA = 240;
	}
	else
	{
		outerR = 255; outerG = 32;  outerB = 24;  outerA = 105;
		innerR = 255; innerG = 185; innerB = 155; innerA = 225;
		dotOuterR = 255; dotOuterG = 45; dotOuterB = 30; dotOuterA = 225;
	}

	const int nBeamQuads = 2;
	const int nDotQuads = bDrawHitDot ? 4 : 0;

	IMesh *pMesh = pRenderContext->GetDynamicMesh( true, NULL, NULL, pLaserMat );
	CMeshBuilder mb;
	mb.Begin( pMesh, MATERIAL_QUADS, nBeamQuads + nDotQuads );

	// Outer glow ribbon
	{
		Vector p0 = vecStart - vecSide * flOuterHalfW;
		Vector p1 = vecStart + vecSide * flOuterHalfW;
		Vector p2 = vecEnd   + vecSide * flOuterHalfW;
		Vector p3 = vecEnd   - vecSide * flOuterHalfW;

		mb.Position3fv( p0.Base() ); mb.Color4ub( outerR, outerG, outerB, outerA ); mb.TexCoord2f( 0, 0.0f, 0.0f ); mb.AdvanceVertex();
		mb.Position3fv( p1.Base() ); mb.Color4ub( outerR, outerG, outerB, outerA ); mb.TexCoord2f( 0, 1.0f, 0.0f ); mb.AdvanceVertex();
		mb.Position3fv( p2.Base() ); mb.Color4ub( outerR, outerG, outerB, outerA ); mb.TexCoord2f( 0, 1.0f, 1.0f ); mb.AdvanceVertex();
		mb.Position3fv( p3.Base() ); mb.Color4ub( outerR, outerG, outerB, outerA ); mb.TexCoord2f( 0, 0.0f, 1.0f ); mb.AdvanceVertex();
	}

	// Inner core ribbon
	{
		Vector p0 = vecStart - vecSide * flInnerHalfW;
		Vector p1 = vecStart + vecSide * flInnerHalfW;
		Vector p2 = vecEnd   + vecSide * flInnerHalfW;
		Vector p3 = vecEnd   - vecSide * flInnerHalfW;

		mb.Position3fv( p0.Base() ); mb.Color4ub( innerR, innerG, innerB, innerA ); mb.TexCoord2f( 0, 0.0f, 0.0f ); mb.AdvanceVertex();
		mb.Position3fv( p1.Base() ); mb.Color4ub( innerR, innerG, innerB, innerA ); mb.TexCoord2f( 0, 1.0f, 0.0f ); mb.AdvanceVertex();
		mb.Position3fv( p2.Base() ); mb.Color4ub( innerR, innerG, innerB, innerA ); mb.TexCoord2f( 0, 1.0f, 1.0f ); mb.AdvanceVertex();
		mb.Position3fv( p3.Base() ); mb.Color4ub( innerR, innerG, innerB, innerA ); mb.TexCoord2f( 0, 0.0f, 1.0f ); mb.AdvanceVertex();
	}

	if ( bDrawHitDot )
	{
		Vector vecDotCenter = vecEnd;
		if ( !bMenuMode )
		{
			if ( vecHitNormal.LengthSqr() > 0.25f )
				vecDotCenter += vecHitNormal * 0.35f;
			else
				vecDotCenter -= vecDir * 0.35f;
		}

		Vector vecEyeDir = eyeOrigin - vecDotCenter;
		float flEyeDist = vecEyeDir.Length();
		if ( flEyeDist > 0.01f )
			vecEyeDir /= flEyeDist;
		else
			vecEyeDir = -vecDir;

		Vector vecUpRef( 0.0f, 0.0f, 1.0f );
		if ( fabsf( vecEyeDir.Dot( vecUpRef ) ) > 0.95f )
			vecUpRef.Init( 1.0f, 0.0f, 0.0f );

		Vector vRight = CrossProduct( vecUpRef, vecEyeDir );
		vRight.NormalizeInPlace();
		Vector vUp = CrossProduct( vecEyeDir, vRight );
		vUp.NormalizeInPlace();

		Vector vDiagA = ( vRight + vUp ) * 0.70710678f;
		Vector vDiagB = ( vRight - vUp ) * 0.70710678f;

		float flOuterRad = clamp( 0.42f + flEyeDist * 0.0042f, 0.42f, 4.2f );
		if ( bMenuMode )
			flOuterRad = clamp( 0.72f + flEyeDist * 0.0055f, 0.72f, 3.6f );
		else if ( bTargetHighlight )
			flOuterRad *= 1.25f;

		float flCoreRad = flOuterRad * 0.46f;

		{
			Vector q0 = vecDotCenter - vRight * flOuterRad - vUp * flOuterRad;
			Vector q1 = vecDotCenter + vRight * flOuterRad - vUp * flOuterRad;
			Vector q2 = vecDotCenter + vRight * flOuterRad + vUp * flOuterRad;
			Vector q3 = vecDotCenter - vRight * flOuterRad + vUp * flOuterRad;
			mb.Position3fv( q0.Base() ); mb.Color4ub( dotOuterR, dotOuterG, dotOuterB, dotOuterA ); mb.TexCoord2f( 0, 0.0f, 0.0f ); mb.AdvanceVertex();
			mb.Position3fv( q1.Base() ); mb.Color4ub( dotOuterR, dotOuterG, dotOuterB, dotOuterA ); mb.TexCoord2f( 0, 1.0f, 0.0f ); mb.AdvanceVertex();
			mb.Position3fv( q2.Base() ); mb.Color4ub( dotOuterR, dotOuterG, dotOuterB, dotOuterA ); mb.TexCoord2f( 0, 1.0f, 1.0f ); mb.AdvanceVertex();
			mb.Position3fv( q3.Base() ); mb.Color4ub( dotOuterR, dotOuterG, dotOuterB, dotOuterA ); mb.TexCoord2f( 0, 0.0f, 1.0f ); mb.AdvanceVertex();

			Vector d0 = vecDotCenter - vDiagA * flOuterRad - vDiagB * flOuterRad;
			Vector d1 = vecDotCenter + vDiagA * flOuterRad - vDiagB * flOuterRad;
			Vector d2 = vecDotCenter + vDiagA * flOuterRad + vDiagB * flOuterRad;
			Vector d3 = vecDotCenter - vDiagA * flOuterRad + vDiagB * flOuterRad;
			mb.Position3fv( d0.Base() ); mb.Color4ub( dotOuterR, dotOuterG, dotOuterB, dotOuterA ); mb.TexCoord2f( 0, 0.0f, 0.0f ); mb.AdvanceVertex();
			mb.Position3fv( d1.Base() ); mb.Color4ub( dotOuterR, dotOuterG, dotOuterB, dotOuterA ); mb.TexCoord2f( 0, 1.0f, 0.0f ); mb.AdvanceVertex();
			mb.Position3fv( d2.Base() ); mb.Color4ub( dotOuterR, dotOuterG, dotOuterB, dotOuterA ); mb.TexCoord2f( 0, 1.0f, 1.0f ); mb.AdvanceVertex();
			mb.Position3fv( d3.Base() ); mb.Color4ub( dotOuterR, dotOuterG, dotOuterB, dotOuterA ); mb.TexCoord2f( 0, 0.0f, 1.0f ); mb.AdvanceVertex();
		}

		{
			Vector c0 = vecDotCenter - vRight * flCoreRad - vUp * flCoreRad;
			Vector c1 = vecDotCenter + vRight * flCoreRad - vUp * flCoreRad;
			Vector c2 = vecDotCenter + vRight * flCoreRad + vUp * flCoreRad;
			Vector c3 = vecDotCenter - vRight * flCoreRad + vUp * flCoreRad;
			mb.Position3fv( c0.Base() ); mb.Color4ub( 255, 255, 255, 255 ); mb.TexCoord2f( 0, 0.0f, 0.0f ); mb.AdvanceVertex();
			mb.Position3fv( c1.Base() ); mb.Color4ub( 255, 255, 255, 255 ); mb.TexCoord2f( 0, 1.0f, 0.0f ); mb.AdvanceVertex();
			mb.Position3fv( c2.Base() ); mb.Color4ub( 255, 255, 255, 255 ); mb.TexCoord2f( 0, 1.0f, 1.0f ); mb.AdvanceVertex();
			mb.Position3fv( c3.Base() ); mb.Color4ub( 255, 255, 255, 255 ); mb.TexCoord2f( 0, 0.0f, 1.0f ); mb.AdvanceVertex();

			Vector e0 = vecDotCenter - vDiagA * flCoreRad - vDiagB * flCoreRad;
			Vector e1 = vecDotCenter + vDiagA * flCoreRad - vDiagB * flCoreRad;
			Vector e2 = vecDotCenter + vDiagA * flCoreRad + vDiagB * flCoreRad;
			Vector e3 = vecDotCenter - vDiagA * flCoreRad + vDiagB * flCoreRad;
			mb.Position3fv( e0.Base() ); mb.Color4ub( 255, 255, 255, 255 ); mb.TexCoord2f( 0, 0.0f, 0.0f ); mb.AdvanceVertex();
			mb.Position3fv( e1.Base() ); mb.Color4ub( 255, 255, 255, 255 ); mb.TexCoord2f( 0, 1.0f, 0.0f ); mb.AdvanceVertex();
			mb.Position3fv( e2.Base() ); mb.Color4ub( 255, 255, 255, 255 ); mb.TexCoord2f( 0, 1.0f, 1.0f ); mb.AdvanceVertex();
			mb.Position3fv( e3.Base() ); mb.Color4ub( 255, 255, 255, 255 ); mb.TexCoord2f( 0, 0.0f, 1.0f ); mb.AdvanceVertex();
		}
	}

	mb.End();
	pMesh->Draw();
}

//-----------------------------------------------------------------------------
// 3. Main 3D Render Entry Point: Real 3D HEV Hands + 360-deg w_*.mdl + Menu Laser
//-----------------------------------------------------------------------------
void HL2VRHands_OnLevelTransition()
{
	s_nMountedBareHands = -1;
	s_bMountedHEV = false;
	s_szLastHandModel[0] = 0;
	s_bCachedWeaponMuzzleValid = false;
	s_nCachedWeaponMuzzleFrame = -1;
	s_nCachedWeaponAttCount = 0;
	s_nCachedWeaponAttFrame = -1;
	s_bCachedScopeAttValid = false;
	s_nCachedScopeAttFrame = -1;
	s_bSmoothedRightPoseInit = false;
	s_nLastRightPoseFrame = -1;
	s_flWeaponRecoil = 0.0f;
	s_flLastWeaponAttackTime = 0.0f;
	s_nLastRecoilFrame = -1;

	matrix3x4_t matId;
	SetIdentityMatrix( matId );
	HL2VRFingerCurl_t zeroCurl;
	memset( &zeroCurl, 0, sizeof( zeroCurl ) );
	s_VRHandRenderable[0].SetState( NULL, HL2VR_HAND_LEFT, matId, 1.0f, zeroCurl, 0.0f, 0.0f, NULL );
	s_VRHandRenderable[1].SetState( NULL, HL2VR_HAND_RIGHT, matId, 1.0f, zeroCurl, 0.0f, 0.0f, NULL );
	s_VRWorldWeaponRenderable.SetState( NULL, matId, false, -1 );
	s_VRWeaponSubpartRenderable.SetState( NULL, NULL );
}

//-----------------------------------------------------------------------------
// OpenVR's tracked origin can be several inches away from the physical grip.
// Apply the runtime component before local palm calibration, never to the aim ray.
static void DrawFreeHand( HL2VRHand_t hand, const VMatrix &worldFromMidEye )
{
	VMatrix worldFromRaw;
	if ( !g_Hl2CoopVR.GetWorldHandTransform( hand, worldFromMidEye, worldFromRaw, false ) )
		return;

	VMatrix correction;
	if ( hand == HL2VR_HAND_LEFT )
	{
		VMatrix aligned;
		if ( !g_Hl2CoopVR.GetWorldHandTransform( hand, worldFromMidEye, aligned ) )
			return;
		correction = worldFromRaw.InverseTR() * aligned;
		correction.SetTranslation( vec3_origin );
	}
	else
	{
		correction.SetupMatrixOrgAngles( vec3_origin, QAngle( hl2vr_right_pitch.GetFloat(),
			hl2vr_right_yaw.GetFloat(), hl2vr_right_roll.GetFloat() ) );
	}

	VMatrix rawFromGrip;
	if ( !g_Hl2CoopVR.GetGripTransform( hand, rawFromGrip ) )
		rawFromGrip.Identity();
	DrawRealHEVHand( hand, worldFromRaw * rawFromGrip * correction, NULL, false );
}

void RenderVRHandsAndLaser(
	const CViewSetup &view,
	const VMatrix &worldFromMidEye,
	bool bMenuPointerActive,
	const Vector &menuHitPos )
{
	if ( !UseVR() || !materials || g_Hl2CoopVR.IsSteamVRDrawingControllers() )
		return;

	const bool bInGame = ( engine && engine->IsInGame() );
	C_BasePlayer *pPlayer = bInGame ? C_BasePlayer::GetLocalPlayer() : NULL;
	C_BaseCombatWeapon *pWeapon = ( pPlayer && pPlayer->IsAlive() && !pPlayer->GetVehicle() ) ? pPlayer->GetActiveWeapon() : NULL;
	const bool bHoldingUseProp = ( pPlayer != NULL && ( pPlayer->m_Local.m_iHideHUD & HIDEHUD_WEAPONSELECTION ) != 0 );
	const bool bRenderWorldWeapon = ( bInGame && pWeapon != NULL && !bHoldingUseProp && !bMenuPointerActive && hl2vr_worldmodel_weapons.GetBool() );

	CMatRenderContextPtr pRenderContext( materials );

	pRenderContext->MatrixMode( MATERIAL_MODEL );
	pRenderContext->PushMatrix();
	pRenderContext->LoadIdentity();

	if ( hl2vr_show_left_hand.GetBool() )
		DrawFreeHand( HL2VR_HAND_LEFT, worldFromMidEye );

	// 2) Real 3D 6DoF Right HEV Hand + Full 360-degree Active Weapon + Menu Laser Pointer
	VMatrix matWorldRightHand;
	if ( g_Hl2CoopVR.GetWorldHandTransform( HL2VR_HAND_RIGHT, worldFromMidEye, matWorldRightHand ) )
	{
		VRPreparedWeapon_t prepWeapon;
		bool bHasPreparedWeapon = bRenderWorldWeapon && PrepareVRWorldModelWeapon( pWeapon, matWorldRightHand, prepWeapon );

		// Lock the Right HEV hand to the exact seated ValveBiped.Bip01_R_Hand matrix (including recoil
		// and fine handle seating) so wrapped fingers and palm stay glued onto the grip with zero gap.
		if ( hl2vr_show_right_hand.GetBool() )
		{
			if ( bHasPreparedWeapon )
				DrawRealHEVHand( HL2VR_HAND_RIGHT, matWorldRightHand, pWeapon, true, &prepWeapon.matSeatedHandBone );
			else
				DrawFreeHand( HL2VR_HAND_RIGHT, worldFromMidEye );
		}

		if ( bHasPreparedWeapon )
		{
			DrawPreparedVRWorldModelWeapon( pWeapon, prepWeapon );
		}

		// Cyan 3D Laser Pointer for Esc / VGUI menus (always enabled in menus)
		if ( bMenuPointerActive )
		{
			Vector vecStart = matWorldRightHand.GetTranslation() + matWorldRightHand.GetForward() * 2.5f;
			RenderLaserBeamAndDot(
				pRenderContext,
				view.origin,
				vecStart,
				menuHitPos,
				vec3_origin,
				true,
				true,
				false );
		}
		// Optional gameplay laser (OFF by default: hl2vr_laser_sight 0 -> aim via real iron sights!)
		else if ( bInGame && pPlayer && pPlayer->IsAlive() )
		{
			const int nLaserMode = hl2vr_laser_sight.GetInt();
			const HL2VRWeaponProfile_t &prof = FindWeaponProfile( pWeapon );
			const bool bDrawGameplayLaser = ( nLaserMode == 1 ) || ( nLaserMode == 2 && pWeapon && prof.bRangedLaser );

			if ( bDrawGameplayLaser )
			{
				Vector vecStart, vecDir;
				QAngle angAim;
				ComputeWeaponAimRay( matWorldRightHand, vecStart, vecDir, angAim, pWeapon );

				const float flMaxDist = clamp( hl2vr_laser_length.GetFloat(), 64.0f, 8192.0f );
				Vector vecTraceEnd = vecStart + vecDir * flMaxDist;

				trace_t tr;
				UTIL_TraceLine( vecStart, vecTraceEnd, MASK_SHOT, pPlayer, COLLISION_GROUP_NONE, &tr );

				const bool bHit = ( tr.fraction < 1.0f ) && !tr.startsolid;
				const bool bTargetHighlight = bHit && tr.m_pEnt && ( tr.m_pEnt->IsNPC() || tr.m_pEnt->IsPlayer() );

				RenderLaserBeamAndDot(
					pRenderContext,
					view.origin,
					vecStart,
					tr.endpos,
					tr.plane.normal,
					bHit,
					false,
					bTargetHighlight );
			}
		}
	}

	pRenderContext->MatrixMode( MATERIAL_MODEL );
	pRenderContext->PopMatrix();
}
