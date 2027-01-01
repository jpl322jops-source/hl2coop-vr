"GameMenu"
{
	"1"
	{
		"label" "RESUME GAME"
		"command" "ResumeGame"
		"OnlyInGame" "1"
	}
	"2"
	{
		"label" "VR SETTINGS"
		"command" "engine hl2vr_menu"
	}
	"3"
	{
		"label" "CREATE SERVER"
		"command" "OpenCreateMultiplayerGameDialog"
	}
	"4"
	{
		"label" "FIND SERVERS"
		"command" "OpenServerBrowser"
	}
	"5"
	{
		"label" "OPTIONS"
		"command" "OpenOptionsDialog"
	}
	"6"
	{
		"label" "ACTIVATE VR"
		"command" "engine vr_activate"
		"OnlyWhenVREnabled" "1"
		"OnlyWhenVRInactive" "1"
	}
	"7"
	{
		"label" "DEACTIVATE VR"
		"command" "engine vr_deactivate"
		"OnlyWhenVREnabled" "1"
		"OnlyWhenVRActive" "1"
	}
	"8"
	{
		"label" "DISCONNECT"
		"command" "Disconnect"
		"OnlyInGame" "1"
	}
	"9"
	{
		"label" "QUIT"
		"command" "Quit"
	}
}
