cmake_minimum_required(VERSION 3.24)
project(Kinetik LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/W4 /EHsc /permissive- /utf-8 /Zc:__cplusplus)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
endif()

set(THIRD_PARTY_DIR "${CMAKE_SOURCE_DIR}/third_party")
set(IMGUI_DIR "${THIRD_PARTY_DIR}/imgui")
set(JSON_DIR "${THIRD_PARTY_DIR}/json")
set(FFMPEG_DIR "${THIRD_PARTY_DIR}/ffmpeg")

# ---------- kinetik_core ----------
add_library(kinetik_core STATIC
    src/core/keyframes.cpp
    src/core/model.cpp
    src/core/commands.cpp
    src/core/project_io.cpp
    src/core/keybindings.cpp
)
target_include_directories(kinetik_core PUBLIC
    "${CMAKE_SOURCE_DIR}/src"
    "${JSON_DIR}"
)

# ---------- kinetik_media ----------
add_library(kinetik_media STATIC
    src/media/media_decoder.cpp
    src/media/audio_engine.cpp
    src/media/exporter.cpp
    src/render/gpu_compositor.cpp
)
target_include_directories(kinetik_media PUBLIC
    "${CMAKE_SOURCE_DIR}/src"
    "${FFMPEG_DIR}/include"
)
target_link_directories(kinetik_media PUBLIC
    "${FFMPEG_DIR}/lib"
)
target_link_libraries(kinetik_media PUBLIC
    kinetik_core
    avformat
    avcodec
    avutil
    swscale
    swresample
    d3d11
    dxgi
    d3dcompiler
    ole32
    uuid
    mmdevapi
    avrt
    gdiplus
)

function(kinetik_copy_ffmpeg_dlls target_name)
    file(GLOB FFMPEG_DLLS "${FFMPEG_DIR}/bin/*.dll")
    foreach(dll ${FFMPEG_DLLS})
        add_custom_command(TARGET ${target_name} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${dll}" "$<TARGET_FILE_DIR:${target_name}>"
        )
    endforeach()
endfunction()

# ---------- kinetik_tests ----------
if(EXISTS "${CMAKE_SOURCE_DIR}/tests/kinetik_tests.cpp")
    add_executable(kinetik_tests
        tests/kinetik_tests.cpp
    )
    target_link_libraries(kinetik_tests PRIVATE kinetik_core kinetik_media)
    kinetik_copy_ffmpeg_dlls(kinetik_tests)
endif()

# ---------- Kinetik GUI App ----------
if(EXISTS "${CMAKE_SOURCE_DIR}/src/main.cpp")
    set_source_files_properties(src/kinetik.rc PROPERTIES OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/assets/kinetik.ico")
    add_executable(Kinetik WIN32
        src/main.cpp
        src/kinetik.rc
        src/ui/timeline_view.cpp
        src/ui/effect_controls_view.cpp
        src/ui/effects_view.cpp
        src/ui/monitor_view.cpp
        src/ui/project_view.cpp
        src/ui/tools_view.cpp
        src/ui/meters_view.cpp
        src/ui/ui_assets.cpp
        src/ui/modals.cpp
        src/ui/export_dialog.cpp
        "${IMGUI_DIR}/imgui.cpp"
        "${IMGUI_DIR}/imgui_draw.cpp"
        "${IMGUI_DIR}/imgui_tables.cpp"
        "${IMGUI_DIR}/imgui_widgets.cpp"
        "${IMGUI_DIR}/backends/imgui_impl_win32.cpp"
        "${IMGUI_DIR}/backends/imgui_impl_dx11.cpp"
    )
    target_include_directories(Kinetik PRIVATE
        "${IMGUI_DIR}"
        "${IMGUI_DIR}/backends"
    )
    target_link_libraries(Kinetik PRIVATE
        kinetik_media
        kinetik_core
        comdlg32
        shell32
        dwmapi
        user32
        gdi32
        shcore
        windowscodecs
        d2d1
        shlwapi
    )
    kinetik_copy_ffmpeg_dlls(Kinetik)
    add_custom_command(TARGET Kinetik POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/assets/kinetik_icon.png"
            "$<TARGET_FILE_DIR:Kinetik>/kinetik_icon.png"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_SOURCE_DIR}/assets/fonts"
            "$<TARGET_FILE_DIR:Kinetik>/fonts"
    )
endif()
