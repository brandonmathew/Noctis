#pragma once

namespace noctis {

// Installs the motion-event hook on android::InputConsumer in libinput.so
// (ByteHook PLT hook, with a ShadowHook inline hook on the same symbol as
// fallback if the PLT route reports an error). Logs the outcome; returns
// true if the primary (ByteHook) hook task was accepted.
bool install_input_hook();

}  // namespace noctis
