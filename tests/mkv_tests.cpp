#include "check.h"
#include "core/mkv.h"

using namespace bootleg;

TEST(mkv_raw_frame_prefix_sizes) {
    MkvRawStream s(4, 2);
    std::string p = s.frame_prefix(123456);
    // Cluster id, 8-byte size, then the size covers the timestamp, block header and the 32 pixel bytes.
    CHECK_EQ(p.substr(0, 4), std::string("\x1F\x43\xB6\x75", 4));
    uint64_t size = 0;
    for (int i = 5; i < 12; ++i) size = (size << 8) | uint8_t(p[i]);
    CHECK_EQ(size, uint64_t(p.size() - 12 + s.frame_bytes()));
}
