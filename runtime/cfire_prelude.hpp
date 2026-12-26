#pragma once
// cfire_prelude.hpp — Zero-overhead C++23 Runtime Prelude for cfire (.cf)
// CFIRE_RUNTIME_VERSION: 0.15.12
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
#include <cerrno>
#include <charconv>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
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
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <source_location>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "cfire_abi.h"
#include "detail/cfire_fmt.hpp"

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
    template <typename P>
        requires requires(const P& p) { p.lexically_normal(); }
    operator P() const { return P(std::string_view(*this)); }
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
struct cfire::rt_fmt::Writer<cfire::str_ref> {
    static constexpr bool enabled = true;
    static constexpr bool quote_in_range = true;
    static void write(cfire::rt_fmt::Buf& b, const cfire::str_ref& s) {
        b.lit(std::string_view(s));
    }
    static void write_spec(cfire::rt_fmt::Buf& b, const cfire::str_ref& s, const cfire::rt_fmt::Spec& sp) {
        cfire::rt_fmt::detail::write_str_view_spec(b, std::string_view(s), sp);
    }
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
struct cfire::rt_fmt::Writer<cfire::Char> {
    static constexpr bool enabled = true;
    static constexpr bool quote_in_range = true;
    static void write(cfire::rt_fmt::Buf& b, cfire::Char c) {
        char buf[4];
        const std::size_t n = cfire::utf8::encode(c.value, buf);
        b.lit(std::string_view(buf, n));
    }
    static void write_spec(cfire::rt_fmt::Buf& b, cfire::Char c, const cfire::rt_fmt::Spec& sp) {
        char buf[4];
        const std::size_t n = cfire::utf8::encode(c.value, buf);
        cfire::rt_fmt::detail::write_str_view_spec(b, std::string_view(buf, n), sp);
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
template <typename T>
struct cfire::rt_fmt::is_seq_like<cfire::slice_ref<T>> : std::true_type {};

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

inline void assert_true_at(bool cond, std::string_view msg, std::string_view file, int line, std::string_view expr_text);

[[noreturn]] inline void panic(std::string_view msg, std::string_view file = "", int line = 0);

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

using AssertFailHookFn = void(*)(std::string_view collapsed_file, int line, std::string_view expr_text, std::string_view msg);
inline AssertFailHookFn g_test_assert_fail_hook = nullptr;

using DumpBacktraceFn = bool(*)(int fd, bool check_stack_overflow, bool is_test_crash, void* win_ep) noexcept;
inline DumpBacktraceFn g_dump_backtrace_hook = nullptr;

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
        rt_fmt::Buf{}.lit("Error: ").lit(err.message()).println(stderr);
    } else {
        rt_fmt::Buf{}.lit("Error: ").lit(err.trace()).println(stderr);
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
inline void runtime_println(std::string_view fmt, const Args&... args) {
    rt_fmt::Buf b;
    if constexpr (sizeof...(Args) == 0) {
        rt_fmt::vformat_to(b, fmt, {});
    } else {
        const std::array<rt_fmt::DynArg, sizeof...(Args)> dargs{rt_fmt::make_dyn_arg(args)...};
        rt_fmt::vformat_to(b, fmt, dargs);
    }
    b.println(stdout);
}

template <typename... Args>
inline void runtime_println(std::FILE* stream, std::string_view fmt, const Args&... args) {
    rt_fmt::Buf b;
    if constexpr (sizeof...(Args) == 0) {
        rt_fmt::vformat_to(b, fmt, {});
    } else {
        const std::array<rt_fmt::DynArg, sizeof...(Args)> dargs{rt_fmt::make_dyn_arg(args)...};
        rt_fmt::vformat_to(b, fmt, dargs);
    }
    b.println(stream);
}

template <typename... Args>
inline void runtime_print(std::string_view fmt, const Args&... args) {
    rt_fmt::Buf b;
    if constexpr (sizeof...(Args) == 0) {
        rt_fmt::vformat_to(b, fmt, {});
    } else {
        const std::array<rt_fmt::DynArg, sizeof...(Args)> dargs{rt_fmt::make_dyn_arg(args)...};
        rt_fmt::vformat_to(b, fmt, dargs);
    }
    b.print(stdout);
}

template <typename... Args>
inline void runtime_print(std::FILE* stream, std::string_view fmt, const Args&... args) {
    rt_fmt::Buf b;
    if constexpr (sizeof...(Args) == 0) {
        rt_fmt::vformat_to(b, fmt, {});
    } else {
        const std::array<rt_fmt::DynArg, sizeof...(Args)> dargs{rt_fmt::make_dyn_arg(args)...};
        rt_fmt::vformat_to(b, fmt, dargs);
    }
    b.print(stream);
}

template <typename... Args>
[[nodiscard]] inline auto runtime_format(std::string_view fmt, const Args&... args) -> std::string {
    return rt_fmt::vformat_str(fmt, args...);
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
        assert_true_at(false, rt_fmt::Buf{}.lit("make: negative slice length ").val(len).str(), loc.file_name(), static_cast<int>(loc.line()), "negative slice length");
    }
    return std::vector<T>(static_cast<std::size_t>(len));
}
template <typename T, std::integral L, std::integral C>
[[nodiscard]] inline auto make_slice(L len, C cap, const std::source_location& loc = std::source_location::current()) -> std::vector<T> {
    if (std::cmp_less(len, 0) || std::cmp_less(cap, len)) [[unlikely]] {
        assert_true_at(false, rt_fmt::Buf{}.lit("make: invalid slice length ").val(len).lit(" / capacity ").val(cap).str(), loc.file_name(), static_cast<int>(loc.line()), "invalid slice capacity");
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
        assert_true_at(false, rt_fmt::Buf{}.lit("slice range ").val(a).lit("..").val(b).lit(" out of bounds for length ").val(len).str(),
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
            for_slice ? rt_fmt::Buf{}.lit("negative slice bound ").val(cp_idx).lit(" out of bounds").str()
                      : rt_fmt::Buf{}.lit("negative index ").val(cp_idx).lit(" out of bounds").str(),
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
            for_slice ? rt_fmt::Buf{}.lit("slice bound ").val(cp_idx).lit(" out of bounds for length ").val(clen).str()
                      : rt_fmt::Buf{}.lit("index ").val(cp_idx).lit(" out of bounds for length ").val(clen).str(),
            file, line, for_slice ? "slice range out of bounds" : "index out of bounds");
    }
    return i;
}

[[nodiscard]] inline auto nth_char_span(std::string_view s, std::int64_t idx,
                                        std::string_view file, int line) -> std::pair<std::size_t, std::size_t> {
    const std::size_t start = nth_boundary(s, idx, file, line, false);
    if (start >= s.size()) [[unlikely]] {
        const auto clen = count_chars(s);
        assert_true_at(false, rt_fmt::Buf{}.lit("index ").val(idx).lit(" out of bounds for length ").val(clen).str(),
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
        assert_true_at(false, rt_fmt::Buf{}.lit("index ").val(idx).lit(" out of bounds for length ").val(clen).str(),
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
        assert_true_at(false, rt_fmt::Buf{}.lit("slice range ").val(start).lit("..").val(end).lit(" out of bounds").str(),
            loc.file_name(), static_cast<int>(loc.line()), "slice range out of bounds");
    }
    const auto s_cp = static_cast<std::int64_t>(start);
    const auto e_cp = static_cast<std::int64_t>(end);
    if (utf8::is_ascii(sv)) {
        const auto u_s = static_cast<std::size_t>(s_cp);
        const auto u_e = static_cast<std::size_t>(e_cp);
        if (u_e > sv.size()) [[unlikely]] {
            assert_true_at(false, rt_fmt::Buf{}.lit("slice range ").val(s_cp).lit("..").val(e_cp).lit(" out of bounds for length ").val(sv.size()).str(),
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
        assert_true_at(false, rt_fmt::Buf{}.lit("negative slice bound ").val(start).lit(" out of bounds").str(),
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
template <typename T>
[[nodiscard]] inline auto format_assert_val(const T& v) -> std::string {
    using Decayed = std::decay_t<T>;
    if constexpr (std::is_same_v<Decayed, std::string> ||
                  std::is_same_v<Decayed, std::string_view> ||
                  std::is_same_v<Decayed, cfire::str_ref> ||
                  std::is_same_v<Decayed, const char*> ||
                  std::is_same_v<Decayed, char*>) {
        return rt_fmt::Buf{}.push('"').val(v).push('"').str();
    } else if constexpr (std::is_same_v<Decayed, bool>) {
        return v ? "true" : "false";
    } else if constexpr (rt_fmt::is_formattable_v<Decayed>) {
        return rt_fmt::to_str(v);
    } else {
        return "<unformattable>";
    }
}

template <typename E>
[[nodiscard]] inline auto format_assert_val(const std::vector<E>& v) -> std::string {
    std::string out = "[";
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (i > 0) out += ", ";
        out += format_assert_val(v[i]);
    }
    out += "]";
    return out;
}
} // namespace detail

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
        if (cfire::detail::g_test_assert_fail_hook) {
            cfire::detail::g_test_assert_fail_hook(collapsed_file, line, expr_text, msg);
        }
        if (!collapsed_file.empty() && line > 0) {
            cfire::rt_fmt::Buf{}.lit(collapsed_file).push(':').val(line).lit(": panic: assertion failed: ").lit(expr_text).lit(" (").lit(msg).push(')').println(stderr);
        } else {
            cfire::rt_fmt::Buf{}.lit("panic: ").lit(msg).println(stderr);
        }
        if (cfire::detail::g_dump_backtrace_hook) {
            (void)cfire::detail::g_dump_backtrace_hook(2, false, false, nullptr);
        }
        std::fflush(nullptr);
        std::abort();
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
        std::string detail = cfire::rt_fmt::Buf{}
            .lit(msg)
            .lit(" [left: ").lit(cfire::detail::format_assert_val(lhs))
            .lit(", right: ").lit(cfire::detail::format_assert_val(rhs))
            .push(']').str();
        std::string full_expr = expr_text.empty()
            ? cfire::rt_fmt::Buf{}.lit("left ").lit(op_str).lit(" right").str()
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

[[noreturn]] inline void panic(std::string_view msg, std::string_view file, int line) {
    assert_true_at(false, msg, file, line, "panic");
    std::fflush(nullptr);
    std::abort();
}

inline void assert_true(bool cond, std::string_view msg = "assertion failed") {
    assert_true_at(cond, msg, "", 0, "");
}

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
            assert_true_at(false, rt_fmt::Buf{}.lit("negative index ").val(idx).lit(" out of bounds").str(), file, line, "index out of bounds");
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
            assert_true_at(false, rt_fmt::Buf{}.lit("negative index ").val(idx).lit(" out of bounds").str(), file, line, "index out of bounds");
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
                rt_fmt::Buf{}.lit("negative index ").val(idx).lit(" out of bounds for length ").val(c.size()).str(),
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
            rt_fmt::Buf{}.lit("index ").val(u_idx).lit(" out of bounds for length ").val(c.size()).str(),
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
[[nodiscard]] inline auto c_str(const char* s CFIRE_LIFETIMEBOUND) noexcept -> const char* {
    return s;
}
[[nodiscard]] inline auto c_str(std::string_view sv) noexcept -> CStrViewHolder {
    return CStrViewHolder(sv);
}
[[nodiscard]] inline auto c_arg(const std::string& s CFIRE_LIFETIMEBOUND) noexcept -> const char* {
    return s.c_str();
}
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
              !requires(const std::remove_cvref_t<T>& p) { p.lexically_normal(); } &&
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
            return make_error(rt_fmt::Buf{}.lit("invalid UTF-8 byte sequence at offset ").val(prev).str());
        }
    }
    return std::string(sv);
}

[[nodiscard]] inline auto str_from_bytes_unchecked(std::span<const std::uint8_t> sp) -> std::string {
    if (sp.empty()) return {};
    return std::string(reinterpret_cast<const char*>(sp.data()), sp.size());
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
        return rt_fmt::to_str(val);
    }
}

[[nodiscard]] inline auto cstr_to_string(const char* p) -> std::string {
    return p ? std::string(p) : std::string{};
}

// --- High-Performance Zero-Allocation Exception-Free Integer Parsing (<charconv>) ---
namespace detail {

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
        return cfire::make_error(rt_fmt::Buf{}.lit("cannot parse empty string as ").lit(type_name).str());
    }
    T val{};
    auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), val);
    if (ec == std::errc{} && ptr == sv.data() + sv.size()) {
        return val;
    }
    if (ec == std::errc::result_out_of_range) {
        return cfire::make_error(rt_fmt::Buf{}.lit(type_name).lit(" value out of range: '").lit(sv).push('\'').str());
    }
    return cfire::make_error(rt_fmt::Buf{}.lit("invalid ").lit(type_name).lit(": '").lit(sv).push('\'').str());
}

template <typename T>
[[nodiscard]] inline auto parse_float(std::string_view sv, std::string_view type_name = cfire_scalar_type_name<T>()) -> std::expected<T, cfire::Error> {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) sv.remove_prefix(1);
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) sv.remove_suffix(1);
    if (sv.empty()) {
        return cfire::make_error(rt_fmt::Buf{}.lit("cannot parse empty string as ").lit(type_name).str());
    }
    std::string tmp(sv);
    char* end_ptr = nullptr;
    errno = 0;
    double d = std::strtod(tmp.c_str(), &end_ptr);
    if (end_ptr != tmp.c_str() + tmp.size()) {
        return cfire::make_error(rt_fmt::Buf{}.lit("invalid ").lit(type_name).lit(": '").lit(sv).push('\'').str());
    }
    T out = static_cast<T>(d);
    if (errno == ERANGE || (std::isfinite(d) && !std::isfinite(out))) {
        return cfire::make_error(rt_fmt::Buf{}.lit(type_name).lit(" value out of range: '").lit(sv).push('\'').str());
    }
    return out;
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

template <typename E>
decltype(auto) unwrap_val(E&& exp) {
    static_assert(requires { exp.has_value(); }, "cfire::unwrap_val requires an optional (T?) or fallible (T!) value");
    if constexpr (std::is_void_v<typename std::decay_t<E>::value_type>) {
        if (!exp.has_value()) {
            if constexpr (requires { exp.error().message(); }) {
                rt_fmt::Buf{}.lit("panic: unwrap_val called on unexpected error: ").lit(exp.error().message()).println(stderr);
            } else {
                rt_fmt::println_lit("panic: unwrap_val called on empty optional (none)", stderr);
            }
            std::fflush(nullptr);
            std::abort();
        }
        return;
    } else {
        if (!exp.has_value()) {
            if constexpr (requires { exp.error().message(); }) {
                rt_fmt::Buf{}.lit("panic: unwrap_val called on unexpected error: ").lit(exp.error().message()).println(stderr);
            } else {
                rt_fmt::println_lit("panic: unwrap_val called on empty optional (none)", stderr);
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
            assert_true_at(false,
                rt_fmt::Buf{}.lit("value ").val(val).lit(" out of range for ").val(sizeof(To) * 8)
                    .lit("-bit ").lit(std::is_signed_v<To> ? "signed" : "unsigned").lit(" integer").str(),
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
            assert_true_at(false,
                rt_fmt::Buf{}.lit("value ").val(val).lit(" out of range for ").val(sizeof(To) * 8)
                    .lit("-bit ").lit(std::is_signed_v<To> ? "signed" : "unsigned").lit(" integer").str(),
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
            assert_true_at(false, rt_fmt::Buf{}.lit("shift count ").val(n).lit(" out of range for ").val(bits).lit("-bit integer").str(),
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
            assert_true_at(false, rt_fmt::Buf{}.lit("shift count ").val(n).lit(" out of range for ").val(bits).lit("-bit integer").str(),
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

template <typename T>
concept Float = std::floating_point<std::remove_cvref_t<T>>;

template <typename T>
concept Equatable = Comparable<T>;

template <typename T>
concept Hashable = Equatable<T> && cfire::detail::key_hashable<std::remove_cvref_t<T>>;

template <typename T>
concept Formattable = requires(cfire::rt_fmt::Buf& b, const T& v) {
    cfire::rt_fmt::write_value(b, v);
};

template <typename T>
concept Default = std::default_initializable<std::remove_cvref_t<T>>;

template <typename T>
concept Cloneable = std::copy_constructible<std::remove_cvref_t<T>>;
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

// --- Formatting Writer Specialization for cfire::Error and cfire::MapEntry<K, V> ---
template <>
struct cfire::rt_fmt::Writer<cfire::Error> {
    static constexpr bool enabled = true;
    static constexpr bool quote_in_range = true;
    static void write(cfire::rt_fmt::Buf& b, const cfire::Error& e) {
        b.lit(e.message());
    }
    static void write_spec(cfire::rt_fmt::Buf& b, const cfire::Error& e, const cfire::rt_fmt::Spec& sp) {
        cfire::rt_fmt::detail::write_str_view_spec(b, e.message(), sp);
    }
};

template <typename K, typename V>
struct cfire::rt_fmt::Writer<cfire::MapEntry<K, V>> {
    static constexpr bool enabled = true;
    static constexpr bool quote_in_range = false;
    static void write(cfire::rt_fmt::Buf& b, const cfire::MapEntry<K, V>& e) {
        cfire::rt_fmt::write_value(b, e.key);
        b.lit(": ");
        cfire::rt_fmt::write_value(b, e.value);
    }
};

// Keep thin compatibility aliases for cfire::detail::format_{value,range_elem}_to while codegen/tests migrate.
namespace cfire::detail {
template <typename T>
inline void write_value_to(cfire::rt_fmt::Buf& b, const T& v) {
    cfire::rt_fmt::write_value(b, v);
}
template <typename T>
inline void write_range_elem_to(cfire::rt_fmt::Buf& b, const T& v) {
    cfire::rt_fmt::write_range_elem(b, v);
}
} // namespace cfire::detail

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

#if defined(CFIRE_TEST_MODE) && CFIRE_TEST_MODE
#include "cfire_test_runtime.hpp"
#endif
