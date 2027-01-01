//========= Half-Life 2 Co-op VR Mod ==========================================//
//
// Purpose: VR Settings VGUI menu accessible from the Esc / Main Menu
//          ("VR SETTINGS" -> hl2vr_menu). Designed for razor-sharp legibility
//          on the 1024x768 1:1 VR VGUI canvas (and desktop resolutions) with
//          custom antialiased drop-shadow fonts, modern dark HEV slate cards,
//          and large 40-48px laser-clickable buttons.
//
//=============================================================================//

#include "cbase.h"
#include "hl2coop_vr/hl2coop_vr_menu.h"
#include "hl2coop_vr/hl2coop_vr.h"

#include "convar.h"
#include "cdll_client_int.h"
#include "ienginevgui.h"
#include "GameEventListener.h"
#include "tier1/strtools.h"
#include "tier1/KeyValues.h"

#include <vgui/IScheme.h>
#include <vgui/ISurface.h>
#include <vgui/IPanel.h>
#include <vgui/IVGui.h>
#include <vgui/KeyCode.h>
#include <vgui_controls/Frame.h>
#include <vgui_controls/Panel.h>
#include <vgui_controls/Button.h>
#include <vgui_controls/Label.h>

#include <math.h>
#include <stdio.h>
#include <wchar.h>

// memdbgon must be the last include file in a .cpp file!
#include "tier0/memdbgon.h"

namespace
{
	// Reference design grid (1:1 crisp on 1024x768 VR and 1920x1080 desktop;
	// scales down cleanly if screen is ever smaller such as 640x480).
	static const int kDesignWide = 900;
	static const int kDesignTall = 680;

	static const int kTabCamera   = 0;
	static const int kTabControls = 1;
	static const int kTabGraphics = 2;
	static const int kTabCount    = 3;

	static const int kSnapAngles[4] = { 30, 45, 60, 90 };
	static const float kRenderScales[4] = { 0.7f, 0.8f, 0.9f, 1.0f };
	static const int kBindingPresetCount = 4;

	static const char *kBindingPresetNames[kBindingPresetCount] =
	{
		"0: Quest Standard",
		"1: Swap Jump / Duck",
		"2: Swap Grip Use / Sprint",
		"3: Left-Handed Swap"
	};

	// Modern high-contrast HL2 HEV dark slate + amber palette
	static const Color kColFrameBg( 18, 22, 30, 248 );          // #12161E
	static const Color kColHeaderBg( 26, 32, 44, 255 );         // #1A202C
	static const Color kColPageBg( 24, 30, 41, 246 );           // #181E29
	static const Color kColRowCardBg( 30, 37, 50, 255 );        // #1E2532
	static const Color kColSheetCardBg( 20, 26, 36, 255 );      // #141A24
	static const Color kColBorder( 50, 63, 84, 255 );           // #323F54
	static const Color kColCardBorder( 45, 57, 77, 255 );       // #2D394D
	static const Color kColAccent( 255, 154, 31, 255 );         // #FF9A1F

	static const Color kColTextBright( 244, 247, 252, 255 );
	static const Color kColTextNormal( 230, 236, 245, 255 );
	static const Color kColTextMuted( 176, 188, 206, 255 );
	static const Color kColTextAccent( 255, 174, 56, 255 );
	static const Color kColTextCyan( 104, 228, 250, 255 );
	static const Color kColTextDark( 16, 18, 22, 255 );

	static const Color kColBtnBg( 36, 45, 62, 255 );            // #242D3E
	static const Color kColBtnHover( 56, 72, 98, 255 );         // #384862
	static const Color kColBtnPress( 26, 33, 46, 255 );

	static const Color kColBtnActiveBg( 255, 154, 31, 255 );    // #FF9A1F
	static const Color kColBtnActiveHover( 255, 178, 72, 255 );
	static const Color kColBtnActivePress( 218, 126, 18, 255 );

	static const Color kColBtnCyanBg( 26, 134, 168, 255 );
	static const Color kColBtnCyanHover( 42, 168, 206, 255 );
	static const Color kColBtnCyanPress( 20, 106, 134, 255 );

	static const Color kColBtnSaveBg( 40, 146, 84, 255 );
	static const Color kColBtnSaveHover( 54, 178, 104, 255 );
	static const Color kColBtnSavePress( 28, 114, 64, 255 );

	static const Color kColBtnResetBg( 128, 48, 48, 255 );
	static const Color kColBtnResetHover( 166, 62, 62, 255 );
	static const Color kColBtnResetPress( 98, 36, 36, 255 );

	enum VRButtonStyle_t
	{
		VRBTN_NORMAL = 0,
		VRBTN_ACTIVE,
		VRBTN_CYAN,
		VRBTN_SAVE,
		VRBTN_RESET
	};

	static ConVar *FindCVar( const char *pszName )
	{
		return g_pCVar ? g_pCVar->FindVar( pszName ) : NULL;
	}

	static int GetCVarInt( const char *pszName, int nFallback )
	{
		ConVar *pVar = FindCVar( pszName );
		return pVar ? pVar->GetInt() : nFallback;
	}

	static float GetCVarFloat( const char *pszName, float flFallback )
	{
		ConVar *pVar = FindCVar( pszName );
		return pVar ? pVar->GetFloat() : flFallback;
	}

	static void SetCVarInt( const char *pszName, int nValue )
	{
		ConVar *pVar = FindCVar( pszName );
		if ( pVar )
		{
			pVar->SetValue( nValue );
		}
	}

	static void SetCVarFloat( const char *pszName, float flValue )
	{
		ConVar *pVar = FindCVar( pszName );
		if ( pVar )
		{
			pVar->SetValue( flValue );
		}
	}

	static void StyleButton( vgui::Button *pBtn, VRButtonStyle_t style, vgui::HFont hFont )
	{
		if ( !pBtn )
			return;

		pBtn->SetPaintBackgroundEnabled( true );
		pBtn->SetPaintBorderEnabled( true );
		pBtn->SetContentAlignment( vgui::Label::a_center );
		if ( hFont != vgui::INVALID_FONT )
		{
			pBtn->SetFont( hFont );
		}

		switch ( style )
		{
		case VRBTN_ACTIVE:
			pBtn->SetDefaultColor( kColTextDark, kColBtnActiveBg );
			pBtn->SetArmedColor( kColTextDark, kColBtnActiveHover );
			pBtn->SetDepressedColor( kColTextDark, kColBtnActivePress );
			pBtn->SetSelectedColor( kColTextDark, kColBtnActiveBg );
			pBtn->SetFgColor( kColTextDark );
			pBtn->SetBgColor( kColBtnActiveBg );
			break;
		case VRBTN_CYAN:
			pBtn->SetDefaultColor( kColTextBright, kColBtnCyanBg );
			pBtn->SetArmedColor( kColTextBright, kColBtnCyanHover );
			pBtn->SetDepressedColor( kColTextBright, kColBtnCyanPress );
			pBtn->SetSelectedColor( kColTextBright, kColBtnCyanBg );
			pBtn->SetFgColor( kColTextBright );
			pBtn->SetBgColor( kColBtnCyanBg );
			break;
		case VRBTN_SAVE:
			pBtn->SetDefaultColor( kColTextBright, kColBtnSaveBg );
			pBtn->SetArmedColor( kColTextBright, kColBtnSaveHover );
			pBtn->SetDepressedColor( kColTextBright, kColBtnSavePress );
			pBtn->SetSelectedColor( kColTextBright, kColBtnSaveBg );
			pBtn->SetFgColor( kColTextBright );
			pBtn->SetBgColor( kColBtnSaveBg );
			break;
		case VRBTN_RESET:
			pBtn->SetDefaultColor( kColTextBright, kColBtnResetBg );
			pBtn->SetArmedColor( kColTextBright, kColBtnResetHover );
			pBtn->SetDepressedColor( kColTextBright, kColBtnResetPress );
			pBtn->SetSelectedColor( kColTextBright, kColBtnResetBg );
			pBtn->SetFgColor( kColTextBright );
			pBtn->SetBgColor( kColBtnResetBg );
			break;
		case VRBTN_NORMAL:
		default:
			pBtn->SetDefaultColor( kColTextNormal, kColBtnBg );
			pBtn->SetArmedColor( kColTextBright, kColBtnHover );
			pBtn->SetDepressedColor( kColTextAccent, kColBtnPress );
			pBtn->SetSelectedColor( kColTextNormal, kColBtnBg );
			pBtn->SetFgColor( kColTextNormal );
			pBtn->SetBgColor( kColBtnBg );
			break;
		}
	}

	//-------------------------------------------------------------------------
	// Clean dark card container for tab pages, setting rows & cheat-sheet box
	//-------------------------------------------------------------------------
	class CVRMenuBoxPanel : public vgui::Panel
	{
		DECLARE_CLASS_SIMPLE( CVRMenuBoxPanel, vgui::Panel );
	public:
		CVRMenuBoxPanel( vgui::Panel *pParent, const char *pszName, const Color &bg, const Color &border )
			: BaseClass( pParent, pszName )
			, m_BgColor( bg )
			, m_BorderColor( border )
		{
			SetPaintBackgroundEnabled( true );
			SetPaintBorderEnabled( false );
		}

		virtual void PaintBackground() OVERRIDE
		{
			int w = 0, h = 0;
			GetSize( w, h );
			vgui::surface()->DrawSetColor( m_BgColor );
			vgui::surface()->DrawFilledRect( 0, 0, w, h );
			vgui::surface()->DrawSetColor( m_BorderColor );
			vgui::surface()->DrawOutlinedRect( 0, 0, w, h );
		}

	private:
		Color m_BgColor;
		Color m_BorderColor;
	};
}

//-----------------------------------------------------------------------------
// Purpose: Main HL2 Co-op VR Settings VGUI Frame
//-----------------------------------------------------------------------------
class CHl2CoopVRMenuPanel : public vgui::Frame, public CGameEventListener
{
	DECLARE_CLASS_SIMPLE( CHl2CoopVRMenuPanel, vgui::Frame );

public:
	CHl2CoopVRMenuPanel();
	virtual ~CHl2CoopVRMenuPanel();

	void OpenMenu();
	void CloseMenu();
	void LayoutForViewport();
	void RefreshControls();

	virtual void ApplySchemeSettings( vgui::IScheme *pScheme ) OVERRIDE;
	virtual void PaintBackground() OVERRIDE;
	virtual void OnCommand( const char *pszCommand ) OVERRIDE;
	virtual void OnKeyCodeTyped( vgui::KeyCode code ) OVERRIDE;
	virtual void OnTick() OVERRIDE;
	virtual void FireGameEvent( IGameEvent *pEvent ) OVERRIDE;

private:
	int S( int nDesignPx ) const { return (int)( (float)nDesignPx * m_flScale + 0.5f ); }

	vgui::Button *CreateVRButton( vgui::Panel *pParent, const char *pszName, const char *pszText, const char *pszCmd );
	vgui::Label *CreateVRLabel( vgui::Panel *pParent, const char *pszName, const char *pszText,
		vgui::Label::Alignment align = vgui::Label::a_west );

	void EnsureFonts();
	void ApplyFontsAndLabelColors();

	void BuildTabCamera();
	void BuildTabControls();
	void BuildTabGraphics();

	void LayoutTabCamera();
	void LayoutTabControls();
	void LayoutTabGraphics();

	void SelectTab( int nTab );
	void UpdateBindingsCheatSheet();
	void SetStatusText( const char *pszStatus, const Color &col );
	void CalibrateStandingHeight();
	void ResetToVRDefaults();

	int m_nActiveTab;
	int m_nLastScreenW;
	int m_nLastScreenH;
	float m_flScale;
	float m_flFontScale;
	float m_flLastEyeHeight;
	int m_nLastPreset;

	// Custom antialiased drop-shadow VR fonts
	vgui::HFont m_hFontTitle;
	vgui::HFont m_hFontTab;
	vgui::HFont m_hFontLabel;
	vgui::HFont m_hFontButton;
	vgui::HFont m_hFontValue;
	vgui::HFont m_hFontSmall;
	vgui::HFont m_hFontBoldSmall;

	// Custom header bar & close button
	vgui::Label *m_pLblHeaderTitle;
	vgui::Button *m_pBtnHeaderClose;

	// Top tabs & pages
	vgui::Button *m_pTabBtns[kTabCount];
	CVRMenuBoxPanel *m_pTabPages[kTabCount];

	// Bottom bar
	vgui::Button *m_pBtnReset;
	vgui::Button *m_pBtnSaveClose;
	vgui::Label *m_pLblStatus;

	// Tab 0: Camera & Turn
	CVRMenuBoxPanel *m_pCamCards[5];
	CVRMenuBoxPanel *m_pCamTipBox;
	vgui::Label *m_pLblCamRows[5];
	vgui::Button *m_pBtnSnapTurn;
	vgui::Button *m_pBtnSmoothTurn;
	vgui::Button *m_pBtnSnapAngles[4];
	vgui::Button *m_pBtnTurnSpeedDec;
	vgui::Label *m_pLblTurnSpeedVal;
	vgui::Button *m_pBtnTurnSpeedInc;
	vgui::Button *m_pBtnMoveHead;
	vgui::Button *m_pBtnMoveHand;
	vgui::Button *m_pBtnEyeHeightDec;
	vgui::Label *m_pLblEyeHeightVal;
	vgui::Button *m_pBtnEyeHeightInc;
	vgui::Button *m_pBtnCalibrateHeight;
	vgui::Label *m_pLblCamTip1;
	vgui::Label *m_pLblCamTip2;

	// Tab 1: Controls & Binds
	CVRMenuBoxPanel *m_pCtrlCards[4];
	vgui::Label *m_pLblCtrlRows[4];
	vgui::Button *m_pBtnPresetPrev;
	vgui::Button *m_pBtnPresetName;
	vgui::Button *m_pBtnPresetNext;
	vgui::Button *m_pBtnDuckToggle;
	vgui::Button *m_pBtnDuckHold;
	vgui::Button *m_pBtnFastSwitchOn;
	vgui::Button *m_pBtnFastSwitchOff;
	vgui::Button *m_pBtnDeadzoneDec;
	vgui::Label *m_pLblDeadzoneVal;
	vgui::Button *m_pBtnDeadzoneInc;
	CVRMenuBoxPanel *m_pBindSheetBox;
	vgui::Label *m_pLblBindHeader;
	vgui::Label *m_pLblBindLeftColTitle;
	vgui::Label *m_pLblBindRightColTitle;
	vgui::Label *m_pLblBindLeft[6];
	vgui::Label *m_pLblBindRight[6];

	// Tab 2: VR & Graphics
	CVRMenuBoxPanel *m_pGfxCards[7];
	vgui::Label *m_pLblGfxRows[7];
	vgui::Button *m_pBtnScale[4];
	vgui::Button *m_pBtnMirrorOn;
	vgui::Button *m_pBtnMirrorOff;
	vgui::Button *m_pBtnWorldWeaponsOn;
	vgui::Button *m_pBtnWorldWeaponsOff;
	vgui::Button *m_pBtnLaserOff;
	vgui::Button *m_pBtnLaserOn;
	vgui::Button *m_pBtnCrosshairOff;
	vgui::Button *m_pBtnCrosshairOn;
	vgui::Button *m_pBtnHudDistDec;
	vgui::Label *m_pLblHudDistVal;
	vgui::Button *m_pBtnHudDistInc;
	vgui::Button *m_pBtnPitchDec;
	vgui::Label *m_pLblPitchVal;
	vgui::Button *m_pBtnPitchInc;
	vgui::Label *m_pLblGfxNote;
};

static CHl2CoopVRMenuPanel *g_pHl2CoopVRMenu = NULL;

//-----------------------------------------------------------------------------
// Constructor / Destructor
//-----------------------------------------------------------------------------
CHl2CoopVRMenuPanel::CHl2CoopVRMenuPanel()
	: BaseClass( NULL, "Hl2CoopVRMenuPanel", false, true )
	, m_nActiveTab( kTabCamera )
	, m_nLastScreenW( 0 )
	, m_nLastScreenH( 0 )
	, m_flScale( 1.0f )
	, m_flFontScale( -1.0f )
	, m_flLastEyeHeight( -1.0f )
	, m_nLastPreset( -1 )
	, m_hFontTitle( vgui::INVALID_FONT )
	, m_hFontTab( vgui::INVALID_FONT )
	, m_hFontLabel( vgui::INVALID_FONT )
	, m_hFontButton( vgui::INVALID_FONT )
	, m_hFontValue( vgui::INVALID_FONT )
	, m_hFontSmall( vgui::INVALID_FONT )
	, m_hFontBoldSmall( vgui::INVALID_FONT )
{
	vgui::VPANEL gameuiPanel = enginevgui ? enginevgui->GetPanel( PANEL_GAMEUIDLL ) : 0;
	if ( gameuiPanel != 0 )
	{
		SetParent( gameuiPanel );
	}

	SetAutoDelete( false );
	SetDeleteSelfOnClose( false );
	SetProportional( false );

	vgui::HScheme hScheme = vgui::scheme()->GetScheme( "SourceScheme" );
	if ( hScheme == 0 )
	{
		hScheme = vgui::scheme()->LoadSchemeFromFile( "resource/SourceScheme.res", "SourceScheme" );
	}
	if ( hScheme != 0 )
	{
		SetScheme( hScheme );
	}

	// Custom large VR header bar replaces tiny stock caption/close button
	SetTitle( "", false );
	SetTitleBarVisible( false );
	SetMoveable( false );
	SetSizeable( false );
	SetMinimizeButtonVisible( false );
	SetMaximizeButtonVisible( false );
	SetMenuButtonVisible( false );
	SetCloseButtonVisible( false );
	DisableFadeEffect();

	m_pLblHeaderTitle = CreateVRLabel( this, "LblHeaderTitle", "HALF-LIFE 2 CO-OP VR  //  SETTINGS", vgui::Label::a_west );
	m_pBtnHeaderClose = CreateVRButton( this, "BtnHeaderClose", "X", "close_menu" );

	// Top tab buttons & tab pages
	const char *tabLabels[kTabCount] = { "CAMERA & TURN", "CONTROLS & BINDS", "VR & GRAPHICS" };
	const char *tabCmds[kTabCount]   = { "tab_0",         "tab_1",            "tab_2" };
	for ( int i = 0; i < kTabCount; ++i )
	{
		m_pTabBtns[i] = CreateVRButton( this, tabCmds[i], tabLabels[i], tabCmds[i] );
		m_pTabPages[i] = new CVRMenuBoxPanel( this, "TabPage", kColPageBg, kColBorder );
		m_pTabPages[i]->SetVisible( i == m_nActiveTab );
	}

	BuildTabCamera();
	BuildTabControls();
	BuildTabGraphics();

	// Bottom action bar
	m_pBtnReset     = CreateVRButton( this, "BtnReset", "RESET DEFAULTS", "reset_defaults" );
	m_pLblStatus    = CreateVRLabel( this, "LblStatus", "VR Settings Ready", vgui::Label::a_center );
	m_pBtnSaveClose = CreateVRButton( this, "BtnSaveClose", "SAVE & CLOSE", "save_close" );

	LayoutForViewport();

	ListenForGameEvent( "gameui_hidden" );

	if ( vgui::ivgui() )
	{
		vgui::ivgui()->AddTickSignal( GetVPanel(), 100 );
	}

	SetVisible( false );
}

CHl2CoopVRMenuPanel::~CHl2CoopVRMenuPanel()
{
	StopListeningForAllEvents();
}

//-----------------------------------------------------------------------------
// Helper control factories
//-----------------------------------------------------------------------------
vgui::Button *CHl2CoopVRMenuPanel::CreateVRButton(
	vgui::Panel *pParent,
	const char *pszName,
	const char *pszText,
	const char *pszCmd )
{
	vgui::Button *pBtn = new vgui::Button( pParent, pszName, pszText, this, pszCmd );
	pBtn->SetContentAlignment( vgui::Label::a_center );
	pBtn->SetMouseInputEnabled( true );
	pBtn->SetPaintBackgroundEnabled( true );
	pBtn->SetPaintBorderEnabled( true );
	return pBtn;
}

vgui::Label *CHl2CoopVRMenuPanel::CreateVRLabel(
	vgui::Panel *pParent,
	const char *pszName,
	const char *pszText,
	vgui::Label::Alignment align )
{
	vgui::Label *pLbl = new vgui::Label( pParent, pszName, pszText );
	pLbl->SetContentAlignment( align );
	pLbl->SetPaintBackgroundEnabled( false );
	return pLbl;
}

//-----------------------------------------------------------------------------
// Custom crisp antialiased drop-shadow VGUI fonts for VR legibility
//-----------------------------------------------------------------------------
void CHl2CoopVRMenuPanel::EnsureFonts()
{
	if ( !vgui::surface() )
		return;

	if ( m_hFontTitle != vgui::INVALID_FONT && fabsf( m_flScale - m_flFontScale ) < 0.02f )
		return;

	m_flFontScale = m_flScale;

	if ( m_hFontTitle == vgui::INVALID_FONT )     m_hFontTitle     = vgui::surface()->CreateFont();
	if ( m_hFontTab == vgui::INVALID_FONT )       m_hFontTab       = vgui::surface()->CreateFont();
	if ( m_hFontLabel == vgui::INVALID_FONT )     m_hFontLabel     = vgui::surface()->CreateFont();
	if ( m_hFontButton == vgui::INVALID_FONT )    m_hFontButton    = vgui::surface()->CreateFont();
	if ( m_hFontValue == vgui::INVALID_FONT )     m_hFontValue     = vgui::surface()->CreateFont();
	if ( m_hFontSmall == vgui::INVALID_FONT )     m_hFontSmall     = vgui::surface()->CreateFont();
	if ( m_hFontBoldSmall == vgui::INVALID_FONT ) m_hFontBoldSmall = vgui::surface()->CreateFont();

	const int flags = vgui::ISurface::FONTFLAG_ANTIALIAS | vgui::ISurface::FONTFLAG_DROPSHADOW;
	const int tallTitle = MAX( 16, S( 28 ) );
	const int tallTab   = MAX( 14, S( 22 ) );
	const int tallBtn   = MAX( 13, S( 20 ) );
	const int tallLbl   = MAX( 13, S( 20 ) );
	const int tallVal   = MAX( 14, S( 22 ) );
	const int tallSmall = MAX( 12, S( 18 ) );

	vgui::surface()->SetFontGlyphSet( m_hFontTitle,     "Verdana", tallTitle, 900, 0, 0, flags );
	vgui::surface()->SetFontGlyphSet( m_hFontTab,       "Verdana", tallTab,   800, 0, 0, flags );
	vgui::surface()->SetFontGlyphSet( m_hFontLabel,     "Verdana", tallLbl,   600, 0, 0, flags );
	vgui::surface()->SetFontGlyphSet( m_hFontButton,    "Verdana", tallBtn,   700, 0, 0, flags );
	vgui::surface()->SetFontGlyphSet( m_hFontValue,     "Verdana", tallVal,   800, 0, 0, flags );
	vgui::surface()->SetFontGlyphSet( m_hFontSmall,     "Verdana", tallSmall, 500, 0, 0, flags );
	vgui::surface()->SetFontGlyphSet( m_hFontBoldSmall, "Verdana", tallSmall, 800, 0, 0, flags );
}

void CHl2CoopVRMenuPanel::ApplyFontsAndLabelColors()
{
	EnsureFonts();

	m_pLblHeaderTitle->SetFont( m_hFontTitle );
	m_pLblHeaderTitle->SetFgColor( kColTextAccent );

	for ( int i = 0; i < 5; ++i )
	{
		m_pLblCamRows[i]->SetFont( m_hFontLabel );
		m_pLblCamRows[i]->SetFgColor( kColTextBright );
	}
	m_pLblTurnSpeedVal->SetFont( m_hFontValue );
	m_pLblTurnSpeedVal->SetFgColor( kColTextAccent );
	m_pLblEyeHeightVal->SetFont( m_hFontValue );
	m_pLblEyeHeightVal->SetFgColor( kColTextCyan );
	m_pLblCamTip1->SetFont( m_hFontSmall );
	m_pLblCamTip1->SetFgColor( kColTextMuted );
	m_pLblCamTip2->SetFont( m_hFontSmall );
	m_pLblCamTip2->SetFgColor( kColTextMuted );

	for ( int i = 0; i < 4; ++i )
	{
		m_pLblCtrlRows[i]->SetFont( m_hFontLabel );
		m_pLblCtrlRows[i]->SetFgColor( kColTextBright );
	}
	m_pLblDeadzoneVal->SetFont( m_hFontValue );
	m_pLblDeadzoneVal->SetFgColor( kColTextAccent );

	m_pLblBindHeader->SetFont( m_hFontBoldSmall );
	m_pLblBindHeader->SetFgColor( kColTextAccent );
	m_pLblBindLeftColTitle->SetFont( m_hFontBoldSmall );
	m_pLblBindLeftColTitle->SetFgColor( kColTextCyan );
	m_pLblBindRightColTitle->SetFont( m_hFontBoldSmall );
	m_pLblBindRightColTitle->SetFgColor( kColTextCyan );
	for ( int i = 0; i < 6; ++i )
	{
		m_pLblBindLeft[i]->SetFont( m_hFontSmall );
		m_pLblBindLeft[i]->SetFgColor( kColTextNormal );
		m_pLblBindRight[i]->SetFont( m_hFontSmall );
		m_pLblBindRight[i]->SetFgColor( kColTextNormal );
	}

	for ( int i = 0; i < 7; ++i )
	{
		m_pLblGfxRows[i]->SetFont( m_hFontLabel );
		m_pLblGfxRows[i]->SetFgColor( kColTextBright );
	}
	m_pLblHudDistVal->SetFont( m_hFontValue );
	m_pLblHudDistVal->SetFgColor( kColTextAccent );
	m_pLblPitchVal->SetFont( m_hFontValue );
	m_pLblPitchVal->SetFgColor( kColTextAccent );
	m_pLblGfxNote->SetFont( m_hFontSmall );
	m_pLblGfxNote->SetFgColor( kColTextMuted );

	m_pLblStatus->SetFont( m_hFontSmall );
	m_pLblStatus->SetFgColor( kColTextMuted );
}

//-----------------------------------------------------------------------------
// Tab 0: Camera & Turn controls
//-----------------------------------------------------------------------------
void CHl2CoopVRMenuPanel::BuildTabCamera()
{
	vgui::Panel *pPage = m_pTabPages[kTabCamera];
	for ( int i = 0; i < 5; ++i )
	{
		m_pCamCards[i] = new CVRMenuBoxPanel( pPage, "CamCard", kColRowCardBg, kColCardBorder );
	}

	// Row 0: Turn Mode
	m_pLblCamRows[0] = CreateVRLabel( m_pCamCards[0], "LblTurnMode", "Turn Mode" );
	m_pBtnSnapTurn   = CreateVRButton( m_pCamCards[0], "BtnSnapTurn", "Snap Turn", "turn_snap" );
	m_pBtnSmoothTurn = CreateVRButton( m_pCamCards[0], "BtnSmoothTurn", "Smooth Turn", "turn_smooth" );

	// Row 1: Snap Turn Angle
	m_pLblCamRows[1] = CreateVRLabel( m_pCamCards[1], "LblSnapAngle", "Snap Turn Angle" );
	const char *angleCmds[4] = { "snap_30", "snap_45", "snap_60", "snap_90" };
	const wchar_t *angleLabels[4] = { L"30\x00B0", L"45\x00B0", L"60\x00B0", L"90\x00B0" };
	for ( int i = 0; i < 4; ++i )
	{
		m_pBtnSnapAngles[i] = CreateVRButton( m_pCamCards[1], angleCmds[i], "", angleCmds[i] );
		m_pBtnSnapAngles[i]->SetText( angleLabels[i] );
	}

	// Row 2: Smooth Turn Speed
	m_pLblCamRows[2]   = CreateVRLabel( m_pCamCards[2], "LblTurnSpeed", "Smooth Turn Speed" );
	m_pBtnTurnSpeedDec = CreateVRButton( m_pCamCards[2], "BtnTurnDec", "-20", "turnspeed_dec" );
	m_pLblTurnSpeedVal = CreateVRLabel( m_pCamCards[2], "LblTurnVal", "120 / sec", vgui::Label::a_center );
	m_pBtnTurnSpeedInc = CreateVRButton( m_pCamCards[2], "BtnTurnInc", "+20", "turnspeed_inc" );

	// Row 3: Move Direction
	m_pLblCamRows[3] = CreateVRLabel( m_pCamCards[3], "LblMoveDir", "Move Direction" );
	m_pBtnMoveHead   = CreateVRButton( m_pCamCards[3], "BtnMoveHead", "Head (HMD)", "movedir_head" );
	m_pBtnMoveHand   = CreateVRButton( m_pCamCards[3], "BtnMoveHand", "Left Hand", "movedir_hand" );

	// Row 4: Standing Eye Height + Calibrate Height
	m_pLblCamRows[4]      = CreateVRLabel( m_pCamCards[4], "LblEyeHeight", "Standing Eye Height" );
	m_pBtnEyeHeightDec    = CreateVRButton( m_pCamCards[4], "BtnEyeDec", "-", "eyeheight_dec" );
	m_pLblEyeHeightVal    = CreateVRLabel( m_pCamCards[4], "LblEyeVal", "64.0 in", vgui::Label::a_center );
	m_pBtnEyeHeightInc    = CreateVRButton( m_pCamCards[4], "BtnEyeInc", "+", "eyeheight_inc" );
	m_pBtnCalibrateHeight = CreateVRButton( m_pCamCards[4], "BtnCalibrate", "Calibrate Height", "calibrate_height" );

	// Tip card
	m_pCamTipBox = new CVRMenuBoxPanel( pPage, "CamTipBox", kColSheetCardBg, kColCardBorder );
	m_pLblCamTip1 = CreateVRLabel( m_pCamTipBox, "LblCamTip1",
		"Stand upright and click Calibrate Height to align Gordon's eyes with your real height." );
	m_pLblCamTip2 = CreateVRLabel( m_pCamTipBox, "LblCamTip2",
		"Right Stick Left/Right turns camera; Right Stick Up/Down switches weapons instantly." );
}

//-----------------------------------------------------------------------------
// Tab 1: Controls & Binds controls
//-----------------------------------------------------------------------------
void CHl2CoopVRMenuPanel::BuildTabControls()
{
	vgui::Panel *pPage = m_pTabPages[kTabControls];
	for ( int i = 0; i < 4; ++i )
	{
		m_pCtrlCards[i] = new CVRMenuBoxPanel( pPage, "CtrlCard", kColRowCardBg, kColCardBorder );
	}

	// Row 0: Control Preset (hl2vr_binding_preset 0..3)
	m_pLblCtrlRows[0] = CreateVRLabel( m_pCtrlCards[0], "LblPreset", "Control Preset" );
	m_pBtnPresetPrev  = CreateVRButton( m_pCtrlCards[0], "BtnPresetPrev", "<", "preset_prev" );
	m_pBtnPresetName  = CreateVRButton( m_pCtrlCards[0], "BtnPresetName", kBindingPresetNames[0], "preset_next" );
	m_pBtnPresetNext  = CreateVRButton( m_pCtrlCards[0], "BtnPresetNext", ">", "preset_next" );

	// Row 1: Crouch Mode (hl2vr_duck_toggle)
	m_pLblCtrlRows[1] = CreateVRLabel( m_pCtrlCards[1], "LblDuckMode", "Crouch Mode" );
	m_pBtnDuckToggle  = CreateVRButton( m_pCtrlCards[1], "BtnDuckToggle", "Toggle", "duck_toggle" );
	m_pBtnDuckHold    = CreateVRButton( m_pCtrlCards[1], "BtnDuckHold", "Hold", "duck_hold" );

	// Row 2: Fast Weapon Switch (hud_fastswitch)
	m_pLblCtrlRows[2]   = CreateVRLabel( m_pCtrlCards[2], "LblFastSwitch", "Fast Weapon Switch" );
	m_pBtnFastSwitchOn  = CreateVRButton( m_pCtrlCards[2], "BtnFastOn", "On (Recommended)", "fastswitch_on" );
	m_pBtnFastSwitchOff = CreateVRButton( m_pCtrlCards[2], "BtnFastOff", "Off", "fastswitch_off" );

	// Row 3: Stick Deadzone (hl2vr_deadzone, step 0.05)
	m_pLblCtrlRows[3] = CreateVRLabel( m_pCtrlCards[3], "LblDeadzone", "Stick Deadzone" );
	m_pBtnDeadzoneDec = CreateVRButton( m_pCtrlCards[3], "BtnDzDec", "-0.05", "deadzone_dec" );
	m_pLblDeadzoneVal = CreateVRLabel( m_pCtrlCards[3], "LblDzVal", "0.18", vgui::Label::a_center );
	m_pBtnDeadzoneInc = CreateVRButton( m_pCtrlCards[3], "BtnDzInc", "+0.05", "deadzone_inc" );

	// Live Quest Touch Bindings Cheat-Sheet
	m_pBindSheetBox = new CVRMenuBoxPanel( pPage, "BindSheetBox", kColSheetCardBg, kColBorder );
	m_pLblBindHeader = CreateVRLabel( m_pBindSheetBox, "LblBindHdr",
		"ACTIVE QUEST TOUCH BINDINGS", vgui::Label::a_center );
	m_pLblBindLeftColTitle = CreateVRLabel( m_pBindSheetBox, "LblBindLHdr", "LEFT CONTROLLER" );
	m_pLblBindRightColTitle = CreateVRLabel( m_pBindSheetBox, "LblBindRHdr", "RIGHT CONTROLLER" );

	for ( int i = 0; i < 6; ++i )
	{
		m_pLblBindLeft[i]  = CreateVRLabel( m_pBindSheetBox, "LblBindL", "" );
		m_pLblBindRight[i] = CreateVRLabel( m_pBindSheetBox, "LblBindR", "" );
	}
}

//-----------------------------------------------------------------------------
// Tab 2: VR & Graphics controls
//-----------------------------------------------------------------------------
void CHl2CoopVRMenuPanel::BuildTabGraphics()
{
	vgui::Panel *pPage = m_pTabPages[kTabGraphics];
	for ( int i = 0; i < 7; ++i )
	{
		m_pGfxCards[i] = new CVRMenuBoxPanel( pPage, "GfxCard", kColRowCardBg, kColCardBorder );
	}

	// Row 0: Render Scale (hl2vr_scale)
	m_pLblGfxRows[0] = CreateVRLabel( m_pGfxCards[0], "LblScale", "Render Scale" );
	const char *scaleLabels[4] = { "0.7", "0.8", "0.9", "1.0" };
	const char *scaleCmds[4]   = { "scale_07", "scale_08", "scale_09", "scale_10" };
	for ( int i = 0; i < 4; ++i )
	{
		m_pBtnScale[i] = CreateVRButton( m_pGfxCards[0], scaleCmds[i], scaleLabels[i], scaleCmds[i] );
	}

	// Row 1: Desktop Mirror (hl2vr_mirror)
	m_pLblGfxRows[1] = CreateVRLabel( m_pGfxCards[1], "LblMirror", "Desktop Mirror" );
	m_pBtnMirrorOn   = CreateVRButton( m_pGfxCards[1], "BtnMirrorOn", "On", "mirror_on" );
	m_pBtnMirrorOff  = CreateVRButton( m_pGfxCards[1], "BtnMirrorOff", "Off", "mirror_off" );

	// Row 2: 3D Weapon Models (hl2vr_worldmodel_weapons)
	m_pLblGfxRows[2]      = CreateVRLabel( m_pGfxCards[2], "LblWorldWpns", "3D Weapon Models" );
	m_pBtnWorldWeaponsOn  = CreateVRButton( m_pGfxCards[2], "BtnWpnWorld", "", "worldwpns_on" );
	m_pBtnWorldWeaponsOn->SetText( L"360\x00B0 World Models" );
	m_pBtnWorldWeaponsOff = CreateVRButton( m_pGfxCards[2], "BtnWpnLegacy", "Legacy ViewModel", "worldwpns_off" );

	// Row 3: Laser Sight (hl2vr_laser_sight)
	m_pLblGfxRows[3] = CreateVRLabel( m_pGfxCards[3], "LblLaser", "Laser Sight" );
	m_pBtnLaserOff   = CreateVRButton( m_pGfxCards[3], "BtnLaserOff", "Off (Iron Sights)", "laser_off" );
	m_pBtnLaserOn    = CreateVRButton( m_pGfxCards[3], "BtnLaserOn", "On", "laser_on" );

	// Row 4: 2D Crosshair (hl2vr_2d_crosshair)
	m_pLblGfxRows[4]   = CreateVRLabel( m_pGfxCards[4], "LblCrosshair", "2D Crosshair" );
	m_pBtnCrosshairOff = CreateVRButton( m_pGfxCards[4], "BtnXhairOff", "Off", "crosshair_off" );
	m_pBtnCrosshairOn  = CreateVRButton( m_pGfxCards[4], "BtnXhairOn", "On", "crosshair_on" );

	// Row 5: HUD Distance (vr_hud_forward, step 10)
	m_pLblGfxRows[5] = CreateVRLabel( m_pGfxCards[5], "LblHudDist", "HUD Distance" );
	m_pBtnHudDistDec = CreateVRButton( m_pGfxCards[5], "BtnHudDec", "-10", "huddist_dec" );
	m_pLblHudDistVal = CreateVRLabel( m_pGfxCards[5], "LblHudVal", "80 in", vgui::Label::a_center );
	m_pBtnHudDistInc = CreateVRButton( m_pGfxCards[5], "BtnHudInc", "+10", "huddist_inc" );

	// Row 6: Weapon Pitch Offset (hl2vr_hand_pitch_offset, step 5 deg)
	m_pLblGfxRows[6] = CreateVRLabel( m_pGfxCards[6], "LblPitchOff", "Weapon Pitch Offset" );
	m_pBtnPitchDec   = CreateVRButton( m_pGfxCards[6], "BtnPitchDec", "", "pitch_dec" );
	m_pBtnPitchDec->SetText( L"-5\x00B0" );
	m_pLblPitchVal   = CreateVRLabel( m_pGfxCards[6], "LblPitchVal", "35", vgui::Label::a_center );
	m_pBtnPitchInc   = CreateVRButton( m_pGfxCards[6], "BtnPitchInc", "", "pitch_inc" );
	m_pBtnPitchInc->SetText( L"+5\x00B0" );

	// Render scale restart note
	m_pLblGfxNote = CreateVRLabel( pPage, "LblGfxNote",
		"Note: Render Scale applies on restart or via mat_reset_rendertargets.", vgui::Label::a_center );
}

//-----------------------------------------------------------------------------
// Responsive layout for 1024x768 VR (1:1) and desktop resolutions
//-----------------------------------------------------------------------------
void CHl2CoopVRMenuPanel::LayoutForViewport()
{
	int sw = 1024;
	int sh = 768;
	if ( vgui::surface() )
	{
		int curW = 0, curH = 0;
		vgui::surface()->GetScreenSize( curW, curH );
		if ( curW > 0 && curH > 0 )
		{
			sw = curW;
			sh = curH;
		}
	}

	m_nLastScreenW = sw;
	m_nLastScreenH = sh;

	const int maxW = MAX( 560, sw - 60 );
	const int maxH = MAX( 430, sh - 52 );
	const float sx = (float)MIN( maxW, kDesignWide ) / (float)kDesignWide;
	const float sy = (float)MIN( maxH, kDesignTall ) / (float)kDesignTall;
	m_flScale = clamp( MIN( sx, sy ), 0.62f, 1.0f );

	const int panelW = S( kDesignWide );
	const int panelH = S( kDesignTall );
	const int posX = MAX( 0, ( sw - panelW ) / 2 );
	const int posY = MAX( 0, ( sh - panelH ) / 2 );
	SetBounds( posX, posY, panelW, panelH );

	// Header bar
	m_pLblHeaderTitle->SetBounds( S( 22 ), S( 8 ), S( 790 ), S( 36 ) );
	m_pBtnHeaderClose->SetBounds( S( 836 ), S( 8 ), S( 46 ), S( 36 ) );

	// Top tabs & content container
	for ( int i = 0; i < kTabCount; ++i )
	{
		m_pTabBtns[i]->SetBounds( S( 20 + i * 290 ), S( 62 ), S( 280 ), S( 46 ) );
		m_pTabPages[i]->SetBounds( S( 20 ), S( 118 ), S( 860 ), S( 486 ) );
	}

	// Bottom action bar
	m_pBtnReset->SetBounds( S( 20 ), S( 614 ), S( 220 ), S( 48 ) );
	m_pLblStatus->SetBounds( S( 248 ), S( 614 ), S( 364 ), S( 48 ) );
	m_pBtnSaveClose->SetBounds( S( 620 ), S( 614 ), S( 260 ), S( 48 ) );

	LayoutTabCamera();
	LayoutTabControls();
	LayoutTabGraphics();

	ApplyFontsAndLabelColors();
}

void CHl2CoopVRMenuPanel::LayoutTabCamera()
{
	for ( int i = 0; i < 5; ++i )
	{
		m_pCamCards[i]->SetBounds( S( 14 ), S( 14 + i * 74 ), S( 832 ), S( 64 ) );
		m_pLblCamRows[i]->SetBounds( S( 18 ), S( 10 ), S( 252 ), S( 44 ) );
	}

	// Row 0: Turn Mode
	m_pBtnSnapTurn->SetBounds( S( 280 ), S( 10 ), S( 262 ), S( 44 ) );
	m_pBtnSmoothTurn->SetBounds( S( 554 ), S( 10 ), S( 262 ), S( 44 ) );

	// Row 1: Snap Turn Angle
	for ( int i = 0; i < 4; ++i )
	{
		m_pBtnSnapAngles[i]->SetBounds( S( 280 + i * 136 ), S( 10 ), S( 126 ), S( 44 ) );
	}

	// Row 2: Smooth Turn Speed
	m_pBtnTurnSpeedDec->SetBounds( S( 280 ), S( 10 ), S( 110 ), S( 44 ) );
	m_pLblTurnSpeedVal->SetBounds( S( 400 ), S( 10 ), S( 296 ), S( 44 ) );
	m_pBtnTurnSpeedInc->SetBounds( S( 706 ), S( 10 ), S( 110 ), S( 44 ) );

	// Row 3: Move Direction
	m_pBtnMoveHead->SetBounds( S( 280 ), S( 10 ), S( 262 ), S( 44 ) );
	m_pBtnMoveHand->SetBounds( S( 554 ), S( 10 ), S( 262 ), S( 44 ) );

	// Row 4: Standing Eye Height + Calibrate Height
	m_pBtnEyeHeightDec->SetBounds( S( 280 ), S( 10 ), S( 68 ), S( 44 ) );
	m_pLblEyeHeightVal->SetBounds( S( 356 ), S( 10 ), S( 136 ), S( 44 ) );
	m_pBtnEyeHeightInc->SetBounds( S( 500 ), S( 10 ), S( 68 ), S( 44 ) );
	m_pBtnCalibrateHeight->SetBounds( S( 580 ), S( 10 ), S( 236 ), S( 44 ) );

	// Tip card
	m_pCamTipBox->SetBounds( S( 14 ), S( 390 ), S( 832 ), S( 82 ) );
	m_pLblCamTip1->SetBounds( S( 18 ), S( 12 ), S( 796 ), S( 28 ) );
	m_pLblCamTip2->SetBounds( S( 18 ), S( 44 ), S( 796 ), S( 28 ) );
}

void CHl2CoopVRMenuPanel::LayoutTabControls()
{
	for ( int i = 0; i < 4; ++i )
	{
		m_pCtrlCards[i]->SetBounds( S( 14 ), S( 12 + i * 62 ), S( 832 ), S( 54 ) );
		m_pLblCtrlRows[i]->SetBounds( S( 18 ), S( 7 ), S( 242 ), S( 40 ) );
	}

	// Row 0: Control Preset
	m_pBtnPresetPrev->SetBounds( S( 270 ), S( 7 ), S( 64 ), S( 40 ) );
	m_pBtnPresetName->SetBounds( S( 344 ), S( 7 ), S( 398 ), S( 40 ) );
	m_pBtnPresetNext->SetBounds( S( 752 ), S( 7 ), S( 64 ), S( 40 ) );

	// Row 1: Crouch Mode
	m_pBtnDuckToggle->SetBounds( S( 270 ), S( 7 ), S( 268 ), S( 40 ) );
	m_pBtnDuckHold->SetBounds( S( 548 ), S( 7 ), S( 268 ), S( 40 ) );

	// Row 2: Fast Weapon Switch
	m_pBtnFastSwitchOn->SetBounds( S( 270 ), S( 7 ), S( 268 ), S( 40 ) );
	m_pBtnFastSwitchOff->SetBounds( S( 548 ), S( 7 ), S( 268 ), S( 40 ) );

	// Row 3: Stick Deadzone
	m_pBtnDeadzoneDec->SetBounds( S( 270 ), S( 7 ), S( 110 ), S( 40 ) );
	m_pLblDeadzoneVal->SetBounds( S( 390 ), S( 7 ), S( 306 ), S( 40 ) );
	m_pBtnDeadzoneInc->SetBounds( S( 706 ), S( 7 ), S( 110 ), S( 40 ) );

	// Live Quest Touch Bindings card
	m_pBindSheetBox->SetBounds( S( 14 ), S( 262 ), S( 832 ), S( 212 ) );
	m_pLblBindHeader->SetBounds( S( 16 ), S( 8 ), S( 800 ), S( 24 ) );
	m_pLblBindLeftColTitle->SetBounds( S( 20 ), S( 34 ), S( 392 ), S( 22 ) );
	m_pLblBindRightColTitle->SetBounds( S( 426 ), S( 34 ), S( 392 ), S( 22 ) );
	for ( int i = 0; i < 6; ++i )
	{
		const int rowY = S( 60 + i * 24 );
		m_pLblBindLeft[i]->SetBounds( S( 20 ), rowY, S( 392 ), S( 22 ) );
		m_pLblBindRight[i]->SetBounds( S( 426 ), rowY, S( 392 ), S( 22 ) );
	}
}

void CHl2CoopVRMenuPanel::LayoutTabGraphics()
{
	for ( int i = 0; i < 7; ++i )
	{
		m_pGfxCards[i]->SetBounds( S( 14 ), S( 10 + i * 62 ), S( 832 ), S( 56 ) );
		m_pLblGfxRows[i]->SetBounds( S( 18 ), S( 7 ), S( 252 ), S( 42 ) );
	}

	// Row 0: Render Scale
	for ( int i = 0; i < 4; ++i )
	{
		m_pBtnScale[i]->SetBounds( S( 280 + i * 136 ), S( 7 ), S( 126 ), S( 42 ) );
	}

	// Row 1: Desktop Mirror
	m_pBtnMirrorOn->SetBounds( S( 280 ), S( 7 ), S( 262 ), S( 42 ) );
	m_pBtnMirrorOff->SetBounds( S( 554 ), S( 7 ), S( 262 ), S( 42 ) );

	// Row 2: 3D Weapon Models
	m_pBtnWorldWeaponsOn->SetBounds( S( 280 ), S( 7 ), S( 262 ), S( 42 ) );
	m_pBtnWorldWeaponsOff->SetBounds( S( 554 ), S( 7 ), S( 262 ), S( 42 ) );

	// Row 3: Laser Sight
	m_pBtnLaserOff->SetBounds( S( 280 ), S( 7 ), S( 262 ), S( 42 ) );
	m_pBtnLaserOn->SetBounds( S( 554 ), S( 7 ), S( 262 ), S( 42 ) );

	// Row 4: 2D Crosshair
	m_pBtnCrosshairOff->SetBounds( S( 280 ), S( 7 ), S( 262 ), S( 42 ) );
	m_pBtnCrosshairOn->SetBounds( S( 554 ), S( 7 ), S( 262 ), S( 42 ) );

	// Row 5: HUD Distance
	m_pBtnHudDistDec->SetBounds( S( 280 ), S( 7 ), S( 110 ), S( 42 ) );
	m_pLblHudDistVal->SetBounds( S( 400 ), S( 7 ), S( 296 ), S( 42 ) );
	m_pBtnHudDistInc->SetBounds( S( 706 ), S( 7 ), S( 110 ), S( 42 ) );

	// Row 6: Weapon Pitch Offset
	m_pBtnPitchDec->SetBounds( S( 280 ), S( 7 ), S( 110 ), S( 42 ) );
	m_pLblPitchVal->SetBounds( S( 400 ), S( 7 ), S( 296 ), S( 42 ) );
	m_pBtnPitchInc->SetBounds( S( 706 ), S( 7 ), S( 110 ), S( 42 ) );

	m_pLblGfxNote->SetBounds( S( 14 ), S( 446 ), S( 832 ), S( 30 ) );
}

//-----------------------------------------------------------------------------
// Scheme & custom dark HEV painting
//-----------------------------------------------------------------------------
void CHl2CoopVRMenuPanel::ApplySchemeSettings( vgui::IScheme *pScheme )
{
	BaseClass::ApplySchemeSettings( pScheme );
	SetBgColor( kColFrameBg );
	ApplyFontsAndLabelColors();
	RefreshControls();
}

void CHl2CoopVRMenuPanel::PaintBackground()
{
	int w = 0, h = 0;
	GetSize( w, h );

	// Main charcoal backdrop
	vgui::surface()->DrawSetColor( kColFrameBg );
	vgui::surface()->DrawFilledRect( 0, 0, w, h );

	// Custom modern header bar + HEV orange accent divider
	const int headerH = S( 52 );
	vgui::surface()->DrawSetColor( kColHeaderBg );
	vgui::surface()->DrawFilledRect( 2, 2, w - 2, headerH );

	vgui::surface()->DrawSetColor( kColAccent );
	vgui::surface()->DrawFilledRect( 2, headerH, w - 2, headerH + 2 );

	// Crisp 2px outer HEV amber frame border
	vgui::surface()->DrawSetColor( kColAccent );
	vgui::surface()->DrawOutlinedRect( 0, 0, w, h );
	vgui::surface()->DrawOutlinedRect( 1, 1, w - 1, h - 1 );
}

//-----------------------------------------------------------------------------
// Visibility & navigation
//-----------------------------------------------------------------------------
void CHl2CoopVRMenuPanel::OpenMenu()
{
	if ( engine && engine->IsInGame() && enginevgui && !enginevgui->IsGameUIVisible() )
	{
		engine->ClientCmd_Unrestricted( "gameui_activate\n" );
	}

	if ( enginevgui )
	{
		vgui::VPANEL gameuiPanel = enginevgui->GetPanel( PANEL_GAMEUIDLL );
		if ( gameuiPanel != 0 && GetVParent() != gameuiPanel )
		{
			SetParent( gameuiPanel );
		}
	}

	LayoutForViewport();
	RefreshControls();
	SetStatusText( "VR Settings Ready", kColTextMuted );

	SetVisible( true );
	SetEnabled( true );
	MoveToFront();
	Activate();
	RequestFocus();
}

void CHl2CoopVRMenuPanel::CloseMenu()
{
	Close();
	SetVisible( false );
}

void CHl2CoopVRMenuPanel::SelectTab( int nTab )
{
	if ( nTab < 0 || nTab >= kTabCount )
		return;

	m_nActiveTab = nTab;
	for ( int i = 0; i < kTabCount; ++i )
	{
		m_pTabPages[i]->SetVisible( i == m_nActiveTab );
	}
	RefreshControls();
}

//-----------------------------------------------------------------------------
// Sync all buttons, values & live bindings cheat-sheet from live ConVars
//-----------------------------------------------------------------------------
void CHl2CoopVRMenuPanel::RefreshControls()
{
	StyleButton( m_pBtnHeaderClose, VRBTN_RESET, m_hFontTab );

	// Tab bar buttons
	for ( int i = 0; i < kTabCount; ++i )
	{
		StyleButton( m_pTabBtns[i], ( i == m_nActiveTab ) ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontTab );
	}

	// Bottom bar buttons
	StyleButton( m_pBtnReset, VRBTN_RESET, m_hFontButton );
	StyleButton( m_pBtnSaveClose, VRBTN_SAVE, m_hFontTab );

	// --- Tab 0: Camera & Turn ---
	const bool bSnapTurn = ( GetCVarInt( "hl2vr_snap_turn", 1 ) != 0 );
	const float flSnapAngle = GetCVarFloat( "hl2vr_snap_turn_angle", 45.0f );
	const float flTurnSpeed = GetCVarFloat( "hl2vr_turn_speed", 120.0f );
	const int nMoveDir = GetCVarInt( "hl2vr_move_direction", 0 );
	const float flEyeHeight = GetCVarFloat( "hl2vr_eye_height_inches", 64.0f );
	m_flLastEyeHeight = flEyeHeight;

	StyleButton( m_pBtnSnapTurn,   bSnapTurn ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );
	StyleButton( m_pBtnSmoothTurn, !bSnapTurn ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );

	for ( int i = 0; i < 4; ++i )
	{
		bool bMatch = fabsf( flSnapAngle - (float)kSnapAngles[i] ) < 1.5f;
		StyleButton( m_pBtnSnapAngles[i], bMatch ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );
	}

	StyleButton( m_pBtnTurnSpeedDec, VRBTN_NORMAL, m_hFontButton );
	StyleButton( m_pBtnTurnSpeedInc, VRBTN_NORMAL, m_hFontButton );
	wchar_t wszBuf[64];
	V_swprintf_safe( wszBuf, L"%.0f\x00B0 / sec", flTurnSpeed );
	m_pLblTurnSpeedVal->SetText( wszBuf );

	StyleButton( m_pBtnMoveHead, ( nMoveDir == 0 ) ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );
	StyleButton( m_pBtnMoveHand, ( nMoveDir != 0 ) ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );

	StyleButton( m_pBtnEyeHeightDec, VRBTN_NORMAL, m_hFontTab );
	StyleButton( m_pBtnEyeHeightInc, VRBTN_NORMAL, m_hFontTab );
	StyleButton( m_pBtnCalibrateHeight, VRBTN_CYAN, m_hFontButton );
	char szBuf[64];
	Q_snprintf( szBuf, sizeof( szBuf ), "%.1f in", flEyeHeight );
	m_pLblEyeHeightVal->SetText( szBuf );

	// --- Tab 1: Controls & Binds ---
	int nPreset = clamp( GetCVarInt( "hl2vr_binding_preset", 0 ), 0, kBindingPresetCount - 1 );
	m_nLastPreset = nPreset;
	const bool bDuckToggle = ( GetCVarInt( "hl2vr_duck_toggle", 1 ) != 0 );
	const bool bFastSwitch = ( GetCVarInt( "hud_fastswitch", 1 ) != 0 );
	const float flDeadzone = GetCVarFloat( "hl2vr_deadzone", 0.18f );

	StyleButton( m_pBtnPresetPrev, VRBTN_NORMAL, m_hFontTab );
	StyleButton( m_pBtnPresetName, VRBTN_ACTIVE, m_hFontButton );
	StyleButton( m_pBtnPresetNext, VRBTN_NORMAL, m_hFontTab );
	m_pBtnPresetName->SetText( kBindingPresetNames[nPreset] );

	StyleButton( m_pBtnDuckToggle, bDuckToggle ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );
	StyleButton( m_pBtnDuckHold,   !bDuckToggle ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );

	StyleButton( m_pBtnFastSwitchOn,  bFastSwitch ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );
	StyleButton( m_pBtnFastSwitchOff, !bFastSwitch ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );

	StyleButton( m_pBtnDeadzoneDec, VRBTN_NORMAL, m_hFontButton );
	StyleButton( m_pBtnDeadzoneInc, VRBTN_NORMAL, m_hFontButton );
	Q_snprintf( szBuf, sizeof( szBuf ), "%.2f  (%d%%)", flDeadzone, (int)( flDeadzone * 100.0f + 0.5f ) );
	m_pLblDeadzoneVal->SetText( szBuf );

	UpdateBindingsCheatSheet();

	// --- Tab 2: VR & Graphics ---
	const float flScale = GetCVarFloat( "hl2vr_scale", 0.8f );
	const bool bMirror = ( GetCVarInt( "hl2vr_mirror", 1 ) != 0 );
	const bool bWorldWeapons = ( GetCVarInt( "hl2vr_worldmodel_weapons", 1 ) != 0 );
	const bool bLaserSight = ( GetCVarInt( "hl2vr_laser_sight", 0 ) != 0 );
	const bool bCrosshair = ( GetCVarInt( "hl2vr_2d_crosshair", 0 ) != 0 );
	const float flHudDist = GetCVarFloat( "vr_hud_forward", 80.0f );
	const float flPitchOff = GetCVarFloat( "hl2vr_hand_pitch_offset", 35.0f );

	for ( int i = 0; i < 4; ++i )
	{
		bool bMatch = fabsf( flScale - kRenderScales[i] ) < 0.03f;
		StyleButton( m_pBtnScale[i], bMatch ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );
	}

	StyleButton( m_pBtnMirrorOn,  bMirror ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );
	StyleButton( m_pBtnMirrorOff, !bMirror ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );

	StyleButton( m_pBtnWorldWeaponsOn,  bWorldWeapons ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );
	StyleButton( m_pBtnWorldWeaponsOff, !bWorldWeapons ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );

	StyleButton( m_pBtnLaserOff, !bLaserSight ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );
	StyleButton( m_pBtnLaserOn,  bLaserSight ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );

	StyleButton( m_pBtnCrosshairOff, !bCrosshair ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );
	StyleButton( m_pBtnCrosshairOn,  bCrosshair ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );

	StyleButton( m_pBtnHudDistDec, VRBTN_NORMAL, m_hFontButton );
	StyleButton( m_pBtnHudDistInc, VRBTN_NORMAL, m_hFontButton );
	Q_snprintf( szBuf, sizeof( szBuf ), "%.0f in", flHudDist );
	m_pLblHudDistVal->SetText( szBuf );

	StyleButton( m_pBtnPitchDec, VRBTN_NORMAL, m_hFontButton );
	StyleButton( m_pBtnPitchInc, VRBTN_NORMAL, m_hFontButton );
	V_swprintf_safe( wszBuf, L"%.0f\x00B0", flPitchOff );
	m_pLblPitchVal->SetText( wszBuf );
}

void CHl2CoopVRMenuPanel::UpdateBindingsCheatSheet()
{
	const int nPreset = clamp( GetCVarInt( "hl2vr_binding_preset", 0 ), 0, kBindingPresetCount - 1 );
	const bool bSnapTurn = ( GetCVarInt( "hl2vr_snap_turn", 1 ) != 0 );
	const int nSnapDeg = (int)( GetCVarFloat( "hl2vr_snap_turn_angle", 45.0f ) + 0.5f );
	const bool bDuckToggle = ( GetCVarInt( "hl2vr_duck_toggle", 1 ) != 0 );

	const char *pszDuckMode = bDuckToggle ? "Toggle" : "Hold";

	wchar_t wszWideRow0[80];
	if ( bSnapTurn )
	{
		V_swprintf_safe( wszWideRow0, L"Stick L/R: Snap Turn %d\x00B0", nSnapDeg );
	}
	else
	{
		V_swprintf_safe( wszWideRow0, L"Stick L/R: Smooth Turn" );
	}

	char szLeft[6][80];
	char szRight[6][80];
	bool bRightRow0Wide = false;
	bool bLeftRow0Wide = false;

	if ( nPreset == 0 )
	{
		// Quest Standard (HL:Alyx-style)
		Q_snprintf( szLeft[0],  sizeof( szLeft[0] ),  "Stick: Move" );
		Q_snprintf( szLeft[1],  sizeof( szLeft[1] ),  "Stick Click: Sprint" );
		Q_snprintf( szLeft[2],  sizeof( szLeft[2] ),  "Trigger: Alt Fire" );
		Q_snprintf( szLeft[3],  sizeof( szLeft[3] ),  "Grip: Duck (%s)", pszDuckMode );
		Q_snprintf( szLeft[4],  sizeof( szLeft[4] ),  "X: Flashlight" );
		Q_snprintf( szLeft[5],  sizeof( szLeft[5] ),  "Y: Esc Menu" );

		bRightRow0Wide = true;
		Q_snprintf( szRight[1], sizeof( szRight[1] ), "Stick U/D: Weapon Next / Prev" );
		Q_snprintf( szRight[2], sizeof( szRight[2] ), "Trigger: Fire / Menu Click" );
		Q_snprintf( szRight[3], sizeof( szRight[3] ), "Grip: Use (E)" );
		Q_snprintf( szRight[4], sizeof( szRight[4] ), "A: Jump   |   B: Reload" );
		Q_snprintf( szRight[5], sizeof( szRight[5] ), "Stick Click: Esc Menu" );
	}
	else if ( nPreset == 1 )
	{
		// Swap Jump / Duck
		Q_snprintf( szLeft[0],  sizeof( szLeft[0] ),  "Stick: Move" );
		Q_snprintf( szLeft[1],  sizeof( szLeft[1] ),  "Stick Click: Sprint" );
		Q_snprintf( szLeft[2],  sizeof( szLeft[2] ),  "Trigger: Alt Fire" );
		Q_snprintf( szLeft[3],  sizeof( szLeft[3] ),  "Grip: Jump" );
		Q_snprintf( szLeft[4],  sizeof( szLeft[4] ),  "X: Flashlight" );
		Q_snprintf( szLeft[5],  sizeof( szLeft[5] ),  "Y: Esc Menu" );

		bRightRow0Wide = true;
		Q_snprintf( szRight[1], sizeof( szRight[1] ), "Stick U/D: Weapon Next / Prev" );
		Q_snprintf( szRight[2], sizeof( szRight[2] ), "Trigger: Fire / Menu Click" );
		Q_snprintf( szRight[3], sizeof( szRight[3] ), "Grip: Use (E)" );
		Q_snprintf( szRight[4], sizeof( szRight[4] ), "A: Duck (%s)  |  B: Reload", pszDuckMode );
		Q_snprintf( szRight[5], sizeof( szRight[5] ), "Stick Click: Esc Menu" );
	}
	else if ( nPreset == 2 )
	{
		// Swap Grip Use / Sprint
		Q_snprintf( szLeft[0],  sizeof( szLeft[0] ),  "Stick: Move" );
		Q_snprintf( szLeft[1],  sizeof( szLeft[1] ),  "Stick Click: Use (E)" );
		Q_snprintf( szLeft[2],  sizeof( szLeft[2] ),  "Trigger: Alt Fire" );
		Q_snprintf( szLeft[3],  sizeof( szLeft[3] ),  "Grip: Duck (%s)", pszDuckMode );
		Q_snprintf( szLeft[4],  sizeof( szLeft[4] ),  "X: Flashlight" );
		Q_snprintf( szLeft[5],  sizeof( szLeft[5] ),  "Y: Esc Menu" );

		bRightRow0Wide = true;
		Q_snprintf( szRight[1], sizeof( szRight[1] ), "Stick U/D: Weapon Next / Prev" );
		Q_snprintf( szRight[2], sizeof( szRight[2] ), "Trigger: Fire / Menu Click" );
		Q_snprintf( szRight[3], sizeof( szRight[3] ), "Grip: Sprint" );
		Q_snprintf( szRight[4], sizeof( szRight[4] ), "A: Jump   |   B: Reload" );
		Q_snprintf( szRight[5], sizeof( szRight[5] ), "Stick Click: Esc Menu" );
	}
	else
	{
		// Left-Handed Swap (Move<->Turn, Fire<->AltFire, Use<->Duck)
		bLeftRow0Wide = true;
		Q_snprintf( szLeft[1],  sizeof( szLeft[1] ),  "Stick U/D: Weapon Next / Prev" );
		Q_snprintf( szLeft[2],  sizeof( szLeft[2] ),  "Trigger: Fire / Menu Click" );
		Q_snprintf( szLeft[3],  sizeof( szLeft[3] ),  "Grip: Use (E)" );
		Q_snprintf( szLeft[4],  sizeof( szLeft[4] ),  "Stick Click: Sprint" );
		Q_snprintf( szLeft[5],  sizeof( szLeft[5] ),  "X: Flashlight   |   Y: Esc Menu" );

		Q_snprintf( szRight[0], sizeof( szRight[0] ), "Stick: Move" );
		Q_snprintf( szRight[1], sizeof( szRight[1] ), "Stick Click: Esc Menu" );
		Q_snprintf( szRight[2], sizeof( szRight[2] ), "Trigger: Alt Fire" );
		Q_snprintf( szRight[3], sizeof( szRight[3] ), "Grip: Duck (%s)", pszDuckMode );
		Q_snprintf( szRight[4], sizeof( szRight[4] ), "A: Jump   |   B: Reload" );
		Q_snprintf( szRight[5], sizeof( szRight[5] ), " " );
	}

	for ( int i = 0; i < 6; ++i )
	{
		if ( i == 0 && bLeftRow0Wide )
			m_pLblBindLeft[0]->SetText( wszWideRow0 );
		else
			m_pLblBindLeft[i]->SetText( szLeft[i] );

		if ( i == 0 && bRightRow0Wide )
			m_pLblBindRight[0]->SetText( wszWideRow0 );
		else
			m_pLblBindRight[i]->SetText( szRight[i] );
	}
}

void CHl2CoopVRMenuPanel::SetStatusText( const char *pszStatus, const Color &col )
{
	if ( !m_pLblStatus )
		return;
	m_pLblStatus->SetText( pszStatus ? pszStatus : "" );
	m_pLblStatus->SetFgColor( col );
}

//-----------------------------------------------------------------------------
// Standing Eye Height Calibration
//-----------------------------------------------------------------------------
void CHl2CoopVRMenuPanel::CalibrateStandingHeight()
{
	if ( g_pCVar && g_pCVar->FindCommand( "hl2vr_calibrate_height" ) )
	{
		engine->ClientCmd_Unrestricted( "hl2vr_calibrate_height\n" );
		SetStatusText( "Calibrating eye height from HMD...", kColTextCyan );
		return;
	}

	const float flCurOffset = GetCVarFloat( "hl2vr_eye_height_inches", 64.0f );
	const float flRawZ = g_Hl2CoopVR.GetMideyePose().GetTranslation().z + flCurOffset;
	if ( flRawZ > 15.0f && flRawZ < 96.0f )
	{
		const float flCalibrated = clamp( flRawZ, 30.0f, 84.0f );
		SetCVarFloat( "hl2vr_eye_height_inches", flCalibrated );
		char szMsg[64];
		Q_snprintf( szMsg, sizeof( szMsg ), "Height calibrated: %.1f in", flCalibrated );
		SetStatusText( szMsg, kColTextCyan );
	}
	else
	{
		SetStatusText( "HMD pose unavailable - adjust with - / +", kColTextAccent );
	}
}

//-----------------------------------------------------------------------------
// Restore optimal VR defaults across all 3 tabs
//-----------------------------------------------------------------------------
void CHl2CoopVRMenuPanel::ResetToVRDefaults()
{
	// Camera & Turn
	SetCVarInt( "hl2vr_snap_turn", 1 );
	SetCVarFloat( "hl2vr_snap_turn_angle", 45.0f );
	SetCVarFloat( "hl2vr_turn_speed", 120.0f );
	SetCVarInt( "hl2vr_move_direction", 0 );
	SetCVarFloat( "hl2vr_eye_height_inches", 64.0f );

	// Controls & Binds
	SetCVarInt( "hl2vr_binding_preset", 0 );
	SetCVarInt( "hl2vr_duck_toggle", 1 );
	SetCVarInt( "hud_fastswitch", 1 );
	SetCVarFloat( "hl2vr_deadzone", 0.18f );

	// VR & Graphics
	SetCVarFloat( "hl2vr_scale", 0.8f );
	SetCVarInt( "hl2vr_mirror", 1 );
	SetCVarInt( "hl2vr_worldmodel_weapons", 1 );
	SetCVarInt( "hl2vr_laser_sight", 0 );
	SetCVarInt( "hl2vr_2d_crosshair", 0 );
	SetCVarFloat( "vr_hud_forward", 80.0f );
	SetCVarFloat( "hl2vr_hand_pitch_offset", 35.0f );

	RefreshControls();
	SetStatusText( "VR defaults restored", kColTextAccent );
}

//-----------------------------------------------------------------------------
// Button command handler
//-----------------------------------------------------------------------------
void CHl2CoopVRMenuPanel::OnCommand( const char *pszCommand )
{
	if ( !pszCommand || !pszCommand[0] )
		return;

	if ( Q_stricmp( pszCommand, "close_menu" ) == 0 ) { CloseMenu(); return; }

	// Tabs
	if ( Q_stricmp( pszCommand, "tab_0" ) == 0 ) { SelectTab( kTabCamera ); return; }
	if ( Q_stricmp( pszCommand, "tab_1" ) == 0 ) { SelectTab( kTabControls ); return; }
	if ( Q_stricmp( pszCommand, "tab_2" ) == 0 ) { SelectTab( kTabGraphics ); return; }

	// Bottom bar
	if ( Q_stricmp( pszCommand, "save_close" ) == 0 )
	{
		if ( engine )
		{
			engine->ClientCmd_Unrestricted( "host_writeconfig\n" );
		}
		SetStatusText( "Saved to config.cfg", kColTextCyan );
		CloseMenu();
		return;
	}
	if ( Q_stricmp( pszCommand, "reset_defaults" ) == 0 )
	{
		ResetToVRDefaults();
		return;
	}

	// Tab 0: Camera & Turn
	if ( Q_stricmp( pszCommand, "turn_snap" ) == 0 )
	{
		SetCVarInt( "hl2vr_snap_turn", 1 );
		SetStatusText( "Turn mode: Snap Turn", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "turn_smooth" ) == 0 )
	{
		SetCVarInt( "hl2vr_snap_turn", 0 );
		SetStatusText( "Turn mode: Smooth Turn", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "snap_30" ) == 0 )
	{
		SetCVarFloat( "hl2vr_snap_turn_angle", 30.0f );
		SetStatusText( "Snap angle: 30 deg", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "snap_45" ) == 0 )
	{
		SetCVarFloat( "hl2vr_snap_turn_angle", 45.0f );
		SetStatusText( "Snap angle: 45 deg", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "snap_60" ) == 0 )
	{
		SetCVarFloat( "hl2vr_snap_turn_angle", 60.0f );
		SetStatusText( "Snap angle: 60 deg", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "snap_90" ) == 0 )
	{
		SetCVarFloat( "hl2vr_snap_turn_angle", 90.0f );
		SetStatusText( "Snap angle: 90 deg", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "turnspeed_dec" ) == 0 )
	{
		float v = clamp( GetCVarFloat( "hl2vr_turn_speed", 120.0f ) - 20.0f, 40.0f, 300.0f );
		SetCVarFloat( "hl2vr_turn_speed", v );
	}
	else if ( Q_stricmp( pszCommand, "turnspeed_inc" ) == 0 )
	{
		float v = clamp( GetCVarFloat( "hl2vr_turn_speed", 120.0f ) + 20.0f, 40.0f, 300.0f );
		SetCVarFloat( "hl2vr_turn_speed", v );
	}
	else if ( Q_stricmp( pszCommand, "movedir_head" ) == 0 )
	{
		SetCVarInt( "hl2vr_move_direction", 0 );
		SetStatusText( "Move direction: Head (HMD)", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "movedir_hand" ) == 0 )
	{
		SetCVarInt( "hl2vr_move_direction", 1 );
		SetStatusText( "Move direction: Left Hand", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "eyeheight_dec" ) == 0 )
	{
		float v = clamp( GetCVarFloat( "hl2vr_eye_height_inches", 64.0f ) - 1.0f, 30.0f, 84.0f );
		SetCVarFloat( "hl2vr_eye_height_inches", v );
	}
	else if ( Q_stricmp( pszCommand, "eyeheight_inc" ) == 0 )
	{
		float v = clamp( GetCVarFloat( "hl2vr_eye_height_inches", 64.0f ) + 1.0f, 30.0f, 84.0f );
		SetCVarFloat( "hl2vr_eye_height_inches", v );
	}
	else if ( Q_stricmp( pszCommand, "calibrate_height" ) == 0 )
	{
		CalibrateStandingHeight();
	}

	// Tab 1: Controls & Binds
	else if ( Q_stricmp( pszCommand, "preset_prev" ) == 0 )
	{
		int p = GetCVarInt( "hl2vr_binding_preset", 0 );
		p = ( p + kBindingPresetCount - 1 ) % kBindingPresetCount;
		SetCVarInt( "hl2vr_binding_preset", p );
		SetStatusText( kBindingPresetNames[p], kColTextAccent );
	}
	else if ( Q_stricmp( pszCommand, "preset_next" ) == 0 )
	{
		int p = GetCVarInt( "hl2vr_binding_preset", 0 );
		p = ( p + 1 ) % kBindingPresetCount;
		SetCVarInt( "hl2vr_binding_preset", p );
		SetStatusText( kBindingPresetNames[p], kColTextAccent );
	}
	else if ( Q_stricmp( pszCommand, "duck_toggle" ) == 0 )
	{
		SetCVarInt( "hl2vr_duck_toggle", 1 );
		SetStatusText( "Crouch: Toggle", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "duck_hold" ) == 0 )
	{
		SetCVarInt( "hl2vr_duck_toggle", 0 );
		SetStatusText( "Crouch: Hold", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "fastswitch_on" ) == 0 )
	{
		SetCVarInt( "hud_fastswitch", 1 );
		SetStatusText( "Fast Weapon Switch: On", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "fastswitch_off" ) == 0 )
	{
		SetCVarInt( "hud_fastswitch", 0 );
		SetStatusText( "Fast Weapon Switch: Off", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "deadzone_dec" ) == 0 )
	{
		float v = clamp( GetCVarFloat( "hl2vr_deadzone", 0.18f ) - 0.05f, 0.05f, 0.50f );
		v = floorf( v * 100.0f + 0.5f ) / 100.0f;
		SetCVarFloat( "hl2vr_deadzone", v );
	}
	else if ( Q_stricmp( pszCommand, "deadzone_inc" ) == 0 )
	{
		float v = clamp( GetCVarFloat( "hl2vr_deadzone", 0.18f ) + 0.05f, 0.05f, 0.50f );
		v = floorf( v * 100.0f + 0.5f ) / 100.0f;
		SetCVarFloat( "hl2vr_deadzone", v );
	}

	// Tab 2: VR & Graphics
	else if ( Q_stricmp( pszCommand, "scale_07" ) == 0 )
	{
		SetCVarFloat( "hl2vr_scale", 0.7f );
		SetStatusText( "Scale 0.7 (restart / mat_reset_rendertargets)", kColTextAccent );
	}
	else if ( Q_stricmp( pszCommand, "scale_08" ) == 0 )
	{
		SetCVarFloat( "hl2vr_scale", 0.8f );
		SetStatusText( "Scale 0.8 (restart / mat_reset_rendertargets)", kColTextAccent );
	}
	else if ( Q_stricmp( pszCommand, "scale_09" ) == 0 )
	{
		SetCVarFloat( "hl2vr_scale", 0.9f );
		SetStatusText( "Scale 0.9 (restart / mat_reset_rendertargets)", kColTextAccent );
	}
	else if ( Q_stricmp( pszCommand, "scale_10" ) == 0 )
	{
		SetCVarFloat( "hl2vr_scale", 1.0f );
		SetStatusText( "Scale 1.0 (restart / mat_reset_rendertargets)", kColTextAccent );
	}
	else if ( Q_stricmp( pszCommand, "mirror_on" ) == 0 )
	{
		SetCVarInt( "hl2vr_mirror", 1 );
		SetStatusText( "Desktop Mirror: On", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "mirror_off" ) == 0 )
	{
		SetCVarInt( "hl2vr_mirror", 0 );
		SetStatusText( "Desktop Mirror: Off", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "worldwpns_on" ) == 0 )
	{
		SetCVarInt( "hl2vr_worldmodel_weapons", 1 );
		SetStatusText( "Weapons: 360 World Models", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "worldwpns_off" ) == 0 )
	{
		SetCVarInt( "hl2vr_worldmodel_weapons", 0 );
		SetStatusText( "Weapons: Legacy ViewModel", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "laser_off" ) == 0 )
	{
		SetCVarInt( "hl2vr_laser_sight", 0 );
		SetStatusText( "Laser Sight: Off (Iron Sights)", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "laser_on" ) == 0 )
	{
		SetCVarInt( "hl2vr_laser_sight", 1 );
		SetStatusText( "Laser Sight: On", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "crosshair_off" ) == 0 )
	{
		SetCVarInt( "hl2vr_2d_crosshair", 0 );
		SetStatusText( "2D Crosshair: Off", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "crosshair_on" ) == 0 )
	{
		SetCVarInt( "hl2vr_2d_crosshair", 1 );
		SetStatusText( "2D Crosshair: On", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "huddist_dec" ) == 0 )
	{
		float v = clamp( GetCVarFloat( "vr_hud_forward", 80.0f ) - 10.0f, 40.0f, 140.0f );
		SetCVarFloat( "vr_hud_forward", v );
	}
	else if ( Q_stricmp( pszCommand, "huddist_inc" ) == 0 )
	{
		float v = clamp( GetCVarFloat( "vr_hud_forward", 80.0f ) + 10.0f, 40.0f, 140.0f );
		SetCVarFloat( "vr_hud_forward", v );
	}
	else if ( Q_stricmp( pszCommand, "pitch_dec" ) == 0 )
	{
		float v = clamp( GetCVarFloat( "hl2vr_hand_pitch_offset", 35.0f ) - 5.0f, -30.0f, 75.0f );
		SetCVarFloat( "hl2vr_hand_pitch_offset", v );
	}
	else if ( Q_stricmp( pszCommand, "pitch_inc" ) == 0 )
	{
		float v = clamp( GetCVarFloat( "hl2vr_hand_pitch_offset", 35.0f ) + 5.0f, -30.0f, 75.0f );
		SetCVarFloat( "hl2vr_hand_pitch_offset", v );
	}
	else
	{
		BaseClass::OnCommand( pszCommand );
		return;
	}

	RefreshControls();
}

void CHl2CoopVRMenuPanel::OnKeyCodeTyped( vgui::KeyCode code )
{
	if ( code == KEY_ESCAPE )
	{
		CloseMenu();
		return;
	}

	BaseClass::OnKeyCodeTyped( code );
}

void CHl2CoopVRMenuPanel::OnTick()
{
	BaseClass::OnTick();

	if ( !IsVisible() )
		return;

	if ( engine && engine->IsInGame() && enginevgui && !enginevgui->IsGameUIVisible() )
	{
		SetVisible( false );
		return;
	}

	// Re-layout cleanly if screen resolution changed (VR 1024x768 <-> desktop)
	if ( vgui::surface() )
	{
		int sw = 0, sh = 0;
		vgui::surface()->GetScreenSize( sw, sh );
		if ( sw > 0 && sh > 0 && ( sw != m_nLastScreenW || sh != m_nLastScreenH ) )
		{
			LayoutForViewport();
			RefreshControls();
		}
	}

	const float flCurEyeHeight = GetCVarFloat( "hl2vr_eye_height_inches", 64.0f );
	const int nCurPreset = clamp( GetCVarInt( "hl2vr_binding_preset", 0 ), 0, kBindingPresetCount - 1 );
	if ( fabsf( flCurEyeHeight - m_flLastEyeHeight ) > 0.05f || nCurPreset != m_nLastPreset )
	{
		if ( fabsf( flCurEyeHeight - m_flLastEyeHeight ) > 0.05f )
		{
			char szMsg[64];
			Q_snprintf( szMsg, sizeof( szMsg ), "Height calibrated: %.1f in", flCurEyeHeight );
			SetStatusText( szMsg, kColTextCyan );
		}
		RefreshControls();
	}
}

void CHl2CoopVRMenuPanel::FireGameEvent( IGameEvent *pEvent )
{
	if ( !pEvent )
		return;

	if ( Q_stricmp( pEvent->GetName(), "gameui_hidden" ) == 0 )
	{
		if ( IsVisible() )
		{
			SetVisible( false );
		}
	}
}

//-----------------------------------------------------------------------------
// Public C++ API & Console Command
//-----------------------------------------------------------------------------
void HL2VRMenu_Show( bool bShow )
{
	if ( !bShow )
	{
		if ( g_pHl2CoopVRMenu )
		{
			g_pHl2CoopVRMenu->CloseMenu();
		}
		return;
	}

	if ( !g_pHl2CoopVRMenu )
	{
		g_pHl2CoopVRMenu = new CHl2CoopVRMenuPanel();
	}

	g_pHl2CoopVRMenu->OpenMenu();
}

void HL2VRMenu_Toggle()
{
	if ( g_pHl2CoopVRMenu && g_pHl2CoopVRMenu->IsVisible() )
	{
		HL2VRMenu_Show( false );
	}
	else
	{
		HL2VRMenu_Show( true );
	}
}

bool HL2VRMenu_IsVisible()
{
	return ( g_pHl2CoopVRMenu != NULL && g_pHl2CoopVRMenu->IsVisible() );
}

void HL2VRMenu_Shutdown()
{
	if ( g_pHl2CoopVRMenu )
	{
		g_pHl2CoopVRMenu->MarkForDeletion();
		g_pHl2CoopVRMenu = NULL;
	}
}

CON_COMMAND( hl2vr_menu, "Open HL2 Co-op VR Settings menu" )
{
	HL2VRMenu_Toggle();
}
