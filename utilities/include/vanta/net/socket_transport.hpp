#pragma once

#include <cstdint>
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace vanta::net {
using PeerId = std::uint64_t;
struct SendResult { bool sent{false}; std::size_t bytes{0U}; std::string error{}; };
struct InboundDatagram { PeerId peer{0U}; std::vector<std::byte> payload{}; std::uint64_t sequence{0U}; };
class SocketTransport {
public:
    virtual ~SocketTransport() = default;
    virtual SendResult send(PeerId, std::span<const std::byte>) = 0;
    virtual std::vector<InboundDatagram> poll() = 0;
};
class MemorySocketTransport final : public SocketTransport {
public:
    [[nodiscard]] SendResult send(PeerId, std::span<const std::byte>) override;
    [[nodiscard]] std::vector<InboundDatagram> poll() override;
private:
    std::vector<InboundDatagram> queue_{};
    std::uint64_t next_sequence_{1U};
};
}
