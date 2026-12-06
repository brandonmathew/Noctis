#pragma once

namespace noctis {

// State of the input hook on android::InputConsumer::consume in
// libinput.so, as known when install_input_hook() returns. Since
// fix #4 the hook is a single ShadowHook inline hook (the
// initializeMotionEvent target of the earlier design does not exist
// on Android 17, and with it went the ByteHook PLT route), so the
// state is final when install returns: the hook is either live or
// it is not. Degrade modes that still feed/swallow differently
// (inert pass-through, observe-only) are reported through the log
// lines from install, not through this status.
enum class InputHookStatus {
    // The ShadowHook inline hook on InputConsumer::consume is live.
    kActiveShadowHook,
    // shadowhook_hook_sym_name failed: no input hook is active.
    kFailed,
};

InputHookStatus install_input_hook();

// Short human-readable form of an InputHookStatus, for the init summary.
const char* input_hook_status_text(InputHookStatus status);

}  // namespace noctis
