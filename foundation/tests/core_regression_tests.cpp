#include "vanta/core/byte_codec.hpp"
#include "vanta/core/math.hpp"
#include "vanta/core/sha256.hpp"
#include "vanta/core/status.hpp"
#include "vanta/core/typed_id.hpp"
#include "vanta/core/types.hpp"
#include "vanta/platform/clock.hpp"
#include "vanta/platform/dynamic_library.hpp"
#include "vanta/platform/input_queue.hpp"
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
struct Tag {};
}
int main() {
    using namespace vanta::core;
    try {
        require(vanta::platform::ApplicationConfig{}.application_name == "Application", "neutral application name");
        require(vanta::platform::WindowDescription{}.title == "Window", "neutral window title");
        ByteWriter writer;
        writer.u64(0x0123456789abcdefULL);
        writer.boolean(true);
        writer.text("hello");
        ByteReader reader(writer.bytes());
        require(reader.u64() == 0x0123456789abcdefULL, "integer roundtrip");
        require(reader.boolean() && reader.text() == "hello" && reader.ok() && reader.at_end(), "codec roundtrip");
        (void)reader.u8();
        require(!reader.ok(), "overread rejection");
        const std::array<std::uint8_t, 1> invalid_bool{2};
        ByteReader malformed(invalid_bool);
        (void)malformed.boolean();
        require(!malformed.ok(), "invalid boolean rejection");
        const std::string_view abc = "abc";
        require(sha256_hex(std::as_bytes(std::span(abc.data(), abc.size()))) ==
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 known vector");
        require(sha256_hex(std::span<const std::byte>{}) ==
            "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "SHA-256 empty vector");
        require(dot(Vec3{1,2,3}, Vec3{2,3,4}) == 20, "dot product");
        require(cross(Vec3{1,0,0}, Vec3{0,1,0}) == Vec3{0,0,1}, "cross product");
        require(Quat::identity().rotate(Vec3{1,2,3}) == Vec3{1,2,3}, "identity quaternion");
        require(!Quat{0,0,0,0}.valid(), "degenerate quaternion");
        GenerationalPool<int, Tag> pool(1);
        auto first = pool.insert(12);
        require(first.ok() && *pool.get(first.value) == 12, "pool insertion");
        require(!pool.insert(13).ok(), "capacity bound");
        auto replaced = pool.replace(first.value, 14);
        require(replaced.ok() && !pool.validate(first.value).ok(), "replacement invalidates old handle");
        require(pool.erase(replaced.value).ok() && pool.size() == 0, "erase");
        require(!pool.validate(replaced.value).ok(), "stale handle rejection");
        require(describe(Status::failure(StatusFamily::core, StatusCode::invalid_argument, "test")) ==
            "core.invalid_argument: test", "standalone status formatting");
        const auto before = vanta::platform::monotonic_time_nanoseconds();
        require(vanta::platform::monotonic_time_nanoseconds() >= before, "monotonic clock");
        require(!vanta::platform::DynamicLibrary::open({}).succeeded(), "empty library rejected");
        vanta::platform::InputEventQueue queue;
        require(queue.valid() && queue.push({}), "input queue accepts event");
        require(queue.take().size() == 1, "input queue drain");
        std::cout << "core regression tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

