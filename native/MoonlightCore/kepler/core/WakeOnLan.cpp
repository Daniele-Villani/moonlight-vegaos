#include "core/WakeOnLan.h"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <cctype>
#include <cstdint>
#include <set>

namespace moonlight {

namespace {

// 9 is the usual Wake-on-LAN port; the others are GameStream's, which a
// router forwarding them to the PC also lets through.
constexpr std::uint16_t kPorts[] = {9, 47998, 47999, 48000, 48002, 48010};

bool parseMac(const std::string& text, std::array<std::uint8_t, 6>& mac) {
  std::size_t at = 0;
  for (std::size_t i = 0; i < mac.size(); ++i) {
    if (i > 0) {
      if (at >= text.size() || (text[at] != ':' && text[at] != '-')) return false;
      ++at;
    }
    if (at + 2 > text.size() || !std::isxdigit(static_cast<unsigned char>(text[at])) ||
        !std::isxdigit(static_cast<unsigned char>(text[at + 1]))) {
      return false;
    }
    mac[i] = static_cast<std::uint8_t>(std::stoi(text.substr(at, 2), nullptr, 16));
    at += 2;
  }
  if (at != text.size()) return false;
  // Sunshine reports all zeros to devices that aren't paired.
  for (const auto byte : mac) {
    if (byte != 0) return true;
  }
  return false;
}

// The broadcast address of each local IPv4 network (e.g. 192.168.1.255),
// which routers pass on more reliably than 255.255.255.255.
std::set<in_addr_t> localBroadcasts() {
  std::set<in_addr_t> found;
  ifaddrs* list = nullptr;
  if (getifaddrs(&list) != 0) return found;
  for (auto* entry = list; entry; entry = entry->ifa_next) {
    if (!entry->ifa_addr || entry->ifa_addr->sa_family != AF_INET) continue;
    if (!(entry->ifa_flags & IFF_UP) || (entry->ifa_flags & IFF_LOOPBACK)) continue;
    if (!(entry->ifa_flags & IFF_BROADCAST) || !entry->ifa_broadaddr) continue;
    found.insert(reinterpret_cast<sockaddr_in*>(entry->ifa_broadaddr)->sin_addr.s_addr);
  }
  freeifaddrs(list);
  return found;
}

}  // namespace

bool wakeHost(const std::string& mac, const std::vector<std::string>& addresses) {
  std::array<std::uint8_t, 6> target{};
  if (!parseMac(mac, target)) return false;

  // Six 0xff bytes, then the MAC address 16 times.
  std::array<std::uint8_t, 6 + 16 * 6> packet{};
  for (std::size_t i = 0; i < 6; ++i) packet[i] = 0xff;
  for (std::size_t i = 0; i < 16; ++i) {
    for (std::size_t j = 0; j < 6; ++j) packet[6 + i * 6 + j] = target[j];
  }

  std::set<in_addr_t> destinations = localBroadcasts();
  destinations.insert(htonl(INADDR_BROADCAST));
  for (const auto& address : addresses) {
    in_addr parsed{};
    if (inet_pton(AF_INET, address.c_str(), &parsed) == 1) destinations.insert(parsed.s_addr);
  }

  const int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
  if (fd < 0) return false;
  const int on = 1;
  setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &on, sizeof(on));
  bool sent = false;
  for (const auto destination : destinations) {
    for (const auto port : kPorts) {
      sockaddr_in to{};
      to.sin_family = AF_INET;
      to.sin_port = htons(port);
      to.sin_addr.s_addr = destination;
      if (sendto(fd, packet.data(), packet.size(), 0, reinterpret_cast<sockaddr*>(&to),
                 sizeof(to)) == static_cast<ssize_t>(packet.size())) {
        sent = true;
      }
    }
  }
  ::close(fd);
  return sent;
}

}  // namespace moonlight
