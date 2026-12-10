#pragma once

#include <string>
#include <vector>

namespace moonlight {

// Asks the local network for GameStream hosts (Sunshine advertises
// "_nvstream._tcp.local" over mDNS) and returns the IPv4 addresses that
// answered within timeoutMs. Empty if multicast is blocked; the user can
// still add a host by address.
std::vector<std::string> discoverHosts(int timeoutMs);

}  // namespace moonlight
