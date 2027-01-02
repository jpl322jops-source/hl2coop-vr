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

#ifdef _MSC_VER
#pragma execution_character_set("utf-8")
#endif

static void SetMenuText( vgui::Label *label, const char *text )
{
	wchar_t wide[256] = {};
	V_UTF8ToUnicode( text ? text : "", wide, sizeof( wide ) );
	label->SetText( wide );
}

namespace
{
	// Reference design grid (1:1 crisp on 1024x768 VR and 1920x1080 desktop;
	// scales down cleanly if screen is ever smaller such as 640x480).
	static const int kDesignWide = 900;
	static const int kDesignTall = 680;

	static const int kTabCamera   = 0;
	static const int kTabControls = 1;
	static const int kTabGraphics = 2;
	static const int kTabModel    = 3;
	static const int kTabCount    = 4;

	static const int kModelCatAll     = 0;
	static const int kModelCatRebels  = 1;
	static const int kModelCatCombine = 2;
	static const int kModelsPerPage   = 10;

	struct PlayerModelEntry_t
	{
		const char *pszPath;
		const char *pszLabel;
		int nCategory;
	};

	static const PlayerModelEntry_t kPlayerModels[] =
	{
		{ "models/humans/group03/male_01.mdl",           "Повстанец М-01",        kModelCatRebels },
		{ "models/humans/group03/male_02.mdl",           "Повстанец М-02",        kModelCatRebels },
		{ "models/humans/group03/male_03.mdl",           "Повстанец М-03",        kModelCatRebels },
		{ "models/humans/group03/male_04.mdl",           "Повстанец М-04",        kModelCatRebels },
		{ "models/humans/group03/male_05.mdl",           "Повстанец М-05",        kModelCatRebels },
		{ "models/humans/group03/male_06.mdl",           "Повстанец М-06",        kModelCatRebels },
		{ "models/humans/group03/male_07.mdl",           "Повстанец М-07",        kModelCatRebels },
		{ "models/humans/group03/male_08.mdl",           "Повстанец М-08",        kModelCatRebels },
		{ "models/humans/group03/male_09.mdl",           "Повстанец М-09",        kModelCatRebels },
		{ "models/humans/group03/female_01.mdl",         "Повстанец Ж-01",        kModelCatRebels },
		{ "models/humans/group03/female_02.mdl",         "Повстанец Ж-02",        kModelCatRebels },
		{ "models/humans/group03/female_03.mdl",         "Повстанец Ж-03",        kModelCatRebels },
		{ "models/humans/group03/female_04.mdl",         "Повстанец Ж-04",        kModelCatRebels },
		{ "models/humans/group03/female_06.mdl",         "Повстанец Ж-06",        kModelCatRebels },
		{ "models/humans/group03/female_07.mdl",         "Повстанец Ж-07",        kModelCatRebels },
		{ "models/combine_soldier.mdl",                  "Солдат Альянса",        kModelCatCombine },
		{ "models/combine_soldier_prisonguard.mdl",      "Охранник Нова Просп.",  kModelCatCombine },
		{ "models/combine_super_soldier.mdl",            "Элитный солдат",        kModelCatCombine },
		{ "models/police.mdl",                           "Метрокоп (ГО)",         kModelCatCombine },
	};
	static const int kPlayerModelCount = ARRAYSIZE( kPlayerModels );

	static int FindPlayerModelIndex( const char *pszPath )
	{
		if ( !pszPath || !pszPath[0] )
			return -1;
		for ( int i = 0; i < kPlayerModelCount; ++i )
		{
			if ( Q_stricmp( kPlayerModels[i].pszPath, pszPath ) == 0 )
				return i;
		}
		return -1;
	}

	static const int kSnapAngles[4] = { 30, 45, 60, 90 };
	static const float kRenderScales[4] = { 0.7f, 0.8f, 0.9f, 1.0f };
	static const int kBindingPresetCount = 4;

	static const char *kBindingPresetNames[kBindingPresetCount] =
	{
		"Quest",
		"Прыжок ↔ присед",
		"Действие ↔ бег",
		"Для левшей"
	};

	static const int kVRPhysButtonCount = 8;
	static const char *kVRPhysButtonNames[kVRPhysButtonCount] =
	{
		"Лев. хват",
		"Прав. хват",
		"Кнопка A",
		"Кнопка B",
		"Кнопка X",
		"Лев. стик",
		"Лев. курок",
		"Прав. курок"
	};

	struct VRBindActionDef_t
	{
		const char *pszLabel;
		const char *pszCVar;
		int nDefaultBtn[kBindingPresetCount]; // default button ID per preset 0..3
	};

	static const int kVRBindActionCount = 8;
	static const VRBindActionDef_t kVRBindActions[kVRBindActionCount] =
	{
		{ "Огонь",        "hl2vr_bind_fire",       { 7, 7, 7, 6 } },
		{ "Альт-огонь",   "hl2vr_bind_altfire",    { 6, 6, 6, 7 } },
		{ "Взять / E",    "hl2vr_bind_use",        { 1, 1, 5, 0 } },
		{ "Прыжок",       "hl2vr_bind_jump",       { 2, 0, 2, 2 } },
		{ "Перезарядка",  "hl2vr_bind_reload",     { 3, 3, 3, 3 } },
		{ "Присед",       "hl2vr_bind_duck",       { 0, 2, 0, 1 } },
		{ "Бег",          "hl2vr_bind_sprint",     { 5, 5, 1, 5 } },
		{ "Фонарик",      "hl2vr_bind_flashlight", { 4, 4, 4, 4 } },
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

	//-------------------------------------------------------------------------
	// Pure-VGUI 2D Player Model Card (100% VR-safe; never touches 3D state)
	//-------------------------------------------------------------------------
	class CVRModelCardPanel : public vgui::Panel
	{
		DECLARE_CLASS_SIMPLE( CVRModelCardPanel, vgui::Panel );
	public:
		CVRModelCardPanel( vgui::Panel *pParent, const char *pszName )
			: BaseClass( pParent, pszName )
			, m_nCategory( kModelCatRebels )
			, m_bActive( false )
			, m_hEmblemFont( vgui::INVALID_FONT )
			, m_hInfoFont( vgui::INVALID_FONT )
			, m_nLastH( 0 )
		{
			m_szPath[0] = '\0';
			SetPaintBackgroundEnabled( false );
			SetPaintBorderEnabled( false );
		}

		void SetModelInfo( const char *pszPath, int nCategory, bool bActive )
		{
			Q_strncpy( m_szPath, pszPath ? pszPath : "", sizeof( m_szPath ) );
			m_nCategory = nCategory;
			m_bActive = bActive;
		}

		virtual void Paint() OVERRIDE
		{
			vgui::ISurface *pSurf = vgui::surface();
			int w = GetWide(), h = GetTall();
			if ( !pSurf || w <= 0 || h <= 0 )
				return;

			if ( m_hEmblemFont == vgui::INVALID_FONT || m_nLastH != h )
			{
				m_nLastH = h;
				if ( m_hEmblemFont == vgui::INVALID_FONT )
					m_hEmblemFont = pSurf->CreateFont();
				if ( m_hInfoFont == vgui::INVALID_FONT )
					m_hInfoFont = pSurf->CreateFont();

				int embTall = MAX( 36, (int)( h * 0.42f ) );
				int infTall = MAX( 12, (int)( h * 0.085f ) );
				if ( !pSurf->SetFontGlyphSet( m_hEmblemFont, "Verdana", embTall, 900, 0, 0, vgui::ISurface::FONTFLAG_ANTIALIAS ) )
					pSurf->SetFontGlyphSet( m_hEmblemFont, "DejaVu Sans", embTall, 900, 0, 0, vgui::ISurface::FONTFLAG_ANTIALIAS );
				if ( !pSurf->SetFontGlyphSet( m_hInfoFont, "Verdana", infTall, 600, 0, 0, vgui::ISurface::FONTFLAG_ANTIALIAS ) )
					pSurf->SetFontGlyphSet( m_hInfoFont, "DejaVu Sans", infTall, 600, 0, 0, vgui::ISurface::FONTFLAG_ANTIALIAS );
			}

			const bool bRebel = ( m_nCategory == kModelCatRebels );
			const Color colAccent = bRebel ? Color( 255, 162, 32, 255 ) : Color( 76, 198, 242, 255 );
			const Color colGlow   = bRebel ? Color( 255, 148, 24, 34 )  : Color( 52, 166, 224, 34 );

			pSurf->DrawSetColor( 14, 19, 28, 255 );
			pSurf->DrawFilledRect( 0, 0, w, h );

			// Subtle faction accent glow box
			int boxS = MIN( w - 40, (int)( h * 0.62f ) );
			int bx = ( w - boxS ) / 2;
			int by = (int)( h * 0.10f );
			pSurf->DrawSetColor( colGlow );
			pSurf->DrawFilledRect( bx, by, bx + boxS, by + boxS );
			pSurf->DrawSetColor( colAccent );
			pSurf->DrawOutlinedRect( bx, by, bx + boxS, by + boxS );

			// Faction emblem
			const wchar_t *wszSym = bRebel ? L"\x03BB" : L"\x2295";
			int tw = 0, th = 0;
			pSurf->GetTextSize( m_hEmblemFont, wszSym, tw, th );
			pSurf->DrawSetTextFont( m_hEmblemFont );
			pSurf->DrawSetTextColor( colAccent );
			pSurf->DrawSetTextPos( bx + ( boxS - tw ) / 2, by + ( boxS - th ) / 2 - 2 );
			pSurf->DrawPrintText( wszSym, 1 );

			// Equipped badge
			if ( m_bActive )
			{
				wchar_t wszAct[32] = {};
				V_UTF8ToUnicode( "АКТИВНА", wszAct, sizeof( wszAct ) );
				int aw = 0, ah = 0;
				pSurf->GetTextSize( m_hInfoFont, wszAct, aw, ah );
				int badgeW = aw + 18;
				int badgeH = ah + 6;
				int badgeX = ( w - badgeW ) / 2;
				int badgeY = by + boxS + 8;
				pSurf->DrawSetColor( 40, 146, 84, 235 );
				pSurf->DrawFilledRect( badgeX, badgeY, badgeX + badgeW, badgeY + badgeH );
				pSurf->DrawSetTextFont( m_hInfoFont );
				pSurf->DrawSetTextColor( 245, 250, 255, 255 );
				pSurf->DrawSetTextPos( badgeX + 9, badgeY + 3 );
				pSurf->DrawPrintText( wszAct, (int)wcslen( wszAct ) );
			}

			// Model filename at bottom
			const char *pszBase = V_UnqualifiedFileName( m_szPath );
			wchar_t wszFile[96] = {};
			V_UTF8ToUnicode( pszBase ? pszBase : "", wszFile, sizeof( wszFile ) );
			int fw = 0, fh = 0;
			pSurf->GetTextSize( m_hInfoFont, wszFile, fw, fh );
			pSurf->DrawSetTextFont( m_hInfoFont );
			pSurf->DrawSetTextColor( 162, 178, 198, 220 );
			pSurf->DrawSetTextPos( ( w - fw ) / 2, h - fh - 8 );
			pSurf->DrawPrintText( wszFile, (int)wcslen( wszFile ) );

			// Crisp border
			pSurf->DrawSetColor( colAccent );
			pSurf->DrawOutlinedRect( 0, 0, w, h );
		}

	private:
		char m_szPath[128];
		int m_nCategory;
		bool m_bActive;
		vgui::HFont m_hEmblemFont;
		vgui::HFont m_hInfoFont;
		int m_nLastH;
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
	void BuildTabModel();

	void LayoutTabCamera();
	void LayoutTabControls();
	void LayoutTabGraphics();
	void LayoutTabModel();

	void SelectTab( int nTab );
	void UpdateBindingsCheatSheet();
	void RefreshTabModel();
	void ApplyPlayerModelByIndex( int nModelIdx, bool bApplyNow );
	int BuildFilteredModelList( int *pOutIndices, int nMax ) const;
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
	CVRMenuBoxPanel *m_pCamCards[6];
	vgui::Label *m_pLblCamRows[6];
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
	vgui::Button *m_pBtnClimbOn;
	vgui::Button *m_pBtnClimbOff;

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
	vgui::Button *m_pBtnResetBinds;
	vgui::Label *m_pLblBindAction[kVRBindActionCount];
	vgui::Button *m_pBtnBindAction[kVRBindActionCount];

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

	// Tab 3: Synergy-style Player Model Selector
	int m_nModelCategory;
	int m_nModelPage;
	int m_nSelectedModelIdx;
	int m_nSlotModelIdx[kModelsPerPage];
	CVRMenuBoxPanel *m_pModelFilterBar;
	CVRMenuBoxPanel *m_pModelListBox;
	CVRMenuBoxPanel *m_pModelPreviewBox;
	vgui::Button *m_pBtnModelCatAll;
	vgui::Button *m_pBtnModelCatRebels;
	vgui::Button *m_pBtnModelCatCombine;
	vgui::Button *m_pBtnModelRandom;
	vgui::Button *m_pBtnModelSlots[kModelsPerPage];
	vgui::Button *m_pBtnModelPrevPage;
	vgui::Label *m_pLblModelPage;
	vgui::Button *m_pBtnModelNextPage;
	vgui::Label *m_pLblModelPreviewName;
	vgui::Label *m_pLblModelPreviewGroup;
	CVRModelCardPanel *m_pModelCard;
	vgui::Button *m_pBtnModelPrevOne;
	vgui::Button *m_pBtnModelNextOne;
	vgui::Button *m_pBtnModelApply;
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
	, m_nModelCategory( kModelCatAll )
	, m_nModelPage( 0 )
	, m_nSelectedModelIdx( 0 )
	, m_pModelCard( NULL )
{
	for ( int i = 0; i < kModelsPerPage; ++i )
		m_nSlotModelIdx[i] = -1;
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

	m_pLblHeaderTitle = CreateVRLabel( this, "LblHeaderTitle", "Настройки VR", vgui::Label::a_west );
	m_pBtnHeaderClose = CreateVRButton( this, "BtnHeaderClose", "X", "close_menu" );

	// Top tab buttons & tab pages
	const char *tabLabels[kTabCount] = { "Движение", "Управление", "Изображение", "Модель" };
	const char *tabCmds[kTabCount]   = { "tab_0", "tab_1", "tab_2", "tab_3" };
	for ( int i = 0; i < kTabCount; ++i )
	{
		m_pTabBtns[i] = CreateVRButton( this, tabCmds[i], tabLabels[i], tabCmds[i] );
		m_pTabPages[i] = new CVRMenuBoxPanel( this, "TabPage", kColPageBg, kColBorder );
		m_pTabPages[i]->SetVisible( i == m_nActiveTab );
	}

	BuildTabCamera();
	BuildTabControls();
	BuildTabGraphics();
	BuildTabModel();

	// Bottom action bar
	m_pBtnReset     = CreateVRButton( this, "BtnReset", "Сбросить", "reset_defaults" );
	m_pLblStatus    = CreateVRLabel( this, "LblStatus", "Выбор кнопки — правый курок", vgui::Label::a_center );
	m_pBtnSaveClose = CreateVRButton( this, "BtnSaveClose", "Сохранить", "save_close" );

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
	vgui::Button *pBtn = new vgui::Button( pParent, pszName, "", this, pszCmd );
	SetMenuText( pBtn, pszText );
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
	vgui::Label *pLbl = new vgui::Label( pParent, pszName, "" );
	SetMenuText( pLbl, pszText );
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

	const int flags = vgui::ISurface::FONTFLAG_ANTIALIAS;
	const int tallTitle = MAX( 16, S( 28 ) );
	const int tallTab   = MAX( 14, S( 22 ) );
	const int tallBtn   = MAX( 13, S( 20 ) );
	const int tallLbl   = MAX( 13, S( 20 ) );
	const int tallVal   = MAX( 14, S( 22 ) );
	const int tallSmall = MAX( 12, S( 18 ) );

	auto setGlyphWithFallback = [&]( vgui::HFont hFont, int tall, int weight )
	{
		if ( !vgui::surface()->SetFontGlyphSet( hFont, "Verdana", tall, weight, 0, 0, flags ) )
		{
			if ( !vgui::surface()->SetFontGlyphSet( hFont, "DejaVu Sans", tall, weight, 0, 0, flags ) )
			{
				vgui::surface()->SetFontGlyphSet( hFont, "Arial", tall, weight, 0, 0, flags );
			}
		}
	};

	setGlyphWithFallback( m_hFontTitle,     tallTitle, 900 );
	setGlyphWithFallback( m_hFontTab,       tallTab,   800 );
	setGlyphWithFallback( m_hFontLabel,     tallLbl,   600 );
	setGlyphWithFallback( m_hFontButton,    tallBtn,   700 );
	setGlyphWithFallback( m_hFontValue,     tallVal,   800 );
	setGlyphWithFallback( m_hFontSmall,     tallSmall, 500 );
	setGlyphWithFallback( m_hFontBoldSmall, tallSmall, 800 );
}

void CHl2CoopVRMenuPanel::ApplyFontsAndLabelColors()
{
	EnsureFonts();

	m_pLblHeaderTitle->SetFont( m_hFontTitle );
	m_pLblHeaderTitle->SetFgColor( kColTextAccent );

	for ( int i = 0; i < 6; ++i )
	{
		m_pLblCamRows[i]->SetFont( m_hFontLabel );
		m_pLblCamRows[i]->SetFgColor( kColTextBright );
	}
	m_pLblTurnSpeedVal->SetFont( m_hFontValue );
	m_pLblTurnSpeedVal->SetFgColor( kColTextAccent );
	m_pLblEyeHeightVal->SetFont( m_hFontValue );
	m_pLblEyeHeightVal->SetFgColor( kColTextCyan );

	for ( int i = 0; i < 4; ++i )
	{
		m_pLblCtrlRows[i]->SetFont( m_hFontLabel );
		m_pLblCtrlRows[i]->SetFgColor( kColTextBright );
	}
	m_pLblDeadzoneVal->SetFont( m_hFontValue );
	m_pLblDeadzoneVal->SetFgColor( kColTextAccent );

	m_pLblBindHeader->SetFont( m_hFontBoldSmall );
	m_pLblBindHeader->SetFgColor( kColTextAccent );
	for ( int i = 0; i < kVRBindActionCount; ++i )
	{
		m_pLblBindAction[i]->SetFont( m_hFontSmall );
		m_pLblBindAction[i]->SetFgColor( kColTextNormal );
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

	m_pLblModelPage->SetFont( m_hFontBoldSmall );
	m_pLblModelPage->SetFgColor( kColTextCyan );
	m_pLblModelPreviewName->SetFont( m_hFontTab );
	m_pLblModelPreviewName->SetFgColor( kColTextAccent );
	m_pLblModelPreviewGroup->SetFont( m_hFontSmall );
	m_pLblModelPreviewGroup->SetFgColor( kColTextMuted );

	m_pLblStatus->SetFont( m_hFontSmall );
	m_pLblStatus->SetFgColor( kColTextMuted );
}

//-----------------------------------------------------------------------------
// Tab 0: Camera & Turn controls
//-----------------------------------------------------------------------------
void CHl2CoopVRMenuPanel::BuildTabCamera()
{
	vgui::Panel *pPage = m_pTabPages[kTabCamera];
	for ( int i = 0; i < 6; ++i )
	{
		m_pCamCards[i] = new CVRMenuBoxPanel( pPage, "CamCard", kColRowCardBg, kColCardBorder );
	}

	// Row 0: Turn Mode
	m_pLblCamRows[0] = CreateVRLabel( m_pCamCards[0], "LblTurnMode", "Поворот" );
	m_pBtnSnapTurn   = CreateVRButton( m_pCamCards[0], "BtnSnapTurn", "Шагами", "turn_snap" );
	m_pBtnSmoothTurn = CreateVRButton( m_pCamCards[0], "BtnSmoothTurn", "Плавно", "turn_smooth" );

	// Row 1: Snap Turn Angle
	m_pLblCamRows[1] = CreateVRLabel( m_pCamCards[1], "LblSnapAngle", "Угол шага" );
	const char *angleCmds[4] = { "snap_30", "snap_45", "snap_60", "snap_90" };
	const wchar_t *angleLabels[4] = { L"30\x00B0", L"45\x00B0", L"60\x00B0", L"90\x00B0" };
	for ( int i = 0; i < 4; ++i )
	{
		m_pBtnSnapAngles[i] = CreateVRButton( m_pCamCards[1], angleCmds[i], "", angleCmds[i] );
		m_pBtnSnapAngles[i]->SetText( angleLabels[i] );
	}

	// Row 2: Smooth Turn Speed
	m_pLblCamRows[2]   = CreateVRLabel( m_pCamCards[2], "LblTurnSpeed", "Скорость" );
	m_pBtnTurnSpeedDec = CreateVRButton( m_pCamCards[2], "BtnTurnDec", "-20", "turnspeed_dec" );
	m_pLblTurnSpeedVal = CreateVRLabel( m_pCamCards[2], "LblTurnVal", "120/с", vgui::Label::a_center );
	m_pBtnTurnSpeedInc = CreateVRButton( m_pCamCards[2], "BtnTurnInc", "+20", "turnspeed_inc" );

	// Row 3: Move Direction
	m_pLblCamRows[3] = CreateVRLabel( m_pCamCards[3], "LblMoveDir", "Куда идти" );
	m_pBtnMoveHead   = CreateVRButton( m_pCamCards[3], "BtnMoveHead", "По взгляду", "movedir_head" );
	m_pBtnMoveHand   = CreateVRButton( m_pCamCards[3], "BtnMoveHand", "По левой руке", "movedir_hand" );

	// Row 4: Standing Eye Height + Calibrate Height
	m_pLblCamRows[4]      = CreateVRLabel( m_pCamCards[4], "LblEyeHeight", "Высота глаз" );
	m_pBtnEyeHeightDec    = CreateVRButton( m_pCamCards[4], "BtnEyeDec", "-", "eyeheight_dec" );
	m_pLblEyeHeightVal    = CreateVRLabel( m_pCamCards[4], "LblEyeVal", "64.0 in", vgui::Label::a_center );
	m_pBtnEyeHeightInc    = CreateVRButton( m_pCamCards[4], "BtnEyeInc", "+", "eyeheight_inc" );
	m_pBtnCalibrateHeight = CreateVRButton( m_pCamCards[4], "BtnCalibrate", "Измерить", "calibrate_height" );

	// Row 5: Wall Climbing (hl2vr_wall_climb)
	m_pLblCamRows[5] = CreateVRLabel( m_pCamCards[5], "LblWallClimb", "Лазание по стенам" );
	m_pBtnClimbOn    = CreateVRButton( m_pCamCards[5], "BtnClimbOn",  "Вкл (Хват L/R)", "climb_on" );
	m_pBtnClimbOff   = CreateVRButton( m_pCamCards[5], "BtnClimbOff", "Выкл",           "climb_off" );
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
	m_pLblCtrlRows[0] = CreateVRLabel( m_pCtrlCards[0], "LblPreset", "Раскладка" );
	m_pBtnPresetPrev  = CreateVRButton( m_pCtrlCards[0], "BtnPresetPrev", "<", "preset_prev" );
	m_pBtnPresetName  = CreateVRButton( m_pCtrlCards[0], "BtnPresetName", kBindingPresetNames[0], "preset_next" );
	m_pBtnPresetNext  = CreateVRButton( m_pCtrlCards[0], "BtnPresetNext", ">", "preset_next" );

	// Row 1: Crouch Mode (hl2vr_duck_toggle)
	m_pLblCtrlRows[1] = CreateVRLabel( m_pCtrlCards[1], "LblDuckMode", "Приседание" );
	m_pBtnDuckToggle  = CreateVRButton( m_pCtrlCards[1], "BtnDuckToggle", "По нажатию", "duck_toggle" );
	m_pBtnDuckHold    = CreateVRButton( m_pCtrlCards[1], "BtnDuckHold", "Удерживать", "duck_hold" );

	// Row 2: Fast Weapon Switch (hud_fastswitch)
	m_pLblCtrlRows[2]   = CreateVRLabel( m_pCtrlCards[2], "LblFastSwitch", "Быстрая смена" );
	m_pBtnFastSwitchOn  = CreateVRButton( m_pCtrlCards[2], "BtnFastOn", "Вкл", "fastswitch_on" );
	m_pBtnFastSwitchOff = CreateVRButton( m_pCtrlCards[2], "BtnFastOff", "Выкл", "fastswitch_off" );

	// Row 3: Stick Deadzone (hl2vr_deadzone, step 0.05)
	m_pLblCtrlRows[3] = CreateVRLabel( m_pCtrlCards[3], "LblDeadzone", "Мёртвая зона" );
	m_pBtnDeadzoneDec = CreateVRButton( m_pCtrlCards[3], "BtnDzDec", "-0.05", "deadzone_dec" );
	m_pLblDeadzoneVal = CreateVRLabel( m_pCtrlCards[3], "LblDzVal", "0.18", vgui::Label::a_center );
	m_pBtnDeadzoneInc = CreateVRButton( m_pCtrlCards[3], "BtnDzInc", "+0.05", "deadzone_inc" );

	// Interactive Per-Action VR Bindings Remapper (click button to cycle controller input)
	m_pBindSheetBox = new CVRMenuBoxPanel( pPage, "BindSheetBox", kColSheetCardBg, kColBorder );
	m_pLblBindHeader = CreateVRLabel( m_pBindSheetBox, "LblBindHdr",
		"Бинды контроллеров (клик — сменить кнопку)", vgui::Label::a_west );
	m_pBtnResetBinds = CreateVRButton( m_pBindSheetBox, "BtnResetBinds", "Сброс биндов", "binds_reset" );

	for ( int i = 0; i < kVRBindActionCount; ++i )
	{
		char szLbl[32], szBtn[32], szCmd[32];
		Q_snprintf( szLbl, sizeof( szLbl ), "LblBindAct%d", i );
		Q_snprintf( szBtn, sizeof( szBtn ), "BtnBindAct%d", i );
		Q_snprintf( szCmd, sizeof( szCmd ), "bind_cycle_%d", i );
		m_pLblBindAction[i] = CreateVRLabel( m_pBindSheetBox, szLbl, kVRBindActions[i].pszLabel );
		m_pBtnBindAction[i] = CreateVRButton( m_pBindSheetBox, szBtn, "", szCmd );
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
	m_pLblGfxRows[0] = CreateVRLabel( m_pGfxCards[0], "LblScale", "Разрешение" );
	const char *scaleLabels[4] = { "70%", "80%", "90%", "100%" };
	const char *scaleCmds[4]   = { "scale_07", "scale_08", "scale_09", "scale_10" };
	for ( int i = 0; i < 4; ++i )
	{
		m_pBtnScale[i] = CreateVRButton( m_pGfxCards[0], scaleCmds[i], scaleLabels[i], scaleCmds[i] );
	}

	// Row 1: Desktop Mirror (hl2vr_mirror)
	m_pLblGfxRows[1] = CreateVRLabel( m_pGfxCards[1], "LblMirror", "На мониторе" );
	m_pBtnMirrorOn   = CreateVRButton( m_pGfxCards[1], "BtnMirrorOn", "Вкл", "mirror_on" );
	m_pBtnMirrorOff  = CreateVRButton( m_pGfxCards[1], "BtnMirrorOff", "Выкл", "mirror_off" );

	// Row 2: 3D Weapon Models (hl2vr_worldmodel_weapons)
	m_pLblGfxRows[2]      = CreateVRLabel( m_pGfxCards[2], "LblWorldWpns", "Оружие" );
	m_pBtnWorldWeaponsOn  = CreateVRButton( m_pGfxCards[2], "BtnWpnWorld", "Объёмное", "worldwpns_on" );
	m_pBtnWorldWeaponsOff = CreateVRButton( m_pGfxCards[2], "BtnWpnLegacy", "Обычное", "worldwpns_off" );

	// Row 3: Laser Sight (hl2vr_laser_sight)
	m_pLblGfxRows[3] = CreateVRLabel( m_pGfxCards[3], "LblLaser", "Лазер на оружии" );
	m_pBtnLaserOff   = CreateVRButton( m_pGfxCards[3], "BtnLaserOff", "Выкл", "laser_off" );
	m_pBtnLaserOn    = CreateVRButton( m_pGfxCards[3], "BtnLaserOn", "Вкл", "laser_on" );

	// Row 4: 2D Crosshair (hl2vr_2d_crosshair)
	m_pLblGfxRows[4]   = CreateVRLabel( m_pGfxCards[4], "LblCrosshair", "Прицел на экране" );
	m_pBtnCrosshairOff = CreateVRButton( m_pGfxCards[4], "BtnXhairOff", "Выкл", "crosshair_off" );
	m_pBtnCrosshairOn  = CreateVRButton( m_pGfxCards[4], "BtnXhairOn", "Вкл", "crosshair_on" );

	// Row 5: HUD Distance (vr_hud_forward, step 10)
	m_pLblGfxRows[5] = CreateVRLabel( m_pGfxCards[5], "LblHudDist", "Дистанция HUD" );
	m_pBtnHudDistDec = CreateVRButton( m_pGfxCards[5], "BtnHudDec", "-10", "huddist_dec" );
	m_pLblHudDistVal = CreateVRLabel( m_pGfxCards[5], "LblHudVal", "80 in", vgui::Label::a_center );
	m_pBtnHudDistInc = CreateVRButton( m_pGfxCards[5], "BtnHudInc", "+10", "huddist_inc" );

	// Row 6: Weapon Pitch Offset (hl2vr_hand_pitch_offset, step 5 deg)
	m_pLblGfxRows[6] = CreateVRLabel( m_pGfxCards[6], "LblPitchOff", "Наклон оружия" );
	m_pBtnPitchDec   = CreateVRButton( m_pGfxCards[6], "BtnPitchDec", "", "pitch_dec" );
	m_pBtnPitchDec->SetText( L"-5\x00B0" );
	m_pLblPitchVal   = CreateVRLabel( m_pGfxCards[6], "LblPitchVal", "35", vgui::Label::a_center );
	m_pBtnPitchInc   = CreateVRButton( m_pGfxCards[6], "BtnPitchInc", "", "pitch_inc" );
	m_pBtnPitchInc->SetText( L"+5\x00B0" );

	// Render scale restart note
	m_pLblGfxNote = CreateVRLabel( pPage, "LblGfxNote",
		"После смены разрешения перезапусти игру.", vgui::Label::a_center );
}

//-----------------------------------------------------------------------------
// Tab 3: Synergy-style Player Model Selector with live 3D preview
//-----------------------------------------------------------------------------
void CHl2CoopVRMenuPanel::BuildTabModel()
{
	vgui::Panel *pPage = m_pTabPages[kTabModel];

	m_pModelFilterBar  = new CVRMenuBoxPanel( pPage, "ModelFilterBar", kColRowCardBg, kColCardBorder );
	m_pModelListBox    = new CVRMenuBoxPanel( pPage, "ModelListBox", kColSheetCardBg, kColCardBorder );
	m_pModelPreviewBox = new CVRMenuBoxPanel( pPage, "ModelPreviewBox", kColSheetCardBg, kColCardBorder );

	m_pBtnModelCatAll     = CreateVRButton( m_pModelFilterBar, "BtnCatAll",     "Все (19)",       "mdl_cat_all" );
	m_pBtnModelCatRebels  = CreateVRButton( m_pModelFilterBar, "BtnCatRebels",  "Повстанцы (15)", "mdl_cat_rebels" );
	m_pBtnModelCatCombine = CreateVRButton( m_pModelFilterBar, "BtnCatCombine", "Альянс (4)",     "mdl_cat_combine" );
	m_pBtnModelRandom     = CreateVRButton( m_pModelFilterBar, "BtnCatRandom",  "Случайная",      "mdl_random" );

	for ( int i = 0; i < kModelsPerPage; ++i )
	{
		char szName[32], szCmd[32];
		Q_snprintf( szName, sizeof( szName ), "BtnModelSlot%d", i );
		Q_snprintf( szCmd, sizeof( szCmd ), "mdl_slot_%d", i );
		m_pBtnModelSlots[i] = CreateVRButton( m_pModelListBox, szName, "", szCmd );
	}

	m_pBtnModelPrevPage = CreateVRButton( m_pModelListBox, "BtnModelPrev", "< Назад",  "mdl_page_prev" );
	m_pLblModelPage     = CreateVRLabel( m_pModelListBox,  "LblModelPage", "1 / 2",    vgui::Label::a_center );
	m_pBtnModelNextPage = CreateVRButton( m_pModelListBox, "BtnModelNext", "Вперёд >", "mdl_page_next" );

	m_pLblModelPreviewName  = CreateVRLabel( m_pModelPreviewBox, "LblModelName",  "Повстанец М-01", vgui::Label::a_center );
	m_pLblModelPreviewGroup = CreateVRLabel( m_pModelPreviewBox, "LblModelGroup", "Повстанцы",      vgui::Label::a_center );

	m_pModelCard = new CVRModelCardPanel( m_pModelPreviewBox, "VRModelCard" );

	m_pBtnModelPrevOne = CreateVRButton( m_pModelPreviewBox, "BtnMdlPrevOne", "< Пред.", "mdl_prev_one" );
	m_pBtnModelNextOne = CreateVRButton( m_pModelPreviewBox, "BtnMdlNextOne", "След. >", "mdl_next_one" );
	m_pBtnModelApply   = CreateVRButton( m_pModelPreviewBox, "BtnMdlApply",   "Применить модель", "mdl_apply" );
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
		m_pTabBtns[i]->SetBounds( S( 20 + i * 217 ), S( 62 ), S( 208 ), S( 46 ) );
		m_pTabPages[i]->SetBounds( S( 20 ), S( 118 ), S( 860 ), S( 486 ) );
	}

	// Bottom action bar
	m_pBtnReset->SetBounds( S( 20 ), S( 614 ), S( 220 ), S( 48 ) );
	m_pLblStatus->SetBounds( S( 248 ), S( 614 ), S( 364 ), S( 48 ) );
	m_pBtnSaveClose->SetBounds( S( 620 ), S( 614 ), S( 260 ), S( 48 ) );

	LayoutTabCamera();
	LayoutTabControls();
	LayoutTabGraphics();
	LayoutTabModel();

	ApplyFontsAndLabelColors();
}

void CHl2CoopVRMenuPanel::LayoutTabCamera()
{
	for ( int i = 0; i < 6; ++i )
	{
		m_pCamCards[i]->SetBounds( S( 14 ), S( 12 + i * 78 ), S( 832 ), S( 68 ) );
		m_pLblCamRows[i]->SetBounds( S( 18 ), S( 12 ), S( 252 ), S( 44 ) );
	}

	// Row 0: Turn Mode
	m_pBtnSnapTurn->SetBounds( S( 280 ), S( 12 ), S( 262 ), S( 44 ) );
	m_pBtnSmoothTurn->SetBounds( S( 554 ), S( 12 ), S( 262 ), S( 44 ) );

	// Row 1: Snap Turn Angle
	for ( int i = 0; i < 4; ++i )
	{
		m_pBtnSnapAngles[i]->SetBounds( S( 280 + i * 136 ), S( 12 ), S( 126 ), S( 44 ) );
	}

	// Row 2: Smooth Turn Speed
	m_pBtnTurnSpeedDec->SetBounds( S( 280 ), S( 12 ), S( 110 ), S( 44 ) );
	m_pLblTurnSpeedVal->SetBounds( S( 400 ), S( 12 ), S( 296 ), S( 44 ) );
	m_pBtnTurnSpeedInc->SetBounds( S( 706 ), S( 12 ), S( 110 ), S( 44 ) );

	// Row 3: Move Direction
	m_pBtnMoveHead->SetBounds( S( 280 ), S( 12 ), S( 262 ), S( 44 ) );
	m_pBtnMoveHand->SetBounds( S( 554 ), S( 12 ), S( 262 ), S( 44 ) );

	// Row 4: Standing Eye Height + Calibrate Height
	m_pBtnEyeHeightDec->SetBounds( S( 280 ), S( 12 ), S( 68 ), S( 44 ) );
	m_pLblEyeHeightVal->SetBounds( S( 356 ), S( 12 ), S( 136 ), S( 44 ) );
	m_pBtnEyeHeightInc->SetBounds( S( 500 ), S( 12 ), S( 68 ), S( 44 ) );
	m_pBtnCalibrateHeight->SetBounds( S( 580 ), S( 12 ), S( 236 ), S( 44 ) );

	// Row 5: Wall Climbing
	m_pBtnClimbOn->SetBounds( S( 280 ), S( 12 ), S( 262 ), S( 44 ) );
	m_pBtnClimbOff->SetBounds( S( 554 ), S( 12 ), S( 262 ), S( 44 ) );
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

	// Interactive Per-Action VR Bindings Remapper (2 columns x 4 rows)
	m_pBindSheetBox->SetBounds( S( 14 ), S( 262 ), S( 832 ), S( 212 ) );
	m_pLblBindHeader->SetBounds( S( 16 ), S( 8 ), S( 620 ), S( 28 ) );
	m_pBtnResetBinds->SetBounds( S( 654 ), S( 6 ), S( 164 ), S( 30 ) );

	for ( int i = 0; i < kVRBindActionCount; ++i )
	{
		const int col = i / 4; // 0 = left col, 1 = right col
		const int row = i % 4;
		const int baseX = ( col == 0 ) ? 16 : 426;
		const int rowY  = 44 + row * 41;
		m_pLblBindAction[i]->SetBounds( S( baseX ), S( rowY ), S( 154 ), S( 34 ) );
		m_pBtnBindAction[i]->SetBounds( S( baseX + 160 ), S( rowY ), S( 230 ), S( 34 ) );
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

void CHl2CoopVRMenuPanel::LayoutTabModel()
{
	m_pModelFilterBar->SetBounds( S( 14 ), S( 12 ), S( 832 ), S( 54 ) );
	m_pBtnModelCatAll->SetBounds( S( 12 ), S( 7 ), S( 190 ), S( 40 ) );
	m_pBtnModelCatRebels->SetBounds( S( 212 ), S( 7 ), S( 214 ), S( 40 ) );
	m_pBtnModelCatCombine->SetBounds( S( 436 ), S( 7 ), S( 190 ), S( 40 ) );
	m_pBtnModelRandom->SetBounds( S( 636 ), S( 7 ), S( 184 ), S( 40 ) );

	m_pModelListBox->SetBounds( S( 14 ), S( 76 ), S( 478 ), S( 398 ) );
	for ( int i = 0; i < kModelsPerPage; ++i )
	{
		const int col = i % 2;
		const int row = i / 2;
		m_pBtnModelSlots[i]->SetBounds( S( 12 + col * 230 ), S( 12 + row * 64 ), S( 222 ), S( 54 ) );
	}
	m_pBtnModelPrevPage->SetBounds( S( 12 ), S( 340 ), S( 150 ), S( 44 ) );
	m_pLblModelPage->SetBounds( S( 170 ), S( 340 ), S( 138 ), S( 44 ) );
	m_pBtnModelNextPage->SetBounds( S( 316 ), S( 340 ), S( 150 ), S( 44 ) );

	m_pModelPreviewBox->SetBounds( S( 504 ), S( 76 ), S( 342 ), S( 398 ) );
	m_pLblModelPreviewName->SetBounds( S( 10 ), S( 8 ), S( 322 ), S( 28 ) );
	m_pLblModelPreviewGroup->SetBounds( S( 10 ), S( 34 ), S( 322 ), S( 20 ) );
	m_pModelCard->SetBounds( S( 14 ), S( 58 ), S( 314 ), S( 232 ) );

	m_pBtnModelPrevOne->SetBounds( S( 14 ), S( 298 ), S( 152 ), S( 38 ) );
	m_pBtnModelNextOne->SetBounds( S( 176 ), S( 298 ), S( 152 ), S( 38 ) );
	m_pBtnModelApply->SetBounds( S( 14 ), S( 344 ), S( 314 ), S( 44 ) );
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

	// Sync currently equipped cl_playermodel into the Synergy-style model selector
	ConVar *pModelVar = FindCVar( "cl_playermodel" );
	if ( pModelVar )
	{
		int nIdx = FindPlayerModelIndex( pModelVar->GetString() );
		if ( nIdx >= 0 )
		{
			m_nSelectedModelIdx = nIdx;
		}
	}

	RefreshControls();
	SetStatusText( "Выбор кнопки — правый курок", kColTextMuted );

	SetVisible( true );
	SetEnabled( true );
	MoveToFront();
	Activate();
	RequestFocus();

	// Re-apply custom fonts & button styles after VGUI scheme pass on first show
	InvalidateLayout( true, true );
	ApplyFontsAndLabelColors();
	RefreshControls();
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
		m_pBtnSnapAngles[i]->SetEnabled( bSnapTurn );
		StyleButton( m_pBtnSnapAngles[i], bSnapTurn && bMatch ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );
	}

	m_pBtnTurnSpeedDec->SetEnabled( !bSnapTurn );
	m_pBtnTurnSpeedInc->SetEnabled( !bSnapTurn );
	m_pCamCards[1]->SetAlpha( bSnapTurn ? 255 : 95 );
	m_pCamCards[2]->SetAlpha( bSnapTurn ? 95 : 255 );
	StyleButton( m_pBtnTurnSpeedDec, VRBTN_NORMAL, m_hFontButton );
	StyleButton( m_pBtnTurnSpeedInc, VRBTN_NORMAL, m_hFontButton );
	char szTurnSpeed[32];
	Q_snprintf( szTurnSpeed, sizeof( szTurnSpeed ), "%.0f\xC2\xB0/с", flTurnSpeed );
	SetMenuText( m_pLblTurnSpeedVal, szTurnSpeed );

	StyleButton( m_pBtnMoveHead, ( nMoveDir == 0 ) ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );
	StyleButton( m_pBtnMoveHand, ( nMoveDir != 0 ) ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );

	StyleButton( m_pBtnEyeHeightDec, VRBTN_NORMAL, m_hFontTab );
	StyleButton( m_pBtnEyeHeightInc, VRBTN_NORMAL, m_hFontTab );
	StyleButton( m_pBtnCalibrateHeight, VRBTN_CYAN, m_hFontButton );
	char szBuf[64];
	if ( g_Hl2CoopVR.HasRawHmdHeight() )
	{
		float flWorldEyeCm = ( g_Hl2CoopVR.GetRawHmdHeightInches() + ( flEyeHeight - 64.0f ) ) * 2.54f;
		float flDeltaCm = ( flEyeHeight - 64.0f ) * 2.54f;
		if ( fabsf( flDeltaCm ) >= 0.5f )
			Q_snprintf( szBuf, sizeof( szBuf ), "%.0f см (%+.0f)", flWorldEyeCm, flDeltaCm );
		else
			Q_snprintf( szBuf, sizeof( szBuf ), "%.0f см (1:1)", flWorldEyeCm );
	}
	else
	{
		Q_snprintf( szBuf, sizeof( szBuf ), "%.0f см", flEyeHeight * 2.54f );
	}
	SetMenuText( m_pLblEyeHeightVal, szBuf );

	const bool bWallClimb = ( GetCVarInt( "hl2vr_wall_climb", 1 ) != 0 );
	StyleButton( m_pBtnClimbOn,  bWallClimb ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );
	StyleButton( m_pBtnClimbOff, !bWallClimb ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );

	// --- Tab 1: Controls & Binds ---
	int nPreset = clamp( GetCVarInt( "hl2vr_binding_preset", 0 ), 0, kBindingPresetCount - 1 );
	m_nLastPreset = nPreset;
	const bool bDuckToggle = ( GetCVarInt( "hl2vr_duck_toggle", 1 ) != 0 );
	const bool bFastSwitch = ( GetCVarInt( "hud_fastswitch", 1 ) != 0 );
	const float flDeadzone = GetCVarFloat( "hl2vr_deadzone", 0.18f );

	StyleButton( m_pBtnPresetPrev, VRBTN_NORMAL, m_hFontTab );
	StyleButton( m_pBtnPresetName, VRBTN_ACTIVE, m_hFontButton );
	StyleButton( m_pBtnPresetNext, VRBTN_NORMAL, m_hFontTab );
	SetMenuText( m_pBtnPresetName, kBindingPresetNames[nPreset] );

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
	Q_snprintf( szBuf, sizeof( szBuf ), "%.0f см", flHudDist * 2.54f );
	SetMenuText( m_pLblHudDistVal, szBuf );

	StyleButton( m_pBtnPitchDec, VRBTN_NORMAL, m_hFontButton );
	StyleButton( m_pBtnPitchInc, VRBTN_NORMAL, m_hFontButton );
	wchar_t wszPitchBuf[64];
	V_swprintf_safe( wszPitchBuf, L"%.0f\x00B0", flPitchOff );
	m_pLblPitchVal->SetText( wszPitchBuf );

	RefreshTabModel();
}

int CHl2CoopVRMenuPanel::BuildFilteredModelList( int *pOutIndices, int nMax ) const
{
	int nCount = 0;
	for ( int i = 0; i < kPlayerModelCount && nCount < nMax; ++i )
	{
		if ( m_nModelCategory == kModelCatAll || kPlayerModels[i].nCategory == m_nModelCategory )
		{
			pOutIndices[nCount++] = i;
		}
	}
	return nCount;
}

void CHl2CoopVRMenuPanel::RefreshTabModel()
{
	StyleButton( m_pBtnModelCatAll,     m_nModelCategory == kModelCatAll     ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );
	StyleButton( m_pBtnModelCatRebels,  m_nModelCategory == kModelCatRebels  ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );
	StyleButton( m_pBtnModelCatCombine, m_nModelCategory == kModelCatCombine ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontButton );
	StyleButton( m_pBtnModelRandom,     VRBTN_CYAN, m_hFontButton );

	int filtered[kPlayerModelCount];
	const int nTotal = BuildFilteredModelList( filtered, kPlayerModelCount );
	const int nPages = MAX( 1, ( nTotal + kModelsPerPage - 1 ) / kModelsPerPage );
	m_nModelPage = clamp( m_nModelPage, 0, nPages - 1 );

	const int nStart = m_nModelPage * kModelsPerPage;
	for ( int i = 0; i < kModelsPerPage; ++i )
	{
		const int pos = nStart + i;
		if ( pos < nTotal )
		{
			const int nModelIdx = filtered[pos];
			m_nSlotModelIdx[i] = nModelIdx;
			m_pBtnModelSlots[i]->SetVisible( true );
			m_pBtnModelSlots[i]->SetEnabled( true );
			SetMenuText( m_pBtnModelSlots[i], kPlayerModels[nModelIdx].pszLabel );
			StyleButton( m_pBtnModelSlots[i], ( nModelIdx == m_nSelectedModelIdx ) ? VRBTN_ACTIVE : VRBTN_NORMAL, m_hFontSmall );
		}
		else
		{
			m_nSlotModelIdx[i] = -1;
			m_pBtnModelSlots[i]->SetVisible( false );
		}
	}

	m_pBtnModelPrevPage->SetEnabled( nPages > 1 );
	m_pBtnModelNextPage->SetEnabled( nPages > 1 );
	StyleButton( m_pBtnModelPrevPage, VRBTN_NORMAL, m_hFontSmall );
	StyleButton( m_pBtnModelNextPage, VRBTN_NORMAL, m_hFontSmall );

	char szPage[32];
	Q_snprintf( szPage, sizeof( szPage ), "Стр. %d / %d", m_nModelPage + 1, nPages );
	SetMenuText( m_pLblModelPage, szPage );

	m_nSelectedModelIdx = clamp( m_nSelectedModelIdx, 0, kPlayerModelCount - 1 );
	const PlayerModelEntry_t &sel = kPlayerModels[m_nSelectedModelIdx];
	SetMenuText( m_pLblModelPreviewName, sel.pszLabel );
	SetMenuText( m_pLblModelPreviewGroup,
		( sel.nCategory == kModelCatRebels ) ? "Повстанцы (HL2 Co-op)" : "Альянс (HL2 Co-op)" );

	StyleButton( m_pBtnModelPrevOne, VRBTN_NORMAL, m_hFontSmall );
	StyleButton( m_pBtnModelNextOne, VRBTN_NORMAL, m_hFontSmall );
	StyleButton( m_pBtnModelApply,   VRBTN_SAVE, m_hFontButton );

	if ( m_pModelCard )
	{
		ConVar *pModelVar = FindCVar( "cl_playermodel" );
		bool bEquipped = ( pModelVar && Q_stricmp( pModelVar->GetString(), sel.pszPath ) == 0 );
		m_pModelCard->SetModelInfo( sel.pszPath, sel.nCategory, bEquipped );
	}
}

void CHl2CoopVRMenuPanel::ApplyPlayerModelByIndex( int nModelIdx, bool bApplyNow )
{
	if ( nModelIdx < 0 || nModelIdx >= kPlayerModelCount )
		return;

	m_nSelectedModelIdx = nModelIdx;
	const PlayerModelEntry_t &entry = kPlayerModels[nModelIdx];

	if ( bApplyNow )
	{
		ConVar *pModelVar = FindCVar( "cl_playermodel" );
		if ( pModelVar )
		{
			pModelVar->SetValue( entry.pszPath );
		}
		if ( engine )
		{
			char szCmd[256];
			if ( engine->IsInGame() )
			{
				Q_snprintf( szCmd, sizeof( szCmd ), "cl_playermodel \"%s\"; hl2vr_setmodel \"%s\"; host_writeconfig\n",
					entry.pszPath, entry.pszPath );
			}
			else
			{
				Q_snprintf( szCmd, sizeof( szCmd ), "cl_playermodel \"%s\"; host_writeconfig\n", entry.pszPath );
			}
			engine->ClientCmd_Unrestricted( szCmd );
		}

		char szStatus[96];
		Q_snprintf( szStatus, sizeof( szStatus ), "Модель: %s", entry.pszLabel );
		SetStatusText( szStatus, kColTextCyan );
	}
}

void CHl2CoopVRMenuPanel::UpdateBindingsCheatSheet()
{
	const int nPreset = clamp( GetCVarInt( "hl2vr_binding_preset", 0 ), 0, kBindingPresetCount - 1 );
	const bool bCustom = ( GetCVarInt( "hl2vr_custom_binds", 0 ) != 0 );

	StyleButton( m_pBtnResetBinds, bCustom ? VRBTN_RESET : VRBTN_NORMAL, m_hFontSmall );
	SetMenuText( m_pLblBindHeader,
		bCustom ? "Свои бинды активны (клик — сменить кнопку)" : "Бинды контроллеров (клик — переназначить)" );

	for ( int i = 0; i < kVRBindActionCount; ++i )
	{
		int nBtn = bCustom
			? clamp( GetCVarInt( kVRBindActions[i].pszCVar, kVRBindActions[i].nDefaultBtn[nPreset] ), 0, kVRPhysButtonCount - 1 )
			: kVRBindActions[i].nDefaultBtn[nPreset];
		SetMenuText( m_pBtnBindAction[i], kVRPhysButtonNames[nBtn] );
		StyleButton( m_pBtnBindAction[i], bCustom ? VRBTN_CYAN : VRBTN_NORMAL, m_hFontSmall );
	}
}

void CHl2CoopVRMenuPanel::SetStatusText( const char *pszStatus, const Color &col )
{
	if ( !m_pLblStatus )
		return;
	SetMenuText( m_pLblStatus, pszStatus ? pszStatus : "" );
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
		SetStatusText( "Измеряю высоту глаз…", kColTextCyan );
		return;
	}

	const float flRawZ = g_Hl2CoopVR.HasRawHmdHeight()
		? g_Hl2CoopVR.GetRawHmdHeightInches()
		: ( g_Hl2CoopVR.GetMideyePose().GetTranslation().z + g_Hl2CoopVR.GetEyeHeightSubtractInches() );
	if ( flRawZ > 15.0f && flRawZ < 96.0f )
	{
		const float flCalibrated = clamp( 128.0f - flRawZ, 30.0f, 96.0f );
		SetCVarFloat( "hl2vr_eye_height_inches", flCalibrated );
		SetStatusText( "Рост откалиброван под уровень глаз", kColTextCyan );
	}
	else
	{
		SetStatusText( "Нет данных шлема. Используй + и −", kColTextAccent );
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
	SetCVarInt( "hl2vr_custom_binds", 0 );
	for ( int i = 0; i < kVRBindActionCount; ++i )
		SetCVarInt( kVRBindActions[i].pszCVar, kVRBindActions[i].nDefaultBtn[0] );
	SetCVarInt( "hl2vr_wall_climb", 1 );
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
	SetStatusText( "Настройки сброшены", kColTextAccent );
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
	if ( Q_stricmp( pszCommand, "tab_3" ) == 0 ) { SelectTab( kTabModel ); return; }

	// Bottom bar
	if ( Q_stricmp( pszCommand, "save_close" ) == 0 )
	{
		if ( engine )
		{
			engine->ClientCmd_Unrestricted( "host_writeconfig\n" );
		}
		SetStatusText( "Сохранено", kColTextCyan );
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
		SetStatusText( "Поворот шагами", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "turn_smooth" ) == 0 )
	{
		SetCVarInt( "hl2vr_snap_turn", 0 );
		SetStatusText( "Плавный поворот", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "snap_30" ) == 0 )
	{
		SetCVarFloat( "hl2vr_snap_turn_angle", 30.0f );
		SetStatusText( "Шаг 30°", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "snap_45" ) == 0 )
	{
		SetCVarFloat( "hl2vr_snap_turn_angle", 45.0f );
		SetStatusText( "Шаг 45°", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "snap_60" ) == 0 )
	{
		SetCVarFloat( "hl2vr_snap_turn_angle", 60.0f );
		SetStatusText( "Шаг 60°", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "snap_90" ) == 0 )
	{
		SetCVarFloat( "hl2vr_snap_turn_angle", 90.0f );
		SetStatusText( "Шаг 90°", kColTextNormal );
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
		SetStatusText( "Ходьба по взгляду", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "movedir_hand" ) == 0 )
	{
		SetCVarInt( "hl2vr_move_direction", 1 );
		SetStatusText( "Ходьба по левой руке", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "eyeheight_dec" ) == 0 )
	{
		float v = clamp( GetCVarFloat( "hl2vr_eye_height_inches", 64.0f ) - 1.0f, 30.0f, 96.0f );
		SetCVarFloat( "hl2vr_eye_height_inches", v );
	}
	else if ( Q_stricmp( pszCommand, "eyeheight_inc" ) == 0 )
	{
		float v = clamp( GetCVarFloat( "hl2vr_eye_height_inches", 64.0f ) + 1.0f, 30.0f, 96.0f );
		SetCVarFloat( "hl2vr_eye_height_inches", v );
	}
	else if ( Q_stricmp( pszCommand, "calibrate_height" ) == 0 )
	{
		CalibrateStandingHeight();
	}
	else if ( Q_stricmp( pszCommand, "climb_on" ) == 0 )
	{
		SetCVarInt( "hl2vr_wall_climb", 1 );
		SetStatusText( "Лазание по стенам вкл", kColTextCyan );
	}
	else if ( Q_stricmp( pszCommand, "climb_off" ) == 0 )
	{
		SetCVarInt( "hl2vr_wall_climb", 0 );
		SetStatusText( "Лазание по стенам выкл", kColTextNormal );
	}

	// Tab 1: Controls & Binds
	else if ( Q_stricmp( pszCommand, "preset_prev" ) == 0 )
	{
		int p = GetCVarInt( "hl2vr_binding_preset", 0 );
		p = ( p + kBindingPresetCount - 1 ) % kBindingPresetCount;
		SetCVarInt( "hl2vr_binding_preset", p );
		SetCVarInt( "hl2vr_custom_binds", 0 );
		for ( int i = 0; i < kVRBindActionCount; ++i )
			SetCVarInt( kVRBindActions[i].pszCVar, kVRBindActions[i].nDefaultBtn[p] );
		SetStatusText( kBindingPresetNames[p], kColTextAccent );
	}
	else if ( Q_stricmp( pszCommand, "preset_next" ) == 0 )
	{
		int p = GetCVarInt( "hl2vr_binding_preset", 0 );
		p = ( p + 1 ) % kBindingPresetCount;
		SetCVarInt( "hl2vr_binding_preset", p );
		SetCVarInt( "hl2vr_custom_binds", 0 );
		for ( int i = 0; i < kVRBindActionCount; ++i )
			SetCVarInt( kVRBindActions[i].pszCVar, kVRBindActions[i].nDefaultBtn[p] );
		SetStatusText( kBindingPresetNames[p], kColTextAccent );
	}
	else if ( Q_stricmp( pszCommand, "binds_reset" ) == 0 )
	{
		int p = clamp( GetCVarInt( "hl2vr_binding_preset", 0 ), 0, kBindingPresetCount - 1 );
		SetCVarInt( "hl2vr_custom_binds", 0 );
		for ( int i = 0; i < kVRBindActionCount; ++i )
			SetCVarInt( kVRBindActions[i].pszCVar, kVRBindActions[i].nDefaultBtn[p] );
		SetStatusText( "Бинды сброшены к раскладке", kColTextCyan );
	}
	else if ( Q_strnicmp( pszCommand, "bind_cycle_", 11 ) == 0 )
	{
		int actIdx = atoi( pszCommand + 11 );
		if ( actIdx >= 0 && actIdx < kVRBindActionCount )
		{
			int p = clamp( GetCVarInt( "hl2vr_binding_preset", 0 ), 0, kBindingPresetCount - 1 );
			if ( GetCVarInt( "hl2vr_custom_binds", 0 ) == 0 )
			{
				for ( int i = 0; i < kVRBindActionCount; ++i )
					SetCVarInt( kVRBindActions[i].pszCVar, kVRBindActions[i].nDefaultBtn[p] );
				SetCVarInt( "hl2vr_custom_binds", 1 );
			}
			int curBtn = clamp( GetCVarInt( kVRBindActions[actIdx].pszCVar, kVRBindActions[actIdx].nDefaultBtn[p] ), 0, kVRPhysButtonCount - 1 );
			int nextBtn = ( curBtn + 1 ) % kVRPhysButtonCount;
			SetCVarInt( kVRBindActions[actIdx].pszCVar, nextBtn );
			char szMsg[96];
			Q_snprintf( szMsg, sizeof( szMsg ), "%s -> %s", kVRBindActions[actIdx].pszLabel, kVRPhysButtonNames[nextBtn] );
			SetStatusText( szMsg, kColTextCyan );
		}
	}
	else if ( Q_stricmp( pszCommand, "duck_toggle" ) == 0 )
	{
		SetCVarInt( "hl2vr_duck_toggle", 1 );
		SetStatusText( "Присед по нажатию", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "duck_hold" ) == 0 )
	{
		SetCVarInt( "hl2vr_duck_toggle", 0 );
		SetStatusText( "Присед при удержании", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "fastswitch_on" ) == 0 )
	{
		SetCVarInt( "hud_fastswitch", 1 );
		SetStatusText( "Быстрая смена вкл", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "fastswitch_off" ) == 0 )
	{
		SetCVarInt( "hud_fastswitch", 0 );
		SetStatusText( "Быстрая смена выкл", kColTextNormal );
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
		SetStatusText( "Перезапусти игру", kColTextAccent );
	}
	else if ( Q_stricmp( pszCommand, "scale_08" ) == 0 )
	{
		SetCVarFloat( "hl2vr_scale", 0.8f );
		SetStatusText( "Перезапусти игру", kColTextAccent );
	}
	else if ( Q_stricmp( pszCommand, "scale_09" ) == 0 )
	{
		SetCVarFloat( "hl2vr_scale", 0.9f );
		SetStatusText( "Перезапусти игру", kColTextAccent );
	}
	else if ( Q_stricmp( pszCommand, "scale_10" ) == 0 )
	{
		SetCVarFloat( "hl2vr_scale", 1.0f );
		SetStatusText( "Перезапусти игру", kColTextAccent );
	}
	else if ( Q_stricmp( pszCommand, "mirror_on" ) == 0 )
	{
		SetCVarInt( "hl2vr_mirror", 1 );
		SetStatusText( "Монитор вкл", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "mirror_off" ) == 0 )
	{
		SetCVarInt( "hl2vr_mirror", 0 );
		SetStatusText( "Монитор выкл", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "worldwpns_on" ) == 0 )
	{
		SetCVarInt( "hl2vr_worldmodel_weapons", 1 );
		SetStatusText( "Объёмное оружие", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "worldwpns_off" ) == 0 )
	{
		SetCVarInt( "hl2vr_worldmodel_weapons", 0 );
		SetStatusText( "Обычное оружие", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "laser_off" ) == 0 )
	{
		SetCVarInt( "hl2vr_laser_sight", 0 );
		SetStatusText( "Лазер выключен", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "laser_on" ) == 0 )
	{
		SetCVarInt( "hl2vr_laser_sight", 1 );
		SetStatusText( "Лазер вкл", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "crosshair_off" ) == 0 )
	{
		SetCVarInt( "hl2vr_2d_crosshair", 0 );
		SetStatusText( "Прицел выкл", kColTextNormal );
	}
	else if ( Q_stricmp( pszCommand, "crosshair_on" ) == 0 )
	{
		SetCVarInt( "hl2vr_2d_crosshair", 1 );
		SetStatusText( "Прицел вкл", kColTextNormal );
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

	// Tab 3: Synergy-style Player Model Selector
	else if ( Q_stricmp( pszCommand, "mdl_cat_all" ) == 0 )
	{
		m_nModelCategory = kModelCatAll;
		m_nModelPage = 0;
	}
	else if ( Q_stricmp( pszCommand, "mdl_cat_rebels" ) == 0 )
	{
		m_nModelCategory = kModelCatRebels;
		m_nModelPage = 0;
	}
	else if ( Q_stricmp( pszCommand, "mdl_cat_combine" ) == 0 )
	{
		m_nModelCategory = kModelCatCombine;
		m_nModelPage = 0;
	}
	else if ( Q_stricmp( pszCommand, "mdl_random" ) == 0 )
	{
		int filtered[kPlayerModelCount];
		int nTotal = BuildFilteredModelList( filtered, kPlayerModelCount );
		if ( nTotal > 0 )
		{
			int nPick = filtered[rand() % nTotal];
			if ( nTotal > 1 && nPick == m_nSelectedModelIdx )
				nPick = filtered[( rand() % ( nTotal - 1 ) + 1 ) % nTotal];
			ApplyPlayerModelByIndex( nPick, true );
		}
	}
	else if ( Q_stricmp( pszCommand, "mdl_page_prev" ) == 0 )
	{
		int filtered[kPlayerModelCount];
		int nTotal = BuildFilteredModelList( filtered, kPlayerModelCount );
		int nPages = MAX( 1, ( nTotal + kModelsPerPage - 1 ) / kModelsPerPage );
		m_nModelPage = ( m_nModelPage + nPages - 1 ) % nPages;
	}
	else if ( Q_stricmp( pszCommand, "mdl_page_next" ) == 0 )
	{
		int filtered[kPlayerModelCount];
		int nTotal = BuildFilteredModelList( filtered, kPlayerModelCount );
		int nPages = MAX( 1, ( nTotal + kModelsPerPage - 1 ) / kModelsPerPage );
		m_nModelPage = ( m_nModelPage + 1 ) % nPages;
	}
	else if ( Q_stricmp( pszCommand, "mdl_prev_one" ) == 0 )
	{
		int nextIdx = ( m_nSelectedModelIdx + kPlayerModelCount - 1 ) % kPlayerModelCount;
		ApplyPlayerModelByIndex( nextIdx, true );
	}
	else if ( Q_stricmp( pszCommand, "mdl_next_one" ) == 0 )
	{
		int nextIdx = ( m_nSelectedModelIdx + 1 ) % kPlayerModelCount;
		ApplyPlayerModelByIndex( nextIdx, true );
	}
	else if ( Q_stricmp( pszCommand, "mdl_apply" ) == 0 )
	{
		ApplyPlayerModelByIndex( m_nSelectedModelIdx, true );
	}
	else if ( Q_strnicmp( pszCommand, "mdl_slot_", 9 ) == 0 )
	{
		int nSlot = atoi( pszCommand + 9 );
		if ( nSlot >= 0 && nSlot < kModelsPerPage && m_nSlotModelIdx[nSlot] >= 0 )
		{
			ApplyPlayerModelByIndex( m_nSlotModelIdx[nSlot], true );
		}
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
			float flShowCm = g_Hl2CoopVR.HasRawHmdHeight()
				? ( g_Hl2CoopVR.GetRawHmdHeightInches() + ( flCurEyeHeight - 64.0f ) ) * 2.54f
				: flCurEyeHeight * 2.54f;
			Q_snprintf( szMsg, sizeof( szMsg ), "Высота глаз %.0f см", flShowCm );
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

void HL2VRMenu_OpenTab( int nTab )
{
	if ( !g_pHl2CoopVRMenu )
	{
		g_pHl2CoopVRMenu = new CHl2CoopVRMenuPanel();
	}

	g_pHl2CoopVRMenu->OpenMenu();
	char szTabCmd[16];
	Q_snprintf( szTabCmd, sizeof( szTabCmd ), "tab_%d", clamp( nTab, 0, kTabCount - 1 ) );
	g_pHl2CoopVRMenu->OnCommand( szTabCmd );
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

//-----------------------------------------------------------------------------
// Styled HEV-Glass Esc / Main Menu Backdrop Panel (renders behind GameUI items)
//-----------------------------------------------------------------------------
class CVREscBackdropPanel : public vgui::Panel
{
	DECLARE_CLASS_SIMPLE( CVREscBackdropPanel, vgui::Panel );

public:
	CVREscBackdropPanel( vgui::VPANEL parent )
		: BaseClass( NULL, "HL2VR_EscBackdrop" )
		, m_bInGame( false )
		, m_hLogoFont( vgui::INVALID_FONT )
		, m_hTitleFont( vgui::INVALID_FONT )
		, m_hSubFont( vgui::INVALID_FONT )
		, m_hHintFont( vgui::INVALID_FONT )
		, m_nLastFontH( 0 )
	{
		SetParent( parent );
		SetZPos( -1000 );
		SetPaintBackgroundEnabled( false );
		SetPaintBorderEnabled( false );
		SetMouseInputEnabled( false );
		SetKeyBoardInputEnabled( false );
		SetVisible( false );
	}

	void SyncState( int viewW, int viewH, bool bInGame, bool bShow )
	{
		m_bInGame = bInGame;
		if ( !bShow )
		{
			if ( IsVisible() )
				SetVisible( false );
			return;
		}
		if ( GetWide() != viewW || GetTall() != viewH )
		{
			SetBounds( 0, 0, viewW, viewH );
		}
		if ( !IsVisible() )
		{
			SetVisible( true );
		}
		SetZPos( -1000 );
	}

	virtual void Paint() OVERRIDE
	{
		if ( !UseVR() )
			return;

		vgui::ISurface *pSurf = vgui::surface();
		int viewW = GetWide();
		int viewH = GetTall();
		if ( !pSurf || viewW <= 0 || viewH <= 0 )
			return;

		// If our own VR Settings dialog is open, just add a subtle cinematic dimming layer
		if ( HL2VRMenu_IsVisible() )
		{
			pSurf->DrawSetColor( 6, 10, 16, m_bInGame ? 110 : 210 );
			pSurf->DrawFilledRect( 0, 0, viewW, viewH );
			return;
		}

		if ( m_hTitleFont == vgui::INVALID_FONT || m_nLastFontH != viewH )
		{
			m_nLastFontH = viewH;
			float fScale = clamp( (float)viewH / 768.0f, 0.7f, 2.0f );
			m_hLogoFont = pSurf->CreateFont();
			pSurf->SetFontGlyphSet( m_hLogoFont, "Verdana", (int)( 40.0f * fScale ), 900, 0, 0, vgui::ISurface::FONTFLAG_ANTIALIAS );

			m_hTitleFont = pSurf->CreateFont();
			pSurf->SetFontGlyphSet( m_hTitleFont, "Verdana", (int)( 26.0f * fScale ), 800, 0, 0, vgui::ISurface::FONTFLAG_ANTIALIAS | vgui::ISurface::FONTFLAG_DROPSHADOW );

			m_hSubFont = pSurf->CreateFont();
			pSurf->SetFontGlyphSet( m_hSubFont, "Verdana", (int)( 14.0f * fScale ), 700, 0, 0, vgui::ISurface::FONTFLAG_ANTIALIAS );

			m_hHintFont = pSurf->CreateFont();
			pSurf->SetFontGlyphSet( m_hHintFont, "Verdana", (int)( 13.0f * fScale ), 600, 0, 0, vgui::ISurface::FONTFLAG_ANTIALIAS );
		}

		// Outside of a map (Main Menu), paint an atmospheric deep slate-blue gradient + subtle tech grid.
		// In-game, keep surround translucent so the live 3D HL2 world shines cleanly behind the glass panel!
		if ( !m_bInGame )
		{
			const int bands = 24;
			for ( int i = 0; i < bands; ++i )
			{
				int y0 = ( i * viewH ) / bands;
				int y1 = ( ( i + 1 ) * viewH ) / bands;
				float t = (float)i / (float)( bands - 1 );
				int r = (int)( 10 + 14 * ( 1.0f - t ) );
				int g = (int)( 16 + 18 * ( 1.0f - t ) );
				int b = (int)( 28 + 22 * ( 1.0f - t ) );
				pSurf->DrawSetColor( r, g, b, 245 );
				pSurf->DrawFilledRect( 0, y0, viewW, y1 );
			}

			// Subtle horizon amber glow
			pSurf->DrawSetColor( 255, 152, 24, 24 );
			pSurf->DrawFilledRect( 0, (int)( viewH * 0.72f ), viewW, viewH );

			// Subtle futuristic grid lines
			pSurf->DrawSetColor( 66, 112, 154, 26 );
			int step = Max( 48, viewW / 18 );
			for ( int gx = step; gx < viewW; gx += step )
				pSurf->DrawLine( gx, 0, gx, viewH );
			for ( int gy = step; gy < viewH; gy += step )
				pSurf->DrawLine( 0, gy, viewW, gy );
		}
		else
		{
			// Soft cinematic edge tint so the live 3D HL2 world remains visible behind the glass panel
			pSurf->DrawSetColor( 6, 10, 18, 68 );
			pSurf->DrawFilledRect( 0, 0, viewW, viewH );
		}

		// Stylish left-side HEV Glass Card framing the GameMenu items cleanly with room to spare
		int cardX = (int)( viewW * 0.030f );
		int cardY = (int)( viewH * 0.040f );
		int cardW = (int)( viewW * 0.540f );
		int cardH = (int)( viewH * 0.900f );

		// Outer soft drop shadow
		pSurf->DrawSetColor( 0, 0, 0, 115 );
		pSurf->DrawFilledRect( cardX + 8, cardY + 10, cardX + cardW + 8, cardY + cardH + 10 );

		// Frosted dark glass body
		pSurf->DrawSetColor( 11, 16, 26, m_bInGame ? 212 : 230 );
		pSurf->DrawFilledRect( cardX, cardY, cardX + cardW, cardY + cardH );

		// Top header gloss band
		int headH = (int)( viewH * 0.110f );
		pSurf->DrawSetColor( 20, 30, 46, 224 );
		pSurf->DrawFilledRect( cardX, cardY, cardX + cardW, cardY + headH );

		// Bright HEV amber left vertical bar
		pSurf->DrawSetColor( 255, 162, 28, 255 );
		pSurf->DrawFilledRect( cardX, cardY, cardX + 5, cardY + cardH );

		// Crisp cyan-steel card border
		pSurf->DrawSetColor( 76, 128, 170, 200 );
		pSurf->DrawOutlinedRect( cardX, cardY, cardX + cardW, cardY + cardH );

		// Corner brackets (HL:Alyx HUD aesthetic)
		int brk = Max( 14, viewW / 56 );
		pSurf->DrawSetColor( 255, 176, 48, 255 );
		pSurf->DrawFilledRect( cardX, cardY, cardX + brk, cardY + 3 );
		pSurf->DrawFilledRect( cardX + cardW - brk, cardY, cardX + cardW, cardY + 3 );
		pSurf->DrawFilledRect( cardX + cardW - 3, cardY, cardX + cardW, cardY + brk );
		pSurf->DrawFilledRect( cardX, cardY + cardH - 3, cardX + brk, cardY + cardH );
		pSurf->DrawFilledRect( cardX + cardW - brk, cardY + cardH - 3, cardX + cardW, cardY + cardH );
		pSurf->DrawFilledRect( cardX + cardW - 3, cardY + cardH - brk, cardX + cardW, cardY + cardH );

		// Header divider line
		pSurf->DrawSetColor( 255, 162, 28, 185 );
		pSurf->DrawFilledRect( cardX + 18, cardY + headH, cardX + (int)( cardW * 0.55f ), cardY + headH + 2 );
		pSurf->DrawSetColor( 72, 186, 224, 135 );
		pSurf->DrawFilledRect( cardX + (int)( cardW * 0.55f ), cardY + headH, cardX + cardW - 18, cardY + headH + 2 );

		// Lambda emblem badge + title
		int badgeX = cardX + 22;
		int badgeY = cardY + ( headH - 54 ) / 2;
		pSurf->DrawSetColor( 255, 154, 24, 42 );
		pSurf->DrawFilledRect( badgeX, badgeY, badgeX + 54, badgeY + 54 );
		pSurf->DrawSetColor( 255, 166, 32, 235 );
		pSurf->DrawOutlinedRect( badgeX, badgeY, badgeX + 54, badgeY + 54 );

		const wchar_t *wszLambda = L"\x03BB";
		int lw = 0, lh = 0;
		pSurf->GetTextSize( m_hLogoFont, wszLambda, lw, lh );
		pSurf->DrawSetTextFont( m_hLogoFont );
		pSurf->DrawSetTextColor( 255, 174, 42, 255 );
		pSurf->DrawSetTextPos( badgeX + ( 54 - lw ) / 2, badgeY + ( 54 - lh ) / 2 - 2 );
		pSurf->DrawPrintText( wszLambda, 1 );

		const wchar_t *wszTitle = L"HALF-LIFE 2";
		pSurf->DrawSetTextFont( m_hTitleFont );
		pSurf->DrawSetTextColor( 245, 248, 255, 255 );
		pSurf->DrawSetTextPos( badgeX + 68, badgeY + 4 );
		pSurf->DrawPrintText( wszTitle, (int)wcslen( wszTitle ) );

		const wchar_t *wszSub = L"CO-OP VR EDITION";
		pSurf->DrawSetTextFont( m_hSubFont );
		pSurf->DrawSetTextColor( 86, 212, 244, 240 );
		pSurf->DrawSetTextPos( badgeX + 69, badgeY + 34 );
		pSurf->DrawPrintText( wszSub, (int)wcslen( wszSub ) );

		// Footer VR pointer hint bar
		int footH = 38;
		int footY = cardY + cardH - footH;
		pSurf->DrawSetColor( 16, 24, 38, 215 );
		pSurf->DrawFilledRect( cardX + 5, footY, cardX + cardW - 1, cardY + cardH - 1 );
		pSurf->DrawSetColor( 68, 118, 158, 120 );
		pSurf->DrawFilledRect( cardX + 18, footY, cardX + cardW - 18, footY + 1 );

		const wchar_t *wszHint = L"\x041B\x0443\x0447 \x2022 \x041A\x0443\x0440\x043E\x043A \x2014 \x0432\x044B\x0431\x043E\x0440  \x2022  Menu \x2014 \x0437\x0430\x043A\x0440\x044B\x0442\x044C";
		pSurf->DrawSetTextFont( m_hHintFont );
		pSurf->DrawSetTextColor( 162, 186, 210, 230 );
		pSurf->DrawSetTextPos( cardX + 20, footY + 11 );
		pSurf->DrawPrintText( wszHint, (int)wcslen( wszHint ) );
	}

private:
	bool m_bInGame;
	vgui::HFont m_hLogoFont;
	vgui::HFont m_hTitleFont;
	vgui::HFont m_hSubFont;
	vgui::HFont m_hHintFont;
	int m_nLastFontH;
};

static CVREscBackdropPanel *g_pVREscBackdrop = NULL;

void HL2VRMenu_PaintStyledEscBackdrop( int viewW, int viewH, bool bInGame )
{
	if ( !enginevgui )
		return;

	bool bShow = UseVR() && enginevgui->IsGameUIVisible();
	if ( !g_pVREscBackdrop )
	{
		if ( !bShow )
			return;
		vgui::VPANEL gameUIRoot = enginevgui->GetPanel( PANEL_GAMEUIDLL );
		if ( !gameUIRoot )
			return;
		g_pVREscBackdrop = new CVREscBackdropPanel( gameUIRoot );
	}

	g_pVREscBackdrop->SyncState( viewW, viewH, bInGame, bShow );
}

void HL2VRMenu_Shutdown()
{
	if ( g_pVREscBackdrop )
	{
		g_pVREscBackdrop->MarkForDeletion();
		g_pVREscBackdrop = NULL;
	}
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

CON_COMMAND( hl2vr_playermodel, "Open Synergy-style Player Model selector" )
{
	HL2VRMenu_OpenTab( kTabModel );
}
