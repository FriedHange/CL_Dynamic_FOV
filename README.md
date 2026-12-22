# Arma 3 Dynamic FOV (`@CL_Dynamic_FOV`)

HUD-safe Field of View mod for Arma 3 using a native x64 `callExtension` DLL.

## Overview

- **`@CL_Dynamic_FOV`**: Contains `addons/fov_core.pbo` and `dynamic_fov_x64.dll`. Hooks `Arma3_x64.exe`'s CPU-side camera frustum update via MinHook + AOB pattern scan. Controlled live via CBA_A3 Addon Options and keybinds.

Does not modify `.Arma3Profile` (`fovTop`/`fovLeft`) or UI `safeZone` globals.

## Prerequisites

- **Native DLL (`dynamic_fov_x64.dll`):**
  - CMake 3.20+
  - Visual Studio 2022 Build Tools with C++ x64/x86 build tools and Windows 10/11 SDK
  - MinHook (fetched automatically via CMake `FetchContent` `v1.3.4`, or vendored in `ext/third_party/minhook/`)
- **PBO Packaging:**
  - Any one of `hemtt`, Mikero `MakePbo.exe`, or Arma 3 Tools `AddonBuilder.exe`

## Build

```powershell
# Build both DLL and PBO release
powershell -ExecutionPolicy Bypass -File tools/build_releases.ps1

# Pack PBO only
powershell -ExecutionPolicy Bypass -File tools/build_releases.ps1 -SkipDll

# Build DLL only
powershell -ExecutionPolicy Bypass -File tools/build_releases.ps1 -SkipPbo
```

Outputs:
- `P:\mods\@CL_Dynamic_FOV\addons\fov_core.pbo`
- `P:\mods\@CL_Dynamic_FOV\dynamic_fov_x64.dll`
- `P:\mods\@CL_Dynamic_FOV\mod.cpp`

## Mikero `pboProject` Crunching

The addon uses prefix `fov_core` (`P:\fov_core` junction pointing to `mod\addons\fov_core`) and lowercase `requiredAddons[] = {"cba_main"};` so Mikero `pboProject` can crunch `P:\fov_core` directly into `P:\mods\@CL_Dynamic_FOV`.

## Runtime Signature Override (`dynamic_fov_sigs.ini`)

Place an optional `dynamic_fov_sigs.ini` next to `dynamic_fov_x64.dll` to override AOB patterns and offsets without recompiling:

```ini
[CameraFrustum]
pattern=48 89 5C 24 ? 57 48 83 EC 20
mask=
hook_offset=0
offset_fov_h=0x1C4
offset_fov_v=0x1C8
```

## Current Status

`ext/include/signatures.hpp` contains verified AOB signatures for `Camera::SetPerspective`, `GScene`, `World::UpdateCamera`, and `World::CanRenderPiP`.
