// Noctis Stage 1 probe library.
// Purpose: prove the scaffold builds and that a repackaged game loads the
// framework .so and runs its constructor. On load it writes a marker file
// into the host app's external files directory and logs to logcat under
// the tag NOCTIS. No hooks, no menu — that arrives later in Stage 1.
#include <android/log.h>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <pthread.h>
#include <unistd.h>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "NOCTIS", __VA_ARGS__)

static void* stage1_thread(void*) {
    // Give the app a moment to finish starting.
    sleep(2);

    // The process name of an Android app is its package name.
    char pkg[256] = {0};
    FILE* f = fopen("/proc/self/cmdline", "rb");
    if (f) {
        size_t n = fread(pkg, 1, sizeof(pkg) - 1, f);
        fclose(f);
        (void)n;
    }
    LOGI("stage1 probe loaded in process: %s", pkg[0] ? pkg : "(unknown)");

    if (pkg[0]) {
        char path[512];
        snprintf(path, sizeof(path),
                 "/sdcard/Android/data/%s/files/noctis_stage1.txt", pkg);
        FILE* out = fopen(path, "w");
        if (out) {
            time_t t = time(nullptr);
            fprintf(out, "Noctis stage 1 probe loaded OK\npackage: %s\ntime: %s",
                    pkg, ctime(&t));
            fclose(out);
            LOGI("marker file written: %s", path);
        } else {
            LOGI("could not write marker file at %s", path);
        }
    }
    return nullptr;
}

__attribute__((constructor))
static void noctis_stage1_init() {
    LOGI("stage1 probe constructor running");
    pthread_t th;
    if (pthread_create(&th, nullptr, stage1_thread, nullptr) == 0) {
        pthread_detach(th);
    }
}
