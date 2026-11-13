#include "vanta/formats/stored_zip.hpp"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

using namespace vanta::formats;
using Bytes = std::vector<std::uint8_t>;

void require(bool value, const char* message) {
    if (!value) { std::cerr << message << '\n'; std::exit(1); }
}
void put16(Bytes& b, std::size_t at, unsigned n) {
    b.at(at) = static_cast<std::uint8_t>(n);
    b.at(at + 1) = static_cast<std::uint8_t>(n >> 8);
}
void put32(Bytes& b, std::size_t at, std::uint32_t n) {
    for (unsigned i = 0; i != 4; ++i) b.at(at + i) = static_cast<std::uint8_t>(n >> (i * 8));
}
void append(Bytes& b, const std::string& s) { b.insert(b.end(), s.begin(), s.end()); }
struct Fixture {
    Bytes bytes;
    std::size_t central{}, end{};
};
Fixture make(const std::vector<std::pair<std::string, std::string>>& files,
             const std::string& comment = {}) {
    Fixture f;
    std::vector<std::size_t> offsets;
    for (const auto& [name, data] : files) {
        const auto at = f.bytes.size();
        offsets.push_back(at);
        f.bytes.resize(at + 30);
        put32(f.bytes, at, 0x04034b50);
        put16(f.bytes, at + 4, 20);
        put32(f.bytes, at + 14, crc32_bytes(data.data(), data.size()));
        put32(f.bytes, at + 18, static_cast<std::uint32_t>(data.size()));
        put32(f.bytes, at + 22, static_cast<std::uint32_t>(data.size()));
        put16(f.bytes, at + 26, static_cast<unsigned>(name.size()));
        append(f.bytes, name); append(f.bytes, data);
    }
    f.central = f.bytes.size();
    for (std::size_t i = 0; i != files.size(); ++i) {
        const auto& [name, data] = files[i];
        const auto at = f.bytes.size();
        f.bytes.resize(at + 46);
        put32(f.bytes, at, 0x02014b50);
        put16(f.bytes, at + 4, (3U << 8) | 20U);
        put16(f.bytes, at + 6, 20);
        put32(f.bytes, at + 16, crc32_bytes(data.data(), data.size()));
        put32(f.bytes, at + 20, static_cast<std::uint32_t>(data.size()));
        put32(f.bytes, at + 24, static_cast<std::uint32_t>(data.size()));
        put16(f.bytes, at + 28, static_cast<unsigned>(name.size()));
        put32(f.bytes, at + 38, 0100644U << 16);
        put32(f.bytes, at + 42, static_cast<std::uint32_t>(offsets[i]));
        append(f.bytes, name);
    }
    f.end = f.bytes.size();
    f.bytes.resize(f.end + 22);
    put32(f.bytes, f.end, 0x06054b50);
    put16(f.bytes, f.end + 8, static_cast<unsigned>(files.size()));
    put16(f.bytes, f.end + 10, static_cast<unsigned>(files.size()));
    put32(f.bytes, f.end + 12, static_cast<std::uint32_t>(f.end - f.central));
    put32(f.bytes, f.end + 16, static_cast<std::uint32_t>(f.central));
    put16(f.bytes, f.end + 20, static_cast<unsigned>(comment.size()));
    append(f.bytes, comment);
    return f;
}
void bad_open(const Fixture& f, ArchiveLimits lim = {}) {
    std::string error;
    require(!StoredZipArchive::open(f.bytes, lim, error), "bad directory accepted");
    require(!error.empty(), "missing directory diagnostic");
}
void bad_read(const Fixture& f) {
    std::string error;
    auto z = StoredZipArchive::open(f.bytes, {}, error);
    require(z.has_value(), "expected valid directory");
    require(!z->read("a", error), "bad member accepted");
    require(!error.empty(), "missing member diagnostic");
}
int main() {
    require(crc32_bytes("123456789", 9) == 0xcbf43926U, "CRC reference vector");
    require(crc32_bytes(nullptr, 0) == 0, "empty CRC");
    const std::string binary("x\0y", 3);
    auto f = make({{"a", "hello"}, {"dir/b", binary}, {"empty", ""}, {"dir/", ""}}, "comment");
    std::string error = "old";
    auto z = StoredZipArchive::open(f.bytes, {}, error);
    require(z && error.empty(), "valid ZIP failed");
    require(z->entries().size() == 4, "entry count");
    require(z->find("a") && z->find("a")->mode == 0100644U, "unix mode");
    require(z->read("a", error) == "hello", "stored read");
    require(z->read("dir/b", error) == binary, "binary read");
    require(z->read("empty", error) == "", "empty read");
    require(z->read("dir/", error) == "", "directory read");
    require(!z->find("missing") && !z->read("missing", error), "missing entry");
    require(z->read("a", error) && error.empty(), "stale error not cleared");
    auto copy = *z;
    require(copy.read("a", error) == "hello", "copy borrowed view");
    auto empty = make({});
    require(StoredZipArchive::open(empty.bytes, {}, error).has_value(), "empty archive");
    for (const std::string name : {"../a", "/a", "a/../b", "a\\b", "C:a", "a//b", ".", "", "../"})
        bad_open(make({{name, "x"}}));
    bad_open(make({{std::string("a\0b", 3), "x"}}));
    bad_open(make({{std::string(513, 'x'), "x"}}));
    bad_open(make({{"a", "x"}, {"a", "y"}}));
    auto one = make({{"a", "hello"}});
    ArchiveLimits lim;
    lim.max_entries = 0; bad_open(one, lim);
    lim = {}; lim.max_entry_bytes = 4; bad_open(one, lim);
    lim = {}; lim.max_total_bytes = 4; bad_open(one, lim);
    lim.max_entry_bytes = 5; lim.max_total_bytes = 5;
    require(StoredZipArchive::open(one.bytes, lim, error).has_value(), "exact budget");
    // Every incomplete prefix must fail; an EOCD is required to reach EOF.
    for (std::size_t n = 0; n != one.bytes.size(); ++n) {
        auto short_file = one; short_file.bytes.resize(n); bad_open(short_file);
    }
    for (const auto [delta, value] : std::vector<std::pair<unsigned,unsigned>>{
        {4,1}, {6,1}, {8,2}, {10,65535}, {20,1}}) {
        auto bad = one; put16(bad.bytes, bad.end + delta, value); bad_open(bad);
    }
    for (const unsigned delta : {12U,16U}) {
        auto bad = one; put32(bad.bytes, bad.end + delta, 0xffffffffU); bad_open(bad);
    }
    for (const auto [delta, value] : std::vector<std::pair<unsigned,unsigned>>{
        {8,1}, {8,8}, {8,0x40}, {10,8}, {10,99}, {28,65000}, {30,65000}, {32,65000}, {34,1}}) {
        auto bad = one; put16(bad.bytes, bad.central + delta, value); bad_open(bad);
    }
    for (const unsigned delta : {20U,24U,42U}) {
        auto bad = one; put32(bad.bytes, bad.central + delta, 0xffffffffU); bad_open(bad);
    }
    { auto bad = one; put32(bad.bytes,bad.central + 20,4); bad_open(bad); }
    { auto bad = one; bad.bytes.push_back(0); bad_open(bad); }
    { auto bad = one; put32(bad.bytes,bad.end + 12,static_cast<std::uint32_t>(bad.end-bad.central-1)); bad_open(bad); }
    { auto bad = one; put16(bad.bytes,bad.end + 8,0); put16(bad.bytes,bad.end + 10,0); bad_open(bad); }
    for (const unsigned offset : {0U,6U,8U,14U,18U,22U,26U,28U,30U,31U}) {
        auto bad = one; bad.bytes.at(offset) ^= 1; bad_read(bad);
    }
    { auto bad = one; put32(bad.bytes,bad.central + 42,static_cast<std::uint32_t>(bad.central)); bad_read(bad); }
    { auto utf = one; put16(utf.bytes,6,0x800); put16(utf.bytes,utf.central+8,0x800);
      auto a = StoredZipArchive::open(utf.bytes,{},error); require(a && a->read("a",error)=="hello", "UTF8 flag"); }
    { auto bad = one; put16(bad.bytes, 6, 0x800); bad_read(bad); }
    // Fixed-seed structural mutation smoke coverage; not exhaustive fuzzing.
    std::uint32_t state = 12345;
    for (unsigned i = 0; i != 4000; ++i) {
        auto mutated = one.bytes;
        state = state * 1664525U + 1013904223U;
        mutated[state % mutated.size()] ^= static_cast<std::uint8_t>((state >> 24) | 1);
        auto a = StoredZipArchive::open(mutated, {}, error);
        if (a) for (const auto& entry : a->entries()) (void)a->read(entry.name, error);
    }
    std::cout << "stored ZIP tests passed\n";
}
