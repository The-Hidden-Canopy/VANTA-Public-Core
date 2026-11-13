#include "vanta/assets/file_watch.hpp"

#include "vanta/core/sha256.hpp"
#include "vanta/project/asset_reference.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <fstream>
#include <limits>
#include <optional>
#include <span>
#include <system_error>
#include <utility>

namespace vanta::assets {

namespace {

[[nodiscard]] bool fail(std::string* error, std::string message) {
    if (error != nullptr) *error = std::move(message);
    return false;
}

[[nodiscard]] bool is_missing_error(const std::error_code& error) noexcept {
    return error == std::errc::no_such_file_or_directory ||
           error == std::errc::not_a_directory;
}

} // namespace

bool AssetFileWatchConfig::valid() const noexcept {
    return !source_root.empty() && poll_interval.count() >= 10 && poll_interval.count() <= 10'000 &&
           settle_interval.count() >= 10 && settle_interval.count() <= 300'000 &&
           max_watched_files > 0U && max_watched_files <= kMaxAssetFileWatchFiles &&
           max_pending_events > 0U && max_pending_events <= kMaxAssetFileWatchEvents && max_file_bytes > 0U &&
           max_file_bytes <= kMaxAssetFileWatchBytes;
}

bool AssetFileWatchEvent::valid() const {
    if (generation == 0U || relative_path.size() > kMaxAssetFileWatchPathBytes ||
        !project::validate_relative_path(relative_path).empty()) {
        return false;
    }
    switch (kind) {
    case AssetFileWatchEventKind::changed:
        return size_bytes <= kMaxAssetFileWatchBytes && core::is_sha256_hex(content_sha256) && diagnostic.empty();
    case AssetFileWatchEventKind::removed:
        return size_bytes == 0U && content_sha256.empty() && diagnostic.empty();
    case AssetFileWatchEventKind::rejected:
        return !diagnostic.empty() && content_sha256.empty();
    }
    return false;
}

bool AssetFileWatchService::FileSnapshot::same_metadata(const FileSnapshot& other) const noexcept {
    if (status == SnapshotStatus::missing || other.status == SnapshotStatus::missing) {
        return status == SnapshotStatus::missing && other.status == SnapshotStatus::missing;
    }
    return size_bytes == other.size_bytes && write_time == other.write_time;
}

bool AssetFileWatchService::FileSnapshot::same_value(const FileSnapshot& other) const noexcept {
    if (status == SnapshotStatus::present && other.status == SnapshotStatus::present) {
        return size_bytes == other.size_bytes && content_sha256 == other.content_sha256;
    }
    if (status == SnapshotStatus::missing || other.status == SnapshotStatus::missing) {
        return status == SnapshotStatus::missing && other.status == SnapshotStatus::missing;
    }
    return status == other.status && same_metadata(other) && diagnostic == other.diagnostic &&
           content_sha256 == other.content_sha256;
}

AssetFileWatchService::AssetFileWatchService(AssetFileWatchConfig config) : config_(std::move(config)) {
    if (!config_.valid()) {
        initialization_error_ = "asset file watcher configuration is invalid";
        return;
    }
    std::error_code path_error;
    source_root_ = std::filesystem::absolute(config_.source_root, path_error).lexically_normal();
    if (path_error || source_root_.empty()) {
        initialization_error_ = "asset file watcher source root could not be resolved";
    }
}

AssetFileWatchService::~AssetFileWatchService() { stop(); }

bool AssetFileWatchService::valid() const noexcept {
    return config_.valid() && initialization_error_.empty() && !source_root_.empty();
}

bool AssetFileWatchService::start(std::string* error) {
    std::lock_guard lifecycle_lock(lifecycle_mutex_);
    if (!valid()) return fail(error, initialization_error_.empty()
                                        ? "asset file watcher configuration is invalid"
                                        : initialization_error_);
    std::error_code root_error;
    const std::filesystem::file_status root_status = std::filesystem::symlink_status(source_root_, root_error);
    if (root_error || std::filesystem::is_symlink(root_status) || !std::filesystem::is_directory(root_status)) {
        return fail(error, "asset file watcher root must be an existing non-symlink directory");
    }

    std::lock_guard lock(mutex_);
    if (worker_.joinable() || running_) return fail(error, "asset file watcher is already running");
    service_error_.clear();
    running_ = true;
    try {
        worker_ = std::jthread([this](std::stop_token stop_token) { worker_loop(stop_token); });
    } catch (const std::exception& exception) {
        running_ = false;
        return fail(error, std::string("asset file watcher thread could not start: ") + exception.what());
    } catch (...) {
        running_ = false;
        return fail(error, "asset file watcher thread could not start");
    }
    if (error != nullptr) error->clear();
    return true;
}

void AssetFileWatchService::stop() noexcept {
    std::lock_guard lifecycle_lock(lifecycle_mutex_);
    if (worker_.joinable()) {
        worker_.request_stop();
        condition_.notify_all();
        worker_.join();
    }
    std::lock_guard lock(mutex_);
    running_ = false;
}

bool AssetFileWatchService::watch_file(std::string_view relative_path, std::string* error) {
    if (relative_path.empty() || relative_path.size() > kMaxAssetFileWatchPathBytes ||
        !project::validate_relative_path(relative_path).empty()) {
        return fail(error, "watched source path must be a bounded project-relative path");
    }
    std::filesystem::path absolute_path;
    bool missing = false;
    if (!resolve_source_path(relative_path, absolute_path, missing, error)) return false;
    FileSnapshot baseline = missing ? FileSnapshot{} : capture_snapshot(absolute_path);
    if (!missing && baseline.status != SnapshotStatus::present) {
        if (baseline.status == SnapshotStatus::missing) {
            missing = true;
            baseline = {};
        } else {
            return fail(error, baseline.diagnostic.empty()
                                   ? "source did not produce a stable initial watch snapshot"
                                   : baseline.diagnostic);
        }
    }

    const std::string key(relative_path);
    std::lock_guard lock(mutex_);
    if (watched_.contains(key)) return fail(error, "source file is already registered with the watcher");
    if (watched_.size() >= config_.max_watched_files) {
        return fail(error, "asset file watcher registration capacity exceeded");
    }
    if (next_watch_id_ == std::numeric_limits<std::uint64_t>::max()) {
        return fail(error, "asset file watcher identity space is exhausted");
    }
    WatchState state{};
    state.watch_id = next_watch_id_++;
    state.absolute_path = std::move(absolute_path);
    state.stable = std::move(baseline);
    watched_.emplace(key, std::move(state));
    wake_requested_ = true;
    condition_.notify_all();
    if (error != nullptr) error->clear();
    return true;
}

bool AssetFileWatchService::unwatch_file(std::string_view relative_path, std::string* error) {
    if (relative_path.empty() || relative_path.size() > kMaxAssetFileWatchPathBytes ||
        !project::validate_relative_path(relative_path).empty()) {
        return fail(error, "unwatched source path must be a bounded project-relative path");
    }
    const std::string key(relative_path);
    std::lock_guard lock(mutex_);
    const auto found = watched_.find(key);
    if (found == watched_.end()) return fail(error, "source file is not registered with the watcher");
    watched_.erase(found);
    if (pending_events_.erase(key) != 0U) overflowed_ = true;
    wake_requested_ = true;
    condition_.notify_all();
    if (error != nullptr) error->clear();
    return true;
}

AssetFileWatchBatch AssetFileWatchService::poll_events() {
    std::lock_guard lock(mutex_);
    AssetFileWatchBatch batch{};
    batch.events.reserve(pending_events_.size());
    for (auto& [path, event] : pending_events_) {
        (void)path;
        batch.events.push_back(std::move(event));
    }
    pending_events_.clear();
    batch.overflowed = std::exchange(overflowed_, false);
    batch.service_error = service_error_;
    return batch;
}

bool AssetFileWatchService::running() const noexcept {
    std::lock_guard lock(mutex_);
    return running_;
}

std::size_t AssetFileWatchService::watched_file_count() const noexcept {
    std::lock_guard lock(mutex_);
    return watched_.size();
}

bool AssetFileWatchService::resolve_source_path(std::string_view relative_path,
                                               std::filesystem::path& absolute_path,
                                               bool& missing,
                                               std::string* error) const {
    missing = false;
    std::error_code root_error;
    const std::filesystem::file_status root_status = std::filesystem::symlink_status(source_root_, root_error);
    if (root_error || std::filesystem::is_symlink(root_status) || !std::filesystem::is_directory(root_status)) {
        return fail(error, "asset file watcher root must be an existing non-symlink directory");
    }
    const std::filesystem::path relative{std::string(relative_path)};
    absolute_path = (source_root_ / relative).lexically_normal();
    const std::filesystem::path lexical_relative = absolute_path.lexically_relative(source_root_);
    if (lexical_relative.empty() || *lexical_relative.begin() == std::filesystem::path("..")) {
        return fail(error, "watched source path resolves outside the configured root");
    }

    std::filesystem::path current = source_root_;
    std::filesystem::path traversed_relative;
    for (auto component = lexical_relative.begin(); component != lexical_relative.end(); ++component) {
        traversed_relative /= *component;
        const bool is_leaf = traversed_relative == lexical_relative;
        current /= *component;
        std::error_code component_error;
        const std::filesystem::file_status status = std::filesystem::symlink_status(current, component_error);
        if (component_error || status.type() == std::filesystem::file_type::not_found) {
            if (component_error && !is_missing_error(component_error)) {
                return fail(error, "watched source path could not be inspected: " + component_error.message());
            }
            missing = true;
            if (error != nullptr) error->clear();
            return true;
        }
        if (std::filesystem::is_symlink(status)) {
            return fail(error, "watched source path contains a symlink or reparse point");
        }
        if (!is_leaf && !std::filesystem::is_directory(status)) {
            missing = true;
            if (error != nullptr) error->clear();
            return true;
        }
        if (is_leaf && !std::filesystem::is_regular_file(status)) {
            return fail(error, "watched source is not a regular file");
        }
    }
    if (error != nullptr) error->clear();
    return true;
}

AssetFileWatchService::FileSnapshot AssetFileWatchService::inspect_metadata(
    const std::filesystem::path& absolute_path) const {
    FileSnapshot snapshot{};
    std::error_code root_error;
    const std::filesystem::file_status root_status = std::filesystem::symlink_status(source_root_, root_error);
    if (root_error || std::filesystem::is_symlink(root_status) || !std::filesystem::is_directory(root_status)) {
        snapshot.status = SnapshotStatus::rejected;
        snapshot.diagnostic = "asset file watcher root is unavailable or unsafe";
        return snapshot;
    }
    const std::filesystem::path relative = absolute_path.lexically_relative(source_root_);
    if (relative.empty() || *relative.begin() == std::filesystem::path("..")) {
        snapshot.status = SnapshotStatus::rejected;
        snapshot.diagnostic = "watched source path resolves outside the configured root";
        return snapshot;
    }
    std::filesystem::path verified_path;
    bool missing = false;
    if (!resolve_source_path(relative.generic_string(), verified_path, missing, &snapshot.diagnostic)) {
        snapshot.status = SnapshotStatus::rejected;
        return snapshot;
    }
    if (missing) {
        snapshot.status = SnapshotStatus::missing;
        snapshot.diagnostic.clear();
        return snapshot;
    }
    std::error_code size_error;
    const std::uintmax_t size = std::filesystem::file_size(verified_path, size_error);
    if (size_error) {
        snapshot.status = SnapshotStatus::rejected;
        snapshot.diagnostic = "watched source size could not be read: " + size_error.message();
        return snapshot;
    }
    if (size > config_.max_file_bytes) {
        if (size <= std::numeric_limits<std::uint64_t>::max()) {
            snapshot.size_bytes = static_cast<std::uint64_t>(size);
            snapshot.diagnostic = "watched source exceeds the configured byte limit";
        } else {
            snapshot.size_bytes = 0U;
            snapshot.diagnostic = "watched source size exceeds the representable byte range";
        }
        snapshot.status = SnapshotStatus::rejected;
        return snapshot;
    }
    snapshot.size_bytes = static_cast<std::uint64_t>(size);
    std::error_code time_error;
    snapshot.write_time = std::filesystem::last_write_time(verified_path, time_error);
    if (time_error) {
        snapshot.status = SnapshotStatus::rejected;
        snapshot.diagnostic = "watched source write time could not be read: " + time_error.message();
        return snapshot;
    }
    snapshot.status = SnapshotStatus::present;
    return snapshot;
}

AssetFileWatchService::FileSnapshot AssetFileWatchService::capture_snapshot(
    const std::filesystem::path& absolute_path) const {
    FileSnapshot snapshot = inspect_metadata(absolute_path);
    if (snapshot.status != SnapshotStatus::present) return snapshot;

    std::ifstream input(absolute_path, std::ios::binary);
    if (!input) {
        snapshot.status = SnapshotStatus::rejected;
        snapshot.diagnostic = "watched source could not be opened for a bounded snapshot";
        return snapshot;
    }
    core::Sha256Builder builder{};
    std::array<char, 64U * 1024U> buffer{};
    std::uint64_t read_bytes = 0U;
    while (read_bytes < snapshot.size_bytes) {
        const std::uint64_t remaining = snapshot.size_bytes - read_bytes;
        const std::streamsize requested = static_cast<std::streamsize>(
            std::min<std::uint64_t>(remaining, static_cast<std::uint64_t>(buffer.size())));
        input.read(buffer.data(), requested);
        const std::streamsize count = input.gcount();
        if (count <= 0) break;
        const auto* first = reinterpret_cast<const std::byte*>(buffer.data());
        builder.update(std::span<const std::byte>{first, static_cast<std::size_t>(count)});
        read_bytes += static_cast<std::uint64_t>(count);
    }
    if (read_bytes != snapshot.size_bytes || input.bad() || input.peek() != std::char_traits<char>::eof()) {
        snapshot.status = SnapshotStatus::unstable;
        snapshot.content_sha256.clear();
        snapshot.diagnostic = "watched source changed or could not be read completely while hashing";
        return snapshot;
    }
    const FileSnapshot after_read = inspect_metadata(absolute_path);
    if (after_read.status != SnapshotStatus::present || !snapshot.same_metadata(after_read)) {
        snapshot.status = SnapshotStatus::unstable;
        snapshot.content_sha256.clear();
        snapshot.diagnostic = "watched source metadata changed while hashing";
        return snapshot;
    }
    snapshot.content_sha256 = core::sha256_hex(builder.finish());
    return snapshot;
}

void AssetFileWatchService::process_watch(const std::string& relative_path, std::uint64_t watch_id) {
    WatchState state{};
    {
        std::lock_guard lock(mutex_);
        const auto found = watched_.find(relative_path);
        if (found == watched_.end() || found->second.watch_id != watch_id) return;
        state = found->second;
    }

    const FileSnapshot metadata = inspect_metadata(state.absolute_path);
    const auto now = std::chrono::steady_clock::now();
    std::optional<AssetFileWatchEvent> event;
    if (!state.candidate_pending) {
        if (metadata.same_metadata(state.stable)) return;
        state.candidate = capture_snapshot(state.absolute_path);
        state.candidate_since = now;
        state.candidate_pending = true;
    } else if (!metadata.same_metadata(state.candidate)) {
        state.candidate = capture_snapshot(state.absolute_path);
        state.candidate_since = now;
    } else if (now - state.candidate_since >= config_.settle_interval) {
        FileSnapshot settled = capture_snapshot(state.absolute_path);
        if (settled.status == SnapshotStatus::unstable || !settled.same_value(state.candidate)) {
            state.candidate = std::move(settled);
            state.candidate_since = now;
        } else if (settled.same_value(state.stable)) {
            state.stable = std::move(settled);
            state.candidate = {};
            state.candidate_pending = false;
        } else if (state.generation == std::numeric_limits<std::uint64_t>::max()) {
            state.stable = std::move(settled);
            state.candidate = {};
            state.candidate_pending = false;
            std::lock_guard lock(mutex_);
            service_error_ = "asset file watcher generation space is exhausted for " + relative_path;
            overflowed_ = true;
        } else {
            ++state.generation;
            AssetFileWatchEvent changed{};
            changed.relative_path = relative_path;
            changed.generation = state.generation;
            changed.size_bytes = settled.size_bytes;
            if (settled.status == SnapshotStatus::present) {
                changed.kind = AssetFileWatchEventKind::changed;
                changed.content_sha256 = settled.content_sha256;
            } else if (settled.status == SnapshotStatus::missing) {
                changed.kind = AssetFileWatchEventKind::removed;
            } else {
                changed.kind = AssetFileWatchEventKind::rejected;
                changed.diagnostic = settled.diagnostic.empty()
                                         ? "settled source could not be snapshotted"
                                         : settled.diagnostic;
            }
            event = std::move(changed);
            state.stable = std::move(settled);
            state.candidate = {};
            state.candidate_pending = false;
        }
    }

    std::lock_guard lock(mutex_);
    const auto current = watched_.find(relative_path);
    if (current == watched_.end() || current->second.watch_id != watch_id) return;
    current->second = std::move(state);
    if (event.has_value()) enqueue_event_locked(std::move(*event));
}

void AssetFileWatchService::worker_loop(std::stop_token stop_token) noexcept {
    try {
        while (!stop_token.stop_requested()) {
            std::vector<std::pair<std::string, std::uint64_t>> work;
            {
                std::unique_lock lock(mutex_);
                condition_.wait_for(lock, config_.poll_interval,
                                    [this, &stop_token] { return stop_token.stop_requested() || wake_requested_; });
                wake_requested_ = false;
                if (stop_token.stop_requested()) break;
                work.reserve(watched_.size());
                for (const auto& [path, state] : watched_) work.emplace_back(path, state.watch_id);
            }
            for (const auto& [path, watch_id] : work) {
                if (stop_token.stop_requested()) break;
                process_watch(path, watch_id);
            }
        }
    } catch (const std::exception& exception) {
        std::lock_guard lock(mutex_);
        service_error_ = std::string("asset file watcher stopped after an internal error: ") + exception.what();
        overflowed_ = true;
        running_ = false;
        return;
    } catch (...) {
        std::lock_guard lock(mutex_);
        service_error_ = "asset file watcher stopped after an internal error";
        overflowed_ = true;
        running_ = false;
        return;
    }
    std::lock_guard lock(mutex_);
    running_ = false;
}

void AssetFileWatchService::enqueue_event_locked(AssetFileWatchEvent event) {
    if (!event.valid()) {
        overflowed_ = true;
        return;
    }
    const auto found = pending_events_.find(event.relative_path);
    if (found != pending_events_.end()) {
        if (found->second.generation != event.generation) overflowed_ = true;
        found->second = std::move(event);
        return;
    }
    if (pending_events_.size() >= config_.max_pending_events) {
        overflowed_ = true;
        return;
    }
    pending_events_.emplace(event.relative_path, std::move(event));
}

} // namespace vanta::assets
