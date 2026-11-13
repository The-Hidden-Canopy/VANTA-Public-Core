#include "vanta/ui/file_browser.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;
using namespace vanta::ui;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
struct Scratch {
    fs::path path;
    Scratch() : path(fs::temp_directory_path() / ("vanta-file-browser-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))) {
        require(fs::create_directory(path), "create scratch directory");
    }
    ~Scratch() { std::error_code ec; fs::remove_all(path, ec); }
};
}
int main() {
    try {
        Scratch scratch;
        fs::create_directory(scratch.path / "Folder");
        std::ofstream(scratch.path / "Picture.PNG") << "image";
        std::ofstream(scratch.path / "notes.txt") << "notes";
        FileBrowser browser;
        std::string error;
        require(browser.navigate(scratch.path, &error), "open directory");
        require(browser.entries().size() == 3 && browser.entries()[0].directory, "show folders first");
        require(browser.set_filter({L"*.png"}, &error), "apply filter");
        require(browser.entries().size() == 2 && browser.entries()[1].name == fs::path("Picture.PNG"),
                "filter files, preserve folders, ignore ASCII case");
        require(file_browser_pattern_matches(L"README", L"*.*") &&
                file_browser_pattern_matches(L"map1.png", L"map?.png") &&
                !file_browser_pattern_matches(L"map12.png", L"map?.png"), "wildcard semantics");
        const auto original = browser.directory();
        require(!browser.navigate(scratch.path / "missing", &error) && browser.directory() == original &&
                browser.entries().size() == 2, "failed navigation preserves current state");
        require(browser.choose("Folder", false).choice == FileBrowserChoice::navigate, "folder navigates");
        const auto process_directory = fs::current_path();
        require(browser.navigate("Folder", &error) && browser.directory() == (scratch.path / "Folder").lexically_normal(),
                "relative folder navigation uses current browser directory");
        require(browser.navigate("..", &error) && browser.directory() == original,
                "relative parent navigation returns to the original folder");
        require(fs::current_path() == process_directory, "browser navigation does not change process directory");
        require(browser.choose("missing.png", false).choice == FileBrowserChoice::rejected, "missing open rejected");
        require(browser.choose("Picture.PNG", false).choice == FileBrowserChoice::selected, "existing file opens");
        const auto multiple = browser.choose_files({"Picture.PNG", "notes.txt", "Picture.PNG"});
        require(multiple.choice == FileBrowserChoice::selected && multiple.paths.size() == 2,
                "multiple files are selected once each");
        require(browser.choose_files({"Picture.PNG", "missing"}).choice == FileBrowserChoice::rejected &&
                browser.choose_files({"Picture.PNG", "Folder"}).choice == FileBrowserChoice::rejected,
                "multi-file selection is all-or-nothing and excludes folders");
        const auto created = browser.choose("new", true, L"png");
        require(created.choice == FileBrowserChoice::selected && created.path.filename() == "new.png" &&
                !fs::exists(created.path), "save adds extension without creating file");
        require(browser.choose("Picture.PNG", true).choice == FileBrowserChoice::confirm_replace,
                "existing destination needs explicit replace confirmation");
        require(browser.choose("missing/f.png", true).choice == FileBrowserChoice::rejected,
                "missing destination parent rejected");
        require(browser.choose("new", true, L"../bad").choice == FileBrowserChoice::rejected,
                "extension cannot introduce a path");
#ifdef _WIN32
        require(browser.choose("CON.txt", true).choice == FileBrowserChoice::rejected &&
                browser.choose("bad?.txt", true).choice == FileBrowserChoice::rejected,
                "Windows device and invalid names are rejected");
#endif
        require(fs::file_size(scratch.path / "Picture.PNG") == 5, "chooser never mutates files");
        std::cout << "file browser model checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "file browser model: " << error.what() << '\n';
        return 1;
    }
}
