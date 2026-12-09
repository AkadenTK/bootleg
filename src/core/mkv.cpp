#include "core/mkv.h"

namespace bootleg {
namespace {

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

void put_bytes(std::string& out, uint32_t id, const std::string& value) {
    put_id(out, id);
    put_size(out, value.size());
    out += value;
}

void put_master(std::string& out, uint32_t id, const std::string& body) { put_bytes(out, id, body); }

} // namespace

std::string MkvRawStream::header() const {
    std::string ebml;
    put_uint(ebml, 0x4286, 1);           // EBMLVersion
    put_uint(ebml, 0x42F7, 1);           // EBMLReadVersion
    put_uint(ebml, 0x42F2, 4);           // EBMLMaxIDLength
    put_uint(ebml, 0x42F3, 8);           // EBMLMaxSizeLength
    put_bytes(ebml, 0x4282, "matroska"); // DocType
    put_uint(ebml, 0x4287, 4);           // DocTypeVersion
    put_uint(ebml, 0x4285, 2);           // DocTypeReadVersion

    std::string info;
    put_uint(info, 0x2AD7B1, 1000); // TimestampScale: 1000 ns, so timestamps are microseconds
    put_bytes(info, 0x4D80, "bootleg");
    put_bytes(info, 0x5741, "bootleg");

    std::string video;
    put_uint(video, 0xB0, width_);           // PixelWidth
    put_uint(video, 0xBA, height_);          // PixelHeight
    put_bytes(video, 0x2EB524, std::string("BGR\0", 4)); // ColourSpace: FourCC of packed B,G,R,X bytes

    std::string track;
    put_uint(track, 0xD7, 1);                 // TrackNumber
    put_uint(track, 0x73C5, 1);               // TrackUID
    put_uint(track, 0x83, 1);                 // TrackType: video
    put_uint(track, 0x9C, 0);                 // FlagLacing
    put_bytes(track, 0x86, "V_UNCOMPRESSED"); // CodecID
    put_master(track, 0xE0, video);

    std::string tracks;
    put_master(tracks, 0xAE, track);

    std::string out;
    put_master(out, 0x1A45DFA3, ebml);
    put_id(out, 0x18538067); // Segment, unknown size: the stream ends when the pipe closes
    out += std::string("\x01\xFF\xFF\xFF\xFF\xFF\xFF\xFF", 8);
    put_master(out, 0x1549A966, info);
    put_master(out, 0x1654AE6B, tracks);
    return out;
}

std::string MkvRawStream::frame_prefix(uint64_t present_us) const {
    std::string timestamp;
    put_uint(timestamp, 0xE7, present_us); // Cluster Timestamp

    // SimpleBlock: track 1, relative timestamp 0, keyframe flag, then the pixels.
    std::string block_head("\x81\x00\x00\x80", 4);
    std::string block_id_size;
    put_id(block_id_size, 0xA3);
    put_size(block_id_size, block_head.size() + frame_bytes());

    std::string out;
    put_id(out, 0x1F43B675); // Cluster
    put_size(out, timestamp.size() + block_id_size.size() + block_head.size() + frame_bytes());
    out += timestamp;
    out += block_id_size;
    out += block_head;
    return out;
}

} // namespace bootleg
