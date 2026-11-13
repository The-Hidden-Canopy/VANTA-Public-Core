#include "vanta/platform/process.hpp"

#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>
#if defined(__unix__) || defined(__APPLE__)
#include <cerrno>
#include <csignal>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/resource.h>
#endif

using namespace std::chrono_literals;
using namespace vanta::platform;

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
constexpr const char* hostile = "spaces & | ^ % $() quote\" trailing\\";
}

int main(int argc, char** argv) {
    if (argc > 1) {
        const std::string mode = argv[1];
        if (mode == "exit") return 7;
        if (mode == "argv") return argc == 3 && std::string(argv[2]) == hostile ? 0 : 9;
        if (mode == "sleep") { std::this_thread::sleep_for(5s); return 0; }
        if (mode == "write-later") {
            std::ofstream(std::string(argv[2])+".ready") << "started";
            std::this_thread::sleep_for(700ms);
            std::ofstream(argv[2]) << "descendant escaped";
            return 0;
        }
        if (mode == "tree") {
            return run_process({.executable = std::filesystem::absolute(argv[0]),
                                .arguments = {"write-later", argv[2]}, .timeout = 5s}).succeeded() ? 0 : 8;
        }
        if (mode == "deep-tree") {
            return run_process({.executable = std::filesystem::absolute(argv[0]),
                                .arguments = {"tree", argv[2]}, .timeout = 5s}).succeeded() ? 0 : 8;
        }
#if defined(__unix__) || defined(__APPLE__)
        if (mode == "signal") { (void)raise(SIGTERM); return 10; }
        if (mode == "hup-mask") {
            sigset_t mask{};if(pthread_sigmask(SIG_SETMASK,nullptr,&mask)!=0)return 14;
            return sigismember(&mask,SIGHUP)==std::stoi(argv[2])?0:15;
        }
        if (mode == "autoreap" || mode == "nocldwait") {
            struct sigaction action{};sigemptyset(&action.sa_mask);
            action.sa_handler=mode=="autoreap"?SIG_IGN:SIG_DFL;
            action.sa_flags=mode=="nocldwait"?SA_NOCLDWAIT:0;
            if(sigaction(SIGCHLD,&action,nullptr)!=0)return 16;
            const auto result=run_process({.executable=std::filesystem::absolute(argv[0]),.arguments={"exit"}});
            return result.status==ProcessStatus::launch_failed && result.diagnostic.find("SIGCHLD")!=std::string::npos?0:17;
        }
        if (mode == "write-stopped") {
            struct sigaction action{};action.sa_handler=SIG_IGN;sigemptyset(&action.sa_mask);
            if(sigaction(SIGHUP,&action,nullptr)!=0)return 18;
            std::ofstream(std::string(argv[2])+".ready") << "started";
            (void)raise(SIGSTOP);std::this_thread::sleep_for(700ms);
            std::ofstream(argv[2]) << "stopped descendant escaped";return 0;
        }
        if (mode == "tree-stopped")
            return run_process({.executable=std::filesystem::absolute(argv[0]),.arguments={"write-stopped",argv[2]},.timeout=5s}).succeeded()?0:19;
#ifdef __linux__
        if (mode == "wait-eof") {
            char byte;ssize_t n;
            do {n=read(std::stoi(argv[2]),&byte,1);}while(n<0 && errno==EINTR);
            return n==0?0:20;
        }
        if (mode == "high-fd-close") {
            int pipefd[2];if(pipe(pipefd)!=0)return 21;
            const int high=fcntl(pipefd[1],F_DUPFD_CLOEXEC,4096);close(pipefd[1]);if(high<0)return 22;
            const rlimit limit{256,256};if(setrlimit(RLIMIT_NOFILE,&limit)!=0)return 23;
            bool closed=false;
            const auto result=run_process({.executable=std::filesystem::absolute(argv[0]),.arguments={"wait-eof",std::to_string(pipefd[0])},.timeout=2s,
                .on_poll=[&] {if(!closed){close(high);closed=true;}}});
            if(!closed) close(high);
            close(pipefd[0]);return result.succeeded()?0:24;
        }
#endif
        if (mode == "leave-nested-caller") {
            // A raw child starts a managed nested invocation. Once the actual
            // descendant is ready, this outer executable exits normally.
            const auto executable=std::filesystem::absolute(argv[0]);
            const auto nested=fork();
            if(nested<0) return 11;
            if(nested==0) {
                const auto result=run_process({.executable=executable,.arguments={"tree",argv[2]},.timeout=5s});
                _exit(result.succeeded()?0:12);
            }
            const auto ready=std::filesystem::path(std::string(argv[2])+".ready");
            const auto until=std::chrono::steady_clock::now()+3s;
            while(!std::filesystem::exists(ready) && std::chrono::steady_clock::now()<until)
                std::this_thread::sleep_for(2ms);
            return std::filesystem::exists(ready)?0:13;
        }
#endif
        return 3;
    }
    try {
        const auto executable = std::filesystem::absolute(argv[0]);
        require(run_process({.executable = executable, .arguments = {"argv", hostile}}).succeeded(), "argv must survive literal shell metacharacters and quotes");
        auto result = run_process({.executable = executable, .arguments = {"exit"}});
        require(result.status == ProcessStatus::exited && result.exit_code == 7, "nonzero child exit must not become success");
        require(run_process({.executable = executable, .timeout = 0ms}).status == ProcessStatus::invalid_request, "zero timeout must fail closed");
        require(run_process({.executable = executable, .arguments = {std::string("a\0b", 3)}}).status == ProcessStatus::invalid_request, "embedded NUL must be rejected");
        require(run_process({.executable = "vanta-definitely-missing-executable"}).status == ProcessStatus::launch_failed, "missing executable must fail");
        const auto started = std::chrono::steady_clock::now();
        require(run_process({.executable = executable, .arguments = {"sleep"}, .timeout = 80ms}).status == ProcessStatus::timed_out, "sleeping child must time out");
        unsigned polls = 0;
        const auto owner = std::this_thread::get_id();
        require(run_process({.executable = executable, .arguments = {"sleep"}, .timeout = 80ms,
            .on_poll = [&] { require(std::this_thread::get_id() == owner, "process pump must remain on caller thread"); ++polls; }}).status == ProcessStatus::timed_out && polls > 0,
            "host service pump must run while waiting");
        require(run_process({.executable = executable, .arguments = {"sleep"}, .timeout = 5s,
            .on_poll = [] { throw std::runtime_error("fixture pump failure"); }}).status == ProcessStatus::wait_failed,
            "throwing host pump must abort and reap the child");
        require(std::chrono::steady_clock::now() - started < 3s, "timeout and reap must be bounded");
        std::atomic<bool> cancellation{true};
        require(run_process({.executable = executable, .cancellation = &cancellation}).status == ProcessStatus::cancelled, "prelaunch cancellation must fail closed");
        cancellation = false;
        std::jthread cancel_thread([&] { std::this_thread::sleep_for(80ms); cancellation = true; });
        require(run_process({.executable = executable, .arguments = {"sleep"}, .timeout = 5s, .cancellation = &cancellation}).status == ProcessStatus::cancelled, "live process cancellation must reap the child");
        const auto scratch = std::filesystem::temp_directory_path() /
            ("vanta-process-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directory(scratch);
        struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code ec; std::filesystem::remove_all(path, ec); } } cleanup{scratch};
        const auto sentinel = scratch / "must-not-exist.txt";
        auto utf8 = sentinel.u8string();
        const std::string path(reinterpret_cast<const char*>(utf8.data()), utf8.size());
        require(run_process({.executable = executable, .arguments = {"tree", path}, .timeout = 200ms}).status == ProcessStatus::timed_out, "process tree must time out");
        std::this_thread::sleep_for(900ms);
        require(!std::filesystem::exists(sentinel), "descendant must not outlive timed-out parent");
        require(std::filesystem::exists(sentinel.string()+".ready"), "nested descendant must have started before timeout");
#if defined(__unix__) || defined(__APPLE__)
        sigset_t original_mask{};require(pthread_sigmask(SIG_SETMASK,nullptr,&original_mask)==0,"query caller signal mask");
        require(run_process({.executable=executable,.arguments={"hup-mask",std::to_string(sigismember(&original_mask,SIGHUP))}}).succeeded(),
                "executable must inherit original caller signal mask");
        for(const auto mode:{"autoreap","nocldwait"})
            require(run_process({.executable=executable,.arguments={mode}}).succeeded(),"automatic reaping must be rejected before launch");
#ifdef __linux__
        require(run_process({.executable=executable,.arguments={"high-fd-close"},.timeout=5s}).succeeded(),
                "monitor must not retain descriptors above a lowered hard limit");
#endif
        const auto stopped_tree=scratch/"stopped.txt";
        require(run_process({.executable=executable,.arguments={"tree-stopped",stopped_tree.string()},.timeout=200ms}).status==ProcessStatus::timed_out,
                "stopped nested caller tree must time out");
        const auto deep= scratch/"deep.txt";
        require(run_process({.executable=executable,.arguments={"deep-tree",deep.string()},.timeout=200ms}).status==ProcessStatus::timed_out,
                "deep nested invocation must time out");
        const auto cancelled_tree=scratch/"cancelled.txt";
        std::atomic<bool> cancel_nested{false};
        const auto cancelled_result=run_process({.executable=executable,.arguments={"deep-tree",cancelled_tree.string()},.timeout=5s,
            .cancellation=&cancel_nested,.on_poll=[&] {if(std::filesystem::exists(cancelled_tree.string()+".ready")) cancel_nested=true;}});
        require(cancelled_result.status==ProcessStatus::cancelled,"nested cancellation must preserve status");
        const auto throwing_tree=scratch/"throwing.txt";
        require(run_process({.executable=executable,.arguments={"deep-tree",throwing_tree.string()},.timeout=5s,
            .on_poll=[&] {if(std::filesystem::exists(throwing_tree.string()+".ready")) throw std::runtime_error("nested pump failure");}}).status==ProcessStatus::wait_failed,
                "nested host-pump failure must abort the owned tree");
        const auto completed_tree=scratch/"completed.txt";
        require(run_process({.executable=executable,.arguments={"leave-nested-caller",completed_tree.string()},.timeout=5s}).succeeded(),
                "outer executable completion must preserve its real exit code");
        const auto parallel_a=scratch/"parallel-a.txt",parallel_b=scratch/"parallel-b.txt";
        ProcessResult result_a,result_b;
        {
            std::jthread a([&] {result_a=run_process({.executable=executable,.arguments={"deep-tree",parallel_a.string()},.timeout=200ms});});
            std::jthread b([&] {result_b=run_process({.executable=executable,.arguments={"deep-tree",parallel_b.string()},.timeout=200ms});});
        }
        require(result_a.status==ProcessStatus::timed_out && result_b.status==ProcessStatus::timed_out,"concurrent owned trees time out independently");
        std::this_thread::sleep_for(900ms);
        for(const auto& descendant_path:{stopped_tree,deep,cancelled_tree,throwing_tree,completed_tree,parallel_a,parallel_b}) {
            require(std::filesystem::exists(descendant_path.string()+".ready"),"nested fixture must really start its final descendant");
            require(!std::filesystem::exists(descendant_path),"managed nested descendant survived cleanup");
        }
        require(run_process({.executable=executable,.arguments={"signal"}}).exit_code==128U+SIGTERM,"signal exit status must be preserved");
        for(int i=0;i<12;++i)
            require(run_process({.executable=executable,.arguments={"exit"}}).exit_code==7,"repeated exit status must be preserved");
        int status=0;errno=0;
        require(waitpid(-1,&status,WNOHANG)==-1 && errno==ECHILD,"direct executable and monitor children must all be reaped");
#endif
        std::cout << "bounded platform process tests passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
