#include "vanta/media/mp4.hpp"
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using Bytes = std::vector<std::byte>;
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
void number(Bytes& bytes, std::uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8)
        bytes.push_back(std::byte((value >> shift) & 255U));
}
void append(Bytes& output, const Bytes& input) { output.insert(output.end(), input.begin(), input.end()); }
Bytes box(std::string_view type, const Bytes& payload) {
    Bytes result;
    number(result, static_cast<std::uint32_t>(payload.size() + 8));
    for (char c : type) result.push_back(std::byte(static_cast<unsigned char>(c)));
    append(result, payload);
    return result;
}
Bytes table(std::initializer_list<std::uint32_t> values) {
    Bytes result(4);
    for (auto value : values) number(result, value);
    return result;
}
Bytes children(std::initializer_list<Bytes> items) {
    Bytes result;
    for (const auto& item : items) append(result, item);
    return result;
}
// Synthetic metadata-only sample. No compressed media or external fixture is used.
Bytes fixture(bool outside = false, bool mismatched_times = false, bool zero_scale = false) {
    auto data = box("ftyp", Bytes{std::byte{'i'},std::byte{'s'},std::byte{'o'},std::byte{'m'},
                                  std::byte{0},std::byte{0},std::byte{0},std::byte{0}});
    const auto offset = static_cast<std::uint32_t>(data.size() + 8);
    append(data, box("mdat", Bytes(4, std::byte{42})));
    auto entry = table({1});
    append(entry, box("text", Bytes(8)));
    const auto stbl = box("stbl", children({
        box("stsd", entry), box("stsz", table({4, 1})),
        box("stco", table({1, outside ? 0xffffffffU : offset})),
        box("stsc", table({1, 1, 1, 1})),
        box("stts", table({1, mismatched_times ? 2U : 1U, 1000})),
        box("stss", table({1, 1}))
    }));
    const auto mdia = box("mdia", children({
        box("mdhd", table({0, 0, zero_scale ? 0U : 1000U, 1000})),
        box("hdlr", table({0, 0x74657874U})),
        box("minf", stbl)
    }));
    const auto trak = box("trak", children({box("tkhd", table({0, 0, 1})), mdia}));
    append(data, box("moov", children({box("mvhd", table({0, 0, 1000, 1000})), trak})));
    return data;
}
}

int main() {
    try {
        using namespace vanta::media;
        auto bytes = fixture();
        auto parsed = parse_mp4(bytes);
        if (!parsed.parsed()) throw std::runtime_error(parsed.error);
        require(parsed.file->duration_seconds() == 1.0, "movie timescale");
        require(parsed.file->tracks.size() == 1, "track count");
        const auto* track = parsed.file->first(TrackKind::other);
        require(track && !parsed.file->first(TrackKind::video), "track kind");
        require(track->track_id == 1 && track->codec == "text", "track metadata");
        require(track->duration_seconds() == 1.0 && track->samples.size() == 1, "sample timing");
        const auto& sample = track->samples.front();
        require(sample.size == 4 && sample.sync && sample.presentation_time() == 0, "sample table");
        require(bytes[sample.offset] == std::byte{42}, "sample offset");
        require(!parse_mp4(fixture(true)).parsed(), "out-of-file samples rejected");
        require(!parse_mp4(fixture(false, true)).parsed(), "mismatched time counts rejected");
        require(!parse_mp4(fixture(false, false, true)).parsed(), "zero track timescale rejected");
        for (std::size_t size = 0; size < bytes.size(); ++size)
            require(!parse_mp4(std::span(bytes).first(size)).parsed(), "truncation rejected");
        append(bytes, box("moof", {}));
        require(!parse_mp4(bytes).parsed(), "fragmented files rejected");
        require(!parse_mp4(box("ftyp", {})).parsed(), "missing movie rejected");
        require(!parse_mp4(Bytes(8, std::byte{255})).parsed(), "invalid box size rejected");
        std::cout << "MP4 container metadata tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
