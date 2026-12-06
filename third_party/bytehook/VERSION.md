# ByteHook (bhook)

- **Upstream:** https://github.com/bytedance/bhook
- **Version:** v1.1.2
- **Commit:** `a8bd254f6e53022b65136f40d10ae3763b6ef8ad`
- **License:** MIT (see the license file in this directory)
- **Vendored:** 2026-12-05, whole tree as-is (plan §9). Bumps are deliberate `deps:` PRs.

## Noctis build integration (Stage 1)

Noctis compiles ByteHook's sources directly into `libnoctis.so` from
`framework/CMakeLists.txt` instead of using this project's CMakeLists.txt
(which declares `cmake_minimum_required(VERSION 4.0.2)`; Noctis builds
with the NDK-pinned CMake 3.x line). The source list mirrors upstream's.
Build-level exclusions (no vendored file is modified):

- `bh_jni.c` is not compiled: it defines `JNI_OnLoad` for ByteHook's
  Java API. Noctis uses the C API only.
- `bytesig.c` is not compiled: ByteHook and ShadowHook vendor
  byte-identical copies of bytesig (only the copyright year differs).
  ShadowHook's copy (under `common/`) is compiled once and serves both;
  two copies would collide on the `bytesig_*` symbols in a single `.so`.
