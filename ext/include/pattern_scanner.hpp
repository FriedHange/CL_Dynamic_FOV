#pragma once

#include <Windows.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace dfov {

struct ParsedPattern {
    std::vector<std::uint8_t> bytes;
    std::vector<bool> wildcard;
};

struct ScanResult {
    std::uintptr_t address{0};
    std::size_t matchCount{0};
};

// Supports either IDA-style space-separated hex bytes with '?'/'??' wildcards,
// or hex bytes paired with an explicit 'x'/'?' mask.
[[nodiscard]] std::optional<ParsedPattern> parsePattern(std::string_view pattern,
                                                        std::string_view mask = {});

// Scans the .text section (or first executable section) of a loaded x64 module.
[[nodiscard]] ScanResult scanModuleTextSection(HMODULE module,
                                               const ParsedPattern& pattern) noexcept;

}  // namespace dfov
