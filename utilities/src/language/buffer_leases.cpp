#include "vanta/language/buffer_leases.hpp"

namespace vanta::language {

BufferLeaseView BufferLeaseRegistry::view(std::uint64_t handle) const noexcept {
    const std::lock_guard lock(mutex_);
    const auto found = entries_.find(handle);
    if (found == entries_.end()) return {};
    return {std::span<const std::uint8_t>{found->second.bytes.data(), found->second.bytes.size()}, found->second.metadata};
}

bool BufferLeaseRegistry::release(std::uint64_t handle) noexcept {
    const std::lock_guard lock(mutex_);
    return entries_.erase(handle) == 1U;
}

std::size_t BufferLeaseRegistry::size() const noexcept {
    const std::lock_guard lock(mutex_);
    return entries_.size();
}

} // namespace vanta::language
