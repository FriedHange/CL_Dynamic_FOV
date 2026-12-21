#include "camera_hook.hpp"

#include <Windows.h>

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ulReasonForCall, LPVOID lpReserved) {
    switch (ulReasonForCall) {
        case DLL_PROCESS_ATTACH:
            DisableThreadLibraryCalls(hModule);
            dfov::setSelfModule(hModule);
            dfov::startHookInitAsync(hModule);
            break;
        case DLL_PROCESS_DETACH:
            // Avoid joining threads or calling MinHook during process termination.
            if (lpReserved == nullptr) {
                dfov::shutdownHook();
            }
            break;
        default:
            break;
    }
    return TRUE;
}
