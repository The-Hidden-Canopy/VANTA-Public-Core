#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vanta::project::json {

// A small, strict JSON (RFC 8259) document model. Numbers keep their exact
// source text so 64-bit integers (seeds, ticks, revisions) never pass through
// a double. Object member order is preserved and duplicate keys are rejected.
class Value {
public:
    enum class Kind : std::uint8_t {
        null,
        boolean,
        number,
        string,
        array,
        object,
    };

    using Member = std::pair<std::string, Value>;

    Value() = default;

    [[nodiscard]] static Value null_value() { return {}; }
    [[nodiscard]] static Value boolean(bool value);
    [[nodiscard]] static Value string(std::string value);
    [[nodiscard]] static Value array();
    [[nodiscard]] static Value object();
    [[nodiscard]] static Value number_text(std::string text);
    [[nodiscard]] static Value integer(std::uint64_t value);
    // Fails (nullopt) for non-finite values, which JSON cannot represent.
    [[nodiscard]] static std::optional<Value> real(float value);

    [[nodiscard]] Kind kind() const noexcept { return kind_; }
    [[nodiscard]] bool is(Kind kind) const noexcept { return kind_ == kind; }

    [[nodiscard]] std::optional<bool> as_bool() const;
    [[nodiscard]] std::optional<std::uint64_t> as_uint64() const;
    [[nodiscard]] std::optional<std::uint32_t> as_uint32() const;
    // Exact shortest round-trip parse of the number text; rejects values that
    // overflow float.
    [[nodiscard]] std::optional<float> as_float() const;
    [[nodiscard]] const std::string* as_string() const noexcept;
    // The exact number text as parsed or produced; nullptr for non-numbers.
    [[nodiscard]] const std::string* as_number_text() const noexcept;
    [[nodiscard]] const std::vector<Value>* as_array() const noexcept;
    [[nodiscard]] const std::vector<Member>* as_object() const noexcept;

    // Object access; nullptr when this is not an object or the key is absent.
    [[nodiscard]] const Value* find(std::string_view key) const noexcept;

    // Builders. push_back requires an array; set requires an object and
    // replaces an existing member of the same key.
    void push_back(Value value);
    void set(std::string key, Value value);
    // Removes an object member when present. Other value kinds are unchanged.
    bool erase(std::string_view key) noexcept;

private:
    Kind kind_{Kind::null};
    bool boolean_{false};
    std::string text_{};
    std::vector<Value> array_{};
    std::vector<Member> object_{};
};

struct ParseResult {
    std::optional<Value> value{};
    std::string error{};
    std::size_t offset{0};

    [[nodiscard]] bool parsed() const noexcept { return value.has_value(); }
};

inline constexpr std::size_t kMaxDepth = 64;

[[nodiscard]] ParseResult parse(std::string_view text);

// Deterministic, pretty-printed output with two-space indentation. Arrays of
// scalars are written on one line.
[[nodiscard]] std::string write(const Value& value);

} // namespace vanta::project::json
