#pragma once

namespace moonlight {

enum class VideoCodec { H264, HEVC };

// Whether this device's video decoder can handle the stream, according to
// Vega's media capability query. Each device answers for itself, so 4K is
// offered only where it can play. False if the query fails.
bool canDecodeVideo(VideoCodec codec, int width, int height, int fps);

}  // namespace moonlight
