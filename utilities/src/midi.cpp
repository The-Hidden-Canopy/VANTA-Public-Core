#include "vanta/audio/midi.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <string_view>
#include <utility>

namespace vanta::audio::production {

namespace {

// Round an integral offset times a nonnegative binary32 weight exactly.
// At half ticks the final nonnegative position rounds upward, including
// negative offsets. The 24-bit significand times the bounded offset fits i64.
[[nodiscard]] std::int64_t weighted_offset(std::int64_t offset, float weight) noexcept {
    if (weight == 0.0F || offset == 0) return 0;
    int exponent = 0;
    const double fraction = std::frexp(static_cast<double>(weight), &exponent);
    const auto significand = static_cast<std::int64_t>(std::ldexp(fraction,24));
    exponent -= 24;
    const auto product = offset * significand;
    if (exponent < -63) return 0;
    const auto denominator = std::uint64_t{1} << -exponent;
    const auto magnitude = static_cast<std::uint64_t>(product < 0 ? -product : product);
    auto quotient = magnitude / denominator;
    const auto remainder = magnitude % denominator;
    if (product >= 0 ? remainder >= denominator-remainder : remainder > denominator-remainder) ++quotient;
    return product < 0 ? -static_cast<std::int64_t>(quotient) : static_cast<std::int64_t>(quotient);
}

[[nodiscard]] bool finite(float value) noexcept { return std::isfinite(value); }

void write_be16(std::vector<std::byte>& bytes, std::uint16_t value) {
    bytes.push_back(static_cast<std::byte>((value >> 8U) & 0xFFU));
    bytes.push_back(static_cast<std::byte>(value & 0xFFU));
}

void write_be32(std::vector<std::byte>& bytes, std::uint32_t value) {
    bytes.push_back(static_cast<std::byte>((value >> 24U) & 0xFFU));
    bytes.push_back(static_cast<std::byte>((value >> 16U) & 0xFFU));
    bytes.push_back(static_cast<std::byte>((value >> 8U) & 0xFFU));
    bytes.push_back(static_cast<std::byte>(value & 0xFFU));
}

void write_text(std::vector<std::byte>& bytes, const char* text) {
    while (*text != '\0') bytes.push_back(static_cast<std::byte>(*text++));
}

void write_vlq(std::vector<std::byte>& bytes, std::uint32_t value) {
    std::array<std::byte, 5U> encoded{};
    std::size_t count = 1U;
    encoded[0] = static_cast<std::byte>(value & 0x7FU);
    while ((value >>= 7U) != 0U) {
        encoded[count++] = static_cast<std::byte>((value & 0x7FU) | 0x80U);
    }
    while (count > 0U) bytes.push_back(encoded[--count]);
}

[[nodiscard]] std::uint16_t read_be16(std::span<const std::byte> bytes, std::size_t offset) noexcept {
    return static_cast<std::uint16_t>((std::to_integer<std::uint16_t>(bytes[offset]) << 8U) |
                                      std::to_integer<std::uint16_t>(bytes[offset + 1U]));
}

[[nodiscard]] std::uint32_t read_be32(std::span<const std::byte> bytes, std::size_t offset) noexcept {
    return (std::to_integer<std::uint32_t>(bytes[offset]) << 24U) |
           (std::to_integer<std::uint32_t>(bytes[offset + 1U]) << 16U) |
           (std::to_integer<std::uint32_t>(bytes[offset + 2U]) << 8U) |
           std::to_integer<std::uint32_t>(bytes[offset + 3U]);
}

[[nodiscard]] bool tag_at(std::span<const std::byte> bytes, std::size_t offset, std::string_view tag) noexcept {
    if (tag.size() != 4U || offset > bytes.size() || bytes.size() - offset < tag.size()) return false;
    for (std::size_t index = 0U; index < tag.size(); ++index) {
        if (std::to_integer<unsigned char>(bytes[offset + index]) !=
            static_cast<unsigned char>(tag[index])) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool read_vlq(std::span<const std::byte> bytes, std::size_t& cursor, std::size_t end,
                            std::uint32_t& value) noexcept {
    value = 0U;
    for (std::size_t count = 0U; count < 4U; ++count) {
        if (cursor >= end) return false;
        const std::uint8_t byte = std::to_integer<std::uint8_t>(bytes[cursor++]);
        if (value > 0x01FFFFFFU) return false;
        value = (value << 7U) | static_cast<std::uint32_t>(byte & 0x7FU);
        if ((byte & 0x80U) == 0U) return true;
    }
    return false;
}

struct PendingMidiNote {
    std::uint8_t channel{0U};
    std::uint8_t note{0U};
    std::uint8_t velocity{0U};
    std::uint64_t start_tick{0U};
    std::uint64_t start_order{0U};
};

} // namespace

bool MidiNote::valid(std::uint32_t max_ticks) const noexcept {
    return id != 0U && channel < 16U && note <= 127U && velocity <= 127U && release_velocity <= 127U &&
           (!note_off_as_zero_velocity_note_on || release_velocity == 0U) && duration_ticks > 0U &&
           start_tick < max_ticks && duration_ticks <= max_ticks - start_tick && finite(expression) && expression >= 0.0F &&
           expression <= 1.0F;
}

bool MidiClipConfig::valid() const noexcept {
    return pulses_per_quarter >= 24U && pulses_per_quarter <= 3'000U && max_ticks > 0U && max_ticks <= 16'000'000U &&
           max_notes > 0U && max_notes <= 65'536U && max_channel_events > 0U && max_channel_events <= 262'144U &&
           max_tempo_events > 0U && max_tempo_events <= 65'536U;
}

bool MidiTempoEvent::valid(std::uint32_t max_ticks) const noexcept {
    return id != 0U && tick <= max_ticks && microseconds_per_quarter > 0U &&
           microseconds_per_quarter <= kMaxMidiTempoMicroseconds;
}

bool MidiChannelEvent::valid(std::uint32_t max_ticks) const noexcept {
    const std::uint8_t command = status & 0xF0U;
    return id != 0U && tick <= max_ticks && status >= 0xA0U && status <= 0xEFU && status < 0xF0U &&
           (command == 0xA0U || command == 0xB0U || command == 0xC0U || command == 0xD0U || command == 0xE0U) &&
           data1 <= 127U && data2 <= 127U;
}

std::size_t MidiChannelEvent::data_size() const noexcept {
    const std::uint8_t command = status & 0xF0U;
    return (command == 0xC0U || command == 0xD0U) ? 1U : 2U;
}

bool MidiQuantizeConfig::valid(std::uint32_t max_ticks) const noexcept {
    return grid_ticks > 0U && grid_ticks <= max_ticks && std::isfinite(strength) && strength >= 0.0F &&
           strength <= 1.0F && std::isfinite(swing) && swing >= 0.0F && swing <= 0.5F;
}

const char* to_string(MusicStatus status) noexcept {
    switch (status) {
    case MusicStatus::accepted: return "accepted";
    case MusicStatus::invalid_config: return "invalid_config";
    case MusicStatus::invalid_note: return "invalid_note";
    case MusicStatus::duplicate_note: return "duplicate_note";
    case MusicStatus::missing_note: return "missing_note";
    case MusicStatus::missing_channel_event: return "missing_channel_event";
    case MusicStatus::capacity_exhausted: return "capacity_exhausted";
    case MusicStatus::invalid_input: return "invalid_input";
    case MusicStatus::overflow: return "overflow";
    case MusicStatus::stale_revision: return "stale_revision";
    }
    return "unknown";
}

const char* to_string(MidiImportStatus status) noexcept {
    switch (status) {
    case MidiImportStatus::accepted: return "accepted";
    case MidiImportStatus::invalid_config: return "invalid_config";
    case MidiImportStatus::invalid_header: return "invalid_header";
    case MidiImportStatus::unsupported_format: return "unsupported_format";
    case MidiImportStatus::unsupported_timebase: return "unsupported_timebase";
    case MidiImportStatus::truncated: return "truncated";
    case MidiImportStatus::malformed_event: return "malformed_event";
    case MidiImportStatus::capacity_exhausted: return "capacity_exhausted";
    case MidiImportStatus::invalid_note: return "invalid_note";
    }
    return "unknown";
}

MidiClip::MidiClip(MidiClipConfig config) : config_(config), valid_(config.valid()) {
    if (valid_) {
        notes_.reserve(config_.max_notes);
        channel_events_.reserve(config_.max_channel_events);
    }
}

MusicStatus MidiClip::upsert(const MidiNote& note) {
    if (!valid_) return MusicStatus::invalid_config;
    if (!note.valid(config_.max_ticks) || (declared_end_tick_ && note.start_tick + note.duration_ticks > *declared_end_tick_))
        return MusicStatus::invalid_note;
    const auto found = std::find_if(notes_.begin(), notes_.end(), [&note](const MidiNote& current) { return current.id == note.id; });
    if (found == notes_.end() && notes_.size() >= config_.max_notes) return MusicStatus::capacity_exhausted;
    if (revision_ == std::numeric_limits<std::uint64_t>::max()) return MusicStatus::overflow;
    if (found == notes_.end()) notes_.push_back(note);
    else *found = note;
    ++revision_;
    return MusicStatus::accepted;
}

MusicStatus MidiClip::upsert_channel_event(const MidiChannelEvent& event) {
    if (!valid_) return MusicStatus::invalid_config;
    if (!event.valid(config_.max_ticks) || (declared_end_tick_ && event.tick > *declared_end_tick_))
        return MusicStatus::invalid_input;
    const auto found = std::find_if(channel_events_.begin(), channel_events_.end(), [&event](const auto& current) {
        return current.id == event.id;
    });
    if (found == channel_events_.end() && channel_events_.size() >= config_.max_channel_events) {
        return MusicStatus::capacity_exhausted;
    }
    if (revision_ == std::numeric_limits<std::uint64_t>::max()) return MusicStatus::overflow;
    if (found == channel_events_.end()) channel_events_.push_back(event);
    else *found = event;
    ++revision_;
    return MusicStatus::accepted;
}

MusicStatus MidiClip::remove(std::uint64_t note_id) {
    if (!valid_) return MusicStatus::invalid_config;
    const auto found = std::find_if(notes_.begin(), notes_.end(), [note_id](const MidiNote& note) { return note.id == note_id; });
    if (found == notes_.end()) return MusicStatus::missing_note;
    if (revision_ == std::numeric_limits<std::uint64_t>::max()) return MusicStatus::overflow;
    notes_.erase(found);
    ++revision_;
    return MusicStatus::accepted;
}

MusicStatus MidiClip::remove_channel_event(std::uint64_t event_id) {
    if (!valid_) return MusicStatus::invalid_config;
    const auto found = std::find_if(channel_events_.begin(), channel_events_.end(), [event_id](const auto& event) {
        return event.id == event_id;
    });
    if (found == channel_events_.end()) return MusicStatus::missing_channel_event;
    if (revision_ == std::numeric_limits<std::uint64_t>::max()) return MusicStatus::overflow;
    channel_events_.erase(found);
    ++revision_;
    return MusicStatus::accepted;
}

MidiEndTickResult MidiClip::set_declared_end_tick(std::optional<std::uint32_t> end_tick, std::uint64_t expected_revision) {
    const auto refuse = [this](MusicStatus status) {
        return MidiEndTickResult{.status = status, .before_revision = revision_, .after_revision = revision_};
    };
    if (!valid_) return refuse(MusicStatus::invalid_config);
    if (expected_revision != revision_) return refuse(MusicStatus::stale_revision);
    if (end_tick) {
        if (*end_tick > config_.max_ticks) return refuse(MusicStatus::invalid_input);
        for (const auto& note : notes_)
            if (note.start_tick + note.duration_ticks > *end_tick) return refuse(MusicStatus::invalid_input);
        for (const auto& event : channel_events_)
            if (event.tick > *end_tick) return refuse(MusicStatus::invalid_input);
        for (const auto& event : tempo_events_)
            if (event.tick > *end_tick) return refuse(MusicStatus::invalid_input);
    }
    if (revision_ == std::numeric_limits<std::uint64_t>::max()) return refuse(MusicStatus::overflow);
    MidiEndTickResult result{.status = MusicStatus::accepted, .before_revision = revision_, .after_revision = revision_ + 1U,
        .before_end_tick = declared_end_tick_, .after_end_tick = end_tick};
    declared_end_tick_ = end_tick;
    ++revision_;
    return result;
}

MidiTempoMapResult MidiClip::replace_tempo_map(std::span<const MidiTempoEvent> events,
    std::optional<std::uint32_t> initial_tempo_microseconds, std::uint64_t expected_revision) {
    const auto refuse = [this](MusicStatus status) {
        return MidiTempoMapResult{.status = status, .before_revision = revision_, .after_revision = revision_};
    };
    if (!valid_) return refuse(MusicStatus::invalid_config);
    if (expected_revision != revision_) return refuse(MusicStatus::stale_revision);
    if (events.size() > config_.max_tempo_events) return refuse(MusicStatus::capacity_exhausted);
    if (initial_tempo_microseconds && (*initial_tempo_microseconds == 0U ||
                                     *initial_tempo_microseconds > kMaxMidiTempoMicroseconds))
        return refuse(MusicStatus::invalid_input);
    std::vector<std::uint64_t> ids;
    ids.reserve(events.size());
    for (const auto& event : events) {
        if (!event.valid(config_.max_ticks) || (declared_end_tick_ && event.tick > *declared_end_tick_))
            return refuse(MusicStatus::invalid_input);
        ids.push_back(event.id);
    }
    std::sort(ids.begin(), ids.end());
    if (std::adjacent_find(ids.begin(), ids.end()) != ids.end()) return refuse(MusicStatus::invalid_input);
    if (revision_ == std::numeric_limits<std::uint64_t>::max()) return refuse(MusicStatus::overflow);
    std::vector<MidiTempoEvent> candidate(events.begin(), events.end());
    std::sort(candidate.begin(), candidate.end(), [](const MidiTempoEvent& left, const MidiTempoEvent& right) {
        if (left.tick != right.tick) return left.tick < right.tick;
        const auto left_order = std::pair(left.serialization_order == 0U, left.serialization_order);
        const auto right_order = std::pair(right.serialization_order == 0U, right.serialization_order);
        if (left_order != right_order) return left_order < right_order;
        return left.id < right.id;
    });
    MidiTempoMapResult result{.status = MusicStatus::accepted, .before_revision = revision_, .after_revision = revision_ + 1U,
        .before_events = tempo_events_, .after_events = candidate, .before_initial_tempo = initial_tempo_microseconds_,
        .after_initial_tempo = initial_tempo_microseconds};
    tempo_events_ = std::move(candidate);
    initial_tempo_microseconds_ = initial_tempo_microseconds;
    ++revision_;
    return result;
}

std::optional<std::uint32_t> MidiClip::tempo_at(std::uint32_t tick, std::uint32_t fallback_microseconds) const noexcept {
    if (!valid_ || tick > config_.max_ticks || fallback_microseconds == 0U ||
        fallback_microseconds > kMaxMidiTempoMicroseconds) return std::nullopt;
    const auto after = std::upper_bound(tempo_events_.begin(), tempo_events_.end(), tick,
        [](std::uint32_t position, const MidiTempoEvent& event) { return position < event.tick; });
    if (after == tempo_events_.begin()) return initial_tempo_microseconds_.value_or(fallback_microseconds);
    return (after - 1)->microseconds_per_quarter;
}

std::vector<MidiNote> MidiClip::active_notes_at(std::uint32_t tick) const {
    std::vector<MidiNote> active;
    if (!valid_ || tick > config_.max_ticks) return active;
    for (const MidiNote& note : notes_) {
        if (note.start_tick <= tick && tick < note.start_tick + note.duration_ticks) active.push_back(note);
    }
    std::sort(active.begin(), active.end(), [](const MidiNote& left, const MidiNote& right) { return left.id < right.id; });
    return active;
}

std::vector<MidiChannelEvent> MidiClip::chased_channel_events_at(std::uint32_t tick) const {
    std::vector<MidiChannelEvent> chased;
    if (!valid_ || tick > config_.max_ticks) return chased;

    constexpr std::size_t kCommandSlots = 5U;
    constexpr std::size_t kChannels = 16U;
    constexpr std::size_t kDataSlots = 128U;
    constexpr std::size_t kSlotCount = kCommandSlots * kChannels * kDataSlots;
    std::array<std::optional<std::size_t>, kSlotCount> latest{};
    for (std::size_t index = 0U; index < channel_events_.size(); ++index) {
        const MidiChannelEvent& event = channel_events_[index];
        if (event.tick > tick) continue;
        const std::uint8_t command = event.status & 0xF0U;
        if (command < 0xA0U || command > 0xE0U) continue;
        const std::size_t command_slot = static_cast<std::size_t>((command >> 4U) - 0x0AU);
        const std::size_t channel = static_cast<std::size_t>(event.status & 0x0FU);
        const std::size_t data_slot = (command == 0xA0U || command == 0xB0U)
                                          ? static_cast<std::size_t>(event.data1)
                                          : 0U;
        const std::size_t slot = (command_slot * kChannels + channel) * kDataSlots + data_slot;
        // Upserts retain vector positions and authored/imported events need
        // not arrive in timeline order. Compare actual event coordinates; a
        // late insertion/update of an older tick must not rewind this slot.
        const auto& prior = latest[slot];
        const auto later = [&event](const MidiChannelEvent& previous) {
            if (previous.tick != event.tick) return previous.tick < event.tick;
            const auto before_order = std::pair(previous.serialization_order == 0U, previous.serialization_order);
            const auto after_order = std::pair(event.serialization_order == 0U, event.serialization_order);
            if (before_order != after_order) return before_order < after_order;
            return previous.id < event.id;
        };
        if (!prior || later(channel_events_[*prior]))
            latest[slot] = index;
    }
    for (const auto& index : latest) {
        if (index.has_value()) chased.push_back(channel_events_[*index]);
    }
    std::sort(chased.begin(), chased.end(), [](const MidiChannelEvent& left, const MidiChannelEvent& right) {
        if (left.status != right.status) return left.status < right.status;
        if (left.data1 != right.data1) return left.data1 < right.data1;
        if (left.tick != right.tick) return left.tick < right.tick;
        return left.id < right.id;
    });
    return chased;
}

MidiQuantizeResult MidiClip::quantize(const MidiQuantizeConfig& config) {
    MidiQuantizeResult result{.status = MidiQuantizeStatus::invalid_config,
                              .moved_notes = 0U,
                              .before_revision = revision_,
                              .after_revision = revision_};
    if (!valid_ || !config.valid(config_.max_ticks)) return result;
    std::vector<MidiNote> candidate = notes_;
    for (MidiNote& note : candidate) {
        const std::int64_t grid = static_cast<std::int64_t>(config.grid_ticks);
        const std::int64_t index = static_cast<std::int64_t>(
            (std::uint64_t{note.start_tick} + config.grid_ticks / 2U) / config.grid_ticks);
        const std::int64_t straight = index * grid;
        const std::int64_t swing_offset = index % 2 == 0 ? 0 : weighted_offset(grid, config.swing);
        const auto blended = static_cast<std::int64_t>(note.start_tick) +
                             weighted_offset(straight + swing_offset - note.start_tick, config.strength);
        if (blended < 0 || blended > std::numeric_limits<std::uint32_t>::max()) {
            result.status = MidiQuantizeStatus::overflow;
            return result;
        }
        std::uint64_t quantized = static_cast<std::uint64_t>(blended);
        if (quantized > config_.max_ticks - note.duration_ticks) {
            quantized = config_.max_ticks - note.duration_ticks;
        }
        if (quantized != note.start_tick) {
            note.start_tick = static_cast<std::uint32_t>(quantized);
            ++result.moved_notes;
        }
    }
    for (const MidiNote& note : candidate) {
        if (!note.valid(config_.max_ticks) || (declared_end_tick_ && note.start_tick + note.duration_ticks > *declared_end_tick_)) {
            result.status = MidiQuantizeStatus::overflow;
            result.moved_notes = 0U;
            return result;
        }
    }
    std::sort(candidate.begin(), candidate.end(), [](const MidiNote& left, const MidiNote& right) {
        if (left.start_tick != right.start_tick) return left.start_tick < right.start_tick;
        return left.id < right.id;
    });
    if (result.moved_notes == 0U) {
        result.status = MidiQuantizeStatus::accepted;
        return result;
    }
    if (revision_ == std::numeric_limits<std::uint64_t>::max()) {
        result.status = MidiQuantizeStatus::overflow;
        result.moved_notes = 0U;
        return result;
    }
    notes_ = std::move(candidate);
    result.status = MidiQuantizeStatus::accepted;
    if (result.moved_notes > 0U) ++revision_;
    result.after_revision = revision_;
    return result;
}

std::optional<std::vector<std::byte>> MidiClip::encode_smf(std::uint32_t tempo_microseconds) const {
    if (!valid_ || tempo_microseconds == 0U || tempo_microseconds > kMaxMidiTempoMicroseconds) return std::nullopt;
    struct Event {
        std::uint32_t tick{0U};
        std::uint64_t id{0U};
        std::array<std::uint8_t, 6U> bytes{};
        std::size_t byte_count{0U};
        bool tempo{false};
        std::uint64_t serialization_order{0U};
        bool implicit_baseline{false};
    };
    std::vector<Event> events;
    events.reserve(notes_.size() * 2U + channel_events_.size() + tempo_events_.size() + 1U);
    for (const MidiNote& note : notes_) {
        events.push_back(Event{note.start_tick, note.id,
                               {static_cast<std::uint8_t>(0x90U | note.channel), note.note, note.velocity}, 3U, false, note.start_order});
        events.push_back(Event{note.start_tick + note.duration_ticks, note.id,
                               {static_cast<std::uint8_t>((note.note_off_as_zero_velocity_note_on ? 0x90U : 0x80U) | note.channel),
                                note.note, note.release_velocity}, 3U, false, note.end_order});
    }
    for (const MidiChannelEvent& event : channel_events_) {
        events.push_back(Event{event.tick, event.id, {event.status, event.data1, event.data2},
            1U + event.data_size(), false, event.serialization_order});
    }
    const auto append_tempo = [&events](std::uint32_t tick, std::uint64_t id, std::uint32_t tempo,
                                      std::uint64_t order, bool implicit_baseline) {
        events.push_back(Event{tick, id, {0xFFU, 0x51U, 3U,
            static_cast<std::uint8_t>((tempo >> 16U) & 0xFFU),
            static_cast<std::uint8_t>((tempo >> 8U) & 0xFFU), static_cast<std::uint8_t>(tempo & 0xFFU)},
            6U, true, order, implicit_baseline});
    };
    if (tempo_events_.empty() || tempo_events_.front().tick != 0U)
        append_tempo(0U, 0U, initial_tempo_microseconds_.value_or(tempo_microseconds), 0U, true);
    for (const auto& event : tempo_events_)
        append_tempo(event.tick, event.id, event.microseconds_per_quarter, event.serialization_order, false);
    std::sort(events.begin(), events.end(), [](const Event& left, const Event& right) {
        if (left.tick != right.tick) return left.tick < right.tick;
        if (left.implicit_baseline != right.implicit_baseline) return left.implicit_baseline;
        const auto left_order = std::pair(left.serialization_order == 0U, left.serialization_order);
        const auto right_order = std::pair(right.serialization_order == 0U, right.serialization_order);
        if (left_order != right_order) return left_order < right_order;
        if (left.tempo != right.tempo) return left.tempo;
        if (left.bytes[0] != right.bytes[0]) return left.bytes[0] < right.bytes[0];
        return left.id < right.id;
    });
    std::vector<std::byte> track;
    std::uint32_t previous_tick = 0U;
    for (const Event& event : events) {
        write_vlq(track, event.tick - previous_tick);
        for (std::size_t index = 0U; index < event.byte_count; ++index) {
            track.push_back(static_cast<std::byte>(event.bytes[index]));
        }
        previous_tick = event.tick;
    }
    write_vlq(track, declared_end_tick_.value_or(previous_tick) - previous_tick);
    track.push_back(static_cast<std::byte>(0xFFU));
    track.push_back(static_cast<std::byte>(0x2FU));
    track.push_back(static_cast<std::byte>(0U));
    std::vector<std::byte> file;
    file.reserve(track.size() + 22U);
    write_text(file, "MThd");
    write_be32(file, 6U);
    write_be16(file, 0U);
    write_be16(file, 1U);
    write_be16(file, config_.pulses_per_quarter);
    write_text(file, "MTrk");
    write_be32(file, static_cast<std::uint32_t>(track.size()));
    file.insert(file.end(), track.begin(), track.end());
    return file;
}

MidiImportResult decode_smf(std::span<const std::byte> bytes, MidiClipConfig config) {
    MidiImportResult result{};
    const auto fail = [&result](MidiImportStatus status, std::string diagnostic) {
        result.status = status;
        result.diagnostic = std::move(diagnostic);
        result.clip.reset();
        return result;
    };
    if (!config.valid()) return fail(MidiImportStatus::invalid_config, "MIDI import configuration is invalid");
    if (bytes.size() > 8U * 1024U * 1024U) {
        return fail(MidiImportStatus::invalid_header, "MIDI file exceeds its bounded import size");
    }
    if (bytes.size() < 14U || !tag_at(bytes, 0U, "MThd")) {
        return fail(MidiImportStatus::invalid_header, "MIDI file header is missing");
    }
    const std::uint32_t header_length = read_be32(bytes, 4U);
    if (header_length < 6U) return fail(MidiImportStatus::invalid_header, "MIDI header is too short");
    if (header_length > bytes.size() - 8U) return fail(MidiImportStatus::truncated, "MIDI header is truncated");
    result.format = read_be16(bytes, 8U);
    result.track_count = read_be16(bytes, 10U);
    const std::uint16_t division = read_be16(bytes, 12U);
    result.source_pulses_per_quarter = division;
    if (result.format > 1U || (result.format == 0U && result.track_count != 1U) || result.track_count == 0U ||
        result.track_count > 128U) {
        return fail(MidiImportStatus::unsupported_format, "only bounded SMF-0 and SMF-1 files are supported");
    }
    if ((division & 0x8000U) != 0U || division < 24U || division > 3'000U) {
        return fail(MidiImportStatus::unsupported_timebase, "MIDI SMPTE or out-of-range timebase is unsupported");
    }

    const std::size_t track_start = 8U + static_cast<std::size_t>(header_length);
    if (track_start > bytes.size()) return fail(MidiImportStatus::truncated, "MIDI track table is truncated");
    result.skipped_header_extension_bytes = header_length - 6U;
    MidiClip clip(config);
    if (!clip.valid()) return fail(MidiImportStatus::invalid_config, "MIDI clip could not be constructed");
    std::vector<MidiNote> imported;
    imported.reserve(std::min<std::size_t>(config.max_notes, 4'096U));
    std::vector<MidiChannelEvent> imported_channel_events;
    imported_channel_events.reserve(std::min<std::size_t>(config.max_channel_events, 16'384U));
    struct ImportedTempo {
        std::uint64_t source_tick{0U};
        MidiTempoEvent event{};
    };
    std::vector<ImportedTempo> imported_tempos;
    imported_tempos.reserve(std::min<std::size_t>(config.max_tempo_events, 4'096U));
    struct SourceMessageOrder {
        std::uint64_t source_tick{0U};
        std::uint64_t byte_token{0U};
        std::uint64_t rank{0U};
    };
    std::vector<SourceMessageOrder> source_order;
    // Bound completed AND still-open notes across every track before storing
    // note-on data. An unterminated stream cannot bypass destination capacity.
    std::size_t admitted_notes = 0U;
    const auto scale_tick = [&config, division](std::uint64_t source_tick) -> std::optional<std::uint32_t> {
        if (source_tick > std::numeric_limits<std::uint64_t>::max() / config.pulses_per_quarter) return std::nullopt;
        const std::uint64_t numerator = source_tick * config.pulses_per_quarter;
        const std::uint64_t scaled = (numerator + division / 2U) / division;
        if (scaled >= config.max_ticks || scaled > std::numeric_limits<std::uint32_t>::max()) return std::nullopt;
        return static_cast<std::uint32_t>(scaled);
    };
    const auto scale_event_tick = [&config, division](std::uint64_t source_tick) -> std::optional<std::uint32_t> {
        if (source_tick > std::numeric_limits<std::uint64_t>::max() / config.pulses_per_quarter) return std::nullopt;
        const std::uint64_t numerator = source_tick * config.pulses_per_quarter;
        const std::uint64_t scaled = (numerator + division / 2U) / division;
        if (scaled > config.max_ticks || scaled > std::numeric_limits<std::uint32_t>::max()) return std::nullopt;
        return static_cast<std::uint32_t>(scaled);
    };
    std::optional<std::uint64_t> first_tempo_source_tick;
    std::uint64_t declared_source_end = 0U;
    std::size_t cursor = track_start;
    for (std::uint16_t track_index = 0U; track_index < result.track_count; ++track_index) {
        if (cursor > bytes.size() || bytes.size() - cursor < 8U || !tag_at(bytes, cursor, "MTrk")) {
            return fail(MidiImportStatus::truncated, "MIDI track header is missing or truncated");
        }
        const std::uint32_t track_length = read_be32(bytes, cursor + 4U);
        cursor += 8U;
        if (track_length > bytes.size() - cursor) return fail(MidiImportStatus::truncated, "MIDI track payload is truncated");
        const std::size_t track_end = cursor + track_length;
        std::size_t position = cursor;
        std::uint8_t running_status = 0U;
        std::uint64_t absolute_tick = 0U;
        std::array<std::vector<PendingMidiNote>, 16U * 128U> pending{};
        std::array<std::size_t, 16U * 128U> pending_heads{};
        while (position < track_end) {
            std::uint32_t delta = 0U;
            if (!read_vlq(bytes, position, track_end, delta) || absolute_tick > std::numeric_limits<std::uint64_t>::max() - delta) {
                return fail(MidiImportStatus::malformed_event, "MIDI delta time is malformed or overflows");
            }
            absolute_tick += delta;
            if (position >= track_end) return fail(MidiImportStatus::malformed_event, "MIDI event status is truncated");
            const std::uint64_t order_token = static_cast<std::uint64_t>(position) + 1U;
            const std::uint8_t first = std::to_integer<std::uint8_t>(bytes[position]);
            const bool running_data = first < 0x80U;
            const std::uint8_t status = running_data ? running_status : first;
            if (status == 0U) return fail(MidiImportStatus::malformed_event, "MIDI running status is missing");
            if (!running_data) ++position;
            if (status >= 0x80U && status <= 0xEFU) {
                const std::uint8_t command = status & 0xF0U;
                const std::uint8_t channel = status & 0x0FU;
                const std::size_t data_count = (command == 0xC0U || command == 0xD0U) ? 1U : 2U;
                std::array<std::uint8_t, 2U> data{};
                std::size_t data_index = 0U;
                if (running_data) {
                    data[data_index++] = first;
                    ++position;
                }
                while (data_index < data_count) {
                    if (position >= track_end) return fail(MidiImportStatus::malformed_event, "MIDI channel event is truncated");
                    data[data_index++] = std::to_integer<std::uint8_t>(bytes[position++]);
                }
                for (std::size_t index = 0U; index < data_count; ++index) {
                    if (data[index] >= 0x80U)
                        return fail(MidiImportStatus::malformed_event, "MIDI channel data must contain only 7-bit bytes");
                }
                running_status = status;
                if (command == 0x90U || command == 0x80U) {
                    const std::uint8_t note = data[0];
                    const bool note_on = command == 0x90U && data[1] != 0U;
                    const std::size_t slot = static_cast<std::size_t>(channel) * 128U + note;
                    auto& notes = pending[slot];
                    auto& head = pending_heads[slot];
                    if (note_on) {
                        if (admitted_notes == config.max_notes)
                            return fail(MidiImportStatus::capacity_exhausted, "MIDI note-on capacity was exceeded");
                        if (!scale_tick(absolute_tick))
                            return fail(MidiImportStatus::invalid_note, "MIDI note-on lies outside the bounded clip timeline");
                        notes.push_back({channel, note, data[1], absolute_tick, order_token});
                        ++admitted_notes;
                        source_order.push_back({absolute_tick, order_token});
                    } else {
                        if (head == notes.size() || absolute_tick <= notes[head].start_tick) {
                            return fail(MidiImportStatus::invalid_note,
                                        "MIDI note-off has no valid matching note-on at channel " +
                                            std::to_string(channel) + " note " + std::to_string(note) +
                                            " tick " + std::to_string(absolute_tick) + " status " +
                                            std::to_string(status));
                        }
                        // Keep FIFO overlap semantics without O(n) shifts on
                        // every note-off. Retained storage is bounded by the
                        // total note-on admission limit above.
                        const PendingMidiNote pending_note = notes[head++];
                        const auto start = scale_tick(pending_note.start_tick);
                        const auto end = scale_event_tick(absolute_tick);
                        if (!start.has_value() || !end.has_value() || *end <= *start) {
                            return fail(MidiImportStatus::invalid_note, "MIDI note lies outside the bounded clip timeline");
                        }
                        imported.push_back({.id = static_cast<std::uint64_t>(imported.size()) + 1U,
                                            .channel = pending_note.channel,
                                            .note = pending_note.note,
                                            .velocity = pending_note.velocity,
                                            .start_tick = *start,
                                            .duration_ticks = *end - *start,
                                            .expression = static_cast<float>(pending_note.velocity) / 127.0F,
                                            .start_order = pending_note.start_order, .end_order = order_token,
                                            .release_velocity = data[1], .note_off_as_zero_velocity_note_on = command == 0x90U});
                        source_order.push_back({absolute_tick, order_token});
                    }
                } else {
                    if (imported_channel_events.size() >= config.max_channel_events) {
                        return fail(MidiImportStatus::capacity_exhausted,
                                    "MIDI channel-event capacity was exceeded");
                    }
                    const auto tick = scale_event_tick(absolute_tick);
                    if (!tick.has_value()) {
                        return fail(MidiImportStatus::malformed_event,
                                    "MIDI channel event lies outside the bounded clip timeline");
                    }
                    imported_channel_events.push_back(
                        {.id = static_cast<std::uint64_t>(imported_channel_events.size()) + 1U,
                         .tick = *tick,
                         .status = status,
                         .data1 = data[0],
                         .data2 = data_count == 2U ? data[1] : static_cast<std::uint8_t>(0U),
                         .serialization_order = order_token});
                    source_order.push_back({absolute_tick, order_token});
                }
                continue;
            }
            running_status = 0U;
            if (status == 0xFFU) {
                if (position >= track_end) return fail(MidiImportStatus::malformed_event, "MIDI meta event is truncated");
                const std::uint8_t meta_type = std::to_integer<std::uint8_t>(bytes[position++]);
                std::uint32_t length = 0U;
                if (!read_vlq(bytes, position, track_end, length) || length > track_end - position) {
                    return fail(MidiImportStatus::malformed_event, "MIDI meta payload is malformed");
                }
                if (meta_type == 0x51U) {
                    if (length != 3U)
                        return fail(MidiImportStatus::malformed_event, "MIDI tempo must contain exactly three bytes");
                    const std::uint32_t tempo = (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[position])) << 16U) |
                                                (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[position + 1U])) << 8U) |
                                                std::to_integer<std::uint8_t>(bytes[position + 2U]);
                    if (tempo == 0U)
                        return fail(MidiImportStatus::malformed_event, "MIDI tempo must be positive");
                    if (imported_tempos.size() == config.max_tempo_events)
                        return fail(MidiImportStatus::capacity_exhausted, "MIDI tempo-event capacity was exceeded");
                    const auto tick = scale_event_tick(absolute_tick);
                    if (!tick) return fail(MidiImportStatus::malformed_event, "MIDI tempo lies outside the bounded clip timeline");
                    imported_tempos.push_back({absolute_tick,
                        {static_cast<std::uint64_t>(imported_tempos.size()) + 1U, *tick, tempo, order_token}});
                    source_order.push_back({absolute_tick, order_token});
                    if (!first_tempo_source_tick || absolute_tick < *first_tempo_source_tick) {
                        result.first_tempo_microseconds = tempo;
                        first_tempo_source_tick = absolute_tick;
                    }
                } else if (meta_type == 0x2FU && length != 0U) {
                    return fail(MidiImportStatus::malformed_event, "MIDI end-of-track meta event has a payload");
                } else if (meta_type != 0x2FU) {
                    ++result.skipped_meta_events;
                    result.skipped_meta_payload_bytes += length;
                }
                position += length;
                if (meta_type == 0x2FU) {
                    if (position != track_end)
                        return fail(MidiImportStatus::malformed_event, "MIDI end-of-track must be the final track event");
                    ++result.end_of_track_count;
                    declared_source_end = std::max(declared_source_end, absolute_tick);
                }
                continue;
            }
            if (status == 0xF0U || status == 0xF7U) {
                std::uint32_t length = 0U;
                if (!read_vlq(bytes, position, track_end, length) || length > track_end - position) {
                    return fail(MidiImportStatus::malformed_event, "MIDI system-exclusive payload is malformed");
                }
                ++result.skipped_sysex_events;
                result.skipped_sysex_payload_bytes += length;
                position += length;
                continue;
            }
            return fail(MidiImportStatus::malformed_event, "MIDI system event is unsupported");
        }
        for (std::size_t slot = 0U; slot < pending.size(); ++slot) {
            if (pending_heads[slot] != pending[slot].size())
                return fail(MidiImportStatus::invalid_note, "MIDI track ended with an open note");
        }
        cursor = track_end;
    }
    result.skipped_trailing_bytes = bytes.size() - cursor;
    // Tokens are exact byte offsets in the caller-supplied byte snapshot.
    // Rank retained messages by original source tick, then track/event byte
    // order. This survives PPQ rounding and later note-ID canonicalization.
    // Total entries are bounded by 2*max_notes + channel/tempo capacities.
    std::sort(source_order.begin(), source_order.end(), [](const SourceMessageOrder& left, const SourceMessageOrder& right) {
        if (left.source_tick != right.source_tick) return left.source_tick < right.source_tick;
        return left.byte_token < right.byte_token;
    });
    for (std::size_t index = 0U; index < source_order.size(); ++index)
        source_order[index].rank = static_cast<std::uint64_t>(index) + 1U;
    std::sort(source_order.begin(), source_order.end(), [](const SourceMessageOrder& left, const SourceMessageOrder& right) {
        return left.byte_token < right.byte_token;
    });
    const auto rank_for = [&source_order](std::uint64_t token) {
        const auto found = std::lower_bound(source_order.begin(), source_order.end(), token,
            [](const SourceMessageOrder& entry, std::uint64_t value) { return entry.byte_token < value; });
        return found != source_order.end() && found->byte_token == token ? found->rank : std::uint64_t{0U};
    };
    for (auto& note : imported) {
        note.start_order = rank_for(note.start_order);
        note.end_order = rank_for(note.end_order);
        if (note.start_order == 0U || note.end_order == 0U)
            return fail(MidiImportStatus::malformed_event, "MIDI note source order is missing");
    }
    for (auto& event : imported_channel_events) {
        event.serialization_order = rank_for(event.serialization_order);
        if (event.serialization_order == 0U)
            return fail(MidiImportStatus::malformed_event, "MIDI channel source order is missing");
    }
    for (auto& tempo : imported_tempos) {
        tempo.event.serialization_order = rank_for(tempo.event.serialization_order);
        if (tempo.event.serialization_order == 0U)
            return fail(MidiImportStatus::malformed_event, "MIDI tempo source order is missing");
    }
    std::sort(imported.begin(), imported.end(), [](const MidiNote& left, const MidiNote& right) {
        if (left.start_tick != right.start_tick) return left.start_tick < right.start_tick;
        if (left.channel != right.channel) return left.channel < right.channel;
        if (left.note != right.note) return left.note < right.note;
        return left.id < right.id;
    });
    if (imported.size() > config.max_notes || imported_channel_events.size() > config.max_channel_events)
        return fail(MidiImportStatus::capacity_exhausted, "MIDI staged record capacity was exceeded");
    for (std::size_t index = 0U; index < imported.size(); ++index) {
        imported[index].id = static_cast<std::uint64_t>(index) + 1U;
        if (!imported[index].valid(config.max_ticks))
            return fail(MidiImportStatus::invalid_note, "MIDI note admission failed");
    }
    for (std::size_t index = 0U; index < imported_channel_events.size(); ++index) {
        const auto& event = imported_channel_events[index];
        if (!event.valid(config.max_ticks) || event.id != static_cast<std::uint64_t>(index) + 1U)
            return fail(MidiImportStatus::malformed_event, "MIDI channel-event admission failed");
    }
    // Both ID domains are generated consecutive/unique by this decoder, and
    // every field/count has passed its normal admission predicate. Move into
    // this NEW private candidate once, avoiding repeated linear ID searches.
    // Preserve the legacy per-record authoring revision exactly; tempo/end
    // still use their existing fenced transitions before any publication.
    clip.revision_ = static_cast<std::uint64_t>(imported.size()) + imported_channel_events.size();
    clip.notes_ = std::move(imported);
    clip.channel_events_ = std::move(imported_channel_events);
    // Preserve actual source chronology across tracks even when PPQ rounding
    // collapses distinct source ticks onto one destination tick. Equal source
    // ticks retain track traversal/event order as the explicit tie policy.
    std::sort(imported_tempos.begin(), imported_tempos.end(), [](const ImportedTempo& left, const ImportedTempo& right) {
        if (left.source_tick != right.source_tick) return left.source_tick < right.source_tick;
        return left.event.id < right.event.id;
    });
    std::vector<MidiTempoEvent> tempo_map;
    tempo_map.reserve(imported_tempos.size());
    for (const auto& imported_tempo : imported_tempos) {
        MidiTempoEvent event = imported_tempo.event;
        event.id = static_cast<std::uint64_t>(tempo_map.size()) + 1U;
        tempo_map.push_back(event);
    }
    if (!clip.replace_tempo_map(tempo_map, 500'000U, clip.revision()).accepted())
        return fail(MidiImportStatus::malformed_event, "MIDI tempo-map admission failed");
    if (result.end_of_track_count == result.track_count) {
        const auto end_tick = scale_event_tick(declared_source_end);
        if (!end_tick || !clip.set_declared_end_tick(end_tick, clip.revision()).accepted())
            return fail(MidiImportStatus::malformed_event, "MIDI declared end lies outside the bounded clip timeline");
    }
    result.preserved_channel_events = clip.channel_events().size();
    result.preserved_tempo_events = imported_tempos.size();
    result.status = MidiImportStatus::accepted;
    result.clip = std::move(clip);
    result.diagnostic = result.preserved_channel_events == 0U
                            ? "SMF imported without non-note channel events"
                            : "SMF imported with non-note channel events preserved";
    if (result.has_omissions())
        result.diagnostic += "; source metadata/system-exclusive/header-extension/trailing data was omitted; inspect omission totals";
    return result;
}

} // namespace vanta::audio::production
