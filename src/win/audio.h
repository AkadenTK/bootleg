// Captures the game's own audio output in process: the final mix the client hands to the Windows audio engine,
// with the time each block was handed over, so a run's audio can be cut to its frames. See docs/INTERNALS.md.
#pragma once
#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace bootleg::win {

class AudioTap {
public:
    struct Format {
        uint32_t rate = 0;
        uint16_t channels = 0;
        uint16_t bits = 0;
        bool is_float = false;
        uint16_t block_align = 0;
    };
    // One block the game handed over: when (microseconds on the performance counter) and which samples.
    struct Block {
        int64_t us;
        uint64_t first_sample;
        uint32_t frames;
    };

    ~AudioTap() { stop(); }

    // Starts writing raw samples to `raw_path`. False with `error` when the audio output can't be followed.
    bool start(const std::string& raw_path, std::string& error);
    void stop();
    bool running() const { return running_; }

    Format format() const { return format_; }
    std::vector<Block> blocks(); // a copy, for cutting a run's audio
    uint64_t samples() const { return samples_; }

    // Called by the hook.
    void on_release(void* client, const BYTE* data, uint32_t frames, bool silent);

private:
    void writer_loop();

    Format format_;
    std::atomic<bool> running_{false};
    void* client_ = nullptr; // the render stream being followed (the first that delivers audio)
    std::mutex mu_;
    std::condition_variable cv_;
    std::deque<std::vector<uint8_t>> pending_;
    std::vector<Block> blocks_;
    std::atomic<uint64_t> samples_{0};
    HANDLE file_ = INVALID_HANDLE_VALUE;
    std::thread writer_;
    bool stopping_ = false;
};

// Puts the audio engine's methods back. Call before the plugin unloads.
void uninstall_audio_hook();

// Cuts the samples that belong to [start_us, start_us + duration_us) (performance-counter microseconds) out of the
// raw capture and writes them as FLAC with `ffmpeg`. False with `error` on failure.
bool write_audio(const std::string& ffmpeg, const std::string& raw_path, const AudioTap::Format& format,
                 const std::vector<AudioTap::Block>& blocks, int64_t start_us, int64_t duration_us,
                 const std::string& out_path, std::string& error);

} // namespace bootleg::win
