#include "core/Http.h"

#include "core/Identity.h"

#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <stdexcept>

namespace moonlight {

namespace {

// Largest response accepted (box art is the biggest, a few hundred KB).
constexpr std::size_t kMaxResponse = 16 * 1024 * 1024;

std::string tlsError(const char* what, int code) {
  char buffer[160];
  mbedtls_strerror(code, buffer, sizeof(buffer));
  return std::string(what) + ": " + buffer;
}

// A connected TCP socket, with a deadline applied to every read and write.
class Socket {
 public:
  Socket(const std::string& host, int port, int timeoutMs) : timeoutMs_(timeoutMs) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* found = nullptr;
    const auto service = std::to_string(port);
    const int lookup = getaddrinfo(host.c_str(), service.c_str(), &hints, &found);
    if (lookup != 0 || !found) {
      throw std::runtime_error("cannot find host " + host + ": " + gai_strerror(lookup));
    }
    std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> list(found, freeaddrinfo);
    std::string lastError = "no address";
    for (auto* address = found; address; address = address->ai_next) {
      const int fd = ::socket(address->ai_family, address->ai_socktype, address->ai_protocol);
      if (fd < 0) continue;
      if (connectWithTimeout(fd, address->ai_addr, address->ai_addrlen, lastError)) {
        fd_ = fd;
        break;
      }
      ::close(fd);
    }
    if (fd_ < 0) {
      throw std::runtime_error("cannot connect to " + host + ":" + service + " (" +
                               lastError + ")");
    }
    const int one = 1;
    setsockopt(fd_, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
  }

  ~Socket() {
    if (fd_ >= 0) ::close(fd_);
  }

  Socket(const Socket&) = delete;
  Socket& operator=(const Socket&) = delete;

  // Returns bytes moved, 0 on orderly close; throws on error or timeout.
  int read(std::uint8_t* data, std::size_t size) {
    waitFor(POLLIN);
    const auto n = ::recv(fd_, data, size, 0);
    if (n < 0) throw std::runtime_error(std::string("receive failed: ") + std::strerror(errno));
    return static_cast<int>(n);
  }

  int write(const std::uint8_t* data, std::size_t size) {
    waitFor(POLLOUT);
    const auto n = ::send(fd_, data, size, MSG_NOSIGNAL);
    if (n < 0) throw std::runtime_error(std::string("send failed: ") + std::strerror(errno));
    return static_cast<int>(n);
  }

  void writeAll(const std::string& data) {
    std::size_t sent = 0;
    while (sent < data.size()) {
      sent += static_cast<std::size_t>(
          write(reinterpret_cast<const std::uint8_t*>(data.data()) + sent, data.size() - sent));
    }
  }

  // For Mbed TLS's I/O callbacks.
  static int tlsSend(void* context, const unsigned char* data, size_t size) {
    try {
      return static_cast<Socket*>(context)->write(data, size);
    } catch (const std::exception&) {
      return MBEDTLS_ERR_NET_SEND_FAILED;
    }
  }
  static int tlsReceive(void* context, unsigned char* data, size_t size) {
    try {
      return static_cast<Socket*>(context)->read(data, size);
    } catch (const std::exception&) {
      return MBEDTLS_ERR_NET_RECV_FAILED;
    }
  }

 private:
  bool connectWithTimeout(int fd, const sockaddr* address, socklen_t length, std::string& error) {
    const int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    int result = ::connect(fd, address, length);
    if (result < 0 && errno == EINPROGRESS) {
      pollfd entry{fd, POLLOUT, 0};
      result = ::poll(&entry, 1, timeoutMs_ > 0 ? std::min(timeoutMs_, 5000) : 5000);
      if (result == 0) {
        error = "timed out";
        return false;
      }
      int socketError = 0;
      socklen_t size = sizeof(socketError);
      getsockopt(fd, SOL_SOCKET, SO_ERROR, &socketError, &size);
      if (socketError != 0) {
        error = std::strerror(socketError);
        return false;
      }
      result = 0;
    }
    if (result < 0) {
      error = std::strerror(errno);
      return false;
    }
    fcntl(fd, F_SETFL, flags);
    return true;
  }

  void waitFor(short events) {
    pollfd entry{fd_, events, 0};
    const int ready = ::poll(&entry, 1, timeoutMs_);
    if (ready == 0) throw std::runtime_error("the host did not answer in time");
    if (ready < 0) throw std::runtime_error(std::string("poll failed: ") + std::strerror(errno));
  }

  int fd_ = -1;
  int timeoutMs_;
};

// Reads until the peer closes the connection (requests ask for that).
template <typename ReadFn>
std::vector<std::uint8_t> readAll(ReadFn&& readSome) {
  std::vector<std::uint8_t> data;
  std::uint8_t buffer[16384];
  while (true) {
    const int n = readSome(buffer, sizeof(buffer));
    if (n <= 0) break;
    data.insert(data.end(), buffer, buffer + n);
    if (data.size() > kMaxResponse) throw std::runtime_error("response from the host is too large");
  }
  return data;
}

std::string lower(std::string text) {
  for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

HttpResponse parseResponse(const std::vector<std::uint8_t>& raw) {
  static const char kSeparator[] = "\r\n\r\n";
  auto end = std::search(raw.begin(), raw.end(), kSeparator, kSeparator + 4);
  if (end == raw.end()) throw std::runtime_error("incomplete response from the host");
  const std::string head(raw.begin(), end);
  HttpResponse response;
  if (std::sscanf(head.c_str(), "HTTP/%*d.%*d %d", &response.status) != 1) {
    throw std::runtime_error("malformed response from the host");
  }
  std::vector<std::uint8_t> body(end + 4, raw.end());

  const auto headers = lower(head);
  if (headers.find("transfer-encoding: chunked") != std::string::npos) {
    std::vector<std::uint8_t> joined;
    std::size_t at = 0;
    while (at < body.size()) {
      const auto lineEnd = std::search(body.begin() + static_cast<std::ptrdiff_t>(at), body.end(),
                                       kSeparator, kSeparator + 2);
      if (lineEnd == body.end()) break;
      const std::string sizeLine(body.begin() + static_cast<std::ptrdiff_t>(at), lineEnd);
      const auto chunkSize = std::strtoul(sizeLine.c_str(), nullptr, 16);
      at = static_cast<std::size_t>(lineEnd - body.begin()) + 2;
      // Compared without adding, which could overflow on 32-bit devices.
      if (chunkSize == 0 || at > body.size() || chunkSize > body.size() - at) break;
      joined.insert(joined.end(), body.begin() + static_cast<std::ptrdiff_t>(at),
                    body.begin() + static_cast<std::ptrdiff_t>(at + chunkSize));
      at += chunkSize + 2;  // Can't overflow: chunkSize fits in the body.
    }
    body = std::move(joined);
  } else {
    const auto lengthAt = headers.find("content-length:");
    if (lengthAt != std::string::npos) {
      const auto length = std::strtoul(headers.c_str() + lengthAt + 15, nullptr, 10);
      if (length < body.size()) body.resize(length);
    }
  }
  response.body = std::move(body);
  return response;
}

std::string requestText(const std::string& host, int port, const std::string& path) {
  // IPv6 literals need brackets in the Host header.
  const bool ipv6 = host.find(':') != std::string::npos;
  return "GET " + path + " HTTP/1.1\r\nHost: " + (ipv6 ? "[" + host + "]" : host) + ":" +
         std::to_string(port) + "\r\nConnection: close\r\nUser-Agent: Moonlight-VegaOS\r\n\r\n";
}

HttpResponse tlsGet(Socket& socket,
                    const std::string& request,
                    const TlsCredentials& tls) {
  // Every HTTPS request goes to a paired host, so its certificate must be
  // pinned; checked before the handshake sends anything.
  if (tls.pinnedServerCertPem.empty()) throw std::runtime_error("not paired with this host");
  mbedtls_ssl_config config;
  mbedtls_ssl_context ssl;
  mbedtls_ssl_config_init(&config);
  mbedtls_ssl_init(&ssl);
  struct Cleanup {
    mbedtls_ssl_config* config;
    mbedtls_ssl_context* ssl;
    ~Cleanup() {
      mbedtls_ssl_free(ssl);
      mbedtls_ssl_config_free(config);
    }
  } cleanup{&config, &ssl};

  int result = mbedtls_ssl_config_defaults(&config, MBEDTLS_SSL_IS_CLIENT,
                                           MBEDTLS_SSL_TRANSPORT_STREAM,
                                           MBEDTLS_SSL_PRESET_DEFAULT);
  if (result != 0) throw std::runtime_error(tlsError("TLS setup failed", result));
  // Hosts use self-signed certificates: trust comes from pinning the exact
  // certificate seen at pairing, checked after the handshake.
  mbedtls_ssl_conf_authmode(&config, MBEDTLS_SSL_VERIFY_NONE);
  mbedtls_ssl_conf_max_tls_version(&config, MBEDTLS_SSL_VERSION_TLS1_2);
  mbedtls_ssl_conf_rng(&config, randomCallback, nullptr);
  if (tls.identity) {
    result = mbedtls_ssl_conf_own_cert(&config, tls.identity->certificate(),
                                       tls.identity->privateKey());
    if (result != 0) throw std::runtime_error(tlsError("client certificate rejected", result));
  }
  result = mbedtls_ssl_setup(&ssl, &config);
  if (result != 0) throw std::runtime_error(tlsError("TLS setup failed", result));
  mbedtls_ssl_set_bio(&ssl, &socket, Socket::tlsSend, Socket::tlsReceive, nullptr);

  while ((result = mbedtls_ssl_handshake(&ssl)) != 0) {
    if (result != MBEDTLS_ERR_SSL_WANT_READ && result != MBEDTLS_ERR_SSL_WANT_WRITE) {
      throw std::runtime_error(tlsError("secure connection to the host failed", result));
    }
  }

  {
    const mbedtls_x509_crt* presented = mbedtls_ssl_get_peer_cert(&ssl);
    mbedtls_x509_crt pinned;
    mbedtls_x509_crt_init(&pinned);
    const int parsed = mbedtls_x509_crt_parse(
        &pinned, reinterpret_cast<const unsigned char*>(tls.pinnedServerCertPem.c_str()),
        tls.pinnedServerCertPem.size() + 1);
    const bool same = parsed == 0 && presented && presented->raw.len == pinned.raw.len &&
                      std::memcmp(presented->raw.p, pinned.raw.p, pinned.raw.len) == 0;
    mbedtls_x509_crt_free(&pinned);
    if (!same) {
      throw std::runtime_error(
          "the host's certificate changed since pairing; pair with it again");
    }
  }

  std::size_t sent = 0;
  while (sent < request.size()) {
    result = mbedtls_ssl_write(&ssl, reinterpret_cast<const unsigned char*>(request.data()) + sent,
                               request.size() - sent);
    if (result == MBEDTLS_ERR_SSL_WANT_READ || result == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
    if (result < 0) throw std::runtime_error(tlsError("sending to the host failed", result));
    sent += static_cast<std::size_t>(result);
  }

  auto raw = readAll([&](std::uint8_t* buffer, std::size_t size) {
    while (true) {
      const int n = mbedtls_ssl_read(&ssl, buffer, size);
      if (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
      if (n == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || n == 0) return 0;
      // Some hosts drop the connection without a TLS close message.
      if (n == MBEDTLS_ERR_NET_CONN_RESET || n == MBEDTLS_ERR_NET_RECV_FAILED) return 0;
      if (n < 0) throw std::runtime_error(tlsError("reading from the host failed", n));
      return n;
    }
  });
  mbedtls_ssl_close_notify(&ssl);
  return parseResponse(raw);
}

}  // namespace

HttpResponse httpGet(const std::string& host,
                     int port,
                     const std::string& pathAndQuery,
                     const TlsCredentials* tls,
                     int timeoutMs) {
  Socket socket(host, port, timeoutMs);
  const auto request = requestText(host, port, pathAndQuery);
  if (tls) return tlsGet(socket, request, *tls);
  socket.writeAll(request);
  return parseResponse(
      readAll([&](std::uint8_t* buffer, std::size_t size) { return socket.read(buffer, size); }));
}

std::string toHex(const std::uint8_t* data, std::size_t size) {
  static const char kDigits[] = "0123456789abcdef";
  std::string hex;
  hex.reserve(size * 2);
  for (std::size_t i = 0; i < size; ++i) {
    hex.push_back(kDigits[data[i] >> 4]);
    hex.push_back(kDigits[data[i] & 0xf]);
  }
  return hex;
}

std::vector<std::uint8_t> fromHex(const std::string& hex) {
  if (hex.size() % 2 != 0) throw std::runtime_error("malformed hex from the host");
  const auto digit = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    throw std::runtime_error("malformed hex from the host");
  };
  std::vector<std::uint8_t> bytes(hex.size() / 2);
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    bytes[i] = static_cast<std::uint8_t>(digit(hex[2 * i]) << 4 | digit(hex[2 * i + 1]));
  }
  return bytes;
}

std::string urlEncode(const std::string& value) {
  static const char kDigits[] = "0123456789ABCDEF";
  std::string encoded;
  for (const unsigned char c : value) {
    if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      encoded.push_back(static_cast<char>(c));
    } else {
      encoded.push_back('%');
      encoded.push_back(kDigits[c >> 4]);
      encoded.push_back(kDigits[c & 0xf]);
    }
  }
  return encoded;
}

}  // namespace moonlight
