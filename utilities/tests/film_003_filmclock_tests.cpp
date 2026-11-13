// FILM-003 tests (added at coding-lead request): drop-frame timecode labels and
// the explicit engine-tick bridge over FilmClock rational time.
#include "vanta/film/filmclock_rational_time.hpp"

#include <cstdlib>
#include <iostream>
#include <string>

namespace {

using namespace vanta::film;

void require(const bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

std::string tc(const FrameIndex frame, const FilmRate rate, const bool drop) {
    const auto t = timecode_from_frame(frame, rate, drop);
    return t.has_value() ? format_timecode(*t) : std::string{"<none>"};
}

void test_drop_frame_30() {
    const FilmRate r = *FilmRate::make(30'000U, 1'001U);
    require(tc(0, r, true) == "00:00:00;00", "frame 0 label");
    require(tc(1'799, r, true) == "00:00:59;29", "last frame of minute 0");
    require(tc(1'800, r, true) == "00:01:00;02", "minute 1 skips labels 00 and 01");
    require(tc(17'981, r, true) == "00:09:59;29", "last frame before tenth minute");
    require(tc(17'982, r, true) == "00:10:00;00", "tenth minute keeps its labels");
    require(tc(107'892, r, true) == "01:00:00;00", "one real hour at 29.97 is 107892 frames");
    // Non-drop labels drift from wall-clock but the frame count is unchanged.
    require(tc(107'892, r, false) == "00:59:56:12", "non-drop label differs, same frame count");
    require(frame_from_timecode(*parse_timecode("01:00:00;00"), r) == 107'892U, "hour boundary parse");
    // Round trip every frame around several hour boundaries.
    for (const FrameIndex base : {FrameIndex{0}, FrameIndex{107'892}, FrameIndex{107'892} * 10U,
                                  FrameIndex{107'892} * 23U}) {
        for (FrameIndex f = base > 40 ? base - 40 : 0; f < base + 40; ++f) {
            for (const bool drop : {true, false}) {
                const auto t = timecode_from_frame(f, r, drop);
                require(t.has_value() && frame_from_timecode(*t, r) == f, "round trip");
                require(parse_timecode(format_timecode(*t)) == t, "text round trip");
            }
        }
    }
    // Contiguity: drop-frame labels are strictly increasing and never skip a frame.
    FrameIndex prev = 0;
    for (FrameIndex f = 1; f < 40'000; ++f) {
        const auto t = *timecode_from_frame(f, r, true);
        const auto p = *timecode_from_frame(prev, r, true);
        require(format_timecode(t) > format_timecode(p), "labels monotonic");
        prev = f;
    }
}

void test_drop_frame_60_and_rejections() {
    const FilmRate r60 = *FilmRate::make(60'000U, 1'001U);
    require(tc(3'596, r60, true) == "00:00:59;56", "60df last frame of minute 0");
    require(tc(3'600, r60, true) == "00:01:00;04", "60df skips four labels");
    require(tc(35'964, r60, true) == "00:10:00;00", "60df tenth minute");
    require(drop_frame_labels_per_minute(r60) == 4U, "drop count 60");

    const FilmRate r30 = *FilmRate::make(30'000U, 1'001U);
    require(!frame_from_timecode(*parse_timecode("00:01:00;00"), r30).has_value() &&
                !frame_from_timecode(*parse_timecode("00:01:00;01"), r30).has_value() &&
                frame_from_timecode(*parse_timecode("00:01:00;02"), r30) == 1'800U &&
                frame_from_timecode(*parse_timecode("00:10:00;00"), r30) == 17'982U,
            "skipped drop labels rejected, tenth minute accepted");
    require(!frame_from_timecode({0, 0, 0, 30, false}, r30).has_value(), "frame field out of range");
    require(!frame_from_timecode({0, 60, 0, 0, false}, r30).has_value(), "minute out of range");
    require(!frame_from_timecode({100, 0, 0, 0, false}, r30).has_value(), "hours out of range");
    require(!timecode_from_frame(1, *FilmRate::make(24'000U, 1'001U), true).has_value(),
            "no drop-frame for 23.976");
    require(!timecode_from_frame(1, *FilmRate::make(30U, 1U), true).has_value(), "no drop-frame for 30");
    require(!timecode_from_frame(1, FilmRate{0U, 1U}, false).has_value(), "invalid rate");
    require(!parse_timecode("1:00:00:00").has_value() && !parse_timecode("01-00-00:00").has_value() &&
                !parse_timecode("0a:00:00:00").has_value(),
            "malformed timecode");
    require(!timecode_from_frame(107'892ULL * 120U, r30, true).has_value(), "hour overflow rejected");
    // 29.97 is never coerced to 30.
    require(tc(30, *FilmRate::make(30U, 1U), false) == "00:00:01:00" &&
                tc(30, r30, false) == "00:00:01:00" &&
                frame_time(30, *FilmRate::make(30U, 1U)) != frame_time(30, r30),
            "30 and 29.97 stay distinct rates with equal labels but different times");
    require(timecode_nominal_fps(*FilmRate::make(24'000U, 1'001U)) == 24U, "nominal 23.976");
}

void test_sample_mapping() {
    const FilmRate r24 = *FilmRate::make(24'000U, 1'001U);
    require(sample_at_frame_boundary(0, r24, 48'000U) == 0U, "frame 0 sample 0");
    // 100 hours of frames at 23.976 map exactly, no accumulated drift.
    require(sample_at_frame_boundary(24'000ULL * 360ULL, r24, 48'000U) == 48'000ULL * 1'001ULL * 360ULL,
            "long-form 23.976 stays exact");
    const FilmRate r30 = *FilmRate::make(30'000U, 1'001U);
    require(sample_at_frame_boundary(30'000ULL * 360ULL, r30, 48'000U) == 48'000ULL * 1'001ULL * 360ULL,
            "long-form 29.97 stays exact");
}

void test_tick_bridge() {
    const FilmRate ticks = *FilmRate::make(60U, 1U);
    const auto anchor = *FilmTime::make(2, 1U);
    const auto bridge = *FilmEngineTickBridge::make(ticks, 120U, anchor);
    require(film_time_at_tick(bridge, 120U) == anchor, "anchor tick maps to anchor time");
    require(film_time_at_tick(bridge, 180U) == FilmTime::make(3, 1U), "60 ticks later is one second");
    require(!film_time_at_tick(bridge, 119U).has_value(), "before the anchor is not bridged");

    const auto exact = tick_at_or_before(bridge, *FilmTime::make(3, 1U));
    require(exact.has_value() && exact->tick == 180U && exact->exact, "exact tick boundary");

    // A 23.976 film frame does not land on a 60 Hz tick: equivalence is not assumed.
    const FilmRate film = *FilmRate::make(24'000U, 1'001U);
    const auto frame1 = *frame_time(1, film);
    const auto at = tick_at_or_before(*FilmEngineTickBridge::make(ticks, 0U, *FilmTime::make(0, 1U)), frame1);
    require(at.has_value() && at->tick == 2U && !at->exact, "film frame between ticks is inexact");
    require(!tick_at_or_before(bridge, *FilmTime::make(1, 1U)).has_value(), "time before anchor rejected");

    require(!FilmEngineTickBridge::make(FilmRate{0U, 1U}, 0U, anchor).has_value(), "bad tick rate");
    require(!FilmEngineTickBridge::make(ticks, 0U, FilmTime{-1, 1U}).has_value(), "negative anchor");
    require(!film_time_at_tick(bridge, UINT64_MAX).has_value(), "overflow rejected");

    // Fractional anchor (a 24000/1001 frame time) round-trips through the bridge.
    const auto fractional = *FilmEngineTickBridge::make(ticks, 10U, frame1);
    const auto t = film_time_at_tick(fractional, 70U);
    require(t.has_value() && tick_at_or_before(fractional, *t) == FilmTickAlignment{70U, true},
            "fractional anchor round trip");

    require(subtract_nonnegative_times(*FilmTime::make(1, 2U), *FilmTime::make(1, 3U)) == FilmTime::make(1, 6U),
            "rational subtraction");
    require(!subtract_nonnegative_times(*FilmTime::make(1, 3U), *FilmTime::make(1, 2U)).has_value(),
            "negative difference rejected");
}

} // namespace

int main() {
    test_drop_frame_30();
    test_drop_frame_60_and_rejections();
    test_sample_mapping();
    test_tick_bridge();
    std::cout << "film_003_filmclock_tests passed\n";
    return 0;
}
