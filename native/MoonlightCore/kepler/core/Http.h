#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace moonlight {

class Identity;

struct HttpResponse {
  int status = 0;
  std::vector<std::uint8_t> body;

  std::string text() const { return std::string(body.begin(), body.end()); }
};

// Client side of a TLS connection to the host: this app's certificate, and
// the host certificate it must present (pinned at pairing). An empty
// pinnedServerCertPem accepts any certificate; that is only used for the
// final pairing check, where the certificate has just been verified by
// other means.
struct TlsCredentials {
  const Identity* identity = nullptr;
  std::string pinnedServerCertPem;
};

// One GET request over a fresh connection. Plain HTTP when tls is null.
// Throws std::runtime_error on network, TLS or protocol failures; HTTP
// error statuses are returned, not thrown.
HttpResponse httpGet(const std::string& host,
                     int port,
                     const std::string& pathAndQuery,
                     const TlsCredentials* tls,
                     int timeoutMs);

// Lower-case hex of bytes, and back.
std::string toHex(const std::uint8_t* data, std::size_t size);
inline std::string toHex(const std::vector<std::uint8_t>& data) {
  return toHex(data.data(), data.size());
}
inline std::string toHex(const std::string& data) {
  return toHex(reinterpret_cast<const std::uint8_t*>(data.data()), data.size());
}
std::vector<std::uint8_t> fromHex(const std::string& hex);

std::string urlEncode(const std::string& value);

}  // namespace moonlight
