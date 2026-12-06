// Input hook (plan §4 / Q8): intercept motion events where the game's
// input pipeline builds them — android::InputConsumer::initializeMotionEvent
// in libinput.so.
//
// Primary route: ByteHook PLT hook on libinput.so's own PLT slot for the
// symbol. Fallback (plan §4 names ShadowHook for this symbol): if ByteHook
// reports an error for the task, an inline hook on the same symbol is
// installed with ShadowHook instead. Exactly one route is ever active.
//
// How a touch is swallowed: initializeMotionEvent copies an InputMessage
// (a plain POD struct) into a MotionEvent. Before the original function
// runs, we parse the message; if the gesture belongs to the framework
// (menu open, or the DOWN landed on the floating button), we rewrite the
// message's action to AMOTION_EVENT_ACTION_CANCEL. The game then sees a
// gesture cancellation — the standard Android signal for "this gesture
// was taken away" — instead of the touch. Events are also fed to ImGui
// (via the ui touch queue) regardless of who owns the gesture, so the
// menu always tracks the pointer.

#include "input_hook.hpp"

#include <android/api-level.h>
#include <atomic>
#include <cstdint>
#include <cstring>

#include "bytehook.h"
#include "shadowhook.h"

#include "noctis/logger.hpp"
#include "noctis/ui_state.hpp"

namespace noctis {
namespace {

// android::InputConsumer::initializeMotionEvent(
//     android::MotionEvent*, android::InputMessage const*)
constexpr const char* kLibName = "libinput.so";
constexpr const char* kSymbol =
    "_ZN7android13InputConsumer21initializeMotionEventEPNS_11MotionEventEPKNS_12InputMessageE";

// AMOTION_EVENT_* values from <android/input.h>.
constexpr int32_t kActionMask = 0xff;
constexpr int32_t kActionDown = 0;
constexpr int32_t kActionUp = 1;
constexpr int32_t kActionMove = 2;
constexpr int32_t kActionCancel = 3;
constexpr int32_t kActionPointerDown = 5;
constexpr int32_t kActionPointerUp = 6;

// Byte offsets into InputMessage for the fields we need. The header is
// 8 bytes (type + seq). The motion body then starts with eventTime
// (API 29-30) or with eventId + padding + eventTime (API 31+); everything
// after that is laid out identically on the versions we support:
//   deviceId, source, displayId, action, actionButton, flags, metaState,
//   buttonState, classification, xScale, yScale, xPrecision, yPrecision,
//   xCursorPosition, yCursorPosition, pointerCount,
//   pointerProperties[16] (8 bytes each), pointerCoords[16] (9 floats).
// The parsed values of the first event are logged so a layout mismatch on
// an untested Android version is visible in noctis.log immediately.
struct MsgOffsets {
    size_t action;
    size_t pointer_count;
    size_t pointer_coords;  // float x at +0, float y at +4 (pointer 0)
};

MsgOffsets offsets_for_api(int api) {
    if (api >= 31) return {36, 84, 216};
    return {28, 76, 208};  // API 29-30: no eventId field
}

int32_t read_i32(const uint8_t* p, size_t off) {
    int32_t v;
    memcpy(&v, p + off, sizeof(v));
    return v;
}
uint32_t read_u32(const uint8_t* p, size_t off) {
    uint32_t v;
    memcpy(&v, p + off, sizeof(v));
    return v;
}
float read_f32(const uint8_t* p, size_t off) {
    float v;
    memcpy(&v, p + off, sizeof(v));
    return v;
}
void write_i32(uint8_t* p, size_t off, int32_t v) { memcpy(p + off, &v, sizeof(v)); }

bool hit_button(float x, float y) {
    auto& st = ui::state();
    float r = st.button_r.load();
    if (r <= 0.0f) return false;
    float dx = x - st.button_cx.load();
    float dy = y - st.button_cy.load();
    return dx * dx + dy * dy <= r * r;
}

// Capture state of the gesture currently in flight. Motion events for one
// InputConsumer are delivered on a single thread, so this needs no lock.
bool g_gesture_captured = false;
std::atomic<bool> g_logged_first_event{false};
std::atomic<bool> g_logged_first_swallow{false};

// Parses one InputMessage, feeds ImGui's queue, and rewrites the action
// to CANCEL if the framework owns this gesture. Runs before the original
// initializeMotionEvent fills the MotionEvent.
void process_motion(const void* msg_void) {
    if (!msg_void) return;
    auto* msg = static_cast<uint8_t*>(const_cast<void*>(msg_void));
    const MsgOffsets off = offsets_for_api(android_get_device_api_level());

    const int32_t action = read_i32(msg, off.action);
    const int32_t action_code = action & kActionMask;
    const uint32_t pointer_count = read_u32(msg, off.pointer_count);
    float x = 0.0f, y = 0.0f;
    if (pointer_count > 0) {
        x = read_f32(msg, off.pointer_coords);
        y = read_f32(msg, off.pointer_coords + 4);
    }

    if (!g_logged_first_event.exchange(true)) {
        log::info("input: first motion event: action=%d pointers=%u x=%.1f y=%.1f",
                  action, pointer_count, x, y);
    }

    auto& st = ui::state();

    if (action_code == kActionDown) {
        bool capture = false;
        if (st.menu_open.load()) {
            capture = true;
        } else if (hit_button(x, y)) {
            capture = true;
            const bool open = !st.menu_open.load();
            st.menu_open.store(open);
            log::info("input: button tap -> menu %s", open ? "opened" : "closed");
        }
        g_gesture_captured = capture;
        if (capture && !g_logged_first_swallow.exchange(true)) {
            log::info("input: first swallowed touch (x=%.1f y=%.1f)", x, y);
        }
    }

    // Feed ImGui regardless of ownership so the menu tracks the pointer.
    using TouchType = ui::TouchEvent::Type;
    switch (action_code) {
        case kActionDown:
        case kActionPointerDown:
            ui::push_touch({TouchType::kDown, x, y});
            break;
        case kActionMove:
            ui::push_touch({TouchType::kMove, x, y});
            break;
        case kActionUp:
        case kActionPointerUp:
        case kActionCancel:
            ui::push_touch({TouchType::kUp, x, y});
            break;
        default:
            break;
    }

    const bool swallow = g_gesture_captured || st.menu_open.load();
    if (swallow) {
        write_i32(msg, off.action, kActionCancel);
    }

    if (action_code == kActionUp || action_code == kActionPointerUp ||
        action_code == kActionCancel) {
        g_gesture_captured = false;
    }
}

// ---- ByteHook route (primary) ----

using InitMotionEventFn = int32_t (*)(void* thiz, void* event, const void* msg);

int32_t proxy_bytehook(void* thiz, void* event, const void* msg) {
    BYTEHOOK_STACK_SCOPE();
    process_motion(msg);
    return BYTEHOOK_CALL_PREV(proxy_bytehook, thiz, event, msg);
}

// ---- ShadowHook route (fallback) ----

InitMotionEventFn g_shadow_orig = nullptr;

int32_t proxy_shadowhook(void* thiz, void* event, const void* msg) {
    process_motion(msg);
    return g_shadow_orig(thiz, event, msg);
}

bool install_shadowhook_fallback() {
    void* stub = shadowhook_hook_sym_name(kLibName, kSymbol,
                                          reinterpret_cast<void*>(&proxy_shadowhook),
                                          reinterpret_cast<void**>(&g_shadow_orig));
    if (!stub) {
        log::error("input: ShadowHook fallback failed: errno=%d (%s)",
                   shadowhook_get_errno(), shadowhook_to_errmsg(shadowhook_get_errno()));
        return false;
    }
    log::info("input: ShadowHook fallback hook installed for %s", kSymbol);
    return true;
}

void on_bytehook_task(bytehook_stub_t /*task_stub*/, int status_code,
                      const char* caller_path_name, const char* sym_name,
                      void* /*new_func*/, void* /*prev_func*/, void* /*arg*/) {
    if (status_code == BYTEHOOK_STATUS_CODE_OK) {
        log::info("input: ByteHook hook active (caller=%s sym=%s)", caller_path_name, sym_name);
    } else {
        log::warn("input: ByteHook hook failed: status=%d caller=%s sym=%s; "
                  "falling back to ShadowHook",
                  status_code, caller_path_name, sym_name);
        install_shadowhook_fallback();
    }
}

}  // namespace

bool install_input_hook() {
    bytehook_stub_t stub = bytehook_hook_single(
        kLibName, kLibName, kSymbol, reinterpret_cast<void*>(&proxy_bytehook),
        &on_bytehook_task, nullptr);
    if (!stub) {
        log::warn("input: bytehook_hook_single returned no stub; falling back to ShadowHook");
        return install_shadowhook_fallback();
    }
    log::info("input: ByteHook hook task queued for %s in %s", kSymbol, kLibName);
    return true;
}

}  // namespace noctis
