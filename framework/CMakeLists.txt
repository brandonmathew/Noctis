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
#   - bytesig: ByteHook and ShadowHook vendor byte-identical copies of
#     bytesig (only the copyright year differs), each defining the same
#     bytesig_* globals with file-static state. Upstream ships the two
#     libraries as separate .so files, so each has its own state. To
#     mirror that in this single .so, BOTH copies are compiled, but
#     ByteHook's copy — and every ByteHook TU that calls into it — is
#     built with the bytesig_* globals renamed to bh_bytesig_* (see the
#     ByteHook section below), so ByteHook binds to its own copy with
#     its own state and ShadowHook keeps the original symbols. Compiling
#     one shared copy instead made bytehook_init() fail with
#     INITERR_SIG: ShadowHook's init registers SIGSEGV/SIGBUS first,
#     and bytesig_init() rejects the second registration for the same
#     signal (phone-proven, 2026-12-05).
#   - ShadowHook's "nothing" library is NOT folded into libnoctis.so:
#     upstream builds it as the separate shared library
#     libshadowhook_nothing.so (target below), and ShadowHook's linker
#     init dlopens it BY NAME during shadowhook_init(). It must ship as
#     its own file next to libnoctis.so.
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
list(REMOVE_ITEM BH_SOURCES ${BH_DIR}/bh_jni.c)

# Give ByteHook its own bytesig copy with its own file-static state (see
# the header comment): rename every global bytesig.c defines —
# bytesig_init, bytesig_protect, bytesig_unprotect (the only non-static
# symbols in bytesig.c; everything else there is file-static) — for
# ByteHook's bytesig.c AND for all ByteHook TUs. The callers are
# bytehook.c (bytesig_init, direct) and bh_cfi.c / bh_elf.c /
# bh_elf_relocator.c / bh_hub.c (bytesig_protect / bytesig_unprotect
# via the BH_SIG_* macros in bh_sig.h, which expand BYTESIG_TRY/CATCH/
# EXIT from bytesig.h — verified with llvm-nm on the built objects;
# bh_switch.c also includes bh_sig.h). Applying the renames to all
# ByteHook TUs renames the declarations in its bytesig.h and every macro
# expansion consistently; the definitions are inert where the names
# never appear. No stringized or assembly references to these names
# exist in the ByteHook tree (verified by grep). ShadowHook's TUs are
# untouched and keep binding to the original bytesig_* symbols.
set(BH_BYTESIG_RENAMES
    bytesig_init=bh_bytesig_init
    bytesig_protect=bh_bytesig_protect
    bytesig_unprotect=bh_bytesig_unprotect
)
set_source_files_properties(${BH_SOURCES} PROPERTIES COMPILE_DEFINITIONS
    "${BH_BYTESIG_RENAMES}"
)

add_library(noctis SHARED
    src/logger.cpp
    src/ui_state.cpp
    src/init.cpp
    src/symbol_probe.cpp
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

# ---- ShadowHook's companion "nothing" library -> libshadowhook_nothing.so ----
# ShadowHook's linker init (sh_linker.c, sh_linker_hook_call_ctors_dtors)
# dlopens "libshadowhook_nothing.so" (SH_LINKER_SHADOWHOOK_NOTHING_BASE_NAME)
# by name during shadowhook_init(): loading the empty library fires the
# hooked soinfo::call_constructors, which is what performs ShadowHook's
# soinfo memory scan; the init then checks the scan result. If the dlopen
# fails (file absent), sh_linker_init() returns -1 and shadowhook_init()
# reports SHADOWHOOK_ERRNO_INIT_LINKER (12) — exactly what Brandon's
# first phone tests showed, because this target did not exist and the
# file was never shipped. Upstream builds it as its own shared library
# from nothing/sh_nothing.c (a deliberately empty translation unit);
# mirror that here. Nothing links against it — it only has to sit in
# the same directory as libnoctis.so (the APK's lib/arm64-v8a/), so CI
# uploads it next to libnoctis.so.
add_library(shadowhook_nothing SHARED ${SH_DIR}/nothing/sh_nothing.c)

# Plan Q35: 16 KB page alignment for Android 15+ devices.
target_link_options(shadowhook_nothing PRIVATE
    -Wl,-z,max-page-size=16384
)
