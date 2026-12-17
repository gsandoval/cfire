// runtime/src/platform.cpp — ext:platform C-ABI Implementation (libcfire_platform.a)

#include "../abi/cfire_platform_abi.h"
#include "../abi/cfire_fs_abi.h"
#include "../abi/cfire_abi_cpp.hpp"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX 1
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN 1
#endif
#include <windows.h>
#include <shellapi.h>
#elif defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
#include "../cfire_web_host.h"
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

namespace {

[[nodiscard]] auto is_headless_env() noexcept -> bool {
    const char* hl = std::getenv("CFIRE_HEADLESS_TEST");
    return hl != nullptr && std::string_view(hl) == "1";
}

[[nodiscard]] auto resolve_via_fs(cfire_str_view path) -> std::filesystem::path {
    cfire_owned_str s = cfire_fs_resolve_path(path, 0);
    std::string str = cfire::abi::take_str(s);
    return std::filesystem::path(str);
}

} // namespace

extern "C" {

int32_t cfire_platform_is_share_supported(void) {
    if (is_headless_env()) return 0;
#if defined(__APPLE__) && defined(CFIRE_APPLE_PLATFORM_SWIFT)
    return cfire_apple_platform_share_supported() != 0 ? 1 : 0;
#elif defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    return cfire_web_platform_share_supported() != 0 ? 1 : 0;
#else
    return 0;
#endif
}

cfire_status_t cfire_platform_share_file(cfire_str_view path, cfire_str_view title, cfire_error* out_err) {
    if (is_headless_env()) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"platform.share_file is unavailable in headless mode", 49});
        return 1;
    }
    auto resolved = resolve_via_fs(path);
    std::error_code ec;
    if (!std::filesystem::exists(resolved, ec)) {
        if (out_err) {
            std::string msg = std::format("platform.share_file: file not found: {}", cfire::abi::to_sv(path));
            *out_err = cfire_error_make(2, cfire::abi::view(msg));
        }
        return 2;
    }
#if defined(__APPLE__) && defined(CFIRE_APPLE_PLATFORM_SWIFT)
    std::string p_str = resolved.string();
    std::string t_str(cfire::abi::to_sv(title));
    if (cfire_apple_platform_share_file(p_str.c_str(), t_str.c_str()) != 0) {
        return CFIRE_OK;
    }
    if (out_err) {
        *out_err = cfire_error_make(1, cfire_str_view{"platform.share_file: no active window or presenter available to display share sheet", 80});
    }
    return 1;
#elif defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    (void)title;
    std::string r_str = resolved.string();
    cfire_owned_bytes bytes{};
    if (cfire_fs_read_bytes(cfire::abi::view(r_str), &bytes, out_err) != CFIRE_OK) {
        return 1;
    }
    std::string fname = resolved.filename().string();
    int32_t triggered = cfire_web_platform_download_blob(bytes.ptr, bytes.len, fname.c_str());
    cfire_owned_bytes_free(&bytes);
    if (triggered == 0) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"platform.share_file: browser DOM unavailable for download/share", 63});
        return 1;
    }
    return CFIRE_OK;
#else
    (void)title;
    if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"platform.share_file is not supported on this platform; use platform.reveal_file", 79});
    return 1;
#endif
}

cfire_status_t cfire_platform_share_text(cfire_str_view text, cfire_str_view title, cfire_error* out_err) {
    if (is_headless_env()) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"platform.share_text is unavailable in headless mode", 49});
        return 1;
    }
    if (!text.ptr || text.len == 0) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"platform.share_text: text must not be empty", 43});
        return 1;
    }
#if defined(__APPLE__) && defined(CFIRE_APPLE_PLATFORM_SWIFT)
    std::string body(cfire::abi::to_sv(text));
    std::string t_str(cfire::abi::to_sv(title));
    if (cfire_apple_platform_share_text(body.c_str(), t_str.c_str()) != 0) {
        return CFIRE_OK;
    }
    if (out_err) {
        *out_err = cfire_error_make(1, cfire_str_view{"platform.share_text: no active window or presenter available to display share sheet", 80});
    }
    return 1;
#elif defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    std::string body(cfire::abi::to_sv(text));
    std::string t_str(cfire::abi::to_sv(title));
    if (cfire_web_platform_share_text(body.c_str(), t_str.c_str()) == 0) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"platform.share_text: browser Web Share and Clipboard APIs unavailable", 67});
        return 1;
    }
    return CFIRE_OK;
#else
    (void)title;
    if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"platform.share_text is not supported on this platform", 53});
    return 1;
#endif
}

cfire_status_t cfire_platform_reveal_file(cfire_str_view path, cfire_error* out_err) {
    if (is_headless_env()) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"platform.reveal_file is unavailable in headless mode", 50});
        return 1;
    }
    auto resolved = resolve_via_fs(path);
    std::error_code ec;
    if (!std::filesystem::exists(resolved, ec)) {
        if (out_err) {
            std::string msg = std::format("platform.reveal_file: file not found: {}", cfire::abi::to_sv(path));
            *out_err = cfire_error_make(2, cfire::abi::view(msg));
        }
        return 2;
    }
#if defined(__APPLE__)
#if defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
    if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"platform.reveal_file is not supported on iOS; use platform.share_file", 69});
    return 1;
#elif defined(CFIRE_APPLE_PLATFORM_SWIFT)
    std::string p_str = resolved.string();
    if (cfire_apple_platform_reveal_file(p_str.c_str()) != 0) {
        return CFIRE_OK;
    }
    if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"platform.reveal_file failed to activate Finder", 46});
    return 1;
#else
    if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"platform.reveal_file unavailable without Apple platform runtime", 63});
    return 1;
#endif
#elif defined(_WIN32)
    auto abs_p = std::filesystem::weakly_canonical(resolved, ec);
    if (ec) abs_p = resolved;
    std::wstring wargs = L"/select,\"" + abs_p.wstring() + L"\"";
    HINSTANCE res = ::ShellExecuteW(nullptr, L"open", L"explorer.exe", wargs.c_str(), nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<std::intptr_t>(res) <= 32) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"platform.reveal_file failed to launch Explorer", 46});
        return 1;
    }
    return CFIRE_OK;
#elif defined(__linux__)
    const char* disp = std::getenv("DISPLAY");
    const char* way = std::getenv("WAYLAND_DISPLAY");
    if ((disp == nullptr || disp[0] == '\0') && (way == nullptr || way[0] == '\0')) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"platform.reveal_file requires an active desktop session (DISPLAY or WAYLAND_DISPLAY)", 86});
        return 1;
    }
    auto dir = std::filesystem::is_directory(resolved, ec) ? resolved : resolved.parent_path();
    if (dir.empty()) dir = ".";
    std::string dir_str = dir.string();
    pid_t pid = ::fork();
    if (pid < 0) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"platform.reveal_file: fork() failed", 36});
        return 1;
    }
    if (pid == 0) {
        ::execlp("xdg-open", "xdg-open", dir_str.c_str(), static_cast<char*>(nullptr));
        ::_exit(127);
    }
    return CFIRE_OK;
#else
    if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"platform.reveal_file is not supported on this platform", 54});
    return 1;
#endif
}

} // extern "C"
