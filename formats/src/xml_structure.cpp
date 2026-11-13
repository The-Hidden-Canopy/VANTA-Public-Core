#include "vanta/formats/xml_structure.hpp"

namespace vanta::formats {
namespace {
bool whitespace(char value) noexcept { return value == ' ' || value == '\t' || value == '\r' || value == '\n'; }

bool name_start(char value) noexcept {
    return (value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z') || value == '_';
}
bool name_character(char value) noexcept {
    return name_start(value) || (value >= '0' && value <= '9') || value == '-' || value == '.';
}

class XmlScanner {
public:
    explicit XmlScanner(std::string_view text, std::size_t max_attributes) : text_(text), max_attributes_(max_attributes) {}

    bool next(XmlToken& token, bool& done, std::string& error) {
        token = {};
        done = false;
        while (true) {
            while (offset_ < text_.size() && whitespace(text_[offset_])) ++offset_;
            if (offset_ >= text_.size()) {
                done = true;
                return true;
            }
            if (text_[offset_] != '<') {
                const std::size_t next_tag = text_.find('<', offset_);
                const std::string_view text = text_.substr(offset_, next_tag == std::string_view::npos
                                                                     ? text_.size() - offset_
                                                                     : next_tag - offset_);
                for (const char value : text) {
                    if (!whitespace(value)) return fail(error, "XML contains non-whitespace text");
                }
                if (next_tag == std::string_view::npos) {
                    offset_ = text_.size();
                    continue;
                }
                offset_ = next_tag;
            }
            if (text_.substr(offset_, 4U) == "<!--") {
                const std::size_t end = text_.find("-->", offset_ + 4U);
                if (end == std::string_view::npos) return fail(error, "XML comment is unterminated");
                if (text_.substr(offset_ + 4U, end - offset_ - 4U).find("--") != std::string_view::npos)
                    return fail(error, "XML comment contains a double hyphen");
                offset_ = end + 3U;
                continue;
            }
            if (text_.substr(offset_, 2U) == "<?") {
                const std::size_t end = text_.find("?>", offset_ + 2U);
                if (end == std::string_view::npos) return fail(error, "XML processing instruction is unterminated");
                offset_ = end + 2U;
                continue;
            }
            if (text_.substr(offset_, 2U) == "<!") return fail(error, "XML declarations are not admitted");
            return parse_tag(token, done, error);
        }
    }

private:
    bool fail(std::string& error, std::string message) {
        error = std::move(message);
        return false;
    }

    bool parse_tag(XmlToken& token, bool& done, std::string& error) {
        done = false;
        ++offset_;
        if (offset_ >= text_.size()) return fail(error, "XML tag is truncated");
        if (text_[offset_] == '/') {
            token.closing = true;
            ++offset_;
        }
        if (offset_ >= text_.size() || !name_start(text_[offset_])) return fail(error, "XML name start is invalid");
        const std::size_t name_begin = offset_;
        while (offset_ < text_.size() && name_character(text_[offset_])) ++offset_;
        if (name_begin == offset_) return fail(error, "XML tag has no name");
        token.name = std::string(text_.substr(name_begin, offset_ - name_begin));
        if (token.closing) {
            while (offset_ < text_.size() && whitespace(text_[offset_])) ++offset_;
            if (offset_ >= text_.size() || text_[offset_] != '>') return fail(error, "XML closing tag is malformed");
            ++offset_;
            return true;
        }
        while (true) {
            const std::size_t before_space = offset_;
            while (offset_ < text_.size() && whitespace(text_[offset_])) ++offset_;
            if (offset_ >= text_.size()) return fail(error, "XML opening tag is truncated");
            if (text_[offset_] == '>') {
                ++offset_;
                return true;
            }
            if (text_[offset_] == '/') {
                ++offset_;
                if (offset_ >= text_.size() || text_[offset_] != '>') return fail(error, "XML self-closing tag is malformed");
                ++offset_;
                token.self_closing = true;
                return true;
            }
            if (before_space == offset_ || !name_start(text_[offset_]))
                return fail(error, "XML attribute needs whitespace and a valid name");
            const std::size_t key_begin = offset_;
            while (offset_ < text_.size() && name_character(text_[offset_])) ++offset_;
            if (key_begin == offset_) return fail(error, "XML attribute name is malformed");
            std::string key(text_.substr(key_begin, offset_ - key_begin));
            while (offset_ < text_.size() && whitespace(text_[offset_])) ++offset_;
            if (offset_ >= text_.size() || text_[offset_] != '=') return fail(error, "XML attribute has no equals sign");
            ++offset_;
            while (offset_ < text_.size() && whitespace(text_[offset_])) ++offset_;
            if (offset_ >= text_.size() || (text_[offset_] != '"' && text_[offset_] != '\'')) {
                return fail(error, "XML attribute is not quoted");
            }
            const char quote = text_[offset_++];
            const std::size_t value_begin = offset_;
            while (offset_ < text_.size() && text_[offset_] != quote) ++offset_;
            if (offset_ >= text_.size()) return fail(error, "XML attribute quote is unterminated");
            std::string value(text_.substr(value_begin, offset_ - value_begin));
            ++offset_;
            if (value.find_first_of("<&") != std::string::npos)
                return fail(error, "XML attribute entities and markup are not supported");
            for (const auto& existing : token.attributes) {
                if (existing.first == key) return fail(error, "XML attribute is duplicated: " + key);
            }
            if (token.attributes.size() >= max_attributes_) return fail(error, "XML attribute bound is exceeded");
            token.attributes.emplace_back(std::move(key), std::move(value));
        }
    }

    std::string_view text_{};
    std::size_t offset_{0U};
    std::size_t max_attributes_{64U};
};

} // namespace

std::optional<std::vector<XmlToken>> parse_xml_structure(
    std::string_view text, const XmlStructureLimits& limits, std::string& error) {
    error.clear();
    const auto fail = [&](const char* message) -> std::optional<std::vector<XmlToken>> {
        error = message; return std::nullopt;
    };
    if (text.size() > limits.max_document_bytes) return fail("XML document byte limit exceeded");
    for (const unsigned char c : text) {
        if (c >= 127 || (c < 32 && !whitespace(static_cast<char>(c))))
            return fail("XML subset requires printable ASCII or XML whitespace");
    }
    XmlScanner scanner(text, limits.max_attributes);
    std::vector<XmlToken> tokens;
    std::vector<std::string> stack;
    bool root_seen = false;
    while (true) {
        XmlToken token;
        bool done = false;
        if (!scanner.next(token, done, error)) return std::nullopt;
        if (done) break;
        if (tokens.size() >= limits.max_tokens) return fail("XML token limit exceeded");
        if (token.closing) {
            if (stack.empty() || stack.back() != token.name) return fail("XML closing tag mismatch");
            stack.pop_back();
        } else {
            if (stack.empty()) {
                if (root_seen) return fail("XML has more than one root");
                root_seen = true;
            }
            if (stack.size() >= limits.max_depth) return fail("XML nesting limit exceeded");
            if (!token.self_closing) stack.push_back(token.name);
        }
        tokens.push_back(std::move(token));
    }
    if (!root_seen || !stack.empty()) return fail("XML root is absent or unclosed");
    return tokens;
}
} // namespace vanta::formats
