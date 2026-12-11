#pragma once

#include <Kepler/turbomodule/KeplerTurboModule.h>

#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace moonlight {

class StreamSession;

namespace tm = com::amazon::kepler::turbomodule;

// The JavaScript-facing API (see src/turbo-modules/MoonlightCore.ts).
// Network work runs on background threads and settles a Promise.
class MoonlightCore : public tm::KeplerTurboModule {
 public:
  MoonlightCore();
  ~MoonlightCore() override;

  void aggregateMethods(tm::MethodAggregator<tm::KeplerTurboModule>& methods) const noexcept override;

  tm::Promise discoverHosts(double timeoutMs);
  tm::Promise getServerInfo(std::string address, double port);
  // Sends Wake-on-LAN packets; false if the MAC address is unusable.
  bool wakeHost(std::string mac, tm::JSArray addresses);
  std::string makePin();
  tm::Promise pair(std::string address, double port, std::string pin);
  tm::Promise unpair(std::string address, double port);
  tm::Promise getApps(std::string address, double port);
  tm::Promise getBoxArt(std::string address, double port, double appId);
  tm::Promise quitApp(std::string address, double port);
  // Whether the audio output takes 5.1 sound (it may mix it down itself).
  bool canPlaySurround();
  bool canDecodeVideo(std::string codec, double width, double height, double fps);

  void setVideoSurface(std::string handle);
  void setStreamListener(tm::Callback listener);
  tm::Promise startStream(std::string address, double port, double appId, double width,
                          double height, double fps, double bitrateKbps, bool playAudioOnHost, bool allowHevc,
                          bool requireHevc, bool surround);
  tm::Promise stopStream(bool quitApp);
  void sendGamepad(double controller, double activeMask, double buttons, double leftTrigger,
                   double rightTrigger, double leftX, double leftY, double rightX,
                   double rightY);
  void gamepadArrived(double controller, double activeMask, bool playStation);

 private:
  struct Shared;
  std::shared_ptr<Shared> shared_;
};

}  // namespace moonlight
