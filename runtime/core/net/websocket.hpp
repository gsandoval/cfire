#pragma once
// runtime/core/net/websocket.hpp — Thin C++23 Wrapper for core:net/websocket (libcfire_net_http.a)

#include "http.hpp"
#include "../../cfire_prelude.hpp"
#include "../../abi/cfire_net_http_abi.h"
#include "../../abi/cfire_abi_cpp.hpp"

#include <cctype>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cfire::websocket {

inline constexpr std::size_t kDefaultMaxFrameSize = 16ULL * 1024ULL * 1024ULL;
using TlsConfig = cfire::http::TlsConfig;

struct WsFrame {
    std::uint8_t opcode = 0x1;
    bool is_final = true;
    std::vector<std::uint8_t> payload{};
};

[[nodiscard]] inline auto compute_accept_key(std::string_view client_key) -> std::string {
    cfire_owned_str out{};
    cfire_ws_compute_accept_key(client_key.data(), client_key.size(), &out);
    return cfire::abi::take_str(out);
}

[[nodiscard]] inline auto generate_nonce() -> std::string {
    cfire_owned_str out{};
    cfire_ws_generate_nonce(&out);
    return cfire::abi::take_str(out);
}

[[nodiscard]] inline auto encode_frame(const WsFrame& f, bool mask) -> std::vector<std::uint8_t> {
    cfire_owned_bytes out{};
    cfire_ws_encode_frame(f.opcode, f.is_final ? 1 : 0, f.payload.data(), f.payload.size(), mask ? 1 : 0, &out);
    return cfire::abi::take_bytes(out);
}

[[nodiscard]] inline auto decode_frame(
    int fd,
    void* tls_ssl = nullptr,
    std::size_t max_frame_size = kDefaultMaxFrameSize
) -> std::expected<WsFrame, cfire::Error> {
    std::uint8_t op = 0;
    int fin = 1;
    cfire_owned_bytes pl{};
    cfire_error err{};
    if (!cfire_ws_decode_frame(fd, tls_ssl, nullptr, max_frame_size, &op, &fin, &pl, &err)) {
        return std::unexpected(cfire::abi::take_err(err));
    }
    return WsFrame{op, fin != 0, cfire::abi::take_bytes(pl)};
}

class Conn {
public:
    Conn() = default;
    explicit Conn(cfire_ws_conn_t raw) noexcept : handle_(raw) {}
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

    [[nodiscard]] static auto from_fd(int fd, bool owning = false) -> Conn {
        return Conn(cfire_ws_conn_from_fd(fd, owning ? 1 : 0));
    }

    [[nodiscard]] auto fd() const noexcept -> int { return cfire_ws_conn_fd(handle_); }
    [[nodiscard]] auto is_open() const noexcept -> bool { return cfire_ws_conn_is_open(handle_) != 0; }
    [[nodiscard]] auto is_tls() const noexcept -> bool { return cfire_ws_conn_is_tls(handle_) != 0; }
    void set_timeout_ms(int ms) noexcept { cfire_ws_conn_set_timeout_ms(handle_, ms); }
    void set_max_frame_size(std::size_t cap) noexcept { cfire_ws_conn_set_max_frame_size(handle_, cap); }
    void set_close_guard(std::shared_ptr<cfire::net::detail::CloseGuard> guard) noexcept {
        cfire_ws_conn_set_close_guard(handle_, guard ? guard->raw_handle() : nullptr);
    }

    [[nodiscard]] auto send_text(std::string_view msg) -> std::expected<void, cfire::Error> {
        cfire_error err{};
        if (!cfire_ws_conn_send_text(handle_, msg.data(), msg.size(), &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return {};
    }

    [[nodiscard]] auto send_binary(std::span<const std::uint8_t> data) -> std::expected<void, cfire::Error> {
        cfire_error err{};
        if (!cfire_ws_conn_send_binary(handle_, data.data(), data.size(), &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return {};
    }

    [[nodiscard]] auto ping(std::string_view data = "") -> std::expected<void, cfire::Error> {
        cfire_error err{};
        if (!cfire_ws_conn_ping(handle_, data.data(), data.size(), &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return {};
    }

    [[nodiscard]] auto pong(std::string_view data = "") -> std::expected<void, cfire::Error> {
        cfire_error err{};
        if (!cfire_ws_conn_pong(handle_, data.data(), data.size(), &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return {};
    }

    [[nodiscard]] auto recv_frame() -> std::expected<WsFrame, cfire::Error> {
        std::uint8_t op = 0;
        int fin = 1;
        cfire_owned_bytes pl{};
        cfire_error err{};
        if (!cfire_ws_conn_recv_frame(handle_, &op, &fin, &pl, &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return WsFrame{op, fin != 0, cfire::abi::take_bytes(pl)};
    }

    [[nodiscard]] auto recv_text() -> std::expected<std::string, cfire::Error> {
        cfire_owned_str out{};
        cfire_error err{};
        if (!cfire_ws_conn_recv_text(handle_, &out, &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return cfire::abi::take_str(out);
    }

    [[nodiscard]] auto recv_binary() -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
        cfire_owned_bytes out{};
        cfire_error err{};
        if (!cfire_ws_conn_recv_binary(handle_, &out, &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return cfire::abi::take_bytes(out);
    }

    void close(std::uint16_t code = 1000, std::string_view reason = "") noexcept {
        if (handle_) cfire_ws_conn_close(handle_, code, reason.data(), reason.size());
    }

    [[nodiscard]] auto release_handle() noexcept -> cfire_ws_conn_t {
        return std::exchange(handle_, nullptr);
    }

private:
    void reset() noexcept {
        if (handle_) cfire_ws_conn_destroy(std::exchange(handle_, nullptr));
    }

    cfire_ws_conn_t handle_{nullptr};
};

using WebSocket = Conn;

[[nodiscard]] inline auto pair() -> std::expected<std::pair<Conn, Conn>, cfire::Error> {
    cfire_ws_conn_t a = nullptr, b = nullptr;
    cfire_error err{};
    if (!cfire_ws_conn_pair(&a, &b, &err)) {
        return std::unexpected(cfire::abi::take_err(err));
    }
    return std::pair<Conn, Conn>{Conn(a), Conn(b)};
}

[[nodiscard]] inline auto upgrade(const cfire::http::Request& req, cfire::net::TcpConn& conn)
    -> std::expected<Conn, cfire::Error>
{
    auto rw = cfire::http::detail::fill_req_wire(req);
    cfire_ws_conn_t ws = nullptr;
    cfire_error err{};
    int ok = cfire_ws_conn_upgrade_tcp(&rw, conn.raw_handle(), &ws, &err);
    cfire_http_req_wire_free(&rw);
    if (!ok) return std::unexpected(cfire::abi::take_err(err));
    return Conn(ws);
}

[[nodiscard]] inline auto upgrade(
    const cfire::http::Request& req,
    int fd,
    void* tls_ssl = nullptr,
    void* tls_ctx = nullptr
) -> std::expected<Conn, cfire::Error> {
    auto rw = cfire::http::detail::fill_req_wire(req);
    cfire_ws_conn_t ws = nullptr;
    cfire_error err{};
    int ok = cfire_ws_conn_upgrade_fd(&rw, fd, tls_ssl, tls_ctx, nullptr, &ws, &err);
    cfire_http_req_wire_free(&rw);
    if (!ok) return std::unexpected(cfire::abi::take_err(err));
    return Conn(ws);
}

[[nodiscard]] inline auto connect(
    std::string_view url_str,
    const std::unordered_map<std::string, std::string>& extra_headers,
    bool verify_peer = true,
    std::string_view ca_file = "",
    std::int64_t timeout_ms = 30000
) -> std::expected<Conn, cfire::Error> {
    auto ph = cfire::http::detail::pack_headers(extra_headers);
    cfire_ws_conn_t ws = nullptr;
    cfire_error err{};
    if (!cfire_ws_conn_connect(url_str.data(), url_str.size(), ph.data(), ph.size(),
                               verify_peer ? 1 : 0, ca_file.data(), ca_file.size(), timeout_ms, &ws, &err)) {
        return std::unexpected(cfire::abi::take_err(err));
    }
    return Conn(ws);
}

[[nodiscard]] inline auto connect(
    std::string_view url_str,
    bool verify_peer = true,
    std::string_view ca_file = "",
    std::int64_t timeout_ms = 30000
) -> std::expected<Conn, cfire::Error> {
    return connect(url_str, std::unordered_map<std::string, std::string>{}, verify_peer, ca_file, timeout_ms);
}

[[nodiscard]] inline auto connect_insecure(
    std::string_view url_str,
    std::int64_t timeout_ms = 30000
) -> std::expected<Conn, cfire::Error> {
    return connect(url_str, false, "", timeout_ms);
}

struct ServerLimits {
    std::size_t max_websockets = 1024;
    int header_timeout_ms = 10000;
    std::size_t max_header_bytes = 65536;
    std::size_t max_frame_size = kDefaultMaxFrameSize;
};

class Server {
public:
    Server(cfire::net::TcpListener listener, std::optional<cfire::tls::ServerContext> tls_ctx = std::nullopt)
        : handle_(cfire_ws_server_create(
              listener.release_handle(),
              (tls_ctx && tls_ctx->valid()) ? tls_ctx->raw_handle() : nullptr)) {}

    ~Server() { reset(); }

    Server(const Server&) = delete;
    auto operator=(const Server&) -> Server& = delete;

    Server(Server&& o) noexcept : handle_(std::exchange(o.handle_, nullptr)) {}
    auto operator=(Server&& o) noexcept -> Server& {
        if (this != &o) {
            reset();
            handle_ = std::exchange(o.handle_, nullptr);
        }
        return *this;
    }

    [[nodiscard]] auto port() const noexcept -> std::uint16_t { return cfire_ws_server_port(handle_); }
    [[nodiscard]] auto is_tls() const noexcept -> bool { return cfire_ws_server_is_tls(handle_) != 0; }
    [[nodiscard]] auto sessions() const -> std::size_t { return cfire_ws_server_sessions(handle_); }

    void set_limits(const ServerLimits& lim) noexcept {
        cfire_ws_server_limits cl{lim.header_timeout_ms, lim.max_header_bytes, lim.max_frame_size, lim.max_websockets};
        cfire_ws_server_set_limits(handle_, &cl);
    }

    void stop() noexcept { cfire_ws_server_stop(handle_); }

    template <typename Handler>
    void serve_once(Handler&& handler) {
        if (handle_) cfire_ws_server_serve_once(handle_, make_vtable(std::forward<Handler>(handler)));
    }

    template <typename Handler>
    void listen_and_serve(Handler&& handler) {
        if (handle_) cfire_ws_server_listen_and_serve(handle_, make_vtable(std::forward<Handler>(handler)));
    }

    template <typename Handler>
    void serve_in_background(Handler handler) {
        if (handle_) cfire_ws_server_serve_in_background(handle_, make_vtable(std::move(handler)));
    }

private:
    template <typename Handler>
    static auto make_vtable(Handler&& h) -> cfire_ws_handler_vtable {
        using H = std::decay_t<Handler>;
        auto* hp = new H(std::forward<Handler>(h));
        auto on_session = +[](void* ctx, const cfire_http_req_wire* rw, cfire_ws_conn_t raw_ws) {
            auto& fn = *static_cast<H*>(ctx);
            Conn ws(raw_ws);
            if constexpr (std::is_invocable_v<H&, const cfire::http::Request&, Conn&>) {
                cfire::http::Request r;
                r.method.assign(rw->method.ptr ? rw->method.ptr : "", rw->method.len);
                r.path.assign(rw->path.ptr ? rw->path.ptr : "", rw->path.len);
                r.raw_query.assign(rw->raw_query.ptr ? rw->raw_query.ptr : "", rw->raw_query.len);
                r.body.assign(rw->body.ptr ? rw->body.ptr : "", rw->body.len);
                r.remote_addr.assign(rw->remote_addr.ptr ? rw->remote_addr.ptr : "", rw->remote_addr.len);
                auto unpack_ro = [](const cfire_owned_bytes& b) {
                    std::unordered_map<std::string, std::string> m;
                    if (!b.ptr || b.len < 4) return m;
                    auto ru32 = [&](std::size_t& off) -> std::uint32_t {
                        if (off + 4 > b.len) return 0;
                        std::uint32_t v = static_cast<std::uint32_t>(b.ptr[off]) |
                                          (static_cast<std::uint32_t>(b.ptr[off + 1]) << 8) |
                                          (static_cast<std::uint32_t>(b.ptr[off + 2]) << 16) |
                                          (static_cast<std::uint32_t>(b.ptr[off + 3]) << 24);
                        off += 4;
                        return v;
                    };
                    std::size_t off = 0;
                    std::uint32_t cnt = ru32(off);
                    for (std::uint32_t i = 0; i < cnt && off < b.len; ++i) {
                        std::uint32_t kl = ru32(off);
                        if (off + kl > b.len) break;
                        std::string k(reinterpret_cast<const char*>(b.ptr + off), kl);
                        off += kl;
                        std::uint32_t vl = ru32(off);
                        if (off + vl > b.len) break;
                        std::string v(reinterpret_cast<const char*>(b.ptr + off), vl);
                        off += vl;
                        m.emplace(std::move(k), std::move(v));
                    }
                    return m;
                };
                r.headers = unpack_ro(rw->packed_headers);
                r.query_params = unpack_ro(rw->packed_query_params);
                r.params = unpack_ro(rw->packed_params);
                fn(r, ws);
            } else {
                fn(ws);
            }
            // Note: net_websocket.cpp owns and destroys `raw_ws` in Task cleanup
            (void)ws.release_handle();
        };
        return cfire_ws_handler_vtable{hp, on_session, [](void* ctx) { delete static_cast<H*>(ctx); }};
    }

    void reset() noexcept {
        if (handle_) cfire_ws_server_destroy(std::exchange(handle_, nullptr));
    }

    cfire_ws_server_t handle_{nullptr};
};

[[nodiscard]] inline auto make_tls_server(
    std::uint16_t port,
    std::string_view cert_file,
    std::string_view key_file,
    std::string_view host = "0.0.0.0"
) -> std::expected<Server, cfire::Error> {
    auto ctx_res = cfire::tls::ServerContext::from_files(cert_file, key_file);
    if (!ctx_res) return std::unexpected(ctx_res.error());
    std::string_view bind_host = host.empty() ? std::string_view("0.0.0.0") : host;
    auto l = cfire::net::listen_tcp_addr(bind_host, port);
    if (!l) return std::unexpected(l.error());
    return Server(std::move(*l), std::move(*ctx_res));
}

[[nodiscard]] inline auto make_tls_server_pem(
    std::uint16_t port,
    std::string_view cert_pem,
    std::string_view key_pem,
    std::string_view host = "0.0.0.0"
) -> std::expected<Server, cfire::Error> {
    auto ctx_res = cfire::tls::ServerContext::from_pem(cert_pem, key_pem);
    if (!ctx_res) return std::unexpected(ctx_res.error());
    std::string_view bind_host = host.empty() ? std::string_view("0.0.0.0") : host;
    auto l = cfire::net::listen_tcp_addr(bind_host, port);
    if (!l) return std::unexpected(l.error());
    return Server(std::move(*l), std::move(*ctx_res));
}

[[nodiscard]] inline auto make_server(
    std::uint16_t port = 0,
    const TlsConfig& tls = {},
    std::string_view host = "0.0.0.0"
) -> std::expected<Server, cfire::Error> {
    if (!tls.cert_file.empty() || !tls.key_file.empty()) return make_tls_server(port, tls.cert_file, tls.key_file, host);
    if (!tls.cert_pem.empty() || !tls.key_pem.empty()) return make_tls_server_pem(port, tls.cert_pem, tls.key_pem, host);
    std::string_view bind_host = host.empty() ? std::string_view("0.0.0.0") : host;
    auto l = cfire::net::listen_tcp_addr(bind_host, port);
    if (!l) return std::unexpected(l.error());
    return Server(std::move(*l));
}

} // namespace cfire::websocket

namespace cfire::http {

template <typename TcpConnT>
[[nodiscard]] inline auto Router::try_dispatch_ws(Request& req, TcpConnT& conn) const -> bool {
    if (ws_routes_.empty()) return false;
    std::string upg = req.header("upgrade");
    for (char& c : upg) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (upg != "websocket") return false;

    std::vector<std::string> path_segs = split_path(req.path);
    for (const auto& ws_route : ws_routes_) {
        std::unordered_map<std::string, std::string> params;
        if (match_route(ws_route.segments, path_segs, params)) {
            req.params = std::move(params);
            for (const auto& mw : middlewares_) {
                if (auto early = mw(req)) {
                    (void)conn.write_text(early->to_http_wire());
                    return true;
                }
            }
            auto ws_res = cfire::websocket::upgrade(req, conn);
            if (!ws_res) {
                Response err_resp = Response::bad_request(ws_res.error().message());
                (void)conn.write_text(err_resp.to_http_wire());
                return true;
            }
            ws_route.handler(req, *ws_res);
            return true;
        }
    }
    return false;
}

} // namespace cfire::http
