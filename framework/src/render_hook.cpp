// Render hook (plan §4 / Q7): eglSwapBuffers in libEGL.so, hooked with
// ShadowHook. Everything ImGui happens here, on the game's render thread:
// the first swap initializes ImGui (OpenGL3 backend), every swap runs one
// frame — drain queued touches into ImGui's IO, draw the button + menu,
// render — and then calls the original swap.
//
// Note on backends: backends/imgui_impl_android.cpp is deliberately not
// used. That backend's job is translating AInputQueue events; Noctis gets
// its touch events from the libinput hook instead and feeds ImGui's IO
// event queue directly (see input_hook.cpp). Display size and frame time
// are therefore also fed manually below.

#include "render_hook.hpp"

#include <EGL/egl.h>
#include <algorithm>
#include <chrono>

#include "imgui.h"
#include "backends/imgui_impl_opengl3.h"
#include "shadowhook.h"

#include "menu.hpp"
#include "noctis/logger.hpp"
#include "noctis/ui_state.hpp"

namespace noctis {
namespace {

using SwapBuffersFn = EGLBoolean (*)(EGLDisplay, EGLSurface);
SwapBuffersFn g_orig_swap = nullptr;
bool g_imgui_initialized = false;
std::chrono::steady_clock::time_point g_last_frame_time;

bool init_imgui() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // no imgui.ini in the game's files dir
    io.LogFilename = nullptr;

    ImGui::StyleColorsDark();

    if (!ImGui_ImplOpenGL3_Init("#version 300 es")) {
        log::error("render: ImGui_ImplOpenGL3_Init failed");
        return false;
    }

    // Phone displays are dense: scale the UI so the menu is usable.
    auto& st = ui::state();
    const float scale =
        std::clamp(std::min(st.display_w.load(), st.display_h.load()) / 540.0f, 1.5f, 3.0f);
    io.FontGlobalScale = scale;
    ImGui::GetStyle().ScaleAllSizes(scale);

    g_last_frame_time = std::chrono::steady_clock::now();
    g_imgui_initialized = true;
    ui::state().imgui_ready.store(true);
    log::info("render: ImGui initialized (OpenGL3, ui scale %.2f)", scale);
    return true;
}

void feed_touch_events() {
    ImGuiIO& io = ImGui::GetIO();
    ui::TouchEvent ev;
    while (ui::pop_touch(ev)) {
        io.AddMousePosEvent(ev.x, ev.y);
        if (ev.type == ui::TouchEvent::Type::kDown) {
            io.AddMouseButtonEvent(0, true);
        } else if (ev.type == ui::TouchEvent::Type::kUp) {
            io.AddMouseButtonEvent(0, false);
        }
    }
}

void draw_frame(EGLDisplay display, EGLSurface surface) {
    EGLint w = 0, h = 0;
    eglQuerySurface(display, surface, EGL_WIDTH, &w);
    eglQuerySurface(display, surface, EGL_HEIGHT, &h);
    if (w <= 0 || h <= 0) return;

    auto& st = ui::state();
    st.display_w.store(w);
    st.display_h.store(h);

    if (!g_imgui_initialized && !init_imgui()) return;

    const auto now = std::chrono::steady_clock::now();
    const float dt =
        std::chrono::duration<float>(now - g_last_frame_time).count();
    g_last_frame_time = now;

    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(w), static_cast<float>(h));
    io.DeltaTime = std::clamp(dt, 0.001f, 0.1f);

    feed_touch_events();

    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();
    menu::draw();
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

EGLBoolean hooked_swap_buffers(EGLDisplay display, EGLSurface surface) {
    draw_frame(display, surface);
    return g_orig_swap(display, surface);
}

}  // namespace

bool install_render_hook() {
    void* stub = shadowhook_hook_sym_name(
        "libEGL.so", "eglSwapBuffers",
        reinterpret_cast<void*>(&hooked_swap_buffers),
        reinterpret_cast<void**>(&g_orig_swap));
    if (!stub) {
        const int err = shadowhook_get_errno();
        log::error("render: shadowhook_hook_sym_name(eglSwapBuffers) failed: errno=%d (%s)",
                   err, shadowhook_to_errmsg(err));
        return false;
    }
    log::info("render: eglSwapBuffers hook installed (orig=%p)", reinterpret_cast<void*>(g_orig_swap));
    return true;
}

}  // namespace noctis
