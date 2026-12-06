// Input hook (plan §4 / Q8, revised by fix #4): intercept motion events
// where the game's input pipeline hands them to the app —
// android::InputConsumer::consume() in libinput.so, hooked inline with
// ShadowHook.
//
// Why consume(): the original target,
// InputConsumer::initializeMotionEvent, does not exist on Android 17.
// The Stage 1 symbol probe read the device's own libinput.so
// (Galaxy SM-S931U, Android 17): 2,977 dynsym entries, no symtab, and
// none of the 57 InputConsumer matches is initializeMotionEvent; no
// library imports it either (libandroid_runtime.so's undefined
// InputConsumer symbols do not include it), which is also why the
// ByteHook PLT route could never activate — there is no PLT slot for
// a symbol nobody imports. What libandroid_runtime.so does import,
// and what every input event the app receives is produced through,
// is consume():
//   status_t consume(InputEventFactoryInterface*, bool, int64_t,
//                    uint32_t*, InputEvent**)
// proven defined + exported in the device's libinput.so dynsym
// (value 0x20cdbc). The ByteHook task route and the
// initializeMotionEvent fallback machinery are gone with the symbol
// they targeted; ByteHook itself stays initialized in init.cpp for
// future PLT work, it just no longer carries the input hook.
//
// How interception works at this point: consume() builds the event,
// so the proxy calls the original FIRST and inspects the result. For
// a successful call whose out-event is a motion event, the proxy
// reads the action and pointer-0 coordinates from the built
// MotionEvent, runs the same capture decision as always (capture
// starts on ACTION_DOWN when the menu is open or the tap lands on
// the floating button, and persists for the rest of that gesture;
// button taps toggle the menu), feeds the event to ImGui's queue
// regardless of ownership, and — if the gesture is captured —
// rewrites the event's action to AMOTION_EVENT_ACTION_CANCEL via
// MotionEvent::setAction before returning, so the caller (and
// therefore the game) receives a cancellation instead of the touch.
// Non-motion events and failed/null results pass through untouched.
//
// Symbol discipline: every InputEvent/MotionEvent method used here
// is resolved at install time from libinput.so by its mangled name
// (dlopen/dlsym) and logged as resolved or NOT resolved — nothing is
// called through a guessed offset. Degrade modes, all logged:
//   - getType / getAction / a coordinate pair (getRawX/getRawY,
//     falling back to getX/getY) unresolved -> the hook still
//     installs but is inert: events pass through unexamined.
//   - MotionEvent::setAction unresolved -> observe-only mode: events
//     are fed to ImGui and capture decisions are made and logged,
//     but no event is ever rewritten, so nothing is swallowed.

#include "input_hook.hpp"

#include <android/input.h>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <dlfcn.h>

#include "shadowhook.h"

#include "noctis/logger.hpp"
#include "noctis/ui_state.hpp"

namespace noctis {
namespace {

constexpr const char* kLibName = "libinput.so";

// android::InputConsumer::consume(android::InputEventFactoryInterface*,
//     bool, long, unsigned int*, android::InputEvent**)
constexpr const char* kConsumeSymbol =
    "_ZN7android13InputConsumer7consumeEPNS_26InputEventFactoryInterfaceEblPjPPNS_10InputEventE";

// android::InputEvent / android::MotionEvent methods, resolved at
// install time (see the header comment). Lengths verified by
// demangling each name back to its intended signature.
constexpr const char* kSymGetType = "_ZNK7android10InputEvent7getTypeEv";
constexpr const char* kSymGetAction = "_ZNK7android11MotionEvent9getActionEv";
constexpr const char* kSymGetRawX = "_ZNK7android11MotionEvent7getRawXEm";
constexpr const char* kSymGetRawY = "_ZNK7android11MotionEvent7getRawYEm";
constexpr const char* kSymGetX = "_ZNK7android11MotionEvent4getXEm";
constexpr const char* kSymGetY = "_ZNK7android11MotionEvent4getYEm";
constexpr const char* kSymGetPointerCount = "_ZNK7android11MotionEvent15getPointerCountEv";
constexpr const char* kSymSetAction = "_ZN7android11MotionEvent9setActionEi";

using ConsumeFn = int32_t (*)(void* thiz, void* factory, bool consume_batches,
                              int64_t frame_time, uint32_t* out_seq, void** out_event);
using GetTypeFn = int32_t (*)(const void* event);
using GetActionFn = int32_t (*)(const void* event);
using GetCoordFn = float (*)(const void* event, size_t pointer_index);
using GetPointerCountFn = size_t (*)(const void* event);
using SetActionFn = void (*)(void* event, int32_t action);

ConsumeFn g_orig_consume = nullptr;
GetTypeFn g_get_type = nullptr;
GetActionFn g_get_action = nullptr;
GetCoordFn g_get_x = nullptr;  // raw pair preferred, view pair as fallback
GetCoordFn g_get_y = nullptr;
GetPointerCountFn g_get_pointer_count = nullptr;  // optional: log enrichment only
SetActionFn g_set_action = nullptr;

// True when the methods needed to examine events resolved (type,
// action, one coordinate pair). False -> the proxy is a pass-through.
bool g_feed_ok = false;
// True when setAction resolved. False -> observe-only (no rewriting).
bool g_can_swallow = false;

void* resolve_one(void* handle, const char* name) {
    dlerror();  // clear any stale error before dlsym
    void* addr = dlsym(handle, name);
    if (addr) {
        log::info("input: resolved %s!%s", kLibName, name);
    } else {
        log::warn("input: NOT resolved: %s!%s", kLibName, name);
    }
    return addr;
}

// Resolves every InputEvent/MotionEvent method the proxy uses and
// publishes the degrade-mode flags. Runs once, at install time,
// before the hook is placed, so the resolution lines precede the
// hook result in the log.
void resolve_event_methods() {
    void* handle = dlopen(kLibName, RTLD_NOW | RTLD_NOLOAD);
    if (!handle) handle = dlopen(kLibName, RTLD_NOW);
    if (!handle) {
        log::error("input: dlopen(%s) failed: %s", kLibName, dlerror());
        return;
    }

    g_get_type = reinterpret_cast<GetTypeFn>(resolve_one(handle, kSymGetType));
    g_get_action = reinterpret_cast<GetActionFn>(resolve_one(handle, kSymGetAction));

    auto* raw_x = reinterpret_cast<GetCoordFn>(resolve_one(handle, kSymGetRawX));
    auto* raw_y = reinterpret_cast<GetCoordFn>(resolve_one(handle, kSymGetRawY));
    if (raw_x && raw_y) {
        g_get_x = raw_x;
        g_get_y = raw_y;
        log::info("input: coordinates: getRawX/getRawY (raw/display space)");
    } else {
        auto* view_x = reinterpret_cast<GetCoordFn>(resolve_one(handle, kSymGetX));
        auto* view_y = reinterpret_cast<GetCoordFn>(resolve_one(handle, kSymGetY));
        if (view_x && view_y) {
            g_get_x = view_x;
            g_get_y = view_y;
            log::info("input: coordinates: getX/getY (window space; raw pair unavailable)");
        }
    }

    g_get_pointer_count =
        reinterpret_cast<GetPointerCountFn>(resolve_one(handle, kSymGetPointerCount));
    g_set_action = reinterpret_cast<SetActionFn>(resolve_one(handle, kSymSetAction));

    g_feed_ok = g_get_type && g_get_action && g_get_x && g_get_y;
    g_can_swallow = g_set_action != nullptr;
    if (!g_feed_ok) {
        log::error("input: event accessors incomplete; hook will pass events "
                   "through unexamined");
    } else if (!g_can_swallow) {
        log::warn("input: MotionEvent::setAction unresolved; running "
                  "observe-only (events fed to ImGui, nothing swallowed)");
    }
}

bool hit_button(float x, float y) {
    auto& st = ui::state();
    float r = st.button_r.load();
    if (r <= 0.0f) return false;
    float dx = x - st.button_cx.load();
    float dy = y - st.button_cy.load();
    return dx * dx + dy * dy <= r * r;
}

// Capture state of the gesture currently in flight. consume() for the
// game's InputConsumer is called on the game's single input thread,
// so this needs no lock (same reasoning as the previous design).
bool g_gesture_captured = false;
std::atomic<bool> g_logged_first_event{false};
std::atomic<bool> g_logged_first_swallow{false};
std::atomic<bool> g_logged_first_unswallowed{false};

// Runs the capture decision for one built motion event, feeds ImGui's
// queue, and rewrites the event's action to CANCEL when the framework
// owns the gesture (and rewriting is available). Called from the
// proxy after the original consume() produced the event.
void process_motion_event(void* event, int32_t action, float x, float y) {
    const int32_t action_code = action & AMOTION_EVENT_ACTION_MASK;

    if (!g_logged_first_event.exchange(true)) {
        if (g_get_pointer_count) {
            log::info("input: first motion event: action=%d pointers=%zu x=%.1f y=%.1f",
                      action, g_get_pointer_count(event), x, y);
        } else {
            log::info("input: first motion event: action=%d x=%.1f y=%.1f", action, x, y);
        }
    }

    auto& st = ui::state();

    if (action_code == AMOTION_EVENT_ACTION_DOWN) {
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
    }

    // Feed ImGui regardless of ownership so the menu tracks the pointer.
    using TouchType = ui::TouchEvent::Type;
    switch (action_code) {
        case AMOTION_EVENT_ACTION_DOWN:
        case AMOTION_EVENT_ACTION_POINTER_DOWN:
            ui::push_touch({TouchType::kDown, x, y});
            break;
        case AMOTION_EVENT_ACTION_MOVE:
            ui::push_touch({TouchType::kMove, x, y});
            break;
        case AMOTION_EVENT_ACTION_UP:
        case AMOTION_EVENT_ACTION_POINTER_UP:
        case AMOTION_EVENT_ACTION_CANCEL:
            ui::push_touch({TouchType::kUp, x, y});
            break;
        default:
            break;
    }

    const bool captured = g_gesture_captured || st.menu_open.load();
    if (captured && g_can_swallow) {
        g_set_action(event, AMOTION_EVENT_ACTION_CANCEL);
        if (!g_logged_first_swallow.exchange(true)) {
            log::info("input: first swallowed touch (x=%.1f y=%.1f)", x, y);
        }
    } else if (captured && !g_logged_first_unswallowed.exchange(true)) {
        log::info("input: first captured gesture NOT swallowed (observe-only: "
                  "MotionEvent::setAction unresolved)");
    }

    if (action_code == AMOTION_EVENT_ACTION_UP ||
        action_code == AMOTION_EVENT_ACTION_POINTER_UP ||
        action_code == AMOTION_EVENT_ACTION_CANCEL) {
        g_gesture_captured = false;
    }
}

int32_t proxy_consume(void* thiz, void* factory, bool consume_batches,
                      int64_t frame_time, uint32_t* out_seq, void** out_event) {
    const int32_t rc = g_orig_consume(thiz, factory, consume_batches, frame_time,
                                      out_seq, out_event);
    if (rc != 0 || !g_feed_ok || !out_event || !*out_event) return rc;

    void* event = *out_event;
    if (g_get_type(event) != AINPUT_EVENT_TYPE_MOTION) return rc;

    const int32_t action = g_get_action(event);
    const float x = g_get_x(event, 0);
    const float y = g_get_y(event, 0);
    process_motion_event(event, action, x, y);
    return rc;
}

}  // namespace

const char* input_hook_status_text(InputHookStatus status) {
    switch (status) {
        case InputHookStatus::kActiveShadowHook: return "active (ShadowHook)";
        case InputHookStatus::kFailed: return "FAILED (no input hook active)";
    }
    return "unknown";
}

InputHookStatus install_input_hook() {
    resolve_event_methods();

    void* stub = shadowhook_hook_sym_name(
        kLibName, kConsumeSymbol, reinterpret_cast<void*>(&proxy_consume),
        reinterpret_cast<void**>(&g_orig_consume));
    if (!stub) {
        const int err = shadowhook_get_errno();
        log::error("input: shadowhook_hook_sym_name(consume) failed: errno=%d (%s)",
                   err, shadowhook_to_errmsg(err));
        return InputHookStatus::kFailed;
    }
    log::info("input: ShadowHook hook installed for %s", kConsumeSymbol);
    return InputHookStatus::kActiveShadowHook;
}

}  // namespace noctis
