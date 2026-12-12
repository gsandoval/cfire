#pragma once
#include "../cfire_prelude.hpp"
#include "fs.hpp"

#include <cstdint>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#elif defined(_WIN32)
#include <shellapi.h>
#elif defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
#include <emscripten.h>
#elif defined(__linux__)
#include <unistd.h>
#endif

#if defined(__APPLE__) && defined(CFIRE_APPLE_PLATFORM_SWIFT)
extern "C" {
    std::int32_t cfire_apple_platform_share_supported(void);
    std::int32_t cfire_apple_platform_share_file(const char* path, const char* title);
    std::int32_t cfire_apple_platform_share_text(const char* text, const char* title);
    std::int32_t cfire_apple_platform_reveal_file(const char* path);
}
#endif

namespace cfire::platform {

namespace detail {

[[nodiscard]] inline auto is_headless_env() noexcept -> bool {
    const char* hl = std::getenv("CFIRE_HEADLESS_TEST");
    return hl != nullptr && std::string_view(hl) == "1";
}

} // namespace detail

[[nodiscard]] inline auto is_share_supported() noexcept -> bool {
    if (detail::is_headless_env()) return false;
#if defined(__APPLE__) && defined(CFIRE_APPLE_PLATFORM_SWIFT)
    return cfire_apple_platform_share_supported() != 0;
#elif defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    int ok = EM_ASM_INT({
        return (typeof navigator !== 'undefined' && typeof navigator.share === 'function') ? 1 : 0;
    });
    return ok != 0;
#else
    return false;
#endif
}

[[nodiscard]] inline auto share_file(
    const std::filesystem::path& path,
    std::string_view title = ""
) -> std::expected<void, cfire::Error> {
    if (detail::is_headless_env()) {
        return cfire::make_error("platform.share_file is unavailable in headless mode");
    }
    auto resolved = cfire::fs::detail::resolve_path(path, false);
    std::error_code ec;
    if (!std::filesystem::exists(resolved, ec)) {
        return cfire::make_error(
            std::format("platform.share_file: file not found: {}", path.string()),
            cfire::fs::ERR_NOT_FOUND
        );
    }
#if defined(__APPLE__) && defined(CFIRE_APPLE_PLATFORM_SWIFT)
    std::string p_str = resolved.string();
    std::string t_str(title);
    if (cfire_apple_platform_share_file(p_str.c_str(), t_str.c_str()) != 0) {
        return {};
    }
    return cfire::make_error("platform.share_file: no active window or presenter available to display share sheet");
#elif defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    (void)title;
    auto bytes = cfire::fs::read_bytes(resolved);
    if (!bytes) return std::unexpected(bytes.error());
    std::string fname = resolved.filename().string();
    int triggered = EM_ASM_INT({
        if (typeof document === 'undefined' || !document.body) return 0;
        var ptr = $0, len = $1, name = UTF8ToString($2);
        var copy = new Uint8Array(HEAPU8.subarray(ptr, ptr + len));
        var blob = new Blob([copy], { type: 'application/octet-stream' });
        var url = URL.createObjectURL(blob);
        var a = document.createElement('a');
        a.href = url;
        a.download = name || 'download.bin';
        a.style.display = 'none';
        document.body.appendChild(a);
        a.click();
        document.body.removeChild(a);
        setTimeout(function() { URL.revokeObjectURL(url); }, 1000);
        return 1;
    }, bytes->data(), static_cast<int>(bytes->size()), fname.c_str());
    if (triggered == 0) {
        return cfire::make_error("platform.share_file: browser DOM unavailable for download/share");
    }
    return {};
#else
    (void)title;
    return cfire::make_error("platform.share_file is not supported on this platform; use platform.reveal_file");
#endif
}

[[nodiscard]] inline auto share_text(
    std::string_view text,
    std::string_view title = ""
) -> std::expected<void, cfire::Error> {
    if (detail::is_headless_env()) {
        return cfire::make_error("platform.share_text is unavailable in headless mode");
    }
    if (text.empty()) {
        return cfire::make_error("platform.share_text: text must not be empty");
    }
#if defined(__APPLE__) && defined(CFIRE_APPLE_PLATFORM_SWIFT)
    std::string body(text);
    std::string t_str(title);
    if (cfire_apple_platform_share_text(body.c_str(), t_str.c_str()) != 0) {
        return {};
    }
    return cfire::make_error("platform.share_text: no active window or presenter available to display share sheet");
#elif defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    std::string body(text);
    std::string t_str(title);
    int ok = EM_ASM_INT({
        var text = UTF8ToString($0);
        var title = UTF8ToString($1);
        if (typeof navigator !== 'undefined') {
            if (typeof navigator.share === 'function') {
                try { navigator.share({ title: title, text: text }); return 1; } catch (_) {}
            }
            if (navigator.clipboard && typeof navigator.clipboard.writeText === 'function') {
                try { navigator.clipboard.writeText(text); return 1; } catch (_) {}
            }
        }
        return 0;
    }, body.c_str(), t_str.c_str());
    if (ok == 0) {
        return cfire::make_error("platform.share_text: browser Web Share and Clipboard APIs unavailable");
    }
    return {};
#else
    (void)title;
    return cfire::make_error("platform.share_text is not supported on this platform");
#endif
}

[[nodiscard]] inline auto reveal_file(
    const std::filesystem::path& path
) -> std::expected<void, cfire::Error> {
    if (detail::is_headless_env()) {
        return cfire::make_error("platform.reveal_file is unavailable in headless mode");
    }
    auto resolved = cfire::fs::detail::resolve_path(path, false);
    std::error_code ec;
    if (!std::filesystem::exists(resolved, ec)) {
        return cfire::make_error(
            std::format("platform.reveal_file: file not found: {}", path.string()),
            cfire::fs::ERR_NOT_FOUND
        );
    }
#if defined(__APPLE__)
#if defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
    return cfire::make_error("platform.reveal_file is not supported on iOS; use platform.share_file");
#elif defined(CFIRE_APPLE_PLATFORM_SWIFT)
    std::string p_str = resolved.string();
    if (cfire_apple_platform_reveal_file(p_str.c_str()) != 0) {
        return {};
    }
    return cfire::make_error("platform.reveal_file failed to activate Finder");
#else
    return cfire::make_error("platform.reveal_file unavailable without Apple platform runtime");
#endif
#elif defined(_WIN32)
    auto abs_p = std::filesystem::weakly_canonical(resolved, ec);
    if (ec) abs_p = resolved;
    std::wstring wargs = L"/select,\"" + abs_p.wstring() + L"\"";
    HINSTANCE res = ::ShellExecuteW(nullptr, L"open", L"explorer.exe", wargs.c_str(), nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<std::intptr_t>(res) <= 32) {
        return cfire::make_error("platform.reveal_file failed to launch Explorer");
    }
    return {};
#elif defined(__linux__)
    const char* disp = std::getenv("DISPLAY");
    const char* way = std::getenv("WAYLAND_DISPLAY");
    if ((disp == nullptr || disp[0] == '\0') && (way == nullptr || way[0] == '\0')) {
        return cfire::make_error("platform.reveal_file requires an active desktop session (DISPLAY or WAYLAND_DISPLAY)");
    }
    auto dir = std::filesystem::is_directory(resolved, ec) ? resolved : resolved.parent_path();
    if (dir.empty()) dir = ".";
    std::string dir_str = dir.string();
    pid_t pid = ::fork();
    if (pid < 0) {
        return cfire::make_error("platform.reveal_file: fork() failed");
    }
    if (pid == 0) {
        ::execlp("xdg-open", "xdg-open", dir_str.c_str(), static_cast<char*>(nullptr));
        ::_exit(127);
    }
    return {};
#else
    return cfire::make_error("platform.reveal_file is not supported on this platform");
#endif
}

} // namespace cfire::platform
