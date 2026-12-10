#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>

namespace moonlight::media {

// Plays the host's Opus audio with almost no buffering: each packet is
// decoded by Vega's Opus decoder (MediaTransform) and the sound is written
// straight to Vega's low-latency audio output (AudioStream), instead of
// going through the W3C media player and its several hundred milliseconds
// of buffer.
class DirectAudioRenderer {
 public:
  using Logger = std::function<void(const std::string&)>;

  explicit DirectAudioRenderer(Logger logger);
  ~DirectAudioRenderer();

  DirectAudioRenderer(const DirectAudioRenderer&) = delete;
  DirectAudioRenderer& operator=(const DirectAudioRenderer&) = delete;

  // Opens the decoder and the audio output. Throws on failure.
  void start(int sampleRate, int channelCount, int samplesPerFrame);

  // Queues one Opus packet. Lost packets (null data) are skipped.
  void submit(const char* data, int size);

  void stop();

  // Sound waiting to be heard, in milliseconds (decoding plus the output's
  // queue); -1 if not known yet.
  int delayMs();

  struct State;  // Shared with the decoder's callbacks.

 private:
  void outputLoop();

  Logger logger_;
  std::shared_ptr<State> state_;
  std::atomic<bool> running_{false};
  std::thread outputThread_;
};

}  // namespace moonlight::media
