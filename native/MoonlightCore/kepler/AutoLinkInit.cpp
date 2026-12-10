#include "turbo-modules/MoonlightCore.h"

#include <Kepler/turbomodule/KeplerTurboModuleRegistration.h>

extern "C" {
__attribute__((visibility("default"))) void autoLinkKeplerTurboModulesV1() noexcept {
  // The macro argument cannot be namespace-qualified.
  using namespace moonlight;
  KEPLER_REGISTER_TURBO_MODULE(MoonlightCore);
}
}
