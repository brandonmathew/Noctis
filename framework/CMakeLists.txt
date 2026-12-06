# Noctis framework core -> libnoctis.so
#
# Stage 1 (part 2): core skeleton — automatic init, file logger,
# eglSwapBuffers render hook (ShadowHook), InputConsumer input hook
# (ByteHook, ShadowHook fallback), ImGui menu shell.
#
# The vendored libraries are compiled from source directly in this file
# instead of via their own CMakeLists.txt: the vendored ShadowHook and
# ByteHook projects declare cmake_minimum_required(VERSION 4.0.2), while
# this project builds with the NDK-pinned CMake 3.x line. The source lists
# below mirror the upstream ones. Every exclusion is a build-level choice
# (no vendored file is modified) and is also recorded in the libraries'
# VERSION.md files:
#   - sh_jni.c / bh_jni.c: define JNI_OnLoad for the libraries' Java APIs.
#     Noctis uses the C APIs only, and two JNI_OnLoad definitions cannot
#     coexist in one .so.
#   - bytehook bytesig.c: ByteHook and ShadowHook vendor byte-identical
#     copies of bytesig (only the copyright year differs). A single copy
#     (ShadowHook's, under common/) serves both; two copies would collide
#     on the bytesig_* symbols in one .so.
#   - imgui backends/imgui_impl_android.cpp: that backend translates
#     AInputQueue events; Noctis receives touches from its own libinput
#     hook and feeds ImGui's IO queue directly (src/input_hook.cpp).

enable_language(ASM)

set(NOCTIS_THIRD_PARTY ${CMAKE_CURRENT_SOURCE_DIR}/../third_party)

# ---- Dear ImGui ----
set(IMGUI_DIR ${NOCTIS_THIRD_PARTY}/imgui)
set(IMGUI_SOURCES
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
)

# ---- ShadowHook (arm64 source list mirrors upstream CMakeLists) ----
set(SH_DIR ${NOCTIS_THIRD_PARTY}/shadowhook/shadowhook/src/main/cpp)
file(GLOB SH_SOURCES
    ${SH_DIR}/*.c
    ${SH_DIR}/arch/arm64/*.c
    ${SH_DIR}/common/*.c
    ${SH_DIR}/third_party/*/*.c
)
list(REMOVE_ITEM SH_SOURCES ${SH_DIR}/sh_jni.c)
file(GLOB SH_ASM ${SH_DIR}/arch/arm64/*.S)

# ---- ByteHook (source list mirrors upstream CMakeLists) ----
set(BH_DIR ${NOCTIS_THIRD_PARTY}/bytehook/bytehook/src/main/cpp)
file(GLOB BH_SOURCES ${BH_DIR}/*.c)
list(REMOVE_ITEM BH_SOURCES ${BH_DIR}/bh_jni.c ${BH_DIR}/bytesig.c)

add_library(noctis SHARED
    src/logger.cpp
    src/ui_state.cpp
    src/init.cpp
    src/render_hook.cpp
    src/menu.cpp
    src/input_hook.cpp
    ${IMGUI_SOURCES}
    ${SH_SOURCES}
    ${SH_ASM}
    ${BH_SOURCES}
)

target_include_directories(noctis PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_include_directories(noctis PRIVATE
    ${SH_DIR}
    ${SH_DIR}/include
    ${SH_DIR}/arch/arm64
    ${SH_DIR}/common
    ${SH_DIR}/third_party/xdl
    ${SH_DIR}/third_party/bsd
    ${SH_DIR}/third_party/lss
    ${BH_DIR}
    ${BH_DIR}/include
    ${BH_DIR}/third_party/bsd
    ${BH_DIR}/third_party/lss
    ${IMGUI_DIR}
    ${IMGUI_DIR}/backends
)

# Plan Q35: 16 KB page alignment for Android 15+ devices.
target_link_options(noctis PRIVATE
    -Wl,-z,max-page-size=16384
)

target_link_libraries(noctis PRIVATE
    log
    EGL
    GLESv3
    dl
)
