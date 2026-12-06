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
    // The ByteHook route failed (or no task could be created) and the
    // ShadowHook inline-hook fallback is live instead.
    kActiveShadowHook,
    // A ByteHook task was created but its callback has not reported an
    // outcome yet: the hook is NOT active at this point. ByteHook
    // applies it once libinput.so is loaded/processed, and the callback
    // logs the outcome then.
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
