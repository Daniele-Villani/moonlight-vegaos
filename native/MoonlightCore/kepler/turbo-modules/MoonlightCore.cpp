#include "turbo-modules/MoonlightCore.h"

#include "core/CrashReporter.h"
#include "core/DecoderCapabilities.h"
#include "core/DirectAudioRenderer.h"
#include "core/Discovery.h"
#include "core/HostApi.h"
#include "core/Pairing.h"
#include "core/StreamSession.h"
#include "core/WakeOnLan.h"

#include <Limelight.h>

#include <cmath>
#include <cstdlib>
#include <stdexcept>
#include <thread>
#include <utility>

namespace moonlight {

namespace {

int toPort(double port) {
  const int value = static_cast<int>(port);
  return value > 0 && value < 65536 ? value : 47989;
}

std::int16_t toStick(double value) {
  return static_cast<std::int16_t>(std::max(-32768.0, std::min(32767.0, std::round(value))));
}

std::uint8_t toTrigger(double value) {
  return static_cast<std::uint8_t>(std::max(0.0, std::min(255.0, std::round(value))));
}

std::string base64(const std::vector<std::uint8_t>& data) {
  static const char kAlphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve((data.size() + 2) / 3 * 4);
  for (std::size_t i = 0; i < data.size(); i += 3) {
    const std::uint32_t chunk = static_cast<std::uint32_t>(data[i]) << 16 |
                                (i + 1 < data.size() ? data[i + 1] << 8 : 0) |
                                (i + 2 < data.size() ? data[i + 2] : 0);
    out.push_back(kAlphabet[chunk >> 18 & 63]);
    out.push_back(kAlphabet[chunk >> 12 & 63]);
    out.push_back(i + 1 < data.size() ? kAlphabet[chunk >> 6 & 63] : '=');
    out.push_back(i + 2 < data.size() ? kAlphabet[chunk & 63] : '=');
  }
  return out;
}

tm::JSObject hostObject(const HostInfo& host) {
  tm::JSObject object;
  object["address"] = host.address;
  object["port"] = static_cast<double>(host.httpPort);
  object["name"] = host.name;
  object["uuid"] = host.uuid;
  object["appVersion"] = host.appVersion;
  object["mac"] = host.mac;
  object["localAddress"] = host.localAddress;
  object["paired"] = host.paired;
  object["busy"] = host.busy;
  object["currentAppId"] = static_cast<double>(host.currentAppId);
  object["codecModeSupport"] = static_cast<double>(host.codecModeSupport);
  return object;
}

// Runs work on its own thread and settles the promise with its result.
template <typename Work>
tm::Promise inBackground(Work work) {
  return tm::Promise([work = std::move(work)](std::shared_ptr<tm::Promise> promise) mutable {
    std::thread([work = std::move(work), promise]() mutable {
      try {
        work(*promise);
      } catch (const std::exception& error) {
        systemLog(std::string("request failed: ") + error.what());
        promise->reject(tm::Error(error.what()));
      } catch (...) {
        promise->reject(tm::Error("unexpected failure"));
      }
    }).detach();
  });
}

}  // namespace

struct MoonlightCore::Shared {
  std::mutex listenerMutex;
  std::optional<tm::Callback> listener;

  // One stream at a time; start and stop are serialised.
  std::mutex streamMutex;
  std::shared_ptr<StreamSession> session;

  void emit(const StreamEvent& event) {
    // Everything except the per-second stats also goes to the system log,
    // for diagnosing problems on the TV.
    if (event.type != "stats") systemLog(event.type + ": " + event.message);
    std::lock_guard<std::mutex> lock(listenerMutex);
    if (!listener) return;
    tm::JSObject values;
    for (const auto& [name, value] : event.values) values[name] = value;
    try {
      listener->invoke(event.type, event.message, values);
    } catch (...) {
    }
  }

  std::shared_ptr<StreamSession> current() {
    std::lock_guard<std::mutex> lock(streamMutex);
    return session;
  }
};

MoonlightCore::MoonlightCore()
    : tm::KeplerTurboModule("MoonlightCore"), shared_(std::make_shared<Shared>()) {
  installCrashReporter();
}

MoonlightCore::~MoonlightCore() {
  if (auto session = shared_->current()) session->stop(false);
}

void MoonlightCore::aggregateMethods(
    tm::MethodAggregator<tm::KeplerTurboModule>& methods) const noexcept {
  methods.addMethod("discoverHosts", &MoonlightCore::discoverHosts);
  methods.addMethod("getServerInfo", &MoonlightCore::getServerInfo);
  methods.addMethod("wakeHost", &MoonlightCore::wakeHost);
  methods.addMethod("makePin", &MoonlightCore::makePin);
  methods.addMethod("pair", &MoonlightCore::pair);
  methods.addMethod("unpair", &MoonlightCore::unpair);
  methods.addMethod("getApps", &MoonlightCore::getApps);
  methods.addMethod("getBoxArt", &MoonlightCore::getBoxArt);
  methods.addMethod("quitApp", &MoonlightCore::quitApp);
  methods.addMethod("canDecodeVideo", &MoonlightCore::canDecodeVideo);
  methods.addMethod("setVideoSurface", &MoonlightCore::setVideoSurface);
  methods.addMethod("setStreamListener", &MoonlightCore::setStreamListener);
  methods.addMethod("startStream", &MoonlightCore::startStream);
  methods.addMethod("canPlaySurround", &MoonlightCore::canPlaySurround);
  methods.addMethod("stopStream", &MoonlightCore::stopStream);
  methods.addMethod("sendGamepad", &MoonlightCore::sendGamepad);
  methods.addMethod("gamepadArrived", &MoonlightCore::gamepadArrived);
}

tm::Promise MoonlightCore::discoverHosts(double timeoutMs) {
  return inBackground([timeoutMs](tm::Promise& promise) {
    tm::JSArray addresses;
    for (auto& address : moonlight::discoverHosts(static_cast<int>(timeoutMs))) {
      addresses.push_back(std::move(address));
    }
    promise.resolve(addresses);
  });
}

tm::Promise MoonlightCore::getServerInfo(std::string address, double port) {
  return inBackground([address = std::move(address), port](tm::Promise& promise) {
    HostApi api(address, toPort(port));
    promise.resolve(hostObject(api.serverInfo()));
  });
}

bool MoonlightCore::wakeHost(std::string mac, tm::JSArray addresses) {
  std::vector<std::string> list;
  for (const auto& address : addresses) {
    if (const auto* text = std::get_if<std::string>(&address)) list.push_back(*text);
  }
  return moonlight::wakeHost(mac, list);
}

std::string MoonlightCore::makePin() { return moonlight::makePin(); }

tm::Promise MoonlightCore::pair(std::string address, double port, std::string pin) {
  return inBackground(
      [address = std::move(address), port, pin = std::move(pin)](tm::Promise& promise) {
        HostApi api(address, toPort(port));
        const auto host = api.serverInfo();
        pairWithHost(api, host, pin);
        promise.resolve();
      });
}

tm::Promise MoonlightCore::unpair(std::string address, double port) {
  return inBackground([address = std::move(address), port](tm::Promise& promise) {
    HostApi api(address, toPort(port));
    api.unpair(api.serverInfo());
    promise.resolve();
  });
}

tm::Promise MoonlightCore::getApps(std::string address, double port) {
  return inBackground([address = std::move(address), port](tm::Promise& promise) {
    HostApi api(address, toPort(port));
    const auto host = api.serverInfo();
    tm::JSArray apps;
    for (const auto& app : api.apps(host)) {
      tm::JSObject object;
      object["id"] = static_cast<double>(app.id);
      object["title"] = app.title;
      object["hdrSupported"] = app.hdrSupported;
      object["running"] = host.currentAppId == app.id;
      apps.push_back(std::move(object));
    }
    promise.resolve(apps);
  });
}

tm::Promise MoonlightCore::getBoxArt(std::string address, double port, double appId) {
  return inBackground([address = std::move(address), port, appId](tm::Promise& promise) {
    HostApi api(address, toPort(port));
    const auto host = api.serverInfo();
    const auto png = api.boxArt(host, static_cast<int>(appId));
    promise.resolve(png.empty() ? std::string() : "data:image/png;base64," + base64(png));
  });
}

tm::Promise MoonlightCore::quitApp(std::string address, double port) {
  return inBackground([address = std::move(address), port](tm::Promise& promise) {
    HostApi api(address, toPort(port));
    api.quit(api.serverInfo());
    promise.resolve();
  });
}

bool MoonlightCore::canDecodeVideo(std::string codec, double width, double height, double fps) {
  return moonlight::canDecodeVideo(codec == "hevc" ? VideoCodec::HEVC : VideoCodec::H264,
                                   static_cast<int>(width), static_cast<int>(height),
                                   static_cast<int>(fps));
}

void MoonlightCore::setVideoSurface(std::string handle) {
  std::int64_t value = 0;
  if (!handle.empty()) value = static_cast<std::int64_t>(std::strtoull(handle.c_str(), nullptr, 10));
  StreamSession::setVideoSurface(value);
}

void MoonlightCore::setStreamListener(tm::Callback listener) {
  std::lock_guard<std::mutex> lock(shared_->listenerMutex);
  shared_->listener = std::move(listener);
}

bool MoonlightCore::canPlaySurround() { return moonlight::media::canPlaySurround(); }

tm::Promise MoonlightCore::startStream(std::string address, double port, double appId,
                                       double width, double height, double fps,
                                       double bitrateKbps, bool playAudioOnHost,
                                       bool allowHevc, bool requireHevc, bool surround) {
  auto shared = shared_;
  return inBackground([shared, address = std::move(address), port, appId, width, height, fps,
                       bitrateKbps, playAudioOnHost, allowHevc,
                       requireHevc, surround](tm::Promise& promise) {
    std::lock_guard<std::mutex> lock(shared->streamMutex);
    if (shared->session) {
      shared->session->stop(false);
      shared->session.reset();
    }
    HostApi api(address, toPort(port));
    auto host = api.serverInfo();
    if (!host.paired) throw std::runtime_error("not paired with " + host.name);
    if (requireHevc && !(host.codecModeSupport & SCM_HEVC)) {
      throw std::runtime_error(
          "This device can only play this resolution in HEVC, but " + host.name +
          " doesn't offer HEVC. Turn on HEVC in Sunshine, or choose a lower resolution.");
    }
    StreamConfig config;
    config.width = static_cast<int>(width);
    config.height = static_cast<int>(height);
    config.fps = static_cast<int>(fps);
    config.bitrateKbps = static_cast<int>(bitrateKbps);
    config.playAudioOnHost = playAudioOnHost;
    config.allowHevc = allowHevc;
    config.surround = surround;
    std::weak_ptr<Shared> weak = shared;
    auto session = std::make_shared<StreamSession>(
        std::move(host), static_cast<int>(appId), config, [weak](const StreamEvent& event) {
          if (auto owner = weak.lock()) owner->emit(event);
        });
    session->start();
    shared->session = std::move(session);
    promise.resolve();
  });
}

tm::Promise MoonlightCore::stopStream(bool quitApp) {
  auto shared = shared_;
  return inBackground([shared, quitApp](tm::Promise& promise) {
    std::shared_ptr<StreamSession> session;
    {
      std::lock_guard<std::mutex> lock(shared->streamMutex);
      session = std::move(shared->session);
    }
    if (session) session->stop(quitApp);
    promise.resolve();
  });
}

void MoonlightCore::sendGamepad(double controller, double activeMask, double buttons,
                                double leftTrigger, double rightTrigger, double leftX, double leftY,
                                double rightX, double rightY) {
  // Called for every controller change; must not wait on a lock held for
  // seconds by startStream.
  std::shared_ptr<StreamSession> session;
  {
    std::unique_lock<std::mutex> lock(shared_->streamMutex, std::try_to_lock);
    if (!lock.owns_lock()) return;
    session = shared_->session;
  }
  if (!session) return;
  session->sendGamepad(static_cast<int>(controller), static_cast<int>(activeMask),
                       static_cast<int>(buttons), toTrigger(leftTrigger), toTrigger(rightTrigger),
                       toStick(leftX), toStick(leftY), toStick(rightX), toStick(rightY));
}

void MoonlightCore::gamepadArrived(double controller, double activeMask, bool playStation) {
  std::shared_ptr<StreamSession> session;
  {
    std::unique_lock<std::mutex> lock(shared_->streamMutex, std::try_to_lock);
    if (!lock.owns_lock()) return;
    session = shared_->session;
  }
  if (session) {
    session->gamepadArrived(static_cast<int>(controller), static_cast<int>(activeMask),
                            playStation);
  }
}

}  // namespace moonlight
