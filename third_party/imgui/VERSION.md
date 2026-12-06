# Dear ImGui

- **Upstream:** https://github.com/ocornut/imgui
- **Version:** v1.93.1
- **Commit:** `1ddd7ee13d12cf2663ca175141e38398fab39711`
- **License:** MIT (see `LICENSE.txt` in this directory)
- **Vendored:** 2026-12-05, whole tree as-is (plan §9). Bumps are deliberate `deps:` PRs.

## Noctis build integration (Stage 1)

Noctis compiles the ImGui core plus `backends/imgui_impl_opengl3.cpp`
into `libnoctis.so` from `framework/CMakeLists.txt`.
`backends/imgui_impl_android.cpp` is intentionally not compiled: that
backend translates AInputQueue events, while Noctis receives touch input
from its own libinput hook (`framework/src/input_hook.cpp`) and feeds
ImGui's IO event queue directly. No vendored file is modified.
