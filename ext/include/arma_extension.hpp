#pragma once

extern "C" {

__declspec(dllexport) void __cdecl RVExtensionVersion(char* output, int outputSize);

__declspec(dllexport) int __cdecl RVExtensionArgs(char* output,
                                                  int outputSize,
                                                  const char* function,
                                                  const char** argv,
                                                  int argc);

}  // extern "C"
