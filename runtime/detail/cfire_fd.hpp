#pragma once

#include "../cfire_prelude.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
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
#undef GetObject
#undef SendMessage
#undef PostMessage
#undef GetMessage
#undef CreateFile
#undef DeleteFile
#undef CopyFile
#undef MoveFile
#undef CreateDirectory
#undef RemoveDirectory
#undef CreateEvent
#undef CreateMutex
#undef GetCurrentTime
#undef Yield
#undef ERROR
#undef OPTIONAL
#undef interface
#undef min
#undef max
#undef LoadImage
#undef DrawText
#undef PlaySound
#undef SetPort
#undef SearchPath
#undef FormatMessage
#undef GetUserName
#undef GetComputerName
#include <chrono>
#include <mutex>
#include <unordered_map>
#else
#include <unistd.h>
#include <fcntl.h>
#if !defined(__EMSCRIPTEN__)
#include <poll.h>
#include <termios.h>
#endif
#endif

// --- Safe, EINTR-Resilient POSIX File Descriptor Primitives & Console Input ---
namespace cfire::detail {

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
            return make_error(rt_fmt::Buf{}.lit("fd_read(").val(fd).lit(") failed: ").lit(std::strerror(errno)).str());
        }
        return static_cast<std::size_t>(n);
    }
#else
    SOCKET s = INVALID_SOCKET;
    if (lookup_win32_socket_fd(fd, s)) {
        int chunk = static_cast<int>(std::min<std::size_t>(buf.size(), 0x7fffffffU));
        int n = ::recv(s, reinterpret_cast<char*>(buf.data()), chunk, 0);
        if (n < 0) {
            return make_error(rt_fmt::Buf{}.lit("fd_read(").val(fd).lit(") socket recv failed: ").val(::WSAGetLastError()).str());
        }
        return static_cast<std::size_t>(n);
    }
    int n = ::_read(fd, buf.data(), static_cast<unsigned int>(std::min<std::size_t>(buf.size(), 0x7fffffffU)));
    if (n < 0) {
        return make_error(rt_fmt::Buf{}.lit("fd_read(").val(fd).lit(") failed: ").lit(std::strerror(errno)).str());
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
            return make_error(rt_fmt::Buf{}.lit("fd_write(").val(fd).lit(") failed: ").lit(std::strerror(errno)).str());
        }
        if (n == 0) {
            return make_error(rt_fmt::Buf{}.lit("fd_write(").val(fd).lit(") wrote 0 bytes").str());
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
                return make_error(rt_fmt::Buf{}.lit("fd_write(").val(fd).lit(") socket send failed: ").val(::WSAGetLastError()).str());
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
            return make_error(rt_fmt::Buf{}.lit("fd_write(").val(fd).lit(") failed: ").lit(std::strerror(errno)).str());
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
            return make_error(rt_fmt::Buf{}.lit("fd_read_all exceeded max_bytes limit (").val(max_bytes).push(')').str());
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
            return make_error(rt_fmt::Buf{}.lit("unexpected EOF in read_exact (expected ").val(exact_bytes).lit(" bytes, got ").val(total).push(')').str());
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
            return make_error(rt_fmt::Buf{}.lit("fd_close(").val(fd).lit(") closesocket failed: ").val(::WSAGetLastError()).str());
        }
        return {};
    }
    if (::_close(fd) != 0) {
        return make_error(rt_fmt::Buf{}.lit("fd_close(").val(fd).lit(") failed: ").lit(std::strerror(errno)).str());
    }
    return {};
#else
    while (::close(fd) != 0) {
        if (errno == EINTR) continue;
        return make_error(rt_fmt::Buf{}.lit("fd_close(").val(fd).lit(") failed: ").lit(std::strerror(errno)).str());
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

} // namespace cfire::detail
