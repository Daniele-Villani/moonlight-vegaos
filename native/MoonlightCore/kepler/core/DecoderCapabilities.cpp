#include "core/DecoderCapabilities.h"

#include <apmf/apmf_base.h>
#include <apmf/process.h>
#include <apmf/ptr.h>

#include <apmf/iface/com/amazon/apmf/IProcess.h>
#include <apmf/iface/com/amazon/kepler/media_descriptor/CodecMimeType.h>
#include <apmf/iface/com/amazon/kepler/media_descriptor/IMediaCapabilities.h>
#include <apmf/iface/com/amazon/kepler/media_descriptor/IMediaConfig.h>
#include <apmf/iface/com/amazon/kepler/media_descriptor/IMediaDescriptorFactory.h>
#include <apmf/iface/com/amazon/kepler/media_descriptor/IMediaFormat.h>
#include <apmf/iface/com/amazon/kepler/media_descriptor/IVideoFormat.h>
#include <apmf/iface/com/amazon/kepler/media_descriptor/Resolution.h>

#include <exception>

namespace moonlight {

namespace kmd = apmf::iface::com::amazon::kepler::media_descriptor;

bool canDecodeVideo(VideoCodec codec, int width, int height, int fps) {
  try {
    auto process = apmf::GetProcessObject();
    auto descriptors = process->getComponent("/com.amazon.kepler.media_descriptor")
                           .QueryInterface<kmd::IMediaDescriptorFactory>();
    auto config = descriptors->createMediaConfigForVideoDecoder();
    config.QueryInterface<kmd::IMediaFormat>()->setMime(
        codec == VideoCodec::HEVC ? kmd::CodecMimeType::MIME_HEVC : kmd::CodecMimeType::MIME_H264);
    auto format = config.QueryInterface<kmd::IVideoFormat>();
    format->setResolution(kmd::Resolution{width, height});
    format->setFrameRate(static_cast<float>(fps));
    return descriptors->queryMediaCapabilities(config).size() > 0;
  } catch (const std::exception&) {
    return false;
  }
}

}  // namespace moonlight
