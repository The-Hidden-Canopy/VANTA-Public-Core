#include "vanta/formats/wavefront_records.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <system_error>
#include <utility>

namespace vanta::formats::wavefront {
static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559,
              "Wavefront scalar storage requires IEEE binary64");
namespace {
bool space(char c) { return c == ' ' || c == '\t' || c == '\r'; }
bool atom(std::string_view s) {
    if (s.empty()) return false;
    for (unsigned char c : s)
        if (c < 33 || c > 126 || c == '#' || c == '\\') return false;
    return true;
}
template<class T> bool number(std::string_view s, T& value) {
    if (s.empty()) return false;
    if (s.front() == '+') {
        s.remove_prefix(1);
        if (s.empty() || s.front() == '-' || s.front() == '+') return false;
    }
    const auto r = std::from_chars(s.data(), s.data() + s.size(), value);
    return r.ec == std::errc{} && r.ptr == s.data() + s.size();
}
bool index(std::string_view s, std::size_t count, std::int64_t& n) {
    if (!number(s, n) || n == 0) return false;
    // Avoid negating INT64_MIN and avoid converting size_t to signed.
    const auto magnitude = n > 0 ? static_cast<std::uint64_t>(n)
        : static_cast<std::uint64_t>(-(n + 1)) + 1;
    return magnitude <= count;
}
bool corner(std::string_view s, const std::array<std::size_t, 3>& counts, Corner& c) {
    const auto a = s.find('/');
    if (!index(s.substr(0, a), counts[0], c.position)) return false;
    if (a == s.npos) return true;
    const auto b = s.find('/', a + 1);
    const auto uv = s.substr(a + 1, b == s.npos ? s.npos : b - a - 1);
    std::int64_t n = 0;
    if (!uv.empty()) {
        if (!index(uv, counts[1], n)) return false;
        c.texcoord = n;
    } else if (b == s.npos) return false;
    if (b != s.npos) {
        if (!index(s.substr(b + 1), counts[2], n)) return false;
        c.normal = n;
    }
    return true;
}
bool one_of(std::string_view s, std::initializer_list<std::string_view> options) {
    for (auto option : options) if (s == option) return true;
    return false;
}
} // namespace

ParseResult parse(std::string_view text, Format format, Limits limits) {
    const auto fail = [](std::size_t line, std::string message) -> ParseResult {
        return {std::nullopt, {line, std::move(message)}};
    };
    if (format != Format::obj && format != Format::mtl) return fail(0, "invalid format");
    if (text.size() > limits.bytes) return fail(0, "byte limit exceeded");
    Document doc{format, {}};
    std::array<std::size_t, 3> counts{};
    bool has_material = false;
    std::size_t line_number = 0;
    while (!text.empty()) {
        ++line_number;
        const auto end = text.find('\n');
        auto line = text.substr(0, end);
        text.remove_prefix(end == text.npos ? text.size() : end + 1);
        if (line.size() > limits.line_bytes) return fail(line_number, "line byte limit exceeded");
        for (unsigned char c : line)
            if ((c < 32 && c != '\t' && c != '\r') || c > 126)
                return fail(line_number, "only printable ASCII and whitespace are supported");
        line = line.substr(0, line.find('#'));
        std::vector<std::string_view> tokens;
        while (!line.empty()) {
            while (!line.empty() && space(line.front())) line.remove_prefix(1);
            if (line.empty()) break;
            auto n = line.find_first_of(" \t\r");
            auto token = line.substr(0, n);
            if (token.size() > limits.token_bytes) return fail(line_number, "token byte limit exceeded");
            if (tokens.size() >= limits.tokens_per_record) return fail(line_number, "token limit exceeded");
            if (!atom(token)) return fail(line_number, "continuations and escapes are unsupported");
            tokens.push_back(token);
            line.remove_prefix(n == line.npos ? line.size() : n);
        }
        if (tokens.empty()) continue;
        if (doc.records.size() >= limits.records) return fail(line_number, "record limit exceeded");
        const auto tag = tokens[0];
        const auto size = tokens.size() - 1;
        std::size_t minimum = 0, maximum = 0;
        bool numeric = false, names = false;
        if (format == Format::obj) {
            if (tag == "v") { numeric = true; minimum = 3; maximum = 4; }
            else if (tag == "vt") { numeric = true; minimum = 1; maximum = 3; }
            else if (tag == "vn") { numeric = true; minimum = maximum = 3; }
            else if (one_of(tag, {"o", "g", "usemtl", "mtllib", "s"})) {
                names = true;
                minimum = tag == "g" || tag == "o" ? 0 : 1;
                maximum = tag == "g" || tag == "mtllib" ? limits.tokens_per_record : 1;
            } else if (tag == "f") {
                if (size < 3) return fail(line_number, "polygon needs at least three corners");
                Polygon polygon;
                for (std::size_t i = 1; i < tokens.size(); ++i) {
                    Corner c;
                    if (!corner(tokens[i], counts, c)) return fail(line_number, "invalid or out-of-range face index");
                    polygon.corners.push_back(c);
                }
                doc.records.emplace_back(std::move(polygon));
                continue;
            }
        } else {
            if (tag == "newmtl") { names = true; minimum = maximum = 1; }
            else {
                if (!has_material) return fail(line_number, "MTL property requires preceding newmtl");
                if (one_of(tag, {"Ka", "Kd", "Ks", "Ke", "Tf"})) {
                    numeric = true; minimum = maximum = 3;
                } else if (one_of(tag, {"Ns", "Ni", "d", "Tr", "illum"})) {
                    numeric = true; minimum = maximum = 1;
                } else if (one_of(tag, {"map_Ka", "map_Kd", "map_Ks", "map_Ke", "map_Ns", "map_d", "bump", "map_Bump", "disp", "decal"})) {
                    names = true; minimum = maximum = 1;
                }
            }
        }
        if (!numeric && !names) return fail(line_number, "unsupported statement: " + std::string(tag));
        if (size < minimum || size > maximum) return fail(line_number, "wrong field count for " + std::string(tag));
        if (numeric) {
            Numeric r{std::string(tag), {}};
            for (std::size_t i = 1; i < tokens.size(); ++i) {
                double n = 0;
                if (!number(tokens[i], n) || !std::isfinite(n)) return fail(line_number, "invalid finite number");
                r.values.push_back(n);
            }
            if (format == Format::mtl) {
                const double n = r.values[0];
                if ((tag == "illum" && (n < 0 || n > 10 || std::floor(n) != n)) ||
                    (tag == "Ns" && (n < 0 || n > 1000)) ||
                    (tag == "Ni" && (n < 0.001 || n > 10)) ||
                    ((tag == "d" || tag == "Tr") && (n < 0 || n > 1)))
                    return fail(line_number, "MTL scalar outside supported range");
            } else ++counts[tag == "v" ? 0 : tag == "vt" ? 1 : 2];
            doc.records.emplace_back(std::move(r));
        } else {
            if (tag == "s" && tokens[1] != "off") {
                std::uint64_t group = 0;
                if (!number(tokens[1], group)) return fail(line_number, "invalid smoothing group");
            }
            if (format == Format::mtl && tag != "newmtl" && tokens[1].front() == '-')
                return fail(line_number, "texture map options are unsupported");
            Names r{std::string(tag), {}};
            for (std::size_t i = 1; i < tokens.size(); ++i) r.values.emplace_back(tokens[i]);
            doc.records.emplace_back(std::move(r));
            if (tag == "newmtl") has_material = true;
        }
    }
    return {std::move(doc), {}};
}

WriteResult write(const Document& doc, Limits limits) {
    const auto fail = [](std::size_t line, std::string message) -> WriteResult {
        return {std::nullopt, {line, std::move(message)}};
    };
    if (doc.records.size() > limits.records) return fail(0, "record limit exceeded");
    std::string result;
    std::size_t line_number = 0;
    for (const auto& record : doc.records) {
        ++line_number;
        std::string line;
        bool valid = true;
        auto append = [&](std::string_view s) {
            if (s.size() > limits.line_bytes - line.size()) valid = false;
            else line.append(s);
        };
        auto token = [&](std::string_view s) {
            if (!atom(s) || s.size() > limits.token_bytes) valid = false;
            else append(s);
        };
        auto num = [&](auto n) {
            std::array<char, 128> buf{};
            auto r = std::to_chars(buf.data(), buf.data() + buf.size(), n);
            if (r.ec != std::errc{}) valid = false;
            else token({buf.data(), static_cast<std::size_t>(r.ptr - buf.data())});
        };
        if (const auto* r = std::get_if<Numeric>(&record)) {
            if (r->values.size() >= limits.tokens_per_record) return fail(line_number, "token limit exceeded");
            token(r->tag);
            for (double n : r->values) {
                if (!std::isfinite(n)) valid = false;
                append(" "); num(n);
            }
        } else if (const auto* names = std::get_if<Names>(&record)) {
            if (names->values.size() >= limits.tokens_per_record) return fail(line_number, "token limit exceeded");
            token(names->tag);
            for (const auto& s : names->values) { append(" "); token(s); }
        } else {
            const auto& polygon = std::get<Polygon>(record);
            if (polygon.corners.size() >= limits.tokens_per_record) return fail(line_number, "token limit exceeded");
            append("f");
            for (const auto& c : polygon.corners) {
                append(" "); num(c.position);
                if (c.texcoord || c.normal) {
                    append("/"); if (c.texcoord) num(*c.texcoord);
                    if (c.normal) { append("/"); num(*c.normal); }
                }
            }
        }
        if (!valid) return fail(line_number, "invalid field or line limit exceeded");
        if (result.size() >= limits.bytes || line.size() > limits.bytes - result.size() - 1)
            return fail(line_number, "byte limit exceeded");
        result += line;
        result += '\n';
    }
    auto checked = parse(result, doc.format, limits);
    if (!checked) return {std::nullopt, std::move(checked.error)};
    // Detect a caller placing numeric tags in Names or vice versa, and token injection.
    if (*checked.document != doc) return fail(0, "record representation does not match statement type");
    return {std::move(result), {}};
}
} // namespace vanta::formats::wavefront
