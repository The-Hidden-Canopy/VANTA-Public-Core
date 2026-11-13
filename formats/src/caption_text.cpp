#include "vanta/formats/caption_text.hpp"

#include <charconv>
#include <cstdio>
#include <limits>
#include <utility>

namespace vanta::formats {
namespace {
bool number(std::string_view value, std::uint64_t& out) {
    if (value.empty()) return false;
    for (char c : value) if (c < '0' || c > '9') return false;
    auto result = std::from_chars(value.data(), value.data() + value.size(), out);
    return result.ec == std::errc{} && result.ptr == value.data() + value.size();
}

bool timestamp_value(std::string_view value, bool vtt, std::uint64_t& out) {
    auto first = value.find(':');
    if (first == value.npos) return false;
    auto second = value.find(':', first + 1);
    std::uint64_t hours = 0, minutes = 0, seconds = 0, millis = 0;
    std::string_view tail;
    if (second == value.npos) {
        if (!vtt || first != 2 || !number(value.substr(0, first), minutes)) return false;
        tail = value.substr(first + 1);
    } else {
        if (first < 2 || second != first + 3 ||
            !number(value.substr(0, first), hours) ||
            !number(value.substr(first + 1, 2), minutes)) return false;
        tail = value.substr(second + 1);
    }
    if (tail.size() != 6 || tail[2] != (vtt ? '.' : ',') ||
        !number(tail.substr(0, 2), seconds) || !number(tail.substr(3), millis) ||
        minutes > 59 || seconds > 59) return false;
    const auto remainder = minutes * 60000 + seconds * 1000 + millis;
    if (hours > (std::numeric_limits<std::uint64_t>::max() - remainder) / 3600000) return false;
    out = hours * 3600000 + remainder;
    return true;
}

std::string timestamp(std::uint64_t milliseconds, char separator) {
    const std::uint64_t hours = milliseconds / 3600000;
    const std::uint64_t minutes = (milliseconds / 60000) % 60;
    const std::uint64_t seconds = (milliseconds / 1000) % 60;
    const std::uint64_t remainder = milliseconds % 1000;
    char buffer[64]{};
    const int size = std::snprintf(buffer, sizeof(buffer), "%02llu:%02llu:%02llu%c%03llu",
        static_cast<unsigned long long>(hours), static_cast<unsigned long long>(minutes),
        static_cast<unsigned long long>(seconds), separator, static_cast<unsigned long long>(remainder));
    return size > 0 && static_cast<std::size_t>(size) < sizeof(buffer)
        ? std::string(buffer, static_cast<std::size_t>(size)) : std::string{};
}

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}

bool valid_text(std::string_view text, std::size_t bound) {
    if (text.empty() || text.size() > bound) return false;
    std::size_t offset = 0;
    while (offset <= text.size()) {
        auto end = text.find('\n', offset);
        if (end == text.npos) end = text.size();
        if (trim(text.substr(offset, end - offset)).empty()) return false;
        if (end == text.size()) break;
        offset = end + 1;
    }
    for (unsigned char c : text)
        if ((c < 32 && c != '\n' && c != '\t') || c == 127) return false;
    return true;
}

bool decode_vtt(std::string_view text, std::string& output) {
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '<') return false;
        if (text[i] != '&') { output += text[i]; continue; }
        const std::pair<std::string_view, char> entities[] = {
            {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}};
        bool found = false;
        for (auto [entity, character] : entities) {
            if (text.substr(i, entity.size()) == entity) {
                output += character;
                i += entity.size() - 1;
                found = true;
                break;
            }
        }
        if (!found) return false;
    }
    return true;
}
} // namespace

std::optional<std::vector<TextCaption>> parse_caption_text(
    std::string_view input, CaptionTextFormat format, std::string* error, CaptionTextLimits limits) {
    auto fail = [&](const char* message) -> std::optional<std::vector<TextCaption>> {
        if (error) *error = message;
        return std::nullopt;
    };
    if (format != CaptionTextFormat::subrip && format != CaptionTextFormat::webvtt)
        return fail("unknown caption format");
    if (input.size() > limits.document_bytes) return fail("document byte limit exceeded");
    const bool vtt = format == CaptionTextFormat::webvtt;
    if (input.starts_with("\xEF\xBB\xBF")) input.remove_prefix(3);
    std::vector<std::string_view> lines;
    while (!input.empty()) {
        const auto n = input.find_first_of("\r\n");
        lines.push_back(input.substr(0, n));
        if (n == input.npos) break;
        const auto skip = input[n] == '\r' && n + 1 < input.size() && input[n + 1] == '\n' ? 2 : 1;
        input.remove_prefix(n + skip);
    }
    std::size_t i = 0;
    if (vtt) {
        if (lines.empty() || !(lines[0] == "WEBVTT" || lines[0].starts_with("WEBVTT ") ||
            lines[0].starts_with("WEBVTT\t")) || lines[0].find("-->") != lines[0].npos)
            return fail("missing or invalid WEBVTT signature");
        i = 1;
        if (i < lines.size() && !lines[i].empty()) return fail("expected blank header separator");
    }
    std::vector<TextCaption> cues;
    while (i < lines.size()) {
        if (lines[i].empty()) { ++i; continue; }
        if (vtt && (lines[i] == "NOTE" || lines[i].starts_with("NOTE ") || lines[i].starts_with("NOTE\t"))) {
            while (i < lines.size() && !lines[i].empty()) ++i;
            continue;
        }
        if (vtt && (lines[i] == "STYLE" || lines[i] == "REGION"))
            return fail("WebVTT style and region blocks are unsupported");
        if (!vtt) {
            std::uint64_t index = 0;
            if (!number(lines[i++], index) || index == 0) return fail("invalid SubRip cue index");
        } else if (lines[i].find("-->") == lines[i].npos) {
            ++i; // Optional identifier, not part of the plain-text model.
        }
        if (i >= lines.size()) return fail("missing cue timing");
        auto timing = lines[i++];
        auto arrow = timing.find("-->");
        TextCaption cue;
        if (arrow == timing.npos || arrow == 0 || arrow + 3 >= timing.size() ||
            (timing[arrow - 1] != ' ' && timing[arrow - 1] != '\t') ||
            (timing[arrow + 3] != ' ' && timing[arrow + 3] != '\t') ||
            !timestamp_value(trim(timing.substr(0, arrow)), vtt, cue.start_ms) ||
            !timestamp_value(trim(timing.substr(arrow + 3)), vtt, cue.end_ms) || cue.end_ms <= cue.start_ms)
            return fail("invalid timing or unsupported cue settings");
        while (i < lines.size() && !lines[i].empty()) {
            if (!cue.text.empty()) cue.text += '\n';
            if (vtt) {
                if (!decode_vtt(lines[i], cue.text)) return fail("unsupported WebVTT markup or entity");
            } else cue.text += lines[i];
            if (cue.text.size() > limits.text_bytes) return fail("cue text byte limit exceeded");
            ++i;
        }
        if (!valid_text(cue.text, limits.text_bytes)) return fail("invalid cue text");
        if (vtt && !cues.empty() && cue.start_ms < cues.back().start_ms)
            return fail("WebVTT start times must be nondecreasing");
        if (cues.size() >= limits.cues) return fail("cue count limit exceeded");
        cues.push_back(std::move(cue));
    }
    if (error) error->clear();
    return cues;
}

std::optional<std::string> serialize_caption_text(const std::vector<TextCaption>& cues,
    CaptionTextFormat format, std::string* error, CaptionTextLimits limits) {
    auto fail = [&](const char* message) -> std::optional<std::string> {
        if (error) *error = message;
        return std::nullopt;
    };
    if (format != CaptionTextFormat::subrip && format != CaptionTextFormat::webvtt)
        return fail("unknown caption format");
    if (cues.size() > limits.cues) return fail("cue count limit exceeded");
    const bool vtt = format == CaptionTextFormat::webvtt;
    std::string output = vtt ? "WEBVTT\n\n" : "";
    const std::string_view newline = vtt ? "\n" : "\r\n";
    if (output.size() > limits.document_bytes) return fail("document byte limit exceeded");
    for (std::size_t i = 0; i < cues.size(); ++i) {
        const auto& cue = cues[i];
        if (cue.end_ms <= cue.start_ms || !valid_text(cue.text, limits.text_bytes) ||
            (vtt && i && cue.start_ms < cues[i - 1].start_ms)) return fail("invalid cue");
        if (!vtt) { output += std::to_string(i + 1); output += newline; }
        output += timestamp(cue.start_ms, vtt ? '.' : ',') + " --> " + timestamp(cue.end_ms, vtt ? '.' : ',');
        output += newline;
        for (char c : cue.text) {
            if (vtt && c == '&') output += "&amp;";
            else if (vtt && c == '<') output += "&lt;";
            else if (vtt && c == '>') output += "&gt;";
            else if (c == '\n') output += newline;
            else output += c;
            if (output.size() > limits.document_bytes) return fail("document byte limit exceeded");
        }
        output += newline;
        output += newline;
        if (output.size() > limits.document_bytes) return fail("document byte limit exceeded");
    }
    if (error) error->clear();
    return output;
}
} // namespace vanta::formats
