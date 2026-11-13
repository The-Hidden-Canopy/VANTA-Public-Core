#include "vanta/xio/gltf_container.hpp"
#include <cstring>
#include <iostream>
#include <stdexcept>

using namespace vanta::xio;
namespace {
using Bytes = std::vector<std::byte>;
void check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
void put32(Bytes& bytes, std::uint32_t value) {
    for (unsigned i=0; i<4; ++i) bytes.push_back(static_cast<std::byte>(value>>(8*i)));
}
void set32(Bytes& bytes, std::size_t at, std::uint32_t value) {
    for (unsigned i=0; i<4; ++i) bytes[at+i] = static_cast<std::byte>(value>>(8*i));
}
Bytes text(std::string_view value) {
    Bytes bytes(value.size());
    std::memcpy(bytes.data(),value.data(),value.size());
    return bytes;
}
Bytes chunk(std::uint32_t type, const Bytes& body) {
    Bytes bytes; put32(bytes,static_cast<std::uint32_t>(body.size())); put32(bytes,type);
    bytes.insert(bytes.end(),body.begin(),body.end()); return bytes;
}
Bytes glb(std::initializer_list<Bytes> chunks) {
    Bytes bytes = text("glTF"); put32(bytes,2); put32(bytes,0);
    for (const auto& chunk : chunks) bytes.insert(bytes.end(),chunk.begin(),chunk.end());
    set32(bytes,8,static_cast<std::uint32_t>(bytes.size())); return bytes;
}
}
int main() {
    try {
        const auto json = chunk(0x4e4f534a,text("{\"asset\":{\"version\":\"2.0\"}} "));
        const Bytes raw{std::byte{1},std::byte{2},std::byte{0},std::byte{0}};
        const auto bin = chunk(0x004e4942,raw);
        const auto unknown = chunk(0x12345678,Bytes(4));
        const auto valid = glb({json,bin,unknown});
        GltfPayload output; std::string error;
        const auto parse = [&](const Bytes& bytes) { return unpack_gltf_payload(bytes,4096,output,error); };
        check(parse(valid),"JSON/BIN and later unknown chunk accepted");
        check(output.json == "{\"asset\":{\"version\":\"2.0\"}}" && output.embedded_buffer == raw,"JSON trimmed and binary preserved");
        check(parse(text("{}")) && output.json == "{}" && !output.embedded_buffer,"plain JSON does not retain previous BIN");
        output.json = "unchanged";
        const auto rejected = [&](const Bytes& bytes) { check(!parse(bytes),"malformed container must fail"); check(output.json=="unchanged" && !error.empty(),"failure is diagnostic and output-preserving"); };
        rejected({});
        rejected(glb({bin,json}));
        rejected(glb({unknown,json}));
        rejected(glb({json,json}));
        rejected(glb({json,bin,bin}));
        rejected(glb({json,unknown,bin}));
        rejected(glb({chunk(0x4e4f534a,text("{} "))}));
        rejected(glb({chunk(0x4e4f534a,text("    "))}));
        auto bad=valid; set32(bad,4,1); rejected(bad);
        bad=valid; set32(bad,8,12); rejected(bad);
        bad=valid; set32(bad,12,0xfffffffcu); rejected(bad);
        for (std::size_t size=4;size<valid.size();++size) rejected(Bytes(valid.begin(),valid.begin()+size));
        check(!unpack_gltf_payload(valid,valid.size()-1,output,error),"byte budget enforced");
        check(!unpack_gltf_payload(valid,0,output,error),"zero budget rejected");
        check(!unpack_gltf_payload(valid,kMaxGltfDocumentBytes+1,output,error),"unsupported budget rejected");
        check(parse(glb({json})) && error.empty(),"JSON-only container accepted and error cleared");
        std::cout << "glTF container tests passed\n";
    } catch(const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
