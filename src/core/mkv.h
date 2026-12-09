// Streams uncompressed video frames as Matroska, so the encoder receives each frame with its exact present time.
#pragma once
#include <cstdint>
#include <string>

namespace bootleg {

// Builds the bytes of a live Matroska stream: one video track of raw 32-bit BGRX frames, timestamps in microseconds.
// Each frame is its own cluster, so a frame's bytes can be written as soon as the frame is read back.
class MkvRawStream {
public:
    MkvRawStream(uint32_t width, uint32_t height) : width_(width), height_(height) {}

    // EBML header, segment of unknown size, info and tracks. Written once before the first frame.
    std::string header() const;

    // The cluster that precedes one frame's pixels: cluster id and size, timestamp, block header.
    // The caller writes this, then exactly frame_bytes() of pixel data.
    std::string frame_prefix(uint64_t present_us) const;

    uint64_t frame_bytes() const { return uint64_t(width_) * height_ * 4; }

private:
    uint32_t width_, height_;
};

} // namespace bootleg
