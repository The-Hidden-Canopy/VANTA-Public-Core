#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace vanta::ui {

// A file chooser presents paths; it never creates, writes, or deletes them.
// Hosts retain responsibility for the actual operation and any overwrite.
struct FileBrowserFilter {
    std::wstring label;
    std::vector<std::wstring> patterns;
};

struct FileBrowserEntry {
    std::filesystem::path name;
    bool directory{};
};

enum class FileBrowserChoice { rejected, navigate, selected, confirm_replace };
struct FileBrowserResult {
    FileBrowserChoice choice{FileBrowserChoice::rejected};
    std::filesystem::path path;
    std::string error;
};
struct FileBrowserSelection {
    FileBrowserChoice choice{FileBrowserChoice::rejected};
    std::vector<std::filesystem::path> paths;
    std::string error;
};

// Wildcards support * and ? with ASCII case folding, including *.* as all files.
[[nodiscard]] bool file_browser_pattern_matches(std::wstring_view name,
                                                 std::wstring_view pattern) noexcept;

class FileBrowser {
public:
    [[nodiscard]] bool navigate(const std::filesystem::path& directory, std::string* error = nullptr);
    [[nodiscard]] bool refresh(std::string* error = nullptr);
    [[nodiscard]] bool set_filter(std::vector<std::wstring> patterns, std::string* error = nullptr);
    // Confirmation is advisory: the host must revalidate at the actual write.
    [[nodiscard]] FileBrowserResult choose(const std::filesystem::path& name, bool save,
                                            std::wstring_view default_extension = {}) const;
    [[nodiscard]] FileBrowserSelection choose_files(const std::vector<std::filesystem::path>& names) const;
    [[nodiscard]] const std::filesystem::path& directory() const noexcept { return directory_; }
    [[nodiscard]] const std::vector<FileBrowserEntry>& entries() const noexcept { return entries_; }

private:
    std::filesystem::path directory_;
    std::vector<std::wstring> patterns_;
    std::vector<FileBrowserEntry> entries_;
};

} // namespace vanta::ui
