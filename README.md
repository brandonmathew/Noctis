# Noctis

Noctis — internal-only Android game framework (C++ NDK, Unity first)

A general-purpose, internal-only game framework for Android, freshly designed
(inspired by xenon, not a port). It ships as a `.so` that lives inside a
repackaged game — the target app is repackaged by hand; the framework assumes
it is already inside the process. No root, no loader, no external mode.

- **v1 engine:** Unity (IL2CPP), resolved by name via BNM behind Noctis's own
  resolver interface. Unreal support is parked for v2.
- **Rendering:** OpenGL ES only in v1 (`eglSwapBuffers` hook); ImGui menu with
  tabs (ESP / Aimbot / Misc / Settings), opened by a floating circular image
  button whose image is replaceable per game build.
- **Hooking:** ShadowHook (inline) + ByteHook (PLT).
- **Platform:** arm64-v8a only, Android 10–17 (API 29 floor), 16 KB
  page-aligned for Android 15+ devices.
- **Proof target:** Bullet Force (`games/bullet-force/`).

> **Pre-1.0 API warning:** Noctis is pre-1.0. Until v1.0.0, minor version
> bumps may break the public API and the game-module lifecycle. Pin an exact
> version if you build against it.

## Layout

| Path | Contents |
|---|---|
| `framework/` | Engine-agnostic core: init, hooks, render/input, menu, ESP, aimbot |
| `engines/unity/` | Unity/IL2CPP layer behind the resolver interface |
| `games/bullet-force/` | Bullet Force game module (first target) |
| `third_party/` | Vendored deps (BNM, ShadowHook, ByteHook, Dear ImGui), each with a `VERSION.md` |

## Building

Requires the Android NDK (CI pins **r27c**). arm64-v8a, API 29,
`ANDROID_STL=c++_static` (hard requirement — a `libc++_shared.so` dependency
breaks loading in games that don't ship that library).

```sh
cmake -S . -B build \
  -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-29 \
  -DANDROID_STL=c++_static \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
# -> build/framework/libnoctis.so
```

Add `-DNOCTIS_BUILD_BULLET_FORCE=ON` to also build the Bullet Force module
(`build/games/bullet-force/libnoctis_bullet_force.so`).

## Workflow

Trunk-based: one protected `main`, short-lived `feat/` / `fix/` /
`game/bullet-force-` branches, squash-merged via PR with green CI.
CI builds {framework-only, framework+bullet-force} × {Debug, Release} and
uploads the built `.so` files as artifacts — green CI means "it builds";
runtime changes merge only with a recorded phone test on the PR.
Strict semver from v0.1.0; see `CHANGELOG.md`.

## License

MIT — see `LICENSE`.
