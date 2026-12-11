#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>

namespace moonlight::media {

// The host's Opus stream layout, as moonlight-common-c negotiated it.
struct OpusLayout {
  int sampleRate = 48000;
  int channels = 2;
  int streams = 1;
  int coupledStreams = 1;
  int samplesPerFrame = 240;
  unsigned char mapping[8] = {0, 1, 2, 3, 4, 5, 6, 7};
};

// Plays the host's Opus audio with almost no buffering, written straight to
// Vega's low-latency audio output (AudioStream) instead of going through the
// W3C media player and its several hundred milliseconds of buffer.
// Stereo is decoded by Vega's Opus decoder (MediaTransform). 5.1 is
// multistream Opus, which that decoder can't be configured for, so it is
// decoded with libopus as each packet arrives.
class DirectAudioRenderer {
 public:
  using Logger = std::function<void(const std::string&)>;

  explicit DirectAudioRenderer(Logger logger);
  ~DirectAudioRenderer();

  DirectAudioRenderer(const DirectAudioRenderer&) = delete;
  DirectAudioRenderer& operator=(const DirectAudioRenderer&) = delete;

  // Opens the decoder and the audio output. Throws on failure.
  void start(const OpusLayout& layout);

  // Queues one Opus packet. Lost packets (null data) are skipped.
  void submit(const char* data, int size);

  void stop();

  // Sound waiting to be heard, in milliseconds (decoding plus the output's
  // queue); -1 if not known yet.
  int delayMs();

  struct State;  // Shared with the decoder's callbacks.

 private:
  void outputLoop();
  void softwareOutputLoop();
  // Plays the block in state's pcm, decoded from a packet that arrived at
  // `arrived` (zero if unknown).
  void play(State& state, std::chrono::steady_clock::time_point arrived);
  // Tracks how much sound the output normally holds and decides when to
  // drop some because it is running behind.
  void measureQueue(State& state, std::int64_t presented, int queuedMs);
  // While the PC sends no sound, feeds the output silence so it keeps going.
  void keepAlive(State& state);

  Logger logger_;
  std::shared_ptr<State> state_;
  std::atomic<bool> running_{false};
  std::thread outputThread_;
};

// Whether the audio output takes 5.1 sound as plain 16-bit PCM at 48 kHz.
// The device may mix it down for stereo speakers. False if the query fails.
bool canPlaySurround();

}  // namespace moonlight::media
