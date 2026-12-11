#pragma once

#include <string>
#include <vector>

namespace moonlight {

// Sends Wake-on-LAN "magic packets" for the network card with this MAC
// address ("aa:bb:cc:dd:ee:ff" or "aa-bb-..."): broadcast on every local
// network of this device, and to each of `addresses` (the PC's last known
// IPv4 addresses), on the ports Moonlight clients use. Returns false if the
// MAC address is malformed or nothing could be sent. Packets are fire and
// forget: whether the PC wakes is seen only by it answering later.
bool wakeHost(const std::string& mac, const std::vector<std::string>& addresses);

}  // namespace moonlight
