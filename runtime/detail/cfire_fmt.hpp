#pragma once
// runtime/detail/cfire_fmt.hpp — Self-Contained Formatting Buffer & Traits (`cfire::rt_fmt`)
// Zero <format>, <print>, <locale>, or virtual sink dependencies.

#include "../cfire_abi.h"

#include <array>
#include <charconv>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace cfire::rt_fmt {

struct Spec {
    char fill = ' ';
    char align = '\0';   // '\0', '<', '>', '^'
    char sign = '\0';    // '\0', '+', '-', ' '
    char type = '\0';    // '\0', b,B,c,d,e,E,f,F,g,G,o,p,P,s,x,X,a,A,?
    bool alt = false;    // '#'
    bool zero = false;   // '0'
    int width = -1;
    int prec = -1;

    constexpr Spec() noexcept = default;
    constexpr Spec(cfire_fmt_spec raw) noexcept
        : fill(raw.fill ? raw.fill : ' '), align(raw.align), sign(raw.sign), type(raw.type),
          alt(raw.alt != 0), zero(raw.zero != 0), width(raw.width), prec(raw.prec) {}
    constexpr Spec(char fill_, char align_, char sign_, char type_,
                   bool alt_, bool zero_, int width_, int prec_) noexcept
        : fill(fill_), align(align_), sign(sign_), type(type_),
          alt(alt_), zero(zero_), width(width_), prec(prec_) {}

    [[nodiscard]] constexpr auto is_default() const noexcept -> bool {
        return align == '\0' && sign == '\0' && type == '\0' && !alt && !zero &&
               width < 0 && prec < 0 && fill == ' ';
    }

    [[nodiscard]] constexpr auto to_c() const noexcept -> cfire_fmt_spec {
        return cfire_fmt_spec{fill, align, sign, type, alt ? std::uint8_t{1} : std::uint8_t{0},
                              zero ? std::uint8_t{1} : std::uint8_t{0}, 0u,
                              static_cast<std::int32_t>(width), static_cast<std::int32_t>(prec)};
    }
};

[[nodiscard]] constexpr auto parse_spec(std::string_view spec) noexcept -> Spec {
    Spec sp;
    if (spec.empty()) return sp;
    std::size_t pos = 0;
    if (spec.size() >= 2 && (spec[1] == '<' || spec[1] == '>' || spec[1] == '^') &&
        spec[0] != '{' && spec[0] != '}') {
        sp.fill = spec[0];
        sp.align = spec[1];
        pos += 2;
    } else if (spec[0] == '<' || spec[0] == '>' || spec[0] == '^') {
        sp.align = spec[0];
        pos += 1;
    }
    if (pos < spec.size() && (spec[pos] == '+' || spec[pos] == '-' || spec[pos] == ' ')) {
        sp.sign = spec[pos];
        ++pos;
    }
    if (pos < spec.size() && spec[pos] == '#') {
        sp.alt = true;
        ++pos;
    }
    if (pos < spec.size() && spec[pos] == '0') {
        sp.zero = true;
        ++pos;
    }
    if (pos < spec.size() && spec[pos] >= '0' && spec[pos] <= '9') {
        int w = 0;
        while (pos < spec.size() && spec[pos] >= '0' && spec[pos] <= '9') {
            if (w < 1000000) w = w * 10 + (spec[pos] - '0');
            ++pos;
        }
        sp.width = w;
    }
    if (pos < spec.size() && spec[pos] == '.') {
        ++pos;
        int p = 0;
        while (pos < spec.size() && spec[pos] >= '0' && spec[pos] <= '9') {
            if (p < 1000000) p = p * 10 + (spec[pos] - '0');
            ++pos;
        }
        sp.prec = p;
    }
    if (pos < spec.size()) {
        sp.type = spec[pos];
    }
    return sp;
}

class Buf;

template <typename T, typename Enable = void>
struct Writer {
    static constexpr bool enabled = false;
    static constexpr bool quote_in_range = false;
};

template <typename T> struct is_seq_like : std::false_type {};
template <typename T, typename A> struct is_seq_like<std::vector<T, A>> : std::true_type {};
template <typename T, std::size_t N> struct is_seq_like<std::array<T, N>> : std::true_type {};
template <typename T, std::size_t E> struct is_seq_like<std::span<T, E>> : std::true_type {};

template <typename T> struct is_std_optional : std::false_type {};
template <typename T> struct is_std_optional<std::optional<T>> : std::true_type {};

template <typename T> struct is_std_expected : std::false_type {};
template <typename T, typename E> struct is_std_expected<std::expected<T, E>> : std::true_type {};

template <typename T> struct is_std_tuple : std::false_type {};
template <typename... Ts> struct is_std_tuple<std::tuple<Ts...>> : std::true_type {};
template <typename A, typename B> struct is_std_tuple<std::pair<A, B>> : std::true_type {};

template <typename T>
inline constexpr bool quote_in_range_v = []() constexpr {
    using D = std::decay_t<T>;
    if constexpr (std::is_same_v<D, std::string> || std::is_same_v<D, std::string_view> ||
                  std::is_same_v<D, const char*> || std::is_same_v<D, char*>) {
        return true;
    } else if constexpr (Writer<D>::enabled) {
        return Writer<D>::quote_in_range;
    } else {
        return false;
    }
}();

template <typename T>
inline void write_top(Buf& b, const T& v);
template <typename T>
inline void write_range_elem(Buf& b, const T& v);
template <typename T>
inline void write_value(Buf& b, const T& v);
template <typename T>
inline void write_spec(Buf& b, const T& v, Spec sp);

class Buf {
public:
    static constexpr std::size_t kInlineCap = 256;

    Buf() noexcept = default;
    Buf(const Buf&) = delete;
    auto operator=(const Buf&) -> Buf& = delete;
    Buf(Buf&&) = delete;
    auto operator=(Buf&&) -> Buf& = delete;

    auto lit(std::string_view sv) -> Buf& {
        if (sv.empty()) return *this;
        if (!spilled_) {
            if (inline_len_ + sv.size() <= kInlineCap) {
                std::memcpy(inline_ + inline_len_, sv.data(), sv.size());
                inline_len_ += sv.size();
                return *this;
            }
            overflow_.assign(inline_, inline_len_);
            spilled_ = true;
        }
        overflow_.append(sv.data(), sv.size());
        return *this;
    }

    auto lit(const char* s, std::size_t n) -> Buf& {
        return lit(s ? std::string_view(s, n) : std::string_view{});
    }

    auto push(char c) -> Buf& {
        if (!spilled_) {
            if (inline_len_ < kInlineCap) {
                inline_[inline_len_++] = c;
                return *this;
            }
            overflow_.assign(inline_, inline_len_);
            spilled_ = true;
        }
        overflow_.push_back(c);
        return *this;
    }

    auto repeat(char c, std::size_t n) -> Buf& {
        if (n == 0) return *this;
        if (!spilled_) {
            if (inline_len_ + n <= kInlineCap) {
                std::memset(inline_ + inline_len_, static_cast<unsigned char>(c), n);
                inline_len_ += n;
                return *this;
            }
            overflow_.assign(inline_, inline_len_);
            spilled_ = true;
        }
        overflow_.append(n, c);
        return *this;
    }

    template <typename T>
    auto val(const T& v) -> Buf& {
        write_top(*this, v);
        return *this;
    }

    template <typename T>
    auto fmt(const T& v, Spec sp) -> Buf& {
        write_spec(*this, v, sp);
        return *this;
    }

    [[nodiscard]] auto view() const noexcept -> std::string_view {
        return spilled_ ? std::string_view(overflow_) : std::string_view(inline_, inline_len_);
    }

    [[nodiscard]] auto str() -> std::string {
        if (spilled_) {
            spilled_ = false;
            inline_len_ = 0;
            return std::move(overflow_);
        }
        return std::string(inline_, inline_len_);
    }

    void print(std::FILE* f = stdout) const {
        const auto sv = view();
        if (!sv.empty()) {
            (void)std::fwrite(sv.data(), 1, sv.size(), f ? f : stdout);
        }
    }

    void println(std::FILE* f = stdout) {
        push('\n');
        print(f);
    }

private:
    char inline_[kInlineCap];
    std::size_t inline_len_ = 0;
    std::string overflow_{};
    bool spilled_ = false;
};

inline void println_empty(std::FILE* f = stdout) {
    (void)std::fwrite("\n", 1, 1, f ? f : stdout);
}

inline void print_lit(std::string_view s, std::FILE* f = stdout) {
    if (!s.empty()) {
        (void)std::fwrite(s.data(), 1, s.size(), f ? f : stdout);
    }
}

inline void println_lit(std::string_view s, std::FILE* f = stdout) {
    Buf b;
    b.lit(s).println(f);
}

namespace detail {

inline void write_utf8_cp(Buf& b, std::uint32_t cp) {
    char buf[4];
    std::size_t n = 0;
    if (cp <= 0x7Fu) {
        buf[0] = static_cast<char>(cp);
        n = 1;
    } else if (cp <= 0x7FFu) {
        buf[0] = static_cast<char>(0xC0u | (cp >> 6));
        buf[1] = static_cast<char>(0x80u | (cp & 0x3Fu));
        n = 2;
    } else if (cp <= 0xFFFFu && (cp < 0xD800u || cp > 0xDFFFu)) {
        buf[0] = static_cast<char>(0xE0u | (cp >> 12));
        buf[1] = static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu));
        buf[2] = static_cast<char>(0x80u | (cp & 0x3Fu));
        n = 3;
    } else if (cp <= 0x10FFFFu && (cp < 0xD800u || cp > 0xDFFFu)) {
        buf[0] = static_cast<char>(0xF0u | (cp >> 18));
        buf[1] = static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu));
        buf[2] = static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu));
        buf[3] = static_cast<char>(0x80u | (cp & 0x3Fu));
        n = 4;
    } else {
        buf[0] = static_cast<char>(0xEFu);
        buf[1] = static_cast<char>(0xBFu);
        buf[2] = static_cast<char>(0xBDu);
        n = 3;
    }
    b.lit(std::string_view(buf, n));
}

inline void write_aligned(Buf& b, std::string_view body, const Spec& sp,
                          char default_align, std::size_t prefix_len = 0, bool allow_zero = true) {
    if (sp.width <= 0 || body.size() >= static_cast<std::size_t>(sp.width)) {
        b.lit(body);
        return;
    }
    const std::size_t pad = static_cast<std::size_t>(sp.width) - body.size();
    if (allow_zero && sp.zero && sp.align == '\0') {
        if (prefix_len > 0 && prefix_len <= body.size()) {
            b.lit(body.substr(0, prefix_len)).repeat('0', pad).lit(body.substr(prefix_len));
        } else {
            b.repeat('0', pad).lit(body);
        }
        return;
    }
    const char al = sp.align ? sp.align : default_align;
    const char fl = sp.fill;
    if (al == '<') {
        b.lit(body).repeat(fl, pad);
    } else if (al == '^') {
        const std::size_t left = pad / 2;
        b.repeat(fl, left).lit(body).repeat(fl, pad - left);
    } else {
        b.repeat(fl, pad).lit(body);
    }
}

inline void write_quoted_escaped(Buf& b, std::string_view sv) {
    b.push('"');
    for (char c : sv) {
        if (c == '"' || c == '\\') b.push('\\');
        b.push(c);
    }
    b.push('"');
}

inline void write_debug_str(Buf& b, std::string_view sv, const Spec& sp) {
    Buf tmp;
    tmp.push('"');
    for (unsigned char uc : sv) {
        switch (uc) {
            case '"': tmp.lit("\\\""); break;
            case '\\': tmp.lit("\\\\"); break;
            case '\n': tmp.lit("\\n"); break;
            case '\r': tmp.lit("\\r"); break;
            case '\t': tmp.lit("\\t"); break;
            default:
                if (uc < 0x20u || uc == 0x7Fu) {
                    char esc[8];
                    std::snprintf(esc, sizeof(esc), "\\x%02x", static_cast<unsigned>(uc));
                    tmp.lit(esc);
                } else {
                    tmp.push(static_cast<char>(uc));
                }
                break;
        }
    }
    tmp.push('"');
    write_aligned(b, tmp.view(), sp, '<', 0, false);
}

inline void write_str_view_spec(Buf& b, std::string_view sv, const Spec& sp) {
    if (sp.is_default()) {
        b.lit(sv);
        return;
    }
    if (sp.type == '?') {
        write_debug_str(b, sv, sp);
        return;
    }
    if (sp.prec >= 0 && static_cast<std::size_t>(sp.prec) < sv.size()) {
        sv = sv.substr(0, static_cast<std::size_t>(sp.prec));
    }
    write_aligned(b, sv, sp, '<', 0, false);
}

template <typename I>
inline void write_int_spec(Buf& b, I v, const Spec& sp) {
    static_assert(std::is_integral_v<I>);
    if (sp.is_default()) {
        char raw[64];
        auto res = std::to_chars(raw, raw + sizeof(raw), v, 10);
        b.lit(std::string_view(raw, static_cast<std::size_t>(res.ptr - raw)));
        return;
    }
    if (sp.type == 'c') {
        char ch_buf[4];
        std::size_t ch_len = 0;
        const auto ucp = static_cast<std::uint32_t>(v);
        if (ucp <= 0x7Fu) {
            ch_buf[0] = static_cast<char>(ucp);
            ch_len = 1;
        } else {
            Buf tmp;
            write_utf8_cp(tmp, ucp);
            write_aligned(b, tmp.view(), sp, '<', 0, false);
            return;
        }
        write_aligned(b, std::string_view(ch_buf, ch_len), sp, '<', 0, false);
        return;
    }
    using U = std::make_unsigned_t<I>;
    bool neg = false;
    U mag = 0;
    if constexpr (std::is_signed_v<I>) {
        if (v < 0) {
            neg = true;
            mag = static_cast<U>(0) - static_cast<U>(v);
        } else {
            mag = static_cast<U>(v);
        }
    } else {
        mag = static_cast<U>(v);
    }

    int base = 10;
    bool upper = false;
    std::string_view alt_prefix{};
    switch (sp.type) {
        case 'b': base = 2; alt_prefix = "0b"; break;
        case 'B': base = 2; upper = true; alt_prefix = "0B"; break;
        case 'o': base = 8; alt_prefix = "0"; break;
        case 'x': base = 16; alt_prefix = "0x"; break;
        case 'X': base = 16; upper = true; alt_prefix = "0X"; break;
        case 'd':
        case '\0':
        default: base = 10; break;
    }

    char out[96];
    std::size_t prefix_len = 0;
    if (neg) {
        out[prefix_len++] = '-';
    } else if (sp.sign == '+' || sp.sign == ' ') {
        out[prefix_len++] = sp.sign;
    }
    if (sp.alt && !alt_prefix.empty()) {
        if (!(base == 8 && mag == 0)) {
            std::memcpy(out + prefix_len, alt_prefix.data(), alt_prefix.size());
            prefix_len += alt_prefix.size();
        }
    }
    auto res = std::to_chars(out + prefix_len, out + sizeof(out), mag, base);
    const std::size_t total = static_cast<std::size_t>(res.ptr - out);
    if (upper) {
        for (std::size_t i = prefix_len; i < total; ++i) {
            if (out[i] >= 'a' && out[i] <= 'f') out[i] = static_cast<char>(out[i] - 'a' + 'A');
        }
    }
    write_aligned(b, std::string_view(out, total), sp, '>', prefix_len, true);
}

inline void uppercase_ascii(char* begin, char* end) noexcept {
    for (char* p = begin; p < end; ++p) {
        if (*p >= 'a' && *p <= 'z') *p = static_cast<char>(*p - 'a' + 'A');
    }
}

template <typename T>
concept has_to_chars_fp =
    (!std::is_same_v<T, long double>) &&
    requires(char* p, T v, std::chars_format fmt, int prec) {
        std::to_chars(p, p, v);
        std::to_chars(p, p, v, fmt);
        std::to_chars(p, p, v, fmt, prec);
    };

template <typename F>
inline void write_float_spec(Buf& b, F v, const Spec& sp) {
    static_assert(std::is_floating_point_v<F>);
    const bool upper = (sp.type == 'F' || sp.type == 'E' || sp.type == 'G' || sp.type == 'A');
    const bool is_neg = std::signbit(v);

    if (std::isnan(v) || std::isinf(v)) {
        char raw[16];
        std::size_t pos = 0;
        std::size_t prefix_len = 0;
        if (is_neg) {
            raw[pos++] = '-';
            prefix_len = 1;
        } else if (sp.sign == '+' || sp.sign == ' ') {
            raw[pos++] = sp.sign;
            prefix_len = 1;
        }
        const char* word = std::isnan(v) ? (upper ? "NAN" : "nan") : (upper ? "INF" : "inf");
        std::memcpy(raw + pos, word, 3);
        pos += 3;
        write_aligned(b, std::string_view(raw, pos), sp, '>', prefix_len, false);
        return;
    }

    const F mag = std::fabs(v);
    char sign_ch = '\0';
    if (is_neg) sign_ch = '-';
    else if (sp.sign == '+' || sp.sign == ' ') sign_ch = sp.sign;
    const std::size_t prefix_len = (sign_ch != '\0') ? 1u : 0u;

    auto format_into = [&](char* dst, std::size_t cap) -> std::pair<bool, std::size_t> {
        std::size_t pos = 0;
        if (sign_ch != '\0') dst[pos++] = sign_ch;

        if constexpr (has_to_chars_fp<F>) {
            const bool use_snprintf_alt = sp.alt && (sp.type == 'g' || sp.type == 'G');
            if (!use_snprintf_alt) {
                std::to_chars_result r{};
                if (sp.type == '\0' && sp.prec < 0) {
                    r = std::to_chars(dst + pos, dst + cap, mag);
                } else {
                    std::chars_format fmt_kind = std::chars_format::general;
                    int prec = sp.prec;
                    switch (sp.type) {
                        case 'f':
                        case 'F':
                            fmt_kind = std::chars_format::fixed;
                            if (prec < 0) prec = 6;
                            break;
                        case 'e':
                        case 'E':
                            fmt_kind = std::chars_format::scientific;
                            if (prec < 0) prec = 6;
                            break;
                        case 'a':
                        case 'A':
                            fmt_kind = std::chars_format::hex;
                            break;
                        case 'g':
                        case 'G':
                        default:
                            fmt_kind = std::chars_format::general;
                            if (prec < 0) prec = 6;
                            break;
                    }
                    r = (prec >= 0) ? std::to_chars(dst + pos, dst + cap, mag, fmt_kind, prec)
                                    : std::to_chars(dst + pos, dst + cap, mag, fmt_kind);
                }
                if (r.ec == std::errc::value_too_large) return {false, 0};
                if (r.ec == std::errc{}) {
                    if (sp.alt && (sp.type == 'f' || sp.type == 'F' || sp.type == 'e' || sp.type == 'E' ||
                                   sp.type == 'a' || sp.type == 'A')) {
                        bool has_dot = false;
                        char* exp_pos = r.ptr;
                        for (char* p = dst + pos; p < r.ptr; ++p) {
                            if (*p == '.') { has_dot = true; break; }
                            if (*p == 'e' || *p == 'p') { exp_pos = p; break; }
                        }
                        if (!has_dot) {
                            if (static_cast<std::size_t>(r.ptr - dst) + 1 >= cap) return {false, 0};
                            std::memmove(exp_pos + 1, exp_pos, static_cast<std::size_t>(r.ptr - exp_pos));
                            *exp_pos = '.';
                            ++r.ptr;
                        }
                    }
                    if (upper) uppercase_ascii(dst + pos, r.ptr);
                    return {true, static_cast<std::size_t>(r.ptr - dst)};
                }
            }
        }
        char printf_fmt[16];
        std::size_t fi = 0;
        printf_fmt[fi++] = '%';
        if (sp.alt) printf_fmt[fi++] = '#';
        const int eff_prec = (sp.type == '\0' && sp.prec < 0)
            ? (std::is_same_v<F, float> ? 9 : 17)
            : sp.prec;
        if (eff_prec >= 0) {
            printf_fmt[fi++] = '.';
            printf_fmt[fi++] = '*';
        }
        if constexpr (std::is_same_v<F, long double>) printf_fmt[fi++] = 'L';
        const char pt = sp.type ? sp.type : 'g';
        printf_fmt[fi++] = pt;
        printf_fmt[fi] = '\0';
        int written = (eff_prec >= 0)
            ? std::snprintf(dst + pos, cap - pos, printf_fmt, eff_prec, mag)
            : std::snprintf(dst + pos, cap - pos, printf_fmt, mag);
        if (written < 0) return {true, pos};
        if (pos + static_cast<std::size_t>(written) >= cap) return {false, pos + static_cast<std::size_t>(written) + 1};
        if (upper) uppercase_ascii(dst + pos, dst + pos + written);
        return {true, pos + static_cast<std::size_t>(written)};
    };

    char stack_buf[128];
    auto [ok, len] = format_into(stack_buf, sizeof(stack_buf));
    if (ok) {
        write_aligned(b, std::string_view(stack_buf, len), sp, '>', prefix_len, true);
        return;
    }
    std::string heap_buf(len > 256 ? len : 512, '\0');
    for (int tries = 0; tries < 4; ++tries) {
        auto [hok, hlen] = format_into(heap_buf.data(), heap_buf.size());
        if (hok) {
            write_aligned(b, std::string_view(heap_buf.data(), hlen), sp, '>', prefix_len, true);
            return;
        }
        heap_buf.resize(hlen > heap_buf.size() ? hlen + 32 : heap_buf.size() * 2);
    }
}

template <typename T>
inline void write_seq_elems(Buf& b, const T& seq, bool as_range_elem) {
    b.push('[');
    bool first = true;
    for (auto&& elem : seq) {
        if (!first) b.lit(", ");
        first = false;
        using Elem = typename std::decay_t<T>::value_type;
        if constexpr (std::is_same_v<Elem, bool>) {
            bool bv = elem;
            if (as_range_elem) write_range_elem(b, bv);
            else write_value(b, bv);
        } else {
            if (as_range_elem) write_range_elem(b, elem);
            else write_value(b, elem);
        }
    }
    b.push(']');
}

template <typename T>
inline void write_tuple_elems(Buf& b, const T& tup, bool as_range_elem) {
    b.push('(');
    std::size_t idx = 0;
    std::apply([&](const auto&... elems) {
        (([&] {
            if (idx++ > 0) b.lit(", ");
            if (as_range_elem) write_range_elem(b, elems);
            else write_value(b, elems);
        }()), ...);
    }, tup);
    b.push(')');
}

} // namespace detail

template <typename T>
inline void write_value(Buf& b, const T& v) {
    using D = std::decay_t<T>;
    if constexpr (std::is_same_v<D, bool>) {
        b.lit(v ? "true" : "false");
    } else if constexpr (std::is_same_v<D, char>) {
        b.push(v);
    } else if constexpr (std::is_same_v<D, std::string> || std::is_same_v<D, std::string_view>) {
        b.lit(std::string_view(v));
    } else if constexpr (std::is_same_v<D, const char*> || std::is_same_v<D, char*>) {
        if (v) b.lit(std::string_view(v));
    } else if constexpr (std::is_same_v<D, std::nullptr_t>) {
        b.lit("0x0");
    } else if constexpr (Writer<D>::enabled) {
        Writer<D>::write(b, v);
    } else if constexpr (is_std_optional<D>::value) {
        if (!v.has_value()) {
            b.lit("none");
        } else {
            b.lit("some(");
            write_value(b, *v);
            b.push(')');
        }
    } else if constexpr (is_std_expected<D>::value) {
        if (!v.has_value()) {
            b.lit("err(");
            write_value(b, v.error());
            b.push(')');
        } else if constexpr (std::is_void_v<typename D::value_type>) {
            b.lit("ok()");
        } else {
            b.lit("ok(");
            write_value(b, *v);
            b.push(')');
        }
    } else if constexpr (is_seq_like<D>::value) {
        detail::write_seq_elems(b, v, false);
    } else if constexpr (is_std_tuple<D>::value) {
        detail::write_tuple_elems(b, v, false);
    } else if constexpr (std::is_integral_v<D>) {
        detail::write_int_spec(b, v, Spec{});
    } else if constexpr (std::is_floating_point_v<D>) {
        detail::write_float_spec(b, v, Spec{});
    } else if constexpr (std::is_enum_v<D>) {
        detail::write_int_spec(b, static_cast<std::underlying_type_t<D>>(v), Spec{});
    } else if constexpr (std::is_pointer_v<D>) {
        Spec ptr_sp;
        ptr_sp.type = 'x';
        ptr_sp.alt = true;
        detail::write_int_spec(b, reinterpret_cast<std::uintptr_t>(v), ptr_sp);
    } else {
        b.lit("<...>");
    }
}

template <typename T>
inline void write_range_elem(Buf& b, const T& v) {
    using D = std::decay_t<T>;
    if constexpr (is_seq_like<D>::value) {
        detail::write_seq_elems(b, v, true);
    } else if constexpr (is_std_tuple<D>::value) {
        detail::write_tuple_elems(b, v, true);
    } else if constexpr (std::is_same_v<D, char>) {
        b.push('\'');
        if (v == '\'' || v == '\\') b.push('\\');
        b.push(v);
        b.push('\'');
    } else if constexpr (quote_in_range_v<D>) {
        if constexpr (std::is_same_v<D, std::string> || std::is_same_v<D, std::string_view>) {
            detail::write_quoted_escaped(b, std::string_view(v));
        } else if constexpr (std::is_same_v<D, const char*> || std::is_same_v<D, char*>) {
            detail::write_quoted_escaped(b, v ? std::string_view(v) : std::string_view{});
        } else {
            Buf tmp;
            Writer<D>::write(tmp, v);
            detail::write_quoted_escaped(b, tmp.view());
        }
    } else {
        write_value(b, v);
    }
}

template <typename T>
inline void write_top(Buf& b, const T& v) {
    using D = std::decay_t<T>;
    if constexpr (is_seq_like<D>::value) {
        detail::write_seq_elems(b, v, true);
    } else if constexpr (is_std_tuple<D>::value) {
        detail::write_tuple_elems(b, v, true);
    } else {
        write_value(b, v);
    }
}

template <typename T>
inline void write_spec(Buf& b, const T& v, Spec sp) {
    if (sp.is_default()) {
        write_top(b, v);
        return;
    }
    using D = std::decay_t<T>;
    if constexpr (std::is_same_v<D, bool>) {
        if (sp.type == 'd' || sp.type == 'b' || sp.type == 'B' ||
            sp.type == 'o' || sp.type == 'x' || sp.type == 'X') {
            detail::write_int_spec(b, static_cast<int>(v ? 1 : 0), sp);
        } else if (sp.type == '?') {
            detail::write_aligned(b, v ? "true" : "false", sp, '<', 0, false);
        } else {
            detail::write_str_view_spec(b, v ? "true" : "false", sp);
        }
    } else if constexpr (std::is_same_v<D, char>) {
        if (sp.type == 'd' || sp.type == 'b' || sp.type == 'B' ||
            sp.type == 'o' || sp.type == 'x' || sp.type == 'X') {
            detail::write_int_spec(b, static_cast<unsigned char>(v), sp);
        } else {
            detail::write_aligned(b, std::string_view(&v, 1), sp, '<', 0, false);
        }
    } else if constexpr (std::is_same_v<D, std::string> || std::is_same_v<D, std::string_view>) {
        detail::write_str_view_spec(b, std::string_view(v), sp);
    } else if constexpr (std::is_same_v<D, const char*> || std::is_same_v<D, char*>) {
        detail::write_str_view_spec(b, v ? std::string_view(v) : std::string_view{}, sp);
    } else if constexpr (std::is_integral_v<D>) {
        detail::write_int_spec(b, v, sp);
    } else if constexpr (std::is_floating_point_v<D>) {
        detail::write_float_spec(b, v, sp);
    } else if constexpr (std::is_enum_v<D>) {
        detail::write_int_spec(b, static_cast<std::underlying_type_t<D>>(v), sp);
    } else if constexpr (std::is_pointer_v<D>) {
        Spec psp = sp;
        if (psp.type == '\0' || psp.type == 'p') {
            psp.type = 'x';
            psp.alt = true;
        } else if (psp.type == 'P') {
            psp.type = 'X';
            psp.alt = true;
        }
        detail::write_int_spec(b, reinterpret_cast<std::uintptr_t>(v), psp);
    } else if constexpr (Writer<D>::enabled && requires { Writer<D>::write_spec(b, v, sp); }) {
        Writer<D>::write_spec(b, v, sp);
    } else {
        Buf tmp;
        write_top(tmp, v);
        detail::write_str_view_spec(b, tmp.view(), sp);
    }
}

template <typename T>
[[nodiscard]] inline auto to_str(const T& v) -> std::string {
    Buf b;
    write_top(b, v);
    return b.str();
}

template <typename T>
inline constexpr bool is_formattable_v = []() constexpr {
    using D = std::decay_t<T>;
    if constexpr (std::is_arithmetic_v<D> || std::is_enum_v<D> || std::is_pointer_v<D> ||
                  std::is_same_v<D, std::nullptr_t> ||
                  std::is_same_v<D, std::string> || std::is_same_v<D, std::string_view> ||
                  Writer<D>::enabled || is_seq_like<D>::value || is_std_tuple<D>::value ||
                  is_std_optional<D>::value || is_std_expected<D>::value) {
        return true;
    } else {
        return false;
    }
}();

// --- Runtime Format String Support (vformat_to) ---
struct DynArg {
    const void* ptr = nullptr;
    void (*write)(Buf&, const void*, Spec) = nullptr;
};

template <typename T>
[[nodiscard]] inline auto make_dyn_arg(const T& v) noexcept -> DynArg {
    return DynArg{
        static_cast<const void*>(&v),
        [](Buf& b, const void* p, Spec sp) {
            write_spec(b, *static_cast<const T*>(p), sp);
        }
    };
}

inline void vformat_to(Buf& out, std::string_view fmt, std::span<const DynArg> args) {
    std::size_t next_auto = 0;
    std::size_t i = 0;
    std::size_t lit_start = 0;
    while (i < fmt.size()) {
        if (fmt[i] == '{') {
            if (i > lit_start) out.lit(fmt.substr(lit_start, i - lit_start));
            if (i + 1 < fmt.size() && fmt[i + 1] == '{') {
                out.push('{');
                i += 2;
                lit_start = i;
                continue;
            }
            const std::size_t close = fmt.find('}', i + 1);
            if (close == std::string_view::npos) {
                out.lit(fmt.substr(i));
                return;
            }
            const std::string_view inside = fmt.substr(i + 1, close - (i + 1));
            const std::size_t colon = inside.find(':');
            const std::string_view idx_part = (colon == std::string_view::npos) ? inside : inside.substr(0, colon);
            const std::string_view spec_part = (colon == std::string_view::npos) ? std::string_view{} : inside.substr(colon + 1);

            std::size_t arg_idx = 0;
            if (idx_part.empty()) {
                arg_idx = next_auto++;
            } else {
                std::size_t parsed = 0;
                bool ok = true;
                for (char ch : idx_part) {
                    if (ch < '0' || ch > '9') { ok = false; break; }
                    parsed = parsed * 10 + static_cast<std::size_t>(ch - '0');
                }
                arg_idx = ok ? parsed : args.size();
            }
            if (arg_idx < args.size() && args[arg_idx].write != nullptr) {
                args[arg_idx].write(out, args[arg_idx].ptr, parse_spec(spec_part));
            } else {
                out.lit("<arg?>");
            }
            i = close + 1;
            lit_start = i;
        } else if (fmt[i] == '}') {
            if (i > lit_start) out.lit(fmt.substr(lit_start, i - lit_start));
            if (i + 1 < fmt.size() && fmt[i + 1] == '}') {
                out.push('}');
                i += 2;
                lit_start = i;
            } else {
                out.push('}');
                ++i;
                lit_start = i;
            }
        } else {
            ++i;
        }
    }
    if (i > lit_start) out.lit(fmt.substr(lit_start, i - lit_start));
}

template <typename... Args>
[[nodiscard]] inline auto vformat_str(std::string_view fmt, const Args&... args) -> std::string {
    Buf b;
    if constexpr (sizeof...(Args) == 0) {
        vformat_to(b, fmt, {});
    } else {
        const std::array<DynArg, sizeof...(Args)> dargs{make_dyn_arg(args)...};
        vformat_to(b, fmt, dargs);
    }
    return b.str();
}

} // namespace cfire::rt_fmt
