#include "vanta/formats/pdf_syntax.hpp"
#include <cstdlib>
#include <charconv>
#include <cmath>
#include <limits>
#include <type_traits>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>
using namespace vanta::formats;
static int checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { std::cerr << "failed at " << __LINE__ << ": " << #x << '\n'; std::exit(1); } } while (false)
static PdfSyntaxResult parse(std::string_view s, PdfSyntaxLimits limits = {}, std::size_t offset = 0) {
    return parse_pdf_object({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()}, offset, limits);
}
static void bad(std::string_view s) {
    const auto r = parse(s);
    CHECK(!r); CHECK(!r.error.empty()); CHECK(r.next_offset <= s.size());
}
int main() {
    static_assert(std::is_same_v<decltype(PdfObject::num), double>);
    // Fixed decimal round trips cover binary64 extremes without exponent syntax.
    for (double v : {std::numeric_limits<double>::max(), std::numeric_limits<double>::lowest(),
            std::numeric_limits<double>::min(), std::numeric_limits<double>::denorm_min()}) {
        char text[2048];
        auto converted = std::to_chars(text, text + sizeof(text), v, std::chars_format::fixed);
        CHECK(converted.ec == std::errc{});
        auto edge = parse(std::string_view(text, converted.ptr - text));
        CHECK(edge && edge.object->num == v && std::isfinite(edge.object->num));
    }
    bad(std::string(400, '9'));
    bad("-" + std::string(400, '9'));
    bad("0." + std::string(400, '0') + "1");
    bad("-0." + std::string(400, '0') + "1");
    bad("+inf"); bad("-inf"); bad("+nan");
    auto zero = parse("-0.0"); CHECK(zero && zero.object->num == 0 && std::signbit(zero.object->num));

    auto r = parse("% header\r\n null trailing");
    CHECK(r); CHECK(r.object->kind == PdfObject::null); CHECK(r.next_offset == 15);
    r = parse("true"); CHECK(r && r.object->b);
    r = parse("false"); CHECK(r && !r.object->b && r.object->kind == PdfObject::boolean);
    for (const auto s : {"0", "-0", "+1", "-42", ".5", "-.5", "+.5", "1.", "12.25"}) {
        r = parse(s); CHECK(r && r.object->kind == PdfObject::number);
    }
    r = parse("-.5"); CHECK(r.object->num == -.5);
    for (const auto s : {"+", "-", ".", "1.2.3", "1e3", "12x", "--1", "+-1", "0x12"}) bad(s);
    r = parse("/A#20B#23#ff"); CHECK(r && r.object->str == std::string("A B#\xff",5));
    r = parse("/"); CHECK(r && r.object->str.empty());
    bad("/a#"); bad("/a#1"); bad("/a#zz"); bad("/a#00");
    r = parse(R"((abc(nested)def\n\r\t\b\f\(\)\\\101\7))");
    CHECK(r && r.object->str == "abc(nested)def\n\r\t\b\f()\\A\7");
    r = parse("(a\r\nb\rc\nd)"); CHECK(r && r.object->str == "a\nb\nc\nd");
    r = parse("(a\\\r\nb\\\nc)"); CHECK(r && r.object->str == "abc");
    r = parse("(\\777)"); CHECK(r && r.object->str == std::string(1, '\xff'));
    bad("("); bad("(a\\"); bad("((a)");
    r = parse("<61 62 6>"); CHECK(r && r.object->str == "ab`");
    r = parse("<>"); CHECK(r && r.object->str.empty());
    bad("<"); bad("<61"); bad("<gg>");
    r = parse("[null true 12 /name (text) <41> [false] << /K 3 >>]");
    CHECK(r && r.object->arr.size() == 8);
    CHECK(r.object->arr[7].get("K")->num == 3);
    CHECK(r.object->arr[7].get("missing") == nullptr);
    r = parse("<< /A 1 /B [2 0 R] >>"); CHECK(r && r.object->map.size() == 2);
    CHECK(r.object->get("B")->arr[0].kind == PdfObject::ref);
    for (const auto s : {"[", "[1", "<<", "<< /A", "<< /A 1", "<< 1 2 >>", "<< /A 1 /A 2 >>", "<< /A 1 /#41 2 >>", "]", ">", ")", "{", "}"}) bad(s);
    r = parse("42 65535 R"); CHECK(r && r.object->kind == PdfObject::ref && r.object->ref_num == 42 && r.object->ref_gen == 65535);
    r = parse("4294967295 0 R"); CHECK(r && r.object->ref_num == 4294967295u);
    for (const auto s : {"0 0 R", "4294967296 0 R", "1 65536 R", "1 999999999999999999999 R"}) bad(s);
    r = parse("1 2 Reset"); CHECK(r && r.object->kind == PdfObject::number && r.next_offset == 1);
    r = parse("1 2"); CHECK(r && r.next_offset == 1);
    r = parse("1% comment\n0 R/"); CHECK(r && r.object->kind == PdfObject::ref && r.next_offset == 14);
    r = parse("q"); CHECK(r && r.object->kind == PdfObject::keyword && r.object->str == "q");
    r = parse("trueish"); CHECK(r && r.object->kind == PdfObject::keyword);
    bad(""); bad(" % comment");
    CHECK(!parse("1", {}, 2));
    r = parse("x 123", {}, 2); CHECK(r && r.object->num == 123 && r.next_offset == 5);
    PdfSyntaxLimits limits;
    limits.max_input_bytes = 2; CHECK(!parse("123", limits)); CHECK(parse("12", limits));
    limits = {}; limits.max_nodes = 0; CHECK(!parse("1", limits));
    limits.max_nodes = 3; CHECK(parse("[1 2]", limits)); CHECK(!parse("[1 2 3]", limits));
    limits = {}; limits.max_depth = 1; CHECK(parse("[1]", limits)); CHECK(!parse("[[1]]", limits)); CHECK(!parse("((x))", limits));
    limits.max_depth = 129; CHECK(!parse("1", limits));
    limits = {}; limits.max_string_bytes = 3;
    CHECK(parse("(abc)", limits)); CHECK(!parse("(abcd)", limits));
    CHECK(!parse("[/ab (cd)]", limits)); CHECK(!parse("abcd", limits)); CHECK(!parse("<61626364>", limits));
    limits.max_string_bytes = 0; CHECK(parse("()", limits)); CHECK(!parse("/a", limits));
    // Every truncated container prefix must fail; never accept missing delimiters.
    const std::string nested = "[<< /Key [(value) <1234>] >>]";
    for (std::size_t i = 0; i < nested.size(); ++i) CHECK(!parse(std::string_view(nested).substr(0, i)));
    // Bounded deterministic adversarial byte sweep; must not hang or overrun offsets.
    unsigned state = 17;
    for (int n = 0; n < 4000; ++n) {
        std::string bytes;
        for (int i = 0; i < n % 127; ++i) { state = state * 1664525u + 1013904223u; bytes += static_cast<char>(state >> 24); }
        const auto result = parse(bytes);
        CHECK(result.next_offset <= bytes.size());
        CHECK(result ? result.next_offset > 0 : !result.error.empty());
    }
    std::cout << checks << " checks passed\n";
}
