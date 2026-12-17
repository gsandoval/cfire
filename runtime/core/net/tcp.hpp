#pragma once
// runtime/core/net/tcp.hpp — Thin C++23 Wrapper for core:net/tcp (libcfire_net_tcp.a)

#include "../../cfire_prelude.hpp"
#include "../../abi/cfire_net_tcp_abi.h"
#include "../../abi/cfire_abi_cpp.hpp"

#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "poller.hpp"

namespace cfire::net {

class TcpConn;

namespace detail {

class CloseGuard {
public:
    explicit CloseGuard(int fd = -1) : handle_(cfire_close_guard_create(fd)) {}
    ~CloseGuard() {
        if (handle_) cfire_close_guard_release(std::exchange(handle_, nullptr));
    }
    CloseGuard(const CloseGuard& o) : handle_(o.handle_) {
        if (handle_) cfire_close_guard_retain(handle_);
    }
    auto operator=(const CloseGuard& o) -> CloseGuard& {
        if (this != &o) {
            if (handle_) cfire_close_guard_release(handle_);
            handle_ = o.handle_;
            if (handle_) cfire_close_guard_retain(handle_);
        }
        return *this;
    }
    CloseGuard(CloseGuard&& o) noexcept : handle_(std::exchange(o.handle_, nullptr)) {}
    auto operator=(CloseGuard&& o) noexcept -> CloseGuard& {
        if (this != &o) {
            if (handle_) cfire_close_guard_release(handle_);
            handle_ = std::exchange(o.handle_, nullptr);
        }
        return *this;
    }

    void set(int fd) noexcept { cfire_close_guard_set(handle_, fd); }
    [[nodiscard]] auto take() noexcept -> int { return cfire_close_guard_take(handle_); }
    [[nodiscard]] auto fd() const noexcept -> int { return cfire_close_guard_fd(handle_); }
    void shutdown() noexcept { cfire_close_guard_shutdown(handle_); }
    [[nodiscard]] auto raw_handle() const noexcept -> cfire_close_guard_t { return handle_; }

private:
    explicit CloseGuard(cfire_close_guard_t h, int) : handle_(h) {
        if (handle_) cfire_close_guard_retain(handle_);
    }
    friend class ::cfire::net::TcpConn;
    cfire_close_guard_t handle_{nullptr};
};

inline void ensure_winsock() noexcept { cfire_net_ensure_winsock(); }
inline void close_sock(int fd) noexcept { cfire_net_close_sock(fd); }
inline void shutdown_sock(int fd) noexcept { cfire_net_shutdown_sock(fd); }
inline void close_guarded(int fd, const std::shared_ptr<CloseGuard>& guard) noexcept {
    cfire_net_close_guarded(fd, guard ? guard->raw_handle() : nullptr);
}
inline auto set_sock_timeout_ms(int fd, int ms) noexcept -> bool {
    return cfire_net_set_sock_timeout_ms(fd, ms) != 0;
}
inline void set_dual_stack(int fd) noexcept { cfire_net_set_dual_stack(fd); }
[[nodiscard]] inline auto peer_address_text(int fd) -> std::string {
    cfire_owned_str out{};
    cfire_net_peer_address_text(fd, &out);
    return cfire::abi::take_str(out);
}
inline void set_reuseaddr(int fd) noexcept { cfire_net_set_reuseaddr(fd); }
[[nodiscard]] inline auto is_sock_eintr() noexcept -> bool { return cfire_net_is_sock_eintr() != 0; }
inline void set_nonblocking(int fd, bool on) noexcept { cfire_net_set_nonblocking(fd, on ? 1 : 0); }
[[nodiscard]] inline auto is_would_block() noexcept -> bool { return cfire_net_is_would_block() != 0; }

[[nodiscard]] inline auto recv_some(int fd, std::span<std::uint8_t> buf, std::size_t& n) noexcept -> Io {
    return static_cast<Io>(cfire_net_recv_some(fd, buf.data(), buf.size(), &n));
}

[[nodiscard]] inline auto poll_sock_read(int fd, int timeout_ms) noexcept -> int {
    return cfire_net_poll_sock_read(fd, timeout_ms);
}

[[nodiscard]] inline auto open_tcp_socket(int family, int socktype, int proto) noexcept -> int {
    return cfire_net_open_tcp_socket(family, socktype, proto);
}

[[nodiscard]] inline auto create_loopback_pair(int sv[2]) noexcept -> bool {
    return cfire_net_create_loopback_pair(sv) != 0;
}
inline void register_loopback_port(std::uint16_t port) { cfire_net_register_loopback_port(port); }
inline void unregister_loopback_port(std::uint16_t port) { cfire_net_unregister_loopback_port(port); }
[[nodiscard]] inline auto has_loopback_listener(std::uint16_t port) -> bool {
    return cfire_net_has_loopback_listener(port) != 0;
}
inline void push_loopback_fd(std::uint16_t port, int fd) { cfire_net_push_loopback_fd(port, fd); }
[[nodiscard]] inline auto pop_loopback_fd(std::uint16_t port) -> int {
    return cfire_net_pop_loopback_fd(port);
}

inline void set_loopback_wake_hook(std::uint16_t port, std::function<void()> hook) {
    if (!hook) {
        cfire_net_set_loopback_wake_hook(port, cfire_closure_void{nullptr, nullptr, nullptr});
        return;
    }
    auto* fn_ptr = new std::function<void()>(std::move(hook));
    cfire_closure_void cl{
        [](void* ctx) { (*static_cast<std::function<void()>*>(ctx))(); },
        fn_ptr,
        [](void* ctx) { delete static_cast<std::function<void()>*>(ctx); }
    };
    cfire_net_set_loopback_wake_hook(port, cl);
}

} // namespace detail

struct TlsStream {
    void* ssl{nullptr};
    void* ctx{nullptr};
    int (*read_fn)(void*, void*, int){nullptr};
    int (*write_fn)(void*, const void*, int){nullptr};
    void (*free_fn)(void*, void*){nullptr};
    int (*pending_fn)(void*){nullptr};
};

class TcpConn {
public:
    TcpConn() = default;
    explicit TcpConn(cfire_tcp_conn_t raw) noexcept : handle_(raw) {}
    explicit TcpConn(int fd, std::string endpoint_addr = {}, std::uint16_t loopback_port = 0)
        : handle_(cfire_tcp_conn_from_fd(fd, endpoint_addr.data(), endpoint_addr.size(), loopback_port)) {}

    ~TcpConn() { reset(); }

    TcpConn(const TcpConn&) = delete;
    auto operator=(const TcpConn&) -> TcpConn& = delete;

    TcpConn(TcpConn&& o) noexcept : handle_(std::exchange(o.handle_, nullptr)) {}
    auto operator=(TcpConn&& o) noexcept -> TcpConn& {
        if (this != &o) {
            reset();
            handle_ = std::exchange(o.handle_, nullptr);
        }
        return *this;
    }

    [[nodiscard]] auto fd() const noexcept -> int { return cfire_tcp_conn_fd(handle_); }
    [[nodiscard]] auto is_open() const noexcept -> bool { return cfire_tcp_conn_is_open(handle_) != 0; }
    [[nodiscard]] auto endpoint() const -> std::string {
        cfire_owned_str out{};
        cfire_tcp_conn_endpoint(handle_, &out);
        return cfire::abi::take_str(out);
    }

    [[nodiscard]] auto remote_addr() const -> std::string {
        cfire_owned_str out{};
        cfire_tcp_conn_remote_addr(handle_, &out);
        return cfire::abi::take_str(out);
    }

    [[nodiscard]] auto poll(int timeout_ms = 0) const noexcept -> bool {
        return cfire_tcp_conn_poll(handle_, timeout_ms) != 0;
    }

    void set_timeout_ms(int ms) noexcept { cfire_tcp_conn_set_timeout_ms(handle_, ms); }

    [[nodiscard]] auto close_guard() const noexcept -> std::shared_ptr<detail::CloseGuard> {
        cfire_close_guard_t g = cfire_tcp_conn_close_guard(handle_);
        if (!g) return {};
        return std::shared_ptr<detail::CloseGuard>(new detail::CloseGuard(g, 0));
    }

    void enable_tls(TlsStream ts) noexcept {
        cfire_tls_stream_vtable vt{ts.ssl, ts.ctx, ts.read_fn, ts.write_fn, ts.free_fn, ts.pending_fn};
        cfire_tcp_conn_enable_tls(handle_, vt);
    }

    [[nodiscard]] auto is_tls() const noexcept -> bool { return cfire_tcp_conn_is_tls(handle_) != 0; }
    [[nodiscard]] auto tls_handle() const noexcept -> void* { return cfire_tcp_conn_tls_handle(handle_); }
    [[nodiscard]] auto tls_ctx() const noexcept -> void* { return cfire_tcp_conn_tls_ctx(handle_); }
    void release_tls() noexcept { cfire_tcp_conn_release_tls(handle_); }
    [[nodiscard]] auto release_fd() noexcept -> int { return cfire_tcp_conn_release_fd(handle_); }

    [[nodiscard]] auto read(std::size_t max_bytes = 65536) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
        return read_bytes(max_bytes);
    }

    [[nodiscard]] auto read_bytes(std::size_t max_bytes = 65536) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
        cfire_owned_bytes out{};
        cfire_error err{};
        if (!cfire_tcp_conn_read_bytes(handle_, max_bytes, &out, &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return cfire::abi::take_bytes(out);
    }

    [[nodiscard]] auto read_bytes_until(std::uint8_t delim, std::size_t max_bytes = 65536) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
        cfire_owned_bytes out{};
        cfire_error err{};
        if (!cfire_tcp_conn_read_bytes_until(handle_, delim, max_bytes, &out, &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return cfire::abi::take_bytes(out);
    }

    [[nodiscard]] auto read_text(std::size_t max_bytes = 65536) -> std::expected<std::string, cfire::Error> {
        cfire_owned_str out{};
        cfire_error err{};
        if (!cfire_tcp_conn_read_text(handle_, max_bytes, &out, &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return cfire::abi::take_str(out);
    }

    [[nodiscard]] auto read_exact(std::size_t n) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
        cfire_owned_bytes out{};
        cfire_error err{};
        if (!cfire_tcp_conn_read_exact(handle_, n, &out, &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return cfire::abi::take_bytes(out);
    }

    [[nodiscard]] auto read_line(std::size_t max_bytes = 65536) -> std::expected<std::string, cfire::Error> {
        cfire_owned_str out{};
        cfire_error err{};
        if (!cfire_tcp_conn_read_line(handle_, max_bytes, &out, &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return cfire::abi::take_str(out);
    }

    [[nodiscard]] auto write(std::span<const std::uint8_t> data) -> std::expected<std::size_t, cfire::Error> {
        return write_bytes(data);
    }

    [[nodiscard]] auto write_bytes(std::span<const std::uint8_t> data) -> std::expected<std::size_t, cfire::Error> {
        std::size_t written = 0;
        cfire_error err{};
        if (!cfire_tcp_conn_write_bytes(handle_, data.data(), data.size(), &written, &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return written;
    }

    [[nodiscard]] auto write_text(std::string_view text) -> std::expected<std::size_t, cfire::Error> {
        std::size_t written = 0;
        cfire_error err{};
        if (!cfire_tcp_conn_write_text(handle_, text.data(), text.size(), &written, &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return written;
    }

    void close() noexcept { cfire_tcp_conn_close(handle_); }

    [[nodiscard]] auto raw_handle() const noexcept -> cfire_tcp_conn_t { return handle_; }
    [[nodiscard]] auto release_handle() noexcept -> cfire_tcp_conn_t {
        return std::exchange(handle_, nullptr);
    }

private:
    void reset() noexcept {
        if (handle_) {
            cfire_tcp_conn_destroy(std::exchange(handle_, nullptr));
        }
    }

    cfire_tcp_conn_t handle_{nullptr};
};

class TcpListener {
public:
    TcpListener() = default;
    explicit TcpListener(cfire_tcp_listener_t raw) noexcept : handle_(raw) {}
    explicit TcpListener(int fd, std::uint16_t port = 0) : handle_(cfire_tcp_listener_from_fd(fd, port)) {}
    ~TcpListener() { reset(); }

    TcpListener(const TcpListener&) = delete;
    auto operator=(const TcpListener&) -> TcpListener& = delete;

    TcpListener(TcpListener&& o) noexcept : handle_(std::exchange(o.handle_, nullptr)) {}
    auto operator=(TcpListener&& o) noexcept -> TcpListener& {
        if (this != &o) {
            reset();
            handle_ = std::exchange(o.handle_, nullptr);
        }
        return *this;
    }

    [[nodiscard]] auto port() const noexcept -> std::uint16_t { return cfire_tcp_listener_port(handle_); }
    [[nodiscard]] auto fd() const noexcept -> int { return cfire_tcp_listener_fd(handle_); }
    [[nodiscard]] auto is_open() const noexcept -> bool { return cfire_tcp_listener_is_open(handle_) != 0; }

    [[nodiscard]] auto accept() -> std::expected<TcpConn, cfire::Error> {
        cfire_tcp_conn_t conn = nullptr;
        cfire_error err{};
        if (!cfire_tcp_listener_accept(handle_, &conn, &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return TcpConn(conn);
    }

    [[nodiscard]] auto try_accept() -> std::optional<TcpConn> {
        cfire_tcp_conn_t conn = cfire_tcp_listener_try_accept(handle_);
        if (!conn) return std::nullopt;
        return TcpConn(conn);
    }

    void set_wake_hook(std::function<void()> hook) {
        if (!hook) {
            cfire_tcp_listener_set_wake_hook(handle_, cfire_closure_void{nullptr, nullptr, nullptr});
            return;
        }
        auto* fn_ptr = new std::function<void()>(std::move(hook));
        cfire_closure_void cl{
            [](void* ctx) { (*static_cast<std::function<void()>*>(ctx))(); },
            fn_ptr,
            [](void* ctx) { delete static_cast<std::function<void()>*>(ctx); }
        };
        cfire_tcp_listener_set_wake_hook(handle_, cl);
    }

    void close() noexcept { cfire_tcp_listener_close(handle_); }

    [[nodiscard]] auto raw_handle() const noexcept -> cfire_tcp_listener_t { return handle_; }
    [[nodiscard]] auto release_handle() noexcept -> cfire_tcp_listener_t {
        return std::exchange(handle_, nullptr);
    }

private:
    void reset() noexcept {
        if (handle_) {
            cfire_tcp_listener_destroy(std::exchange(handle_, nullptr));
        }
    }

    cfire_tcp_listener_t handle_{nullptr};
};

[[nodiscard]] inline auto listen_tcp_addr(std::string_view host, std::uint16_t port) -> std::expected<TcpListener, cfire::Error> {
    cfire_tcp_listener_t l = nullptr;
    cfire_error err{};
    if (!cfire_net_listen_tcp_addr(host.data(), host.size(), port, &l, &err)) {
        return std::unexpected(cfire::abi::take_err(err));
    }
    return TcpListener(l);
}

[[nodiscard]] inline auto listen_tcp(std::uint16_t port) -> std::expected<TcpListener, cfire::Error> {
    return listen_tcp_addr("0.0.0.0", port);
}

[[nodiscard]] inline auto listen(std::uint16_t port, std::string_view host = "0.0.0.0") -> std::expected<TcpListener, cfire::Error> {
    return listen_tcp_addr(host, port);
}

[[nodiscard]] inline auto connect_tcp_timeout(std::string_view host, std::uint16_t port, std::int64_t timeout_ms) -> std::expected<TcpConn, cfire::Error> {
    cfire_tcp_conn_t c = nullptr;
    cfire_error err{};
    if (!cfire_net_connect_tcp_timeout(host.data(), host.size(), port, timeout_ms, &c, &err)) {
        return std::unexpected(cfire::abi::take_err(err));
    }
    return TcpConn(c);
}

[[nodiscard]] inline auto connect_tcp(std::string_view host, std::uint16_t port) -> std::expected<TcpConn, cfire::Error> {
    return connect_tcp_timeout(host, port, 0);
}

[[nodiscard]] inline auto connect(std::string_view host, std::uint16_t port) -> std::expected<TcpConn, cfire::Error> {
    return connect_tcp(host, port);
}

[[nodiscard]] inline auto socketpair() -> std::expected<std::pair<TcpConn, TcpConn>, cfire::Error> {
    cfire_tcp_conn_t a = nullptr;
    cfire_tcp_conn_t b = nullptr;
    cfire_error err{};
    if (!cfire_net_socketpair(&a, &b, &err)) {
        return std::unexpected(cfire::abi::take_err(err));
    }
    return std::pair<TcpConn, TcpConn>{TcpConn(a), TcpConn(b)};
}

} // namespace cfire::net
