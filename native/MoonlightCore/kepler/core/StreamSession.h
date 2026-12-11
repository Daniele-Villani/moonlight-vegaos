#pragma once

#include "core/HostApi.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace moonlight {

namespace media {
class DirectVideoRenderer;
class DirectAudioRenderer;
struct OpusLayout;
}  // namespace media

struct StreamConfig {
  int width = 1920;
  int height = 1080;
  int fps = 60;
  int bitrateKbps = 20000;
  bool playAudioOnHost = false;
  // Offer HEVC as well as H.264; the host picks HEVC if it can encode it.
  bool allowHevc = false;
  // Ask for 5.1 sound instead of stereo.
  bool surround = false;
};

// Something for the UI: "stage" (connection progress, message = stage
// name), "started", "stats" (values), "status" (message = "ok" / "poor"),
// "log", "ended" (message = reason, empty for a normal end).
struct StreamEvent {
  std::string type;
  std::string message;
  std::map<std::string, double> values;
};

// One streaming session: launches the app on the host and runs the
// moonlight-common-c connection, with video and audio going straight to
// Vega's hardware decoders. Only one session can exist at a time (the
// protocol library is a singleton).
class StreamSession {
 public:
  using Listener = std::function<void(const StreamEvent&)>;

  // The app's video surface (KeplerVideoSurfaceView handle); 0 when gone.
  static void setVideoSurface(std::int64_t windowHandle);

  StreamSession(HostInfo host, int appId, StreamConfig config, Listener listener);
  ~StreamSession();

  StreamSession(const StreamSession&) = delete;
  StreamSession& operator=(const StreamSession&) = delete;

  // Launches the app and connects. Blocks until the stream is running;
  // throws on failure.
  void start();

  // Ends the stream; quits the app on the host if asked. Safe to call more
  // than once and from any thread.
  void stop(bool quitApp);

  // Gamepad state in moonlight-common-c terms (Xbox layout).
  // controller: player number from 0; activeMask: one bit per player in use.
  void sendGamepad(int controller, int activeMask, int buttons, std::uint8_t leftTrigger, std::uint8_t rightTrigger,
                   std::int16_t leftX, std::int16_t leftY, std::int16_t rightX,
                   std::int16_t rightY);
  // Announces the gamepad, so the host emulates the matching kind.
  void gamepadArrived(int controller, int activeMask, bool playStation);

  // C callbacks from moonlight-common-c, forwarded to the active session.
  int onVideoSetup(int videoFormat, int width, int height, int fps);
  void onVideoCleanup();
  int onVideoFrame(void* decodeUnit);
  int onAudioInit(const media::OpusLayout& layout);
  void onAudioCleanup();
  void onAudioPacket(char* data, int size);
  void onStage(const char* name, bool failed, int error);
  void onConnectionStarted();
  void onConnectionTerminated(int error);
  void onConnectionStatus(int status);
  void onLog(const std::string& message);

 private:
  void emit(StreamEvent event);
  void emitStats();

  HostInfo host_;
  int appId_;
  StreamConfig config_;
  Listener listener_;

  std::mutex lifecycleMutex_;
  std::atomic<bool> connected_{false};
  std::atomic<bool> stopped_{false};
  std::string rtspUrl_;

  std::unique_ptr<media::DirectVideoRenderer> video_;
  std::unique_ptr<media::DirectAudioRenderer> audio_;
  std::vector<std::uint8_t> frame_;  // Video thread only.

  std::atomic<int> audioChannels_{0};  // Set by the audio thread.
  bool hevc_ = false;  // Video thread only: the format the host chose.
  std::uint64_t framesReceived_ = 0;  // Video thread only.
  std::uint64_t framesReceivedAtLastStats_ = 0;
  std::chrono::steady_clock::time_point lastStats_{};
};

}  // namespace moonlight
