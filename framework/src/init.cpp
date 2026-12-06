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

#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <pthread.h>
#include <string>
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

// Diagnostic (Stage 1): writes ShadowHook's operation records into the
// file log, one log line per record line. Recordable mode is enabled
// before shadowhook_init() below (shadowhook_set_recordable is a plain
// flag in sh_recorder.c, consulted when each operation is recorded).
// shadowhook_get_records() returns a caller-owned buffer (free()), or
// NULL when recordable mode is off or nothing has been recorded yet.
void dump_shadowhook_records(const char* when) {
    char* records = shadowhook_get_records(SHADOWHOOK_RECORD_ITEM_ALL);
    if (records == nullptr || records[0] == '\0') {
        log::info("diag: shadowhook records (%s): none", when);
        free(records);
        return;
    }
    log::info("diag: shadowhook records (%s): begin", when);
    const char* p = records;
    while (*p != '\0') {
        const char* eol = strchr(p, '\n');
        if (eol == nullptr) {
            log::info("diag: %s", p);
            break;
        }
        if (eol != p) {
            const std::string line(p, static_cast<size_t>(eol - p));
            log::info("diag: %s", line.c_str());
        }
        p = eol + 1;
    }
    log::info("diag: shadowhook records (%s): end", when);
    free(records);
}

void* init_thread(void*) {
    log::init();
    log::info("Noctis v%s init — Stage 1 core skeleton", NOCTIS_VERSION_STRING);
    log::info("init: package=%s", log::package_name().c_str());

    // Diagnostic build: recordable mode on before any ShadowHook
    // operation, and debuggable=true so ShadowHook keeps its internal
    // detail. The records are dumped to noctis.log after init and after
    // each hook install attempt (Brandon has no logcat — file only).
    shadowhook_set_recordable(true);
    const int sh_rc = shadowhook_init(SHADOWHOOK_MODE_UNIQUE, true);
    if (sh_rc != SHADOWHOOK_ERRNO_OK) {
        log::error("init: shadowhook_init -> %d (version %s)", sh_rc,
                   shadowhook_get_version());
        const int sh_init_err = shadowhook_get_init_errno();
        log::error("init: shadowhook init errno: %d (%s)", sh_init_err,
                   shadowhook_to_errmsg(sh_init_err));
    } else {
        log::info("init: shadowhook_init -> %d (version %s)", sh_rc,
                  shadowhook_get_version());
    }
    dump_shadowhook_records("after shadowhook_init");

    // ByteHook debug output goes to logcat only (bh_log.h routes every
    // BH_LOG_* macro to __android_log_print), so it cannot reach
    // noctis.log; it is enabled anyway for completeness. The AUTOMATIC /
    // MANUAL pair is an experiment: both return codes are logged so the
    // next phone test shows what each mode reports.
    const int bh_rc = bytehook_init(BYTEHOOK_MODE_AUTOMATIC, true);
    bytehook_set_debug(true);
    int bh_manual_rc = -1;
    if (bh_rc != BYTEHOOK_STATUS_CODE_OK) {
        log::error("init: bytehook_init(AUTOMATIC) -> %d (version %s)", bh_rc,
                   bytehook_get_version());
        bh_manual_rc = bytehook_init(BYTEHOOK_MODE_MANUAL, true);
        if (bh_manual_rc != BYTEHOOK_STATUS_CODE_OK) {
            log::error("init: bytehook_init(MANUAL, after AUTOMATIC failed) -> %d",
                       bh_manual_rc);
        } else {
            log::info("init: bytehook_init(MANUAL, after AUTOMATIC failed) -> %d",
                      bh_manual_rc);
        }
    } else {
        log::info("init: bytehook_init(AUTOMATIC) -> %d (version %s)", bh_rc,
                  bytehook_get_version());
    }

    if (wait_for_il2cpp()) {
        log::info("engine ready: libil2cpp.so detected");
    } else {
        log::warn("engine: libil2cpp.so not seen after 120s; continuing without it "
                  "(Unity layer arrives in Stage 2)");
    }

    const bool render_ok = install_render_hook();
    dump_shadowhook_records("after eglSwapBuffers hook attempt");
    const bool input_ok = install_input_hook();
    dump_shadowhook_records("after input hook install");

    log::info("init: complete (diagnostic)");
    log::info("init: summary: shadowhook: %d, bytehook: %d, render hook: %s, "
              "input hook: %s",
              sh_rc, bh_rc, render_ok ? "installed" : "FAILED",
              input_ok ? "installed" : "FAILED");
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
