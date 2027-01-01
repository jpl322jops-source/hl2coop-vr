#base "SourceSchemeBase.res"

///////////////////////////////////////////////////////////
// Half-Life 2 Co-op VR — High-Contrast VR-Readable Scheme
//
// Overrides SourceSchemeBase.res for large, crisp, bold
// Esc / Main Menu typography and dark HEV slate styling
// at 1024x768 VR (1:1 _rt_gui) and desktop resolutions.
///////////////////////////////////////////////////////////
Scheme
{
	Colors
	{
		"White"				"245 248 252 255"
		"OffWhite"			"230 236 245 255"
		"DullWhite"			"186 196 212 255"
		"Orange"			"255 154 31 255"
		"HEVAmber"			"255 162 28 255"
		"HEVGold"			"255 212 96 255"
		"SlateBG"			"18 22 30 244"
		"SlateControl"		"34 42 56 255"
		"SlateHover"		"52 64 84 255"
		"SlateBorder"		"78 94 118 255"
		"DarkText"			"16 18 22 255"
	}

	BaseSettings
	{
		// Large, high-contrast VR-friendly Esc / Main Menu
		MainMenu.TextColor			"242 245 250 255"
		MainMenu.ArmedTextColor		"255 162 28 255"
		MainMenu.DepressedTextColor	"255 212 96 255"
		MainMenu.MenuItemHeight		"25"
		MainMenu.Inset				"42"
		MainMenu.Backdrop			"14 18 26 218"

		// Clean dark HEV slate styling for standard GameUI dialogs (Options, Create/Find Server)
		Frame.BgColor					"18 22 30 242"
		Frame.OutOfFocusBgColor			"18 22 30 228"
		Frame.FocusTransitionEffectTime	"0.05"
		Frame.TransitionEffectTime		"0.05"

		Button.TextColor				"236 240 246 255"
		Button.BgColor					"34 42 56 235"
		Button.ArmedTextColor			"255 162 28 255"
		Button.ArmedBgColor				"52 64 84 255"
		Button.DepressedTextColor		"255 212 96 255"
		Button.DepressedBgColor			"26 32 42 255"

		ListPanel.TextColor				"230 236 245 255"
		ListPanel.BgColor				"14 18 24 240"
		ListPanel.SelectedTextColor		"16 18 22 255"
		ListPanel.SelectedBgColor		"255 154 31 255"

		PropertySheet.TextColor			"216 224 236 255"
		PropertySheet.SelectedTextColor	"255 162 28 255"

		Border.Bright					"92 108 134 255"
		Border.Dark						"12 16 22 255"
	}

	Fonts
	{
		// Esc / Main Menu item font — large, bold, anti-aliased with drop shadow
		"MenuLarge"
		{
			"1"
			{
				"name"		"Verdana"
				"tall"		"34"
				"weight"	"800"
				"antialias"	"1"
				"dropshadow" "1"
				"yres"		"480 800"
			}
			"2"
			{
				"name"		"Verdana"
				"tall"		"36"
				"weight"	"800"
				"antialias"	"1"
				"dropshadow" "1"
				"yres"		"801 1199"
			}
			"3"
			{
				"name"		"Verdana"
				"tall"		"46"
				"weight"	"800"
				"antialias"	"1"
				"dropshadow" "1"
				"yres"		"1200 10000"
			}
		}

		"Default"
		{
			"1"
			{
				"name"		"Verdana"
				"tall"		"18"
				"weight"	"500"
				"antialias"	"1"
			}
		}

		"DefaultBold"
		{
			"1"
			{
				"name"		"Verdana"
				"tall"		"18"
				"weight"	"800"
				"antialias"	"1"
			}
		}

		"UiBold"
		{
			"1"
			{
				"name"		"Verdana"
				"tall"		"16"
				"weight"	"800"
				"antialias"	"1"
			}
		}
	}
}
