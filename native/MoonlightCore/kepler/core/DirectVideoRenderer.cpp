#include "core/DirectVideoRenderer.h"

#include <apmf/apmf_base.h>
#include <apmf/data_object.h>
#include <apmf/process.h>
#include <apmf/ptr.h>

#include <apmf/iface/com/amazon/apmf/IMutableByteBufferMapping.h>
#include <apmf/iface/com/amazon/apmf/IProcess.h>
#include <apmf/iface/com/amazon/apmf/ISubscription.h>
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
#include <apmf/iface/com/amazon/kepler/graphics/IBufferReleaseListener.h>
#include <apmf/iface/com/amazon/kepler/graphics/IDisplayController.h>
#include <apmf/iface/com/amazon/kepler/graphics/IGraphicsModule.h>
#include <apmf/iface/com/amazon/kepler/graphics/IMediaSurface.h>
#include <apmf/iface/com/amazon/kepler/graphics/PresentResult.h>
#include <apmf/iface/com/amazon/kepler/media_descriptor/CodecMimeType.h>
#include <apmf/iface/com/amazon/kepler/media_descriptor/IMediaConfig.h>
#include <apmf/iface/com/amazon/kepler/media_descriptor/IMediaDescriptorFactory.h>
#include <apmf/iface/com/amazon/kepler/media_descriptor/IMediaFormat.h>
#include <apmf/iface/com/amazon/kepler/media_descriptor/IVideoDecoderFeatures.h>
#include <apmf/iface/com/amazon/kepler/media_descriptor/IVideoFormat.h>
#include <apmf/iface/com/amazon/kepler/media_descriptor/Resolution.h>
#include <apmf/iface/com/amazon/kepler/media_transform/IMediaFactory.h>
#include <apmf/iface/com/amazon/kepler/media_transform/IMediaTransform.h>
#include <apmf/iface/com/amazon/kepler/media_transform/IMediaTransformListener.h>
#include <apmf/iface/com/amazon/kepler/media_transform/MediaFrameMetadata.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <exception>
#include <mutex>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace moonlight::media {

namespace {

namespace ka = apmf::iface::com::amazon::apmf;
namespace kb = apmf::iface::com::amazon::kepler::buffer;
namespace kbq = apmf::iface::com::amazon::kepler::buffer_queue;
namespace kg = apmf::iface::com::amazon::kepler::graphics;
namespace kmd = apmf::iface::com::amazon::kepler::media_descriptor;
namespace kmt = apmf::iface::com::amazon::kepler::media_transform;

// How long submit() waits for a free decoder input buffer before giving up
// on a frame. Short: a stuck frame is better dropped than delaying the rest.
constexpr auto kInputWait = std::chrono::milliseconds(20);

// Compressed-frame slots the decoder reads from. Amazon's own player uses 2
// (video_decoder_input_num_buffers in /etc/mediaplayer.conf); a couple more
// absorb network bursts without adding delay when the decoder keeps up.
constexpr int kInputBuffers = 4;

}  // namespace

struct DirectVideoRenderer::State {
  apmf::Ptr<kg::IDisplayController> controller;
  apmf::Ptr<kg::IMediaSurface> surface;
  // Kept here: the display holds listeners only weakly, so a listener with
  // no other owner is freed at once and the first release event crashes.
  apmf::Ptr<kg::IBufferReleaseListener> releaseListener;
  apmf::Ptr<ka::ISubscription> releaseSubscription;
  apmf::Ptr<kbq::IBufferQueue> inputQueue;
  apmf::Ptr<kbq::IBufferQueueWriter> writer;
  apmf::Ptr<kmt::IMediaTransformListener> transformListener;
  apmf::Ptr<kmt::IMediaTransform> transform;
  std::atomic<bool> decoderStarted{false};
  apmf::Ptr<kbq::IBufferQueueReader> reader;

  // Decoded frames on screen (or queued for it), keyed by buffer group id.
  // Each goes back to the decoder once the display releases its buffer.
  std::mutex presentedMutex;
  std::unordered_map<std::int64_t, kbq::Frame> presented;

  // Input frames taken from the queue but not sent (a write failed); used
  // before asking the queue for more, so a failure never loses a slot.
  // Network thread only.
  std::vector<kbq::Frame> spareInput;

  std::atomic<std::uint64_t> submitted{0};
  std::atomic<std::uint64_t> shown{0};
  std::atomic<std::uint64_t> dropped{0};
  std::uint64_t rejected = 0;  // Output thread only.

  // When each frame (by presentation time) went into the decoder, to time
  // how long decoding takes.
  std::mutex timingMutex;
  std::unordered_map<std::uint64_t, std::chrono::steady_clock::time_point> submittedAt;
  std::uint64_t decodeUsTotal = 0;
  std::uint64_t decodeCount = 0;
};

namespace {

struct ReleaseListener
    : apmf::ApmfBase<ReleaseListener, kg::IBufferReleaseListener> {
  explicit ReleaseListener(std::weak_ptr<DirectVideoRenderer::State> state)
      : state_(std::move(state)) {}

  void onBufferRelease(apmf::View<kb::IBufferGroup> const buffer) {
    auto state = state_.lock();
    if (!state || !buffer) return;
    kbq::Frame frame;
    {
      std::lock_guard<std::mutex> lock(state->presentedMutex);
      auto found = state->presented.find(buffer->getUniqueId());
      if (found == state->presented.end()) return;
      frame = std::move(found->second);
      state->presented.erase(found);
    }
    try {
      if (state->reader) state->reader->enqueueFrame(frame);
    } catch (...) {
    }
  }

 private:
  std::weak_ptr<DirectVideoRenderer::State> state_;
};

// The decoder reports start/stop/flush here. The interface calls the
// listener optional, but on device the decoder crashes (null call inside
// libKeplerMedia) as soon as it starts if none is given.
struct TransformListener
    : apmf::ApmfBase<TransformListener, kmt::IMediaTransformListener> {
  explicit TransformListener(std::weak_ptr<DirectVideoRenderer::State> state)
      : state_(std::move(state)) {}

  void onStart() {
    if (auto state = state_.lock()) state->decoderStarted = true;
  }
  void onStop() {
    if (auto state = state_.lock()) state->decoderStarted = false;
  }
  void onFlush() {}

 private:
  std::weak_ptr<DirectVideoRenderer::State> state_;
};

}  // namespace

DirectVideoRenderer::DirectVideoRenderer(Logger logger)
    : logger_(std::move(logger)) {}

DirectVideoRenderer::~DirectVideoRenderer() { stop(); }

void DirectVideoRenderer::start(
    std::int64_t windowHandle, bool hevc, int width, int height, int fps) {
  auto state = std::make_shared<State>();
  auto process = apmf::GetProcessObject();

  auto graphics = process->getComponent("/com.amazon.kepler.graphics")
                      .QueryInterface<kg::IGraphicsModule>();
  state->controller = graphics->createDisplayControllerForSystemClients(nullptr);
  state->surface = graphics->createMediaSurface(state->controller, windowHandle);
  state->releaseListener =
      apmf::Ptr<ReleaseListener>::Make(std::weak_ptr<State>(state));
  state->releaseSubscription =
      state->surface->addBufferReleaseListener(state->releaseListener);

  auto queues = process->getComponent("/com.amazon.kepler.buffer_queue")
                    .QueryInterface<kbq::IBufferQueueModuleFactory>();
  ka::Uuid password{};
  state->inputQueue = queues->createBufferQueue(&password);
  state->writer = state->inputQueue->attachAsWriter(password, nullptr);

  auto descriptors = process->getComponent("/com.amazon.kepler.media_descriptor")
                         .QueryInterface<kmd::IMediaDescriptorFactory>();
  auto config = descriptors->createMediaConfigForVideoDecoder();
  // "video/h264", not "video/avc": the decoder refuses to initialise with
  // "video/avc".
  config.QueryInterface<kmd::IMediaFormat>()->setMime(
      hevc ? kmd::CodecMimeType::MIME_HEVC : kmd::CodecMimeType::MIME_H264);
  auto format = config.QueryInterface<kmd::IVideoFormat>();
  format->setResolution(kmd::Resolution{width, height});
  format->setFrameRate(static_cast<float>(fps));
  try {
    config.QueryInterface<kmd::IVideoDecoderFeatures>()->requiresLowLatency();
  } catch (const std::exception& error) {
    logger_(std::string("low-latency decoding unavailable: ") + error.what());
  }

  auto transforms = process->getComponent("/com.amazon.kepler.media_transform")
                        .QueryInterface<kmt::IMediaFactory>();
  state->transformListener =
      apmf::Ptr<TransformListener>::Make(std::weak_ptr<State>(state));
  state->transform = transforms->createTransform(
      config, state->transformListener, state->inputQueue);

  // The decoder doesn't allocate its input: like Amazon's player
  // (MediaTransformWrapper::addGraphicsBuffers), hand it graphics buffers
  // tagged with the codec, that this side fills with compressed frames.
  const auto bufferMime = hevc ? kg::BufferMime::HEVC : kg::BufferMime::H264;
  auto usage = apmf::MakeBuilderFor<kg::BufferUsage>()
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
                   ->hardwareVideoDecoder(true)
                   ->hardwareVideoEncoder(false)
                   ->decrypt(false)
                   ->build()
                   .QueryInterface<kg::BufferUsage>();
  const kg::BufferPixelFormat formats[] = {
      kg::BufferPixelFormat::YUYV,
      kg::BufferPixelFormat::NV12,
      kg::BufferPixelFormat::FLEX_YCbCr_420_888,
  };
  std::vector<apmf::Ptr<kb::IBufferGroup>> inputBuffers;
  std::string lastError = "no format tried";
  for (const auto& format : formats) {
    try {
      inputBuffers.push_back(graphics->createGraphicsBuffer(
          width, height, format, bufferMime, usage));
      for (int i = 1; i < kInputBuffers; ++i) {
        inputBuffers.push_back(graphics->createGraphicsBuffer(
            width, height, format, bufferMime, usage));
      }
      auto planes = inputBuffers.front()->getBuffers();
      logger_("decoder input: " + std::to_string(inputBuffers.size()) + " x " +
              format.value.c_str() + " buffers, " +
              std::to_string(planes.size() > 0 ? planes[0]->getSize() : 0) +
              " bytes each");
      break;
    } catch (const std::exception& error) {
      lastError = std::string(format.value.c_str()) + ": " + error.what();
      inputBuffers.clear();
    }
  }
  if (inputBuffers.empty()) {
    throw std::runtime_error("could not allocate decoder input (" + lastError + ")");
  }
  state->writer->addBuffers(apmf::detail::ArrayView<apmf::Ptr<kb::IBufferGroup> const>(
      inputBuffers.data(), inputBuffers.size()));
  state->reader =
      state->transform->getOutputBufferQueue()->attachAsReader(nullptr);
  state->transform->startAsync();

  state_ = state;
  running_ = true;
  outputThread_ = std::thread([this] { outputLoop(); });
  logger_("direct video decoder started");
}

bool DirectVideoRenderer::submit(
    const std::vector<std::uint8_t>& accessUnit,
    std::uint64_t presentationTimeUs,
    bool keyframe) {
  auto state = state_;
  if (!state || !running_) return false;

  kbq::Frame frame;
  if (!state->spareInput.empty()) {
    frame = std::move(state->spareInput.back());
    state->spareInput.pop_back();
  } else {
    const auto deadline = std::chrono::steady_clock::now() + kInputWait;
    while (true) {
      const auto status = state->writer->tryDequeueFrame(&frame);
      if (status == kbq::DequeueStatus::FRAME_OK && frame.bufferGroup) break;
      if (status == kbq::DequeueStatus::QUEUE_CLOSED) return false;
      if (std::chrono::steady_clock::now() >= deadline) {
        ++state->dropped;
        if (state->dropped == 1 || state->dropped % 100 == 0) {
          logger_("decoder input full, dropped frames: " +
                  std::to_string(state->dropped.load()));
        }
        return false;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  }

  std::int64_t capacity = 0;
  try {
    auto buffers = frame.bufferGroup->getBuffers();
    if (buffers.size() == 0) {
      throw std::runtime_error("decoder input buffer has no planes");
    }
    auto& buffer = buffers[0];
    capacity = buffer->getSize();
    if (static_cast<std::int64_t>(accessUnit.size()) > capacity) {
      throw std::runtime_error(
          "frame of " + std::to_string(accessUnit.size()) +
          " bytes exceeds decoder buffer of " + std::to_string(capacity));
    }
    // Graphics buffers must be mapped into memory to be written.
    auto mapping = buffer->mapForWriteOnly();
    auto* target = reinterpret_cast<std::uint8_t*>(
        static_cast<std::uintptr_t>(mapping->getMapPointer().pointer));
    if (!target) {
      mapping->close();
      throw std::runtime_error("decoder input buffer mapped to null");
    }
    std::memcpy(target, accessUnit.data(), accessUnit.size());
    mapping->close();
  } catch (...) {
    state->spareInput.push_back(std::move(frame));
    throw;
  }

  frame.metaData = apmf::MakeBuilderFor<kmt::MediaFrameMetadata>()
                       ->presentationTimeUs(presentationTimeUs)
                       ->length(static_cast<std::int32_t>(accessUnit.size()))
                       ->isSyncFrame(keyframe)
                       ->hasCodecConfig(keyframe)
                       ->hasFormatChanged(false)
                       ->isLastFrame(false)
                       ->build();
  {
    std::lock_guard<std::mutex> lock(state->timingMutex);
    // Frames the decoder skipped never come back; don't let them pile up.
    if (state->submittedAt.size() > 120) state->submittedAt.clear();
    state->submittedAt[presentationTimeUs] = std::chrono::steady_clock::now();
  }
  state->writer->enqueueFrame(frame);
  if (++state->submitted == 1) {
    logger_("first frame sent to decoder (" + std::to_string(accessUnit.size()) +
            " bytes, buffer " + std::to_string(capacity) + ")");
  }
  return true;
}

void DirectVideoRenderer::outputLoop() {
  auto state = state_;
  while (running_) {
    kbq::Frame frame;
    kbq::DequeueStatus status;
    try {
      status = state->reader->tryDequeueFrame(&frame);
    } catch (const std::exception& error) {
      logger_(std::string("decoder output error: ") + error.what());
      break;
    }
    if (status == kbq::DequeueStatus::QUEUE_CLOSED) break;
    if (status != kbq::DequeueStatus::FRAME_OK || !frame.bufferGroup) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      continue;
    }
    if (auto metadata =
            frame.metaData
                ? frame.metaData.TryQueryInterface<kmt::MediaFrameMetadata>()
                : nullptr) {
      const auto pts = metadata->presentationTimeUs();
      std::lock_guard<std::mutex> lock(state->timingMutex);
      auto found = state->submittedAt.find(pts);
      if (found != state->submittedAt.end()) {
        state->decodeUsTotal += static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - found->second)
                .count());
        ++state->decodeCount;
        state->submittedAt.erase(found);
      }
    }
    const auto id = frame.bufferGroup->getUniqueId();
    auto bufferGroup = frame.bufferGroup;
    {
      std::lock_guard<std::mutex> lock(state->presentedMutex);
      state->presented[id] = frame;
    }
    // A frame the display rejects never comes back through the release
    // listener, so give it straight back to the decoder.
    bool accepted = false;
    try {
      // No timestamp: show each picture at the next refresh.
      const auto result =
          state->surface->presentBuffer(bufferGroup, nullptr, nullptr, 0, 0);
      accepted = result.value == kg::PresentResult::SUBMITTED.value ||
                 result.value == kg::PresentResult::QUEUED.value;
      if (!accepted && ++state->rejected % 100 == 1) {
        logger_("display rejected frame, result " +
                std::to_string(result.value) + " (" +
                std::to_string(state->rejected) + " so far)");
      }
    } catch (const std::exception& error) {
      logger_(std::string("present failed: ") + error.what());
    }
    if (accepted) {
      if (++state->shown == 1) logger_("first decoded frame on screen");
      continue;
    }
    kbq::Frame unused;
    {
      std::lock_guard<std::mutex> lock(state->presentedMutex);
      auto found = state->presented.find(id);
      if (found != state->presented.end()) {
        unused = std::move(found->second);
        state->presented.erase(found);
      }
    }
    try {
      if (unused.bufferGroup) state->reader->enqueueFrame(unused);
    } catch (...) {
    }
  }
}

DirectVideoRenderer::Stats DirectVideoRenderer::takeStats() {
  Stats stats;
  auto state = state_;
  if (!state) return stats;
  stats.submitted = state->submitted;
  stats.shown = state->shown;
  stats.dropped = state->dropped;
  std::lock_guard<std::mutex> lock(state->timingMutex);
  if (state->decodeCount > 0) {
    stats.decodeMs = static_cast<int>(
        (state->decodeUsTotal / state->decodeCount + 500) / 1000);
  }
  state->decodeUsTotal = 0;
  state->decodeCount = 0;
  return stats;
}

void DirectVideoRenderer::stop() {
  if (!running_.exchange(false)) return;
  if (outputThread_.joinable()) outputThread_.join();
  auto state = std::move(state_);
  if (!state) return;
  try {
    state->transform->stopAsync();
  } catch (...) {
  }
  try {
    state->transform->flushAsync();
  } catch (...) {
  }
  try {
    if (state->releaseSubscription) state->releaseSubscription->unsubscribe();
  } catch (...) {
  }
  logger_("direct video decoder stopped (" + std::to_string(state->shown.load()) +
          " shown, " + std::to_string(state->dropped.load()) + " dropped)");
}

}  // namespace moonlight::media
