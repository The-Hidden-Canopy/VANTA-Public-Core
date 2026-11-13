#include "vanta/net/native_socket_transport.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <limits>
#include <mutex>
#include <system_error>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace vanta::net {
namespace {

constexpr std::size_t kMaximumUdpPayloadBytes = 65'507U;
constexpr std::size_t kMaximumPeers = 4'096U;
constexpr std::size_t kMaximumPacketsPerPoll = 4'096U;

#ifdef _WIN32
using NativeSocket = SOCKET;
using SocketLength = int;
constexpr NativeSocket kInvalidSocket = INVALID_SOCKET;

int last_socket_error() noexcept { return WSAGetLastError(); }
bool is_would_block(const int error) noexcept { return error == WSAEWOULDBLOCK; }
void close_socket(const NativeSocket socket) noexcept {
    if (socket != kInvalidSocket) closesocket(socket);
}
#else
using NativeSocket = int;
using SocketLength = socklen_t;
constexpr NativeSocket kInvalidSocket = -1;

int last_socket_error() noexcept { return errno; }
bool is_would_block(const int error) noexcept { return error == EAGAIN || error == EWOULDBLOCK; }
void close_socket(const NativeSocket socket) noexcept {
    if (socket != kInvalidSocket) ::close(socket);
}
#endif

struct ResolvedEndpoint {
    sockaddr_storage address{};
    SocketLength length{0};
};

std::optional<ResolvedEndpoint> resolve_numeric_endpoint(const std::string& address, const std::uint16_t port,
                                                        const int family_hint, std::string* error) {
    addrinfo hints{};
    hints.ai_family = family_hint;
    hints.ai_socktype = SOCK_DGRAM;
    hints.ai_protocol = IPPROTO_UDP;
    hints.ai_flags = AI_NUMERICHOST | AI_NUMERICSERV;

    const std::string service = std::to_string(static_cast<unsigned int>(port));
    addrinfo* resolved = nullptr;
    const int result = getaddrinfo(address.c_str(), service.c_str(), &hints, &resolved);
    if (result != 0) {
#ifdef _WIN32
        if (error != nullptr) *error = "numeric UDP endpoint could not be resolved (Winsock " + std::to_string(result) + ")";
#else
        if (error != nullptr) *error = std::string("numeric UDP endpoint could not be resolved: ") + gai_strerror(result);
#endif
        return std::nullopt;
    }

    std::optional<ResolvedEndpoint> endpoint;
    for (const addrinfo* candidate = resolved; candidate != nullptr; candidate = candidate->ai_next) {
        if ((candidate->ai_family != AF_INET && candidate->ai_family != AF_INET6) ||
            candidate->ai_addr == nullptr || candidate->ai_addrlen <= 0 ||
            static_cast<std::size_t>(candidate->ai_addrlen) > sizeof(sockaddr_storage)) {
            continue;
        }
        ResolvedEndpoint value{};
        value.length = static_cast<SocketLength>(candidate->ai_addrlen);
        std::memcpy(&value.address, candidate->ai_addr, static_cast<std::size_t>(candidate->ai_addrlen));
        endpoint = value;
        break;
    }
    freeaddrinfo(resolved);
    if (!endpoint.has_value() && error != nullptr) *error = "numeric UDP endpoint has an unsupported address family";
    return endpoint;
}

bool same_endpoint(const sockaddr_storage& left, const sockaddr_storage& right) noexcept {
    if (left.ss_family != right.ss_family) return false;
    if (left.ss_family == AF_INET) {
        const auto* a = reinterpret_cast<const sockaddr_in*>(&left);
        const auto* b = reinterpret_cast<const sockaddr_in*>(&right);
        return a->sin_port == b->sin_port && a->sin_addr.s_addr == b->sin_addr.s_addr;
    }
    if (left.ss_family == AF_INET6) {
        const auto* a = reinterpret_cast<const sockaddr_in6*>(&left);
        const auto* b = reinterpret_cast<const sockaddr_in6*>(&right);
        return a->sin6_port == b->sin6_port && a->sin6_scope_id == b->sin6_scope_id &&
               std::memcmp(&a->sin6_addr, &b->sin6_addr, sizeof(in6_addr)) == 0;
    }
    return false;
}

std::string socket_error_message(const int error) {
    return std::system_category().message(error);
}

} // namespace

struct NativeUdpSocketTransport::Impl {
    struct Peer {
        PeerId id{0U};
        sockaddr_storage address{};
        SocketLength length{0};
    };

    ~Impl() {
        close_socket(socket);
#ifdef _WIN32
        if (winsock_started) WSACleanup();
#endif
    }

    NativeSocket socket{kInvalidSocket};
    std::vector<Peer> peers{};
    std::size_t max_datagram_bytes{0U};
    std::size_t max_packets_per_poll{0U};
    std::uint64_t next_sequence{1U};
    std::uint16_t bound_port{0U};
    mutable std::mutex mutex{};
    std::string error{};
#ifdef _WIN32
    bool winsock_started{false};
#endif
};

bool NativeUdpTransportConfig::valid() const noexcept {
    if (bind_address.empty() || bind_address.size() > 128U || peers.empty() || peers.size() > kMaximumPeers ||
        max_datagram_bytes == 0U || max_datagram_bytes > kMaximumUdpPayloadBytes || max_packets_per_poll == 0U ||
        max_packets_per_poll > kMaximumPacketsPerPoll) {
        return false;
    }
    for (std::size_t index = 0U; index < peers.size(); ++index) {
        const UdpPeerEndpoint& peer = peers[index];
        if (peer.peer == 0U || peer.address.empty() || peer.address.size() > 128U || peer.port == 0U ||
            std::any_of(peers.begin(), peers.begin() + static_cast<std::ptrdiff_t>(index),
                        [&](const UdpPeerEndpoint& previous) { return previous.peer == peer.peer; })) {
            return false;
        }
    }
    return true;
}

NativeUdpSocketTransport::NativeUdpSocketTransport(std::unique_ptr<Impl> impl) noexcept : impl_(std::move(impl)) {}
NativeUdpSocketTransport::~NativeUdpSocketTransport() = default;
NativeUdpSocketTransport::NativeUdpSocketTransport(NativeUdpSocketTransport&&) noexcept = default;
NativeUdpSocketTransport& NativeUdpSocketTransport::operator=(NativeUdpSocketTransport&&) noexcept = default;

std::optional<NativeUdpSocketTransport> NativeUdpSocketTransport::create(NativeUdpTransportConfig config,
                                                                          std::string* error) {
    const auto refuse = [error](std::string message) -> std::optional<NativeUdpSocketTransport> {
        if (error != nullptr) *error = std::move(message);
        return std::nullopt;
    };
    if (!config.valid()) return refuse("native UDP transport configuration is invalid or exceeds its bounds");

    auto impl = std::make_unique<Impl>();
#ifdef _WIN32
    WSADATA data{};
    const int startup = WSAStartup(MAKEWORD(2, 2), &data);
    if (startup != 0) return refuse("Winsock startup failed: " + socket_error_message(startup));
    impl->winsock_started = true;
#endif

    std::string endpoint_error;
    const auto bind_endpoint = resolve_numeric_endpoint(config.bind_address, config.bind_port, AF_UNSPEC, &endpoint_error);
    if (!bind_endpoint.has_value()) return refuse(std::move(endpoint_error));
    impl->socket = ::socket(bind_endpoint->address.ss_family, SOCK_DGRAM, IPPROTO_UDP);
    if (impl->socket == kInvalidSocket) {
        return refuse("UDP socket creation failed: " + socket_error_message(last_socket_error()));
    }

#ifdef _WIN32
    u_long nonblocking = 1U;
    if (ioctlsocket(impl->socket, FIONBIO, &nonblocking) != 0) {
#else
    const int flags = fcntl(impl->socket, F_GETFL, 0);
    if (flags < 0 || fcntl(impl->socket, F_SETFL, flags | O_NONBLOCK) < 0) {
#endif
        return refuse("UDP socket could not be made nonblocking: " + socket_error_message(last_socket_error()));
    }

    if (::bind(impl->socket, reinterpret_cast<const sockaddr*>(&bind_endpoint->address), bind_endpoint->length) != 0) {
        return refuse("UDP socket bind failed: " + socket_error_message(last_socket_error()));
    }

    sockaddr_storage bound_address{};
    SocketLength bound_length = static_cast<SocketLength>(sizeof(bound_address));
    if (getsockname(impl->socket, reinterpret_cast<sockaddr*>(&bound_address), &bound_length) != 0) {
        return refuse("UDP bound endpoint could not be inspected: " + socket_error_message(last_socket_error()));
    }
    if (bound_address.ss_family == AF_INET) {
        impl->bound_port = ntohs(reinterpret_cast<const sockaddr_in*>(&bound_address)->sin_port);
    } else if (bound_address.ss_family == AF_INET6) {
        impl->bound_port = ntohs(reinterpret_cast<const sockaddr_in6*>(&bound_address)->sin6_port);
    }

    impl->peers.reserve(config.peers.size());
    for (const UdpPeerEndpoint& configured : config.peers) {
        const auto peer_endpoint = resolve_numeric_endpoint(configured.address, configured.port,
                                                            bound_address.ss_family, &endpoint_error);
        if (!peer_endpoint.has_value()) return refuse("peer " + std::to_string(configured.peer) + ": " + endpoint_error);
        if (std::any_of(impl->peers.begin(), impl->peers.end(), [&](const Impl::Peer& existing) {
                return same_endpoint(existing.address, peer_endpoint->address);
            })) {
            return refuse("native UDP transport configuration maps more than one peer to the same endpoint");
        }
        impl->peers.push_back({configured.peer, peer_endpoint->address, peer_endpoint->length});
    }
    impl->max_datagram_bytes = config.max_datagram_bytes;
    impl->max_packets_per_poll = config.max_packets_per_poll;
    if (error != nullptr) error->clear();
    return NativeUdpSocketTransport(std::move(impl));
}

SendResult NativeUdpSocketTransport::send(const PeerId peer, const std::span<const std::byte> payload) {
    if (!impl_) return {false, 0U, "native UDP transport is not open"};
    std::lock_guard lock(impl_->mutex);
    const auto endpoint = std::find_if(impl_->peers.begin(), impl_->peers.end(),
                                       [peer](const Impl::Peer& candidate) { return candidate.id == peer; });
    if (endpoint == impl_->peers.end()) {
        impl_->error = "UDP send refused an unconfigured peer";
        return {false, 0U, impl_->error};
    }
    if (payload.empty() || payload.size() > impl_->max_datagram_bytes) {
        impl_->error = "UDP send refused an empty or oversized datagram";
        return {false, 0U, impl_->error};
    }

#ifdef _WIN32
    const int sent = sendto(impl_->socket, reinterpret_cast<const char*>(payload.data()),
                            static_cast<int>(payload.size()), 0,
                            reinterpret_cast<const sockaddr*>(&endpoint->address), endpoint->length);
#else
    const ssize_t sent = sendto(impl_->socket, payload.data(), payload.size(), 0,
                                reinterpret_cast<const sockaddr*>(&endpoint->address), endpoint->length);
#endif
    if (sent < 0) {
        const int code = last_socket_error();
        impl_->error = "UDP send failed: " + socket_error_message(code);
        return {false, 0U, impl_->error};
    }
    if (static_cast<std::size_t>(sent) != payload.size()) {
        impl_->error = "UDP send completed with a partial datagram";
        return {false, static_cast<std::size_t>(sent), impl_->error};
    }
    impl_->error.clear();
    return {true, payload.size(), {}};
}

std::vector<InboundDatagram> NativeUdpSocketTransport::poll() {
    std::vector<InboundDatagram> packets;
    if (!impl_) return packets;
    std::lock_guard lock(impl_->mutex);
    impl_->error.clear();
    packets.reserve(std::min<std::size_t>(impl_->max_packets_per_poll, 64U));
    // One byte beyond the largest supported datagram lets the adapter detect
    // payloads above its configured cap without allocating from peer input.
    std::array<std::byte, kMaximumUdpPayloadBytes + 1U> buffer{};
    std::size_t processed = 0U;
    while (processed < impl_->max_packets_per_poll) {
        sockaddr_storage sender{};
        SocketLength sender_length = static_cast<SocketLength>(sizeof(sender));
#ifdef _WIN32
        const int received = recvfrom(impl_->socket, reinterpret_cast<char*>(buffer.data()),
                                      static_cast<int>(buffer.size()), 0,
                                      reinterpret_cast<sockaddr*>(&sender), &sender_length);
#else
        const ssize_t received = recvfrom(impl_->socket, buffer.data(), buffer.size(), 0,
                                          reinterpret_cast<sockaddr*>(&sender), &sender_length);
#endif
        if (received < 0) {
            const int code = last_socket_error();
            if (!is_would_block(code)) impl_->error = "UDP receive failed: " + socket_error_message(code);
            break;
        }
        ++processed;
        const std::size_t payload_size = static_cast<std::size_t>(received);
        if (payload_size == 0U || payload_size > impl_->max_datagram_bytes) {
            impl_->error = "UDP receive dropped an empty or oversized datagram";
            continue;
        }
        const auto peer = std::find_if(impl_->peers.begin(), impl_->peers.end(),
                                       [&](const Impl::Peer& candidate) {
                                           return same_endpoint(candidate.address, sender);
                                       });
        if (peer == impl_->peers.end()) {
            impl_->error = "UDP receive dropped a datagram from an unconfigured endpoint";
            continue;
        }
        if (impl_->next_sequence == 0U) {
            impl_->error = "UDP receive sequence exhausted";
            break;
        }
        std::vector<std::byte> payload(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(payload_size));
        packets.push_back({peer->id, std::move(payload), impl_->next_sequence});
        impl_->next_sequence = impl_->next_sequence == std::numeric_limits<std::uint64_t>::max()
                                   ? 0U
                                   : impl_->next_sequence + 1U;
    }
    return packets;
}

std::string NativeUdpSocketTransport::last_error() const {
    if (!impl_) return "native UDP transport is not open";
    std::lock_guard lock(impl_->mutex);
    return impl_->error;
}

std::uint16_t NativeUdpSocketTransport::bound_port() const noexcept {
    return impl_ ? impl_->bound_port : 0U;
}

} // namespace vanta::net
