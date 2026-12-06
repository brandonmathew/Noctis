#pragma once

namespace noctis {

// Installs the eglSwapBuffers hook (ShadowHook, on libEGL.so) that drives
// all ImGui drawing. Logs the outcome and returns success.
bool install_render_hook();

}  // namespace noctis
