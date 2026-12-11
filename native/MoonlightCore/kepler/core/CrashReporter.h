#pragma once

#include <string>

namespace moonlight {

// Writes a line to the system log (visible with `vega device start-log-stream`),
// tagged "MoonlightCore".
void systemLog(const std::string& message);

// On a fatal error (uncaught C++ exception, abort, segfault), writes the
// reason and a stack trace of this library to the system log before the
// process dies, so crashes on the TV can be diagnosed. Safe to call more
// than once.
void installCrashReporter();

}  // namespace moonlight
