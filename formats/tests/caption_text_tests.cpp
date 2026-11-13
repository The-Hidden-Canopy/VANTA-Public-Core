#include "vanta/formats/caption_text.hpp"
#include <cstdlib>
#include <iostream>
#include <limits>

using namespace vanta::formats;
using F = CaptionTextFormat;
int checks = 0;
void require(bool result) {
    ++checks;
    if (!result) { std::cerr << "Failed check " << checks << '\n'; std::exit(1); }
}
int main() {
    const std::vector<TextCaption> cues{{1001, 2502, "One & <two>\nNext"}, {360000003, 360001004, "Last"}};
    std::string error = "stale";
    for (auto format : {F::subrip, F::webvtt}) {
        auto text = serialize_caption_text(cues, format, &error);
        require(text.has_value() && error.empty());
        auto parsed = parse_caption_text(*text, format, &error);
        require(parsed && *parsed == cues && error.empty());
        require(parse_caption_text("\xEF\xBB\xBF" + *text, format) == parsed);
        auto boundary = std::vector<TextCaption>{{0, std::numeric_limits<std::uint64_t>::max(), "max"}};
        auto huge = serialize_caption_text(boundary, format);
        require(huge && parse_caption_text(*huge, format) == boundary);
        require(!serialize_caption_text({{10, 10, "x"}}, format));
        require(!serialize_caption_text({{10, 9, "x"}}, format));
        for (auto bad : {"", "\n", "a\n\nb", "a\n", "a\r\nb", "a\n \nb"})
            require(!serialize_caption_text({{0, 1, bad}}, format));
        require(!serialize_caption_text(cues, format, nullptr, {10000, 1, 4096}));
        require(!serialize_caption_text(cues, format, nullptr, {10, 10, 4096}));
        require(!parse_caption_text(*text, format, nullptr, {10, 10, 4096}));
        require(!parse_caption_text(*text, format, nullptr, {10000, 1, 4096}));
        require(!parse_caption_text(*text, format, nullptr, {10000, 10, 2}));
    }
    require(*serialize_caption_text({{1001, 2002, "hello"}}, F::subrip) ==
        "1\r\n00:00:01,001 --> 00:00:02,002\r\nhello\r\n\r\n");
    require(*serialize_caption_text({{0, 1, "<&>"}}, F::webvtt) ==
        "WEBVTT\n\n00:00:00.000 --> 00:00:00.001\n&lt;&amp;&gt;\n\n");
    auto short_vtt = parse_caption_text("WEBVTT\n\nNOTE note\nignored\n\ncue id\n00:01.000 --> 00:02.000\nA\nB", F::webvtt);
    require(short_vtt && *short_vtt == std::vector<TextCaption>{{1000, 2000, "A\nB"}});
    require(parse_caption_text("1\r00:00:00,000 --> 00:00:01,000\rx", F::subrip).has_value());
    for (auto timing : {"00:60:00.000 --> 00:00:01.000", "00:00:60.000 --> 00:00:61.000",
        "00:00:00.00 --> 00:00:01.000", "00:00:01.000 --> 00:00:00.000",
        "00:00:00.000-->00:00:01.000", "00:00:00,000 --> 00:00:01,000",
        "999999999999999999:00:00.000 --> 999999999999999999:00:01.000",
        "00:00:00.000 --> 00:00:01.000 align:start"})
        require(!parse_caption_text(std::string("WEBVTT\n\n") + timing + "\nx", F::webvtt));
    for (auto body : {"STYLE\nx", "REGION\nx", "00:00.000 --> 00:01.000\n<b>x</b>",
        "00:00.000 --> 00:01.000\nx &unknown;", "id", "00:00.000 --> 00:01.000\n"})
        require(!parse_caption_text(std::string("WEBVTT\n\n") + body, F::webvtt));
    require(!parse_caption_text("WEBVTTx\n\n", F::webvtt));
    require(!parse_caption_text("WEBVTT\n00:00.000 --> 00:01.000\nx", F::webvtt));
    require(!parse_caption_text("0\n00:00:00,000 --> 00:00:01,000\nx", F::subrip));
    require(parse_caption_text("", F::subrip)->empty());
    require(parse_caption_text("WEBVTT\n\n", F::webvtt)->empty());
    require(!serialize_caption_text({}, F::webvtt, nullptr, {0, 0, 0}));
    require(!parse_caption_text("", static_cast<F>(42)));
    require(!serialize_caption_text({}, static_cast<F>(42)));
    require(!serialize_caption_text({{2, 3, "a"}, {1, 2, "b"}}, F::webvtt));
    // Overlapping cues are valid; start times need only be nondecreasing.
    require(serialize_caption_text({{1, 10, "a"}, {2, 3, "b"}}, F::webvtt).has_value());
    for (std::uint64_t i = 0; i < 1000; ++i) {
        auto sample = std::vector<TextCaption>{{i * 1731, i * 1731 + 1, "Round trip"}};
        for (auto format : {F::subrip, F::webvtt})
            require(parse_caption_text(*serialize_caption_text(sample, format), format) == sample);
    }
    std::cout << checks << " checks passed\n";
}
