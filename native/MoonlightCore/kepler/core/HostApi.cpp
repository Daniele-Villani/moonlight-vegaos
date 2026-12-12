#include "core/HostApi.h"

#include "core/Http.h"
#include "core/Identity.h"
#include "core/Xml.h"

#include <Limelight.h>

#include <cstdio>
#include <cstdlib>
#include <stdexcept>

namespace moonlight {

namespace {

// The same for every request; hosts identify clients by certificate.
constexpr char kUniqueId[] = "0123456789ABCDEF";

int toInt(const std::string& text, int fallback = 0) {
  if (text.empty()) return fallback;
  char* end = nullptr;
  const long value = std::strtol(text.c_str(), &end, 10);
  return end == text.c_str() ? fallback : static_cast<int>(value);
}

std::string randomUuid() {
  std::uint8_t bytes[16];
  randomBytes(bytes, sizeof(bytes));
  bytes[6] = static_cast<std::uint8_t>((bytes[6] & 0x0f) | 0x40);
  bytes[8] = static_cast<std::uint8_t>((bytes[8] & 0x3f) | 0x80);
  const auto hex = toHex(bytes, sizeof(bytes));
  return hex.substr(0, 8) + "-" + hex.substr(8, 4) + "-" + hex.substr(12, 4) + "-" +
         hex.substr(16, 4) + "-" + hex.substr(20);
}

void parseServerInfo(const std::string& xml, HostInfo& info) {
  info.name = xml::textOr(xml, "hostname", info.address);
  info.uuid = xml::textOr(xml, "uniqueid", "");
  info.appVersion = xml::textOr(xml, "appversion", "");
  info.gfeVersion = xml::textOr(xml, "GfeVersion", "");
  info.mac = xml::textOr(xml, "mac", "");
  info.localAddress = xml::textOr(xml, "LocalIP", "");
  info.httpsPort = toInt(xml::textOr(xml, "HttpsPort", ""), 47984);
  info.currentAppId = toInt(xml::textOr(xml, "currentgame", ""));
  info.busy = xml::textOr(xml, "state", "").find("_SERVER_BUSY") != std::string::npos;
  info.paired = xml::textOr(xml, "PairStatus", "0") == "1";
  info.codecModeSupport = toInt(xml::textOr(xml, "ServerCodecModeSupport", ""), SCM_H264);
  info.maxLumaPixelsHevc = std::strtoll(xml::textOr(xml, "MaxLumaPixelsHEVC", "0").c_str(),
                                        nullptr, 10);
}

}  // namespace

int HostInfo::majorVersion() const { return toInt(appVersion); }

HostApi::HostApi(std::string address, int httpPort)
    : address_(std::move(address)), httpPort_(httpPort) {}

std::string HostApi::clientQuery() {
  return std::string("uniqueid=") + kUniqueId + "&uuid=" + randomUuid();
}

HostInfo HostApi::serverInfo() {
  HostInfo info;
  info.address = address_;
  info.httpPort = httpPort_;
  const auto plain =
      httpGet(address_, httpPort_, "/serverinfo?" + clientQuery(), nullptr, 5000);
  if (plain.status != 200) {
    throw std::runtime_error("host answered with HTTP " + std::to_string(plain.status));
  }
  const auto xml = plain.text();
  xml::checkStatus(xml);
  parseServerInfo(xml, info);
  // Over plain HTTP hosts always say "not paired"; only the HTTPS reply,
  // which needs the pinned certificate, is authoritative.
  info.paired = false;
  if (info.uuid.empty()) return info;
  const auto pinned = loadServerCertificate(info.uuid);
  if (pinned.empty()) return info;
  try {
    const auto secure = secureGet(info, "/serverinfo?" + clientQuery(), 5000);
    HostInfo detailed = info;
    parseServerInfo(secure, detailed);
    detailed.address = info.address;
    detailed.httpPort = info.httpPort;
    return detailed;
  } catch (const std::exception&) {
    // Unpaired from the host side, or the certificate changed.
    return info;
  }
}

std::string HostApi::secureGet(const HostInfo& host, const std::string& path, int timeoutMs) {
  TlsCredentials tls;
  tls.identity = &Identity::get();
  tls.pinnedServerCertPem = loadServerCertificate(host.uuid);
  if (tls.pinnedServerCertPem.empty()) {
    throw std::runtime_error("not paired with " + host.name);
  }
  const auto response = httpGet(address_, host.httpsPort, path, &tls, timeoutMs);
  if (response.status == 401) throw std::runtime_error("not paired with " + host.name);
  if (response.status != 200) {
    throw std::runtime_error("host answered with HTTP " + std::to_string(response.status));
  }
  auto xml = response.text();
  if (xml.find("<root") != std::string::npos) xml::checkStatus(xml);
  return xml;
}

std::vector<HostApp> HostApi::apps(const HostInfo& host) {
  const auto xml = secureGet(host, "/applist?" + clientQuery());
  std::vector<HostApp> apps;
  for (const auto& block : xml::blocks(xml, "App")) {
    HostApp app;
    app.id = toInt(xml::textOr(block, "ID", "0"));
    app.title = xml::textOr(block, "AppTitle", "");
    app.hdrSupported = xml::textOr(block, "IsHdrSupported", "0") == "1";
    if (app.id != 0) apps.push_back(std::move(app));
  }
  return apps;
}

std::vector<std::uint8_t> HostApi::boxArt(const HostInfo& host, int appId) {
  TlsCredentials tls;
  tls.identity = &Identity::get();
  tls.pinnedServerCertPem = host.uuid.empty() ? std::string() : loadServerCertificate(host.uuid);
  // Without a pinned certificate the host can't be verified: ask only paired
  // hosts.
  if (tls.pinnedServerCertPem.empty()) return {};
  const auto response = httpGet(
      address_, host.httpsPort,
      "/appasset?" + clientQuery() + "&appid=" + std::to_string(appId) +
          "&AssetRole=primary&AssetType=2&AssetIdx=0",
      &tls, 10000);
  if (response.status != 200) return {};
  // A PNG starts with \x89PNG; anything else (an XML error) is no image.
  if (response.body.size() < 8 || response.body[1] != 'P' || response.body[2] != 'N') return {};
  return response.body;
}

std::string HostApi::launch(const HostInfo& host, int appId, const LaunchOptions& options) {
  // Another app is running: it has to be quit before a different one starts.
  if (host.currentAppId != 0 && host.currentAppId != appId) quit(host);
  const bool resume = host.currentAppId == appId;

  // Stereo: channel mask 0x3, 2 channels.
  const int surroundInfo = (0x3 << 16) | 2;
  std::string query = clientQuery() +
                      "&appid=" + std::to_string(appId) +
                      "&mode=" + std::to_string(options.width) + "x" +
                      std::to_string(options.height) + "x" + std::to_string(options.fps) +
                      "&additionalStates=1&sops=0" +
                      "&rikey=" + toHex(options.inputKey, sizeof(options.inputKey)) +
                      "&rikeyid=" + std::to_string(options.inputKeyId) +
                      "&localAudioPlayMode=" + (options.playAudioOnHost ? "1" : "0") +
                      "&surroundAudioInfo=" + std::to_string(surroundInfo) +
                      "&remoteControllersBitmap=1&gcmap=1";
  if (const char* extra = LiGetLaunchUrlQueryParameters(); extra && *extra) query += extra;

  // Starting a game can take a while on the host.
  const auto xml = secureGet(host, std::string(resume ? "/resume?" : "/launch?") + query, 60000);
  const auto ok = xml::textOr(xml, resume ? "resume" : "gamesession", "0");
  if (ok == "0") {
    throw std::runtime_error(resume ? "the host could not resume the app"
                                    : "the host could not start the app");
  }
  return xml::textOr(xml, "sessionUrl0", "");
}

void HostApi::quit(const HostInfo& host) {
  const auto xml = secureGet(host, "/cancel?" + clientQuery(), 30000);
  if (xml::textOr(xml, "cancel", "0") == "0") {
    throw std::runtime_error("the host would not quit the running app");
  }
}

void HostApi::unpair(const HostInfo& host) {
  // Only forgets the host here. Sunshine ignores GameStream's /unpair (every
  // client sends the same unique id), so removing this device from the host
  // is done in Sunshine's own device list.
  if (!host.uuid.empty()) forgetServerCertificate(host.uuid);
}

}  // namespace moonlight
