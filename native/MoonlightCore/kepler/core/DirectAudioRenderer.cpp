#include "core/DirectAudioRenderer.h"

#include <apmf/apmf_base.h>
#include <apmf/data_object.h>
#include <apmf/process.h>
#include <apmf/ptr.h>

#include <apmf/iface/com/amazon/apmf/IByteBufferMapping.h>
#include <apmf/iface/com/amazon/apmf/IMutableByteBufferMapping.h>
#include <apmf/iface/com/amazon/apmf/IProcess.h>
#include <apmf/iface/com/amazon/kepler/audio/AudioAttributes.h>
#include <apmf/iface/com/amazon/kepler/audio/AudioConfig.h>
#include <apmf/iface/com/amazon/kepler/audio/AudioContentType.h>
#include <apmf/iface/com/amazon/kepler/audio/AudioFlags.h>
#include <apmf/iface/com/amazon/kepler/audio/AudioStreamTag.h>
#include <apmf/iface/com/amazon/kepler/audio/AudioUsage.h>
#include <apmf/iface/com/amazon/kepler/audio/AudioDeviceType.h>
#include <apmf/iface/com/amazon/kepler/audio/ChannelMask.h>
#include <apmf/iface/com/amazon/kepler/audio/IAudioManager.h>
#include <apmf/iface/com/amazon/kepler/audio/IAudioManagerFactory.h>
#include <opus_multistream.h>
#include <apmf/iface/com/amazon/kepler/audio/IAudioFocus.h>
#include <apmf/iface/com/amazon/kepler/audio/IAudioFocusAttributes.h>
#include <apmf/iface/com/amazon/kepler/audio/IAudioFocusAttributesBuilder.h>
#include <apmf/iface/com/amazon/kepler/audio/IAudioFocusSession.h>
#include <apmf/iface/com/amazon/kepler/audio/IAudioStream.h>
#include <apmf/iface/com/amazon/kepler/audio/IAudioStreamPlayback.h>
#include <apmf/iface/com/amazon/kepler/audio/IAudioStreamPlaybackBuilder.h>
#include <apmf/iface/com/amazon/kepler/audio/SampleFormat.h>
#include <apmf/iface/com/amazon/kepler/audio/SampleLayout.h>
#include <apmf/iface/com/amazon/kepler/buffer/IBuffer.h>
#include <apmf/iface/com/amazon/kepler/buffer/IBufferGroup.h>
#include <apmf/iface/com/amazon/kepler/buffer_queue/Frame.h>
#include <apmf/iface/com/amazon/kepler/buffer_queue/IBufferQueue.h>
#include <apmf/iface/com/amazon/kepler/buffer_queue/IBufferQueueModuleFactory.h>
#include <apmf/iface/com/amazon/kepler/buffer_queue/IBufferQueueReader.h>
#include <apmf/iface/com/amazon/kepler/buffer_queue/IBufferQueueWriter.h>
#include <apmf/iface/com/amazon/kepler/graphics/BufferMime.h>
#include <apmf/iface/com/amazon/kepler/graphics/BufferPixelFormat.h>
#include <apmf/iface/com/amazon/kepler/graphics/BufferUsage.h>
#include <apmf/iface/com/amazon/kepler/graphics/IGraphicsModule.h>
#include <apmf/iface/com/amazon/kepler/media_descriptor/AudioSampleFormat.h>
#include <apmf/iface/com/amazon/kepler/media_descriptor/CodecMimeType.h>
#include <apmf/iface/com/amazon/kepler/media_descriptor/IAudioDecoderFeatures.h>
#include <apmf/iface/com/amazon/kepler/media_descriptor/IAudioFormat.h>
#include <apmf/iface/com/amazon/kepler/media_descriptor/IMediaConfig.h>
#include <apmf/iface/com/amazon/kepler/media_descriptor/IMediaDescriptorFactory.h>
#include <apmf/iface/com/amazon/kepler/media_descriptor/IMediaFormat.h>
#include <apmf/iface/com/amazon/kepler/media_transform/IMediaFactory.h>
#include <apmf/iface/com/amazon/kepler/media_transform/IMediaTransform.h>
#include <apmf/iface/com/amazon/kepler/media_transform/IMediaTransformListener.h>
#include <apmf/iface/com/amazon/kepler/media_transform/MediaFrameMetadata.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <exception>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace moonlight::media {

namespace {

namespace kap = apmf::iface::com::amazon::apmf;
namespace kau = apmf::iface::com::amazon::kepler::audio;
namespace kb = apmf::iface::com::amazon::kepler::buffer;
namespace kbq = apmf::iface::com::amazon::kepler::buffer_queue;
namespace kg = apmf::iface::com::amazon::kepler::graphics;
namespace kmd = apmf::iface::com::amazon::kepler::media_descriptor;
namespace kmt = apmf::iface::com::amazon::kepler::media_transform;

using Clock = std::chrono::steady_clock;

// Compressed-packet slots the decoder reads from. Packets are a few hundred
// bytes; 4 KB each leaves plenty of room.
constexpr int kInputBuffers = 8;
constexpr int kInputBufferWidth = 2048;  // x 2 bytes per YUYV pixel = 4 KB

// How long submit() waits for a free decoder input slot before dropping
// the packet.
constexpr auto kInputWait = std::chrono::milliseconds(5);

// Decoded sound older than this (since its packet arrived) is dropped
// instead of played, so a hiccup can't leave the audio permanently behind.
constexpr auto kMaxAge = std::chrono::milliseconds(60);

// Most sound allowed in the output's queue before decoded sound is dropped:
// the TV's audio clock running a little slower than the PC's would otherwise
// build up delay over a long session. 60 ms suits the TV's speakers in
// low-latency mode. Bluetooth headphones take sound in large blocks and only
// start playing once almost a second has piled up; once playing they need
// little more than one block queued, so that pile-up is dropped.
constexpr int kMinQueueLimitMs = 60;
constexpr int kStartBlocks = 1;
// Each time the output runs dry the limit rises one block, up to this.
constexpr int kMaxQueueLimitMs = 200;
// The queue is judged by its lowest level over each window, which ignores
// the ups and downs of block-sized writes, and must stay above the limit
// for this many windows in a row before sound is dropped.
constexpr auto kQueueWindow = std::chrono::seconds(1);
constexpr int kWindowsBeforeTrim = 2;

// The PC sends nothing while the game is silent. Without sound the output
// stops, and Bluetooth then waits for almost a second of sound before it
// plays again. So after this long without sound the output is fed silence,
// one block per block played, to keep it running at the same delay.
constexpr auto kSilenceAfter = std::chrono::milliseconds(100);

// What the decoder outputs. It refuses 16-bit and by default gives 4-byte
// samples, which are either float or 32-bit integers.
enum class DecodedFormat { Unknown, Float32, Int32, Int16 };

const char* formatName(DecodedFormat format) {
  switch (format) {
    case DecodedFormat::Float32: return "32-bit float";
    case DecodedFormat::Int32: return "32-bit integer";
    case DecodedFormat::Int16: return "16-bit";
    default: return "unknown";
  }
}

// For a decoder that didn't accept an explicit format: works out whether its
// 4-byte samples are float or integer from the first block that isn't silent
// (float audio stays within about -1..1; integer audio is far larger).
DecodedFormat detectFourByteFormat(const std::uint8_t* data, std::size_t count) {
  bool anySound = false;
  for (std::size_t i = 0; i < count; ++i) {
    float f;
    std::int32_t n;
    std::memcpy(&f, data + i * 4, 4);
    std::memcpy(&n, data + i * 4, 4);
    if (n == 0) continue;
    anySound = true;
    if (!(f >= -4.0f && f <= 4.0f)) return DecodedFormat::Int32;
  }
  return anySound ? DecodedFormat::Float32 : DecodedFormat::Unknown;
}

std::int16_t clampToInt16(float sample) {
  const float scaled = sample * 32767.0f;
  if (scaled >= 32767.0f) return 32767;
  if (scaled <= -32768.0f) return -32768;
  return static_cast<std::int16_t>(scaled);
}

}  // namespace

struct DirectAudioRenderer::State {
  int sampleRate = 48000;
  int channels = 2;
  int frameDurationUs = 5000;

  apmf::Ptr<kau::IAudioFocusSession> focusSession;
  apmf::Ptr<kau::IAudioStreamPlayback> playback;

  apmf::Ptr<kbq::IBufferQueue> inputQueue;
  apmf::Ptr<kbq::IBufferQueueWriter> writer;
  apmf::Ptr<kmt::IMediaTransformListener> transformListener;
  apmf::Ptr<kmt::IMediaTransform> transform;
  apmf::Ptr<kbq::IBufferQueueReader> reader;
  std::vector<apmf::Ptr<kb::IBufferGroup>> inputBuffers;

  // Network thread only.
  std::vector<kbq::Frame> spareInput;
  std::uint64_t nextPts = 0;
  std::uint64_t inputDropped = 0;

  // When each packet (by presentation time) was handed to the decoder.
  std::mutex timingMutex;
  std::unordered_map<std::uint64_t, Clock::time_point> submittedAt;

  DecodedFormat decodedFormat = DecodedFormat::Unknown;

  // Output thread only.
  std::vector<std::uint8_t> raw;
  std::vector<std::int16_t> pcm;
  std::vector<std::int16_t> pending;  // Decoded, not yet written.
  int chunkFrames = 768;
  std::uint64_t timingReports = 0;
  std::uint64_t writeFailures = 0;
  std::int64_t framesWritten = 0;
  std::uint64_t played = 0;
  std::uint64_t tooLate = 0;
  std::uint64_t trimmed = 0;
  // Queue control (see kMinQueueLimitMs).
  bool outputPlaying = false;     // Has the output presented any sound yet?
  Clock::time_point windowStart;
  int windowMinMs = -1;           // Lowest queue in the current window.
  int queueLimitMs = -1;          // Set once the block size is known.
  int windowsAbove = 0;           // Windows in a row above the limit.
  int trimMs = 0;                 // Sound still to drop to get back under it.
  std::int64_t lastPresented = -1;
  std::int64_t capacityFrames = 0;  // Most the output can hold.
  Clock::time_point playingSince;
  Clock::time_point lastSound;      // Last decoded sound handed to play().
  Clock::time_point lastSilence;    // Last silent block written.
  std::uint64_t silentBlocks = 0;
  std::vector<std::int16_t> silence;
  bool inSilence = false;
  std::uint64_t decodeUsTotal = 0;
  std::uint64_t decodeCount = 0;

  std::atomic<int> delayMs{-1};

  // 5.1 only: libopus decodes on the network thread and hands blocks to the
  // output thread here.
  OpusMSDecoder* opus = nullptr;
  std::vector<std::int16_t> decodeBuffer;  // Network thread only.
  std::mutex decodedMutex;
  std::condition_variable decodedReady;
  std::deque<std::pair<std::vector<std::int16_t>, Clock::time_point>> decoded;

  ~State() {
    if (opus) opus_multistream_decoder_destroy(opus);
  }
};

namespace {

// The decoder crashes on start without a listener (as the video one does).
struct TransformListener
    : apmf::ApmfBase<TransformListener, kmt::IMediaTransformListener> {
  void onStart() {}
  void onStop() {}
  void onFlush() {}
};

apmf::Ptr<kg::BufferUsage> inputUsage() {
  return apmf::MakeBuilderFor<kg::BufferUsage>()
      ->scanOut(false)
      ->gpuWrite(false)
      ->gpuRead(false)
      ->cameraWrite(false)
      ->cameraRead(false)
      ->secured(false)
      ->softwareReadOften(false)
      ->softwareReadRarely(false)
      ->softwareWriteOften(true)
      ->softwareWriteRarely(false)
      ->hardwareVideoDecoder(false)
      ->hardwareVideoEncoder(false)
      ->decrypt(false)
      ->build()
      .QueryInterface<kg::BufferUsage>();
}

}  // namespace

DirectAudioRenderer::DirectAudioRenderer(Logger logger)
    : logger_(std::move(logger)) {}

DirectAudioRenderer::~DirectAudioRenderer() { stop(); }

void DirectAudioRenderer::start(const OpusLayout& layout) {
  const int sampleRate = layout.sampleRate;
  const int channelCount = layout.channels;
  const int samplesPerFrame = layout.samplesPerFrame;
  const bool surround = channelCount == 6;
  if (channelCount != 1 && channelCount != 2 && !surround) {
    throw std::runtime_error("unsupported audio layout: " + std::to_string(channelCount) +
                             " channels");
  }
  auto state = std::make_shared<State>();
  state->sampleRate = sampleRate;
  state->channels = channelCount;
  if (samplesPerFrame > 0) {
    state->frameDurationUs =
        static_cast<int>(1000000LL * samplesPerFrame / sampleRate);
  }
  auto process = apmf::GetProcessObject();

  // Audio focus: tells the system this app is now playing sound.
  int focusSessionId = -1;
  try {
    auto focus = process->getComponent("/com.amazon.kepler.audiofocus")
                     .QueryInterface<kau::IAudioFocus>();
    state->focusSession = focus->makeAudioFocusSession();
    state->focusSession->requestAudioFocus(
        focus->makeAudioFocusAttributesBuilder()->usage(kau::AudioUsage::MEDIA)->build());
    focusSessionId = state->focusSession->getSessionId();
  } catch (const std::exception& error) {
    logger_(std::string("audio focus unavailable: ") + error.what());
  }

  // Output: 16-bit PCM in the system's low-latency mode, with the smallest
  // buffer it allows.
  auto streams = process->getComponent("/com.amazon.kepler.audiostream")
                     .QueryInterface<kau::IAudioStream>();
  // 5.1 in Opus/Vorbis order (front left, front right, centre, LFE, rear
  // left, rear right) once decoded with the host's mapping.
  kau::AudioConfig config{sampleRate, kau::SampleFormat::PCM_16_BIT,
                          surround               ? kau::ChannelMask::MASK_5POINT1
                          : channelCount == 2    ? kau::ChannelMask::MASK_STEREO
                                                 : kau::ChannelMask::MASK_MONO,
                          kau::SampleLayout::INTERLEAVED};
  kau::AudioFlags flags{};
  flags.lowLatency = true;
  kau::AudioAttributes attributes{kau::AudioContentType::GAME, kau::AudioUsage::MEDIA,
                                  flags, kau::AudioStreamTag{""}};
  std::int32_t minFrames = 0;
  std::int32_t minCount = 0;
  try {
    streams->queryMinimumBufferInfo(config, attributes, &minFrames, &minCount);
  } catch (const std::exception& error) {
    logger_(std::string("audio buffer size query failed: ") + error.what());
  }
  auto builder = streams->makeAudioPlaybackBuilder();
  builder->audioConfig(config);
  builder->audioAttributes(attributes);
  if (minFrames > 0) builder->framesPerBuffer(minFrames);
  if (minCount > 0) builder->bufferCount(minCount);
  if (focusSessionId >= 0) builder->audioFocusSessionId(focusSessionId);
  state->playback = builder->build();
  if (!state->playback->initCheck()) {
    throw std::runtime_error("audio output failed to initialise");
  }

  if (surround) {
    int error = OPUS_OK;
    state->opus = opus_multistream_decoder_create(sampleRate, channelCount, layout.streams,
                                                  layout.coupledStreams, layout.mapping, &error);
    if (!state->opus || error != OPUS_OK) {
      throw std::runtime_error(std::string("surround decoder failed to start: ") +
                               opus_strerror(error));
    }
    state->decodedFormat = DecodedFormat::Int16;
    state->decodeBuffer.resize(static_cast<std::size_t>(std::max(samplesPerFrame, 960) *
                                                        channelCount));
    state->chunkFrames = std::max(state->playback->getFramesPerBuffer(), 1);
  state->capacityFrames = static_cast<std::int64_t>(state->chunkFrames) *
                          std::max(state->playback->getBufferCount(), 1);
    state->playback->start();
    logger_("direct audio started (" + std::to_string(sampleRate) + " Hz, 5.1 surround via " +
            "libopus, output buffer " + std::to_string(state->playback->getFramesPerBuffer()) +
            " x " + std::to_string(state->playback->getBufferCount()) + ", output latency " +
            std::to_string(state->playback->getLatencyInMs()) + " ms)");
    state_ = state;
    running_ = true;
    outputThread_ = std::thread([this] { softwareOutputLoop(); });
    return;
  }

  // Decoder: Vega's Opus decoder. Ask for float samples so the format is
  // known; if it refuses, take its default and detect the format later.
  auto queues = process->getComponent("/com.amazon.kepler.buffer_queue")
                    .QueryInterface<kbq::IBufferQueueModuleFactory>();
  kap::Uuid password{};
  state->inputQueue = queues->createBufferQueue(&password);
  state->writer = state->inputQueue->attachAsWriter(password, nullptr);
  auto descriptors = process->getComponent("/com.amazon.kepler.media_descriptor")
                         .QueryInterface<kmd::IMediaDescriptorFactory>();
  auto transforms = process->getComponent("/com.amazon.kepler.media_transform")
                        .QueryInterface<kmt::IMediaFactory>();
  state->transformListener = apmf::Ptr<TransformListener>::Make();
  const auto createDecoder = [&](bool askFloat) {
    auto mediaConfig = descriptors->createMediaConfigForAudioDecoder();
    mediaConfig.QueryInterface<kmd::IMediaFormat>()->setMime(kmd::CodecMimeType::MIME_OPUS);
    auto format = mediaConfig.QueryInterface<kmd::IAudioFormat>();
    format->setChannelCount(channelCount);
    format->setSampleRate(sampleRate);
    if (askFloat) format->setSampleFormat(kmd::AudioSampleFormat::F32LE);
    mediaConfig.QueryInterface<kmd::IAudioDecoderFeatures>()->requiresFramedInput();
    return transforms->createTransform(
        mediaConfig, state->transformListener, state->inputQueue);
  };
  try {
    state->transform = createDecoder(true);
    state->decodedFormat = DecodedFormat::Float32;
  } catch (const std::exception& error) {
    logger_(std::string("audio decoder refused float output (") + error.what() +
            "), using its default");
    state->transform = createDecoder(false);
  }

  auto graphics = process->getComponent("/com.amazon.kepler.graphics")
                      .QueryInterface<kg::IGraphicsModule>();
  const auto usage = inputUsage();
  for (int i = 0; i < kInputBuffers; ++i) {
    state->inputBuffers.push_back(graphics->createGraphicsBuffer(
        kInputBufferWidth, 1, kg::BufferPixelFormat::YUYV, kg::BufferMime::NONE, usage));
  }
  state->writer->addBuffers(apmf::detail::ArrayView<apmf::Ptr<kb::IBufferGroup> const>(
      state->inputBuffers.data(), state->inputBuffers.size()));
  state->reader = state->transform->getOutputBufferQueue()->attachAsReader(nullptr);
  state->transform->startAsync();
  state->chunkFrames = std::max(state->playback->getFramesPerBuffer(), 1);
  state->capacityFrames = static_cast<std::int64_t>(state->chunkFrames) *
                          std::max(state->playback->getBufferCount(), 1);
  state->playback->start();

  logger_("direct audio started (" + std::to_string(sampleRate) + " Hz, " +
          std::to_string(channelCount) + " ch, output buffer " +
          std::to_string(state->playback->getFramesPerBuffer()) + " x " +
          std::to_string(state->playback->getBufferCount()) + ", output latency " +
          std::to_string(state->playback->getLatencyInMs()) + " ms)");

  state_ = state;
  running_ = true;
  outputThread_ = std::thread([this] { outputLoop(); });
}

void DirectAudioRenderer::submit(const char* data, int size) {
  auto state = state_;
  if (!state || !running_) return;
  // A lost packet: nothing to decode. The output plays on through the gap.
  if (!data || size <= 0) return;
  if (state->opus) {
    const auto arrived = Clock::now();
    const int frames = opus_multistream_decode(
        state->opus, reinterpret_cast<const unsigned char*>(data), size,
        state->decodeBuffer.data(),
        static_cast<int>(state->decodeBuffer.size() / state->channels), 0);
    if (frames <= 0) {
      if (++state->inputDropped == 1 || state->inputDropped % 100 == 0) {
        logger_(std::string("surround packet not decoded (") + opus_strerror(frames) +
                "), skipped: " + std::to_string(state->inputDropped));
      }
      return;
    }
    std::vector<std::int16_t> block(
        state->decodeBuffer.begin(),
        state->decodeBuffer.begin() + static_cast<std::ptrdiff_t>(frames * state->channels));
    {
      std::lock_guard<std::mutex> lock(state->decodedMutex);
      state->decoded.emplace_back(std::move(block), arrived);
    }
    state->decodedReady.notify_one();
    return;
  }
  const auto pts = (state->nextPts += static_cast<std::uint64_t>(state->frameDurationUs));

  kbq::Frame frame;
  const auto deadline = Clock::now() + kInputWait;
  if (!state->spareInput.empty()) {
    frame = std::move(state->spareInput.back());
    state->spareInput.pop_back();
  }
  while (!frame.bufferGroup) {
    const auto status = state->writer->tryDequeueFrame(&frame);
    if (status == kbq::DequeueStatus::FRAME_OK && frame.bufferGroup) break;
    if (status == kbq::DequeueStatus::QUEUE_CLOSED) return;
    if (Clock::now() >= deadline) {
      if (++state->inputDropped == 1 || state->inputDropped % 100 == 0) {
        logger_("audio decoder input full, dropped packets: " +
                std::to_string(state->inputDropped));
      }
      return;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  try {
    auto buffers = frame.bufferGroup->getBuffers();
    if (buffers.size() == 0 || buffers[0]->getSize() < size) {
      throw std::runtime_error("audio packet of " + std::to_string(size) +
                               " bytes does not fit the decoder input");
    }
    auto mapping = buffers[0]->mapForWriteOnly();
    auto* target = reinterpret_cast<std::uint8_t*>(
        static_cast<std::uintptr_t>(mapping->getMapPointer().pointer));
    if (target) std::memcpy(target, data, static_cast<std::size_t>(size));
    mapping->close();
    if (!target) throw std::runtime_error("audio decoder input mapped to null");
  } catch (...) {
    // Keep the slot for the next packet so a failure never loses it.
    state->spareInput.push_back(std::move(frame));
    throw;
  }

  frame.metaData = apmf::MakeBuilderFor<kmt::MediaFrameMetadata>()
                       ->presentationTimeUs(pts)
                       ->length(size)
                       ->isSyncFrame(true)
                       ->hasCodecConfig(false)
                       ->hasFormatChanged(false)
                       ->isLastFrame(false)
                       ->build();
  {
    std::lock_guard<std::mutex> lock(state->timingMutex);
    // Packets the decoder skipped never come back; don't let them pile up.
    if (state->submittedAt.size() > 400) state->submittedAt.clear();
    state->submittedAt[pts] = Clock::now();
  }
  state->writer->enqueueFrame(frame);
}

void DirectAudioRenderer::outputLoop() {
  auto state = state_;
  const int bytesPerFrame = state->channels * 2;
  bool loggedFormat = false;
  while (running_) {
    kbq::Frame frame;
    kbq::DequeueStatus status;
    try {
      status = state->reader->tryDequeueFrame(&frame);
    } catch (const std::exception& error) {
      logger_(std::string("audio decoder output error: ") + error.what());
      break;
    }
    if (status == kbq::DequeueStatus::QUEUE_CLOSED) break;
    if (status != kbq::DequeueStatus::FRAME_OK || !frame.bufferGroup) {
      keepAlive(*state);
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      continue;
    }

    std::int32_t length = 0;
    std::uint64_t pts = 0;
    if (auto metadata = frame.metaData
                            ? frame.metaData.TryQueryInterface<kmt::MediaFrameMetadata>()
                            : nullptr) {
      length = metadata->length();
      pts = metadata->presentationTimeUs();
    }
    Clock::time_point arrived{};
    {
      std::lock_guard<std::mutex> lock(state->timingMutex);
      auto found = state->submittedAt.find(pts);
      if (found != state->submittedAt.end()) {
        arrived = found->second;
        state->submittedAt.erase(found);
      }
    }

    // Copy the sound out and hand the buffer straight back to the decoder.
    state->raw.clear();
    try {
      auto buffers = frame.bufferGroup->getBuffers();
      if (buffers.size() > 0 && length > 0) {
        length = std::min(length, buffers[0]->getSize());
        auto mapping = buffers[0]->mapForRead();
        const auto* source = reinterpret_cast<const std::uint8_t*>(
            static_cast<std::uintptr_t>(mapping->getMapPointer().pointer));
        if (source) state->raw.assign(source, source + length);
        mapping->close();
      }
    } catch (const std::exception& error) {
      logger_(std::string("audio decoder output unreadable: ") + error.what());
    }
    try {
      state->reader->enqueueFrame(frame);
    } catch (...) {
    }
    if (state->raw.empty()) continue;

    // Convert to the output's 16-bit samples.
    const int expectedFrames =
        static_cast<int>(1LL * state->sampleRate * state->frameDurationUs / 1000000);
    if (state->decodedFormat == DecodedFormat::Unknown &&
        state->raw.size() == static_cast<std::size_t>(expectedFrames * bytesPerFrame)) {
      state->decodedFormat = DecodedFormat::Int16;
    }
    if (state->decodedFormat == DecodedFormat::Unknown) {
      state->decodedFormat =
          detectFourByteFormat(state->raw.data(), state->raw.size() / 4);
      if (state->decodedFormat != DecodedFormat::Unknown) loggedFormat = false;
    }
    if (state->decodedFormat == DecodedFormat::Int16) {
      state->pcm.resize(state->raw.size() / 2);
      std::memcpy(state->pcm.data(), state->raw.data(), state->pcm.size() * 2);
    } else {
      const std::size_t count = state->raw.size() / 4;
      state->pcm.resize(count);
      for (std::size_t i = 0; i < count; ++i) {
        const auto* sample = state->raw.data() + i * 4;
        if (state->decodedFormat == DecodedFormat::Float32) {
          float value;
          std::memcpy(&value, sample, 4);
          state->pcm[i] = clampToInt16(value);
        } else if (state->decodedFormat == DecodedFormat::Int32) {
          std::int32_t value;
          std::memcpy(&value, sample, 4);
          state->pcm[i] = static_cast<std::int16_t>(value >> 16);
        } else {
          state->pcm[i] = 0;  // Silent so far, format not known yet.
        }
      }
    }

    if (!loggedFormat) {
      loggedFormat = true;
      logger_("decoded audio: " + std::to_string(state->raw.size()) + " bytes for " +
              std::to_string(expectedFrames) + " frames, " +
              formatName(state->decodedFormat));
    }

    play(*state, arrived);
  }
}

void DirectAudioRenderer::softwareOutputLoop() {
  auto state = state_;
  while (running_) {
    Clock::time_point arrived;
    {
      std::unique_lock<std::mutex> lock(state->decodedMutex);
      state->decodedReady.wait_for(lock, std::chrono::milliseconds(5),
                                   [&] { return !state->decoded.empty() || !running_; });
      if (state->decoded.empty()) {
        lock.unlock();
        keepAlive(*state);
        continue;
      }
      state->pcm = std::move(state->decoded.front().first);
      arrived = state->decoded.front().second;
      state->decoded.pop_front();
    }
    play(*state, arrived);
  }
}

void DirectAudioRenderer::play(State& stateRef, Clock::time_point arrived) {
  auto* state = &stateRef;
  const int bytesPerFrame = state->channels * 2;
  state->lastSound = Clock::now();
  state->inSilence = false;
  {
    if (arrived != Clock::time_point{}) {
      const auto age = Clock::now() - arrived;
      state->decodeUsTotal += static_cast<std::uint64_t>(
          std::chrono::duration_cast<std::chrono::microseconds>(age).count());
      ++state->decodeCount;
      if (age > kMaxAge) {
        if (++state->tooLate == 1 || state->tooLate % 100 == 0) {
          logger_("audio arrived late from the decoder, dropped blocks: " +
                  std::to_string(state->tooLate));
        }
        return;
      }
    }

    // The output takes sound fastest in whole buffers (framesPerBuffer);
    // smaller writes are played out slower than real time. Collect decoded
    // blocks until there is one buffer's worth.
    state->pending.insert(state->pending.end(), state->pcm.begin(), state->pcm.end());
    const std::size_t chunk = static_cast<std::size_t>(state->chunkFrames * state->channels);
    while (state->pending.size() >= chunk && running_) {
      int queuedMs = -1;
      std::int64_t presented = -1;
      try {
        presented = state->playback->getPresentedFrameCount();
        // The output's presented count can briefly run ahead of what was
        // written (it restarts after an underrun), giving nonsense values.
        if (presented <= state->framesWritten) {
          queuedMs = static_cast<int>((state->framesWritten - presented) * 1000 /
                                      state->sampleRate);
        }
      } catch (...) {
      }
      measureQueue(*state, presented, queuedMs);
      if (state->decodeCount >= 100) {
        const int decodeMs = static_cast<int>(
            (state->decodeUsTotal / state->decodeCount + 500) / 1000);
        const int pendingMs = static_cast<int>(
            state->pending.size() / state->channels * 1000 / state->sampleRate);
        state->delayMs = decodeMs + pendingMs + std::max(queuedMs, 0);
        if (++state->timingReports % 10 == 1) {
          logger_("audio timing: decode " + std::to_string(decodeMs) + " ms, waiting " +
                  std::to_string(pendingMs) + " ms, output queue " +
                  std::to_string(queuedMs) + " ms");
        }
        state->decodeUsTotal = 0;
        state->decodeCount = 0;
      }
      if (state->trimMs > 0) {
        state->trimMs -= state->chunkFrames * 1000 / state->sampleRate;
        if (++state->trimmed == 1 || state->trimmed % 100 == 0) {
          logger_("audio output running behind, dropped chunks: " +
                  std::to_string(state->trimmed));
        }
        state->pending.erase(state->pending.begin(),
                             state->pending.begin() + static_cast<std::ptrdiff_t>(chunk));
        continue;
      }
      std::size_t consumed = chunk;
      try {
        // Blocks while the output's buffer is full, which paces this thread.
        const auto written = state->playback->write(apmf::detail::ArrayView<std::uint8_t const>(
            reinterpret_cast<const std::uint8_t*>(state->pending.data()), chunk * 2));
        if (written > 0) {
          state->framesWritten += written / bytesPerFrame;
          consumed = std::min(chunk, static_cast<std::size_t>(written) / 2);
        }
        ++state->played;
      } catch (const std::exception& error) {
        // Usually "would block" while audio focus is lost; skip this chunk.
        if (++state->writeFailures == 1 || state->writeFailures % 200 == 0) {
          logger_(std::string("audio output write failed: ") + error.what());
        }
      }
      state->pending.erase(state->pending.begin(),
                           state->pending.begin() + static_cast<std::ptrdiff_t>(consumed));
    }
  }
}

void DirectAudioRenderer::measureQueue(State& state, std::int64_t presented, int queuedMs) {
  const auto now = Clock::now();
  const int blockMs = std::max(1, state.chunkFrames * 1000 / state.sampleRate);
  if (state.queueLimitMs < 0) {
    state.queueLimitMs = std::max(kMinQueueLimitMs, kStartBlocks * blockMs);
  }
  // The output restarts its count after running dry: the queue was too
  // small for it, so allow one more block, and count from the restart.
  // A count that goes backwards, past what was written, or implies more
  // queued than the output holds means it restarted: count from there.
  const bool restarted =
      presented >= 0 &&
      (presented < state.lastPresented || presented > state.framesWritten ||
       (state.capacityFrames > 0 &&
        state.framesWritten - presented > state.capacityFrames + state.chunkFrames));
  if (presented >= 0) state.lastPresented = presented;
  if (restarted) {
    state.framesWritten = presented;
    state.windowsAbove = 0;
    state.trimMs = 0;
    state.windowMinMs = -1;
    if (state.outputPlaying) {
      // Allow one more block, at most once a second.
      if (now - state.playingSince > kQueueWindow) {
        state.queueLimitMs = std::min(kMaxQueueLimitMs, state.queueLimitMs + blockMs);
      }
      logger_("audio output ran dry, queue limit now " + std::to_string(state.queueLimitMs) +
              " ms");
      state.outputPlaying = false;
    }
    return;
  }
  if (!state.outputPlaying) {
    // Until the output starts playing its queue only fills up.
    if (presented <= 0) return;
    state.outputPlaying = true;
    state.playingSince = now;
    state.windowStart = now;
    state.windowMinMs = -1;
    logger_("audio output playing, " + std::to_string(queuedMs) + " ms queued, limit " +
            std::to_string(state.queueLimitMs) + " ms");
    return;
  }
  if (queuedMs >= 0 && (state.windowMinMs < 0 || queuedMs < state.windowMinMs)) {
    state.windowMinMs = queuedMs;
  }
  if (now - state.windowStart < kQueueWindow) return;
  const int windowMin = state.windowMinMs;
  state.windowStart = now;
  state.windowMinMs = -1;
  if (windowMin <= state.queueLimitMs) {
    state.windowsAbove = 0;
  } else if (++state.windowsAbove >= kWindowsBeforeTrim && state.trimMs <= 0) {
    // Drop enough to end one block under the limit.
    state.trimMs = windowMin - state.queueLimitMs + blockMs;
    state.windowsAbove = 0;
  }
}

void DirectAudioRenderer::keepAlive(State& state) {
  if (!state.outputPlaying || state.lastSound == Clock::time_point{}) return;
  const auto now = Clock::now();
  if (now - state.lastSound < kSilenceAfter) return;
  const auto block = std::chrono::microseconds(
      static_cast<std::int64_t>(state.chunkFrames) * 1000000 / state.sampleRate);
  if (state.inSilence && now - state.lastSilence < block) return;
  if (!state.inSilence) {
    state.inSilence = true;
    if (++state.silentBlocks == 1) {
      logger_("no sound from the PC, keeping the audio output going with silence");
    }
  }
  state.lastSilence = now;
  const std::size_t samples = static_cast<std::size_t>(state.chunkFrames * state.channels);
  if (state.silence.size() != samples) state.silence.assign(samples, 0);
  try {
    const auto written = state.playback->write(apmf::detail::ArrayView<std::uint8_t const>(
        reinterpret_cast<const std::uint8_t*>(state.silence.data()), samples * 2));
    if (written > 0) state.framesWritten += written / (state.channels * 2);
  } catch (...) {
  }
}

int DirectAudioRenderer::delayMs() {
  auto state = state_;
  return state ? state->delayMs.load() : -1;
}

void DirectAudioRenderer::stop() {
  if (!running_.exchange(false)) return;
  if (outputThread_.joinable()) outputThread_.join();
  auto state = std::move(state_);
  if (!state) return;
  try {
    if (state->transform) state->transform->stopAsync();
  } catch (...) {
  }
  try {
    state->playback->pause();
    state->playback->flush();
    state->playback->stop();
  } catch (...) {
  }
  try {
    if (state->focusSession) state->focusSession->releaseAudioFocus();
  } catch (...) {
  }
  logger_("direct audio stopped (" + std::to_string(state->played) + " chunks played, " +
          std::to_string(state->inputDropped) + " dropped at input, " +
          std::to_string(state->tooLate) + " late, " + std::to_string(state->trimmed) +
          " trimmed)");
}

bool canPlaySurround() {
  try {
    kau::AudioFlags flags{};
    flags.lowLatency = true;
    kau::AudioAttributes attributes{kau::AudioContentType::GAME, kau::AudioUsage::MEDIA, flags,
                                    kau::AudioStreamTag{""}};
    auto manager = apmf::GetProcessObject()
                       ->getComponent("/com.amazon.kepler.audiomanager")
                       .QueryInterface<kau::IAudioManagerFactory>()
                       ->getAudioManager();
    for (const auto& type : {kau::AudioDeviceType::HDMI, kau::AudioDeviceType::HDMI_ARC,
                             kau::AudioDeviceType::HDMI_EARC}) {
      try {
        for (const auto& config : manager->getSupportedPlaybackConfigurations(attributes, type)) {
          if (config.sampleRate == 48000 &&
              config.channelMask.value == kau::ChannelMask::MASK_5POINT1.value &&
              config.sampleFormat.value == kau::SampleFormat::PCM_16_BIT.value) {
            return true;
          }
        }
      } catch (const std::exception&) {
      }
    }
  } catch (const std::exception&) {
  }
  return false;
}

}  // namespace moonlight::media
