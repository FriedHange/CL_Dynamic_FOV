# Arma 3 Dynamic FOV

Dual-edition HUD-safe Field of View mod for Arma 3.

## Editions

- **`@DynamicFOV_SP`** (Singleplayer / Non-BattlEye): Contains `addons/fov_core.pbo` and `dynamic_fov_x64.dll`. Hooks `Arma3_x64.exe`'s CPU-side camera frustum update via MinHook + AOB pattern scan. Controlled live via CBA_A3 Addon Options and keybinds.
- **`@DynamicFOV_MP`** (Multiplayer / BattlEye-Safe): Contains only `addons/fov_lite_config.pbo` with **no `.dll` files**. Overrides `ViewPilot` zoom limits (`initFov`, `minFov`, `maxFov`) on infantry and base vehicle classes.

Neither edition modifies `.Arma3Profile` (`fovTop`/`fovLeft`) or UI `safeZone` globals.

## Prerequisites

- **Native DLL (`dynamic_fov_x64.dll`):**
  - CMake 3.20+
  - Visual Studio 2022 Build Tools with C++ x64/x86 build tools and Windows 10/11 SDK
  - MinHook (fetched automatically via CMake `FetchContent` `v1.3.4`, or vendored in `ext/third_party/minhook/`)
- **PBO Packaging:**
  - Any one of `hemtt`, Mikero `MakePbo.exe`, or Arma 3 Tools `AddonBuilder.exe`

## Build

```powershell
# Build both DLL and PBO releases
powershell -ExecutionPolicy Bypass -File tools/build_releases.ps1

# Pack PBOs only
powershell -ExecutionPolicy Bypass -File tools/build_releases.ps1 -SkipDll

# Build DLL only
powershell -ExecutionPolicy Bypass -File tools/build_releases.ps1 -SkipPbo
```

Outputs:
- `release/@DynamicFOV_SP/addons/fov_core.pbo`
- `release/@DynamicFOV_SP/dynamic_fov_x64.dll`
- `release/@DynamicFOV_MP/addons/fov_lite_config.pbo` (verified zero `.dll` files)

## Runtime Signature Override (`dynamic_fov_sigs.ini`)

Place an optional `dynamic_fov_sigs.ini` next to `dynamic_fov_x64.dll` to test AOB patterns and offsets without recompiling:

```ini
[CameraFrustum]
pattern=48 89 5C 24 ? 57 48 83 EC 20
mask=
hook_offset=0
offset_fov_h=0
offset_fov_v=0
```

Leave `pattern` unset (or equal to `TODO_FILL_AOB_SIGNATURE`) to keep the extension in safe passive mode (`OK:1.0.0:SIG_NOT_FOUND`).

## Current Status

`ext/include/signatures.hpp` currently contains placeholder AOB signatures pending Cheat Engine + Ghidra memory discovery.
