// Framework startup (plan §2 / Q36): fully automatic. The library
// constructor spawns the init thread, which:
//   1. starts the file logger,
//   2. initializes ShadowHook and ByteHook,
//   3. waits for libil2cpp.so to appear in the process (the "engine
//      ready" point — the Unity layer builds on this in Stage 2),
//   4. installs the render hook (eglSwapBuffers) and the input hook
//      (InputConsumer), bringing up the menu.
// Repackaging only has to get libnoctis.so loaded (Stage 0 proved the
// noctis.Loader dex path for Bullet Force).

#include <cstdio>
#include <cstring>
#include <pthread.h>
#include <unistd.h>

#include "bytehook.h"
#include "shadowhook.h"

#include "input_hook.hpp"
#include "render_hook.hpp"
#include "noctis/logger.hpp"
#include "noctis/noctis.hpp"

namespace noctis {
namespace {

bool wait_for_il2cpp() {
    // Up to ~120 s: a cold-starting game maps libil2cpp.so within the
    // first seconds, but a slow first launch should not stall the menu.
    for (int i = 0; i < 600; ++i) {
        FILE* f = fopen("/proc/self/maps", "r");
        if (f) {
            char line[512];
            bool found = false;
            while (fgets(line, sizeof(line), f)) {
                if (strstr(line, "libil2cpp.so")) {
                    found = true;
                    break;
                }
            }
            fclose(f);
            if (found) return true;
        }
        usleep(200 * 1000);
    }
    return false;
}

void* init_thread(void*) {
    log::init();
    log::info("Noctis v%s init — Stage 1 core skeleton", NOCTIS_VERSION_STRING);
    log::info("init: package=%s", log::package_name().c_str());

    const int sh_rc = shadowhook_init(SHADOWHOOK_MODE_UNIQUE, false);
    log::info("init: shadowhook_init -> %d (version %s)", sh_rc, shadowhook_get_version());

    const int bh_rc = bytehook_init(BYTEHOOK_MODE_AUTOMATIC, false);
    log::info("init: bytehook_init -> %d (version %s)", bh_rc, bytehook_get_version());

    if (wait_for_il2cpp()) {
        log::info("engine ready: libil2cpp.so detected");
    } else {
        log::warn("engine: libil2cpp.so not seen after 120s; continuing without it "
                  "(Unity layer arrives in Stage 2)");
    }

    install_render_hook();
    install_input_hook();

    log::info("init: complete");
    return nullptr;
}

}  // namespace
}  // namespace noctis

__attribute__((constructor)) static void noctis_constructor() {
    pthread_t th;
    if (pthread_create(&th, nullptr, &noctis::init_thread, nullptr) == 0) {
        pthread_detach(th);
    }
}
