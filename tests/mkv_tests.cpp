#include <cstdio>
#include <filesystem>
#include <fstream>

#include "check.h"
#include "core/mkv.h"

using namespace bootleg;

namespace {

std::string temp_path(const char* name) {
    return (std::filesystem::temp_directory_path() / (std::string("bootleg_test_") + name)).string();
}

// A raw stream of `n` 2x2 frames whose bytes all equal the frame number, at 10 ms steps.
void write_raw(const std::string& path, int first, int n) {
    std::ofstream out(path, std::ios::binary);
    MkvTrack t = raw_bgrx_track(2, 2);
    out << mkv_header(t);
    for (int i = first; i < first + n; ++i) {
        out << mkv_frame_prefix(uint64_t(i) * 10000, 16);
        out << std::string(16, char(i));
    }
}

} // namespace

TEST(mkv_index_raw_stream) {
    std::string p = temp_path("a.mkv");
    write_raw(p, 0, 5);
    MkvIndex idx;
    std::string err;
    CHECK(index_mkv(p, idx, err));
    CHECK_EQ(idx.track.codec_id, std::string("V_UNCOMPRESSED"));
    CHECK_EQ(idx.track.width, 2u);
    CHECK_EQ(idx.frames.size(), size_t(5));
    CHECK_EQ(idx.frames[3].timestamp, 30000);
    CHECK_EQ(idx.frames[3].size, 16u);
    std::remove(p.c_str());
}

TEST(mkv_remux_across_segments) {
    std::string a = temp_path("s0.mkv"), b = temp_path("s1.mkv"), out = temp_path("out.mkv");
    write_raw(a, 0, 4);
    write_raw(b, 4, 4);
    std::string err;
    std::vector<int64_t> present{0, 33333, 83456}; // frames 3, 4, 5 with new times
    CHECK(remux({{a, 0}, {b, 4}}, 3, present, out, err));
    MkvIndex idx;
    CHECK(index_mkv(out, idx, err));
    CHECK_EQ(idx.frames.size(), size_t(3));
    CHECK_EQ(idx.frames[2].timestamp, 83456);
    std::ifstream in(out, std::ios::binary);
    for (int i = 0; i < 3; ++i) {
        in.seekg(std::streamoff(idx.frames[i].offset));
        CHECK_EQ(in.get(), 3 + i);
    }
    // too few frames in the segments
    CHECK(!remux({{a, 0}}, 3, present, out, err));
    for (auto& p : {a, b, out}) std::remove(p.c_str());
}
