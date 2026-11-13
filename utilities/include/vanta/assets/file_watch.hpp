#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace vanta::assets {

inline constexpr std::size_t kMaxAssetFileWatchPathBytes = 4096U;
inline constexpr std::size_t kMaxAssetFileWatchFiles = 4096U;
inline constexpr std::size_t kMaxAssetFileWatchEvents = 65536U;
inline constexpr std::uint64_t kMaxAssetFileWatchBytes = 512ULL * 1024ULL * 1024ULL;

struct AssetFileWatchConfig {
    std::filesystem::path source_root{};
    std::chrono::milliseconds poll_interval{100};
    std::chrono::milliseconds settle_interval{400};
    std::size_t max_watched_files{256U};
    std::size_t max_pending_events{256U};
    std::uint64_t max_file_bytes{kMaxAssetFileWatchBytes};

    [[nodiscard]] bool valid() const noexcept;
};

enum class AssetFileWatchEventKind : std::uint8_t {
    changed,
    removed,
    rejected,
};

struct AssetFileWatchEvent {
    std::string relative_path{};
    AssetFileWatchEventKind kind{AssetFileWatchEventKind::changed};
    std::uint64_t generation{0U};
    std::uint64_t size_bytes{0U};
    std::string content_sha256{};
    std::string diagnostic{};

    [[nodiscard]] bool valid() const;
};

struct AssetFileWatchBatch {
    std::vector<AssetFileWatchEvent> events{};
    // True means the bounded queue coalesced or omitted at least one event;
    // callers must rescan registered sources before trusting the batch.
    bool overflowed{false};
    std::string service_error{};
};

// Watches only explicitly registered project-relative files. The worker reads
// bounded bytes to hash a candidate, waits for the settle interval, then
// verifies the digest again. It emits evidence only; callers own reimport and
// publication decisions.
class AssetFileWatchService {
public:
    explicit AssetFileWatchService(AssetFileWatchConfig config);
    AssetFileWatchService(const AssetFileWatchService&) = delete;
    AssetFileWatchService& operator=(const AssetFileWatchService&) = delete;
    ~AssetFileWatchService();

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] bool start(std::string* error = nullptr);
    void stop() noexcept;

    [[nodiscard]] bool watch_file(std::string_view relative_path, std::string* error = nullptr);
    [[nodiscard]] bool unwatch_file(std::string_view relative_path, std::string* error = nullptr);
    [[nodiscard]] AssetFileWatchBatch poll_events();
    [[nodiscard]] bool running() const noexcept;
    [[nodiscard]] std::size_t watched_file_count() const noexcept;

private:
    enum class SnapshotStatus : std::uint8_t { missing, present, rejected, unstable };

    struct FileSnapshot {
        SnapshotStatus status{SnapshotStatus::missing};
        std::uint64_t size_bytes{0U};
        std::filesystem::file_time_type write_time{};
        std::string content_sha256{};
        std::string diagnostic{};

        [[nodiscard]] bool same_metadata(const FileSnapshot& other) const noexcept;
        [[nodiscard]] bool same_value(const FileSnapshot& other) const noexcept;
    };

    struct WatchState {
        std::uint64_t watch_id{0U};
        std::filesystem::path absolute_path{};
        FileSnapshot stable{};
        FileSnapshot candidate{};
        std::chrono::steady_clock::time_point candidate_since{};
        std::uint64_t generation{0U};
        bool candidate_pending{false};
    };

    [[nodiscard]] bool resolve_source_path(std::string_view relative_path,
                                           std::filesystem::path& absolute_path,
                                           bool& missing,
                                           std::string* error) const;
    [[nodiscard]] FileSnapshot inspect_metadata(const std::filesystem::path& absolute_path) const;
    [[nodiscard]] FileSnapshot capture_snapshot(const std::filesystem::path& absolute_path) const;
    void process_watch(const std::string& relative_path, std::uint64_t watch_id);
    void worker_loop(std::stop_token stop_token) noexcept;
    void enqueue_event_locked(AssetFileWatchEvent event);

    AssetFileWatchConfig config_{};
    std::filesystem::path source_root_{};
    std::string initialization_error_{};
    mutable std::mutex lifecycle_mutex_{};
    mutable std::mutex mutex_{};
    std::condition_variable condition_{};
    std::map<std::string, WatchState, std::less<>> watched_{};
    std::map<std::string, AssetFileWatchEvent, std::less<>> pending_events_{};
    std::jthread worker_{};
    std::uint64_t next_watch_id_{1U};
    bool wake_requested_{false};
    bool running_{false};
    bool overflowed_{false};
    std::string service_error_{};
};

} // namespace vanta::assets
