#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace moonlight {

struct HostInfo {
  std::string address;  // What the user or discovery gave us.
  std::string name;
  std::string uuid;
  std::string appVersion;
  std::string gfeVersion;
  std::string mac;
  std::string localAddress;
  int httpPort = 47989;
  int httpsPort = 47984;
  bool paired = false;
  bool busy = false;
  int currentAppId = 0;
  int codecModeSupport = 0;
  // Largest frame the host can encode in HEVC, in pixels (0 if unknown).
  std::int64_t maxLumaPixelsHevc = 0;

  // Server major version (appversion "7.1.431.0" -> 7).
  int majorVersion() const;
};

struct HostApp {
  int id = 0;
  std::string title;
  bool hdrSupported = false;
};

struct LaunchOptions {
  int width = 1920;
  int height = 1080;
  int fps = 60;
  bool playAudioOnHost = false;
  // Remote input encryption, also passed to the stream connection.
  std::uint8_t inputKey[16] = {};
  std::int32_t inputKeyId = 0;
};

// Requests to a GameStream host (Sunshine). Every call is a blocking network
// round trip; run them off the UI thread. Failures throw std::runtime_error
// with a message suitable for showing to the user.
class HostApi {
 public:
  explicit HostApi(std::string address, int httpPort = 47989);

  // Over plain HTTP, then (if this client has a pinned certificate for the
  // host) over HTTPS for the accurate paired state and running app.
  HostInfo serverInfo();

  std::vector<HostApp> apps(const HostInfo& host);

  // The app's cover image (PNG), empty if the host has none.
  std::vector<std::uint8_t> boxArt(const HostInfo& host, int appId);

  // Launches the app, or resumes it if it is already running. Returns the
  // RTSP session URL for the stream connection (may be empty).
  std::string launch(const HostInfo& host, int appId, const LaunchOptions& options);

  // Quits the running app on the host.
  void quit(const HostInfo& host);

  // Forgets the pairing on this device (the host keeps its entry; remove it
  // in Sunshine's device list).
  void unpair(const HostInfo& host);

  // "uniqueid=...&uuid=..." for requests; the uuid is fresh each call.
  static std::string clientQuery();

  const std::string& address() const { return address_; }
  int httpPort() const { return httpPort_; }

 private:
  std::string secureGet(const HostInfo& host, const std::string& path, int timeoutMs = 10000);

  std::string address_;
  int httpPort_;
};

}  // namespace moonlight
