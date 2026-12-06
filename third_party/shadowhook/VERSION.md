# ShadowHook (android-inline-hook)

- **Upstream:** https://github.com/bytedance/android-inline-hook
- **Version:** v2.0.1
- **Commit:** `854c775c2c3676e57a0f383597ebf420b5204161`
- **License:** MIT (see the license file in this directory)
- **Vendored:** 2026-12-05, whole tree as-is (plan §9). Bumps are deliberate `deps:` PRs.

## Noctis build integration (Stage 1)

Noctis compiles ShadowHook's sources directly into `libnoctis.so` from
`framework/CMakeLists.txt` instead of using this project's CMakeLists.txt
(which declares `cmake_minimum_required(VERSION 4.0.2)`; Noctis builds
with the NDK-pinned CMake 3.x line). The source list mirrors upstream's
(arm64). Build-level exclusions (no vendored file is modified):

- `sh_jni.c` is not compiled: it defines `JNI_OnLoad` for ShadowHook's
  Java API. Noctis uses the C API only.
- `nothing/sh_nothing.c` IS compiled — as the separate
  `libshadowhook_nothing.so` target (mirroring upstream's own build),
  not folded into `libnoctis.so`. ShadowHook's linker init
  (`sh_linker.c`) dlopens that library by name during
  `shadowhook_init()` so that loading it fires the hooked
  `soinfo::call_constructors` and performs the soinfo memory scan.
  Through the Stage 1 bytesig fix the target was missing entirely, so
  the dlopen failed, `sh_linker_init()` returned -1, and
  `shadowhook_init()` reported `SHADOWHOOK_ERRNO_INIT_LINKER` (12) on
  the phone. The file only has to sit next to `libnoctis.so` in the
  APK's `lib/arm64-v8a/`; nothing links against it. CI builds it in
  every leg and uploads it alongside `libnoctis.so`.
