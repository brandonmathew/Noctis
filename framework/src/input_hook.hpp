#pragma once

namespace noctis {

// State of the motion-event hook on
// android::InputConsumer::initializeMotionEvent in libinput.so, as known
// at the moment install_input_hook() returns.
//
// ByteHook reports hook outcomes asynchronously through its task
// callback (bytehook_hook_single() returning a stub only proves the task
// object was created — bytehook.c), so "task created" and "hook active"
// are different states and are kept apart here. The callback's own log
// line remains the definitive outcome whenever it arrives; this status
// is the snapshot the init summary prints.
enum class InputHookStatus {
    // ByteHook's callback reported BYTEHOOK_STATUS_CODE_OK: the PLT
    // hook is live.
    kActiveByteHook,
    // The ShadowHook inline hook is live instead of ByteHook. Reached
    // when ByteHook reported an error, when no ByteHook task could be
    // created, or when ByteHook had reported nothing by the end of
    // install_input_hook() — in that last case the pending task is
    // stood down with bytehook_unhook() first, so it can never be
    // applied on top of the inline hook later.
    kActiveShadowHook,
    // A ByteHook task was created but its callback has not reported an
    // outcome yet: the hook is NOT active at this point.
    // install_input_hook() no longer returns this state — since the
    // fix that stands a pending task down and installs the ShadowHook
    // hook instead, the pending state is resolved inside the install
    // call. The value is kept so the status vocabulary (and its log
    // text) stays stable.
    kPending,
    // ByteHook reported an error and the ShadowHook fallback failed too
    // (or no task could be created and the fallback failed): no input
    // hook is active.
    kFailed,
};

InputHookStatus install_input_hook();

// Short human-readable form of an InputHookStatus, for the init summary.
const char* input_hook_status_text(InputHookStatus status);

}  // namespace noctis
