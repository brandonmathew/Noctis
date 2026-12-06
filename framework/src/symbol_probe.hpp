#pragma once

namespace noctis {

// Stage 1 diagnostic #2: reads the symbol tables of the device's own
// /system/lib64/libinput.so and /system/lib64/libandroid_runtime.so
// (the files are opened and parsed as ELF inside the host process) and
// logs every symbol whose name contains "InputConsumer" or
// "initializeMotionEvent" to noctis.log. This exists because
// shadowhook_hook_sym_name() failed with errno 18 (find-symbol) for
// InputConsumer::initializeMotionEvent on Android 17, and the log must
// show whether the symbol is exported under a different name, present
// only in the (stripped-at-load) symtab, or absent entirely — instead
// of guessing from a different Android version's source. Pure file
// reading: it installs nothing and changes no behavior. Whether this
// stays as a debug utility or is removed is a later call.
void probe_input_symbols();

}  // namespace noctis
