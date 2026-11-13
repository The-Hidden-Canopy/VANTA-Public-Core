#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vanta::audio::production {

inline constexpr std::uint32_t kMaxMidiTempoMicroseconds = 0xFFFFFFU;

struct MidiNote {
    std::uint64_t id{0U};
    std::uint8_t channel{0U};
    std::uint8_t note{60U};
    std::uint8_t velocity{100U};
    std::uint32_t start_tick{0U};
    std::uint32_t duration_ticks{1U};
    float expression{0.0F};
    // Serialization rank only, not authority/provenance proof. Zero means
    // unspecified. Import assigns ranks from source tick, track and event
    // order, retaining cross-kind order even when PPQ conversion collapses ticks.
    std::uint64_t start_order{0U};
    std::uint64_t end_order{0U};
    std::uint8_t release_velocity{0U};
    // Retain the source's 0x9n/note/0 release form instead of rewriting it as
    // 0x8n. This form requires release_velocity == 0; it is still a typed off.
    bool note_off_as_zero_velocity_note_on{false};

    [[nodiscard]] bool valid(std::uint32_t max_ticks) const noexcept;
};

struct MidiClipConfig {
    std::uint16_t pulses_per_quarter{480U};
    std::uint32_t max_ticks{4U * 480U * 60U};
    std::size_t max_notes{4'096U};
    std::size_t max_channel_events{16'384U};
    std::size_t max_tempo_events{4'096U};

    [[nodiscard]] bool valid() const noexcept;
};

// Non-note channel messages retain their original status/data bytes so MIDI
// interchange does not silently discard controllers, program changes,
// pressure, or pitch-bend events. Note-on/off messages remain represented by
// MidiNote and are therefore not duplicated here.
struct MidiChannelEvent {
    std::uint64_t id{0U};
    std::uint32_t tick{0U};
    std::uint8_t status{0U};
    std::uint8_t data1{0U};
    std::uint8_t data2{0U};
    std::uint64_t serialization_order{0U}; // same rank domain as MidiNote edges

    friend bool operator==(const MidiChannelEvent&, const MidiChannelEvent&) = default;

    [[nodiscard]] bool valid(std::uint32_t max_ticks) const noexcept;
    [[nodiscard]] std::size_t data_size() const noexcept;
};

struct MidiTempoEvent {
    std::uint64_t id{0U};
    std::uint32_t tick{0U};
    std::uint32_t microseconds_per_quarter{500'000U};
    std::uint64_t serialization_order{0U};

    [[nodiscard]] bool valid(std::uint32_t max_ticks) const noexcept;
    friend bool operator==(const MidiTempoEvent&, const MidiTempoEvent&) = default;
};

struct MidiQuantizeConfig {
    std::uint32_t grid_ticks{480U};
    float strength{1.0F};
    // Swing is a bounded fraction of one grid interval applied to odd grid
    // positions. Zero is straight time; 0.5 is the maximum delayed groove.
    float swing{0.0F};

    [[nodiscard]] bool valid(std::uint32_t max_ticks) const noexcept;
};

enum class MidiQuantizeStatus : std::uint8_t {
    accepted,
    invalid_config,
    overflow,
};

struct MidiQuantizeResult {
    MidiQuantizeStatus status{MidiQuantizeStatus::invalid_config};
    std::size_t moved_notes{0U};
    std::uint64_t before_revision{0U};
    std::uint64_t after_revision{0U};

    [[nodiscard]] bool accepted() const noexcept { return status == MidiQuantizeStatus::accepted; }
};

enum class MusicStatus : std::uint8_t {
    accepted,
    invalid_config,
    invalid_note,
    duplicate_note,
    missing_note,
    missing_channel_event,
    capacity_exhausted,
    invalid_input,
    overflow,
    stale_revision,
};

[[nodiscard]] const char* to_string(MusicStatus status) noexcept;

struct MidiTempoMapResult {
    MusicStatus status{MusicStatus::invalid_input};
    std::uint64_t before_revision{0U};
    std::uint64_t after_revision{0U};
    // Present transition evidence only on acceptance; not a durable journal.
    std::vector<MidiTempoEvent> before_events{};
    std::vector<MidiTempoEvent> after_events{};
    std::optional<std::uint32_t> before_initial_tempo{};
    std::optional<std::uint32_t> after_initial_tempo{};

    [[nodiscard]] bool accepted() const noexcept { return status == MusicStatus::accepted; }
};

struct MidiEndTickResult {
    MusicStatus status{MusicStatus::invalid_input};
    std::uint64_t before_revision{0U};
    std::uint64_t after_revision{0U};
    // End values are transition evidence only when accepted.
    std::optional<std::uint32_t> before_end_tick{};
    std::optional<std::uint32_t> after_end_tick{};
    [[nodiscard]] bool accepted() const noexcept { return status == MusicStatus::accepted; }
};

struct MidiImportResult;

class MidiClip final {
public:
    explicit MidiClip(MidiClipConfig config = {});

    [[nodiscard]] bool valid() const noexcept { return valid_; }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] std::optional<std::uint32_t> declared_end_tick() const noexcept { return declared_end_tick_; }
    // Explicit end is >= every current event/note end and <= max_ticks. Later
    // edits must fit it; no silent extension. Null clears this authored bound.
    [[nodiscard]] MidiEndTickResult set_declared_end_tick(std::optional<std::uint32_t> end_tick,
                                                        std::uint64_t expected_revision);
    [[nodiscard]] const MidiClipConfig& config() const noexcept { return config_; }
    [[nodiscard]] const std::vector<MidiNote>& notes() const noexcept { return notes_; }
    [[nodiscard]] const std::vector<MidiChannelEvent>& channel_events() const noexcept { return channel_events_; }
    [[nodiscard]] const std::vector<MidiTempoEvent>& tempo_events() const noexcept { return tempo_events_; }
    [[nodiscard]] std::optional<std::uint32_t> initial_tempo_microseconds() const noexcept { return initial_tempo_microseconds_; }
    // Replace the complete desired map at expected_revision atomically, sorted
    // by tick, explicit serialization rank then ID; acceptance returns copied
    // before/after map evidence. Unspecified ranks follow specified ranks.
    // A baseline is an explicit policy, not a claimed source event. SMF import
    // supplies its implicit 500000 us baseline. Empty events + null baseline
    // clears the map and restores the export/query caller's fallback policy.
    [[nodiscard]] MidiTempoMapResult replace_tempo_map(std::span<const MidiTempoEvent> events,
        std::optional<std::uint32_t> initial_tempo_microseconds, std::uint64_t expected_revision);
    [[nodiscard]] std::optional<std::uint32_t> tempo_at(std::uint32_t tick,
                                                      std::uint32_t fallback_microseconds) const noexcept;
    [[nodiscard]] MusicStatus upsert(const MidiNote& note);
    [[nodiscard]] MusicStatus upsert_channel_event(const MidiChannelEvent& event);
    [[nodiscard]] MusicStatus remove(std::uint64_t note_id);
    [[nodiscard]] MusicStatus remove_channel_event(std::uint64_t event_id);
    [[nodiscard]] std::vector<MidiNote> active_notes_at(std::uint32_t tick) const;
    // Return the latest stateful non-note message for each channel/controller
    // slot at or before the requested tick. Latest means greatest tick, then
    // serialization rank and ID (matching SMF export within a slot; unspecified
    // ranks follow specified ranks),
    // independent of insertion order or an older event being updated later.
    // The returned events are snapshots in canonical slot order, not a replay
    // stream; future messages and note events are omitted. Pedal-held voices,
    // bank/program sequencing and channel-mode reset semantics are not inferred.
    [[nodiscard]] std::vector<MidiChannelEvent> chased_channel_events_at(std::uint32_t tick) const;
    [[nodiscard]] MidiQuantizeResult quantize(const MidiQuantizeConfig& config);
    // Uses this fallback only before the first map event when no explicit
    // baseline exists. Explicit tick-zero events replace the baseline event.
    [[nodiscard]] std::optional<std::vector<std::byte>> encode_smf(std::uint32_t tempo_microseconds) const;

private:
    // Fresh SMF candidate only: validate staged records once, never replace
    // live clip state or expose a general unchecked mutation API.
    friend MidiImportResult decode_smf(std::span<const std::byte> bytes, MidiClipConfig config);
    MidiClipConfig config_{};
    bool valid_{false};
    std::uint64_t revision_{0U};
    std::vector<MidiNote> notes_{};
    std::vector<MidiChannelEvent> channel_events_{};
    std::vector<MidiTempoEvent> tempo_events_{};
    std::optional<std::uint32_t> initial_tempo_microseconds_{};
    std::optional<std::uint32_t> declared_end_tick_{};
};

enum class MidiImportStatus : std::uint8_t {
    accepted,
    invalid_config,
    invalid_header,
    unsupported_format,
    unsupported_timebase,
    truncated,
    malformed_event,
    capacity_exhausted,
    invalid_note,
};

struct MidiImportResult {
    MidiImportStatus status{MidiImportStatus::invalid_header};
    std::optional<MidiClip> clip{};
    std::uint16_t format{0U};
    std::uint16_t track_count{0U};
    std::uint16_t source_pulses_per_quarter{0U};
    // Earliest declared source event; 500000 when none was declared. This
    // summary does not replace the clip's baseline and complete step map.
    std::uint32_t first_tempo_microseconds{500'000U};
    std::size_t ignored_controller_events{0U};
    std::size_t preserved_channel_events{0U};
    std::string diagnostic{};
    std::size_t preserved_tempo_events{0U};
    std::size_t end_of_track_count{0U}; // declared end set only when all tracks supply one
    // Complete omission totals only when accepted(). Payload byte counts exclude
    // delta/status/type/length framing; zero is not a lossless-file guarantee.
    std::size_t skipped_meta_events{0U}; // excludes retained tempo and consumed EOT
    std::size_t skipped_meta_payload_bytes{0U};
    std::size_t skipped_sysex_events{0U}; // both F0 and F7 events
    std::size_t skipped_sysex_payload_bytes{0U};
    std::size_t skipped_header_extension_bytes{0U};
    std::size_t skipped_trailing_bytes{0U}; // after the declared track table

    [[nodiscard]] bool has_omissions() const noexcept {
        return skipped_meta_events != 0U || skipped_sysex_events != 0U ||
               skipped_header_extension_bytes != 0U || skipped_trailing_bytes != 0U;
    }

    [[nodiscard]] bool accepted() const noexcept {
        return status == MidiImportStatus::accepted && clip.has_value();
    }
};

[[nodiscard]] const char* to_string(MidiImportStatus status) noexcept;

// Bounded SMF-0/1 importer. Notes, overlaps, tempo metadata, running status,
// and non-note channel messages are retained. System and vendor-specific
// events outside the native channel-event model remain rejected or skipped
// only where the status contract explicitly permits them.
// Channel data is checked before note indexing. The configured total-note
// bound applies at note-on admission, including open notes across tracks;
// same-key overlaps pair FIFO. Note ends may equal the clip's max_ticks.
// Every valid Set Tempo event is bounded/preserved; PPQ conversion retains
// source chronological order even when ticks collapse. This is a step map,
// not continuous tempo ramps or sample-clock playback compilation.
[[nodiscard]] MidiImportResult decode_smf(std::span<const std::byte> bytes, MidiClipConfig config = {});

} // namespace vanta::audio::production
