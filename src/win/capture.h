// Reads presented frames back from Direct3D 8 without stalling the frame that is being rendered: at Present the
// back buffer is copied on the GPU into a small ring of render targets, and the copy is downloaded at the start
// of the next frame, once the driver has finished the presented frame and is idle.
#pragma once
#include <d3d8.h>

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace bootleg::win {

class Encoder;

class Capture {
public:
    static constexpr int kRing = 3;

    struct Stats {
        int64_t frames = 0;
        int64_t total_us = 0; // time spent in grab(), on the render thread
        int64_t max_us = 0;
        int64_t copy_us = 0;     // GPU copy of the back buffer into the ring
        int64_t download_us = 0; // ring surface to system memory
        int64_t submit_us = 0;   // lock, hand to the encoder, unlock
        int64_t lock_us = 0;     // of which the lock
        int64_t failures = 0;
    };

    ~Capture() { release(); }

    // Sizes the ring to the current back buffer. False with `error` when the back buffer can't be captured.
    bool begin(IDirect3DDevice8* device, std::string& error);
    void release();
    bool active() const { return device_ != nullptr; }
    int width() const { return width_; }
    int height() const { return height_; }

    // At Present: copies this frame's back buffer into the ring.
    void grab(Encoder& encoder, int64_t frame, int64_t present_us);

    // At the start of the next frame: downloads the copies and passes them to the encoder, in order.
    void collect(Encoder& encoder);

    // Passes every frame still in the ring to the encoder.
    void drain(Encoder& encoder);

    // Frames that could not be read back (they went to the encoder black).
    std::vector<int64_t> take_failed();

    const Stats& stats() const { return stats_; }

private:
    struct Pending {
        int64_t frame;
        int64_t present_us;
        bool copied;
    };
    bool download(Encoder& encoder, const Pending& p);
    void account(int64_t spent);

    IDirect3DDevice8* device_ = nullptr;
    IDirect3DSurface8* ring_[kRing] = {};
    IDirect3DSurface8* system_ = nullptr;
    int width_ = 0, height_ = 0;
    std::deque<Pending> pending_;
    std::vector<int64_t> failed_;
    Stats stats_;
};

} // namespace bootleg::win
