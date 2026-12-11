#include "core/CrashReporter.h"

#include <dlfcn.h>
#include <signal.h>
#include <syslog.h>
#include <unwind.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <typeinfo>

namespace moonlight {

namespace {

std::atomic<bool> gInstalled{false};
std::terminate_handler gPreviousTerminate = nullptr;

struct BacktraceState {
  int depth = 0;
};

_Unwind_Reason_Code traceFrame(struct _Unwind_Context* context, void* argument) {
  auto* state = static_cast<BacktraceState*>(argument);
  const auto pc = _Unwind_GetIP(context);
  if (pc == 0) return _URC_END_OF_STACK;
  Dl_info info{};
  if (dladdr(reinterpret_cast<void*>(pc), &info) && info.dli_fname) {
    const auto offset = pc - reinterpret_cast<std::uintptr_t>(info.dli_fbase);
    syslog(LOG_ERR, "MoonlightCore crash frame %02d: %s +0x%lx (%s)", state->depth,
           info.dli_fname, static_cast<unsigned long>(offset),
           info.dli_sname ? info.dli_sname : "?");
  } else {
    syslog(LOG_ERR, "MoonlightCore crash frame %02d: 0x%lx", state->depth,
           static_cast<unsigned long>(pc));
  }
  return ++state->depth < 40 ? _URC_NO_REASON : _URC_END_OF_STACK;
}

void logBacktrace() {
  BacktraceState state;
  _Unwind_Backtrace(traceFrame, &state);
}

void onTerminate() {
  const char* what = "no active exception";
  const char* type = "";
  if (auto current = std::current_exception()) {
    try {
      std::rethrow_exception(current);
    } catch (const std::exception& error) {
      what = error.what();
      type = typeid(error).name();
    } catch (...) {
      what = "non-standard exception";
    }
  }
  syslog(LOG_ERR, "MoonlightCore FATAL: uncaught exception %s: %s", type, what);
  logBacktrace();
  if (gPreviousTerminate) gPreviousTerminate();
  std::abort();
}

void onSignal(int signal) {
  syslog(LOG_ERR, "MoonlightCore FATAL: signal %d", signal);
  logBacktrace();
  // Let the system's crash handling run as usual.
  ::signal(signal, SIG_DFL);
  ::raise(signal);
}

}  // namespace

void systemLog(const std::string& message) {
  syslog(LOG_INFO, "MoonlightCore: %s", message.c_str());
}

void installCrashReporter() {
  if (gInstalled.exchange(true)) return;
  gPreviousTerminate = std::set_terminate(onTerminate);
  for (int signal : {SIGABRT, SIGSEGV, SIGBUS, SIGILL, SIGFPE}) {
    struct sigaction action {};
    action.sa_handler = onSignal;
    sigemptyset(&action.sa_mask);
    action.sa_flags = SA_RESETHAND;
    sigaction(signal, &action, nullptr);
  }
}

}  // namespace moonlight
