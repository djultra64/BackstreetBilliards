include_guard(GLOBAL)

function(_backstreet_music_decoder_source directory relative_path hash allow_download)
    set(destination "${directory}/${relative_path}")
    if(EXISTS "${destination}")
        file(SHA256 "${destination}" current_hash)
        if("${current_hash}" STREQUAL "${hash}")
            return()
        endif()
    endif()
    if(NOT allow_download)
        message(FATAL_ERROR "Missing or mismatched pinned decoder source: ${destination}")
    endif()

    set(revision 877ea4a7c2601c7b0f2a44e83dfac42e6470fea6)
    get_filename_component(parent "${destination}" DIRECTORY)
    file(MAKE_DIRECTORY "${parent}")
    file(DOWNLOAD "https://raw.githubusercontent.com/mackron/miniaudio/${revision}/${relative_path}"
        "${destination}.download" TLS_VERIFY ON EXPECTED_HASH "SHA256=${hash}"
        INACTIVITY_TIMEOUT 30 TIMEOUT 120)
    file(RENAME "${destination}.download" "${destination}")
endfunction()

# Attach to the game target that already owns the recomp-ui ImGui context.
function(backstreet_target_local_music target recomp_ui_root sdl_target)
    set(audio_dir "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
    set(imgui_dir "${recomp_ui_root}/src/third_party/imgui")
    if(NOT EXISTS "${imgui_dir}/imgui.h")
        message(FATAL_ERROR "Local music requires the vendored ImGui in recomp-ui")
    endif()
    if(NOT TARGET "${sdl_target}")
        message(FATAL_ERROR "Local music requires the game's SDL3 target")
    endif()

    # Fetch only the two source files. The upstream archive also contains test media.
    if(BACKSTREET_MINIAUDIO_SOURCE_DIR)
        get_filename_component(decoder_dir "${BACKSTREET_MINIAUDIO_SOURCE_DIR}" ABSOLUTE)
        set(allow_download FALSE)
    else()
        set(decoder_dir "${CMAKE_CURRENT_BINARY_DIR}/_deps/backstreet_miniaudio")
        set(allow_download TRUE)
    endif()
    _backstreet_music_decoder_source("${decoder_dir}" miniaudio.h
        6b376c7fbb1352ba1e0e432ab66069b335ea9405e45cb6c30b97ef0f3c9c3e0e "${allow_download}")
    _backstreet_music_decoder_source("${decoder_dir}" extras/stb_vorbis.c
        4c7cb2ff1f7011e9d67950446b7eb9ca044f2e464d76bfbb0b84dd2e23e65636 "${allow_download}")

    find_package(Threads REQUIRED)
    target_sources(${target} PRIVATE
        "${audio_dir}/local_music.cpp"
        "${audio_dir}/music_browser.cpp"
        "${audio_dir}/music_decoder.cpp"
        "${audio_dir}/music_ffmpeg.cpp"
        "${audio_dir}/music_playback.cpp"
    )
    set_source_files_properties("${audio_dir}/music_decoder.cpp"
        TARGET_DIRECTORY ${target} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
    if(MSVC)
        set_property(SOURCE "${audio_dir}/local_music.cpp" "${audio_dir}/music_browser.cpp"
            "${audio_dir}/music_playback.cpp" TARGET_DIRECTORY ${target}
            APPEND PROPERTY COMPILE_OPTIONS /utf-8)
    endif()
    target_include_directories(${target} BEFORE PRIVATE "${imgui_dir}")
    target_include_directories(${target} PRIVATE "${audio_dir}")
    target_include_directories(${target} SYSTEM PRIVATE "${decoder_dir}")
    target_compile_features(${target} PRIVATE cxx_std_17)
    target_link_libraries(${target} PRIVATE ${sdl_target} Threads::Threads)
endfunction()
