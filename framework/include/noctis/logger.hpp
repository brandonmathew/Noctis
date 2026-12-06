#pragma once

#include <string>

// Noctis file logger (plan §8 / Q34).
//
// Logs to a file in the host app's external files directory
// (Android/data/<package>/files/noctis.log) and mirrors every line to
// logcat under the tag NOCTIS. On-device problems are debugged from this
// file, not guessed at.

namespace noctis::log {

// Resolves the host package name and opens the log file. Call once, early,
// from the init thread. Later calls are no-ops. If the file cannot be
// opened, logging continues to logcat only.
void init();

// Thread-safe. Each call writes one timestamped line.
void info(const char* fmt, ...);
void warn(const char* fmt, ...);
void error(const char* fmt, ...);

// Absolute path of the log file (empty until init() ran).
const std::string& file_path();

// Host app package name (empty until init() ran).
const std::string& package_name();

}  // namespace noctis::log
