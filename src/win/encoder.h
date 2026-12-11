// The external encoder: ffmpeg.exe reads every armed frame as raw Matroska on its stdin and writes lossless,
// all-keyframe segments of about a second into a buffer directory. Those segments are the pre-roll buffer, kept
// on disk instead of in the game's 32-bit address space. When a run ends its frames are remuxed from the
// segments into the run's video.mkv with exact present times.
#pragma once
#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace bootleg::win {

struct ExportJob {
    std::string video_path;
    int64_t first_frame = 0;
    std::vector<int64_t> present_us; // per frame, relative to the run's first frame
    // Runs on the export thread once the video is written or has failed (`error` empty on success).
    std::function<void(const std::string& error)> finished;
};

class Encoder {
public:
    struct Config {
        std::string ffmpeg;
        std::string buffer_dir;
        bool lossless = false; // FFV1; otherwise near-lossless H.264
        int qp = 6;            // H.264 quantizer for near-lossless
        int width = 0, height = 0;
    };

    struct Stats {
        int64_t submitted = 0;
        int64_t stalls = 0;       // submits that waited for a free buffer
        int64_t stall_us = 0;     // total time they waited
        int64_t segment_frames = 0; // frames in completed segments
        bool failed = false;
    };

    Encoder() = default;
    Encoder(const Encoder&) = delete;
    Encoder& operator=(const Encoder&) = delete;
    // Ends the input, waits for ffmpeg and every queued export, then deletes the buffer directory.
    ~Encoder();

    bool start(const Config& config, std::string& error);

    // Queues the next frame (frame numbers are implied: the n-th submit is frame n). `rows` points at the
    // top row of 32-bit B,G,R,X pixels, `pitch` bytes apart. Never drops a frame: waits for a free buffer
    // when the encoder is behind. Returns the microseconds it waited.
    int64_t submit(const uint8_t* rows, int pitch, int64_t present_us);

    // Ends the input: ffmpeg closes its last segment and exits. Once it has and every queued export is written, the
    // buffer directory is deleted and finished() turns true.
    void finish_input();
    bool finished() const { return finished_; }

    // Segments wholly before this frame may be deleted (unless an export still needs them).
    void keep_from(int64_t frame) { keep_from_ = frame; }

    void export_run(ExportJob job);

    // Lines to show the player, from the background threads.
    std::vector<std::string> take_messages();
    Stats stats();

private:
    struct Segment {
        std::string path;
        int64_t first_frame = 0;
        int64_t frames = 0;
        bool deleted = false;
    };

    void writer_loop();
    void export_loop();
    void refresh_segments();
    void prune_segments();
    bool write_all(const void* data, size_t size);
    void message(std::string m);

    Config config_;
    HANDLE process_ = nullptr;
    HANDLE pipe_ = nullptr;
    size_t frame_bytes_ = 0;

    std::mutex mu_;
    std::condition_variable cv_;
    std::vector<std::vector<uint8_t>> free_;
    std::deque<std::pair<std::vector<uint8_t>, int64_t>> ready_; // pixels, present_us
    bool input_done_ = false;
    std::thread writer_;

    std::thread exporter_;
    std::deque<ExportJob> jobs_;
    bool stopping_ = false;
    std::vector<Segment> segments_; // export thread only
    size_t list_bytes_read_ = 0; // export thread only
    std::atomic<int64_t> keep_from_{0};
    std::atomic<int64_t> segment_frames_{0};
    std::atomic<bool> ffmpeg_exited_{false};
    std::atomic<bool> failed_{false};
    std::atomic<bool> finished_{false};

    std::vector<std::string> messages_;
    Stats stats_;
};

} // namespace bootleg::win
