#pragma once
// src/build/process_watchdog.hpp — Cross-Platform Supervised Process Runner (Timeout + RSS Watchdog + Symbolized Crash Traces)

#include "../frontend/display_path.hpp"
#include "symbolizer.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <mutex>
#if __has_include(<print>)
#include <print>
#endif
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <psapi.h>
#  if __has_include(<dbghelp.h>)
#    include <dbghelp.h>
#    define CFIRE_WATCHDOG_HAS_DBGHELP_H 1
#  endif
#else
#  include <errno.h>
#  include <fcntl.h>
#  include <poll.h>
#  include <signal.h>
#  include <sys/types.h>
#  include <sys/wait.h>
#  include <unistd.h>
#  if defined(__APPLE__)
#    include <TargetConditionals.h>
#    if !defined(TARGET_OS_IPHONE) || !TARGET_OS_IPHONE
#      include <libproc.h>
#    endif
#  endif
#endif

namespace cfire::build {

struct WatchdogSpec {
    std::filesystem::path executable{};
    std::vector<std::string> args{};
    std::uint64_t timeout_sec{0};   // 0 = unlimited
    std::uint64_t mem_limit_mb{0};  // 0 = unlimited
    bool stream_live{true};
    bool json_mode{false};
    bool inherit_stdio{false};      // Direct TTY/stdin/stdout/stderr inheritance (for default `cfire run`)
    std::string label{"process"};
    cfire::frontend::DisplayPathAnchors display_anchors{};
};

struct WatchdogResult {
    int exit_code{0};
    bool timed_out{false};
    bool oom_killed{false};
    bool killed_by_sigkill{false};
    std::uint64_t elapsed_ms{0};
    std::uint64_t peak_rss_bytes{0};
    std::string active_test{};
    std::string output{};
    std::string diagnostic{};
};

namespace watchdog_detail {

inline void track_active_test_lines(
    std::string_view chunk,
    std::string& line_buf,
    std::string& active_test
) {
    for (char c : chunk) {
        if (c == '\n') {
            std::string_view lv(line_buf);
            if (!lv.empty() && lv.back() == '\r') lv.remove_suffix(1);
            if (lv.starts_with("=== RUN   ")) {
                active_test = std::string(lv.substr(10));
            } else if (lv.starts_with("=== BENCH ")) {
                active_test = std::string(lv.substr(10));
            }
            line_buf.clear();
        } else if (c != '\r') {
            if (line_buf.size() < 4096) line_buf.push_back(c);
        }
    }
}

[[nodiscard]] inline auto format_watchdog_diagnostic(
    const WatchdogSpec& spec,
    const WatchdogResult& res
) -> std::string {
    const double peak_mb = static_cast<double>(res.peak_rss_bytes) / (1024.0 * 1024.0);
    std::string active_note = res.active_test.empty()
        ? std::string{}
        : std::format(", active test: \"{}\"", res.active_test);
    if (res.timed_out) {
        return std::format(
            "error: {} timed out after {}s (elapsed {:.2f}s{}; increase with --timeout <secs> or build.Test.Timeout, or pass --timeout 0 to disable)",
            spec.label,
            spec.timeout_sec,
            static_cast<double>(res.elapsed_ms) / 1000.0,
            active_note);
    }
    if (res.oom_killed) {
        return std::format(
            "error: {} exceeded memory limit (peak {:.1f} MB > {} MB{}; increase with --mem-limit <MB> or build.Test.MemLimit, or pass --mem-limit 0 to disable)",
            spec.label,
            peak_mb,
            spec.mem_limit_mb,
            active_note);
    }
    if (res.killed_by_sigkill) {
        return std::format(
            "error: {} terminated by SIGKILL (likely OS out-of-memory killer, last peak RSS {:.1f} MB{})",
            spec.label,
            peak_mb,
            active_note);
    }
    return {};
}

struct MetaTempFileGuard {
    std::filesystem::path path{};
    MetaTempFileGuard() {
        static std::atomic<std::uint64_t> seq{0};
        std::error_code ec;
        auto dir = std::filesystem::temp_directory_path(ec);
        if (ec || dir.empty()) return;
#if defined(_WIN32)
        unsigned long pid_v = ::GetCurrentProcessId();
#else
        unsigned long pid_v = static_cast<unsigned long>(::getpid());
#endif
        path = dir / std::format("cfire-bt-{}-{}.meta", pid_v, seq.fetch_add(1, std::memory_order_relaxed));
        std::filesystem::remove(path, ec);
    }
    ~MetaTempFileGuard() {
        if (!path.empty()) {
            std::error_code ec;
            std::filesystem::remove(path, ec);
        }
    }
};

[[nodiscard]] inline auto meta_file_ready(const std::filesystem::path& p) noexcept -> bool {
    if (p.empty()) return false;
    std::error_code ec;
    return std::filesystem::is_regular_file(p, ec) && std::filesystem::file_size(p, ec) > 0;
}

inline void emit_symbolized_meta_if_present(
    const WatchdogSpec& spec,
    const std::filesystem::path& exe_path,
    const std::filesystem::path& meta_path,
    const std::optional<BacktraceMeta>& captured_meta,
    WatchdogResult& res,
    std::FILE* stream_target
) {
    std::optional<BacktraceMeta> meta;
    if (meta_file_ready(meta_path)) {
        meta = parse_bt_meta_file(meta_path);
    } else if (captured_meta && !captured_meta->frames.empty()) {
        meta = captured_meta;
    }
    if (!meta || meta->frames.empty()) return;
    if (meta->active_test.empty() && !res.active_test.empty()) {
        meta->active_test = res.active_test;
    }
    std::string bt = symbolize_backtrace(exe_path, *meta, spec.display_anchors);
    if (bt.empty()) return;
    res.output.append(bt);
    if (spec.stream_live && !spec.json_mode && stream_target) {
        std::fwrite(bt.data(), 1, bt.size(), stream_target);
        std::fflush(stream_target);
    }
}

#if defined(_WIN32)
[[nodiscard]] inline auto capture_remote_win32_meta(HANDLE hProc, HANDLE hThread) -> std::optional<BacktraceMeta> {
#if defined(CFIRE_WATCHDOG_HAS_DBGHELP_H)
    HMODULE mod = ::LoadLibraryA("dbghelp.dll");
    if (!mod) return std::nullopt;
    using SymInitFn = BOOL(__stdcall*)(HANDLE, PCSTR, BOOL);
    using SymCleanupFn = BOOL(__stdcall*)(HANDLE);
    using StackWalk64Fn = BOOL(__stdcall*)(DWORD, HANDLE, HANDLE, LPSTACKFRAME64, PVOID, PREAD_PROCESS_MEMORY_ROUTINE64, PFUNCTION_TABLE_ACCESS_ROUTINE64, PGET_MODULE_BASE_ROUTINE64, PTRANSLATE_ADDRESS_ROUTINE64);
    auto sym_init = reinterpret_cast<SymInitFn>(reinterpret_cast<void*>(::GetProcAddress(mod, "SymInitialize")));
    auto sym_cleanup = reinterpret_cast<SymCleanupFn>(reinterpret_cast<void*>(::GetProcAddress(mod, "SymCleanup")));
    auto stack_walk = reinterpret_cast<StackWalk64Fn>(reinterpret_cast<void*>(::GetProcAddress(mod, "StackWalk64")));
    auto fn_tbl = reinterpret_cast<PFUNCTION_TABLE_ACCESS_ROUTINE64>(reinterpret_cast<void*>(::GetProcAddress(mod, "SymFunctionTableAccess64")));
    auto get_base = reinterpret_cast<PGET_MODULE_BASE_ROUTINE64>(reinterpret_cast<void*>(::GetProcAddress(mod, "SymGetModuleBase64")));
    if (!sym_init || !stack_walk || !fn_tbl || !get_base) return std::nullopt;

    if (::SuspendThread(hThread) == static_cast<DWORD>(-1)) return std::nullopt;
    CONTEXT ctx{};
    ctx.ContextFlags = CONTEXT_FULL;
    if (!::GetThreadContext(hThread, &ctx)) {
        ::ResumeThread(hThread);
        return std::nullopt;
    }

    (void)sym_init(hProc, nullptr, TRUE);

    DWORD64 main_base = 0;
    DWORD64 main_end = 0;
    HMODULE hmods[1]{};
    DWORD cb_needed = 0;
    if (::K32EnumProcessModules(hProc, hmods, sizeof(hmods), &cb_needed) && cb_needed >= sizeof(HMODULE)) {
        MODULEINFO mi{};
        if (::K32GetModuleInformation(hProc, hmods[0], &mi, sizeof(mi))) {
            main_base = reinterpret_cast<std::uintptr_t>(mi.lpBaseOfDll);
            main_end = main_base + mi.SizeOfImage;
        }
    }

    STACKFRAME64 sf{};
#if defined(_M_AMD64) || defined(__x86_64__)
    const DWORD mach = IMAGE_FILE_MACHINE_AMD64;
    sf.AddrPC.Offset = ctx.Rip;
    sf.AddrFrame.Offset = ctx.Rsp;
    sf.AddrStack.Offset = ctx.Rsp;
#elif defined(_M_ARM64) || defined(__aarch64__)
    const DWORD mach = IMAGE_FILE_MACHINE_ARM64;
    sf.AddrPC.Offset = ctx.Pc;
    sf.AddrFrame.Offset = ctx.Fp;
    sf.AddrStack.Offset = ctx.Sp;
#else
    if (sym_cleanup) sym_cleanup(hProc);
    ::ResumeThread(hThread);
    return std::nullopt;
#endif
    sf.AddrPC.Mode = AddrModeFlat;
    sf.AddrFrame.Mode = AddrModeFlat;
    sf.AddrStack.Mode = AddrModeFlat;

    BacktraceMeta meta;
    meta.base = main_base;
    for (int i = 0; i < 48; ++i) {
        if (!stack_walk(mach, hProc, hThread, &sf, &ctx, nullptr, fn_tbl, get_base, nullptr)) break;
        if (sf.AddrPC.Offset == 0) break;
        RawBacktraceFrame rf;
        rf.pc = sf.AddrPC.Offset;
        rf.in_main_exe = (main_base != 0 && sf.AddrPC.Offset >= main_base && sf.AddrPC.Offset < main_end);
        meta.frames.push_back(std::move(rf));
    }

    if (sym_cleanup) sym_cleanup(hProc);
    ::ResumeThread(hThread);
    if (meta.frames.empty()) return std::nullopt;
    return meta;
#else
    (void)hProc; (void)hThread;
    return std::nullopt;
#endif
}
#endif

#if !defined(_WIN32)
[[nodiscard]] inline auto sample_pid_rss_bytes(pid_t pid) noexcept -> std::uint64_t {
    if (pid <= 0) return 0;
#if defined(__APPLE__) && (!defined(TARGET_OS_IPHONE) || !TARGET_OS_IPHONE)
    rusage_info_v0 ri{};
    if (::proc_pid_rusage(pid, RUSAGE_INFO_V0, reinterpret_cast<rusage_info_t*>(&ri)) == 0) {
        return static_cast<std::uint64_t>(ri.ri_phys_footprint);
    }
    return 0;
#elif defined(__linux__)
    std::string path = std::format("/proc/{}/statm", static_cast<long>(pid));
    std::FILE* f = std::fopen(path.c_str(), "r");
    if (!f) return 0;
    unsigned long size_pages = 0;
    unsigned long resident_pages = 0;
    int scanned = std::fscanf(f, "%lu %lu", &size_pages, &resident_pages);
    std::fclose(f);
    if (scanned == 2) {
        long ps = ::sysconf(_SC_PAGESIZE);
        if (ps > 0) return static_cast<std::uint64_t>(resident_pages) * static_cast<std::uint64_t>(ps);
    }
    return 0;
#else
    (void)pid;
    return 0;
#endif
}
#endif

} // namespace watchdog_detail

[[nodiscard]] inline auto run_supervised_process(const WatchdogSpec& spec) -> WatchdogResult {
    WatchdogResult res;
    auto start_tp = std::chrono::steady_clock::now();
    watchdog_detail::MetaTempFileGuard meta_guard;

#if defined(_WIN32)
    auto to_wide = [](std::string_view u8) -> std::wstring {
        if (u8.empty()) return {};
        int n = ::MultiByteToWideChar(CP_UTF8, 0, u8.data(), static_cast<int>(u8.size()), nullptr, 0);
        if (n <= 0) return {};
        std::wstring w(static_cast<std::size_t>(n), L'\0');
        ::MultiByteToWideChar(CP_UTF8, 0, u8.data(), static_cast<int>(u8.size()), w.data(), n);
        return w;
    };
    auto quote_win_arg = [](std::string_view a) -> std::string {
        bool need_quote = a.empty() || a.find_first_of(" \t\n\v\"") != std::string_view::npos;
        if (!need_quote) return std::string(a);
        std::string out = "\"";
        std::size_t bs = 0;
        for (char c : a) {
            if (c == '\\') {
                ++bs;
            } else if (c == '"') {
                out.append(bs * 2 + 1, '\\');
                out.push_back('"');
                bs = 0;
            } else {
                out.append(bs, '\\');
                out.push_back(c);
                bs = 0;
            }
        }
        out.append(bs * 2, '\\');
        out.push_back('"');
        return out;
    };

    auto save_and_set_env = [&](const char* name, std::string_view val, std::pair<bool, std::string>& saved) {
        char buf[1024]{};
        DWORD n = ::GetEnvironmentVariableA(name, buf, sizeof(buf));
        if (n > 0 && n < sizeof(buf)) saved = {true, std::string(buf, n)};
        if (!val.empty()) ::SetEnvironmentVariableA(name, std::string(val).c_str());
    };
    auto restore_env = [](const char* name, const std::pair<bool, std::string>& saved) {
        ::SetEnvironmentVariableA(name, saved.first ? saved.second.c_str() : nullptr);
    };

    std::pair<bool, std::string> saved_sup{false, ""};
    std::pair<bool, std::string> saved_meta{false, ""};
    std::pair<bool, std::string> saved_to{false, ""};
    std::pair<bool, std::string> saved_ml{false, ""};

    save_and_set_env("CFIRE_SUPERVISED", "1", saved_sup);
    if (!meta_guard.path.empty()) {
        save_and_set_env("CFIRE_BT_META_FILE", meta_guard.path.string(), saved_meta);
    }
    if (spec.timeout_sec > 0) save_and_set_env("CFIRE_TIMEOUT_SEC", std::to_string(spec.timeout_sec), saved_to);
    if (spec.mem_limit_mb > 0) save_and_set_env("CFIRE_MEM_LIMIT_MB", std::to_string(spec.mem_limit_mb), saved_ml);

    std::string cmd_exe_path = spec.executable.string();
    {
        std::error_code exe_ec;
        if (!std::filesystem::exists(spec.executable, exe_ec) && spec.executable.extension() != ".exe") {
            std::filesystem::path with_exe(spec.executable.string() + ".exe");
            if (std::filesystem::exists(with_exe, exe_ec)) {
                cmd_exe_path = with_exe.string();
            }
        }
    }
    std::string cmdline = quote_win_arg(cmd_exe_path);
    for (const auto& a : spec.args) {
        cmdline += ' ';
        cmdline += quote_win_arg(a);
    }
    std::wstring wcmd = to_wide(cmdline);
    std::wstring wexe = to_wide(cmd_exe_path);

    if (spec.inherit_stdio && spec.timeout_sec == 0 && spec.mem_limit_mb == 0) {
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        BOOL ok = ::CreateProcessW(
            wexe.c_str(), wcmd.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi);
        restore_env("CFIRE_SUPERVISED", saved_sup);
        if (!meta_guard.path.empty()) restore_env("CFIRE_BT_META_FILE", saved_meta);
        if (spec.timeout_sec > 0) restore_env("CFIRE_TIMEOUT_SEC", saved_to);
        if (spec.mem_limit_mb > 0) restore_env("CFIRE_MEM_LIMIT_MB", saved_ml);
        if (!ok) {
            res.exit_code = 1;
            res.diagnostic = std::format("error: failed to launch '{}'", spec.executable.string());
            std::println(stderr, "{}", res.diagnostic);
            return res;
        }
        ::WaitForSingleObject(pi.hProcess, INFINITE);
        DWORD raw_rc = 1;
        if (::GetExitCodeProcess(pi.hProcess, &raw_rc)) res.exit_code = static_cast<int>(raw_rc);
        ::CloseHandle(pi.hThread);
        ::CloseHandle(pi.hProcess);
        res.elapsed_ms = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start_tp).count());
        watchdog_detail::emit_symbolized_meta_if_present(spec, cmd_exe_path, meta_guard.path, std::nullopt, res, stderr);
        return res;
    }

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE hRead = nullptr;
    HANDLE hWrite = nullptr;
    if (!::CreatePipe(&hRead, &hWrite, &sa, 0)) {
        restore_env("CFIRE_SUPERVISED", saved_sup);
        if (!meta_guard.path.empty()) restore_env("CFIRE_BT_META_FILE", saved_meta);
        if (spec.timeout_sec > 0) restore_env("CFIRE_TIMEOUT_SEC", saved_to);
        if (spec.mem_limit_mb > 0) restore_env("CFIRE_MEM_LIMIT_MB", saved_ml);
        res.exit_code = 1;
        res.diagnostic = std::format("error: CreatePipe failed for {}", spec.label);
        std::println(stderr, "{}", res.diagnostic);
        return res;
    }
    ::SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

    HANDLE hJob = ::CreateJobObjectW(nullptr, nullptr);
    if (hJob) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
        jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (spec.mem_limit_mb > 0) {
            jeli.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_JOB_MEMORY;
            jeli.JobMemoryLimit = static_cast<SIZE_T>(spec.mem_limit_mb) * 1024ULL * 1024ULL;
        }
        ::SetInformationJobObject(hJob, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli));
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = hWrite;
    si.hStdError = hWrite;
    si.hStdInput = ::GetStdHandle(STD_INPUT_HANDLE);

    PROCESS_INFORMATION pi{};
    BOOL ok = ::CreateProcessW(
        wexe.c_str(), wcmd.data(), nullptr, nullptr, TRUE,
        CREATE_SUSPENDED, nullptr, nullptr, &si, &pi);

    restore_env("CFIRE_SUPERVISED", saved_sup);
    if (!meta_guard.path.empty()) restore_env("CFIRE_BT_META_FILE", saved_meta);
    if (spec.timeout_sec > 0) restore_env("CFIRE_TIMEOUT_SEC", saved_to);
    if (spec.mem_limit_mb > 0) restore_env("CFIRE_MEM_LIMIT_MB", saved_ml);
    ::CloseHandle(hWrite);

    if (!ok) {
        ::CloseHandle(hRead);
        if (hJob) ::CloseHandle(hJob);
        res.exit_code = 1;
        res.diagnostic = std::format("error: failed to launch '{}'", spec.executable.string());
        std::println(stderr, "{}", res.diagnostic);
        return res;
    }

    if (hJob) ::AssignProcessToJobObject(hJob, pi.hProcess);
    ::ResumeThread(pi.hThread);
    start_tp = std::chrono::steady_clock::now();

    std::mutex out_mtx;
    std::string line_buf;
    std::thread reader([&]() {
        char buf[4096];
        DWORD nread = 0;
        while (::ReadFile(hRead, buf, sizeof(buf), &nread, nullptr) && nread > 0) {
            std::string_view sv(buf, nread);
            if (spec.stream_live) {
                std::fwrite(sv.data(), 1, sv.size(), stdout);
                std::fflush(stdout);
            }
            std::lock_guard<std::mutex> lk(out_mtx);
            res.output.append(sv);
            watchdog_detail::track_active_test_lines(sv, line_buf, res.active_test);
        }
    });

    bool exited = false;
    std::optional<BacktraceMeta> win_watchdog_meta;
    while (!exited) {
        DWORD w = ::WaitForSingleObject(pi.hProcess, 20);
        auto now = std::chrono::steady_clock::now();
        res.elapsed_ms = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(now - start_tp).count());

        PROCESS_MEMORY_COUNTERS pmc{};
        if (::K32GetProcessMemoryInfo(pi.hProcess, &pmc, sizeof(pmc))) {
            res.peak_rss_bytes = std::max<std::uint64_t>(res.peak_rss_bytes, pmc.WorkingSetSize);
        }

        if (w == WAIT_OBJECT_0) {
            exited = true;
            break;
        }
        if (spec.timeout_sec > 0 && res.elapsed_ms >= spec.timeout_sec * 1000ULL) {
            res.timed_out = true;
            res.exit_code = 124;
            win_watchdog_meta = watchdog_detail::capture_remote_win32_meta(pi.hProcess, pi.hThread);
            if (hJob) ::TerminateJobObject(hJob, 124);
            else ::TerminateProcess(pi.hProcess, 124);
            break;
        }
        if (spec.mem_limit_mb > 0 && res.peak_rss_bytes > spec.mem_limit_mb * 1024ULL * 1024ULL) {
            res.oom_killed = true;
            res.exit_code = 137;
            win_watchdog_meta = watchdog_detail::capture_remote_win32_meta(pi.hProcess, pi.hThread);
            if (hJob) ::TerminateJobObject(hJob, 137);
            else ::TerminateProcess(pi.hProcess, 137);
            break;
        }
    }

    ::WaitForSingleObject(pi.hProcess, 1000);
    DWORD raw_rc = 1;
    if (exited && ::GetExitCodeProcess(pi.hProcess, &raw_rc)) {
        res.exit_code = static_cast<int>(raw_rc);
    }
    if (!res.oom_killed && spec.mem_limit_mb > 0 && res.exit_code == 137) {
        res.oom_killed = true;
    }
    if (reader.joinable()) reader.join();
    ::CloseHandle(hRead);
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
    if (hJob) ::CloseHandle(hJob);

    watchdog_detail::emit_symbolized_meta_if_present(spec, cmd_exe_path, meta_guard.path, win_watchdog_meta, res, stdout);
    res.diagnostic = watchdog_detail::format_watchdog_diagnostic(spec, res);
    if (!res.diagnostic.empty()) {
        std::println(stderr, "{}", res.diagnostic);
    }
    return res;
#else
    std::vector<std::string> argv_storage;
    argv_storage.reserve(1 + spec.args.size());
    argv_storage.push_back(spec.executable.string());
    for (const auto& a : spec.args) argv_storage.push_back(a);
    std::vector<char*> argv_ptrs;
    argv_ptrs.reserve(argv_storage.size() + 1);
    for (auto& s : argv_storage) argv_ptrs.push_back(s.data());
    argv_ptrs.push_back(nullptr);

    const std::string meta_path_str = meta_guard.path.string();
    const std::string timeout_str = spec.timeout_sec > 0 ? std::to_string(spec.timeout_sec) : std::string{};
    const std::string mem_str = spec.mem_limit_mb > 0 ? std::to_string(spec.mem_limit_mb) : std::string{};

    // Direct inherited-TTY mode (used by default `cfire run` with no timeout/mem-limit):
    // preserves isatty() and terminal Ctrl+C/signals while still capturing crash traces + .cf file:line.
    if (spec.inherit_stdio && spec.timeout_sec == 0 && spec.mem_limit_mb == 0) {
        pid_t pid = ::fork();
        if (pid < 0) {
            res.exit_code = 1;
            res.diagnostic = std::format("error: fork() failed for {}", spec.label);
            std::println(stderr, "{}", res.diagnostic);
            return res;
        }
        if (pid == 0) {
            ::setenv("CFIRE_SUPERVISED", "1", 1);
            if (!meta_path_str.empty()) ::setenv("CFIRE_BT_META_FILE", meta_path_str.c_str(), 1);
            ::execv(argv_storage[0].c_str(), argv_ptrs.data());
            ::_exit(127);
        }
        start_tp = std::chrono::steady_clock::now();
        int wst = 0;
        while (::waitpid(pid, &wst, 0) < 0 && errno == EINTR) {}
        res.elapsed_ms = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start_tp).count());
        if (WIFEXITED(wst)) res.exit_code = WEXITSTATUS(wst);
        else if (WIFSIGNALED(wst)) res.exit_code = 128 + WTERMSIG(wst);
        else res.exit_code = 1;
        watchdog_detail::emit_symbolized_meta_if_present(spec, spec.executable, meta_guard.path, std::nullopt, res, stderr);
        return res;
    }

    int pipefd[2]{-1, -1};
    if (::pipe(pipefd) != 0) {
        res.exit_code = 1;
        res.diagnostic = std::format("error: pipe() failed for {}", spec.label);
        std::println(stderr, "{}", res.diagnostic);
        return res;
    }

    pid_t pid = ::fork();
    if (pid < 0) {
        ::close(pipefd[0]);
        ::close(pipefd[1]);
        res.exit_code = 1;
        res.diagnostic = std::format("error: fork() failed for {}", spec.label);
        std::println(stderr, "{}", res.diagnostic);
        return res;
    }

    if (pid == 0) {
        ::setpgid(0, 0);
        ::close(pipefd[0]);
        (void)::dup2(pipefd[1], STDOUT_FILENO);
        (void)::dup2(pipefd[1], STDERR_FILENO);
        if (pipefd[1] > STDERR_FILENO) ::close(pipefd[1]);
        ::setenv("CFIRE_SUPERVISED", "1", 1);
        if (!meta_path_str.empty()) ::setenv("CFIRE_BT_META_FILE", meta_path_str.c_str(), 1);
        if (!timeout_str.empty()) ::setenv("CFIRE_TIMEOUT_SEC", timeout_str.c_str(), 1);
        if (!mem_str.empty()) ::setenv("CFIRE_MEM_LIMIT_MB", mem_str.c_str(), 1);
        ::execv(argv_storage[0].c_str(), argv_ptrs.data());
        ::_exit(127);
    }

    ::setpgid(pid, pid);
    start_tp = std::chrono::steady_clock::now();
    ::close(pipefd[1]);
    int fl = ::fcntl(pipefd[0], F_GETFL, 0);
    if (fl >= 0) ::fcntl(pipefd[0], F_SETFL, fl | O_NONBLOCK);

    bool pipe_open = true;
    std::string line_buf;

    auto drain_pipe = [&]() {
        if (!pipe_open) return;
        char buf[4096];
        while (true) {
            ssize_t n = ::read(pipefd[0], buf, sizeof(buf));
            if (n > 0) {
                std::string_view sv(buf, static_cast<std::size_t>(n));
                if (spec.stream_live) {
                    std::fwrite(sv.data(), 1, sv.size(), stdout);
                    std::fflush(stdout);
                }
                res.output.append(sv);
                watchdog_detail::track_active_test_lines(sv, line_buf, res.active_test);
            } else if (n == 0) {
                ::close(pipefd[0]);
                pipe_open = false;
                break;
            } else {
                if (errno == EINTR) continue;
                break; // EAGAIN / EWOULDBLOCK
            }
        }
    };

    auto kill_group = [&]() {
        if (pid <= 0) return;
        // Request a live stack trace from the child's main thread via SIGUSR2 before killing it.
        ::kill(pid, SIGUSR2);
        int wst = 0;
        for (int k = 0; k < 25; ++k) {
            drain_pipe();
            if (watchdog_detail::meta_file_ready(meta_guard.path)) break;
            if (::waitpid(pid, &wst, WNOHANG) == pid) {
                drain_pipe();
                return;
            }
            ::usleep(10 * 1000);
        }
        ::kill(-pid, SIGTERM);
        for (int k = 0; k < 10; ++k) {
            if (::waitpid(pid, &wst, WNOHANG) == pid) {
                drain_pipe();
                return;
            }
            ::usleep(10 * 1000);
            drain_pipe();
        }
        ::kill(-pid, SIGKILL);
        while (::waitpid(pid, &wst, 0) < 0 && errno == EINTR) {}
        drain_pipe();
    };

    int wait_status = 0;
    bool child_reaped = false;
    while (!child_reaped || pipe_open) {
        if (pipe_open) {
            struct pollfd pfd{};
            pfd.fd = pipefd[0];
            pfd.events = POLLIN | POLLHUP;
            int pr = ::poll(&pfd, 1, 20);
            if (pr > 0 || (pfd.revents & (POLLIN | POLLHUP | POLLERR))) {
                drain_pipe();
            }
        } else {
            ::usleep(20 * 1000);
        }

        if (!child_reaped) {
            pid_t w = ::waitpid(pid, &wait_status, WNOHANG);
            if (w == pid) {
                child_reaped = true;
                drain_pipe();
                continue;
            }
        }

        const auto now = std::chrono::steady_clock::now();
        res.elapsed_ms = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(now - start_tp).count());

        std::uint64_t cur_rss = watchdog_detail::sample_pid_rss_bytes(pid);
        res.peak_rss_bytes = std::max(res.peak_rss_bytes, cur_rss);

        if (!child_reaped && spec.timeout_sec > 0 && res.elapsed_ms >= spec.timeout_sec * 1000ULL) {
            res.timed_out = true;
            res.exit_code = 124;
            kill_group();
            child_reaped = true;
            break;
        }
        if (!child_reaped && spec.mem_limit_mb > 0 && cur_rss > spec.mem_limit_mb * 1024ULL * 1024ULL) {
            res.oom_killed = true;
            res.exit_code = 137;
            kill_group();
            child_reaped = true;
            break;
        }
    }

    if (pipe_open) {
        ::close(pipefd[0]);
        pipe_open = false;
    }

    const auto end_tp = std::chrono::steady_clock::now();
    res.elapsed_ms = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(end_tp - start_tp).count());

    if (!res.timed_out && !res.oom_killed) {
        if (WIFEXITED(wait_status)) {
            res.exit_code = WEXITSTATUS(wait_status);
        } else if (WIFSIGNALED(wait_status)) {
            int sig = WTERMSIG(wait_status);
            res.exit_code = 128 + sig;
            if (sig == SIGKILL) {
                res.killed_by_sigkill = true;
            }
        } else {
            res.exit_code = 1;
        }
    }

    watchdog_detail::emit_symbolized_meta_if_present(spec, spec.executable, meta_guard.path, std::nullopt, res, stdout);
    res.diagnostic = watchdog_detail::format_watchdog_diagnostic(spec, res);
    if (!res.diagnostic.empty()) {
        std::println(stderr, "{}", res.diagnostic);
    }
    return res;
#endif
}

} // namespace cfire::build
