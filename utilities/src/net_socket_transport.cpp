#include "vanta/net/socket_transport.hpp"

#include <algorithm>

namespace vanta::net {
SendResult MemorySocketTransport::send(PeerId peer, std::span<const std::byte> payload) {
    if (peer == 0U || payload.empty() || payload.size() > 1U << 20U || queue_.size() >= 4096U) return {false, 0U, "transport send rejected"};
    queue_.push_back({peer, {payload.begin(), payload.end()}, next_sequence_++});
    return {true, payload.size(), {}};
}
std::vector<InboundDatagram> MemorySocketTransport::poll() {
    std::vector<InboundDatagram> result;
    result.swap(queue_);
    return result;
}
}
