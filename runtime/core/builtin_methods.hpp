#pragma once
// runtime/core/builtin_methods.hpp — Methods on builtin types (uniform builtin surface).
//
// Every row of src/sema/builtin_methods.hpp with a runtime lowering is an overload set here:
// `xs.reverse()` lowers to `cfire::bm::reverse(xs)`. Operations that would be UB in C++ (`std::clamp` with
// lo > hi, `INT_MIN / -1`, out-of-range `insert`/`remove`) panic with the caller's `.cf` location instead.

#include "../cfire_prelude.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <concepts>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <numbers>
#include <optional>
#include <source_location>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace cfire::bm {

namespace detail {
[[noreturn]] inline void fail(std::string_view msg, const std::source_location& loc) {
    cfire::assert_true_at(false, msg, loc.file_name(), static_cast<int>(loc.line()), msg);
    std::abort();
}

template <typename T>
concept Int = std::integral<T> && !std::same_as<T, bool>;
template <typename T>
concept Float = std::floating_point<T>;
template <typename T>
concept Num = Int<T> || Float<T>;

template <typename T>
struct is_vector : std::false_type {};
template <typename T, typename A>
struct is_vector<std::vector<T, A>> : std::true_type {};
template <typename T>
struct is_std_array : std::false_type {};
template <typename T, std::size_t N>
struct is_std_array<std::array<T, N>> : std::true_type {};
template <typename T>
concept MutableSeq = is_vector<std::remove_cvref_t<T>>::value || is_std_array<std::remove_cvref_t<T>>::value;
template <typename T>
concept Seq = MutableSeq<T> || cfire::is_span_like<std::remove_cvref_t<T>>::value;
template <typename T>
concept Vec = is_vector<std::remove_cvref_t<T>>::value;

template <typename T>
struct is_map : std::false_type {};
template <typename K, typename V>
struct is_map<cfire::Map<K, V>> : std::true_type {};
template <typename T>
concept MapLike = is_map<std::remove_cvref_t<T>>::value;

template <typename T>
concept StrLike = std::convertible_to<const T&, std::string_view> && !Seq<T> && !MapLike<T>;

template <typename T>
struct is_seq_view : std::false_type {};
template <typename T>
inline constexpr bool is_seq_view_v = is_seq_view<std::remove_cvref_t<T>>::value;
template <typename T>
concept SeqViewType = is_seq_view_v<T>;
template <typename T>
concept SeqOrView = Seq<T> || SeqViewType<T>;

template <typename R>
using seq_elem_t = std::remove_cvref_t<typename std::remove_cvref_t<R>::value_type>;

template <typename R, typename Fn>
constexpr auto seq_for_each(const R& r, Fn&& fn) -> bool {
    if constexpr (is_seq_view_v<R>) {
        return r.for_each(std::forward<Fn>(fn));
    } else {
        for (const auto& item : r) {
            if (!fn(item)) return false;
        }
        return true;
    }
}

template <typename R>
[[nodiscard]] constexpr auto seq_size_hint(const R& r) noexcept -> std::optional<std::size_t> {
    if constexpr (is_seq_view_v<R>) {
        return r.size_hint();
    } else {
        return r.size();
    }
}
} // namespace detail

// --- Size ---------------------------------------------------------------------------------------------
[[nodiscard]] inline auto length(std::string_view s) noexcept -> std::int64_t {
    return cfire::utf8::count_chars(s);
}
template <typename C>
    requires (!std::convertible_to<const C&, std::string_view>) && requires(const C& c) { c.size(); }
[[nodiscard]] constexpr auto length(const C& c) noexcept -> std::int64_t { return static_cast<std::int64_t>(c.size()); }
template <typename C>
    requires requires(const C& c) { c.size(); }
[[nodiscard]] constexpr auto is_empty(const C& c) noexcept -> bool { return c.size() == 0; }

// --- Numbers ------------------------------------------------------------------------------------------
template <detail::Int T>
[[nodiscard]] constexpr auto abs(T x, const std::source_location& loc = std::source_location::current()) -> T {
    if constexpr (std::is_signed_v<T>) {
        if (x == std::numeric_limits<T>::min()) [[unlikely]] detail::fail("integer overflow in 'abs' of the minimum value", loc);
        return x < 0 ? static_cast<T>(-x) : x;
    } else {
        return x;
    }
}
template <detail::Float T>
[[nodiscard]] inline auto abs(T x) noexcept -> T { return std::fabs(x); }

template <detail::Num T, detail::Num U>
[[nodiscard]] constexpr auto min(T a, U b) noexcept -> T {
    if constexpr (detail::Float<T>) return std::fmin(a, static_cast<T>(b));
    else return std::min(a, static_cast<T>(b));
}
template <detail::Num T, detail::Num U>
[[nodiscard]] constexpr auto max(T a, U b) noexcept -> T {
    if constexpr (detail::Float<T>) return std::fmax(a, static_cast<T>(b));
    else return std::max(a, static_cast<T>(b));
}
template <detail::Num T, detail::Num L, detail::Num H>
[[nodiscard]] constexpr auto clamp(T x, L lo_in, H hi_in, const std::source_location& loc = std::source_location::current()) -> T {
    const T lo = static_cast<T>(lo_in);
    const T hi = static_cast<T>(hi_in);
    if constexpr (detail::Float<T>) {
        if (std::isnan(lo) || std::isnan(hi)) [[unlikely]] detail::fail("'clamp' bound is NaN", loc);
    }
    if (lo > hi) [[unlikely]] detail::fail(cfire::rt_fmt::Buf{}.lit("'clamp' called with lo > hi (").val(lo).lit(" > ").val(hi).push(')').str(), loc);
    if constexpr (detail::Float<T>) {
        if (std::isnan(x)) return x;
    }
    return x < lo ? lo : (hi < x ? hi : x);
}
template <detail::Num T>
[[nodiscard]] constexpr auto signum(T x) noexcept -> T {
    if constexpr (detail::Float<T>) {
        if (std::isnan(x)) return x;
        return x > 0 ? T(1) : (x < 0 ? T(-1) : x);
    } else if constexpr (std::is_signed_v<T>) {
        return static_cast<T>((x > 0) - (x < 0));
    } else {
        return static_cast<T>(x > 0);
    }
}
template <detail::Int T, detail::Int E>
[[nodiscard]] constexpr auto pow(T base, E exp_in, const std::source_location& loc = std::source_location::current()) -> T {
    if (exp_in < 0) [[unlikely]] detail::fail("integer 'pow' with a negative exponent", loc);
    T result = 1;
    T b = base;
    auto e = static_cast<std::uint64_t>(exp_in);
    while (e > 0) {
        if (e & 1u) {
            if (__builtin_mul_overflow(result, b, &result)) [[unlikely]] detail::fail("integer overflow in 'pow'", loc);
        }
        e >>= 1u;
        if (e > 0 && __builtin_mul_overflow(b, b, &b)) [[unlikely]] detail::fail("integer overflow in 'pow'", loc);
    }
    return result;
}
template <detail::Float T, detail::Num E>
[[nodiscard]] inline auto pow(T base, E e) noexcept -> T { return std::pow(base, static_cast<T>(e)); }

template <detail::Int T>
[[nodiscard]] constexpr auto count_ones(T x) noexcept -> std::uint32_t {
    return static_cast<std::uint32_t>(std::popcount(static_cast<std::make_unsigned_t<T>>(x)));
}
template <detail::Int T>
[[nodiscard]] constexpr auto leading_zeros(T x) noexcept -> std::uint32_t {
    return static_cast<std::uint32_t>(std::countl_zero(static_cast<std::make_unsigned_t<T>>(x)));
}
template <detail::Int T>
[[nodiscard]] constexpr auto trailing_zeros(T x) noexcept -> std::uint32_t {
    return static_cast<std::uint32_t>(std::countr_zero(static_cast<std::make_unsigned_t<T>>(x)));
}
template <detail::Int T>
[[nodiscard]] constexpr auto is_power_of_two(T x) noexcept -> bool {
    if constexpr (std::is_signed_v<T>) {
        if (x <= 0) return false;
    }
    return std::has_single_bit(static_cast<std::make_unsigned_t<T>>(x));
}

template <detail::Int T, detail::Int U>
[[nodiscard]] constexpr auto checked_add(T a, U b) noexcept -> std::optional<T> {
    T r;
    if (__builtin_add_overflow(a, b, &r)) return std::nullopt;
    return r;
}
template <detail::Int T, detail::Int U>
[[nodiscard]] constexpr auto checked_sub(T a, U b) noexcept -> std::optional<T> {
    T r;
    if (__builtin_sub_overflow(a, b, &r)) return std::nullopt;
    return r;
}
template <detail::Int T, detail::Int U>
[[nodiscard]] constexpr auto checked_mul(T a, U b) noexcept -> std::optional<T> {
    T r;
    if (__builtin_mul_overflow(a, b, &r)) return std::nullopt;
    return r;
}
template <detail::Int T, detail::Int U>
[[nodiscard]] constexpr auto checked_div(T a, U b_in) noexcept -> std::optional<T> {
    if (!std::in_range<T>(b_in)) return std::nullopt;
    const T b = static_cast<T>(b_in);
    if (b == 0) return std::nullopt;
    if constexpr (std::is_signed_v<T>) {
        if (a == std::numeric_limits<T>::min() && b == T(-1)) return std::nullopt;
    }
    return static_cast<T>(a / b);
}
template <detail::Int T>
[[nodiscard]] constexpr auto checked_neg(T a) noexcept -> std::optional<T> {
    T r;
    if (__builtin_sub_overflow(T(0), a, &r)) return std::nullopt;
    return r;
}
template <detail::Int T>
[[nodiscard]] constexpr auto checked_abs(T a) noexcept -> std::optional<T> {
    if constexpr (std::is_signed_v<T>) {
        if (a == std::numeric_limits<T>::min()) return std::nullopt;
        return a < 0 ? static_cast<T>(-a) : a;
    } else {
        return a;
    }
}

template <detail::Int T, detail::Int U>
[[nodiscard]] constexpr auto wrapping_add(T a, U b) noexcept -> T {
    using W = std::make_unsigned_t<T>;
    return static_cast<T>(static_cast<W>(static_cast<W>(a) + static_cast<W>(b)));
}
template <detail::Int T, detail::Int U>
[[nodiscard]] constexpr auto wrapping_sub(T a, U b) noexcept -> T {
    using W = std::make_unsigned_t<T>;
    return static_cast<T>(static_cast<W>(static_cast<W>(a) - static_cast<W>(b)));
}
template <detail::Int T, detail::Int U>
[[nodiscard]] constexpr auto wrapping_mul(T a, U b) noexcept -> T {
    using W = std::make_unsigned_t<T>;
    // Promote through uintmax so `u16 * u16` cannot overflow a signed `int` on the way.
    return static_cast<T>(static_cast<W>(static_cast<std::uintmax_t>(static_cast<W>(a)) * static_cast<std::uintmax_t>(static_cast<W>(b))));
}
template <detail::Int T, detail::Int U>
[[nodiscard]] constexpr auto wrapping_div(T a, U b_in, const std::source_location& loc = std::source_location::current()) -> T {
    const T b = static_cast<T>(b_in);
    if (b == 0) [[unlikely]] detail::fail("division by zero in 'wrapping_div'", loc);
    if constexpr (std::is_signed_v<T>) {
        if (a == std::numeric_limits<T>::min() && b == T(-1)) return a;
    }
    return static_cast<T>(a / b);
}
template <detail::Int T>
[[nodiscard]] constexpr auto wrapping_neg(T a) noexcept -> T { return wrapping_sub(T(0), a); }
template <detail::Int T>
[[nodiscard]] constexpr auto wrapping_abs(T a) noexcept -> T {
    if constexpr (std::is_signed_v<T>) return a < 0 ? wrapping_neg(a) : a;
    else return a;
}

template <detail::Int T, detail::Int U>
[[nodiscard]] constexpr auto saturating_add(T a, U b) noexcept -> T {
    T r;
    if (!__builtin_add_overflow(a, b, &r)) return r;
    if constexpr (std::is_signed_v<U>) return b < 0 ? std::numeric_limits<T>::min() : std::numeric_limits<T>::max();
    else return std::numeric_limits<T>::max();
}
template <detail::Int T, detail::Int U>
[[nodiscard]] constexpr auto saturating_sub(T a, U b) noexcept -> T {
    T r;
    if (!__builtin_sub_overflow(a, b, &r)) return r;
    if constexpr (std::is_signed_v<U>) return b < 0 ? std::numeric_limits<T>::max() : std::numeric_limits<T>::min();
    else return std::numeric_limits<T>::min();
}
template <detail::Int T, detail::Int U>
[[nodiscard]] constexpr auto saturating_mul(T a, U b) noexcept -> T {
    T r;
    if (!__builtin_mul_overflow(a, b, &r)) return r;
    const bool negative = (a < 0) != (b < 0);
    return negative ? std::numeric_limits<T>::min() : std::numeric_limits<T>::max();
}
template <detail::Int T, detail::Int U>
[[nodiscard]] constexpr auto saturating_div(T a, U b_in, const std::source_location& loc = std::source_location::current()) -> T {
    const T b = static_cast<T>(b_in);
    if (b == 0) [[unlikely]] detail::fail("division by zero in 'saturating_div'", loc);
    if constexpr (std::is_signed_v<T>) {
        if (a == std::numeric_limits<T>::min() && b == T(-1)) return std::numeric_limits<T>::max();
    }
    return static_cast<T>(a / b);
}
template <detail::Int T>
[[nodiscard]] constexpr auto saturating_neg(T a) noexcept -> T { return saturating_sub(T(0), a); }

template <detail::Int T, detail::Int U>
[[nodiscard]] constexpr auto div_euclid(T a, U b_in, const std::source_location& loc = std::source_location::current()) -> T {
    const T b = static_cast<T>(b_in);
    if (b == 0) [[unlikely]] detail::fail("division by zero in 'div_euclid'", loc);
    if constexpr (std::is_signed_v<T>) {
        if (a == std::numeric_limits<T>::min() && b == T(-1)) [[unlikely]] detail::fail("integer overflow in 'div_euclid'", loc);
        T q = static_cast<T>(a / b);
        if (a % b < 0) q = b > 0 ? static_cast<T>(q - 1) : static_cast<T>(q + 1);
        return q;
    } else {
        return static_cast<T>(a / b);
    }
}
template <detail::Int T, detail::Int U>
[[nodiscard]] constexpr auto rem_euclid(T a, U b_in, const std::source_location& loc = std::source_location::current()) -> T {
    const T b = static_cast<T>(b_in);
    if (b == 0) [[unlikely]] detail::fail("division by zero in 'rem_euclid'", loc);
    if constexpr (std::is_signed_v<T>) {
        if (b == T(-1)) return 0;  // also covers MIN % -1, which is UB in C++
        T r = static_cast<T>(a % b);
        if (r < 0) r = b < 0 ? static_cast<T>(r - b) : static_cast<T>(r + b);
        return r;
    } else {
        return static_cast<T>(a % b);
    }
}
template <detail::Float T, detail::Num U>
[[nodiscard]] inline auto rem_euclid(T a, U b_in) noexcept -> T {
    const T b = static_cast<T>(b_in);
    T r = std::fmod(a, b);
    if (r < 0) r += std::fabs(b);
    return r;
}

// Floats.
template <detail::Float T> [[nodiscard]] inline auto floor(T x) noexcept -> T { return std::floor(x); }
template <detail::Float T> [[nodiscard]] inline auto ceil(T x) noexcept -> T { return std::ceil(x); }
template <detail::Float T> [[nodiscard]] inline auto round(T x) noexcept -> T { return std::round(x); }
template <detail::Float T> [[nodiscard]] inline auto trunc(T x) noexcept -> T { return std::trunc(x); }
template <detail::Float T> [[nodiscard]] inline auto fract(T x) noexcept -> T { return x - std::trunc(x); }
template <detail::Float T> [[nodiscard]] inline auto sqrt(T x) noexcept -> T { return std::sqrt(x); }
template <detail::Float T> [[nodiscard]] inline auto cbrt(T x) noexcept -> T { return std::cbrt(x); }
template <detail::Float T, detail::Int E> [[nodiscard]] inline auto powi(T x, E e) noexcept -> T { return std::pow(x, static_cast<T>(e)); }
template <detail::Float T> [[nodiscard]] inline auto exp(T x) noexcept -> T { return std::exp(x); }
template <detail::Float T> [[nodiscard]] inline auto ln(T x) noexcept -> T { return std::log(x); }
template <detail::Float T> [[nodiscard]] inline auto log2(T x) noexcept -> T { return std::log2(x); }
template <detail::Float T> [[nodiscard]] inline auto log10(T x) noexcept -> T { return std::log10(x); }
template <detail::Float T> [[nodiscard]] inline auto sin(T x) noexcept -> T { return std::sin(x); }
template <detail::Float T> [[nodiscard]] inline auto cos(T x) noexcept -> T { return std::cos(x); }
template <detail::Float T> [[nodiscard]] inline auto tan(T x) noexcept -> T { return std::tan(x); }
template <detail::Float T> [[nodiscard]] inline auto asin(T x) noexcept -> T { return std::asin(x); }
template <detail::Float T> [[nodiscard]] inline auto acos(T x) noexcept -> T { return std::acos(x); }
template <detail::Float T> [[nodiscard]] inline auto atan(T x) noexcept -> T { return std::atan(x); }
template <detail::Float T> [[nodiscard]] inline auto sinh(T x) noexcept -> T { return std::sinh(x); }
template <detail::Float T> [[nodiscard]] inline auto cosh(T x) noexcept -> T { return std::cosh(x); }
template <detail::Float T> [[nodiscard]] inline auto tanh(T x) noexcept -> T { return std::tanh(x); }
template <detail::Float T> [[nodiscard]] inline auto to_degrees(T x) noexcept -> T { return x * (T(180) / std::numbers::pi_v<T>); }
template <detail::Float T> [[nodiscard]] inline auto to_radians(T x) noexcept -> T { return x * (std::numbers::pi_v<T> / T(180)); }
template <detail::Float T> [[nodiscard]] inline auto is_nan(T x) noexcept -> bool { return std::isnan(x); }
template <detail::Float T> [[nodiscard]] inline auto is_inf(T x) noexcept -> bool { return std::isinf(x); }
template <detail::Float T> [[nodiscard]] inline auto is_finite(T x) noexcept -> bool { return std::isfinite(x); }

// --- char ---------------------------------------------------------------------------------------------
[[nodiscard]] constexpr auto is_ascii(cfire::Char c) noexcept -> bool { return c.value <= 0x7Fu; }
[[nodiscard]] constexpr auto is_whitespace(cfire::Char c) noexcept -> bool {
    return c.value == ' ' || c.value == '\t' || c.value == '\n' || c.value == '\r' || c.value == '\f' || c.value == '\v' ||
           c.value == 0x00A0u || c.value == 0x2000u || (c.value >= 0x2001u && c.value <= 0x200Au) || c.value == 0x202Fu || c.value == 0x205Fu || c.value == 0x3000u;
}
[[nodiscard]] constexpr auto is_alphabetic(cfire::Char c) noexcept -> bool {
    return (c.value >= 'a' && c.value <= 'z') || (c.value >= 'A' && c.value <= 'Z');
}
[[nodiscard]] constexpr auto is_digit(cfire::Char c) noexcept -> bool {
    return c.value >= '0' && c.value <= '9';
}
[[nodiscard]] constexpr auto is_alphanumeric(cfire::Char c) noexcept -> bool {
    return is_alphabetic(c) || is_digit(c);
}
[[nodiscard]] constexpr auto len_utf8(cfire::Char c) noexcept -> std::int64_t {
    if (c.value <= 0x7Fu) return 1;
    if (c.value <= 0x7FFu) return 2;
    if (c.value <= 0xFFFFu) return 3;
    return 4;
}
[[nodiscard]] constexpr auto to_lower(cfire::Char c) noexcept -> cfire::Char {
    return (c.value >= 'A' && c.value <= 'Z') ? cfire::Char{c.value + ('a' - 'A')} : c;
}
[[nodiscard]] constexpr auto to_upper(cfire::Char c) noexcept -> cfire::Char {
    return (c.value >= 'a' && c.value <= 'z') ? cfire::Char{c.value - ('a' - 'A')} : c;
}

// --- str ----------------------------------------------------------------------------------------------
[[nodiscard]] inline auto contains(std::string_view s, std::string_view needle) noexcept -> bool {
    return s.find(needle) != std::string_view::npos;
}
[[nodiscard]] inline auto contains(std::string_view s, cfire::Char ch) noexcept -> bool {
    char buf[4];
    return s.find(std::string_view(buf, cfire::utf8::encode(ch.value, buf))) != std::string_view::npos;
}
[[nodiscard]] inline auto starts_with(std::string_view s, std::string_view p) noexcept -> bool { return s.starts_with(p); }
[[nodiscard]] inline auto ends_with(std::string_view s, std::string_view p) noexcept -> bool { return s.ends_with(p); }
template <detail::Int N = std::int64_t>
[[nodiscard]] inline auto index_of(std::string_view s, std::string_view needle, N start_in = 0,
                                   const std::source_location& loc = std::source_location::current()) -> std::optional<std::int64_t> {
    if (std::cmp_less(start_in, 0)) [[unlikely]] detail::fail("'index_of' with a negative start index", loc);
    const auto start_cp = static_cast<std::int64_t>(start_in);
    const std::size_t char_len = static_cast<std::size_t>(cfire::utf8::count_chars(s));
    if (static_cast<std::size_t>(start_cp) > char_len) return std::nullopt;
    if (cfire::utf8::is_ascii(s)) {
        auto p = s.find(needle, static_cast<std::size_t>(start_cp));
        if (p == std::string_view::npos) return std::nullopt;
        return static_cast<std::int64_t>(p);
    }
    const std::size_t start_byte = cfire::utf8::nth_boundary(s, start_cp, loc.file_name(), static_cast<int>(loc.line()), false);
    auto p = s.find(needle, start_byte);
    if (p == std::string_view::npos) return std::nullopt;
    if (p == start_byte) return start_cp;
    return start_cp + cfire::utf8::count_chars(s.substr(start_byte, p - start_byte));
}
template <detail::Int N = std::int64_t>
[[nodiscard]] inline auto index_of(std::string_view s, cfire::Char ch, N start_in = 0,
                                   const std::source_location& loc = std::source_location::current()) -> std::optional<std::int64_t> {
    char buf[4];
    return index_of(s, std::string_view(buf, cfire::utf8::encode(ch.value, buf)), start_in, loc);
}
[[nodiscard]] inline auto last_index_of(std::string_view s, std::string_view needle) noexcept -> std::optional<std::int64_t> {
    auto p = s.rfind(needle);
    if (p == std::string_view::npos) return std::nullopt;
    if (cfire::utf8::is_ascii(s.substr(0, p))) return static_cast<std::int64_t>(p);
    return cfire::utf8::count_chars(s.substr(0, p));
}
[[nodiscard]] inline auto last_index_of(std::string_view s, cfire::Char ch) noexcept -> std::optional<std::int64_t> {
    char buf[4];
    return last_index_of(s, std::string_view(buf, cfire::utf8::encode(ch.value, buf)));
}
template <detail::Int N>
[[nodiscard]] inline auto split_n(std::string_view s, std::string_view sep, N n_in,
                                  const std::source_location& loc = std::source_location::current()) -> std::vector<std::string> {
    if (std::cmp_less(n_in, 0)) [[unlikely]] detail::fail("'split_n' with a negative count", loc);
    auto n = static_cast<std::size_t>(n_in);
    std::vector<std::string> out;
    if (n == 0) return out;
    if (sep.empty()) {
        for (std::size_t i = 0; i < s.size();) {
            if (out.size() + 1 == n) {
                out.emplace_back(s.substr(i));
                return out;
            }
            const std::size_t prev = i;
            (void)cfire::utf8::decode_one(s, i);
            out.emplace_back(s.substr(prev, i - prev));
        }
        return out;
    }
    std::size_t start = 0;
    while (out.size() + 1 < n) {
        auto p = s.find(sep, start);
        if (p == std::string_view::npos) break;
        out.emplace_back(s.substr(start, p - start));
        start = p + sep.size();
    }
    out.emplace_back(s.substr(start));
    return out;
}
[[nodiscard]] inline auto split(std::string_view s, std::string_view sep) -> std::vector<std::string> {
    return split_n(s, sep, std::numeric_limits<std::size_t>::max());
}
[[nodiscard]] inline auto lines(std::string_view s) -> std::vector<std::string> {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start < s.size()) {
        auto p = s.find('\n', start);
        std::string_view line = s.substr(start, p == std::string_view::npos ? std::string_view::npos : p - start);
        if (line.ends_with('\r')) line.remove_suffix(1);
        out.emplace_back(line);
        if (p == std::string_view::npos) break;
        start = p + 1;
    }
    return out;
}

namespace detail {
[[nodiscard]] constexpr auto is_ascii_space(char c) noexcept -> bool {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}
[[nodiscard]] constexpr auto trim_start_view(std::string_view s) noexcept -> std::string_view {
    std::size_t i = 0;
    while (i < s.size() && is_ascii_space(s[i])) ++i;
    return s.substr(i);
}
[[nodiscard]] constexpr auto trim_end_view(std::string_view s) noexcept -> std::string_view {
    std::size_t n = s.size();
    while (n > 0 && is_ascii_space(s[n - 1])) --n;
    return s.substr(0, n);
}
} // namespace detail

// View-returning functions borrow from an lvalue receiver; on a temporary `str` they return an owned copy
// so `f().trim()` can never dangle.
[[nodiscard]] constexpr auto trim(std::string_view s) noexcept -> str_ref { return detail::trim_end_view(detail::trim_start_view(s)); }
template <typename S> requires std::same_as<S, std::string>
[[nodiscard]] inline auto trim(S&& s) -> std::string { return std::string(trim(std::string_view(s))); }
[[nodiscard]] constexpr auto trim_start(std::string_view s) noexcept -> str_ref { return detail::trim_start_view(s); }
template <typename S> requires std::same_as<S, std::string>
[[nodiscard]] inline auto trim_start(S&& s) -> std::string { return std::string(detail::trim_start_view(s)); }
[[nodiscard]] constexpr auto trim_end(std::string_view s) noexcept -> str_ref { return detail::trim_end_view(s); }
template <typename S> requires std::same_as<S, std::string>
[[nodiscard]] inline auto trim_end(S&& s) -> std::string { return std::string(detail::trim_end_view(s)); }
[[nodiscard]] constexpr auto strip_prefix(std::string_view s, std::string_view p) noexcept -> std::optional<str_ref> {
    if (!s.starts_with(p)) return std::nullopt;
    return s.substr(p.size());
}
template <typename S> requires std::same_as<S, std::string>
[[nodiscard]] inline auto strip_prefix(S&& s, std::string_view p) -> std::optional<std::string> {
    if (!std::string_view(s).starts_with(p)) return std::nullopt;
    return s.substr(p.size());
}
[[nodiscard]] constexpr auto strip_suffix(std::string_view s, std::string_view p) noexcept -> std::optional<str_ref> {
    if (!s.ends_with(p)) return std::nullopt;
    return s.substr(0, s.size() - p.size());
}
template <typename S> requires std::same_as<S, std::string>
[[nodiscard]] inline auto strip_suffix(S&& s, std::string_view p) -> std::optional<std::string> {
    if (!std::string_view(s).ends_with(p)) return std::nullopt;
    return s.substr(0, s.size() - p.size());
}
[[nodiscard]] inline auto replace(std::string_view s, std::string_view from, std::string_view to) -> std::string {
    std::string out(s);
    if (from.empty()) return out;
    if (auto p = out.find(from); p != std::string::npos) out.replace(p, from.size(), to);
    return out;
}
[[nodiscard]] inline auto replace_all(std::string_view s, std::string_view from, std::string_view to) -> std::string {
    if (from.empty()) return std::string(s);
    std::string out;
    out.reserve(s.size());
    std::size_t start = 0;
    while (true) {
        auto p = s.find(from, start);
        if (p == std::string_view::npos) break;
        out.append(s.substr(start, p - start));
        out.append(to);
        start = p + from.size();
    }
    out.append(s.substr(start));
    return out;
}
template <detail::Int N>
[[nodiscard]] inline auto repeat(std::string_view s, N n_in, const std::source_location& loc = std::source_location::current()) -> std::string {
    if (n_in < 0) [[unlikely]] detail::fail("'repeat' with a negative count", loc);
    auto n = static_cast<std::size_t>(n_in);
    if (n != 0 && s.size() > std::numeric_limits<std::size_t>::max() / n) [[unlikely]] detail::fail("'repeat' result size overflows", loc);
    std::string out;
    out.reserve(s.size() * n);
    for (std::size_t i = 0; i < n; ++i) out.append(s);
    return out;
}
[[nodiscard]] inline auto to_upper(std::string_view s) -> std::string {
    std::string out(s);
    for (char& c : out) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    return out;
}
[[nodiscard]] inline auto to_lower(std::string_view s) -> std::string {
    std::string out(s);
    for (char& c : out) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

namespace detail {
// Decodes one code point at `i`, advancing it; malformed or truncated sequences yield U+FFFD and one byte.
[[nodiscard]] inline auto decode_rune(std::string_view s, std::size_t& i) noexcept -> std::uint32_t {
    const auto b0 = static_cast<unsigned char>(s[i]);
    auto cont = [&](std::size_t k) -> int {
        if (i + k >= s.size()) return -1;
        auto b = static_cast<unsigned char>(s[i + k]);
        return (b & 0xC0u) == 0x80u ? (b & 0x3F) : -1;
    };
    if (b0 < 0x80u) { ++i; return b0; }
    std::uint32_t cp = 0;
    std::size_t n = 0;
    std::uint32_t min = 0;
    if ((b0 & 0xE0u) == 0xC0u) { cp = b0 & 0x1Fu; n = 1; min = 0x80; }
    else if ((b0 & 0xF0u) == 0xE0u) { cp = b0 & 0x0Fu; n = 2; min = 0x800; }
    else if ((b0 & 0xF8u) == 0xF0u) { cp = b0 & 0x07u; n = 3; min = 0x10000; }
    else { ++i; return 0xFFFD; }
    for (std::size_t k = 1; k <= n; ++k) {
        int c = cont(k);
        if (c < 0) { ++i; return 0xFFFD; }
        cp = (cp << 6) | static_cast<std::uint32_t>(c);
    }
    if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) { ++i; return 0xFFFD; }
    i += n + 1;
    return cp;
}
} // namespace detail

[[nodiscard]] inline auto chars(std::string_view s) -> std::vector<cfire::Char> {
    std::vector<cfire::Char> out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size();) out.push_back(cfire::Char{cfire::utf8::decode_one(s, i)});
    return out;
}
[[nodiscard]] inline auto runes(std::string_view s) -> std::vector<std::uint32_t> {
    std::vector<std::uint32_t> out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size();) out.push_back(detail::decode_rune(s, i));
    return out;
}
[[nodiscard]] inline auto rune_count(std::string_view s) noexcept -> std::int64_t {
    return cfire::utf8::count_chars(s);
}
inline auto pop(std::string& s) -> std::optional<cfire::Char> {
    if (s.empty()) return std::nullopt;
    if (static_cast<unsigned char>(s.back()) < 0x80u) {
        auto c = cfire::Char{static_cast<std::uint32_t>(static_cast<unsigned char>(s.back()))};
        s.pop_back();
        return c;
    }
    std::size_t start = s.size() - 1;
    std::size_t walked = 0;
    while (start > 0 && walked < 3 && (static_cast<unsigned char>(s[start]) & 0xC0u) == 0x80u) {
        --start;
        ++walked;
    }
    std::size_t pos = start;
    const std::uint32_t cp = cfire::utf8::decode_one(std::string_view(s), pos);
    if (pos == s.size()) {
        s.resize(start);
        return cfire::Char{cp};
    }
    s.pop_back();
    return cfire::Char{0xFFFDu};
}
template <detail::Int I>
[[nodiscard]] inline auto get(std::string_view s, I i) noexcept -> std::optional<cfire::Char> {
    if (std::cmp_less(i, 0)) return std::nullopt;
    const auto idx = static_cast<std::size_t>(i);
    if (cfire::utf8::is_ascii(s)) {
        if (idx >= s.size()) return std::nullopt;
        return cfire::Char{static_cast<std::uint32_t>(static_cast<unsigned char>(s[idx]))};
    }
    std::size_t off = 0;
    std::size_t cp_idx = 0;
    while (off < s.size()) {
        const std::uint32_t cp = cfire::utf8::decode_one(s, off);
        if (cp_idx == idx) return cfire::Char{cp};
        ++cp_idx;
    }
    return std::nullopt;
}
template <detail::Int A, detail::Int B>
inline void replace_range(std::string& s, A start, B end, std::string_view repl,
                          const std::source_location& loc = std::source_location::current()) {
    if (std::cmp_less(start, 0) || std::cmp_less(end, 0) || std::cmp_greater(start, end)) [[unlikely]] {
        detail::fail(cfire::rt_fmt::Buf{}.lit("replace_range bounds ").val(start).lit("..").val(end).lit(" out of bounds").str(), loc);
    }
    const auto s_cp = static_cast<std::int64_t>(start);
    const auto e_cp = static_cast<std::int64_t>(end);
    const std::string_view sv(s);
    const std::size_t s_off = cfire::utf8::nth_boundary(sv, s_cp, loc.file_name(), static_cast<int>(loc.line()), true);
    const std::size_t e_rel = cfire::utf8::nth_boundary(sv.substr(s_off), e_cp - s_cp, loc.file_name(), static_cast<int>(loc.line()), true);
    s.replace(s_off, e_rel, repl);
}

// --- Type-associated parsing: `i32.parse(s)`, `f64.parse(s)`, `bool.parse(s)` ---------------------
// Surrounding ASCII whitespace is ignored; invalid or out-of-range input returns a `cfire::Error`.
template <typename T>
[[nodiscard]] inline auto parse(
    std::string_view s,
    std::string_view type_name = cfire::detail::cfire_scalar_type_name<T>()
) -> std::expected<T, cfire::Error> {
    std::string_view t = detail::trim_end_view(detail::trim_start_view(s));
    if constexpr (std::same_as<T, bool>) {
        if (t.empty()) {
            return cfire::make_error("cannot parse empty string as bool");
        }
        if (t.size() == 4 || t.size() == 5 || t.size() == 1) {
            std::string low(t);
            for (char& c : low) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            if (low == "true" || low == "1") return true;
            if (low == "false" || low == "0") return false;
        }
        return cfire::make_error(cfire::rt_fmt::Buf{}.lit("invalid bool: '").lit(t).push('\'').str());
    } else if constexpr (std::floating_point<T>) {
        return cfire::detail::parse_float<T>(t, type_name);
    } else {
        return cfire::detail::parse_int<T>(t, type_name);
    }
}

// --- Wrapper bridges: `T?.or_error(msg[, code]) -> T!` and `T!.ignore_error() -> T?` -----------------
template <typename Opt, typename ErrFn>
[[nodiscard]] inline auto or_error(Opt&& opt, ErrFn&& make_err)
    -> std::expected<typename std::remove_cvref_t<Opt>::value_type, cfire::Error> {
    using V = typename std::remove_cvref_t<Opt>::value_type;
    if (opt.has_value()) {
        return std::expected<V, cfire::Error>(std::in_place, *std::forward<Opt>(opt));
    }
    return std::forward<ErrFn>(make_err)();
}

template <typename Res>
    requires (!std::is_void_v<typename std::remove_cvref_t<Res>::value_type>)
[[nodiscard]] inline auto ignore_error(Res&& res) noexcept
    -> std::optional<typename std::remove_cvref_t<Res>::value_type> {
    if (res.has_value()) {
        return std::optional<typename std::remove_cvref_t<Res>::value_type>(std::in_place, *std::forward<Res>(res));
    }
    return std::nullopt;
}

// --- Slices and fixed arrays --------------------------------------------------------------------------
template <detail::Seq C, typename U>
[[nodiscard]] constexpr auto contains(const C& c, const U& v) -> bool {
    return std::find(c.begin(), c.end(), v) != c.end();
}
template <detail::Seq C, typename U>
[[nodiscard]] constexpr auto index_of(const C& c, const U& v) -> std::optional<std::int64_t> {
    auto it = std::find(c.begin(), c.end(), v);
    if (it == c.end()) return std::nullopt;
    return static_cast<std::int64_t>(it - c.begin());
}
template <detail::Seq C, detail::Int I>
[[nodiscard]] constexpr auto get(const C& c, I i) -> std::optional<std::remove_const_t<typename C::value_type>> {
    if (std::cmp_less(i, 0)) return std::nullopt;
    const auto idx = static_cast<std::size_t>(i);
    if (idx >= c.size()) return std::nullopt;
    return c[idx];
}
template <detail::Seq C>
[[nodiscard]] constexpr auto first(const C& c) -> std::optional<typename C::value_type> {
    if (c.size() == 0) return std::nullopt;
    return *c.begin();
}
template <detail::SeqViewType R>
[[nodiscard]] constexpr auto first(const R& r) -> std::optional<detail::seq_elem_t<R>> {
    std::optional<detail::seq_elem_t<R>> out;
    (void)r.for_each([&](const auto& item) -> bool {
        out.emplace(item);
        return false;
    });
    return out;
}
template <detail::Seq C>
[[nodiscard]] constexpr auto last(const C& c) -> std::optional<typename C::value_type> {
    if (c.size() == 0) return std::nullopt;
    return *(c.end() - 1);
}
template <detail::MutableSeq C>
constexpr void reverse(C& c) { std::reverse(c.begin(), c.end()); }
template <detail::MutableSeq C>
constexpr void sort(C& c) { std::sort(c.begin(), c.end()); }
template <detail::MutableSeq C, typename Less>
constexpr void sort_by(C& c, Less&& less) { std::sort(c.begin(), c.end(), std::forward<Less>(less)); }
template <detail::MutableSeq C, typename KeyFn>
constexpr void sort_by_key(C& c, KeyFn&& key) {
    std::sort(c.begin(), c.end(), [&](const auto& a, const auto& b) { return key(a) < key(b); });
}
template <typename T, typename A>
[[nodiscard]] inline auto reversed(std::vector<T, A>&& v) -> std::vector<T, A> {
    std::reverse(v.begin(), v.end());
    return std::move(v);
}
template <detail::Seq C>
[[nodiscard]] inline auto reversed(const C& c) -> std::vector<std::remove_const_t<typename C::value_type>> {
    std::vector<std::remove_const_t<typename C::value_type>> out(c.begin(), c.end());
    std::reverse(out.begin(), out.end());
    return out;
}
template <typename T, typename A>
[[nodiscard]] inline auto sorted(std::vector<T, A>&& v) -> std::vector<T, A> {
    std::sort(v.begin(), v.end());
    return std::move(v);
}
template <detail::Seq C>
[[nodiscard]] inline auto sorted(const C& c) -> std::vector<std::remove_const_t<typename C::value_type>> {
    std::vector<std::remove_const_t<typename C::value_type>> out(c.begin(), c.end());
    std::sort(out.begin(), out.end());
    return out;
}
template <typename T, typename A, typename Less>
[[nodiscard]] inline auto sorted_by(std::vector<T, A>&& v, Less&& less) -> std::vector<T, A> {
    std::sort(v.begin(), v.end(), std::forward<Less>(less));
    return std::move(v);
}
template <detail::Seq C, typename Less>
[[nodiscard]] inline auto sorted_by(const C& c, Less&& less) -> std::vector<std::remove_const_t<typename C::value_type>> {
    std::vector<std::remove_const_t<typename C::value_type>> out(c.begin(), c.end());
    std::sort(out.begin(), out.end(), std::forward<Less>(less));
    return out;
}
template <typename T, typename A, typename KeyFn>
[[nodiscard]] inline auto sorted_by_key(std::vector<T, A>&& v, KeyFn&& key) -> std::vector<T, A> {
    std::sort(v.begin(), v.end(), [&](const auto& a, const auto& b) { return key(a) < key(b); });
    return std::move(v);
}
template <detail::Seq C, typename KeyFn>
[[nodiscard]] inline auto sorted_by_key(const C& c, KeyFn&& key) -> std::vector<std::remove_const_t<typename C::value_type>> {
    std::vector<std::remove_const_t<typename C::value_type>> out(c.begin(), c.end());
    std::sort(out.begin(), out.end(), [&](const auto& a, const auto& b) { return key(a) < key(b); });
    return out;
}

// --- Lazy sequence pipelines (`filter`, `map`, `collect`) & zero-alloc reducers ---
template <typename Source, typename Pred>
struct FilterView {
    using raw_source_t = std::remove_cvref_t<Source>;
    using value_type = detail::seq_elem_t<raw_source_t>;
    using inner_iter_t = decltype(std::begin(std::declval<const raw_source_t&>()));
    static constexpr bool inner_is_ref = std::is_lvalue_reference_v<decltype(*std::declval<inner_iter_t&>())>;
    struct EmptyCache {};
    using cache_t = std::conditional_t<inner_is_ref, EmptyCache, std::optional<value_type>>;

    Source source;
    mutable Pred pred;

    template <typename Fn>
    constexpr auto for_each(Fn&& f) const -> bool {
        return detail::seq_for_each(source, [&](const auto& item) -> bool {
            if (pred(item)) return f(item);
            return true;
        });
    }

    [[nodiscard]] constexpr auto size_hint() const noexcept -> std::optional<std::size_t> {
        return std::nullopt;
    }

    struct iterator {
        inner_iter_t cur{};
        inner_iter_t end{};
        const FilterView* self = nullptr;
        cache_t cache{};

        void skip() {
            while (cur != end) {
                if constexpr (inner_is_ref) {
                    if (self->pred(*cur)) return;
                } else {
                    auto val = *cur;
                    if (self->pred(val)) {
                        cache.emplace(std::move(val));
                        return;
                    }
                }
                ++cur;
            }
            if constexpr (!inner_is_ref) cache.reset();
        }

        auto operator*() const -> decltype(auto) {
            if constexpr (inner_is_ref) {
                return *cur;
            } else {
                return *cache;
            }
        }

        auto operator++() -> iterator& {
            if constexpr (!inner_is_ref) cache.reset();
            ++cur;
            skip();
            return *this;
        }

        friend auto operator==(const iterator& a, const iterator& b) -> bool { return a.cur == b.cur; }
    };

    [[nodiscard]] auto begin() const -> iterator {
        iterator it{std::begin(source), std::end(source), this, {}};
        it.skip();
        return it;
    }
    [[nodiscard]] auto end() const -> iterator {
        return iterator{std::end(source), std::end(source), this, {}};
    }
};

template <typename Source, typename MapFn>
struct MapView {
    using raw_source_t = std::remove_cvref_t<Source>;
    using value_type = std::remove_cvref_t<std::invoke_result_t<MapFn&, const detail::seq_elem_t<raw_source_t>&>>;
    using inner_iter_t = decltype(std::begin(std::declval<const raw_source_t&>()));

    Source source;
    mutable MapFn fn;

    template <typename Fn>
    constexpr auto for_each(Fn&& f) const -> bool {
        return detail::seq_for_each(source, [&](const auto& item) -> bool {
            auto mapped = fn(item);
            return f(mapped);
        });
    }

    [[nodiscard]] constexpr auto size_hint() const noexcept -> std::optional<std::size_t> {
        return detail::seq_size_hint(source);
    }

    struct iterator {
        inner_iter_t cur{};
        const MapView* self = nullptr;

        auto operator*() const { return self->fn(*cur); }
        auto operator++() -> iterator& { ++cur; return *this; }
        friend auto operator==(const iterator& a, const iterator& b) -> bool { return a.cur == b.cur; }
    };

    [[nodiscard]] auto begin() const -> iterator { return iterator{std::begin(source), this}; }
    [[nodiscard]] auto end() const -> iterator { return iterator{std::end(source), this}; }
};

namespace detail {
template <typename S, typename P>
struct is_seq_view<cfire::bm::FilterView<S, P>> : std::true_type {};
template <typename S, typename F>
struct is_seq_view<cfire::bm::MapView<S, F>> : std::true_type {};
} // namespace detail

template <detail::SeqOrView C, typename Pred>
[[nodiscard]] constexpr auto filter(C&& c, Pred&& pred) {
    using Stored = std::conditional_t<std::is_lvalue_reference_v<C>, const std::remove_reference_t<C>&, std::remove_cvref_t<C>>;
    return FilterView<Stored, std::decay_t<Pred>>{std::forward<C>(c), std::forward<Pred>(pred)};
}
template <detail::SeqOrView C, typename MapFn>
[[nodiscard]] constexpr auto map(C&& c, MapFn&& fn) {
    using Stored = std::conditional_t<std::is_lvalue_reference_v<C>, const std::remove_reference_t<C>&, std::remove_cvref_t<C>>;
    return MapView<Stored, std::decay_t<MapFn>>{std::forward<C>(c), std::forward<MapFn>(fn)};
}
template <detail::SeqOrView R>
[[nodiscard]] inline auto collect(const R& r) -> std::vector<detail::seq_elem_t<R>> {
    std::vector<detail::seq_elem_t<R>> out;
    if (auto hint = detail::seq_size_hint(r)) out.reserve(*hint);
    (void)detail::seq_for_each(r, [&](const auto& item) -> bool {
        out.push_back(item);
        return true;
    });
    return out;
}
template <detail::SeqOrView R, typename Pred>
[[nodiscard]] constexpr auto any(const R& r, Pred&& pred) -> bool {
    bool found = false;
    (void)detail::seq_for_each(r, [&](const auto& item) -> bool {
        if (pred(item)) {
            found = true;
            return false;
        }
        return true;
    });
    return found;
}
template <detail::SeqOrView R, typename Pred>
[[nodiscard]] constexpr auto all(const R& r, Pred&& pred) -> bool {
    bool ok = true;
    (void)detail::seq_for_each(r, [&](const auto& item) -> bool {
        if (!pred(item)) {
            ok = false;
            return false;
        }
        return true;
    });
    return ok;
}
template <detail::SeqOrView R, typename Acc, typename Step>
[[nodiscard]] constexpr auto fold(const R& r, Acc init, Step&& step) -> std::decay_t<Acc> {
    std::decay_t<Acc> acc = std::move(init);
    (void)detail::seq_for_each(r, [&](const auto& item) -> bool {
        acc = step(acc, item);
        return true;
    });
    return acc;
}
template <detail::SeqOrView R>
[[nodiscard]] constexpr auto sum(const R& r) -> detail::seq_elem_t<R> {
    using Elem = detail::seq_elem_t<R>;
    Elem acc{};
    (void)detail::seq_for_each(r, [&](const auto& item) -> bool {
        acc = static_cast<Elem>(acc + item);
        return true;
    });
    return acc;
}
template <detail::SeqOrView R>
[[nodiscard]] constexpr auto min(const R& r) -> std::optional<detail::seq_elem_t<R>> {
    std::optional<detail::seq_elem_t<R>> best;
    (void)detail::seq_for_each(r, [&](const auto& item) -> bool {
        if (!best.has_value() || item < *best) {
            best.emplace(item);
        }
        return true;
    });
    return best;
}
template <detail::SeqOrView R>
[[nodiscard]] constexpr auto max(const R& r) -> std::optional<detail::seq_elem_t<R>> {
    std::optional<detail::seq_elem_t<R>> best;
    (void)detail::seq_for_each(r, [&](const auto& item) -> bool {
        if (!best.has_value() || *best < item) {
            best.emplace(item);
        }
        return true;
    });
    return best;
}
template <detail::SeqOrView R>
[[nodiscard]] constexpr auto count(const R& r) -> std::int64_t {
    if constexpr (detail::Seq<R>) {
        return static_cast<std::int64_t>(r.size());
    } else {
        std::int64_t n = 0;
        (void)detail::seq_for_each(r, [&](const auto&) -> bool {
            ++n;
            return true;
        });
        return n;
    }
}
template <detail::Seq C>
[[nodiscard]] constexpr auto is_sorted(const C& c) -> bool { return std::is_sorted(c.begin(), c.end()); }
template <detail::Seq C, typename U>
[[nodiscard]] constexpr auto binary_search(const C& c, const U& v) -> std::optional<std::int64_t> {
    auto it = std::lower_bound(c.begin(), c.end(), v);
    if (it == c.end() || !(*it == v)) return std::nullopt;
    return static_cast<std::int64_t>(it - c.begin());
}
template <detail::SeqOrView R>
[[nodiscard]] inline auto join(const R& items, std::string_view sep = "") -> std::string {
    cfire::rt_fmt::Buf b;
    bool first_part = true;
    detail::seq_for_each(items, [&](const auto& p) -> bool {
        if (!first_part && !sep.empty()) b.lit(sep);
        if constexpr (std::same_as<std::remove_cvref_t<decltype(p)>, cfire::Char>) {
            char buf[4];
            const std::size_t n = cfire::utf8::encode(p.value, buf);
            b.lit(std::string_view(buf, n));
        } else if constexpr (std::convertible_to<const decltype(p)&, std::string_view>) {
            b.lit(std::string_view(p));
        } else {
            b.val(p);
        }
        first_part = false;
        return true;
    });
    return b.str();
}
template <typename T, typename A>
inline auto pop(std::vector<T, A>& v) -> std::optional<T> {
    if (v.empty()) return std::nullopt;
    T x = std::move(v.back());
    v.pop_back();
    return x;
}
// A stdlib container with its own `pop() -> T?` (`collections.PriorityQueue`, `MinQueue`), reached when Sema
// could not type the receiver.
template <typename C>
    requires requires(C& c) { c.pop(); }
inline auto pop(C& c) -> decltype(c.pop()) {
    return c.pop();
}
template <typename T, typename A, detail::Int I, typename U>
inline void insert(std::vector<T, A>& v, I i, U&& x, const std::source_location& loc = std::source_location::current()) {
    if (std::cmp_less(i, 0) || std::cmp_greater(i, v.size())) [[unlikely]] {
        detail::fail(cfire::rt_fmt::Buf{}.lit("insert index ").val(i).lit(" out of bounds for length ").val(v.size()).str(), loc);
    }
    v.insert(v.begin() + static_cast<std::ptrdiff_t>(i), static_cast<T>(std::forward<U>(x)));
}
template <typename T, typename A, detail::Int I>
inline auto remove(std::vector<T, A>& v, I i, const std::source_location& loc = std::source_location::current()) -> T {
    if (std::cmp_less(i, 0) || std::cmp_greater_equal(i, v.size())) [[unlikely]] {
        detail::fail(cfire::rt_fmt::Buf{}.lit("remove index ").val(i).lit(" out of bounds for length ").val(v.size()).str(), loc);
    }
    auto it = v.begin() + static_cast<std::ptrdiff_t>(i);
    T x = std::move(*it);
    v.erase(it);
    return x;
}
template <typename T, typename A, detail::Int I>
inline auto swap_remove(std::vector<T, A>& v, I i, const std::source_location& loc = std::source_location::current()) -> T {
    if (std::cmp_less(i, 0) || std::cmp_greater_equal(i, v.size())) [[unlikely]] {
        detail::fail(cfire::rt_fmt::Buf{}.lit("swap_remove index ").val(i).lit(" out of bounds for length ").val(v.size()).str(), loc);
    }
    auto idx = static_cast<std::size_t>(i);
    T x = std::move(v[idx]);
    if (idx + 1 != v.size()) v[idx] = std::move(v.back());
    v.pop_back();
    return x;
}
template <typename T, typename A, detail::Int N>
inline void truncate(std::vector<T, A>& v, N n, const std::source_location& loc = std::source_location::current()) {
    if (std::cmp_less(n, 0)) [[unlikely]] detail::fail("'truncate' with a negative length", loc);
    if (std::cmp_less(n, v.size())) v.resize(static_cast<std::size_t>(n));
}
template <typename T, typename A, typename R>
inline void extend(std::vector<T, A>& v, const R& other) {
    // Copy first: `xs.extend(xs)` would otherwise read from storage that the insert reallocates.
    std::vector<T, A> tmp(other.begin(), other.end());
    v.insert(v.end(), std::make_move_iterator(tmp.begin()), std::make_move_iterator(tmp.end()));
}
template <typename T, typename A>
inline void extend(std::vector<T, A>& v, std::initializer_list<T> items) {
    v.insert(v.end(), items.begin(), items.end());  // `xs.extend([4, 5])`
}
template <typename T, typename A>
inline void clear(std::vector<T, A>& v) noexcept { v.clear(); }

// --- Maps (cfire::Map, cfire::collections::Map, cfire::collections::SortedMap) ------------------------
template <typename M>
concept MapLike = requires(const M& cm, M& mm) {
    typename M::key_type;
    typename M::mapped_type;
    requires M::is_cfire_map;
    cm.size();
    cm.begin();
    cm.end();
    mm.clear();
};

template <MapLike M, typename Q>
[[nodiscard]] inline auto contains(const M& m, const Q& k) -> bool { return m.contains(k); }
template <MapLike M, typename Q>
[[nodiscard]] inline auto get(const M& m, const Q& k) -> std::optional<typename M::mapped_type> { return m.get(k); }
template <MapLike M, typename Q, typename U>
inline auto insert(M& m, Q&& k, U&& v) -> std::optional<typename M::mapped_type> {
    if constexpr (requires { m.insert(std::forward<Q>(k), static_cast<typename M::mapped_type>(std::forward<U>(v))); }) {
        return m.insert(std::forward<Q>(k), static_cast<typename M::mapped_type>(std::forward<U>(v)));
    } else {
        auto prev = m.get(k);
        m[std::forward<Q>(k)] = static_cast<typename M::mapped_type>(std::forward<U>(v));
        return prev;
    }
}
template <MapLike M, typename Q>
inline auto remove(M& m, const Q& k) -> std::optional<typename M::mapped_type> {
    auto prev = m.get(k);
    if (prev) m.erase(k);
    return prev;
}
template <MapLike M>
[[nodiscard]] inline auto keys(const M& m) -> std::vector<typename M::key_type> {
    std::vector<typename M::key_type> out;
    out.reserve(m.size());
    for (const auto& kv : m) out.push_back(kv.first);
    return out;
}
template <MapLike M>
[[nodiscard]] inline auto values(const M& m) -> std::vector<typename M::mapped_type> {
    std::vector<typename M::mapped_type> out;
    out.reserve(m.size());
    for (const auto& kv : m) out.push_back(kv.second);
    return out;
}
template <MapLike M>
[[nodiscard]] inline auto entries(const M& m) -> std::vector<cfire::MapEntry<typename M::key_type, typename M::mapped_type>> {
    std::vector<cfire::MapEntry<typename M::key_type, typename M::mapped_type>> out;
    out.reserve(m.size());
    for (const auto& kv : m) out.push_back(cfire::MapEntry<typename M::key_type, typename M::mapped_type>{kv.first, kv.second});
    return out;
}
template <MapLike M>
inline void clear(M& m) noexcept { m.clear(); }

// --- String & Slice Raw Pointer Interop for C FFI ---
[[nodiscard]] inline auto byte_ptr(const std::string& s) noexcept -> const char* {
    return s.data();
}
[[nodiscard]] inline auto byte_ptr(std::string& s) noexcept -> char* {
    return s.data();
}
[[nodiscard]] inline auto byte_ptr(std::string_view sv) noexcept -> const char* {
    return sv.data();
}
[[nodiscard]] inline auto byte_ptr(const char* s) noexcept -> const char* {
    return s;
}

[[nodiscard]] inline auto byte_ptr_at(const std::string& s, std::int64_t offset) noexcept -> const char* {
    if (offset < 0) return s.data();
    if (static_cast<std::size_t>(offset) >= s.size()) return s.data() + s.size();
    return s.data() + offset;
}
[[nodiscard]] inline auto byte_ptr_at(std::string& s, std::int64_t offset) noexcept -> char* {
    if (offset < 0) return s.data();
    if (static_cast<std::size_t>(offset) >= s.size()) return s.data() + s.size();
    return s.data() + offset;
}
[[nodiscard]] inline auto byte_ptr_at(std::string_view sv, std::int64_t offset) noexcept -> const char* {
    if (offset < 0) return sv.data();
    if (static_cast<std::size_t>(offset) >= sv.size()) return sv.data() + sv.size();
    return sv.data() + offset;
}

template <typename T>
[[nodiscard]] inline auto byte_ptr(const std::vector<T>& vec) noexcept -> const T* {
    return vec.data();
}
template <typename T>
[[nodiscard]] inline auto byte_ptr(std::vector<T>& vec) noexcept -> T* {
    return vec.data();
}
template <typename T>
[[nodiscard]] inline auto byte_ptr(std::span<T> sp) noexcept -> T* {
    return sp.data();
}
template <typename T>
[[nodiscard]] inline auto byte_ptr(std::span<const T> sp) noexcept -> const T* {
    return sp.data();
}

template <typename T>
[[nodiscard]] inline auto byte_ptr_at(const std::vector<T>& vec, std::int64_t offset) noexcept -> const T* {
    if (offset < 0) return vec.data();
    if (static_cast<std::size_t>(offset) >= vec.size()) return vec.data() + vec.size();
    return vec.data() + offset;
}
template <typename T>
[[nodiscard]] inline auto byte_ptr_at(std::vector<T>& vec, std::int64_t offset) noexcept -> T* {
    if (offset < 0) return vec.data();
    if (static_cast<std::size_t>(offset) >= vec.size()) return vec.data() + vec.size();
    return vec.data() + offset;
}
template <typename T>
[[nodiscard]] inline auto byte_ptr_at(std::span<T> sp, std::int64_t offset) noexcept -> T* {
    if (offset < 0) return sp.data();
    if (static_cast<std::size_t>(offset) >= sp.size()) return sp.data() + sp.size();
    return sp.data() + offset;
}
template <typename T>
[[nodiscard]] inline auto byte_ptr_at(std::span<const T> sp, std::int64_t offset) noexcept -> const T* {
    if (offset < 0) return sp.data();
    if (static_cast<std::size_t>(offset) >= sp.size()) return sp.data() + sp.size();
    return sp.data() + offset;
}

// --- Safe Numeric & Boolean Parsing ---
[[nodiscard]] inline auto parse_i64(std::string_view sv) noexcept -> std::optional<std::int64_t> {
    auto r = cfire::detail::parse_int<std::int64_t>(trim(sv));
    return r ? std::optional<std::int64_t>(*r) : std::nullopt;
}
[[nodiscard]] inline auto parse_i32(std::string_view sv) noexcept -> std::optional<std::int32_t> {
    auto r = cfire::detail::parse_int<std::int32_t>(trim(sv));
    return r ? std::optional<std::int32_t>(*r) : std::nullopt;
}
[[nodiscard]] inline auto parse_u64(std::string_view sv) noexcept -> std::optional<std::uint64_t> {
    auto r = cfire::detail::parse_int<std::uint64_t>(trim(sv));
    return r ? std::optional<std::uint64_t>(*r) : std::nullopt;
}
[[nodiscard]] inline auto parse_f64(std::string_view sv) noexcept -> std::optional<double> {
    auto r = cfire::detail::parse_float<double>(trim(sv));
    return r ? std::optional<double>(*r) : std::nullopt;
}
[[nodiscard]] inline auto parse_bool(std::string_view sv) noexcept -> std::optional<bool> {
    auto s = to_lower(trim(sv));
    if (s == "true" || s == "1") return true;
    if (s == "false" || s == "0") return false;
    return std::nullopt;
}

} // namespace cfire::bm
