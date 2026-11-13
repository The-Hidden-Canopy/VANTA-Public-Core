#include "vanta/project/json.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <system_error>

namespace vanta::project::json {

Value Value::boolean(bool value) {
    Value result;
    result.kind_ = Kind::boolean;
    result.boolean_ = value;
    return result;
}

Value Value::string(std::string value) {
    Value result;
    result.kind_ = Kind::string;
    result.text_ = std::move(value);
    return result;
}

Value Value::array() {
    Value result;
    result.kind_ = Kind::array;
    return result;
}

Value Value::object() {
    Value result;
    result.kind_ = Kind::object;
    return result;
}

Value Value::number_text(std::string text) {
    Value result;
    result.kind_ = Kind::number;
    result.text_ = std::move(text);
    return result;
}

Value Value::integer(std::uint64_t value) {
    return number_text(std::to_string(value));
}

std::optional<Value> Value::real(float value) {
    if (!std::isfinite(value)) {
        return std::nullopt;
    }
    std::array<char, 64> buffer{};
    const auto [end, error] = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    if (error != std::errc{}) {
        return std::nullopt;
    }
    return number_text(std::string(buffer.data(), end));
}

std::optional<bool> Value::as_bool() const {
    if (kind_ != Kind::boolean) return std::nullopt;
    return boolean_;
}

std::optional<std::uint64_t> Value::as_uint64() const {
    if (kind_ != Kind::number || text_.empty() || text_.front() == '-') return std::nullopt;
    std::uint64_t value = 0;
    const char* first = text_.data();
    const char* last = text_.data() + text_.size();
    const auto [end, error] = std::from_chars(first, last, value);
    if (error != std::errc{} || end != last) return std::nullopt;
    return value;
}

std::optional<std::uint32_t> Value::as_uint32() const {
    const auto value = as_uint64();
    if (!value.has_value() || *value > std::numeric_limits<std::uint32_t>::max()) return std::nullopt;
    return static_cast<std::uint32_t>(*value);
}

std::optional<float> Value::as_float() const {
    if (kind_ != Kind::number) return std::nullopt;
    float value = 0.0F;
    const char* first = text_.data();
    const char* last = text_.data() + text_.size();
    const auto [end, error] = std::from_chars(first, last, value);
    if (error != std::errc{} || end != last || !std::isfinite(value)) return std::nullopt;
    return value;
}

const std::string* Value::as_string() const noexcept {
    return kind_ == Kind::string ? &text_ : nullptr;
}

const std::string* Value::as_number_text() const noexcept {
    return kind_ == Kind::number ? &text_ : nullptr;
}

const std::vector<Value>* Value::as_array() const noexcept {
    return kind_ == Kind::array ? &array_ : nullptr;
}

const std::vector<Value::Member>* Value::as_object() const noexcept {
    return kind_ == Kind::object ? &object_ : nullptr;
}

const Value* Value::find(std::string_view key) const noexcept {
    if (kind_ != Kind::object) return nullptr;
    for (const Member& member : object_) {
        if (member.first == key) return &member.second;
    }
    return nullptr;
}

void Value::push_back(Value value) {
    if (kind_ == Kind::array) {
        array_.push_back(std::move(value));
    }
}

void Value::set(std::string key, Value value) {
    if (kind_ != Kind::object) return;
    for (Member& member : object_) {
        if (member.first == key) {
            member.second = std::move(value);
            return;
        }
    }
    object_.emplace_back(std::move(key), std::move(value));
}

bool Value::erase(std::string_view key) noexcept {
    if (kind_ != Kind::object) return false;
    const auto found = std::find_if(object_.begin(), object_.end(), [key](const Member& member) {
        return member.first == key;
    });
    if (found == object_.end()) return false;
    object_.erase(found);
    return true;
}

namespace {

class Parser {
public:
    explicit Parser(std::string_view text) : text_(text) {}

    ParseResult run() {
        skip_whitespace();
        std::optional<Value> value = parse_value(0);
        if (!value.has_value()) {
            return {std::nullopt, error_, position_};
        }
        skip_whitespace();
        if (position_ != text_.size()) {
            return {std::nullopt, "unexpected trailing characters", position_};
        }
        return {std::move(value), {}, position_};
    }

private:
    std::optional<Value> fail(std::string message) {
        if (error_.empty()) error_ = std::move(message);
        return std::nullopt;
    }

    [[nodiscard]] bool at_end() const noexcept { return position_ >= text_.size(); }
    [[nodiscard]] char peek() const noexcept { return at_end() ? '\0' : text_[position_]; }

    void skip_whitespace() noexcept {
        while (!at_end()) {
            const char character = text_[position_];
            if (character != ' ' && character != '\t' && character != '\n' && character != '\r') break;
            ++position_;
        }
    }

    bool consume_literal(std::string_view literal) {
        if (text_.substr(position_, literal.size()) != literal) return false;
        position_ += literal.size();
        return true;
    }

    std::optional<Value> parse_value(std::size_t depth) {
        if (depth > kMaxDepth) return fail("document nesting exceeds the maximum depth");
        switch (peek()) {
        case '{':
            return parse_object(depth);
        case '[':
            return parse_array(depth);
        case '"': {
            auto text = parse_string();
            if (!text.has_value()) return std::nullopt;
            return Value::string(std::move(*text));
        }
        case 't':
            if (consume_literal("true")) return Value::boolean(true);
            return fail("invalid literal");
        case 'f':
            if (consume_literal("false")) return Value::boolean(false);
            return fail("invalid literal");
        case 'n':
            if (consume_literal("null")) return Value::null_value();
            return fail("invalid literal");
        default:
            return parse_number();
        }
    }

    std::optional<Value> parse_object(std::size_t depth) {
        ++position_;
        Value object = Value::object();
        skip_whitespace();
        if (peek() == '}') {
            ++position_;
            return object;
        }
        while (true) {
            skip_whitespace();
            if (peek() != '"') return fail("object key must be a string");
            auto key = parse_string();
            if (!key.has_value()) return std::nullopt;
            if (object.find(*key) != nullptr) return fail("duplicate object key: " + *key);
            skip_whitespace();
            if (peek() != ':') return fail("expected ':' after object key");
            ++position_;
            skip_whitespace();
            auto value = parse_value(depth + 1);
            if (!value.has_value()) return std::nullopt;
            object.set(std::move(*key), std::move(*value));
            skip_whitespace();
            if (peek() == ',') {
                ++position_;
                continue;
            }
            if (peek() == '}') {
                ++position_;
                return object;
            }
            return fail("expected ',' or '}' in object");
        }
    }

    std::optional<Value> parse_array(std::size_t depth) {
        ++position_;
        Value array = Value::array();
        skip_whitespace();
        if (peek() == ']') {
            ++position_;
            return array;
        }
        while (true) {
            skip_whitespace();
            auto value = parse_value(depth + 1);
            if (!value.has_value()) return std::nullopt;
            array.push_back(std::move(*value));
            skip_whitespace();
            if (peek() == ',') {
                ++position_;
                continue;
            }
            if (peek() == ']') {
                ++position_;
                return array;
            }
            return fail("expected ',' or ']' in array");
        }
    }

    std::optional<std::uint32_t> parse_hex4() {
        if (position_ + 4U > text_.size()) return std::nullopt;
        std::uint32_t value = 0;
        for (std::size_t index = 0; index < 4U; ++index) {
            const char character = text_[position_ + index];
            value <<= 4U;
            if (character >= '0' && character <= '9') {
                value |= static_cast<std::uint32_t>(character - '0');
            } else if (character >= 'a' && character <= 'f') {
                value |= static_cast<std::uint32_t>(character - 'a' + 10);
            } else if (character >= 'A' && character <= 'F') {
                value |= static_cast<std::uint32_t>(character - 'A' + 10);
            } else {
                return std::nullopt;
            }
        }
        position_ += 4U;
        return value;
    }

    static void append_utf8(std::string& output, std::uint32_t code_point) {
        if (code_point < 0x80U) {
            output.push_back(static_cast<char>(code_point));
        } else if (code_point < 0x800U) {
            output.push_back(static_cast<char>(0xC0U | (code_point >> 6U)));
            output.push_back(static_cast<char>(0x80U | (code_point & 0x3FU)));
        } else if (code_point < 0x10000U) {
            output.push_back(static_cast<char>(0xE0U | (code_point >> 12U)));
            output.push_back(static_cast<char>(0x80U | ((code_point >> 6U) & 0x3FU)));
            output.push_back(static_cast<char>(0x80U | (code_point & 0x3FU)));
        } else {
            output.push_back(static_cast<char>(0xF0U | (code_point >> 18U)));
            output.push_back(static_cast<char>(0x80U | ((code_point >> 12U) & 0x3FU)));
            output.push_back(static_cast<char>(0x80U | ((code_point >> 6U) & 0x3FU)));
            output.push_back(static_cast<char>(0x80U | (code_point & 0x3FU)));
        }
    }

    std::optional<std::string> parse_string() {
        ++position_;
        std::string output;
        while (true) {
            if (at_end()) {
                (void)fail("unterminated string");
                return std::nullopt;
            }
            const char character = text_[position_++];
            if (character == '"') return output;
            if (static_cast<unsigned char>(character) < 0x20U) {
                (void)fail("unescaped control character in string");
                return std::nullopt;
            }
            if (character != '\\') {
                const auto lead = static_cast<unsigned char>(character);
                if (lead < 0x80U) {
                    output.push_back(character);
                    continue;
                }
                const std::size_t start = position_ - 1U;
                const std::size_t trailing = lead >= 0xC2U && lead <= 0xDFU ? 1U :
                    lead >= 0xE0U && lead <= 0xEFU ? 2U : lead >= 0xF0U && lead <= 0xF4U ? 3U : 0U;
                if (trailing == 0U || trailing > text_.size() - position_) {
                    (void)fail("invalid UTF-8 string");
                    return std::nullopt;
                }
                std::uint32_t code_point = lead & (trailing == 1U ? 0x1FU : trailing == 2U ? 0x0FU : 0x07U);
                for (std::size_t index = 0; index < trailing; ++index) {
                    const auto continuation = static_cast<unsigned char>(text_[position_++]);
                    if ((continuation & 0xC0U) != 0x80U) {
                        (void)fail("invalid UTF-8 continuation");
                        return std::nullopt;
                    }
                    code_point = (code_point << 6U) | (continuation & 0x3FU);
                }
                const std::uint32_t minimum = trailing == 1U ? 0x80U : trailing == 2U ? 0x800U : 0x10000U;
                if (code_point < minimum || code_point > 0x10FFFFU ||
                    (code_point >= 0xD800U && code_point <= 0xDFFFU)) {
                    (void)fail("invalid UTF-8 code point");
                    return std::nullopt;
                }
                output.append(text_.substr(start, trailing + 1U));
                continue;
            }
            if (at_end()) {
                (void)fail("unterminated escape");
                return std::nullopt;
            }
            const char escape = text_[position_++];
            switch (escape) {
            case '"':
                output.push_back('"');
                break;
            case '\\':
                output.push_back('\\');
                break;
            case '/':
                output.push_back('/');
                break;
            case 'b':
                output.push_back('\b');
                break;
            case 'f':
                output.push_back('\f');
                break;
            case 'n':
                output.push_back('\n');
                break;
            case 'r':
                output.push_back('\r');
                break;
            case 't':
                output.push_back('\t');
                break;
            case 'u': {
                auto code_point = parse_hex4();
                if (!code_point.has_value()) {
                    (void)fail("invalid unicode escape");
                    return std::nullopt;
                }
                if (*code_point >= 0xD800U && *code_point <= 0xDBFFU) {
                    if (!consume_literal("\\u")) {
                        (void)fail("unpaired high surrogate");
                        return std::nullopt;
                    }
                    const auto low = parse_hex4();
                    if (!low.has_value() || *low < 0xDC00U || *low > 0xDFFFU) {
                        (void)fail("invalid low surrogate");
                        return std::nullopt;
                    }
                    *code_point = 0x10000U + ((*code_point - 0xD800U) << 10U) + (*low - 0xDC00U);
                } else if (*code_point >= 0xDC00U && *code_point <= 0xDFFFU) {
                    (void)fail("unpaired low surrogate");
                    return std::nullopt;
                }
                append_utf8(output, *code_point);
                break;
            }
            default:
                (void)fail("invalid escape sequence");
                return std::nullopt;
            }
        }
    }

    [[nodiscard]] static bool is_digit(char character) noexcept { return character >= '0' && character <= '9'; }

    std::optional<Value> parse_number() {
        const std::size_t start = position_;
        if (peek() == '-') ++position_;
        if (peek() == '0') {
            ++position_;
        } else if (is_digit(peek())) {
            while (is_digit(peek())) ++position_;
        } else {
            return fail("invalid value");
        }
        if (peek() == '.') {
            ++position_;
            if (!is_digit(peek())) return fail("invalid number fraction");
            while (is_digit(peek())) ++position_;
        }
        if (peek() == 'e' || peek() == 'E') {
            ++position_;
            if (peek() == '+' || peek() == '-') ++position_;
            if (!is_digit(peek())) return fail("invalid number exponent");
            while (is_digit(peek())) ++position_;
        }
        return Value::number_text(std::string(text_.substr(start, position_ - start)));
    }

    std::string_view text_;
    std::size_t position_{0};
    std::string error_{};
};

void write_string(std::string& output, const std::string& text) {
    output.push_back('"');
    for (const char character : text) {
        switch (character) {
        case '"':
            output += "\\\"";
            break;
        case '\\':
            output += "\\\\";
            break;
        case '\n':
            output += "\\n";
            break;
        case '\r':
            output += "\\r";
            break;
        case '\t':
            output += "\\t";
            break;
        case '\b':
            output += "\\b";
            break;
        case '\f':
            output += "\\f";
            break;
        default:
            if (static_cast<unsigned char>(character) < 0x20U) {
                constexpr const char* hex = "0123456789abcdef";
                const auto byte = static_cast<unsigned char>(character);
                output += "\\u00";
                output.push_back(hex[byte >> 4U]);
                output.push_back(hex[byte & 0x0FU]);
            } else {
                output.push_back(character);
            }
            break;
        }
    }
    output.push_back('"');
}

[[nodiscard]] bool is_scalar(const Value& value) noexcept {
    return !value.is(Value::Kind::array) && !value.is(Value::Kind::object);
}

void write_value(std::string& output, const Value& value, std::size_t indent) {
    const auto newline = [&output](std::size_t level) {
        output.push_back('\n');
        output.append(level * 2U, ' ');
    };
    switch (value.kind()) {
    case Value::Kind::null:
        output += "null";
        return;
    case Value::Kind::boolean:
        output += value.as_bool().value_or(false) ? "true" : "false";
        return;
    case Value::Kind::number:
        // Number text is parser-validated or produced by integer()/real(), so
        // it is always valid JSON.
        output += *value.as_number_text();
        return;
    case Value::Kind::string:
        write_string(output, *value.as_string());
        return;
    case Value::Kind::array: {
        const auto& items = *value.as_array();
        if (items.empty()) {
            output += "[]";
            return;
        }
        bool scalars = true;
        for (const Value& item : items) scalars = scalars && is_scalar(item);
        output.push_back('[');
        for (std::size_t index = 0; index < items.size(); ++index) {
            if (index != 0) output.push_back(',');
            if (scalars) {
                if (index != 0) output.push_back(' ');
            } else {
                newline(indent + 1U);
            }
            write_value(output, items[index], indent + 1U);
        }
        if (!scalars) newline(indent);
        output.push_back(']');
        return;
    }
    case Value::Kind::object: {
        const auto& members = *value.as_object();
        if (members.empty()) {
            output += "{}";
            return;
        }
        output.push_back('{');
        for (std::size_t index = 0; index < members.size(); ++index) {
            if (index != 0) output.push_back(',');
            newline(indent + 1U);
            write_string(output, members[index].first);
            output += ": ";
            write_value(output, members[index].second, indent + 1U);
        }
        newline(indent);
        output.push_back('}');
        return;
    }
    }
}

} // namespace

ParseResult parse(std::string_view text) {
    return Parser(text).run();
}

std::string write(const Value& value) {
    std::string output;
    write_value(output, value, 0);
    output.push_back('\n');
    return output;
}

} // namespace vanta::project::json
