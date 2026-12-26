#include "arma_extension.hpp"

#include "camera_hook.hpp"
#include "fov_state.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string_view>

namespace {

void writeOutput(char* output, int outputSize, std::string_view text) noexcept {
    if (output == nullptr || outputSize <= 0) {
        return;
    }
    const std::size_t maxCopy = static_cast<std::size_t>(outputSize - 1);
    const std::size_t copyLen = std::min(text.size(), maxCopy);
    if (copyLen > 0) {
        std::memcpy(output, text.data(), copyLen);
    }
    output[copyLen] = '\0';
}

std::string_view stripOuterQuotes(std::string_view sv) noexcept {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front())) != 0) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back())) != 0) {
        sv.remove_suffix(1);
    }
    if (sv.size() >= 2 && sv.front() == '"' && sv.back() == '"') {
        sv.remove_prefix(1);
        sv.remove_suffix(1);
    }
    return sv;
}

bool iequalsAscii(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

bool parseBoolArg(const char* raw, bool& out) noexcept {
    if (raw == nullptr) {
        return false;
    }
    const std::string_view sv = stripOuterQuotes(raw);
    if (iequalsAscii(sv, "true") || sv == "1") {
        out = true;
        return true;
    }
    if (iequalsAscii(sv, "false") || sv == "0") {
        out = false;
        return true;
    }
    return false;
}

bool parseFloatArg(const char* raw, float& out) noexcept {
    if (raw == nullptr) {
        return false;
    }
    const std::string_view sv = stripOuterQuotes(raw);
    if (sv.empty() || sv.size() >= 64) {
        return false;
    }
    char buf[64]{};
    std::memcpy(buf, sv.data(), sv.size());
    buf[sv.size()] = '\0';

    char* endPtr = nullptr;
    const float value = std::strtof(buf, &endPtr);
    if (endPtr == buf || (endPtr != nullptr && *endPtr != '\0') || !std::isfinite(value)) {
        return false;
    }
    out = value;
    return true;
}

bool parseIntArg(const char* raw, int& out) noexcept {
    if (raw == nullptr) {
        return false;
    }
    const std::string_view sv = stripOuterQuotes(raw);
    if (sv.empty() || sv.size() >= 32) {
        return false;
    }
    char buf[32]{};
    std::memcpy(buf, sv.data(), sv.size());
    buf[sv.size()] = '\0';

    char* endPtr = nullptr;
    const long value = std::strtol(buf, &endPtr, 10);
    if (endPtr != buf && endPtr != nullptr && *endPtr == '\0') {
        out = static_cast<int>(value);
        return true;
    }

    // Also accept integral float strings (e.g. "0.0", "1.0") emitted by SQF.
    endPtr = nullptr;
    const float fval = std::strtof(buf, &endPtr);
    if (endPtr == buf || (endPtr != nullptr && *endPtr != '\0') || !std::isfinite(fval) ||
        std::trunc(fval) != fval ||
        fval < static_cast<float>(std::numeric_limits<int>::min()) ||
        fval > static_cast<float>(std::numeric_limits<int>::max())) {
        return false;
    }
    out = static_cast<int>(fval);
    return true;
}

}  // namespace

extern "C" {

__declspec(dllexport) void __cdecl RVExtensionVersion(char* output, int outputSize) {
    writeOutput(output, outputSize, dfov::kExtensionVersion);
}

__declspec(dllexport) int __cdecl RVExtensionArgs(char* output,
                                                  int outputSize,
                                                  const char* function,
                                                  const char** argv,
                                                  int argc) {
    if (function == nullptr) {
        writeOutput(output, outputSize, "ERR:null_function");
        return 1;
    }

    const std::string_view cmd = stripOuterQuotes(function);
    auto& state = dfov::getFovState();

    if (cmd == "ping") {
        const bool hooked = dfov::ensureHookInitialized(dfov::getSelfModule());
        char buf[64]{};
        const int len = std::snprintf(buf,
                                      sizeof(buf),
                                      "OK:%s:%s",
                                      dfov::kExtensionVersion,
                                      hooked ? "HOOKED" : "SIG_NOT_FOUND");
        if (len > 0) {
            writeOutput(output, outputSize, std::string_view(buf, static_cast<std::size_t>(len)));
        } else {
            writeOutput(output, outputSize, "OK:1.0.0:SIG_NOT_FOUND");
        }
        return 0;
    }

    if (cmd == "set_config") {
        if (argv == nullptr || argc < 17) {
            writeOutput(output, outputSize, "ERR:expected_17_args");
            return 1;
        }

        bool enabled = false;
        float baseHFovDeg = 90.0f;
        bool unlockHV = false;
        float vFovOverrideDeg = 60.0f;
        int adsMode = 0;
        float adsOffsetDeg = -10.0f;
        float adsFixedFovDeg = 70.0f;
        bool disableRmbZoom = false;
        float lerpMs = 150.0f;
        float dynamicLerpMs = 250.0f;
        int vehiclePipMode = 0;
        bool overrideMirrorDist = false;
        float mirrorViewDist = 250.0f;
        bool overrideVehPipFov = false;
        float pipFovMirrorDeg = 75.0f;
        float pipFovGroundDeg = 75.0f;
        float pipFovAirDeg = 75.0f;

        auto parsePipModeArg = [](const char* raw, int& outMode) noexcept -> bool {
            int intVal = 0;
            if (parseIntArg(raw, intVal) && intVal >= 0 && intVal <= 2) {
                outMode = intVal;
                return true;
            }
            bool boolVal = false;
            if (parseBoolArg(raw, boolVal)) {
                outMode = boolVal ? 1 : 0;
                return true;
            }
            return false;
        };

        if (!parseBoolArg(argv[0], enabled) || !parseFloatArg(argv[1], baseHFovDeg) ||
            !parseBoolArg(argv[2], unlockHV) || !parseFloatArg(argv[3], vFovOverrideDeg) ||
            !parseIntArg(argv[4], adsMode) || adsMode < 0 || adsMode > 2 ||
            !parseFloatArg(argv[5], adsOffsetDeg) || !parseFloatArg(argv[6], adsFixedFovDeg) ||
            !parseBoolArg(argv[7], disableRmbZoom) || !parseFloatArg(argv[8], lerpMs) ||
            !parseFloatArg(argv[9], dynamicLerpMs) || !parsePipModeArg(argv[10], vehiclePipMode) ||
            !parseBoolArg(argv[11], overrideMirrorDist) ||
            !parseFloatArg(argv[12], mirrorViewDist) ||
            !parseBoolArg(argv[13], overrideVehPipFov) ||
            !parseFloatArg(argv[14], pipFovMirrorDeg) ||
            !parseFloatArg(argv[15], pipFovGroundDeg) ||
            !parseFloatArg(argv[16], pipFovAirDeg)) {
            writeOutput(output, outputSize, "ERR:invalid_config_args");
            return 1;
        }

        state.baseHFovDeg.store(
            std::clamp(baseHFovDeg, dfov::kMinBaseHFovDeg, dfov::kMaxBaseHFovDeg),
            std::memory_order_relaxed);
        state.unlockIndependentHV.store(unlockHV, std::memory_order_relaxed);
        state.vFovOverrideDeg.store(
            std::clamp(vFovOverrideDeg, dfov::kMinVFovDeg, dfov::kMaxVFovDeg),
            std::memory_order_relaxed);
        state.adsMode.store(adsMode, std::memory_order_relaxed);
        state.adsOffsetDeg.store(
            std::clamp(adsOffsetDeg, dfov::kMinAdsOffsetDeg, dfov::kMaxAdsOffsetDeg),
            std::memory_order_relaxed);
        state.adsFixedFovDeg.store(
            std::clamp(adsFixedFovDeg, dfov::kMinAdsFixedFovDeg, dfov::kMaxAdsFixedFovDeg),
            std::memory_order_relaxed);
        state.disableRmbZoom.store(disableRmbZoom, std::memory_order_relaxed);
        state.lerpMs.store(std::clamp(lerpMs, dfov::kMinLerpMs, dfov::kMaxLerpMs),
                           std::memory_order_relaxed);
        state.dynamicLerpMs.store(
            std::clamp(dynamicLerpMs, dfov::kMinDynamicLerpMs, dfov::kMaxDynamicLerpMs),
            std::memory_order_relaxed);
        state.vehiclePipMode.store(vehiclePipMode, std::memory_order_relaxed);
        state.overrideMirrorDist.store(overrideMirrorDist, std::memory_order_relaxed);
        state.mirrorViewDist.store(
            std::clamp(mirrorViewDist, dfov::kMinMirrorViewDist, dfov::kMaxMirrorViewDist),
            std::memory_order_relaxed);
        state.overrideVehPipFov.store(overrideVehPipFov, std::memory_order_relaxed);
        state.pipFovMirrorDeg.store(
            std::clamp(pipFovMirrorDeg, dfov::kMinPipFovDeg, dfov::kMaxPipFovDeg),
            std::memory_order_relaxed);
        state.pipFovGroundDeg.store(
            std::clamp(pipFovGroundDeg, dfov::kMinPipFovDeg, dfov::kMaxPipFovDeg),
            std::memory_order_relaxed);
        state.pipFovAirDeg.store(
            std::clamp(pipFovAirDeg, dfov::kMinPipFovDeg, dfov::kMaxPipFovDeg),
            std::memory_order_relaxed);
        state.enabled.store(enabled, std::memory_order_release);

        writeOutput(output, outputSize, "OK");
        return 0;
    }

    if (cmd == "set_mirrors") {
        if (argv == nullptr || argc < 1 || argv[0] == nullptr) {
            writeOutput(output, outputSize, "ERR:expected_1_arg");
            return 1;
        }
        state.setMirrorList(stripOuterQuotes(argv[0]));
        writeOutput(output, outputSize, "OK");
        return 0;
    }

    if (cmd == "set_state") {
        if (argv == nullptr || argc < 1) {
            writeOutput(output, outputSize, "ERR:expected_1_arg");
            return 1;
        }

        int mode = 0;
        if (!parseIntArg(argv[0], mode) || mode < 0 || mode > 2) {
            writeOutput(output, outputSize, "ERR:invalid_mode");
            return 1;
        }

        float profileHFovDeg = state.baseHFovDeg.load(std::memory_order_relaxed);
        float dynamicOffsetDeg = 0.0f;
        bool zoomTempActive = false;
        bool safetyBypass = false;
        int vehicleKind = 0;

        if (argc >= 5) {
            if (!parseFloatArg(argv[1], profileHFovDeg) ||
                !parseFloatArg(argv[2], dynamicOffsetDeg) ||
                !parseBoolArg(argv[3], zoomTempActive) ||
                !parseBoolArg(argv[4], safetyBypass)) {
                writeOutput(output, outputSize, "ERR:invalid_state_args");
                return 1;
            }
        }
        if (argc >= 6) {
            if (!parseIntArg(argv[5], vehicleKind) || vehicleKind < 0 || vehicleKind > 2) {
                writeOutput(output, outputSize, "ERR:invalid_vehicle_kind");
                return 1;
            }
        }

        state.profileHFovDeg.store(
            std::clamp(profileHFovDeg, dfov::kMinProfileHFovDeg, dfov::kMaxProfileHFovDeg),
            std::memory_order_relaxed);
        state.dynamicOffsetDeg.store(
            std::clamp(dynamicOffsetDeg, dfov::kMinDynamicOffsetDeg, dfov::kMaxDynamicOffsetDeg),
            std::memory_order_relaxed);
        state.zoomTempActive.store(zoomTempActive, std::memory_order_relaxed);
        state.vehicleKind.store(vehicleKind, std::memory_order_relaxed);
        state.safetyBypass.store(safetyBypass, std::memory_order_release);
        state.mode.store(mode, std::memory_order_release);

        writeOutput(output, outputSize, "OK");
        return 0;
    }

    if (cmd == "get_debug") {
        const float engH = state.lastEngH.load(std::memory_order_relaxed);
        const float engV = state.lastEngV.load(std::memory_order_relaxed);
        const float curH = state.lastCurH.load(std::memory_order_relaxed);
        const float curV = state.lastCurV.load(std::memory_order_relaxed);
        const int mode = state.mode.load(std::memory_order_relaxed);
        const int bypass = state.safetyBypass.load(std::memory_order_relaxed) ? 1 : 0;
        const int zoomTemp = state.zoomTempActive.load(std::memory_order_relaxed) ? 1 : 0;
        const int updHook = state.updateCameraHookActive.load(std::memory_order_relaxed) ? 1 : 0;
        const int pipHook = state.canRenderPiPHookActive.load(std::memory_order_relaxed) ? 1 : 0;

        char buf[192]{};
        const int len = std::snprintf(buf,
                                      sizeof(buf),
                                      "%.4f,%.4f,%.4f,%.4f,%d,%d,%d,%d,%d",
                                      engH,
                                      engV,
                                      curH,
                                      curV,
                                      mode,
                                      bypass,
                                      zoomTemp,
                                      updHook,
                                      pipHook);
        if (len > 0) {
            writeOutput(output, outputSize, std::string_view(buf, static_cast<std::size_t>(len)));
        } else {
            writeOutput(output, outputSize, "0.0000,0.0000,0.0000,0.0000,0,0,0,0,0");
        }
        return 0;
    }

    if (cmd == "get_pip_debug") {
        char lastName[128]{};
        char mirrorCsv[dfov::FovState::kMirrorBufSize]{};
        state.copyLastPipName(lastName, sizeof(lastName));
        state.copyMirrorList(mirrorCsv, sizeof(mirrorCsv));

        const int isMirror = state.lastPipIsMirror.load(std::memory_order_relaxed) ? 1 : 0;
        const float engH = state.lastPipEngH.load(std::memory_order_relaxed);
        const float outH = state.lastPipOutH.load(std::memory_order_relaxed);
        const std::uint32_t pipCount = state.pipPassCount.load(std::memory_order_relaxed);
        const std::uint32_t mirrorCount = state.mirrorPassCount.load(std::memory_order_relaxed);

        char buf[768]{};
        const int len = std::snprintf(buf,
                                      sizeof(buf),
                                      "%s,%d,%.4f,%.4f,%u,%u,%s",
                                      lastName,
                                      isMirror,
                                      engH,
                                      outH,
                                      pipCount,
                                      mirrorCount,
                                      mirrorCsv);
        if (len > 0) {
            writeOutput(output, outputSize, std::string_view(buf, static_cast<std::size_t>(len)));
        } else {
            writeOutput(output, outputSize, ",0,0.0000,0.0000,0,0,");
        }
        return 0;
    }

    writeOutput(output, outputSize, "ERR:unknown_command");
    return 1;
}

}  // extern "C"
