#pragma once

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace dfov {

inline constexpr const char* kExtensionVersion = "1.0.0";
inline constexpr float kMinSafeEngineFov = 0.05f;
inline constexpr float kMaxSafeEngineFov = 4.0f;

inline constexpr float kMinBaseHFovDeg = 60.0f;
inline constexpr float kMaxBaseHFovDeg = 135.0f;
inline constexpr float kMinProfileHFovDeg = 50.0f;
inline constexpr float kMaxProfileHFovDeg = 135.0f;
inline constexpr float kMinVFovDeg = 40.0f;
inline constexpr float kMaxVFovDeg = 120.0f;
inline constexpr float kMinAdsOffsetDeg = -30.0f;
inline constexpr float kMaxAdsOffsetDeg = 30.0f;
inline constexpr float kMinAdsFixedFovDeg = 50.0f;
inline constexpr float kMaxAdsFixedFovDeg = 135.0f;
inline constexpr float kMinDynamicOffsetDeg = 0.0f;
inline constexpr float kMaxDynamicOffsetDeg = 70.0f;
inline constexpr float kMinEffectiveHFovDeg = 35.0f;
inline constexpr float kMaxEffectiveHFovDeg = 150.0f;
inline constexpr float kMinLerpMs = 0.0f;
inline constexpr float kMaxLerpMs = 1000.0f;
inline constexpr float kMinDynamicLerpMs = 0.0f;
inline constexpr float kMaxDynamicLerpMs = 1000.0f;
inline constexpr float kMinPipFovDeg = 45.0f;
inline constexpr float kMaxPipFovDeg = 135.0f;
inline constexpr float kMinMirrorViewDist = 50.0f;
inline constexpr float kMaxMirrorViewDist = 1500.0f;
inline constexpr float kMinUnzoomedPipTan = 0.15f;

enum class ViewMode : int {
    Hipfire = 0,
    Ads3D = 1,
    Ads2D = 2,
};

enum class AdsMode : int {
    Affected = 0,
    Independent = 1,
    Vanilla = 2,
};

enum class VehicleKind : int {
    None = 0,
    Ground = 1,
    Air = 2,
};

enum class VehiclePipMode : int {
    AllEnabled = 0,
    DisableMirrors = 1,
    DisableAllVehiclePip = 2,
};

struct FovState {
    static constexpr std::size_t kMirrorBufSize = 512;

    std::atomic<bool> enabled{false};
    std::atomic<bool> hookActive{false};
    std::atomic<bool> updateCameraHookActive{false};
    std::atomic<bool> canRenderPiPHookActive{false};

    // Config (updated via set_config)
    std::atomic<float> baseHFovDeg{90.0f};
    std::atomic<bool> unlockIndependentHV{false};
    std::atomic<float> vFovOverrideDeg{60.0f};
    std::atomic<int> adsMode{static_cast<int>(AdsMode::Affected)};
    std::atomic<float> adsOffsetDeg{-10.0f};
    std::atomic<float> adsFixedFovDeg{70.0f};
    std::atomic<bool> disableRmbZoom{false};
    std::atomic<float> lerpMs{150.0f};
    std::atomic<float> dynamicLerpMs{250.0f};

    // PiP & mirror config (updated via set_config)
    std::atomic<int> vehiclePipMode{static_cast<int>(VehiclePipMode::AllEnabled)};
    std::atomic<bool> overrideMirrorDist{false};
    std::atomic<float> mirrorViewDist{250.0f};
    std::atomic<bool> overrideVehPipFov{false};
    std::atomic<float> pipFovMirrorDeg{75.0f};
    std::atomic<float> pipFovGroundDeg{75.0f};
    std::atomic<float> pipFovAirDeg{75.0f};

    // Dynamic state (updated via set_state)
    std::atomic<int> mode{static_cast<int>(ViewMode::Hipfire)};
    std::atomic<float> profileHFovDeg{90.0f};
    std::atomic<float> dynamicOffsetDeg{0.0f};
    std::atomic<bool> zoomTempActive{false};
    std::atomic<bool> safetyBypass{false};
    std::atomic<int> vehicleKind{static_cast<int>(VehicleKind::None)};

    // Lock-free double-buffered lowercase CSV of vehicle mirror renderTarget names.
    char mirrorListBuf[2][kMirrorBufSize]{};
    std::atomic<std::uint32_t> mirrorListSlot{0};

    // Diagnostics (read via get_debug / get_pip_debug)
    std::atomic<float> lastEngH{0.0f};
    std::atomic<float> lastEngV{0.0f};
    std::atomic<float> lastCurH{0.0f};
    std::atomic<float> lastCurV{0.0f};
    std::atomic<std::uint32_t> pipPassCount{0};
    std::atomic<std::uint32_t> mirrorPassCount{0};
    std::atomic<bool> lastPipIsMirror{false};
    std::atomic<float> lastPipEngH{0.0f};
    std::atomic<float> lastPipOutH{0.0f};
    char lastPipNameBuf[2][128]{};
    std::atomic<std::uint32_t> lastPipNameSlot{0};

    void setLastPipName(std::string_view name) noexcept {
        const std::uint32_t curSlot = lastPipNameSlot.load(std::memory_order_relaxed);
        const std::uint32_t nextSlot = 1u - (curSlot & 1u);
        char* dst = lastPipNameBuf[nextSlot];
        const std::size_t n = std::min<std::size_t>(name.size(), sizeof(lastPipNameBuf[0]) - 1);
        for (std::size_t i = 0; i < n; ++i) {
            dst[i] = name[i];
        }
        dst[n] = '\0';
        lastPipNameSlot.store(nextSlot, std::memory_order_release);
    }

    void copyLastPipName(char* out, std::size_t outCap) const noexcept {
        if (out == nullptr || outCap == 0) {
            return;
        }
        const std::uint32_t slot = lastPipNameSlot.load(std::memory_order_acquire) & 1u;
        const std::string_view sv(lastPipNameBuf[slot]);
        const std::size_t n = std::min(sv.size(), outCap - 1);
        for (std::size_t i = 0; i < n; ++i) {
            out[i] = sv[i];
        }
        out[n] = '\0';
    }

    void copyMirrorList(char* out, std::size_t outCap) const noexcept {
        if (out == nullptr || outCap == 0) {
            return;
        }
        const std::uint32_t slot = mirrorListSlot.load(std::memory_order_acquire) & 1u;
        const std::string_view sv(mirrorListBuf[slot]);
        const std::size_t n = std::min(sv.size(), outCap - 1);
        for (std::size_t i = 0; i < n; ++i) {
            out[i] = sv[i];
        }
        out[n] = '\0';
    }

    void setMirrorList(std::string_view csv) noexcept {
        const std::uint32_t curSlot = mirrorListSlot.load(std::memory_order_relaxed);
        const std::uint32_t nextSlot = 1u - (curSlot & 1u);
        char* dst = mirrorListBuf[nextSlot];
        const std::size_t n = std::min(csv.size(), kMirrorBufSize - 1);
        for (std::size_t i = 0; i < n; ++i) {
            dst[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(csv[i])));
        }
        dst[n] = '\0';
        mirrorListSlot.store(nextSlot, std::memory_order_release);
    }

    [[nodiscard]] bool isMirrorTargetName(std::string_view lowerName) const noexcept {
        if (lowerName.empty()) {
            return false;
        }
        if (lowerName.find("mirror") != std::string_view::npos ||
            lowerName.find("zrcat") != std::string_view::npos) {
            return true;
        }
        const std::uint32_t slot = mirrorListSlot.load(std::memory_order_acquire) & 1u;
        const std::string_view csv(mirrorListBuf[slot]);
        std::size_t pos = 0;
        while (pos < csv.size()) {
            const std::size_t comma = csv.find(',', pos);
            const std::size_t end = (comma == std::string_view::npos) ? csv.size() : comma;
            std::string_view token = csv.substr(pos, end - pos);
            while (!token.empty() && token.front() == ' ') {
                token.remove_prefix(1);
            }
            while (!token.empty() && token.back() == ' ') {
                token.remove_suffix(1);
            }
            if (!token.empty() && token == lowerName) {
                return true;
            }
            if (comma == std::string_view::npos) {
                break;
            }
            pos = comma + 1;
        }
        return false;
    }
};

inline FovState& getFovState() noexcept {
    static FovState instance;
    return instance;
}

}  // namespace dfov
