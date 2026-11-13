#pragma once

#include <cstdint>
#include <string_view>

namespace vanta::language {

// Package-facing runtime identifiers. These select an adapter; they do not
// grant a language runtime World or timeline authority.
enum class RuntimeLanguage : std::uint8_t { cpp, rust, csharp, python };

[[nodiscard]] const char* to_string(RuntimeLanguage language) noexcept;
[[nodiscard]] bool parse_runtime_language(std::string_view text, RuntimeLanguage& language) noexcept;

} // namespace vanta::language
