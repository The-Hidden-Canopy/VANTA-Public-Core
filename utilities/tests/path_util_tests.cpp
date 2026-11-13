#include "vanta/xio/path_util.hpp"
#include <iostream>
#include <stdexcept>
void require(bool ok, const char* what) { if (!ok) throw std::runtime_error(what); }
int main() {
    try {
        std::string out, error;
        const auto join = [&](const std::string& anchor, const std::string& asset) {
            out.clear(); error.clear(); return vanta::xio::normalize_relative_path(anchor, asset, out, error);
        };
        require(join("a/b/file", "../c/./item") && out == "a/c/item", "relative join");
        require(join("file", "a//b") && out == "a/b", "repeated separators");
        for (const auto* bad : {"", "../x", "/x", "C:x", "https:x", "a\\b", "a/../..", "."})
            require(!join("file", bad) && !error.empty(), "invalid asset accepted");
        require(!join("file", std::string("a\0b", 3)), "NUL accepted");
        require(join("a/b/file", "../../x") && out == "x", "root-relative sibling");
        require(!join("a/b/file", "../../../x"), "above-root traversal accepted");
        std::cout << "Lexical path normalization tests passed\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
