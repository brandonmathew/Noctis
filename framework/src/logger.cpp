#include "noctis/logger.hpp"

#include <android/log.h>
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <mutex>

namespace noctis::log {
namespace {

constexpr const char* kLogTag = "NOCTIS";

std::mutex g_mutex;
FILE* g_file = nullptr;
std::string g_file_path;
std::string g_package;
bool g_initialized = false;

std::string read_package_name() {
    // The process name of an Android app is its package name.
    char buf[256] = {0};
    FILE* f = fopen("/proc/self/cmdline", "rb");
    if (f) {
        size_t n = fread(buf, 1, sizeof(buf) - 1, f);
        (void)n;
        fclose(f);
    }
    return std::string(buf);
}

void write_line(const char* level, const char* fmt, va_list args) {
    char msg[1024];
    vsnprintf(msg, sizeof(msg), fmt, args);

    // Wall-clock prefix: HH:MM:SS.mmm
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    struct tm tmv;
    localtime_r(&ts.tv_sec, &tmv);
    char prefix[32];
    snprintf(prefix, sizeof(prefix), "%02d:%02d:%02d.%03ld",
             tmv.tm_hour, tmv.tm_min, tmv.tm_sec, ts.tv_nsec / 1000000L);

    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file) {
        fprintf(g_file, "[%s] %s %s\n", prefix, level, msg);
        fflush(g_file);
    }
}

void logv(int prio, const char* level, const char* fmt, va_list args) {
    va_list copy;
    va_copy(copy, args);
    __android_log_vprint(prio, kLogTag, fmt, copy);
    va_end(copy);
    write_line(level, fmt, args);
}

}  // namespace

void init() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_initialized) return;
    g_initialized = true;

    g_package = read_package_name();
    if (!g_package.empty()) {
        g_file_path = "/sdcard/Android/data/" + g_package + "/files/noctis.log";
        g_file = fopen(g_file_path.c_str(), "a");
    }
    if (!g_file) {
        __android_log_print(ANDROID_LOG_WARN, kLogTag,
                            "logger: could not open log file '%s', logcat only",
                            g_file_path.c_str());
    }
}

void info(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    logv(ANDROID_LOG_INFO, "I", fmt, args);
    va_end(args);
}

void warn(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    logv(ANDROID_LOG_WARN, "W", fmt, args);
    va_end(args);
}

void error(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    logv(ANDROID_LOG_ERROR, "E", fmt, args);
    va_end(args);
}

const std::string& file_path() { return g_file_path; }
const std::string& package_name() { return g_package; }

}  // namespace noctis::log
