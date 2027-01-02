# Half-Life 2 Co-op VR

Native C++ **Half-Life 2 Co-op VR** mod built on `ValveSoftware/source-sdk-2013` (`hl2mp`, x64) with OpenVR.
Supports **VR players (Quest / SteamVR)** and **flatscreen PC players** together on the same server.

Base SDK commit: `93cc9fd08e7fcf31c91429bedf205f4d369eadea`

## Status

| Platform | Flatscreen PC | VR (OpenVR) |
|---|---|---|
| **Linux x64** | Ready (`client.so` / `server.so`) | Working (`-hl2vr -gl -novid`) |
| **Windows x64** | Build from source (`client.dll` / `server.dll`) | Needs D3D9 submit in `CHl2CoopVR::DoDistortionProcessing` |

> **Note:** This repo contains only the source patch (`hl2coop-vr.patch`), new mod files (`overlay/`), and `openvr_capi.h`. No proprietary Valve binaries or HL2/HL2:VR game assets are included.

## What's included

- Native OpenVR backend (`ISourceVirtualReality` + `IClientRenderTargets`, zero-copy GL submit on Linux, height calibration, `hl2vr_scale`, `hl2vr_flip_proj_x/y`).
- SteamVR Input (`vr_actions/*.json`): 45° snap turn, weapon switching, capacitive finger touch + analog grip, ladder climbing (`IN_FORWARD/BACK/MOVELEFT/MOVERIGHT`).
- Real 3D HEV hands (`models/weapons/v_hands.mdl`) with HL2:VR `player_hand_animation.mdl` `@hands_open → @hands_close` quaternion poses.
- Full 360° weapons (auto-loads HD `vr_*.mdl` when **Half-Life 2: VR Mod** `658920` is installed, falls back to stock `w_*.mdl`).
- Crossbow 3D PiP optical scope (`3.5x ↔ 6x`).
- High-contrast VR Esc menu (`VR SETTINGS` panel).
- Multiplayer sync (`hl2vr_pose` 25 Hz: head + L/R hands + analytical 2-bone arm IK + server/client `Weapon_ShootPosition()` muzzle aiming).
- Campaign fixes: `trigger_changelevel` enabled in co-op (`hl2vr_coop_changelevel 1`), SP->MP `AI_GetSinglePlayer()` / `CAI_ScriptConditions` / `sceneentity` NULL guards, additive sprite VMT overrides, full HL2 `cfg/skill.cfg`, HL2 NPC animations unshadowed in `gameinfo.txt`.
- SteamVR `changelevel` GL cache self-heal (`err=102` / `glIsFramebuffer` / `glIsTexture`).

## Required Steam games

- **Half-Life 2** (AppID `220`)
- **Source SDK Base 2013 Multiplayer** (AppID `243750`)
- *(Optional)* **Half-Life 2: VR Mod** (AppID `658920`) — for HD `vr_*.mdl` weapon models

## Setup — Windows (flatscreen PC friend & AI agent guide)

1. Install **Git**, **Python 3**, and **Visual Studio 2022** with **Desktop development with C++** (MSVC x64).
2. Clone this repo and apply the patch to `source-sdk-2013`:
   ```powershell
   git clone https://github.com/jpl322jops-source/hl2coop-vr.git
   cd hl2coop-vr
   powershell -ExecutionPolicy Bypass -File .\apply.ps1
   ```
3. Build `client.dll` and `server.dll` (x64 Release) from **Developer Command Prompt for VS 2022**:
   ```cmd
   cd source-sdk-2013\src
   devtools\bin\vpc.exe /hl2mp /define:SOURCESDK +everything /mksln hl2coop_vr.sln
   msbuild hl2coop_vr.sln /p:Configuration=Release /p:Platform=x64 /m
   ```
   *(If VPC fails to target x64, open `hl2coop_vr.sln` in VS 2022 or check `devtools\bin\vpc.exe /hl2mp /x64 /define:SOURCESDK +everything /mksln hl2coop_vr.sln` and ensure `client_hl2mp` + `server_hl2mp` build to `game\mod_hl2mp\bin\x64\`.)*
4. Copy `source-sdk-2013\game\mod_hl2mp` to:
   ```text
   C:\Program Files (x86)\Steam\steamapps\sourcemods\hl2coop_vr
   ```
   Ensure `bin\x64\client.dll` and `bin\x64\server.dll` are inside (do **not** copy `.pdb` files).
5. Restart Steam. **Half-Life 2 Co-op VR** appears in your library.

### Windows VR note (for Windows VR players / AI agents)

- Copy `openvr_api.dll` (x64 from Valve OpenVR) into `sourcemods\hl2coop_vr\bin\x64\`.
- In `src/game/client/hl2coop_vr/hl2coop_vr.cpp`, `CHl2CoopVR::DoDistortionProcessing()` currently implements the **Linux OpenGL** path (`#ifndef _WIN32`). Windows VR players need a D3D9 texture submit (`TextureType_DirectX`) added under `#ifdef _WIN32` (flatscreen PC players do **not** need this).

## Setup — Linux

1. Install `podman` (and Steam + games above).
2. Run:
   ```bash
   git clone https://github.com/jpl322jops-source/hl2coop-vr.git
   cd hl2coop-vr
   ./apply.sh
   ```
3. Copy `libopenvr_api.so` (x64) to `source-sdk-2013/game/mod_hl2mp/bin/linux64/`.
4. Create the real directory (Steam ignores symlinks in `sourcemods/`):
   ```bash
   mkdir -p ~/.local/share/Steam/steamapps/sourcemods/hl2coop_vr
   cp -a source-sdk-2013/game/mod_hl2mp/* ~/.local/share/Steam/steamapps/sourcemods/hl2coop_vr/
   ```
5. Build & sync:
   ```bash
   ./source-sdk-2013/src/build_hl2coop_vr.sh release
   ```
6. Restart Steam.

## Playing together (VR + PC)

### Campaign vehicles in VR

Use the same updated build on the host and clients. The standard Quest bindings are listed below. Remapped actions follow the current SteamVR binding and in-game preset.

| Action | Quest default |
| --- | --- |
| Enter or leave the driver seat | Right grip (Use) |
| Drive and steer the airboat or jeep | Left stick |
| Boost / brake in the jeep | Left stick click / A |
| Fire or charge the mounted gun when available | Right / left trigger |
| Rotate the crane / extend or retract the arm | Left stick horizontal / vertical |
| Drop the magnet or release the load | Either trigger |

While seated, the move stick uses vehicle axes. Looking around does not redirect throttle or steering. Snap turn and weapon cycling resume on foot. Campaign vehicles still have one driver seat.

### Launch options
- **VR player (Linux):** `-hl2vr -gl -novid`
- **Flatscreen PC player (Linux or Windows):** `-novid`

### Connect via Tailscale / ZeroTier (recommended, no port forwarding)
**Host** (in game console `~`):
```text
sv_lan 0
maxplayers 4
mp_friendlyfire 0
map d1_trainstation_02
```
**Friend** (in game console `~`):
```text
connect <HOST_TAILSCALE_OR_LAN_IP>:27015
```
*(Or forward UDP port `27015` on the host router and connect to the host's public IP.)*
