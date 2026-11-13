#pragma once

#include "vanta/input/mapping.hpp"

#include <filesystem>
#include <optional>

namespace vanta::input {

struct BindingAddress { std::string context{}; std::size_t binding{0}; };
struct BindingConflict { BindingAddress address{}; std::string action{}; bool shadowed{false}; };

[[nodiscard]] std::vector<BindingConflict> binding_conflicts(
    const UserProfile& profile, const BindingAddress& target, const ActionBinding& replacement);
// Rejects ambiguous bindings within a context. Conflicts in other contexts
// remain explicitly visible through binding_conflicts and context priority.
[[nodiscard]] bool rebind(UserProfile& profile, const BindingAddress& target,
                          ActionBinding replacement, std::string* error = nullptr);

class RebindCapture {
public:
    [[nodiscard]] bool begin(const UserProfile& profile, BindingAddress target, std::string* error = nullptr);
    // Captures a normalized button or a deliberate controller-axis movement.
    // Escape and focus loss cancel. Repeats and noise are ignored.
    [[nodiscard]] std::optional<ActionBinding> observe(const platform::InputEvent& event);
    void cancel() noexcept { target_.reset(); }
    [[nodiscard]] bool active() const noexcept { return target_.has_value(); }
    [[nodiscard]] const std::optional<BindingAddress>& target() const noexcept { return target_; }
private:
    std::optional<BindingAddress> target_{};
    ActionBinding original_{};
};

[[nodiscard]] std::optional<std::string> serialize_profile(const UserProfile& profile, std::string* error = nullptr);
[[nodiscard]] std::optional<UserProfile> parse_profile(std::string_view text, std::string* error = nullptr);
[[nodiscard]] std::optional<UserProfile> load_profile(const std::filesystem::path& path, std::string* error = nullptr);
enum class ProfileWriteMode : std::uint8_t { replace, create_only };
[[nodiscard]] bool save_profile(const std::filesystem::path& path, const UserProfile& profile,
                                std::string* error = nullptr, ProfileWriteMode mode = ProfileWriteMode::replace);

} // namespace vanta::input
