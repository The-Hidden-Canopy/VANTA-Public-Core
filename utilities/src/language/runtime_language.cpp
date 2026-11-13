#include "vanta/language/runtime_language.hpp"

namespace vanta::language {

const char* to_string(const RuntimeLanguage language) noexcept {
    switch (language) {
    case RuntimeLanguage::cpp: return "cpp";
    case RuntimeLanguage::rust: return "rust";
    case RuntimeLanguage::csharp: return "csharp";
    case RuntimeLanguage::python: return "python";
    }
    return "unknown";
}

bool parse_runtime_language(const std::string_view text, RuntimeLanguage& language) noexcept {
    if (text == "cpp") {
        language = RuntimeLanguage::cpp;
        return true;
    }
    if (text == "rust") {
        language = RuntimeLanguage::rust;
        return true;
    }
    if (text == "csharp") {
        language = RuntimeLanguage::csharp;
        return true;
    }
    if (text == "python") {
        language = RuntimeLanguage::python;
        return true;
    }
    return false;
}

} // namespace vanta::language
