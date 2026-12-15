# Ghost Recon Wildlands — Suppression Mod

Plugins for *Tom Clancy's Ghost Recon Wildlands* built for [grw-scripthook](https://github.com/GameXueRen/grw-scripthook) (`dinput8.dll`) that add camera bullet suppression effects when enemy rounds pass or impact near the player.

## Variants

This repository provides two `.cpp` implementations in `src\` and their prebuilt binaries in `bin\`:

1. **`GRW_Suppression.asi` (`src/main.cpp`)** — Full-featured suppression plugin:
   - **Bullet Proximity Suppression**: Calculates the 3D closest point of approach from enemy shots to the active camera (ignoring shots fired by the player or teammates, and falling back to impact distance if the shooter is unknown).
   - **Camera Flinch & Sway**: Applies damped pitch/roll flinch kicks on near misses and sustained aim sway while suppressed.
   - **Tunnel-Vision FOV Punch**: Narrows the camera FOV proportionally to the current suppression level.
   - **State-Aware Overrides**: Automatically releases camera rotation and FOV overrides when disabled, in the pause/F4 menu, or while using the drone, binoculars, map, or loadout.
   - **Built-in D3D11 Radial Vignette**: Renders a smooth, aspect-aware fullscreen vignette directly via Direct3D 11 as suppression builds, creeping inward from the screen edges. Fully customizable in-game (intensity, clear radius, softness, response curve, heartbeat pulse, RGB tint, plus a **Preview Vignette (Test)** toggle and **Reset Vignette Defaults** button) and persisted to `[Vignette]` in `GRW_Suppression.ini`.
   - **Live Tuning UI & INI Auto-Save**: Adds a `Squad Suppression Mod` entry to the `F4` ScriptHook menu with toggles for **Enable Suppression** and **Settings Window** (live sliders for trigger radius, buildup, decay rate, hold duration, flinch strength, aim sway strength, FOV punch, and all vignette parameters). Changes made in-game are automatically saved back to `GRW_Suppression.ini`.
   - **Optional ReShade Integration**: Publishes the current suppression level (`0.0`–`1.0`) as a `float` in Windows shared memory at `Local\GRW_SuppressionLevel`.
   - **PvP Mode Blacklist**: Automatically disabled in Ghost War and Mercenaries modes.

2. **`GRW_Suppression_gpt.asi` (`src/gpt.cpp`)** — Lightweight ScriptHook Reforged prototype:
   - **Optional Export Probing**: Dynamically probes `dinput8.dll` at runtime for `ShOnFire`, camera override (`ShCameraHookInstall` / `ShCameraAngles` / `ShCameraApply` / `ShCameraReleaseFields`), and HUD (`ShHudCreate` / `ShHudSet` / `ShHudColour` / `ShHudShow`) exports.
   - **Thread-Safe Shot Queue**: Buffers enemy NPC/turret fire events and evaluates 3D closest point of approach to the player on each frame.
   - **HUD & Camera Shake**: Displays a bottom-left `SUPPRESSED: <N>%` indicator and applies subtle camera shake when the corresponding optional APIs are available.
   - **Built-in D3D11 Radial Vignette**: Includes the same customizable D3D11 fullscreen vignette (`[Vignette]` section in `GRW_Suppression_gpt.ini`) with live **Preview Vignette (Test)** and **Reset Vignette Defaults** controls in its Settings Window.
   - **Live Tuning UI**: Adds a `Suppression Prototype (GPT)` entry to the `F4` ScriptHook menu (when `ShMenu*` / `ShDraw*` exports are available) with toggles for **Enable Suppression** and **Settings Window** (live controls for HUD visibility, near-miss radius, suppression decay, suppression gain, camera shake, and all vignette parameters).

## Configuration (`.ini`)

Both plugins load an `.ini` file from the **same directory as the `.asi`** on startup (the `.ini` filename matches the `.asi` filename).

### `bin/GRW_Suppression.ini`

```ini
[Suppression]
Enabled=1
TriggerRadius=3.5
BuildupPerShot=0.30
DecayRate=0.22
HoldDuration=0.55
FlinchStrength=1.0
AimSwayStrength=1.0
TunnelFovPunch=3.5
```

| Key | Default | Range | Description |
| --- | --- | --- | --- |
| `Enabled` | `1` | `0` or `1` | Enables (`1`) or disables (`0`) suppression on startup |
| `TriggerRadius` | `3.5` | `1.0` – `8.0` | Distance in meters from the camera/head to trigger suppression |
| `BuildupPerShot` | `0.30` | `0.05` – `0.80` | Suppression added per close round (scaled by proximity) |
| `DecayRate` | `0.22` | `0.05` – `1.00` | Suppression lost per second after `HoldDuration` expires |
| `HoldDuration` | `0.55` | `0.0` – `2.0` | Delay in seconds before suppression starts decaying |
| `FlinchStrength` | `1.0` | `0.0` – `3.0` | Multiplier for camera pitch/roll flinch kick |
| `AimSwayStrength` | `1.0` | `0.0` – `3.0` | Multiplier for sustained aim sway while suppressed |
| `TunnelFovPunch` | `3.5` | `0.0` – `10.0` | Degrees of FOV narrowing at maximum suppression |

### `bin/GRW_Suppression_gpt.ini`

```ini
[Suppression]
Enabled=1
NearMissRadius=2.4
SuppressionDecay=0.38
SuppressionGain=0.35
MaxCameraShakeDeg=1.2
ShowHud=1
```

| Key | Default | Range | Description |
| --- | --- | --- | --- |
| `Enabled` | `1` | `0` or `1` | Enables (`1`) or disables (`0`) suppression on startup |
| `NearMissRadius` | `2.4` | `0.5` – `10.0` | Near-miss radius in meters from the player's head/body |
| `SuppressionDecay` | `0.38` | `0.05` – `2.0` | Suppression lost per second |
| `SuppressionGain` | `0.35` | `0.05` – `1.0` | Suppression added per near-miss (scaled by proximity) |
| `MaxCameraShakeDeg` | `1.2` | `0.0` – `5.0` | Maximum camera shake amplitude in degrees |
| `ShowHud` | `1` | `0` or `1` | Shows (`1`) or hides (`0`) the HUD suppression indicator |

### `[Vignette]` (Both `GRW_Suppression.ini` and `GRW_Suppression_gpt.ini`)

```ini
[Vignette]
Enabled=1
Intensity=0.78
Radius=0.45
Softness=0.38
Curve=1.00
Pulse=0.15
ColorR=0.00
ColorG=0.00
ColorB=0.00
```

| Key | Default | Range | Description |
| --- | --- | --- | --- |
| `Enabled` | `1` | `0` or `1` | Enables (`1`) or disables (`0`) the built-in D3D11 vignette |
| `Intensity` | `0.78` | `0.0` – `1.0` | Maximum corner opacity at full suppression |
| `Radius` | `0.45` | `0.15` – `0.95` | Inner clear radius at full suppression (smaller = tighter tunnel) |
| `Softness` | `0.38` | `0.05` – `0.80` | Edge feathering width |
| `Curve` | `1.00` | `0.50` – `2.50` | Suppression-to-vignette response curve exponent (`>1` delays onset) |
| `Pulse` | `0.15` | `0.0` – `1.0` | Subtle rhythmic pulse strength at high suppression |
| `ColorR` / `ColorG` / `ColorB` | `0.00` | `0.0` – `1.0` | RGB tint (`0, 0, 0` = pure black) |

## Requirements

- *Tom Clancy's Ghost Recon Wildlands*
- `grw-scripthook` (`dinput8.dll` supporting `SH_API_VERSION` 2 for `GRW_Suppression.asi`)

## Building

Open an **x64 Native Tools Command Prompt for VS** and run from `src\`:

```bat
cl /nologo /W4 /O2 /EHsc /LD /I "..\lib" main.cpp /Fe:..\bin\GRW_Suppression.asi
cl /nologo /W4 /O2 /EHsc /LD gpt.cpp /Fe:..\bin\GRW_Suppression_gpt.asi
```

No external `.lib` import library is required; both plugins resolve `grw-scripthook` exports from `dinput8.dll` at runtime.

## Installation

Choose **one** of the two plugins (do not install both simultaneously):

- **Main plugin**: Copy `bin\GRW_Suppression.asi` and `bin\GRW_Suppression.ini` into your Wildlands `plugins\` folder (for example, `plugins\GRW_Suppression\`), then press `F4` in-game to open the ScriptHook menu and tweak settings live.
- **Prototype plugin**: Copy `bin\GRW_Suppression_gpt.asi` and `bin\GRW_Suppression_gpt.ini` into your Wildlands `plugins\` folder (for example, `plugins\GRW_Suppression_gpt\`).
