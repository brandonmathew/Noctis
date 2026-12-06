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
- `bytesig.c` **is** compiled, with its globals renamed. ByteHook and
  ShadowHook vendor byte-identical copies of bytesig (only the
  copyright year differs), each defining the same `bytesig_*` globals
  (`bytesig_init`, `bytesig_protect`, `bytesig_unprotect`) with
  file-static state. Upstream ships the two libraries as separate
  `.so` files, so each has its own state. Stage 1 originally compiled
  only ShadowHook's copy to serve both; that made `bytehook_init()`
  fail with `INITERR_SIG` (9) on device, because ShadowHook's init
  registers SIGSEGV/SIGBUS in the shared state first and
  `bytesig_init()` rejects a second registration for the same signal.
  The fix (build-level, in `framework/CMakeLists.txt`): ByteHook's
  `bytesig.c` and all ByteHook translation units are compiled with
  `-Dbytesig_init=bh_bytesig_init -Dbytesig_protect=bh_bytesig_protect
  -Dbytesig_unprotect=bh_bytesig_unprotect`, so ByteHook binds to its
  own copy with its own state — mirroring upstream's separate-library
  arrangement inside the single `libnoctis.so`.
