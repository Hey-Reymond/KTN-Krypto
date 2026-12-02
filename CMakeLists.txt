cmake_minimum_required(VERSION 3.21)

project(KTNKrypto
    VERSION 0.1.0
    DESCRIPTION "Assistente de overclock e undervolt seguro para GPUs"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(KTN_BUILD_TESTS "Compila os testes unitários" ON)
option(KTN_STATIC_RUNTIME "Linka o runtime estaticamente (exe portátil)" ON)

include(FetchContent)

# --- Dependências -----------------------------------------------------------
# nlohmann/json: perfis, estado do watchdog e mapas de XML.
FetchContent_Declare(nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
    URL_HASH SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(nlohmann_json)

# AMD ADL SDK (somente headers, licença MIT). A DLL (atiadlxx.dll) vem com o driver.
if(WIN32)
    FetchContent_Declare(adl_sdk
        GIT_REPOSITORY https://github.com/GPUOpen-LibrariesAndSDKs/display-library.git
        GIT_TAG 84c881cb2136f04287eb3af12de00a9e2867aa9e
        GIT_SHALLOW FALSE)
    FetchContent_MakeAvailable(adl_sdk)
    set(KTN_ADL_INCLUDE_DIR "${adl_sdk_SOURCE_DIR}/include")

    # Headers do Vulkan (ReBAR agora; stress test no M4). O loader vem com o driver.
    FetchContent_Declare(vulkan_headers
        GIT_REPOSITORY https://github.com/KhronosGroup/Vulkan-Headers.git
        GIT_TAG v1.3.299
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(vulkan_headers)
endif()

# --- Avisos e runtime --------------------------------------------------------
if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
    if(KTN_STATIC_RUNTIME)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# --- Biblioteca principal ----------------------------------------------------
add_library(ktn_core STATIC
    src/core/Types.cpp
    src/core/PciIds.cpp
    src/core/TelemetryCsv.cpp
    src/watchdog/Watchdog.cpp
    src/watchdog/CrashEvents.cpp
    src/sensors/Hwinfo.cpp
    src/sensors/System.cpp
    src/core/Bottleneck.cpp
    src/platform/Smbios.cpp
    src/platform/Rebar.cpp
    src/backends/BackendFactory.cpp
)

if(WIN32)
    target_sources(ktn_core PRIVATE
        src/backends/adl/AdlBackend.cpp
        src/watchdog/CrashEventsWin.cpp
        src/sensors/HwinfoWin.cpp
        src/sensors/SystemWin.cpp
        src/platform/SmbiosWin.cpp
        src/platform/RebarWin.cpp)
    target_link_libraries(ktn_core PUBLIC wevtapi pdh)
    target_link_libraries(ktn_core PRIVATE Vulkan::Headers)
    target_include_directories(ktn_core PRIVATE ${KTN_ADL_INCLUDE_DIR})
    target_compile_definitions(ktn_core PUBLIC KTN_HAS_ADL=1 WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

target_include_directories(ktn_core PUBLIC src)
target_link_libraries(ktn_core PUBLIC nlohmann_json::nlohmann_json)

# --- M1: monitor de console --------------------------------------------------
add_executable(ktn_monitor src/app/MonitorMain.cpp)
target_link_libraries(ktn_monitor PRIVATE ktn_core)

if(MINGW AND KTN_STATIC_RUNTIME)
    target_link_options(ktn_monitor PRIVATE -static)
endif()

# --- Testes ------------------------------------------------------------------
if(KTN_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
