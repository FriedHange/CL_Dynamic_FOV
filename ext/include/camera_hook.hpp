#pragma once

#include <Windows.h>

namespace dfov {

void setSelfModule(HMODULE module) noexcept;
[[nodiscard]] HMODULE getSelfModule() noexcept;
void startHookInitAsync(HMODULE selfModule) noexcept;
[[nodiscard]] bool ensureHookInitialized(HMODULE selfModule) noexcept;
void shutdownHook() noexcept;
[[nodiscard]] bool isHookActive() noexcept;

}  // namespace dfov
