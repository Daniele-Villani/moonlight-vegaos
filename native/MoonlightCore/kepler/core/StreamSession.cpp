#include "core/StreamSession.h"

#include "core/CrashReporter.h"
#include "core/DirectAudioRenderer.h"
#include "core/DirectVideoRenderer.h"
#include "core/Identity.h"

#include <Limelight.h>

#include <arpa/inet.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace moonlight {

namespace {

std::atomic<std::int64_t> gVideoSurface{0};

std::mutex gActiveMutex;
StreamSession* gActive = nullptr;

// moonlight-common-c calls these from its own threads.
// A C++ exception must never unwind into the C library (that aborts the
// process), so each call is guarded and failures are logged instead.
template <typename Fn>
auto withActive(Fn&& fn, decltype(fn(std::declval<StreamSession&>())) fallback) {
  StreamSession* session;
  {
    std::lock_guard<std::mutex> lock(gActiveMutex);
    session = gActive;
  }
  if (!session) return fallback;
  try {
    return fn(*session);
  } catch (const std::exception& error) {
    systemLog(std::string("error in stream callback: ") + error.what());
  } catch (...) {
    systemLog("unknown error in stream callback");
  }
  return fallback;
}

int videoSetup(int format, int width, int height, int fps, void*, int) {
  return withActive([&](StreamSession& s) { return s.onVideoSetup(format, width, height, fps); },
                    -1);
}
void videoCleanup() {
  withActive([](StreamSession& s) { s.onVideoCleanup(); return 0; }, 0);
}
int videoSubmit(PDECODE_UNIT unit) {
  return withActive([&](StreamSession& s) { return s.onVideoFrame(unit); }, DR_OK);
}
int audioInit(int, const POPUS_MULTISTREAM_CONFIGURATION config, void*, int) {
  return withActive(
      [&](StreamSession& s) {
        media::OpusLayout layout;
        layout.sampleRate = config->sampleRate;
        layout.channels = config->channelCount;
        layout.streams = config->streams;
        layout.coupledStreams = config->coupledStreams;
        layout.samplesPerFrame = config->samplesPerFrame;
        std::memcpy(layout.mapping, config->mapping, sizeof(layout.mapping));
        return s.onAudioInit(layout);
      },
      -1);
}
void audioCleanup() {
  withActive([](StreamSession& s) { s.onAudioCleanup(); return 0; }, 0);
}
void audioSample(char* data, int size) {
  withActive([&](StreamSession& s) { s.onAudioPacket(data, size); return 0; }, 0);
}
void stageStarting(int stage) {
  withActive([&](StreamSession& s) { s.onStage(LiGetStageName(stage), false, 0); return 0; }, 0);
}
void stageFailed(int stage, int error) {
  withActive([&](StreamSession& s) { s.onStage(LiGetStageName(stage), true, error); return 0; },
             0);
}
void connectionStarted() {
  withActive([](StreamSession& s) { s.onConnectionStarted(); return 0; }, 0);
}
void connectionTerminated(int error) {
  withActive([&](StreamSession& s) { s.onConnectionTerminated(error); return 0; }, 0);
}
void connectionStatus(int status) {
  withActive([&](StreamSession& s) { s.onConnectionStatus(status); return 0; }, 0);
}
void logMessage(const char* format, ...) {
  char buffer[512];
  va_list args;
  va_start(args, format);
  std::vsnprintf(buffer, sizeof(buffer), format, args);
  va_end(args);
  std::string message(buffer);
  while (!message.empty() && (message.back() == '\n' || message.back() == '\r')) {
    message.pop_back();
  }
  withActive([&](StreamSession& s) { s.onLog(message); return 0; }, 0);
}

std::string terminationReason(int error) {
  switch (error) {
    case ML_ERROR_GRACEFUL_TERMINATION: return "";
    case ML_ERROR_NO_VIDEO_TRAFFIC:
      return "No video arrived from the host. Check that the PC's firewall allows Sunshine's "
             "ports (UDP 47998-48000).";
    case ML_ERROR_NO_VIDEO_FRAME:
      return "The connection is too unstable for this bitrate. Try a lower bitrate in Settings.";
    case ML_ERROR_UNEXPECTED_EARLY_TERMINATION:
      return "The host ended the stream right after it started. Check Sunshine's log on the PC.";
    case ML_ERROR_PROTECTED_CONTENT:
      return "The host stopped the stream because protected content is on screen.";
    case ML_ERROR_FRAME_CONVERSION:
      return "The host could not convert frames for this resolution.";
    default:
      return "The connection to the host was lost (error " + std::to_string(error) + ").";
  }
}

}  // namespace

void StreamSession::setVideoSurface(std::int64_t windowHandle) {
  gVideoSurface.store(windowHandle);
}

StreamSession::StreamSession(HostInfo host, int appId, StreamConfig config, Listener listener)
    : host_(std::move(host)),
      appId_(appId),
      config_(config),
      listener_(std::move(listener)) {}

StreamSession::~StreamSession() { stop(false); }

void StreamSession::emit(StreamEvent event) {
  if (listener_) listener_(event);
}

void StreamSession::start() {
  std::lock_guard<std::mutex> lifecycle(lifecycleMutex_);
  {
    std::lock_guard<std::mutex> lock(gActiveMutex);
    if (gActive) throw std::runtime_error("another stream is still running");
    gActive = this;
  }
  try {
    if (gVideoSurface.load() == 0) throw std::runtime_error("the video surface is not ready");

    LaunchOptions launch;
    launch.width = config_.width;
    launch.height = config_.height;
    launch.fps = config_.fps;
    launch.playAudioOnHost = config_.playAudioOnHost;
    randomBytes(launch.inputKey, sizeof(launch.inputKey));
    randomBytes(reinterpret_cast<std::uint8_t*>(&launch.inputKeyId), sizeof(launch.inputKeyId));

    emit({"stage", "Starting the app on " + host_.name, {}});
    HostApi api(host_.address, host_.httpPort);
    rtspUrl_ = api.launch(host_, appId_, launch);

    SERVER_INFORMATION server;
    LiInitializeServerInformation(&server);
    server.address = host_.address.c_str();
    server.serverInfoAppVersion = host_.appVersion.c_str();
    server.serverInfoGfeVersion = host_.gfeVersion.empty() ? nullptr : host_.gfeVersion.c_str();
    server.rtspSessionUrl = rtspUrl_.empty() ? nullptr : rtspUrl_.c_str();
    server.serverCodecModeSupport = host_.codecModeSupport;

    STREAM_CONFIGURATION stream;
    LiInitializeStreamConfiguration(&stream);
    stream.width = config_.width;
    stream.height = config_.height;
    stream.fps = config_.fps;
    stream.bitrate = config_.bitrateKbps;
    stream.packetSize = 1392;
    stream.streamingRemotely = STREAM_CFG_AUTO;
    stream.audioConfiguration =
        config_.surround ? AUDIO_CONFIGURATION_51_SURROUND : AUDIO_CONFIGURATION_STEREO;
    stream.supportedVideoFormats =
        VIDEO_FORMAT_H264 | (config_.allowHevc ? VIDEO_FORMAT_H265 : 0);
    stream.clientRefreshRateX100 = config_.fps * 100;
    stream.colorSpace = COLORSPACE_REC_709;
    stream.colorRange = COLOR_RANGE_LIMITED;
    stream.encryptionFlags = ENCFLG_AUDIO;
    std::memcpy(stream.remoteInputAesKey, launch.inputKey, sizeof(launch.inputKey));
    // The IV starts with the key id, big-endian.
    const std::uint32_t keyIdBigEndian = htonl(static_cast<std::uint32_t>(launch.inputKeyId));
    std::memcpy(stream.remoteInputAesIv, &keyIdBigEndian, sizeof(keyIdBigEndian));

    CONNECTION_LISTENER_CALLBACKS connection;
    LiInitializeConnectionCallbacks(&connection);
    connection.stageStarting = stageStarting;
    connection.stageFailed = stageFailed;
    connection.connectionStarted = connectionStarted;
    connection.connectionTerminated = connectionTerminated;
    connection.connectionStatusUpdate = connectionStatus;
    LiSetLoggingCallback(logMessage);

    DECODER_RENDERER_CALLBACKS video;
    LiInitializeVideoCallbacks(&video);
    video.setup = videoSetup;
    video.cleanup = videoCleanup;
    video.submitDecodeUnit = videoSubmit;
    video.capabilities = CAPABILITY_DIRECT_SUBMIT;

    AUDIO_RENDERER_CALLBACKS audio;
    LiInitializeAudioCallbacks(&audio);
    audio.init = audioInit;
    audio.cleanup = audioCleanup;
    audio.decodeAndPlaySample = audioSample;
    audio.capabilities = CAPABILITY_DIRECT_SUBMIT | CAPABILITY_SUPPORTS_ARBITRARY_AUDIO_DURATION;

    const int result = LiStartConnection(&server, &stream, &connection, &video, &audio, nullptr,
                                         0, nullptr, 0);
    if (result != 0) {
      throw std::runtime_error("could not connect to the stream (error " +
                               std::to_string(result) + ")");
    }
    connected_ = true;
  } catch (...) {
    std::lock_guard<std::mutex> lock(gActiveMutex);
    if (gActive == this) gActive = nullptr;
    throw;
  }
}

void StreamSession::stop(bool quitApp) {
  std::lock_guard<std::mutex> lifecycle(lifecycleMutex_);
  if (stopped_.exchange(true)) return;
  if (connected_.exchange(false)) LiStopConnection();
  // The connection's threads are gone, so nothing feeds the renderers.
  video_.reset();
  audio_.reset();
  {
    std::lock_guard<std::mutex> lock(gActiveMutex);
    if (gActive == this) gActive = nullptr;
  }
  if (quitApp) {
    try {
      HostApi(host_.address, host_.httpPort).quit(host_);
    } catch (const std::exception& error) {
      emit({"log", std::string("quitting the app failed: ") + error.what(), {}});
    }
  }
}

void StreamSession::sendGamepad(int controller, int activeMask, int buttons,
                                std::uint8_t leftTrigger, std::uint8_t rightTrigger,
                                std::int16_t leftX, std::int16_t leftY, std::int16_t rightX,
                                std::int16_t rightY) {
  if (!connected_) return;
  LiSendMultiControllerEvent(static_cast<std::uint8_t>(controller),
                             static_cast<std::uint16_t>(activeMask),
                             buttons, leftTrigger, rightTrigger, leftX, leftY, rightX,
                             rightY);
}

void StreamSession::gamepadArrived(int controller, int activeMask, bool playStation) {
  if (!connected_) return;
  const std::uint32_t buttons = A_FLAG | B_FLAG | X_FLAG | Y_FLAG | UP_FLAG | DOWN_FLAG |
                                LEFT_FLAG | RIGHT_FLAG | LB_FLAG | RB_FLAG | PLAY_FLAG |
                                BACK_FLAG | LS_CLK_FLAG | RS_CLK_FLAG | SPECIAL_FLAG;
  emit({"log",
        "controller " + std::to_string(controller + 1) + " connected (" +
            (playStation ? "PlayStation" : "Xbox") + " layout)",
        {}});
  LiSendControllerArrivalEvent(static_cast<std::uint8_t>(controller),
                               static_cast<std::uint16_t>(activeMask),
                               playStation ? LI_CTYPE_PS : LI_CTYPE_XBOX, buttons,
                               LI_CCAP_ANALOG_TRIGGERS);
}

int StreamSession::onVideoSetup(int videoFormat, int width, int height, int fps) {
  const bool hevc = (videoFormat & VIDEO_FORMAT_MASK_H265) != 0;
  if (!hevc && !(videoFormat & VIDEO_FORMAT_MASK_H264)) {
    emit({"log", "the host chose a video format this app cannot play", {}});
    return -1;
  }
  const auto surface = gVideoSurface.load();
  if (surface == 0) {
    emit({"log", "video surface disappeared before the stream started", {}});
    return -1;
  }
  auto renderer = std::make_unique<media::DirectVideoRenderer>(
      [this](const std::string& message) { emit({"log", message, {}}); });
  try {
    renderer->start(surface, hevc, width, height, fps);
  } catch (const std::exception& error) {
    emit({"log", std::string("video decoder failed to start: ") + error.what(), {}});
    return -1;
  }
  video_ = std::move(renderer);
  hevc_ = hevc;
  emit({"log", std::string("video format: ") + (hevc ? "HEVC" : "H.264"), {}});
  framesReceived_ = 0;
  framesReceivedAtLastStats_ = 0;
  lastStats_ = std::chrono::steady_clock::now();
  return 0;
}

void StreamSession::onVideoCleanup() { video_.reset(); }

int StreamSession::onVideoFrame(void* decodeUnit) {
  auto* unit = static_cast<PDECODE_UNIT>(decodeUnit);
  if (!video_) return DR_OK;
  frame_.clear();
  frame_.reserve(static_cast<std::size_t>(unit->fullLength));
  for (auto entry = unit->bufferList; entry; entry = entry->next) {
    frame_.insert(frame_.end(), entry->data, entry->data + entry->length);
  }
  ++framesReceived_;
  bool queued = false;
  try {
    queued = video_->submit(frame_, unit->presentationTimeUs, unit->frameType == FRAME_TYPE_IDR);
  } catch (const std::exception& error) {
    emit({"log", std::string("video decode error: ") + error.what(), {}});
  }
  if (std::chrono::steady_clock::now() - lastStats_ >= std::chrono::seconds(1)) emitStats();
  // A frame the decoder never got breaks every later frame until a
  // keyframe: ask the host for one straight away.
  return queued ? DR_OK : DR_NEED_IDR;
}

void StreamSession::emitStats() {
  const auto now = std::chrono::steady_clock::now();
  const double seconds = std::chrono::duration<double>(now - lastStats_).count();
  lastStats_ = now;
  StreamEvent event{"stats", "", {}};
  const auto video = video_->takeStats();
  event.values["receivedFps"] =
      seconds > 0 ? static_cast<double>(framesReceived_ - framesReceivedAtLastStats_) / seconds : 0;
  framesReceivedAtLastStats_ = framesReceived_;
  event.values["framesShown"] = static_cast<double>(video.shown);
  event.values["framesDropped"] = static_cast<double>(video.dropped);
  event.values["decodeMs"] = video.decodeMs;
  event.values["audioDelayMs"] = audio_ ? audio_->delayMs() : -1;
  std::uint32_t rtt = 0;
  std::uint32_t variance = 0;
  if (LiGetEstimatedRttInfo(&rtt, &variance)) {
    event.values["networkMs"] = rtt;
    event.values["networkJitterMs"] = variance;
  }
  event.values["width"] = config_.width;
  event.values["height"] = config_.height;
  event.values["bitrateKbps"] = config_.bitrateKbps;
  event.values["hevc"] = hevc_ ? 1 : 0;
  event.values["audioChannels"] = audioChannels_;
  emit(std::move(event));
}

int StreamSession::onAudioInit(const media::OpusLayout& layout) {
  auto renderer = std::make_unique<media::DirectAudioRenderer>(
      [this](const std::string& message) { emit({"log", message, {}}); });
  try {
    renderer->start(layout);
  } catch (const std::exception& error) {
    emit({"log", std::string("audio failed to start: ") + error.what(), {}});
    return -1;
  }
  audio_ = std::move(renderer);
  audioChannels_ = layout.channels;
  return 0;
}

void StreamSession::onAudioCleanup() { audio_.reset(); }

void StreamSession::onAudioPacket(char* data, int size) {
  if (!audio_) return;
  try {
    audio_->submit(data, size);
  } catch (const std::exception& error) {
    emit({"log", std::string("audio error: ") + error.what(), {}});
  }
}

void StreamSession::onStage(const char* name, bool failed, int error) {
  if (failed) {
    emit({"log", std::string("stage failed: ") + name + " (error " + std::to_string(error) + ")",
          {}});
  } else {
    emit({"stage", name, {}});
  }
}

void StreamSession::onConnectionStarted() { emit({"started", "", {}}); }

void StreamSession::onConnectionTerminated(int error) {
  emit({"ended", terminationReason(error), {{"error", error}}});
}

void StreamSession::onConnectionStatus(int status) {
  emit({"status", status == CONN_STATUS_POOR ? "poor" : "ok", {}});
}

void StreamSession::onLog(const std::string& message) { emit({"log", message, {}}); }

}  // namespace moonlight
