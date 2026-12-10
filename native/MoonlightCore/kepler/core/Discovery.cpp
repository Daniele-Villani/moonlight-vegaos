#include "core/Discovery.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>

namespace moonlight {

namespace {

std::vector<std::uint8_t> ptrQuery() {
  std::vector<std::uint8_t> packet = {
      0, 0,  // id
      0, 0,  // flags: standard query
      0, 1,  // one question
      0, 0, 0, 0, 0, 0,
  };
  for (const char* label : {"_nvstream", "_tcp", "local"}) {
    packet.push_back(static_cast<std::uint8_t>(std::strlen(label)));
    packet.insert(packet.end(), label, label + std::strlen(label));
  }
  packet.push_back(0);
  packet.insert(packet.end(), {0, 12});    // PTR
  packet.insert(packet.end(), {0x80, 1});  // IN, unicast reply wanted
  return packet;
}

bool mentionsGameStream(const std::uint8_t* data, std::size_t size) {
  static const char kLabel[] = "\x09_nvstream";
  return std::search(data, data + size, kLabel, kLabel + 10) != data + size;
}

}  // namespace

std::vector<std::string> discoverHosts(int timeoutMs) {
  std::vector<std::string> found;
  const int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
  if (fd < 0) return found;
  const int ttl = 255;
  setsockopt(fd, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof(ttl));

  sockaddr_in group{};
  group.sin_family = AF_INET;
  group.sin_port = htons(5353);
  inet_pton(AF_INET, "224.0.0.251", &group.sin_addr);
  const auto query = ptrQuery();

  using Clock = std::chrono::steady_clock;
  const auto deadline = Clock::now() + std::chrono::milliseconds(timeoutMs);
  auto nextSend = Clock::now();
  int sends = 0;
  while (Clock::now() < deadline) {
    // A few repeats, since a single multicast packet can be lost.
    if (sends < 3 && Clock::now() >= nextSend) {
      sendto(fd, query.data(), query.size(), 0, reinterpret_cast<sockaddr*>(&group),
             sizeof(group));
      ++sends;
      nextSend = Clock::now() + std::chrono::milliseconds(400);
    }
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::min(deadline, nextSend) - Clock::now())
                          .count();
    pollfd entry{fd, POLLIN, 0};
    if (::poll(&entry, 1, static_cast<int>(std::max<long long>(left, 1))) <= 0) continue;
    std::uint8_t buffer[9000];
    sockaddr_in from{};
    socklen_t fromSize = sizeof(from);
    const auto n = recvfrom(fd, buffer, sizeof(buffer), 0, reinterpret_cast<sockaddr*>(&from),
                            &fromSize);
    if (n <= 12 || !(buffer[2] & 0x80)) continue;  // Not a response.
    if (!mentionsGameStream(buffer, static_cast<std::size_t>(n))) continue;
    char address[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &from.sin_addr, address, sizeof(address));
    if (std::find(found.begin(), found.end(), address) == found.end()) {
      found.emplace_back(address);
    }
  }
  ::close(fd);
  return found;
}

}  // namespace moonlight
