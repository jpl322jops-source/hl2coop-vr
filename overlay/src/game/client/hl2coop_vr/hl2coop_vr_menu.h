//========= Half-Life 2 Co-op VR Mod ==========================================//
//
// Purpose: VR Settings VGUI menu accessible from the Esc / Main Menu
//          ("VR SETTINGS" -> hl2vr_menu). Dynamically scaled for sharp
//          1024x768 1:1 VR VGUI space and desktop resolutions with large
//          laser-clickable buttons and custom crisp antialiased fonts across
//          3 tabs: Camera & Turn, Controls & Binds, and VR & Graphics.
//
//=============================================================================//

#ifndef HL2COOP_VR_MENU_H
#define HL2COOP_VR_MENU_H

#ifdef _WIN32
#pragma once
#endif

class CHl2CoopVRMenuPanel;

// Toggle, show/hide, open a specific tab, or query the VR Settings VGUI menu panel.
void HL2VRMenu_Toggle();
void HL2VRMenu_Show( bool bShow );
void HL2VRMenu_OpenTab( int nTab );
bool HL2VRMenu_IsVisible();

// Paints a styled translucent HEV-glass backdrop & Lambda header behind the VR Esc / Main Menu.
void HL2VRMenu_PaintStyledEscBackdrop( int viewW, int viewH, bool bInGame );

// Cleanly destroys the VGUI menu panel during client/VR shutdown.
void HL2VRMenu_Shutdown();

#endif // HL2COOP_VR_MENU_H
