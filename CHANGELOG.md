# Changelog

All notable changes to Noctis are documented here.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).
Pre-1.0: minor bumps may break the API (see README).

## [Unreleased]

### Changed

- Input hook interception point moved from
  `InputConsumer::initializeMotionEvent` to `InputConsumer::consume`
  in libinput.so: the Stage 1 symbol probe proved
  `initializeMotionEvent` does not exist in Android 17's libinput.so
  (no dynsym entry, and no library imports it, so neither the
  ShadowHook name lookup nor the ByteHook PLT route could ever
  reach it). The hook is now a single ShadowHook inline hook on
  `consume()` — the entry libandroid_runtime imports and every input
  event is produced through. The proxy inspects the built
  `MotionEvent` after the original returns: it feeds ImGui, applies
  the same capture rules (menu open, or DOWN on the floating
  button), and swallows a captured gesture by rewriting the event's
  action to CANCEL via `MotionEvent::setAction`. All
  InputEvent/MotionEvent methods are resolved from libinput.so by
  mangled name at install time and logged; if `setAction` cannot be
  resolved the hook runs observe-only (feeds ImGui, never rewrites).

### Fixed

- Input hook never activating when ByteHook's task pended forever:
  on device, ByteHook accepted the `initializeMotionEvent` hook task
  but its callback never fired and no input event ever arrived, so no
  touch reached the menu. `install_input_hook()` now treats "no
  outcome reported by the end of install" as a failed ByteHook route:
  it claims the route for ShadowHook, stands the ByteHook task down
  with `bytehook_unhook()` (so the task can never be applied on top of
  the inline hook later), and installs the ShadowHook inline hook.
  A route-state claim (single compare-exchange) guarantees exactly
  one hook route is ever live, including when ByteHook's callback
  races the install.
- `shadowhook_init()` failing with `SHADOWHOOK_ERRNO_INIT_LINKER`
  (12): the build now produces ShadowHook's companion
  `libshadowhook_nothing.so` (from the vendored `nothing/sh_nothing.c`,
  mirroring upstream's separate target) and CI ships it next to
  `libnoctis.so`. ShadowHook's linker init dlopens that library by name
  to trigger its soinfo memory scan; the target was missing, so the
  dlopen failed and init aborted before any hook could be installed.
- Input hook logging contradicting itself: the init summary claimed
  "input hook: installed" whenever ByteHook had accepted the hook task,
  even when ByteHook's callback had already reported a failure and the
  ShadowHook fallback had failed too. The summary and log lines now
  report the true state (active via ByteHook / active via ShadowHook
  fallback / pending / failed), and ByteHook status codes are logged
  with their names (e.g. status 10 is `INITERR_DLMTR` — the load
  monitor could not be set up, so the hook was never attempted).
- `bytehook_init()` failing with `INITERR_SIG` (9): ByteHook now
  compiles its own vendored `bytesig.c` with its `bytesig_*` globals
  renamed to `bh_bytesig_*`, giving it signal state separate from
  ShadowHook's copy — mirroring upstream's separate-library build.
  Sharing one copy made ByteHook's init reject ShadowHook's earlier
  SIGSEGV/SIGBUS registrations.

### Added

- Stage 1 core skeleton (framework): automatic init from the library
  constructor — file logger (`noctis.log` in the host app's external
  files directory, logcat mirror), ShadowHook + ByteHook init, wait for
  `libil2cpp.so` ("engine ready"), then hook installation.
- Render hook: `eglSwapBuffers` (ShadowHook) driving Dear ImGui
  (OpenGL3 backend) on the game's render thread.
- ImGui menu shell: floating circular button toggling a tabbed window
  (ESP / Aimbot / Misc / Settings) with placeholder controls; Settings
  shows the framework version and log path.
- Input hook: `InputConsumer::initializeMotionEvent` in libinput.so
  (ByteHook PLT hook, ShadowHook inline fallback). Touches are fed to
  ImGui; touches belonging to the menu or the button are swallowed by
  rewriting the input message's action to CANCEL so they never reach
  the game.
- Vendored ShadowHook, ByteHook, and ImGui are now compiled into
  `libnoctis.so` from source (see the "Noctis build integration" notes
  in each library's `VERSION.md`).
- Stage 1 diagnostic #2: an init-time symbol probe
  (`framework/src/symbol_probe.cpp`) that opens the device's own
  `/system/lib64/libinput.so` and `/system/lib64/libandroid_runtime.so`,
  parses their ELF dynamic and regular symbol tables, and logs every
  `InputConsumer` / `initializeMotionEvent` symbol (table, defined vs
  undefined, value) to `noctis.log`. It exists to establish — from the
  device's own files, not another Android version's source — why
  `shadowhook_hook_sym_name()` could not resolve
  `InputConsumer::initializeMotionEvent` on Android 17 (errno 18).

### Removed

- Stage 1 probe source (`framework/src/stage1_probe.cpp`), superseded by
  the core skeleton's init.

- Monorepo scaffold: `framework/`, `engines/unity/`, `games/bullet-force/`,
  `third_party/` with a root CMake project building `libnoctis.so` for
  arm64-v8a (API 29+, `c++_static`, 16 KB page-aligned).
- Stage 1 probe source (`framework/src/stage1_probe.cpp`): constructor +
  marker file proving the framework loads inside a repackaged game.
- Empty Bullet Force game module stub so the framework+bullet-force build
  leg compiles and links.
- Vendored dependencies, each with a `VERSION.md`: BNM v2.5.2
  (commit-pinned; upstream publishes no tags), ShadowHook v2.0.1,
  ByteHook v1.1.2, Dear ImGui v1.93.1.
- GitHub Actions `build.yml`: matrix {framework-only, framework+bullet-force}
  × {Debug, Release} on NDK r27c; Release jobs verify 16 KB LOAD alignment
  and the absence of a `libc++_shared.so` dependency; built `.so` files
  uploaded as artifacts with 14-day retention.
