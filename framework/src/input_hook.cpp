// Input hook (plan §4 / Q8): intercept motion events where the game's
// input pipeline builds them — android::InputConsumer::initializeMotionEvent
// in libinput.so.
//
// Primary route: ByteHook PLT hook on libinput.so's own PLT slot for the
// symbol. Fallback (plan §4 names ShadowHook for this symbol): an inline
// hook on the same symbol, installed with ShadowHook. Exactly one route
// is ever live; which one is decided by the route-state machine below:
//
//   - ByteHook's callback reports OK first        -> ByteHook route live.
//   - ByteHook's callback reports an error        -> the callback claims
//     the ShadowHook route and installs the inline hook.
//   - ByteHook has reported NOTHING by the time install_input_hook()
//     finishes (the task pends forever — seen on device: the task was
//     created, its callback never fired, and no input event ever
//     arrived) -> install_input_hook() claims the ShadowHook route,
//     stands the ByteHook task down with bytehook_unhook(), and installs
//     the inline hook itself.
//   - bytehook_hook_single() returns no stub      -> no task, no
//     callback will ever come; install the inline hook directly.
//
// Standing the task down is what makes "pending forever" safe to
// abandon: bytehook_unhook() removes the task from ByteHook's task
// manager, un-applies the PLT hook if the load monitor had applied it
// in a race window, and destroys the task (bytehook.c), so after it
// returns the callback can never fire for that task again. The unhook
// is only ever called from the install thread, never from the task
// callback: the callback can run under ByteHook's task-manager read
// lock (bh_task_manager_hook_elf), while bytehook_unhook() takes the
// write lock and destroys the task being iterated — calling it from
// the callback would deadlock / use-after-free. A callback that fires
// after the ShadowHook route was claimed therefore only records and
// logs; the install thread's unhook is what removes its PLT hook.
//
// ByteHook outcome semantics (vendored bytehook.c / bh_task_manager.c):
// bytehook_hook_single() returning a stub only proves the task object was
// created. The outcome arrives through the task callback — synchronously
// during the call if the monitor setup fails or libinput.so is already
// loaded, or later, when libinput.so gets loaded and the load monitor
// applies the task. Until the callback reports BYTEHOOK_STATUS_CODE_OK
// the hook is NOT active. One failure worth naming: status
// BYTEHOOK_STATUS_CODE_INITERR_DLMTR means ByteHook's library-load
// monitor could not be set up (on arm64 it registers its dl-init/fini
// callbacks through ShadowHook), and bh_task_manager_hook() then returns
// WITHOUT calling bh_task_hook() — the hook was never attempted and,
// the monitor being dead, will not be applied later either.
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
#include <time.h>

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

// Names for ByteHook's status codes (bytehook.h), so the log states what
// a numeric code actually means.
const char* bytehook_status_name(int status) {
    switch (status) {
        case BYTEHOOK_STATUS_CODE_OK: return "OK";
        case BYTEHOOK_STATUS_CODE_UNINIT: return "UNINIT";
        case BYTEHOOK_STATUS_CODE_INITERR_INVALID_ARG: return "INITERR_INVALID_ARG";
        case BYTEHOOK_STATUS_CODE_INITERR_SYM: return "INITERR_SYM";
        case BYTEHOOK_STATUS_CODE_INITERR_TASK: return "INITERR_TASK";
        case BYTEHOOK_STATUS_CODE_INITERR_HOOK: return "INITERR_HOOK";
        case BYTEHOOK_STATUS_CODE_INITERR_ELF: return "INITERR_ELF";
        case BYTEHOOK_STATUS_CODE_INITERR_ELF_REFR: return "INITERR_ELF_REFR";
        case BYTEHOOK_STATUS_CODE_INITERR_TRAMPO: return "INITERR_TRAMPO";
        case BYTEHOOK_STATUS_CODE_INITERR_SIG: return "INITERR_SIG";
        case BYTEHOOK_STATUS_CODE_INITERR_DLMTR: return "INITERR_DLMTR";
        case BYTEHOOK_STATUS_CODE_INVALID_ARG: return "INVALID_ARG";
        case BYTEHOOK_STATUS_CODE_UNMATCH_ORIG_FUNC: return "UNMATCH_ORIG_FUNC";
        case BYTEHOOK_STATUS_CODE_NOSYM: return "NOSYM";
        case BYTEHOOK_STATUS_CODE_GET_PROT: return "GET_PROT";
        case BYTEHOOK_STATUS_CODE_SET_PROT: return "SET_PROT";
        case BYTEHOOK_STATUS_CODE_SET_GOT: return "SET_GOT";
        case BYTEHOOK_STATUS_CODE_NEW_TRAMPO: return "NEW_TRAMPO";
        case BYTEHOOK_STATUS_CODE_APPEND_TRAMPO: return "APPEND_TRAMPO";
        case BYTEHOOK_STATUS_CODE_GOT_VERIFY: return "GOT_VERIFY";
        case BYTEHOOK_STATUS_CODE_REPEATED_FUNC: return "REPEATED_FUNC";
        case BYTEHOOK_STATUS_CODE_READ_ELF: return "READ_ELF";
        case BYTEHOOK_STATUS_CODE_CFI_HOOK_FAILED: return "CFI_HOOK_FAILED";
        case BYTEHOOK_STATUS_CODE_ORIG_ADDR: return "ORIG_ADDR";
        case BYTEHOOK_STATUS_CODE_INITERR_CFI: return "INITERR_CFI";
        case BYTEHOOK_STATUS_CODE_IGNORE: return "IGNORE";
        case BYTEHOOK_STATUS_CODE_INITERR_SAFE: return "INITERR_SAFE";
        case BYTEHOOK_STATUS_CODE_INITERR_HUB: return "INITERR_HUB";
        case BYTEHOOK_STATUS_CODE_OOM: return "OOM";
        case BYTEHOOK_STATUS_CODE_DUP: return "DUP";
        default: return "UNKNOWN";
    }
}

// Outcome reported by ByteHook's task callback; -1 while no outcome has
// been reported. The callback can fire synchronously inside
// bytehook_hook_single() or later from ByteHook's load monitor.
std::atomic<int> g_bytehook_status{-1};
// Set when the ShadowHook inline hook is live (installed by whichever
// side won the route claim and completed the install).
std::atomic<bool> g_fallback_active{false};

// ---- Route arbitration ----
//
// Which hook route owns initializeMotionEvent. Transitions out of
// kUndecided happen exactly once, by compare-exchange, so two sides
// (the task callback on ByteHook's monitor thread, and
// install_input_hook() on the init thread) can never both install a
// hook. The winner of the ShadowHook claim owns installing the inline
// hook and finishes by setting g_fallback_active (success) or moving
// the state to kFailed.
enum class RouteState { kUndecided, kByteHookLive, kShadowHookLive, kFailed };
std::atomic<RouteState> g_route{RouteState::kUndecided};

// Claims the ShadowHook route for the caller. Returns true only for the
// one caller that wins the claim; every other caller must install
// nothing.
bool claim_shadowhook_route() {
    RouteState expected = RouteState::kUndecided;
    return g_route.compare_exchange_strong(expected, RouteState::kShadowHookLive);
}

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

// Installs the ShadowHook inline hook. Callers must already hold the
// ShadowHook route claim (claim_shadowhook_route()); this is the only
// place the inline hook is created, and the claim guarantees it runs
// at most once.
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
    g_bytehook_status.store(status_code);
    if (status_code == BYTEHOOK_STATUS_CODE_OK) {
        RouteState expected = RouteState::kUndecided;
        if (g_route.compare_exchange_strong(expected, RouteState::kByteHookLive)) {
            log::info("input: ByteHook hook active (caller=%s sym=%s)", caller_path_name, sym_name);
        } else {
            // The ShadowHook route was already claimed (install_input_hook
            // is standing this task down, or the claim raced us). Do NOT
            // unhook from here: this callback can run under ByteHook's
            // task-manager read lock, and bytehook_unhook() takes the
            // write lock and destroys the task being iterated. The
            // install thread's bytehook_unhook() un-applies the PLT hook
            // this callback just reported, so ShadowHook remains the
            // only live route.
            log::warn("input: ByteHook reported active after the ShadowHook route "
                      "was claimed; the task is being stood down and ShadowHook "
                      "stays the live route");
        }
        return;
    }
    log::warn("input: ByteHook hook NOT active: status=%d (%s) caller=%s sym=%s",
              status_code, bytehook_status_name(status_code), caller_path_name, sym_name);
    if (status_code == BYTEHOOK_STATUS_CODE_INITERR_DLMTR) {
        // bh_task_manager.c: when the load-monitor setup fails, the task
        // callback fires with INITERR_DLMTR before bh_task_hook() is ever
        // called — this hook was not attempted, and with the monitor down
        // it will not be applied when libinput.so loads either.
        log::warn("input: INITERR_DLMTR means ByteHook's library-load monitor "
                  "could not be set up, so the hook was never attempted");
    }
    if (claim_shadowhook_route()) {
        log::info("input: falling back to ShadowHook (ByteHook status=%d (%s))",
                  status_code, bytehook_status_name(status_code));
        if (install_shadowhook_fallback()) {
            g_fallback_active.store(true);
        } else {
            g_route.store(RouteState::kFailed);
        }
    } else {
        // Another side already decided the route (e.g. install_input_hook
        // claimed ShadowHook after this task pended); installing a second
        // hook here would stack two hooks on the same function.
        log::info("input: ByteHook error noted, but the input route is already "
                  "decided; not installing a second hook");
    }
}

// Derives the final status once the ShadowHook route has been claimed
// by the task callback. The claim is published before the callback
// installs the inline hook on ByteHook's monitor thread, so the
// outcome (g_fallback_active, or kFailed) can land a moment after the
// claim becomes visible here; wait briefly for it rather than report
// a state that is about to change.
InputHookStatus shadowhook_outcome() {
    for (int i = 0; i < 200; ++i) {
        if (g_fallback_active.load()) return InputHookStatus::kActiveShadowHook;
        if (g_route.load() == RouteState::kFailed) return InputHookStatus::kFailed;
        if (g_route.load() != RouteState::kShadowHookLive) break;
        const struct timespec ts {0, 1000000};  // 1 ms
        nanosleep(&ts, nullptr);
    }
    return g_fallback_active.load() ? InputHookStatus::kActiveShadowHook
                                    : InputHookStatus::kFailed;
}

}  // namespace

const char* input_hook_status_text(InputHookStatus status) {
    switch (status) {
        case InputHookStatus::kActiveByteHook: return "active (ByteHook)";
        case InputHookStatus::kActiveShadowHook: return "active (ShadowHook)";
        case InputHookStatus::kPending:
            return "pending (ByteHook task created, hook not yet active)";
        case InputHookStatus::kFailed: return "FAILED (no input hook active)";
    }
    return "unknown";
}

InputHookStatus install_input_hook() {
    bytehook_stub_t stub = bytehook_hook_single(
        kLibName, kLibName, kSymbol, reinterpret_cast<void*>(&proxy_bytehook),
        &on_bytehook_task, nullptr);
    if (!stub) {
        // bytehook.c: hook_single returns NULL only when ByteHook is not
        // initialized or the task could not be created. No task exists,
        // so no callback will ever report and the ShadowHook claim below
        // is uncontended — go straight to the inline hook.
        log::warn("input: bytehook_hook_single returned no stub (ByteHook not "
                  "initialized or task creation failed); falling back to ShadowHook");
        (void)claim_shadowhook_route();
        if (install_shadowhook_fallback()) {
            g_fallback_active.store(true);
            return InputHookStatus::kActiveShadowHook;
        }
        g_route.store(RouteState::kFailed);
        return InputHookStatus::kFailed;
    }
    // The stub proves only that the task was created. The callback may
    // already have reported synchronously during the call above (it did
    // in Brandon's tests: the failure lines precede this point in the
    // log), or it may report later, when libinput.so is processed.
    const int bh_status = g_bytehook_status.load();
    if (bh_status == BYTEHOOK_STATUS_CODE_OK) {
        return InputHookStatus::kActiveByteHook;
    }
    if (bh_status >= 0) {
        // The callback already reported an error and already arbitrated
        // the ShadowHook fallback; its outcome decides the state.
        return shadowhook_outcome();
    }
    // No outcome reported: the task is pending, and on device it pended
    // forever (no callback, no input events). Do not leave the framework
    // without an input hook: claim the ShadowHook route, stand the
    // ByteHook task down so it can never be applied on top of the inline
    // hook later, and install the inline hook. bytehook_unhook() also
    // un-applies the PLT hook if ByteHook's load monitor applied it in
    // the race window before the claim, so exactly one route is live
    // when this returns.
    if (claim_shadowhook_route()) {
        log::info("input: ByteHook did not report the hook active during install; "
                  "standing its task down and installing the ShadowHook inline hook");
        const int unhook_rc = bytehook_unhook(stub);
        log::info("input: bytehook_unhook(pending task) -> %d (%s)",
                  unhook_rc, bytehook_status_name(unhook_rc));
        if (install_shadowhook_fallback()) {
            g_fallback_active.store(true);
            return InputHookStatus::kActiveShadowHook;
        }
        g_route.store(RouteState::kFailed);
        return InputHookStatus::kFailed;
    }
    // The callback decided the route concurrently while the task was
    // being stood down (only possible on ByteHook's monitor thread).
    if (g_route.load() == RouteState::kByteHookLive) {
        return InputHookStatus::kActiveByteHook;
    }
    return shadowhook_outcome();
}

}  // namespace noctis
