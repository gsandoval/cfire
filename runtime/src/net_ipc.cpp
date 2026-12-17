// runtime/src/net_ipc.cpp — core:net/ipc C-ABI Implementation (libcfire_net_ipc.a)

#include "../abi/cfire_net_ipc_abi.h"
#include "../abi/cfire_abi_cpp.hpp"
#include "../detail/cfire_cache_paths.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
// Wasm stubs
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX 1
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN 1
#endif
#include <windows.h>
#include <sddl.h>
#if defined(_MSC_VER)
#pragma comment(lib, "advapi32.lib")
#endif
#else
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
#include <sys/ucred.h>
#endif
#endif

struct cfire_ipc_conn_t_s {
#if defined(_WIN32)
    HANDLE pipe{INVALID_HANDLE_VALUE};
#else
    int fd{-1};
#endif
    int timeout_ms{0};
    std::string endpoint{};
};

struct cfire_ipc_server_t_s {
#if defined(_WIN32)
    HANDLE pipe{INVALID_HANDLE_VALUE};
    bool closed{false};
#else
    int fd{-1};
    bool owns_path{false};
#endif
    std::string endpoint{};
};

namespace {

auto sanitize_ep_name(std::string_view name) -> std::string {
    std::string out;
    out.reserve(name.size());
    for (char c : name) {
        unsigned char uc = static_cast<unsigned char>(c);
        if ((uc >= 'a' && uc <= 'z') || (uc >= 'A' && uc <= 'Z') ||
            (uc >= '0' && uc <= '9') || c == '-' || c == '_') {
            out.push_back(c);
        } else {
            out.push_back('_');
        }
    }
    if (out.empty()) out = "ipc";
    return out;
}

#if defined(_WIN32)
auto utf8_to_wide(std::string_view s) -> std::wstring {
    if (s.empty()) return {};
    int len = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring w(static_cast<std::size_t>(len), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), len);
    return w;
}

auto current_user_sid_wstr() -> std::wstring {
    HANDLE tok = nullptr;
    if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &tok)) return L"CO";
    DWORD needed = 0;
    ::GetTokenInformation(tok, TokenUser, nullptr, 0, &needed);
    std::vector<std::uint8_t> buf(needed);
    std::wstring sid_str = L"CO";
    if (needed > 0 && ::GetTokenInformation(tok, TokenUser, buf.data(), needed, &needed)) {
        auto* tu = reinterpret_cast<TOKEN_USER*>(buf.data());
        LPWSTR raw_sid = nullptr;
        if (::ConvertSidToStringSidW(tu->User.Sid, &raw_sid) && raw_sid) {
            sid_str = raw_sid;
            ::LocalFree(raw_sid);
        }
    }
    ::CloseHandle(tok);
    return sid_str;
}

struct WinOwnerSa {
    SECURITY_ATTRIBUTES sa{};
    PSECURITY_DESCRIPTOR sd{nullptr};
    bool ok{false};
    ~WinOwnerSa() {
        if (sd) ::LocalFree(sd);
    }
};

auto make_owner_only_sa() -> WinOwnerSa {
    WinOwnerSa res;
    std::wstring sid = current_user_sid_wstr();
    // Owner + SYSTEM full access, Creator/Interactive read/write denied for others
    std::wstring sddl = L"D:P(A;;GA;;;SY)(A;;GA;;;" + sid + L")";
    if (::ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &res.sd, nullptr)) {
        res.sa.nLength = sizeof(SECURITY_ATTRIBUTES);
        res.sa.lpSecurityDescriptor = res.sd;
        res.sa.bInheritHandle = FALSE;
        res.ok = true;
    }
    return res;
}

auto create_owner_pipe_instance(const std::wstring& pipe_name) -> HANDLE {
    auto osa = make_owner_only_sa();
    return ::CreateNamedPipeW(
        pipe_name.c_str(),
        PIPE_ACCESS_DUPLEX,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        PIPE_UNLIMITED_INSTANCES,
        65536,
        65536,
        0,
        osa.ok ? &osa.sa : nullptr
    );
}
#endif

} // namespace

extern "C" {

void cfire_ipc_endpoint(const char* name_ptr, size_t name_len, cfire_owned_str* out) {
    if (!out) return;
    std::string_view name = (name_ptr && name_len > 0) ? std::string_view(name_ptr, name_len) : std::string_view("cfire");
    std::string safe = sanitize_ep_name(name);
#if defined(_WIN32)
    std::string ep = std::format(R"(\\.\pipe\cfire-{}-{})", ::GetCurrentProcessId(), safe);
    *out = cfire_owned_str_copy(ep.data(), ep.size());
#elif defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    std::string ep = "wasm-ipc://" + safe;
    *out = cfire_owned_str_copy(ep.data(), ep.size());
#else
    auto dir = cfire::detail::user_cache_dir("ipc");
    std::string ep = (dir / (safe + ".sock")).string();
    if (ep.size() >= 100) {
        std::uint64_t h = 14695981039346656037ULL;
        for (unsigned char c : name) {
            h ^= c;
            h *= 1099511628211ULL;
        }
        std::string short_name = std::format("{:016x}.sock", h);
        std::string candidate = (dir / short_name).string();
        if (candidate.size() < 100) {
            ep = std::move(candidate);
        } else {
            static cfire::detail::SecureTempDir s_ipc_dir("cfire_ipc");
            ep = s_ipc_dir.file(short_name).string();
        }
    }
    *out = cfire_owned_str_copy(ep.data(), ep.size());
#endif
}

int cfire_ipc_listen(const char* ep_ptr, size_t ep_len, cfire_ipc_server_t* out_srv, cfire_error* out_err) {
    if (out_srv) *out_srv = nullptr;
    std::string ep = (ep_ptr && ep_len > 0) ? std::string(ep_ptr, ep_len) : std::string{};
    if (ep.empty()) {
        cfire::abi::set_err(out_err, "ipc.listen: empty endpoint");
        return 0;
    }
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    cfire::abi::set_err(out_err, "ipc.listen is not supported in browser WebAssembly");
    return 0;
#elif defined(_WIN32)
    std::wstring wname = utf8_to_wide(ep);
    HANDLE h = create_owner_pipe_instance(wname);
    if (h == INVALID_HANDLE_VALUE) {
        cfire::abi::set_err(out_err, std::format("ipc.listen failed for {}: win32 error {}", ep, ::GetLastError()));
        return 0;
    }
    auto* srv = new cfire_ipc_server_t_s{};
    srv->pipe = h;
    srv->endpoint = std::move(ep);
    if (out_srv) *out_srv = srv;
    return 1;
#else
    if (ep.size() >= sizeof(sockaddr_un{}.sun_path)) {
        cfire::abi::set_err(out_err, std::format("ipc.listen: socket path exceeds {} bytes: {}", sizeof(sockaddr_un{}.sun_path) - 1, ep));
        return 0;
    }
    std::filesystem::path p(ep);
    if (p.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(p.parent_path(), ec);
        ::chmod(p.parent_path().c_str(), 0700);
    }
    struct stat st{};
    if (::lstat(ep.c_str(), &st) == 0) {
        if (!S_ISSOCK(st.st_mode)) {
            cfire::abi::set_err(out_err, std::format("ipc.listen refused: existing path is not a socket ({})", ep));
            return 0;
        }
        // Check if live listener owns the socket before removing stale socket file
        int probe = ::socket(AF_UNIX, SOCK_STREAM, 0);
        if (probe >= 0) {
            int flags = ::fcntl(probe, F_GETFL, 0);
            if (flags >= 0) ::fcntl(probe, F_SETFL, flags | O_NONBLOCK);
            sockaddr_un addr{};
            addr.sun_family = AF_UNIX;
            std::snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", ep.c_str());
            int rc = ::connect(probe, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
            int err_no = errno;
            ::close(probe);
            if (rc == 0 || err_no == EINPROGRESS || err_no == EAGAIN || err_no == EWOULDBLOCK || err_no == EISCONN) {
                cfire::abi::set_err(out_err, std::format("ipc.listen refused: live listener already bound to {}", ep));
                return 0;
            }
        }
        if (::unlink(ep.c_str()) != 0) {
            cfire::abi::set_err(out_err, std::format("ipc.listen failed to unlink stale socket {}: {}", ep, std::strerror(errno)));
            return 0;
        }
    }
    int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        cfire::abi::set_err(out_err, std::format("ipc.listen socket() failed: {}", std::strerror(errno)));
        return 0;
    }
#ifdef SO_NOSIGPIPE
    int one = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", ep.c_str());
    if (::bind(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) {
        int e = errno;
        ::close(fd);
        cfire::abi::set_err(out_err, std::format("ipc.listen bind({}) failed: {}", ep, std::strerror(e)));
        return 0;
    }
    (void)::chmod(ep.c_str(), 0600);
    if (::listen(fd, 64) != 0) {
        int e = errno;
        ::close(fd);
        ::unlink(ep.c_str());
        cfire::abi::set_err(out_err, std::format("ipc.listen listen({}) failed: {}", ep, std::strerror(e)));
        return 0;
    }
    auto* srv = new cfire_ipc_server_t_s{};
    srv->fd = fd;
    srv->owns_path = true;
    srv->endpoint = std::move(ep);
    if (out_srv) *out_srv = srv;
    return 1;
#endif
}

int cfire_ipc_connect(const char* ep_ptr, size_t ep_len, int32_t timeout_ms, cfire_ipc_conn_t* out_conn, cfire_error* out_err) {
    if (out_conn) *out_conn = nullptr;
    std::string ep = (ep_ptr && ep_len > 0) ? std::string(ep_ptr, ep_len) : std::string{};
    if (ep.empty()) {
        cfire::abi::set_err(out_err, "ipc.connect: empty endpoint");
        return 0;
    }
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    (void)timeout_ms;
    cfire::abi::set_err(out_err, "ipc.connect is not supported in browser WebAssembly");
    return 0;
#elif defined(_WIN32)
    std::wstring wname = utf8_to_wide(ep);
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms > 0 ? timeout_ms : 5000);
    HANDLE h = INVALID_HANDLE_VALUE;
    for (;;) {
        h = ::CreateFileW(wname.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h != INVALID_HANDLE_VALUE) break;
        DWORD err = ::GetLastError();
        if (err == ERROR_PIPE_BUSY) {
            auto rem = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
            if (rem <= 0) {
                cfire::abi::set_err(out_err, "ipc.connect timed out waiting for pipe", 408);
                return 0;
            }
            (void)::WaitNamedPipeW(wname.c_str(), static_cast<DWORD>(std::min<long long>(rem, 100)));
            continue;
        }
        if (err == ERROR_FILE_NOT_FOUND && timeout_ms > 0) {
            auto rem = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
            if (rem > 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                continue;
            }
        }
        cfire::abi::set_err(out_err, std::format("ipc.connect failed for {}: win32 error {}", ep, err));
        return 0;
    }
    auto* c = new cfire_ipc_conn_t_s{};
    c->pipe = h;
    c->endpoint = std::move(ep);
    if (out_conn) *out_conn = c;
    return 1;
#else
    if (ep.size() >= sizeof(sockaddr_un{}.sun_path)) {
        cfire::abi::set_err(out_err, "ipc.connect: socket path too long");
        return 0;
    }
    int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        cfire::abi::set_err(out_err, std::format("ipc.connect socket() failed: {}", std::strerror(errno)));
        return 0;
    }
#ifdef SO_NOSIGPIPE
    int one = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", ep.c_str());
    int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags >= 0 && timeout_ms > 0) {
        ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
    int rc = ::connect(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
    if (rc != 0) {
        if ((errno == EINPROGRESS || errno == EAGAIN) && timeout_ms > 0) {
            pollfd pfd{fd, POLLOUT, 0};
            int pr = ::poll(&pfd, 1, timeout_ms);
            int so_err = 0;
            socklen_t slen = sizeof(so_err);
            if (pr > 0 && ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_err, &slen) == 0 && so_err == 0) {
                if (flags >= 0) ::fcntl(fd, F_SETFL, flags);
            } else {
                ::close(fd);
                cfire::abi::set_err(out_err, pr == 0 ? "ipc.connect timed out" : "ipc.connect failed", pr == 0 ? 408 : 1);
                return 0;
            }
        } else {
            int e = errno;
            ::close(fd);
            cfire::abi::set_err(out_err, std::format("ipc.connect({}) failed: {}", ep, std::strerror(e)));
            return 0;
        }
    } else if (flags >= 0) {
        ::fcntl(fd, F_SETFL, flags);
    }
    auto* c = new cfire_ipc_conn_t_s{};
    c->fd = fd;
    c->endpoint = std::move(ep);
    if (out_conn) *out_conn = c;
    return 1;
#endif
}

void cfire_ipc_server_destroy(cfire_ipc_server_t srv) {
    if (!srv) return;
    cfire_ipc_server_close(srv);
    delete srv;
}

int cfire_ipc_server_accept(cfire_ipc_server_t srv, cfire_ipc_conn_t* out_conn, cfire_error* out_err) {
    if (out_conn) *out_conn = nullptr;
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    (void)srv;
    cfire::abi::set_err(out_err, "ipc.accept unsupported on wasm");
    return 0;
#elif defined(_WIN32)
    if (!srv || srv->closed || srv->pipe == INVALID_HANDLE_VALUE) {
        cfire::abi::set_err(out_err, "ipc listener is closed");
        return 0;
    }
    HANDLE h = srv->pipe;
    BOOL ok = ::ConnectNamedPipe(h, nullptr);
    if (!ok && ::GetLastError() != ERROR_PIPE_CONNECTED) {
        cfire::abi::set_err(out_err, std::format("ipc.accept ConnectNamedPipe failed: {}", ::GetLastError()));
        return 0;
    }
    std::wstring wname = utf8_to_wide(srv->endpoint);
    srv->pipe = create_owner_pipe_instance(wname);
    auto* c = new cfire_ipc_conn_t_s{};
    c->pipe = h;
    c->endpoint = srv->endpoint;
    if (out_conn) *out_conn = c;
    return 1;
#else
    if (!srv || srv->fd < 0) {
        cfire::abi::set_err(out_err, "ipc listener is closed");
        return 0;
    }
    for (;;) {
        int cfd = ::accept(srv->fd, nullptr, nullptr);
        if (cfd < 0) {
            if (errno == EINTR) continue;
            cfire::abi::set_err(out_err, std::format("ipc.accept failed: {}", std::strerror(errno)));
            return 0;
        }
#ifdef SO_NOSIGPIPE
        int one = 1;
        ::setsockopt(cfd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
        auto* c = new cfire_ipc_conn_t_s{};
        c->fd = cfd;
        c->endpoint = srv->endpoint;
        if (out_conn) *out_conn = c;
        return 1;
    }
#endif
}

void cfire_ipc_server_close(cfire_ipc_server_t srv) {
    if (!srv) return;
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    (void)srv;
#elif defined(_WIN32)
    srv->closed = true;
    HANDLE h = std::exchange(srv->pipe, INVALID_HANDLE_VALUE);
    if (h != INVALID_HANDLE_VALUE) ::CloseHandle(h);
#else
    int f = std::exchange(srv->fd, -1);
    if (f >= 0) ::close(f);
    if (srv->owns_path && !srv->endpoint.empty()) {
        srv->owns_path = false;
        ::unlink(srv->endpoint.c_str());
    }
#endif
}

int cfire_ipc_server_is_open(cfire_ipc_server_t srv) {
    if (!srv) return 0;
#if defined(_WIN32)
    return (!srv->closed && srv->pipe != INVALID_HANDLE_VALUE) ? 1 : 0;
#elif defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    return 0;
#else
    return srv->fd >= 0 ? 1 : 0;
#endif
}

void cfire_ipc_server_endpoint(cfire_ipc_server_t srv, cfire_owned_str* out) {
    if (!out) return;
    if (!srv) {
        *out = cfire_owned_str{};
        return;
    }
    *out = cfire_owned_str_copy(srv->endpoint.data(), srv->endpoint.size());
}

void cfire_ipc_conn_destroy(cfire_ipc_conn_t conn) {
    if (!conn) return;
    cfire_ipc_conn_close(conn);
    delete conn;
}

int cfire_ipc_conn_read_bytes(cfire_ipc_conn_t conn, size_t max_bytes, cfire_owned_bytes* out, cfire_error* out_err) {
    if (out) *out = cfire_owned_bytes{};
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    (void)conn;
    (void)max_bytes;
    cfire::abi::set_err(out_err, "ipc read unsupported on wasm");
    return 0;
#elif defined(_WIN32)
    if (!conn || conn->pipe == INVALID_HANDLE_VALUE) {
        cfire::abi::set_err(out_err, "ipc connection closed");
        return 0;
    }
    if (max_bytes == 0) return 1;
    std::vector<std::uint8_t> buf(max_bytes);
    DWORD rd = 0;
    if (!::ReadFile(conn->pipe, buf.data(), static_cast<DWORD>(std::min<size_t>(max_bytes, 1 << 30)), &rd, nullptr)) {
        DWORD e = ::GetLastError();
        if (e == ERROR_BROKEN_PIPE) {
            return 1;
        }
        cfire::abi::set_err(out_err, std::format("ipc read failed: win32 error {}", e));
        return 0;
    }
    buf.resize(rd);
    if (out) *out = cfire_owned_bytes_copy(buf.data(), buf.size());
    return 1;
#else
    if (!conn || conn->fd < 0) {
        cfire::abi::set_err(out_err, "ipc connection closed");
        return 0;
    }
    if (max_bytes == 0) return 1;
    std::vector<std::uint8_t> buf(max_bytes);
    for (;;) {
        ssize_t r = ::recv(conn->fd, buf.data(), max_bytes, 0);
        if (r < 0) {
            if (errno == EINTR) continue;
            cfire::abi::set_err(out_err, std::format("ipc read failed: {}", std::strerror(errno)));
            return 0;
        }
        buf.resize(static_cast<std::size_t>(r));
        if (out) *out = cfire_owned_bytes_copy(buf.data(), buf.size());
        return 1;
    }
#endif
}

int cfire_ipc_conn_read_exact(cfire_ipc_conn_t conn, size_t n, cfire_owned_bytes* out, cfire_error* out_err) {
    if (out) *out = cfire_owned_bytes{};
    if (n == 0) return 1;
    std::vector<std::uint8_t> acc;
    acc.reserve(n);
    while (acc.size() < n) {
        cfire_owned_bytes chunk{};
        if (!cfire_ipc_conn_read_bytes(conn, n - acc.size(), &chunk, out_err)) {
            return 0;
        }
        if (chunk.len == 0) {
            cfire_owned_bytes_free(&chunk);
            cfire::abi::set_err(out_err, "ipc read_exact: unexpected EOF");
            return 0;
        }
        acc.insert(acc.end(), chunk.ptr, chunk.ptr + chunk.len);
        cfire_owned_bytes_free(&chunk);
    }
    if (out) *out = cfire_owned_bytes_copy(acc.data(), acc.size());
    return 1;
}

int cfire_ipc_conn_read_text(cfire_ipc_conn_t conn, size_t max_bytes, cfire_owned_str* out, cfire_error* out_err) {
    if (out) *out = cfire_owned_str{};
    cfire_owned_bytes bytes{};
    if (!cfire_ipc_conn_read_bytes(conn, max_bytes, &bytes, out_err)) return 0;
    if (out) *out = cfire_owned_str_copy(reinterpret_cast<const char*>(bytes.ptr), bytes.len);
    cfire_owned_bytes_free(&bytes);
    return 1;
}

int cfire_ipc_conn_read_into(cfire_ipc_conn_t conn, uint8_t* buf, size_t cap, size_t* out_n, cfire_error* out_err) {
    if (out_n) *out_n = 0;
    if (cap == 0 || !buf) return 1;
    cfire_owned_bytes bytes{};
    if (!cfire_ipc_conn_read_bytes(conn, cap, &bytes, out_err)) return 0;
    std::size_t n = std::min<std::size_t>(bytes.len, cap);
    if (n > 0 && bytes.ptr) std::memcpy(buf, bytes.ptr, n);
    cfire_owned_bytes_free(&bytes);
    if (out_n) *out_n = n;
    return 1;
}

int cfire_ipc_conn_read_bytes_until(cfire_ipc_conn_t conn, uint8_t delim, size_t max_bytes, cfire_owned_bytes* out, cfire_error* out_err) {
    if (out) *out = cfire_owned_bytes{};
    std::vector<std::uint8_t> buf;
    std::size_t limit = max_bytes > 0 ? max_bytes : 65536;
    while (buf.size() < limit) {
        std::uint8_t b = 0;
        std::size_t got = 0;
        if (!cfire_ipc_conn_read_into(conn, &b, 1, &got, out_err)) return 0;
        if (got == 0) break;
        buf.push_back(b);
        if (b == delim) break;
    }
    if (out) *out = cfire_owned_bytes_copy(buf.data(), buf.size());
    return 1;
}

int cfire_ipc_conn_read_line(cfire_ipc_conn_t conn, size_t max_bytes, cfire_owned_str* out, cfire_error* out_err) {
    if (out) *out = cfire_owned_str{};
    std::string line;
    std::size_t limit = max_bytes > 0 ? max_bytes : 65536;
    while (line.size() < limit) {
        uint8_t b = 0;
        std::size_t got = 0;
        if (!cfire_ipc_conn_read_into(conn, &b, 1, &got, out_err)) return 0;
        if (got == 0) break;
        if (b == static_cast<uint8_t>('\n')) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (out) *out = cfire_owned_str_copy(line.data(), line.size());
            return 1;
        }
        line.push_back(static_cast<char>(b));
    }
    if (line.empty()) return 0;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (out) *out = cfire_owned_str_copy(line.data(), line.size());
    return 1;
}

int cfire_ipc_conn_write_bytes(cfire_ipc_conn_t conn, const uint8_t* data, size_t len, size_t* out_written, cfire_error* out_err) {
    if (out_written) *out_written = 0;
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    (void)conn; (void)data; (void)len;
    cfire::abi::set_err(out_err, "ipc write unsupported on wasm");
    return 0;
#elif defined(_WIN32)
    if (!conn || conn->pipe == INVALID_HANDLE_VALUE) {
        cfire::abi::set_err(out_err, "ipc connection closed");
        return 0;
    }
    size_t sent = 0;
    while (sent < len) {
        DWORD wr = 0;
        if (!::WriteFile(conn->pipe, data + sent, static_cast<DWORD>(std::min<size_t>(len - sent, 1 << 30)), &wr, nullptr) || wr == 0) {
            cfire::abi::set_err(out_err, std::format("ipc write failed: win32 error {}", ::GetLastError()));
            return 0;
        }
        sent += wr;
    }
    if (out_written) *out_written = sent;
    return 1;
#else
    if (!conn || conn->fd < 0) {
        cfire::abi::set_err(out_err, "ipc connection closed");
        return 0;
    }
    size_t sent = 0;
    while (sent < len) {
        int flags = 0;
#ifdef MSG_NOSIGPIPE
        flags = MSG_NOSIGPIPE;
#endif
        ssize_t r = ::send(conn->fd, data + sent, len - sent, flags);
        if (r <= 0) {
            if (r < 0 && errno == EINTR) continue;
            cfire::abi::set_err(out_err, std::format("ipc write failed: {}", std::strerror(errno)));
            return 0;
        }
        sent += static_cast<size_t>(r);
    }
    if (out_written) *out_written = sent;
    return 1;
#endif
}

int cfire_ipc_conn_write_text(cfire_ipc_conn_t conn, const char* data, size_t len, size_t* out_written, cfire_error* out_err) {
    return cfire_ipc_conn_write_bytes(conn, reinterpret_cast<const std::uint8_t*>(data), len, out_written, out_err);
}

void cfire_ipc_conn_set_timeout_ms(cfire_ipc_conn_t conn, int ms) {
    if (!conn) return;
    conn->timeout_ms = ms;
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__) && !defined(PLATFORM_WEB)
    if (conn->fd >= 0 && ms >= 0) {
        struct timeval tv{};
        tv.tv_sec = ms / 1000;
        tv.tv_usec = static_cast<decltype(tv.tv_usec)>((ms % 1000) * 1000);
        ::setsockopt(conn->fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        ::setsockopt(conn->fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    }
#endif
}

int cfire_ipc_conn_peer_credentials(cfire_ipc_conn_t conn, cfire_ipc_peer_cred* out_cred, cfire_error* out_err) {
    if (out_cred) *out_cred = cfire_ipc_peer_cred{-1, 0, -1, -1};
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    (void)conn;
    cfire::abi::set_err(out_err, "peer_credentials unsupported on wasm");
    return 0;
#elif defined(_WIN32)
    if (!conn || conn->pipe == INVALID_HANDLE_VALUE) {
        cfire::abi::set_err(out_err, "ipc connection closed");
        return 0;
    }
    ULONG pid = 0;
    if (::GetNamedPipeClientProcessId(conn->pipe, &pid)) {
        if (out_cred) *out_cred = cfire_ipc_peer_cred{static_cast<int64_t>(pid), 1, 0, 0};
        return 1;
    }
    ULONG srv_pid = 0;
    if (::GetNamedPipeServerProcessId(conn->pipe, &srv_pid)) {
        if (out_cred) *out_cred = cfire_ipc_peer_cred{static_cast<int64_t>(srv_pid), 1, 0, 0};
        return 1;
    }
    cfire::abi::set_err(out_err, "GetNamedPipeClientProcessId failed");
    return 0;
#else
    if (!conn || conn->fd < 0) {
        cfire::abi::set_err(out_err, "ipc connection closed");
        return 0;
    }
    cfire_ipc_peer_cred cred{-1, 0, -1, -1};
#if defined(__APPLE__)
    uid_t euid = 0;
    gid_t egid = 0;
    if (::getpeereid(conn->fd, &euid, &egid) != 0) {
        cfire::abi::set_err(out_err, std::format("getpeereid failed: {}", std::strerror(errno)));
        return 0;
    }
    cred.uid = static_cast<int64_t>(euid);
    cred.gid = static_cast<int64_t>(egid);
    cred.same_user = (euid == ::geteuid()) ? 1 : 0;
#ifdef LOCAL_PEERPID
    pid_t pid = 0;
    socklen_t plen = sizeof(pid);
    if (::getsockopt(conn->fd, SOL_LOCAL, LOCAL_PEERPID, &pid, &plen) == 0) {
        cred.pid = static_cast<int64_t>(pid);
    }
#endif
#elif defined(__linux__)
    struct ucred u{};
    socklen_t ulen = sizeof(u);
    if (::getsockopt(conn->fd, SOL_SOCKET, SO_PEERCRED, &u, &ulen) != 0) {
        cfire::abi::set_err(out_err, std::format("SO_PEERCRED failed: {}", std::strerror(errno)));
        return 0;
    }
    cred.pid = static_cast<int64_t>(u.pid);
    cred.uid = static_cast<int64_t>(u.uid);
    cred.gid = static_cast<int64_t>(u.gid);
    cred.same_user = (u.uid == ::geteuid()) ? 1 : 0;
#else
    uid_t euid = 0;
    gid_t egid = 0;
    if (::getpeereid(conn->fd, &euid, &egid) == 0) {
        cred.uid = static_cast<int64_t>(euid);
        cred.gid = static_cast<int64_t>(egid);
        cred.same_user = (euid == ::geteuid()) ? 1 : 0;
    }
#endif
    if (out_cred) *out_cred = cred;
    return 1;
#endif
}

int cfire_ipc_conn_poll(cfire_ipc_conn_t conn, int timeout_ms) {
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB) || defined(_WIN32)
    (void)timeout_ms;
    return cfire_ipc_conn_is_open(conn);
#else
    if (!conn || conn->fd < 0) return 0;
    pollfd pfd{};
    pfd.fd = conn->fd;
    pfd.events = POLLIN;
    int r = ::poll(&pfd, 1, timeout_ms < 0 ? 0 : timeout_ms);
    return (r > 0 && (pfd.revents & (POLLIN | POLLHUP | POLLERR)) != 0) ? 1 : 0;
#endif
}

int cfire_ipc_conn_peer_credentials_fields(
    cfire_ipc_conn_t conn,
    int64_t* out_pid,
    int* out_same_user,
    int64_t* out_uid,
    int64_t* out_gid,
    cfire_error* out_err
) {
    cfire_ipc_peer_cred cred{-1, 0, -1, -1};
    int ok = cfire_ipc_conn_peer_credentials(conn, &cred, out_err);
    if (out_pid) *out_pid = cred.pid;
    if (out_same_user) *out_same_user = cred.same_user;
    if (out_uid) *out_uid = cred.uid;
    if (out_gid) *out_gid = cred.gid;
    return ok;
}

void cfire_ipc_conn_close(cfire_ipc_conn_t conn) {
    if (!conn) return;
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    (void)conn;
#elif defined(_WIN32)
    HANDLE h = std::exchange(conn->pipe, INVALID_HANDLE_VALUE);
    if (h != INVALID_HANDLE_VALUE) ::CloseHandle(h);
#else
    int f = std::exchange(conn->fd, -1);
    if (f >= 0) ::close(f);
#endif
}

int cfire_ipc_conn_is_open(cfire_ipc_conn_t conn) {
    if (!conn) return 0;
#if defined(_WIN32)
    return conn->pipe != INVALID_HANDLE_VALUE ? 1 : 0;
#elif defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    return 0;
#else
    return conn->fd >= 0 ? 1 : 0;
#endif
}

void cfire_ipc_conn_endpoint(cfire_ipc_conn_t conn, cfire_owned_str* out) {
    if (!out) return;
    if (!conn) {
        *out = cfire_owned_str{};
        return;
    }
    *out = cfire_owned_str_copy(conn->endpoint.data(), conn->endpoint.size());
}

} // extern "C"
