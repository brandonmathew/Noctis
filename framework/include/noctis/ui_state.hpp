#pragma once

#include <atomic>

// State shared between the input thread (libinput hook) and the render
// thread (eglSwapBuffers hook). Kept deliberately small: plain atomics for
// scalars and a mutex-guarded ring buffer for touch events. Nothing here
// touches IL2CPP or ImGui objects — the render thread drains the touch
// queue and feeds ImGui itself (plan §2 threading contract).

namespace noctis::ui {

struct SharedState {
    // Menu visibility. Written by the input thread (button tap) and by the
    // render thread (menu window close button); read by both.
    std::atomic<bool> menu_open{false};
    // True once ImGui has been initialized on the render thread.
    std::atomic<bool> imgui_ready{false};
    // Current EGL surface size in pixels (written by the render thread).
    std::atomic<int> display_w{0};
    std::atomic<int> display_h{0};
    // Floating button geometry in display pixels (written by the render
    // thread every frame, read by the input thread for hit-testing).
    std::atomic<float> button_cx{0.0f};
    std::atomic<float> button_cy{0.0f};
    std::atomic<float> button_r{0.0f};
};

SharedState& state();

struct TouchEvent {
    enum class Type { kDown, kMove, kUp };
    Type type;
    float x;
    float y;
};

// Input thread -> render thread queue.
void push_touch(TouchEvent ev);
bool pop_touch(TouchEvent& out);

}  // namespace noctis::ui
