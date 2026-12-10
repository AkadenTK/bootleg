#include "core/mkv.h"

#include <cstring>
#include <filesystem>
#include <fstream>

namespace bootleg {
namespace {

std::filesystem::path utf8_path(const std::string& s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}

// Element ids used here.
enum : uint32_t {
    kEbml = 0x1A45DFA3,
    kSegment = 0x18538067,
    kInfo = 0x1549A966,
    kTracks = 0x1654AE6B,
    kTrackEntry = 0xAE,
    kTrackNumber = 0xD7,
    kCodecId = 0x86,
    kCodecPrivate = 0x63A2,
    kVideo = 0xE0,
    kPixelWidth = 0xB0,
    kPixelHeight = 0xBA,
    kColourSpace = 0x2EB524,
    kCluster = 0x1F43B675,
    kTimestamp = 0xE7,
    kSimpleBlock = 0xA3,
    kBlockGroup = 0xA0,
    kBlock = 0xA1,
};

void put_id(std::string& out, uint32_t id) {
    int bytes = id > 0xFFFFFF ? 4 : id > 0xFFFF ? 3 : id > 0xFF ? 2 : 1;
    for (int i = bytes - 1; i >= 0; --i) out += char((id >> (8 * i)) & 0xFF);
}

// Element sizes are always written as 8-byte vints: simple, and valid for any size.
void put_size(std::string& out, uint64_t size) {
    out += char(0x01);
    for (int i = 6; i >= 0; --i) out += char((size >> (8 * i)) & 0xFF);
}

void put_uint(std::string& out, uint32_t id, uint64_t value) {
    int bytes = 1;
    while (bytes < 8 && (value >> (8 * bytes)) != 0) ++bytes;
    put_id(out, id);
    put_size(out, bytes);
    for (int i = bytes - 1; i >= 0; --i) out += char((value >> (8 * i)) & 0xFF);
}

void put_float(std::string& out, uint32_t id, double value) {
    uint64_t bits;
    std::memcpy(&bits, &value, 8);
    put_id(out, id);
    put_size(out, 8);
    for (int i = 7; i >= 0; --i) out += char((bits >> (8 * i)) & 0xFF);
}

void put_bytes(std::string& out, uint32_t id, const std::string& value) {
    put_id(out, id);
    put_size(out, value.size());
    out += value;
}

std::string segment_body_head(const MkvTrack& t, uint64_t duration_us) {
    std::string info;
    put_uint(info, 0x2AD7B1, 1000); // TimestampScale: 1000 ns, so timestamps are microseconds
    if (duration_us) put_float(info, 0x4489, double(duration_us));
    put_bytes(info, 0x4D80, "bootleg"); // MuxingApp
    put_bytes(info, 0x5741, "bootleg"); // WritingApp

    std::string video;
    put_uint(video, kPixelWidth, t.width);
    put_uint(video, kPixelHeight, t.height);
    if (!t.colour_space.empty()) put_bytes(video, kColourSpace, t.colour_space);

    std::string track;
    put_uint(track, kTrackNumber, 1);
    put_uint(track, 0x73C5, 1); // TrackUID
    put_uint(track, 0x83, 1);   // TrackType: video
    put_uint(track, 0x9C, 0);   // FlagLacing
    put_bytes(track, kCodecId, t.codec_id);
    if (!t.codec_private.empty()) put_bytes(track, kCodecPrivate, t.codec_private);
    put_bytes(track, kVideo, video);

    std::string tracks;
    put_bytes(tracks, kTrackEntry, track);

    std::string out;
    put_bytes(out, kInfo, info);
    put_bytes(out, kTracks, tracks);
    return out;
}

// Reads EBML from a file, tracking the position.
class Reader {
public:
    explicit Reader(const std::string& path) : in_(utf8_path(path), std::ios::binary) {}
    bool ok() const { return bool(in_); }
    uint64_t pos() { return uint64_t(in_.tellg()); }
    void seek(uint64_t p) {
        in_.clear();
        in_.seekg(std::streamoff(p));
    }
    bool byte(uint8_t& b) {
        char c;
        if (!in_.get(c)) return false;
        b = uint8_t(c);
        return true;
    }
    // A vint; `keep_marker` for ids. Sets `unknown` when every value bit is set (an unknown size).
    bool vint(uint64_t& v, bool keep_marker, bool& unknown) {
        uint8_t first;
        if (!byte(first) || first == 0) return false;
        int len = 1;
        while (!(first & (0x80 >> (len - 1)))) ++len;
        v = keep_marker ? first : (first & (0xFF >> len));
        bool all_ones = (first & (0xFF >> len)) == (0xFF >> len);
        for (int i = 1; i < len; ++i) {
            uint8_t b;
            if (!byte(b)) return false;
            v = (v << 8) | b;
            all_ones = all_ones && b == 0xFF;
        }
        unknown = !keep_marker && all_ones;
        return true;
    }
    bool element(uint32_t& id, uint64_t& size, bool& unknown) {
        uint64_t v;
        bool ignored;
        if (!vint(v, true, ignored)) return false;
        id = uint32_t(v);
        return vint(size, false, unknown);
    }
    bool read(std::string& out, uint64_t size) {
        if (size > (64u << 20)) return false;
        out.resize(size_t(size));
        return bool(in_.read(out.data(), std::streamsize(size)));
    }
    uint64_t uint_value(const std::string& s) {
        uint64_t v = 0;
        for (unsigned char c : s) v = (v << 8) | c;
        return v;
    }

private:
    std::ifstream in_;
};

bool is_master(uint32_t id) {
    return id == kSegment || id == kTracks || id == kTrackEntry || id == kVideo || id == kCluster || id == kBlockGroup;
}

} // namespace

MkvTrack raw_bgrx_track(uint32_t width, uint32_t height) {
    MkvTrack t;
    t.codec_id = "V_UNCOMPRESSED";
    t.colour_space = std::string("BGR\0", 4);
    t.width = width;
    t.height = height;
    return t;
}

std::string mkv_header(const MkvTrack& track, uint64_t segment_size, uint64_t duration_us) {
    std::string ebml;
    put_uint(ebml, 0x4286, 1);           // EBMLVersion
    put_uint(ebml, 0x42F7, 1);           // EBMLReadVersion
    put_uint(ebml, 0x42F2, 4);           // EBMLMaxIDLength
    put_uint(ebml, 0x42F3, 8);           // EBMLMaxSizeLength
    put_bytes(ebml, 0x4282, "matroska"); // DocType
    put_uint(ebml, 0x4287, 4);           // DocTypeVersion
    put_uint(ebml, 0x4285, 2);           // DocTypeReadVersion

    std::string body = segment_body_head(track, duration_us);
    std::string out;
    put_bytes(out, kEbml, ebml);
    put_id(out, kSegment);
    if (segment_size) put_size(out, segment_size + body.size());
    else out += std::string("\x01\xFF\xFF\xFF\xFF\xFF\xFF\xFF", 8); // unknown: the stream ends when the pipe closes
    out += body;
    return out;
}

std::string mkv_frame_prefix(uint64_t present_us, uint64_t frame_bytes) {
    std::string timestamp;
    put_uint(timestamp, kTimestamp, present_us);

    // SimpleBlock: track 1, relative timestamp 0, keyframe flag, then the frame.
    const std::string block_head("\x81\x00\x00\x80", 4);
    std::string block_id_size;
    put_id(block_id_size, kSimpleBlock);
    put_size(block_id_size, block_head.size() + frame_bytes);

    std::string out;
    put_id(out, kCluster);
    put_size(out, timestamp.size() + block_id_size.size() + block_head.size() + frame_bytes);
    out += timestamp;
    out += block_id_size;
    out += block_head;
    return out;
}

bool index_mkv(const std::string& path, MkvIndex& out, std::string& error) {
    Reader r(path);
    if (!r.ok()) return error = "can't open " + path, false;
    out = MkvIndex();

    // Walk the tree, descending into the masters that matter and skipping everything else.
    std::vector<uint64_t> ends{UINT64_MAX};
    uint64_t track_number = 0;
    int64_t cluster_ts = 0;
    MkvTrack track;
    bool track_done = false;
    for (;;) {
        while (ends.size() > 1 && r.pos() >= ends.back()) ends.pop_back();
        uint32_t id;
        uint64_t size;
        bool unknown;
        if (!r.element(id, size, unknown)) break; // end of file
        uint64_t body = r.pos();
        if (is_master(id)) {
            if (id == kTrackEntry) {
                track_number = 0;
                if (!track_done) track = MkvTrack();
            }
            ends.push_back(unknown ? ends.back() : body + size);
            continue;
        }
        if (unknown) return error = "unknown-size element in " + path, false;
        if (id == kSimpleBlock || id == kBlock) {
            uint64_t track_no;
            bool ignored;
            uint8_t hi, lo, flags;
            if (!r.vint(track_no, false, ignored) || !r.byte(hi) || !r.byte(lo) || !r.byte(flags))
                return error = "bad block in " + path, false;
            uint64_t header_len = r.pos() - body;
            int16_t relative = int16_t(uint16_t(hi << 8 | lo));
            if (track_no == 1) out.frames.push_back({r.pos(), uint32_t(size - header_len), cluster_ts + relative});
        } else if (id == kTimestamp) {
            std::string v;
            if (!r.read(v, size)) return error = "short element in " + path, false;
            cluster_ts = int64_t(r.uint_value(v));
        } else if (!track_done &&
                   (id == kTrackNumber || id == kCodecId || id == kCodecPrivate || id == kPixelWidth ||
                    id == kPixelHeight || id == kColourSpace)) {
            std::string v;
            if (!r.read(v, size)) return error = "short element in " + path, false;
            if (id == kTrackNumber) track_number = r.uint_value(v);
            if (id == kCodecId) track.codec_id = v;
            if (id == kCodecPrivate) track.codec_private = v;
            if (id == kPixelWidth) track.width = uint32_t(r.uint_value(v));
            if (id == kPixelHeight) track.height = uint32_t(r.uint_value(v));
            if (id == kColourSpace) track.colour_space = v;
            if (track_number == 1 && !track.codec_id.empty() && track.width && track.height) {
                out.track = track;
            }
        }
        if (id == kCluster) track_done = true;
        r.seek(body + size);
    }
    if (out.track.codec_id.empty()) return error = "no video track in " + path, false;
    return true;
}

bool remux(const std::vector<SegmentRef>& segments, int64_t first_frame, const std::vector<int64_t>& present_us,
           const std::string& out_path, std::string& error) {
    if (present_us.empty()) return error = "no frames", false;
    const int64_t last_frame = first_frame + int64_t(present_us.size()) - 1;

    // Find each wanted frame in the segments.
    struct Source {
        size_t segment;
        MkvIndex::Frame frame;
    };
    std::vector<Source> sources;
    std::vector<MkvIndex> indices(segments.size());
    MkvTrack track;
    for (size_t i = 0; i < segments.size(); ++i) {
        const SegmentRef& seg = segments[i];
        if (!index_mkv(seg.path, indices[i], error)) return false;
        if (track.codec_id.empty()) track = indices[i].track;
        for (size_t k = 0; k < indices[i].frames.size(); ++k) {
            int64_t frame = seg.first_frame + int64_t(k);
            if (frame >= first_frame && frame <= last_frame) sources.push_back({i, indices[i].frames[k]});
        }
    }
    if (sources.size() != present_us.size())
        return error = "segments hold " + std::to_string(sources.size()) + " of the run's " +
                   std::to_string(present_us.size()) + " frames",
               false;

    uint64_t clusters = 0;
    for (size_t i = 0; i < sources.size(); ++i)
        clusters += mkv_frame_prefix(uint64_t(present_us[i]), sources[i].frame.size).size() + sources[i].frame.size;
    // Duration: the last frame lasts as long as the one before it (or 1/30 s for a single frame).
    uint64_t last_len = present_us.size() > 1 ? uint64_t(present_us.back() - present_us[present_us.size() - 2]) : 33333;
    uint64_t duration = uint64_t(present_us.back()) + last_len;

    std::ofstream out(utf8_path(out_path), std::ios::binary | std::ios::trunc);
    if (!out) return error = "can't write " + out_path, false;
    std::string head = mkv_header(track, clusters, duration);
    out.write(head.data(), std::streamsize(head.size()));

    // Frames come in segment order: keep only the current segment open (a run can span hundreds).
    std::ifstream in;
    size_t open_segment = SIZE_MAX;
    std::string buf;
    for (size_t i = 0; i < sources.size(); ++i) {
        const Source& s = sources[i];
        std::string prefix = mkv_frame_prefix(uint64_t(present_us[i]), s.frame.size);
        buf.resize(s.frame.size);
        if (s.segment != open_segment) {
            in.close();
            in.clear();
            in.open(utf8_path(segments[s.segment].path), std::ios::binary);
            if (!in) return error = "can't open " + segments[s.segment].path, false;
            open_segment = s.segment;
        }
        in.seekg(std::streamoff(s.frame.offset));
        if (!in.read(buf.data(), std::streamsize(buf.size())))
            return error = "short read in " + segments[s.segment].path, false;
        out.write(prefix.data(), std::streamsize(prefix.size()));
        out.write(buf.data(), std::streamsize(buf.size()));
    }
    out.close();
    if (!out) return error = "write failed for " + out_path, false;
    return true;
}

} // namespace bootleg
