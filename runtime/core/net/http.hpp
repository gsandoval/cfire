#pragma once
// runtime/core/net/http.hpp — Thin C++23 Wrapper for core:net/http (libcfire_net_http.a)

#include "../../cfire_prelude.hpp"
#include "../../abi/cfire_net_http_abi.h"
#include "../../abi/cfire_abi_cpp.hpp"

#include "poller.hpp"
#include "tcp.hpp"
#include "tls.hpp"
#include "url.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cfire::websocket {
class Conn;
} // namespace cfire::websocket

namespace cfire::http {

inline constexpr std::size_t kMaxHttpHeaders = 128;

namespace detail {

[[nodiscard]] inline auto pack_headers(const std::unordered_map<std::string, std::string>& m) -> std::vector<std::uint8_t> {
    std::vector<std::uint8_t> buf;
    auto push_u32 = [&](std::uint32_t v) {
        buf.push_back(static_cast<std::uint8_t>(v & 0xFF));
        buf.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
        buf.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFF));
        buf.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFF));
    };
    push_u32(static_cast<std::uint32_t>(m.size()));
    for (const auto& [k, v] : m) {
        push_u32(static_cast<std::uint32_t>(k.size()));
        buf.insert(buf.end(), k.begin(), k.end());
        push_u32(static_cast<std::uint32_t>(v.size()));
        buf.insert(buf.end(), v.begin(), v.end());
    }
    return buf;
}

[[nodiscard]] inline auto unpack_headers(cfire_owned_bytes& b) -> std::unordered_map<std::string, std::string> {
    std::unordered_map<std::string, std::string> m;
    auto bytes = cfire::abi::take_bytes(b);
    if (bytes.size() < 4) return m;
    const auto* p = bytes.data();
    const std::size_t total = bytes.size();
    auto read_u32 = [&](std::size_t& off) -> std::uint32_t {
        if (off + 4 > total) return 0;
        std::uint32_t v = static_cast<std::uint32_t>(p[off]) |
                          (static_cast<std::uint32_t>(p[off + 1]) << 8) |
                          (static_cast<std::uint32_t>(p[off + 2]) << 16) |
                          (static_cast<std::uint32_t>(p[off + 3]) << 24);
        off += 4;
        return v;
    };
    std::size_t off = 0;
    std::uint32_t cnt = read_u32(off);
    for (std::uint32_t i = 0; i < cnt && off < total; ++i) {
        std::uint32_t klen = read_u32(off);
        if (off + klen > total) break;
        std::string k(reinterpret_cast<const char*>(p + off), klen);
        off += klen;
        std::uint32_t vlen = read_u32(off);
        if (off + vlen > total) break;
        std::string v(reinterpret_cast<const char*>(p + off), vlen);
        off += vlen;
        m.emplace(std::move(k), std::move(v));
    }
    return m;
}

[[nodiscard]] inline auto is_reserved_cfire_header(std::string_view lower_name) noexcept -> bool {
    return cfire_http_is_reserved_header(lower_name.data(), lower_name.size()) != 0;
}

[[nodiscard]] inline auto strip_crlf(std::string_view s) -> std::string {
    cfire_owned_str out{};
    cfire_http_strip_crlf(s.data(), s.size(), &out);
    return cfire::abi::take_str(out);
}

} // namespace detail

[[nodiscard]] inline auto status_text_for_code(int code) -> std::string {
    cfire_owned_str out{};
    cfire_http_status_text(code, &out);
    return cfire::abi::take_str(out);
}

struct Response {
    int status_code = 200;
    int status = 200;
    std::string status_text{"OK"};
    std::string body{};
    std::unordered_map<std::string, std::string> headers{};

    [[nodiscard]] static auto text(int code, std::string_view payload) -> Response {
        Response r;
        r.status_code = code;
        r.status = code;
        r.status_text = status_text_for_code(code);
        r.headers["content-type"] = "text/plain; charset=utf-8";
        r.body = std::string(payload);
        return r;
    }

    [[nodiscard]] static auto json(int code, std::string_view json_str) -> Response {
        Response r;
        r.status_code = code;
        r.status = code;
        r.status_text = status_text_for_code(code);
        r.headers["content-type"] = "application/json";
        r.body = std::string(json_str);
        return r;
    }

    [[nodiscard]] static auto html(int code, std::string_view html_str) -> Response {
        Response r;
        r.status_code = code;
        r.status = code;
        r.status_text = status_text_for_code(code);
        r.headers["content-type"] = "text/html; charset=utf-8";
        r.body = std::string(html_str);
        return r;
    }

    [[nodiscard]] static auto bytes(int code, std::span<const std::uint8_t> payload, std::string_view content_type = "application/octet-stream") -> Response {
        Response r;
        r.status_code = code;
        r.status = code;
        r.status_text = status_text_for_code(code);
        r.headers["content-type"] = content_type.empty() ? std::string("application/octet-stream") : detail::strip_crlf(content_type);
        r.body.assign(reinterpret_cast<const char*>(payload.data()), payload.size());
        return r;
    }

    [[nodiscard]] static auto redirect(std::string_view location, int code = 302) -> Response {
        Response r;
        r.status_code = code;
        r.status = code;
        r.status_text = status_text_for_code(code);
        r.headers["location"] = detail::strip_crlf(location);
        return r;
    }

    [[nodiscard]] static auto bad_request(std::string_view msg) -> Response { return text(400, msg); }
    [[nodiscard]] static auto not_found(std::string_view msg) -> Response { return text(404, msg); }

    auto set_header(std::string_view key, std::string_view value) -> Response& {
        std::string lk;
        for (char c : detail::strip_crlf(key)) lk.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        if (!lk.empty()) headers[std::move(lk)] = detail::strip_crlf(value);
        return *this;
    }

    [[nodiscard]] auto header(std::string_view name) const -> std::string {
        std::string lk;
        for (char c : name) lk.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        if (auto it = headers.find(lk); it != headers.end()) return it->second;
        for (const auto& [k, v] : headers) {
            std::string kl;
            for (char c : k) kl.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            if (kl == lk) return v;
        }
        return {};
    }

    [[nodiscard]] auto is_ok() const noexcept -> bool {
        return status_code >= 200 && status_code < 300;
    }

    [[nodiscard]] auto to_http_wire(bool keep_alive = false) const -> std::string {
        int code = (status_code != 200 || status == 200) ? status_code : status;
        auto packed = detail::pack_headers(headers);
        cfire_owned_str wire{};
        cfire_http_response_to_wire(code, status_text.data(), status_text.size(),
                                    body.data(), body.size(), packed.data(), packed.size(),
                                    keep_alive ? 1 : 0, &wire);
        return cfire::abi::take_str(wire);
    }
};

struct Request {
    std::string method{};
    std::string path{"/"};
    std::string raw_query{};
    std::string body{};
    std::string remote_addr{};
    std::unordered_map<std::string, std::string> headers{};
    std::unordered_map<std::string, std::string> query_params{};
    std::unordered_map<std::string, std::string> params{};

    [[nodiscard]] auto header(std::string_view name) const -> std::string {
        std::string lk;
        for (char c : name) lk.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        if (auto it = headers.find(lk); it != headers.end()) return it->second;
        for (const auto& [k, v] : headers) {
            std::string kl;
            for (char c : k) kl.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            if (kl == lk) return v;
        }
        return {};
    }

    [[nodiscard]] auto query(std::string_view name, std::string_view default_val = "") const -> std::string {
        auto it = query_params.find(std::string(name));
        return it != query_params.end() ? it->second : std::string(default_val);
    }

    [[nodiscard]] auto param(std::string_view name) const -> std::string {
        auto it = params.find(std::string(name));
        return it != params.end() ? it->second : std::string{};
    }
};

struct SseEvent {
    std::string event{};
    std::string id{};
    std::string data{};
};

struct TlsConfig {
    std::string cert_file{};
    std::string key_file{};
    std::string cert_pem{};
    std::string key_pem{};
};

struct ServerLimits {
    int header_timeout_ms = 10000;
    int body_timeout_ms = 30000;
    int keepalive_timeout_ms = 5000;
    std::size_t max_header_bytes = 65536;
    std::size_t max_body_bytes = 10485760;
    std::size_t workers = 4;
    std::size_t max_connections = 10000;
    std::size_t max_pending = 256;
    std::size_t max_requests_per_conn = 1000;
    std::size_t max_websockets = 1024;
};

namespace detail {

[[nodiscard]] inline auto take_req_wire(cfire_http_req_wire& w) -> Request {
    Request r;
    r.method = cfire::abi::take_str(w.method);
    r.path = cfire::abi::take_str(w.path);
    r.raw_query = cfire::abi::take_str(w.raw_query);
    r.body = cfire::abi::take_str(w.body);
    r.remote_addr = cfire::abi::take_str(w.remote_addr);
    r.headers = unpack_headers(w.packed_headers);
    r.query_params = unpack_headers(w.packed_query_params);
    r.params = unpack_headers(w.packed_params);
    return r;
}

[[nodiscard]] inline auto fill_req_wire(const Request& r) -> cfire_http_req_wire {
    cfire_http_req_wire w{};
    w.method = cfire_owned_str_copy(r.method.data(), r.method.size());
    w.path = cfire_owned_str_copy(r.path.data(), r.path.size());
    w.raw_query = cfire_owned_str_copy(r.raw_query.data(), r.raw_query.size());
    w.body = cfire_owned_str_copy(r.body.data(), r.body.size());
    w.remote_addr = cfire_owned_str_copy(r.remote_addr.data(), r.remote_addr.size());
    auto ph = pack_headers(r.headers);
    w.packed_headers = cfire_owned_bytes_copy(ph.data(), ph.size());
    auto pq = pack_headers(r.query_params);
    w.packed_query_params = cfire_owned_bytes_copy(pq.data(), pq.size());
    auto pp = pack_headers(r.params);
    w.packed_params = cfire_owned_bytes_copy(pp.data(), pp.size());
    return w;
}

[[nodiscard]] inline auto take_resp_wire(cfire_http_resp_wire& w) -> Response {
    Response r;
    r.status_code = w.status_code;
    r.status = w.status_code;
    r.status_text = cfire::abi::take_str(w.status_text);
    r.body = cfire::abi::take_str(w.body);
    r.headers = unpack_headers(w.packed_headers);
    return r;
}

[[nodiscard]] inline auto to_c_limits(const ServerLimits& lim) noexcept -> cfire_http_server_limits {
    return cfire_http_server_limits{
        lim.header_timeout_ms, lim.body_timeout_ms, lim.keepalive_timeout_ms,
        lim.max_header_bytes, lim.max_body_bytes, lim.workers,
        lim.max_connections, lim.max_pending, lim.max_requests_per_conn, lim.max_websockets
    };
}

class RequestAssembler {
public:
    enum class Status : std::uint8_t { NeedMore = 0, Ready = 1, Error = 2 };

    explicit RequestAssembler(std::size_t max_body_bytes, std::size_t max_header_bytes = 65536) noexcept
        : handle_(cfire_http_assembler_create(max_body_bytes, max_header_bytes)) {}
    ~RequestAssembler() {
        if (handle_) cfire_http_assembler_destroy(std::exchange(handle_, nullptr));
    }
    RequestAssembler(const RequestAssembler&) = delete;
    auto operator=(const RequestAssembler&) -> RequestAssembler& = delete;
    RequestAssembler(RequestAssembler&& o) noexcept : handle_(std::exchange(o.handle_, nullptr)) {}
    auto operator=(RequestAssembler&& o) noexcept -> RequestAssembler& {
        if (this != &o) {
            if (handle_) cfire_http_assembler_destroy(handle_);
            handle_ = std::exchange(o.handle_, nullptr);
        }
        return *this;
    }

    void feed(std::string_view sv) { cfire_http_assembler_feed(handle_, sv.data(), sv.size()); }
    [[nodiscard]] auto step() -> Status { return static_cast<Status>(cfire_http_assembler_step(handle_)); }
    [[nodiscard]] auto take() -> Request {
        cfire_http_req_wire w{};
        cfire_http_assembler_take(handle_, &w);
        return take_req_wire(w);
    }
    [[nodiscard]] auto keep_alive() const noexcept -> bool { return cfire_http_assembler_keep_alive(handle_) != 0; }
    [[nodiscard]] auto started() const noexcept -> bool { return cfire_http_assembler_started(handle_) != 0; }
    [[nodiscard]] auto headers_done() const noexcept -> bool { return cfire_http_assembler_headers_done(handle_) != 0; }
    [[nodiscard]] auto error_status() const noexcept -> int { return cfire_http_assembler_error_status(handle_); }
    [[nodiscard]] auto error_message() const -> std::string {
        cfire_owned_str out{};
        cfire_http_assembler_error_message(handle_, &out);
        return cfire::abi::take_str(out);
    }
    [[nodiscard]] auto eof_error() const -> cfire::Error {
        int code = 0;
        cfire_owned_str msg{};
        cfire_http_assembler_eof_error(handle_, &code, &msg);
        return cfire::Error(cfire::abi::take_str(msg), code);
    }
    [[nodiscard]] auto raw_handle() const noexcept -> cfire_http_assembler_t { return handle_; }

private:
    cfire_http_assembler_t handle_{nullptr};
};

[[nodiscard]] inline auto read_next_request(cfire::net::TcpConn& conn, RequestAssembler& as, const ServerLimits& lim)
    -> std::expected<Request, cfire::Error>
{
    auto cl = to_c_limits(lim);
    cfire_http_req_wire w{};
    cfire_error err{};
    if (!cfire_http_read_next_request(conn.raw_handle(), as.raw_handle(), &cl, &w, &err)) {
        return std::unexpected(cfire::abi::take_err(err));
    }
    return take_req_wire(w);
}

[[nodiscard]] inline auto request_apple_foundation(
    std::string_view method,
    std::string_view url_str,
    std::string_view body,
    std::string_view content_type,
    const std::unordered_map<std::string, std::string>& headers,
    std::int64_t timeout_ms = 30000,
    std::size_t max_response_bytes = 0
) -> std::expected<Response, cfire::Error> {
    auto ph = pack_headers(headers);
    cfire_http_resp_wire w{};
    cfire_error err{};
    if (!cfire_http_request_apple_foundation(
            method.data(), method.size(), url_str.data(), url_str.size(),
            body.data(), body.size(), content_type.data(), content_type.size(),
            ph.data(), ph.size(), timeout_ms, max_response_bytes, &w, &err)) {
        return std::unexpected(cfire::abi::take_err(err));
    }
    return take_resp_wire(w);
}

class SessionThreads {
public:
    SessionThreads() : handle_(cfire_http_sessions_create()) {}
    ~SessionThreads() {
        if (handle_) cfire_http_sessions_destroy(std::exchange(handle_, nullptr));
    }
    SessionThreads(const SessionThreads&) = delete;
    auto operator=(const SessionThreads&) -> SessionThreads& = delete;

    template <typename Fn>
    [[nodiscard]] auto start(std::size_t cap, std::shared_ptr<cfire::net::detail::CloseGuard> guard, Fn& fn) -> bool {
        auto* fp = new Fn(std::move(fn));
        cfire_closure_void cl{
            [](void* ctx) { (*static_cast<Fn*>(ctx))(); },
            fp,
            [](void* ctx) { delete static_cast<Fn*>(ctx); }
        };
        return cfire_http_sessions_start(handle_, cap, guard ? guard->raw_handle() : nullptr, cl) != 0;
    }

    void shutdown_all() noexcept { cfire_http_sessions_shutdown_all(handle_); }
    void join_all() noexcept { cfire_http_sessions_join_all(handle_); }
    [[nodiscard]] auto live() -> std::size_t { return cfire_http_sessions_live(handle_); }

private:
    cfire_http_sessions_t handle_{nullptr};
};

} // namespace detail

[[nodiscard]] inline auto decode_chunked_body(std::string_view raw) -> std::string {
    cfire_owned_str out{};
    cfire_http_decode_chunked_body(raw.data(), raw.size(), &out);
    return cfire::abi::take_str(out);
}

[[nodiscard]] inline auto parse_response(std::string_view raw) -> std::expected<Response, cfire::Error> {
    cfire_http_resp_wire w{};
    cfire_error err{};
    if (!cfire_http_parse_response(raw.data(), raw.size(), &w, &err)) {
        return std::unexpected(cfire::abi::take_err(err));
    }
    return detail::take_resp_wire(w);
}

[[nodiscard]] inline auto parse_request(std::string_view raw) -> std::expected<Request, cfire::Error> {
    cfire_http_req_wire w{};
    cfire_error err{};
    if (!cfire_http_parse_request(raw.data(), raw.size(), &w, &err)) {
        return std::unexpected(cfire::abi::take_err(err));
    }
    return detail::take_req_wire(w);
}

[[nodiscard]] inline auto read_http_request(cfire::net::TcpConn& conn, const ServerLimits& lim = {})
    -> std::expected<Request, cfire::Error>
{
    auto cl = detail::to_c_limits(lim);
    cfire_http_req_wire w{};
    cfire_error err{};
    if (!cfire_http_read_request(conn.raw_handle(), &cl, &w, &err)) {
        return std::unexpected(cfire::abi::take_err(err));
    }
    return detail::take_req_wire(w);
}

[[nodiscard]] inline auto request(
    std::string_view method,
    std::string_view url_str,
    std::string_view body = "",
    std::string_view content_type = "",
    const std::unordered_map<std::string, std::string>& headers = {},
    bool verify_peer = true,
    std::string_view ca_file = "",
    std::int64_t timeout_ms = 30000,
    std::size_t max_response_bytes = 0
) -> std::expected<Response, cfire::Error> {
    auto ph = detail::pack_headers(headers);
    cfire_http_resp_wire w{};
    cfire_error err{};
    if (!cfire_http_request(
            method.data(), method.size(), url_str.data(), url_str.size(),
            body.data(), body.size(), content_type.data(), content_type.size(),
            ph.data(), ph.size(), verify_peer ? 1 : 0, ca_file.data(), ca_file.size(),
            timeout_ms, max_response_bytes, &w, &err)) {
        return std::unexpected(cfire::abi::take_err(err));
    }
    return detail::take_resp_wire(w);
}

[[nodiscard]] inline auto get(
    std::string_view url_str,
    const std::unordered_map<std::string, std::string>& headers = {},
    bool verify_peer = true,
    std::int64_t timeout_ms = 30000,
    std::size_t max_response_bytes = 0
) -> std::expected<Response, cfire::Error> {
    return request("GET", url_str, "", "", headers, verify_peer, "", timeout_ms, max_response_bytes);
}

[[nodiscard]] inline auto get_insecure(
    std::string_view url_str,
    const std::unordered_map<std::string, std::string>& headers = {},
    std::int64_t timeout_ms = 30000
) -> std::expected<Response, cfire::Error> {
    return request("GET", url_str, "", "", headers, false, "", timeout_ms);
}

[[nodiscard]] inline auto post(
    std::string_view url_str,
    std::string_view body,
    std::string_view content_type = "application/json",
    const std::unordered_map<std::string, std::string>& headers = {},
    bool verify_peer = true,
    std::int64_t timeout_ms = 30000,
    std::size_t max_response_bytes = 0
) -> std::expected<Response, cfire::Error> {
    return request("POST", url_str, body, content_type, headers, verify_peer, "", timeout_ms, max_response_bytes);
}

[[nodiscard]] inline auto post_insecure(
    std::string_view url_str,
    std::string_view body,
    std::string_view content_type = "application/json",
    const std::unordered_map<std::string, std::string>& headers = {},
    std::int64_t timeout_ms = 30000
) -> std::expected<Response, cfire::Error> {
    return request("POST", url_str, body, content_type, headers, false, "", timeout_ms);
}

template <typename Callback>
requires std::invocable<Callback&, const SseEvent&>
[[nodiscard]] inline auto post_sse(
    std::string_view url_str,
    std::string_view body,
    const std::unordered_map<std::string, std::string>& extra_headers,
    Callback&& on_event,
    bool verify_peer = true,
    std::string_view ca_file = "",
    std::int64_t timeout_ms = 30000
) -> std::expected<Response, cfire::Error> {
    auto ph = detail::pack_headers(extra_headers);
    cfire_http_resp_wire w{};
    cfire_error err{};
    auto trampoline = +[](void* ctx, const char* ev_p, size_t ev_l, const char* id_p, size_t id_l, const char* d_p, size_t d_l) -> int {
        auto& fn = *static_cast<std::remove_reference_t<Callback>*>(ctx);
        SseEvent ev{
            std::string(ev_p ? ev_p : "", ev_l),
            std::string(id_p ? id_p : "", id_l),
            std::string(d_p ? d_p : "", d_l)
        };
        if constexpr (std::is_same_v<std::invoke_result_t<Callback&, const SseEvent&>, bool>) {
            return fn(ev) ? 1 : 0;
        } else {
            fn(ev);
            return 1;
        }
    };
    if (!cfire_http_post_sse(url_str.data(), url_str.size(), body.data(), body.size(),
                             ph.data(), ph.size(), verify_peer ? 1 : 0, ca_file.data(), ca_file.size(),
                             timeout_ms, trampoline, std::addressof(on_event), &w, &err)) {
        return std::unexpected(cfire::abi::take_err(err));
    }
    return detail::take_resp_wire(w);
}

template <typename Callback>
requires std::invocable<Callback&, const SseEvent&>
[[nodiscard]] inline auto post_sse(
    std::string_view url_str,
    std::string_view body,
    Callback&& on_event,
    bool verify_peer = true,
    std::string_view ca_file = "",
    std::int64_t timeout_ms = 30000
) -> std::expected<Response, cfire::Error> {
    return post_sse(url_str, body, std::unordered_map<std::string, std::string>{},
                    std::forward<Callback>(on_event), verify_peer, ca_file, timeout_ms);
}

class Router {
public:
    using Handler = std::function<Response(const Request&)>;
    using Middleware = std::function<std::optional<Response>(Request&)>;
    using WsHandler = std::function<void(const Request&, cfire::websocket::Conn&)>;

    struct Route {
        std::string method{};
        std::string pattern{};
        std::vector<std::string> segments{};
        Handler handler{};
    };

    struct WsRoute {
        std::string pattern{};
        std::vector<std::string> segments{};
        WsHandler handler{};
    };

    Router() = default;

    auto use(Middleware mw) -> Router& {
        middlewares_.push_back(std::move(mw));
        return *this;
    }

    template <typename F>
        requires std::is_invocable_r_v<int, F, const Request&> || std::is_invocable_r_v<int, F, Request&>
    auto use(F&& fn) -> Router& {
        middlewares_.push_back([f = std::forward<F>(fn)](Request& req) -> std::optional<Response> {
            int code = f(req);
            if (code != 0) return Response::text(code, status_text_for_code(code));
            return std::nullopt;
        });
        return *this;
    }

    auto handle(std::string_view method, std::string_view pattern, Handler handler) -> Router& {
        Route r;
        r.method = std::string(method);
        for (char& c : r.method) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        r.pattern = std::string(pattern);
        r.segments = split_path(pattern);
        r.handler = std::move(handler);
        routes_.push_back(std::move(r));
        return *this;
    }

    auto get(std::string_view pattern, Handler handler) -> Router& { return handle("GET", pattern, std::move(handler)); }
    auto post(std::string_view pattern, Handler handler) -> Router& { return handle("POST", pattern, std::move(handler)); }
    auto put(std::string_view pattern, Handler handler) -> Router& { return handle("PUT", pattern, std::move(handler)); }
    auto delete_(std::string_view pattern, Handler handler) -> Router& { return handle("DELETE", pattern, std::move(handler)); }
    auto patch(std::string_view pattern, Handler handler) -> Router& { return handle("PATCH", pattern, std::move(handler)); }
    auto all(std::string_view pattern, Handler handler) -> Router& { return handle("*", pattern, std::move(handler)); }

    auto ws(std::string_view pattern, WsHandler handler) -> Router& {
        WsRoute r;
        r.pattern = std::string(pattern);
        r.segments = split_path(pattern);
        r.handler = std::move(handler);
        ws_routes_.push_back(std::move(r));
        return *this;
    }

    [[nodiscard]] auto has_ws_routes() const noexcept -> bool { return !ws_routes_.empty(); }
    void set_not_found_handler(Handler handler) { not_found_handler_ = std::move(handler); }

    template <typename TcpConnT = cfire::net::TcpConn>
    [[nodiscard]] auto try_dispatch_ws(Request& req, TcpConnT& conn) const -> bool;

    [[nodiscard]] auto is_ws_upgrade(const Request& req) const -> bool {
        if (ws_routes_.empty()) return false;
        std::string upg = req.header("upgrade");
        for (char& c : upg) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (upg != "websocket") return false;
        std::vector<std::string> path_segs = split_path(req.path);
        std::unordered_map<std::string, std::string> params;
        return std::ranges::any_of(ws_routes_, [&](const WsRoute& r) { return match_route(r.segments, path_segs, params); });
    }

    [[nodiscard]] auto dispatch(Request req) const -> Response {
        std::size_t qm = req.path.find('?');
        if (qm != std::string::npos) {
            std::string qstr = req.path.substr(qm + 1);
            req.path = req.path.substr(0, qm);
            if (req.raw_query.empty()) req.raw_query = qstr;
            std::string_view qsv = qstr;
            std::size_t pos = 0;
            while (pos < qsv.size()) {
                std::size_t next_amp = qsv.find('&', pos);
                if (next_amp == std::string_view::npos) next_amp = qsv.size();
                std::string_view pair = qsv.substr(pos, next_amp - pos);
                std::size_t eq = pair.find('=');
                if (eq != std::string_view::npos) {
                    req.query_params[cfire::url::decode(pair.substr(0, eq))] = cfire::url::decode(pair.substr(eq + 1));
                } else if (!pair.empty()) {
                    req.query_params[cfire::url::decode(pair)] = "";
                }
                pos = next_amp + 1;
            }
        }
        for (const auto& mw : middlewares_) {
            if (auto early = mw(req)) return *early;
        }
        std::vector<std::string> path_segs = split_path(req.path);
        bool path_matched_any_method = false;
        std::vector<std::string> allowed_methods;
        for (const auto& route : routes_) {
            std::unordered_map<std::string, std::string> params;
            if (match_route(route.segments, path_segs, params)) {
                path_matched_any_method = true;
                if (!route.method.empty() && route.method != "*") allowed_methods.push_back(route.method);
                if (route.method == "*" || route.method == req.method) {
                    req.params = std::move(params);
                    return route.handler(req);
                }
            }
        }
        if (!ws_routes_.empty()) {
            for (const auto& ws_route : ws_routes_) {
                std::unordered_map<std::string, std::string> params;
                if (match_route(ws_route.segments, path_segs, params)) {
                    return Response::text(426, "426 Upgrade Required: WebSocket connection expected");
                }
            }
        }
        if (path_matched_any_method && !allowed_methods.empty()) {
            Response resp = Response::text(405, "405 Method Not Allowed");
            resp.status_code = 405;
            resp.status = 405;
            resp.status_text = "Method Not Allowed";
            std::string allow_hdr;
            for (std::size_t i = 0; i < allowed_methods.size(); ++i) {
                if (i > 0) allow_hdr += ", ";
                allow_hdr += allowed_methods[i];
            }
            resp.headers["allow"] = allow_hdr;
            return resp;
        }
        if (not_found_handler_) return not_found_handler_(req);
        return Response::not_found("404 Not Found: " + req.path);
    }

    [[nodiscard]] auto operator()(const Request& req) const -> Response { return dispatch(req); }

private:
    static auto split_path(std::string_view path) -> std::vector<std::string> {
        std::vector<std::string> segs;
        std::size_t start = 0;
        while (start < path.size()) {
            while (start < path.size() && path[start] == '/') ++start;
            if (start >= path.size()) break;
            std::size_t end = path.find('/', start);
            if (end == std::string_view::npos) end = path.size();
            segs.emplace_back(path.substr(start, end - start));
            start = end;
        }
        return segs;
    }

    static auto match_route(
        const std::vector<std::string>& route_segs,
        const std::vector<std::string>& req_segs,
        std::unordered_map<std::string, std::string>& out_params
    ) -> bool {
        std::size_t r_idx = 0, p_idx = 0;
        while (r_idx < route_segs.size() && p_idx < req_segs.size()) {
            const auto& r_seg = route_segs[r_idx];
            if (r_seg.starts_with('*')) {
                std::string name = r_seg.substr(1);
                std::string val;
                for (std::size_t i = p_idx; i < req_segs.size(); ++i) {
                    if (!val.empty()) val += "/";
                    val += req_segs[i];
                }
                if (!name.empty()) out_params[name] = val;
                return true;
            } else if (r_seg.starts_with(':')) {
                out_params[r_seg.substr(1)] = req_segs[p_idx];
                ++r_idx; ++p_idx;
            } else if (r_seg == req_segs[p_idx]) {
                ++r_idx; ++p_idx;
            } else {
                return false;
            }
        }
        if (r_idx < route_segs.size() && route_segs[r_idx].starts_with('*')) {
            std::string name = route_segs[r_idx].substr(1);
            if (!name.empty()) out_params[name] = "";
            return true;
        }
        return r_idx == route_segs.size() && p_idx == req_segs.size();
    }

    std::vector<Route> routes_{};
    std::vector<WsRoute> ws_routes_{};
    std::vector<Middleware> middlewares_{};
    Handler not_found_handler_{};
};

[[nodiscard]] inline auto make_router() -> Router { return Router{}; }

class HttpServer {
public:
    HttpServer(cfire::net::TcpListener listener, std::optional<cfire::tls::ServerContext> tls_ctx = std::nullopt)
        : handle_(cfire_http_server_create(
              listener.release_handle(),
              (tls_ctx && tls_ctx->valid()) ? tls_ctx->raw_handle() : nullptr)) {}

    ~HttpServer() { reset(); }

    HttpServer(const HttpServer&) = delete;
    auto operator=(const HttpServer&) -> HttpServer& = delete;

    HttpServer(HttpServer&& o) noexcept : handle_(std::exchange(o.handle_, nullptr)) {}
    auto operator=(HttpServer&& o) noexcept -> HttpServer& {
        if (this != &o) {
            reset();
            handle_ = std::exchange(o.handle_, nullptr);
        }
        return *this;
    }

    [[nodiscard]] auto port() const noexcept -> std::uint16_t { return cfire_http_server_port(handle_); }
    [[nodiscard]] auto is_tls() const noexcept -> bool { return cfire_http_server_is_tls(handle_) != 0; }

    auto enable_tls(cfire::tls::ServerContext ctx) -> HttpServer& {
        cfire_http_server_enable_tls(handle_, ctx.raw_handle());
        return *this;
    }

    auto enable_tls_files(std::string_view cert_file, std::string_view key_file) -> std::expected<void, cfire::Error> {
        cfire_error err{};
        if (!cfire_http_server_enable_tls_files(handle_, cert_file.data(), cert_file.size(), key_file.data(), key_file.size(), &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return {};
    }

    auto enable_tls_pem(std::string_view cert_pem, std::string_view key_pem) -> std::expected<void, cfire::Error> {
        cfire_error err{};
        if (!cfire_http_server_enable_tls_pem(handle_, cert_pem.data(), cert_pem.size(), key_pem.data(), key_pem.size(), &err)) {
            return std::unexpected(cfire::abi::take_err(err));
        }
        return {};
    }

    void stop() noexcept { cfire_http_server_stop(handle_); }

    void set_limits(const ServerLimits& lim) noexcept {
        auto cl = detail::to_c_limits(lim);
        cfire_http_server_set_limits(handle_, &cl);
    }

    [[nodiscard]] auto limits() const noexcept -> const ServerLimits& {
        thread_local ServerLimits cur{};
        cfire_http_server_limits cl{};
        cfire_http_server_get_limits(handle_, &cl);
        cur.header_timeout_ms = cl.header_timeout_ms;
        cur.body_timeout_ms = cl.body_timeout_ms;
        cur.keepalive_timeout_ms = cl.keepalive_timeout_ms;
        cur.max_header_bytes = cl.max_header_bytes;
        cur.max_body_bytes = cl.max_body_bytes;
        cur.workers = cl.workers;
        cur.max_connections = cl.max_connections;
        cur.max_pending = cl.max_pending;
        cur.max_requests_per_conn = cl.max_requests_per_conn;
        cur.max_websockets = cl.max_websockets;
        return cur;
    }

    [[nodiscard]] auto websocket_sessions() const -> std::size_t {
        return cfire_http_server_websocket_sessions(handle_);
    }

    template <typename Handler>
    void serve_once(Handler&& handler) {
        if (handle_) cfire_http_server_serve_once(handle_, make_vtable(std::forward<Handler>(handler)));
    }

    template <typename Handler>
    void listen_and_serve(Handler&& handler) {
        if (handle_) cfire_http_server_listen_and_serve(handle_, make_vtable(std::forward<Handler>(handler)));
    }

    template <typename Handler>
    void serve_in_background(Handler handler) {
        if (handle_) cfire_http_server_serve_in_background(handle_, make_vtable(std::move(handler)));
    }

private:
    template <typename Handler>
    static auto make_vtable(Handler&& h) -> cfire_http_handler_vtable {
        using H = std::decay_t<Handler>;
        auto* hp = new H(std::forward<Handler>(h));
        auto copy_req = [](const cfire_http_req_wire* rw) -> Request {
            Request r;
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
            return r;
        };
        auto on_req = +[](void* ctx, const cfire_http_req_wire* rw, cfire_http_resp_wire* out_resp) {
            auto& fn = *static_cast<H*>(ctx);
            Request r;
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
            Response resp = fn(r);
            int code = (resp.status_code != 200 || resp.status == 200) ? resp.status_code : resp.status;
            out_resp->status_code = code;
            out_resp->status_text = cfire_owned_str_copy(resp.status_text.data(), resp.status_text.size());
            out_resp->body = cfire_owned_str_copy(resp.body.data(), resp.body.size());
            auto ph = detail::pack_headers(resp.headers);
            out_resp->packed_headers = cfire_owned_bytes_copy(ph.data(), ph.size());
        };
        (void)copy_req;
        cfire_http_srv_is_ws_cb is_ws = nullptr;
        cfire_http_srv_ws_dispatch_cb dispatch_ws = nullptr;
        if constexpr (std::is_same_v<H, Router>) {
            is_ws = +[](void* ctx, const cfire_http_req_wire* rw) -> int {
                auto& router = *static_cast<Router*>(ctx);
                cfire_http_req_wire tmp = *rw;
                // copy request without freeing rw
                Request r;
                r.method.assign(tmp.method.ptr ? tmp.method.ptr : "", tmp.method.len);
                r.path.assign(tmp.path.ptr ? tmp.path.ptr : "", tmp.path.len);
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
                r.headers = unpack_ro(tmp.packed_headers);
                return router.is_ws_upgrade(r) ? 1 : 0;
            };
            dispatch_ws = +[](void* ctx, const cfire_http_req_wire* rw, cfire_tcp_conn_t raw_conn) -> int {
                auto& router = *static_cast<Router*>(ctx);
                Request r;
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
                // Construct non-owning view around raw_conn only during try_dispatch_ws, keeping caller ownership intact unless upgraded
                cfire::net::TcpConn tmp_conn(raw_conn);
                bool ok = router.try_dispatch_ws(r, tmp_conn);
                (void)tmp_conn.release_handle();
                return ok ? 1 : 0;
            };
        }
        return cfire_http_handler_vtable{
            hp, on_req, is_ws, dispatch_ws,
            [](void* ctx) { delete static_cast<H*>(ctx); }
        };
    }

    void reset() noexcept {
        if (handle_) cfire_http_server_destroy(std::exchange(handle_, nullptr));
    }

    cfire_http_server_t handle_{nullptr};
};

[[nodiscard]] inline auto make_tls_server(
    std::uint16_t port,
    std::string_view cert_file,
    std::string_view key_file,
    std::string_view host = "0.0.0.0"
) -> std::expected<HttpServer, cfire::Error> {
    auto ctx_res = cfire::tls::ServerContext::from_files(cert_file, key_file);
    if (!ctx_res) return std::unexpected(ctx_res.error());
    std::string_view bind_host = host.empty() ? std::string_view("0.0.0.0") : host;
    auto l = cfire::net::listen_tcp_addr(bind_host, port);
    if (!l) return std::unexpected(l.error());
    return HttpServer(std::move(*l), std::move(*ctx_res));
}

[[nodiscard]] inline auto make_tls_server_pem(
    std::uint16_t port,
    std::string_view cert_pem,
    std::string_view key_pem,
    std::string_view host = "0.0.0.0"
) -> std::expected<HttpServer, cfire::Error> {
    auto ctx_res = cfire::tls::ServerContext::from_pem(cert_pem, key_pem);
    if (!ctx_res) return std::unexpected(ctx_res.error());
    std::string_view bind_host = host.empty() ? std::string_view("0.0.0.0") : host;
    auto l = cfire::net::listen_tcp_addr(bind_host, port);
    if (!l) return std::unexpected(l.error());
    return HttpServer(std::move(*l), std::move(*ctx_res));
}

[[nodiscard]] inline auto make_server(
    std::uint16_t port = 0,
    const TlsConfig& tls = {},
    std::string_view host = "0.0.0.0"
) -> std::expected<HttpServer, cfire::Error> {
    if (!tls.cert_file.empty() || !tls.key_file.empty()) return make_tls_server(port, tls.cert_file, tls.key_file, host);
    if (!tls.cert_pem.empty() || !tls.key_pem.empty()) return make_tls_server_pem(port, tls.cert_pem, tls.key_pem, host);
    std::string_view bind_host = host.empty() ? std::string_view("0.0.0.0") : host;
    auto l = cfire::net::listen_tcp_addr(bind_host, port);
    if (!l) return std::unexpected(l.error());
    return HttpServer(std::move(*l));
}

template <typename Handler>
[[nodiscard]] inline auto serve_in_background(
    std::uint16_t port,
    Handler&& handler,
    const TlsConfig& tls = {},
    std::string_view host = "0.0.0.0"
) -> std::expected<HttpServer, cfire::Error> {
    auto srv = make_server(port, tls, host);
    if (!srv) return std::unexpected(srv.error());
    srv->serve_in_background(std::forward<Handler>(handler));
    return srv;
}

} // namespace cfire::http

#include "websocket.hpp"
