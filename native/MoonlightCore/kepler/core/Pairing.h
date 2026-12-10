#pragma once

#include <string>

#include "core/HostApi.h"

namespace moonlight {

// Pairs with a host using the GameStream PIN procedure. The user enters the
// same four-digit pin on the host (Sunshine's web UI, "PIN" page) while this
// runs; it waits up to a few minutes for that. On success the host's
// certificate is pinned for all later HTTPS requests.
//
// The procedure follows moonlight-embedded's libgamestream (GPL-3.0):
// both sides prove they know the PIN through AES-encrypted challenges, and
// prove they hold their certificates' keys by signing secrets.
void pairWithHost(HostApi& api, const HostInfo& host, const std::string& pin);

// A random four-digit PIN.
std::string makePin();

}  // namespace moonlight
