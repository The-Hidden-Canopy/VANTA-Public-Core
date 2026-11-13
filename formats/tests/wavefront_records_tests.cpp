#include "vanta/formats/wavefront_records.hpp"
#include <cstdlib>
#include <iostream>
#include <limits>
#include <random>

using namespace vanta::formats::wavefront;
int checks = 0;
void require(bool ok, const char* what) {
    ++checks;
    if (!ok) { std::cerr << "FAIL: " << what << '\n'; std::exit(1); }
}
void bad(std::string_view text, Format format = Format::obj) {
    auto r = parse(text, format);
    require(!r && !r.error.message.empty(), "reject invalid input with diagnostic");
}
void roundtrip(std::string_view text, Format format) {
    auto p = parse(text, format);
    require(bool(p), "parse roundtrip input");
    auto w = write(*p.document);
    require(bool(w), "write roundtrip document");
    auto q = parse(*w.text, format);
    require(q && *q.document == *p.document, "semantic roundtrip");
    require(write(*q.document).text == w.text, "canonical fixed point");
}
int main() {
    const std::string vertices = "v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\n";
    const std::string channels = vertices + "vt .5\nvt 0 1\nvt 1 1 0\nvn 0 0 1\n";
    const auto obj = channels + "o quad\ng front selected\nmtllib first.mtl second.mtl\nusemtl matte\ns 1\nf 1/1/1 2/2/1 -2/3/-1 -1/1/1\ng\no\ns off\nf 1//1 2//1 3//1\nf 1 2 3\nf 1/1 2/2 3/3\n";
    roundtrip(obj, Format::obj);
    auto p = parse(obj, Format::obj);
    require(std::get<Polygon>(p.document->records[13]).corners.size() == 4, "polygon not triangulated");
    roundtrip("# comment\r\nv +1e-4 -0 3 1 # vertex\r\nvt +.5\r\nvn 0 0 0", Format::obj);
    roundtrip("newmtl paint\nKa .1 .2 .3\nKd 1 0 0\nKs 1 1 1\nKe 0 0 0\nTf 1 1 1\nNs 1000\nNi 1.5\nd .8\nTr .2\nillum 2\nmap_Ka a.png\nmap_Kd b.png\nmap_Ks c.png\nmap_Ke d.png\nmap_Ns e.png\nmap_d f.png\nbump b.png\nmap_Bump b.png\ndisp d.png\ndecal d.png\nnewmtl paint\nKd 0 1 0", Format::mtl);
    for (auto s : {"f 0 2 3", "f 1 2 5", "f -5 2 3", "f 1 2", "f /1 2 3", "f 1/ 2 3", "f 1// 2 3", "f 1///1 2 3", "f 1/1/1/1 2 3", "f 9223372036854775808 2 3", "f -9223372036854775808 2 3", "f 1/0 2 3", "f 1//0 2 3", "f 1/4 2 3", "f 1//2 2 3"}) bad(channels + s);
    for (auto s : {"v 0 0", "v 0 0 0 0 0", "vt", "vn 0 1", "v nan 0 0", "v inf 0 0", "v 1e999 0 0", "v 1x 0 0", "v +-1 0 0", "v 0x1 0 0", "v 1 0 0\\", "p 1", "l 1 2", "curv 1", "s", "s -1", "s on", "usemtl a b", "mtllib", "o a b"}) bad(s);
    bad(std::string("v 0\0 0 0", 9));
    bad("o \xc3\xa9");
    bad("f 1 2 3\n" + vertices);
    bad("Kd 1 1 1", Format::mtl);
    for (auto s : {"Ka spectral x", "Kd 1 1", "Ns -1", "Ns 1001", "Ni 0", "Ni 11", "d 1.1", "Tr -1", "illum 1.5", "illum 11", "map_Kd -s", "map_Kd -s 1 1 1 x.png", "map_Kd a b.png", "unknown 1", "newmtl", "d -halo 1"}) bad(std::string("newmtl a\n") + s, Format::mtl);
    auto invalid_format = static_cast<Format>(55);
    require(!parse("", invalid_format), "reject invalid format");
    Limits l;
    l.bytes = 7; require(bool(parse("v 0 0 0", Format::obj, l)), "exact byte bound");
    l.bytes = 6; require(!parse("v 0 0 0", Format::obj, l), "byte bound");
    l = {}; l.line_bytes = 6; require(!parse("v 0 0 0", Format::obj, l), "line bound");
    l = {}; l.records = 1; require(!parse(vertices, Format::obj, l), "record bound");
    l = {}; l.token_bytes = 2; require(!parse("o abc", Format::obj, l), "token byte bound");
    l = {}; l.tokens_per_record = 3; require(!parse("v 0 0 0", Format::obj, l), "token count bound");
    require(parse("#x\n\nv 0 0\n", Format::obj).error.line == 3, "input line diagnostic");
    Document d{Format::obj, {Numeric{"v", {0, 0, 0}}}};
    l = {}; l.bytes = 8; require(bool(write(d, l)), "exact writer byte bound");
    l.bytes = 7; require(!write(d, l), "writer byte bound");
    l = {}; l.line_bytes = 6; require(!write(d, l), "writer line bound");
    l = {}; l.line_bytes = 0; require(!write(d, l), "zero writer line bound");
    l = {}; l.tokens_per_record = 0; require(!write(d, l), "zero writer token bound");
    l = {}; l.records = 0; require(!write(d, l), "writer record bound");
    d.records = {Names{"v", {"0", "0", "0"}}}; require(!write(d), "reject type mismatch");
    d.records = {Numeric{"v", {std::numeric_limits<double>::infinity(), 0, 0}}}; require(!write(d), "reject writer infinity");
    d.records = {Names{"o", {"x\nv 0 0 0"}}}; require(!write(d), "reject newline injection");
    d.records = {Names{"o", {"x#comment"}}}; require(!write(d), "reject comment injection");
    d.records = {Names{"unsupported", {"x"}}}; require(!write(d), "reject writer unknown");
    d.records = {Polygon{{Corner{1, {}, {}}, Corner{2, {}, {}}, Corner{3, {}, {}}}}}; require(!write(d), "reject writer bad indices");
    roundtrip("", Format::obj);
    roundtrip("", Format::mtl);
    roundtrip("v 1.7976931348623157e308 4.9406564584124654e-324 -1.7976931348623157e308\n", Format::obj);
    bad("v 1e-999 0 0");
    auto exact = parse(vertices, Format::obj);
    l = {}; l.records = 4; require(bool(parse(vertices, Format::obj, l)), "exact record count bound");
    require(bool(write(*exact.document, l)), "exact writer record count bound");
    l = {}; l.tokens_per_record = 4; require(bool(parse("v 0 0 0", Format::obj, l)), "exact token count bound");
    l = {}; l.token_bytes = 3; require(bool(parse("o abc", Format::obj, l)), "exact token byte bound");
    l.token_bytes = 2; require(!write(Document{Format::obj, {Names{"o", {"abc"}}}}, l), "writer token byte bound");
    l = {}; l.bytes = 0; require(!write(*exact.document, l), "zero writer byte bound");
    l = {}; l.line_bytes = 7; require(bool(parse("v 0 0 0", Format::obj, l)), "exact line byte bound");
    std::string long_face = vertices + "f";
    for (int i = 0; i < 1000; ++i) long_face += " -1";
    auto many = parse(long_face, Format::obj);
    require(many && std::get<Polygon>(many.document->records.back()).corners.size() == 1000, "large polygon is retained unchanged");
    roundtrip(long_face, Format::obj);
    l = {}; l.tokens_per_record = 1000; require(!parse(long_face, Format::obj, l), "polygon token limit");
    require(!write(*many.document, l), "writer polygon token limit");
    std::mt19937 random(271828);
    for (int i = 0; i < 2000; ++i) {
        std::string s;
        for (unsigned n = random() % 200; n; --n) s += static_cast<char>(random() % 128);
        for (auto format : {Format::obj, Format::mtl}) {
            auto r = parse(s, format);
            if (r) { auto w = write(*r.document); require(bool(w), "random accepted input writes"); }
        }
    }
    std::cout << checks << " checks passed\n";
}
