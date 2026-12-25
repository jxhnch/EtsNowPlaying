cmake_minimum_required(VERSION 3.20)
project(EtsNowPlaying LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static CRT: the plugin must not need any redistributable on the target machine.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_library(minhook STATIC
    third_party/minhook/src/buffer.c
    third_party/minhook/src/hook.c
    third_party/minhook/src/trampoline.c
    third_party/minhook/src/hde/hde64.c)
target_include_directories(minhook PUBLIC third_party/minhook/include)

option(ETSNP_BUILD_TESTS "Build the unit tests (tests/)" ON)

# Platform-independent logic of the gamepad media control: no game, no XInput, no COM. Shared by the plugin and the tests.
add_library(etsnp_core STATIC
    src/gamepad_logic.cpp
    src/gamepad_worker.cpp
    src/media_router.cpp
    src/source_switch.cpp
    src/semantic_pulse.cpp
    src/app_match.cpp
    src/osd.cpp)
target_include_directories(etsnp_core PUBLIC src)
if(MSVC)
    target_compile_options(etsnp_core PRIVATE /utf-8 /EHsc /permissive- /W4)
endif()

add_library(EtsNowPlaying SHARED
    src/plugin.cpp
    src/log.cpp
    src/sigscan.cpp
    src/safe_mode.cpp
    src/engine_hooks.cpp
    src/screen_assets.cpp
    src/d3d11_hooks.cpp
    src/touch.cpp
    src/screen_fit.cpp
    src/net_hooks.cpp
    src/radio_tracker.cpp
    src/extra_sources.cpp
    src/station_db.cpp
    src/media.cpp
    src/settings.cpp
    src/text_util.cpp
    src/http.cpp
    src/cover_lookup.cpp
    src/station_logo.cpp
    src/renderer.cpp
    src/gamepad.cpp
    src/app_volume.cpp
    src/radio_input.cpp
    src/player_launch.cpp
    src/exports.def)
set_target_properties(EtsNowPlaying PROPERTIES PREFIX "")
target_include_directories(EtsNowPlaying PRIVATE src third_party/scssdk/include)
target_compile_definitions(EtsNowPlaying PRIVATE
    WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_compile_options(EtsNowPlaying PRIVATE /utf-8 /EHsc /permissive- /W3)
target_link_libraries(EtsNowPlaying PRIVATE
    etsnp_core minhook d3d11 dxgi d2d1 dwrite windowscodecs winhttp ws2_32 windowsapp shell32 ole32)

if(ETSNP_BUILD_TESTS)
    enable_testing()
    add_executable(etsnp_tests tests/test_main.cpp tests/test_gamepad_logic.cpp tests/test_media_router.cpp
                               tests/test_semantic_pulse.cpp tests/test_app_match.cpp tests/test_gamepad_worker.cpp
                               tests/test_osd.cpp tests/test_text_util.cpp tests/test_source_switch.cpp
                               src/text_util.cpp)
    target_link_libraries(etsnp_tests PRIVATE etsnp_core)
    if(MSVC)
        target_compile_options(etsnp_tests PRIVATE /utf-8 /EHsc /permissive- /W4)
    endif()
    add_test(NAME etsnp_tests COMMAND etsnp_tests)
endif()
