cmake_minimum_required(VERSION 3.20)
project(BackstreetBilliards LANGUAGES C CXX)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" BB_VERSION LIMIT_COUNT 1)
set(PSX_GAME_VERSION "${BB_VERSION}" CACHE STRING "Backstreet Billiards version" FORCE)
set(PSXRECOMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/psxrecomp" CACHE PATH "PSXRecomp source tree")
set(RECOMP_UI_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/recomp-ui" CACHE PATH "recomp-ui source tree")
set(PSX_SDL_BACKEND SDL3 CACHE STRING "Window and controller backend")
set(PSX_ENABLE_VULKAN OFF CACHE BOOL "Use the OpenGL renderer by default")
set(PSX_RECOMP_UI ON CACHE BOOL "Include the SDL3 interface")
set(PSX_REWIND OFF CACHE BOOL "Build the rewind system")
include("${PSXRECOMP_ROOT}/cmake/PsxTitle.cmake")
psxrecomp_add_title()
target_compile_features(psx-runtime PRIVATE cxx_std_20)
if(MSVC)
    target_compile_options(psx-runtime PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
endif()

include(src/audio/local_music.cmake)
backstreet_target_local_music(psx-runtime "${RECOMP_UI_ROOT}" SDL3::SDL3)
find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
set(BB_TRACK "${CMAKE_CURRENT_SOURCE_DIR}/disc/Backstreet Billiards.bin")
set(BB_HUD_FONT "${CMAKE_CURRENT_BINARY_DIR}/generated/bb_hud_font.h")
add_custom_command(
    OUTPUT "${BB_HUD_FONT}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/generated"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/extract_hud.py"
            --bin "${BB_TRACK}" --out "${BB_HUD_FONT}"
    DEPENDS "${BB_TRACK}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/extract_hud.py"
    COMMENT "Reading the table lettering from the local SLUS-00659 disc"
    VERBATIM
)
set_property(SOURCE src/input/hud_font.cpp APPEND PROPERTY
    INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_sources(psx-runtime PRIVATE
    "${BB_HUD_FONT}"
    src/input/hud_font.cpp
    src/input/runtime.cpp
    src/input/settings.cpp
    src/input/ui.cpp
)
target_sources(psx-runtime PRIVATE
    src/port/bridge.cpp
    src/port/menu.cpp
    src/video/high_refresh_capture.cpp
    src/video/high_refresh_present.cpp
    src/video/high_refresh_plugin.cpp
    src/scenes/scenes.cpp
    src/scenes/music_menu.cpp
)
set_property(SOURCE src/port/menu.cpp APPEND PROPERTY
    COMPILE_DEFINITIONS "BB_VERSION=\"${BB_VERSION}\"")
