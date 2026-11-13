#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vanta::formats {

struct XmlToken {
    bool closing{false};
    bool self_closing{false};
    std::string name{};
    std::vector<std::pair<std::string, std::string>> attributes{};
};

struct XmlStructureLimits {
    std::size_t max_document_bytes{8U * 1024U * 1024U};
    std::size_t max_tokens{16384};
    std::size_t max_depth{64};
    std::size_t max_attributes{64};
};

// Parses an ASCII, element/attribute-only XML subset into owned tokens.
// No namespaces, entities, DTDs, CDATA, character content or external reads.
// Comments and processing instructions are skipped. See README for limits.
// Failure returns nullopt and sets error; no partial result is returned.
[[nodiscard]] std::optional<std::vector<XmlToken>> parse_xml_structure(
    std::string_view text, const XmlStructureLimits& limits, std::string& error);

} // namespace vanta::formats
