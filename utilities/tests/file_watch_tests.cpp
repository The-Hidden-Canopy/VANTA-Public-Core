#include "vanta/assets/file_watch.hpp"
#include "vanta/core/sha256.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
void write(const std::filesystem::path& path, const std::string& text) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream << text;
    stream.close();
    require(bool(stream), "write test fixture");
}
vanta::assets::AssetFileWatchEvent await_event(vanta::assets::AssetFileWatchService& watcher) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(4);
    do {
        auto batch = watcher.poll_events();
        require(batch.service_error.empty() && !batch.overflowed, "watch service healthy");
        if (!batch.events.empty()) {
            require(batch.events.size() == 1 && batch.events.front().valid(), "single valid event");
            return batch.events.front();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    } while (std::chrono::steady_clock::now() < deadline);
    throw std::runtime_error("watch event timeout");
}
}
int main(int argc, char** argv) {
    try {
        namespace fs = std::filesystem;
        using namespace vanta::assets;
        require(argc == 2, "test scratch root required");
        const auto scratch = fs::canonical(argv[1]);
        const auto root = scratch / ("watcher-test-" + std::to_string(
            std::chrono::steady_clock::now().time_since_epoch().count()));
        require(fs::create_directory(root), "create unique test directory");
        require(fs::canonical(root).parent_path() == scratch, "test directory remains inside scratch root");
        {
            AssetFileWatchConfig config;
            config.source_root = root;
            config.poll_interval = std::chrono::milliseconds(10);
            config.settle_interval = std::chrono::milliseconds(20);
            config.max_watched_files = 1;
            config.max_file_bytes = 16;
            AssetFileWatchService watcher(config);
            require(watcher.valid() && !watcher.running(), "valid stopped watcher");
            require(!watcher.watch_file("../outside.txt"), "reject escaping relative path");
            require(watcher.watch_file("test.txt"), "register missing file");
            require(!watcher.watch_file("test.txt") && !watcher.watch_file("second.txt"), "duplicate and capacity refusal");
            require(watcher.start() && watcher.running() && !watcher.start(), "start exactly once");
            write(root / "test.txt", "first");
            auto event = await_event(watcher);
            require(event.kind == AssetFileWatchEventKind::changed && event.generation == 1 &&
                    event.size_bytes == 5 && event.content_sha256 == vanta::core::sha256_hex(std::as_bytes(std::span<const char>("first", 5))), "changed digest");
            write(root / "test.txt", std::string(20, 'x'));
            event = await_event(watcher);
            require(event.kind == AssetFileWatchEventKind::rejected && event.generation == 2, "oversize refusal event");
            write(root / "test.txt", "second");
            event = await_event(watcher);
            require(event.kind == AssetFileWatchEventKind::changed && event.generation == 3, "recover after refusal");
            require(fs::remove(root / "test.txt"), "remove owned fixture");
            event = await_event(watcher);
            require(event.kind == AssetFileWatchEventKind::removed && event.generation == 4, "removal event");
            watcher.stop();
            watcher.stop();
            require(!watcher.running() && watcher.start(), "restart stopped watcher");
            require(watcher.unwatch_file("test.txt") && watcher.watched_file_count() == 0, "unregister");
            watcher.stop();
        }
        require(fs::canonical(root).parent_path() == scratch, "cleanup remains within scratch root");
        require(fs::remove(root), "remove empty owned directory");
        std::cout << "File watcher tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
