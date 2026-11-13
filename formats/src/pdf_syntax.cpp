#include "vanta/formats/pdf_syntax.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <system_error>
#include <set>

namespace vanta::formats {
namespace {
using Obj = PdfObject;
struct SyntaxError { std::size_t offset; std::string message; };

bool is_ws(std::uint8_t c) { return c == 0 || c == 9 || c == 10 || c == 12 || c == 13 || c == 32; }
bool is_delim(std::uint8_t c) { return c == '(' || c == ')' || c == '<' || c == '>' || c == '[' || c == ']' || c == '{' || c == '}' || c == '/' || c == '%'; }

struct Lexer {
    PdfSyntaxLimits limits;
    std::size_t nodes{0}, string_bytes{0};
    [[noreturn]] void fail(std::string why) const { throw SyntaxError{pos, std::move(why)}; }
    void add(std::string& s, char c) {
        if (string_bytes >= limits.max_string_bytes) fail("string byte limit exceeded");
        ++string_bytes; s.push_back(c);
    }
    std::span<const std::uint8_t> d;
    std::size_t pos{0};

    void skip() {
        while (pos < d.size()) {
            if (is_ws(d[pos])) { ++pos; continue; }
            if (d[pos] == '%') { while (pos < d.size() && d[pos] != '\n' && d[pos] != '\r') ++pos; continue; }
            break;
        }
    }
    [[nodiscard]] std::string word() { // a regular token (number or keyword)
        const std::size_t s = pos;
        while (pos < d.size() && !is_ws(d[pos]) && !is_delim(d[pos])) ++pos;
        if (pos == s) return {};
        return std::string(reinterpret_cast<const char*>(d.data() + s), pos - s);
    }
    [[nodiscard]] bool peek_keyword(std::string_view k) {
        skip();
        if (k.size() > d.size() - pos || std::memcmp(d.data() + pos, k.data(), k.size()) != 0) return false;
        const std::size_t e = pos + k.size();
        return e >= d.size() || is_ws(d[e]) || is_delim(d[e]);
    }
    static int hexv(std::uint8_t c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    // One object; numbers followed by "g R" become references. Keywords (operators) come back as kind keyword.
    Obj parse(int depth = 0) {
        if (depth > static_cast<int>(limits.max_depth)) fail("objects are nested too deeply");
        if (nodes++ >= limits.max_nodes) fail("object count limit exceeded");
        skip();
        Obj o;
        if (pos >= d.size()) fail("expected object");
        const std::uint8_t c = d[pos];
        if (c == '/') {
            ++pos;
            std::string n;
            while (pos < d.size() && !is_ws(d[pos]) && !is_delim(d[pos])) {
                if (d[pos] == '#') {
                    if (d.size() - pos < 3 || hexv(d[pos+1]) < 0 || hexv(d[pos+2]) < 0) fail("invalid name escape");
                    const int decoded = hexv(d[pos + 1]) * 16 + hexv(d[pos + 2]);
                    if (decoded == 0) fail("null byte in name");
                    add(n, static_cast<char>(decoded));
                    pos += 3;
                } else add(n, static_cast<char>(d[pos++]));
            }
            o.kind = Obj::name;
            o.str = std::move(n);
            return o;
        }
        if (c == '(') {
            ++pos;
            int nest = 1;
            std::string s;
            while (pos < d.size()) {
                const std::uint8_t ch = d[pos++];
                if (ch == '\\') {
                    if (pos >= d.size()) fail("unterminated string escape");
                    const std::uint8_t e = d[pos++];
                    switch (e) {
                    case 'n': add(s, '\n'); break;
                    case 'r': add(s, '\r'); break;
                    case 't': add(s, '\t'); break;
                    case 'b': add(s, '\b'); break;
                    case 'f': add(s, '\f'); break;
                    case '\r': if (pos < d.size() && d[pos] == '\n') ++pos; break;
                    case '\n': break;
                    default:
                        if (e >= '0' && e <= '7') {
                            int v = e - '0';
                            for (int k = 0; k < 2 && pos < d.size() && d[pos] >= '0' && d[pos] <= '7'; ++k) v = v * 8 + (d[pos++] - '0');
                            add(s, static_cast<char>(v & 255));
                        } else add(s, static_cast<char>(e));
                    }
                    continue;
                }
                if (ch == '(') {
                    if (nest >= static_cast<int>(limits.max_depth)) fail("literal string nesting limit exceeded");
                    ++nest;
                }
                if (ch == ')' && --nest == 0) break;
                if (ch == '\r') {
                    if (pos < d.size() && d[pos] == '\n') ++pos;
                    add(s, '\n');
                } else add(s, static_cast<char>(ch));
            }
            if (nest != 0) fail("unterminated literal string");
            o.kind = Obj::string;
            o.str = std::move(s);
            return o;
        }
        if (c == '<' && pos + 1 < d.size() && d[pos + 1] == '<') {
            pos += 2;
            o.kind = Obj::dict;
            std::set<std::string> keys;
            for (;;) {
                skip();
                if (pos + 1 < d.size() && d[pos] == '>' && d[pos + 1] == '>') { pos += 2; break; }
                if (pos >= d.size()) fail("unterminated dictionary");
                Obj key = parse(depth + 1);
                if (key.kind != Obj::name) fail("dictionary key must be a name");
                if (!keys.insert(key.str).second) fail("duplicate dictionary key");
                Obj value = parse(depth + 1);
                o.map.emplace_back(std::move(key.str), std::move(value));
            }
            return o;
        }
        if (c == '<') {
            ++pos;
            std::string s;
            int hi = -1;
            while (pos < d.size() && d[pos] != '>') {
                const auto ch = d[pos++];
                if (is_ws(ch)) continue;
                const int v = hexv(ch);
                if (v < 0) fail("invalid hexadecimal string");
                if (hi < 0) hi = v;
                else { add(s, static_cast<char>(hi * 16 + v)); hi = -1; }
            }
            if (pos >= d.size()) fail("unterminated hexadecimal string");
            if (hi >= 0) add(s, static_cast<char>(hi * 16));
            ++pos;
            o.kind = Obj::string;
            o.str = std::move(s);
            return o;
        }
        if (c == '[') {
            ++pos;
            o.kind = Obj::array;
            for (;;) {
                skip();
                if (pos >= d.size()) fail("unterminated array");
                if (d[pos] == ']') { ++pos; break; }
                o.arr.push_back(parse(depth + 1));
            }
            return o;
        }
        if (c == ']' || c == '>' || c == ')' || c == '{' || c == '}') fail("unexpected delimiter");
        const std::string w = word();
        if (w.empty()) fail("expected token");
        const bool numeric = (w[0] >= '0' && w[0] <= '9') || w[0] == '-' || w[0] == '+' || w[0] == '.';
        if (numeric) {
            std::size_t i = (w[0] == '-' || w[0] == '+') ? 1 : 0;
            bool digit = false, dot = false;
            for (; i < w.size(); ++i) {
                if (w[i] >= '0' && w[i] <= '9') digit = true;
                else if (w[i] == '.' && !dot) dot = true;
                else fail("invalid number");
            }
            if (!digit) fail("invalid number");
            std::string_view view(w);
            if (view.front() == '+') view.remove_prefix(1);
            double v = 0;
            auto result = std::from_chars(view.data(), view.data()+view.size(), v, std::chars_format::fixed);
            if (result.ec != std::errc{} || result.ptr != view.data()+view.size() || !std::isfinite(v)) fail("number out of range");
            o.kind = Obj::number;
            o.num = v;
            const bool integer = !dot && w[0] >= '0' && w[0] <= '9';
            if (integer) {
                const std::size_t save = pos;
                skip();
                const std::string w2 = word();
                if (!w2.empty() && std::all_of(w2.begin(), w2.end(), [](char ch) { return ch >= '0' && ch <= '9'; })) {
                    if (peek_keyword("R")) {
                        ++pos;
                        std::uint32_t n = 0, g = 0;
                        auto nr = std::from_chars(w.data(), w.data()+w.size(), n);
                        auto gr = std::from_chars(w2.data(), w2.data()+w2.size(), g);
                        if (nr.ec != std::errc{} || gr.ec != std::errc{} || n == 0 || g > 65535) fail("reference out of range");
                        o.kind = Obj::ref; o.ref_num = n; o.ref_gen = g;
                        return o;
                    }
                }
                pos = save;
            }
            return o;
        }
        if (w == "true" || w == "false") { o.kind = Obj::boolean; o.b = w == "true"; return o; }
        if (w == "null") return o;
        if (w.size() > limits.max_string_bytes - string_bytes) fail("string byte limit exceeded");
        string_bytes += w.size();
        o.kind = Obj::keyword;
        o.str = w;
        return o;
    }
};


} // namespace

PdfSyntaxResult parse_pdf_object(std::span<const std::uint8_t> bytes, std::size_t offset, PdfSyntaxLimits limits) {
    if (offset > bytes.size()) return {std::nullopt, bytes.size(), "offset beyond input"};
    if (bytes.size() > limits.max_input_bytes) return {std::nullopt, offset, "input byte limit exceeded"};
    if (limits.max_depth > 128) return {std::nullopt, offset, "depth limit exceeds absolute ceiling"};
    Lexer lexer{limits, 0, 0, bytes, offset};
    try {
        auto object = lexer.parse();
        return {std::move(object), lexer.pos, {}};
    } catch (const SyntaxError& e) {
        return {std::nullopt, e.offset, e.message};
    }
}
} // namespace vanta::formats
