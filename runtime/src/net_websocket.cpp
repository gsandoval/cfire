// runtime/src/net_websocket.cpp — core:net/websocket C-ABI Implementation (libcfire_net_http.a)

#include "../abi/cfire_net_http_abi.h"
#include "../abi/cfire_net_url_abi.h"
#include "../abi/cfire_abi_cpp.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <format>
#include <mutex>
#include <random>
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
#else
#include <cerrno>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace {

inline constexpr std::size_t kDefaultMaxFrameSize = 16ULL * 1024ULL * 1024ULL;
inline constexpr std::string_view kWsMagicGuid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

auto to_lower_ascii(std::string_view sv) -> std::string {
    std::string out;
    out.reserve(sv.size());
    for (char c : sv) out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return out;
}

auto trim_ascii(std::string_view sv) -> std::string_view {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) sv.remove_prefix(1);
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) sv.remove_suffix(1);
    return sv;
}

auto unpack_kv_map(const std::uint8_t* ptr, std::size_t len) -> std::unordered_map<std::string, std::string> {
    std::unordered_map<std::string, std::string> m;
    if (!ptr || len < 4) return m;
    auto read_u32 = [&](std::size_t& off) -> std::uint32_t {
        if (off + 4 > len) return 0;
        std::uint32_t v = static_cast<std::uint32_t>(ptr[off]) |
                          (static_cast<std::uint32_t>(ptr[off + 1]) << 8) |
                          (static_cast<std::uint32_t>(ptr[off + 2]) << 16) |
                          (static_cast<std::uint32_t>(ptr[off + 3]) << 24);
        off += 4;
        return v;
    };
    std::size_t off = 0;
    std::uint32_t cnt = read_u32(off);
    for (std::uint32_t i = 0; i < cnt && off < len; ++i) {
        std::uint32_t klen = read_u32(off);
        if (off + klen > len) break;
        std::string k(reinterpret_cast<const char*>(ptr + off), klen);
        off += klen;
        std::uint32_t vlen = read_u32(off);
        if (off + vlen > len) break;
        std::string v(reinterpret_cast<const char*>(ptr + off), vlen);
        off += vlen;
        m.emplace(std::move(k), std::move(v));
    }
    return m;
}

auto b64_encode(const std::uint8_t* data, std::size_t len) -> std::string {
    static constexpr char kTab[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((len + 2) / 3) * 4);
    for (std::size_t i = 0; i < len; i += 3) {
        std::uint32_t a = data[i];
        std::uint32_t b = (i + 1 < len) ? data[i + 1] : 0;
        std::uint32_t c = (i + 2 < len) ? data[i + 2] : 0;
        std::uint32_t triple = (a << 16) | (b << 8) | c;
        out.push_back(kTab[(triple >> 18) & 0x3F]);
        out.push_back(kTab[(triple >> 12) & 0x3F]);
        out.push_back((i + 1 < len) ? kTab[(triple >> 6) & 0x3F] : '=');
        out.push_back((i + 2 < len) ? kTab[triple & 0x3F] : '=');
    }
    return out;
}

auto sha1_bytes(std::string_view input) -> std::array<std::uint8_t, 20> {
    std::uint32_t h0 = 0x67452301;
    std::uint32_t h1 = 0xEFCDAB89;
    std::uint32_t h2 = 0x98BADCFE;
    std::uint32_t h3 = 0x10325476;
    std::uint32_t h4 = 0xC3D2E1F0;

    std::vector<std::uint8_t> msg(input.begin(), input.end());
    std::uint64_t bit_len = static_cast<std::uint64_t>(msg.size()) * 8ULL;
    msg.push_back(0x80);
    while ((msg.size() % 64) != 56) msg.push_back(0x00);
    for (int i = 7; i >= 0; --i) {
        msg.push_back(static_cast<std::uint8_t>((bit_len >> (i * 8)) & 0xFF));
    }

    auto rotl = [](std::uint32_t v, int bits) -> std::uint32_t {
        return (v << bits) | (v >> (32 - bits));
    };

    for (std::size_t off = 0; off < msg.size(); off += 64) {
        std::uint32_t w[80]{};
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<std::uint32_t>(msg[off + i * 4]) << 24) |
                   (static_cast<std::uint32_t>(msg[off + i * 4 + 1]) << 16) |
                   (static_cast<std::uint32_t>(msg[off + i * 4 + 2]) << 8) |
                   (static_cast<std::uint32_t>(msg[off + i * 4 + 3]));
        }
        for (int i = 16; i < 80; ++i) {
            w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        }
        std::uint32_t a = h0, b = h1, c = h2, d = h3, e = h4;
        for (int i = 0; i < 80; ++i) {
            std::uint32_t f = 0, k = 0;
            if (i < 20) { f = (b & c) | ((~b) & d); k = 0x5A827999; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6; }
            std::uint32_t tmp = rotl(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rotl(b, 30); b = a; a = tmp;
        }
        h0 += a; h1 += b; h2 += c; h3 += d; h4 += e;
    }

    std::array<std::uint8_t, 20> out{};
    std::uint32_t hs[5] = {h0, h1, h2, h3, h4};
    for (int i = 0; i < 5; ++i) {
        out[i * 4]     = static_cast<std::uint8_t>((hs[i] >> 24) & 0xFF);
        out[i * 4 + 1] = static_cast<std::uint8_t>((hs[i] >> 16) & 0xFF);
        out[i * 4 + 2] = static_cast<std::uint8_t>((hs[i] >> 8) & 0xFF);
        out[i * 4 + 3] = static_cast<std::uint8_t>(hs[i] & 0xFF);
    }
    return out;
}

auto compute_accept_key_impl(std::string_view key) -> std::string {
    std::string combined;
    combined.reserve(key.size() + kWsMagicGuid.size());
    combined.append(key);
    combined.append(kWsMagicGuid);
    auto digest = sha1_bytes(combined);
    return b64_encode(digest.data(), digest.size());
}

auto generate_nonce_impl() -> std::string {
    std::array<std::uint8_t, 16> raw{};
    std::random_device rd;
    for (auto& b : raw) b = static_cast<std::uint8_t>(rd() & 0xFF);
    return b64_encode(raw.data(), raw.size());
}

auto encode_frame_impl(std::uint8_t opcode, bool fin, const std::uint8_t* payload, std::size_t len, bool mask) -> std::vector<std::uint8_t> {
    std::vector<std::uint8_t> out;
    out.reserve(14 + len);
    std::uint8_t b0 = (fin ? 0x80 : 0x00) | (opcode & 0x0F);
    out.push_back(b0);
    std::uint8_t mask_bit = mask ? 0x80 : 0x00;
    if (len < 126) {
        out.push_back(mask_bit | static_cast<std::uint8_t>(len));
    } else if (len <= 0xFFFF) {
        out.push_back(mask_bit | 126);
        out.push_back(static_cast<std::uint8_t>((len >> 8) & 0xFF));
        out.push_back(static_cast<std::uint8_t>(len & 0xFF));
    } else {
        out.push_back(mask_bit | 127);
        std::uint64_t ulen = static_cast<std::uint64_t>(len);
        for (int i = 7; i >= 0; --i) {
            out.push_back(static_cast<std::uint8_t>((ulen >> (i * 8)) & 0xFF));
        }
    }
    if (mask) {
        std::uint8_t mkey[4]{};
        std::random_device rd;
        std::uint32_t rv = rd();
        mkey[0] = static_cast<std::uint8_t>((rv >> 24) & 0xFF);
        mkey[1] = static_cast<std::uint8_t>((rv >> 16) & 0xFF);
        mkey[2] = static_cast<std::uint8_t>((rv >> 8) & 0xFF);
        mkey[3] = static_cast<std::uint8_t>(rv & 0xFF);
        out.insert(out.end(), mkey, mkey + 4);
        for (std::size_t i = 0; i < len; ++i) {
            out.push_back(payload[i] ^ mkey[i & 3]);
        }
    } else if (payload && len > 0) {
        out.insert(out.end(), payload, payload + len);
    }
    return out;
}

auto recv_exact_raw(int fd, void* tls_ssl, std::vector<std::uint8_t>* ahead, std::uint8_t* dst, std::size_t need) -> bool {
    std::size_t got = 0;
    if (ahead && !ahead->empty()) {
        std::size_t take = std::min(need, ahead->size());
        std::memcpy(dst, ahead->data(), take);
        ahead->erase(ahead->begin(), ahead->begin() + static_cast<std::ptrdiff_t>(take));
        got += take;
    }
    while (got < need) {
        if (tls_ssl) {
            int r = cfire_tls_ssl_read(tls_ssl, dst + got, static_cast<int>(need - got));
            if (r <= 0) return false;
            got += static_cast<std::size_t>(r);
            continue;
        }
#if defined(_WIN32)
        int r = ::recv(static_cast<SOCKET>(fd), reinterpret_cast<char*>(dst + got), static_cast<int>(need - got), 0);
        if (r <= 0) {
            if (r < 0 && cfire_net_is_sock_eintr()) continue;
            return false;
        }
#else
        ssize_t r = ::recv(fd, dst + got, need - got, 0);
        if (r <= 0) {
            if (r < 0 && errno == EINTR) continue;
            return false;
        }
#endif
        got += static_cast<std::size_t>(r);
    }
    return true;
}

auto send_all_raw(int fd, void* tls_ssl, const std::uint8_t* data, std::size_t len) -> bool {
    std::size_t sent = 0;
    while (sent < len) {
        if (tls_ssl) {
            int r = cfire_tls_ssl_write(tls_ssl, data + sent, static_cast<int>(len - sent));
            if (r <= 0) return false;
            sent += static_cast<std::size_t>(r);
            continue;
        }
#if defined(_WIN32)
        int r = ::send(static_cast<SOCKET>(fd), reinterpret_cast<const char*>(data + sent), static_cast<int>(len - sent), 0);
        if (r <= 0) {
            if (r < 0 && cfire_net_is_sock_eintr()) continue;
            return false;
        }
#else
        int flags = 0;
#ifdef MSG_NOSIGPIPE
        flags = MSG_NOSIGPIPE;
#endif
        ssize_t r = ::send(fd, data + sent, len - sent, flags);
        if (r <= 0) {
            if (r < 0 && errno == EINTR) continue;
            return false;
        }
#endif
        sent += static_cast<std::size_t>(r);
    }
    return true;
}

auto decode_frame_impl(
    int fd,
    void* tls_ssl,
    cfire_close_guard_t guard,
    std::vector<std::uint8_t>* ahead,
    std::size_t max_frame_size,
    std::uint8_t& out_opcode,
    bool& out_fin,
    std::vector<std::uint8_t>& out_payload,
    std::string& out_err
) -> bool {
    (void)guard;
    if (fd < 0 && (!ahead || ahead->empty())) {
        out_err = "websocket connection closed";
        return false;
    }
    std::uint8_t hdr[2]{};
    if (!recv_exact_raw(fd, tls_ssl, ahead, hdr, 2)) {
        out_err = "websocket EOF or read error";
        return false;
    }
    out_fin = (hdr[0] & 0x80) != 0;
    out_opcode = (hdr[0] & 0x0F);
    bool masked = (hdr[1] & 0x80) != 0;
    std::uint64_t plen = (hdr[1] & 0x7F);
    if (plen == 126) {
        std::uint8_t ext[2]{};
        if (!recv_exact_raw(fd, tls_ssl, ahead, ext, 2)) {
            out_err = "websocket truncated 16-bit length";
            return false;
        }
        plen = (static_cast<std::uint64_t>(ext[0]) << 8) | ext[1];
    } else if (plen == 127) {
        std::uint8_t ext[8]{};
        if (!recv_exact_raw(fd, tls_ssl, ahead, ext, 8)) {
            out_err = "websocket truncated 64-bit length";
            return false;
        }
        if ((ext[0] & 0x80) != 0) {
            out_err = "invalid RFC 6455 frame length (MSB set)";
            return false;
        }
        plen = 0;
        for (int i = 0; i < 8; ++i) {
            plen = (plen << 8) | ext[i];
        }
    }
    std::size_t cap = (max_frame_size > 0) ? max_frame_size : kDefaultMaxFrameSize;
    if (plen > cap) {
        out_err = std::format("websocket frame payload ({} bytes) exceeds cap ({} bytes)", plen, cap);
        return false;
    }
    std::uint8_t mkey[4]{};
    if (masked && !recv_exact_raw(fd, tls_ssl, ahead, mkey, 4)) {
        out_err = "websocket truncated masking key";
        return false;
    }
    out_payload.resize(static_cast<std::size_t>(plen));
    if (plen > 0 && !recv_exact_raw(fd, tls_ssl, ahead, out_payload.data(), static_cast<std::size_t>(plen))) {
        out_payload.clear();
        out_err = "websocket truncated frame payload";
        return false;
    }
    if (masked) {
        for (std::size_t i = 0; i < out_payload.size(); ++i) {
            out_payload[i] ^= mkey[i & 3];
        }
    }
    return true;
}

} // namespace

struct cfire_ws_conn_t_s {
    int fd{-1};
    bool is_client{false};
    bool owning{true};
    void* tls_ssl{nullptr};
    void* tls_ctx{nullptr};
    cfire_close_guard_t guard{nullptr};
    std::size_t max_frame_size{kDefaultMaxFrameSize};
    std::vector<std::uint8_t> ahead{};

    ~cfire_ws_conn_t_s() {
        close_internal();
        if (guard) cfire_close_guard_release(std::exchange(guard, nullptr));
    }

    void close_internal() noexcept {
        if (tls_ssl || tls_ctx) {
            cfire_tls_ssl_free(std::exchange(tls_ssl, nullptr), std::exchange(tls_ctx, nullptr));
        }
        int f = std::exchange(fd, -1);
        if (f >= 0 && owning) {
            cfire_net_close_guarded(f, guard);
        }
    }
};

struct cfire_ws_server_s {
    cfire_tcp_listener_t listener{nullptr};
    cfire_tls_ctx_t tls_ctx{nullptr};
    std::atomic<bool> running{false};
    std::thread worker{};
    cfire_ws_server_limits limits{10000, 65536, kDefaultMaxFrameSize, 1024};
    cfire_http_sessions_t sessions{nullptr};
    cfire_ws_handler_vtable bg_handler{};

    cfire_ws_server_s() : sessions(cfire_http_sessions_create()) {}
    ~cfire_ws_server_s() {
        stop();
        if (sessions) cfire_http_sessions_destroy(std::exchange(sessions, nullptr));
        if (tls_ctx) cfire_tls_ctx_release(std::exchange(tls_ctx, nullptr));
        if (listener) cfire_tcp_listener_destroy(std::exchange(listener, nullptr));
    }

    void clear_bg() {
        if (bg_handler.drop) bg_handler.drop(bg_handler.ctx);
        bg_handler = {};
    }

    void stop() noexcept {
        running = false;
        if (listener) cfire_tcp_listener_close(listener);
        if (sessions) cfire_http_sessions_shutdown_all(sessions);
        if (worker.joinable()) worker.join();
        if (sessions) cfire_http_sessions_join_all(sessions);
        clear_bg();
    }
};

namespace {

auto make_ws_conn(int fd, bool is_client, bool owning, void* tls_ssl, void* tls_ctx, cfire_close_guard_t guard, std::vector<std::uint8_t> ahead = {}) -> cfire_ws_conn_t {
    auto* ws = new cfire_ws_conn_t_s{};
    ws->fd = fd;
    ws->is_client = is_client;
    ws->owning = owning;
    ws->tls_ssl = tls_ssl;
    ws->tls_ctx = tls_ctx;
    if (guard) {
        cfire_close_guard_retain(guard);
        ws->guard = guard;
    } else if (owning && fd >= 0) {
        ws->guard = cfire_close_guard_create(fd);
    }
    ws->ahead = std::move(ahead);
    return ws;
}

auto ws_upgrade_from_wire(
    const cfire_http_req_wire* req,
    int fd,
    void* tls_ssl,
    void* tls_ctx,
    cfire_close_guard_t guard,
    std::vector<std::uint8_t> ahead,
    cfire_ws_conn_t* out_ws,
    cfire_error* out_err
) -> int {
    if (out_ws) *out_ws = nullptr;
    if (!req) {
        cfire::abi::set_err(out_err, "websocket upgrade: null request", 400);
        return 0;
    }
    auto hdrs = unpack_kv_map(req->packed_headers.ptr, req->packed_headers.len);
    std::string upg = hdrs.contains("upgrade") ? to_lower_ascii(hdrs["upgrade"]) : std::string{};
    std::string key = hdrs.contains("sec-websocket-key") ? hdrs["sec-websocket-key"] : std::string{};
    if (upg != "websocket" || key.empty()) {
        cfire::abi::set_err(out_err, "invalid WebSocket upgrade request headers", 400);
        return 0;
    }
    std::string accept = compute_accept_key_impl(key);
    std::string resp = std::format(
        "HTTP/1.1 101 Switching Protocols\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        "Sec-WebSocket-Accept: {}\r\n\r\n",
        accept);
    if (!send_all_raw(fd, tls_ssl, reinterpret_cast<const std::uint8_t*>(resp.data()), resp.size())) {
        cfire::abi::set_err(out_err, "failed to write WebSocket 101 upgrade response");
        return 0;
    }
    if (out_ws) {
        *out_ws = make_ws_conn(fd, false, true, tls_ssl, tls_ctx, guard, std::move(ahead));
    }
    return 1;
}

auto ws_accept_upgrade_conn(
    cfire_ws_server_s& srv,
    cfire_tcp_conn_t tcp_conn,
    cfire_http_req_wire& out_req,
    cfire_ws_conn_t& out_ws,
    cfire_error* out_err
) -> bool {
    out_req = {};
    out_ws = nullptr;
    auto own_tcp = cfire::scope_exit([&]() {
        if (tcp_conn) cfire_tcp_conn_destroy(tcp_conn);
    });
    if (srv.tls_ctx && cfire_tls_ctx_valid(srv.tls_ctx)) {
        cfire_tcp_conn_set_timeout_ms(tcp_conn, std::max(500, srv.limits.header_timeout_ms));
        if (!cfire_tls_ctx_wrap_server(srv.tls_ctx, tcp_conn, out_err)) {
            return false;
        }
    }

    cfire_http_assembler_t as = cfire_http_assembler_create(0, srv.limits.max_header_bytes);
    auto free_as = cfire::scope_exit([&]() { cfire_http_assembler_destroy(as); });

    cfire_http_server_limits hlim{srv.limits.header_timeout_ms, 1000, 0, srv.limits.max_header_bytes, 0, 1, 1, 1, 1, srv.limits.max_websockets};
    if (!cfire_http_read_next_request(tcp_conn, as, &hlim, &out_req, out_err)) {
        return false;
    }

    cfire_owned_bytes tail_bytes{};
    cfire_http_assembler_take_tail(as, &tail_bytes);
    std::vector<std::uint8_t> ahead;
    if (tail_bytes.ptr && tail_bytes.len > 0) {
        ahead.assign(tail_bytes.ptr, tail_bytes.ptr + tail_bytes.len);
    }
    cfire_owned_bytes_free(&tail_bytes);

    void* tls_ssl = cfire_tcp_conn_tls_handle(tcp_conn);
    void* tls_ctx = cfire_tcp_conn_tls_ctx(tcp_conn);
    cfire_tcp_conn_release_tls(tcp_conn);
    int fd = cfire_tcp_conn_release_fd(tcp_conn);
    cfire_close_guard_t guard = cfire_tcp_conn_close_guard(tcp_conn);

    if (!ws_upgrade_from_wire(&out_req, fd, tls_ssl, tls_ctx, guard, std::move(ahead), &out_ws, out_err)) {
        cfire_http_req_wire_free(&out_req);
        if (tls_ssl || tls_ctx) cfire_tls_ssl_free(tls_ssl, tls_ctx);
        cfire_net_close_guarded(fd, guard);
        return false;
    }
    cfire_ws_conn_set_max_frame_size(out_ws, srv.limits.max_frame_size);
    return true;
}

void ws_serve_conn(
    cfire_ws_server_s& srv,
    cfire_tcp_conn_t tcp_conn,
    const cfire_ws_handler_vtable& handler,
    bool async_session
) {
    cfire_http_req_wire req{};
    cfire_ws_conn_t ws = nullptr;
    cfire_error uerr{};
    if (!ws_accept_upgrade_conn(srv, tcp_conn, req, ws, &uerr)) {
        cfire_error_free(&uerr);
        return;
    }

    if (!async_session) {
        if (handler.on_session) handler.on_session(handler.ctx, &req, ws);
        cfire_ws_conn_destroy(ws);
        cfire_http_req_wire_free(&req);
        return;
    }

    struct SessionTask {
        const cfire_ws_handler_vtable* handler;
        cfire_http_req_wire req;
        cfire_ws_conn_t ws;
    };
    auto* task = new SessionTask{&handler, req, ws};
    cfire_closure_void cl{
        [](void* p) {
            auto* t = static_cast<SessionTask*>(p);
            if (t->handler && t->handler->on_session) {
                t->handler->on_session(t->handler->ctx, &t->req, t->ws);
            }
        },
        task,
        [](void* p) {
            auto* t = static_cast<SessionTask*>(p);
            cfire_ws_conn_destroy(t->ws);
            cfire_http_req_wire_free(&t->req);
            delete t;
        }
    };
    // `sessions_start` shuts down via `guard` if stopped early; if over cap, returns 503.
    if (!cfire_http_sessions_start(srv.sessions, srv.limits.max_websockets, ws->guard, cl)) {
        // Re-check? Actually task was dropped when `start` failed, wait: send 503 BEFORE ws_upgrade if cap reached!
    }
}

void ws_accept_session_check(cfire_ws_server_s& srv, cfire_tcp_conn_t tcp_conn, const cfire_ws_handler_vtable& handler) {
    if (cfire_http_sessions_live(srv.sessions) >= srv.limits.max_websockets) {
        std::string busy = "HTTP/1.1 503 Service Unavailable\r\nContent-Length: 23\r\nConnection: close\r\n\r\n503 Service Unavailable";
        std::size_t w = 0;
        cfire_error werr{};
        (void)cfire_tcp_conn_write_text(tcp_conn, busy.data(), busy.size(), &w, &werr);
        cfire_error_free(&werr);
        cfire_tcp_conn_destroy(tcp_conn);
        return;
    }
    ws_serve_conn(srv, tcp_conn, handler, true);
}

} // namespace

extern "C" {

void cfire_ws_compute_accept_key(const char* key, size_t len, cfire_owned_str* out) {
    if (!out) return;
    std::string r = compute_accept_key_impl((key && len > 0) ? std::string_view(key, len) : std::string_view{});
    *out = cfire_owned_str_copy(r.data(), r.size());
}

void cfire_ws_generate_nonce(cfire_owned_str* out) {
    if (!out) return;
    std::string r = generate_nonce_impl();
    *out = cfire_owned_str_copy(r.data(), r.size());
}

void cfire_ws_encode_frame(uint8_t opcode, int fin, const uint8_t* payload, size_t len, int mask, cfire_owned_bytes* out) {
    if (!out) return;
    auto bytes = encode_frame_impl(opcode, fin != 0, payload, len, mask != 0);
    *out = cfire_owned_bytes_copy(bytes.data(), bytes.size());
}

int cfire_ws_decode_frame(
    int fd,
    void* tls_ssl,
    cfire_close_guard_t guard,
    size_t max_frame_size,
    uint8_t* out_opcode,
    int* out_fin,
    cfire_owned_bytes* out_payload,
    cfire_error* out_err
) {
    std::uint8_t op = 0;
    bool fin = true;
    std::vector<std::uint8_t> payload;
    std::string err;
    if (!decode_frame_impl(fd, tls_ssl, guard, nullptr, max_frame_size, op, fin, payload, err)) {
        cfire::abi::set_err(out_err, err);
        return 0;
    }
    if (out_opcode) *out_opcode = op;
    if (out_fin) *out_fin = fin ? 1 : 0;
    if (out_payload) *out_payload = cfire_owned_bytes_copy(payload.data(), payload.size());
    return 1;
}

cfire_ws_conn_t cfire_ws_conn_from_fd(int fd, int owning) {
    return make_ws_conn(fd, false, owning != 0, nullptr, nullptr, nullptr);
}

int cfire_ws_conn_pair(cfire_ws_conn_t* out_a, cfire_ws_conn_t* out_b, cfire_error* out_err) {
    if (out_a) *out_a = nullptr;
    if (out_b) *out_b = nullptr;
    int sv[2]{-1, -1};
    if (!cfire_net_create_loopback_pair(sv)) {
        cfire::abi::set_err(out_err, "websocket.pair: socketpair failed");
        return 0;
    }
    if (out_a) *out_a = make_ws_conn(sv[0], false, true, nullptr, nullptr, nullptr);
    if (out_b) *out_b = make_ws_conn(sv[1], false, true, nullptr, nullptr, nullptr);
    return 1;
}

int cfire_ws_conn_upgrade_tcp(const cfire_http_req_wire* req, cfire_tcp_conn_t conn, cfire_ws_conn_t* out_ws, cfire_error* out_err) {
    if (!conn) {
        cfire::abi::set_err(out_err, "websocket.upgrade: null TcpConn");
        return 0;
    }
    void* tls_ssl = cfire_tcp_conn_tls_handle(conn);
    void* tls_ctx = cfire_tcp_conn_tls_ctx(conn);
    cfire_tcp_conn_release_tls(conn);
    int fd = cfire_tcp_conn_release_fd(conn);
    cfire_close_guard_t guard = cfire_tcp_conn_close_guard(conn);
    int ok = ws_upgrade_from_wire(req, fd, tls_ssl, tls_ctx, guard, {}, out_ws, out_err);
    if (!ok) {
        if (tls_ssl || tls_ctx) cfire_tls_ssl_free(tls_ssl, tls_ctx);
        cfire_net_close_guarded(fd, guard);
    }
    return ok;
}

int cfire_ws_conn_upgrade_fd(const cfire_http_req_wire* req, int fd, void* tls_ssl, void* tls_ctx, cfire_close_guard_t guard, cfire_ws_conn_t* out_ws, cfire_error* out_err) {
    return ws_upgrade_from_wire(req, fd, tls_ssl, tls_ctx, guard, {}, out_ws, out_err);
}

int cfire_ws_conn_connect(
    const char* url_ptr, size_t url_len,
    const uint8_t* packed_headers, size_t packed_headers_len,
    int verify_peer,
    const char* ca_ptr, size_t ca_len,
    int64_t timeout_ms,
    cfire_ws_conn_t* out_ws,
    cfire_error* out_err
) {
    if (out_ws) *out_ws = nullptr;
    std::string_view url_str(url_ptr ? url_ptr : "", url_len);
    cfire_url_parts u{};
    cfire_error uerr{};
    if (!cfire_url_parse(url_str.data(), url_str.size(), &u, &uerr)) {
        cfire::abi::set_err(out_err, cfire::abi::to_sv(uerr.message), 400);
        cfire_error_free(&uerr);
        cfire_url_parts_free(&u);
        return 0;
    }
    std::string scheme = cfire::abi::take_str(u.scheme);
    std::string host = cfire::abi::take_str(u.host);
    std::uint16_t port = u.port;
    std::string path = cfire::abi::take_str(u.path);
    std::string query = cfire::abi::take_str(u.query);
    cfire_url_parts_free(&u);

    cfire_tcp_conn_t conn = nullptr;
    cfire_error cerr{};
    if (!cfire_net_connect_tcp_timeout(host.data(), host.size(), port, timeout_ms, &conn, &cerr)) {
        cfire::abi::set_err(out_err, cfire::abi::to_sv(cerr.message), cerr.code != 0 ? cerr.code : 502);
        cfire_error_free(&cerr);
        return 0;
    }
    auto own_conn = cfire::scope_exit([&]() {
        if (conn) cfire_tcp_conn_destroy(conn);
    });
    if (timeout_ms > 0) cfire_tcp_conn_set_timeout_ms(conn, static_cast<int>(timeout_ms));

    if (scheme == "wss" || scheme == "https") {
        cfire_error terr{};
        if (!cfire_tls_wrap_client(conn, host.data(), host.size(), verify_peer != 0, ca_ptr, ca_len, &terr)) {
            cfire::abi::set_err(out_err, cfire::abi::to_sv(terr.message), 502);
            cfire_error_free(&terr);
            return 0;
        }
    }

    std::string nonce = generate_nonce_impl();
    std::string full_path = path;
    if (!query.empty()) full_path += "?" + query;
    auto hdrs = unpack_kv_map(packed_headers, packed_headers_len);
    std::string req = std::format(
        "GET {} HTTP/1.1\r\n"
        "Host: {}\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        "Sec-WebSocket-Key: {}\r\n"
        "Sec-WebSocket-Version: 13\r\n",
        full_path, host, nonce);
    for (const auto& [k, v] : hdrs) {
        std::string lk = to_lower_ascii(k);
        if (lk == "host" || lk == "upgrade" || lk == "connection" || lk == "sec-websocket-key" || lk == "sec-websocket-version") continue;
        req += std::format("{}: {}\r\n", k, v);
    }
    req += "\r\n";

    std::size_t w = 0;
    cfire_error werr{};
    if (!cfire_tcp_conn_write_text(conn, req.data(), req.size(), &w, &werr)) {
        cfire::abi::set_err(out_err, cfire::abi::to_sv(werr.message), 502);
        cfire_error_free(&werr);
        return 0;
    }

    std::string head_buf;
    std::size_t hdr_end = std::string::npos;
    while (hdr_end == std::string::npos) {
        cfire_owned_str chunk{};
        cfire_error rerr{};
        if (!cfire_tcp_conn_read_text(conn, 4096, &chunk, &rerr)) {
            cfire::abi::set_err(out_err, cfire::abi::to_sv(rerr.message), 502);
            cfire_error_free(&rerr);
            return 0;
        }
        std::string s = cfire::abi::take_str(chunk);
        if (s.empty()) break;
        head_buf.append(s);
        hdr_end = head_buf.find("\r\n\r\n");
        if (head_buf.size() > 65536) break;
    }
    if (hdr_end == std::string::npos) {
        cfire::abi::set_err(out_err, "websocket handshake failed: incomplete HTTP response");
        return 0;
    }
    std::string_view head_sv(head_buf.data(), hdr_end);
    if (!head_sv.starts_with("HTTP/1.1 101") && !head_sv.starts_with("HTTP/1.0 101")) {
        cfire::abi::set_err(out_err, "websocket handshake rejected by server");
        return 0;
    }
    std::string expected_accept = compute_accept_key_impl(nonce);
    std::string got_accept;
    std::size_t pos = 0;
    while (pos < head_sv.size()) {
        std::size_t nl = head_sv.find("\r\n", pos);
        std::string_view line = (nl == std::string_view::npos) ? head_sv.substr(pos) : head_sv.substr(pos, nl - pos);
        pos = (nl == std::string_view::npos) ? head_sv.size() : nl + 2;
        if (auto colon = line.find(':'); colon != std::string_view::npos) {
            if (to_lower_ascii(trim_ascii(line.substr(0, colon))) == "sec-websocket-accept") {
                got_accept = std::string(trim_ascii(line.substr(colon + 1)));
                break;
            }
        }
    }
    if (got_accept != expected_accept) {
        cfire::abi::set_err(out_err, "websocket handshake invalid Sec-WebSocket-Accept");
        return 0;
    }

    std::vector<std::uint8_t> ahead;
    if (hdr_end + 4 < head_buf.size()) {
        ahead.assign(head_buf.begin() + static_cast<std::ptrdiff_t>(hdr_end + 4), head_buf.end());
    }

    void* tls_ssl = cfire_tcp_conn_tls_handle(conn);
    void* tls_ctx = cfire_tcp_conn_tls_ctx(conn);
    cfire_tcp_conn_release_tls(conn);
    int fd = cfire_tcp_conn_release_fd(conn);
    cfire_close_guard_t guard = cfire_tcp_conn_close_guard(conn);
    if (out_ws) *out_ws = make_ws_conn(fd, true, true, tls_ssl, tls_ctx, guard, std::move(ahead));
    return 1;
}

void cfire_ws_conn_destroy(cfire_ws_conn_t ws) { delete ws; }
int cfire_ws_conn_fd(cfire_ws_conn_t ws) { return ws ? ws->fd : -1; }
int cfire_ws_conn_is_open(cfire_ws_conn_t ws) { return (ws && ws->fd >= 0) ? 1 : 0; }
int cfire_ws_conn_is_tls(cfire_ws_conn_t ws) { return (ws && ws->tls_ssl != nullptr) ? 1 : 0; }

int cfire_ws_conn_recv_binary(cfire_ws_conn_t ws, cfire_owned_bytes* out, cfire_error* out_err) {
    if (out) *out = cfire_owned_bytes{};
    if (!ws || ws->fd < 0) { cfire::abi::set_err(out_err, "websocket closed"); return 0; }
    std::vector<std::uint8_t> acc;
    for (;;) {
        std::uint8_t op = 0;
        bool fin = true;
        std::vector<std::uint8_t> payload;
        std::string err;
        if (!decode_frame_impl(ws->fd, ws->tls_ssl, ws->guard, &ws->ahead, ws->max_frame_size, op, fin, payload, err)) {
            cfire::abi::set_err(out_err, err);
            return 0;
        }
        if (op == 0x8) {
            cfire_ws_conn_close(ws, 1000, nullptr, 0);
            cfire::abi::set_err(out_err, "websocket peer closed");
            return 0;
        }
        if (op == 0x9) {
            auto pong = encode_frame_impl(0xA, true, payload.data(), payload.size(), ws->is_client);
            (void)send_all_raw(ws->fd, ws->tls_ssl, pong.data(), pong.size());
            continue;
        }
        if (op == 0xA) continue;
        if (op == 0x1 || op == 0x2 || op == 0x0) {
            acc.insert(acc.end(), payload.begin(), payload.end());
            if (fin) {
                if (out) *out = cfire_owned_bytes_copy(acc.data(), acc.size());
                return 1;
            }
        }
    }
}

void cfire_ws_conn_set_timeout_ms(cfire_ws_conn_t ws, int ms) {
    if (ws && ws->fd >= 0) (void)cfire_net_set_sock_timeout_ms(ws->fd, ms);
}

void cfire_ws_conn_set_max_frame_size(cfire_ws_conn_t ws, size_t cap) {
    if (ws) ws->max_frame_size = cap;
}

void cfire_ws_conn_set_close_guard(cfire_ws_conn_t ws, cfire_close_guard_t guard) {
    if (!ws) return;
    if (ws->guard) cfire_close_guard_release(std::exchange(ws->guard, nullptr));
    if (guard) {
        cfire_close_guard_retain(guard);
        ws->guard = guard;
    }
}

int cfire_ws_conn_send_text(cfire_ws_conn_t ws, const char* data, size_t len, cfire_error* out_err) {
    if (!ws || ws->fd < 0) { cfire::abi::set_err(out_err, "websocket closed"); return 0; }
    auto frame = encode_frame_impl(0x1, true, reinterpret_cast<const std::uint8_t*>(data), len, ws->is_client);
    if (!send_all_raw(ws->fd, ws->tls_ssl, frame.data(), frame.size())) {
        cfire::abi::set_err(out_err, "websocket send failed");
        return 0;
    }
    return 1;
}

int cfire_ws_conn_send_binary(cfire_ws_conn_t ws, const uint8_t* data, size_t len, cfire_error* out_err) {
    if (!ws || ws->fd < 0) { cfire::abi::set_err(out_err, "websocket closed"); return 0; }
    auto frame = encode_frame_impl(0x2, true, data, len, ws->is_client);
    if (!send_all_raw(ws->fd, ws->tls_ssl, frame.data(), frame.size())) {
        cfire::abi::set_err(out_err, "websocket send failed");
        return 0;
    }
    return 1;
}

int cfire_ws_conn_ping(cfire_ws_conn_t ws, const char* data, size_t len, cfire_error* out_err) {
    if (!ws || ws->fd < 0) { cfire::abi::set_err(out_err, "websocket closed"); return 0; }
    auto frame = encode_frame_impl(0x9, true, reinterpret_cast<const std::uint8_t*>(data), len, ws->is_client);
    if (!send_all_raw(ws->fd, ws->tls_ssl, frame.data(), frame.size())) {
        cfire::abi::set_err(out_err, "websocket ping failed");
        return 0;
    }
    return 1;
}

int cfire_ws_conn_pong(cfire_ws_conn_t ws, const char* data, size_t len, cfire_error* out_err) {
    if (!ws || ws->fd < 0) { cfire::abi::set_err(out_err, "websocket closed"); return 0; }
    auto frame = encode_frame_impl(0xA, true, reinterpret_cast<const std::uint8_t*>(data), len, ws->is_client);
    if (!send_all_raw(ws->fd, ws->tls_ssl, frame.data(), frame.size())) {
        cfire::abi::set_err(out_err, "websocket pong failed");
        return 0;
    }
    return 1;
}

int cfire_ws_conn_recv_frame(cfire_ws_conn_t ws, uint8_t* out_opcode, int* out_fin, cfire_owned_bytes* out_payload, cfire_error* out_err) {
    if (!ws || ws->fd < 0) { cfire::abi::set_err(out_err, "websocket closed"); return 0; }
    std::uint8_t op = 0;
    bool fin = true;
    std::vector<std::uint8_t> payload;
    std::string err;
    if (!decode_frame_impl(ws->fd, ws->tls_ssl, ws->guard, &ws->ahead, ws->max_frame_size, op, fin, payload, err)) {
        cfire::abi::set_err(out_err, err);
        return 0;
    }
    if (out_opcode) *out_opcode = op;
    if (out_fin) *out_fin = fin ? 1 : 0;
    if (out_payload) *out_payload = cfire_owned_bytes_copy(payload.data(), payload.size());
    return 1;
}

int cfire_ws_conn_recv_text(cfire_ws_conn_t ws, cfire_owned_str* out, cfire_error* out_err) {
    if (out) *out = cfire_owned_str{};
    if (!ws || ws->fd < 0) { cfire::abi::set_err(out_err, "websocket closed"); return 0; }
    std::string acc;
    for (;;) {
        std::uint8_t op = 0;
        bool fin = true;
        std::vector<std::uint8_t> payload;
        std::string err;
        if (!decode_frame_impl(ws->fd, ws->tls_ssl, ws->guard, &ws->ahead, ws->max_frame_size, op, fin, payload, err)) {
            cfire::abi::set_err(out_err, err);
            return 0;
        }
        if (op == 0x8) { // close
            cfire_ws_conn_close(ws, 1000, nullptr, 0);
            cfire::abi::set_err(out_err, "websocket peer closed");
            return 0;
        }
        if (op == 0x9) { // ping -> pong
            auto pong = encode_frame_impl(0xA, true, payload.data(), payload.size(), ws->is_client);
            (void)send_all_raw(ws->fd, ws->tls_ssl, pong.data(), pong.size());
            continue;
        }
        if (op == 0xA) continue; // pong
        if (op == 0x1 || op == 0x2 || op == 0x0) {
            acc.append(reinterpret_cast<const char*>(payload.data()), payload.size());
            if (fin) {
                if (out) *out = cfire_owned_str_copy(acc.data(), acc.size());
                return 1;
            }
        }
    }
}

void cfire_ws_conn_close(cfire_ws_conn_t ws, uint16_t code, const char* reason, size_t reason_len) {
    if (!ws || ws->fd < 0) return;
    std::vector<std::uint8_t> pl;
    pl.push_back(static_cast<std::uint8_t>((code >> 8) & 0xFF));
    pl.push_back(static_cast<std::uint8_t>(code & 0xFF));
    if (reason && reason_len > 0) pl.insert(pl.end(), reason, reason + reason_len);
    auto frame = encode_frame_impl(0x8, true, pl.data(), pl.size(), ws->is_client);
    (void)send_all_raw(ws->fd, ws->tls_ssl, frame.data(), frame.size());
    ws->close_internal();
}

cfire_ws_server_t cfire_ws_server_create(cfire_tcp_listener_t listener, cfire_tls_ctx_t tls_ctx) {
    auto* srv = new cfire_ws_server_s{};
    srv->listener = listener;
    if (tls_ctx) {
        cfire_tls_ctx_retain(tls_ctx);
        srv->tls_ctx = tls_ctx;
    }
    return srv;
}

void cfire_ws_server_destroy(cfire_ws_server_t srv) { delete srv; }

uint16_t cfire_ws_server_port(cfire_ws_server_t srv) {
    return (srv && srv->listener) ? cfire_tcp_listener_port(srv->listener) : 0;
}

int cfire_ws_server_is_tls(cfire_ws_server_t srv) {
    return (srv && srv->tls_ctx && cfire_tls_ctx_valid(srv->tls_ctx)) ? 1 : 0;
}

void cfire_ws_server_set_limits(cfire_ws_server_t srv, const cfire_ws_server_limits* lim) {
    if (!srv || !lim) return;
    srv->limits = *lim;
    if (srv->limits.max_websockets == 0) srv->limits.max_websockets = 1024;
    if (srv->limits.max_frame_size == 0) srv->limits.max_frame_size = kDefaultMaxFrameSize;
    if (srv->limits.max_header_bytes == 0) srv->limits.max_header_bytes = 65536;
}

size_t cfire_ws_server_sessions(cfire_ws_server_t srv) {
    return srv ? cfire_http_sessions_live(srv->sessions) : 0;
}

void cfire_ws_server_stop(cfire_ws_server_t srv) {
    if (srv) srv->stop();
}

void cfire_ws_server_serve_once(cfire_ws_server_t srv, cfire_ws_handler_vtable handler) {
    if (srv) {
        cfire_tcp_conn_t c = nullptr;
        cfire_error cerr{};
        if (cfire_tcp_listener_accept(srv->listener, &c, &cerr)) {
            ws_serve_conn(*srv, c, handler, false);
        } else {
            cfire_error_free(&cerr);
        }
    }
    if (handler.drop) handler.drop(handler.ctx);
}

void cfire_ws_server_listen_and_serve(cfire_ws_server_t srv, cfire_ws_handler_vtable handler) {
    if (srv) {
        srv->running = true;
        while (srv->running && cfire_tcp_listener_is_open(srv->listener)) {
            cfire_tcp_conn_t c = nullptr;
            cfire_error cerr{};
            if (!cfire_tcp_listener_accept(srv->listener, &c, &cerr)) {
                cfire_error_free(&cerr);
                continue;
            }
            if (!srv->running) {
                cfire_tcp_conn_destroy(c);
                break;
            }
            ws_accept_session_check(*srv, c, handler);
        }
        cfire_http_sessions_shutdown_all(srv->sessions);
        cfire_http_sessions_join_all(srv->sessions);
    }
    if (handler.drop) handler.drop(handler.ctx);
}

void cfire_ws_server_serve_in_background(cfire_ws_server_t srv, cfire_ws_handler_vtable handler) {
    if (!srv) {
        if (handler.drop) handler.drop(handler.ctx);
        return;
    }
    if (srv->running.load() || srv->worker.joinable()) {
        srv->running = false;
        if (srv->worker.joinable()) srv->worker.join();
        if (srv->sessions) {
            cfire_http_sessions_shutdown_all(srv->sessions);
            cfire_http_sessions_join_all(srv->sessions);
        }
        srv->clear_bg();
    }
    srv->bg_handler = handler;
    srv->running = true;
    srv->worker = std::thread([srv]() {
        while (srv->running && cfire_tcp_listener_is_open(srv->listener)) {
            cfire_tcp_conn_t c = nullptr;
            cfire_error cerr{};
            if (!cfire_tcp_listener_accept(srv->listener, &c, &cerr)) {
                cfire_error_free(&cerr);
                continue;
            }
            if (!srv->running) {
                cfire_tcp_conn_destroy(c);
                break;
            }
            ws_accept_session_check(*srv, c, srv->bg_handler);
        }
        cfire_http_sessions_shutdown_all(srv->sessions);
        cfire_http_sessions_join_all(srv->sessions);
    });
}

int cfire_ws_server_bind(
    uint16_t port,
    const char* host,
    size_t host_len,
    const char* cert_file,
    size_t cert_file_len,
    const char* key_file,
    size_t key_file_len,
    const char* cert_pem,
    size_t cert_pem_len,
    const char* key_pem,
    size_t key_pem_len,
    cfire_ws_server_t* out_srv,
    cfire_error* out_err
) {
    if (out_srv) *out_srv = nullptr;
    cfire_tls_ctx_t tls_ctx = nullptr;
    if ((cert_file && cert_file_len > 0) || (key_file && key_file_len > 0)) {
        if (!cfire_tls_ctx_from_files(cert_file ? cert_file : "", cert_file_len,
                                      key_file ? key_file : "", key_file_len, &tls_ctx, out_err)) {
            return 0;
        }
    } else if ((cert_pem && cert_pem_len > 0) || (key_pem && key_pem_len > 0)) {
        if (!cfire_tls_ctx_from_pem(cert_pem ? cert_pem : "", cert_pem_len,
                                    key_pem ? key_pem : "", key_pem_len, &tls_ctx, out_err)) {
            return 0;
        }
    }
    const char* bind_host = (host && host_len > 0) ? host : "0.0.0.0";
    size_t bind_len = (host && host_len > 0) ? host_len : 7u;
    cfire_tcp_listener_t listener = nullptr;
    if (!cfire_net_listen_tcp_addr(bind_host, bind_len, port, &listener, out_err)) {
        if (tls_ctx) cfire_tls_ctx_release(tls_ctx);
        return 0;
    }
    cfire_ws_server_t srv = cfire_ws_server_create(listener, tls_ctx);
    if (tls_ctx) cfire_tls_ctx_release(tls_ctx);
    if (out_srv) *out_srv = srv;
    return srv ? 1 : 0;
}

int cfire_ws_server_enable_tls_files(cfire_ws_server_t srv, const char* cert, size_t cert_len, const char* key, size_t key_len, cfire_error* out_err) {
    if (!srv) {
        cfire::abi::set_err(out_err, "websocket.Server is moved-from");
        return 0;
    }
    cfire_tls_ctx_t ctx = nullptr;
    if (!cfire_tls_ctx_from_files(cert, cert_len, key, key_len, &ctx, out_err)) return 0;
    if (srv->tls_ctx) cfire_tls_ctx_release(std::exchange(srv->tls_ctx, nullptr));
    srv->tls_ctx = ctx;
    return 1;
}

int cfire_ws_server_enable_tls_pem(cfire_ws_server_t srv, const char* cert, size_t cert_len, const char* key, size_t key_len, cfire_error* out_err) {
    if (!srv) {
        cfire::abi::set_err(out_err, "websocket.Server is moved-from");
        return 0;
    }
    cfire_tls_ctx_t ctx = nullptr;
    if (!cfire_tls_ctx_from_pem(cert, cert_len, key, key_len, &ctx, out_err)) return 0;
    if (srv->tls_ctx) cfire_tls_ctx_release(std::exchange(srv->tls_ctx, nullptr));
    srv->tls_ctx = ctx;
    return 1;
}

int cfire_ws_server_accept(cfire_ws_server_t srv, cfire_ws_conn_t* out_ws, cfire_error* out_err) {
    if (out_ws) *out_ws = nullptr;
    if (!srv || !srv->listener) {
        cfire::abi::set_err(out_err, "websocket.Server is not listening");
        return 0;
    }
    cfire_tcp_conn_t tcp_conn = nullptr;
    if (!cfire_tcp_listener_accept(srv->listener, &tcp_conn, out_err)) {
        return 0;
    }
    cfire_http_req_wire req{};
    cfire_ws_conn_t ws = nullptr;
    if (!ws_accept_upgrade_conn(*srv, tcp_conn, req, ws, out_err)) {
        return 0;
    }
    cfire_http_req_wire_free(&req);
    if (out_ws) *out_ws = ws;
    return ws ? 1 : 0;
}

cfire_ws_handler_vtable cfire_ws_closure_to_handler(cfire_http_ws_route_tramp tramp, cfire_closure_void cl) {
    struct WsClosureWrap {
        cfire_http_ws_route_tramp tramp;
        cfire_closure_void cl;
    };
    if (!tramp) {
        if (cl.drop) cl.drop(cl.ctx);
        return {};
    }
    auto* wp = new WsClosureWrap{tramp, cl};
    auto on_session = +[](void* ctx, const cfire_http_req_wire* req, cfire_ws_conn_t ws) {
        auto* w = static_cast<WsClosureWrap*>(ctx);
        w->tramp(w->cl.fn, w->cl.ctx, req, ws);
    };
    auto drop = +[](void* ctx) {
        auto* w = static_cast<WsClosureWrap*>(ctx);
        if (w->cl.drop) w->cl.drop(w->cl.ctx);
        delete w;
    };
    return cfire_ws_handler_vtable{wp, on_session, drop};
}

} // extern "C"
