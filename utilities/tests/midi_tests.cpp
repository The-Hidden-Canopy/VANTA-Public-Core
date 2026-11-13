#include "vanta/audio/midi.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace vanta::audio::production;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void append_be16(std::vector<std::byte>& bytes, std::uint16_t value) {
    bytes.push_back(static_cast<std::byte>((value >> 8U) & 0xFFU));
    bytes.push_back(static_cast<std::byte>(value & 0xFFU));
}

void append_be32(std::vector<std::byte>& bytes, std::uint32_t value) {
    bytes.push_back(static_cast<std::byte>((value >> 24U) & 0xFFU));
    bytes.push_back(static_cast<std::byte>((value >> 16U) & 0xFFU));
    bytes.push_back(static_cast<std::byte>((value >> 8U) & 0xFFU));
    bytes.push_back(static_cast<std::byte>(value & 0xFFU));
}

void append_vlq(std::vector<std::byte>& bytes, std::uint32_t value) {
    std::array<std::uint8_t, 4U> encoded{};
    std::size_t count = 1U;
    encoded[0] = static_cast<std::uint8_t>(value & 0x7FU);
    while ((value >>= 7U) != 0U) encoded[count++] = static_cast<std::uint8_t>((value & 0x7FU) | 0x80U);
    while (count > 0U) bytes.push_back(static_cast<std::byte>(encoded[--count]));
}

std::vector<std::byte> smf_fixture(std::uint16_t tracks) {
    std::vector<std::byte> file;
    file.insert(file.end(), {static_cast<std::byte>('M'), static_cast<std::byte>('T'), static_cast<std::byte>('h'),
                             static_cast<std::byte>('d')});
    append_be32(file, 6U);
    append_be16(file, tracks == 1U ? 0U : 1U);
    append_be16(file, tracks);
    append_be16(file, 480U);
    for (std::uint16_t track_index = 0U; track_index < tracks; ++track_index) {
        std::vector<std::byte> track;
        if (track_index == 0U) {
            append_vlq(track, 0U);
            track.insert(track.end(), {static_cast<std::byte>(0xFFU), static_cast<std::byte>(0x51U),
                                       static_cast<std::byte>(3U), static_cast<std::byte>(0x07U),
                                       static_cast<std::byte>(0xA1U), static_cast<std::byte>(0x20U)});
        }
        append_vlq(track, 0U);
        track.insert(track.end(), {static_cast<std::byte>(0x90U), static_cast<std::byte>(60U + (track_index % 12U)),
                                   static_cast<std::byte>(100U)});
        append_vlq(track, 240U);
        if (track_index == 0U) {
            // Running status with note-on velocity zero is a legal note-off.
            track.insert(track.end(), {static_cast<std::byte>(60U), static_cast<std::byte>(0U)});
            append_vlq(track, 0U);
            track.insert(track.end(), {static_cast<std::byte>(0xB0U), static_cast<std::byte>(7U),
                                       static_cast<std::byte>(100U)});
        } else {
            track.insert(track.end(), {static_cast<std::byte>(0x80U), static_cast<std::byte>(60U + (track_index % 12U)),
                                       static_cast<std::byte>(0U)});
        }
        append_vlq(track, 0U);
        track.insert(track.end(), {static_cast<std::byte>(0xFFU), static_cast<std::byte>(0x2FU), static_cast<std::byte>(0U)});
        file.insert(file.end(), {static_cast<std::byte>('M'), static_cast<std::byte>('T'), static_cast<std::byte>('r'),
                                 static_cast<std::byte>('k')});
        append_be32(file, static_cast<std::uint32_t>(track.size()));
        file.insert(file.end(), track.begin(), track.end());
    }
    return file;
}

void test_midi_edit_seek_and_smf() {
    MidiClip clip({.pulses_per_quarter = 480U, .max_ticks = 4'000U, .max_notes = 2U});
    require(clip.upsert(MidiNote{1U, 0U, 60U, 100U, 100U, 240U, 0.5F}) == MusicStatus::accepted,
            "MIDI note must be admitted");
    require(clip.upsert(MidiNote{2U, 0U, 64U, 90U, 200U, 120U, 0.2F}) == MusicStatus::accepted,
            "second MIDI note must be admitted");
    require(clip.active_notes_at(150U).size() == 1U && clip.active_notes_at(150U).front().id == 1U,
            "seek chase must return notes active at the requested tick");
    require(clip.active_notes_at(220U).size() == 2U, "overlapping notes must remain deterministic");
    const auto smf = clip.encode_smf(500'000U);
    require(smf.has_value() && smf->size() > 22U && static_cast<char>((*smf)[0]) == 'M',
            "valid MIDI clip must encode a native SMF container");
    require(clip.upsert(MidiNote{3U, 0U, 70U, 80U, 10U, 1U, 0.0F}) == MusicStatus::capacity_exhausted,
            "MIDI note capacity must be explicit");
    require(clip.upsert_channel_event({.id = 50U, .tick = 150U, .status = 0xB0U, .data1 = 7U, .data2 = 96U}) ==
                MusicStatus::accepted,
            "bounded non-note channel events must be admitted");
    require(clip.upsert_channel_event({.id = 51U, .tick = 150U, .status = 0x90U, .data1 = 60U, .data2 = 100U}) ==
                MusicStatus::invalid_input,
            "note messages must remain owned by the note model rather than the channel-event sidecar");
    require(clip.remove_channel_event(50U) == MusicStatus::accepted &&
                clip.remove_channel_event(50U) == MusicStatus::missing_channel_event,
            "channel-event removal must be revisioned and missing identities must fail explicitly");
    MidiNote invalid{9U, 16U, 60U, 100U, 0U, 1U, 0.0F};
    require(clip.upsert(invalid) == MusicStatus::invalid_note, "invalid MIDI channel must fail closed");
}

void test_midi_controller_chase_is_bounded_and_deterministic() {
    MidiClip clip({.pulses_per_quarter = 480U, .max_ticks = 4'000U, .max_notes = 8U, .max_channel_events = 16U});
    require(clip.upsert_channel_event({1U, 100U, 0xB0U, 7U, 80U}) == MusicStatus::accepted &&
                clip.upsert_channel_event({2U, 200U, 0xB0U, 7U, 100U}) == MusicStatus::accepted &&
                clip.upsert_channel_event({3U, 150U, 0xB1U, 1U, 64U}) == MusicStatus::accepted &&
                clip.upsert_channel_event({4U, 250U, 0xC0U, 10U, 0U}) == MusicStatus::accepted &&
                clip.upsert_channel_event({5U, 260U, 0xE0U, 1U, 64U}) == MusicStatus::accepted,
            "controller-chase fixture events must be admitted");
    const auto before = clip.chased_channel_events_at(199U);
    require(before.size() == 2U && before[0] == MidiChannelEvent{1U, 100U, 0xB0U, 7U, 80U} &&
                before[1] == MidiChannelEvent{3U, 150U, 0xB1U, 1U, 64U},
            "controller chase must return the latest state at or before the seek without future events");
    const auto after = clip.chased_channel_events_at(300U);
    require(after.size() == 4U && after[0] == MidiChannelEvent{2U, 200U, 0xB0U, 7U, 100U} &&
                after[1] == MidiChannelEvent{3U, 150U, 0xB1U, 1U, 64U} &&
                after[2] == MidiChannelEvent{4U, 250U, 0xC0U, 10U, 0U} &&
                after[3] == MidiChannelEvent{5U, 260U, 0xE0U, 1U, 64U},
            "controller chase must retain one deterministic state per channel/message slot");
    require(clip.chased_channel_events_at(4'001U).empty(),
            "a seek outside the bounded clip must fail closed without returning stale controller state");
}

void test_smf_import_preserves_bounded_note_fidelity_and_reports_loss() {
    const auto fixture = smf_fixture(16U);
    const auto imported = decode_smf(fixture, MidiClipConfig{.pulses_per_quarter = 480U,
                                                              .max_ticks = 4'000U,
                                                              .max_notes = 32U});
    require(imported.accepted() && imported.format == 1U && imported.track_count == 16U &&
                imported.source_pulses_per_quarter == 480U && imported.first_tempo_microseconds == 500'000U,
            "SMF-1 import must accept more than fifteen tracks and retain tempo metadata: status=" +
                std::string(to_string(imported.status)) + " tracks=" + std::to_string(imported.track_count) +
                " tempo=" + std::to_string(imported.first_tempo_microseconds) + " diagnostic=" + imported.diagnostic);
    require(imported.clip->notes().size() == 16U && imported.ignored_controller_events == 0U &&
                imported.preserved_channel_events == 1U && imported.clip->channel_events().size() == 1U &&
                imported.clip->channel_events().front().status == 0xB0U &&
                imported.clip->channel_events().front().data1 == 7U &&
                imported.clip->channel_events().front().data2 == 100U &&
                imported.clip->channel_events().front().tick == 240U,
            "SMF import must preserve non-note controller identity instead of silently dropping it");
    require(imported.clip->active_notes_at(120U).size() == 16U,
            "SMF imported notes must remain active at their source midpoint");
    const auto reencoded = imported.clip->encode_smf(500'000U);
    require(reencoded.has_value(), "an imported native clip must export to a bounded SMF");
    const auto round_trip = decode_smf(*reencoded, MidiClipConfig{.pulses_per_quarter = 480U,
                                                                    .max_ticks = 4'000U,
                                                                    .max_notes = 32U});
    require(round_trip.accepted(), "SMF re-import after channel-event export must remain accepted: " + round_trip.diagnostic);
    const auto& source_event = imported.clip->channel_events().front();
    require(round_trip.accepted(), "SMF re-import after channel-event export must remain accepted: " + round_trip.diagnostic);
    require(!round_trip.clip->channel_events().empty(), "SMF channel-event export must retain at least one event");
    const auto& round_event = round_trip.clip->channel_events().front();
    require(round_trip.accepted() && round_trip.clip->notes().size() == imported.clip->notes().size() &&
                round_trip.clip->notes().front().start_tick == imported.clip->notes().front().start_tick &&
                round_trip.clip->notes().front().duration_ticks == imported.clip->notes().front().duration_ticks &&
                round_trip.clip->channel_events().size() == 1U &&
                round_event == source_event,
            "SMF note and non-note channel data must round-trip through the native clip: source=" +
                std::to_string(source_event.id) + "/" + std::to_string(source_event.tick) + "/" +
                std::to_string(source_event.status) + "/" + std::to_string(source_event.data1) + "/" +
                std::to_string(source_event.data2) + " round=" + std::to_string(round_event.id) + "/" +
                std::to_string(round_event.tick) + "/" + std::to_string(round_event.status) + "/" +
                std::to_string(round_event.data1) + "/" + std::to_string(round_event.data2));

    auto truncated = fixture;
    truncated.pop_back();
    require(decode_smf(truncated).status == MidiImportStatus::truncated,
            "truncated SMF input must fail closed");
    auto unsupported = fixture;
    unsupported[9U] = static_cast<std::byte>(2U);
    require(decode_smf(unsupported).status == MidiImportStatus::unsupported_format,
            "SMF format 2 must remain explicitly unsupported");
    auto smpte = fixture;
    smpte[12U] = static_cast<std::byte>(0xE7U);
    require(decode_smf(smpte).status == MidiImportStatus::unsupported_timebase,
            "SMPTE timebases must not be misread as PPQ ticks");
    require(decode_smf(fixture, MidiClipConfig{.pulses_per_quarter = 480U,
                                                .max_ticks = 4'000U,
                                                .max_notes = 8U}).status == MidiImportStatus::capacity_exhausted,
            "SMF import must enforce the destination note bound");
    require(decode_smf(fixture, MidiClipConfig{.pulses_per_quarter = 480U,
                                                .max_ticks = 4'000U,
                                                .max_notes = 32U,
                                                .max_channel_events = 0U}).status == MidiImportStatus::invalid_config,
            "SMF import must reject an invalid non-note channel-event bound");
}

void test_midi_quantize_is_transactional_and_groove_aware() {
    MidiClip clip({.pulses_per_quarter = 480U, .max_ticks = 2'000U, .max_notes = 8U});
    require(clip.upsert({1U, 0U, 60U, 100U, 110U, 120U, 0.5F}) == MusicStatus::accepted &&
                clip.upsert({2U, 0U, 64U, 100U, 520U, 120U, 0.5F}) == MusicStatus::accepted &&
                clip.upsert({3U, 0U, 67U, 100U, 970U, 120U, 0.5F}) == MusicStatus::accepted,
            "quantize fixture notes must be admitted");
    const std::uint64_t before = clip.revision();
    const auto straight = clip.quantize({.grid_ticks = 480U, .strength = 1.0F, .swing = 0.0F});
    require(straight.accepted() && straight.moved_notes == 3U && straight.before_revision == before &&
                straight.after_revision == before + 1U,
            "full-strength quantize must commit one deterministic clip revision");
    require(clip.notes()[0].start_tick == 0U && clip.notes()[1].start_tick == 480U &&
                clip.notes()[2].start_tick == 960U,
            "straight quantize must snap notes to the nearest grid without changing durations");
    const auto no_change = clip.quantize({.grid_ticks = 480U, .strength = 1.0F, .swing = 0.0F});
    require(no_change.accepted() && no_change.moved_notes == 0U && no_change.after_revision == straight.after_revision,
            "repeating a settled quantize must be an accepted no-op without revision churn");

    MidiClip groove({.pulses_per_quarter = 480U, .max_ticks = 2'000U, .max_notes = 4U});
    require(groove.upsert({1U, 0U, 60U, 100U, 500U, 100U, 0.5F}) == MusicStatus::accepted &&
                groove.upsert({2U, 0U, 64U, 100U, 1'420U, 100U, 0.5F}) == MusicStatus::accepted,
            "groove fixture notes must be admitted");
    const auto swung = groove.quantize({.grid_ticks = 480U, .strength = 1.0F, .swing = 0.25F});
    require(swung.accepted() && groove.notes()[0].start_tick == 600U && groove.notes()[1].start_tick == 1'560U,
            "swing quantize must delay odd grid positions by the bounded groove fraction");

    const auto invalid = groove.quantize({.grid_ticks = 0U, .strength = 1.0F, .swing = 0.0F});
    require(!invalid.accepted() && invalid.status == MidiQuantizeStatus::invalid_config &&
                groove.notes()[0].start_tick == 600U && groove.notes()[1].start_tick == 1'560U,
            "invalid quantize configuration must preserve the last-good clip");
    const auto invalid_swing = groove.quantize({.grid_ticks = 480U, .strength = 1.0F, .swing = 0.75F});
    require(!invalid_swing.accepted() && invalid_swing.status == MidiQuantizeStatus::invalid_config,
            "swing values above the bounded half-grid must fail closed");
}

} // namespace

int main() {
    try {
        test_midi_edit_seek_and_smf();
        test_midi_controller_chase_is_bounded_and_deterministic();
        test_smf_import_preserves_bounded_note_fidelity_and_reports_loss();
        test_midi_quantize_is_transactional_and_groove_aware();
        std::cout << "MIDI data and SMF tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
