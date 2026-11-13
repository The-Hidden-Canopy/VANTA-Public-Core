#pragma once

#include <string>
#include <vector>

namespace vanta::xio {

// Lexical normalization only: anchor must already be a validated root-relative identifier.
// Join asset to its directory, collapse dot segments and reject asset traversal above that root.
// This does not inspect filesystem links, device names or races and is not a security sandbox.
inline bool normalize_relative_path(const std::string& anchor, const std::string& asset, std::string& out, std::string& error) {
    if (asset.empty()) { error = "empty asset path"; return false; }
    if (asset.find('\0') != std::string::npos) { error = "NUL in asset path"; return false; }
    if (asset.find('\\') != std::string::npos) { error = "backslash in asset path"; return false; }
    if (asset.find(':') != std::string::npos) { error = "URL scheme or drive in asset path"; return false; }
    if (asset.front() == '/') { error = "absolute asset path"; return false; }
    std::vector<std::string> parts;
    auto push_all = [&](const std::string& path, bool check_escape) {
        std::size_t i = 0;
        while (i <= path.size()) {
            const std::size_t j = path.find('/', i);
            const std::string seg = path.substr(i, j == std::string::npos ? std::string::npos : j - i);
            if (seg == "..") {
                if (parts.empty()) { if (check_escape) return false; }
                else parts.pop_back();
            } else if (!seg.empty() && seg != ".") {
                parts.push_back(seg);
            }
            if (j == std::string::npos) break;
            i = j + 1;
        }
        return true;
    };
    const auto cut = anchor.rfind('/');
    push_all(cut == std::string::npos ? std::string() : anchor.substr(0, cut), false);
    if (!push_all(asset, true)) { error = "asset path escapes the root"; return false; }
    if (parts.empty()) { error = "asset path names a directory"; return false; }
    out.clear();
    for (std::size_t i = 0; i < parts.size(); ++i) out += (i ? "/" : "") + parts[i];
    return true;
}

}  // namespace vanta::xio
