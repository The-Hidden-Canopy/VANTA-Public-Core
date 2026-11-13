#include "vanta/xio/usd_layer.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <sstream>

namespace vanta::xio {

namespace {

struct ParseError {
    std::string message;
    std::size_t pos;
};

bool ident_start(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; }
bool ident_char(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

class Parser {
public:
    Parser(std::string_view t, const UsdParseLimits& l) : text_(t), lim_(l) {}

    UsdLayer run(const std::string& identifier) {
        UsdLayer layer;
        layer.identifier = identifier;
        std::uint64_t h = 0xcbf29ce484222325ULL;
        for (const unsigned char c : text_) { h ^= c; h *= 0x100000001b3ULL; }
        layer.digest = h;
        const std::size_t eol = text_.find('\n');
        auto header = text_.substr(0, eol);
        while (!header.empty() && (header.back() == '\r' || header.back() == ' ' || header.back() == '\t')) header.remove_suffix(1);
        if (header != "#usda 1.0") fail("not a USDA 1.0 layer: unsupported or missing header", 0);
        pos_ = eol == std::string_view::npos ? text_.size() : eol + 1;
        skip();
        if (peek() == '(') layer_metadata(layer);
        skip();
        while (pos_ < text_.size()) {
            layer.root_prims.push_back(prim_spec(0));
            skip();
        }
        layer.prim_count = prims_;
        return layer;
    }

    [[noreturn]] void fail(const std::string& m, std::size_t at) const { throw ParseError{m, at}; }
    [[noreturn]] void fail(const std::string& m) const { throw ParseError{m, pos_}; }

private:
    std::string_view text_;
    const UsdParseLimits& lim_;
    std::size_t pos_{0};
    std::size_t prims_{0};
    std::size_t items_{0};

    char peek(std::size_t off = 0) const { return pos_ + off < text_.size() ? text_[pos_ + off] : '\0'; }
    bool eof() const { return pos_ >= text_.size(); }

    void skip() {
        for (;;) {
            while (pos_ < text_.size() && std::isspace(static_cast<unsigned char>(text_[pos_]))) ++pos_;
            if (pos_ < text_.size() && text_[pos_] == '#') {
                while (pos_ < text_.size() && text_[pos_] != '\n') ++pos_;
                continue;
            }
            return;
        }
    }
    void expect(char c) {
        skip();
        if (peek() != c) fail(std::string("expected '") + c + "'");
        ++pos_;
    }
    bool accept(char c) {
        skip();
        if (peek() == c) { ++pos_; return true; }
        return false;
    }
    std::string identifier() {
        skip();
        if (!ident_start(peek())) fail("expected an identifier");
        const std::size_t s = pos_;
        while (ident_char(peek())) ++pos_;
        return std::string(text_.substr(s, pos_ - s));
    }
    // namespaced property name: a:b:c
    std::string property_name() {
        skip();
        if (!ident_start(peek())) fail("expected a property name");
        const std::size_t s = pos_;
        while (ident_char(peek()) || (peek() == ':' && ident_start(peek(1)))) ++pos_;
        return std::string(text_.substr(s, pos_ - s));
    }
    bool peek_word(const char* w) {
        skip();
        const std::size_t n = std::strlen(w);
        return text_.substr(pos_, n) == w && !ident_char(peek(n)) ;
    }
    bool accept_word(const char* w) {
        if (!peek_word(w)) return false;
        pos_ += std::strlen(w);
        return true;
    }

    // ---- values --------------------------------------------------------------------------------

    std::string string_literal() {
        skip();
        const char q = peek();
        if (q != '"' && q != '\'') fail("expected a string");
        std::string out;
        const bool triple = peek(1) == q && peek(2) == q;
        pos_ += triple ? 3 : 1;
        for (;;) {
            if (eof()) fail("unterminated string");
            const char c = text_[pos_];
            if (triple) {
                if (c == q && peek(1) == q && peek(2) == q) { pos_ += 3; break; }
            } else {
                if (c == q) { ++pos_; break; }
                if (c == '\n') fail("newline in a single-quoted string");
            }
            if (c == '\\' && pos_ + 1 < text_.size()) {
                const char n = text_[pos_ + 1];
                out.push_back(n == 'n' ? '\n' : (n == 't' ? '\t' : n));
                pos_ += 2;
                continue;
            }
            out.push_back(c);
            ++pos_;
            if (out.size() > lim_.max_bytes) fail("string exceeds the layer limit");
        }
        return out;
    }
    std::string asset_literal() {
        skip();
        if (peek() != '@') fail("expected an asset path");
        const bool triple = peek(1) == '@' && peek(2) == '@';
        pos_ += triple ? 3 : 1;
        const std::size_t s = pos_;
        for (;;) {
            if (eof()) fail("unterminated asset path");
            if (triple ? (text_.substr(pos_, 3) == "@@@") : text_[pos_] == '@') break;
            if (text_[pos_] == '\n' && !triple) fail("newline in an asset path");
            ++pos_;
        }
        std::string out(text_.substr(s, pos_ - s));
        pos_ += triple ? 3 : 1;
        return out;
    }
    std::string path_literal() {
        skip();
        if (peek() != '<') fail("expected a path");
        ++pos_;
        const std::size_t s = pos_;
        while (!eof() && text_[pos_] != '>' && text_[pos_] != '\n') ++pos_;
        if (peek() != '>') fail("unterminated path");
        std::string out(text_.substr(s, pos_ - s));
        ++pos_;
        return out;
    }

    void count_item() {
        if (++items_ > lim_.max_value_items) fail("value element budget exceeded");
    }

    UsdVal value(std::size_t depth = 0) {
        if (depth > 16) fail("value nesting is too deep");
        skip();
        UsdVal v;
        const std::size_t start = pos_;
        const char c = peek();
        if (c == '(' || c == '[') {
            const char close = c == '(' ? ')' : ']';
            ++pos_;
            v.kind = c == '(' ? UsdVal::Kind::tuple : UsdVal::Kind::array;
            skip();
            while (peek() != close) {
                if (eof()) fail("unterminated tuple or array");
                count_item();
                v.items.push_back(value(depth + 1));
                skip();
                if (peek() == ',') { ++pos_; skip(); }
                else if (peek() != close) fail("expected ',' or closing bracket");
            }
            ++pos_;
        } else if (c == '{') {
            ++pos_;
            v.kind = UsdVal::Kind::dict;
            skip();
            while (peek() != '}') {
                if (eof()) fail("unterminated dictionary");
                // entry: [type] key = value
                std::string a = peek() == '"' ? string_literal() : identifier();
                std::string key = a;
                skip();
                if (peek() != '=' && peek() != ':') {
                    // 'type key'
                    skip();
                    if (peek() == '[') { expect('['); expect(']'); }
                    key = peek() == '"' ? string_literal() : property_name();
                }
                skip();
                if (peek() == ':' ) {
                    // time-keyed dictionary entry (timeSamples): the key is a number
                    ++pos_;
                } else {
                    expect('=');
                }
                count_item();
                v.dict.emplace_back(key, value(depth + 1));
                skip();
                if (peek() == ';' || peek() == ',') ++pos_;
                skip();
            }
            ++pos_;
        } else if (c == '"' || c == '\'') {
            v.kind = UsdVal::Kind::string;
            v.text = string_literal();
        } else if (c == '@') {
            v.kind = UsdVal::Kind::asset;
            v.text = asset_literal();
        } else if (c == '<') {
            v.kind = UsdVal::Kind::path;
            v.text = path_literal();
        } else if (c == '-' || c == '+' || c == '.' || std::isdigit(static_cast<unsigned char>(c))) {
            char* end = nullptr;
            const std::string rest(text_.substr(pos_, std::min<std::size_t>(64, text_.size() - pos_)));
            if (rest.compare(0, 4, "-inf") == 0) { v.num = -INFINITY; pos_ += 4; }
            else if (rest.compare(0, 4, "+inf") == 0) { v.num = INFINITY; pos_ += 4; }
            else {
                v.num = std::strtod(rest.c_str(), &end);
                if (end == rest.c_str()) fail("malformed number");
                pos_ += static_cast<std::size_t>(end - rest.c_str());
            }
            v.kind = UsdVal::Kind::number;
        } else if (ident_start(c)) {
            const std::string w = identifier();
            if (w == "None") v.kind = UsdVal::Kind::none;
            else if (w == "inf") { v.kind = UsdVal::Kind::number; v.num = INFINITY; }
            else if (w == "nan") { v.kind = UsdVal::Kind::number; v.num = std::nan(""); }
            else if (w == "true") { v.kind = UsdVal::Kind::number; v.num = 1; v.text = "true"; }
            else if (w == "false") { v.kind = UsdVal::Kind::number; v.num = 0; v.text = "false"; }
            else { v.kind = UsdVal::Kind::token; v.text = w; }
        } else {
            fail("unexpected character in a value");
        }
        v.raw = std::string(text_.substr(start, pos_ - start));
        return v;
    }

    // ---- arcs and list ops -----------------------------------------------------------------------

    UsdArc one_arc() {
        UsdArc a;
        skip();
        if (peek() == '@') a.asset_path = asset_literal();
        skip();
        if (peek() == '<') a.prim_path = path_literal();
        skip();
        if (peek() == '(') {
            ++pos_;
            skip();
            while (peek() != ')') {
                if (eof()) fail("unterminated layer offset block");
                const std::string key = identifier();
                expect('=');
                const UsdVal v = value();
                if (v.kind == UsdVal::Kind::number) {
                    if (key == "offset") a.layer_offset = v.num;
                    else if (key == "scale") a.layer_scale = v.num;
                }
                skip();
                if (peek() == ';' || peek() == ',') ++pos_;
                skip();
            }
            ++pos_;
        }
        if (!std::isfinite(a.layer_offset) || !std::isfinite(a.layer_scale) || a.layer_scale == 0.0) fail("layer offset/scale must be finite and non-zero");
        return a;
    }
    std::vector<UsdArc> arc_list() {
        std::vector<UsdArc> out;
        skip();
        if (peek() == '[') {
            ++pos_;
            skip();
            while (peek() != ']') {
                if (eof()) fail("unterminated arc list");
                out.push_back(one_arc());
                count_item();
                skip();
                if (peek() == ',') ++pos_;
                skip();
            }
            ++pos_;
        } else if (accept_word("None")) {
        } else {
            out.push_back(one_arc());
        }
        return out;
    }
    std::vector<std::string> path_list() {
        std::vector<std::string> out;
        skip();
        if (peek() == '[') {
            ++pos_;
            skip();
            while (peek() != ']') {
                if (eof()) fail("unterminated path list");
                out.push_back(path_literal());
                count_item();
                skip();
                if (peek() == ',') ++pos_;
                skip();
            }
            ++pos_;
        } else if (accept_word("None")) {
        } else {
            out.push_back(path_literal());
        }
        return out;
    }
    std::vector<std::string> string_list() {
        std::vector<std::string> out;
        const UsdVal v = value();
        if (v.kind == UsdVal::Kind::array || v.kind == UsdVal::Kind::tuple) { for (const auto& i : v.items) if (!i.text.empty() || i.kind == UsdVal::Kind::string) out.push_back(i.text); }
        else if (v.kind == UsdVal::Kind::string || v.kind == UsdVal::Kind::token) out.push_back(v.text);
        return out;
    }

    template <class T> static void apply_op(UsdListOp<T>& op, UsdListOpKind k, std::vector<T> items) {
        auto append = [&](std::vector<T>& dst) { for (auto& i : items) dst.push_back(std::move(i)); };
        switch (k) {
        case UsdListOpKind::explicit_: op.is_explicit = true; op.explicit_items = std::move(items); break;
        case UsdListOpKind::prepend: append(op.prepended); break;
        case UsdListOpKind::append: append(op.appended); break;
        case UsdListOpKind::add: append(op.added); break;
        case UsdListOpKind::del: append(op.deleted); break;
        case UsdListOpKind::reorder: break;
        }
    }

    UsdListOpKind listop_prefix() {
        if (accept_word("prepend")) return UsdListOpKind::prepend;
        if (accept_word("append")) return UsdListOpKind::append;
        if (accept_word("add")) return UsdListOpKind::add;
        if (accept_word("delete")) return UsdListOpKind::del;
        if (accept_word("reorder")) return UsdListOpKind::reorder;
        return UsdListOpKind::explicit_;
    }

    // ---- metadata --------------------------------------------------------------------------------

    void layer_metadata(UsdLayer& layer) {
        expect('(');
        skip();
        while (peek() != ')') {
            if (eof()) fail("unterminated layer metadata");
            if (peek() == '"' || peek() == '\'') { (void)string_literal(); skip(); continue; }  // a layer doc string
            (void)listop_prefix();
            const std::string key = identifier();
            expect('=');
            if (key == "subLayers") {
                for (const UsdArc& a : arc_list()) layer.sublayers.push_back({a.asset_path, a.layer_offset, a.layer_scale});
            } else {
                const UsdVal v = value();
                if (key == "defaultPrim" && (v.kind == UsdVal::Kind::string || v.kind == UsdVal::Kind::token)) layer.default_prim = v.text;
                else if (key == "upAxis" && (v.kind == UsdVal::Kind::string || v.kind == UsdVal::Kind::token)) layer.up_axis = v.text;
                else if (key == "metersPerUnit" && v.kind == UsdVal::Kind::number) layer.meters_per_unit = v.num;
                else if (key == "timeCodesPerSecond" && v.kind == UsdVal::Kind::number) layer.time_codes_per_second = v.num;
                else if (key == "startTimeCode" && v.kind == UsdVal::Kind::number) layer.start_time_code = v.num;
                else if (key == "endTimeCode" && v.kind == UsdVal::Kind::number) layer.end_time_code = v.num;
            }
            skip();
            if (peek() == ';') ++pos_;
            skip();
        }
        ++pos_;
    }

    void prim_metadata(UsdPrimSpec& prim) {
        expect('(');
        skip();
        while (peek() != ')') {
            if (eof()) fail("unterminated prim metadata");
            if (peek() == '"' || peek() == '\'') { (void)string_literal(); skip(); continue; }
            const UsdListOpKind k = listop_prefix();
            const std::string key = identifier();
            expect('=');
            if (key == "references") apply_op(prim.references, k, arc_list());
            else if (key == "payload") apply_op(prim.payloads, k, arc_list());
            else if (key == "inherits") apply_op(prim.inherits, k, path_list());
            else if (key == "specializes") apply_op(prim.specializes, k, path_list());
            else if (key == "variantSets") apply_op(prim.variant_set_names, k, string_list());
            else if (key == "apiSchemas") apply_op(prim.api_schemas, k, string_list());
            else {
                const UsdVal v = value();
                if (key == "kind" && (v.kind == UsdVal::Kind::string || v.kind == UsdVal::Kind::token)) prim.kind = v.text;
                else if (key == "active" && v.kind == UsdVal::Kind::number) prim.active = v.num != 0.0;
                else if (key == "instanceable" && v.kind == UsdVal::Kind::number) prim.instanceable = v.num != 0.0;
                else if (key == "variants" && v.kind == UsdVal::Kind::dict) { for (const auto& [set, sel] : v.dict) prim.variant_selection.emplace_back(set, sel.text); }
                else if (key != "doc" && key != "customData" && key != "assetInfo" && key != "permission" && key != "displayName" && key != "hidden" && key != "comment" && key != "sdrMetadata" && key != "symmetryFunction")
                    prim.unrecognised_metadata.push_back(key);
            }
            skip();
            if (peek() == ';') ++pos_;
            skip();
        }
        ++pos_;
    }

    // ---- prims -----------------------------------------------------------------------------------

    UsdAttributeSpec& attr_for(UsdPrimSpec& prim, const std::string& name, bool& created) {
        for (auto& a : prim.attributes) if (a.name == name) { created = false; return a; }
        if (prim.attributes.size() + prim.relationships.size() >= lim_.max_properties_per_prim) fail("too many properties on a prim");
        prim.attributes.emplace_back();
        prim.attributes.back().name = name;
        prim.property_order.push_back(name);
        created = true;
        return prim.attributes.back();
    }

    void time_samples(UsdAttributeSpec& a) {
        skip();
        if (accept_word("None")) return;
        expect('{');
        skip();
        while (peek() != '}') {
            if (eof()) fail("unterminated timeSamples");
            const UsdVal t = value();
            if (t.kind != UsdVal::Kind::number || !std::isfinite(t.num)) fail("time sample key must be a finite number");
            expect(':');
            UsdTimeSample s;
            s.time = t.num;
            s.value = value();
            count_item();
            a.samples.push_back(std::move(s));
            skip();
            if (peek() == ',') ++pos_;
            skip();
        }
        ++pos_;
        std::stable_sort(a.samples.begin(), a.samples.end(), [](const auto& x, const auto& y) { return x.time < y.time; });
    }

    void attribute_metadata(UsdAttributeSpec& a) {
        skip();
        if (peek() != '(') return;
        ++pos_;
        skip();
        while (peek() != ')') {
            if (eof()) fail("unterminated attribute metadata");
            if (peek() == '"' || peek() == '\'') { (void)string_literal(); skip(); continue; }
            (void)listop_prefix();
            const std::string key = property_name();
            expect('=');
            a.metadata.emplace_back(key, value());
            skip();
            if (peek() == ';') ++pos_;
            skip();
        }
        ++pos_;
    }

    void property(UsdPrimSpec& prim) {
        UsdListOpKind lop = listop_prefix();
        bool custom = false, uniform = false;
        for (;;) {
            if (accept_word("custom")) custom = true;
            else if (accept_word("uniform")) uniform = true;
            else if (accept_word("varying")) {}
            else if (accept_word("config")) {}
            else break;
        }
        if (accept_word("rel")) {
            const std::string name = property_name();
            UsdRelationshipSpec* rel = nullptr;
            for (auto& r : prim.relationships) if (r.name == name) rel = &r;
            if (!rel) {
                if (prim.attributes.size() + prim.relationships.size() >= lim_.max_properties_per_prim) fail("too many properties on a prim");
                prim.relationships.emplace_back();
                rel = &prim.relationships.back();
                rel->name = name;
                rel->custom = custom;
                prim.property_order.push_back(name);
            }
            skip();
            if (peek() == '.') { ++pos_; (void)identifier(); }
            skip();
            if (peek() == '=') {
                ++pos_;
                apply_op(rel->targets, lop, path_list());
            }
            skip();
            if (peek() == '(') { UsdAttributeSpec scratch; attribute_metadata(scratch); }
            return;
        }
        // attribute: type [[]] name
        std::string type = identifier();
        if (peek() == '[' && peek(1) == ']') { type += "[]"; pos_ += 2; }
        const std::string name = property_name();
        bool created = false;
        UsdAttributeSpec& a = attr_for(prim, name, created);
        if (created) { a.type_name = type; a.custom = custom; a.uniform = uniform; }
        if (peek() == '.') {
            ++pos_;
            const std::string suffix = identifier();
            skip();
            if (suffix == "timeSamples") {
                expect('=');
                time_samples(a);
            } else if (suffix == "connect") {
                expect('=');
                apply_op(a.connections, lop, path_list());
            } else {
                expect('=');
                (void)value();  // an unsupported property field (e.g. spline) is read and dropped
                prim.unrecognised_metadata.push_back(name + "." + suffix);
            }
            attribute_metadata(a);
            return;
        }
        skip();
        if (peek() == '=') {
            ++pos_;
            UsdVal v = value();
            if (v.kind == UsdVal::Kind::none && v.raw == "None") a.default_blocked = true;
            else { a.has_default = true; a.default_value = std::move(v); }
        }
        attribute_metadata(a);
    }

    UsdPrimSpec prim_spec(std::size_t depth) {
        if (depth > lim_.max_depth) fail("prim nesting exceeds the depth limit");
        if (++prims_ > lim_.max_prims) fail("prim count exceeds the limit");
        UsdPrimSpec p;
        if (accept_word("def")) p.specifier = UsdSpecifier::def;
        else if (accept_word("over")) p.specifier = UsdSpecifier::over;
        else if (accept_word("class")) p.specifier = UsdSpecifier::class_;
        else fail("expected 'def', 'over' or 'class'");
        skip();
        if (ident_start(peek())) p.type_name = identifier();
        p.name = string_literal();
        if (p.name.empty()) fail("a prim needs a name");
        for (const char c : p.name) if (!ident_char(c)) fail("invalid prim name '" + p.name + "'");
        skip();
        if (peek() == '(') prim_metadata(p);
        expect('{');
        body(p, depth);
        return p;
    }

    void body(UsdPrimSpec& p, std::size_t depth) {
        if (depth > lim_.max_depth) fail("prim or variant nesting exceeds the depth limit");
        skip();
        while (peek() != '}') {
            if (eof()) fail("unterminated prim body");
            if (peek_word("def") || peek_word("over") || peek_word("class")) {
                p.children.push_back(prim_spec(depth + 1));
            } else if (peek_word("variantSet")) {
                accept_word("variantSet");
                UsdVariantSetSpec set;
                set.name = string_literal();
                expect('=');
                expect('{');
                skip();
                while (peek() != '}') {
                    if (eof()) fail("unterminated variantSet");
                    UsdVariantSpec v;
                    v.name = string_literal();
                    skip();
                    if (peek() == '(') { UsdPrimSpec scratch; prim_metadata(scratch); }
                    expect('{');
                    UsdPrimSpec content;
                    content.name = v.name;
                    content.specifier = UsdSpecifier::over;
                    body(content, depth + 1);
                    v.content.push_back(std::move(content));
                    set.variants.push_back(std::move(v));
                    skip();
                }
                ++pos_;
                p.variant_sets.push_back(std::move(set));
            } else {
                property(p);
            }
            skip();
            if (peek() == ';') ++pos_;
            skip();
        }
        ++pos_;
    }
};

}  // namespace

std::vector<double> UsdVal::numbers() const {
    std::vector<double> out;
    std::vector<const UsdVal*> stack{this};
    // iterative pre-order, preserving order
    struct Walk {
        static bool run(const UsdVal& v, std::vector<double>& o) {
            if (v.kind == Kind::number) { o.push_back(v.num); return true; }
            if (v.kind == Kind::tuple || v.kind == Kind::array) { for (const auto& i : v.items) if (!run(i, o)) return false; return true; }
            return false;
        }
    };
    if (!Walk::run(*this, out)) out.clear();
    return out;
}

const UsdAttributeSpec* UsdPrimSpec::attribute(std::string_view n) const noexcept {
    for (const auto& a : attributes) if (a.name == n) return &a;
    return nullptr;
}
const UsdRelationshipSpec* UsdPrimSpec::relationship(std::string_view n) const noexcept {
    for (const auto& r : relationships) if (r.name == n) return &r;
    return nullptr;
}
const UsdPrimSpec* UsdLayer::find_root(std::string_view name) const noexcept {
    for (const auto& p : root_prims) if (p.name == name) return &p;
    return nullptr;
}

UsdParseResult parse_usda(std::string_view text, const std::string& identifier, const UsdParseLimits& limits) {
    UsdParseResult r;
    if (text.size() > limits.max_bytes) { r.error = "layer exceeds the byte limit"; r.line = 1; return r; }
    Parser p(text, limits);
    try {
        r.layer = p.run(identifier);
    } catch (const ParseError& e) {
        r.layer.reset();
        r.error = e.message;
        r.line = 1 + static_cast<std::size_t>(std::count(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(std::min(e.pos, text.size())), '\n'));
    }
    return r;
}

// ---- writer ---------------------------------------------------------------------------------------

namespace {

std::string quote(const std::string& s) {
    std::string o = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') { o.push_back('\\'); o.push_back(c); }
        else if (c == '\n') o += "\\n";
        else o.push_back(c);
    }
    return o + "\"";
}
std::string pad(int n) { return std::string(static_cast<std::size_t>(n) * 4U, ' '); }

template <class T, class F> void write_listop(std::string& out, const char* key, const UsdListOp<T>& op, F fmt, int ind) {
    auto emit = [&](const char* prefix, const std::vector<T>& items) {
        out += pad(ind) + prefix + key + " = [";
        for (std::size_t i = 0; i < items.size(); ++i) out += (i ? ", " : "") + fmt(items[i]);
        out += "]\n";
    };
    if (op.is_explicit) emit("", op.explicit_items);
    if (!op.prepended.empty()) emit("prepend ", op.prepended);
    if (!op.appended.empty()) emit("append ", op.appended);
    if (!op.added.empty()) emit("add ", op.added);
    if (!op.deleted.empty()) emit("delete ", op.deleted);
}

std::string arc_text(const UsdArc& a) {
    std::string s;
    if (!a.asset_path.empty()) s += "@" + a.asset_path + "@";
    if (!a.prim_path.empty()) s += "<" + a.prim_path + ">";
    if (a.layer_offset != 0.0 || a.layer_scale != 1.0) {
        std::ostringstream o;
        o.precision(17);
        o << " (offset = " << a.layer_offset << "; scale = " << a.layer_scale << ")";
        s += o.str();
    }
    return s;
}

}  // namespace

std::string write_usda_prim(const UsdPrimSpec& p, int ind) {
    std::string out = pad(ind);
    out += p.specifier == UsdSpecifier::def ? "def " : (p.specifier == UsdSpecifier::over ? "over " : "class ");
    if (!p.type_name.empty()) out += p.type_name + " ";
    out += quote(p.name);
    std::string meta;
    if (p.kind) meta += pad(ind + 1) + "kind = " + quote(*p.kind) + "\n";
    if (p.active) meta += pad(ind + 1) + "active = " + (*p.active ? "true" : "false") + "\n";
    if (p.instanceable) meta += pad(ind + 1) + "instanceable = " + (*p.instanceable ? "true" : "false") + "\n";
    write_listop(meta, "references", p.references, arc_text, ind + 1);
    write_listop(meta, "payload", p.payloads, arc_text, ind + 1);
    write_listop(meta, "inherits", p.inherits, [](const std::string& s) { return "<" + s + ">"; }, ind + 1);
    write_listop(meta, "specializes", p.specializes, [](const std::string& s) { return "<" + s + ">"; }, ind + 1);
    write_listop(meta, "apiSchemas", p.api_schemas, quote, ind + 1);
    write_listop(meta, "variantSets", p.variant_set_names, quote, ind + 1);
    if (!p.variant_selection.empty()) {
        meta += pad(ind + 1) + "variants = {\n";
        for (const auto& [s, v] : p.variant_selection) meta += pad(ind + 2) + "string " + s + " = " + quote(v) + "\n";
        meta += pad(ind + 1) + "}\n";
    }
    if (!meta.empty()) out += " (\n" + meta + pad(ind) + ")";
    out += "\n" + pad(ind) + "{\n";
    for (const std::string& name : p.property_order) {
        if (const UsdAttributeSpec* a = p.attribute(name)) {
            const std::string head = pad(ind + 1) + (a->custom ? "custom " : "") + (a->uniform ? "uniform " : "") + a->type_name + " " + a->name;
            if (a->has_default) out += head + " = " + a->default_value.raw + "\n";
            else if (a->default_blocked) out += head + " = None\n";
            else if (a->samples.empty() && !a->connections.authored()) out += head + "\n";
            if (!a->samples.empty()) {
                out += head + ".timeSamples = {\n";
                for (const auto& s : a->samples) {
                    std::ostringstream t;
                    t.precision(17);
                    t << s.time;
                    out += pad(ind + 2) + t.str() + ": " + (s.value.is_none() ? "None" : s.value.raw) + ",\n";
                }
                out += pad(ind + 1) + "}\n";
            }
            auto conns = [&](const char* prefix, const std::vector<std::string>& v) {
                if (v.empty()) return;
                out += pad(ind + 1) + prefix + (a->custom ? "custom " : "") + (a->uniform ? "uniform " : "") + a->type_name + " " + a->name + ".connect = ";
                if (v.size() == 1) out += "<" + v[0] + ">\n";
                else { out += "["; for (std::size_t i = 0; i < v.size(); ++i) out += (i ? ", <" : "<") + v[i] + ">"; out += "]\n"; }
            };
            conns("", a->connections.explicit_items);
            conns("prepend ", a->connections.prepended);
            conns("append ", a->connections.appended);
        } else if (const UsdRelationshipSpec* r = p.relationship(name)) {
            auto emit = [&](const char* prefix, const std::vector<std::string>& v) {
                out += pad(ind + 1) + prefix + (r->custom ? "custom " : "") + "rel " + r->name;
                if (v.size() == 1) out += " = <" + v[0] + ">\n";
                else { out += " = ["; for (std::size_t i = 0; i < v.size(); ++i) out += (i ? ", <" : "<") + v[i] + ">"; out += "]\n"; }
            };
            if (r->targets.is_explicit) emit("", r->targets.explicit_items);
            if (!r->targets.prepended.empty()) emit("prepend ", r->targets.prepended);
            if (!r->targets.appended.empty()) emit("append ", r->targets.appended);
            if (!r->targets.is_explicit && !r->targets.authored()) out += pad(ind + 1) + (r->custom ? "custom " : "") + "rel " + r->name + "\n";
        }
    }
    for (const auto& set : p.variant_sets) {
        out += pad(ind + 1) + "variantSet " + quote(set.name) + " = {\n";
        for (const auto& v : set.variants) {
            out += pad(ind + 2) + quote(v.name) + " {\n";
            for (const auto& c : v.content) {
                UsdPrimSpec tmp = c;
                std::string inner = write_usda_prim(tmp, ind + 2);
                // strip the synthetic wrapper: keep only the body between the braces
                const std::size_t a = inner.find("{\n");
                const std::size_t b = inner.rfind("}");
                if (a != std::string::npos && b != std::string::npos && b > a) out += inner.substr(a + 2, b - a - 2);
            }
            out += pad(ind + 2) + "}\n";
        }
        out += pad(ind + 1) + "}\n";
    }
    for (const auto& c : p.children) out += write_usda_prim(c, ind + 1);
    out += pad(ind) + "}\n";
    return out;
}

std::string write_usda_layer(const UsdLayer& l) {
    std::string out = "#usda 1.0\n(\n";
    if (!l.default_prim.empty()) out += "    defaultPrim = " + quote(l.default_prim) + "\n";
    if (l.up_axis) out += "    upAxis = " + quote(*l.up_axis) + "\n";
    auto num = [&](const char* k, const std::optional<double>& v) {
        if (!v) return;
        std::ostringstream o;
        o.precision(17);
        o << *v;
        out += std::string("    ") + k + " = " + o.str() + "\n";
    };
    num("metersPerUnit", l.meters_per_unit);
    num("timeCodesPerSecond", l.time_codes_per_second);
    num("startTimeCode", l.start_time_code);
    num("endTimeCode", l.end_time_code);
    if (!l.sublayers.empty()) {
        out += "    subLayers = [\n";
        for (std::size_t i = 0; i < l.sublayers.size(); ++i) {
            out += "        @" + l.sublayers[i].asset_path + "@";
            if (l.sublayers[i].offset != 0.0 || l.sublayers[i].scale != 1.0) {
                std::ostringstream o;
                o.precision(17);
                o << " (offset = " << l.sublayers[i].offset << "; scale = " << l.sublayers[i].scale << ")";
                out += o.str();
            }
            out += i + 1 < l.sublayers.size() ? ",\n" : "\n";
        }
        out += "    ]\n";
    }
    out += ")\n\n";
    for (const auto& p : l.root_prims) out += write_usda_prim(p, 0) + "\n";
    return out;
}

}  // namespace vanta::xio
