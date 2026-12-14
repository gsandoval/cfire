#pragma once
// cfire_prelude.hpp — Zero-overhead C++23 Runtime Prelude for cfire (.cf)
// CFIRE_RUNTIME_VERSION: 0.15.0
// CFIRE_RUNTIME_ARCHIVE_SHA: $Format:%h$

#if defined(__clang__) && !defined(__apple_build_version__)
#  if !defined(__cpp_concepts) || (__cpp_concepts < 202002L)
#    pragma clang diagnostic push
#    pragma clang diagnostic ignored "-Wbuiltin-macro-redefined"
#    undef __cpp_concepts
#    define __cpp_concepts 202002L
#    pragma clang diagnostic pop
#  endif
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <cmath>
#include <concepts>
#include <charconv>
#include <cinttypes>
#include <cstddef>
#include <cstdint>
#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
#ifndef CFIRE_TARGET_IOS
#  if (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE) || (defined(PLATFORM_IOS) && !defined(PLATFORM_MACOS))
#    define CFIRE_TARGET_IOS 1
#  else
#    define CFIRE_TARGET_IOS 0
#  endif
#endif
#include <cstring>
#include <expected>
#include <filesystem>
#include <random>
#include <format>
#include <functional>
#include <future>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#if __has_include(<print>)
#include <print>
#endif
#include <cstdio>
#include <cerrno>
#include <csignal>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <tuple>
#include <utility>
#include <source_location>
#include <variant>
#include <vector>
#if defined(__AVX2__) || defined(__SSE2__)
#include <immintrin.h>
#elif defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#elif defined(__wasm_simd128__)
#include <wasm_simd128.h>
#endif
#if !defined(_WIN32)
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#if !defined(__EMSCRIPTEN__)
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <termios.h>
#if defined(__APPLE__) && !CFIRE_TARGET_IOS
#include <libproc.h>
#endif
#if __has_include(<execinfo.h>) && (defined(__APPLE__) || defined(__GLIBC__))
#include <execinfo.h>
#define CFIRE_PRELUDE_HAS_BACKTRACE 1
#endif
#if (defined(__APPLE__) && !CFIRE_TARGET_IOS) || (defined(__linux__) && defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 34)))
#include <dlfcn.h>
#define CFIRE_PRELUDE_HAS_DLADDR 1
#endif
#if defined(__linux__) && !defined(__ANDROID__) && __has_include(<link.h>)
#include <link.h>
#define CFIRE_PRELUDE_HAS_LINK_H 1
#endif
#endif
#else
#ifndef NOMINMAX
#define NOMINMAX 1
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN 1
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <io.h>
#include <fcntl.h>
#include <windows.h>
#include <psapi.h>
#include <shellapi.h>
#if __has_include(<dbghelp.h>)
#include <dbghelp.h>
#define CFIRE_PRELUDE_HAS_DBGHELP_H 1
#endif
#endif

#include "detail/cfire_demangle.hpp"

#if !__has_include(<print>)
namespace std {
    template <typename... Args>
    inline void print(std::format_string<Args...> fmt, Args&&... args) {
        std::printf("%s", std::format(fmt, std::forward<Args>(args)...).c_str());
    }
    template <typename... Args>
    inline void print(std::FILE* stream, std::format_string<Args...> fmt, Args&&... args) {
        std::fprintf(stream, "%s", std::format(fmt, std::forward<Args>(args)...).c_str());
    }
    template <typename... Args>
    inline void println(std::format_string<Args...> fmt, Args&&... args) {
        std::printf("%s\n", std::format(fmt, std::forward<Args>(args)...).c_str());
    }
    template <typename... Args>
    inline void println(std::FILE* stream, std::format_string<Args...> fmt, Args&&... args) {
        std::fprintf(stream, "%s\n", std::format(fmt, std::forward<Args>(args)...).c_str());
    }
    inline void println() {
        std::printf("\n");
    }
    inline void println(std::FILE* stream) {
        std::fprintf(stream, "\n");
    }
}
#endif

#if defined(__clang__)
#define CFIRE_LIFETIMEBOUND [[clang::lifetimebound]]
#else
#define CFIRE_LIFETIMEBOUND
#endif

inline auto operator+(const std::string& lhs, std::string_view rhs) -> std::string {
    std::string res = lhs;
    res.append(rhs);
    return res;
}

inline auto operator+(std::string_view lhs, const std::string& rhs) -> std::string {
    std::string res(lhs);
    res.append(rhs);
    return res;
}

inline auto operator+(std::string_view lhs, std::string_view rhs) -> std::string {
    std::string res(lhs);
    res.append(rhs);
    return res;
}

inline auto operator+(const char* lhs, std::string_view rhs) -> std::string {
    std::string res(lhs);
    res.append(rhs);
    return res;
}

inline auto operator+(std::string_view lhs, const char* rhs) -> std::string {
    std::string res(lhs);
    res.append(rhs);
    return res;
}

// the lowering of a read-only `str` parameter and of every `&str` view. It is a
// `std::string_view` that also converts implicitly to an owned `std::string`, so a view passed where
// cfire requires an owned `str` (a `move` parameter, field, variable or return value) is copied there.
namespace cfire {
struct str_ref : std::string_view {
    constexpr str_ref() noexcept = default;
    constexpr str_ref(std::string_view sv) noexcept : std::string_view(sv) {}
    str_ref(const std::string& s CFIRE_LIFETIMEBOUND) noexcept : std::string_view(s) {}
    constexpr str_ref(const char* s) noexcept : std::string_view(s) {}
    constexpr str_ref(const char* s, std::size_t n) noexcept : std::string_view(s, n) {}
    operator std::string() const { return std::string(data(), size()); }
    operator std::filesystem::path() const { return std::filesystem::path(std::string_view(*this)); }
};
inline auto operator+(str_ref lhs, str_ref rhs) -> std::string { std::string r(lhs); r.append(rhs); return r; }
inline auto operator+(str_ref lhs, const std::string& rhs) -> std::string { std::string r(lhs); r.append(rhs); return r; }
inline auto operator+(const std::string& lhs, str_ref rhs) -> std::string { std::string r(lhs); r.append(rhs); return r; }
inline auto operator+(str_ref lhs, const char* rhs) -> std::string { std::string r(lhs); r.append(rhs); return r; }
inline auto operator+(const char* lhs, str_ref rhs) -> std::string { std::string r(lhs); r.append(rhs); return r; }
inline auto operator+(str_ref lhs, char rhs) -> std::string { std::string r(lhs); r.push_back(rhs); return r; }
inline auto operator+(char lhs, str_ref rhs) -> std::string { std::string r(1, lhs); r.append(rhs); return r; }
} // namespace cfire
template <>
struct std::formatter<cfire::str_ref, char> : std::formatter<std::string_view, char> {
    template <typename FormatContext>
    auto format(cfire::str_ref s, FormatContext& ctx) const { return std::formatter<std::string_view, char>::format(s, ctx); }
};
template <>
struct std::hash<cfire::str_ref> : std::hash<std::string_view> {};

namespace cfire {
// First-class Unicode scalar value (`char`). Guaranteed 4-byte trivially copyable value; never a byte/char*.
struct Char {
    std::uint32_t value = 0;

    constexpr Char() noexcept = default;
    constexpr explicit Char(std::uint32_t cp) noexcept : value(cp) {}

    [[nodiscard]] constexpr auto operator==(const Char&) const noexcept -> bool = default;
    [[nodiscard]] constexpr auto operator<=>(const Char&) const noexcept = default;

    [[nodiscard]] constexpr explicit operator std::uint32_t() const noexcept { return value; }
    [[nodiscard]] constexpr explicit operator std::int64_t() const noexcept { return static_cast<std::int64_t>(value); }
    [[nodiscard]] constexpr explicit operator std::int32_t() const noexcept { return static_cast<std::int32_t>(value); }
    [[nodiscard]] constexpr explicit operator std::uint64_t() const noexcept { return static_cast<std::uint64_t>(value); }
    [[nodiscard]] constexpr explicit operator std::uint8_t() const noexcept { return static_cast<std::uint8_t>(value); }
    [[nodiscard]] constexpr explicit operator char32_t() const noexcept { return static_cast<char32_t>(value); }
};

namespace utf8 {

[[nodiscard]] constexpr auto encode(std::uint32_t cp, char out[4]) noexcept -> std::size_t {
    if (cp <= 0x7Fu) {
        out[0] = static_cast<char>(cp);
        return 1;
    }
    if (cp <= 0x7FFu) {
        out[0] = static_cast<char>(0xC0u | (cp >> 6));
        out[1] = static_cast<char>(0x80u | (cp & 0x3Fu));
        return 2;
    }
    if (cp <= 0xFFFFu && (cp < 0xD800u || cp > 0xDFFFu)) {
        out[0] = static_cast<char>(0xE0u | (cp >> 12));
        out[1] = static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu));
        out[2] = static_cast<char>(0x80u | (cp & 0x3Fu));
        return 3;
    }
    if (cp <= 0x10FFFFu && (cp < 0xD800u || cp > 0xDFFFu)) {
        out[0] = static_cast<char>(0xF0u | (cp >> 18));
        out[1] = static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu));
        out[2] = static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu));
        out[3] = static_cast<char>(0x80u | (cp & 0x3Fu));
        return 4;
    }
    out[0] = static_cast<char>(0xEFu);
    out[1] = static_cast<char>(0xBFu);
    out[2] = static_cast<char>(0xBDu);
    return 3;
}

[[nodiscard]] inline auto decode_one(std::string_view s, std::size_t& i) noexcept -> std::uint32_t {
    const auto b0 = static_cast<unsigned char>(s[i]);
    if (b0 < 0x80u) {
        ++i;
        return b0;
    }
    std::uint32_t cp = 0;
    std::size_t extra = 0;
    std::uint32_t min_cp = 0;
    if ((b0 & 0xE0u) == 0xC0u) { cp = b0 & 0x1Fu; extra = 1; min_cp = 0x80u; }
    else if ((b0 & 0xF0u) == 0xE0u) { cp = b0 & 0x0Fu; extra = 2; min_cp = 0x800u; }
    else if ((b0 & 0xF8u) == 0xF0u) { cp = b0 & 0x07u; extra = 3; min_cp = 0x10000u; }
    else { ++i; return 0xFFFDu; }
    if (i + extra >= s.size()) { ++i; return 0xFFFDu; }
    for (std::size_t k = 1; k <= extra; ++k) {
        const auto bk = static_cast<unsigned char>(s[i + k]);
        if ((bk & 0xC0u) != 0x80u) { ++i; return 0xFFFDu; }
        cp = (cp << 6) | (bk & 0x3Fu);
    }
    if (cp < min_cp || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) {
        ++i;
        return 0xFFFDu;
    }
    i += extra + 1;
    return cp;
}

[[nodiscard]] inline auto is_ascii(std::string_view s) noexcept -> bool {
    const char* p = s.data();
    const std::size_t n = s.size();
    std::size_t i = 0;
#if defined(__SSE2__)
    for (; i + 16 <= n; i += 16) {
        __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p + i));
        if (_mm_movemask_epi8(v) != 0) return false;
    }
#elif (defined(__ARM_NEON) || defined(__ARM_NEON__)) && (defined(__aarch64__) || defined(_M_ARM64))
    for (; i + 16 <= n; i += 16) {
        uint8x16_t v = vld1q_u8(reinterpret_cast<const std::uint8_t*>(p + i));
        if (vmaxvq_u8(v) >= 0x80u) return false;
    }
#endif
    for (; i + 8 <= n; i += 8) {
        std::uint64_t w = 0;
        std::memcpy(&w, p + i, 8);
        if ((w & 0x8080808080808080ULL) != 0) return false;
    }
    for (; i < n; ++i) {
        if (static_cast<unsigned char>(p[i]) >= 0x80u) return false;
    }
    return true;
}

[[nodiscard]] inline auto count_chars(std::string_view s) noexcept -> std::int64_t {
    const char* p = s.data();
    const std::size_t n = s.size();
    std::size_t i = 0;
    std::int64_t count = 0;
    while (i < n) {
#if defined(__SSE2__)
        while (i + 16 <= n) {
            __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p + i));
            if (_mm_movemask_epi8(v) != 0) break;
            count += 16;
            i += 16;
        }
#elif (defined(__ARM_NEON) || defined(__ARM_NEON__)) && (defined(__aarch64__) || defined(_M_ARM64))
        while (i + 16 <= n) {
            uint8x16_t v = vld1q_u8(reinterpret_cast<const std::uint8_t*>(p + i));
            if (vmaxvq_u8(v) >= 0x80u) break;
            count += 16;
            i += 16;
        }
#endif
        while (i + 8 <= n) {
            std::uint64_t w = 0;
            std::memcpy(&w, p + i, 8);
            if ((w & 0x8080808080808080ULL) != 0) break;
            count += 8;
            i += 8;
        }
        if (i >= n) break;
        if (static_cast<unsigned char>(p[i]) < 0x80u) {
            ++i;
            ++count;
        } else {
            (void)decode_one(s, i);
            ++count;
        }
    }
    return count;
}

} // namespace utf8

[[nodiscard]] constexpr auto char_from_u32(std::uint32_t cp) noexcept -> std::optional<Char> {
    if (cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) return std::nullopt;
    return Char{cp};
}

[[nodiscard]] constexpr auto char_ctor(std::uint8_t b) noexcept -> Char {
    return Char{static_cast<std::uint32_t>(b)};
}
[[nodiscard]] constexpr auto char_ctor(Char c) noexcept -> Char {
    return c;
}
} // namespace cfire
template <>
struct std::formatter<cfire::Char, char> : std::formatter<std::string_view, char> {
    template <typename FormatContext>
    auto format(cfire::Char c, FormatContext& ctx) const {
        char buf[4];
        const std::size_t n = cfire::utf8::encode(c.value, buf);
        return std::formatter<std::string_view, char>::format(std::string_view(buf, n), ctx);
    }
};
template <>
struct std::hash<cfire::Char> {
    [[nodiscard]] auto operator()(cfire::Char c) const noexcept -> std::size_t {
        return std::hash<std::uint32_t>{}(c.value);
    }
};

// the lowering of a read-only `[]T` parameter. Parameters are views by default, so a whole slice, a
// sub-slice (`xs[1..]`, a `..rest` pattern) or a fixed array passes without a copy; like `str_ref`, it converts
// implicitly to an owned `std::vector<T>` wherever cfire needs one (a field, a `mut` copy, a return value).
namespace cfire {
template <typename T>
struct slice_ref : std::span<const T> {
    using base = std::span<const T>;
    constexpr slice_ref() noexcept = default;
    constexpr slice_ref(std::span<const T> s) noexcept : base(s) {}
    constexpr slice_ref(std::span<T> s) noexcept : base(s.data(), s.size()) {}
    slice_ref(const std::vector<T>& v CFIRE_LIFETIMEBOUND) noexcept : base(v.data(), v.size()) {}
    template <std::size_t N>
    constexpr slice_ref(const std::array<T, N>& a CFIRE_LIFETIMEBOUND) noexcept : base(a.data(), N) {}
    constexpr slice_ref(std::initializer_list<T> il CFIRE_LIFETIMEBOUND) noexcept : base(il.begin(), il.size()) {}
    operator std::vector<T>() const { return std::vector<T>(this->begin(), this->end()); }
    [[nodiscard]] auto to_vector() const -> std::vector<T> { return std::vector<T>(this->begin(), this->end()); }
    [[nodiscard]] friend auto operator==(const slice_ref& a, const slice_ref& b) -> bool { return std::ranges::equal(a, b); }
    [[nodiscard]] friend auto operator==(const slice_ref& a, const std::vector<T>& b) -> bool { return std::ranges::equal(a, b); }
};
template <typename T>
struct is_span_like : std::false_type {};
template <typename T, std::size_t E>
struct is_span_like<std::span<T, E>> : std::true_type {};
template <typename T>
struct is_span_like<slice_ref<T>> : std::true_type {};
// `mut copy := view` owns its elements; any other value is passed through unchanged.
template <typename V>
[[nodiscard]] inline auto own_copy(V&& v) -> decltype(auto) {
    using D = std::remove_cvref_t<V>;
    if constexpr (is_span_like<D>::value) {
        return std::vector<std::remove_const_t<typename D::element_type>>(v.begin(), v.end());
    } else {
        return std::forward<V>(v);
    }
}
} // namespace cfire

// Allow comparison between smart pointers, raw pointers, optionals, and `none`
namespace cfire {
struct None_t {
    constexpr operator std::nullopt_t() const noexcept { return std::nullopt; }
    template <typename T>
    constexpr operator std::optional<T>() const noexcept { return std::nullopt; }
    template <typename T>
    constexpr operator T*() const noexcept { return nullptr; }
    template <typename T>
    constexpr operator std::shared_ptr<T>() const noexcept { return nullptr; }
    template <typename T>
    constexpr operator std::unique_ptr<T>() const noexcept { return nullptr; }
    constexpr auto operator==(std::nullopt_t) const noexcept -> bool { return true; }
    constexpr auto operator!=(std::nullopt_t) const noexcept -> bool { return false; }
};
inline constexpr None_t none{};

[[noreturn]] inline void panic(std::string_view msg) {
    std::println(stderr, "panic: {}", msg);
    std::fflush(nullptr);  // stdout is fully buffered on a pipe; keep what ran before the panic
    std::abort();
}

template <typename A, typename B>
[[nodiscard]] constexpr auto div(A a, B b) {
    if constexpr (std::is_integral_v<A> && std::is_integral_v<B>) {
        if (b == 0) [[unlikely]] {
            cfire::panic("division by zero");
        }
        using R = decltype(a / b);
        if constexpr (std::is_signed_v<R>) {
            // MIN / -1 overflows (UB, traps on x86); release wraps like every other overflow.
            if (static_cast<R>(b) == R{-1} && static_cast<R>(a) == std::numeric_limits<R>::min()) [[unlikely]] {
                return static_cast<R>(a);
            }
        }
    }
    return a / b;
}

template <typename A, typename B>
[[nodiscard]] constexpr auto mod(A a, B b) {
    if constexpr (std::is_floating_point_v<A> || std::is_floating_point_v<B>) {
        // float `%` is IEEE `fmod` (sign of the dividend; `x % 0.0` is NaN, not a panic).
        using R = std::common_type_t<A, B>;
        return std::fmod(static_cast<R>(a), static_cast<R>(b));
    } else {
        if (b == 0) [[unlikely]] {
            cfire::panic("division by zero");
        }
        if constexpr (std::is_integral_v<A> && std::is_integral_v<B>) {
            using R = decltype(a % b);
            if constexpr (std::is_signed_v<R>) {
                if (static_cast<R>(b) == R{-1}) [[unlikely]] return R{0};  // MIN % -1 is UB in C++
            }
        }
        return a % b;
    }
}
} // namespace cfire

using cfire::none;
using cfire::None_t;
using cfire::panic;

template <typename T>
inline auto operator==(const std::shared_ptr<T>& ptr, cfire::None_t) noexcept -> bool { return ptr == nullptr; }
template <typename T>
inline auto operator!=(const std::shared_ptr<T>& ptr, cfire::None_t) noexcept -> bool { return ptr != nullptr; }
template <typename T>
inline auto operator==(cfire::None_t, const std::shared_ptr<T>& ptr) noexcept -> bool { return ptr == nullptr; }
template <typename T>
inline auto operator!=(cfire::None_t, const std::shared_ptr<T>& ptr) noexcept -> bool { return ptr != nullptr; }

template <typename T>
inline auto operator==(const std::unique_ptr<T>& ptr, cfire::None_t) noexcept -> bool { return ptr == nullptr; }
template <typename T>
inline auto operator!=(const std::unique_ptr<T>& ptr, cfire::None_t) noexcept -> bool { return ptr != nullptr; }
template <typename T>
inline auto operator==(cfire::None_t, const std::unique_ptr<T>& ptr) noexcept -> bool { return ptr == nullptr; }
template <typename T>
inline auto operator!=(cfire::None_t, const std::unique_ptr<T>& ptr) noexcept -> bool { return ptr != nullptr; }

template <typename T>
inline auto operator==(T* ptr, cfire::None_t) noexcept -> bool { return ptr == nullptr; }
template <typename T>
inline auto operator!=(T* ptr, cfire::None_t) noexcept -> bool { return ptr != nullptr; }
template <typename T>
inline auto operator==(cfire::None_t, T* ptr) noexcept -> bool { return ptr == nullptr; }
template <typename T>
inline auto operator!=(cfire::None_t, T* ptr) noexcept -> bool { return ptr != nullptr; }

template <typename T>
inline auto operator==(const std::optional<T>& opt, cfire::None_t) noexcept -> bool { return !opt.has_value(); }
template <typename T>
inline auto operator!=(const std::optional<T>& opt, cfire::None_t) noexcept -> bool { return opt.has_value(); }
template <typename T>
inline auto operator==(cfire::None_t, const std::optional<T>& opt) noexcept -> bool { return !opt.has_value(); }
template <typename T>
inline auto operator!=(cfire::None_t, const std::optional<T>& opt) noexcept -> bool { return opt.has_value(); }

// Allow comparison between smart pointers and `none` (std::nullopt)
template <typename T>
inline auto operator==(const std::shared_ptr<T>& ptr, std::nullopt_t) noexcept -> bool {
    return ptr == nullptr;
}
template <typename T>
inline auto operator!=(const std::shared_ptr<T>& ptr, std::nullopt_t) noexcept -> bool {
    return ptr != nullptr;
}
template <typename T>
inline auto operator==(std::nullopt_t, const std::shared_ptr<T>& ptr) noexcept -> bool {
    return ptr == nullptr;
}
template <typename T>
inline auto operator!=(std::nullopt_t, const std::shared_ptr<T>& ptr) noexcept -> bool {
    return ptr != nullptr;
}

template <typename T>
inline auto operator==(const std::unique_ptr<T>& ptr, std::nullopt_t) noexcept -> bool {
    return ptr == nullptr;
}
template <typename T>
inline auto operator!=(const std::unique_ptr<T>& ptr, std::nullopt_t) noexcept -> bool {
    return ptr != nullptr;
}
template <typename T>
inline auto operator==(std::nullopt_t, const std::unique_ptr<T>& ptr) noexcept -> bool {
    return ptr == nullptr;
}
template <typename T>
inline auto operator!=(std::nullopt_t, const std::unique_ptr<T>& ptr) noexcept -> bool {
    return ptr != nullptr;
}

template <typename T>
inline auto operator==(T* ptr, std::nullopt_t) noexcept -> bool {
    return ptr == nullptr;
}
template <typename T>
inline auto operator!=(T* ptr, std::nullopt_t) noexcept -> bool {
    return ptr != nullptr;
}
template <typename T>
inline auto operator==(std::nullopt_t, T* ptr) noexcept -> bool {
    return ptr == nullptr;
}
template <typename T>
inline auto operator!=(std::nullopt_t, T* ptr) noexcept -> bool {
    return ptr != nullptr;
}

namespace cfire::detail {

// --- Secure temporary storage & per-user caches ---
// Never use a predictable or shared name under the temp directory: on a multi-user machine another
// account can pre-create it (symlink attacks, cache poisoning, reading private documents). Temp data
// lives in a private directory created atomically (mkdtemp, mode 0700) that is removed on scope exit.
class SecureTempDir {
public:
    explicit SecureTempDir(std::string_view prefix = "cfire") {
        std::error_code ec;
        auto base = std::filesystem::temp_directory_path(ec);
        if (ec || base.empty()) base = std::filesystem::current_path(ec);
#if !defined(_WIN32)
        std::string tmpl = (base / (std::string(prefix) + "_XXXXXX")).string();
        if (char* res = ::mkdtemp(tmpl.data())) path_ = res;
#else
        std::random_device rd;
        for (int attempt = 0; attempt < 64 && path_.empty(); ++attempt) {
            auto cand = base / std::format("{}_{:016x}", prefix, (static_cast<std::uint64_t>(rd()) << 32) ^ rd());
            if (std::filesystem::create_directory(cand, ec)) path_ = cand;  // false if it already exists
        }
#endif
    }
    ~SecureTempDir() {
        if (!path_.empty() && !keep_) {
            std::error_code ec;
            std::filesystem::remove_all(path_, ec);
        }
    }
    SecureTempDir(const SecureTempDir&) = delete;
    SecureTempDir& operator=(const SecureTempDir&) = delete;
    SecureTempDir(SecureTempDir&& o) noexcept
        : path_(std::exchange(o.path_, {})), keep_(std::exchange(o.keep_, false)) {}
    SecureTempDir& operator=(SecureTempDir&& o) noexcept {
        if (this != &o) {
            if (!path_.empty() && !keep_) {
                std::error_code ec;
                std::filesystem::remove_all(path_, ec);
            }
            path_ = std::exchange(o.path_, {});
            keep_ = std::exchange(o.keep_, false);
        }
        return *this;
    }

    [[nodiscard]] auto ok() const noexcept -> bool { return !path_.empty(); }
    [[nodiscard]] auto path() const noexcept -> const std::filesystem::path& { return path_; }
    [[nodiscard]] auto file(std::string_view name) const -> std::filesystem::path { return path_ / name; }
    // Leaves the directory in place (e.g. a build output the caller hands to another process).
    auto release() noexcept -> std::filesystem::path { keep_ = true; return path_; }

private:
    std::filesystem::path path_{};
    bool keep_ = false;
};

inline constexpr std::string_view kCacheMarkerName = ".cfire-cache";

[[nodiscard]] inline auto is_known_cache_entry(std::string_view name) noexcept -> bool {
    if (name == "pch" || name == "bin" || name == "libs" || name == "headers" ||
        name == "ast" || name == "pkg" || name == "doc" || name == "mcp" || name == "test" ||
        name == "emscripten" || name == "ipc" || name == "ipc-test" ||
        name == "test-header-cache" || name == "secure-temp-test" || name == "probes.json") {
        return true;
    }
    return name.starts_with(".write_probe_") || name.starts_with("probes.json.tmp.");
}

[[nodiscard]] inline auto is_same_or_ancestor_path(
    const std::filesystem::path& candidate_anc,
    const std::filesystem::path& target
) -> bool {
    if (candidate_anc.empty() || target.empty()) return false;
    std::error_code aec, tec;
    auto anc = std::filesystem::weakly_canonical(candidate_anc, aec);
    if (aec || anc.empty()) anc = candidate_anc.lexically_normal();
    auto cur = std::filesystem::weakly_canonical(target, tec);
    if (tec || cur.empty()) cur = target.lexically_normal();
    while (!cur.empty()) {
        if (cur == anc) return true;
        auto parent = cur.parent_path();
        if (parent == cur) break;
        cur = std::move(parent);
    }
    return false;
}

[[nodiscard]] inline auto is_dangerous_cache_root(const std::filesystem::path& p) -> bool {
    if (p.empty()) return true;
    std::error_code ec;
    auto st = std::filesystem::symlink_status(p, ec);
    if (std::filesystem::is_symlink(st)) return true;
    auto canon = std::filesystem::weakly_canonical(p, ec);
    if (ec || canon.empty()) canon = p.lexically_normal();
    if (canon == canon.root_path()) return true;
    auto check_home = [&](const char* env_var) -> bool {
        if (const char* v = std::getenv(env_var); v && *v) {
            std::filesystem::path hp(v);
            if (is_same_or_ancestor_path(canon, hp)) return true;
            std::error_code hec;
            auto hcan = std::filesystem::weakly_canonical(hp / ".cfire", hec);
            if (hec || hcan.empty()) hcan = (hp / ".cfire").lexically_normal();
            if (canon == hcan) return true;
        }
        return false;
    };
    if (check_home("HOME")) return true;
#if defined(_WIN32)
    if (check_home("USERPROFILE")) return true;
#endif
    return false;
}

[[nodiscard]] inline auto has_foreign_cache_entries(const std::filesystem::path& root) -> bool {
    std::error_code ec;
    auto st = std::filesystem::symlink_status(root, ec);
    if (!std::filesystem::exists(st)) return false;
    if (std::filesystem::is_symlink(st) || !std::filesystem::is_directory(st)) return true;
    for (const auto& entry : std::filesystem::directory_iterator(root, ec)) {
        if (ec) return true;
        const std::string fname = entry.path().filename().string();
        if (fname == kCacheMarkerName) {
            auto mst = entry.symlink_status(ec);
            if (ec || std::filesystem::is_symlink(mst) || !std::filesystem::is_regular_file(mst)) return true;
            continue;
        }
        if (!is_known_cache_entry(fname)) return true;
    }
    return false;
}

// Read-only resolution of the configured user cache root (`Q63`):
//   CFIRE_CACHE_DIR > $XDG_CACHE_HOME/cfire > OS-native user cache.
[[nodiscard]] inline auto resolve_configured_cache_root() -> std::filesystem::path {
    auto env = [](const char* k) -> std::string {
        const char* v = std::getenv(k);
        return (v && *v) ? std::string(v) : std::string();
    };
    if (auto override_dir = env("CFIRE_CACHE_DIR"); !override_dir.empty()) {
        return std::filesystem::path(override_dir);
    }
#if defined(_WIN32)
    if (auto xdg = env("XDG_CACHE_HOME"); !xdg.empty()) {
        return std::filesystem::path(xdg) / "cfire";
    }
    if (auto la = env("LOCALAPPDATA"); !la.empty()) {
        return std::filesystem::path(la) / "cfire" / "cache";
    }
    if (auto up = env("USERPROFILE"); !up.empty()) {
        return std::filesystem::path(up) / "AppData" / "Local" / "cfire" / "cache";
    }
    if (auto home = env("HOME"); !home.empty()) {
        return std::filesystem::path(home) / ".cache" / "cfire";
    }
#else
    if (auto xdg = env("XDG_CACHE_HOME"); !xdg.empty() && xdg.starts_with("/")) {
        return std::filesystem::path(xdg) / "cfire";
    }
    if (auto home = env("HOME"); !home.empty()) {
#if defined(__APPLE__)
        return std::filesystem::path(home) / "Library" / "Caches" / "cfire";
#else
        return std::filesystem::path(home) / ".cache" / "cfire";
#endif
    }
#endif
    return {};
}

[[nodiscard]] inline auto write_cache_marker(const std::filesystem::path& root) -> bool {
    std::filesystem::path marker = root / kCacheMarkerName;
    std::error_code ec;
    auto mst = std::filesystem::symlink_status(marker, ec);
    if (std::filesystem::is_symlink(mst)) return false;
    if (std::filesystem::exists(mst)) {
        return std::filesystem::is_regular_file(mst);
    }
#if defined(_WIN32)
    std::FILE* fp = ::_wfopen(marker.wstring().c_str(), L"wb");
#else
    std::FILE* fp = std::fopen(marker.c_str(), "wb");
#endif
    if (!fp) return false;
    static constexpr char kHeader[] = "cfire-cache-v1\n";
    const std::size_t wrote = std::fwrite(kHeader, 1, sizeof(kHeader) - 1, fp);
    const int closed = std::fclose(fp);
    if (wrote != sizeof(kHeader) - 1 || closed != 0) return false;
#if !defined(_WIN32)
    ::chmod(marker.c_str(), 0600);
#endif
    return true;
}

[[nodiscard]] inline auto ensure_initialized_cache_root(const std::filesystem::path& root) -> bool {
    if (is_dangerous_cache_root(root)) return false;
    if (has_foreign_cache_entries(root)) return false;
    std::error_code ec;
    std::filesystem::create_directories(root, ec);
    if (ec || !std::filesystem::is_directory(root, ec)) return false;
#if !defined(_WIN32)
    ::chmod(root.c_str(), 0700);
#endif
    return write_cache_marker(root);
}

[[nodiscard]] inline auto fallback_secure_cache_root() -> const std::filesystem::path& {
    static SecureTempDir s_fallback("cfire_cache");
    if (s_fallback.ok()) {
        (void)write_cache_marker(s_fallback.path());
    }
    return s_fallback.path();
}

// Single OS-native / XDG user cache root with mode 0700 and `.cfire-cache` marker; falls back to
// a per-process SecureTempDir rather than any shared or predictable temp-dir name.
[[nodiscard]] inline auto user_cache_dir(std::string_view sub) -> std::filesystem::path {
    std::filesystem::path root = resolve_configured_cache_root();
    if (!ensure_initialized_cache_root(root)) {
        root = fallback_secure_cache_root();
    }
    if (root.empty()) return {};
    if (sub.empty()) return root;
    std::filesystem::path dir = root / sub;
    std::error_code ec;
    auto st = std::filesystem::symlink_status(dir, ec);
    if (std::filesystem::is_symlink(st)) return {};
    std::filesystem::create_directories(dir, ec);
    if (ec || !std::filesystem::is_directory(dir, ec)) return {};
#if !defined(_WIN32)
    ::chmod(dir.c_str(), 0700);
#endif
    return dir;
}

struct DisplayPrefixEntry {
    char prefix[512];
    char replacement[128];
};
inline DisplayPrefixEntry g_display_prefixes[16]{};
inline std::size_t g_display_prefix_count = 0;

inline void register_display_path_prefix(const char* prefix, const char* replacement) noexcept {
    if (!prefix || !*prefix || g_display_prefix_count >= 16) return;
    auto& slot = g_display_prefixes[g_display_prefix_count++];
    std::size_t pn = std::strlen(prefix);
    if (pn >= sizeof(slot.prefix)) pn = sizeof(slot.prefix) - 1;
    std::memcpy(slot.prefix, prefix, pn);
    slot.prefix[pn] = '\0';
    if (replacement) {
        std::size_t rn = std::strlen(replacement);
        if (rn >= sizeof(slot.replacement)) rn = sizeof(slot.replacement) - 1;
        std::memcpy(slot.replacement, replacement, rn);
        slot.replacement[rn] = '\0';
    } else {
        slot.replacement[0] = '\0';
    }
}

[[nodiscard]] inline auto collapse_runtime_path(std::string_view file) -> std::string {
    if (file.empty() || g_display_prefix_count == 0) return std::string(file);
    std::string norm(file);
    std::replace(norm.begin(), norm.end(), '\\', '/');
    for (std::size_t i = 0; i < g_display_prefix_count; ++i) {
        std::string_view pref(g_display_prefixes[i].prefix);
        if (norm.size() > pref.size()) {
            bool match = true;
            for (std::size_t k = 0; k < pref.size(); ++k) {
#if defined(_WIN32)
                auto ca = static_cast<unsigned char>(norm[k]);
                auto cb = static_cast<unsigned char>(pref[k]);
                if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca + 32);
                if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb + 32);
                if (ca != cb) { match = false; break; }
#else
                if (norm[k] != pref[k]) { match = false; break; }
#endif
            }
            if (match) {
                return std::string(g_display_prefixes[i].replacement) + norm.substr(pref.size());
            }
        }
    }
    return norm;
}

} // namespace cfire::detail

namespace cfire {

// --- Error Type for T! (std::expected<T, cfire::Error>) ---
struct ErrorFrame {
    std::string file;
    int line = 0;
    std::string fn;
};

class Error {
public:
    Error(std::string msg, int code = 0) : msg_(std::move(msg)), code_(code) {}
    Error(std::string_view msg, int code = 0) : msg_(msg), code_(code) {}
    Error(const char* msg, int code = 0) : msg_(msg ? msg : ""), code_(code) {}
    [[nodiscard]] auto message() const noexcept -> const std::string& { return msg_; }
    [[nodiscard]] auto code() const noexcept -> int { return code_; }
    [[nodiscard]] auto size() const noexcept -> std::size_t { return msg_.size(); }
    [[nodiscard]] auto data() const noexcept -> const char* { return msg_.data(); }
    [[nodiscard]] auto c_str() const noexcept -> const char* { return msg_.c_str(); }
    [[nodiscard]] auto frames() const noexcept -> const std::vector<ErrorFrame>& { return frames_; }

    void push_frame(std::string_view file, int line, std::string_view fn) {
        if (file.empty() && line <= 0) return;
        std::string collapsed = detail::collapse_runtime_path(file);
        if (!frames_.empty()) {
            const auto& back = frames_.back();
            if (back.file == collapsed && back.line == line && back.fn == fn) return;
        }
        if (frames_.size() < 64) {
            frames_.push_back(ErrorFrame{std::move(collapsed), line, std::string(fn)});
        }
    }

    [[nodiscard]] auto file() const -> std::string {
        return frames_.empty() ? std::string{} : frames_.front().file;
    }

    [[nodiscard]] auto line() const noexcept -> std::int64_t {
        return frames_.empty() ? 0 : static_cast<std::int64_t>(frames_.front().line);
    }

    [[nodiscard]] auto trace() const -> std::string {
        std::string out = msg_;
        for (const auto& f : frames_) {
            out += "\n  at ";
            out += f.file.empty() ? std::string("<unknown>") : f.file;
            if (f.line > 0) {
                out += ":";
                out += std::to_string(f.line);
            }
            if (!f.fn.empty()) {
                out += " in ";
                out += f.fn;
            }
        }
        return out;
    }

private:
    std::string msg_;
    int code_ = 0;
    std::vector<ErrorFrame> frames_{};
};

namespace detail {
inline void push_error_frame(Error& err, std::string_view file, int line, std::string_view fn) {
    err.push_frame(file, line, fn);
}

[[nodiscard]] inline auto push_error_frame_unexp(std::unexpected<Error> err, std::string_view file, int line, std::string_view fn)
    -> std::unexpected<Error> {
    err.error().push_frame(file, line, fn);
    return err;
}

template <typename ErrArg>
[[nodiscard]] inline auto make_error_at(ErrArg&& msg, int code, std::string_view file, int line, std::string_view fn)
    -> std::unexpected<Error> {
    Error e(std::forward<ErrArg>(msg), code);
    e.push_frame(file, line, fn);
    return std::unexpected<Error>(std::move(e));
}

template <typename ErrArg>
[[nodiscard]] inline auto make_error_at(ErrArg&& msg, std::string_view file, int line, std::string_view fn)
    -> std::unexpected<Error> {
    if constexpr (std::is_same_v<std::decay_t<ErrArg>, Error>) {
        Error e = std::forward<ErrArg>(msg);
        e.push_frame(file, line, fn);
        return std::unexpected<Error>(std::move(e));
    } else if constexpr (std::is_same_v<std::decay_t<ErrArg>, std::unexpected<Error>>) {
        Error e = std::forward<ErrArg>(msg).error();
        e.push_frame(file, line, fn);
        return std::unexpected<Error>(std::move(e));
    } else {
        Error e(std::forward<ErrArg>(msg), 0);
        e.push_frame(file, line, fn);
        return std::unexpected<Error>(std::move(e));
    }
}

inline void report_error(const Error& err) {
    if (err.frames().empty()) {
        std::println(stderr, "Error: {}", err.message());
    } else {
        std::println(stderr, "Error: {}", err.trace());
    }
}
} // namespace detail

[[nodiscard]] inline auto make_error(std::string msg, int code = 0) -> std::unexpected<Error> {
    return std::unexpected<Error>(Error(std::move(msg), code));
}

[[nodiscard]] inline auto make_error(std::string_view msg, int code = 0) -> std::unexpected<Error> {
    return std::unexpected<Error>(Error(std::string(msg), code));
}

[[nodiscard]] inline auto make_error(const char* msg, int code = 0) -> std::unexpected<Error> {
    return std::unexpected<Error>(Error(msg ? std::string(msg) : std::string{}, code));
}

[[nodiscard]] inline auto make_error(Error err) -> std::unexpected<Error> {
    return std::unexpected<Error>(std::move(err));
}

[[nodiscard]] inline auto make_error(std::unexpected<Error> err) -> std::unexpected<Error> {
    return err;
}

[[nodiscard]] inline auto error(std::string msg, int code = 0) -> std::unexpected<Error> {
    return make_error(std::move(msg), code);
}

[[nodiscard]] inline auto error(std::string_view msg, int code = 0) -> std::unexpected<Error> {
    return make_error(msg, code);
}

[[nodiscard]] inline auto error(const char* msg, int code = 0) -> std::unexpected<Error> {
    return make_error(msg, code);
}

// --- Runtime-evaluated format / print fallback for non-literal format strings ---
template <typename... Args>
inline void runtime_println(std::string_view fmt, Args&&... args) {
    std::string s = std::vformat(fmt, std::make_format_args(args...));
    std::println("{}", s);
}

template <typename... Args>
inline void runtime_println(std::FILE* stream, std::string_view fmt, Args&&... args) {
    std::string s = std::vformat(fmt, std::make_format_args(args...));
    std::println(stream, "{}", s);
}

template <typename... Args>
inline void runtime_print(std::string_view fmt, Args&&... args) {
    std::string s = std::vformat(fmt, std::make_format_args(args...));
    std::print("{}", s);
}

template <typename... Args>
inline void runtime_print(std::FILE* stream, std::string_view fmt, Args&&... args) {
    std::string s = std::vformat(fmt, std::make_format_args(args...));
    std::print(stream, "{}", s);
}

template <typename... Args>
inline auto runtime_format(std::string_view fmt, Args&&... args) -> std::string {
    return std::vformat(fmt, std::make_format_args(args...));
}

// --- Overloaded Visitor Helper for `match` on Tagged Enums (`std::variant`) ---
template <class... Ts>
struct overloaded : Ts... {
    using Ts::operator()...;
};
template <class... Ts>
overloaded(Ts...) -> overloaded<Ts...>;

// --- Zero-Cost RAII Scope Guard for `defer` ---
template <typename F>
class ScopeExit {
public:
    explicit ScopeExit(F&& fn) noexcept : fn_(std::forward<F>(fn)) {}
    ~ScopeExit() noexcept { fn_(); }
    ScopeExit(const ScopeExit&) = delete;
    auto operator=(const ScopeExit&) -> ScopeExit& = delete;
private:
    F fn_;
};

template <typename F>
[[nodiscard]] auto scope_exit(F&& fn) noexcept -> ScopeExit<std::decay_t<F>> {
    return ScopeExit<std::decay_t<F>>(std::forward<F>(fn));
}

// --- key hashing for `map[K]V` and `Set[T]`. Anything `std::hash` handles is hashed by it;
// tuples and pairs combine their elements; a cfire struct provides `cfire_hash()` when all its fields are
// hashable. A type with none of these is not a valid key.
namespace detail {
inline void hash_mix(std::size_t& seed, std::size_t h) noexcept {
    seed ^= h + 0x9e3779b97f4a7c15ULL + (seed << 6) + (seed >> 2);
}
template <typename T>
struct is_std_optional : std::false_type {};
template <typename T>
struct is_std_optional<std::optional<T>> : std::true_type {};
template <typename T>
inline constexpr bool is_std_optional_v = is_std_optional<std::remove_cvref_t<T>>::value;
template <typename T>
struct KeyHash {
    KeyHash() = delete;  // not hashable
};
template <typename T>
concept std_hashable = requires(const T& v) { { std::hash<T>{}(v) } -> std::convertible_to<std::size_t>; };
template <typename T>
concept key_hashable = requires(const T& v) { { KeyHash<T>{}(v) } -> std::convertible_to<std::size_t>; };
template <std_hashable T>
    requires(!is_std_optional_v<T>)
struct KeyHash<T> {
    [[nodiscard]] auto operator()(const T& v) const noexcept -> std::size_t { return std::hash<T>{}(v); }
};
template <typename T>
    requires key_hashable<T>
struct KeyHash<std::optional<T>> {
    [[nodiscard]] auto operator()(const std::optional<T>& v) const -> std::size_t {
        if (!v.has_value()) return 0x9e3779b97f4a7c15ULL;
        std::size_t seed = 1;
        hash_mix(seed, KeyHash<T>{}(*v));
        return seed;
    }
};
template <typename T, std::size_t N>
    requires key_hashable<T>
struct KeyHash<std::array<T, N>> {
    [[nodiscard]] auto operator()(const std::array<T, N>& v) const -> std::size_t {
        std::size_t seed = N;
        for (const auto& e : v) hash_mix(seed, KeyHash<T>{}(e));
        return seed;
    }
};
template <typename T>
    requires key_hashable<T>
struct KeyHash<std::vector<T>> {
    [[nodiscard]] auto operator()(const std::vector<T>& v) const -> std::size_t {
        std::size_t seed = v.size();
        for (const auto& e : v) hash_mix(seed, KeyHash<T>{}(e));
        return seed;
    }
};
template <typename... Ts>
    requires(key_hashable<Ts> && ...)
struct KeyHash<std::tuple<Ts...>> {
    [[nodiscard]] auto operator()(const std::tuple<Ts...>& v) const -> std::size_t {
        std::size_t seed = sizeof...(Ts);
        std::apply([&](const auto&... e) { (hash_mix(seed, KeyHash<std::remove_cvref_t<decltype(e)>>{}(e)), ...); }, v);
        return seed;
    }
};
template <typename A, typename B>
    requires key_hashable<A> && key_hashable<B>
struct KeyHash<std::pair<A, B>> {
    [[nodiscard]] auto operator()(const std::pair<A, B>& v) const -> std::size_t {
        std::size_t seed = 2;
        hash_mix(seed, KeyHash<A>{}(v.first));
        hash_mix(seed, KeyHash<B>{}(v.second));
        return seed;
    }
};
template <typename T>
    requires(!std_hashable<T>) && requires(const T& v) { { v.cfire_hash() } -> std::convertible_to<std::size_t>; }
struct KeyHash<T> {
    [[nodiscard]] auto operator()(const T& v) const -> std::size_t { return v.cfire_hash(); }
};
template <typename T>
inline void hash_field(std::size_t& seed, const T& v) {
    hash_mix(seed, KeyHash<T>{}(v));
}
} // namespace detail

// --- Transparent Hash Map (`map[K]V`) with Zero-Allocation String Lookup ---
struct StringHash {
    using is_transparent = void;
    [[nodiscard]] auto operator()(std::string_view sv) const noexcept -> std::size_t {
        return std::hash<std::string_view>{}(sv);
    }
    [[nodiscard]] auto operator()(const char* s) const noexcept -> std::size_t {
        return std::hash<std::string_view>{}(s);
    }
    [[nodiscard]] auto operator()(const std::string& s) const noexcept -> std::size_t {
        return std::hash<std::string_view>{}(s);
    }
};

template <typename K, typename V>
class Map {
public:
    static constexpr bool is_cfire_map = true;
    using key_type = K;
    using mapped_type = V;
    using underlying_t = std::conditional_t<
        std::is_same_v<K, std::string>,
        std::unordered_map<std::string, V, StringHash, std::equal_to<>>,
        std::unordered_map<K, V, detail::KeyHash<K>>>;

    Map() = default;

    template <typename KeyArg>
    auto operator[](KeyArg&& k) -> V& {
        if constexpr (std::is_same_v<K, std::string> && std::is_convertible_v<KeyArg, std::string_view>) {
            std::string_view sv(k);
            if (auto it = map_.find(sv); it != map_.end()) {
                return it->second;
            }
            return map_.emplace(std::string(sv), V{}).first->second;
        } else {
            return map_[std::forward<KeyArg>(k)];
        }
    }

    template <typename KeyArg>
    [[nodiscard]] auto find_ptr(const KeyArg& k) const -> const V* {
        if constexpr (std::is_same_v<K, std::string> && std::is_convertible_v<KeyArg, std::string_view>) {
            std::string_view sv(k);
            if (auto it = map_.find(sv); it != map_.end()) {
                return &it->second;
            }
        } else {
            if (auto it = map_.find(k); it != map_.end()) {
                return &it->second;
            }
        }
        return nullptr;
    }

    template <typename KeyArg>
    auto operator[](const KeyArg& k) const -> const V& {
        if (const V* p = find_ptr(k)) return *p;
        cfire::panic("map key not found");
    }

    template <typename KeyArg>
    [[nodiscard]] auto contains(const KeyArg& k) const -> bool {
        return map_.find(k) != map_.end();
    }

    template <typename KeyArg>
    [[nodiscard]] auto get(const KeyArg& k) const -> std::optional<V> {
        if (auto it = map_.find(k); it != map_.end()) {
            return it->second;
        }
        return std::nullopt;
    }

    template <typename KeyArg>
    auto erase(const KeyArg& k) -> std::size_t {
        if constexpr (std::is_same_v<K, std::string> && std::is_convertible_v<KeyArg, std::string_view>) {
            std::string_view sv(k);
            if (auto it = map_.find(sv); it != map_.end()) {
                map_.erase(it);
                return 1;
            }
            return 0;
        } else {
            return map_.erase(k);
        }
    }

    template <typename KeyArg>
    auto remove(const KeyArg& k) -> std::size_t {
        return erase(k);
    }

    [[nodiscard]] auto size() const noexcept -> std::size_t { return map_.size(); }
    [[nodiscard]] auto empty() const noexcept -> bool { return map_.empty(); }
    void clear() noexcept { map_.clear(); }
    auto begin() noexcept { return map_.begin(); }
    auto end() noexcept { return map_.end(); }
    auto begin() const noexcept { return map_.begin(); }
    auto end() const noexcept { return map_.end(); }

private:
    underlying_t map_{};
};

template <typename K, typename V>
struct MapEntry {
    K key{};
    V value{};
    friend auto operator==(const MapEntry&, const MapEntry&) -> bool = default;
    friend auto operator<=>(const MapEntry&, const MapEntry&) = default;
};

// --- Zero-Copy Slicing (`s[start..end]`) for `str`, `[]T`, `[N]T`, and `bytes` ---
// `xs[a..b]` panics on an invalid range (a > b, b > len, negative bound), exactly like
// indexing; `str` slices also panic when a bound falls inside a UTF-8 code point. The location is the
// caller's `.cf` line via #line + std::source_location.
inline void assert_true_at(bool cond, std::string_view msg, std::string_view file, int line, std::string_view expr_text);

// --- `make([]T, len[, cap])`: `len` zero-filled elements, `cap` reserved; negative sizes panic ---
template <typename T, std::integral L>
[[nodiscard]] inline auto make_slice(L len, const std::source_location& loc = std::source_location::current()) -> std::vector<T> {
    if (std::cmp_less(len, 0)) [[unlikely]] {
        assert_true_at(false, std::format("make: negative slice length {}", len), loc.file_name(), static_cast<int>(loc.line()), "negative slice length");
    }
    return std::vector<T>(static_cast<std::size_t>(len));
}
template <typename T, std::integral L, std::integral C>
[[nodiscard]] inline auto make_slice(L len, C cap, const std::source_location& loc = std::source_location::current()) -> std::vector<T> {
    if (std::cmp_less(len, 0) || std::cmp_less(cap, len)) [[unlikely]] {
        assert_true_at(false, std::format("make: invalid slice length {} / capacity {}", len, cap), loc.file_name(), static_cast<int>(loc.line()), "invalid slice capacity");
    }
    std::vector<T> v;
    v.reserve(static_cast<std::size_t>(cap));
    v.resize(static_cast<std::size_t>(len));
    return v;
}


namespace detail {
template <std::integral A, std::integral B>
inline auto checked_slice_bounds(A a, B b, std::size_t len, const std::source_location& loc) -> std::pair<std::size_t, std::size_t> {
    if (std::cmp_less(a, 0) || std::cmp_less(b, 0) || std::cmp_greater(a, b) || std::cmp_greater(b, len)) [[unlikely]] {
        assert_true_at(false, std::format("slice range {}..{} out of bounds for length {}", a, b, len),
            loc.file_name(), static_cast<int>(loc.line()), "slice range out of bounds");
    }
    return {static_cast<std::size_t>(a), static_cast<std::size_t>(b)};
}
} // namespace detail

namespace utf8 {

[[nodiscard]] inline auto nth_boundary(std::string_view s, std::int64_t cp_idx,
                                       std::string_view file, int line, bool for_slice) -> std::size_t {
    if (cp_idx < 0) [[unlikely]] {
        assert_true_at(false,
            for_slice ? std::format("negative slice bound {} out of bounds", cp_idx)
                      : std::format("negative index {} out of bounds", cp_idx),
            file, line, for_slice ? "slice range out of bounds" : "index out of bounds");
    }
    const char* p = s.data();
    const std::size_t n = s.size();
    std::size_t i = 0;
    std::int64_t rem = cp_idx;
    while (rem > 0 && i < n) {
        while (rem >= 8 && i + 8 <= n) {
            std::uint64_t w = 0;
            std::memcpy(&w, p + i, 8);
            if ((w & 0x8080808080808080ULL) != 0) break;
            rem -= 8;
            i += 8;
        }
        if (rem == 0 || i >= n) break;
        if (static_cast<unsigned char>(p[i]) < 0x80u) {
            ++i;
            --rem;
        } else {
            (void)decode_one(s, i);
            --rem;
        }
    }
    if (rem > 0) [[unlikely]] {
        const auto clen = count_chars(s);
        assert_true_at(false,
            for_slice ? std::format("slice bound {} out of bounds for length {}", cp_idx, clen)
                      : std::format("index {} out of bounds for length {}", cp_idx, clen),
            file, line, for_slice ? "slice range out of bounds" : "index out of bounds");
    }
    return i;
}

[[nodiscard]] inline auto nth_char_span(std::string_view s, std::int64_t idx,
                                        std::string_view file, int line) -> std::pair<std::size_t, std::size_t> {
    const std::size_t start = nth_boundary(s, idx, file, line, false);
    if (start >= s.size()) [[unlikely]] {
        const auto clen = count_chars(s);
        assert_true_at(false, std::format("index {} out of bounds for length {}", idx, clen),
            file, line, "index out of bounds");
    }
    std::size_t end = start;
    (void)decode_one(s, end);
    return {start, end};
}

[[nodiscard]] inline auto char_at(std::string_view s, std::int64_t idx,
                                  std::string_view file, int line) -> Char {
    const std::size_t start = nth_boundary(s, idx, file, line, false);
    if (start >= s.size()) [[unlikely]] {
        const auto clen = count_chars(s);
        assert_true_at(false, std::format("index {} out of bounds for length {}", idx, clen),
            file, line, "index out of bounds");
    }
    std::size_t pos = start;
    return Char{decode_one(s, pos)};
}

} // namespace utf8

template <std::integral A, std::integral B>
[[nodiscard]] inline auto slice(std::string_view sv CFIRE_LIFETIMEBOUND, A start, B end,
                                std::source_location loc = std::source_location::current()) -> str_ref {
    if (std::cmp_less(start, 0) || std::cmp_less(end, 0) || std::cmp_greater(start, end)) [[unlikely]] {
        assert_true_at(false, std::format("slice range {}..{} out of bounds", start, end),
            loc.file_name(), static_cast<int>(loc.line()), "slice range out of bounds");
    }
    const auto s_cp = static_cast<std::int64_t>(start);
    const auto e_cp = static_cast<std::int64_t>(end);
    if (utf8::is_ascii(sv)) {
        const auto u_s = static_cast<std::size_t>(s_cp);
        const auto u_e = static_cast<std::size_t>(e_cp);
        if (u_e > sv.size()) [[unlikely]] {
            assert_true_at(false, std::format("slice range {}..{} out of bounds for length {}", s_cp, e_cp, sv.size()),
                loc.file_name(), static_cast<int>(loc.line()), "slice range out of bounds");
        }
        return sv.substr(u_s, u_e - u_s);
    }
    const std::size_t s_off = utf8::nth_boundary(sv, s_cp, loc.file_name(), static_cast<int>(loc.line()), true);
    const std::size_t e_rel = utf8::nth_boundary(sv.substr(s_off), e_cp - s_cp, loc.file_name(), static_cast<int>(loc.line()), true);
    return sv.substr(s_off, e_rel);
}

template <std::integral A>
[[nodiscard]] inline auto slice_from(std::string_view sv CFIRE_LIFETIMEBOUND, A start,
                                     std::source_location loc = std::source_location::current()) -> str_ref {
    if (std::cmp_less(start, 0)) [[unlikely]] {
        assert_true_at(false, std::format("negative slice bound {} out of bounds", start),
            loc.file_name(), static_cast<int>(loc.line()), "slice range out of bounds");
    }
    const auto s_cp = static_cast<std::int64_t>(start);
    const std::size_t s_off = utf8::nth_boundary(sv, s_cp, loc.file_name(), static_cast<int>(loc.line()), true);
    return sv.substr(s_off);
}

template <typename T, std::integral A, std::integral B>
[[nodiscard]] inline auto slice(const std::vector<T>& vec CFIRE_LIFETIMEBOUND, A start, B end,
                                std::source_location loc = std::source_location::current()) -> slice_ref<T> {
    auto [s, e] = detail::checked_slice_bounds(start, end, vec.size(), loc);
    return slice_ref<T>(std::span<const T>(vec.data() + s, e - s));
}

template <typename T, std::integral A>
[[nodiscard]] inline auto slice_from(const std::vector<T>& vec CFIRE_LIFETIMEBOUND, A start,
                                     std::source_location loc = std::source_location::current()) -> slice_ref<T> {
    auto [s, e] = detail::checked_slice_bounds(start, vec.size(), vec.size(), loc);
    return slice_ref<T>(std::span<const T>(vec.data() + s, e - s));
}

template <typename T, std::integral A, std::integral B>
[[nodiscard]] inline auto slice(std::span<const T> sp CFIRE_LIFETIMEBOUND, A start, B end,
                                std::source_location loc = std::source_location::current()) -> slice_ref<T> {
    auto [s, e] = detail::checked_slice_bounds(start, end, sp.size(), loc);
    return slice_ref<T>(sp.subspan(s, e - s));
}

template <typename T, std::integral A>
[[nodiscard]] inline auto slice_from(std::span<const T> sp CFIRE_LIFETIMEBOUND, A start,
                                     std::source_location loc = std::source_location::current()) -> slice_ref<T> {
    auto [s, e] = detail::checked_slice_bounds(start, sp.size(), sp.size(), loc);
    return slice_ref<T>(sp.subspan(s, e - s));
}

template <typename T, std::size_t N, std::integral A, std::integral B>
[[nodiscard]] inline auto slice(const std::array<T, N>& arr CFIRE_LIFETIMEBOUND, A start, B end,
                                std::source_location loc = std::source_location::current()) -> slice_ref<T> {
    auto [s, e] = detail::checked_slice_bounds(start, end, N, loc);
    return slice_ref<T>(std::span<const T>(arr.data() + s, e - s));
}

template <typename T, std::size_t N, std::integral A>
[[nodiscard]] inline auto slice_from(const std::array<T, N>& arr CFIRE_LIFETIMEBOUND, A start,
                                     std::source_location loc = std::source_location::current()) -> slice_ref<T> {
    auto [s, e] = detail::checked_slice_bounds(start, N, N, loc);
    return slice_ref<T>(std::span<const T>(arr.data() + s, e - s));
}

// --- Smart Pointer Factories (`make(own[T], ...)` & `make(shared[T], ...)`) ---
template <typename T, typename... Args>
[[nodiscard]] inline auto make_own(Args&&... args) -> std::unique_ptr<T> {
    return std::make_unique<T>(std::forward<Args>(args)...);
}

template <typename T, typename... Args>
[[nodiscard]] inline auto make_shared_ptr(Args&&... args) -> std::shared_ptr<T> {
    return std::make_shared<T>(std::forward<Args>(args)...);
}

namespace detail {

[[nodiscard]] inline auto current_rss_bytes() noexcept -> std::uint64_t {
#if defined(__APPLE__) && !CFIRE_TARGET_IOS
    struct rusage_info_v2 ri{};
    if (::proc_pid_rusage(::getpid(), RUSAGE_INFO_V2, reinterpret_cast<rusage_info_t*>(&ri)) == 0) {
        return ri.ri_phys_footprint > 0 ? ri.ri_phys_footprint : ri.ri_resident_size;
    }
    return 0;
#elif defined(__linux__)
    FILE* f = std::fopen("/proc/self/statm", "r");
    if (!f) return 0;
    unsigned long size_pages = 0;
    unsigned long rss_pages = 0;
    int scanned = std::fscanf(f, "%lu %lu", &size_pages, &rss_pages);
    std::fclose(f);
    if (scanned == 2) {
        long ps = ::sysconf(_SC_PAGESIZE);
        if (ps > 0) return static_cast<std::uint64_t>(rss_pages) * static_cast<std::uint64_t>(ps);
    }
    return 0;
#elif defined(_WIN32)
    PROCESS_MEMORY_COUNTERS pmc{};
    pmc.cb = sizeof(pmc);
    if (::K32GetProcessMemoryInfo(::GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return static_cast<std::uint64_t>(pmc.WorkingSetSize);
    }
    return 0;
#else
    return 0;
#endif
}

inline void write_fd_raw(int fd, const char* s, std::size_t n) noexcept {
    if (!s || n == 0) return;
#if defined(_WIN32)
    (void)::_write(fd, s, static_cast<unsigned>(n));
#else
    (void)!::write(fd, s, n);
#endif
}

inline void write_stderr_raw(const char* s, std::size_t n) noexcept { write_fd_raw(2, s, n); }
inline void write_stderr_cstr(const char* s) noexcept {
    if (s) write_stderr_raw(s, std::strlen(s));
}

inline char g_active_test_name[192]{};
inline std::size_t g_active_test_name_len = 0;
inline std::atomic<bool> g_supervised_meta_handed_off{false};
inline std::atomic<bool> g_watchdog_trace_done{false};
inline std::atomic<int> g_watchdog_bt_fd{2};
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
inline pthread_t g_main_thread_id{};
inline std::atomic<bool> g_has_main_thread_id{false};
#endif

inline void set_active_test_name(std::string_view name) noexcept {
    if (name.empty()) {
        g_active_test_name_len = 0;
        g_active_test_name[0] = '\0';
        return;
    }
    std::size_t n = std::min(name.size(), sizeof(g_active_test_name) - 1);
    std::memcpy(g_active_test_name, name.data(), n);
    g_active_test_name[n] = '\0';
    g_active_test_name_len = n;
}

[[nodiscard]] inline auto fmt_hex_u64(char* buf, std::size_t cap, std::uintptr_t val) noexcept -> std::size_t {
    static constexpr char kHex[] = "0123456789abcdef";
    if (cap < 4) return 0;
    buf[0] = '0';
    buf[1] = 'x';
    if (val == 0) {
        buf[2] = '0';
        buf[3] = '\0';
        return 3;
    }
    char tmp[20]{};
    int len = 0;
    while (val > 0 && len < 16) {
        tmp[len++] = kHex[val & 0xFU];
        val >>= 4;
    }
    std::size_t pos = 2;
    for (int i = len - 1; i >= 0 && pos + 1 < cap; --i) {
        buf[pos++] = tmp[i];
    }
    buf[pos] = '\0';
    return pos;
}

[[nodiscard]] inline auto fmt_dec_u64(char* buf, std::size_t cap, std::size_t val) noexcept -> std::size_t {
    if (cap < 2) return 0;
    if (val == 0) {
        buf[0] = '0';
        buf[1] = '\0';
        return 1;
    }
    char tmp[24]{};
    int len = 0;
    while (val > 0 && len < 22) {
        tmp[len++] = static_cast<char>('0' + (val % 10));
        val /= 10;
    }
    std::size_t pos = 0;
    for (int i = len - 1; i >= 0 && pos + 1 < cap; --i) {
        buf[pos++] = tmp[i];
    }
    buf[pos] = '\0';
    return pos;
}

[[nodiscard]] inline auto executable_load_base(std::uintptr_t* out_pe_image_base = nullptr) noexcept -> std::uintptr_t {
    if (out_pe_image_base) *out_pe_image_base = 0;
#if defined(_WIN32)
    HMODULE hmod = ::GetModuleHandleA(nullptr);
    if (out_pe_image_base && hmod) {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(hmod);
        if (dos->e_magic == IMAGE_DOS_SIGNATURE) {
            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(
                reinterpret_cast<const char*>(hmod) + dos->e_lfanew);
            if (nt->Signature == IMAGE_NT_SIGNATURE) {
                *out_pe_image_base = static_cast<std::uintptr_t>(nt->OptionalHeader.ImageBase);
            }
        }
    }
    return reinterpret_cast<std::uintptr_t>(hmod);
#elif defined(__APPLE__) && !CFIRE_TARGET_IOS && defined(CFIRE_PRELUDE_HAS_DLADDR)
    Dl_info info{};
    if (::dladdr(reinterpret_cast<const void*>(&executable_load_base), &info) && info.dli_fbase) {
        return reinterpret_cast<std::uintptr_t>(info.dli_fbase);
    }
    return 0;
#elif defined(CFIRE_PRELUDE_HAS_LINK_H)
    struct BaseFind {
        std::uintptr_t addr = 0;
        bool done = false;
    } bf;
    ::dl_iterate_phdr([](struct dl_phdr_info* info, size_t, void* data) -> int {
        auto* r = static_cast<BaseFind*>(data);
        if (!r->done && (!info->dlpi_name || !info->dlpi_name[0])) {
            r->addr = static_cast<std::uintptr_t>(info->dlpi_addr);
            r->done = true;
            return 1;
        }
        return 0;
    }, &bf);
    return bf.addr;
#else
    return 0;
#endif
}

struct CapturedBtFrame {
    void* pc = nullptr;
    char name[192]{};
    bool is_internal = false;
    bool in_main_exe = false;
};

#if defined(_WIN32)
struct Win32DbgHelpApi {
    using SymInitFn = BOOL(__stdcall*)(HANDLE, PCSTR, BOOL);
    using SymFromAddrFn = BOOL(__stdcall*)(HANDLE, DWORD64, PDWORD64, void*);
    using StackWalk64Fn = BOOL(__stdcall*)(DWORD, HANDLE, HANDLE, void*, void*, void*, void*, void*, void*);
    SymInitFn sym_init = nullptr;
    SymFromAddrFn sym_from_addr = nullptr;
    StackWalk64Fn stack_walk = nullptr;
    void* sym_fn_table_access = nullptr;
    void* sym_get_mod_base = nullptr;
    bool ready = false;
};

[[nodiscard]] inline auto get_win32_dbghelp() noexcept -> Win32DbgHelpApi& {
    static Win32DbgHelpApi api{};
    static std::atomic<int> state{0}; // 0=uninit, 1=initing, 2=done
    if (state.load(std::memory_order_acquire) == 2) return api;
    int expected = 0;
    if (!state.compare_exchange_strong(expected, 1, std::memory_order_acq_rel)) {
        return api;
    }
    if (HMODULE mod = ::LoadLibraryA("dbghelp.dll")) {
        api.sym_init = reinterpret_cast<Win32DbgHelpApi::SymInitFn>(
            reinterpret_cast<void*>(::GetProcAddress(mod, "SymInitialize")));
        api.sym_from_addr = reinterpret_cast<Win32DbgHelpApi::SymFromAddrFn>(
            reinterpret_cast<void*>(::GetProcAddress(mod, "SymFromAddr")));
        api.stack_walk = reinterpret_cast<Win32DbgHelpApi::StackWalk64Fn>(
            reinterpret_cast<void*>(::GetProcAddress(mod, "StackWalk64")));
        api.sym_fn_table_access = reinterpret_cast<void*>(::GetProcAddress(mod, "SymFunctionTableAccess64"));
        api.sym_get_mod_base = reinterpret_cast<void*>(::GetProcAddress(mod, "SymGetModuleBase64"));
        if (api.sym_init && api.sym_from_addr) {
            api.sym_init(::GetCurrentProcess(), nullptr, TRUE);
            api.ready = true;
        }
    }
    state.store(2, std::memory_order_release);
    return api;
}

inline auto capture_win32_frames_dbghelp(void* ep_ptr, void** out_frames, int max_frames) noexcept -> int {
#if defined(CFIRE_PRELUDE_HAS_DBGHELP_H)
    if (!ep_ptr || !out_frames || max_frames <= 0) return 0;
    auto& api = get_win32_dbghelp();
    if (!api.stack_walk || !api.sym_fn_table_access || !api.sym_get_mod_base) return 0;
    auto* ep = static_cast<EXCEPTION_POINTERS*>(ep_ptr);
    if (!ep || !ep->ContextRecord) return 0;

    CONTEXT ctx = *ep->ContextRecord;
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
    return 0;
#endif
    sf.AddrPC.Mode = AddrModeFlat;
    sf.AddrFrame.Mode = AddrModeFlat;
    sf.AddrStack.Mode = AddrModeFlat;
    int count = 0;
    HANDLE hProc = ::GetCurrentProcess();
    HANDLE hThr = ::GetCurrentThread();
    while (count < max_frames) {
        if (!api.stack_walk(mach, hProc, hThr, &sf, &ctx, nullptr, api.sym_fn_table_access, api.sym_get_mod_base, nullptr)) {
            break;
        }
        if (sf.AddrPC.Offset == 0) break;
        out_frames[count++] = reinterpret_cast<void*>(static_cast<std::uintptr_t>(sf.AddrPC.Offset));
    }
    return count;
#else
    (void)ep_ptr; (void)out_frames; (void)max_frames;
    return 0;
#endif
}
#endif

#if defined(_WIN32)
// Lock-free, loader-free unwind from an exception CONTEXT using RtlLookupFunctionEntry + RtlVirtualUnwind.
// Safe inside EXCEPTION_STACK_OVERFLOW (never calls LoadLibraryA or allocates large stack frames).
inline auto capture_win32_frames_fast_unwind(
    void* ep_ptr, void** out_frames, int max_frames
) noexcept -> int {
    if (!ep_ptr || !out_frames || max_frames <= 0) return 0;
    auto* ep = static_cast<EXCEPTION_POINTERS*>(ep_ptr);
    if (!ep->ContextRecord) return 0;

    static CONTEXT s_unwind_ctx{};
    s_unwind_ctx = *ep->ContextRecord;

    int count = 0;
#if defined(_M_AMD64) || defined(__x86_64__)
    while (count < max_frames) {
        DWORD64 pc = s_unwind_ctx.Rip;
        if (pc == 0) break;
        out_frames[count++] = reinterpret_cast<void*>(static_cast<uintptr_t>(pc));

        DWORD64 image_base = 0;
        PRUNTIME_FUNCTION fn = ::RtlLookupFunctionEntry(pc, &image_base, nullptr);
        if (fn != nullptr) {
            const DWORD64 prev_rsp = s_unwind_ctx.Rsp;
            PVOID handler_data = nullptr;
            DWORD64 establisher_frame = 0;
            ::RtlVirtualUnwind(
                UNW_FLAG_NHANDLER, image_base, pc, fn,
                &s_unwind_ctx, &handler_data, &establisher_frame, nullptr);
            if (s_unwind_ctx.Rip == pc && s_unwind_ctx.Rsp <= prev_rsp) break;
        } else if (count <= 2 && s_unwind_ctx.Rsp != 0) {
            // Leaf / asm prolog helpers (e.g. MinGW ___chkstk_ms) lack .pdata unwind entries
            // and push registers before probing the guard page; scan bounded committed stack
            // slots for the first return address belonging to a registered function.
            MEMORY_BASIC_INFORMATION mbi{};
            std::uintptr_t sp = static_cast<std::uintptr_t>(s_unwind_ctx.Rsp);
            bool found = false;
            if (::VirtualQuery(reinterpret_cast<LPCVOID>(sp), &mbi, sizeof(mbi)) == sizeof(mbi) &&
                mbi.State == MEM_COMMIT && !(mbi.Protect & PAGE_GUARD) &&
                (mbi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_READONLY |
                                PAGE_EXECUTE_READ | PAGE_WRITECOPY | PAGE_EXECUTE_WRITECOPY))) {
                std::uintptr_t region_end =
                    reinterpret_cast<std::uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
                for (int slot_idx = 0; slot_idx < 16 && (sp + 8) <= region_end; ++slot_idx, sp += 8) {
                    DWORD64 cand = *reinterpret_cast<const DWORD64*>(sp);
                    if (cand < 0x10000ULL) continue;
                    DWORD64 cand_base = 0;
                    if (::RtlLookupFunctionEntry(cand, &cand_base, nullptr) != nullptr) {
                        s_unwind_ctx.Rip = cand;
                        s_unwind_ctx.Rsp = static_cast<DWORD64>(sp + 8);
                        found = true;
                        break;
                    }
                }
            }
            if (!found) break;
        } else {
            break;
        }
    }
#elif defined(_M_ARM64) || defined(__aarch64__)
    while (count < max_frames) {
        DWORD64 pc = s_unwind_ctx.Pc;
        if (pc == 0) break;
        out_frames[count++] = reinterpret_cast<void*>(static_cast<uintptr_t>(pc));

        DWORD64 image_base = 0;
        PRUNTIME_FUNCTION fn = ::RtlLookupFunctionEntry(pc, &image_base, nullptr);
        if (fn != nullptr) {
            const DWORD64 prev_sp = s_unwind_ctx.Sp;
            PVOID handler_data = nullptr;
            DWORD64 establisher_frame = 0;
            ::RtlVirtualUnwind(
                UNW_FLAG_NHANDLER, image_base, pc, fn,
                &s_unwind_ctx, &handler_data, &establisher_frame, nullptr);
            if (s_unwind_ctx.Pc == pc && s_unwind_ctx.Sp <= prev_sp) break;
        } else if (count == 1 && s_unwind_ctx.Lr != 0) {
            s_unwind_ctx.Pc = s_unwind_ctx.Lr;
            s_unwind_ctx.Lr = 0;
        } else {
            break;
        }
    }
#endif
    return count;
}
#endif

[[nodiscard]] inline auto detect_repeating_frame_and_dump_bt(
    int fd,
    bool check_stack_overflow = true,
    bool is_test_crash = false,
    void* win_ep = nullptr
) noexcept -> bool {
    g_supervised_meta_handed_off.store(false, std::memory_order_release);

    static std::atomic<bool> s_in_bt{false};
    if (s_in_bt.exchange(true, std::memory_order_acq_rel)) return false;

    void* raw_pcs[64] = {nullptr};
    int raw_n = 0;
#if defined(_WIN32)
    if (win_ep) {
        // Walk ep->ContextRecord directly so EXCEPTION_STACK_OVERFLOW and SEH faults capture user frames.
        raw_n = capture_win32_frames_fast_unwind(win_ep, raw_pcs, 64);
        // Never invoke dbghelp/LoadLibraryA inside EXCEPTION_STACK_OVERFLOW: NT loader exceeds 32KB emergency stack.
        if (raw_n <= 0 && !check_stack_overflow) {
            raw_n = capture_win32_frames_dbghelp(win_ep, raw_pcs, 64);
        }
    }
    if (raw_n <= 0) {
        raw_n = static_cast<int>(::RtlCaptureStackBackTrace(0, 64, raw_pcs, nullptr));
    }
#elif defined(CFIRE_PRELUDE_HAS_BACKTRACE)
    (void)win_ep;
    raw_n = ::backtrace(raw_pcs, 64);
#else
    (void)fd;
    (void)check_stack_overflow;
    (void)is_test_crash;
    (void)win_ep;
    s_in_bt.store(false, std::memory_order_release);
    return false;
#endif

    if (raw_n <= 0) {
        s_in_bt.store(false, std::memory_order_release);
        return false;
    }

    std::uintptr_t pe_image_base = 0;
    const std::uintptr_t load_base = executable_load_base(&pe_image_base);
#if defined(CFIRE_PRELUDE_HAS_DLADDR)
    Dl_info self_dl{};
    const void* main_exe_fbase = nullptr;
    if (::dladdr(reinterpret_cast<const void*>(&executable_load_base), &self_dl)) {
        main_exe_fbase = self_dl.dli_fbase;
    }
#elif defined(_WIN32)
    HMODULE main_hmod = ::GetModuleHandleA(nullptr);
    std::uintptr_t main_start = reinterpret_cast<std::uintptr_t>(main_hmod);
    std::uintptr_t main_end = 0;
    if (main_hmod) {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(main_hmod);
        if (dos->e_magic == IMAGE_DOS_SIGNATURE) {
            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(
                reinterpret_cast<const char*>(main_hmod) + dos->e_lfanew);
            if (nt->Signature == IMAGE_NT_SIGNATURE) {
                main_end = main_start + static_cast<std::uintptr_t>(nt->OptionalHeader.SizeOfImage);
            }
        }
    }
    static const Win32DbgHelpApi kEmptyDbg{};
    const Win32DbgHelpApi& dbg_api = check_stack_overflow ? kEmptyDbg : get_win32_dbghelp();
#endif

    std::string_view active_test_sv(g_active_test_name, g_active_test_name_len);
    static CapturedBtFrame frames[64]{};
    const int n = std::min(raw_n, 64);
    for (int i = 0; i < n; ++i) {
        frames[i].pc = raw_pcs[i];
        frames[i].name[0] = '\0';
        frames[i].is_internal = false;
        frames[i].in_main_exe = false;
        const char* raw_sym = nullptr;
        bool in_main = false;
#if defined(CFIRE_PRELUDE_HAS_DLADDR)
        Dl_info info{};
        if (raw_pcs[i] && ::dladdr(raw_pcs[i], &info)) {
            raw_sym = info.dli_sname;
            if (main_exe_fbase && info.dli_fbase == main_exe_fbase) {
                in_main = true;
            }
        }
#elif defined(_WIN32)
        if (raw_pcs[i]) {
            const auto pc_val = reinterpret_cast<std::uintptr_t>(raw_pcs[i]);
            if (main_start != 0 && main_end > main_start) {
                in_main = (pc_val >= main_start && pc_val < main_end);
            } else {
                HMODULE frm_mod = nullptr;
                if (::GetModuleHandleExA(
                        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                        reinterpret_cast<LPCSTR>(raw_pcs[i]), &frm_mod)) {
                    in_main = (frm_mod == main_hmod);
                }
            }
            if (!check_stack_overflow && dbg_api.ready) {
#if defined(CFIRE_PRELUDE_HAS_DBGHELP_H)
                alignas(8) char sym_storage[sizeof(SYMBOL_INFO) + 256]{};
                auto* sym = reinterpret_cast<SYMBOL_INFO*>(sym_storage);
                sym->SizeOfStruct = sizeof(SYMBOL_INFO);
                sym->MaxNameLen = 255;
                DWORD64 disp = 0;
                if (dbg_api.sym_from_addr(::GetCurrentProcess(),
                        reinterpret_cast<DWORD64>(raw_pcs[i]), &disp, sym)) {
                    sym->Name[255] = '\0';
                    static thread_local char s_win_sym_copy[256];
                    std::size_t cp_len = std::min<std::size_t>(std::strlen(sym->Name), sizeof(s_win_sym_copy) - 1);
                    std::memcpy(s_win_sym_copy, sym->Name, cp_len);
                    s_win_sym_copy[cp_len] = '\0';
                    raw_sym = s_win_sym_copy;
                }
#endif
            }
        }
#endif
        frames[i].in_main_exe = in_main;
        if (raw_sym && *raw_sym) {
            (void)demangle::demangle_cfire_symbol(raw_sym, frames[i].name, sizeof(frames[i].name), active_test_sv);
        } else {
            (void)fmt_hex_u64(frames[i].name, sizeof(frames[i].name), reinterpret_cast<std::uintptr_t>(raw_pcs[i]));
        }
        frames[i].is_internal = demangle::is_internal_bt_frame(frames[i].name);
    }

    // Repeating-frame detection (prefer user non-internal frames)
    int repeat_count = 0;
    int repeat_idx = -1;
    if (check_stack_overflow) {
        for (int i = 0; i < n; ++i) {
            if (!frames[i].pc) continue;
            int cnt = 0;
            for (int j = 0; j < n; ++j) {
                if (frames[j].pc == frames[i].pc) ++cnt;
            }
            if (cnt > repeat_count || (cnt == repeat_count && repeat_idx >= 0 && frames[repeat_idx].is_internal && !frames[i].is_internal)) {
                repeat_count = cnt;
                repeat_idx = i;
            }
        }
    }
    const bool stack_overflow_likely = check_stack_overflow && (repeat_count >= 6);
    if (stack_overflow_likely && repeat_idx >= 0) {
        static constexpr char hdr[] = "fatal: stack overflow (likely infinite recursion";
        write_fd_raw(fd, hdr, sizeof(hdr) - 1);
        std::size_t nlen = std::strlen(frames[repeat_idx].name);
        if (nlen > 0 && frames[repeat_idx].name[0] != '0') {
            static constexpr char in_s[] = " in '";
            write_fd_raw(fd, in_s, sizeof(in_s) - 1);
            write_fd_raw(fd, frames[repeat_idx].name, nlen);
            static constexpr char close_s[] = "')\n";
            write_fd_raw(fd, close_s, sizeof(close_s) - 1);
        } else {
            static constexpr char end_s[] = ")\n";
            write_fd_raw(fd, end_s, sizeof(end_s) - 1);
        }
    }

    // Supervised meta-file handoff (allows cfire supervisor to resolve DWARF .cf file:line)
#if defined(_WIN32)
    static char s_meta_path[512]{};
    static char s_sup_val[16]{};
    DWORD mp_len = ::GetEnvironmentVariableA("CFIRE_BT_META_FILE", s_meta_path, sizeof(s_meta_path));
    const char* meta_path = (mp_len > 0 && mp_len < sizeof(s_meta_path)) ? s_meta_path : nullptr;
    DWORD sp_len = ::GetEnvironmentVariableA("CFIRE_SUPERVISED", s_sup_val, sizeof(s_sup_val));
    const char* supervised_env = (sp_len > 0 && sp_len < sizeof(s_sup_val)) ? s_sup_val : nullptr;
#else
    const char* meta_path = std::getenv("CFIRE_BT_META_FILE");
    const char* supervised_env = std::getenv("CFIRE_SUPERVISED");
#endif
    if (meta_path && *meta_path) {
        static char line_buf[256]{};
        auto emit_meta_body = [&](auto&& write_raw) {
            auto write_kv = [&](const char* k, const char* v, std::size_t vlen) {
                write_raw(k, std::strlen(k));
                write_raw(v, vlen);
                write_raw("\n", 1);
            };
            std::size_t hlen = fmt_hex_u64(line_buf, sizeof(line_buf), load_base);
            write_kv("base=", line_buf, hlen);
            hlen = fmt_hex_u64(line_buf, sizeof(line_buf), pe_image_base);
            write_kv("image_base=", line_buf, hlen);
            write_kv("test_crashed=", is_test_crash ? "1" : "0", 1);
            if (g_active_test_name_len > 0) {
                write_kv("active_test=", g_active_test_name, g_active_test_name_len);
            }
            for (int i = 0; i < n; ++i) {
                write_raw("frame=", 6);
                std::size_t flen = fmt_hex_u64(line_buf, sizeof(line_buf), reinterpret_cast<std::uintptr_t>(frames[i].pc));
                write_raw(line_buf, flen);
                write_raw(frames[i].in_main_exe ? " 1 " : " 0 ", 3);
                write_raw(frames[i].name, std::strlen(frames[i].name));
                write_raw("\n", 1);
            }
        };
        bool meta_written = false;
#if defined(_WIN32)
        HANDLE mh = ::CreateFileA(
            meta_path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (mh != INVALID_HANDLE_VALUE) {
            emit_meta_body([&](const char* p, std::size_t len) {
                if (!p || len == 0) return;
                DWORD written = 0;
                (void)::WriteFile(mh, p, static_cast<DWORD>(len), &written, nullptr);
            });
            ::CloseHandle(mh);
            meta_written = true;
        }
#else
        int mfd = ::open(meta_path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (mfd >= 0) {
            emit_meta_body([&](const char* p, std::size_t len) {
                write_fd_raw(mfd, p, len);
            });
            ::close(mfd);
            meta_written = true;
        }
#endif
        if (meta_written && supervised_env && supervised_env[0] == '1' && supervised_env[1] == '\0') {
            g_supervised_meta_handed_off.store(true, std::memory_order_release);
            s_in_bt.store(false, std::memory_order_release);
            return stack_overflow_likely;
        }
    }

    // Standalone / fallback: print cleaned, collapsed backtrace directly to fd.
    static constexpr char bt_hdr[] = "backtrace:\n";
    write_fd_raw(fd, bt_hdr, sizeof(bt_hdr) - 1);

    int kept[64];
    int kept_n = 0;
    for (int i = 0; i < n; ++i) {
        if (!frames[i].is_internal) kept[kept_n++] = i;
    }
    if (kept_n == 0) {
        for (int i = 0; i < n && kept_n < 20; ++i) kept[kept_n++] = i;
    }

    int display_idx = 0;
    int k = 0;
    while (k < kept_n && display_idx < 24) {
        const int idx = kept[k];
        // Check consecutive identical frame name
        int rep = 1;
        while (k + rep < kept_n && std::strcmp(frames[kept[k + rep]].name, frames[idx].name) == 0) {
            ++rep;
        }
        if (rep > 1) {
            char ln[320];
            std::size_t pos = 0;
            ln[pos++] = ' '; ln[pos++] = ' '; ln[pos++] = '#';
            pos += fmt_dec_u64(ln + pos, sizeof(ln) - pos, static_cast<std::size_t>(display_idx++));
            ln[pos++] = ' '; ln[pos++] = ' ';
            std::size_t sn = std::min(std::strlen(frames[idx].name), std::size_t{160});
            std::memcpy(ln + pos, frames[idx].name, sn);
            pos += sn;
            if (frames[idx].in_main_exe && load_base > 0 && reinterpret_cast<std::uintptr_t>(frames[idx].pc) >= load_base) {
                static constexpr char off_p[] = " [+";
                std::memcpy(ln + pos, off_p, sizeof(off_p) - 1);
                pos += sizeof(off_p) - 1;
                pos += fmt_hex_u64(ln + pos, sizeof(ln) - pos,
                    reinterpret_cast<std::uintptr_t>(frames[idx].pc) - load_base);
                ln[pos++] = ']';
            }
            static constexpr char rep_p[] = "  (repeated ";
            std::memcpy(ln + pos, rep_p, sizeof(rep_p) - 1);
            pos += sizeof(rep_p) - 1;
            pos += fmt_dec_u64(ln + pos, sizeof(ln) - pos, static_cast<std::size_t>(rep));
            static constexpr char rep_s[] = "x)\n";
            std::memcpy(ln + pos, rep_s, sizeof(rep_s) - 1);
            pos += sizeof(rep_s) - 1;
            write_fd_raw(fd, ln, pos);
            k += rep;
            continue;
        }

        // Check 2-frame mutual cycle (A, B, A, B, ...)
        if (k + 3 < kept_n &&
            std::strcmp(frames[kept[k]].name, frames[kept[k + 2]].name) == 0 &&
            std::strcmp(frames[kept[k + 1]].name, frames[kept[k + 3]].name) == 0 &&
            std::strcmp(frames[kept[k]].name, frames[kept[k + 1]].name) != 0) {
            int cyc = 2;
            while (k + cyc * 2 + 1 < kept_n &&
                   std::strcmp(frames[kept[k]].name, frames[kept[k + cyc * 2]].name) == 0 &&
                   std::strcmp(frames[kept[k + 1]].name, frames[kept[k + cyc * 2 + 1]].name) == 0) {
                ++cyc;
            }
            for (int c = 0; c < 2; ++c) {
                const int fi = kept[k + c];
                char ln[320];
                std::size_t pos = 0;
                ln[pos++] = ' '; ln[pos++] = ' '; ln[pos++] = '#';
                pos += fmt_dec_u64(ln + pos, sizeof(ln) - pos, static_cast<std::size_t>(display_idx++));
                ln[pos++] = ' '; ln[pos++] = ' ';
                std::size_t sn = std::min(std::strlen(frames[fi].name), std::size_t{160});
                std::memcpy(ln + pos, frames[fi].name, sn);
                pos += sn;
                if (frames[fi].in_main_exe && load_base > 0 && reinterpret_cast<std::uintptr_t>(frames[fi].pc) >= load_base) {
                    static constexpr char off_p[] = " [+";
                    std::memcpy(ln + pos, off_p, sizeof(off_p) - 1);
                    pos += sizeof(off_p) - 1;
                    pos += fmt_hex_u64(ln + pos, sizeof(ln) - pos,
                        reinterpret_cast<std::uintptr_t>(frames[fi].pc) - load_base);
                    ln[pos++] = ']';
                }
                if (c == 1) {
                    static constexpr char cyc_p[] = "  (cycle repeated ";
                    std::memcpy(ln + pos, cyc_p, sizeof(cyc_p) - 1);
                    pos += sizeof(cyc_p) - 1;
                    pos += fmt_dec_u64(ln + pos, sizeof(ln) - pos, static_cast<std::size_t>(cyc));
                    static constexpr char cyc_s[] = "x)";
                    std::memcpy(ln + pos, cyc_s, sizeof(cyc_s) - 1);
                    pos += sizeof(cyc_s) - 1;
                }
                ln[pos++] = '\n';
                write_fd_raw(fd, ln, pos);
            }
            k += cyc * 2;
            continue;
        }

        char ln[320];
        std::size_t pos = 0;
        ln[pos++] = ' '; ln[pos++] = ' '; ln[pos++] = '#';
        pos += fmt_dec_u64(ln + pos, sizeof(ln) - pos, static_cast<std::size_t>(display_idx++));
        ln[pos++] = ' '; ln[pos++] = ' ';
        std::size_t sn = std::min(std::strlen(frames[idx].name), std::size_t{180});
        std::memcpy(ln + pos, frames[idx].name, sn);
        pos += sn;
        if (frames[idx].in_main_exe && load_base > 0 && reinterpret_cast<std::uintptr_t>(frames[idx].pc) >= load_base) {
            static constexpr char off_p[] = " [+";
            std::memcpy(ln + pos, off_p, sizeof(off_p) - 1);
            pos += sizeof(off_p) - 1;
            pos += fmt_hex_u64(ln + pos, sizeof(ln) - pos,
                reinterpret_cast<std::uintptr_t>(frames[idx].pc) - load_base);
            ln[pos++] = ']';
        }
        ln[pos++] = '\n';
        write_fd_raw(fd, ln, pos);
        ++k;
    }

    s_in_bt.store(false, std::memory_order_release);
    return stack_overflow_likely;
}

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__) && !CFIRE_TARGET_IOS
inline void watchdog_usr2_signal_handler(int) noexcept {
    const int fd = g_watchdog_bt_fd.load(std::memory_order_relaxed);
    (void)detect_repeating_frame_and_dump_bt(fd, false, false, nullptr);
    g_watchdog_trace_done.store(true, std::memory_order_release);
}

inline void install_watchdog_usr2_handler(int fd) noexcept {
    g_watchdog_bt_fd.store(fd, std::memory_order_relaxed);
    g_main_thread_id = ::pthread_self();
    g_has_main_thread_id.store(true, std::memory_order_release);
    const char* sup = std::getenv("CFIRE_SUPERVISED");
    const char* to = std::getenv("CFIRE_TIMEOUT_SEC");
    const char* ml = std::getenv("CFIRE_MEM_LIMIT_MB");
    if ((sup && sup[0] == '1') || (to && *to) || (ml && *ml)) {
        struct sigaction old_sa{};
        if (::sigaction(SIGUSR2, nullptr, &old_sa) == 0 && old_sa.sa_handler == SIG_DFL) {
            struct sigaction sa{};
            sa.sa_handler = watchdog_usr2_signal_handler;
            sigemptyset(&sa.sa_mask);
            sa.sa_flags = SA_RESTART | SA_ONSTACK;
            (void)::sigaction(SIGUSR2, &sa, nullptr);
        }
    }
}
#else
inline void install_watchdog_usr2_handler(int) noexcept {}
#endif

inline void install_posix_altstack_once() noexcept {
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__) && !CFIRE_TARGET_IOS
    static std::atomic<bool> installed{false};
    if (installed.exchange(true, std::memory_order_acq_rel)) return;
    alignas(16) static char alt_buf[65536];
    stack_t ss{};
    ss.ss_sp = alt_buf;
    ss.ss_size = sizeof(alt_buf);
    ss.ss_flags = 0;
    (void)::sigaltstack(&ss, nullptr);
#elif defined(_WIN32)
    ULONG guarantee = 32768;
    (void)::SetThreadStackGuarantee(&guarantee);
#endif
}

} // namespace detail

} // namespace cfire

#include "cfire_test_runtime.hpp"

namespace cfire {

// --- a `str` element is a `byte` (`u8`), never a C++ `char` whose signedness varies by target.
// `unsigned char` may alias any object, so a `char&` is viewed in place as a `std::uint8_t&`.
namespace detail {
[[nodiscard]] inline auto as_byte_elem(char& c) noexcept -> std::uint8_t& { return reinterpret_cast<std::uint8_t&>(c); }
[[nodiscard]] inline auto as_byte_elem(const char& c) noexcept -> const std::uint8_t& {
    return reinterpret_cast<const std::uint8_t&>(c);
}
template <typename T>
[[nodiscard]] constexpr auto as_byte_elem(T&& v) noexcept -> T&& { return std::forward<T>(v); }

// Zero-alloc Unicode code-point iterator for `for ch in s`.
struct CharIterator {
    std::string_view sv;
    std::size_t pos = 0;
    Char cur{};

    constexpr CharIterator() noexcept = default;
    explicit CharIterator(std::string_view s, std::size_t p) noexcept : sv(s), pos(p) {
        advance_decode();
    }
    void advance_decode() noexcept {
        if (pos >= sv.size()) return;
        const auto b0 = static_cast<unsigned char>(sv[pos]);
        if (b0 < 0x80u) {
            cur = Char{b0};
            next_pos = pos + 1;
        } else {
            std::size_t np = pos;
            cur = Char{utf8::decode_one(sv, np)};
            next_pos = np;
        }
    }
    [[nodiscard]] constexpr auto operator==(const CharIterator& o) const noexcept -> bool { return pos == o.pos; }
    [[nodiscard]] constexpr auto operator!=(const CharIterator& o) const noexcept -> bool { return pos != o.pos; }
    auto operator++() noexcept -> CharIterator& {
        pos = next_pos;
        advance_decode();
        return *this;
    }
    [[nodiscard]] constexpr auto operator*() const noexcept -> Char { return cur; }
    std::size_t next_pos = 0;
};

struct CharRange {
    std::string_view sv;
    [[nodiscard]] auto begin() const noexcept { return CharIterator{sv, 0}; }
    [[nodiscard]] auto end() const noexcept { return CharIterator{sv, sv.size()}; }
};
struct OwnedCharRange {  // `for ch in make_text()`: temporary string lives for the loop
    std::string s;
    [[nodiscard]] auto begin() const noexcept { return CharIterator{std::string_view(s), 0}; }
    [[nodiscard]] auto end() const noexcept { return CharIterator{std::string_view(s), s.size()}; }
};
[[nodiscard]] inline auto iter_items(std::string_view sv) noexcept -> CharRange { return {sv}; }
[[nodiscard]] inline auto iter_items(const std::string& s) noexcept -> CharRange { return {std::string_view(s)}; }
[[nodiscard]] inline auto iter_items(std::string&& s) -> OwnedCharRange { return {std::move(s)}; }
// Any other range: an lvalue is iterated in place, a temporary is moved into the loop so it outlives it.
template <typename C>
    requires(!std::is_convertible_v<C, std::string_view>)
[[nodiscard]] constexpr auto iter_items(C&& c) -> std::conditional_t<std::is_lvalue_reference_v<C>, C, std::remove_cvref_t<C>> {
    return std::forward<C>(c);
}
} // namespace detail

// --- Zero-Overhead Inline Bounds-Checked Indexing (`arr[i]`, `slice[i]`, `str[i]`) (SAFE-P0-03) ---
template <typename Container>
concept CfireIndexableSeq =
    (!std::is_convertible_v<Container, std::string_view>) &&
    requires(Container& c, std::size_t i) {
        c.size();
        c.data();
        c[i];
    };

template <std::integral Idx>
[[nodiscard]] inline auto index_at(
    std::string_view sv,
    Idx idx,
    std::string_view file = "",
    int line = 0
) -> Char {
    if constexpr (std::is_signed_v<Idx>) {
        if (idx < 0) [[unlikely]] {
            assert_true_at(false, std::format("negative index {} out of bounds", idx), file, line, "index out of bounds");
        }
    }
    return utf8::char_at(sv, static_cast<std::int64_t>(idx), file, line);
}

template <std::integral Idx>
inline void str_set_at(
    std::string& s,
    Idx idx,
    Char ch,
    std::string_view file = "",
    int line = 0
) {
    if constexpr (std::is_signed_v<Idx>) {
        if (idx < 0) [[unlikely]] {
            assert_true_at(false, std::format("negative index {} out of bounds", idx), file, line, "index out of bounds");
        }
    }
    const auto [start, end] = utf8::nth_char_span(std::string_view(s), static_cast<std::int64_t>(idx), file, line);
    const std::size_t old_len = end - start;
    char buf[4];
    const std::size_t new_len = utf8::encode(ch.value, buf);
    if (old_len == new_len) {
        std::memcpy(s.data() + start, buf, new_len);
    } else {
        s.replace(start, old_len, buf, new_len);
    }
}

template <CfireIndexableSeq Container, std::integral Idx>
[[nodiscard]] inline decltype(auto) index_at(
    Container&& c,
    Idx idx,
    std::string_view file = "",
    int line = 0
) {
    if constexpr (std::is_signed_v<Idx>) {
        if (idx < 0) [[unlikely]] {
            assert_true_at(
                false,
                std::format("negative index {} out of bounds for length {}", idx, c.size()),
                file,
                line,
                "index out of bounds"
            );
        }
    }
    const auto u_idx = static_cast<std::size_t>(idx);
    if (u_idx >= c.size()) [[unlikely]] {
        assert_true_at(
            false,
            std::format("index {} out of bounds for length {}", u_idx, c.size()),
            file,
            line,
            "index out of bounds"
        );
    }
    return detail::as_byte_elem(std::forward<Container>(c)[u_idx]);
}

template <typename Container, typename Key>
    requires (!CfireIndexableSeq<Container> && !std::is_convertible_v<Container, std::string_view>)
[[nodiscard]] inline decltype(auto) index_at(
    Container&& c,
    Key&& k,
    std::string_view file = "",
    int line = 0
) {
    if constexpr (std::is_const_v<std::remove_reference_t<Container>> &&
                  requires(const Container& mc, const Key& mk) { mc.find_ptr(mk); }) {
        const auto* p = c.find_ptr(k);
        if (!p) [[unlikely]] {
            assert_true_at(false, "map key not found", file, line, "map key not found");
            std::abort();
        }
        return *p;
    } else {
        return std::forward<Container>(c)[std::forward<Key>(k)];
    }
}

template <typename MapT, typename KeyArg>
    requires requires { requires MapT::is_cfire_map; }
[[nodiscard]] inline auto map_at(
    const MapT& m,
    const KeyArg& k,
    std::string_view file = "",
    int line = 0
) -> const typename MapT::mapped_type& {
    if (const auto* p = m.find_ptr(k)) return *p;
    assert_true_at(false, "map key not found", file, line, "map key not found");
    std::abort();
}

// --- String / Path / C-String Boundary Coercions ---
// Safely converts `std::string_view` (including non-null-terminated slices `s[0..4]`)
// into a null-terminated `const char*` valid for the duration of the full C call expression.
// Buffers are wiped on destruction so transient secrets handed to C APIs do not linger.
namespace detail {
inline void secure_wipe_bytes(void* ptr, std::size_t n) noexcept {
    if (!ptr || n == 0) return;
    volatile unsigned char* vp = static_cast<volatile unsigned char*>(ptr);
    for (std::size_t i = 0; i < n; ++i) {
        vp[i] = 0;
    }
    std::atomic_signal_fence(std::memory_order_seq_cst);
}
} // namespace detail

class CStrViewHolder {
public:
    explicit CStrViewHolder(std::string_view sv) noexcept {
        if (sv.size() < small_buf_.size()) {
            std::copy_n(sv.data(), sv.size(), small_buf_.data());
            small_buf_[sv.size()] = '\0';
            ptr_ = small_buf_.data();
        } else {
            heap_str_.assign(sv);
            ptr_ = heap_str_.c_str();
        }
    }
    ~CStrViewHolder() noexcept {
        wipe();
    }
    CStrViewHolder(const CStrViewHolder& other)
        : small_buf_(other.small_buf_), heap_str_(other.heap_str_) {
        ptr_ = heap_str_.empty() ? small_buf_.data() : heap_str_.c_str();
    }
    CStrViewHolder(CStrViewHolder&& other) noexcept
        : small_buf_(other.small_buf_), heap_str_(std::move(other.heap_str_)) {
        ptr_ = heap_str_.empty() ? small_buf_.data() : heap_str_.c_str();
        other.wipe();
    }
    auto operator=(const CStrViewHolder& other) -> CStrViewHolder& {
        if (this != &other) {
            wipe();
            small_buf_ = other.small_buf_;
            heap_str_ = other.heap_str_;
            ptr_ = heap_str_.empty() ? small_buf_.data() : heap_str_.c_str();
        }
        return *this;
    }
    auto operator=(CStrViewHolder&& other) noexcept -> CStrViewHolder& {
        if (this != &other) {
            wipe();
            small_buf_ = other.small_buf_;
            heap_str_ = std::move(other.heap_str_);
            ptr_ = heap_str_.empty() ? small_buf_.data() : heap_str_.c_str();
            other.wipe();
        }
        return *this;
    }
    // Implicit conversion to `const char*` for C function arguments
    [[nodiscard]] operator const char*() const noexcept CFIRE_LIFETIMEBOUND { return ptr_; }
    [[nodiscard]] auto get() const noexcept CFIRE_LIFETIMEBOUND -> const char* { return ptr_; }

private:
    void wipe() noexcept {
        detail::secure_wipe_bytes(small_buf_.data(), small_buf_.size());
        if (!heap_str_.empty()) {
            detail::secure_wipe_bytes(heap_str_.data(), heap_str_.size());
            heap_str_.clear();
        }
        ptr_ = nullptr;
    }

    std::array<char, 256> small_buf_{};
    std::string heap_str_{};
    const char* ptr_ = nullptr;
};

[[nodiscard]] inline auto c_str(const std::string& s CFIRE_LIFETIMEBOUND) noexcept -> const char* {
    return s.c_str();
}
#if defined(_WIN32)
[[nodiscard]] inline auto c_str(const std::filesystem::path& p) noexcept -> CStrViewHolder {
    auto u8 = p.u8string();
    return CStrViewHolder(std::string_view(reinterpret_cast<const char*>(u8.data()), u8.size()));
}
#else
[[nodiscard]] inline auto c_str(const std::filesystem::path& p CFIRE_LIFETIMEBOUND) noexcept -> const char* {
    return p.c_str();
}
#endif
[[nodiscard]] inline auto c_str(const char* s CFIRE_LIFETIMEBOUND) noexcept -> const char* {
    return s;
}
[[nodiscard]] inline auto c_str(std::string_view sv) noexcept -> CStrViewHolder {
    return CStrViewHolder(sv);
}
[[nodiscard]] inline auto c_arg(const std::string& s CFIRE_LIFETIMEBOUND) noexcept -> const char* {
    return s.c_str();
}
#if defined(_WIN32)
[[nodiscard]] inline auto c_arg(const std::filesystem::path& p) noexcept -> CStrViewHolder {
    auto u8 = p.u8string();
    return CStrViewHolder(std::string_view(reinterpret_cast<const char*>(u8.data()), u8.size()));
}
#else
[[nodiscard]] inline auto c_arg(const std::filesystem::path& p CFIRE_LIFETIMEBOUND) noexcept -> const char* {
    return p.c_str();
}
#endif
[[nodiscard]] inline auto c_arg(std::string_view sv) noexcept -> CStrViewHolder {
    return CStrViewHolder(sv);
}
[[nodiscard]] inline auto c_arg(std::uint8_t* p) noexcept -> unsigned char* {
    return reinterpret_cast<unsigned char*>(p);
}
[[nodiscard]] inline auto c_arg(const std::uint8_t* p) noexcept -> const unsigned char* {
    return reinterpret_cast<const unsigned char*>(p);
}
template <typename T>
    requires (!std::is_same_v<std::remove_cvref_t<T>, std::string> &&
              !std::is_same_v<std::remove_cvref_t<T>, std::string_view> &&
              !std::is_same_v<std::remove_cvref_t<T>, cfire::str_ref> &&
              !std::is_same_v<std::remove_cvref_t<T>, std::filesystem::path> &&
              !std::is_same_v<std::remove_cvref_t<T>, std::uint8_t*> &&
              !std::is_same_v<std::remove_cvref_t<T>, const std::uint8_t*>)
[[nodiscard]] constexpr auto c_arg(T&& v) noexcept -> T&& {
    return std::forward<T>(v);
}
// a `[]T` / `[N]T` / `str` passed where a C/C++ function takes a pointer `P` is its buffer pointer, so
// `.cf` code never spells one. Byte-sized element types convert between each other (`[]byte` -> `char*`); anything
// that is not a contiguous range is passed through unchanged (a pointer a C function returned, a scalar).
template <typename P, typename R>
[[nodiscard]] constexpr auto c_ptr(R&& r) noexcept -> decltype(auto) {
    if constexpr (requires { std::data(r); } && std::is_pointer_v<P>) {
        auto* d = std::data(r);
        using E = std::remove_pointer_t<decltype(d)>;
        using PE = std::remove_pointer_t<P>;
        if constexpr (std::is_convertible_v<decltype(d), P>) {
            return static_cast<P>(d);
        } else if constexpr (sizeof(E) == 1 && sizeof(PE) == 1 && (std::is_const_v<PE> || !std::is_const_v<E>)) {
            return reinterpret_cast<P>(d);
        } else {
            return d;  // the element types differ: let the call report the mismatch
        }
    } else {
        return std::forward<R>(r);
    }
}
[[nodiscard]] inline auto path_with_ext(std::filesystem::path p, std::string_view ext) -> std::filesystem::path {
    p.replace_extension(ext);
    return p;
}
// `byte` is `u8`. The raw bytes of any contiguous range, as `u8` (replaces `std::as_bytes`).
template <typename T, std::size_t E>
[[nodiscard]] inline auto as_u8(std::span<T, E> sp) noexcept -> std::span<const std::uint8_t> {
    return {reinterpret_cast<const std::uint8_t*>(sp.data()), sp.size_bytes()};
}
template <typename T, std::size_t E>
    requires(!std::is_const_v<T>)
[[nodiscard]] inline auto as_writable_u8(std::span<T, E> sp) noexcept -> std::span<std::uint8_t> {
    return {reinterpret_cast<std::uint8_t*>(sp.data()), sp.size_bytes()};
}
[[nodiscard]] inline auto to_u8_vec(std::string_view sv) -> std::vector<std::uint8_t> {
    std::vector<std::uint8_t> out(sv.size());
    if (!sv.empty()) {
        std::memcpy(out.data(), sv.data(), sv.size());
    }
    return out;
}
[[nodiscard]] inline auto to_u8_vec(std::span<const std::uint8_t> sp) -> std::vector<std::uint8_t> {
    std::vector<std::uint8_t> out(sp.size());
    if (!sp.empty()) {
        std::memcpy(out.data(), sp.data(), sp.size());
    }
    return out;
}
[[nodiscard]] inline auto to_bytes(std::string_view sv CFIRE_LIFETIMEBOUND) noexcept -> slice_ref<std::uint8_t> {
    return slice_ref<std::uint8_t>(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(sv.data()), sv.size()));
}
[[nodiscard]] inline auto to_bytes(const std::string& s CFIRE_LIFETIMEBOUND) noexcept -> slice_ref<std::uint8_t> {
    return to_bytes(std::string_view(s));
}
[[nodiscard]] inline auto to_bytes(const char* s) noexcept -> slice_ref<std::uint8_t> {
    return to_bytes(std::string_view(s ? s : ""));
}
[[nodiscard]] inline auto to_bytes(std::string&& s) -> std::vector<std::uint8_t> {
    return to_u8_vec(std::string_view(s));
}
[[nodiscard]] inline auto to_bytes(std::span<const std::uint8_t> sp) noexcept -> slice_ref<std::uint8_t> {
    return slice_ref<std::uint8_t>(sp);
}
[[nodiscard]] inline auto to_u8_vec(std::initializer_list<std::uint8_t> init) -> std::vector<std::uint8_t> {
    return std::vector<std::uint8_t>(init.begin(), init.end());
}
[[nodiscard]] inline auto to_byte_vec(std::span<const std::uint8_t> sp) -> std::vector<std::uint8_t> {
    std::vector<std::uint8_t> out(sp.size());
    if (!sp.empty()) {
        std::memcpy(out.data(), sp.data(), sp.size());
    }
    return out;
}
[[nodiscard]] inline auto to_byte_vec(std::string_view sv) -> std::vector<std::uint8_t> {
    std::vector<std::uint8_t> out(sv.size());
    if (!sv.empty()) {
        std::memcpy(out.data(), sv.data(), sv.size());
    }
    return out;
}
[[nodiscard]] inline auto to_byte_vec(std::initializer_list<std::uint8_t> init) -> std::vector<std::uint8_t> {
    std::vector<std::uint8_t> out;
    out.reserve(init.size());
    for (auto b : init) out.push_back(static_cast<std::uint8_t>(b));
    return out;
}
[[nodiscard]] inline auto to_str(std::span<const std::uint8_t> sp) -> std::string {
    return std::string(reinterpret_cast<const char*>(sp.data()), sp.size());
}

[[nodiscard]] inline auto str_from_utf8(std::span<const std::uint8_t> sp) -> std::expected<std::string, Error> {
    std::string_view sv(reinterpret_cast<const char*>(sp.data()), sp.size());
    std::size_t i = 0;
    const std::size_t n = sv.size();
    while (i < n) {
        if (static_cast<unsigned char>(sv[i]) < 0x80u) {
            ++i;
            continue;
        }
        const std::size_t prev = i;
        const std::uint32_t cp = utf8::decode_one(sv, i);
        if (cp == 0xFFFDu && (i - prev != 3 || sv.substr(prev, 3) != "\xEF\xBF\xBD")) {
            return make_error(std::format("invalid UTF-8 byte sequence at offset {}", prev));
        }
    }
    return std::string(sv);
}

[[nodiscard]] inline auto str_from_utf8_lossy(std::span<const std::uint8_t> sp) -> std::string {
    std::string_view sv(reinterpret_cast<const char*>(sp.data()), sp.size());
    if (utf8::is_ascii(sv)) return std::string(sv);
    std::string out;
    out.reserve(sv.size());
    for (std::size_t i = 0; i < sv.size();) {
        char buf[4];
        const std::uint32_t cp = utf8::decode_one(sv, i);
        out.append(buf, utf8::encode(cp, buf));
    }
    return out;
}

inline void vec_push(std::string& s, Char ch) {
    char buf[4];
    s.append(buf, utf8::encode(ch.value, buf));
}

template <typename T, typename U = T>
inline void vec_push(std::vector<T>& vec, U&& val) {
    if constexpr (std::is_same_v<T, std::uint8_t> && std::is_integral_v<std::remove_cvref_t<U>>) {
        vec.push_back(static_cast<std::uint8_t>(val));
    } else if constexpr (std::is_same_v<T, std::uint8_t> && std::is_same_v<std::remove_cvref_t<U>, std::uint8_t>) {
        vec.push_back(static_cast<std::uint8_t>(val));
    } else if constexpr (!std::is_constructible_v<T, U&&> && requires { std::begin(val); std::end(val); T(std::begin(val), std::end(val)); }) {
        // A view pushed into a slice of owned slices (`grid.push(line.bytes)`) is copied.
        vec.push_back(T(std::begin(val), std::end(val)));
    } else {
        vec.push_back(std::forward<U>(val));
    }
}

template <typename C, typename U>
requires requires(C& c, U&& u) { c.push(std::forward<U>(u)); }
inline void vec_push(C& c, U&& val) {
    c.push(std::forward<U>(val));
}

template <typename T>
[[nodiscard]] inline auto str_ctor(const T& val) -> std::string {
    if constexpr (std::is_same_v<std::remove_cvref_t<T>, Char>) {
        char buf[4];
        return std::string(buf, utf8::encode(val.value, buf));
    } else if constexpr (std::is_same_v<std::decay_t<T>, const char*> || std::is_same_v<std::decay_t<T>, char*>) {
        return val ? std::string(val) : std::string{};
    } else if constexpr (std::is_convertible_v<T, std::string_view>) {
        return std::string(val);
    } else if constexpr (std::is_convertible_v<T, std::span<const std::uint8_t>>) {
        return to_str(std::span<const std::uint8_t>(val));
    } else {
        return std::format("{}", val);
    }
}

[[nodiscard]] inline auto cstr_to_string(const char* p) -> std::string {
    return p ? std::string(p) : std::string{};
}

// --- Safe, EINTR-Resilient POSIX File Descriptor Primitives & Console Input ---
namespace detail {

#if defined(_WIN32)
inline void ensure_winsock() noexcept {
    static const bool initialized = []() noexcept {
        WSADATA wsa{};
        return ::WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
    }();
    (void)initialized;
}

inline auto win32_socket_table_mu() -> std::mutex& {
    static std::mutex mu;
    return mu;
}

inline auto win32_socket_table() -> std::unordered_map<int, SOCKET>& {
    static std::unordered_map<int, SOCKET> tbl;
    return tbl;
}

[[nodiscard]] inline auto register_win32_socket_fd(SOCKET s) -> int {
    static std::atomic<int> next_fd{100000};
    int fd = next_fd.fetch_add(1, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lk(win32_socket_table_mu());
    win32_socket_table()[fd] = s;
    return fd;
}

[[nodiscard]] inline auto lookup_win32_socket_fd(int fd, SOCKET& out) -> bool {
    std::lock_guard<std::mutex> lk(win32_socket_table_mu());
    auto it = win32_socket_table().find(fd);
    if (it == win32_socket_table().end()) return false;
    out = it->second;
    return true;
}

[[nodiscard]] inline auto take_win32_socket_fd(int fd, SOCKET& out) -> bool {
    std::lock_guard<std::mutex> lk(win32_socket_table_mu());
    auto it = win32_socket_table().find(fd);
    if (it == win32_socket_table().end()) return false;
    out = it->second;
    win32_socket_table().erase(it);
    return true;
}

[[nodiscard]] inline auto win32_create_socketpair(SOCKET out_pair[2]) noexcept -> bool {
    ensure_winsock();
    SOCKET listener = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == INVALID_SOCKET) return false;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    if (::bind(listener, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
        ::listen(listener, 1) != 0) {
        ::closesocket(listener);
        return false;
    }
    int len = sizeof(addr);
    if (::getsockname(listener, reinterpret_cast<sockaddr*>(&addr), &len) != 0) {
        ::closesocket(listener);
        return false;
    }
    SOCKET client = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (client == INVALID_SOCKET) {
        ::closesocket(listener);
        return false;
    }
    if (::connect(client, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        ::closesocket(client);
        ::closesocket(listener);
        return false;
    }
    SOCKET server = ::accept(listener, nullptr, nullptr);
    ::closesocket(listener);
    if (server == INVALID_SOCKET) {
        ::closesocket(client);
        return false;
    }
    out_pair[0] = client;
    out_pair[1] = server;
    return true;
}
#endif

[[nodiscard]] inline auto fd_read(int fd, std::span<std::uint8_t> buf) -> std::expected<std::size_t, Error> {
    if (fd < 0) return make_error("invalid file descriptor");
    if (buf.empty()) return std::size_t{0};
#if !defined(_WIN32)
    while (true) {
        ssize_t n = ::read(fd, buf.data(), buf.size());
        if (n < 0) {
            if (errno == EINTR) continue;
            return make_error(std::format("fd_read({}) failed: {}", fd, std::strerror(errno)));
        }
        return static_cast<std::size_t>(n);
    }
#else
    SOCKET s = INVALID_SOCKET;
    if (lookup_win32_socket_fd(fd, s)) {
        int chunk = static_cast<int>(std::min<std::size_t>(buf.size(), 0x7fffffffU));
        int n = ::recv(s, reinterpret_cast<char*>(buf.data()), chunk, 0);
        if (n < 0) {
            return make_error(std::format("fd_read({}) socket recv failed: {}", fd, ::WSAGetLastError()));
        }
        return static_cast<std::size_t>(n);
    }
    int n = ::_read(fd, buf.data(), static_cast<unsigned int>(std::min<std::size_t>(buf.size(), 0x7fffffffU)));
    if (n < 0) {
        return make_error(std::format("fd_read({}) failed: {}", fd, std::strerror(errno)));
    }
    return static_cast<std::size_t>(n);
#endif
}

[[nodiscard]] inline auto fd_write_all(int fd, std::span<const std::uint8_t> data) -> std::expected<std::size_t, Error> {
    if (fd < 0) return make_error("invalid file descriptor");
    if (data.empty()) return std::size_t{0};
#if !defined(_WIN32)
    std::size_t total = 0;
    while (total < data.size()) {
        ssize_t n = ::write(fd, data.data() + total, data.size() - total);
        if (n < 0) {
            if (errno == EINTR) continue;
            return make_error(std::format("fd_write({}) failed: {}", fd, std::strerror(errno)));
        }
        if (n == 0) {
            return make_error(std::format("fd_write({}) wrote 0 bytes", fd));
        }
        total += static_cast<std::size_t>(n);
    }
    return total;
#else
    SOCKET s = INVALID_SOCKET;
    if (lookup_win32_socket_fd(fd, s)) {
        std::size_t total = 0;
        while (total < data.size()) {
            int chunk = static_cast<int>(std::min<std::size_t>(data.size() - total, 0x7fffffffU));
            int n = ::send(s, reinterpret_cast<const char*>(data.data() + total), chunk, 0);
            if (n <= 0) {
                return make_error(std::format("fd_write({}) socket send failed: {}", fd, ::WSAGetLastError()));
            }
            total += static_cast<std::size_t>(n);
        }
        return total;
    }
    std::size_t total = 0;
    while (total < data.size()) {
        unsigned int chunk = static_cast<unsigned int>(std::min<std::size_t>(data.size() - total, 0x7fffffffU));
        int n = ::_write(fd, data.data() + total, chunk);
        if (n <= 0) {
            return make_error(std::format("fd_write({}) failed: {}", fd, std::strerror(errno)));
        }
        total += static_cast<std::size_t>(n);
    }
    return total;
#endif
}

[[nodiscard]] inline auto fd_read_all_bounded(
    int fd,
    std::size_t max_bytes = 64ULL * 1024ULL * 1024ULL
) -> std::expected<std::vector<std::uint8_t>, Error> {
    if (fd < 0) return make_error("invalid file descriptor");
    std::vector<std::uint8_t> out;
    std::array<std::uint8_t, 8192> chunk{};
    while (true) {
        auto n = fd_read(fd, chunk);
        if (!n) return std::unexpected(n.error());
        if (*n == 0) break;
        if (out.size() + *n > max_bytes) {
            return make_error(std::format("fd_read_all exceeded max_bytes limit ({})", max_bytes));
        }
        out.insert(out.end(), chunk.begin(), chunk.begin() + static_cast<std::ptrdiff_t>(*n));
    }
    return out;
}

[[nodiscard]] inline auto fd_read_exact(
    int fd,
    std::size_t exact_bytes
) -> std::expected<std::vector<std::uint8_t>, Error> {
    if (fd < 0) return make_error("invalid file descriptor");
    std::vector<std::uint8_t> buf(exact_bytes);
    std::size_t total = 0;
    while (total < exact_bytes) {
        auto n = fd_read(fd, std::span<std::uint8_t>(buf.data() + total, exact_bytes - total));
        if (!n) return std::unexpected(n.error());
        if (*n == 0) {
            return make_error(std::format("unexpected EOF in read_exact (expected {} bytes, got {})", exact_bytes, total));
        }
        total += *n;
    }
    return buf;
}

[[nodiscard]] inline auto fd_read_until(
    int fd,
    std::uint8_t delim,
    std::size_t max_bytes = 65536
) -> std::expected<std::vector<std::uint8_t>, Error> {
    if (fd < 0) return make_error("invalid file descriptor");
    std::vector<std::uint8_t> out;
    std::uint8_t ch{0};
    while (out.size() < max_bytes) {
        auto n = fd_read(fd, std::span<std::uint8_t>(&ch, 1));
        if (!n) return std::unexpected(n.error());
        if (*n == 0) break;
        out.push_back(ch);
        if (ch == delim) break;
    }
    return out;
}

[[nodiscard]] inline auto fd_close(int fd) -> std::expected<void, Error> {
    if (fd < 0) return make_error("cannot close negative file descriptor");
#if defined(_WIN32)
    SOCKET s = INVALID_SOCKET;
    if (take_win32_socket_fd(fd, s)) {
        if (::closesocket(s) != 0) {
            return make_error(std::format("fd_close({}) closesocket failed: {}", fd, ::WSAGetLastError()));
        }
        return {};
    }
    if (::_close(fd) != 0) {
        return make_error(std::format("fd_close({}) failed: {}", fd, std::strerror(errno)));
    }
    return {};
#else
    while (::close(fd) != 0) {
        if (errno == EINTR) continue;
        return make_error(std::format("fd_close({}) failed: {}", fd, std::strerror(errno)));
    }
    return {};
#endif
}

[[nodiscard]] inline auto fd_is_tty(int fd) noexcept -> bool {
#if defined(_WIN32)
    return fd >= 0 && ::_isatty(fd) != 0;
#else
    return fd >= 0 && ::isatty(fd) != 0;
#endif
}

[[nodiscard]] inline auto fd_poll(int fd, std::int64_t timeout_ms = 0) noexcept -> bool {
    if (fd < 0) return false;
#if defined(_WIN32)
    SOCKET s = INVALID_SOCKET;
    if (lookup_win32_socket_fd(fd, s)) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(s, &rfds);
        timeval tv{};
        timeval* tvp = nullptr;
        if (timeout_ms >= 0) {
            tv.tv_sec = static_cast<long>(timeout_ms / 1000);
            tv.tv_usec = static_cast<long>((timeout_ms % 1000) * 1000);
            tvp = &tv;
        }
        int rc = ::select(0, &rfds, nullptr, nullptr, tvp);
        return rc > 0;
    }
    intptr_t osf = ::_get_osfhandle(fd);
    if (osf == -1) return false;
    HANDLE h = reinterpret_cast<HANDLE>(osf);
    if (::GetFileType(h) == FILE_TYPE_PIPE) {
        auto start = std::chrono::steady_clock::now();
        while (true) {
            DWORD avail = 0;
            if (!::PeekNamedPipe(h, nullptr, 0, nullptr, &avail, nullptr)) {
                return true; // Pipe broken / EOF -> readable
            }
            if (avail > 0) return true;
            if (timeout_ms == 0) return false;
            if (timeout_ms > 0) {
                auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - start).count();
                if (elapsed >= timeout_ms) return false;
            }
            ::Sleep(1);
        }
    }
    DWORD wait_ms = timeout_ms < 0 ? INFINITE : static_cast<DWORD>(timeout_ms);
    return ::WaitForSingleObject(h, wait_ms) == WAIT_OBJECT_0;
#elif defined(__EMSCRIPTEN__)
    (void)timeout_ms;
    return true;
#else
    struct pollfd pfd{};
    pfd.fd = fd;
    pfd.events = POLLIN;
    int rc = 0;
    while ((rc = ::poll(&pfd, 1, static_cast<int>(timeout_ms))) < 0 && errno == EINTR) {}
    return rc > 0 && (pfd.revents & (POLLIN | POLLHUP)) != 0;
#endif
}

[[nodiscard]] inline auto fd_read_line(
    int fd,
    std::size_t max_bytes = 1024ULL * 1024ULL
) -> std::optional<std::string> {
    if (fd < 0) return std::nullopt;
    std::string line;
    char ch = '\0';
    bool got_any = false;
    while (line.size() < max_bytes) {
#if !defined(_WIN32)
        ssize_t n = ::read(fd, &ch, 1);
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
#else
        SOCKET s = INVALID_SOCKET;
        int n = lookup_win32_socket_fd(fd, s) ? ::recv(s, &ch, 1, 0) : ::_read(fd, &ch, 1);
        if (n < 0) break;
#endif
        if (n == 0) break;
        got_any = true;
        if (ch == '\n') {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            return line;
        }
        line.push_back(ch);
    }
    if (!got_any) return std::nullopt;
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
    return line;
}

[[nodiscard]] inline auto readln_noecho(std::string_view prompt = "") -> std::optional<std::string> {
#if !defined(_WIN32)
    if (!prompt.empty()) {
        std::fflush(stderr);
        (void)fd_write_all(STDERR_FILENO, cfire::as_u8(std::span(prompt.data(), prompt.size())));
    }
#if !defined(__EMSCRIPTEN__)
    struct TermiosEchoGuard {
        struct termios orig{};
        bool active = false;
        TermiosEchoGuard() noexcept {
            if (::tcgetattr(STDIN_FILENO, &orig) == 0) {
                struct termios noecho = orig;
                noecho.c_lflag &= ~static_cast<tcflag_t>(ECHO);
                if (::tcsetattr(STDIN_FILENO, TCSANOW, &noecho) == 0) {
                    active = true;
                }
            }
        }
        ~TermiosEchoGuard() noexcept {
            if (active) {
                (void)::tcsetattr(STDIN_FILENO, TCSANOW, &orig);
                const char nl = '\n';
                (void)fd_write_all(STDERR_FILENO, cfire::as_u8(std::span(&nl, 1)));
            }
        }
    } echo_guard;
#endif
    return fd_read_line(STDIN_FILENO);
#else
    if (!prompt.empty()) {
        std::fflush(stderr);
        (void)fd_write_all(2, cfire::as_u8(std::span(prompt.data(), prompt.size())));
    }
    HANDLE hIn = ::GetStdHandle(STD_INPUT_HANDLE);
    DWORD origMode = 0;
    bool hasMode = (hIn != INVALID_HANDLE_VALUE && ::GetConsoleMode(hIn, &origMode) != 0);
    if (hasMode) {
        ::SetConsoleMode(hIn, origMode & ~static_cast<DWORD>(ENABLE_ECHO_INPUT));
    }
    auto res = fd_read_line(0);
    if (hasMode) {
        ::SetConsoleMode(hIn, origMode);
        const char nl = '\n';
        (void)fd_write_all(2, cfire::as_u8(std::span(&nl, 1)));
    }
    return res;
#endif
}

} // namespace detail

// --- High-Performance Zero-Allocation Exception-Free Integer Parsing (<charconv>) ---
namespace detail {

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

inline auto process_args_storage() -> std::vector<std::string>& {
    static std::vector<std::string> s_args;
    return s_args;
}

inline auto app_version_storage() -> std::string& {
    static std::string s_ver = "0.0.0";
    return s_ver;
}

inline auto app_build_storage() -> std::string& {
    static std::string s_bld = "0";
    return s_bld;
}

inline void set_app_metadata(std::string_view version, std::string_view build) {
    if (!version.empty()) app_version_storage() = std::string(version);
    if (!build.empty()) app_build_storage() = std::string(build);
}

inline void set_process_args(int argc, char** argv) {
    auto& out = process_args_storage();
    out.clear();
#if defined(_WIN32)
    // argv from main() on Windows is encoded in the legacy ANSI codepage. Read the UTF-16
    // command line via CommandLineToArgvW(GetCommandLineW()) and convert each arg to UTF-8.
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
        return;
    }
#endif
    if (argc > 0 && argv) {
        out.reserve(static_cast<std::size_t>(argc));
        for (int i = 0; i < argc; ++i) {
            if (argv[i]) out.emplace_back(argv[i]);
        }
    }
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
}

#if defined(_WIN32)
inline LONG WINAPI main_win32_exception_filter(EXCEPTION_POINTERS* ep) noexcept {
    const DWORD code = (ep && ep->ExceptionRecord) ? ep->ExceptionRecord->ExceptionCode : 0;
    if (code == EXCEPTION_STACK_OVERFLOW) {
        write_stderr_cstr("fatal: stack overflow (likely infinite recursion)\n");
        (void)detect_repeating_frame_and_dump_bt(2, true, false, ep);
        std::fflush(nullptr);
        return EXCEPTION_EXECUTE_HANDLER;
    }
    if (code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_INT_DIVIDE_BY_ZERO || code == EXCEPTION_ILLEGAL_INSTRUCTION) {
        if (code == EXCEPTION_INT_DIVIDE_BY_ZERO) write_stderr_cstr("fatal: integer division by zero\n");
        else if (code == EXCEPTION_ILLEGAL_INSTRUCTION) write_stderr_cstr("fatal: illegal instruction / sanitizer trap\n");
        else write_stderr_cstr("fatal: invalid memory access (access violation)\n");
        (void)detect_repeating_frame_and_dump_bt(2, false, false, ep);
        std::fflush(nullptr);
        return EXCEPTION_EXECUTE_HANDLER;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
#else
inline void main_crash_signal_handler(int sig) noexcept {
    static constexpr char prefix[] = "fatal: process terminated by signal: ";
    write_stderr_raw(prefix, sizeof(prefix) - 1);
    switch (sig) {
#if defined(SIGTRAP)
        case SIGTRAP:
#endif
        case SIGILL: write_stderr_cstr("sanitizer trap or illegal instruction\n"); break;
        case SIGSEGV: write_stderr_cstr("SIGSEGV (invalid memory access or stack overflow)\n"); break;
#if defined(SIGBUS)
        case SIGBUS: write_stderr_cstr("SIGBUS (invalid memory access or stack guard)\n"); break;
#endif
        case SIGFPE: write_stderr_cstr("SIGFPE (arithmetic exception)\n"); break;
        case SIGABRT: write_stderr_cstr("SIGABRT (aborted)\n"); break;
        default: write_stderr_cstr("fatal signal\n"); break;
    }
    (void)detect_repeating_frame_and_dump_bt(2, true, false, nullptr);
    struct sigaction sa{};
    sa.sa_handler = SIG_DFL;
    sigemptyset(&sa.sa_mask);
    (void)::sigaction(sig, &sa, nullptr);
    (void)::raise(sig);
    std::_Exit(128 + sig);
}
#endif

inline void install_main_crash_guards() noexcept {
    install_posix_altstack_once();
    install_watchdog_usr2_handler(2);
#if defined(_WIN32)
    ::SetUnhandledExceptionFilter(main_win32_exception_filter);
#elif !defined(__EMSCRIPTEN__)
    const int sigs[] = {
#if defined(SIGTRAP)
        SIGTRAP,
#endif
#if defined(SIGBUS)
        SIGBUS,
#endif
        SIGILL, SIGSEGV, SIGFPE, SIGABRT};
    for (int sig : sigs) {
        struct sigaction sa{};
        sa.sa_handler = main_crash_signal_handler;
        sigemptyset(&sa.sa_mask);
        sa.sa_flags = SA_RESETHAND | SA_ONSTACK;
        (void)::sigaction(sig, &sa, nullptr);
    }
#endif
    std::set_new_handler([]() {
        static constexpr char p1[] = "fatal: out of memory (allocation failed, rss=";
        write_stderr_raw(p1, sizeof(p1) - 1);
        char mb_buf[32]{};
        std::size_t mb_len = fmt_dec_u64(mb_buf, sizeof(mb_buf),
            static_cast<std::size_t>(current_rss_bytes() / (1024ULL * 1024ULL)));
        write_stderr_raw(mb_buf, mb_len);
        static constexpr char p2[] = " MB)\n";
        write_stderr_raw(p2, sizeof(p2) - 1);
        (void)detect_repeating_frame_and_dump_bt(2, false, false, nullptr);
        std::fflush(nullptr);
        std::_Exit(137);
    });
}

template <typename Fn>
inline auto run_main_guarded(int argc, char** argv, Fn&& body) -> int {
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
                        std::println(stderr, "fatal: execution timed out after {}s (CFIRE_TIMEOUT_SEC)", timeout_sec);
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
                        std::println(stderr, "fatal: memory limit exceeded (rss={} MB > limit={} MB, CFIRE_MEM_LIMIT_MB)",
                            rss_mb, mem_limit_mb);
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
        std::println(stderr, "fatal: out of memory (std::bad_alloc, rss={} MB)",
            current_rss_bytes() / (1024ULL * 1024ULL));
        std::fflush(nullptr);
        return 137;
    } catch (const std::exception& ex) {
        std::println(stderr, "fatal: unhandled exception: {}", ex.what());
        std::fflush(nullptr);
        return 1;
    } catch (...) {
        std::println(stderr, "fatal: unknown unhandled exception");
        std::fflush(nullptr);
        return 1;
    }
}

template <typename T>
[[nodiscard]] constexpr auto cfire_scalar_type_name() noexcept -> std::string_view {
    if constexpr (std::same_as<T, bool>) return "bool";
    else if constexpr (std::same_as<T, float>) return "f32";
    else if constexpr (std::same_as<T, double> || std::same_as<T, long double>) return "f64";
    else if constexpr (std::is_signed_v<T>) {
        if constexpr (sizeof(T) == 1) return "i8";
        else if constexpr (sizeof(T) == 2) return "i16";
        else if constexpr (sizeof(T) == 4) return "i32";
        else return "i64";
    } else {
        if constexpr (sizeof(T) == 1) return "u8";
        else if constexpr (sizeof(T) == 2) return "u16";
        else if constexpr (sizeof(T) == 4) return "u32";
        else return "u64";
    }
}

template <typename T>
[[nodiscard]] inline auto parse_int(std::string_view sv, std::string_view type_name = cfire_scalar_type_name<T>()) -> std::expected<T, cfire::Error> {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) sv.remove_prefix(1);
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) sv.remove_suffix(1);
    if (sv.empty()) {
        return cfire::make_error(std::format("cannot parse empty string as {}", type_name));
    }
    T val{};
    auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), val);
    if (ec == std::errc{} && ptr == sv.data() + sv.size()) {
        return val;
    }
    if (ec == std::errc::result_out_of_range) {
        return cfire::make_error(std::format("{} value out of range: '{}'", type_name, sv));
    }
    return cfire::make_error(std::format("invalid {}: '{}'", type_name, sv));
}

template <typename T>
[[nodiscard]] inline auto parse_float(std::string_view sv, std::string_view type_name = cfire_scalar_type_name<T>()) -> std::expected<T, cfire::Error> {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) sv.remove_prefix(1);
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) sv.remove_suffix(1);
    if (sv.empty()) {
        return cfire::make_error(std::format("cannot parse empty string as {}", type_name));
    }
    std::string tmp(sv);
    char* end_ptr = nullptr;
    errno = 0;
    double d = std::strtod(tmp.c_str(), &end_ptr);
    if (end_ptr != tmp.c_str() + tmp.size()) {
        return cfire::make_error(std::format("invalid {}: '{}'", type_name, sv));
    }
    T out = static_cast<T>(d);
    if (errno == ERANGE || (std::isfinite(d) && !std::isfinite(out))) {
        return cfire::make_error(std::format("{} value out of range: '{}'", type_name, sv));
    }
    return out;
}

[[nodiscard]] inline auto json_escape(std::string_view sv) -> std::string {
    std::string out;
    out.reserve(sv.size() + 16);
    for (char c : sv) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    out += std::format("\\u{:04x}", static_cast<unsigned int>(static_cast<unsigned char>(c)));
                } else {
                    out.push_back(c);
                }
                break;
        }
    }
    return out;
}

[[nodiscard]] inline auto bytes_to_hex(std::span<const std::uint8_t> data) -> std::string {
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string out;
    out.reserve(data.size() * 2);
    for (std::uint8_t b : data) {
        auto val = static_cast<std::uint8_t>(b);
        out.push_back(kDigits[(val >> 4) & 0x0F]);
        out.push_back(kDigits[val & 0x0F]);
    }
    return out;
}


[[nodiscard]] inline auto base64_encode(std::span<const std::uint8_t> data, bool url_safe = false) -> std::string {
    static constexpr std::string_view kStdChars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    static constexpr std::string_view kUrlChars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string_view tbl = url_safe ? kUrlChars : kStdChars;
    std::string out;
    out.reserve(((data.size() + 2) / 3) * 4);
    std::size_t i = 0;
    while (i < data.size()) {
        std::size_t remaining = data.size() - i;
        std::uint32_t b0 = static_cast<std::uint8_t>(data[i]);
        std::uint32_t b1 = (remaining > 1) ? static_cast<std::uint8_t>(data[i + 1]) : 0;
        std::uint32_t b2 = (remaining > 2) ? static_cast<std::uint8_t>(data[i + 2]) : 0;
        std::uint32_t triple = (b0 << 16) | (b1 << 8) | b2;

        out.push_back(tbl[(triple >> 18) & 0x3F]);
        out.push_back(tbl[(triple >> 12) & 0x3F]);
        if (remaining > 1) {
            out.push_back(tbl[(triple >> 6) & 0x3F]);
        } else if (!url_safe) {
            out.push_back('=');
        }

        if (remaining > 2) {
            out.push_back(tbl[triple & 0x3F]);
        } else if (!url_safe) {
            out.push_back('=');
        }

        i += (remaining >= 3) ? 3 : remaining;
    }
    return out;
}

[[nodiscard]] inline auto simd_dot_product(std::span<const float> a, std::span<const float> b) noexcept -> double {
    std::size_t n = std::min(a.size(), b.size());
    std::size_t i = 0;
    double sum = 0.0;
#if defined(__AVX2__)
    __m256 v_sum = _mm256_setzero_ps();
    for (; i + 8 <= n; i += 8) {
        v_sum = _mm256_add_ps(v_sum, _mm256_mul_ps(_mm256_loadu_ps(a.data() + i), _mm256_loadu_ps(b.data() + i)));
    }
    alignas(32) float tmp[8];
    _mm256_store_ps(tmp, v_sum);
    for (int k = 0; k < 8; ++k) sum += tmp[k];
#elif defined(__ARM_NEON) || defined(__ARM_NEON__)
    float32x4_t v_sum = vdupq_n_f32(0.0f);
    for (; i + 4 <= n; i += 4) {
        v_sum = vfmaq_f32(v_sum, vld1q_f32(a.data() + i), vld1q_f32(b.data() + i));
    }
    sum += static_cast<double>(vaddvq_f32(v_sum));
#elif defined(__wasm_simd128__)
    v128_t v_sum = wasm_f32x4_splat(0.0f);
    for (; i + 4 <= n; i += 4) {
        v_sum = wasm_f32x4_add(v_sum, wasm_f32x4_mul(wasm_v128_load(a.data() + i), wasm_v128_load(b.data() + i)));
    }
    alignas(16) float tmp[4];
    wasm_v128_store(tmp, v_sum);
    for (int k = 0; k < 4; ++k) sum += tmp[k];
#endif
    for (; i < n; ++i) {
        sum += static_cast<double>(a[i]) * static_cast<double>(b[i]);
    }
    return sum;
}

[[nodiscard]] inline auto simd_cosine_similarity(std::span<const float> a, std::span<const float> b) noexcept -> double {
    std::size_t n = std::min(a.size(), b.size());
    if (n == 0) return 0.0;
    std::size_t i = 0;
    double dot = 0.0;
    double na = 0.0;
    double nb = 0.0;
#if defined(__AVX2__)
    __m256 v_dot = _mm256_setzero_ps();
    __m256 v_na  = _mm256_setzero_ps();
    __m256 v_nb  = _mm256_setzero_ps();
    for (; i + 8 <= n; i += 8) {
        __m256 va = _mm256_loadu_ps(a.data() + i);
        __m256 vb = _mm256_loadu_ps(b.data() + i);
        v_dot = _mm256_add_ps(v_dot, _mm256_mul_ps(va, vb));
        v_na  = _mm256_add_ps(v_na,  _mm256_mul_ps(va, va));
        v_nb  = _mm256_add_ps(v_nb,  _mm256_mul_ps(vb, vb));
    }
    alignas(32) float t_dot[8], t_na[8], t_nb[8];
    _mm256_store_ps(t_dot, v_dot);
    _mm256_store_ps(t_na,  v_na);
    _mm256_store_ps(t_nb,  v_nb);
    for (int k = 0; k < 8; ++k) { dot += t_dot[k]; na += t_na[k]; nb += t_nb[k]; }
#elif defined(__ARM_NEON) || defined(__ARM_NEON__)
    float32x4_t v_dot = vdupq_n_f32(0.0f);
    float32x4_t v_na  = vdupq_n_f32(0.0f);
    float32x4_t v_nb  = vdupq_n_f32(0.0f);
    for (; i + 4 <= n; i += 4) {
        float32x4_t va = vld1q_f32(a.data() + i);
        float32x4_t vb = vld1q_f32(b.data() + i);
        v_dot = vfmaq_f32(v_dot, va, vb);
        v_na  = vfmaq_f32(v_na,  va, va);
        v_nb  = vfmaq_f32(v_nb,  vb, vb);
    }
    dot += static_cast<double>(vaddvq_f32(v_dot));
    na  += static_cast<double>(vaddvq_f32(v_na));
    nb  += static_cast<double>(vaddvq_f32(v_nb));
#elif defined(__wasm_simd128__)
    v128_t v_dot = wasm_f32x4_splat(0.0f);
    v128_t v_na  = wasm_f32x4_splat(0.0f);
    v128_t v_nb  = wasm_f32x4_splat(0.0f);
    for (; i + 4 <= n; i += 4) {
        v128_t va = wasm_v128_load(a.data() + i);
        v128_t vb = wasm_v128_load(b.data() + i);
        v_dot = wasm_f32x4_add(v_dot, wasm_f32x4_mul(va, vb));
        v_na  = wasm_f32x4_add(v_na,  wasm_f32x4_mul(va, va));
        v_nb  = wasm_f32x4_add(v_nb,  wasm_f32x4_mul(vb, vb));
    }
    alignas(16) float t_dot[4], t_na[4], t_nb[4];
    wasm_v128_store(t_dot, v_dot);
    wasm_v128_store(t_na,  v_na);
    wasm_v128_store(t_nb,  v_nb);
    for (int k = 0; k < 4; ++k) { dot += t_dot[k]; na += t_na[k]; nb += t_nb[k]; }
#endif
    for (; i < n; ++i) {
        double va = static_cast<double>(a[i]);
        double vb = static_cast<double>(b[i]);
        dot += va * vb;
        na += va * va;
        nb += vb * vb;
    }
    double denom = std::sqrt(na) * std::sqrt(nb);
    return denom > 1e-12 ? (dot / denom) : 0.0;
}

[[nodiscard]] inline auto simd_l2_distance(std::span<const float> a, std::span<const float> b) noexcept -> double {
    std::size_t n = std::min(a.size(), b.size());
    std::size_t i = 0;
    double sum_sq = 0.0;
#if defined(__AVX2__)
    __m256 v_sq = _mm256_setzero_ps();
    for (; i + 8 <= n; i += 8) {
        __m256 d = _mm256_sub_ps(_mm256_loadu_ps(a.data() + i), _mm256_loadu_ps(b.data() + i));
        v_sq = _mm256_add_ps(v_sq, _mm256_mul_ps(d, d));
    }
    alignas(32) float tmp[8];
    _mm256_store_ps(tmp, v_sq);
    for (int k = 0; k < 8; ++k) sum_sq += tmp[k];
#elif defined(__ARM_NEON) || defined(__ARM_NEON__)
    float32x4_t v_sq = vdupq_n_f32(0.0f);
    for (; i + 4 <= n; i += 4) {
        float32x4_t d = vsubq_f32(vld1q_f32(a.data() + i), vld1q_f32(b.data() + i));
        v_sq = vfmaq_f32(v_sq, d, d);
    }
    sum_sq += static_cast<double>(vaddvq_f32(v_sq));
#elif defined(__wasm_simd128__)
    v128_t v_sq = wasm_f32x4_splat(0.0f);
    for (; i + 4 <= n; i += 4) {
        v128_t d = wasm_f32x4_sub(wasm_v128_load(a.data() + i), wasm_v128_load(b.data() + i));
        v_sq = wasm_f32x4_add(v_sq, wasm_f32x4_mul(d, d));
    }
    alignas(16) float tmp[4];
    wasm_v128_store(tmp, v_sq);
    for (int k = 0; k < 4; ++k) sum_sq += tmp[k];
#endif
    for (; i < n; ++i) {
        double d = static_cast<double>(a[i]) - static_cast<double>(b[i]);
        sum_sq += d * d;
    }
    return std::sqrt(sum_sq);
}

template <typename C>
struct is_map_like {
private:
    template <typename T, typename = typename std::remove_cvref_t<T>::mapped_type>
    static auto test(int) -> std::true_type;
    template <typename>
    static auto test(...) -> std::false_type;
public:
    static constexpr bool value = decltype(test<C>(0))::value;
};

template <typename C>
inline constexpr bool is_map_like_v = is_map_like<C>::value;

template <typename Iter>
struct EnumerateIterator {
    std::int64_t index = 0;
    Iter it;
    bool operator!=(const EnumerateIterator& o) const { return it != o.it; }
    EnumerateIterator& operator++() { ++index; ++it; return *this; }
    auto operator*() const {
        return std::pair<std::int64_t, decltype(*it)>(index, *it);
    }
};

template <typename C>
struct EnumerateView {
    C& c;
    auto begin() { return EnumerateIterator<decltype(std::begin(c))>{0, std::begin(c)}; }
    auto end() { return EnumerateIterator<decltype(std::end(c))>{0, std::end(c)}; }
    auto begin() const { return EnumerateIterator<decltype(std::begin(c))>{0, std::begin(c)}; }
    auto end() const { return EnumerateIterator<decltype(std::end(c))>{0, std::end(c)}; }
};

template <typename Iter>
struct EnumerateChars {
    Iter r;
    auto begin() const noexcept { return EnumerateIterator<decltype(r.begin())>{0, r.begin()}; }
    auto end() const noexcept { return EnumerateIterator<decltype(r.end())>{0, r.end()}; }
};

template <typename C>
decltype(auto) iter_pairs(C& c) {
    if constexpr (is_map_like_v<C>) {
        return (c);
    } else if constexpr (std::is_convertible_v<C&, std::string_view>) {
        auto r = iter_items(std::string_view(c));
        return EnumerateChars<decltype(r)>{r};  // `for i, ch in s`
    } else {
        return EnumerateView<C>{c};
    }
}

} // namespace detail

// --- Structured Concurrency (`async.scope`) ---
namespace async {

struct ScopeState;

template <typename T>
class Task;

struct ScopeState : public std::enable_shared_from_this<ScopeState> {
    std::mutex queue_mu;
    std::condition_variable cv;
    std::condition_variable done_cv;
    std::deque<std::function<void()>> queue;
    std::vector<std::thread> workers;
    std::atomic<std::size_t> active_tasks{0};
    std::atomic<bool> stopping{false};
    std::vector<std::function<void()>> defers;
    std::mutex state_mu;
    std::exception_ptr first_error{nullptr};

    inline static thread_local ScopeState* current_scope_state = nullptr;

    explicit ScopeState(std::size_t limit) {
        if (limit == 0) {
            limit = std::max(1u, std::thread::hardware_concurrency());
        }
        for (std::size_t i = 0; i < limit; ++i) {
            workers.emplace_back([this] {
                current_scope_state = this;
                while (true) {
                    std::function<void()> task;
                    {
                        std::unique_lock<std::mutex> lk(queue_mu);
                        cv.wait(lk, [this] { return stopping.load() || !queue.empty(); });
                        if (stopping.load() && queue.empty()) {
                            break;
                        }
                        if (!queue.empty()) {
                            task = std::move(queue.front());
                            queue.pop_front();
                        }
                    }
                    if (task) {
                        task();
                        --active_tasks;
                        done_cv.notify_all();
                    }
                }
            });
        }
    }

    ~ScopeState() {
        stop_and_join();
    }

    void post(std::function<void()> task) {
        {
            std::lock_guard<std::mutex> lk(queue_mu);
            ++active_tasks;
            queue.push_back(std::move(task));
        }
        cv.notify_one();
    }

    auto help_one_task() -> bool {
        std::function<void()> task;
        {
            std::lock_guard<std::mutex> lk(queue_mu);
            if (queue.empty()) return false;
            task = std::move(queue.front());
            queue.pop_front();
        }
        if (task) {
            task();
            --active_tasks;
            done_cv.notify_all();
            return true;
        }
        return false;
    }

    void record_error(std::exception_ptr ep) {
        if (!ep) return;
        std::lock_guard<std::mutex> lk(state_mu);
        if (!first_error) first_error = ep;
    }

    void stop_and_join() {
        {
            std::lock_guard<std::mutex> lk(queue_mu);
            stopping.store(true);
        }
        cv.notify_all();
        for (auto& w : workers) {
            if (w.joinable()) {
                w.join();
            }
        }
        workers.clear();
    }
};

template <typename T>
class Task {
public:
    struct Shared {
        std::mutex mu;
        std::condition_variable cv;
        bool done = false;
        std::exception_ptr err = nullptr;
        std::optional<T> value;
        std::shared_ptr<ScopeState> scope_state;
    };

    Task() = default;
    explicit Task(std::shared_ptr<Shared> st) : state_(std::move(st)) {}

    auto join() -> T {
        if (!state_) return T{};
        auto st = state_;
        while (!st->done) {
            if (st->scope_state && ScopeState::current_scope_state == st->scope_state.get()) {
                if (!st->scope_state->help_one_task()) {
                    std::unique_lock<std::mutex> lk(st->mu);
                    st->cv.wait_for(lk, std::chrono::milliseconds(2), [&] { return st->done; });
                }
            } else {
                std::unique_lock<std::mutex> lk(st->mu);
                st->cv.wait(lk, [&] { return st->done; });
            }
        }
        if (st->err) {
            std::rethrow_exception(st->err);
        }
        return std::move(*st->value);
    }

private:
    std::shared_ptr<Shared> state_;
};

template <>
class Task<void> {
public:
    struct Shared {
        std::mutex mu;
        std::condition_variable cv;
        bool done = false;
        std::exception_ptr err = nullptr;
        std::shared_ptr<ScopeState> scope_state;
    };

    Task() = default;
    explicit Task(std::shared_ptr<Shared> st) : state_(std::move(st)) {}

    void join() {
        if (!state_) return;
        auto st = state_;
        while (!st->done) {
            if (st->scope_state && ScopeState::current_scope_state == st->scope_state.get()) {
                if (!st->scope_state->help_one_task()) {
                    std::unique_lock<std::mutex> lk(st->mu);
                    st->cv.wait_for(lk, std::chrono::milliseconds(2), [&] { return st->done; });
                }
            } else {
                std::unique_lock<std::mutex> lk(st->mu);
                st->cv.wait(lk, [&] { return st->done; });
            }
        }
        if (st->err) {
            std::rethrow_exception(st->err);
        }
    }

private:
    std::shared_ptr<Shared> state_;
};

class Scope {
public:
    explicit Scope(std::size_t max_workers = 0)
        : state_(std::make_shared<ScopeState>(max_workers)),
          is_owner_(true) {}

    Scope(const Scope& other) noexcept
        : state_(other.state_), is_owner_(false) {}

    auto operator=(const Scope& other) noexcept -> Scope& {
        if (this != &other) {
            if (is_owner_) join_all();
            state_ = other.state_;
            is_owner_ = false;
        }
        return *this;
    }

    Scope(Scope&& other) noexcept
        : state_(std::move(other.state_)),
          is_owner_(std::exchange(other.is_owner_, false)) {}

    auto operator=(Scope&& other) noexcept -> Scope& {
        if (this != &other) {
            if (is_owner_) join_all();
            state_ = std::move(other.state_);
            is_owner_ = std::exchange(other.is_owner_, false);
        }
        return *this;
    }

    ~Scope() {
        if (is_owner_) {
            join_all();
        }
    }

    template <typename F>
    auto spawn(F&& task) {
        using R = std::decay_t<std::invoke_result_t<std::decay_t<F>&>>;
        if constexpr (std::is_void_v<R>) {
            auto task_state = std::make_shared<typename Task<void>::Shared>();
            task_state->scope_state = state_;
            if (state_) {
                state_->post([task_state, fn = std::forward<F>(task)]() mutable {
                    try {
                        fn();
                    } catch (...) {
                        task_state->err = std::current_exception();
                        if (task_state->scope_state) {
                            task_state->scope_state->record_error(task_state->err);
                        }
                    }
                    {
                        std::lock_guard<std::mutex> lk(task_state->mu);
                        task_state->done = true;
                    }
                    task_state->cv.notify_all();
                });
            }
            return Task<void>(task_state);
        } else {
            auto task_state = std::make_shared<typename Task<R>::Shared>();
            task_state->scope_state = state_;
            if (state_) {
                state_->post([task_state, fn = std::forward<F>(task)]() mutable {
                    try {
                        task_state->value = fn();
                    } catch (...) {
                        task_state->err = std::current_exception();
                        if (task_state->scope_state) {
                            task_state->scope_state->record_error(task_state->err);
                        }
                    }
                    {
                        std::lock_guard<std::mutex> lk(task_state->mu);
                        task_state->done = true;
                    }
                    task_state->cv.notify_all();
                });
            }
            return Task<R>(task_state);
        }
    }

    template <typename F>
    void defer(F&& fn) {
        if (!state_) return;
        std::lock_guard<std::mutex> lk(state_->state_mu);
        state_->defers.emplace_back(std::forward<F>(fn));
    }

    void join_all() {
        if (!state_) return;
        while (state_->active_tasks.load() > 0) {
            if (!state_->help_one_task()) {
                std::unique_lock<std::mutex> lk(state_->queue_mu);
                state_->done_cv.wait_for(lk, std::chrono::milliseconds(2), [this] {
                    return state_->active_tasks.load() == 0;
                });
            }
        }
        state_->stop_and_join();

        std::vector<std::function<void()>> defers;
        {
            std::lock_guard<std::mutex> lk(state_->state_mu);
            defers.swap(state_->defers);
        }
        while (!defers.empty()) {
            auto fn = std::move(defers.back());
            defers.pop_back();
            fn();
        }

        std::exception_ptr ep = nullptr;
        {
            std::lock_guard<std::mutex> lk(state_->state_mu);
            ep = state_->first_error;
            state_->first_error = nullptr;
        }
        if (ep) {
            std::rethrow_exception(ep);
        }
    }

private:
    std::shared_ptr<ScopeState> state_;
    bool is_owner_ = false;
};

template <typename F>
void run_scope(std::size_t workers, F&& body) {
    Scope s(workers);
    body(s);
    s.join_all();
}

// the value of `results:= async.scope(...) |s| { s.spawn || { return v } }`: every spawned task's
// value, in spawn order. Tasks are added by the one thread running the scope body, so the order is deterministic.
template <typename T>
class Results {
public:
    void add(Task<T> task) { tasks_.push_back(std::move(task)); }
    [[nodiscard]] auto take() -> std::vector<T> {
        std::vector<T> out;
        out.reserve(tasks_.size());
        for (auto& t : tasks_) out.push_back(t.join());
        tasks_.clear();
        return out;
    }

private:
    std::vector<Task<T>> tasks_;
};

} // namespace async

template <typename E>
decltype(auto) unwrap_val(E&& exp) {
    static_assert(requires { exp.has_value(); }, "cfire::unwrap_val requires an optional (T?) or fallible (T!) value");
    if constexpr (std::is_void_v<typename std::decay_t<E>::value_type>) {
        if (!exp.has_value()) {
            if constexpr (requires { exp.error().message(); }) {
                std::println(stderr, "panic: unwrap_val called on unexpected error: {}", exp.error().message());
            } else {
                std::println(stderr, "panic: unwrap_val called on empty optional (none)");
            }
            std::fflush(nullptr);
            std::abort();
        }
        return;
    } else {
        if (!exp.has_value()) {
            if constexpr (requires { exp.error().message(); }) {
                std::println(stderr, "panic: unwrap_val called on unexpected error: {}", exp.error().message());
            } else {
                std::println(stderr, "panic: unwrap_val called on empty optional (none)");
            }
            std::fflush(nullptr);
            std::abort();
        }
        return *std::forward<E>(exp);
    }
}

template <typename Exp>
auto unwrap_or_default(Exp&& exp) {
    static_assert(requires { exp.has_value(); }, "cfire::unwrap_or_default requires an optional (T?) or fallible (T!) value");
    using V = typename std::decay_t<Exp>::value_type;
    if constexpr (std::is_void_v<V>) {
        (void)exp;
        return;
    } else {
        if (exp.has_value()) return std::move(*exp);
        return V{};
    }
}

template <typename Exp, typename U>
auto unwrap_or(Exp&& exp, U&& fallback) {
    static_assert(requires { exp.has_value(); }, "cfire::unwrap_or requires an optional (T?) or fallible (T!) value");
    using V = typename std::decay_t<Exp>::value_type;
    if constexpr (requires { fallback.has_value(); }) {
        if (exp.has_value()) return std::forward<Exp>(exp);
        return std::forward<U>(fallback);
    } else if constexpr (std::is_void_v<V>) {
        (void)exp;
        return std::forward<U>(fallback);
    } else {
        if (exp.has_value()) return std::move(*exp);
        return static_cast<V>(std::forward<U>(fallback));
    }
}

template <typename T>
inline auto extract_or_error(const std::expected<T, Error>& res) -> const Error& {
    return res.error();
}

template <typename T>
struct reflect_struct {
    static constexpr std::string_view name = "";
    static constexpr std::size_t field_count = 0;
};

template <typename T>
struct reflect_enum {
    static constexpr bool is_enum = false;
    static constexpr std::string_view name = "";
    static constexpr std::size_t variant_count = 0;
};

// --- Built-in Numeric & Primitive Type Conversion Constructors (LANG-P0-01) ---
template <typename T>
concept CfireScalarCastable =
    std::is_arithmetic_v<std::remove_cvref_t<T>> ||
    std::is_same_v<std::remove_cvref_t<T>, std::uint8_t> ||
    std::is_enum_v<std::remove_cvref_t<T>> ||
    reflect_enum<std::remove_cvref_t<T>>::is_enum ||
    requires(const std::remove_cvref_t<T>& v) {
        { v.to_i32() } -> std::convertible_to<std::int32_t>;
    };

namespace detail {
// `T(x)` preserves the value or panics. Integer narrowing and sign changes that don't fit,
// and float->int that is NaN or out of range (UB in C++), panic at the caller's `.cf` location; the
// `#line` directives emitted before each statement make std::source_location report the .cf file and line.
// Widening, int->float and float->float conversions are IEEE-defined and never panic.
template <typename T>
inline constexpr bool is_char_like_v = std::is_same_v<T, char> || std::is_same_v<T, wchar_t> ||
    std::is_same_v<T, char8_t> || std::is_same_v<T, char16_t> || std::is_same_v<T, char32_t>;

// std::in_range / std::cmp_* reject character types. A `char` is a byte of a `str` (`s[i]`), so it is read
// as an unsigned 0..255 value on every platform: `u8(s[i])` never panics, and the result no longer depends
// on whether the target's `char` is signed (Apple arm64, x86) or unsigned (most other ARM targets).
template <typename T>
[[nodiscard]] constexpr auto as_comparable_int(T v) noexcept {
    using U = std::remove_cvref_t<T>;
    if constexpr (std::is_same_v<U, char>) {
        return static_cast<unsigned long long>(static_cast<unsigned char>(v));
    } else if constexpr (is_char_like_v<U>) {
        return static_cast<unsigned long long>(static_cast<std::make_unsigned_t<U>>(v));
    } else {
        return v;
    }
}

template <typename To, typename From>
[[nodiscard]] constexpr auto checked_numeric_cast(From val, const std::source_location& loc) -> To {
    using F = std::remove_cvref_t<From>;
    if constexpr (is_char_like_v<F> || is_char_like_v<To>) {
        if constexpr (is_char_like_v<F> && !is_char_like_v<To>) {
            return checked_numeric_cast<To>(as_comparable_int(val), loc);
        } else {
            return static_cast<To>(val);
        }
    } else if constexpr (std::is_enum_v<F>) {
        return checked_numeric_cast<To>(static_cast<std::underlying_type_t<F>>(val), loc);
    } else if constexpr (std::is_integral_v<To> && !std::is_same_v<To, bool> && std::is_integral_v<F> && !std::is_same_v<F, bool>) {
        if (!std::in_range<To>(val)) [[unlikely]] {
            assert_true_at(false, std::format("value {} out of range for {}-bit {} integer",
                    val, sizeof(To) * 8, std::is_signed_v<To> ? "signed" : "unsigned"),
                loc.file_name(), static_cast<int>(loc.line()), "numeric conversion out of range");
        }
        return static_cast<To>(val);
    } else if constexpr (std::is_integral_v<To> && !std::is_same_v<To, bool> && std::is_floating_point_v<F>) {
        const long double t = std::trunc(static_cast<long double>(val));
        constexpr long double lo = static_cast<long double>(std::numeric_limits<To>::min());
        // Exclusive upper bound 2^(bits-1) or 2^bits; both bounds are exact powers of two in long double.
        constexpr long double hi = std::is_signed_v<To>
            ? -lo
            : 2.0L * (static_cast<long double>(std::numeric_limits<To>::max() / 2) + 1.0L);
        if (!(t >= lo && t < hi)) [[unlikely]] {
            assert_true_at(false, std::format("value {} out of range for {}-bit {} integer",
                    val, sizeof(To) * 8, std::is_signed_v<To> ? "signed" : "unsigned"),
                loc.file_name(), static_cast<int>(loc.line()), "numeric conversion out of range");
        }
        return static_cast<To>(val);
    } else {
        return static_cast<To>(val);
    }
}
} // namespace detail

// ---: integer comparisons compare values, not bit patterns. `r < xs.len` with `r: i64 = -1` is true,
// where C++'s usual arithmetic conversions would turn `-1` into a huge unsigned value. Anything other than two
// integers of different signedness compares with the plain operator.
namespace detail {
template <typename T>
inline constexpr bool cmp_int_v = std::is_integral_v<T> && !std::is_same_v<T, bool> && !std::is_same_v<T, char> &&
                                  !std::is_same_v<T, wchar_t> && !std::is_same_v<T, char8_t> && !std::is_same_v<T, char16_t> &&
                                  !std::is_same_v<T, char32_t>;
template <typename A, typename B>
inline constexpr bool mixed_sign_v = cmp_int_v<std::remove_cvref_t<A>> && cmp_int_v<std::remove_cvref_t<B>> &&
                                     std::is_signed_v<std::remove_cvref_t<A>> != std::is_signed_v<std::remove_cvref_t<B>>;
} // namespace detail
template <typename A, typename B>
[[nodiscard]] constexpr auto cmp_lt(const A& a, const B& b) -> bool {
    if constexpr (detail::mixed_sign_v<A, B>) return std::cmp_less(a, b); else return a < b;
}
template <typename A, typename B>
[[nodiscard]] constexpr auto cmp_le(const A& a, const B& b) -> bool {
    if constexpr (detail::mixed_sign_v<A, B>) return std::cmp_less_equal(a, b); else return a <= b;
}
template <typename A, typename B>
[[nodiscard]] constexpr auto cmp_gt(const A& a, const B& b) -> bool {
    if constexpr (detail::mixed_sign_v<A, B>) return std::cmp_greater(a, b); else return a > b;
}
template <typename A, typename B>
[[nodiscard]] constexpr auto cmp_ge(const A& a, const B& b) -> bool {
    if constexpr (detail::mixed_sign_v<A, B>) return std::cmp_greater_equal(a, b); else return a >= b;
}
template <typename A, typename B>
[[nodiscard]] constexpr auto cmp_eq(const A& a, const B& b) -> bool {
    if constexpr (detail::mixed_sign_v<A, B>) return std::cmp_equal(a, b); else return a == b;
}
template <typename A, typename B>
[[nodiscard]] constexpr auto cmp_ne(const A& a, const B& b) -> bool {
    if constexpr (detail::mixed_sign_v<A, B>) return std::cmp_not_equal(a, b); else return a != b;
}

// ---: shifts. `x << n` keeps C++'s promoted result type, but a count outside
// [0, bit width) panics at the caller's .cf location (via #line) instead of being undefined behavior.
template <typename A, typename B>
[[nodiscard]] constexpr auto shl(A a, B n, std::source_location loc = std::source_location::current()) {
    if constexpr (std::is_integral_v<A> && std::is_integral_v<B>) {
        using R = decltype(+a);
        constexpr int bits = static_cast<int>(sizeof(R) * 8);
        if (std::cmp_less(n, 0) || std::cmp_greater_equal(n, bits)) [[unlikely]] {
            assert_true_at(false, std::format("shift count {} out of range for {}-bit integer", n, bits),
                loc.file_name(), static_cast<int>(loc.line()), "shift out of range");
        }
        return static_cast<R>(static_cast<std::make_unsigned_t<R>>(a) << n);  // two's-complement wrap, as in C++20
    } else {
        return a << n;
    }
}
template <typename A, typename B>
[[nodiscard]] constexpr auto shr(A a, B n, std::source_location loc = std::source_location::current()) {
    if constexpr (std::is_integral_v<A> && std::is_integral_v<B>) {
        using R = decltype(+a);
        constexpr int bits = static_cast<int>(sizeof(R) * 8);
        if (std::cmp_less(n, 0) || std::cmp_greater_equal(n, bits)) [[unlikely]] {
            assert_true_at(false, std::format("shift count {} out of range for {}-bit integer", n, bits),
                loc.file_name(), static_cast<int>(loc.line()), "shift out of range");
        }
        return static_cast<R>(static_cast<R>(a) >> n);  // arithmetic for signed, as in C++20
    } else {
        return a >> n;
    }
}
template <std::integral A, std::integral B>
[[nodiscard]] constexpr auto wrapping_shl(A a, B n) noexcept {
    using R = decltype(+a);
    constexpr unsigned bits = sizeof(R) * 8;
    return static_cast<R>(static_cast<std::make_unsigned_t<R>>(a) << (static_cast<unsigned>(n) % bits));
}
template <std::integral A, std::integral B>
[[nodiscard]] constexpr auto wrapping_shr(A a, B n) noexcept {
    using R = decltype(+a);
    constexpr unsigned bits = sizeof(R) * 8;
    return static_cast<R>(static_cast<R>(a) >> (static_cast<unsigned>(n) % bits));
}
template <std::integral A, std::integral B>
[[nodiscard]] constexpr auto checked_shl(A a, B n) noexcept -> std::optional<decltype(+a)> {
    using R = decltype(+a);
    if (std::cmp_less(n, 0) || std::cmp_greater_equal(n, sizeof(R) * 8)) return std::nullopt;
    return static_cast<R>(static_cast<std::make_unsigned_t<R>>(a) << n);
}
template <std::integral A, std::integral B>
[[nodiscard]] constexpr auto checked_shr(A a, B n) noexcept -> std::optional<decltype(+a)> {
    using R = decltype(+a);
    if (std::cmp_less(n, 0) || std::cmp_greater_equal(n, sizeof(R) * 8)) return std::nullopt;
    return static_cast<R>(static_cast<R>(a) >> n);
}

// Explicit conversions with defined behavior when the value does not fit (`x.wrapping_as[u8]()` etc.).
template <typename To, typename From>
    requires std::is_integral_v<To> && std::is_integral_v<std::remove_cvref_t<From>>
[[nodiscard]] constexpr auto wrapping_as(From val) noexcept -> To {
    return static_cast<To>(val);  // modular since C++20
}
template <typename To, typename From>
    requires std::is_arithmetic_v<To> && std::is_arithmetic_v<std::remove_cvref_t<From>>
[[nodiscard]] constexpr auto saturating_as(From val) noexcept -> To {
    using F = std::remove_cvref_t<From>;
    if constexpr (std::is_integral_v<To> && std::is_floating_point_v<F>) {
        if (std::isnan(val)) return To{0};
        const long double t = std::trunc(static_cast<long double>(val));
        if (t <= static_cast<long double>(std::numeric_limits<To>::min())) return std::numeric_limits<To>::min();
        if (t >= static_cast<long double>(std::numeric_limits<To>::max())) return std::numeric_limits<To>::max();
        return static_cast<To>(t);
    } else if constexpr (std::is_integral_v<To> && std::is_integral_v<F> && !std::is_same_v<To, bool> && !std::is_same_v<F, bool>) {
        auto v = detail::as_comparable_int(val);
        if (std::cmp_less(v, std::numeric_limits<To>::min())) return std::numeric_limits<To>::min();
        if (std::cmp_greater(v, std::numeric_limits<To>::max())) return std::numeric_limits<To>::max();
        return static_cast<To>(val);
    } else {
        return static_cast<To>(val);
    }
}
template <typename To, typename From>
    requires std::is_arithmetic_v<To> && std::is_arithmetic_v<std::remove_cvref_t<From>>
[[nodiscard]] constexpr auto try_as(From val) noexcept -> std::optional<To> {
    using F = std::remove_cvref_t<From>;
    if constexpr (std::is_integral_v<To> && std::is_integral_v<F> && !std::is_same_v<To, bool> && !std::is_same_v<F, bool> &&
                  !detail::is_char_like_v<To>) {
        if (!std::in_range<To>(detail::as_comparable_int(val))) return std::nullopt;
    } else if constexpr (std::is_integral_v<To> && std::is_floating_point_v<F>) {
        const long double t = std::trunc(static_cast<long double>(val));
        constexpr long double lo = static_cast<long double>(std::numeric_limits<To>::min());
        constexpr long double hi = std::is_signed_v<To>
            ? -lo
            : 2.0L * (static_cast<long double>(std::numeric_limits<To>::max() / 2) + 1.0L);
        if (!(t >= lo && t < hi) || t != static_cast<long double>(val)) return std::nullopt;
    }
    return static_cast<To>(val);
}

#define CFIRE_CHECKED_SCALAR_CTOR(NAME, TYPE)                                                   \
    template <CfireScalarCastable T>                                                            \
    [[nodiscard]] constexpr auto NAME(T val, std::source_location loc = std::source_location::current()) -> TYPE { \
        return detail::checked_numeric_cast<TYPE>(val, loc);                                   \
    }                                                                                           \
    [[nodiscard]] constexpr auto NAME(Char ch, std::source_location loc = std::source_location::current()) -> TYPE { \
        return detail::checked_numeric_cast<TYPE>(ch.value, loc);                               \
    }
CFIRE_CHECKED_SCALAR_CTOR(i8, std::int8_t)
CFIRE_CHECKED_SCALAR_CTOR(i16, std::int16_t)
CFIRE_CHECKED_SCALAR_CTOR(i32, std::int32_t)
CFIRE_CHECKED_SCALAR_CTOR(i64, std::int64_t)
CFIRE_CHECKED_SCALAR_CTOR(u8, std::uint8_t)
CFIRE_CHECKED_SCALAR_CTOR(u16, std::uint16_t)
CFIRE_CHECKED_SCALAR_CTOR(u32, std::uint32_t)
CFIRE_CHECKED_SCALAR_CTOR(u64, std::uint64_t)
CFIRE_CHECKED_SCALAR_CTOR(usize, std::size_t)
CFIRE_CHECKED_SCALAR_CTOR(isize, std::ptrdiff_t)
#undef CFIRE_CHECKED_SCALAR_CTOR

template <CfireScalarCastable T>
[[nodiscard]] constexpr auto byte(T val, std::source_location loc = std::source_location::current()) -> std::uint8_t {
    return static_cast<std::uint8_t>(detail::checked_numeric_cast<std::uint8_t>(val, loc));
}
[[nodiscard]] constexpr auto byte(Char ch, std::source_location loc = std::source_location::current()) -> std::uint8_t {
    return static_cast<std::uint8_t>(detail::checked_numeric_cast<std::uint8_t>(ch.value, loc));
}
template <CfireScalarCastable T>
[[nodiscard]] constexpr auto f32(T val) noexcept -> float {
    return static_cast<float>(val);
}
template <CfireScalarCastable T>
[[nodiscard]] constexpr auto f64(T val) noexcept -> double {
    return static_cast<double>(val);
}
template <CfireScalarCastable T>
[[nodiscard]] constexpr auto bool_(T val) noexcept -> bool {
    return static_cast<bool>(val);
}

// --- Bitwise Operator Overloads for Imported Vendor/C Enums (LANG-P1-03) ---
namespace enum_operators {

template <typename E>
concept CfireIsEnum = std::is_enum_v<E>;

template <CfireIsEnum E>
[[nodiscard]] constexpr auto operator|(E a, E b) noexcept -> E {
    using U = std::underlying_type_t<E>;
    return static_cast<E>(static_cast<U>(a) | static_cast<U>(b));
}
template <CfireIsEnum E>
[[nodiscard]] constexpr auto operator&(E a, E b) noexcept -> E {
    using U = std::underlying_type_t<E>;
    return static_cast<E>(static_cast<U>(a) & static_cast<U>(b));
}
template <CfireIsEnum E>
[[nodiscard]] constexpr auto operator^(E a, E b) noexcept -> E {
    using U = std::underlying_type_t<E>;
    return static_cast<E>(static_cast<U>(a) ^ static_cast<U>(b));
}
// only scoped enums (always a fixed underlying type) map `~E -> E`. For unscoped C enums
// the complement lies outside the enum's value range (UB on the cast), so they use the built-in `~`,
// which yields the integer; `flags &= ~FLAG` then goes through the mixed enum/integer operators below.
template <CfireIsEnum E>
    requires std::is_scoped_enum_v<E>
[[nodiscard]] constexpr auto operator~(E a) noexcept -> E {
    using U = std::underlying_type_t<E>;
    return static_cast<E>(~static_cast<U>(a));
}
template <CfireIsEnum E>
constexpr auto operator|=(E& a, E b) noexcept -> E& {
    a = a | b;
    return a;
}
template <CfireIsEnum E>
constexpr auto operator&=(E& a, E b) noexcept -> E& {
    a = a & b;
    return a;
}
template <CfireIsEnum E>
constexpr auto operator^=(E& a, E b) noexcept -> E& {
    a = a ^ b;
    return a;
}

// Mixed Enum & Integral Bitwise Operations
template <CfireIsEnum E, std::integral I>
[[nodiscard]] constexpr auto operator|(E a, I b) noexcept -> E {
    using U = std::underlying_type_t<E>;
    return static_cast<E>(static_cast<U>(a) | static_cast<U>(b));
}
template <CfireIsEnum E, std::integral I>
[[nodiscard]] constexpr auto operator|(I a, E b) noexcept -> E {
    using U = std::underlying_type_t<E>;
    return static_cast<E>(static_cast<U>(a) | static_cast<U>(b));
}
template <CfireIsEnum E, std::integral I>
[[nodiscard]] constexpr auto operator&(E a, I b) noexcept -> E {
    using U = std::underlying_type_t<E>;
    return static_cast<E>(static_cast<U>(a) & static_cast<U>(b));
}
template <CfireIsEnum E, std::integral I>
[[nodiscard]] constexpr auto operator&(I a, E b) noexcept -> E {
    using U = std::underlying_type_t<E>;
    return static_cast<E>(static_cast<U>(a) & static_cast<U>(b));
}
template <CfireIsEnum E, std::integral I>
constexpr auto operator|=(E& a, I b) noexcept -> E& {
    using U = std::underlying_type_t<E>;
    a = static_cast<E>(static_cast<U>(a) | static_cast<U>(b));
    return a;
}
template <CfireIsEnum E, std::integral I>
constexpr auto operator&=(E& a, I b) noexcept -> E& {
    using U = std::underlying_type_t<E>;
    a = static_cast<E>(static_cast<U>(a) & static_cast<U>(b));
    return a;
}

} // namespace enum_operators

namespace constraints {
template <typename T>
concept Comparable = requires(const T& a, const T& b) {
    { a == b } -> std::convertible_to<bool>;
    { a != b } -> std::convertible_to<bool>;
};

template <typename T>
concept Ordered = Comparable<T> && !std::is_same_v<std::remove_cvref_t<T>, bool> && requires(const T& a, const T& b) {
    { a < b } -> std::convertible_to<bool>;
    { a <= b } -> std::convertible_to<bool>;
    { a > b } -> std::convertible_to<bool>;
    { a >= b } -> std::convertible_to<bool>;
};

template <typename T>
concept Numeric = std::is_arithmetic_v<std::remove_cvref_t<T>> && !std::is_same_v<std::remove_cvref_t<T>, bool>;

template <typename T>
concept Integer = std::is_integral_v<std::remove_cvref_t<T>> && !std::is_same_v<std::remove_cvref_t<T>, bool>;
} // namespace constraints

} // namespace cfire

template <typename T>
[[nodiscard]] inline auto str(const T& val) -> std::string {
    return cfire::str_ctor(val);
}
using cfire::i8;
using cfire::i16;
using cfire::i32;
using cfire::i64;
using cfire::u8;
#if !defined(_WIN32)
using cfire::byte;
#endif
using cfire::u16;
using cfire::u32;
using cfire::u64;
using cfire::usize;
using cfire::isize;
using cfire::f32;
using cfire::f64;
using cfire::bool_;

using namespace cfire::enum_operators;

// --- Formatter specialization for Enums (enables std::print / std::println) ---
template <cfire::enum_operators::CfireIsEnum E, typename CharT>
struct std::formatter<E, CharT> : std::formatter<std::underlying_type_t<E>, CharT> {
    template <typename FormatContext>
    auto format(E e, FormatContext& ctx) const {
        return std::formatter<std::underlying_type_t<E>, CharT>::format(
            static_cast<std::underlying_type_t<E>>(e), ctx);
    }
};

// --- Formatter specialization for cfire::Error ---
template <typename CharT>
struct std::formatter<cfire::Error, CharT> : std::formatter<std::string, CharT> {
    template <typename FormatContext>
    auto format(const cfire::Error& e, FormatContext& ctx) const {
        return std::formatter<std::string, CharT>::format(e.message(), ctx);
    }
};

namespace cfire::detail {
#if defined(__cpp_lib_format_ranges)
template <typename T>
concept FormatWritable = std::formattable<std::remove_cvref_t<T>, char>;
#else
template <typename T>
concept FormatWritable = std::default_initializable<std::formatter<std::remove_cvref_t<T>, char>> &&
    requires(const std::remove_cvref_t<T>& v, std::format_context& ctx) {
        std::formatter<std::remove_cvref_t<T>, char>{}.format(v, ctx);
    };
#endif

template <typename T> struct is_std_expected : std::false_type {};
template <typename T, typename E> struct is_std_expected<std::expected<T, E>> : std::true_type {};
template <typename T> struct is_std_vector : std::false_type {};
template <typename T, typename A> struct is_std_vector<std::vector<T, A>> : std::true_type {};
template <typename T> struct is_std_array : std::false_type {};
template <typename T, std::size_t N> struct is_std_array<std::array<T, N>> : std::true_type {};
template <typename T> struct is_std_tuple : std::false_type {};
template <typename... Ts> struct is_std_tuple<std::tuple<Ts...>> : std::true_type {};

template <typename T, typename OutIt>
inline auto format_value_to(OutIt out, const T& v) -> OutIt;
} // namespace cfire::detail

// --- Formatter specialization for cfire::MapEntry<K, V> ---
template <typename K, typename V>
struct std::formatter<cfire::MapEntry<K, V>, char> {
    constexpr auto parse(std::format_parse_context& ctx) {
        auto it = ctx.begin();
        if (it != ctx.end() && *it != '}') throw std::format_error("invalid format spec");
        return it;
    }
    template <typename FormatContext>
    auto format(const cfire::MapEntry<K, V>& e, FormatContext& ctx) const {
        auto out = ctx.out();
        out = cfire::detail::format_value_to(std::move(out), e.key);
        out = std::format_to(std::move(out), ": ");
        return cfire::detail::format_value_to(std::move(out), e.value);
    }
};

namespace cfire::detail {
template <typename T, typename OutIt>
inline auto format_value_to(OutIt out, const T& v) -> OutIt {
    using D = std::remove_cvref_t<T>;
    if constexpr (is_std_optional<D>::value) {
        if (!v.has_value()) return std::format_to(std::move(out), "none");
        out = std::format_to(std::move(out), "some(");
        out = format_value_to(std::move(out), *v);
        return std::format_to(std::move(out), ")");
    } else if constexpr (is_std_expected<D>::value) {
        if (!v.has_value()) {
            return std::format_to(std::move(out), "err({})", v.error().message());
        }
        if constexpr (std::is_void_v<typename D::value_type>) {
            return std::format_to(std::move(out), "ok()");
        } else {
            out = std::format_to(std::move(out), "ok(");
            out = format_value_to(std::move(out), *v);
            return std::format_to(std::move(out), ")");
        }
    } else if constexpr (is_std_vector<D>::value || is_std_array<D>::value) {
        out = std::format_to(std::move(out), "[");
        bool first = true;
        for (const auto& elem : v) {
            if (!first) out = std::format_to(std::move(out), ", ");
            first = false;
            out = format_value_to(std::move(out), elem);
        }
        return std::format_to(std::move(out), "]");
    } else if constexpr (is_std_tuple<D>::value) {
        out = std::format_to(std::move(out), "(");
        std::size_t idx = 0;
        std::apply([&](const auto&... elems) {
            (([&] {
                if (idx++ > 0) out = std::format_to(std::move(out), ", ");
                out = format_value_to(std::move(out), elems);
            }()), ...);
        }, v);
        return std::format_to(std::move(out), ")");
    } else if constexpr (FormatWritable<T>) {
        if constexpr (std::is_same_v<std::remove_cvref_t<OutIt>, std::format_context::iterator>) {
            return std::format_to(std::move(out), "{}", v);
        } else {
            std::string tmp = std::format("{}", v);
            for (char ch : tmp) *out++ = ch;
            return out;
        }
    } else {
        return std::format_to(std::move(out), "<...>");
    }
}

template <typename T, typename OutIt>
inline auto format_range_elem_to(OutIt out, const T& v) -> OutIt {
    using D = std::decay_t<T>;
    if constexpr (std::is_same_v<D, std::string> || std::is_same_v<D, std::string_view> ||
                  std::is_same_v<D, cfire::str_ref> || std::is_same_v<D, const char*> ||
                  std::is_same_v<D, char*> ||
                  std::is_base_of_v<std::formatter<std::string_view, char>, std::formatter<D, char>> ||
                  std::is_base_of_v<std::formatter<std::string, char>, std::formatter<D, char>>) {
        std::string tmp;
        std::string_view sv;
        if constexpr (std::is_same_v<D, std::string> || std::is_same_v<D, std::string_view> ||
                      std::is_same_v<D, cfire::str_ref>) {
            sv = std::string_view(v);
        } else if constexpr (std::is_pointer_v<D>) {
            sv = v ? std::string_view(v) : std::string_view{};
        } else {
            tmp = std::format("{}", v);
            sv = tmp;
        }
        *out++ = '"';
        for (char c : sv) {
            if (c == '"' || c == '\\') *out++ = '\\';
            *out++ = c;
        }
        *out++ = '"';
        return out;
    } else if constexpr (std::is_same_v<D, char>) {
        *out++ = '\'';
        if (v == '\'' || v == '\\') *out++ = '\\';
        *out++ = v;
        *out++ = '\'';
        return out;
    } else if constexpr (is_std_vector<D>::value || is_std_array<D>::value || cfire::is_span_like<D>::value) {
        *out++ = '[';
        bool first = true;
        for (auto&& elem : v) {
            if (!first) { *out++ = ','; *out++ = ' '; }
            first = false;
            if constexpr (std::is_same_v<typename D::value_type, bool>) {
                bool b = elem;
                out = format_range_elem_to(std::move(out), b);
            } else {
                out = format_range_elem_to(std::move(out), elem);
            }
        }
        *out++ = ']';
        return out;
    } else if constexpr (is_std_tuple<D>::value) {
        *out++ = '(';
        std::size_t idx = 0;
        std::apply([&](const auto&... elems) {
            (([&] {
                if (idx++ > 0) { *out++ = ','; *out++ = ' '; }
                out = format_range_elem_to(std::move(out), elems);
            }()), ...);
        }, v);
        *out++ = ')';
        return out;
    } else {
        return format_value_to(std::move(out), v);
    }
}
} // namespace cfire::detail

#if !defined(__cpp_lib_format_ranges)
template <typename T, typename Alloc>
struct std::formatter<std::vector<T, Alloc>, char> {
    constexpr auto parse(std::format_parse_context& ctx) {
        auto it = ctx.begin();
        if (it != ctx.end() && *it != '}') throw std::format_error("invalid format spec");
        return it;
    }
    template <typename FormatContext>
    auto format(const std::vector<T, Alloc>& v, FormatContext& ctx) const {
        auto out = ctx.out();
        *out++ = '[';
        bool first = true;
        for (auto&& item : v) {
            if (!first) out = std::format_to(std::move(out), ", ");
            first = false;
            if constexpr (std::is_same_v<T, bool>) {
                bool b = item;
                out = cfire::detail::format_range_elem_to(std::move(out), b);
            } else {
                out = cfire::detail::format_range_elem_to(std::move(out), item);
            }
        }
        *out++ = ']';
        return out;
    }
};

template <typename T, std::size_t N>
struct std::formatter<std::array<T, N>, char> {
    constexpr auto parse(std::format_parse_context& ctx) {
        auto it = ctx.begin();
        if (it != ctx.end() && *it != '}') throw std::format_error("invalid format spec");
        return it;
    }
    template <typename FormatContext>
    auto format(const std::array<T, N>& a, FormatContext& ctx) const {
        auto out = ctx.out();
        *out++ = '[';
        bool first = true;
        for (const auto& item : a) {
            if (!first) out = std::format_to(std::move(out), ", ");
            first = false;
            out = cfire::detail::format_range_elem_to(std::move(out), item);
        }
        *out++ = ']';
        return out;
    }
};

template <typename T, std::size_t Extent>
struct std::formatter<std::span<T, Extent>, char> {
    constexpr auto parse(std::format_parse_context& ctx) {
        auto it = ctx.begin();
        if (it != ctx.end() && *it != '}') throw std::format_error("invalid format spec");
        return it;
    }
    template <typename FormatContext>
    auto format(std::span<T, Extent> sp, FormatContext& ctx) const {
        auto out = ctx.out();
        *out++ = '[';
        bool first = true;
        for (const auto& item : sp) {
            if (!first) out = std::format_to(std::move(out), ", ");
            first = false;
            out = cfire::detail::format_range_elem_to(std::move(out), item);
        }
        *out++ = ']';
        return out;
    }
};

template <typename... Ts>
struct std::formatter<std::tuple<Ts...>, char> {
    constexpr auto parse(std::format_parse_context& ctx) {
        auto it = ctx.begin();
        if (it != ctx.end() && *it != '}') throw std::format_error("invalid format spec");
        return it;
    }
    template <typename FormatContext>
    auto format(const std::tuple<Ts...>& tup, FormatContext& ctx) const {
        auto out = ctx.out();
        *out++ = '(';
        std::size_t idx = 0;
        std::apply([&](const auto&... elems) {
            (([&] {
                if (idx++ > 0) out = std::format_to(std::move(out), ", ");
                out = cfire::detail::format_range_elem_to(std::move(out), elems);
            }()), ...);
        }, tup);
        *out++ = ')';
        return out;
    }
};

template <typename T1, typename T2>
struct std::formatter<std::pair<T1, T2>, char> {
    constexpr auto parse(std::format_parse_context& ctx) {
        auto it = ctx.begin();
        if (it != ctx.end() && *it != '}') throw std::format_error("invalid format spec");
        return it;
    }
    template <typename FormatContext>
    auto format(const std::pair<T1, T2>& p, FormatContext& ctx) const {
        auto out = ctx.out();
        *out++ = '(';
        out = cfire::detail::format_range_elem_to(std::move(out), p.first);
        out = std::format_to(std::move(out), ", ");
        out = cfire::detail::format_range_elem_to(std::move(out), p.second);
        *out++ = ')';
        return out;
    }
};

template <typename T>
struct std::formatter<cfire::slice_ref<T>, char> : std::formatter<std::vector<T>, char> {
    template <typename FormatContext>
    auto format(const cfire::slice_ref<T>& s, FormatContext& ctx) const { return std::formatter<std::vector<T>, char>::format(s.to_vector(), ctx); }
};
#endif

#if defined(__GLIBCXX__)
namespace cfire::detail {
// Force GNU libstdc++'s <format> string sink virtuals (_Seq_sink::_M_bump, _M_reserve, _M_overflow)
// to be instantiated in any PCH built from cfire_prelude.hpp so consuming TUs with custom formatters link.
inline auto instantiate_libstdcxx_format_sinks_(double d, cfire::str_ref s) -> std::string {
    return std::format("{:.2f} {:>4}", d, s);
}
} // namespace cfire::detail
#endif

// --- Monadic `try` Propagation Macros (Statement-Expression / Early Return) ---
#define CFIRE_CONCAT_INNER(a, b) a##b
#define CFIRE_CONCAT(a, b) CFIRE_CONCAT_INNER(a, b)

#define CFIRE_TRY_ASSIGN(lhs, expr)                                      \
    auto CFIRE_CONCAT(_cf_try_, __LINE__) = (expr);                      \
    if (!CFIRE_CONCAT(_cf_try_, __LINE__).has_value()) {                 \
        return std::unexpected(std::move(CFIRE_CONCAT(_cf_try_, __LINE__).error())); \
    }                                                                    \
    lhs = std::move(*CFIRE_CONCAT(_cf_try_, __LINE__))

#define CFIRE_TRY_ASSIGN_AT(lhs, expr, err_file, err_line, err_fn)       \
    auto CFIRE_CONCAT(_cf_try_, __LINE__) = (expr);                      \
    if (!CFIRE_CONCAT(_cf_try_, __LINE__).has_value()) {                 \
        return cfire::detail::push_error_frame_unexp(                    \
            std::unexpected(std::move(CFIRE_CONCAT(_cf_try_, __LINE__).error())), \
            err_file, err_line, err_fn);                                 \
    }                                                                    \
    lhs = std::move(*CFIRE_CONCAT(_cf_try_, __LINE__))

#define CFIRE_TRY(expr)                                                  \
    do {                                                                 \
        auto CFIRE_CONCAT(_cf_try_v_, __LINE__) = (expr);                \
        if (!CFIRE_CONCAT(_cf_try_v_, __LINE__).has_value()) {           \
            return std::unexpected(std::move(CFIRE_CONCAT(_cf_try_v_, __LINE__).error())); \
        }                                                                \
    } while (0)
