#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace moonlight::media {

// Decodes H.264 or HEVC with Vega's hardware decoder (MediaTransform) and shows each
// picture as soon as it is decoded on the app's video surface
// (IMediaSurface). Unlike the W3C media player there is no playback buffer,
// so frames are on screen within a frame or two of arriving, and no
// keyframes are needed beyond the first one.
class DirectVideoRenderer {
 public:
  using Logger = std::function<void(const std::string&)>;

  explicit DirectVideoRenderer(Logger logger);
  ~DirectVideoRenderer();

  DirectVideoRenderer(const DirectVideoRenderer&) = delete;
  DirectVideoRenderer& operator=(const DirectVideoRenderer&) = delete;

  // Creates the decoder and binds its output to the given window (the
  // KeplerVideoSurfaceView's handle). Throws on failure.
  void start(std::int64_t windowHandle, bool hevc, int width, int height, int fps);

  // Queues one Annex B access unit. Returns false if the decoder had no
  // free input buffer, in which case the caller should request a keyframe.
  bool submit(const std::vector<std::uint8_t>& accessUnit,
              std::uint64_t presentationTimeUs,
              bool keyframe);

  void stop();

  struct Stats {
    std::uint64_t submitted = 0;
    std::uint64_t shown = 0;
    std::uint64_t dropped = 0;
    // Average time from handing a frame to the decoder until it was ready
    // to show, over the frames decoded since the previous call; -1 if none.
    int decodeMs = -1;
  };
  Stats takeStats();

  struct State;  // Shared with the display's buffer-release callback.

 private:
  void outputLoop();

  Logger logger_;
  std::shared_ptr<State> state_;
  std::atomic<bool> running_{false};
  std::thread outputThread_;
};

}  // namespace moonlight::media
