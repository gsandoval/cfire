// runtime/src/net_tcp.cpp — core:net/tcp & poller C-ABI Implementation (libcfire_net_tcp.a)

#include "../abi/cfire_net_tcp_abi.h"
#include "../abi/cfire_abi_cpp.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <deque>
#include <format>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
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
#include <windows.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
#include <sys/event.h>
#elif defined(__linux__)
#include <sys/epoll.h>
#include <sys/eventfd.h>
#endif
#endif

namespace {

void ensure_winsock_impl() noexcept {
#if defined(_WIN32)
    static std::once_flag flag;
    std::call_once(flag, []() {
        WSADATA wsa{};
        ::WSAStartup(MAKEWORD(2, 2), &wsa);
    });
#endif
}

void close_sock_impl(int fd) noexcept {
    if (fd < 0) return;
#if defined(_WIN32)
    ::closesocket(static_cast<SOCKET>(fd));
#else
    ::close(fd);
#endif
}

void shutdown_sock_impl(int fd) noexcept {
    if (fd < 0) return;
#if defined(_WIN32)
    ::shutdown(static_cast<SOCKET>(fd), SD_BOTH);
    ::CancelIoEx(reinterpret_cast<HANDLE>(static_cast<SOCKET>(fd)), nullptr);
#else
    ::shutdown(fd, SHUT_RDWR);
#endif
}

auto set_sock_timeout_ms_impl(int fd, int ms) noexcept -> bool {
    if (fd < 0 || ms < 0) return false;
#if defined(_WIN32)
    DWORD tv = static_cast<DWORD>(ms);
    int r1 = ::setsockopt(static_cast<SOCKET>(fd), SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tv), sizeof(tv));
    int r2 = ::setsockopt(static_cast<SOCKET>(fd), SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&tv), sizeof(tv));
    return r1 == 0 && r2 == 0;
#else
    struct timeval tv{};
    tv.tv_sec = ms / 1000;
    tv.tv_usec = static_cast<decltype(tv.tv_usec)>((ms % 1000) * 1000);
    int r1 = ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    int r2 = ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    return r1 == 0 && r2 == 0;
#endif
}

void set_dual_stack_impl(int fd) noexcept {
    if (fd < 0) return;
#if defined(_WIN32)
    BOOL v = FALSE;
    ::setsockopt(static_cast<SOCKET>(fd), IPPROTO_IPV6, IPV6_V6ONLY, reinterpret_cast<const char*>(&v), sizeof(v));
#else
    int v = 0;
    ::setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &v, sizeof(v));
#endif
}

void set_reuseaddr_impl(int fd) noexcept {
    if (fd < 0) return;
#if defined(_WIN32)
    BOOL v = TRUE;
    ::setsockopt(static_cast<SOCKET>(fd), SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&v), sizeof(v));
#else
    int v = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &v, sizeof(v));
#endif
}

auto is_sock_eintr_impl() noexcept -> bool {
#if defined(_WIN32)
    return ::WSAGetLastError() == WSAEINTR;
#else
    return errno == EINTR;
#endif
}

void set_nonblocking_impl(int fd, bool on) noexcept {
    if (fd < 0) return;
#if defined(_WIN32)
    u_long mode = on ? 1UL : 0UL;
    ::ioctlsocket(static_cast<SOCKET>(fd), FIONBIO, &mode);
#else
    int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags < 0) return;
    if (on) flags |= O_NONBLOCK;
    else flags &= ~O_NONBLOCK;
    ::fcntl(fd, F_SETFL, flags);
#endif
}

auto is_would_block_impl() noexcept -> bool {
#if defined(_WIN32)
    int err = ::WSAGetLastError();
    return err == WSAEWOULDBLOCK;
#else
    return errno == EAGAIN || errno == EWOULDBLOCK;
#endif
}

auto last_sock_err_str() -> std::string {
#if defined(_WIN32)
    return std::format("win32 socket error {}", ::WSAGetLastError());
#else
    return std::strerror(errno);
#endif
}

auto peer_address_text_impl(int fd) -> std::string {
    if (fd < 0) return {};
    sockaddr_storage ss{};
    socklen_t len = sizeof(ss);
    if (::getpeername(fd, reinterpret_cast<sockaddr*>(&ss), &len) != 0) {
        return {};
    }
    char buf[INET6_ADDRSTRLEN]{};
    if (ss.ss_family == AF_INET) {
        const auto* sa = reinterpret_cast<const sockaddr_in*>(&ss);
        if (::inet_ntop(AF_INET, &sa->sin_addr, buf, sizeof(buf))) {
            return std::format("{}:{}", buf, ntohs(sa->sin_port));
        }
    } else if (ss.ss_family == AF_INET6) {
        const auto* sa6 = reinterpret_cast<const sockaddr_in6*>(&ss);
        if (IN6_IS_ADDR_V4MAPPED(&sa6->sin6_addr)) {
            struct in_addr v4{};
            std::memcpy(&v4, sa6->sin6_addr.s6_addr + 12, 4);
            if (::inet_ntop(AF_INET, &v4, buf, sizeof(buf))) {
                return std::format("{}:{}", buf, ntohs(sa6->sin6_port));
            }
        }
        if (::inet_ntop(AF_INET6, &sa6->sin6_addr, buf, sizeof(buf))) {
            return std::format("[{}]:{}", buf, ntohs(sa6->sin6_port));
        }
    }
    return {};
}

auto open_tcp_socket_impl(int family, int socktype, int proto) noexcept -> int {
#if defined(_WIN32)
    SOCKET s = ::socket(family, socktype, proto);
    return (s == INVALID_SOCKET) ? -1 : static_cast<int>(s);
#else
    int s = ::socket(family, socktype, proto);
#ifdef SO_NOSIGPIPE
    if (s >= 0) {
        int one = 1;
        ::setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
    }
#endif
    return s;
#endif
}

auto create_loopback_pair_impl(int sv[2]) noexcept -> bool {
    sv[0] = -1;
    sv[1] = -1;
#if !defined(_WIN32)
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0) {
#ifdef SO_NOSIGPIPE
        int one = 1;
        ::setsockopt(sv[0], SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
        ::setsockopt(sv[1], SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
        return true;
    }
    return false;
#else
    ensure_winsock_impl();
    SOCKET l = ::socket(AF_INET, SOCK_STREAM, 0);
    if (l == INVALID_SOCKET) return false;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = 0;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (::bind(l, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || ::listen(l, 1) != 0) {
        ::closesocket(l);
        return false;
    }
    int alen = sizeof(addr);
    if (::getsockname(l, reinterpret_cast<sockaddr*>(&addr), &alen) != 0) {
        ::closesocket(l);
        return false;
    }
    SOCKET c = ::socket(AF_INET, SOCK_STREAM, 0);
    if (c == INVALID_SOCKET) {
        ::closesocket(l);
        return false;
    }
    if (::connect(c, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        ::closesocket(c);
        ::closesocket(l);
        return false;
    }
    SOCKET a = ::accept(l, nullptr, nullptr);
    ::closesocket(l);
    if (a == INVALID_SOCKET) {
        ::closesocket(c);
        return false;
    }
    sv[0] = static_cast<int>(c);
    sv[1] = static_cast<int>(a);
    return true;
#endif
}

struct WakeHookHolder {
    cfire_closure_void cl{};
    ~WakeHookHolder() {
        if (cl.drop) cl.drop(cl.ctx);
    }
    void invoke() const {
        if (cl.fn) cl.fn(cl.ctx);
    }
};

struct LoopbackQueue {
    std::deque<int> fds{};
    std::shared_ptr<WakeHookHolder> wake{};
    bool is_virtual{false};
};

std::mutex g_loopback_mu;
std::unordered_map<std::uint16_t, LoopbackQueue> g_loopback_queues;
std::atomic<std::uint16_t> g_next_virtual_port{50000};

auto poll_sock_read_impl(int fd, int timeout_ms) noexcept -> int {
    if (fd < 0) return -1;
    for (;;) {
#if defined(_WIN32)
        WSAPOLLFD pfd{};
        pfd.fd = static_cast<SOCKET>(fd);
        pfd.events = POLLIN;
        int rc = ::WSAPoll(&pfd, 1, timeout_ms);
        if (rc < 0 && is_sock_eintr_impl()) continue;
        return rc;
#else
        struct pollfd pfd{};
        pfd.fd = fd;
        pfd.events = POLLIN;
        int rc = ::poll(&pfd, 1, timeout_ms);
        if (rc < 0 && errno == EINTR) continue;
        return rc;
#endif
    }
}

auto recv_some_impl(int fd, std::uint8_t* buf, std::size_t cap, std::size_t& n) noexcept -> cfire_net_io_t {
    n = 0;
    if (fd < 0 || (!buf && cap > 0)) return CFIRE_NET_IO_ERROR;
    for (;;) {
#if defined(_WIN32)
        int r = ::recv(static_cast<SOCKET>(fd), reinterpret_cast<char*>(buf), static_cast<int>(cap), 0);
#else
        ssize_t r = ::recv(fd, buf, cap, 0);
#endif
        if (r > 0) {
            n = static_cast<std::size_t>(r);
            return CFIRE_NET_IO_OK;
        }
        if (r == 0) return CFIRE_NET_IO_EOF;
        if (is_sock_eintr_impl()) continue;
        if (is_would_block_impl()) return CFIRE_NET_IO_WANT_READ;
        return CFIRE_NET_IO_ERROR;
    }
}

} // namespace

struct cfire_close_guard_s {
    std::atomic<std::size_t> refs{1};
    std::mutex mu{};
    int fd{-1};
};

struct cfire_poller_t_s {
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
    int kq_{-1};
    static constexpr std::uintptr_t kWakeIdent = 1;
#elif defined(__linux__)
    int ep_{-1};
    int wake_fd_{-1};
    static constexpr std::uint64_t kWakeToken = ~std::uint64_t{0};
#else
    struct Entry {
        int fd = -1;
        std::uint64_t token = 0;
        bool want_write = false;
    };
    std::vector<Entry> entries_{};
    int wake_r_{-1};
    int wake_w_{-1};
#endif
    std::vector<cfire_poll_event> events_{};
};

struct cfire_tcp_conn_t_s {
    int fd{-1};
    std::string endpoint{};
    std::uint16_t loopback_port{0};
    cfire_close_guard_t guard{nullptr};
    cfire_tls_stream_vtable tls{};
};

struct cfire_tcp_listener_t_s {
    std::atomic<int> fd{-1};
    std::uint16_t port{0};
    std::atomic<bool> is_virtual_loopback{false};
};

static void tcp_conn_close_internal(cfire_tcp_conn_t_s* c) noexcept {
    if (!c) return;
    if (c->tls.free_fn) {
        c->tls.free_fn(c->tls.ssl, c->tls.ctx);
    }
    c->tls = {};
    int f = std::exchange(c->fd, -1);
    cfire_net_close_guarded(f, c->guard);
}

extern "C" {

void cfire_net_ensure_winsock(void) { ensure_winsock_impl(); }
void cfire_net_close_sock(int fd) { close_sock_impl(fd); }
void cfire_net_shutdown_sock(int fd) { shutdown_sock_impl(fd); }
int cfire_net_set_sock_timeout_ms(int fd, int ms) { return set_sock_timeout_ms_impl(fd, ms) ? 1 : 0; }
void cfire_net_set_dual_stack(int fd) { set_dual_stack_impl(fd); }
void cfire_net_peer_address_text(int fd, cfire_owned_str* out) {
    if (!out) return;
    std::string s = peer_address_text_impl(fd);
    *out = cfire_owned_str_copy(s.data(), s.size());
}
void cfire_net_set_reuseaddr(int fd) { set_reuseaddr_impl(fd); }
int cfire_net_is_sock_eintr(void) { return is_sock_eintr_impl() ? 1 : 0; }
void cfire_net_set_nonblocking(int fd, int on) { set_nonblocking_impl(fd, on != 0); }
int cfire_net_is_would_block(void) { return is_would_block_impl() ? 1 : 0; }
int cfire_net_recv_some(int fd, uint8_t* buf, size_t cap, size_t* out_n) {
    std::size_t n = 0;
    auto res = recv_some_impl(fd, buf, cap, n);
    if (out_n) *out_n = n;
    return static_cast<int>(res);
}
int cfire_net_poll_sock_read(int fd, int timeout_ms) { return poll_sock_read_impl(fd, timeout_ms); }
int cfire_net_open_tcp_socket(int family, int socktype, int proto) { return open_tcp_socket_impl(family, socktype, proto); }
int cfire_net_create_loopback_pair(int sv[2]) { return create_loopback_pair_impl(sv) ? 1 : 0; }

void cfire_net_register_loopback_port(uint16_t port) {
    if (port == 0) return;
    std::lock_guard<std::mutex> lk(g_loopback_mu);
    (void)g_loopback_queues[port];
}

void cfire_net_register_virtual_loopback_port(uint16_t port) {
    if (port == 0) return;
    std::lock_guard<std::mutex> lk(g_loopback_mu);
    g_loopback_queues[port].is_virtual = true;
}

void cfire_net_unregister_loopback_port(uint16_t port) {
    if (port == 0) return;
    std::deque<int> leftover;
    {
        std::lock_guard<std::mutex> lk(g_loopback_mu);
        auto it = g_loopback_queues.find(port);
        if (it == g_loopback_queues.end()) return;
        leftover = std::move(it->second.fds);
        g_loopback_queues.erase(it);
    }
    for (int fd : leftover) close_sock_impl(fd);
}

int cfire_net_has_loopback_listener(uint16_t port) {
    if (port == 0) return 0;
    std::lock_guard<std::mutex> lk(g_loopback_mu);
    return g_loopback_queues.contains(port) ? 1 : 0;
}

int cfire_net_is_virtual_loopback(uint16_t port) {
    if (port == 0) return 0;
    std::lock_guard<std::mutex> lk(g_loopback_mu);
    auto it = g_loopback_queues.find(port);
    return (it != g_loopback_queues.end() && it->second.is_virtual) ? 1 : 0;
}

void cfire_net_push_loopback_fd(uint16_t port, int fd) {
    std::shared_ptr<WakeHookHolder> hook;
    {
        std::lock_guard<std::mutex> lk(g_loopback_mu);
        auto it = g_loopback_queues.find(port);
        if (it == g_loopback_queues.end()) {
            close_sock_impl(fd);
            return;
        }
        it->second.fds.push_back(fd);
        hook = it->second.wake;
    }
    if (hook) hook->invoke();
}

int cfire_net_pop_loopback_fd(uint16_t port) {
    std::lock_guard<std::mutex> lk(g_loopback_mu);
    auto it = g_loopback_queues.find(port);
    if (it == g_loopback_queues.end() || it->second.fds.empty()) return -1;
    int fd = it->second.fds.front();
    it->second.fds.pop_front();
    return fd;
}

void cfire_net_set_loopback_wake_hook(uint16_t port, cfire_closure_void hook) {
    std::shared_ptr<WakeHookHolder> old_hook;
    std::shared_ptr<WakeHookHolder> new_hook;
    if (hook.fn || hook.drop) {
        new_hook = std::make_shared<WakeHookHolder>();
        new_hook->cl = hook;
    }
    {
        std::lock_guard<std::mutex> lk(g_loopback_mu);
        auto it = g_loopback_queues.find(port);
        if (it != g_loopback_queues.end()) {
            old_hook = std::move(it->second.wake);
            it->second.wake = std::move(new_hook);
        } else {
            old_hook = std::move(new_hook);
        }
    }
}

cfire_close_guard_t cfire_close_guard_create(int fd) {
    auto* g = new cfire_close_guard_s{};
    g->fd = fd;
    return g;
}

void cfire_close_guard_retain(cfire_close_guard_t g) {
    if (g) g->refs.fetch_add(1, std::memory_order_relaxed);
}

void cfire_close_guard_release(cfire_close_guard_t g) {
    if (g && g->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        delete g;
    }
}

void cfire_close_guard_set(cfire_close_guard_t g, int fd) {
    if (!g) return;
    std::lock_guard<std::mutex> lk(g->mu);
    g->fd = fd;
}

int cfire_close_guard_take(cfire_close_guard_t g) {
    if (!g) return -1;
    std::lock_guard<std::mutex> lk(g->mu);
    return std::exchange(g->fd, -1);
}

int cfire_close_guard_fd(cfire_close_guard_t g) {
    if (!g) return -1;
    std::lock_guard<std::mutex> lk(g->mu);
    return g->fd;
}

void cfire_close_guard_shutdown(cfire_close_guard_t g) {
    if (!g) return;
    std::lock_guard<std::mutex> lk(g->mu);
    if (g->fd >= 0) shutdown_sock_impl(g->fd);
}

void cfire_net_close_guarded(int fd, cfire_close_guard_t guard) {
    if (fd < 0) return;
    if (guard) {
        int taken = cfire_close_guard_take(guard);
        if (taken >= 0) close_sock_impl(taken);
        else close_sock_impl(fd);
    } else {
        close_sock_impl(fd);
    }
}

cfire_poller_t cfire_poller_create(void) {
    auto* p = new cfire_poller_t_s{};
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
    p->kq_ = ::kqueue();
    if (p->kq_ >= 0) {
        struct kevent ev{};
        EV_SET(&ev, cfire_poller_t_s::kWakeIdent, EVFILT_USER, EV_ADD | EV_CLEAR, 0, 0, nullptr);
        ::kevent(p->kq_, &ev, 1, nullptr, 0, nullptr);
    }
#elif defined(__linux__)
    p->ep_ = ::epoll_create1(EPOLL_CLOEXEC);
    p->wake_fd_ = ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (p->ep_ >= 0 && p->wake_fd_ >= 0) {
        epoll_event ev{};
        ev.events = EPOLLIN;
        ev.data.u64 = cfire_poller_t_s::kWakeToken;
        ::epoll_ctl(p->ep_, EPOLL_CTL_ADD, p->wake_fd_, &ev);
    }
#else
    int sv[2]{-1, -1};
    if (create_loopback_pair_impl(sv)) {
        set_nonblocking_impl(sv[0], true);
        set_nonblocking_impl(sv[1], true);
        p->wake_r_ = sv[0];
        p->wake_w_ = sv[1];
    }
#endif
    return p;
}

void cfire_poller_destroy(cfire_poller_t p) {
    if (!p) return;
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
    if (p->kq_ >= 0) ::close(p->kq_);
#elif defined(__linux__)
    if (p->ep_ >= 0) ::close(p->ep_);
    if (p->wake_fd_ >= 0) ::close(p->wake_fd_);
#else
    if (p->wake_r_ >= 0) close_sock_impl(p->wake_r_);
    if (p->wake_w_ >= 0) close_sock_impl(p->wake_w_);
#endif
    delete p;
}

int cfire_poller_valid(cfire_poller_t p) {
    if (!p) return 0;
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
    return p->kq_ >= 0 ? 1 : 0;
#elif defined(__linux__)
    return (p->ep_ >= 0 && p->wake_fd_ >= 0) ? 1 : 0;
#else
    return (p->wake_r_ >= 0 && p->wake_w_ >= 0) ? 1 : 0;
#endif
}

void cfire_poller_add(cfire_poller_t p, int fd, uint64_t token, int want_write) {
    if (!p || fd < 0) return;
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
    if (p->kq_ < 0) return;
    struct kevent evs[2];
    EV_SET(&evs[0], static_cast<std::uintptr_t>(fd), EVFILT_READ, EV_ADD | EV_ENABLE, 0, 0, reinterpret_cast<void*>(static_cast<std::uintptr_t>(token)));
    EV_SET(&evs[1], static_cast<std::uintptr_t>(fd), EVFILT_WRITE, want_write ? (EV_ADD | EV_ENABLE) : (EV_ADD | EV_DISABLE), 0, 0, reinterpret_cast<void*>(static_cast<std::uintptr_t>(token)));
    ::kevent(p->kq_, evs, 2, nullptr, 0, nullptr);
#elif defined(__linux__)
    if (p->ep_ < 0) return;
    epoll_event ev{};
    ev.events = EPOLLIN | (want_write ? EPOLLOUT : 0);
    ev.data.u64 = token;
    ::epoll_ctl(p->ep_, EPOLL_CTL_ADD, fd, &ev);
#else
    p->entries_.push_back(cfire_poller_t_s::Entry{fd, token, want_write != 0});
#endif
}

void cfire_poller_modify(cfire_poller_t p, int fd, uint64_t token, int want_write) {
    if (!p || fd < 0) return;
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
    if (p->kq_ < 0) return;
    struct kevent evs[2];
    EV_SET(&evs[0], static_cast<std::uintptr_t>(fd), EVFILT_READ, EV_ADD | EV_ENABLE, 0, 0, reinterpret_cast<void*>(static_cast<std::uintptr_t>(token)));
    EV_SET(&evs[1], static_cast<std::uintptr_t>(fd), EVFILT_WRITE, want_write ? (EV_ADD | EV_ENABLE) : (EV_ADD | EV_DISABLE), 0, 0, reinterpret_cast<void*>(static_cast<std::uintptr_t>(token)));
    ::kevent(p->kq_, evs, 2, nullptr, 0, nullptr);
#elif defined(__linux__)
    if (p->ep_ < 0) return;
    epoll_event ev{};
    ev.events = EPOLLIN | (want_write ? EPOLLOUT : 0);
    ev.data.u64 = token;
    ::epoll_ctl(p->ep_, EPOLL_CTL_MOD, fd, &ev);
#else
    for (auto& e : p->entries_) {
        if (e.fd == fd) {
            e.token = token;
            e.want_write = (want_write != 0);
            break;
        }
    }
#endif
}

void cfire_poller_remove(cfire_poller_t p, int fd) {
    if (!p || fd < 0) return;
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
    if (p->kq_ < 0) return;
    struct kevent evs[2];
    EV_SET(&evs[0], static_cast<std::uintptr_t>(fd), EVFILT_READ, EV_DELETE, 0, 0, nullptr);
    EV_SET(&evs[1], static_cast<std::uintptr_t>(fd), EVFILT_WRITE, EV_DELETE, 0, 0, nullptr);
    ::kevent(p->kq_, evs, 2, nullptr, 0, nullptr);
#elif defined(__linux__)
    if (p->ep_ < 0) return;
    ::epoll_ctl(p->ep_, EPOLL_CTL_DEL, fd, nullptr);
#else
    std::erase_if(p->entries_, [fd](const cfire_poller_t_s::Entry& e) { return e.fd == fd; });
#endif
}

const cfire_poll_event* cfire_poller_wait(cfire_poller_t p, int timeout_ms, size_t* out_len) {
    if (out_len) *out_len = 0;
    if (!p) return nullptr;
    p->events_.clear();
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
    if (p->kq_ < 0) return nullptr;
    struct timespec ts{};
    struct timespec* tsp = nullptr;
    if (timeout_ms >= 0) {
        ts.tv_sec = timeout_ms / 1000;
        ts.tv_nsec = static_cast<long>(timeout_ms % 1000) * 1'000'000L;
        tsp = &ts;
    }
    struct kevent kvs[64];
    int n = ::kevent(p->kq_, nullptr, 0, kvs, 64, tsp);
    if (n <= 0) return nullptr;
    for (int i = 0; i < n; ++i) {
        if (kvs[i].filter == EVFILT_USER && kvs[i].ident == cfire_poller_t_s::kWakeIdent) continue;
        std::uint64_t tok = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(kvs[i].udata));
        bool rd = (kvs[i].filter == EVFILT_READ);
        bool wr = (kvs[i].filter == EVFILT_WRITE);
        bool merged = false;
        for (auto& existing : p->events_) {
            if (existing.token == tok) {
                if (rd) existing.readable = 1;
                if (wr) existing.writable = 1;
                merged = true;
                break;
            }
        }
        if (!merged) {
            p->events_.push_back(cfire_poll_event{tok, rd ? 1 : 0, wr ? 1 : 0});
        }
    }
#elif defined(__linux__)
    if (p->ep_ < 0) return nullptr;
    epoll_event evs[64];
    int n = ::epoll_wait(p->ep_, evs, 64, timeout_ms);
    if (n <= 0) return nullptr;
    for (int i = 0; i < n; ++i) {
        if (evs[i].data.u64 == cfire_poller_t_s::kWakeToken) {
            std::uint64_t val = 0;
            while (::read(p->wake_fd_, &val, sizeof(val)) > 0) {}
            continue;
        }
        bool rd = (evs[i].events & (EPOLLIN | EPOLLHUP | EPOLLERR)) != 0;
        bool wr = (evs[i].events & (EPOLLOUT | EPOLLHUP | EPOLLERR)) != 0;
        p->events_.push_back(cfire_poll_event{evs[i].data.u64, rd ? 1 : 0, wr ? 1 : 0});
    }
#else
    if (p->wake_r_ < 0) return nullptr;
#if defined(_WIN32)
    std::vector<WSAPOLLFD> pfds;
    pfds.reserve(p->entries_.size() + 1);
    WSAPOLLFD wfd{};
    wfd.fd = static_cast<SOCKET>(p->wake_r_);
    wfd.events = POLLIN;
    pfds.push_back(wfd);
    for (const auto& e : p->entries_) {
        WSAPOLLFD fd{};
        fd.fd = static_cast<SOCKET>(e.fd);
        fd.events = static_cast<SHORT>(POLLIN | (e.want_write ? POLLOUT : 0));
        pfds.push_back(fd);
    }
    int rc = ::WSAPoll(pfds.data(), static_cast<ULONG>(pfds.size()), timeout_ms);
    if (rc <= 0) return nullptr;
    if (pfds[0].revents & POLLIN) {
        char drain[64];
        while (::recv(static_cast<SOCKET>(p->wake_r_), drain, sizeof(drain), 0) > 0) {}
    }
    for (std::size_t i = 0; i < p->entries_.size(); ++i) {
        short rev = pfds[i + 1].revents;
        if (rev == 0) continue;
        p->events_.push_back(cfire_poll_event{
            p->entries_[i].token,
            (rev & (POLLIN | POLLHUP | POLLERR)) ? 1 : 0,
            (rev & POLLOUT) ? 1 : 0,
        });
    }
#else
    std::vector<pollfd> pfds;
    pfds.reserve(p->entries_.size() + 1);
    pfds.push_back(pollfd{p->wake_r_, POLLIN, 0});
    for (const auto& e : p->entries_) {
        pfds.push_back(pollfd{e.fd, static_cast<short>(POLLIN | (e.want_write ? POLLOUT : 0)), 0});
    }
    int rc = ::poll(pfds.data(), static_cast<nfds_t>(pfds.size()), timeout_ms);
    if (rc <= 0) return nullptr;
    if (pfds[0].revents & POLLIN) {
        char drain[64];
        while (::recv(p->wake_r_, drain, sizeof(drain), 0) > 0) {}
    }
    for (std::size_t i = 0; i < p->entries_.size(); ++i) {
        short rev = pfds[i + 1].revents;
        if (rev == 0) continue;
        p->events_.push_back(cfire_poll_event{
            p->entries_[i].token,
            (rev & (POLLIN | POLLHUP | POLLERR)) ? 1 : 0,
            (rev & POLLOUT) ? 1 : 0,
        });
    }
#endif
#endif
    if (out_len) *out_len = p->events_.size();
    return p->events_.empty() ? nullptr : p->events_.data();
}

void cfire_poller_wake(cfire_poller_t p) {
    if (!p) return;
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
    if (p->kq_ < 0) return;
    struct kevent ev{};
    EV_SET(&ev, cfire_poller_t_s::kWakeIdent, EVFILT_USER, 0, NOTE_TRIGGER, 0, nullptr);
    ::kevent(p->kq_, &ev, 1, nullptr, 0, nullptr);
#elif defined(__linux__)
    if (p->wake_fd_ < 0) return;
    std::uint64_t one = 1;
    (void)::write(p->wake_fd_, &one, sizeof(one));
#else
    if (p->wake_w_ < 0) return;
    char b = 1;
#if defined(_WIN32)
    (void)::send(static_cast<SOCKET>(p->wake_w_), &b, 1, 0);
#else
    (void)::send(p->wake_w_, &b, 1, 0);
#endif
#endif
}

cfire_tcp_conn_t cfire_tcp_conn_from_fd(int fd, const char* ep, size_t ep_len, uint16_t loopback_port) {
    auto* c = new cfire_tcp_conn_t_s{};
    c->fd = fd;
    c->loopback_port = loopback_port;
    if (ep && ep_len > 0) {
        c->endpoint.assign(ep, ep_len);
    } else if (fd >= 0) {
        c->endpoint = peer_address_text_impl(fd);
    }
    c->guard = cfire_close_guard_create(fd);
    return c;
}

void cfire_tcp_conn_destroy(cfire_tcp_conn_t c) {
    if (!c) return;
    tcp_conn_close_internal(c);
    if (c->guard) {
        cfire_close_guard_release(std::exchange(c->guard, nullptr));
    }
    delete c;
}

int cfire_tcp_conn_fd(cfire_tcp_conn_t c) { return c ? c->fd : -1; }
int cfire_tcp_conn_is_open(cfire_tcp_conn_t c) { return (c && c->fd >= 0) ? 1 : 0; }

void cfire_tcp_conn_endpoint(cfire_tcp_conn_t c, cfire_owned_str* out) {
    if (!out) return;
    if (!c) {
        *out = cfire_owned_str{};
        return;
    }
    *out = cfire_owned_str_copy(c->endpoint.data(), c->endpoint.size());
}

void cfire_tcp_conn_remote_addr(cfire_tcp_conn_t c, cfire_owned_str* out) {
    if (!out) return;
    if (!c) {
        *out = cfire_owned_str{};
        return;
    }
    std::string ep = c->endpoint;
    if (ep.empty() && c->fd >= 0) ep = peer_address_text_impl(c->fd);
    std::string_view sv(ep);
    if (sv.starts_with('[')) {
        auto rb = sv.find(']');
        if (rb != std::string_view::npos) sv = sv.substr(1, rb - 1);
    } else {
        auto first_c = sv.find(':');
        auto last_c = sv.rfind(':');
        if (last_c != std::string_view::npos && first_c == last_c) {
            sv = sv.substr(0, last_c);
        }
    }
    *out = cfire_owned_str_copy(sv.data(), sv.size());
}

void cfire_tcp_conn_set_timeout_ms(cfire_tcp_conn_t c, int ms) {
    if (c && c->fd >= 0) (void)set_sock_timeout_ms_impl(c->fd, ms);
}

int cfire_tcp_conn_poll(cfire_tcp_conn_t c, int timeout_ms) {
    if (!c || c->fd < 0) return 0;
    if (c->tls.ssl && c->tls.pending_fn && c->tls.pending_fn(c->tls.ssl) > 0) return 1;
    return poll_sock_read_impl(c->fd, timeout_ms) > 0 ? 1 : 0;
}

cfire_close_guard_t cfire_tcp_conn_close_guard(cfire_tcp_conn_t c) {
    return c ? c->guard : nullptr;
}

void cfire_tcp_conn_enable_tls(cfire_tcp_conn_t c, cfire_tls_stream_vtable vt) {
    if (!c) return;
    if (c->tls.free_fn) {
        c->tls.free_fn(c->tls.ssl, c->tls.ctx);
    }
    c->tls = vt;
}

int cfire_tcp_conn_is_tls(cfire_tcp_conn_t c) { return (c && c->tls.ssl != nullptr) ? 1 : 0; }
void* cfire_tcp_conn_tls_handle(cfire_tcp_conn_t c) { return c ? c->tls.ssl : nullptr; }
void* cfire_tcp_conn_tls_ctx(cfire_tcp_conn_t c) { return c ? c->tls.ctx : nullptr; }
void cfire_tcp_conn_release_tls(cfire_tcp_conn_t c) {
    if (!c) return;
    c->tls = {};
}
int cfire_tcp_conn_release_fd(cfire_tcp_conn_t c) {
    if (!c) return -1;
    return std::exchange(c->fd, -1);
}

int cfire_tcp_conn_read_bytes(cfire_tcp_conn_t c, size_t max_bytes, cfire_owned_bytes* out, cfire_error* out_err) {
    if (out) *out = cfire_owned_bytes{};
    if (!c || c->fd < 0) {
        cfire::abi::set_err(out_err, "tcp connection is closed");
        return 0;
    }
    if (max_bytes == 0) return 1;
    std::vector<std::uint8_t> buf(max_bytes);
    if (c->tls.ssl && c->tls.read_fn) {
        int r = c->tls.read_fn(c->tls.ssl, buf.data(), static_cast<int>(std::min<std::size_t>(max_bytes, 1 << 30)));
        if (r < 0) {
            cfire::abi::set_err(out_err, "tls read failed");
            return 0;
        }
        buf.resize(static_cast<std::size_t>(r));
        if (out) *out = cfire_owned_bytes_copy(buf.data(), buf.size());
        return 1;
    }
    for (;;) {
#if defined(_WIN32)
        int r = ::recv(static_cast<SOCKET>(c->fd), reinterpret_cast<char*>(buf.data()),
                       static_cast<int>(std::min<std::size_t>(max_bytes, 1 << 30)), 0);
#else
        ssize_t r = ::recv(c->fd, buf.data(), max_bytes, 0);
#endif
        if (r < 0) {
            if (is_sock_eintr_impl()) continue;
            cfire::abi::set_err(out_err, std::format("tcp read failed: {}", last_sock_err_str()));
            return 0;
        }
        buf.resize(static_cast<std::size_t>(r));
        if (out) *out = cfire_owned_bytes_copy(buf.data(), buf.size());
        return 1;
    }
}

int cfire_tcp_conn_read_text(cfire_tcp_conn_t c, size_t max_bytes, cfire_owned_str* out, cfire_error* out_err) {
    if (out) *out = cfire_owned_str{};
    cfire_owned_bytes bytes{};
    if (!cfire_tcp_conn_read_bytes(c, max_bytes, &bytes, out_err)) {
        return 0;
    }
    if (out) {
        *out = cfire_owned_str_copy(reinterpret_cast<const char*>(bytes.ptr), bytes.len);
    }
    cfire_owned_bytes_free(&bytes);
    return 1;
}

int cfire_tcp_conn_read_into(cfire_tcp_conn_t c, uint8_t* buf, size_t cap, size_t* out_n, cfire_error* out_err) {
    if (out_n) *out_n = 0;
    if (!c || c->fd < 0) {
        cfire::abi::set_err(out_err, "tcp connection is closed");
        return 0;
    }
    if (cap == 0 || !buf) return 1;
    if (c->tls.ssl && c->tls.read_fn) {
        int r = c->tls.read_fn(c->tls.ssl, buf, static_cast<int>(std::min<std::size_t>(cap, 1 << 30)));
        if (r < 0) {
            cfire::abi::set_err(out_err, "tls read failed");
            return 0;
        }
        if (out_n) *out_n = static_cast<std::size_t>(r);
        return 1;
    }
    for (;;) {
#if defined(_WIN32)
        int r = ::recv(static_cast<SOCKET>(c->fd), reinterpret_cast<char*>(buf),
                       static_cast<int>(std::min<std::size_t>(cap, 1 << 30)), 0);
#else
        ssize_t r = ::recv(c->fd, buf, cap, 0);
#endif
        if (r < 0) {
            if (is_sock_eintr_impl()) continue;
            cfire::abi::set_err(out_err, std::format("tcp read failed: {}", last_sock_err_str()));
            return 0;
        }
        if (out_n) *out_n = static_cast<std::size_t>(r);
        return 1;
    }
}

int cfire_tcp_conn_read_bytes_until(cfire_tcp_conn_t c, uint8_t delim, size_t max_bytes, cfire_owned_bytes* out, cfire_error* out_err) {
    if (out) *out = cfire_owned_bytes{};
    if (!c || c->fd < 0) {
        cfire::abi::set_err(out_err, "tcp connection is closed");
        return 0;
    }
    std::vector<std::uint8_t> buf;
    std::size_t limit = max_bytes > 0 ? max_bytes : 65536;
    while (buf.size() < limit) {
        std::uint8_t b = 0;
        if (c->tls.ssl && c->tls.read_fn) {
            int r = c->tls.read_fn(c->tls.ssl, &b, 1);
            if (r < 0) {
                cfire::abi::set_err(out_err, "tls read_bytes_until failed");
                return 0;
            }
            if (r == 0) break;
        } else {
#if defined(_WIN32)
            int r = ::recv(static_cast<SOCKET>(c->fd), reinterpret_cast<char*>(&b), 1, 0);
#else
            ssize_t r = ::recv(c->fd, &b, 1, 0);
#endif
            if (r < 0) {
                if (is_sock_eintr_impl()) continue;
                cfire::abi::set_err(out_err, std::format("tcp read_bytes_until failed: {}", last_sock_err_str()));
                return 0;
            }
            if (r == 0) break;
        }
        buf.push_back(b);
        if (b == delim) {
            if (out) *out = cfire_owned_bytes_copy(buf.data(), buf.size());
            return 1;
        }
    }
    if (out) *out = cfire_owned_bytes_copy(buf.data(), buf.size());
    return 1;
}

int cfire_tcp_conn_read_exact(cfire_tcp_conn_t c, size_t n, cfire_owned_bytes* out, cfire_error* out_err) {
    if (out) *out = cfire_owned_bytes{};
    if (!c || c->fd < 0) {
        cfire::abi::set_err(out_err, "tcp connection is closed");
        return 0;
    }
    if (n == 0) return 1;
    std::vector<std::uint8_t> buf(n);
    std::size_t got = 0;
    while (got < n) {
        if (c->tls.ssl && c->tls.read_fn) {
            int r = c->tls.read_fn(c->tls.ssl, buf.data() + got, static_cast<int>(std::min<std::size_t>(n - got, 1 << 30)));
            if (r <= 0) {
                cfire::abi::set_err(out_err, "tls read_exact EOF/error");
                return 0;
            }
            got += static_cast<std::size_t>(r);
            continue;
        }
#if defined(_WIN32)
        int r = ::recv(static_cast<SOCKET>(c->fd), reinterpret_cast<char*>(buf.data() + got),
                       static_cast<int>(std::min<std::size_t>(n - got, 1 << 30)), 0);
#else
        ssize_t r = ::recv(c->fd, buf.data() + got, n - got, 0);
#endif
        if (r < 0) {
            if (is_sock_eintr_impl()) continue;
            cfire::abi::set_err(out_err, std::format("tcp read_exact failed: {}", last_sock_err_str()));
            return 0;
        }
        if (r == 0) {
            cfire::abi::set_err(out_err, "tcp read_exact: unexpected EOF");
            return 0;
        }
        got += static_cast<std::size_t>(r);
    }
    if (out) *out = cfire_owned_bytes_copy(buf.data(), buf.size());
    return 1;
}

int cfire_tcp_conn_read_line(cfire_tcp_conn_t c, size_t max_bytes, cfire_owned_str* out, cfire_error* out_err) {
    if (out) *out = cfire_owned_str{};
    if (!c || c->fd < 0) {
        cfire::abi::set_err(out_err, "tcp connection is closed");
        return 0;
    }
    std::string line;
    std::size_t limit = max_bytes > 0 ? max_bytes : 65536;
    while (line.size() < limit) {
        char ch = '\0';
        if (c->tls.ssl && c->tls.read_fn) {
            int r = c->tls.read_fn(c->tls.ssl, &ch, 1);
            if (r < 0) {
                cfire::abi::set_err(out_err, "tls read_line failed");
                return 0;
            }
            if (r == 0) break;
        } else {
#if defined(_WIN32)
            int r = ::recv(static_cast<SOCKET>(c->fd), &ch, 1, 0);
#else
            ssize_t r = ::recv(c->fd, &ch, 1, 0);
#endif
            if (r < 0) {
                if (is_sock_eintr_impl()) continue;
                cfire::abi::set_err(out_err, std::format("tcp read_line failed: {}", last_sock_err_str()));
                return 0;
            }
            if (r == 0) break;
        }
        if (ch == '\n') {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (out) *out = cfire_owned_str_copy(line.data(), line.size());
            return 1;
        }
        line.push_back(ch);
    }
    if (line.empty()) {
        cfire::abi::set_err(out_err, "tcp read_line EOF");
        return 0;
    }
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (out) *out = cfire_owned_str_copy(line.data(), line.size());
    return 1;
}

int cfire_tcp_conn_write_bytes(cfire_tcp_conn_t c, const uint8_t* data, size_t len, size_t* out_written, cfire_error* out_err) {
    if (out_written) *out_written = 0;
    if (!c || c->fd < 0) {
        cfire::abi::set_err(out_err, "tcp connection is closed");
        return 0;
    }
    std::size_t sent = 0;
    while (sent < len) {
        if (c->tls.ssl && c->tls.write_fn) {
            int r = c->tls.write_fn(c->tls.ssl, data + sent, static_cast<int>(std::min<std::size_t>(len - sent, 1 << 30)));
            if (r <= 0) {
                cfire::abi::set_err(out_err, "tls write failed");
                return 0;
            }
            sent += static_cast<std::size_t>(r);
            continue;
        }
#if defined(_WIN32)
        int r = ::send(static_cast<SOCKET>(c->fd), reinterpret_cast<const char*>(data + sent),
                       static_cast<int>(std::min<std::size_t>(len - sent, 1 << 30)), 0);
#else
        int flags = 0;
#ifdef MSG_NOSIGPIPE
        flags = MSG_NOSIGPIPE;
#endif
        ssize_t r = ::send(c->fd, data + sent, len - sent, flags);
#endif
        if (r <= 0) {
            if (r < 0 && is_sock_eintr_impl()) continue;
            cfire::abi::set_err(out_err, std::format("tcp write failed: {}", last_sock_err_str()));
            return 0;
        }
        sent += static_cast<std::size_t>(r);
    }
    if (out_written) *out_written = sent;
    return 1;
}

int cfire_tcp_conn_write_text(cfire_tcp_conn_t c, const char* data, size_t len, size_t* out_written, cfire_error* out_err) {
    return cfire_tcp_conn_write_bytes(c, reinterpret_cast<const std::uint8_t*>(data), len, out_written, out_err);
}

void cfire_tcp_conn_close(cfire_tcp_conn_t c) {
    tcp_conn_close_internal(c);
}

cfire_tcp_listener_t cfire_tcp_listener_from_fd(int fd, uint16_t port) {
    auto* l = new cfire_tcp_listener_t_s{};
    l->fd.store(fd, std::memory_order_relaxed);
    l->port = port;
    l->is_virtual_loopback.store(fd < 0 && port > 0, std::memory_order_relaxed);
    if (l->is_virtual_loopback.load(std::memory_order_relaxed)) cfire_net_register_virtual_loopback_port(port);
    else if (port > 0) cfire_net_register_loopback_port(port);
    return l;
}

void cfire_tcp_listener_destroy(cfire_tcp_listener_t l) {
    if (!l) return;
    cfire_tcp_listener_close(l);
    delete l;
}

uint16_t cfire_tcp_listener_port(cfire_tcp_listener_t l) { return l ? l->port : 0; }
int cfire_tcp_listener_fd(cfire_tcp_listener_t l) { return l ? l->fd.load(std::memory_order_acquire) : -1; }
int cfire_tcp_listener_is_open(cfire_tcp_listener_t l) {
    return (l && (l->fd.load(std::memory_order_acquire) >= 0 || l->is_virtual_loopback.load(std::memory_order_acquire))) ? 1 : 0;
}

int cfire_tcp_listener_accept(cfire_tcp_listener_t l, cfire_tcp_conn_t* out_conn, cfire_error* out_err) {
    if (out_conn) *out_conn = nullptr;
    if (!l || (l->fd.load(std::memory_order_acquire) < 0 && !l->is_virtual_loopback.load(std::memory_order_acquire))) {
        cfire::abi::set_err(out_err, "tcp listener is closed");
        return 0;
    }
    for (;;) {
        int lfd = cfire_net_pop_loopback_fd(l->port);
        if (lfd >= 0) {
            std::string ep = std::format("127.0.0.1:{}", l->port);
            if (out_conn) *out_conn = cfire_tcp_conn_from_fd(lfd, ep.data(), ep.size(), l->port);
            return 1;
        }
        if (l->is_virtual_loopback.load(std::memory_order_acquire)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            continue;
        }
        int cur_fd = l->fd.load(std::memory_order_acquire);
        if (cur_fd < 0) {
            cfire::abi::set_err(out_err, "tcp listener closed");
            return 0;
        }
        if (poll_sock_read_impl(cur_fd, 25) <= 0) {
            if (l->fd.load(std::memory_order_acquire) < 0 || !cfire_net_has_loopback_listener(l->port)) {
                cfire::abi::set_err(out_err, "tcp listener closed");
                return 0;
            }
            continue;
        }
        sockaddr_storage ss{};
        socklen_t slen = sizeof(ss);
#if defined(_WIN32)
        SOCKET cli = ::accept(static_cast<SOCKET>(cur_fd), reinterpret_cast<sockaddr*>(&ss), &slen);
        if (cli == INVALID_SOCKET) {
            if (is_sock_eintr_impl() || is_would_block_impl()) continue;
            cfire::abi::set_err(out_err, std::format("tcp accept failed: {}", last_sock_err_str()));
            return 0;
        }
        int cfd = static_cast<int>(cli);
#else
        int cfd = ::accept(cur_fd, reinterpret_cast<sockaddr*>(&ss), &slen);
        if (cfd < 0) {
            if (is_sock_eintr_impl() || is_would_block_impl()) continue;
            cfire::abi::set_err(out_err, std::format("tcp accept failed: {}", last_sock_err_str()));
            return 0;
        }
#ifdef SO_NOSIGPIPE
        int one = 1;
        ::setsockopt(cfd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
#endif
        std::string ep = peer_address_text_impl(cfd);
        if (out_conn) *out_conn = cfire_tcp_conn_from_fd(cfd, ep.data(), ep.size(), 0);
        return 1;
    }
}

cfire_tcp_conn_t cfire_tcp_listener_try_accept(cfire_tcp_listener_t l) {
    if (!l) return nullptr;
    int lfd = cfire_net_pop_loopback_fd(l->port);
    if (lfd >= 0) {
        std::string ep = std::format("127.0.0.1:{}", l->port);
        return cfire_tcp_conn_from_fd(lfd, ep.data(), ep.size(), l->port);
    }
    int cur_fd = l->fd.load(std::memory_order_acquire);
    if (cur_fd < 0) return nullptr;
    sockaddr_storage ss{};
    socklen_t slen = sizeof(ss);
#if defined(_WIN32)
    SOCKET cli = ::accept(static_cast<SOCKET>(cur_fd), reinterpret_cast<sockaddr*>(&ss), &slen);
    if (cli == INVALID_SOCKET) return nullptr;
    int cfd = static_cast<int>(cli);
#else
    int cfd = ::accept(cur_fd, reinterpret_cast<sockaddr*>(&ss), &slen);
    if (cfd < 0) return nullptr;
#ifdef SO_NOSIGPIPE
    int one = 1;
    ::setsockopt(cfd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
#endif
    std::string ep = peer_address_text_impl(cfd);
    return cfire_tcp_conn_from_fd(cfd, ep.data(), ep.size(), 0);
}

void cfire_tcp_listener_set_wake_hook(cfire_tcp_listener_t l, cfire_closure_void hook) {
    if (l && l->port > 0) {
        cfire_net_set_loopback_wake_hook(l->port, hook);
    } else if (hook.drop) {
        hook.drop(hook.ctx);
    }
}

void cfire_tcp_listener_close(cfire_tcp_listener_t l) {
    if (!l) return;
    l->is_virtual_loopback.store(false, std::memory_order_release);
    if (l->port > 0) cfire_net_unregister_loopback_port(l->port);
    int f = l->fd.exchange(-1, std::memory_order_acq_rel);
    if (f >= 0) close_sock_impl(f);
}

int cfire_net_listen_tcp_addr(const char* host_ptr, size_t host_len, uint16_t port, cfire_tcp_listener_t* out_listener, cfire_error* out_err) {
    if (out_listener) *out_listener = nullptr;
    ensure_winsock_impl();
    std::string host = (host_ptr && host_len > 0) ? std::string(host_ptr, host_len) : std::string("0.0.0.0");

    auto make_virtual = [&]() -> int {
        std::uint16_t vport = port;
        if (vport == 0) {
            vport = g_next_virtual_port.fetch_add(1, std::memory_order_relaxed);
            if (vport < 1024) vport = 50000;
        }
        cfire_net_register_virtual_loopback_port(vport);
        auto* l = new cfire_tcp_listener_t_s{};
        l->fd.store(-1, std::memory_order_relaxed);
        l->port = vport;
        l->is_virtual_loopback.store(true, std::memory_order_relaxed);
        if (out_listener) *out_listener = l;
        return 1;
    };

    struct addrinfo hints{};
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;
    bool wildcard = (host == "0.0.0.0" || host == "::");
    hints.ai_family = (host == "::" || wildcard) ? AF_INET6 : AF_UNSPEC;

    std::string port_str = std::to_string(port);
    struct addrinfo* res = nullptr;
    int gai = ::getaddrinfo(wildcard ? nullptr : host.c_str(), port_str.c_str(), &hints, &res);
    if (gai != 0 && wildcard) {
        hints.ai_family = AF_INET;
        gai = ::getaddrinfo("0.0.0.0", port_str.c_str(), &hints, &res);
    }
    if (gai != 0 || !res) {
        cfire::abi::set_err(out_err, std::format("listen_tcp resolve failed for {}:{}: {}", host, port, ::gai_strerror(gai)));
        return 0;
    }

    int last_err = 0;
    bool perm_blocked = false;
    for (struct addrinfo* rp = res; rp != nullptr; rp = rp->ai_next) {
        int s = open_tcp_socket_impl(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (s < 0) {
#if !defined(_WIN32)
            last_err = errno;
            if (last_err == EPERM || last_err == EACCES) perm_blocked = true;
#endif
            continue;
        }
        set_reuseaddr_impl(s);
        if (rp->ai_family == AF_INET6 && wildcard) {
            set_dual_stack_impl(s);
        }
        if (::bind(s, rp->ai_addr, static_cast<socklen_t>(rp->ai_addrlen)) == 0 && ::listen(s, 128) == 0) {
            sockaddr_storage ss{};
            socklen_t slen = sizeof(ss);
            std::uint16_t actual_port = port;
            if (::getsockname(s, reinterpret_cast<sockaddr*>(&ss), &slen) == 0) {
                if (ss.ss_family == AF_INET) {
                    actual_port = ntohs(reinterpret_cast<const sockaddr_in*>(&ss)->sin_port);
                } else if (ss.ss_family == AF_INET6) {
                    actual_port = ntohs(reinterpret_cast<const sockaddr_in6*>(&ss)->sin6_port);
                }
            }
            ::freeaddrinfo(res);
            cfire_net_register_loopback_port(actual_port);
            auto* l = new cfire_tcp_listener_t_s{};
            l->fd.store(s, std::memory_order_relaxed);
            l->port = actual_port;
            l->is_virtual_loopback.store(false, std::memory_order_relaxed);
            if (out_listener) *out_listener = l;
            return 1;
        }
#if !defined(_WIN32)
        last_err = errno;
        if (last_err == EPERM || last_err == EACCES) perm_blocked = true;
#endif
        close_sock_impl(s);
    }
    ::freeaddrinfo(res);
    if (perm_blocked && (host == "0.0.0.0" || host == "::" || host == "127.0.0.1" || host == "::1" || host == "localhost")) {
        return make_virtual();
    }
    cfire::abi::set_err(out_err, std::format("listen_tcp failed for {}:{} (errno {})", host, port, last_err));
    return 0;
}

int cfire_net_connect_tcp_timeout(const char* host_ptr, size_t host_len, uint16_t port, int64_t timeout_ms, cfire_tcp_conn_t* out_conn, cfire_error* out_err) {
    if (out_conn) *out_conn = nullptr;
    ensure_winsock_impl();
    std::string host = (host_ptr && host_len > 0) ? std::string(host_ptr, host_len) : std::string{};
    if (host.empty()) {
        cfire::abi::set_err(out_err, "connect_tcp: empty host");
        return 0;
    }
    const bool is_loopback_host = (host == "127.0.0.1" || host == "::1" || host == "localhost");

    auto try_loopback_fallback = [&]() -> bool {
        if (!is_loopback_host || !cfire_net_has_loopback_listener(port)) return false;
        int sv[2]{-1, -1};
        if (!create_loopback_pair_impl(sv)) return false;
        cfire_net_push_loopback_fd(port, sv[1]);
        std::string ep = std::format("{}:{}", host, port);
        if (out_conn) *out_conn = cfire_tcp_conn_from_fd(sv[0], ep.data(), ep.size(), port);
        return true;
    };

    struct addrinfo hints{};
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_family = AF_UNSPEC;
    std::string port_str = std::to_string(port);
    struct addrinfo* res = nullptr;
    int gai = ::getaddrinfo(host.c_str(), port_str.c_str(), &hints, &res);
    if (gai != 0 || !res) {
        if (try_loopback_fallback()) return 1;
        cfire::abi::set_err(out_err, std::format("connect_tcp resolve failed for {}:{}: {}", host, port, ::gai_strerror(gai)));
        return 0;
    }

    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms > 0 ? timeout_ms : 0);
    bool timed_out = false;
    bool perm_blocked = false;
    for (struct addrinfo* rp = res; rp != nullptr; rp = rp->ai_next) {
        int s = open_tcp_socket_impl(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (s < 0) {
#if !defined(_WIN32)
            if (errno == EPERM || errno == EACCES) perm_blocked = true;
#endif
            continue;
        }
        if (timeout_ms > 0) {
            set_nonblocking_impl(s, true);
            int rc = ::connect(s, rp->ai_addr, static_cast<socklen_t>(rp->ai_addrlen));
            if (rc == 0) {
                set_nonblocking_impl(s, false);
                ::freeaddrinfo(res);
                std::string ep = peer_address_text_impl(s);
                if (ep.empty()) ep = std::format("{}:{}", host, port);
                if (out_conn) *out_conn = cfire_tcp_conn_from_fd(s, ep.data(), ep.size(), 0);
                return 1;
            }
#if defined(_WIN32)
            bool in_prog = (::WSAGetLastError() == WSAEWOULDBLOCK || ::WSAGetLastError() == WSAEINPROGRESS);
#else
            if (errno == EPERM || errno == EACCES) perm_blocked = true;
            bool in_prog = (errno == EINPROGRESS);
#endif
            if (in_prog) {
                auto rem = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
                if (rem <= 0) {
                    timed_out = true;
                    close_sock_impl(s);
                    continue;
                }
#if defined(_WIN32)
                WSAPOLLFD pfd{static_cast<SOCKET>(s), POLLOUT, 0};
                int pr = ::WSAPoll(&pfd, 1, static_cast<int>(rem));
#else
                pollfd pfd{s, POLLOUT, 0};
                int pr = ::poll(&pfd, 1, static_cast<int>(rem));
#endif
                if (pr == 0) {
                    timed_out = true;
                    close_sock_impl(s);
                    continue;
                }
                if (pr > 0) {
                    int so_err = 0;
                    socklen_t slen = sizeof(so_err);
                    if (::getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&so_err), &slen) == 0 && so_err == 0) {
                        set_nonblocking_impl(s, false);
                        ::freeaddrinfo(res);
                        std::string ep = peer_address_text_impl(s);
                        if (ep.empty()) ep = std::format("{}:{}", host, port);
                        if (out_conn) *out_conn = cfire_tcp_conn_from_fd(s, ep.data(), ep.size(), 0);
                        return 1;
                    }
#if !defined(_WIN32)
                    if (so_err == EPERM || so_err == EACCES) perm_blocked = true;
#endif
                }
            }
            close_sock_impl(s);
        } else {
            if (::connect(s, rp->ai_addr, static_cast<socklen_t>(rp->ai_addrlen)) == 0) {
                ::freeaddrinfo(res);
                std::string ep = peer_address_text_impl(s);
                if (ep.empty()) ep = std::format("{}:{}", host, port);
                if (out_conn) *out_conn = cfire_tcp_conn_from_fd(s, ep.data(), ep.size(), 0);
                return 1;
            }
#if !defined(_WIN32)
            if (errno == EPERM || errno == EACCES) perm_blocked = true;
#endif
            close_sock_impl(s);
        }
    }
    ::freeaddrinfo(res);
    if ((perm_blocked || cfire_net_is_virtual_loopback(port)) && try_loopback_fallback()) {
        return 1;
    }
    if (timed_out) {
        cfire::abi::set_err(out_err, std::format("connect_tcp timed out connecting to {}:{}", host, port), 408);
    } else {
        cfire::abi::set_err(out_err, std::format("connect_tcp failed for {}:{}", host, port));
    }
    return 0;
}

int cfire_net_socketpair(cfire_tcp_conn_t* out_a, cfire_tcp_conn_t* out_b, cfire_error* out_err) {
    if (out_a) *out_a = nullptr;
    if (out_b) *out_b = nullptr;
    int sv[2]{-1, -1};
    if (!create_loopback_pair_impl(sv)) {
        cfire::abi::set_err(out_err, "socketpair failed");
        return 0;
    }
    if (out_a) *out_a = cfire_tcp_conn_from_fd(sv[0], "socketpair", 10, 0);
    if (out_b) *out_b = cfire_tcp_conn_from_fd(sv[1], "socketpair", 10, 0);
    return 1;
}

} // extern "C"
