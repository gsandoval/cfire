#pragma once

#include "../cfire_prelude.hpp"
#include "cfire_crash_guard.hpp"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace cfire::detail {

struct DumpBacktraceHookRegistrar {
    DumpBacktraceHookRegistrar() noexcept {
        g_dump_backtrace_hook = &detect_repeating_frame_and_dump_bt;
    }
};
inline DumpBacktraceHookRegistrar g_dump_backtrace_hook_registrar{};

#if defined(_WIN32)
struct Win32ConsoleAndStdioInit {
    Win32ConsoleAndStdioInit() noexcept {
        ::SetConsoleOutputCP(CP_UTF8);
        ::SetConsoleCP(CP_UTF8);
        (void)::_setmode(0, _O_BINARY);
        (void)::_setmode(1, _O_BINARY);
        (void)::_setmode(2, _O_BINARY);
    }
};
inline Win32ConsoleAndStdioInit g_win32_console_and_stdio_init{};
#endif

inline void sync_process_args_to_abi(const std::vector<std::string>& args) {
    std::vector<cfire_str_view> views;
    views.reserve(args.size());
    for (const auto& s : args) {
        views.push_back(cfire_str_view{s.data(), s.size()});
    }
    cfire_rt_set_process_args(static_cast<std::int32_t>(views.size()), views.empty() ? nullptr : views.data());
}

inline void set_process_args(int argc, char** argv) {
    auto& out = process_args_storage();
    out.clear();
#if defined(_WIN32)
    int wargc = 0;
    if (LPWSTR* wargv = ::CommandLineToArgvW(::GetCommandLineW(), &wargc)) {
        out.reserve(static_cast<std::size_t>(wargc));
        for (int i = 0; i < wargc; ++i) {
            int wlen = static_cast<int>(::wcslen(wargv[i]));
            int len = ::WideCharToMultiByte(CP_UTF8, 0, wargv[i], wlen, nullptr, 0, nullptr, nullptr);
            std::string a(static_cast<std::size_t>(len > 0 ? len : 0), '\0');
            if (len > 0) {
                ::WideCharToMultiByte(CP_UTF8, 0, wargv[i], wlen, a.data(), len, nullptr, nullptr);
            }
            out.push_back(std::move(a));
        }
        ::LocalFree(wargv);
        sync_process_args_to_abi(out);
        return;
    }
#endif
    if (argc > 0 && argv) {
        out.reserve(static_cast<std::size_t>(argc));
        for (int i = 0; i < argc; ++i) {
            if (argv[i]) out.emplace_back(argv[i]);
        }
    }
    sync_process_args_to_abi(out);
}

inline void set_filtered_process_args(int argc, char** argv) {
    set_process_args(argc, argv);
    auto& out = process_args_storage();
    if (out.size() > 1) {
        auto is_internal_flag = [](std::string_view a) {
            return a == "--cfire-test-json" || a == "--cfire-bench" ||
                   a.starts_with("--cfire-test-filter=") || a.starts_with("--cfire-fuzz-runs=") ||
                   a.starts_with("--cfire-seed=") || a.starts_with("--cfire-bench-time=") ||
                   a.starts_with("--cfire-arg=");
        };
        out.erase(std::remove_if(out.begin() + 1, out.end(), is_internal_flag), out.end());
    }
    sync_process_args_to_abi(out);
}

inline void install_main_crash_guards() noexcept {
    g_dump_backtrace_hook = &detect_repeating_frame_and_dump_bt;
    install_main_crash_guards_core();
}

template <typename Fn>
inline auto run_main_guarded(int argc, char** argv, Fn&& body) -> int {
    cfire_rt_init();
#if defined(CFIRE_TEST_MODE) && CFIRE_TEST_MODE
    cfire_rt_set_test_mode(1);
#else
    cfire_rt_set_test_mode(0);
#endif
#if defined(CFIRE_RELEASE_BUILD)
    cfire_rt_set_release_build(1);
#endif
#if defined(CFIRE_APP_ICON_PATH)
    cfire_rt_set_app_icon_path(CFIRE_APP_ICON_PATH);
#endif
    set_process_args(argc, argv);
    install_main_crash_guards();
    if (const char* sup = std::getenv("CFIRE_SUPERVISED"); sup && sup[0] == '1') {
        std::setvbuf(stdout, nullptr, _IONBF, 0);
    }

    auto read_env_u64 = [](const char* name) noexcept -> std::uint64_t {
        const char* val = std::getenv(name);
        if (!val || !*val) return 0;
        std::uint64_t out = 0;
        auto [p, ec] = std::from_chars(val, val + std::strlen(val), out);
        return ec == std::errc{} ? out : 0;
    };
    const std::uint64_t timeout_sec = read_env_u64("CFIRE_TIMEOUT_SEC");
    const std::uint64_t mem_limit_mb = read_env_u64("CFIRE_MEM_LIMIT_MB");

#if !defined(__EMSCRIPTEN__)
    struct WatchdogGuard {
        std::atomic<bool> stop{false};
        std::mutex mtx{};
        std::condition_variable cv{};
        std::thread thr{};
        ~WatchdogGuard() {
            stop.store(true, std::memory_order_release);
            cv.notify_all();
            if (thr.joinable()) thr.join();
        }
    };
    std::unique_ptr<WatchdogGuard> wd;
    if (timeout_sec > 0 || mem_limit_mb > 0) {
        wd = std::make_unique<WatchdogGuard>();
        auto start_tp = std::chrono::steady_clock::now();
        wd->thr = std::thread([w = wd.get(), start_tp, timeout_sec, mem_limit_mb]() {
            std::unique_lock<std::mutex> lk(w->mtx);
            while (!w->stop.load(std::memory_order_acquire)) {
                w->cv.wait_for(lk, std::chrono::milliseconds(100), [&] {
                    return w->stop.load(std::memory_order_acquire);
                });
                if (w->stop.load(std::memory_order_acquire)) break;
                if (timeout_sec > 0) {
                    auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                        std::chrono::steady_clock::now() - start_tp).count();
                    if (elapsed >= static_cast<long long>(timeout_sec)) {
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__) && !CFIRE_TARGET_IOS
                        if (g_has_main_thread_id.load(std::memory_order_acquire)) {
                            g_watchdog_trace_done.store(false, std::memory_order_release);
                            (void)::pthread_kill(g_main_thread_id, SIGUSR2);
                            for (int wi = 0; wi < 20 && !g_watchdog_trace_done.load(std::memory_order_acquire); ++wi) {
                                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                            }
                        }
#endif
                        rt_fmt::Buf{}.lit("fatal: execution timed out after ").val(timeout_sec).lit("s (CFIRE_TIMEOUT_SEC)").println(stderr);
                        std::fflush(nullptr);
                        std::_Exit(124);
                    }
                }
                if (mem_limit_mb > 0) {
                    std::uint64_t rss_mb = current_rss_bytes() / (1024ULL * 1024ULL);
                    if (rss_mb > mem_limit_mb) {
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__) && !CFIRE_TARGET_IOS
                        if (g_has_main_thread_id.load(std::memory_order_acquire)) {
                            g_watchdog_trace_done.store(false, std::memory_order_release);
                            (void)::pthread_kill(g_main_thread_id, SIGUSR2);
                            for (int wi = 0; wi < 20 && !g_watchdog_trace_done.load(std::memory_order_acquire); ++wi) {
                                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                            }
                        }
#endif
                        rt_fmt::Buf{}.lit("fatal: memory limit exceeded (rss=").val(rss_mb).lit(" MB > limit=").val(mem_limit_mb).lit(" MB, CFIRE_MEM_LIMIT_MB)").println(stderr);
                        std::fflush(nullptr);
                        std::_Exit(137);
                    }
                }
            }
        });
    }
#else
    (void)timeout_sec;
    (void)mem_limit_mb;
#endif

    try {
        return body();
    } catch (const std::bad_alloc&) {
        rt_fmt::Buf{}.lit("fatal: out of memory (std::bad_alloc, rss=").val(current_rss_bytes() / (1024ULL * 1024ULL)).lit(" MB)").println(stderr);
        std::fflush(nullptr);
        return 137;
    } catch (const std::exception& ex) {
        rt_fmt::Buf{}.lit("fatal: unhandled exception: ").lit(ex.what() ? ex.what() : "").println(stderr);
        std::fflush(nullptr);
        return 1;
    } catch (...) {
        rt_fmt::println_lit("fatal: unknown unhandled exception", stderr);
        std::fflush(nullptr);
        return 1;
    }
}

} // namespace cfire::detail
