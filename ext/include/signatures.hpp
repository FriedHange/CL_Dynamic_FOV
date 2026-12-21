#pragma once

#include <Windows.h>

#include <cstddef>
#include <string>

namespace dfov::sigs {

inline constexpr const char* kSignaturePlaceholder = "TODO_FILL_AOB_SIGNATURE";

// Verified via Cheat Engine + Ghidra in Arma3_x64.exe (.text).
// Camera::SetPerspective — Ghidra VA 0x140FD3FD0, RVA 0x00FD3FD0 (1 match in .text).
inline constexpr const char* kDefaultCameraFrustumPattern =
    "F3 0F 10 25 ?? ?? ?? ?? 0F 28 E9 0F 2F DC F3 0F 10 44 24 28 76 0D "
    "F3 0F 59 C4 F3 0F 5E C3 0F 28 DC";
inline constexpr const char* kDefaultCameraFrustumMask = "";
inline constexpr std::ptrdiff_t kDefaultHookOffset = 0;
inline constexpr std::ptrdiff_t kDefaultOffsetFovH = 0x1C4;  // Camera::_left  = tan(hFOV / 2)
inline constexpr std::ptrdiff_t kDefaultOffsetFovV = 0x1C8;  // Camera::_top   = tan(vFOV / 2)

// GScene global load — Ghidra VA 0x141A7A2E3 (mov rax, [rip + disp32] -> GScene*).
// Used to filter out PiP, UAV, thermal, and UI cameras (camera == GScene->_camera).
inline constexpr const char* kDefaultSceneGlobalPattern =
    "48 8B 05 ?? ?? ?? ?? 48 8B 88 98 01 00 00 48 8B 83 ?? ?? ?? ?? 48 85 C0 "
    "0F 84 ?? ?? ?? ?? 66 0F 6E 40 18";
inline constexpr std::ptrdiff_t kDefaultSceneGlobalRipDispOffset = 3;
inline constexpr std::ptrdiff_t kDefaultSceneGlobalInstrLen = 7;
inline constexpr std::ptrdiff_t kDefaultSceneCameraOffset = 0x198;

// Verified via Ghidra + PE scan in Arma3_x64.exe (.text).
// World::UpdateCamera — Ghidra VA 0x1413FA450 (1 match in .text).
inline constexpr const char* kDefaultUpdateCameraPattern =
    "48 8B C4 48 89 58 18 F3 0F 11 58 20 55 56 57 41 54 41 55 41 56 41 57 "
    "48 8D A8 E8 FE FF FF 48 81 EC E0 01 00 00";

// World::CanRenderPiP — Ghidra VA 0x1413CC410 (1 match in .text).
inline constexpr const char* kDefaultCanRenderPiPPattern =
    "48 8B C4 48 89 58 08 48 89 70 10 48 89 78 20 55 41 54 41 55 41 56 41 57 "
    "48 8D 68 88 48 81 EC 50 01 00 00 49 8B 50 08";

struct CameraSignatureConfig {
    std::string pattern{kDefaultCameraFrustumPattern};
    std::string mask{kDefaultCameraFrustumMask};
    std::ptrdiff_t hookOffset{kDefaultHookOffset};
    std::ptrdiff_t offsetFovH{kDefaultOffsetFovH};
    std::ptrdiff_t offsetFovV{kDefaultOffsetFovV};
    std::string scenePattern{kDefaultSceneGlobalPattern};
    std::ptrdiff_t sceneCameraOffset{kDefaultSceneCameraOffset};
    std::string updateCameraPattern{kDefaultUpdateCameraPattern};
    std::string canRenderPiPPattern{kDefaultCanRenderPiPPattern};

    [[nodiscard]] bool isPlaceholder() const noexcept {
        return pattern.empty() || pattern == kSignaturePlaceholder;
    }
};

// Reads optional adjacent dynamic_fov_sigs.ini ([CameraFrustum] section) to
// override compile-time defaults without recompiling the DLL.
[[nodiscard]] CameraSignatureConfig loadSignatureConfig(HMODULE selfModule);

}  // namespace dfov::sigs
