#include "camera_hook.hpp"

#include "fov_state.hpp"
#include "pattern_scanner.hpp"
#include "signatures.hpp"

#include <MinHook.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <string_view>
#include <thread>

namespace dfov {
namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;

// Verified Arma3_x64.exe Camera::SetPerspective (Ghidra VA 0x140FD3FD0, RVA 0x00FD3FD0).
// cLeft = tan(hFOV / 2) -> [rcx + 0x1C4], cTop = tan(vFOV / 2) -> [rcx + 0x1C8].
using CameraSetPerspectiveFn = void(__fastcall*)(void* camera,
                                                 float cNear,
                                                 float cFar,
                                                 float cLeft,
                                                 float cTop,
                                                 float cFarSec,
                                                 float cFarFog,
                                                 float cFarClip,
                                                 float offsetX,
                                                 float offsetY);

// Verified Arma3_x64.exe World::UpdateCamera (Ghidra VA 0x1413FA450).
using WorldUpdateCameraFn = float(__fastcall*)(void* world,
                                               void* engine,
                                               float deltaT,
                                               float nearClip,
                                               bool isPiP);

// Verified Arma3_x64.exe World::CanRenderPiP (Ghidra VA 0x1413CC410).
using WorldCanRenderPiPFn = bool(__fastcall*)(void* world, void* mainCam, void* pipEntry);

std::atomic<HMODULE> g_selfModule{nullptr};
std::atomic<bool> g_initAttempted{false};
std::atomic<bool> g_mhInitialized{false};
std::atomic<bool> g_shutdownRequested{false};
std::atomic<std::uintptr_t> g_sceneGlobalPtr{0};
std::atomic<std::ptrdiff_t> g_sceneCameraOffset{sigs::kDefaultSceneCameraOffset};
std::mutex g_lifecycleMutex;
std::thread g_initThread;

CameraSetPerspectiveFn g_originalCameraSetPerspective = nullptr;
WorldUpdateCameraFn g_originalWorldUpdateCamera = nullptr;
WorldCanRenderPiPFn g_originalWorldCanRenderPiP = nullptr;
void* g_hookTarget = nullptr;
void* g_updateCameraHookTarget = nullptr;
void* g_canRenderPiPHookTarget = nullptr;

// Thread-local camera pass tracking: 0 = outside/other, 1 = main, 2 = pip.
thread_local int g_cameraPass = 0;
thread_local bool g_lastPiPIsMirror = false;
thread_local void* g_savedPipDistWorld = nullptr;
thread_local float g_savedPipDistValue = 0.0f;

// Accessed only on the engine's main/render thread inside the detour.
bool g_hasLerpState = false;
float g_curH = 0.0f;
float g_curV = 0.0f;
float g_curDynOffsetDeg = 0.0f;
float g_lastOutH = 0.0f;
float g_lastOutV = 0.0f;
float g_hipBaseEngH = 0.0f;
float g_prevEngH = 0.0f;
float g_adsBaseEngH = 0.0f;
float g_adsBaseEngV = 0.0f;
ViewMode g_lastMode = ViewMode::Hipfire;
std::chrono::steady_clock::time_point g_lastTick{};

float degToFrustumTan(float deg) noexcept {
    const float clampedDeg = std::clamp(deg, 1.0f, 175.0f);
    return std::tan(clampedDeg * 0.5f * kDegToRad);
}

float frustumTanToDeg(float tanHalf) noexcept {
    return 2.0f * std::atan(std::max(tanHalf, 1e-4f)) / kDegToRad;
}

float dampValue(float current, float target, float dtMs, float lerpMs) noexcept {
    if (lerpMs <= 0.0f || dtMs <= 0.0f) {
        return target;
    }
    const float alpha = 1.0f - std::exp((-dtMs * 3.0f) / lerpMs);
    return current + (target - current) * std::clamp(alpha, 0.0f, 1.0f);
}

constexpr std::size_t kWorldPipViewDistOffset = 0x175C;

bool tryReadPipTargetName(const void* pipEntry,
                          char* outBuf,
                          std::size_t outCap,
                          std::size_t& outLen) noexcept {
    outLen = 0;
    if (pipEntry == nullptr || outBuf == nullptr || outCap == 0) {
        return false;
    }
    __try {
        const auto entryAddr = reinterpret_cast<std::uintptr_t>(pipEntry);
        const auto* inst = *reinterpret_cast<const std::uint8_t* const*>(entryAddr + 0x08);
        if (inst == nullptr) {
            return false;
        }
        const auto* rt = *reinterpret_cast<const std::uint8_t* const*>(inst + 0x48);
        if (rt == nullptr) {
            return false;
        }
        const auto* rstr = *reinterpret_cast<const std::uint8_t* const*>(rt + 0x08);
        if (rstr == nullptr) {
            return false;
        }
        // RStringData stores null-terminated chars at +0x10; +0x08 is not read by
        // EngineDD11::FindRenderTarget (0x141A1EE51) or RStringBank::FindOrAdd (0x140148C8D).
        const char* chars = reinterpret_cast<const char*>(rstr + 0x10);
        const std::size_t limit = outCap - 1;
        std::size_t len = 0;
        for (; len < limit; ++len) {
            const char ch = chars[len];
            if (ch == '\0') {
                break;
            }
            outBuf[len] = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        }
        outBuf[len] = '\0';
        outLen = len;
        return len > 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        outLen = 0;
        return false;
    }
}

bool trySwapWorldPipViewDist(void* world, float newDist, float& outOrig) noexcept {
    if (world == nullptr) {
        return false;
    }
    __try {
        auto* distPtr = reinterpret_cast<float*>(
            reinterpret_cast<std::uint8_t*>(world) + kWorldPipViewDistOffset);
        const float orig = *distPtr;
        if (!std::isfinite(orig) || orig <= newDist) {
            return false;
        }
        outOrig = orig;
        *distPtr = newDist;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool tryWriteWorldPipViewDist(void* world, float value) noexcept {
    if (world == nullptr) {
        return false;
    }
    __try {
        auto* distPtr = reinterpret_cast<float*>(
            reinterpret_cast<std::uint8_t*>(world) + kWorldPipViewDistOffset);
        *distPtr = value;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void restoreSavedWorldPipViewDist() noexcept {
    if (g_savedPipDistWorld != nullptr) {
        (void)tryWriteWorldPipViewDist(g_savedPipDistWorld, g_savedPipDistValue);
        g_savedPipDistWorld = nullptr;
        g_savedPipDistValue = 0.0f;
    }
}

float __fastcall detourWorldUpdateCamera(void* world,
                                         void* engine,
                                         float deltaT,
                                         float nearClip,
                                         bool isPiP) {
    if (g_originalWorldUpdateCamera == nullptr) {
        return 0.0f;
    }
    if (isPiP) {
        // Scene::SetVisibility (0x1415717D0) already consumed World::pipViewDistance
        // before calling World::UpdateCamera(..., isPiP = true); restore immediately.
        restoreSavedWorldPipViewDist();
    }
    const int prevPass = g_cameraPass;
    g_cameraPass = isPiP ? 2 : 1;
    const float result = g_originalWorldUpdateCamera(world, engine, deltaT, nearClip, isPiP);
    g_cameraPass = prevPass;
    return result;
}

bool __fastcall detourWorldCanRenderPiP(void* world, void* mainCam, void* pipEntry) {
    if (g_originalWorldCanRenderPiP == nullptr) {
        return false;
    }

    restoreSavedWorldPipViewDist();

    auto& state = getFovState();
    char nameBuf[128]{};
    std::size_t nameLen = 0;
    const bool hasName = tryReadPipTargetName(pipEntry, nameBuf, sizeof(nameBuf), nameLen);
    if (hasName) {
        state.setLastPipName(std::string_view(nameBuf, nameLen));
    }
    const bool isMirror =
        hasName && state.isMirrorTargetName(std::string_view(nameBuf, nameLen));

    const bool enabled = state.enabled.load(std::memory_order_acquire);
    const bool bypass = state.safetyBypass.load(std::memory_order_acquire);
    const auto pipMode =
        static_cast<VehiclePipMode>(state.vehiclePipMode.load(std::memory_order_relaxed));
    const auto vehKind =
        static_cast<VehicleKind>(state.vehicleKind.load(std::memory_order_relaxed));

    if (enabled && !bypass) {
        if (pipMode == VehiclePipMode::DisableAllVehiclePip && vehKind != VehicleKind::None) {
            state.lastPipIsMirror.store(isMirror, std::memory_order_relaxed);
            if (isMirror) {
                state.mirrorPassCount.fetch_add(1u, std::memory_order_relaxed);
            }
            g_lastPiPIsMirror = false;
            return false;
        }
        if (pipMode == VehiclePipMode::DisableMirrors && isMirror) {
            state.mirrorPassCount.fetch_add(1u, std::memory_order_relaxed);
            state.lastPipIsMirror.store(true, std::memory_order_relaxed);
            g_lastPiPIsMirror = false;
            return false;
        }
    }

    const bool allowed = g_originalWorldCanRenderPiP(world, mainCam, pipEntry);
    if (allowed) {
        g_lastPiPIsMirror = isMirror;
        state.lastPipIsMirror.store(isMirror, std::memory_order_relaxed);
        if (isMirror) {
            state.mirrorPassCount.fetch_add(1u, std::memory_order_relaxed);
            if (world != nullptr && enabled && !bypass &&
                state.overrideMirrorDist.load(std::memory_order_relaxed)) {
                const float mirrorDist = state.mirrorViewDist.load(std::memory_order_relaxed);
                float origDist = 0.0f;
                if (trySwapWorldPipViewDist(world, mirrorDist, origDist)) {
                    g_savedPipDistWorld = world;
                    g_savedPipDistValue = origDist;
                }
            }
        }
    }
    return allowed;
}

void __fastcall detourCameraSetPerspective(void* camera,
                                           float cNear,
                                           float cFar,
                                           float cLeft,
                                           float cTop,
                                           float cFarSec,
                                           float cFarFog,
                                           float cFarClip,
                                           float offsetX,
                                           float offsetY) {
    if (g_originalCameraSetPerspective == nullptr) {
        return;
    }

    auto& state = getFovState();

    // Pass-level filtering isolates main gameplay camera from Caller 3 (0x14155F2D6),
    // UI/map/menu passes, and PiP RTT cameras.
    if (state.updateCameraHookActive.load(std::memory_order_acquire)) {
        if (g_cameraPass == 0) {
            g_originalCameraSetPerspective(
                camera, cNear, cFar, cLeft, cTop, cFarSec, cFarFog, cFarClip, offsetX, offsetY);
            return;
        }
        if (g_cameraPass == 2) {
            state.pipPassCount.fetch_add(1u, std::memory_order_relaxed);
            state.lastPipEngH.store(cLeft, std::memory_order_relaxed);

            const bool validPip = std::isfinite(cLeft) && std::isfinite(cTop) &&
                                  cLeft >= kMinSafeEngineFov && cLeft <= kMaxSafeEngineFov &&
                                  cTop >= kMinSafeEngineFov && cTop <= kMaxSafeEngineFov;
            if (validPip && state.enabled.load(std::memory_order_acquire) &&
                !state.safetyBypass.load(std::memory_order_acquire)) {
                float outFar = cFar;
                float outFarSec = cFarSec;
                float outFarFog = cFarFog;
                float outFarClip = cFarClip;
                float outLeft = cLeft;
                float outTop = cTop;

                if (g_lastPiPIsMirror && state.overrideMirrorDist.load(std::memory_order_relaxed)) {
                    const float maxDist =
                        std::max(cNear + 1.0f, state.mirrorViewDist.load(std::memory_order_relaxed));
                    outFar = std::min(outFar, maxDist);
                    outFarSec = std::min(outFarSec, maxDist);
                    outFarFog = std::min(outFarFog, maxDist);
                    outFarClip = std::min(outFarClip, maxDist);
                }

                if (state.overrideVehPipFov.load(std::memory_order_relaxed)) {
                    const auto vehKind =
                        static_cast<VehicleKind>(state.vehicleKind.load(std::memory_order_relaxed));
                    if (vehKind != VehicleKind::None) {
                        if (g_lastPiPIsMirror) {
                            const float aspect = cLeft / cTop;
                            outLeft = degToFrustumTan(
                                state.pipFovMirrorDeg.load(std::memory_order_relaxed));
                            outTop = outLeft / aspect;
                        } else if (cLeft >= kMinUnzoomedPipTan) {
                            const float pipFovDeg = (vehKind == VehicleKind::Air)
                                                        ? state.pipFovAirDeg.load(std::memory_order_relaxed)
                                                        : state.pipFovGroundDeg.load(std::memory_order_relaxed);
                            const float aspect = cLeft / cTop;
                            outLeft = degToFrustumTan(pipFovDeg);
                            outTop = outLeft / aspect;
                        }
                    }
                }

                state.lastPipOutH.store(outLeft, std::memory_order_relaxed);
                g_originalCameraSetPerspective(
                    camera, cNear, outFar, outLeft, outTop, outFarSec, outFarFog, outFarClip, offsetX, offsetY);
                return;
            }
            state.lastPipOutH.store(cLeft, std::memory_order_relaxed);
            g_originalCameraSetPerspective(
                camera, cNear, cFar, cLeft, cTop, cFarSec, cFarFog, cFarClip, offsetX, offsetY);
            return;
        }
    }

    // Defense-in-depth (and fallback when UpdateCamera hook is unavailable): GScene->_camera check.
    const std::uintptr_t sceneGlobalAddr = g_sceneGlobalPtr.load(std::memory_order_acquire);
    if (sceneGlobalAddr != 0) {
        void* const scene = *reinterpret_cast<void* const*>(sceneGlobalAddr);
        if (scene != nullptr) {
            const std::ptrdiff_t camOffset = g_sceneCameraOffset.load(std::memory_order_relaxed);
            void* const mainCamera = *reinterpret_cast<void* const*>(
                reinterpret_cast<std::uintptr_t>(scene) + static_cast<std::size_t>(camOffset));
            if (mainCamera != nullptr && camera != mainCamera) {
                g_originalCameraSetPerspective(
                    camera, cNear, cFar, cLeft, cTop, cFarSec, cFarFog, cFarClip, offsetX, offsetY);
                return;
            }
        }
    }

    state.lastEngH.store(cLeft, std::memory_order_relaxed);
    state.lastEngV.store(cTop, std::memory_order_relaxed);

    const bool invalidInput = !std::isfinite(cLeft) || !std::isfinite(cTop) ||
                              cLeft < kMinSafeEngineFov || cLeft > kMaxSafeEngineFov ||
                              cTop < kMinSafeEngineFov || cTop > kMaxSafeEngineFov;

    const bool bypass = !state.enabled.load(std::memory_order_acquire) ||
                        state.safetyBypass.load(std::memory_order_acquire) || invalidInput;

    if (bypass) {
        g_hasLerpState = false;
        g_curH = cLeft;
        g_curV = cTop;
        g_curDynOffsetDeg = 0.0f;
        g_lastOutH = cLeft;
        g_lastOutV = cTop;
        g_hipBaseEngH = 0.0f;
        g_prevEngH = 0.0f;
        g_adsBaseEngH = 0.0f;
        g_adsBaseEngV = 0.0f;
        g_lastMode = ViewMode::Hipfire;
        state.lastCurH.store(cLeft, std::memory_order_relaxed);
        state.lastCurV.store(cTop, std::memory_order_relaxed);
        g_originalCameraSetPerspective(
            camera, cNear, cFar, cLeft, cTop, cFarSec, cFarFog, cFarClip, offsetX, offsetY);
        return;
    }

    const auto now = std::chrono::steady_clock::now();
    float dtMs = 0.0f;
    if (!g_hasLerpState) {
        g_curH = cLeft;
        g_curV = cTop;
        g_curDynOffsetDeg = 0.0f;
        g_lastOutH = cLeft;
        g_lastOutV = cTop;
        g_hasLerpState = true;
    } else {
        const auto elapsed =
            std::chrono::duration_cast<std::chrono::duration<float, std::milli>>(now - g_lastTick);
        dtMs = std::clamp(elapsed.count(), 0.0f, 100.0f);
    }
    g_lastTick = now;

    const float aspect = cLeft / cTop;
    const float profileHFovDeg = state.profileHFovDeg.load(std::memory_order_relaxed);
    const float dynamicOffsetDeg = state.dynamicOffsetDeg.load(std::memory_order_relaxed);
    const bool unlockHV = state.unlockIndependentHV.load(std::memory_order_relaxed);
    const float vFovOverrideDeg = state.vFovOverrideDeg.load(std::memory_order_relaxed);
    const auto adsMode = static_cast<AdsMode>(state.adsMode.load(std::memory_order_relaxed));
    const float adsOffsetDeg = state.adsOffsetDeg.load(std::memory_order_relaxed);
    const float adsFixedFovDeg = state.adsFixedFovDeg.load(std::memory_order_relaxed);
    const bool disableRmbZoom = state.disableRmbZoom.load(std::memory_order_relaxed);
    const float lerpMs = state.lerpMs.load(std::memory_order_relaxed);
    const float dynamicLerpMs = state.dynamicLerpMs.load(std::memory_order_relaxed);
    const auto mode = static_cast<ViewMode>(state.mode.load(std::memory_order_relaxed));
    const bool zoomTempActive = state.zoomTempActive.load(std::memory_order_relaxed);

    // Reset mode-specific unzoomed baselines on mode transition to avoid stale zoom ratios.
    if (mode != g_lastMode) {
        if (g_lastMode == ViewMode::Hipfire && mode == ViewMode::Ads3D && g_hasLerpState) {
            // Absorb active dynamic FOV offset cleanly so ADS starts with zero pop.
            g_curH = g_lastOutH;
            g_curV = g_lastOutV;
            g_curDynOffsetDeg = 0.0f;
        }
        if (mode == ViewMode::Hipfire) {
            g_hipBaseEngH = 0.0f;
            g_prevEngH = 0.0f;
        } else if (mode == ViewMode::Ads3D) {
            g_adsBaseEngH = 0.0f;
            g_adsBaseEngV = 0.0f;
        }
        g_lastMode = mode;
    }

    // Track unzoomed engine baselines so Hold-RMB focus zoom (ZoomTemp) can be selectively ignored.
    if (!zoomTempActive) {
        if (mode == ViewMode::Hipfire) {
            if (g_hipBaseEngH <= 1e-4f || cLeft > g_hipBaseEngH) {
                g_hipBaseEngH = cLeft;
            } else if (g_prevEngH <= 1e-4f || std::fabs(cLeft - g_prevEngH) <= 1e-4f) {
                // Engine FOV is steady (e.g. entered a vehicle with a narrower default FOV).
                g_hipBaseEngH += (cLeft - g_hipBaseEngH) * 0.25f;
            }
            // If cLeft < g_prevEngH - 1e-4f, engine is actively zooming in during tap debounce; freeze baseline.
        } else if (mode == ViewMode::Ads3D) {
            g_adsBaseEngH = cLeft;
            g_adsBaseEngV = cTop;
        }
    }
    g_prevEngH = cLeft;

    float outLeft = cLeft;
    float outTop = cTop;

    switch (mode) {
        case ViewMode::Hipfire: {
            const float baseHFovDeg =
                std::clamp(profileHFovDeg, kMinEffectiveHFovDeg, kMaxEffectiveHFovDeg);
            float baseTargetH = degToFrustumTan(baseHFovDeg);
            float baseTargetV =
                unlockHV ? degToFrustumTan(vFovOverrideDeg) : (baseTargetH / aspect);

            if (!disableRmbZoom && zoomTempActive && g_hipBaseEngH > 1e-4f) {
                const float zoomRatio = std::clamp(cLeft / g_hipBaseEngH, 0.25f, 1.0f);
                baseTargetH *= zoomRatio;
                baseTargetV *= zoomRatio;
            }

            g_curH = dampValue(g_curH, baseTargetH, dtMs, lerpMs);
            g_curV = dampValue(g_curV, baseTargetV, dtMs, lerpMs);
            g_curDynOffsetDeg = dampValue(g_curDynOffsetDeg, dynamicOffsetDeg, dtMs, dynamicLerpMs);

            if (std::fabs(g_curDynOffsetDeg) > 1e-3f) {
                const float combinedDeg = std::clamp(
                    frustumTanToDeg(g_curH) + g_curDynOffsetDeg,
                    kMinEffectiveHFovDeg,
                    kMaxEffectiveHFovDeg);
                outLeft = degToFrustumTan(combinedDeg);
                outTop = unlockHV ? g_curV : (outLeft / aspect);
            } else {
                outLeft = g_curH;
                outTop = g_curV;
            }
            break;
        }
        case ViewMode::Ads3D: {
            g_curDynOffsetDeg = 0.0f;
            const float hipBaseTanH = degToFrustumTan(
                std::clamp(profileHFovDeg, kMinEffectiveHFovDeg, kMaxEffectiveHFovDeg));
            const bool blockZoomTemp = disableRmbZoom;

            float targetH = cLeft;
            float targetV = cTop;

            switch (adsMode) {
                case AdsMode::Affected: {
                    const float adsHFovDeg = std::clamp(
                        profileHFovDeg + adsOffsetDeg, kMinEffectiveHFovDeg, kMaxEffectiveHFovDeg);
                    targetH = degToFrustumTan(adsHFovDeg);
                    targetV = unlockHV ? (degToFrustumTan(vFovOverrideDeg) * (targetH / hipBaseTanH))
                                       : (targetH / aspect);
                    if (!blockZoomTemp && zoomTempActive && g_adsBaseEngH > 1e-4f) {
                        const float zoomRatio = std::clamp(cLeft / g_adsBaseEngH, 0.25f, 1.0f);
                        targetH *= zoomRatio;
                        targetV *= zoomRatio;
                    }
                    break;
                }
                case AdsMode::Independent: {
                    const float adsHFovDeg =
                        std::clamp(adsFixedFovDeg, kMinEffectiveHFovDeg, kMaxAdsFixedFovDeg);
                    targetH = degToFrustumTan(adsHFovDeg);
                    targetV = unlockHV ? (degToFrustumTan(vFovOverrideDeg) * (targetH / hipBaseTanH))
                                       : (targetH / aspect);
                    if (!blockZoomTemp && zoomTempActive && g_adsBaseEngH > 1e-4f) {
                        const float zoomRatio = std::clamp(cLeft / g_adsBaseEngH, 0.25f, 1.0f);
                        targetH *= zoomRatio;
                        targetV *= zoomRatio;
                    }
                    break;
                }
                case AdsMode::Vanilla:
                default: {
                    if (blockZoomTemp && zoomTempActive && g_adsBaseEngH > 1e-4f &&
                        g_adsBaseEngV > 1e-4f) {
                        targetH = g_adsBaseEngH;
                        targetV = g_adsBaseEngV;
                    } else {
                        targetH = cLeft;
                        targetV = cTop;
                    }
                    break;
                }
            }

            g_curH = dampValue(g_curH, targetH, dtMs, lerpMs);
            g_curV = dampValue(g_curV, targetV, dtMs, lerpMs);
            outLeft = g_curH;
            outTop = g_curV;
            break;
        }
        case ViewMode::Ads2D:
        default: {
            // Never block ZoomTemp or variable magnification in 2D scopes; snap 0ms to vanilla.
            g_curDynOffsetDeg = 0.0f;
            g_curH = cLeft;
            g_curV = cTop;
            outLeft = cLeft;
            outTop = cTop;
            break;
        }
    }

    g_lastOutH = outLeft;
    g_lastOutV = outTop;
    state.lastCurH.store(outLeft, std::memory_order_relaxed);
    state.lastCurV.store(outTop, std::memory_order_relaxed);
    g_originalCameraSetPerspective(
        camera, cNear, cFar, outLeft, outTop, cFarSec, cFarFog, cFarClip, offsetX, offsetY);
}

}  // namespace

void setSelfModule(HMODULE module) noexcept {
    g_selfModule.store(module, std::memory_order_release);
}

HMODULE getSelfModule() noexcept {
    return g_selfModule.load(std::memory_order_acquire);
}

bool ensureHookInitialized(HMODULE selfModule) noexcept {
    if (selfModule != nullptr) {
        setSelfModule(selfModule);
    } else {
        selfModule = getSelfModule();
    }

    if (g_shutdownRequested.load(std::memory_order_acquire)) {
        return false;
    }

    if (g_initAttempted.load(std::memory_order_acquire)) {
        return isHookActive();
    }

    std::lock_guard<std::mutex> lock(g_lifecycleMutex);
    if (g_shutdownRequested.load(std::memory_order_acquire)) {
        return false;
    }
    if (g_initAttempted.load(std::memory_order_relaxed)) {
        return isHookActive();
    }
    g_initAttempted.store(true, std::memory_order_release);

    auto& state = getFovState();
    state.hookActive.store(false, std::memory_order_release);

    sigs::CameraSignatureConfig sigConfig{};
    std::optional<ParsedPattern> parsed;
    try {
        sigConfig = sigs::loadSignatureConfig(selfModule);
        if (sigConfig.isPlaceholder()) {
            return false;
        }
        parsed = parsePattern(sigConfig.pattern, sigConfig.mask);
    } catch (...) {
        return false;
    }

    if (!parsed.has_value()) {
        return false;
    }

    HMODULE gameModule = GetModuleHandleA(nullptr);
    if (gameModule == nullptr) {
        return false;
    }

    const ScanResult scan = scanModuleTextSection(gameModule, *parsed);
    if (scan.matchCount != 1 || scan.address == 0) {
        return false;
    }

    // Resolve GScene global pointer for main-camera filtering (optional; non-fatal if absent).
    g_sceneGlobalPtr.store(0, std::memory_order_release);
    g_sceneCameraOffset.store(sigConfig.sceneCameraOffset, std::memory_order_relaxed);
    try {
        if (!sigConfig.scenePattern.empty() &&
            sigConfig.scenePattern != sigs::kSignaturePlaceholder) {
            const auto sceneParsed = parsePattern(sigConfig.scenePattern);
            if (sceneParsed.has_value()) {
                const ScanResult sceneScan = scanModuleTextSection(gameModule, *sceneParsed);
                if (sceneScan.matchCount == 1 && sceneScan.address != 0) {
                    const std::int32_t disp = *reinterpret_cast<const std::int32_t*>(
                        sceneScan.address +
                        static_cast<std::size_t>(sigs::kDefaultSceneGlobalRipDispOffset));
                    const std::uintptr_t sceneGlobalAddr = static_cast<std::uintptr_t>(
                        static_cast<std::ptrdiff_t>(sceneScan.address) +
                        sigs::kDefaultSceneGlobalInstrLen + static_cast<std::ptrdiff_t>(disp));
                    g_sceneGlobalPtr.store(sceneGlobalAddr, std::memory_order_release);
                }
            }
        }
    } catch (...) {
        g_sceneGlobalPtr.store(0, std::memory_order_release);
    }

    const auto targetAddr = static_cast<std::uintptr_t>(
        static_cast<std::ptrdiff_t>(scan.address) + sigConfig.hookOffset);
    void* targetPtr = reinterpret_cast<void*>(targetAddr);

    if (MH_Initialize() != MH_OK) {
        g_sceneGlobalPtr.store(0, std::memory_order_release);
        return false;
    }
    g_mhInitialized.store(true, std::memory_order_release);

    void* originalPtr = nullptr;
    if (MH_CreateHook(targetPtr,
                      reinterpret_cast<void*>(&detourCameraSetPerspective),
                      &originalPtr) != MH_OK) {
        MH_Uninitialize();
        g_mhInitialized.store(false, std::memory_order_release);
        g_sceneGlobalPtr.store(0, std::memory_order_release);
        return false;
    }

    g_originalCameraSetPerspective = reinterpret_cast<CameraSetPerspectiveFn>(originalPtr);
    g_hookTarget = targetPtr;

    if (MH_EnableHook(targetPtr) != MH_OK) {
        MH_RemoveHook(targetPtr);
        g_hookTarget = nullptr;
        g_originalCameraSetPerspective = nullptr;
        MH_Uninitialize();
        g_mhInitialized.store(false, std::memory_order_release);
        g_sceneGlobalPtr.store(0, std::memory_order_release);
        return false;
    }

    state.hookActive.store(true, std::memory_order_release);

    // Optional World::UpdateCamera hook for pass-level main vs PiP vs secondary-pass isolation.
    state.updateCameraHookActive.store(false, std::memory_order_release);
    try {
        if (!sigConfig.updateCameraPattern.empty() &&
            sigConfig.updateCameraPattern != sigs::kSignaturePlaceholder) {
            const auto updParsed = parsePattern(sigConfig.updateCameraPattern);
            if (updParsed.has_value()) {
                const ScanResult updScan = scanModuleTextSection(gameModule, *updParsed);
                if (updScan.matchCount == 1 && updScan.address != 0) {
                    void* updTarget = reinterpret_cast<void*>(updScan.address);
                    void* updOriginal = nullptr;
                    if (MH_CreateHook(updTarget,
                                      reinterpret_cast<void*>(&detourWorldUpdateCamera),
                                      &updOriginal) == MH_OK) {
                        g_originalWorldUpdateCamera =
                            reinterpret_cast<WorldUpdateCameraFn>(updOriginal);
                        g_updateCameraHookTarget = updTarget;
                        if (MH_EnableHook(updTarget) == MH_OK) {
                            state.updateCameraHookActive.store(true, std::memory_order_release);
                        } else {
                            MH_RemoveHook(updTarget);
                            g_updateCameraHookTarget = nullptr;
                            g_originalWorldUpdateCamera = nullptr;
                        }
                    }
                }
            }
        }
    } catch (...) {
        state.updateCameraHookActive.store(false, std::memory_order_release);
    }

    // Optional World::CanRenderPiP hook for mirror culling and mirror vs screen PiP classification.
    state.canRenderPiPHookActive.store(false, std::memory_order_release);
    try {
        if (!sigConfig.canRenderPiPPattern.empty() &&
            sigConfig.canRenderPiPPattern != sigs::kSignaturePlaceholder) {
            const auto pipParsed = parsePattern(sigConfig.canRenderPiPPattern);
            if (pipParsed.has_value()) {
                const ScanResult pipScan = scanModuleTextSection(gameModule, *pipParsed);
                if (pipScan.matchCount == 1 && pipScan.address != 0) {
                    void* pipTarget = reinterpret_cast<void*>(pipScan.address);
                    void* pipOriginal = nullptr;
                    if (MH_CreateHook(pipTarget,
                                      reinterpret_cast<void*>(&detourWorldCanRenderPiP),
                                      &pipOriginal) == MH_OK) {
                        g_originalWorldCanRenderPiP =
                            reinterpret_cast<WorldCanRenderPiPFn>(pipOriginal);
                        g_canRenderPiPHookTarget = pipTarget;
                        if (MH_EnableHook(pipTarget) == MH_OK) {
                            state.canRenderPiPHookActive.store(true, std::memory_order_release);
                        } else {
                            MH_RemoveHook(pipTarget);
                            g_canRenderPiPHookTarget = nullptr;
                            g_originalWorldCanRenderPiP = nullptr;
                        }
                    }
                }
            }
        }
    } catch (...) {
        state.canRenderPiPHookActive.store(false, std::memory_order_release);
    }

    return true;
}

void startHookInitAsync(HMODULE selfModule) noexcept {
    setSelfModule(selfModule);
    try {
        std::lock_guard<std::mutex> lock(g_lifecycleMutex);
        if (!g_initThread.joinable() && !g_initAttempted.load(std::memory_order_relaxed)) {
            g_initThread = std::thread([selfModule]() noexcept {
                (void)ensureHookInitialized(selfModule);
            });
        }
    } catch (...) {
        // Fallback: ping will invoke ensureHookInitialized synchronously.
    }
}

void shutdownHook() noexcept {
    g_shutdownRequested.store(true, std::memory_order_release);

    std::thread threadToJoin;
    {
        std::lock_guard<std::mutex> lock(g_lifecycleMutex);
        if (g_initThread.joinable()) {
            threadToJoin = std::move(g_initThread);
        }
    }
    if (threadToJoin.joinable()) {
        threadToJoin.join();
    }

    std::lock_guard<std::mutex> lock(g_lifecycleMutex);
    auto& state = getFovState();
    state.hookActive.store(false, std::memory_order_release);
    state.updateCameraHookActive.store(false, std::memory_order_release);
    state.canRenderPiPHookActive.store(false, std::memory_order_release);
    g_sceneGlobalPtr.store(0, std::memory_order_release);
    if (g_mhInitialized.load(std::memory_order_relaxed)) {
        if (g_canRenderPiPHookTarget != nullptr) {
            MH_DisableHook(g_canRenderPiPHookTarget);
            MH_RemoveHook(g_canRenderPiPHookTarget);
            g_canRenderPiPHookTarget = nullptr;
        }
        if (g_updateCameraHookTarget != nullptr) {
            MH_DisableHook(g_updateCameraHookTarget);
            MH_RemoveHook(g_updateCameraHookTarget);
            g_updateCameraHookTarget = nullptr;
        }
        if (g_hookTarget != nullptr) {
            MH_DisableHook(g_hookTarget);
            MH_RemoveHook(g_hookTarget);
            g_hookTarget = nullptr;
        }
        MH_Uninitialize();
        g_mhInitialized.store(false, std::memory_order_release);
    }
    g_originalWorldCanRenderPiP = nullptr;
    g_originalWorldUpdateCamera = nullptr;
    g_originalCameraSetPerspective = nullptr;
}

bool isHookActive() noexcept {
    return getFovState().hookActive.load(std::memory_order_acquire);
}

}  // namespace dfov
