#pragma once
#include "../cfire_prelude.hpp"
#include "fs.hpp"

#include <span>
#include <string>
#include <string_view>
#include <vector>
#include <expected>
#include <tuple>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <functional>
#include <mutex>
#include <memory>
#include <unordered_map>
#include <csignal>
#include <atomic>
#include <chrono>
#include <thread>
#include <ranges>
#include <concepts>
#include <filesystem>
#include <cctype>

#if !defined(_WIN32)
#include <spawn.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <poll.h>
#include <signal.h>
#include <termios.h>
#include <unistd.h>

#ifdef __APPLE__
#include <TargetConditionals.h>
#include <dlfcn.h>
#if !TARGET_OS_IPHONE
#include <crt_externs.h>
#elif !defined(PLATFORM_WEB)
#include <objc/runtime.h>
#include <objc/message.h>
#include <dispatch/dispatch.h>
#ifndef CFIRE_OBJC_AUTORELEASE_DECLARED
#define CFIRE_OBJC_AUTORELEASE_DECLARED 1
extern "C" {
void* objc_autoreleasePoolPush(void);
void objc_autoreleasePoolPop(void*);
}
#endif
#endif
#else
extern "C" char** environ;
#endif
#else
#ifndef NOMINMAX
#define NOMINMAX 1
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN 1
#endif
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <objbase.h>
#include <io.h>
#include <fcntl.h>
#include <process.h>
#ifndef STDIN_FILENO
#define STDIN_FILENO 0
#define STDOUT_FILENO 1
#define STDERR_FILENO 2
#endif
#endif

namespace cfire::os {

#if defined(_WIN32)
namespace detail {
struct Win32Utf8ConsoleInit {
    Win32Utf8ConsoleInit() noexcept {
        ::SetConsoleOutputCP(CP_UTF8);
        ::SetConsoleCP(CP_UTF8);
    }
};
inline Win32Utf8ConsoleInit g_win32_utf8_console_init{};

[[nodiscard]] inline auto win32_utf8_to_wide(std::string_view s) -> std::wstring {
    if (s.empty()) return L"";
    int len = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return L"";
    std::wstring out(static_cast<std::size_t>(len), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

[[nodiscard]] inline auto win32_wide_to_utf8(std::wstring_view ws) -> std::string {
    if (ws.empty()) return "";
    int len = ::WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return "";
    std::string out(static_cast<std::size_t>(len), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), out.data(), len, nullptr, nullptr);
    return out;
}

// CommandLineToArgvW-compatible argument escaping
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
#if defined(_WIN32)
    if (key.empty()) return std::nullopt;
    std::wstring wk = detail::win32_utf8_to_wide(key);
    ::SetLastError(0);
    DWORD needed = ::GetEnvironmentVariableW(wk.c_str(), nullptr, 0);
    if (needed == 0) {
        if (::GetLastError() == ERROR_ENVVAR_NOT_FOUND) return std::nullopt;
        return std::string{};
    }
    std::wstring buf(static_cast<std::size_t>(needed), L'\0');
    while (true) {
        ::SetLastError(0);
        DWORD written = ::GetEnvironmentVariableW(wk.c_str(), buf.data(), static_cast<DWORD>(buf.size()));
        if (written == 0) {
            if (::GetLastError() == ERROR_ENVVAR_NOT_FOUND) return std::nullopt;
            return std::string{};
        }
        if (written < buf.size()) {
            buf.resize(static_cast<std::size_t>(written));
            return detail::win32_wide_to_utf8(buf);
        }
        buf.resize(static_cast<std::size_t>(written));
    }
#else
    std::string k(key);
    if (const char* v = std::getenv(k.c_str())) {
        return std::string(v);
    }
    return std::nullopt;
#endif
}

inline void setenv(std::string_view key, std::string_view val) {
#if defined(_WIN32)
    std::wstring wk = detail::win32_utf8_to_wide(key);
    std::wstring wv = detail::win32_utf8_to_wide(val);
    ::_wputenv_s(wk.c_str(), wv.c_str());
    ::SetEnvironmentVariableW(wk.c_str(), wv.c_str());
#else
    std::string k(key);
    std::string v(val);
    ::setenv(k.c_str(), v.c_str(), 1);
#endif
}

[[nodiscard]] inline auto cwd() -> std::string {
    auto u8 = std::filesystem::current_path().u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

[[nodiscard]] inline auto name() noexcept -> std::string {
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    return "wasm";
#elif defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
    return "ios";
#elif defined(__APPLE__)
    return "macos";
#elif defined(_WIN32)
    return "windows";
#elif defined(__linux__)
    return "linux";
#else
    return "unknown";
#endif
}

[[nodiscard]] inline auto arch() noexcept -> std::string {
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    return "wasm32";
#elif defined(__aarch64__) || defined(_M_ARM64) || defined(__arm64__)
    return "arm64";
#elif defined(__x86_64__) || defined(_M_X64) || defined(__amd64__)
    return "x86_64";
#elif defined(__arm__) || defined(_M_ARM)
    return "arm";
#elif defined(__i386__) || defined(_M_IX86)
    return "x86";
#else
    return "unknown";
#endif
}

[[nodiscard]] inline auto chdir(std::string_view path) -> std::expected<void, cfire::Error> {
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    (void)path;
    return cfire::make_error("os.chdir is not supported on WebAssembly");
#elif defined(_WIN32)
    if (path.empty()) {
        return cfire::make_error("os.chdir failed: empty path", cfire::fs::ERR_NOT_FOUND);
    }
    std::wstring wp = detail::win32_utf8_to_wide(path);
    if (!::SetCurrentDirectoryW(wp.c_str())) {
        DWORD err = ::GetLastError();
        return cfire::make_error(
            std::format("os.chdir('{}') failed: win32 error {}", path, err),
            cfire::fs::detail::classify_win32_error(err));
    }
    return {};
#else
    if (path.empty()) {
        return cfire::make_error("os.chdir failed: empty path", cfire::fs::ERR_NOT_FOUND);
    }
    std::string p_str(path);
    if (::chdir(p_str.c_str()) != 0) {
        int err_no = errno;
        return cfire::make_error(
            std::format("os.chdir('{}') failed: {}", path, std::strerror(err_no)),
            cfire::fs::detail::classify_errno(err_no));
    }
    return {};
#endif
}

[[nodiscard]] inline auto preferred_languages() -> std::vector<std::string> {
    std::vector<std::string> out;
    auto push_unique = [&](std::string s) {
        if (s.empty()) return;
        if (std::find(out.begin(), out.end(), s) == out.end()) {
            out.push_back(std::move(s));
        }
    };
#if defined(__APPLE__) && !defined(PLATFORM_WEB)
    if (void* cf = ::dlopen("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation", RTLD_LAZY | RTLD_LOCAL)) {
        using CopyPrefFn = const void* (*)();
        using ArrCountFn = long (*)(const void*);
        using ArrValFn = const void* (*)(const void*, long);
        using StrCStrFn = unsigned char (*)(const void*, char*, long, std::uint32_t);
        using ReleaseFn = void (*)(const void*);
        auto copy_fn = reinterpret_cast<CopyPrefFn>(::dlsym(cf, "CFLocaleCopyPreferredLanguages"));
        auto count_fn = reinterpret_cast<ArrCountFn>(::dlsym(cf, "CFArrayGetCount"));
        auto val_fn = reinterpret_cast<ArrValFn>(::dlsym(cf, "CFArrayGetValueAtIndex"));
        auto cstr_fn = reinterpret_cast<StrCStrFn>(::dlsym(cf, "CFStringGetCString"));
        auto rel_fn = reinterpret_cast<ReleaseFn>(::dlsym(cf, "CFRelease"));
        if (copy_fn && count_fn && val_fn && cstr_fn && rel_fn) {
            if (const void* arr = copy_fn()) {
                long n = count_fn(arr);
                for (long i = 0; i < n; ++i) {
                    const void* sref = val_fn(arr, i);
                    char buf[256]{};
                    if (sref && cstr_fn(sref, buf, static_cast<long>(sizeof(buf)), 0x08000100U /* kCFStringEncodingUTF8 */)) {
                        push_unique(std::string(buf));
                    }
                }
                rel_fn(arr);
            }
        }
    }
#elif defined(_WIN32)
    ULONG num_langs = 0;
    ULONG buf_len = 0;
    (void)::GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &num_langs, nullptr, &buf_len);
    if (buf_len > 0) {
        std::wstring buf(static_cast<std::size_t>(buf_len), L'\0');
        if (::GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &num_langs, buf.data(), &buf_len)) {
            std::size_t pos = 0;
            while (pos < buf.size() && buf[pos] != L'\0') {
                std::size_t end = buf.find(L'\0', pos);
                if (end == std::wstring::npos) end = buf.size();
                std::string lang = detail::win32_wide_to_utf8(std::wstring_view(buf.data() + pos, end - pos));
                push_unique(std::move(lang));
                pos = end + 1;
            }
        }
    }
#endif
    if (out.empty()) {
        auto normalize_locale = [&](std::string_view raw) {
            while (!raw.empty() && std::isspace(static_cast<unsigned char>(raw.front()))) raw.remove_prefix(1);
            while (!raw.empty() && std::isspace(static_cast<unsigned char>(raw.back()))) raw.remove_suffix(1);
            if (auto dot = raw.find('.'); dot != std::string_view::npos) raw = raw.substr(0, dot);
            if (auto at = raw.find('@'); at != std::string_view::npos) raw = raw.substr(0, at);
            if (raw.empty() || raw == "C" || raw == "POSIX") return;
            std::string norm(raw);
            std::replace(norm.begin(), norm.end(), '_', '-');
            push_unique(std::move(norm));
        };
        if (auto lang_list = getenv("LANGUAGE"); lang_list && !lang_list->empty()) {
            std::string_view sv(*lang_list);
            std::size_t pos = 0;
            while (pos < sv.size()) {
                std::size_t colon = sv.find(':', pos);
                std::string_view part = (colon == std::string_view::npos) ? sv.substr(pos) : sv.substr(pos, colon - pos);
                normalize_locale(part);
                if (colon == std::string_view::npos) break;
                pos = colon + 1;
            }
        }
        for (const char* env_key : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
            if (auto v = getenv(env_key); v && !v->empty()) {
                normalize_locale(*v);
            }
        }
    }
    return out;
}

[[nodiscard]] inline auto getpid() noexcept -> std::int64_t {
#if defined(_WIN32)
    return static_cast<std::int64_t>(::GetCurrentProcessId());
#else
    return static_cast<std::int64_t>(::getpid());
#endif
}

[[nodiscard]] inline auto exec(std::string_view cmd) -> std::expected<std::string, cfire::Error> {
    std::string c(cmd);
#if defined(_WIN32)
    FILE* pipe = ::_popen((c + " 2>&1").c_str(), "r");
#else
    FILE* pipe = ::popen((c + " 2>&1").c_str(), "r");
#endif
    if (!pipe) {
        return cfire::make_error(std::format("failed to spawn command: {}", cmd));
    }
    std::string out;
    char buf[2048];
    while (std::fgets(buf, sizeof(buf), pipe) != nullptr) {
        out.append(buf);
    }
#if defined(_WIN32)
    int code = ::_pclose(pipe);
#else
    int status = ::pclose(pipe);
    int code = WIFEXITED(status) ? WEXITSTATUS(status) : status;
#endif
    if (code != 0) {
        return cfire::make_error(std::format("command exited with {}: {}", code, out));
    }
    return out;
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

// --- Standard Streams & Safe Pipe Handles ---

[[nodiscard]] inline auto stdin_file() noexcept -> cfire::fs::File {
    return cfire::fs::File(STDIN_FILENO, false);
}

[[nodiscard]] inline auto stdout_file() noexcept -> cfire::fs::File {
    return cfire::fs::File(STDOUT_FILENO, false);
}

[[nodiscard]] inline auto stderr_file() noexcept -> cfire::fs::File {
    return cfire::fs::File(STDERR_FILENO, false);
}

[[nodiscard]] inline auto is_tty(std::int32_t fd = STDIN_FILENO) noexcept -> bool {
    return cfire::detail::fd_is_tty(static_cast<int>(fd));
}

[[nodiscard]] inline auto pipe() -> std::expected<std::tuple<cfire::fs::File, cfire::fs::File>, cfire::Error> {
    int pfd[2]{-1, -1};
#if defined(_WIN32)
    if (::_pipe(pfd, 4096, _O_BINARY | _O_NOINHERIT) != 0) {
        return cfire::make_error(std::format("pipe failed: {}", std::strerror(errno)));
    }
#else
    if (::pipe(pfd) != 0) {
        return cfire::make_error(std::format("pipe failed: {}", std::strerror(errno)));
    }
    (void)::fcntl(pfd[0], F_SETFD, FD_CLOEXEC);
    (void)::fcntl(pfd[1], F_SETFD, FD_CLOEXEC);
#endif
    return std::tuple<cfire::fs::File, cfire::fs::File>{
        cfire::fs::File(pfd[0], true),
        cfire::fs::File(pfd[1], true)
    };
}

namespace detail {
[[nodiscard]] inline auto command_impl(
    std::string_view binary,
    std::span<const std::string> args,
    std::string_view cwd,
    std::int64_t timeout_ms
) -> std::expected<ExecResult, cfire::Error> {
    if (timeout_ms < 0) {
        return cfire::make_error(std::format("os.command '{}' timed out ({} ms)", binary, timeout_ms));
    }
#if defined(_WIN32)
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(SECURITY_ATTRIBUTES);
    sa.bInheritHandle = TRUE;
    sa.lpSecurityDescriptor = nullptr;

    HANDLE out_read = nullptr, out_write = nullptr;
    HANDLE err_read = nullptr, err_write = nullptr;
    if (!::CreatePipe(&out_read, &out_write, &sa, 0) ||
        !::SetHandleInformation(out_read, HANDLE_FLAG_INHERIT, 0) ||
        !::CreatePipe(&err_read, &err_write, &sa, 0) ||
        !::SetHandleInformation(err_read, HANDLE_FLAG_INHERIT, 0)) {
        if (out_read) ::CloseHandle(out_read);
        if (out_write) ::CloseHandle(out_write);
        if (err_read) ::CloseHandle(err_read);
        if (err_write) ::CloseHandle(err_write);
        return cfire::make_error("failed to create Win32 subprocess pipes");
    }

    std::wstring cmd_line = quote_win32_arg(win32_utf8_to_wide(binary));
    for (const auto& a : args) {
        cmd_line.push_back(L' ');
        cmd_line += quote_win32_arg(win32_utf8_to_wide(a));
    }
    std::wstring w_cwd = cwd.empty() ? std::wstring{} : win32_utf8_to_wide(cwd);

    STARTUPINFOW si{};
    si.cb = sizeof(STARTUPINFOW);
    si.hStdOutput = out_write;
    si.hStdError = err_write;
    si.hStdInput = ::GetStdHandle(STD_INPUT_HANDLE);
    si.dwFlags |= STARTF_USESTDHANDLES;

    PROCESS_INFORMATION pi{};
    BOOL ok = ::CreateProcessW(
        nullptr,
        cmd_line.data(),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        w_cwd.empty() ? nullptr : w_cwd.c_str(),
        &si,
        &pi);
    ::CloseHandle(out_write);
    ::CloseHandle(err_write);

    if (!ok) {
        DWORD err = ::GetLastError();
        ::CloseHandle(out_read);
        ::CloseHandle(err_read);
        return cfire::make_error(
            std::format("CreateProcessW failed for '{}' (win32 error {})", binary, err),
            cfire::fs::detail::classify_win32_error(err));
    }

    HANDLE job = nullptr;
    if (timeout_ms > 0) {
        job = ::CreateJobObjectW(nullptr, nullptr);
        if (job) {
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
            jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            if (!::SetInformationJobObject(job, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli)) ||
                !::AssignProcessToJobObject(job, pi.hProcess)) {
                ::CloseHandle(job);
                job = nullptr;
            }
        }
    }

    auto read_handle = [](HANDLE h) -> std::string {
        std::string out;
        char buf[4096];
        DWORD n = 0;
        while (::ReadFile(h, buf, sizeof(buf), &n, nullptr) && n > 0) {
            out.append(buf, static_cast<std::size_t>(n));
        }
        ::CloseHandle(h);
        return out;
    };

    ExecResult res;
    std::thread out_thread([&]() {
        res.stdout_cf_ = read_handle(out_read);
    });
    std::thread err_thread([&]() {
        res.stderr_cf_ = read_handle(err_read);
    });

    bool timed_out = false;
    if (timeout_ms > 0) {
        DWORD wait_ms = static_cast<DWORD>(std::min<std::int64_t>(timeout_ms, 0x7FFFFFFFLL));
        DWORD wrc = ::WaitForSingleObject(pi.hProcess, wait_ms);
        if (wrc == WAIT_TIMEOUT) {
            timed_out = true;
            if (job) {
                (void)::TerminateJobObject(job, 1);
            } else {
                (void)::TerminateProcess(pi.hProcess, 1);
            }
            (void)::WaitForSingleObject(pi.hProcess, INFINITE);
        }
    } else {
        ::WaitForSingleObject(pi.hProcess, INFINITE);
    }

    out_thread.join();
    err_thread.join();
    DWORD exit_code = 0;
    ::GetExitCodeProcess(pi.hProcess, &exit_code);
    if (job) ::CloseHandle(job);
    ::CloseHandle(pi.hProcess);
    ::CloseHandle(pi.hThread);
    if (timed_out) {
        return cfire::make_error(std::format("os.command '{}' timed out after {} ms", binary, timeout_ms));
    }
    res.exit_code = static_cast<int>(exit_code);
    return res;
#else
    int stdout_pipe[2]{-1, -1};
    int stderr_pipe[2]{-1, -1};
    if (::pipe(stdout_pipe) != 0 || ::pipe(stderr_pipe) != 0) {
        if (stdout_pipe[0] >= 0) { ::close(stdout_pipe[0]); ::close(stdout_pipe[1]); }
        if (stderr_pipe[0] >= 0) { ::close(stderr_pipe[0]); ::close(stderr_pipe[1]); }
        return cfire::make_error("failed to create subprocess pipes");
    }

    std::vector<char*> argv_ptrs;
    std::string bin_str(binary);
    argv_ptrs.push_back(bin_str.data());
    std::vector<std::string> args_storage(args.begin(), args.end());
    for (auto& a : args_storage) {
        argv_ptrs.push_back(a.data());
    }
    argv_ptrs.push_back(nullptr);

    pid_t pid = 0;
#if defined(__APPLE__) && !TARGET_OS_IPHONE
    char** env = *_NSGetEnviron();
#elif defined(__APPLE__) && TARGET_OS_IPHONE
    char** env = nullptr;
#else
    char** env = ::environ;
#endif

    std::string cwd_str(cwd);
    if (cwd_str.empty()) {
        posix_spawn_file_actions_t actions;
        ::posix_spawn_file_actions_init(&actions);
        ::posix_spawn_file_actions_addclose(&actions, stdout_pipe[0]);
        ::posix_spawn_file_actions_addclose(&actions, stderr_pipe[0]);
        ::posix_spawn_file_actions_adddup2(&actions, stdout_pipe[1], STDOUT_FILENO);
        ::posix_spawn_file_actions_adddup2(&actions, stderr_pipe[1], STDERR_FILENO);
        ::posix_spawn_file_actions_addclose(&actions, stdout_pipe[1]);
        ::posix_spawn_file_actions_addclose(&actions, stderr_pipe[1]);

        int spawn_rc = ::posix_spawnp(&pid, bin_str.c_str(), &actions, nullptr, argv_ptrs.data(), env);
        ::posix_spawn_file_actions_destroy(&actions);
        ::close(stdout_pipe[1]);
        ::close(stderr_pipe[1]);

        if (spawn_rc != 0) {
            ::close(stdout_pipe[0]);
            ::close(stderr_pipe[0]);
            return cfire::make_error(
                std::format("posix_spawnp failed for '{}': {}", binary, std::strerror(spawn_rc)),
                cfire::fs::detail::classify_errno(spawn_rc));
        }
    } else {
        int err_pipe[2]{-1, -1};
        if (::pipe(err_pipe) != 0) {
            ::close(stdout_pipe[0]); ::close(stdout_pipe[1]);
            ::close(stderr_pipe[0]); ::close(stderr_pipe[1]);
            return cfire::make_error("failed to create subprocess error pipe");
        }
        (void)::fcntl(err_pipe[0], F_SETFD, FD_CLOEXEC);
        (void)::fcntl(err_pipe[1], F_SETFD, FD_CLOEXEC);

        pid = ::fork();
        if (pid < 0) {
            int err_no = errno;
            ::close(stdout_pipe[0]); ::close(stdout_pipe[1]);
            ::close(stderr_pipe[0]); ::close(stderr_pipe[1]);
            ::close(err_pipe[0]); ::close(err_pipe[1]);
            return cfire::make_error(
                std::format("fork failed for '{}': {}", binary, std::strerror(err_no)),
                cfire::fs::detail::classify_errno(err_no));
        }
        if (pid == 0) {
            ::close(stdout_pipe[0]);
            ::close(stderr_pipe[0]);
            ::close(err_pipe[0]);
            if (::dup2(stdout_pipe[1], STDOUT_FILENO) < 0 || ::dup2(stderr_pipe[1], STDERR_FILENO) < 0) {
                int e = errno;
                (void)::write(err_pipe[1], &e, sizeof(e));
                ::_exit(127);
            }
            ::close(stdout_pipe[1]);
            ::close(stderr_pipe[1]);
            if (::chdir(cwd_str.c_str()) != 0) {
                int e = errno;
                (void)::write(err_pipe[1], &e, sizeof(e));
                ::_exit(127);
            }
            ::execvp(bin_str.c_str(), argv_ptrs.data());
            int e = errno;
            (void)::write(err_pipe[1], &e, sizeof(e));
            ::_exit(127);
        }
        ::close(stdout_pipe[1]);
        ::close(stderr_pipe[1]);
        ::close(err_pipe[1]);

        int child_errno = 0;
        ssize_t nread = ::read(err_pipe[0], &child_errno, sizeof(child_errno));
        ::close(err_pipe[0]);
        if (nread == static_cast<ssize_t>(sizeof(child_errno)) && child_errno != 0) {
            ::close(stdout_pipe[0]);
            ::close(stderr_pipe[0]);
            int st = 0;
            while (::waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
            return cfire::make_error(
                std::format("os.command '{}' (cwd '{}') failed: {}", binary, cwd_str, std::strerror(child_errno)),
                cfire::fs::detail::classify_errno(child_errno));
        }
    }

    const bool has_timeout = timeout_ms > 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(has_timeout ? timeout_ms : 0);
    auto rem_ms = [&]() -> int {
        if (!has_timeout) return -1;
        auto diff = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        if (diff <= 0) return 0;
        return static_cast<int>(std::min<std::int64_t>(diff, 2000000000LL));
    };

    ExecResult res;
    struct pollfd pfds[2]{};
    pfds[0].fd = stdout_pipe[0];
    pfds[0].events = POLLIN;
    pfds[1].fd = stderr_pipe[0];
    pfds[1].events = POLLIN;
    int open_pipes = 2;
    char buf[4096];
    bool timed_out = false;

    while (open_pipes > 0) {
        int wait_arg = -1;
        if (has_timeout) {
            wait_arg = rem_ms();
            if (wait_arg <= 0) {
                timed_out = true;
                break;
            }
        }
        int prc = ::poll(pfds, 2, wait_arg);
        if (prc < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (prc == 0 && has_timeout && rem_ms() <= 0) {
            timed_out = true;
            break;
        }
        auto drain_one = [&](int idx, std::string& dst) {
            if (pfds[idx].fd < 0) return;
            if (pfds[idx].revents & (POLLIN | POLLHUP | POLLERR)) {
                ssize_t n = ::read(pfds[idx].fd, buf, sizeof(buf));
                if (n > 0) {
                    dst.append(buf, static_cast<std::size_t>(n));
                } else if (n == 0 || (n < 0 && errno != EINTR && errno != EAGAIN)) {
                    ::close(pfds[idx].fd);
                    pfds[idx].fd = -1;
                    --open_pipes;
                }
            }
        };
        drain_one(0, res.stdout_cf_);
        drain_one(1, res.stderr_cf_);
    }
    if (pfds[0].fd >= 0) ::close(pfds[0].fd);
    if (pfds[1].fd >= 0) ::close(pfds[1].fd);

    int status = 0;
    if (timed_out) {
        ::kill(pid, SIGKILL);
        while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
        return cfire::make_error(std::format("os.command '{}' timed out after {} ms", binary, timeout_ms));
    }
    if (has_timeout) {
        for (;;) {
            pid_t w = ::waitpid(pid, &status, WNOHANG);
            if (w == pid) break;
            if (w < 0 && errno != EINTR) break;
            if (rem_ms() <= 0) {
                ::kill(pid, SIGKILL);
                while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
                return cfire::make_error(std::format("os.command '{}' timed out after {} ms", binary, timeout_ms));
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    } else {
        while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    }
    res.exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : status;
    return res;
#endif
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

// --- Terminal & Event Loop Primitives ---
struct TermSize {
    std::int32_t cols = 80;
    std::int32_t rows = 24;
};

[[nodiscard]] inline auto term_size(std::int32_t fd = STDIN_FILENO) noexcept -> TermSize {
#if defined(_WIN32)
    (void)fd;
    CONSOLE_SCREEN_BUFFER_INFO csbi{};
    if (::GetConsoleScreenBufferInfo(::GetStdHandle(STD_OUTPUT_HANDLE), &csbi)) {
        std::int32_t cols = csbi.srWindow.Right - csbi.srWindow.Left + 1;
        std::int32_t rows = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;
        if (cols > 0 && rows > 0) return TermSize{cols, rows};
    }
    return TermSize{80, 24};
#else
    struct winsize ws{};
    if (::ioctl(fd, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 && ws.ws_row > 0) {
        return TermSize{static_cast<std::int32_t>(ws.ws_col), static_cast<std::int32_t>(ws.ws_row)};
    }
    return TermSize{80, 24};
#endif
}

namespace detail {
struct AtexitTermState {
#if defined(_WIN32)
    HANDLE handle = INVALID_HANDLE_VALUE;
    DWORD orig_mode = 0;
#else
    int fd = -1;
    struct termios orig{};
#endif
    std::atomic<bool> active{false};
};

inline auto atexit_term_state() noexcept -> AtexitTermState& {
    static AtexitTermState st{};
    return st;
}

inline void atexit_restore_term() noexcept {
    auto& st = atexit_term_state();
    if (!st.active.exchange(false, std::memory_order_acq_rel)) return;
#if defined(_WIN32)
    if (st.handle != INVALID_HANDLE_VALUE) {
        ::SetConsoleMode(st.handle, st.orig_mode);
    }
#else
    if (st.fd >= 0) {
        ::tcsetattr(st.fd, TCSANOW, &st.orig);
    }
#endif
}

#if !defined(_WIN32)
inline void raw_term_signal_handler(int sig) noexcept {
    auto& st = atexit_term_state();
    if (st.active.exchange(false, std::memory_order_acq_rel) && st.fd >= 0) {
        ::tcsetattr(st.fd, TCSANOW, &st.orig);
    }
    struct sigaction dfl{};
    dfl.sa_handler = SIG_DFL;
    sigemptyset(&dfl.sa_mask);
    (void)::sigaction(sig, &dfl, nullptr);
    (void)::raise(sig);
}
#endif

inline void register_atexit_term(
#if defined(_WIN32)
    HANDLE h, DWORD orig
#else
    int fd, const struct termios& orig
#endif
) noexcept {
    static std::once_flag reg_once;
    auto& st = atexit_term_state();
    st.active.store(false, std::memory_order_release);
#if defined(_WIN32)
    st.handle = h;
    st.orig_mode = orig;
#else
    st.fd = fd;
    st.orig = orig;
#endif
    st.active.store(true, std::memory_order_release);
    std::call_once(reg_once, []() {
        std::atexit(atexit_restore_term);
#if !defined(_WIN32)
        for (int sig : {SIGTERM, SIGHUP}) {
            struct sigaction cur{};
            if (::sigaction(sig, nullptr, &cur) == 0 && cur.sa_handler == SIG_DFL) {
                struct sigaction sa{};
                sa.sa_handler = raw_term_signal_handler;
                sigemptyset(&sa.sa_mask);
                sa.sa_flags = 0;
                (void)::sigaction(sig, &sa, nullptr);
            }
        }
#endif
    });
}
} // namespace detail

class RawTerminal {
public:
    RawTerminal() = default;
#if defined(_WIN32)
    RawTerminal(HANDLE h, DWORD orig) noexcept : handle_(h), active_(true), orig_mode_(orig) {
        detail::register_atexit_term(h, orig);
    }
#else
    RawTerminal(int fd, const struct termios& orig) noexcept : fd_(fd), active_(true), orig_(orig) {
        detail::register_atexit_term(fd, orig);
    }
#endif
    ~RawTerminal() { restore(); }
    RawTerminal(const RawTerminal&) = delete;
    auto operator=(const RawTerminal&) -> RawTerminal& = delete;
    RawTerminal(RawTerminal&& o) noexcept
#if defined(_WIN32)
        : handle_(o.handle_), active_(o.active_), orig_mode_(o.orig_mode_)
#else
        : fd_(o.fd_), active_(o.active_), orig_(o.orig_)
#endif
    {
        o.active_ = false;
    }
    auto operator=(RawTerminal&& o) noexcept -> RawTerminal& {
        if (this != &o) {
            restore();
#if defined(_WIN32)
            handle_ = o.handle_;
            orig_mode_ = o.orig_mode_;
#else
            fd_ = o.fd_;
            orig_ = o.orig_;
#endif
            active_ = o.active_;
            o.active_ = false;
        }
        return *this;
    }
    void restore() noexcept {
#if defined(_WIN32)
        if (active_ && handle_ != INVALID_HANDLE_VALUE) {
            ::SetConsoleMode(handle_, orig_mode_);
            active_ = false;
            detail::atexit_term_state().active.store(false, std::memory_order_release);
        }
#else
        if (active_ && fd_ >= 0) {
            ::tcsetattr(fd_, TCSAFLUSH, &orig_);
            active_ = false;
            detail::atexit_term_state().active.store(false, std::memory_order_release);
        }
#endif
    }
private:
#if defined(_WIN32)
    HANDLE handle_ = INVALID_HANDLE_VALUE;
    bool active_ = false;
    DWORD orig_mode_ = 0;
#else
    int fd_ = -1;
    bool active_ = false;
    struct termios orig_{};
#endif
};

[[nodiscard]] inline auto make_raw(std::int32_t fd = STDIN_FILENO) -> std::expected<RawTerminal, cfire::Error> {
#if defined(_WIN32)
    (void)fd;
    HANDLE hIn = ::GetStdHandle(STD_INPUT_HANDLE);
    DWORD orig = 0;
    if (hIn == INVALID_HANDLE_VALUE || !::GetConsoleMode(hIn, &orig)) {
        return cfire::make_error("GetConsoleMode failed (not a console)");
    }
#ifndef ENABLE_VIRTUAL_TERMINAL_INPUT
#define ENABLE_VIRTUAL_TERMINAL_INPUT 0x0200
#endif
    DWORD raw = (orig & ~static_cast<DWORD>(ENABLE_ECHO_INPUT | ENABLE_LINE_INPUT | ENABLE_PROCESSED_INPUT)) |
                static_cast<DWORD>(ENABLE_VIRTUAL_TERMINAL_INPUT);
    if (!::SetConsoleMode(hIn, raw)) {
        return cfire::make_error("SetConsoleMode failed");
    }
    return RawTerminal(hIn, orig);
#else
    struct termios orig{};
    if (::tcgetattr(fd, &orig) != 0) {
        return cfire::make_error("tcgetattr failed (not a tty)");
    }
    struct termios raw = orig;
    ::cfmakeraw(&raw);
    if (::tcsetattr(fd, TCSAFLUSH, &raw) != 0) {
        return cfire::make_error("tcsetattr failed");
    }
    return RawTerminal(fd, orig);
#endif
}

namespace detail {
inline auto signal_mutex() -> std::mutex& {
    static std::mutex mu;
    return mu;
}
inline auto signal_handlers() -> std::array<std::function<void(std::int32_t)>, 64>& {
    static std::array<std::function<void(std::int32_t)>, 64> handlers{};
    return handlers;
}
inline auto signal_pending_flags() noexcept -> std::array<std::atomic<int>, 64>& {
    static_assert(std::atomic<int>::is_always_lock_free, "signal dispatch requires lock-free atomic<int>");
    static std::array<std::atomic<int>, 64> flags{};
    return flags;
}
inline void dispatch_pending_signals() {
    auto& flags = signal_pending_flags();
    for (int s = 0; s < 64; ++s) {
        if (flags[static_cast<std::size_t>(s)].exchange(0, std::memory_order_acq_rel) != 0) {
            std::function<void(std::int32_t)> cb;
            {
                std::lock_guard<std::mutex> lk(signal_mutex());
                cb = signal_handlers()[static_cast<std::size_t>(s)];
            }
            if (cb) cb(static_cast<std::int32_t>(s));
        }
    }
}
#if defined(_WIN32)
inline auto signal_wake_event() noexcept -> std::atomic<HANDLE>& {
    static_assert(std::atomic<HANDLE>::is_always_lock_free);
    static std::atomic<HANDLE> ev{nullptr};
    return ev;
}
inline void ensure_signal_dispatcher() {
    static std::once_flag once;
    std::call_once(once, []() {
        HANDLE ev = ::CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (ev) {
            signal_wake_event().store(ev, std::memory_order_release);
            std::thread([ev]() {
                for (;;) {
                    DWORD rc = ::WaitForSingleObject(ev, INFINITE);
                    if (rc != WAIT_OBJECT_0) break;
                    dispatch_pending_signals();
                }
            }).detach();
        }
    });
}
#else
inline auto signal_write_fd() noexcept -> std::atomic<int>& {
    static_assert(std::atomic<int>::is_always_lock_free);
    static std::atomic<int> wfd{-1};
    return wfd;
}
inline void ensure_signal_dispatcher() {
    static std::once_flag once;
    std::call_once(once, []() {
        int pfd[2]{-1, -1};
        if (::pipe(pfd) == 0) {
            (void)::fcntl(pfd[0], F_SETFD, FD_CLOEXEC);
            (void)::fcntl(pfd[1], F_SETFD, FD_CLOEXEC);
            int fl0 = ::fcntl(pfd[0], F_GETFL, 0);
            if (fl0 >= 0) (void)::fcntl(pfd[0], F_SETFL, fl0 | O_NONBLOCK);
            int fl1 = ::fcntl(pfd[1], F_GETFL, 0);
            if (fl1 >= 0) (void)::fcntl(pfd[1], F_SETFL, fl1 | O_NONBLOCK);
            signal_write_fd().store(pfd[1], std::memory_order_release);
            int rfd = pfd[0];
            std::thread([rfd]() {
                struct pollfd pfd_in{};
                pfd_in.fd = rfd;
                pfd_in.events = POLLIN;
                for (;;) {
                    int prc = ::poll(&pfd_in, 1, -1);
                    if (prc < 0) {
                        if (errno == EINTR) continue;
                        break;
                    }
                    char drain[64];
                    while (::read(rfd, drain, sizeof(drain)) > 0) {}
                    dispatch_pending_signals();
                }
            }).detach();
        }
    });
}
#endif
inline void signal_trampoline(int sig) noexcept {
    if (sig >= 0 && sig < 64) {
        signal_pending_flags()[static_cast<std::size_t>(sig)].store(1, std::memory_order_release);
#if defined(_WIN32)
        if (HANDLE ev = signal_wake_event().load(std::memory_order_acquire)) {
            (void)::SetEvent(ev);
        }
#else
        int saved_errno = errno;
        int wfd = signal_write_fd().load(std::memory_order_acquire);
        if (wfd >= 0) {
            char byte_sig = static_cast<char>(sig);
            (void)::write(wfd, &byte_sig, 1);
        }
        errno = saved_errno;
#endif
    }
}
} // namespace detail

inline void on_signal(std::int32_t sig, std::function<void(std::int32_t)> handler) {
    if (sig >= 0 && sig < 64) {
        detail::ensure_signal_dispatcher();
        {
            std::lock_guard<std::mutex> lk(detail::signal_mutex());
            detail::signal_handlers()[static_cast<std::size_t>(sig)] = std::move(handler);
        }
#if defined(_WIN32)
        std::signal(static_cast<int>(sig), detail::signal_trampoline);
#else
        struct sigaction sa{};
        sa.sa_handler = detail::signal_trampoline;
        sigemptyset(&sa.sa_mask);
        sa.sa_flags = SA_RESTART;
        (void)::sigaction(static_cast<int>(sig), &sa, nullptr);
#endif
    }
}

namespace detail {

#if defined(_WIN32)
[[nodiscard]] inline auto win32_wide_to_utf8(const wchar_t* ws) -> std::string {
    if (!ws || !*ws) return {};
    int len = ::WideCharToMultiByte(CP_UTF8, 0, ws, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 1) return {};
    std::string out(static_cast<std::size_t>(len - 1), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, ws, -1, out.data(), len, nullptr, nullptr);
    return out;
}

[[nodiscard]] inline auto win32_known_folder(REFKNOWNFOLDERID rfid, std::string_view label)
    -> std::expected<std::filesystem::path, cfire::Error>
{
    PWSTR wide = nullptr;
    HRESULT hr = ::SHGetKnownFolderPath(rfid, KF_FLAG_CREATE, nullptr, &wide);
    auto guard = cfire::scope_exit([&] {
        if (wide) ::CoTaskMemFree(wide);
    });
    if (FAILED(hr) || !wide || !*wide) {
        return cfire::make_error(std::format("os.{}: SHGetKnownFolderPath failed (0x{:08x})",
            label, static_cast<unsigned long>(hr)));
    }
    std::string utf8 = win32_wide_to_utf8(wide);
    if (utf8.empty()) {
        return cfire::make_error(std::format("os.{}: empty known folder path", label));
    }
    return std::filesystem::path(win32_utf8_to_wide(utf8));
}
#endif

#if defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE && !defined(PLATFORM_WEB)
[[nodiscard]] inline auto os_objc_cls(const char* name) noexcept -> void* {
#if defined(__OBJC__) && __has_feature(objc_arc)
    return (__bridge void*)objc_getClass(name);
#else
    return reinterpret_cast<void*>(objc_getClass(name));
#endif
}
#endif

[[nodiscard]] inline auto validate_app_name(std::string_view app) -> std::expected<void, cfire::Error> {
    if (app.empty()) return {};
    if (app == "." || app == ".." || app.contains("..")) {
        return cfire::make_error(std::format("invalid app directory name '{}': path traversal is not allowed", app));
    }
    for (char c : app) {
        unsigned char uc = static_cast<unsigned char>(c);
        if (uc < 0x20 || uc == 0x7f || c == '/' || c == '\\' || c == ':') {
            return cfire::make_error("invalid app directory name: forbidden path or control character");
        }
    }
    return {};
}

[[nodiscard]] inline auto ensure_app_dir(
    const std::filesystem::path& base,
    std::string_view app,
    std::string_view fn_name
) -> std::expected<std::string, cfire::Error> {
    std::filesystem::path dir = base;
    if (!app.empty()) {
#if defined(_WIN32)
        dir /= win32_utf8_to_wide(app);
#else
        dir /= std::filesystem::path(app);
#endif
    }
    std::error_code ec;
#if !defined(_WIN32)
    bool existed = std::filesystem::exists(dir, ec);
#endif
    std::filesystem::create_directories(dir, ec);
    if (ec || !std::filesystem::is_directory(dir, ec)) {
        return cfire::make_error(std::format("os.{}: failed to create directory '{}': {}",
            fn_name, dir.string(), ec ? ec.message() : "not a directory"));
    }
#if !defined(_WIN32)
    if (!existed) {
        (void)::chmod(dir.c_str(), 0700);
    }
#endif
    auto u8 = dir.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

[[nodiscard]] inline auto validate_open_url(std::string_view url) -> std::expected<void, cfire::Error> {
    if (url.empty()) {
        return cfire::make_error("os.open_url requires a non-empty URL");
    }
    for (char c : url) {
        unsigned char uc = static_cast<unsigned char>(c);
        if (uc < 0x20 || uc == 0x7f) {
            return cfire::make_error("os.open_url rejects URLs containing ASCII control characters");
        }
    }
    std::size_t colon = url.find(':');
    if (colon == std::string_view::npos || colon == 0) {
        return cfire::make_error("os.open_url requires a valid URL scheme");
    }
    auto is_alpha = [](char c) noexcept {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    };
    auto is_scheme_rest = [&](char c) noexcept {
        return is_alpha(c) || (c >= '0' && c <= '9') || c == '+' || c == '.' || c == '-';
    };
    if (!is_alpha(url[0])) {
        return cfire::make_error("os.open_url URL scheme must start with an ASCII letter");
    }
    std::string scheme;
    scheme.reserve(colon);
    for (std::size_t i = 0; i < colon; ++i) {
        char c = url[i];
        if (i > 0 && !is_scheme_rest(c)) {
            return cfire::make_error("os.open_url URL contains invalid scheme character");
        }
        scheme.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c);
    }
    if (scheme == "file" || scheme == "javascript") {
        return cfire::make_error(std::format("os.open_url forbids '{}' URL scheme", scheme));
    }
    if (scheme == "mailto" || scheme == "tel") {
        if (url.size() <= colon + 1) {
            return cfire::make_error(std::format("os.open_url '{}' URL is missing target", scheme));
        }
        return {};
    }
    if (!url.substr(colon).starts_with("://") || url.size() <= colon + 3) {
        return cfire::make_error(std::format("os.open_url '{}' URL must include '://' and a host/target", scheme));
    }
    return {};
}

#if defined(CFIRE_TEST_MODE)
inline auto open_url_test_slot() -> std::pair<std::mutex&, std::string&> {
    static std::mutex mu;
    static std::string last_url;
    return {mu, last_url};
}

[[nodiscard]] inline auto is_headless_test() noexcept -> bool {
    if (const char* env_h = std::getenv("CFIRE_HEADLESS_TEST"); env_h && std::string_view(env_h) == "1") {
        return true;
    }
    return false;
}

[[nodiscard]] inline auto last_opened_url() -> std::string {
    auto [mu, slot] = open_url_test_slot();
    std::lock_guard<std::mutex> lk(mu);
    return slot;
}

inline void clear_last_opened_url() {
    auto [mu, slot] = open_url_test_slot();
    std::lock_guard<std::mutex> lk(mu);
    slot.clear();
}
#endif

} // namespace detail

[[nodiscard]] inline auto data_dir(std::string_view app = "") -> std::expected<std::string, cfire::Error> {
    if (auto ok = detail::validate_app_name(app); !ok) return std::unexpected(ok.error());
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    return cfire::make_error("os.data_dir is not supported on WebAssembly");
#elif defined(_WIN32)
    auto base = detail::win32_known_folder(FOLDERID_RoamingAppData, "data_dir");
    if (!base) return std::unexpected(base.error());
    return detail::ensure_app_dir(*base, app, "data_dir");
#elif defined(__APPLE__)
    std::string home = getenv("HOME").value_or("");
    if (home.empty()) return cfire::make_error("os.data_dir: HOME environment variable is not set");
    return detail::ensure_app_dir(std::filesystem::path(home) / "Library" / "Application Support", app, "data_dir");
#else
    std::filesystem::path base;
    if (std::string xdg = getenv("XDG_DATA_HOME").value_or(""); !xdg.empty()) {
        base = std::filesystem::path(xdg);
    } else {
        std::string home = getenv("HOME").value_or("");
        if (home.empty()) return cfire::make_error("os.data_dir: HOME environment variable is not set");
        base = std::filesystem::path(home) / ".local" / "share";
    }
    return detail::ensure_app_dir(base, app, "data_dir");
#endif
}

[[nodiscard]] inline auto cache_dir(std::string_view app = "") -> std::expected<std::string, cfire::Error> {
    if (auto ok = detail::validate_app_name(app); !ok) return std::unexpected(ok.error());
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    return cfire::make_error("os.cache_dir is not supported on WebAssembly");
#elif defined(_WIN32)
    auto base = detail::win32_known_folder(FOLDERID_LocalAppData, "cache_dir");
    if (!base) return std::unexpected(base.error());
    return detail::ensure_app_dir(*base / L"Cache", app, "cache_dir");
#elif defined(__APPLE__)
    std::string home = getenv("HOME").value_or("");
    if (home.empty()) return cfire::make_error("os.cache_dir: HOME environment variable is not set");
    return detail::ensure_app_dir(std::filesystem::path(home) / "Library" / "Caches", app, "cache_dir");
#else
    std::filesystem::path base;
    if (std::string xdg = getenv("XDG_CACHE_HOME").value_or(""); !xdg.empty()) {
        base = std::filesystem::path(xdg);
    } else {
        std::string home = getenv("HOME").value_or("");
        if (home.empty()) return cfire::make_error("os.cache_dir: HOME environment variable is not set");
        base = std::filesystem::path(home) / ".cache";
    }
    return detail::ensure_app_dir(base, app, "cache_dir");
#endif
}

[[nodiscard]] inline auto documents_dir() -> std::expected<std::string, cfire::Error> {
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    return cfire::make_error("os.documents_dir is not supported on WebAssembly");
#elif defined(_WIN32)
    auto base = detail::win32_known_folder(FOLDERID_Documents, "documents_dir");
    if (!base) return std::unexpected(base.error());
    return detail::ensure_app_dir(*base, "", "documents_dir");
#elif defined(__APPLE__)
    std::string home = getenv("HOME").value_or("");
    if (home.empty()) return cfire::make_error("os.documents_dir: HOME environment variable is not set");
    return detail::ensure_app_dir(std::filesystem::path(home) / "Documents", "", "documents_dir");
#else
    std::filesystem::path base;
    if (std::string xdg = getenv("XDG_DOCUMENTS_DIR").value_or(""); !xdg.empty()) {
        base = std::filesystem::path(xdg);
    } else {
        std::string home = getenv("HOME").value_or("");
        if (home.empty()) return cfire::make_error("os.documents_dir: HOME environment variable is not set");
        base = std::filesystem::path(home) / "Documents";
    }
    return detail::ensure_app_dir(base, "", "documents_dir");
#endif
}

[[nodiscard]] inline auto open_url(std::string_view url) -> std::expected<void, cfire::Error> {
    if (auto ok = detail::validate_open_url(url); !ok) return std::unexpected(ok.error());
#if defined(CFIRE_TEST_MODE)
    if (detail::is_headless_test()) {
        auto [mu, slot] = detail::open_url_test_slot();
        std::lock_guard<std::mutex> lk(mu);
        slot.assign(url);
        return {};
    }
#endif
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    return cfire::make_error("os.open_url is not supported on WebAssembly");
#elif defined(_WIN32)
    std::wstring wurl = detail::win32_utf8_to_wide(url);
    HINSTANCE res = ::ShellExecuteW(nullptr, L"open", wurl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<std::intptr_t>(res) <= 32) {
        return cfire::make_error(std::format("os.open_url: ShellExecuteW failed (code {})",
            static_cast<long>(reinterpret_cast<std::intptr_t>(res))));
    }
    return {};
#elif defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
    auto* raw_url = new std::string(url);
    auto trampoline = [](void* ctx) noexcept {
        std::unique_ptr<std::string> owned_url(static_cast<std::string*>(ctx));
        void* pool = ::objc_autoreleasePoolPush();
        auto pool_guard = cfire::scope_exit([&] { ::objc_autoreleasePoolPop(pool); });

        void* nsstr_cls = detail::os_objc_cls("NSString");
        void* nsurl_cls = detail::os_objc_cls("NSURL");
        void* nsdict_cls = detail::os_objc_cls("NSDictionary");
        void* uiapp_cls = detail::os_objc_cls("UIApplication");
        if (!nsstr_cls || !nsurl_cls || !nsdict_cls || !uiapp_cls) return;

        using FnStr = void* (*)(void*, SEL, const char*);
        using FnUrl = void* (*)(void*, SEL, void*);
        using FnDict = void* (*)(void*, SEL);
        using FnApp = void* (*)(void*, SEL);
        using FnOpen = void (*)(void*, SEL, void*, void*, void*);

        void* ns_str = reinterpret_cast<FnStr>(objc_msgSend)(
            nsstr_cls, sel_registerName("stringWithUTF8String:"), owned_url->c_str());
        if (!ns_str) return;
        void* ns_url = reinterpret_cast<FnUrl>(objc_msgSend)(
            nsurl_cls, sel_registerName("URLWithString:"), ns_str);
        if (!ns_url) return;
        void* opts = reinterpret_cast<FnDict>(objc_msgSend)(nsdict_cls, sel_registerName("dictionary"));
        void* app = reinterpret_cast<FnApp>(objc_msgSend)(uiapp_cls, sel_registerName("sharedApplication"));
        if (!app) return;
        reinterpret_cast<FnOpen>(objc_msgSend)(
            app, sel_registerName("openURL:options:completionHandler:"), ns_url, opts, nullptr);
    };
    ::dispatch_async_f(dispatch_get_main_queue(), raw_url, +trampoline);
    return {};
#else
    posix_spawn_file_actions_t actions;
    ::posix_spawn_file_actions_init(&actions);
    ::posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    ::posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
    ::posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);

#if defined(__APPLE__)
    std::string bin = "/usr/bin/open";
    std::string argv0 = "open";
    char** env = *_NSGetEnviron();
#else
    std::string bin = "xdg-open";
    std::string argv0 = "xdg-open";
    char** env = ::environ;
#endif
    std::string url_str(url);
    char* argv[] = { argv0.data(), url_str.data(), nullptr };
    pid_t pid = 0;
    int spawn_rc = ::posix_spawnp(&pid, bin.c_str(), &actions, nullptr, argv, env);
    ::posix_spawn_file_actions_destroy(&actions);
    if (spawn_rc != 0) {
        return cfire::make_error(std::format("os.open_url: posix_spawnp('{}') failed: {}", bin, std::strerror(spawn_rc)));
    }
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        return cfire::make_error(std::format("os.open_url: '{}' exited with status {}",
            argv0, WIFEXITED(status) ? WEXITSTATUS(status) : status));
    }
    return {};
#endif
}

[[nodiscard]] inline auto resource_dir() -> std::expected<std::string, cfire::Error> {
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    return std::string("/");
#else
    std::error_code ec;
    std::filesystem::path exe_path;
#if defined(_WIN32)
    std::vector<wchar_t> wbuf(512, L'\0');
    while (true) {
        DWORD copied = ::GetModuleFileNameW(nullptr, wbuf.data(), static_cast<DWORD>(wbuf.size()));
        if (copied == 0) break;
        if (copied < wbuf.size() - 1) {
            exe_path = std::filesystem::path(std::wstring(wbuf.data(), copied));
            break;
        }
        if (wbuf.size() >= 32768) break;
        wbuf.resize(wbuf.size() * 2, L'\0');
    }
#elif defined(__APPLE__)
    char ebuf[2048];
    std::uint32_t esz = sizeof(ebuf);
    if (::_NSGetExecutablePath(ebuf, &esz) == 0) {
        auto can = std::filesystem::weakly_canonical(std::filesystem::path(ebuf), ec);
        exe_path = (!ec && !can.empty()) ? can : std::filesystem::path(ebuf);
    } else if (esz > sizeof(ebuf)) {
        std::string dyn(esz, '\0');
        if (::_NSGetExecutablePath(dyn.data(), &esz) == 0) {
            auto can = std::filesystem::weakly_canonical(std::filesystem::path(dyn.c_str()), ec);
            exe_path = (!ec && !can.empty()) ? can : std::filesystem::path(dyn.c_str());
        }
    }
#elif defined(__linux__)
    auto link_p = std::filesystem::read_symlink("/proc/self/exe", ec);
    if (!ec && !link_p.empty()) {
        exe_path = link_p;
    }
#endif
    if (!exe_path.empty() && exe_path.has_parent_path()) {
        auto exe_dir = exe_path.parent_path();
#if defined(__APPLE__) && !CFIRE_TARGET_IOS
        auto mac_res = exe_dir.parent_path() / "Resources";
        if (std::filesystem::is_directory(mac_res, ec)) {
            auto canon = std::filesystem::weakly_canonical(mac_res, ec);
            return (!ec && !canon.empty()) ? canon.string() : mac_res.string();
        }
#endif
        return exe_dir.string();
    }
    auto cur = std::filesystem::current_path(ec);
    if (ec) {
        return cfire::make_error(std::format("os.resource_dir failed: {}", ec.message()));
    }
    return cur.string();
#endif
}

[[nodiscard]] inline auto app_version() -> std::string {
    return cfire::detail::app_version_storage();
}

[[nodiscard]] inline auto app_build() -> std::string {
    return cfire::detail::app_build_storage();
}

} // namespace cfire::os
