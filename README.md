# Ghost Recon Wildlands — Suppression Mod

A plugin for *Tom Clancy's Ghost Recon Wildlands* built for [grw-scripthook](https://github.com/GameXueRen/grw-scripthook) (`dinput8.dll`) that adds camera bullet suppression effects when enemy rounds pass or impact near the player.

## Features

- **Bullet Proximity Suppression**: Calculates the 3D closest point of approach from enemy shots to the active camera (ignoring shots fired by the player or teammates, and falling back to impact distance if the shooter is unknown).
- **Camera Flinch & Sway**: Applies damped pitch/roll flinch kicks on near misses and sustained aim sway while suppressed.
- **Tunnel-Vision FOV Punch**: Narrows the camera FOV proportionally to the current suppression level.
- **State-Aware Overrides**: Automatically releases camera rotation and FOV overrides when disabled, in the pause/F4 menu, or while using the drone, binoculars, map, or loadout.
- **Live Tuning UI**: Adds a `Squad Suppression Mod` entry to the `F4` ScriptHook menu with toggles for **Enable Suppression** and **Settings Window** (live sliders for trigger radius, buildup, decay rate, hold duration, flinch strength, aim sway strength, and FOV punch).
- **Optional ReShade Integration**: Publishes the current suppression level (`0.0`–`1.0`) as a `float` in Windows shared memory at `Local\GRW_SuppressionLevel`.
- **PvP Mode Blacklist**: Automatically disabled in Ghost War and Mercenaries modes.

## Requirements

- *Tom Clancy's Ghost Recon Wildlands*
- `grw-scripthook` (`dinput8.dll` supporting `SH_API_VERSION` 2)

## Building

Open an **x64 Native Tools Command Prompt for VS** and run from `src\`:

```bat
cl /EHsc /LD /I "..\lib" main.cpp /Fe:SuppressionMod.asi
```

No external `.lib` import library is required; `SuppressionMod.asi` resolves `grw-scripthook` exports from `dinput8.dll` at runtime.

## Installation

Copy `SuppressionMod.asi` into your Wildlands `plugins\` folder (for example, `plugins\SuppressionMod\SuppressionMod.asi`), then press `F4` in-game to open the ScriptHook menu and configure settings.
