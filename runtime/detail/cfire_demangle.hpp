#pragma once
// runtime/detail/cfire_demangle.hpp — Zero-Allocation Async-Signal-Safe Cfire Symbol Demangler & Frame Filter

#include "../cfire_abi.h"

#include <cstddef>
#include <cstring>
#include <string>
#include <string_view>

namespace cfire::detail::demangle {

struct BufWriter {
    char* data = nullptr;
    std::size_t cap = 0;
    std::size_t len = 0;

    void push(char c) noexcept {
        if (len + 1 < cap) {
            data[len++] = c;
            data[len] = '\0';
        }
    }

    void append(const char* s, std::size_t n) noexcept {
        if (!s || n == 0 || cap == 0 || len + 1 >= cap) return;
        std::size_t avail = cap - 1 - len;
        std::size_t take = n < avail ? n : avail;
        std::memcpy(data + len, s, take);
        len += take;
        data[len] = '\0';
    }

    void append_sv(std::string_view sv) noexcept { append(sv.data(), sv.size()); }

    void set_sv(std::string_view sv) noexcept {
        len = 0;
        if (cap > 0) data[0] = '\0';
        append_sv(sv);
    }

    [[nodiscard]] auto view() const noexcept -> std::string_view {
        return std::string_view(data, len);
    }
};

[[nodiscard]] inline auto is_digit_ch(char c) noexcept -> bool {
    return c >= '0' && c <= '9';
}

[[nodiscard]] inline auto parse_uint(const char*& p) noexcept -> std::size_t {
    std::size_t v = 0;
    while (is_digit_ch(*p)) {
        v = v * 10 + static_cast<std::size_t>(*p - '0');
        ++p;
    }
    return v;
}

[[nodiscard]] inline auto sv_starts_with(std::string_view s, std::string_view p) noexcept -> bool {
    return s.size() >= p.size() && std::memcmp(s.data(), p.data(), p.size()) == 0;
}

[[nodiscard]] inline auto sv_contains(std::string_view s, std::string_view sub) noexcept -> bool {
    if (sub.empty()) return true;
    if (s.size() < sub.size()) return false;
    for (std::size_t i = 0; i + sub.size() <= s.size(); ++i) {
        if (std::memcmp(s.data() + i, sub.data(), sub.size()) == 0) return true;
    }
    return false;
}

inline void skip_abi_tags(const char*& p) noexcept {
    while (*p == 'B' && is_digit_ch(p[1])) {
        ++p;
        std::size_t n = parse_uint(p);
        while (n > 0 && *p) { ++p; --n; }
    }
}

inline void skip_template_args(const char*& p, int depth = 0) noexcept {
    if (*p != 'I' || depth > 16) return;
    ++p; // 'I'
    while (*p && *p != 'E') {
        if (*p == 'I') {
            skip_template_args(p, depth + 1);
        } else if (*p == 'N' || *p == 'Z' || *p == 'L') {
            int nested = 1;
            ++p;
            while (*p && nested > 0) {
                if (*p == 'I') {
                    skip_template_args(p, depth + 1);
                } else if (*p == 'N' || *p == 'Z' || *p == 'L') {
                    ++nested;
                    ++p;
                } else if (*p == 'E') {
                    --nested;
                    ++p;
                } else if (is_digit_ch(*p)) {
                    std::size_t n = parse_uint(p);
                    while (n > 0 && *p) { ++p; --n; }
                } else {
                    ++p;
                }
            }
        } else if (is_digit_ch(*p)) {
            std::size_t n = parse_uint(p);
            while (n > 0 && *p) { ++p; --n; }
        } else {
            ++p;
        }
    }
    if (*p == 'E') ++p;
}

inline void translate_cfire_ident(std::string_view name, std::string_view recv_type, std::string_view active_test_name, BufWriter& w) noexcept {
    if (name.empty()) return;

    // Strip any trailing " (closure)" temporarily so enclosed function names are translated cleanly.
    bool is_closure = false;
    static constexpr std::string_view kClos = " (closure)";
    if (name.size() > kClos.size() &&
        std::memcmp(name.data() + name.size() - kClos.size(), kClos.data(), kClos.size()) == 0) {
        is_closure = true;
        name = name.substr(0, name.size() - kClos.size());
    }

    auto emit_closure_suffix = [&]() noexcept {
        if (is_closure) w.append_sv(" (closure)");
    };

    // Strip `::operator()` remnants if any.
    static constexpr std::string_view kOpCall = "::operator()";
    if (name.size() > kOpCall.size() &&
        std::memcmp(name.data() + name.size() - kOpCall.size(), kOpCall.data(), kOpCall.size()) == 0) {
        name = name.substr(0, name.size() - kOpCall.size());
        is_closure = true;
    }

    // Strip Flat-C11 emitter prefix `cfire_f_<digits>_` and map `cfire_user_main` -> `main`.
    if (sv_starts_with(name, "cfire_f_")) {
        std::string_view rem = name.substr(8);
        std::size_t digits = 0;
        while (digits < rem.size() && is_digit_ch(rem[digits])) ++digits;
        if (digits > 0 && digits < rem.size() && rem[digits] == '_') {
            name = rem.substr(digits + 1);
        }
    }
    if (name == "cfire_user_main") {
        w.append_sv("main");
        emit_closure_suffix();
        return;
    }

    // Internal test runners stay recognizable so the filter can hide them cleanly.
    if (sv_starts_with(name, "__cfire_test_runner_") ||
        sv_starts_with(name, "__cfire_bench_runner_") ||
        sv_starts_with(name, "__cfire_fuzz_runner_")) {
        w.append_sv(name);
        emit_closure_suffix();
        return;
    }

    if (sv_starts_with(name, "__cfire_test_")) {
        if (!active_test_name.empty()) {
            w.append_sv("test \"");
            w.append_sv(active_test_name);
            w.push('"');
        } else {
            w.append_sv("test ");
            w.append_sv(name.substr(13));
        }
        emit_closure_suffix();
        return;
    }
    if (sv_starts_with(name, "__cfire_bench_")) {
        if (!active_test_name.empty()) {
            w.append_sv("bench \"");
            w.append_sv(active_test_name);
            w.push('"');
        } else {
            w.append_sv("bench ");
            w.append_sv(name.substr(14));
        }
        emit_closure_suffix();
        return;
    }
    if (sv_starts_with(name, "__cfire_fuzz_")) {
        if (!active_test_name.empty()) {
            w.append_sv("fuzz \"");
            w.append_sv(active_test_name);
            w.push('"');
        } else {
            w.append_sv("fuzz ");
            w.append_sv(name.substr(13));
        }
        emit_closure_suffix();
        return;
    }

    // cfire_pkg_<pkg>__cfire_ctor_<Type> / cfire_pkg_<pkg>__<fn> and cfire_std_<mod>__<fn>
    if (sv_starts_with(name, "cfire_pkg_") || sv_starts_with(name, "cfire_std_")) {
        std::string_view rest = name.substr(10);
        std::size_t sep = std::string_view::npos;
        for (std::size_t i = 0; i + 1 < rest.size(); ++i) {
            if (rest[i] == '_' && rest[i + 1] == '_') { sep = i; break; }
        }
        if (sep != std::string_view::npos) {
            std::string_view pkg = rest.substr(0, sep);
            std::string_view fn = rest.substr(sep + 2);
            w.append_sv(pkg);
            w.push('.');
            if (sv_starts_with(fn, "cfire_ctor_")) {
                w.append_sv(fn.substr(11));
                w.append_sv(".make");
            } else {
                w.append_sv(fn);
            }
            emit_closure_suffix();
            return;
        }
    }

    if (sv_starts_with(name, "cfire_ctor_")) {
        w.append_sv(name.substr(11));
        w.append_sv(".make");
        emit_closure_suffix();
        return;
    }

    if (sv_starts_with(name, "cfire_method_")) {
        std::string_view m = name.substr(13);
        if (!recv_type.empty() && !sv_starts_with(recv_type, "std::")) {
            // Translate cfire_pkg_<p>__<Type> / cfire_std_<m>__<Type> inside receiver type as well.
            if (sv_starts_with(recv_type, "cfire_pkg_") || sv_starts_with(recv_type, "cfire_std_")) {
                char tmp[160];
                BufWriter tw{tmp, sizeof(tmp), 0};
                translate_cfire_ident(recv_type, {}, {}, tw);
                w.append_sv(tw.view());
            } else {
                w.append_sv(recv_type);
            }
            w.push('.');
        }
        w.append_sv(m);
        emit_closure_suffix();
        return;
    }

    // Method implementations emitted as <Type>__<method> (single leading identifier, non-underscored).
    if (name[0] != '_' && !sv_contains(name, "::")) {
        for (std::size_t i = 1; i + 2 < name.size(); ++i) {
            if (name[i] == '_' && name[i + 1] == '_') {
                // Only convert if first segment starts uppercase (Type__method convention)
                // so snake_case names with '__' stay intact.
                if (name[0] >= 'A' && name[0] <= 'Z') {
                    w.append_sv(name.substr(0, i));
                    w.push('.');
                    w.append_sv(name.substr(i + 2));
                    emit_closure_suffix();
                    return;
                }
                break;
            }
        }
    }

    w.append_sv(name);
    emit_closure_suffix();
}

// Reads a simple first-parameter type name from an Itanium encoding (used to turn cfire_method_foo into Type.foo).
inline void extract_itanium_first_param_type(const char* p, BufWriter& out) noexcept {
    while (*p == 'R' || *p == 'P' || *p == 'O' || *p == 'K' || *p == 'V') ++p;
    if (is_digit_ch(*p)) {
        std::size_t n = parse_uint(p);
        skip_abi_tags(p);
        out.append(p, n);
        return;
    }
    if (*p == 'N') {
        ++p;
        while (*p == 'K' || *p == 'V' || *p == 'r') ++p;
        if (*p == 'S' && p[1] == 't') {
            out.append_sv("std::");
            return;
        }
        bool first = true;
        while (*p && *p != 'E') {
            if (is_digit_ch(*p)) {
                std::size_t n = parse_uint(p);
                skip_abi_tags(p);
                if (!first) out.append_sv("::");
                out.append(p, n);
                p += n;
                first = false;
            } else if (*p == 'I') {
                skip_template_args(p);
            } else {
                break;
            }
        }
    }
}

inline auto parse_itanium_encoding(const char*& p, BufWriter& w, int depth = 0) noexcept -> bool {
    if (!p || !*p || depth > 12) return false;

    if (*p == 'Z') {
        // Local name: Z <enclosing-encoding> E [s | <entity-name>]
        ++p;
        char outer_buf[192]{};
        BufWriter ow{outer_buf, sizeof(outer_buf), 0};
        if (!parse_itanium_encoding(p, ow, depth + 1)) return false;
        while (*p && *p != 'E') {
            if (*p == 'I') skip_template_args(p);
            else ++p;
        }
        if (*p == 'E') ++p;
        // Skip discriminator 's', 'S', or local nested entity (closures `$_0`, `Ul...E_`)
        w.append_sv(ow.view());
        w.append_sv(" (closure)");
        return true;
    }

    if (*p == 'N') {
        ++p;
        while (*p == 'r' || *p == 'V' || *p == 'K' || *p == 'O' || *p == 'R') ++p;
        bool first = true;
        bool has_closure = false;
        if (*p == 'S' && p[1] == 't') {
            w.append_sv("std");
            p += 2;
            first = false;
        }
        while (*p && *p != 'E') {
            if (*p == 'Z') {
                // Z inside nested name shouldn't normally occur, break cleanly
                break;
            } else if (*p == 'S') {
                ++p;
                if (*p == 't') {
                    if (!first) w.append_sv("::");
                    w.append_sv("std");
                    ++p;
                    first = false;
                } else if (*p == 'a') {
                    if (!first) w.append_sv("::");
                    w.append_sv("std::allocator");
                    ++p;
                    first = false;
                } else if (*p == 's' || *p == 'b') {
                    if (!first) w.append_sv("::");
                    w.append_sv("std::string");
                    ++p;
                    first = false;
                } else {
                    while (*p && *p != '_') ++p;
                    if (*p == '_') ++p;
                }
            } else if (*p == 'U' && p[1] == 't') {
                p += 2;
                while (*p && *p != '_') ++p;
                if (*p == '_') ++p;
                has_closure = true;
            } else if (*p == 'U' && p[1] == 'l') {
                has_closure = true;
                break;
            } else if (*p == 'I') {
                skip_template_args(p);
            } else if ((*p == 'C' || *p == 'D') && is_digit_ch(p[1])) {
                p += 2;
            } else if (*p == 'c' && p[1] == 'l') {
                p += 2;
                has_closure = true;
            } else if (is_digit_ch(*p)) {
                std::size_t n = parse_uint(p);
                skip_abi_tags(p);
                std::string_view seg(p, n);
                p += n;
                if (sv_starts_with(seg, "$_")) {
                    has_closure = true;
                } else {
                    if (!first) w.append_sv("::");
                    w.append_sv(seg);
                    first = false;
                }
            } else {
                break;
            }
        }
        if (*p == 'E') ++p;
        if (has_closure && w.len > 0) w.append_sv(" (closure)");
        return w.len > 0;
    }

    if (is_digit_ch(*p)) {
        std::size_t n = parse_uint(p);
        skip_abi_tags(p);
        w.append(p, n);
        p += n;
        if (*p == 'I') skip_template_args(p);
        return w.len > 0;
    }

    return false;
}

// Clean an already-C++-demangled signature string (e.g. from atos / c++filt / DbgHelp).
inline void clean_cpp_signature(std::string_view raw, BufWriter& w) noexcept {
    // Strip trailing ` const`
    static constexpr std::string_view kConst = " const";
    while (raw.size() > kConst.size() &&
           std::memcmp(raw.data() + raw.size() - kConst.size(), kConst.data(), kConst.size()) == 0) {
        raw = raw.substr(0, raw.size() - kConst.size());
    }

    // Handle lambda signatures like `part2(long)::$_0::operator()(...)` or `main::$_0::operator()()`
    bool is_closure = false;
    if (sv_contains(raw, "::operator()") || sv_contains(raw, "::$_") || sv_contains(raw, "::{lambda")) {
        is_closure = true;
    }

    // If parameter list `(...)` exists at the end, strip balanced trailing parameter list.
    if (!raw.empty() && raw.back() == ')') {
        int depth = 0;
        std::size_t open_pos = std::string_view::npos;
        for (std::size_t i = raw.size(); i > 0; --i) {
            char c = raw[i - 1];
            if (c == ')') ++depth;
            else if (c == '(') {
                --depth;
                if (depth == 0) {
                    open_pos = i - 1;
                    break;
                }
            }
        }
        if (open_pos != std::string_view::npos && open_pos > 0) {
            // Check for `::operator()` where open_pos is operator()'s parens: keep stripping outer before ::operator()
            raw = raw.substr(0, open_pos);
        }
    }

    // Cut `::operator`, `::$_...`, `::{lambda...}` suffix for clean outer function name
    for (std::string_view marker : {"::operator", "::$_", "::{lambda"}) {
        for (std::size_t i = 0; i + marker.size() <= raw.size(); ++i) {
            if (std::memcmp(raw.data() + i, marker.data(), marker.size()) == 0) {
                raw = raw.substr(0, i);
                is_closure = true;
                break;
            }
        }
    }

    // Also strip trailing parameter parens of the outer function before `::$_` (`part2(long long)` -> `part2`)
    if (!raw.empty() && raw.back() == ')') {
        int depth = 0;
        for (std::size_t i = raw.size(); i > 0; --i) {
            char c = raw[i - 1];
            if (c == ')') ++depth;
            else if (c == '(') {
                --depth;
                if (depth == 0) {
                    raw = raw.substr(0, i - 1);
                    break;
                }
            }
        }
    }

    // Strip template angle brackets `<...>` on the symbol name if any
    if (!raw.empty() && raw.back() == '>') {
        int depth = 0;
        for (std::size_t i = raw.size(); i > 0; --i) {
            char c = raw[i - 1];
            if (c == '>') ++depth;
            else if (c == '<') {
                --depth;
                if (depth == 0 && i - 1 > 0) {
                    raw = raw.substr(0, i - 1);
                    break;
                }
            }
        }
    }

    // If there's a return type separated by space before identifier (e.g. "auto foo"), take trailing word
    std::size_t sp = raw.rfind(' ');
    if (sp != std::string_view::npos && sp + 1 < raw.size()) {
        raw = raw.substr(sp + 1);
    }

    w.append_sv(raw);
    if (is_closure && !raw.empty()) w.append_sv(" (closure)");
}

// Primary zero-allocation demangler entry point.
// Converts an Itanium C++ symbol or C++/OS symbol into a clean cfire function/method/test label.
inline auto demangle_cfire_symbol(
    const char* raw,
    char* out,
    std::size_t cap,
    std::string_view active_test_name = {}
) noexcept -> std::size_t {
    if (!out || cap == 0) return 0;
    out[0] = '\0';
    if (!raw || !*raw) return 0;

    std::string_view sv(raw);
    // Strip one leading underscore if Mach-O prefixed Itanium `__Z...`
    if (sv.size() >= 3 && sv[0] == '_' && sv[1] == '_' && sv[2] == 'Z') {
        sv.remove_prefix(1);
    }

    char parsed_buf[256]{};
    BufWriter pw{parsed_buf, sizeof(parsed_buf), 0};
    char recv_buf[128]{};
    BufWriter rw{recv_buf, sizeof(recv_buf), 0};

    if (sv_starts_with(sv, "_Z")) {
        const char* p = sv.data() + 2;
        if (parse_itanium_encoding(p, pw)) {
            if (sv_starts_with(pw.view(), "cfire_method_") && *p) {
                extract_itanium_first_param_type(p, rw);
            }
        } else {
            pw.set_sv(sv);
        }
    } else {
        clean_cpp_signature(sv, pw);
    }

#if defined(__APPLE__)
    // On macOS Mach-O, C functions from dladdr carry one extra leading '_' (e.g. _cfire_ctor_Foo, _main).
    // Preserve _sigtramp and compiler double-underscores (__cfire_test_*, __libc_*).
    if (pw.len >= 2 && pw.data[0] == '_' && pw.data[1] != '_' && pw.view() != "_sigtramp") {
        std::string_view stripped = pw.view().substr(1);
        std::memmove(parsed_buf, stripped.data(), stripped.size());
        pw.len = stripped.size();
        parsed_buf[pw.len] = '\0';
    }
#endif

    BufWriter outw{out, cap, 0};
    translate_cfire_ident(pw.view(), rw.view(), active_test_name, outw);
    return outw.len;
}

[[nodiscard]] inline auto demangle_cfire_symbol_str(
    std::string_view raw,
    std::string_view active_test_name = {}
) -> std::string {
    if (active_test_name.empty()) {
        cfire_owned_str owned = cfire_demangle(cfire_str_view{raw.data(), raw.size()});
        std::string out = (owned.ptr && owned.len > 0) ? std::string(owned.ptr, owned.len) : std::string{};
        cfire_owned_str_free(&owned);
        return out;
    }
    std::string raw_null(raw);
    char buf[512]{};
    std::size_t n = demangle_cfire_symbol(raw_null.c_str(), buf, sizeof(buf), active_test_name);
    return std::string(buf, n);
}

[[nodiscard]] inline auto is_internal_bt_frame(std::string_view demangled) noexcept -> bool {
    if (demangled.empty()) return false;
    static constexpr std::string_view kExactHide[] = {
        "start", "_start", "_sigtramp", "__sigtramp", "__restore_rt", "sigtramp",
        "main (closure)", "abort", "malloc", "calloc", "realloc", "free",
        "BaseThreadInitThunk", "RtlUserThreadStart", "KiUserExceptionDispatcher",
        "mainCRTStartup", "__tmainCRTStartup", "_mainCRTStartup",
        "___chkstk_ms", "__chkstk_ms", "__chkstk", "_chkstk",
    };
    for (auto e : kExactHide) {
        if (demangled == e) return true;
    }
    static constexpr std::string_view kPrefixHide[] = {
        "cfire::detail::",
        "cfire::testing_detail::",
        "cfire::panic",
        "cfire::assert_true_at",
        "cfire::assert_binop_at",
        "cfire::fail_from_error",
        "__cfire_test_runner_",
        "__cfire_bench_runner_",
        "__cfire_fuzz_runner_",
        "dyld",
        "__libc_start_",
        "_pthread_",
        "pthread_kill",
        "__pthread_kill",
        "start_wqthread",
        "operator new",
        "std::__1::",
        "std::__cxx11::",
        "_platform_",
        "_malloc_",
    };
    for (auto p : kPrefixHide) {
        if (sv_starts_with(demangled, p)) return true;
    }
    return false;
}

} // namespace cfire::detail::demangle
