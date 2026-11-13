#include "vanta/media/mp4.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <limits>
#include <string_view>
#include <utility>

namespace vanta::media {

namespace {

// Bounded big-endian reader over one byte range. Any read past the end
// sets `failed` and returns 0; callers check `failed` once per structure.
struct Reader {
    std::span<const std::byte> data{};
    std::size_t position{0};
    bool failed{false};

    [[nodiscard]] std::size_t remaining() const noexcept { return failed ? 0 : data.size() - position; }
    bool skip(std::size_t count) noexcept {
        if (count > remaining()) return failed = true, false;
        position += count;
        return true;
    }
    std::uint64_t read(std::size_t count) noexcept {
        if (count > remaining()) {
            failed = true;
            return 0;
        }
        std::uint64_t value = 0;
        for (std::size_t index = 0; index < count; ++index) {
            value = (value << 8U) | std::to_integer<std::uint64_t>(data[position + index]);
        }
        position += count;
        return value;
    }
    std::uint8_t u8() noexcept { return static_cast<std::uint8_t>(read(1)); }
    std::uint16_t u16() noexcept { return static_cast<std::uint16_t>(read(2)); }
    std::uint32_t u32() noexcept { return static_cast<std::uint32_t>(read(4)); }
    std::uint64_t u64() noexcept { return read(8); }
    std::span<const std::byte> bytes(std::size_t count) noexcept {
        if (count > remaining()) {
            failed = true;
            return {};
        }
        const auto view = data.subspan(position, count);
        position += count;
        return view;
    }
};

struct Box {
    std::string type{};
    // Payload after the header.
    std::span<const std::byte> payload{};
};

// Splits `data` into its immediate child boxes.
bool read_boxes(std::span<const std::byte> data, std::vector<Box>& boxes, std::string& error) {
    Reader reader{data};
    while (reader.remaining() > 0) {
        if (reader.remaining() < 8U) {
            error = "truncated box header";
            return false;
        }
        std::uint64_t size = reader.u32();
        const auto type_bytes = reader.bytes(4);
        std::string type;
        for (const std::byte value : type_bytes) type.push_back(static_cast<char>(std::to_integer<unsigned char>(value)));
        std::size_t header = 8;
        if (size == 1U) {
            size = reader.u64();
            header = 16;
        } else if (size == 0U) {
            size = header + reader.remaining();
        }
        if (reader.failed || size < header || size - header > reader.remaining()) {
            error = "box '" + type + "' size exceeds its container";
            return false;
        }
        const auto payload = reader.bytes(static_cast<std::size_t>(size - header));
        boxes.push_back({std::move(type), payload});
    }
    return true;
}

const Box* find(const std::vector<Box>& boxes, std::string_view type) {
    for (const Box& box : boxes) {
        if (box.type == type) return &box;
    }
    return nullptr;
}

std::optional<std::vector<Box>> children(const Box& box, std::string& error) {
    std::vector<Box> result;
    if (!read_boxes(box.payload, result, error)) return std::nullopt;
    return result;
}

// Full-box header: version and 24-bit flags.
std::uint8_t full_box(Reader& reader) {
    const std::uint8_t version = reader.u8();
    (void)reader.read(3);
    return version;
}

bool parse_avcc(std::span<const std::byte> payload, AvcConfig& config, std::string& error) {
    Reader reader{payload};
    if (reader.u8() != 1U) {
        error = "avcC configurationVersion must be 1";
        return false;
    }
    config.profile = reader.u8();
    config.profile_compatibility = reader.u8();
    config.level = reader.u8();
    config.nal_length_size = static_cast<std::uint8_t>((reader.u8() & 0x03U) + 1U);
    if (config.nal_length_size == 3U) {
        error = "avcC NAL length size 3 is invalid";
        return false;
    }
    const std::uint8_t sps_count = reader.u8() & 0x1FU;
    for (std::uint8_t index = 0; index < sps_count; ++index) {
        const auto set = reader.bytes(reader.u16());
        config.sequence_parameter_sets.emplace_back(set.begin(), set.end());
    }
    const std::uint8_t pps_count = reader.u8();
    for (std::uint8_t index = 0; index < pps_count; ++index) {
        const auto set = reader.bytes(reader.u16());
        config.picture_parameter_sets.emplace_back(set.begin(), set.end());
    }
    if (reader.failed || config.sequence_parameter_sets.empty() || config.picture_parameter_sets.empty()) {
        error = "avcC is truncated or has no parameter sets";
        return false;
    }
    return true;
}

// MPEG-4 descriptor length: up to four 7-bit groups.
std::uint32_t descriptor_length(Reader& reader) {
    std::uint32_t length = 0;
    for (int index = 0; index < 4; ++index) {
        const std::uint8_t value = reader.u8();
        length = (length << 7U) | (value & 0x7FU);
        if ((value & 0x80U) == 0U) break;
    }
    return length;
}

// Reads `count` bits MSB-first from a byte span.
struct BitReader {
    std::span<const std::byte> data{};
    std::size_t bit{0};
    bool failed{false};

    std::uint32_t read(std::uint32_t count) noexcept {
        std::uint32_t value = 0;
        for (std::uint32_t index = 0; index < count; ++index) {
            if (bit >= data.size() * 8U) {
                failed = true;
                return 0;
            }
            const auto byte = std::to_integer<std::uint32_t>(data[bit / 8U]);
            value = (value << 1U) | ((byte >> (7U - bit % 8U)) & 1U);
            ++bit;
        }
        return value;
    }
};

bool parse_esds(std::span<const std::byte> payload, AacConfig& config, std::string& error) {
    Reader reader{payload};
    (void)full_box(reader);
    if (reader.u8() != 0x03U) {
        error = "esds must start with an ES_Descriptor";
        return false;
    }
    (void)descriptor_length(reader);
    (void)reader.u16(); // ES_ID
    const std::uint8_t flags = reader.u8();
    if ((flags & 0x80U) != 0U) (void)reader.u16();
    if ((flags & 0x40U) != 0U) (void)reader.skip(reader.u8());
    if ((flags & 0x20U) != 0U) (void)reader.u16();
    if (reader.u8() != 0x04U) {
        error = "esds has no DecoderConfigDescriptor";
        return false;
    }
    (void)descriptor_length(reader);
    const std::uint8_t object_type_indication = reader.u8();
    (void)reader.skip(12); // streamType, bufferSizeDB, maxBitrate, avgBitrate
    if (object_type_indication != 0x40U) {
        error = "only MPEG-4 audio (AAC) is supported in esds";
        return false;
    }
    if (reader.u8() != 0x05U) {
        error = "esds has no DecoderSpecificInfo";
        return false;
    }
    const auto info = reader.bytes(descriptor_length(reader));
    if (reader.failed || info.empty()) {
        error = "esds is truncated";
        return false;
    }
    config.audio_specific_config.assign(info.begin(), info.end());

    static constexpr std::uint32_t kRates[13] = {96000, 88200, 64000, 48000, 44100, 32000, 24000,
                                                 22050, 16000, 12000, 11025, 8000,  7350};
    BitReader bits{info};
    std::uint32_t object_type = bits.read(5);
    if (object_type == 31U) object_type = 32U + bits.read(6);
    const std::uint32_t frequency_index = bits.read(4);
    std::uint32_t rate = 0;
    if (frequency_index == 15U) {
        rate = bits.read(24);
    } else if (frequency_index < 13U) {
        rate = kRates[frequency_index];
    }
    const std::uint32_t channels = bits.read(4);
    if (bits.failed || rate == 0U || object_type > 255U) {
        error = "AudioSpecificConfig is truncated or invalid";
        return false;
    }
    config.object_type = static_cast<std::uint8_t>(object_type);
    config.sample_rate = rate;
    config.channel_configuration = static_cast<std::uint8_t>(channels);
    return true;
}

bool parse_video_color(const Box& box, Mp4VideoColor& color, std::string& error) {
    const auto payload = box.payload;
    if (payload.size() < 4U) {
        error = "colr video color box is truncated";
        return false;
    }
    const auto type_is = [payload](const char* type) {
        for (std::size_t i = 0U; i < 4U; ++i) {
            if (std::to_integer<unsigned char>(payload[i]) != static_cast<unsigned char>(type[i])) return false;
        }
        return true;
    };
    const auto u16_at = [payload](const std::size_t offset) {
        return static_cast<std::uint16_t>(
            (std::to_integer<unsigned char>(payload[offset]) << 8U) |
            std::to_integer<unsigned char>(payload[offset + 1U]));
    };
    if (type_is("nclx")) {
        if (payload.size() != 11U || (std::to_integer<unsigned char>(payload[10U]) & 0x7FU) != 0U) {
            error = "colr nclx video color fields are malformed";
            return false;
        }
        color = {u16_at(4U), u16_at(6U), u16_at(8U),
                 (std::to_integer<unsigned char>(payload[10U]) & 0x80U) != 0U, true};
        return true;
    }
    if (type_is("nclc")) {
        if (payload.size() != 10U) {
            error = "colr nclc video color fields are malformed";
            return false;
        }
        color = {u16_at(4U), u16_at(6U), u16_at(8U), false, false};
        return true;
    }
    error = "colr video color parameter type is unsupported";
    return false;
}

bool parse_sample_entry(const Box& stsd, Mp4Track& track, std::string& error) {
    Reader reader{stsd.payload};
    (void)full_box(reader);
    const std::uint32_t entries = reader.u32();
    if (reader.failed || entries != 1U) {
        error = "each track must have exactly one sample description";
        return false;
    }
    std::vector<Box> boxes;
    if (!read_boxes(stsd.payload.subspan(reader.position), boxes, error)) return false;
    if (boxes.size() != 1U) {
        error = "sample description count does not match its boxes";
        return false;
    }
    const Box& entry = boxes.front();
    track.codec = entry.type;
    Reader fields{entry.payload};
    (void)fields.skip(8); // reserved + data_reference_index
    std::size_t children_at = 0;
    if (track.kind == TrackKind::video) {
        (void)fields.skip(16);
        track.width = fields.u16();
        track.height = fields.u16();
        children_at = 78;
    } else if (track.kind == TrackKind::audio) {
        if (fields.u16() != 0U) {
            error = "only version 0 audio sample entries are supported";
            return false;
        }
        (void)fields.skip(6);
        track.channel_count = fields.u16();
        (void)fields.skip(6); // samplesize, pre_defined, reserved
        track.sample_rate = fields.u32() >> 16U;
        children_at = 28;
    } else {
        return true;
    }
    if (fields.failed || entry.payload.size() < children_at) {
        error = "sample entry '" + entry.type + "' is truncated";
        return false;
    }
    std::vector<Box> extensions;
    if (!read_boxes(entry.payload.subspan(children_at), extensions, error)) return false;
    if (entry.type == "avc1" || entry.type == "avc3") {
        const Box* avcc = find(extensions, "avcC");
        if (avcc == nullptr) {
            error = "avc1 sample entry has no avcC";
            return false;
        }
        AvcConfig config{};
        if (!parse_avcc(avcc->payload, config, error)) return false;
        track.avc = std::move(config);
        const Box* color_box = find(extensions, "colr");
        if (color_box != nullptr) {
            if (std::count_if(extensions.begin(), extensions.end(), [](const Box& extension) {
                    return extension.type == "colr";
                }) != 1) {
                error = "avc1 sample entry has multiple colr boxes";
                return false;
            }
            const auto payload = color_box->payload;
            if (payload.size() < 4U) {
                error = "colr video color box is truncated";
                return false;
            }
            const bool known_type =
                (std::to_integer<unsigned char>(payload[0]) == 'n' &&
                 std::to_integer<unsigned char>(payload[1]) == 'c' &&
                 std::to_integer<unsigned char>(payload[2]) == 'l' &&
                 (std::to_integer<unsigned char>(payload[3]) == 'x' ||
                  std::to_integer<unsigned char>(payload[3]) == 'c'));
            if (known_type) {
                Mp4VideoColor color{};
                if (!parse_video_color(*color_box, color, error)) return false;
                track.video_color = color;
            }
        }
    } else if (entry.type == "mp4a") {
        const Box* esds = find(extensions, "esds");
        if (esds == nullptr) {
            error = "mp4a sample entry has no esds";
            return false;
        }
        AacConfig config{};
        if (!parse_esds(esds->payload, config, error)) return false;
        track.aac = std::move(config);
    }
    return true;
}

bool build_samples(const std::vector<Box>& stbl, std::size_t file_size, Mp4Track& track, std::string& error) {
    const Box* stsz = find(stbl, "stsz");
    const Box* stco = find(stbl, "stco");
    const Box* co64 = find(stbl, "co64");
    const Box* stsc = find(stbl, "stsc");
    const Box* stts = find(stbl, "stts");
    if (stsz == nullptr || (stco == nullptr && co64 == nullptr) || stsc == nullptr || stts == nullptr) {
        error = "sample table is missing stsz, stco/co64, stsc, or stts";
        return false;
    }

    // Sizes.
    Reader sizes{stsz->payload};
    (void)full_box(sizes);
    const std::uint32_t uniform_size = sizes.u32();
    const std::uint32_t sample_count = sizes.u32();
    if (sizes.failed || sample_count > kMaxMp4SamplesPerTrack) {
        error = "stsz is truncated or has too many samples";
        return false;
    }
    if (uniform_size == 0U && sizes.remaining() < static_cast<std::size_t>(sample_count) * 4U) {
        error = "stsz sample size table is truncated";
        return false;
    }
    track.samples.resize(sample_count);
    for (Mp4Sample& sample : track.samples) sample.size = uniform_size == 0U ? sizes.u32() : uniform_size;

    // Chunk offsets.
    std::vector<std::uint64_t> chunks;
    Reader offsets{stco != nullptr ? stco->payload : co64->payload};
    (void)full_box(offsets);
    const std::uint32_t chunk_count = offsets.u32();
    const std::size_t width = stco != nullptr ? 4U : 8U;
    if (offsets.failed || offsets.remaining() < static_cast<std::size_t>(chunk_count) * width) {
        error = "chunk offset table is truncated";
        return false;
    }
    chunks.reserve(chunk_count);
    for (std::uint32_t index = 0; index < chunk_count; ++index) chunks.push_back(offsets.read(width));

    // Sample-to-chunk: lay samples out chunk by chunk.
    Reader mapping{stsc->payload};
    (void)full_box(mapping);
    const std::uint32_t runs = mapping.u32();
    if (mapping.failed || mapping.remaining() < static_cast<std::size_t>(runs) * 12U || runs == 0U) {
        error = "stsc is truncated or empty";
        return false;
    }
    struct Run {
        std::uint32_t first_chunk;
        std::uint32_t samples_per_chunk;
    };
    std::vector<Run> run_table;
    for (std::uint32_t index = 0; index < runs; ++index) {
        const std::uint32_t first_chunk = mapping.u32();
        const std::uint32_t per_chunk = mapping.u32();
        const std::uint32_t description = mapping.u32();
        if (first_chunk == 0U || description != 1U ||
            (!run_table.empty() && first_chunk <= run_table.back().first_chunk)) {
            error = "stsc entries must be increasing and reference description 1";
            return false;
        }
        run_table.push_back({first_chunk, per_chunk});
    }
    std::size_t next = 0;
    for (std::size_t run = 0; run < run_table.size(); ++run) {
        const std::uint64_t first = run_table[run].first_chunk - 1U;
        const std::uint64_t end = run + 1U < run_table.size() ? run_table[run + 1U].first_chunk - 1U : chunks.size();
        if (end > chunks.size()) {
            error = "stsc references a chunk beyond stco";
            return false;
        }
        for (std::uint64_t chunk = first; chunk < end; ++chunk) {
            std::uint64_t offset = chunks[static_cast<std::size_t>(chunk)];
            for (std::uint32_t index = 0; index < run_table[run].samples_per_chunk; ++index) {
                if (next >= track.samples.size()) {
                    error = "chunks hold more samples than stsz declares";
                    return false;
                }
                Mp4Sample& sample = track.samples[next++];
                sample.offset = offset;
                if (offset > file_size || sample.size > file_size - offset) {
                    error = "a sample lies outside the file";
                    return false;
                }
                offset += sample.size;
            }
        }
    }
    if (next != track.samples.size()) {
        error = "chunks hold fewer samples than stsz declares";
        return false;
    }

    // Decode times.
    Reader times{stts->payload};
    (void)full_box(times);
    const std::uint32_t time_runs = times.u32();
    if (times.failed || times.remaining() < static_cast<std::size_t>(time_runs) * 8U) {
        error = "stts is truncated";
        return false;
    }
    std::size_t timed = 0;
    std::uint64_t clock = 0;
    for (std::uint32_t run = 0; run < time_runs; ++run) {
        const std::uint32_t count = times.u32();
        const std::uint32_t delta = times.u32();
        if (count > track.samples.size() - timed) {
            error = "stts covers more samples than stsz declares";
            return false;
        }
        for (std::uint32_t index = 0; index < count; ++index) {
            track.samples[timed++].decode_time = clock;
            clock += delta;
        }
    }
    if (timed != track.samples.size()) {
        error = "stts covers fewer samples than stsz declares";
        return false;
    }

    // Composition offsets (B-frames reorder presentation).
    if (const Box* ctts = find(stbl, "ctts")) {
        Reader shifts{ctts->payload};
        const std::uint8_t version = full_box(shifts);
        const std::uint32_t shift_runs = shifts.u32();
        if (shifts.failed || shifts.remaining() < static_cast<std::size_t>(shift_runs) * 8U) {
            error = "ctts is truncated";
            return false;
        }
        std::size_t shifted = 0;
        for (std::uint32_t run = 0; run < shift_runs; ++run) {
            const std::uint32_t count = shifts.u32();
            const std::uint32_t raw = shifts.u32();
            const std::int64_t shift = version == 0U ? static_cast<std::int64_t>(raw)
                                                     : static_cast<std::int64_t>(static_cast<std::int32_t>(raw));
            if (count > track.samples.size() - shifted) {
                error = "ctts covers more samples than stsz declares";
                return false;
            }
            for (std::uint32_t index = 0; index < count; ++index) track.samples[shifted++].composition_offset = shift;
        }
        if (shifted != track.samples.size()) {
            error = "ctts covers fewer samples than stsz declares";
            return false;
        }
    }

    // Sync samples; without stss every sample is a sync sample.
    if (const Box* stss = find(stbl, "stss")) {
        Reader syncs{stss->payload};
        (void)full_box(syncs);
        const std::uint32_t count = syncs.u32();
        if (syncs.failed || syncs.remaining() < static_cast<std::size_t>(count) * 4U) {
            error = "stss is truncated";
            return false;
        }
        for (std::uint32_t index = 0; index < count; ++index) {
            const std::uint32_t number = syncs.u32();
            if (number == 0U || number > track.samples.size()) {
                error = "stss names a sample that does not exist";
                return false;
            }
            track.samples[number - 1U].sync = true;
        }
    } else {
        for (Mp4Sample& sample : track.samples) sample.sync = true;
    }
    return true;
}

bool parse_edit_list(const Box& edts, Mp4Track& track, std::string& error) {
    const auto boxes = children(edts, error);
    if (!boxes) return false;
    const Box* elst = find(*boxes, "elst");
    if (elst == nullptr) return true;
    Reader reader{elst->payload};
    const std::uint8_t version = full_box(reader);
    const std::uint32_t count = reader.u32();
    for (std::uint32_t index = 0; index < count && !reader.failed; ++index) {
        const std::uint64_t segment = version == 1U ? reader.u64() : reader.u32();
        const std::int64_t media_time = version == 1U ? static_cast<std::int64_t>(reader.u64())
                                                      : static_cast<std::int32_t>(reader.u32());
        (void)reader.u32(); // media rate
        if (media_time == -1) {
            track.presentation_delay += segment;
        } else {
            track.media_start = static_cast<std::uint64_t>(media_time);
            break;
        }
    }
    if (reader.failed) {
        error = "elst is truncated";
        return false;
    }
    return true;
}

bool parse_track(const Box& trak, std::size_t file_size, Mp4Track& track, std::string& error) {
    const auto trak_boxes = children(trak, error);
    if (!trak_boxes) return false;
    const Box* tkhd = find(*trak_boxes, "tkhd");
    const Box* mdia = find(*trak_boxes, "mdia");
    if (tkhd == nullptr || mdia == nullptr) {
        error = "track is missing tkhd or mdia";
        return false;
    }
    Reader header{tkhd->payload};
    const std::uint8_t tkhd_version = full_box(header);
    (void)header.skip(tkhd_version == 1U ? 16U : 8U);
    track.track_id = header.u32();
    if (const Box* edts = find(*trak_boxes, "edts")) {
        if (!parse_edit_list(*edts, track, error)) return false;
    }

    const auto mdia_boxes = children(*mdia, error);
    if (!mdia_boxes) return false;
    const Box* mdhd = find(*mdia_boxes, "mdhd");
    const Box* hdlr = find(*mdia_boxes, "hdlr");
    const Box* minf = find(*mdia_boxes, "minf");
    if (mdhd == nullptr || hdlr == nullptr || minf == nullptr) {
        error = "track media is missing mdhd, hdlr, or minf";
        return false;
    }
    Reader media{mdhd->payload};
    const std::uint8_t mdhd_version = full_box(media);
    (void)media.skip(mdhd_version == 1U ? 16U : 8U);
    track.timescale = media.u32();
    track.duration = mdhd_version == 1U ? media.u64() : media.u32();
    Reader handler{hdlr->payload};
    (void)full_box(handler);
    (void)handler.u32();
    const std::uint32_t handler_type = handler.u32();
    if (header.failed || media.failed || handler.failed || track.timescale == 0U) {
        error = "track headers are truncated or have a zero timescale";
        return false;
    }
    track.kind = handler_type == 0x76696465U   ? TrackKind::video  // 'vide'
                 : handler_type == 0x736F756EU ? TrackKind::audio  // 'soun'
                                               : TrackKind::other;

    const auto minf_boxes = children(*minf, error);
    if (!minf_boxes) return false;
    const Box* stbl = find(*minf_boxes, "stbl");
    if (stbl == nullptr) {
        error = "track has no sample table";
        return false;
    }
    const auto stbl_boxes = children(*stbl, error);
    if (!stbl_boxes) return false;
    const Box* stsd = find(*stbl_boxes, "stsd");
    if (stsd == nullptr) {
        error = "track has no sample description";
        return false;
    }
    return parse_sample_entry(*stsd, track, error) && build_samples(*stbl_boxes, file_size, track, error);
}

} // namespace

const char* to_string(TrackKind kind) noexcept {
    switch (kind) {
    case TrackKind::video:
        return "video";
    case TrackKind::audio:
        return "audio";
    case TrackKind::other:
        return "other";
    }
    return "unknown";
}

const Mp4Track* Mp4File::first(TrackKind kind) const noexcept {
    for (const Mp4Track& track : tracks) {
        if (track.kind == kind) return &track;
    }
    return nullptr;
}

Mp4ParseResult parse_mp4(std::span<const std::byte> data) {
    Mp4ParseResult result{};
    std::vector<Box> top;
    if (!read_boxes(data, top, result.error)) return result;
    if (find(top, "ftyp") == nullptr) {
        result.error = "not an MP4 file (no ftyp box)";
        return result;
    }
    if (find(top, "moof") != nullptr) {
        result.error = "fragmented MP4 is unsupported";
        return result;
    }
    const Box* moov = find(top, "moov");
    if (moov == nullptr) {
        result.error = "MP4 has no moov box";
        return result;
    }
    const auto movie = children(*moov, result.error);
    if (!movie) return result;
    if (find(*movie, "mvex") != nullptr) {
        result.error = "fragmented MP4 is unsupported";
        return result;
    }
    const Box* mvhd = find(*movie, "mvhd");
    if (mvhd == nullptr) {
        result.error = "MP4 has no mvhd box";
        return result;
    }
    Mp4File file{};
    Reader header{mvhd->payload};
    const std::uint8_t version = full_box(header);
    (void)header.skip(version == 1U ? 16U : 8U);
    file.movie_timescale = header.u32();
    file.movie_duration = version == 1U ? header.u64() : header.u32();
    if (header.failed || file.movie_timescale == 0U) {
        result.error = "mvhd is truncated or has a zero timescale";
        return result;
    }
    for (const Box& box : *movie) {
        if (box.type != "trak") continue;
        if (file.tracks.size() == kMaxMp4Tracks) {
            result.error = "MP4 has too many tracks";
            return result;
        }
        Mp4Track track{};
        if (!parse_track(box, data.size(), track, result.error)) {
            result.error = "track " + std::to_string(file.tracks.size()) + ": " + result.error;
            return result;
        }
        file.tracks.push_back(std::move(track));
    }
    if (file.tracks.empty()) {
        result.error = "MP4 has no tracks";
        return result;
    }
    result.file = std::move(file);
    return result;
}

Mp4ParseResult parse_mp4_file(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return {std::nullopt, "could not open MP4 file: " + path.string()};
    std::vector<std::byte> bytes;
    std::transform(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>(),
                   std::back_inserter(bytes), [](char value) { return std::byte{static_cast<unsigned char>(value)}; });
    return parse_mp4(bytes);
}

} // namespace vanta::media
