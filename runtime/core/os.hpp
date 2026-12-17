#pragma once
// runtime/core/os.hpp — Thin C++23 Wrapper for core:os (libcfire_os.a)

#include "../cfire_prelude.hpp"
#include "../abi/cfire_os_abi.h"
#include "../abi/cfire_abi_cpp.hpp"
#include "fs.hpp"

#include <concepts>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <functional>
#include <initializer_list>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace cfire::os {

#if defined(_WIN32)
namespace detail {

[[nodiscard]] inline auto win32_utf8_to_wide(std::string_view s) -> std::wstring {
    std::wstring out;
    out.reserve(s.size());
    std::size_t i = 0;
    const std::size_t n = s.size();
    while (i < n) {
        std::uint32_t cp = 0xFFFDu;
        const std::uint8_t c0 = static_cast<std::uint8_t>(s[i]);
        if (c0 < 0x80u) {
            cp = c0;
            i += 1;
        } else if ((c0 & 0xE0u) == 0xC0u && i + 1 < n) {
            const std::uint8_t c1 = static_cast<std::uint8_t>(s[i + 1]);
            if ((c1 & 0xC0u) == 0x80u) {
                cp = ((static_cast<std::uint32_t>(c0 & 0x1Fu) << 6) |
                      static_cast<std::uint32_t>(c1 & 0x3Fu));
                i += 2;
            } else {
                i += 1;
            }
        } else if ((c0 & 0xF0u) == 0xE0u && i + 2 < n) {
            const std::uint8_t c1 = static_cast<std::uint8_t>(s[i + 1]);
            const std::uint8_t c2 = static_cast<std::uint8_t>(s[i + 2]);
            if ((c1 & 0xC0u) == 0x80u && (c2 & 0xC0u) == 0x80u) {
                cp = ((static_cast<std::uint32_t>(c0 & 0x0Fu) << 12) |
                      (static_cast<std::uint32_t>(c1 & 0x3Fu) << 6) |
                      static_cast<std::uint32_t>(c2 & 0x3Fu));
                i += 3;
            } else {
                i += 1;
            }
        } else if ((c0 & 0xF8u) == 0xF0u && i + 3 < n) {
            const std::uint8_t c1 = static_cast<std::uint8_t>(s[i + 1]);
            const std::uint8_t c2 = static_cast<std::uint8_t>(s[i + 2]);
            const std::uint8_t c3 = static_cast<std::uint8_t>(s[i + 3]);
            if ((c1 & 0xC0u) == 0x80u && (c2 & 0xC0u) == 0x80u && (c3 & 0xC0u) == 0x80u) {
                cp = ((static_cast<std::uint32_t>(c0 & 0x07u) << 18) |
                      (static_cast<std::uint32_t>(c1 & 0x3Fu) << 12) |
                      (static_cast<std::uint32_t>(c2 & 0x3Fu) << 6) |
                      static_cast<std::uint32_t>(c3 & 0x3Fu));
                i += 4;
            } else {
                i += 1;
            }
        } else {
            i += 1;
        }
        if (cp <= 0xFFFFu) {
            out.push_back(static_cast<wchar_t>(cp));
        } else {
            cp -= 0x10000u;
            out.push_back(static_cast<wchar_t>(0xD800u + (cp >> 10)));
            out.push_back(static_cast<wchar_t>(0xDC00u + (cp & 0x3FFu)));
        }
    }
    return out;
}

[[nodiscard]] inline auto quote_win32_arg(std::wstring_view arg) -> std::wstring {
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring_view::npos) {
        return std::wstring(arg);
    }
    std::wstring out = L"\"";
    for (auto it = arg.begin(); ; ++it) {
        std::size_t num_backslashes = 0;
        while (it != arg.end() && *it == L'\\') {
            ++it;
            ++num_backslashes;
        }
        if (it == arg.end()) {
            out.append(num_backslashes * 2, L'\\');
            break;
        } else if (*it == L'"') {
            out.append(num_backslashes * 2 + 1, L'\\');
            out.push_back(L'"');
        } else {
            out.append(num_backslashes, L'\\');
            out.push_back(*it);
        }
    }
    out.push_back(L'"');
    return out;
}

} // namespace detail
#endif

[[nodiscard]] inline auto args() -> std::vector<std::string> {
    return cfire::detail::process_args_storage();
}

[[noreturn]] inline void exit(std::int32_t code = 0) {
    std::exit(static_cast<int>(code));
}

[[nodiscard]] inline auto getenv(std::string_view key) -> std::optional<std::string> {
    cfire_owned_str val{};
    if (!cfire_os_getenv(cfire::abi::view(key), &val)) {
        return std::nullopt;
    }
    return cfire::abi::take_str(val);
}

inline void setenv(std::string_view key, std::string_view val) {
    cfire_os_setenv(cfire::abi::view(key), cfire::abi::view(val));
}

[[nodiscard]] inline auto cwd() -> std::string {
    return cfire::abi::take_str(cfire_os_cwd());
}

[[nodiscard]] inline auto name() noexcept -> std::string {
    return std::string(cfire::abi::to_sv(cfire_os_name()));
}

[[nodiscard]] inline auto arch() noexcept -> std::string {
    return std::string(cfire::abi::to_sv(cfire_os_arch()));
}

[[nodiscard]] inline auto chdir(std::string_view path) -> std::expected<void, cfire::Error> {
    cfire_error err{};
    if (cfire_os_chdir(cfire::abi::view(path), &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return {};
}

[[nodiscard]] inline auto preferred_languages() -> std::vector<std::string> {
    std::string packed = cfire::abi::take_str(cfire_os_preferred_languages_packed());
    std::vector<std::string> out;
    if (packed.empty()) return out;
    std::size_t pos = 0;
    while (pos <= packed.size()) {
        std::size_t nl = packed.find('\n', pos);
        if (nl == std::string::npos) {
            if (pos < packed.size()) out.push_back(packed.substr(pos));
            break;
        }
        out.push_back(packed.substr(pos, nl - pos));
        pos = nl + 1;
    }
    return out;
}

[[nodiscard]] inline auto getpid() noexcept -> std::int64_t {
    return cfire_os_getpid();
}

[[nodiscard]] inline auto exec(std::string_view cmd) -> std::expected<std::string, cfire::Error> {
    cfire_owned_str out{};
    cfire_error err{};
    if (cfire_os_exec(cfire::abi::view(cmd), &out, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_str(out);
}

[[nodiscard]] inline auto exec_output(std::string_view cmd) -> std::expected<std::string, cfire::Error> {
    return exec(cmd);
}

struct ExecResult {
    int exit_code = 0;
    std::string stdout_cf_{};
    std::string stderr_cf_{};
    [[nodiscard]] auto success() const noexcept -> bool { return exit_code == 0; }
};

[[nodiscard]] inline auto stdin_file() noexcept -> cfire::fs::File {
    return cfire::fs::File(0, false);
}

[[nodiscard]] inline auto stdout_file() noexcept -> cfire::fs::File {
    return cfire::fs::File(1, false);
}

[[nodiscard]] inline auto stderr_file() noexcept -> cfire::fs::File {
    return cfire::fs::File(2, false);
}

[[nodiscard]] inline auto is_tty(std::int32_t fd = 0) noexcept -> bool {
    return cfire_os_is_tty(fd);
}

[[nodiscard]] inline auto pipe() -> std::expected<std::tuple<cfire::fs::File, cfire::fs::File>, cfire::Error> {
    int32_t fds[2]{-1, -1};
    cfire_error err{};
    if (cfire_os_pipe(fds, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return std::tuple<cfire::fs::File, cfire::fs::File>{
        cfire::fs::File(fds[0], true),
        cfire::fs::File(fds[1], true),
    };
}

namespace detail {

[[nodiscard]] inline auto command_impl(
    std::string_view binary,
    std::span<const std::string> args,
    std::string_view cwd,
    std::int64_t timeout_ms
) -> std::expected<ExecResult, cfire::Error> {
    std::vector<cfire_str_view> arg_views;
    arg_views.reserve(args.size());
    for (const auto& a : args) {
        arg_views.push_back(cfire::abi::view(a));
    }
    int32_t exit_code = -1;
    cfire_owned_str out_s{};
    cfire_owned_str err_s{};
    cfire_error err{};
    if (cfire_os_command(
            cfire::abi::view(binary),
            arg_views.empty() ? nullptr : arg_views.data(),
            arg_views.size(),
            cfire::abi::view(cwd),
            timeout_ms,
            &exit_code,
            &out_s,
            &err_s,
            &err) != CFIRE_OK) {
        cfire_owned_str_free(&out_s);
        cfire_owned_str_free(&err_s);
        return cfire::abi::take_err(err);
    }
    ExecResult res;
    res.exit_code = static_cast<int>(exit_code);
    res.stdout_cf_ = cfire::abi::take_str(out_s);
    res.stderr_cf_ = cfire::abi::take_str(err_s);
    return res;
}

} // namespace detail

[[nodiscard]] inline auto command(std::string_view binary)
    -> std::expected<ExecResult, cfire::Error>
{
    return detail::command_impl(binary, {}, "", 0);
}

[[nodiscard]] inline auto command(
    std::string_view binary,
    std::initializer_list<std::string_view> args,
    std::string_view cwd = "",
    std::int64_t timeout_ms = 0
) -> std::expected<ExecResult, cfire::Error>
{
    std::vector<std::string> vec;
    vec.reserve(args.size());
    for (auto a : args) vec.emplace_back(a);
    return detail::command_impl(binary, std::span<const std::string>(vec), cwd, timeout_ms);
}

template <typename Range>
requires std::ranges::range<Range> &&
         std::convertible_to<std::ranges::range_value_t<Range>, std::string_view> &&
         (!std::same_as<std::decay_t<Range>, std::initializer_list<std::string_view>>)
[[nodiscard]] inline auto command(
    std::string_view binary,
    const Range& args,
    std::string_view cwd = "",
    std::int64_t timeout_ms = 0
) -> std::expected<ExecResult, cfire::Error>
{
    if constexpr (std::same_as<std::decay_t<Range>, std::vector<std::string>>) {
        return detail::command_impl(binary, std::span<const std::string>(args), cwd, timeout_ms);
    } else {
        std::vector<std::string> vec;
        for (const auto& a : args) vec.emplace_back(std::string_view(a));
        return detail::command_impl(binary, std::span<const std::string>(vec), cwd, timeout_ms);
    }
}

struct TermSize {
    std::int32_t cols = 80;
    std::int32_t rows = 24;
};

[[nodiscard]] inline auto term_size(std::int32_t fd = 0) noexcept -> TermSize {
    TermSize sz{};
    cfire_os_term_size(fd, &sz.cols, &sz.rows);
    return sz;
}

class RawTerminal {
public:
    RawTerminal() = default;
    explicit RawTerminal(cfire_raw_term_t h) noexcept : h_(h) {}
    ~RawTerminal() {
        if (h_) {
            cfire_raw_term_free(h_);
            h_ = nullptr;
        }
    }
    RawTerminal(const RawTerminal&) = delete;
    auto operator=(const RawTerminal&) -> RawTerminal& = delete;
    RawTerminal(RawTerminal&& o) noexcept : h_(std::exchange(o.h_, nullptr)) {}
    auto operator=(RawTerminal&& o) noexcept -> RawTerminal& {
        if (this != &o) {
            if (h_) cfire_raw_term_free(h_);
            h_ = std::exchange(o.h_, nullptr);
        }
        return *this;
    }
    void restore() noexcept {
        if (h_) cfire_raw_term_restore(h_);
    }

private:
    cfire_raw_term_t h_ = nullptr;
};

[[nodiscard]] inline auto make_raw(std::int32_t fd = 0) -> std::expected<RawTerminal, cfire::Error> {
    cfire_raw_term_t t = nullptr;
    cfire_error err{};
    if (cfire_os_make_raw(fd, &t, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return RawTerminal(t);
}

inline void on_signal(std::int32_t sig, std::function<void(std::int32_t)> handler) {
    if (!handler) {
        cfire_os_on_signal(sig, nullptr, nullptr, nullptr);
        return;
    }
    auto* heap_fn = new std::function<void(std::int32_t)>(std::move(handler));
    cfire_os_on_signal(
        sig,
        [](int32_t s, void* ud) {
            auto* fp = static_cast<std::function<void(std::int32_t)>*>(ud);
            if (fp && *fp) (*fp)(s);
        },
        heap_fn,
        [](void* ud) {
            delete static_cast<std::function<void(std::int32_t)>*>(ud);
        });
}

namespace detail {

[[nodiscard]] inline auto last_opened_url() -> std::string {
    return cfire::abi::take_str(cfire_os_test_last_opened_url());
}

inline void clear_last_opened_url() {
    cfire_os_test_clear_last_opened_url();
}

} // namespace detail

[[nodiscard]] inline auto data_dir(std::string_view app = "") -> std::expected<std::string, cfire::Error> {
    cfire_owned_str out{};
    cfire_error err{};
    if (cfire_os_data_dir(cfire::abi::view(app), &out, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_str(out);
}

[[nodiscard]] inline auto cache_dir(std::string_view app = "") -> std::expected<std::string, cfire::Error> {
    cfire_owned_str out{};
    cfire_error err{};
    if (cfire_os_cache_dir(cfire::abi::view(app), &out, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_str(out);
}

[[nodiscard]] inline auto documents_dir() -> std::expected<std::string, cfire::Error> {
    cfire_owned_str out{};
    cfire_error err{};
    if (cfire_os_documents_dir(&out, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_str(out);
}

[[nodiscard]] inline auto open_url(std::string_view url) -> std::expected<void, cfire::Error> {
    cfire_error err{};
    if (cfire_os_open_url(cfire::abi::view(url), &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return {};
}

[[nodiscard]] inline auto resource_dir() -> std::expected<std::string, cfire::Error> {
    cfire_owned_str out{};
    cfire_error err{};
    if (cfire_os_resource_dir(&out, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_str(out);
}

[[nodiscard]] inline auto app_version() -> std::string {
    return cfire::detail::app_version_storage();
}

[[nodiscard]] inline auto app_build() -> std::string {
    return cfire::detail::app_build_storage();
}

} // namespace cfire::os
