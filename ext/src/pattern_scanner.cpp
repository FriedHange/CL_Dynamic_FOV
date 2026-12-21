#include "pattern_scanner.hpp"
#include "signatures.hpp"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <string>

namespace dfov {
namespace {

int hexValue(char ch) noexcept {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return 10 + (ch - 'a');
    }
    if (ch >= 'A' && ch <= 'F') {
        return 10 + (ch - 'A');
    }
    return -1;
}

std::string trimCopy(std::string_view sv) {
    std::size_t start = 0;
    while (start < sv.size() && std::isspace(static_cast<unsigned char>(sv[start])) != 0) {
        ++start;
    }
    std::size_t end = sv.size();
    while (end > start && std::isspace(static_cast<unsigned char>(sv[end - 1])) != 0) {
        --end;
    }
    return std::string(sv.substr(start, end - start));
}

std::string getAdjacentIniPath(HMODULE selfModule) {
    if (selfModule == nullptr) {
        return {};
    }
    char pathBuffer[MAX_PATH]{};
    const DWORD len = GetModuleFileNameA(selfModule, pathBuffer, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return {};
    }
    std::string fullPath(pathBuffer, len);
    const std::size_t sep = fullPath.find_last_of("\\/");
    if (sep == std::string::npos) {
        return "dynamic_fov_sigs.ini";
    }
    return fullPath.substr(0, sep + 1) + "dynamic_fov_sigs.ini";
}

std::ptrdiff_t readIniOffset(const char* section,
                             const char* key,
                             std::ptrdiff_t fallback,
                             const std::string& iniPath) {
    char buf[64]{};
    const DWORD count = GetPrivateProfileStringA(
        section, key, "", buf, static_cast<DWORD>(sizeof(buf)), iniPath.c_str());
    if (count == 0) {
        return fallback;
    }
    char* endPtr = nullptr;
    const long long val = std::strtoll(buf, &endPtr, 0);
    if (endPtr == buf || (endPtr != nullptr && *endPtr != '\0')) {
        return fallback;
    }
    return static_cast<std::ptrdiff_t>(val);
}

}  // namespace

std::optional<ParsedPattern> parsePattern(std::string_view pattern, std::string_view mask) {
    const std::string trimmed = trimCopy(pattern);
    if (trimmed.empty() || trimmed == sigs::kSignaturePlaceholder) {
        return std::nullopt;
    }

    ParsedPattern out;
    std::size_t i = 0;
    while (i < trimmed.size()) {
        while (i < trimmed.size() &&
               std::isspace(static_cast<unsigned char>(trimmed[i])) != 0) {
            ++i;
        }
        if (i >= trimmed.size()) {
            break;
        }

        if (trimmed[i] == '?') {
            out.bytes.push_back(0);
            out.wildcard.push_back(true);
            ++i;
            if (i < trimmed.size() && trimmed[i] == '?') {
                ++i;
            }
            continue;
        }

        if (i + 1 >= trimmed.size()) {
            return std::nullopt;
        }
        const int hi = hexValue(trimmed[i]);
        const int lo = hexValue(trimmed[i + 1]);
        if (hi < 0 || lo < 0) {
            return std::nullopt;
        }
        out.bytes.push_back(static_cast<std::uint8_t>((hi << 4) | lo));
        out.wildcard.push_back(false);
        i += 2;

        if (i < trimmed.size() &&
            std::isspace(static_cast<unsigned char>(trimmed[i])) == 0) {
            return std::nullopt;
        }
    }

    if (out.bytes.empty()) {
        return std::nullopt;
    }

    const std::string trimmedMask = trimCopy(mask);
    if (!trimmedMask.empty()) {
        if (trimmedMask.size() != out.bytes.size()) {
            return std::nullopt;
        }
        for (std::size_t idx = 0; idx < trimmedMask.size(); ++idx) {
            if (trimmedMask[idx] == '?') {
                out.wildcard[idx] = true;
            } else if (trimmedMask[idx] == 'x' || trimmedMask[idx] == 'X') {
                out.wildcard[idx] = false;
            } else {
                return std::nullopt;
            }
        }
    }

    return out;
}

ScanResult scanModuleTextSection(HMODULE module, const ParsedPattern& pattern) noexcept {
    ScanResult result{};
    if (module == nullptr || pattern.bytes.empty() ||
        pattern.bytes.size() != pattern.wildcard.size()) {
        return result;
    }

    const auto* base = reinterpret_cast<const std::uint8_t*>(module);
    const auto* dosHeader = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dosHeader->e_magic != IMAGE_DOS_SIGNATURE) {
        return result;
    }

    const auto* ntHeaders =
        reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dosHeader->e_lfanew);
    if (ntHeaders->Signature != IMAGE_NT_SIGNATURE) {
        return result;
    }

    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(ntHeaders);
    const IMAGE_SECTION_HEADER* targetSection = nullptr;
    const IMAGE_SECTION_HEADER* firstExecSection = nullptr;

    for (WORD i = 0; i < ntHeaders->FileHeader.NumberOfSections; ++i) {
        const auto& sec = section[i];
        if (std::strncmp(reinterpret_cast<const char*>(sec.Name), ".text", 5) == 0) {
            targetSection = &sec;
            break;
        }
        if (firstExecSection == nullptr && (sec.Characteristics & IMAGE_SCN_MEM_EXECUTE) != 0) {
            firstExecSection = &sec;
        }
    }

    if (targetSection == nullptr) {
        targetSection = firstExecSection;
    }
    if (targetSection == nullptr) {
        return result;
    }

    const std::size_t sectionSize = targetSection->Misc.VirtualSize != 0
                                        ? targetSection->Misc.VirtualSize
                                        : targetSection->SizeOfRawData;
    const std::size_t patternLen = pattern.bytes.size();
    if (sectionSize < patternLen) {
        return result;
    }

    const std::uint8_t* start = base + targetSection->VirtualAddress;
    const std::size_t limit = sectionSize - patternLen;

    for (std::size_t offset = 0; offset <= limit; ++offset) {
        bool matched = true;
        for (std::size_t j = 0; j < patternLen; ++j) {
            if (!pattern.wildcard[j] && start[offset + j] != pattern.bytes[j]) {
                matched = false;
                break;
            }
        }
        if (matched) {
            if (result.matchCount == 0) {
                result.address = reinterpret_cast<std::uintptr_t>(start + offset);
            }
            ++result.matchCount;
        }
    }

    return result;
}

namespace sigs {

CameraSignatureConfig loadSignatureConfig(HMODULE selfModule) {
    CameraSignatureConfig config{};
    const std::string iniPath = getAdjacentIniPath(selfModule);
    if (iniPath.empty()) {
        return config;
    }

    const DWORD attrs = GetFileAttributesA(iniPath.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return config;
    }

    constexpr const char* kSection = "CameraFrustum";
    char patternBuf[1024]{};
    const DWORD patLen = GetPrivateProfileStringA(
        kSection, "pattern", "", patternBuf, static_cast<DWORD>(sizeof(patternBuf)), iniPath.c_str());
    if (patLen > 0) {
        config.pattern = trimCopy(std::string_view(patternBuf, patLen));
    }

    char maskBuf[256]{};
    const DWORD maskLen = GetPrivateProfileStringA(
        kSection, "mask", "", maskBuf, static_cast<DWORD>(sizeof(maskBuf)), iniPath.c_str());
    if (maskLen > 0) {
        config.mask = trimCopy(std::string_view(maskBuf, maskLen));
    }

    config.hookOffset = readIniOffset(kSection, "hook_offset", config.hookOffset, iniPath);
    config.offsetFovH = readIniOffset(kSection, "offset_fov_h", config.offsetFovH, iniPath);
    config.offsetFovV = readIniOffset(kSection, "offset_fov_v", config.offsetFovV, iniPath);

    char scenePatBuf[1024]{};
    const DWORD scenePatLen = GetPrivateProfileStringA(
        kSection,
        "scene_pattern",
        "",
        scenePatBuf,
        static_cast<DWORD>(sizeof(scenePatBuf)),
        iniPath.c_str());
    if (scenePatLen > 0) {
        config.scenePattern = trimCopy(std::string_view(scenePatBuf, scenePatLen));
    }

    config.sceneCameraOffset =
        readIniOffset(kSection, "scene_camera_offset", config.sceneCameraOffset, iniPath);

    char updateCamPatBuf[1024]{};
    const DWORD updateCamPatLen = GetPrivateProfileStringA(
        kSection,
        "update_camera_pattern",
        "",
        updateCamPatBuf,
        static_cast<DWORD>(sizeof(updateCamPatBuf)),
        iniPath.c_str());
    if (updateCamPatLen > 0) {
        config.updateCameraPattern = trimCopy(std::string_view(updateCamPatBuf, updateCamPatLen));
    }

    char canRenderPiPPatBuf[1024]{};
    const DWORD canRenderPiPPatLen = GetPrivateProfileStringA(
        kSection,
        "can_render_pip_pattern",
        "",
        canRenderPiPPatBuf,
        static_cast<DWORD>(sizeof(canRenderPiPPatBuf)),
        iniPath.c_str());
    if (canRenderPiPPatLen > 0) {
        config.canRenderPiPPattern =
            trimCopy(std::string_view(canRenderPiPPatBuf, canRenderPiPPatLen));
    }

    return config;
}

}  // namespace sigs
}  // namespace dfov
