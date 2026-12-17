#pragma once
// runtime/core/net/ipc.hpp — Thin C++23 Wrapper for core:net/ipc (libcfire_net_ipc.a)

#include "../../cfire_prelude.hpp"
#include "../../abi/cfire_net_ipc_abi.h"
#include "../../abi/cfire_abi_cpp.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cfire::ipc {

struct PeerCred {
    std::int64_t pid{-1};
    bool same_user{false};
    std::int64_t uid{-1};
    std::int64_t gid{-1};
};

class Conn {
public:
    Conn() = default;
    explicit Conn(cfire_ipc_conn_t raw) noexcept : handle_(raw) {}
    ~Conn() { reset(); }

    Conn(const Conn&) = delete;
    auto operator=(const Conn&) -> Conn& = delete;

    Conn(Conn&& o) noexcept : handle_(std::exchange(o.handle_, nullptr)) {}
    auto operator=(Conn&& o) noexcept -> Conn& {
        if (this != &o) {
            reset();
            handle_ = std::exchange(o.handle_, nullptr);
        }
        return *this;
    }

    [[nodiscard]] auto is_open() const noexcept -> bool { return cfire_ipc_conn_is_open(handle_) != 0; }
    [[nodiscard]] auto endpoint() const -> std::string {
        cfire_owned_str out{};
        cfire_ipc_conn_endpoint(handle_, &out);
        return cfire::abi::take_str(out);
    }

    void set_timeout_ms(int ms) noexcept { cfire_ipc_conn_set_timeout_ms(handle_, ms); }

    [[nodiscard]] auto peer_credentials() const -> std::expected<PeerCred, cfire::Error> {
        cfire_ipc_peer_cred cred{};
        cfire_error err{};
        if (!cfire_ipc_conn_peer_credentials(handle_, &cred, &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return PeerCred{cred.pid, cred.same_user != 0, cred.uid, cred.gid};
    }

    [[nodiscard]] auto read(std::size_t max_bytes = 65536) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
        return read_bytes(max_bytes);
    }

    [[nodiscard]] auto read_bytes(std::size_t max_bytes = 65536) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
        cfire_owned_bytes out{};
        cfire_error err{};
        if (!cfire_ipc_conn_read_bytes(handle_, max_bytes, &out, &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return cfire::abi::take_bytes(out);
    }

    [[nodiscard]] auto read_exact(std::size_t n) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
        cfire_owned_bytes out{};
        cfire_error err{};
        if (!cfire_ipc_conn_read_exact(handle_, n, &out, &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return cfire::abi::take_bytes(out);
    }

    [[nodiscard]] auto read_text(std::size_t max_bytes = 65536) -> std::expected<std::string, cfire::Error> {
        cfire_owned_str out{};
        cfire_error err{};
        if (!cfire_ipc_conn_read_text(handle_, max_bytes, &out, &err)) {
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
        if (!cfire_ipc_conn_write_bytes(handle_, data.data(), data.size(), &written, &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return written;
    }

    [[nodiscard]] auto write_text(std::string_view text) -> std::expected<std::size_t, cfire::Error> {
        std::size_t written = 0;
        cfire_error err{};
        if (!cfire_ipc_conn_write_text(handle_, text.data(), text.size(), &written, &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return written;
    }

    void close() noexcept { cfire_ipc_conn_close(handle_); }

private:
    void reset() noexcept {
        if (handle_) {
            cfire_ipc_conn_destroy(std::exchange(handle_, nullptr));
        }
    }

    cfire_ipc_conn_t handle_{nullptr};
};

class Listener {
public:
    Listener() = default;
    explicit Listener(cfire_ipc_server_t raw) noexcept : handle_(raw) {}
    ~Listener() { reset(); }

    Listener(const Listener&) = delete;
    auto operator=(const Listener&) -> Listener& = delete;

    Listener(Listener&& o) noexcept : handle_(std::exchange(o.handle_, nullptr)) {}
    auto operator=(Listener&& o) noexcept -> Listener& {
        if (this != &o) {
            reset();
            handle_ = std::exchange(o.handle_, nullptr);
        }
        return *this;
    }

    [[nodiscard]] auto is_open() const noexcept -> bool { return cfire_ipc_server_is_open(handle_) != 0; }
    [[nodiscard]] auto endpoint() const -> std::string {
        cfire_owned_str out{};
        cfire_ipc_server_endpoint(handle_, &out);
        return cfire::abi::take_str(out);
    }

    [[nodiscard]] auto accept() -> std::expected<Conn, cfire::Error> {
        cfire_ipc_conn_t c = nullptr;
        cfire_error err{};
        if (!cfire_ipc_server_accept(handle_, &c, &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return Conn(c);
    }

    void close() noexcept { cfire_ipc_server_close(handle_); }

private:
    void reset() noexcept {
        if (handle_) {
            cfire_ipc_server_destroy(std::exchange(handle_, nullptr));
        }
    }

    cfire_ipc_server_t handle_{nullptr};
};

[[nodiscard]] inline auto endpoint(std::string_view name) -> std::string {
    cfire_owned_str out{};
    cfire_ipc_endpoint(name.data(), name.size(), &out);
    return cfire::abi::take_str(out);
}

[[nodiscard]] inline auto listen(std::string_view ep) -> std::expected<Listener, cfire::Error> {
    cfire_ipc_server_t srv = nullptr;
    cfire_error err{};
    if (!cfire_ipc_listen(ep.data(), ep.size(), &srv, &err)) {
        return std::unexpected(cfire::abi::take_err(err));
    }
    return Listener(srv);
}

[[nodiscard]] inline auto connect(std::string_view ep, std::int32_t timeout_ms = 5000) -> std::expected<Conn, cfire::Error> {
    cfire_ipc_conn_t c = nullptr;
    cfire_error err{};
    if (!cfire_ipc_connect(ep.data(), ep.size(), timeout_ms, &c, &err)) {
        return std::unexpected(cfire::abi::take_err(err));
    }
    return Conn(c);
}

} // namespace cfire::ipc
