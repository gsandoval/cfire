#pragma once
// runtime/core/net/tls.hpp — Thin C++23 Wrapper for core:net/tls (libcfire_net_tls.a)

#include "../../cfire_prelude.hpp"
#include "../../abi/cfire_net_tls_abi.h"
#include "../../abi/cfire_abi_cpp.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "tcp.hpp"

namespace cfire::tls {

[[nodiscard]] inline auto available() noexcept -> bool {
    return cfire_tls_available() != 0;
}

struct CertKeyPair {
    std::string cert_pem{};
    std::string key_pem{};
};

[[nodiscard]] inline auto generate_self_signed_pem(std::string_view common_name = "localhost", int days = 365)
    -> std::expected<CertKeyPair, cfire::Error>
{
    cfire_owned_str cert{};
    cfire_owned_str key{};
    cfire_error err{};
    if (!cfire_tls_generate_self_signed_pem(common_name.data(), common_name.size(), days, &cert, &key, &err)) {
        return std::unexpected(cfire::abi::take_err(err));
    }
    return CertKeyPair{cfire::abi::take_str(cert), cfire::abi::take_str(key)};
}

class ServerContext {
public:
    ServerContext() = default;
    ~ServerContext() { reset(); }

    ServerContext(const ServerContext& o) noexcept : ctx_(o.ctx_) {
        if (ctx_) cfire_tls_ctx_retain(ctx_);
    }
    auto operator=(const ServerContext& o) noexcept -> ServerContext& {
        if (this != &o) {
            reset();
            ctx_ = o.ctx_;
            if (ctx_) cfire_tls_ctx_retain(ctx_);
        }
        return *this;
    }
    ServerContext(ServerContext&& o) noexcept : ctx_(std::exchange(o.ctx_, nullptr)) {}
    auto operator=(ServerContext&& o) noexcept -> ServerContext& {
        if (this != &o) {
            reset();
            ctx_ = std::exchange(o.ctx_, nullptr);
        }
        return *this;
    }

    [[nodiscard]] auto valid() const noexcept -> bool { return cfire_tls_ctx_valid(ctx_) != 0; }

    [[nodiscard]] static auto from_files(std::string_view cert_file, std::string_view key_file)
        -> std::expected<ServerContext, cfire::Error>
    {
        cfire_tls_ctx_t ctx = nullptr;
        cfire_error err{};
        if (!cfire_tls_ctx_from_files(cert_file.data(), cert_file.size(), key_file.data(), key_file.size(), &ctx, &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return ServerContext(ctx);
    }

    [[nodiscard]] static auto from_pem(std::string_view cert_pem, std::string_view key_pem)
        -> std::expected<ServerContext, cfire::Error>
    {
        cfire_tls_ctx_t ctx = nullptr;
        cfire_error err{};
        if (!cfire_tls_ctx_from_pem(cert_pem.data(), cert_pem.size(), key_pem.data(), key_pem.size(), &ctx, &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return ServerContext(ctx);
    }

    [[nodiscard]] auto wrap_server(cfire::net::TcpConn& conn) const -> std::expected<void, cfire::Error> {
        cfire_error err{};
        if (!cfire_tls_ctx_wrap_server(ctx_, conn.raw_handle(), &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return {};
    }

    [[nodiscard]] auto begin_accept(cfire::net::TcpConn& conn) const noexcept -> bool {
        return cfire_tls_ctx_begin_accept(ctx_, conn.raw_handle()) != 0;
    }

    [[nodiscard]] auto raw_handle() const noexcept -> cfire_tls_ctx_t { return ctx_; }

private:
    explicit ServerContext(cfire_tls_ctx_t ctx) noexcept : ctx_(ctx) {}
    void reset() noexcept {
        if (ctx_) {
            cfire_tls_ctx_release(std::exchange(ctx_, nullptr));
        }
    }

    cfire_tls_ctx_t ctx_{nullptr};
};

[[nodiscard]] inline auto continue_accept(cfire::net::TcpConn& conn) -> cfire::net::detail::Io {
    return static_cast<cfire::net::detail::Io>(cfire_tls_continue_accept(conn.raw_handle()));
}

[[nodiscard]] inline auto read_some(cfire::net::TcpConn& conn, std::span<std::uint8_t> buf, std::size_t& n)
    -> cfire::net::detail::Io
{
    return static_cast<cfire::net::detail::Io>(cfire_tls_read_some(conn.raw_handle(), buf.data(), buf.size(), &n));
}

[[nodiscard]] inline auto pending(const cfire::net::TcpConn& conn) noexcept -> int {
    return cfire_tls_pending(conn.raw_handle());
}

[[nodiscard]] inline auto wrap_client(
    cfire::net::TcpConn& conn,
    std::string_view server_name = "",
    bool verify_peer = true,
    std::string_view ca_file = ""
) -> std::expected<void, cfire::Error> {
    cfire_error err{};
    if (!cfire_tls_wrap_client(conn.raw_handle(), server_name.data(), server_name.size(), verify_peer ? 1 : 0,
                               ca_file.data(), ca_file.size(), &err)) {
        return std::unexpected(cfire::abi::take_err(err));
    }
    return {};
}

[[nodiscard]] inline auto connect(
    std::string_view host,
    std::uint16_t port,
    bool verify_peer = true,
    std::string_view ca_file = ""
) -> std::expected<cfire::net::TcpConn, cfire::Error> {
    auto tcp_res = cfire::net::connect_tcp(host, port);
    if (!tcp_res) return std::unexpected(tcp_res.error());
    auto tls_res = wrap_client(*tcp_res, host, verify_peer, ca_file);
    if (!tls_res) return std::unexpected(tls_res.error());
    return std::move(*tcp_res);
}

} // namespace cfire::tls
