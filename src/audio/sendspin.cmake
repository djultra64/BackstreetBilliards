include_guard(GLOBAL)

# The Sendspin client (music sent from Music Assistant) and its dependencies, each pinned by commit.
# For an offline configure set BACKSTREET_SENDSPIN_SOURCE_DIR to a directory holding checkouts named
# sendspin-cpp, ArduinoJson, micro-flac (with its submodule), IXWebSocket and noise-c.
function(_backstreet_sendspin_source name directory repository commit)
    if(BACKSTREET_SENDSPIN_SOURCE_DIR)
        get_filename_component(root "${BACKSTREET_SENDSPIN_SOURCE_DIR}" ABSOLUTE)
        if(NOT IS_DIRECTORY "${root}/${directory}")
            message(FATAL_ERROR "Missing pinned source: ${root}/${directory}")
        endif()
        string(TOUPPER "${name}" upper)
        set(FETCHCONTENT_SOURCE_DIR_${upper} "${root}/${directory}" CACHE PATH "" FORCE)
    endif()
    # Declared first, these pins win over the tags the library names.
    FetchContent_Declare(${name}
        GIT_REPOSITORY "https://github.com/${repository}.git"
        GIT_TAG ${commit}
        ${ARGN})
endfunction()

function(backstreet_target_sendspin target sdl_target)
    set(audio_dir "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
    include(FetchContent)
    _backstreet_sendspin_source(sendspin_cpp sendspin-cpp Sendspin/sendspin-cpp
        a10289a838a0c3e777efdd73b8ad19506b8f2bc9) # v0.10.0
    _backstreet_sendspin_source(ArduinoJson ArduinoJson bblanchon/ArduinoJson
        32520135092970120a5ac165cf45f48e658c421d) # v7.4.1
    _backstreet_sendspin_source(micro_flac micro-flac esphome-libs/micro-flac
        d0cadb9ded5779d2de8f957530c77845c42770bd # v0.3.1
        GIT_SUBMODULES lib/micro-ogg-demuxer)
    _backstreet_sendspin_source(IXWebSocket IXWebSocket machinezone/IXWebSocket
        64fae7676bd8fe31f7cb4bcde7a6841892dad65e) # v12.0.1
    _backstreet_sendspin_source(noise_c noise-c esphome-libs/noise-c
        a1e08809a1b8f65cd91765ba7d68a6d00648ad61) # v0.1.13

    # Only the roles the game shows. Opus stays out: the server can always send FLAC or PCM.
    set(SENDSPIN_ENABLE_OPUS OFF)
    set(SENDSPIN_ENABLE_COLOR OFF)
    set(SENDSPIN_ENABLE_VISUALIZER OFF)
    set(SENDSPIN_ENABLE_SOURCE OFF)
    set(SENDSPIN_USE_CCACHE OFF)
    set(BUILD_EXAMPLES OFF)
    FetchContent_MakeAvailable(sendspin_cpp)

    target_sources(${target} PRIVATE
        "${audio_dir}/sendspin_discovery.cpp"
        "${audio_dir}/sendspin_output.cpp"
        "${audio_dir}/sendspin_player.cpp"
        "${audio_dir}/sendspin_store.cpp"
    )
    # Winsock headers must come first in discovery, and the library headers stay in these files.
    set_source_files_properties(
        "${audio_dir}/sendspin_discovery.cpp" "${audio_dir}/sendspin_player.cpp"
        TARGET_DIRECTORY ${target} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
    target_include_directories(${target} SYSTEM PRIVATE "${PSXRECOMP_ROOT}/runtime/third_party")
    target_link_libraries(${target} PRIVATE sendspin ${sdl_target})
    if(WIN32)
        target_link_libraries(${target} PRIVATE iphlpapi ws2_32)
    endif()
endfunction()
