// Synthetic container tests only. No sample decoding, playback, or filesystem I/O.
#include "vanta/audio/bwf_metadata.hpp"
#include <algorithm>
#include <array>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace vanta::audio::production;
using Bytes = std::vector<std::byte>;
#include "source_require.inc"

void append_u32(Bytes& bytes, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8)
        bytes.push_back(static_cast<std::byte>((value >> shift) & 255U));
}
void put_u32(Bytes& bytes, std::size_t offset, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8)
        bytes.at(offset + shift / 8) = static_cast<std::byte>((value >> shift) & 255U);
}
void append_tag(Bytes& bytes, std::string_view tag) {
    for (char ch : tag) bytes.push_back(static_cast<std::byte>(ch));
}
void append_chunk(Bytes& bytes, std::string_view tag, const Bytes& payload) {
    append_tag(bytes, tag);
    append_u32(bytes, static_cast<std::uint32_t>(payload.size()));
    bytes.insert(bytes.end(), payload.begin(), payload.end());
    if (payload.size() & 1U) bytes.push_back(std::byte{0});
}
void size_riff(Bytes& bytes) { put_u32(bytes, 4U, static_cast<std::uint32_t>(bytes.size() - 8U)); }
Bytes wave(bool odd_chunks = false) {
    Bytes bytes;
    append_tag(bytes, "RIFF");
    append_u32(bytes, 0U);
    append_tag(bytes, "WAVE");
    // Conventional PCM16 format header. Payload bytes below remain opaque.
    const Bytes format{std::byte{1}, std::byte{0}, std::byte{1}, std::byte{0},
        std::byte{0x80}, std::byte{0xbb}, std::byte{0}, std::byte{0},
        std::byte{0}, std::byte{0x77}, std::byte{1}, std::byte{0},
        std::byte{2}, std::byte{0}, std::byte{16}, std::byte{0}};
    append_chunk(bytes, "fmt ", format);
    if (odd_chunks) append_chunk(bytes, "JUNK", Bytes{std::byte{0x51}});
    append_chunk(bytes, "data", Bytes{std::byte{0x17}, std::byte{0xac}, std::byte{0xf3}, std::byte{0x02}});
    if (odd_chunks) append_chunk(bytes, "LIST", Bytes{std::byte{0xab}, std::byte{0xcd}, std::byte{0xef}});
    size_riff(bytes);
    return bytes;
}
BwfMetadata metadata() {
    return {.description = "synthetic container", .originator = "fixture",
        .originator_reference = "test-001", .origination_date = "2026-11-11",
        .origination_time = "12:34:56", .time_reference = 0xfedcba9876543210ULL};
}
void source_cases() {
    const Bytes wav = wave();
#include "source_bwf_cases.inc"
}
void preservation_and_offsets() {
    const Bytes wav = wave(true);
    const auto out = export_bwf(wav, metadata());
    require(out.accepted(), "odd-sized unknown chunks must remain supported");
    require(read_bwf_metadata(out.wav_bytes) == metadata(), "64-bit reference must round trip");
    require(out.wav_bytes.size() == wav.size() + 610U, "only one bext chunk is inserted");
    const std::size_t insertion = 46U;
    require(std::equal(wav.begin() + 8, wav.begin() + insertion, out.wav_bytes.begin() + 8),
        "all chunks before data must be byte-identical");
    require(std::equal(wav.begin() + insertion, wav.end(), out.wav_bytes.begin() + insertion + 610U),
        "opaque data and trailing chunks must be byte-identical");
    require(out.wav_bytes[insertion + 8U + 346U] == std::byte{1}, "writer emits bext version 1");
    BwfMetadata full = metadata();
    full.description.assign(256U, 'x'); full.originator.assign(32U, 'y');
    full.originator_reference.assign(32U, 'z');
    const auto full_out = export_bwf(wav, full);
    require(full_out.accepted() && read_bwf_metadata(full_out.wav_bytes) == full,
        "full-width text fields must round trip without a NUL terminator");
    full.description.push_back('x');
    require(export_bwf(wav, full).status == BwfStatus::invalid_metadata, "overwidth fields fail");
}
void reject_malformed() {
    const auto good = wave();
    std::string diagnostic;
    require(!read_bwf_metadata(good, &diagnostic) && !diagnostic.empty(), "missing bext is explicit");
    require(!read_bwf_metadata(Bytes{}, nullptr), "empty reader input fails");
    for (std::size_t n = 0U; n < good.size(); ++n) {
        Bytes prefix(good.begin(), good.begin() + n);
        require(!export_bwf(prefix, metadata()).accepted(), "every truncated source prefix fails");
        require(!read_bwf_metadata(prefix), "every truncated reader prefix fails");
    }
    Bytes malformed = good;
    malformed[0] = std::byte{'X'};
    require(!export_bwf(malformed, metadata()).accepted(), "wrong container tag fails");
    malformed = good;
    put_u32(malformed, 40U, 0xffffffffU);
    require(!export_bwf(malformed, metadata()).accepted(), "oversized chunk declaration fails");
    malformed = good;
    malformed.push_back(std::byte{0x41}); size_riff(malformed);
    require(!export_bwf(malformed, metadata()).accepted(), "truncated trailing chunk header fails");
    malformed = good;
    append_tag(malformed, "JUNK"); append_u32(malformed, 2U);
    malformed.push_back(std::byte{1}); size_riff(malformed);
    require(!export_bwf(malformed, metadata()).accepted(), "truncated trailing chunk payload fails");
    malformed = good;
    append_tag(malformed, "JUNK"); append_u32(malformed, 1U);
    malformed.push_back(std::byte{1}); size_riff(malformed);
    require(!export_bwf(malformed, metadata()).accepted(), "missing trailing odd padding fails");
    malformed = good;
    malformed.resize(36U); size_riff(malformed);
    require(!export_bwf(malformed, metadata()).accepted(), "missing data chunk fails");
    auto bwf = export_bwf(good, metadata()).wav_bytes;
    const auto bext = Bytes(bwf.begin() + 36U, bwf.begin() + 646U);
    bwf.insert(bwf.end(), bext.begin(), bext.end()); size_riff(bwf);
    require(!read_bwf_metadata(bwf) && !export_bwf(bwf, metadata()).accepted(), "duplicate bext fails");
    malformed = good;
    append_chunk(malformed, "bext", Bytes(601U)); size_riff(malformed);
    require(!read_bwf_metadata(malformed), "short bext fixed fields fail");
    bwf = export_bwf(good, metadata()).wav_bytes;
    bwf[36U + 8U + 320U] = std::byte{'x'};
    require(!read_bwf_metadata(bwf), "malformed date in metadata fails");
}
void reader_boundaries_and_metadata() {
    const Bytes original = export_bwf(wave(), metadata()).wav_bytes;
    std::string diagnostic = "stale";
    require(read_bwf_metadata(original, &diagnostic).has_value() && diagnostic.empty(),
        "successful reader clears prior diagnostic");
    for (std::size_t n = 0; n < original.size(); ++n) {
        Bytes truncated(original.begin(), original.begin() + n);
        if (n >= 8U) size_riff(truncated);
        // A complete bext without data is still rejected, even with a corrected RIFF length.
        require(!read_bwf_metadata(truncated), "every shortened BWF with corrected size fails");
    }
    Bytes malformed = original;
    malformed.push_back(std::byte{0}); size_riff(malformed);
    require(!read_bwf_metadata(malformed), "reader validates chunks after valid bext and data");
    malformed = original;
    append_tag(malformed, "JUNK"); append_u32(malformed, 0xffffffffU); size_riff(malformed);
    require(!read_bwf_metadata(malformed), "reader rejects overflowing trailing payload");
    // bext after data is legal to read but must never cause a second bext to be written.
    Bytes reordered = wave();
    reordered.insert(reordered.end(), original.begin() + 36U, original.begin() + 646U);
    size_riff(reordered);
    require(read_bwf_metadata(reordered) == metadata(), "reader finds bext after data");
    require(!export_bwf(reordered, metadata()).accepted(), "writer rejects existing trailing bext");
    // Zero-sized opaque data and odd unknown chunks are container-level inputs, not decoded audio.
    Bytes empty_data = wave(); empty_data.resize(44U); put_u32(empty_data, 40U, 0U); size_riff(empty_data);
    require(export_bwf(empty_data, metadata()).accepted(), "empty data chunk is bounded and supported");
    for (unsigned field = 0; field < 5U; ++field) {
        auto value = metadata();
        std::array<std::string*, 5> fields{&value.description, &value.originator,
            &value.originator_reference, &value.origination_date, &value.origination_time};
        fields[field]->push_back('\0');
        const auto rejected = export_bwf(wave(), value);
        require(rejected.status == BwfStatus::invalid_metadata && rejected.wav_bytes.empty(),
            "embedded NUL metadata is rejected without output");
    }
    for (const auto reference : {std::uint64_t{0}, std::uint64_t{0xffffffffU},
                                std::uint64_t{0x100000000ULL}, std::uint64_t{0xffffffffffffffffULL}}) {
        auto value = metadata(); value.time_reference = reference;
        require(read_bwf_metadata(export_bwf(wave(), value).wav_bytes) == value,
            "time-reference word boundaries round trip");
    }
}

void deterministic_mutation_sweep() {
    const Bytes original = export_bwf(wave(true), metadata()).wav_bytes;
    // Every one-byte high-bit mutation: exercise bounds without requiring full codec validation.
    for (std::size_t i = 0; i < original.size(); ++i) {
        Bytes mutated = original;
        mutated[i] ^= std::byte{0x80};
        std::string diagnostic;
        (void)read_bwf_metadata(mutated, &diagnostic);
        const auto out = export_bwf(mutated, metadata());
        if (out.accepted()) require(read_bwf_metadata(out.wav_bytes).has_value(), "accepted export reparses");
    }
}
}
int main() {
    try {
        source_cases();
        preservation_and_offsets();
        reject_malformed();
        reader_boundaries_and_metadata();
        deterministic_mutation_sweep();
        std::cout << "BWF metadata: source cases, preservation, malformed inputs and deterministic mutations passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
