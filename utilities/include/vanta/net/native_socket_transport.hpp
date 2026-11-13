#pragma once

#include "vanta/net/socket_transport.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vanta::net {

struct UdpPeerEndpoint {
    PeerId peer{0U};
    // Numeric IPv4 or IPv6 address only. DNS names are rejected so endpoint
    // admission never depends on an implicit resolver or changing answer.
    std::string address{};
    std::uint16_t port{0U};
};

struct NativeUdpTransportConfig {
    std::string bind_address{"127.0.0.1"};
    // Zero asks the OS for an ephemeral local port.
    std::uint16_t bind_port{0U};
    std::vector<UdpPeerEndpoint> peers{};
    std::size_t max_datagram_bytes{1200U};
    std::size_t max_packets_per_poll{256U};

    [[nodiscard]] bool valid() const noexcept;
};

// Native nonblocking UDP implementation of the packet-only transport seam.
// PeerId is an endpoint-table key, not an authenticated identity; callers
// must complete their own session admission before trusting received payloads.
class NativeUdpSocketTransport final : public SocketTransport {
public:
    NativeUdpSocketTransport() = default;
    ~NativeUdpSocketTransport() override;
    NativeUdpSocketTransport(NativeUdpSocketTransport&&) noexcept;
    NativeUdpSocketTransport& operator=(NativeUdpSocketTransport&&) noexcept;
    NativeUdpSocketTransport(const NativeUdpSocketTransport&) = delete;
    NativeUdpSocketTransport& operator=(const NativeUdpSocketTransport&) = delete;

    [[nodiscard]] static std::optional<NativeUdpSocketTransport> create(
        NativeUdpTransportConfig config, std::string* error = nullptr);

    [[nodiscard]] SendResult send(PeerId peer, std::span<const std::byte> payload) override;
    [[nodiscard]] std::vector<InboundDatagram> poll() override;
    [[nodiscard]] std::string last_error() const;
    [[nodiscard]] std::uint16_t bound_port() const noexcept;

private:
    struct Impl;
    explicit NativeUdpSocketTransport(std::unique_ptr<Impl> impl) noexcept;

    std::unique_ptr<Impl> impl_{};
};

} // namespace vanta::net
