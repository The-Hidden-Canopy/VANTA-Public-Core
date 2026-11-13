#include "vanta/ui/file_browser.hpp"

#include <algorithm>
#include <cwctype>
#include <system_error>
#include <utility>

namespace vanta::ui {
namespace fs = std::filesystem;
namespace {
[[nodiscard]] wchar_t fold(wchar_t value) noexcept {
    return static_cast<wchar_t>(std::towlower(static_cast<wint_t>(value)));
}
[[nodiscard]] bool less_name(const FileBrowserEntry& left, const FileBrowserEntry& right) {
    if (left.directory != right.directory) return left.directory;
    const auto a = left.name.wstring();
    const auto b = right.name.wstring();
    return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(),
        [](wchar_t x, wchar_t y) { return fold(x) < fold(y); });
}
void set_error(std::string* error, const std::string& value) { if (error != nullptr) *error = value; }
[[nodiscard]] FileBrowserResult rejected(std::string error) {
    return {FileBrowserChoice::rejected, {}, std::move(error)};
}
#ifdef _WIN32
[[nodiscard]] bool invalid_windows_filename(const fs::path& path) {
    const auto name = path.filename().wstring();
    if (name.empty()) return false;
    if (name.back() == L'.' || name.back() == L' ' ||
        name.find_first_of(L"<>:\"/\\|?*") != std::wstring::npos ||
        std::any_of(name.begin(), name.end(), [](wchar_t c) { return c < 32; })) return true;
    auto stem = name.substr(0, name.find(L'.'));
    std::transform(stem.begin(), stem.end(), stem.begin(), [](wchar_t c) { return fold(c); });
    if (stem == L"con" || stem == L"prn" || stem == L"aux" || stem == L"nul") return true;
    return stem.size() == 4U && (stem.starts_with(L"com") || stem.starts_with(L"lpt")) &&
           stem[3] >= L'1' && stem[3] <= L'9';
}
#endif
} // namespace

bool file_browser_pattern_matches(std::wstring_view name, std::wstring_view pattern) noexcept {
    if (pattern == L"*.*") pattern = L"*";
    std::size_t n = 0, p = 0, star = std::wstring_view::npos, retry = 0;
    while (n < name.size()) {
        if (p < pattern.size() && (pattern[p] == L'?' || fold(pattern[p]) == fold(name[n]))) {
            ++n; ++p;
        } else if (p < pattern.size() && pattern[p] == L'*') {
            star = p++; retry = n;
        } else if (star != std::wstring_view::npos) {
            p = star + 1U; n = ++retry;
        } else return false;
    }
    while (p < pattern.size() && pattern[p] == L'*') ++p;
    return p == pattern.size();
}

bool FileBrowser::navigate(const fs::path& directory, std::string* error) {
    std::error_code ec;
    // Relative navigation belongs to the browser's current folder, not the host process.
    const fs::path candidate = !directory_.empty() && directory.is_relative() && !directory.has_root_name()
        ? directory_ / directory : directory;
    fs::path full = fs::absolute(candidate, ec).lexically_normal();
    if (!full.empty() && full.has_relative_path() && full.filename().empty()) full = full.parent_path();
    if (ec || !fs::is_directory(full, ec) || ec) {
        set_error(error, ec ? ec.message() : "The folder does not exist.");
        return false;
    }
    const auto previous = directory_;
    directory_ = full;
    if (!refresh(error)) { directory_ = previous; return false; }
    return true;
}

bool FileBrowser::refresh(std::string* error) {
    std::error_code ec;
    fs::directory_iterator iterator(directory_, ec), end;
    if (ec) { set_error(error, ec.message()); return false; }
    std::vector<FileBrowserEntry> next;
    for (; iterator != end; iterator.increment(ec)) {
        if (ec) { set_error(error, ec.message()); return false; }
        const auto status = iterator->status(ec);
        if (ec == std::errc::no_such_file_or_directory) { ec.clear(); continue; }
        if (ec) { set_error(error, ec.message()); return false; }
        const bool directory = fs::is_directory(status);
        if (!directory && !fs::is_regular_file(status)) continue;
        const auto name = iterator->path().filename();
        if (directory || patterns_.empty() || std::any_of(patterns_.begin(), patterns_.end(),
              [&](const auto& pattern) { return file_browser_pattern_matches(name.wstring(), pattern); }))
            next.push_back({name, directory});
    }
    if (ec) { set_error(error, ec.message()); return false; }
    std::stable_sort(next.begin(), next.end(), less_name);
    entries_ = std::move(next);
    set_error(error, {});
    return true;
}

bool FileBrowser::set_filter(std::vector<std::wstring> patterns, std::string* error) {
    const auto previous = patterns_;
    patterns_ = std::move(patterns);
    if (!directory_.empty() && !refresh(error)) { patterns_ = previous; return false; }
    return true;
}

FileBrowserResult FileBrowser::choose(const fs::path& name, bool save,
                                      std::wstring_view default_extension) const {
    if (name.empty() || directory_.empty()) return rejected("Choose a file or folder.");
    std::error_code ec;
    fs::path path = name.is_absolute() ? name : directory_ / name;
    path = fs::absolute(path, ec).lexically_normal();
    if (ec) return rejected(ec.message());
#ifdef _WIN32
    if (invalid_windows_filename(path)) return rejected("The file name is not valid on Windows.");
#endif
    auto status = fs::status(path, ec);
    if (ec && ec != std::errc::no_such_file_or_directory) return rejected(ec.message());
    if (fs::is_directory(status)) return {FileBrowserChoice::navigate, path, {}};
    if (!save) {
        if (!fs::is_regular_file(status)) return rejected("The file does not exist or is not a regular file.");
        return {FileBrowserChoice::selected, path, {}};
    }
    if (!path.has_extension() && !default_extension.empty()) {
        if (default_extension.find_first_of(L"/\\") != std::wstring_view::npos)
            return rejected("The default extension is invalid.");
        std::wstring suffix(default_extension);
        if (suffix.front() != L'.') suffix.insert(suffix.begin(), L'.');
        path += suffix;
#ifdef _WIN32
        if (invalid_windows_filename(path)) return rejected("The file name is not valid on Windows.");
#endif
        ec.clear(); status = fs::status(path, ec);
        if (ec && ec != std::errc::no_such_file_or_directory) return rejected(ec.message());
    }
    ec.clear();
    if (!fs::is_directory(path.parent_path(), ec) || ec)
        return rejected(ec ? ec.message() : "The destination folder does not exist.");
    ec.clear();
    const auto link_status = fs::symlink_status(path, ec);
    if (ec && ec != std::errc::no_such_file_or_directory) return rejected(ec.message());
    if (fs::is_symlink(link_status) && !fs::exists(status))
        return rejected("The destination is a broken symbolic link.");
    if (fs::exists(status)) {
        if (!fs::is_regular_file(status)) return rejected("The destination is not a regular file.");
        return {FileBrowserChoice::confirm_replace, path, {}};
    }
    return {FileBrowserChoice::selected, path, {}};
}

FileBrowserSelection FileBrowser::choose_files(const std::vector<fs::path>& names) const {
    if (names.empty()) return {FileBrowserChoice::rejected, {}, "Choose at least one file."};
    std::vector<fs::path> paths;
    paths.reserve(names.size());
    for (const auto& name : names) {
        const auto result = choose(name, false);
        if (result.choice == FileBrowserChoice::navigate && names.size() == 1U)
            return {FileBrowserChoice::navigate, {result.path}, {}};
        if (result.choice != FileBrowserChoice::selected)
            return {FileBrowserChoice::rejected, {}, result.error.empty() ?
                "Choose files or open one folder." : result.error};
        if (std::find(paths.begin(), paths.end(), result.path) == paths.end()) paths.push_back(result.path);
    }
    return {FileBrowserChoice::selected, std::move(paths), {}};
}
} // namespace vanta::ui
