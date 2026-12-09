// Matroska, only as much as bootleg needs: a live stream of raw frames to feed the encoder, an index of the
// encoder's output segments, and a remux of their frames into video.mkv with exact present times.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace bootleg {

struct MkvTrack {
    std::string codec_id;
    std::string codec_private;
    std::string colour_space; // FourCC, for V_UNCOMPRESSED
    uint32_t width = 0, height = 0;
};

// Raw 32-bit frames, bytes B,G,R,X per pixel, top row first.
MkvTrack raw_bgrx_track(uint32_t width, uint32_t height);

// EBML header, Segment, Info and Tracks. All timestamps are microseconds (TimestampScale 1000).
// `segment_size` and `duration_us` of 0 mean unknown, for a live stream.
std::string mkv_header(const MkvTrack& track, uint64_t segment_size = 0, uint64_t duration_us = 0);

// The cluster that precedes one keyframe of `frame_bytes`: cluster, timestamp and block header.
// The caller writes this, then the frame's bytes.
std::string mkv_frame_prefix(uint64_t present_us, uint64_t frame_bytes);

struct MkvIndex {
    MkvTrack track;
    struct Frame {
        uint64_t offset; // of the frame's bytes in the file
        uint32_t size;
        int64_t timestamp; // in the file's TimestampScale units
    };
    std::vector<Frame> frames; // in file order
};

// Reads the track and the position of every frame of track 1. False with `error` on a file it can't read.
bool index_mkv(const std::string& path, MkvIndex& out, std::string& error);

struct SegmentRef {
    std::string path;
    int64_t first_frame = 0; // frame number of the segment's first frame
};

// Writes frames [first_frame, first_frame + present_us.size()) from consecutive encoder segments into one
// file, giving frame i the timestamp present_us[i].
bool remux(const std::vector<SegmentRef>& segments, int64_t first_frame, const std::vector<int64_t>& present_us,
           const std::string& out_path, std::string& error);

} // namespace bootleg
