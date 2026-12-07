# Kainé's Salvation

Drop-in ASI modpack for **NieR Replicant ver.1.22474487139** (Steam v1.0.3.0) to play the full game as Kainé (`kaineE`), bundled with companion fixes, visuals, and a save backup.

---

## Install

1. Download `KainesSalvation_Core_v1.0.0.zip` from [Releases](https://github.com/Velgoh/kaines-salvation/releases/latest) (and optionally `KainesSalvation_Visuals_v1.0.0.zip`).
2. Extract and paste the contents directly into your `NieR Replicant ver.1.22474487139` game folder (where `NieR Replicant ver.1.22474487139.exe` lives), merging folders when prompted.
3. Launch normally through Steam.

- **Uninstall Core**: remove `winmm.dll`, `KaineFullGame.*`, `NierReplicantFix.*`, and `NierReplicantGFX.*`.
- **Uninstall Visuals**: remove `dinput8.dll`, `dinput8.ini`, `dxgi.dll`, `dxgi.ini`, `custom_dxgi.ini`, `ReShade64.dll`, `ReShade.ini`, `ReShadeGUI.ini`, `Nier - ReShade Perfect Setting.ini`, `3Dmigoto64.dll`, `d3dcompiler_46.dll`, `d3dx.ini`, `Assets/`, `Drivers/`, `Fonts/`, `Global/`, `Mods/`, `ReShade/`, `reshade-shaders/`, `ShaderFixes/`, and `SK_Res/`.

---

## Included

### Core (`KainesSalvation_Core_v1.0.0.zip`)
- **Ultimate ASI Loader x64 (`winmm.dll`)** — Loads `.asi` plugins straight from the game folder via Steam.
- **KaineFullGame (`KaineFullGame.asi`, `KaineFullGame.ini`)**
  - Playable `kaineE` across Prologue, Act I, Act II, and Route E.
  - Missing-animation fallbacks (indoors, stairs, NPC dialogue/calm turns, fishing, boar riding, item pickups, boxes, bombs).
  - Smooth normal-door traversal (`0.45s` jog-through) + heavy stone door `PlayerCloseDoor` fix, scripted walk/stair root-motion scaling (`2.0x`), ladder top-ledge safety net, and Junk Heap bomb lift/throw timing fixes.
  - Automatic Route E difficulty & bomb-damage scaling matched to in-game **Easy / Normal / Hard** (`3.5x` Act I & Act II Easy/Normal; `1.0x` Act II Hard & Route E), plus Save/Load card level display sync.
- **NierReplicantFix (`NierReplicantFix.asi`, `NierReplicantFix.ini`)** — Framerate unlock, intro skip, aspect ratio/HUD/SSAO/mouse/hotplug fixes.
- **NierReplicantGFX (`NierReplicantGFX.asi`, `NierReplicantGFX.ini`)** — Improved AO, high-precision color buffers, dithering, feedback blur removal.

### Visuals (`KainesSalvation_Visuals_v1.0.0.zip`, optional)
- **Special K + HD Texture Pack** (`dinput8.dll`, `dinput8.ini`, `SK_Res/`)
- **ReShade + Preset** (`dxgi.dll`, `ReShade.ini`, `Nier - ReShade Perfect Setting.ini`, `reshade-shaders/`)
- **3DMigoto** (`3Dmigoto64.dll`, `d3dx.ini`, `Mods/`, `ShaderFixes/`)

---

## Save File

My Steam save backup is stored in `save/` (`GAMEDATA` and `drawing_settings.ini`) and attached as `KainesSalvation_SaveFile_v1.0.0.zip` in [Releases](https://github.com/Velgoh/kaines-salvation/releases/latest).

1. Back up your existing saves first.
2. Copy `GAMEDATA` and `drawing_settings.ini` into `%USERPROFILE%\Documents\My Games\NieR Replicant ver.1.22474487139\Steam\<YourSteamID64>\`.

---

## Build from Source

Visual Studio 2022 C++ x64 build tools (`cl.exe`):

```bat
build.bat
```

Run tests:

```bat
cl /nologo /O2 /EHsc /MT /std:c++20 /W4 /D_CRT_SECURE_NO_WARNINGS tests\test_kaine.cpp /Fe:build\test_kaine.exe && build\test_kaine.exe
```

---

## Support

Glory to mankind.
