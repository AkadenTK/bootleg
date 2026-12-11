#include "win/encoder.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "core/mkv.h"
#include "win/util.h"

namespace bootleg::win {
namespace {

constexpr int kBuffers = 4;

std::string quote(const std::string& s) { return "\"" + s + "\""; }

// Every frame a keyframe (spec, "Output").
std::string codec_args(bool lossless, int qp) {
    if (lossless) return "-c:v ffv1 -level 3 -g 1 -slices 16 -slicecrc 1";
    return "-pix_fmt yuv444p -c:v libx264 -preset ultrafast -qp " + std::to_string(qp) + " -g 1 -bf 0";
}

} // namespace

bool Encoder::start(const Config& config, std::string& error) {
    config_ = config;
    frame_bytes_ = size_t(config.width) * size_t(config.height) * 4;
    if (!make_dirs(config.buffer_dir)) return error = "can't create " + config.buffer_dir, false;
    if (GetFileAttributesW(widen(config.ffmpeg).c_str()) == INVALID_FILE_ATTRIBUTES)
        return error = "ffmpeg not found at '" + config.ffmpeg + "' (set it with: ffmpeg PATH)", false;

    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE read_end = nullptr;
    if (!CreatePipe(&read_end, &pipe_, &sa, 16u << 20)) return error = "CreatePipe failed", false;
    SetHandleInformation(pipe_, HANDLE_FLAG_INHERIT, 0);
    HANDLE log = CreateFileW(widen(config.buffer_dir + "\\ffmpeg.log").c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa,
                             CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

    const std::string dir = config.buffer_dir + "\\";
    std::string cmd = quote(config.ffmpeg) +
        " -hide_banner -nostdin -loglevel warning -f matroska -i pipe:0 -map 0:v -fps_mode passthrough " +
        codec_args(config.lossless, config.qp) +
        " -f segment -segment_time 1 -reset_timestamps 0 -segment_format matroska"
        " -segment_list_type csv -segment_list " +
        quote(dir + "segments.csv") + " " + quote(dir + "s%06d.mkv");

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = read_end;
    si.hStdOutput = log;
    si.hStdError = log;
    PROCESS_INFORMATION pi{};
    std::wstring wcmd = widen(cmd);
    BOOL ok =
        CreateProcessW(nullptr, wcmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS,
                       nullptr, widen(config.buffer_dir).c_str(), &si, &pi);
    CloseHandle(read_end);
    if (log != INVALID_HANDLE_VALUE) CloseHandle(log);
    if (!ok) {
        CloseHandle(pipe_);
        pipe_ = nullptr;
        return error = "can't start ffmpeg (error " + std::to_string(GetLastError()) + ")", false;
    }
    CloseHandle(pi.hThread);
    process_ = pi.hProcess;

    for (int i = 0; i < kBuffers; ++i) free_.emplace_back(frame_bytes_);
    writer_ = std::thread([this] { writer_loop(); });
    exporter_ = std::thread([this] { export_loop(); });
    return true;
}

Encoder::~Encoder() {
    finish_input();
    if (writer_.joinable()) writer_.join();
    {
        std::lock_guard<std::mutex> lock(mu_);
        stopping_ = true;
    }
    cv_.notify_all();
    if (exporter_.joinable()) exporter_.join();
    if (process_) CloseHandle(process_);
    if (!config_.buffer_dir.empty()) remove_tree(config_.buffer_dir);
}

int64_t Encoder::submit(const uint8_t* rows, int pitch, int64_t present_us) {
    std::vector<uint8_t> buf;
    int64_t waited = 0;
    {
        std::unique_lock<std::mutex> lock(mu_);
        if (free_.empty()) {
            int64_t t0 = now_us();
            cv_.wait(lock, [&] { return !free_.empty(); });
            waited = now_us() - t0;
            ++stats_.stalls;
            stats_.stall_us += waited;
        }
        buf = std::move(free_.back());
        free_.pop_back();
    }
    const size_t row_bytes = size_t(config_.width) * 4;
    if (rows) {
        for (int y = 0; y < config_.height; ++y) std::memcpy(&buf[y * row_bytes], rows + size_t(y) * pitch, row_bytes);
    } else {
        std::memset(buf.data(), 0, buf.size());
    }
    {
        std::lock_guard<std::mutex> lock(mu_);
        ready_.emplace_back(std::move(buf), present_us);
        ++stats_.submitted;
    }
    cv_.notify_all();
    return waited;
}

void Encoder::finish_input() {
    {
        std::lock_guard<std::mutex> lock(mu_);
        input_done_ = true;
    }
    cv_.notify_all();
}

bool Encoder::write_all(const void* data, size_t size) {
    const char* p = static_cast<const char*>(data);
    while (size) {
        DWORD n = 0;
        if (!WriteFile(pipe_, p, DWORD(std::min<size_t>(size, 1u << 24)), &n, nullptr) || n == 0) return false;
        p += n;
        size -= n;
    }
    return true;
}

void Encoder::writer_loop() {
    bool ok = !failed_;
    std::string head = mkv_header(raw_bgrx_track(uint32_t(config_.width), uint32_t(config_.height)));
    ok = ok && write_all(head.data(), head.size());
    for (;;) {
        std::pair<std::vector<uint8_t>, int64_t> item;
        {
            std::unique_lock<std::mutex> lock(mu_);
            cv_.wait(lock, [&] { return !ready_.empty() || input_done_; });
            if (ready_.empty()) break;
            item = std::move(ready_.front());
            ready_.pop_front();
        }
        if (ok) {
            std::string prefix = mkv_frame_prefix(uint64_t(std::max<int64_t>(item.second, 0)), item.first.size());
            ok = write_all(prefix.data(), prefix.size()) && write_all(item.first.data(), item.first.size());
            if (!ok) {
                failed_ = true;
                message("ffmpeg stopped taking frames; see ffmpeg.log in " + config_.buffer_dir);
            }
        }
        {
            std::lock_guard<std::mutex> lock(mu_);
            free_.push_back(std::move(item.first));
        }
        cv_.notify_all();
    }
    CloseHandle(pipe_);
    pipe_ = nullptr;
    WaitForSingleObject(process_, INFINITE);
    ffmpeg_exited_ = true;
    cv_.notify_all();
}

void Encoder::refresh_segments() {
    std::ifstream in(std::filesystem::path(widen(config_.buffer_dir + "\\segments.csv")), std::ios::binary);
    if (!in) return;
    in.seekg(std::streamoff(list_bytes_read_));
    std::string rest((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    size_t pos = 0;
    for (size_t nl; (nl = rest.find('\n', pos)) != std::string::npos; pos = nl + 1) {
        std::string line = rest.substr(pos, nl - pos);
        std::string name = line.substr(0, line.find(','));
        if (name.empty()) continue;
        Segment seg;
        seg.path = config_.buffer_dir + "\\" + name;
        seg.first_frame = segments_.empty() ? 0 : segments_.back().first_frame + segments_.back().frames;
        MkvIndex index;
        std::string error;
        if (!index_mkv(seg.path, index, error)) {
            message("can't read segment " + name + ": " + error);
            failed_ = true;
        }
        seg.frames = int64_t(index.frames.size());
        segments_.push_back(seg);
        segment_frames_ = seg.first_frame + seg.frames;
    }
    list_bytes_read_ += pos;
}

void Encoder::prune_segments() {
    int64_t keep = keep_from_;
    {
        std::lock_guard<std::mutex> lock(mu_);
        for (const ExportJob& job : jobs_) keep = std::min(keep, job.first_frame);
    }
    for (Segment& seg : segments_) {
        if (seg.deleted || seg.first_frame + seg.frames > keep) continue;
        DeleteFileW(widen(seg.path).c_str());
        seg.deleted = true;
    }
}

void Encoder::export_loop() {
    for (;;) {
        ExportJob job;
        bool have_job = false;
        {
            std::unique_lock<std::mutex> lock(mu_);
            cv_.wait_for(lock, std::chrono::milliseconds(250));
            if (stopping_ && jobs_.empty()) break;
            // ffmpeg exits only after finish_input(), and no export comes after that: the buffer is no longer needed.
            if (ffmpeg_exited_ && jobs_.empty()) {
                lock.unlock();
                remove_tree(config_.buffer_dir);
                finished_ = true;
                break;
            }
        }
        refresh_segments();
        {
            std::lock_guard<std::mutex> lock(mu_);
            if (!jobs_.empty()) {
                const ExportJob& next = jobs_.front();
                int64_t last = next.first_frame + int64_t(next.present_us.size()) - 1;
                // Ready once its last frame is in a completed segment, or ffmpeg is gone and nothing more comes.
                if (segment_frames_ > last || ffmpeg_exited_) {
                    job = std::move(jobs_.front());
                    jobs_.pop_front();
                    have_job = true;
                }
            }
        }
        if (have_job) {
            if (ffmpeg_exited_) refresh_segments();
            std::vector<SegmentRef> refs;
            for (const Segment& seg : segments_)
                if (!seg.deleted && seg.frames > 0) refs.push_back({seg.path, seg.first_frame});
            std::string error;
            remux(refs, job.first_frame, job.present_us, job.video_path, error);
            job.finished(error);
            message(error.empty() ? "wrote " + job.video_path : "video failed for " + job.video_path + ": " + error);
        }
        prune_segments();
    }
}

void Encoder::export_run(ExportJob job) {
    {
        std::lock_guard<std::mutex> lock(mu_);
        jobs_.push_back(std::move(job));
    }
    cv_.notify_all();
}

void Encoder::message(std::string m) {
    std::lock_guard<std::mutex> lock(mu_);
    messages_.push_back(std::move(m));
}

std::vector<std::string> Encoder::take_messages() {
    std::lock_guard<std::mutex> lock(mu_);
    return std::move(messages_);
}

Encoder::Stats Encoder::stats() {
    std::lock_guard<std::mutex> lock(mu_);
    Stats s = stats_;
    s.segment_frames = segment_frames_;
    s.failed = failed_;
    return s;
}

} // namespace bootleg::win
