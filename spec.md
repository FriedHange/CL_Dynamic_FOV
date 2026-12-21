# Dynamic FOV Mod for Arma 3 — Engineering Specification

## 1. Objective

Build a dual-edition Arma 3 mod that provides real-time, HUD-safe Field of View (FOV) adjustment with independent horizontal/vertical limits and automatic scope/ADS clamping:

1. **Full Edition (`@DynamicFOV_SP`) — Singleplayer / Non-BattlEye:** Uses a native x64 C++ `callExtension` DLL (`dynamic_fov_x64.dll`) hooked into `Arma3_x64.exe`'s CPU-side camera frustum update via MinHook + AOB signature scanning, controlled live through CBA_A3 Addon Options and keybinds.
2. **Lite Edition (`@DynamicFOV_MP`) — Multiplayer / BattlEye-Safe:** Pure config-only PBO (`fov_lite_config.pbo`) with **zero DLL files** in the release folder. Overrides `ViewPilot` (`initFov`, `minFov`, `maxFov`) on `CAManBase` and vehicle classes so players get wider HUD-safe FOV via native continuous zoom.

### Non-Negotiable Constraints
- **Never touch `.Arma3Profile` (`fovTop`/`fovLeft`) or UI `safeZone` globals.** All 2D HUDs, ACE menus, and UI grids must remain unstretched.
- **Never hook only the DirectX projection matrix.** Hook the engine's CPU-side `Camera` frustum/FOV write so `worldToScreen`, 3D icons, ACE interaction points, and vehicle HMDs remain aligned.
- **Never bundle `dynamic_fov_x64.dll` inside `@DynamicFOV_MP`.** BattlEye flags unwhitelisted DLLs in loaded mod directories even if unused.
- **Graceful fallback:** `fov_core` must ping the DLL on init and silently disable DLL calls if the DLL is absent or returns `SIG_NOT_FOUND`.

## 2. Repository Structure

```text
arma3-dynamic-fov/
├── SPEC.md
├── README.md
├── CMakeLists.txt
├── ext/
│   ├── third_party/
│   │   └── minhook/
│   ├── include/
│   │   ├── arma_extension.hpp
│   │   ├── fov_state.hpp
│   │   ├── pattern_scanner.hpp
│   │   ├── camera_hook.hpp
│   │   └── signatures.hpp
│   └── src/
│       ├── dllmain.cpp
│       ├── arma_extension.cpp
│       ├── pattern_scanner.cpp
│       └── camera_hook.cpp
├── mod/
│   ├── addons/
│   │   └── fov_core/
│   │       ├── config.cpp
│   │       ├── XEH_preInit.sqf
│   │       ├── XEH_postInit.sqf
│   │       └── functions/
│   │           ├── fn_init.sqf
│   │           ├── fn_pushConfig.sqf
│   │           ├── fn_onOptics.sqf
│   │           ├── fn_syncState.sqf
│   │           ├── fn_evaluateState.sqf
│   │           └── fn_showToast.sqf
│   └── optionals/
│       └── fov_lite_config/
│           └── config.cpp
└── tools/
    └── build_releases.ps1
```

## 3. Native C++ Extension (`ext/`)

### Build Requirements
- Target: Windows x64 (`dynamic_fov_x64.dll`), C++20, MSVC (`CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"` for static CRT so users do not need extra VC++ redistributables).
- Dependency: `MinHook` (via CMake `FetchContent` or git submodule).

### Exported Entry Points (`arma_extension.cpp`)
Implement standard Arma 3 x64 extension exports (`extern "C" __declspec(dllexport)`):
- `RVExtensionVersion(char* output, int outputSize)`
- `RVExtensionArgs(char* output, int outputSize, const char* function, const char** argv, int argc)`

### `callExtension` Protocol

| Command | Arguments (`argv`) | Return Value | Behavior |
| :--- | :--- | :--- | :--- |
| `ping` | none | `"OK:1.0.0:HOOKED"` or `"OK:1.0.0:SIG_NOT_FOUND"` | Health & hook verification check |
| `set_config` | `[enabled, baseHFovDeg, unlockHV, vFovOverrideDeg, adsMode, adsOffsetDeg, adsFixedFovDeg, disableRmbZoom, lerpMs, dynamicLerpMs, disableMirrors, overrideMirrorDist, mirrorViewDist, overrideVehPipFov, pipFovMirrorDeg, pipFovGroundDeg, pipFovAirDeg]` | `"OK"` or `"ERR:<msg>"` | Atomically updates `FovState` config |
| `set_state` | `[mode, profileHFovDeg, dynamicOffsetDeg, zoomTempActive, safetyBypass, vehicleKind]` (also accepts 1-arg `[mode]` and 5-arg legacy form) | `"OK"` or `"ERR:<msg>"` | Updates active view mode, profile FOV, dynamic offset, `ZoomTemp`, safety bypass, and vehicle kind (`0` none, `1` ground/ship, `2` air) |
| `set_mirrors` | `[csvLowerNames]` | `"OK"` or `"ERR:<msg>"` | Double-buffered lock-free update of vehicle mirror `renderTarget` names |
| `get_debug` | none | `"engH,engV,curH,curV,mode,bypass,zoomTemp,updHook,pipHook"` | Diagnostic readout for Eden testing |

### Thread-Safe State (`fov_state.hpp`)
- All fields shared between `RVExtensionArgs` (SQF thread) and `camera_hook.cpp` (engine main/render thread) must be `std::atomic` (or double-buffered lock-free).
- Include a master kill switch `std::atomic<bool> enabled{false}` and `std::atomic<bool> hookActive{false}`.

### Hook & Smooth Lerp Logic (`camera_hook.cpp`)
- On `DLL_PROCESS_ATTACH`, spawn a lightweight init thread (with `ping` fallback) that scans `Arma3_x64.exe`'s `.text` section using the verified `Camera::SetPerspective` (`0x140FD3FD0`) and `GScene` (`0x141A7A2E3`) AOB patterns plus optional `World::UpdateCamera` (`0x1413FA450`) and `World::CanRenderPiP` (`0x1413CC410`) patterns in `signatures.hpp`, installs the MinHook detours, and sets `hookActive = true` (`updateCameraHookActive` / `canRenderPiPHookActive` track the optional hooks).
- Pass-level isolation via `World::UpdateCamera` (`g_cameraPass`: `0` outside/secondary pass such as `0x14155F2D6`, `1` main gameplay camera, `2` PiP RTT camera) plus `GScene->_camera` defense-in-depth eliminates mid-frame `Camera::_top` corruption and secondary-pass Hold-RMB strobe.
- In `World::CanRenderPiP`, classify each PiP entry's `renderTarget` name against the double-buffered mirror list (`set_mirrors`) and `"mirror"`/`"zrcat"` substrings. When `disableMirrors` is enabled, return `false` to skip mirror rendering with zero GPU cost while leaving targeting pods and MFDs active.
- During `g_cameraPass == 2` (PiP camera pass), never mutate main camera lerp state or baselines. Optionally clamp mirror `cFar`/`cFarSec`/`cFarFog`/`cFarClip` to `mirrorViewDist` and override unzoomed (`cLeft >= 0.25`) vehicle mirror/ground/air screen PiP FOV without affecting zoomed targeting pods or weapon PiP scopes.
- On `DLL_PROCESS_DETACH` (when `lpReserved == nullptr`), cleanly disable all active hooks and uninitialize MinHook.
- **State machine inside the hooked `Camera::SetPerspective` detour (`g_cameraPass == 1`):**
  - `mode == 0 (HIPFIRE)`: Base target is `profileHFovDeg` (clamped `[35°, 150°]`), converted in tangent space (`tanHalfH = tan(deg * 0.5)`). Vertical FOV is computed automatically (`tanHalfV = tanHalfH / aspect`, where `aspect = engLeft / engTop`) unless `unlockHV == true`. Applies `ZoomTemp` ratio only when `disableRmbZoom == false`. Base FOV is damped with `lerpMs` (`0`–`1000 ms`) and `dynamicOffsetDeg` is damped independently with `dynamicLerpMs` (`0`–`1000 ms`), measured via `std::chrono::steady_clock`.
  - `mode == 1 (ADS_3D)` (infantry iron sights and non-magnifying 1x sights where `useModelOptics == 0` and `opticsZoomInit >= 0.65`):
    - Absorbs the active dynamic offset on `Hipfire -> Ads3D` transition for zero pop.
    - `adsMode == 0 (Affected)`: adds signed `adsOffsetDeg` (`-30` to `+30`, default `-10`) to active `profileHFovDeg`. Negative lessens FOV; positive widens FOV.
    - `adsMode == 1 (Independent)`: targets fixed `adsFixedFovDeg` (`50` to `135`) regardless of hipfire FOV.
    - `adsMode == 2 (Vanilla)`: restores engine FOV.
    - Blocks Hold-RMB `ZoomTemp` dips when `disableRmbZoom == true` using the last unzoomed engine baseline (frozen while `cLeft` is actively decreasing during tap debounce; reset on mode transition).
  - `mode == 2 (ADS_2D)` (vehicle/UAV optics and any infantry optic that adjusts/magnifies FOV in ADS: `useModelOptics == 1` OR `opticsZoomInit < 0.65`, including low-magnification, non-PIP 3D, and inverted-PIP scopes): **Snap immediately (`0ms`)** to vanilla engine FOV and never block `ZoomTemp` or variable magnification steps so BDC/mil-dot reticles stay calibrated.
- **Safety bypass:** If `!enabled`, `safetyBypass` is `true`, or engine FOV is outside normal gameplay bounds (`< 0.05` or `> 4.0`), reset lerp state/baselines and pass through original engine values untouched.

### Isolated Signature File (`signatures.hpp`)
Store the AOB byte pattern, mask, and struct field offsets in `ext/include/signatures.hpp` with a clear placeholder (`TODO_FILL_AOB_SIGNATURE`) if not yet populated, plus optional runtime override from an adjacent `dynamic_fov_sigs.ini` so patterns can be tested without recompiling.

## 4. Arma 3 Mod (`mod/`)

### Core Addon (`mod/addons/fov_core/`)
- **Dependencies:** `CBA_Main` (CBA_A3).
- **`XEH_preInit.sqf` (CBA Settings & Keybinds):**
  - **1. General:** `DFOV_enabled`, `DFOV_hFov` (`60`–`135`, default `90`), `DFOV_lerpMs` (`0`–`1000`, default `150`), `DFOV_unlockHV` (default `false`), `DFOV_vFov` (`40`–`120`, default `60`).
  - **2. Camera & Vehicle FOV** (each with a `Match Base FOV` checkbox, default `false`): Third-Person (`60`–`135`, default `90`), Ground Vehicle Cockpit (`60`–`135`, default `95`), Air Vehicle Cockpit (`60`–`135`, default `105`), UAV & Drone (`60`–`135`, default `90`).
  - **3. Vehicle PiP & Mirrors:** `DFOV_disableMirrors` (default `false`), `DFOV_overrideMirrorDist` (default `false`), `DFOV_mirrorViewDist` (`50`–`1500` m, default `250`), `DFOV_overrideVehPipFov` (default `false`), `DFOV_pipFovMirror` (`45`–`135`, default `75`), `DFOV_pipFovGround` (`45`–`135`, default `75`), `DFOV_pipFovAir` (`45`–`135`, default `75`).
  - **4. Aiming & Right-Click Zoom:** `DFOV_adsMode` (List: `0` Adjust From Hipfire, `1` Fixed Aiming FOV, `2` Vanilla Engine FOV; default `0`), `DFOV_adsFovOffset` (`-30` to `30`, default `-10`), `DFOV_adsFixedFov` (`50`–`135`, default `70`), `DFOV_disableRmbZoom` (default `false`).
  - **5. Sprint & Freelook FOV:** `DFOV_sprintKick` (`0`–`15`, default `0`), `DFOV_freelookBoost` (`0`–`15`, default `0`), `DFOV_dynamicLerpMs` (`0`–`1000`, default `250`).
  - All CBA categories, setting titles, list labels, and keybind names omit parentheses; details and defaults live in tooltips.
  - Every setting's `onChange` callback calls `DFOV_fnc_pushConfig` and re-evaluates state immediately.
  - Register `CBA_fnc_addKeybind` entries for: Toggle Mod On/Off, Quick FOV +5°, Quick FOV -5°, each displaying a non-intrusive ~1.5s toast via `DFOV_fnc_showToast` (`CBA_fnc_notify` with `cutText` fallback).
- **`XEH_postInit.sqf` & `fn_init.sqf`:**
  - Call `"dynamic_fov" callExtension ["ping", []]`.
  - If response does not start with `"OK:"` or contains `"SIG_NOT_FOUND"`, set `DFOV_dllReady = false`, log once to RPT via `diag_log`, and exit cleanly.
  - Otherwise set `DFOV_dllReady = true`, push initial CBA settings, attach `OpticsSwitch` and `Respawn` handlers, and start a deduplicated `CBA_fnc_addPerFrameHandler` calling `DFOV_fnc_evaluateState`.
- **`fn_onOptics.sqf` (`OpticsSwitch` handler) & `fn_evaluateState.sqf`:**
  - `fn_onOptics.sqf` records `DFOV_isAds` / `DFOV_opticsTime` (`diag_tickTime`) and triggers immediate evaluation.
  - `fn_evaluateState.sqf` keeps `DFOV_isAds` latched cleanly across the ADS transition animation (self-healing only after `0.5s` if `cameraView` never enters `"GUNNER"`), holds `_inOptics = false` while `cameraView` is still `"EXTERNAL"` so switching from vehicle 3PP to gunner optics never causes a split-second zoom glitch, detects safety auto-bypass (Zeus display `312`, Eden `is3DEN`, Splendid Camera display `314` / `BIS_fnc_camera_cam`, Virtual Arsenal `BIS_fnc_arsenal_cam`, `visibleMap`, `BIS_fnc_cinemaBorder_shown`, or detached non-UAV `cameraOn`), resolves active profile and `vehicleKind` (`fullCrew` seat `personTurret` check keeps FFV seats treated as infantry), caches and syncs mirror `renderTarget` names via `set_mirrors`, classifies vehicle/UAV optics (non-FFV) directly as `ADS_2D` while classifying infantry optics strictly via `useModelOptics == 1 || opticsZoomInit < 0.65` (including bare weapon `modelOptics`/`opticsZoomInit` checks), debounces `inputAction "zoomTemp" > 0` by `0.12s` in hipfire, and quantizes opt-in sprint/speed + freelook offsets to `0.25°` steps. Calls `DFOV_fnc_syncState` only when state changes.

### Lite / BE-Safe Optional (`mod/optionals/fov_lite_config/config.cpp`)
- Pure config PBO with no scripts or DLLs.
- Overrides `ViewPilot` on `CAManBase` (and optionally base vehicle classes) to widen `maxFov` (e.g., `1.25`) and adjust `initFov` (e.g., `0.90`) while leaving `fovTop`/`fovLeft` untouched.

## 5. Build & Packaging (`tools/build_releases.ps1`)
- Compiles `ext/` in `Release x64` via CMake/MSVC.
- Packs `fov_core` and `fov_lite_config` into PBOs (supporting `hemtt` or `AddonBuilder`).
- Outputs two clean release folders:
  - `release/@DynamicFOV_SP/addons/fov_core.pbo` + `release/@DynamicFOV_SP/dynamic_fov_x64.dll`
  - `release/@DynamicFOV_MP/addons/fov_lite_config.pbo` (strictly no `.dll`)

## 6. AI-Assisted Signature Discovery Workflow (Populating `signatures.hpp`)

When locating the `Camera` frustum write in `Arma3_x64.exe` (with BattlEye disabled in Arma 3 Launcher):

1. **Dynamic discovery (Cheat Engine MCP Bridge):**
   - Launch Arma 3 in Eden Editor Preview with BattlEye off.
   - Run `hint str (getObjectFOV player);` in the debug console to read the exact float value.
   - Instruct the agent via Cheat Engine MCP to scan for that float, zoom in/out to refine down to the active `Camera` struct address, attach a write breakpoint ("what writes to this address"), disassemble the writing instruction, and emit a unique AOB pattern + wildcard mask for `signatures.hpp`.
2. **Static verification (Ghidra MCP Server):**
   - Load `Arma3_x64.exe` in Ghidra with Ghidra MCP connected.
   - Have the agent search string xrefs for `getObjectFOV`, `fovTop`, and `fovLeft` to confirm the `Camera` struct's horizontal and vertical frustum field offsets and verify the AOB signature has exactly one match in `.text`.

## 7. Acceptance Criteria
- `ext/` compiles cleanly to `dynamic_fov_x64.dll` (x64 Release) with zero warnings on `/W4`.
- `@DynamicFOV_SP` loads in Eden Editor (no-BE), responds `OK:1.0.0:HOOKED` to `ping`, updates FOV live from CBA Addon Options without stretching the 2D HUD, smoothly lerps on 1x ADS, and snaps cleanly to vanilla FOV on 2D scopes.
- `@DynamicFOV_MP` contains zero `.dll` files and loads cleanly with BattlEye enabled.
- Running `fov_core` without the DLL produces zero script errors.
