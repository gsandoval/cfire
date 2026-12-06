#pragma once
// cfire_test_runtime.hpp — Test Harness, Fuzzing, Shrinking, Benchmarking & Assertion Runtime for cfire (.cf)
#ifndef CFIRE_TEST_MODE
#define CFIRE_TEST_MODE 1
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <expected>
#include <filesystem>
#if defined(_WIN32)
#include <io.h>
extern "C" __declspec(dllimport) unsigned short __stdcall RtlCaptureStackBackTrace(
    unsigned long FramesToSkip,
    unsigned long FramesToCapture,
    void** BackTrace,
    unsigned long* BackTraceHash
);
#else
#include <signal.h>
#include <unistd.h>
#if !defined(__EMSCRIPTEN__) && __has_include(<execinfo.h>) && (defined(__APPLE__) || defined(__GLIBC__))
#include <execinfo.h>
#define CFIRE_HAS_EXECINFO_BACKTRACE 1
#endif
#endif
#include <format>
#include <limits>
#include <optional>
#if __has_include(<print>)
#include <print>
#endif
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cfire {

// --- Built-in `assert(cond)` for `test "..."` Blocks & Contracts ---
namespace testing_detail {
inline thread_local bool in_test_harness = false;
inline thread_local bool current_test_failed = false;
inline thread_local std::string failure_file;
inline thread_local int failure_line = 0;
inline thread_local std::string failure_expr;
inline thread_local std::string failure_msg;
inline thread_local std::string failure_trace;

struct TestAssertionFailure {};

// --- Crash & sanitizer-trap reporting ---
// A UBSan trap (-fsanitize-trap), segfault or abort inside a test used to kill the runner with no output.
// begin_test() records the running test and flushes stdout; the signal handler then reports it + an
// async-signal-safe backtrace via write(2) / _write(), restores SIG_DFL, and re-raises the signal
// so core dumps and signal exit statuses are preserved.
inline char crash_report_line[512] = {0};
inline std::size_t crash_report_len = 0;

inline void begin_test(std::string_view name, std::string_view file, int line) {
    std::fflush(stdout);
    cfire::detail::set_active_test_name(name);
    std::string collapsed = cfire::detail::collapse_runtime_path(file);
    std::string msg = std::format("--- FAIL: {} ({}:{}: test crashed: ", name, collapsed, line);
    crash_report_len = std::min(msg.size(), sizeof(crash_report_line) - 1);
    std::memcpy(crash_report_line, msg.data(), crash_report_len);
}

inline void end_test() noexcept {
    crash_report_len = 0;
    cfire::detail::set_active_test_name({});
}

[[nodiscard]] inline auto crash_signal_reason(int sig) noexcept -> const char* {
    switch (sig) {
#if defined(SIGTRAP)
        case SIGTRAP:
#endif
        case SIGILL: return "sanitizer trap: signed integer overflow, out-of-range shift, or integer division by zero)\n";
        case SIGSEGV: return "invalid memory access (SIGSEGV))\n";
#if defined(SIGBUS)
        case SIGBUS: return "invalid memory access (SIGBUS))\n";
#endif
        case SIGFPE: return "arithmetic exception (SIGFPE))\n";
        case SIGABRT: return "aborted (SIGABRT))\n";
        default: return "fatal signal)\n";
    }
}

inline void crash_signal_handler(int sig) {
    auto put = [](const char* s, std::size_t n) {
#if defined(_WIN32)
        (void)::_write(1, s, static_cast<unsigned>(n));
#else
        (void)!::write(1, s, n);
#endif
    };
    if (crash_report_len > 0) {
        put(crash_report_line, crash_report_len);
        const char* reason = crash_signal_reason(sig);
        put(reason, std::strlen(reason));
        (void)cfire::detail::detect_repeating_frame_and_dump_bt(1, true, true, nullptr);
        if (!cfire::detail::g_supervised_meta_handed_off.load(std::memory_order_acquire)) {
            static constexpr char tail[] = "FAIL (test runner crashed; remaining tests were not run)\n";
            put(tail, sizeof(tail) - 1);
        }
    }
#if defined(_WIN32)
    std::signal(sig, SIG_DFL);
    std::raise(sig);
    std::_Exit(3);
#else
    struct sigaction sa{};
    sa.sa_handler = SIG_DFL;
    sigemptyset(&sa.sa_mask);
    ::sigaction(sig, &sa, nullptr);
    ::raise(sig);
    std::_Exit(128 + sig);
#endif
}

#if defined(_WIN32)
inline LONG WINAPI test_win32_exception_filter(EXCEPTION_POINTERS* ep) noexcept {
    const DWORD code = (ep && ep->ExceptionRecord) ? ep->ExceptionRecord->ExceptionCode : 0;
    auto put = [](const char* s, std::size_t n) { (void)::_write(1, s, static_cast<unsigned>(n)); };
    if (crash_report_len > 0) {
        put(crash_report_line, crash_report_len);
        if (code == EXCEPTION_STACK_OVERFLOW) {
            static constexpr char r[] = "stack overflow / likely infinite recursion)\n";
            put(r, sizeof(r) - 1);
        } else if (code == EXCEPTION_INT_DIVIDE_BY_ZERO) {
            static constexpr char r[] = "integer division by zero)\n";
            put(r, sizeof(r) - 1);
        } else if (code == EXCEPTION_ILLEGAL_INSTRUCTION) {
            static constexpr char r[] = "illegal instruction / sanitizer trap)\n";
            put(r, sizeof(r) - 1);
        } else {
            static constexpr char r[] = "access violation)\n";
            put(r, sizeof(r) - 1);
        }
        (void)cfire::detail::detect_repeating_frame_and_dump_bt(1, code == EXCEPTION_STACK_OVERFLOW, true, ep);
        if (!cfire::detail::g_supervised_meta_handed_off.load(std::memory_order_acquire)) {
            static constexpr char tail[] = "FAIL (test runner crashed; remaining tests were not run)\n";
            put(tail, sizeof(tail) - 1);
        }
        std::fflush(nullptr);
        return EXCEPTION_EXECUTE_HANDLER;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

inline void install_crash_handlers() {
    cfire::detail::install_posix_altstack_once();
    cfire::detail::install_watchdog_usr2_handler(1);
#if defined(_WIN32)
    ::SetUnhandledExceptionFilter(test_win32_exception_filter);
#endif
    const int sigs[] = {
#if defined(SIGTRAP)
        SIGTRAP,
#endif
#if defined(SIGBUS)
        SIGBUS,
#endif
        SIGILL, SIGSEGV, SIGFPE, SIGABRT};
    for (int sig : sigs) {
#if defined(_WIN32)
        std::signal(sig, crash_signal_handler);
#else
        struct sigaction sa{};
        sa.sa_handler = crash_signal_handler;
        sigemptyset(&sa.sa_mask);
        sa.sa_flags = SA_RESETHAND | SA_ONSTACK;
        ::sigaction(sig, &sa, nullptr);
#endif
    }
}

template <typename Fn>
inline auto run_test_guarded(Fn&& fn) -> bool {
    try {
        fn();
        return !current_test_failed;
    } catch (const TestAssertionFailure&) {
        return false;
    } catch (const std::bad_alloc&) {
        current_test_failed = true;
        if (failure_msg.empty()) failure_msg = "out of memory (std::bad_alloc)";
        return false;
    } catch (const std::exception& ex) {
        current_test_failed = true;
        if (failure_msg.empty()) failure_msg = std::format("unhandled exception: {}", ex.what());
        return false;
    } catch (...) {
        current_test_failed = true;
        if (failure_msg.empty()) failure_msg = "unknown unhandled exception";
        return false;
    }
}

template <typename T>
concept FormattableVal = std::is_default_constructible_v<std::formatter<std::decay_t<T>, char>>;

template <typename T>
[[nodiscard]] inline auto format_debug_val(const T& v) -> std::string {
    using Decayed = std::decay_t<T>;
    if constexpr (std::is_same_v<Decayed, std::string> ||
                  std::is_same_v<Decayed, std::string_view> ||
                  std::is_same_v<Decayed, cfire::str_ref> ||
                  std::is_same_v<Decayed, const char*> ||
                  std::is_same_v<Decayed, char*>) {
        return std::format("\"{}\"", v);
    } else if constexpr (std::is_same_v<Decayed, bool>) {
        return v ? "true" : "false";
    } else if constexpr (FormattableVal<Decayed>) {
        return std::format("{}", v);
    } else {
        return "<unformattable>";
    }
}

// --- Deterministic Seeded PRNG (SplitMix64) & Arbitrary<T> (TEST-01, TEST-02) ---
struct FuzzRng {
    std::uint64_t state;
    explicit constexpr FuzzRng(std::uint64_t seed = 0x9E3779B97F4A7C15ULL) noexcept
        : state(seed ? seed : 0x9E3779B97F4A7C15ULL) {}

    constexpr auto next_u64() noexcept -> std::uint64_t {
        std::uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }

    constexpr auto next_range(std::size_t max_excl) noexcept -> std::size_t {
        return max_excl == 0 ? 0 : static_cast<std::size_t>(next_u64() % max_excl);
    }
};

template <typename T, typename Enable = void>
struct Arbitrary {
    static auto generate(FuzzRng&, std::size_t) -> T {
        return T{};
    }
};

template <>
struct Arbitrary<bool> {
    static auto generate(FuzzRng& rng, std::size_t iter) -> bool {
        if (iter == 0) return false;
        if (iter == 1) return true;
        return (rng.next_u64() & 1ULL) != 0;
    }
};

template <typename T>
struct Arbitrary<T, std::enable_if_t<std::is_integral_v<T> && !std::is_same_v<T, bool>>> {
    static auto generate(FuzzRng& rng, std::size_t iter) -> T {
        if constexpr (std::is_signed_v<T>) {
            static constexpr std::array<T, 12> kEdges = {
                static_cast<T>(0),
                static_cast<T>(1),
                static_cast<T>(-1),
                std::numeric_limits<T>::min(),
                std::numeric_limits<T>::max(),
                static_cast<T>(std::numeric_limits<T>::min() + 1),
                static_cast<T>(std::numeric_limits<T>::max() - 1),
                static_cast<T>(2),
                static_cast<T>(-2),
                static_cast<T>(16),
                static_cast<T>(-16),
                static_cast<T>(64)
            };
            if (iter < kEdges.size()) return kEdges[iter];
        } else {
            static constexpr std::array<T, 8> kEdges = {
                static_cast<T>(0),
                static_cast<T>(1),
                std::numeric_limits<T>::max(),
                static_cast<T>(std::numeric_limits<T>::max() - 1),
                static_cast<T>(2),
                static_cast<T>(16),
                static_cast<T>(64),
                static_cast<T>(255)
            };
            if (iter < kEdges.size()) return kEdges[iter];
        }
        return static_cast<T>(rng.next_u64());
    }
};

template <>
struct Arbitrary<std::byte> {
    static auto generate(FuzzRng& rng, std::size_t iter) -> std::byte {
        return static_cast<std::byte>(Arbitrary<std::uint8_t>::generate(rng, iter));
    }
};

template <typename T>
struct Arbitrary<T, std::enable_if_t<std::is_floating_point_v<T>>> {
    static auto generate(FuzzRng& rng, std::size_t iter) -> T {
        static constexpr std::array<T, 8> kEdges = {
            static_cast<T>(0.0),
            static_cast<T>(-0.0),
            static_cast<T>(1.0),
            static_cast<T>(-1.0),
            static_cast<T>(0.5),
            static_cast<T>(-0.5),
            static_cast<T>(1e6),
            static_cast<T>(-1e6)
        };
        if (iter < kEdges.size()) return kEdges[iter];
        const auto raw = static_cast<std::int64_t>(rng.next_u64() % 2000001ULL) - 1000000LL;
        return static_cast<T>(raw) / static_cast<T>(1000.0);
    }
};

template <>
struct Arbitrary<std::string> {
    static auto generate(FuzzRng& rng, std::size_t iter) -> std::string {
        static const std::array<std::string_view, 16> kEdges = {
            std::string_view{"", 0},
            " ",
            "\t\r\n",
            "0",
            "-1",
            "true",
            "false",
            "null",
            std::string_view{"a\0b", 3},
            "🔥🚀✨",
            "\\\"\\\\/\b\f\n\r\t",
            "' OR '1'='1",
            "../../etc/passwd",
            "{}",
            "[]",
            "{\"id\":1,\"ok\":true}"
        };
        if (iter < kEdges.size()) return std::string(kEdges[iter]);
        const std::size_t len = rng.next_range(33);
        std::string s;
        s.reserve(len);
        for (std::size_t i = 0; i < len; ++i) {
            const auto ch = static_cast<char>(32 + rng.next_range(95));
            s.push_back(ch);
        }
        return s;
    }
};

template <typename E>
struct Arbitrary<std::vector<E>> {
    static auto generate(FuzzRng& rng, std::size_t iter) -> std::vector<E> {
        if (iter == 0) return {};
        if (iter == 1) return {Arbitrary<E>::generate(rng, 0)};
        const std::size_t len = rng.next_range(17);
        std::vector<E> out;
        out.reserve(len);
        for (std::size_t i = 0; i < len; ++i) {
            out.push_back(Arbitrary<E>::generate(rng, iter + i + 2));
        }
        return out;
    }
};

template <typename E>
struct Arbitrary<std::optional<E>> {
    static auto generate(FuzzRng& rng, std::size_t iter) -> std::optional<E> {
        if ((iter % 3) == 0) return std::nullopt;
        return Arbitrary<E>::generate(rng, iter);
    }
};

template <typename E, std::size_t N>
struct Arbitrary<std::array<E, N>> {
    static auto generate(FuzzRng& rng, std::size_t iter) -> std::array<E, N> {
        std::array<E, N> out{};
        for (std::size_t i = 0; i < N; ++i) {
            out[i] = Arbitrary<E>::generate(rng, iter + i);
        }
        return out;
    }
};

// --- Type-Directed Counterexample Shrinking (TEST-02) ---
template <typename T>
[[nodiscard]] inline auto shrink_candidates(const T& val) -> std::vector<T> {
    using Decayed = std::decay_t<T>;
    std::vector<T> out;
    if constexpr (std::is_same_v<Decayed, bool>) {
        if (val) out.push_back(false);
    } else if constexpr (std::is_integral_v<Decayed>) {
        if (val == 0) return out;
        out.push_back(static_cast<T>(0));
        if constexpr (std::is_signed_v<Decayed>) {
            if (val < 0 && val != std::numeric_limits<T>::min()) {
                out.push_back(static_cast<T>(-val));
            }
        }
        for (int shift = 1; shift <= 8; ++shift) {
            T delta = static_cast<T>(val / (static_cast<T>(1) << shift));
            if (delta == 0) break;
            T cand = static_cast<T>(val - delta);
            if (cand != 0 && cand != val) out.push_back(cand);
        }
        T toward_zero = (val > 0) ? static_cast<T>(val - 1) : static_cast<T>(val + 1);
        if (toward_zero != 0 && toward_zero != val) {
            out.push_back(toward_zero);
        }
    } else if constexpr (std::is_floating_point_v<Decayed>) {
        if (val != static_cast<T>(0.0)) {
            out.push_back(static_cast<T>(0.0));
            T half = val / static_cast<T>(2.0);
            if (half != val && half != static_cast<T>(0.0)) out.push_back(half);
        }
    } else if constexpr (std::is_same_v<Decayed, std::string>) {
        if (val.empty()) return out;
        out.emplace_back("");
        if (val.size() > 1) {
            out.push_back(val.substr(0, val.size() / 2));
            out.push_back(val.substr(val.size() / 2));
        }
        out.push_back(val.substr(0, val.size() - 1));
        if (val.size() > 1) {
            out.push_back(val.substr(1));
        }
    }
    return out;
}

template <typename E>
[[nodiscard]] inline auto shrink_candidates(const std::vector<E>& val) -> std::vector<std::vector<E>> {
    std::vector<std::vector<E>> out;
    if (val.empty()) return out;
    out.emplace_back();
    if (val.size() > 1) {
        out.emplace_back(val.begin(), val.begin() + static_cast<std::ptrdiff_t>(val.size() / 2));
        out.emplace_back(val.begin() + static_cast<std::ptrdiff_t>(val.size() / 2), val.end());
    }
    out.emplace_back(val.begin(), val.end() - 1);
    return out;
}

template <typename T>
[[nodiscard]] inline auto format_fuzz_arg(const T& v) -> std::string {
    return format_debug_val(v);
}

template <typename E>
[[nodiscard]] inline auto format_fuzz_arg(const std::vector<E>& v) -> std::string {
    std::string out = "[";
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (i > 0) out += ", ";
        if constexpr (std::is_same_v<E, bool>) {
            out += static_cast<bool>(v[i]) ? "true" : "false";
        } else {
            out += format_fuzz_arg(v[i]);
        }
    }
    out += "]";
    return out;
}

// --- Automatic Resource-Leak Canary (TEST-04) ---
[[nodiscard]] inline auto count_open_fds() noexcept -> std::size_t {
    std::error_code ec;
    std::size_t count = 0;
#if defined(_WIN32)
    // C runtime descriptors (`fopen`, `_open`, cfire's `fs`), lowest first. `_get_osfhandle` on a closed
    // descriptor calls the invalid-parameter handler, so a no-op one is installed for the scan (the process-wide
    // setter: MinGW's msvcrt has no thread-local one).
    auto prev = ::_set_invalid_parameter_handler(
        [](const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, std::uintptr_t) {});
    for (int fd = 0; fd < 2048; ++fd) {
        if (::_get_osfhandle(fd) != -1) ++count;
    }
    ::_set_invalid_parameter_handler(prev);
    (void)ec;
    return count;
#endif
#if defined(__APPLE__)
    static constexpr const char* kFdDir = "/dev/fd";
#else
    static constexpr const char* kFdDir = "/proc/self/fd";
#endif
    for (auto it = std::filesystem::directory_iterator(kFdDir, ec);
         !ec && it != std::filesystem::directory_iterator();
         it.increment(ec)) {
        ++count;
    }
    return count;
}

// --- Statistical Micro-Benchmarking Harness (TEST-05b) ---
struct BenchStats {
    std::string name{};
    std::uint64_t total_iters = 0;
    double min_ns = 0.0;
    double p50_ns = 0.0;
    double mean_ns = 0.0;
    double p99_ns = 0.0;
    double stddev_pct = 0.0;
    double ops_per_sec = 0.0;
};

template <typename Fn>
[[nodiscard]] inline auto run_benchmark(
    std::string_view name,
    Fn&& fn,
    double budget_ms = 200.0,
    bool smoke_only = false
) -> BenchStats {
    using Clock = std::chrono::steady_clock;
    BenchStats st;
    st.name = std::string(name);
    if (smoke_only) {
        auto t0 = Clock::now();
        fn();
        auto t1 = Clock::now();
        double ns = std::max(1.0, std::chrono::duration<double, std::nano>(t1 - t0).count());
        st.total_iters = 1;
        st.min_ns = ns;
        st.p50_ns = ns;
        st.mean_ns = ns;
        st.p99_ns = ns;
        st.stddev_pct = 0.0;
        st.ops_per_sec = 1e9 / ns;
        return st;
    }

    // 1. Warmup phase (~15ms or at least 4 calls)
    {
        auto w_start = Clock::now();
        std::size_t w_iters = 0;
        while (w_iters < 4 || std::chrono::duration<double, std::milli>(Clock::now() - w_start).count() < 15.0) {
            fn();
            ++w_iters;
            if (w_iters >= 100000) break;
        }
    }

    // 2. Calibrate batch size B so one batch takes at least ~0.2ms
    std::uint64_t batch_size = 1;
    while (batch_size < 10000000ULL) {
        auto t0 = Clock::now();
        for (std::uint64_t i = 0; i < batch_size; ++i) {
            fn();
        }
        auto t1 = Clock::now();
        double elapsed_ns = std::chrono::duration<double, std::nano>(t1 - t0).count();
        if (elapsed_ns >= 200000.0) { // >= 0.2 ms
            break;
        }
        if (elapsed_ns < 10000.0) {
            batch_size *= 10;
        } else {
            batch_size *= 2;
        }
    }

    // 3. Collect sample rounds across budget_ms (at least 10 samples, up to 25 samples)
    std::vector<double> samples_ns;
    samples_ns.reserve(25);
    auto b_start = Clock::now();
    while (samples_ns.size() < 10 ||
           (samples_ns.size() < 25 &&
            std::chrono::duration<double, std::milli>(Clock::now() - b_start).count() < budget_ms)) {
        auto t0 = Clock::now();
        for (std::uint64_t i = 0; i < batch_size; ++i) {
            fn();
        }
        auto t1 = Clock::now();
        double per_iter_ns = std::max(0.01, std::chrono::duration<double, std::nano>(t1 - t0).count() / static_cast<double>(batch_size));
        samples_ns.push_back(per_iter_ns);
        st.total_iters += batch_size;
    }

    std::sort(samples_ns.begin(), samples_ns.end());
    const std::size_t n = samples_ns.size();
    st.min_ns = samples_ns.front();
    st.p50_ns = samples_ns[n / 2];
    st.p99_ns = samples_ns[std::min(n - 1, (n * 99) / 100)];

    double sum = 0.0;
    for (double v : samples_ns) sum += v;
    st.mean_ns = sum / static_cast<double>(n);

    double sq_diff = 0.0;
    for (double v : samples_ns) {
        double d = v - st.mean_ns;
        sq_diff += d * d;
    }
    double stddev = std::sqrt(sq_diff / static_cast<double>(n));
    st.stddev_pct = (st.mean_ns > 0.0) ? (stddev / st.mean_ns) * 100.0 : 0.0;
    st.ops_per_sec = (st.mean_ns > 0.0) ? (1e9 / st.mean_ns) : 0.0;
    return st;
}

inline void print_bench_row(const BenchStats& st) {
    std::println("  [BENCH] {:<36} {:>9} iters | {:>8.1f} ns/op (p50: {:>7.1f} ns, p99: {:>7.1f} ns, ±{:>4.1f}%) | {:>10.0f} ops/s",
        st.name, st.total_iters, st.mean_ns, st.p50_ns, st.p99_ns, st.stddev_pct, st.ops_per_sec);
}

struct TestResultRecord {
    std::string name{};
    bool passed = false;
    double duration_ms = 0.0;
    std::string file{};
    int line = 0;
    std::string error{};
};

struct TestCliState {
    std::vector<std::string> pos_args{};
    std::unordered_map<std::string, std::vector<std::string>> named_args{};
};

template <typename T>
inline constexpr bool is_std_vector_v = false;
template <typename E, typename A>
inline constexpr bool is_std_vector_v<std::vector<E, A>> = true;

template <typename T>
concept CfireCharLike = requires(T c) {
    { T::from_u32(std::uint32_t{0}) } -> std::same_as<T>;
    c.codepoint;
};

template <typename T>
struct is_test_cli_parseable : std::bool_constant<
    std::is_same_v<std::decay_t<T>, std::string> ||
    std::is_same_v<std::decay_t<T>, bool> ||
    std::is_same_v<std::decay_t<T>, std::byte> ||
    std::is_integral_v<std::decay_t<T>> ||
    std::is_floating_point_v<std::decay_t<T>> ||
    CfireCharLike<std::decay_t<T>>
> {};

template <typename E, typename A>
struct is_test_cli_parseable<std::vector<E, A>> : std::bool_constant<
    !is_std_vector_v<std::decay_t<E>> && is_test_cli_parseable<std::decay_t<E>>::value
> {};

template <typename T>
inline constexpr bool is_test_cli_parseable_v = is_test_cli_parseable<std::decay_t<T>>::value;

[[nodiscard]] inline auto decode_single_utf8_scalar(std::string_view raw, std::uint32_t& out_cp) noexcept -> bool {
    if (raw.empty()) return false;
    const auto* b = reinterpret_cast<const std::uint8_t*>(raw.data());
    const std::size_t n = raw.size();
    if (b[0] < 0x80U) {
        if (n != 1) return false;
        out_cp = b[0];
        return true;
    }
    std::size_t need = 0;
    std::uint32_t cp = 0;
    std::uint32_t min_cp = 0;
    if ((b[0] & 0xE0U) == 0xC0U) { need = 2; cp = b[0] & 0x1FU; min_cp = 0x80U; }
    else if ((b[0] & 0xF0U) == 0xE0U) { need = 3; cp = b[0] & 0x0FU; min_cp = 0x800U; }
    else if ((b[0] & 0xF8U) == 0xF0U) { need = 4; cp = b[0] & 0x07U; min_cp = 0x10000U; }
    else return false;
    if (n != need) return false;
    for (std::size_t i = 1; i < need; ++i) {
        if ((b[i] & 0xC0U) != 0x80U) return false;
        cp = (cp << 6) | (b[i] & 0x3FU);
    }
    if (cp < min_cp || cp > 0x10FFFFU || (cp >= 0xD800U && cp <= 0xDFFFU)) return false;
    out_cp = cp;
    return true;
}

template <typename T>
[[nodiscard]] inline auto parse_test_param_scalar(std::string_view raw, std::string_view param_name)
    -> std::expected<std::decay_t<T>, std::string> {
    using Decayed = std::decay_t<T>;
    if constexpr (std::is_same_v<Decayed, std::string>) {
        return std::string(raw);
    } else if constexpr (std::is_same_v<Decayed, bool>) {
        if (raw == "true" || raw == "1" || raw == "yes") return true;
        if (raw == "false" || raw == "0" || raw == "no") return false;
        return std::unexpected(std::format("invalid bool '{}' for parameter '{}' (expected true/false)", raw, param_name));
    } else if constexpr (CfireCharLike<Decayed>) {
        std::uint32_t cp = 0;
        if (!decode_single_utf8_scalar(raw, cp)) {
            return std::unexpected(std::format("invalid char '{}' for parameter '{}' (expected single Unicode scalar)", raw, param_name));
        }
        return Decayed::from_u32(cp);
    } else if constexpr (std::is_same_v<Decayed, std::byte>) {
        unsigned int v = 0;
        if (raw.empty()) {
            return std::unexpected(std::format("invalid byte '' for parameter '{}'", param_name));
        }
        auto [ptr, ec] = std::from_chars(raw.data(), raw.data() + raw.size(), v);
        if (ec != std::errc{} || ptr != raw.data() + raw.size() || v > 255U) {
            return std::unexpected(std::format("invalid byte '{}' for parameter '{}' (expected 0..255)", raw, param_name));
        }
        return static_cast<std::byte>(v);
    } else if constexpr (std::is_integral_v<Decayed>) {
        if (raw.empty()) {
            return std::unexpected(std::format("invalid integer '' for parameter '{}'", param_name));
        }
        Decayed v{};
        auto [ptr, ec] = std::from_chars(raw.data(), raw.data() + raw.size(), v);
        if (ec != std::errc{} || ptr != raw.data() + raw.size()) {
            return std::unexpected(std::format("invalid integer '{}' for parameter '{}'", raw, param_name));
        }
        return v;
    } else if constexpr (std::is_floating_point_v<Decayed>) {
        if (raw.empty() || std::isspace(static_cast<unsigned char>(raw.front()))) {
            return std::unexpected(std::format("invalid number '{}' for parameter '{}'", raw, param_name));
        }
        std::string tmp(raw);
        char* end = nullptr;
        errno = 0;
        double v = std::strtod(tmp.c_str(), &end);
        if (errno == ERANGE || end != tmp.c_str() + tmp.size() || std::isnan(v)) {
            return std::unexpected(std::format("invalid number '{}' for parameter '{}'", raw, param_name));
        }
        return static_cast<Decayed>(v);
    } else {
        return std::unexpected(std::format("parameter '{}' type cannot be parsed from CLI string '{}'", param_name, raw));
    }
}

template <typename T>
[[nodiscard]] inline auto parse_test_param_list(const std::vector<std::string>& raws, std::string_view param_name)
    -> std::expected<std::vector<std::decay_t<T>>, std::string> {
    using Decayed = std::decay_t<T>;
    if constexpr (!is_test_cli_parseable_v<Decayed>) {
        return std::unexpected(std::format("parameter '{}' cannot be supplied from CLI/build.cf arguments", param_name));
    } else if constexpr (is_std_vector_v<Decayed>) {
        using Elem = typename Decayed::value_type;
        Decayed combined;
        if (raws.size() == 1 && raws[0].empty()) {
            return std::vector<Decayed>{std::move(combined)};
        }
        auto split_and_push = [&](std::string_view item) -> std::expected<void, std::string> {
            auto parsed = parse_test_param_scalar<Elem>(item, param_name);
            if (!parsed) return std::unexpected(parsed.error());
            combined.push_back(std::move(*parsed));
            return {};
        };
        if (raws.size() == 1 && raws[0].find(',') != std::string::npos) {
            std::string_view sv = raws[0];
            std::size_t start = 0;
            while (start <= sv.size()) {
                std::size_t comma = sv.find(',', start);
                std::size_t len = (comma == std::string_view::npos) ? (sv.size() - start) : (comma - start);
                if (auto r = split_and_push(sv.substr(start, len)); !r) return std::unexpected(r.error());
                if (comma == std::string_view::npos) break;
                start = comma + 1;
            }
        } else {
            for (const auto& s : raws) {
                if (auto r = split_and_push(s); !r) return std::unexpected(r.error());
            }
        }
        return std::vector<Decayed>{std::move(combined)};
    } else {
        std::vector<Decayed> out;
        out.reserve(raws.size());
        for (const auto& s : raws) {
            auto parsed = parse_test_param_scalar<Decayed>(s, param_name);
            if (!parsed) return std::unexpected(parsed.error());
            out.push_back(std::move(*parsed));
        }
        return out;
    }
}

template <typename T>
[[nodiscard]] inline auto resolve_test_param_values(
    const TestCliState& cli,
    std::string_view name,
    std::size_t pos_idx,
    std::size_t total_typed_params,
    bool allow_pos_fallback = true
) -> std::expected<std::optional<std::vector<std::decay_t<T>>>, std::string> {
    using Decayed = std::decay_t<T>;
    if (auto it = cli.named_args.find(std::string(name)); it != cli.named_args.end() && !it->second.empty()) {
        auto res = parse_test_param_list<Decayed>(it->second, name);
        if (!res) return std::unexpected(res.error());
        return std::optional<std::vector<Decayed>>{std::move(*res)};
    }
    if (allow_pos_fallback && !cli.pos_args.empty()) {
        if (total_typed_params == 1) {
            auto res = parse_test_param_list<Decayed>(cli.pos_args, name);
            if (!res) return std::unexpected(res.error());
            return std::optional<std::vector<Decayed>>{std::move(*res)};
        }
        if (pos_idx < cli.pos_args.size()) {
            std::vector<std::string> single{cli.pos_args[pos_idx]};
            auto res = parse_test_param_list<Decayed>(single, name);
            if (!res) return std::unexpected(res.error());
            return std::optional<std::vector<Decayed>>{std::move(*res)};
        }
    }
    return std::optional<std::vector<Decayed>>{std::nullopt};
}
} // namespace testing_detail

// Compiler optimization barrier for benchmarks (`black_box(val)`) (TEST-05b)
template <typename T>
inline auto black_box(T&& val) noexcept -> std::decay_t<T> {
    std::decay_t<T> copy = std::forward<T>(val);
#if defined(__GNUC__) || defined(__clang__)
    asm volatile("" : "+r,m"(copy) : : "memory");
#endif
    return copy;
}

inline void assert_true_at(
    bool cond,
    std::string_view msg,
    std::string_view file,
    int line,
    std::string_view expr_text
) {
    if (!cond) {
        std::string collapsed_file = cfire::detail::collapse_runtime_path(file);
        if (testing_detail::in_test_harness) {
            testing_detail::current_test_failed = true;
            testing_detail::failure_file = std::move(collapsed_file);
            testing_detail::failure_line = line;
            testing_detail::failure_expr = std::string(expr_text);
            testing_detail::failure_msg = std::string(msg);
            testing_detail::failure_trace.clear();
            throw testing_detail::TestAssertionFailure{};
        } else {
            if (!collapsed_file.empty() && line > 0) {
                std::println(stderr, "{}:{}: panic: assertion failed: {} ({})", collapsed_file, line, expr_text, msg);
            } else {
                std::println(stderr, "panic: {}", msg);
            }
            (void)cfire::detail::detect_repeating_frame_and_dump_bt(2, false, false, nullptr);
            std::fflush(nullptr);
            std::abort();
        }
    }
}

template <typename L, typename R, typename Pred>
inline void assert_binop_at(
    const L& lhs,
    const R& rhs,
    Pred&& pred,
    std::string_view op_str,
    std::string_view msg,
    std::string_view file,
    int line,
    std::string_view expr_text
) {
    if (!pred(lhs, rhs)) {
        std::string detail = std::format(
            "{} [left: {}, right: {}]",
            msg,
            testing_detail::format_fuzz_arg(lhs),
            testing_detail::format_fuzz_arg(rhs));
        std::string full_expr = expr_text.empty()
            ? std::format("left {} right", op_str)
            : std::string(expr_text);
        assert_true_at(false, detail, file, line, full_expr);
    }
}

template <typename L, typename Elem, typename Pred>
inline void assert_binop_at(
    const std::vector<L>& lhs,
    std::initializer_list<Elem> rhs_init,
    Pred&& pred,
    std::string_view op_str,
    std::string_view msg,
    std::string_view file,
    int line,
    std::string_view expr_text
) {
    std::vector<L> rhs;
    rhs.reserve(rhs_init.size());
    for (const auto& item : rhs_init) {
        rhs.push_back(static_cast<L>(item));
    }
    assert_binop_at(lhs, rhs, std::forward<Pred>(pred), op_str, msg, file, line, expr_text);
}

template <typename L, typename Elem, typename Pred>
inline void assert_binop_at(
    std::initializer_list<L> lhs_init,
    std::initializer_list<Elem> rhs_init,
    Pred&& pred,
    std::string_view op_str,
    std::string_view msg,
    std::string_view file,
    int line,
    std::string_view expr_text
) {
    using ValT = std::conditional_t<std::is_convertible_v<L, std::string_view>, std::string, L>;
    std::vector<ValT> lhs;
    lhs.reserve(lhs_init.size());
    for (const auto& item : lhs_init) lhs.push_back(static_cast<ValT>(item));
    assert_binop_at(lhs, rhs_init, std::forward<Pred>(pred), op_str, msg, file, line, expr_text);
}

[[noreturn]] inline void panic(
    std::string_view msg,
    std::string_view file = "",
    int line = 0
) {
    assert_true_at(false, msg, file, line, "panic");
    std::fflush(nullptr);
    std::abort();
}

inline void fail_from_error(
    const Error& err,
    std::string_view fallback_file,
    int fallback_line,
    std::string_view expr_text = "try"
) {
    testing_detail::current_test_failed = true;
    if (!err.frames().empty()) {
        testing_detail::failure_file = err.frames().front().file;
        testing_detail::failure_line = err.frames().front().line;
        std::string tr;
        for (const auto& f : err.frames()) {
            tr += "\n  at ";
            tr += f.file.empty() ? std::string("<unknown>") : f.file;
            if (f.line > 0) {
                tr += ":";
                tr += std::to_string(f.line);
            }
            if (!f.fn.empty()) {
                tr += " in ";
                tr += f.fn;
            }
        }
        testing_detail::failure_trace = std::move(tr);
    } else {
        testing_detail::failure_file = cfire::detail::collapse_runtime_path(fallback_file);
        testing_detail::failure_line = fallback_line;
        testing_detail::failure_trace.clear();
    }
    testing_detail::failure_expr = std::string(expr_text);
    testing_detail::failure_msg = err.message();
}

inline void assert_true(bool cond, std::string_view msg = "assertion failed") {
    assert_true_at(cond, msg, "", 0, "");
}

} // namespace cfire
