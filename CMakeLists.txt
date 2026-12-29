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
backstreet_target_local_music(psx-runtime SDL3::SDL3)
include(src/audio/sendspin.cmake)
backstreet_target_sendspin(psx-runtime SDL3::SDL3)
include(src/achievements/achievements.cmake)
backstreet_target_achievements(psx-runtime)
target_include_directories(psx-runtime BEFORE PRIVATE "${RECOMP_UI_ROOT}/src/third_party/imgui")

# Bake each font once into the executable. The runtime builds glyph atlases
# at the output resolution, independent of the user's installed fonts.
# The port's own artwork is embedded the same way.
find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
set(BB_LOCALES "${CMAKE_CURRENT_SOURCE_DIR}/src/port/locales")
set(BB_CATALOG "${CMAKE_CURRENT_BINARY_DIR}/bb_languages.inc")
add_custom_command(OUTPUT "${BB_CATALOG}"
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/scripts/embed_languages.py"
            "${BB_CATALOG}" "${BB_LOCALES}"
    DEPENDS scripts/embed_languages.py "${BB_LOCALES}/interface.tsv" "${BB_LOCALES}/passages.tsv"
            "${BB_LOCALES}/tutorial.tsv"
    VERBATIM
)
target_sources(psx-runtime PRIVATE src/port/language.cpp "${BB_CATALOG}")
set_property(SOURCE src/port/language.cpp APPEND PROPERTY INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}")
set(BB_FONTS "${CMAKE_CURRENT_SOURCE_DIR}/src/port/fonts")
set(BB_UI_FONTS "${RECOMP_UI_ROOT}/assets/common/fonts")
set(BB_FONT_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/bb_fonts.cpp")
set(BB_FONT_FILES
    "lato=${BB_UI_FONTS}/LatoLatin-Regular.ttf"
    "latoBold=${BB_UI_FONTS}/LatoLatin-Bold.ttf"
    "bree=${BB_FONTS}/BreeSerif-Regular.ttf"
    "stix=${BB_FONTS}/STIXTwoText-Medium.otf"
    "liberation=${BB_FONTS}/LiberationSans-Bold.ttf"
    "risque=${BB_FONTS}/Risque-Regular.ttf"
    "amarante=${BB_FONTS}/Amarante-Regular.ttf"
)
list(TRANSFORM BB_FONT_FILES REPLACE "^[a-zA-Z]+=" "" OUTPUT_VARIABLE BB_FONT_DEPS)
add_custom_command(OUTPUT "${BB_FONT_SOURCE}"
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/scripts/embed_fonts.py"
            "${BB_FONT_SOURCE}" input/font_data.hpp billiards::hud::data ${BB_FONT_FILES}
    DEPENDS scripts/embed_fonts.py ${BB_FONT_DEPS}
    VERBATIM
)
target_sources(psx-runtime PRIVATE "${BB_FONT_SOURCE}")

set(BB_ART "${CMAKE_CURRENT_SOURCE_DIR}/src/port/art")
set(BB_ART_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/bb_art.cpp")
add_custom_command(OUTPUT "${BB_ART_SOURCE}"
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/scripts/embed_fonts.py"
            "${BB_ART_SOURCE}" port/art_data.hpp billiards::port::art
            "panelLeft=${BB_ART}/panel-left.jpg" "panelRight=${BB_ART}/panel-right.jpg"
            "storyTextbox=${BB_ART}/story-textbox.jpg"
    DEPENDS scripts/embed_fonts.py "${BB_ART}/panel-left.jpg" "${BB_ART}/panel-right.jpg"
            "${BB_ART}/story-textbox.jpg"
    VERBATIM
)
target_sources(psx-runtime PRIVATE "${BB_ART_SOURCE}")
target_include_directories(psx-runtime PRIVATE "${PSXRECOMP_ROOT}/runtime/third_party")
target_sources(psx-runtime PRIVATE
    src/input/hud_font.cpp
    src/input/runtime.cpp
    src/input/settings.cpp
    src/input/ui.cpp
)
target_sources(psx-runtime PRIVATE
    src/port/bridge.cpp
    src/port/menu.cpp
    src/port/game_menus.cpp
    src/port/canvas.cpp
    src/port/game_hud.cpp
    src/port/music_navigation.cpp
    src/port/music_screen.cpp
    src/port/music_deck.cpp
    src/port/music_remote.cpp
    src/port/music_widgets.cpp
    src/port/frontend_hud.cpp
    src/port/story_hud.cpp
    src/native/story.cpp
    src/port/disc_picker.cpp
    src/port/session_log.cpp
    src/port/story_sides.cpp
    src/native/picture.cpp
    src/native/menu_frame.cpp
    src/native/title_art.cpp
    src/native/cue_detail.cpp
    src/native/balls.cpp
    src/native/camera.cpp
    src/native/game.cpp
    src/native/frontend.cpp
    src/native/menu_dialogs.cpp
    src/native/save_texts.cpp
    src/native/gauge.cpp
    src/native/gl.cpp
    src/native/interface.cpp
    src/native/hud_labels.cpp
    src/native/dialogs.cpp
    src/native/layers.cpp
    src/native/diner_detail.cpp
    src/native/room_detail.cpp
    src/native/shot_info.cpp
    src/native/table_detail.cpp
    src/native/renderer.cpp
    src/native/trajectory.cpp
    src/native/trick_room.cpp
    src/native/world.cpp
    src/scenes/scenes.cpp
    src/scenes/music_menu.cpp
)
set_property(SOURCE src/port/menu.cpp src/port/session_log.cpp src/achievements/achievements.cpp APPEND PROPERTY
    COMPILE_DEFINITIONS "BB_VERSION=\"${BB_VERSION}\"")
