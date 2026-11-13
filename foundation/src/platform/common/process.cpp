#include "vanta/platform/process.hpp"

#include <algorithm>
#include <limits>
#include <mutex>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif defined(__unix__) || defined(__APPLE__)
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <dirent.h>
#include <cstdlib>
#include <pthread.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif
#include <unistd.h>
extern char** environ;
#endif

namespace vanta::platform {
namespace {
bool cancelled(const ProcessRequest& request) noexcept {
    return request.cancellation && request.cancellation->load(std::memory_order_relaxed);
}
#ifdef _WIN32
struct Handle {
    HANDLE value{};
    ~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    explicit Handle(HANDLE handle = nullptr) : value(handle) {}
};
std::wstring wide(const std::string& text) {
    if (text.empty()) return {};
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (!count) return {};
    std::wstring result(static_cast<std::size_t>(count), L'\0');
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), result.data(), count)) return {};
    return result;
}
// CRT argv quoting rule. Shell
// metacharacters remain literal characters; trailing slashes are preserved.
std::wstring quote(const std::wstring& argument) {
    std::wstring result{L"\""};
    std::size_t slashes = 0;
    for (wchar_t c : argument) {
        if (c == L'\\') { ++slashes; continue; }
        result.append(slashes * (c == L'"' ? 2U : 1U), L'\\');
        if (c == L'"') result.push_back(L'\\');
        result.push_back(c);
        slashes = 0;
    }
    result.append(slashes * 2U, L'\\');
    result.push_back(L'"');
    return result;
}
#elif defined(__unix__) || defined(__APPLE__)
// Serialize our non-atomic pipe/fcntl fallback and launch setup. No user callback
// runs under this lock. The forked monitor uses only async-signal-safe operations.
std::mutex process_launch_mutex;
struct Descriptor {
    int value{-1};
    ~Descriptor() { if (value >= 0) (void)close(value); }
    void reset() noexcept { if (value >= 0) (void)close(value); value = -1; }
};
struct ProcessGroup {
    pid_t leader{0};
    bool group_ready{false};
    void terminate() const noexcept {
        if (leader > 0) (void)kill(group_ready ? -leader : leader, SIGKILL);
    }
    bool reap() noexcept {
        if (leader <= 0) return true;
        int status = 0;
        pid_t result;
        do { result = waitpid(leader, &status, 0); } while (result < 0 && errno == EINTR);
        const bool ok = result == leader;
        leader = 0;
        return ok;
    }
    ~ProcessGroup() { terminate(); (void)reap(); }
};
// Drop inherited lifetime writers, including writers owned by concurrent calls.
// Otherwise a monitor could itself keep another scope alive after its caller dies.
bool snapshot_descriptors(std::vector<int>& descriptors) {
#ifdef __linux__
    DIR* directory = opendir("/proc/self/fd");
#else
    DIR* directory = opendir("/dev/fd");
#endif
    if (!directory) return false;
    struct DirectoryCleanup { DIR* value; ~DirectoryCleanup() { (void)closedir(value); } } cleanup{directory};
    for (;;) {
        errno = 0;
        const auto* entry = readdir(directory);
        if (!entry) return errno == 0;
        char* end = nullptr;
        const auto descriptor = std::strtol(entry->d_name, &end, 10);
        if (end != entry->d_name && *end == '\0' && descriptor >= 0 && descriptor <= std::numeric_limits<int>::max())
            descriptors.push_back(static_cast<int>(descriptor));
    }
}
struct SignalMaskRestore {
    sigset_t previous{};
    bool active{false};
    bool restore() noexcept {
        if (!active) return true;
        if (pthread_sigmask(SIG_SETMASK, &previous, nullptr) != 0) return false;
        active = false; return true;
    }
    ~SignalMaskRestore() { (void)restore(); }
};
void close_monitor_descriptors(int keep, const int* descriptors, std::size_t count) noexcept {
#if defined(SYS_close_range) && !defined(VANTA_PROCESS_FORCE_DESCRIPTOR_FALLBACK)
    const bool lower = keep == 0 || syscall(SYS_close_range, 0U, static_cast<unsigned>(keep - 1), 0U) == 0;
    const bool upper = syscall(SYS_close_range, static_cast<unsigned>(keep) + 1U, ~0U, 0U) == 0;
    if (lower && upper) return;
#endif
    for (std::size_t i = 0; i < count; ++i)
        if (descriptors[i] != keep) (void)close(descriptors[i]);
}
[[noreturn]] void monitor_lifetime(int pipe_read, const int* descriptors, std::size_t count) noexcept {
    if (setpgid(0, 0) != 0 || getpgrp() != getpid()) _exit(127);
    close_monitor_descriptors(pipe_read, descriptors, count);
    char byte;
    for (;;) {
        const auto received = read(pipe_read, &byte, 1);
        if (received > 0 || (received < 0 && errno == EINTR)) continue;
        // The monitor owns this group and remains its leader until this kill.
        // EOF means the caller exited, even if another invocation killed it.
        (void)kill(0, SIGKILL);
        _exit(127);
    }
}
#endif
} // namespace

ProcessResult run_process(const ProcessRequest& request) {
    if (request.executable.empty() || request.executable.native().find(std::filesystem::path::value_type{}) != std::filesystem::path::string_type::npos ||
        request.timeout.count() <= 0 || request.timeout > std::chrono::minutes(1) || request.arguments.size() > 64U)
        return {.status = ProcessStatus::invalid_request, .diagnostic = "invalid process executable, timeout or argument count"};
    std::size_t argument_bytes = 0;
    for (const auto& argument : request.arguments) {
        if (argument.find('\0') != std::string::npos || argument.size() > 16'384U || argument_bytes > 24'000U - std::min(argument.size(), std::size_t{24'000U}))
            return {.status = ProcessStatus::invalid_request, .diagnostic = "process argument exceeds its bound"};
        argument_bytes += argument.size();
    }
    if (cancelled(request)) return {.status = ProcessStatus::cancelled, .diagnostic = "process cancelled before launch"};
    const auto deadline = std::chrono::steady_clock::now() + request.timeout;
#ifdef _WIN32
    std::wstring executable = request.executable.wstring();
    if (!request.executable.has_parent_path()) {
        std::vector<wchar_t> resolved(32'768U);
        const DWORD size = SearchPathW(nullptr, executable.c_str(), L".exe", static_cast<DWORD>(resolved.size()), resolved.data(), nullptr);
        if (!size || size >= resolved.size()) return {.diagnostic = "process executable unavailable"};
        executable.assign(resolved.data(), size);
    }
    std::wstring command = quote(executable);
    for (const auto& argument : request.arguments) {
        const auto converted = wide(argument);
        if (!argument.empty() && converted.empty()) return {.status = ProcessStatus::invalid_request, .diagnostic = "process argument is not UTF-8"};
        command += L" " + quote(converted);
    }
    if (command.size() >= 32'767U) return {.status = ProcessStatus::invalid_request, .diagnostic = "process command exceeds Windows bound"};
    Handle job(CreateJobObjectW(nullptr, nullptr));
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job.value || !SetInformationJobObject(job.value, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
        return {.diagnostic = "process lifetime Job could not be configured"};
    SECURITY_ATTRIBUTES attributes{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    Handle null_file(CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                &attributes, OPEN_EXISTING, 0U, nullptr));
    if (null_file.value == INVALID_HANDLE_VALUE) return {.diagnostic = "process standard streams could not be isolated"};
    SIZE_T attribute_bytes = 0;
    InitializeProcThreadAttributeList(nullptr, 1U, 0U, &attribute_bytes);
    std::vector<std::uint8_t> storage(attribute_bytes);
    auto* list = reinterpret_cast<PPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if (!InitializeProcThreadAttributeList(list, 1U, 0U, &attribute_bytes)) return {.diagnostic = "process handle policy unavailable"};
    struct AttributesCleanup { PPROC_THREAD_ATTRIBUTE_LIST value; ~AttributesCleanup() { DeleteProcThreadAttributeList(value); } } cleanup{list};
    if (!UpdateProcThreadAttribute(list, 0U, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &null_file.value, sizeof(HANDLE), nullptr, nullptr))
        return {.diagnostic = "process handle policy could not be configured"};
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = startup.StartupInfo.hStdOutput = startup.StartupInfo.hStdError = null_file.value;
    startup.lpAttributeList = list;
    PROCESS_INFORMATION info{};
    if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, TRUE,
                        CREATE_SUSPENDED | CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT,
                        nullptr, nullptr, &startup.StartupInfo, &info)) return {.diagnostic = "process launch failed"};
    Handle process(info.hProcess), thread(info.hThread);
    if (!AssignProcessToJobObject(job.value, process.value)) {
        TerminateProcess(process.value, ERROR_CANCELLED);
        WaitForSingleObject(process.value, 5'000U);
        return {.diagnostic = "process could not enter lifetime Job"};
    }
    auto terminate = [&]() {
        TerminateJobObject(job.value, ERROR_CANCELLED);
        return WaitForSingleObject(process.value, 5'000U) == WAIT_OBJECT_0;
    };
    if (ResumeThread(thread.value) == static_cast<DWORD>(-1)) {
        terminate();
        return {.diagnostic = "process could not resume"};
    }
    for (;;) {
        try { if (request.on_poll) request.on_poll(); }
        catch (...) {
            terminate();
            return {.status = ProcessStatus::wait_failed, .diagnostic = "process host pump failed"};
        }
        const DWORD wait = WaitForSingleObject(process.value, 10U);
        if (wait == WAIT_OBJECT_0) {
            DWORD exit_code = 0;
            if (!GetExitCodeProcess(process.value, &exit_code)) return {.status = ProcessStatus::wait_failed, .diagnostic = "process exit status unavailable"};
            return {.status = ProcessStatus::exited, .exit_code = exit_code};
        }
        if (wait != WAIT_TIMEOUT) {
            terminate();
            return {.status = ProcessStatus::wait_failed, .diagnostic = "process wait failed"};
        }
        const bool stop = cancelled(request);
        if (stop || std::chrono::steady_clock::now() >= deadline) {
            if (!terminate()) return {.status = ProcessStatus::wait_failed, .diagnostic = "process cleanup failed"};
            return {.status = stop ? ProcessStatus::cancelled : ProcessStatus::timed_out,
                    .diagnostic = stop ? "process cancelled" : "process deadline exceeded"};
        }
    }
#elif defined(__unix__) || defined(__APPLE__)
    std::vector<std::string> values{request.executable.string()};
    values.insert(values.end(), request.arguments.begin(), request.arguments.end());
    std::vector<char*> argv;
    for (auto& value : values) argv.push_back(value.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attributes;
    if (posix_spawn_file_actions_init(&actions) != 0) return {.diagnostic = "process stream policy unavailable"};
    struct ActionsCleanup { posix_spawn_file_actions_t* value; ~ActionsCleanup() { posix_spawn_file_actions_destroy(value); } } actions_cleanup{&actions};
    if (posix_spawnattr_init(&attributes) != 0) return {.diagnostic = "process group policy unavailable"};
    struct SpawnCleanup { posix_spawnattr_t* value; ~SpawnCleanup() { posix_spawnattr_destroy(value); } } attr_cleanup{&attributes};
    struct sigaction child_action{};
    if (sigaction(SIGCHLD, nullptr, &child_action) != 0 || child_action.sa_handler == SIG_IGN ||
        (child_action.sa_flags & SA_NOCLDWAIT) != 0)
        return {.diagnostic = "process ownership requires SIGCHLD without automatic child reaping"};
    std::unique_lock launch_lock(process_launch_mutex);
    int lifetime_pipe[2];
#ifdef __linux__
    if (pipe2(lifetime_pipe, O_CLOEXEC) != 0)
#else
    if (pipe(lifetime_pipe) != 0)
#endif
        return {.diagnostic = "process lifetime pipe unavailable"};
    Descriptor lifetime_read{lifetime_pipe[0]}, lifetime_write{lifetime_pipe[1]};
#ifndef __linux__
    if (fcntl(lifetime_read.value, F_SETFD, FD_CLOEXEC) != 0 ||
        fcntl(lifetime_write.value, F_SETFD, FD_CLOEXEC) != 0)
        return {.diagnostic = "process lifetime pipe isolation failed"};
#endif
    // Snapshot actual open descriptors, not RLIMIT_NOFILE: an existing writer
    // can remain above a limit lowered by the host. The launch lock prevents
    // another wrapper call from creating a new lifetime writer before fork.
    std::vector<int> descriptors;
    if (!snapshot_descriptors(descriptors)) return {.diagnostic = "process descriptor inventory unavailable"};
    sigset_t blocked{};
    if (sigemptyset(&blocked) != 0 || sigaddset(&blocked, SIGHUP) != 0)
        return {.diagnostic = "process lifetime signal policy unavailable"};
    SignalMaskRestore mask;
    if (pthread_sigmask(SIG_BLOCK, &blocked, &mask.previous) != 0)
        return {.diagnostic = "process lifetime signal policy unavailable"};
    mask.active = true;
    const pid_t monitor = fork();
    if (monitor == 0) monitor_lifetime(lifetime_read.value, descriptors.data(), descriptors.size());
    ProcessGroup group{monitor > 0 ? monitor : 0};
    // Only the monitor keeps SIGHUP blocked. This protects orphaned groups with
    // stopped members without changing the executable's inherited signal mask.
    if (!mask.restore()) return {.diagnostic = "process caller signal mask could not be restored"};
    if (monitor < 0) return {.diagnostic = "process lifetime monitor unavailable"};
    lifetime_read.reset();
    // The parent also establishes the group before placing the executable in it.
    // The group leader stays owned and unreaped until all explicit cleanup ends.
    if (setpgid(monitor, monitor) != 0) return {.diagnostic = "process group setup failed"};
    group.group_ready = true;
    if (posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0) ||
        posix_spawn_file_actions_addopen(&actions, 1, "/dev/null", O_WRONLY, 0) ||
        posix_spawn_file_actions_addopen(&actions, 2, "/dev/null", O_WRONLY, 0) ||
        posix_spawnattr_setpgroup(&attributes, monitor) || posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP))
        return {.diagnostic = "process containment setup failed"};
    pid_t child = 0;
    if (posix_spawnp(&child, argv.front(), &actions, &attributes, argv.data(), environ) != 0)
        return {.diagnostic = "process launch failed"};
    launch_lock.unlock();
    auto terminate = [&]() { group.terminate(); };
    auto reap = [&]() {
        int status = 0;
        pid_t result;
        do { result = waitpid(child, &status, 0); } while (result < 0 && errno == EINTR);
        const bool monitor_reaped = group.reap();
        return result == child && monitor_reaped;
    };
    for (;;) {
        try { if (request.on_poll) request.on_poll(); }
        catch (...) {
            terminate(); reap();
            return {.status = ProcessStatus::wait_failed, .diagnostic = "process host pump failed"};
        }
        siginfo_t info{};
        const int result = waitid(P_PID, static_cast<id_t>(child), &info, WEXITED | WNOHANG | WNOWAIT);
        if (result == 0 && info.si_pid == child) {
            // Keep both owned children unreaped until the monitor's group is
            // killed, so PID/group reuse cannot redirect cleanup at strangers.
            terminate();
            if (!reap()) return {.status = ProcessStatus::wait_failed, .diagnostic = "process cleanup failed"};
            return {.status = ProcessStatus::exited,
                    .exit_code = info.si_code == CLD_EXITED ? static_cast<std::uint32_t>(info.si_status) : 128U + static_cast<std::uint32_t>(info.si_status)};
        }
        if (result < 0 && errno != EINTR) {
            terminate(); reap();
            return {.status = ProcessStatus::wait_failed, .diagnostic = "process wait failed"};
        }
        const bool stop = cancelled(request);
        if (stop || std::chrono::steady_clock::now() >= deadline) {
            terminate();
            if (!reap()) return {.status = ProcessStatus::wait_failed, .diagnostic = "process cleanup failed"};
            return {.status = stop ? ProcessStatus::cancelled : ProcessStatus::timed_out,
                    .diagnostic = stop ? "process cancelled" : "process deadline exceeded"};
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
#else
    return {.status = ProcessStatus::unsupported, .diagnostic = "process invocation unsupported on this platform"};
#endif
}

} // namespace vanta::platform
