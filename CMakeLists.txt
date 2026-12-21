cmake_minimum_required(VERSION 3.20)
project(arma3_dynamic_fov VERSION 1.0.0 LANGUAGES CXX C)

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "dynamic_fov_x64 requires Windows x64 (64-bit target).")
endif()

# Must be set before adding MinHook so both targets share the static CRT.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/ext/third_party/minhook/CMakeLists.txt")
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/ext/third_party/minhook" minhook_build)
else()
    include(FetchContent)
    FetchContent_Declare(
        minhook
        GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
        GIT_TAG        v1.3.4
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(minhook)
endif()

add_library(dynamic_fov_x64 SHARED
    ext/src/dllmain.cpp
    ext/src/arma_extension.cpp
    ext/src/pattern_scanner.cpp
    ext/src/camera_hook.cpp
)

set_target_properties(dynamic_fov_x64 PROPERTIES
    PREFIX ""
    OUTPUT_NAME "dynamic_fov_x64"
)

target_include_directories(dynamic_fov_x64 PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/ext/include"
)

target_compile_definitions(dynamic_fov_x64 PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)

if(MSVC)
    # Apply strict warning level only to our target, not third-party MinHook C code.
    target_compile_options(dynamic_fov_x64 PRIVATE
        /W4
        /permissive-
        /Zc:__cplusplus
    )
endif()

target_link_libraries(dynamic_fov_x64 PRIVATE minhook)
