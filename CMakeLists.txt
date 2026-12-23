cmake_minimum_required(VERSION 3.18)
project(byte_mlbb_overlay LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(IMGUI_DIR "${CMAKE_SOURCE_DIR}/third_party/imgui")
set(OVERLAY_DIR "${CMAKE_SOURCE_DIR}/overlay")

foreach(req
    "${OVERLAY_DIR}/byte_mem_client.hpp"
    "${OVERLAY_DIR}/StudioFonts.h"
    "${OVERLAY_DIR}/mlbb_offsets.hpp"
    "${OVERLAY_DIR}/mlbb_overlay.cpp"
    "${OVERLAY_DIR}/StudioFonts.cpp"
    "${IMGUI_DIR}/imgui.cpp"
    "${IMGUI_DIR}/imgui_draw.cpp"
    "${IMGUI_DIR}/imgui_tables.cpp"
    "${IMGUI_DIR}/imgui_widgets.cpp"
    "${IMGUI_DIR}/imgui_impl_opengl3.cpp"
)
    if(NOT EXISTS "${req}")
        message(FATAL_ERROR "Missing required file: ${req}\nRun: bash tools/import_core_from_starter.sh <starter.zip>")
    endif()
endforeach()

add_library(dc_mlbb SHARED
    "${OVERLAY_DIR}/mlbb_overlay.cpp"
    "${OVERLAY_DIR}/StudioFonts.cpp"
    "${IMGUI_DIR}/imgui.cpp"
    "${IMGUI_DIR}/imgui_draw.cpp"
    "${IMGUI_DIR}/imgui_tables.cpp"
    "${IMGUI_DIR}/imgui_widgets.cpp"
    "${IMGUI_DIR}/imgui_impl_opengl3.cpp"
)

target_include_directories(dc_mlbb PRIVATE
    "${OVERLAY_DIR}"
    "${IMGUI_DIR}"
)

target_compile_definitions(dc_mlbb PRIVATE
    IMGUI_IMPL_OPENGL_ES3
)

target_compile_options(dc_mlbb PRIVATE
    -O2
    -fPIC
    -fvisibility=hidden
    -ffunction-sections
    -fdata-sections
    -Wall
    -Wextra
)

target_link_options(dc_mlbb PRIVATE
    -Wl,--gc-sections
    -Wl,--exclude-libs,ALL
)

target_link_libraries(dc_mlbb PRIVATE
    EGL
    GLESv3
    android
    log
    dl
)
