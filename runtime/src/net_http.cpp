// runtime/src/net_http.cpp — core:net/http C-ABI Implementation (libcfire_net_http.a)

#include "../abi/cfire_net_http_abi.h"
#include "../abi/cfire_net_url_abi.h"
#include "../abi/cfire_abi_cpp.hpp"
#include "../cfire_web_host.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(__APPLE__)
#include <dlfcn.h>
#endif

namespace {

inline constexpr std::size_t kMaxHttpHeaders = 128;
inline constexpr std::size_t kDefaultMaxHeaderBytes = 65536;
inline constexpr std::size_t kDefaultMaxBodyBytes = 10485760;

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

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFF));
}

auto read_u32(const std::uint8_t* p, std::size_t total, std::size_t& off) -> std::uint32_t {
    if (off + 4 > total) return 0;
    std::uint32_t v = static_cast<std::uint32_t>(p[off]) |
                      (static_cast<std::uint32_t>(p[off + 1]) << 8) |
                      (static_cast<std::uint32_t>(p[off + 2]) << 16) |
                      (static_cast<std::uint32_t>(p[off + 3]) << 24);
    off += 4;
    return v;
}

auto pack_kv_map(const std::unordered_map<std::string, std::string>& m) -> cfire_owned_bytes {
    std::vector<std::uint8_t> buf;
    append_u32(buf, static_cast<std::uint32_t>(m.size()));
    for (const auto& [k, v] : m) {
        append_u32(buf, static_cast<std::uint32_t>(k.size()));
        buf.insert(buf.end(), k.begin(), k.end());
        append_u32(buf, static_cast<std::uint32_t>(v.size()));
        buf.insert(buf.end(), v.begin(), v.end());
    }
    return cfire_owned_bytes_copy(buf.data(), buf.size());
}

auto unpack_kv_map(const std::uint8_t* ptr, std::size_t len) -> std::unordered_map<std::string, std::string> {
    std::unordered_map<std::string, std::string> m;
    if (!ptr || len < 4) return m;
    std::size_t off = 0;
    std::uint32_t cnt = read_u32(ptr, len, off);
    for (std::uint32_t i = 0; i < cnt && off < len; ++i) {
        std::uint32_t klen = read_u32(ptr, len, off);
        if (off + klen > len) break;
        std::string k(reinterpret_cast<const char*>(ptr + off), klen);
        off += klen;
        std::uint32_t vlen = read_u32(ptr, len, off);
        if (off + vlen > len) break;
        std::string v(reinterpret_cast<const char*>(ptr + off), vlen);
        off += vlen;
        m.emplace(std::move(k), std::move(v));
    }
    return m;
}

auto status_text_impl(int code) -> std::string_view {
    switch (code) {
        case 100: return "Continue";
        case 101: return "Switching Protocols";
        case 200: return "OK";
        case 201: return "Created";
        case 202: return "Accepted";
        case 204: return "No Content";
        case 301: return "Moved Permanently";
        case 302: return "Found";
        case 304: return "Not Modified";
        case 307: return "Temporary Redirect";
        case 308: return "Permanent Redirect";
        case 400: return "Bad Request";
        case 401: return "Unauthorized";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 408: return "Request Timeout";
        case 409: return "Conflict";
        case 413: return "Payload Too Large";
        case 414: return "URI Too Long";
        case 415: return "Unsupported Media Type";
        case 426: return "Upgrade Required";
        case 429: return "Too Many Requests";
        case 431: return "Request Header Fields Too Large";
        case 500: return "Internal Server Error";
        case 501: return "Not Implemented";
        case 502: return "Bad Gateway";
        case 503: return "Service Unavailable";
        case 504: return "Gateway Timeout";
        default: return "OK";
    }
}

auto strip_crlf_impl(std::string_view s) -> std::string {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c != '\r' && c != '\n' && c != '\0') out.push_back(c);
    }
    return out;
}

auto is_reserved_header_impl(std::string_view lower_name) -> bool {
    return lower_name.starts_with("x-cfire-");
}

auto decode_chunked_impl(std::string_view raw) -> std::string {
    std::string out;
    std::size_t pos = 0;
    while (pos < raw.size()) {
        std::size_t crlf = raw.find("\r\n", pos);
        std::size_t dlen = 2;
        if (crlf == std::string_view::npos) {
            crlf = raw.find('\n', pos);
            dlen = 1;
        }
        if (crlf == std::string_view::npos) break;
        std::string_view hex = trim_ascii(raw.substr(pos, crlf - pos));
        if (auto semi = hex.find(';'); semi != std::string_view::npos) hex = trim_ascii(hex.substr(0, semi));
        if (hex.empty()) {
            pos = crlf + dlen;
            continue;
        }
        std::size_t clen = 0;
        bool ok = true;
        for (char c : hex) {
            clen <<= 4;
            if (c >= '0' && c <= '9') clen |= static_cast<std::size_t>(c - '0');
            else if (c >= 'a' && c <= 'f') clen |= static_cast<std::size_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') clen |= static_cast<std::size_t>(c - 'A' + 10);
            else { ok = false; break; }
        }
        if (!ok) break;
        if (clen == 0) break;
        std::size_t dstart = crlf + dlen;
        if (dstart + clen > raw.size()) {
            out.append(raw.substr(dstart));
            break;
        }
        out.append(raw.data() + dstart, clen);
        pos = dstart + clen;
        if (pos + 2 <= raw.size() && raw[pos] == '\r' && raw[pos + 1] == '\n') pos += 2;
        else if (pos < raw.size() && raw[pos] == '\n') pos += 1;
    }
    return out;
}

auto url_decode_str(std::string_view sv) -> std::string {
    cfire_owned_str out{};
    cfire_url_decode(sv.data(), sv.size(), &out);
    return cfire::abi::take_str(out);
}

enum class ChunkDecodeStatus { NeedMore, Complete, Invalid, TooLarge };

auto decode_chunked_strict_impl(std::string_view buf, std::string& out_body, std::size_t& out_consumed, std::size_t max_body) -> ChunkDecodeStatus {
    out_body.clear();
    out_consumed = 0;
    std::size_t pos = 0;
    while (true) {
        std::size_t crlf = buf.find("\r\n", pos);
        if (crlf == std::string_view::npos) {
            if (auto lf = buf.find('\n', pos); lf != std::string_view::npos) return ChunkDecodeStatus::Invalid;
            return ChunkDecodeStatus::NeedMore;
        }
        std::string_view line = buf.substr(pos, crlf - pos);
        if (auto semi = line.find(';'); semi != std::string_view::npos) line = line.substr(0, semi);
        line = trim_ascii(line);
        if (line.empty()) return ChunkDecodeStatus::Invalid;
        std::size_t clen = 0;
        for (char c : line) {
            if (clen > (std::size_t(-1) >> 4)) return ChunkDecodeStatus::Invalid;
            clen <<= 4;
            if (c >= '0' && c <= '9') clen |= static_cast<std::size_t>(c - '0');
            else if (c >= 'a' && c <= 'f') clen |= static_cast<std::size_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') clen |= static_cast<std::size_t>(c - 'A' + 10);
            else return ChunkDecodeStatus::Invalid;
        }
        std::size_t data_start = crlf + 2;
        if (clen == 0) {
            if (data_start + 2 > buf.size()) return ChunkDecodeStatus::NeedMore;
            if (buf[data_start] == '\r' && buf[data_start + 1] == '\n') {
                out_consumed = data_start + 2;
                return ChunkDecodeStatus::Complete;
            }
            // optional trailer headers ended by \r\n\r\n
            std::size_t tr_end = buf.find("\r\n\r\n", data_start);
            if (tr_end == std::string_view::npos) return ChunkDecodeStatus::NeedMore;
            out_consumed = tr_end + 4;
            return ChunkDecodeStatus::Complete;
        }
        if (max_body > 0 && (clen > max_body || out_body.size() + clen > max_body)) return ChunkDecodeStatus::TooLarge;
        if (data_start + clen + 2 > buf.size()) return ChunkDecodeStatus::NeedMore;
        out_body.append(buf.data() + data_start, clen);
        if (buf[data_start + clen] != '\r' || buf[data_start + clen + 1] != '\n') return ChunkDecodeStatus::Invalid;
        pos = data_start + clen + 2;
    }
}

struct ParsedReqCpp {
    std::string method;
    std::string path;
    std::string raw_query;
    std::string body;
    std::string remote_addr;
    std::unordered_map<std::string, std::string> headers;
    std::unordered_map<std::string, std::string> query_params;
    std::unordered_map<std::string, std::string> params;
};

struct ParsedRespCpp {
    int status_code{200};
    std::string status_text{"OK"};
    std::string body{};
    std::unordered_map<std::string, std::string> headers{};
};

void fill_req_wire(const ParsedReqCpp& r, cfire_http_req_wire* out) {
    if (!out) return;
    std::memset(out, 0, sizeof(*out));
    out->method = cfire_owned_str_copy(r.method.data(), r.method.size());
    out->path = cfire_owned_str_copy(r.path.data(), r.path.size());
    out->raw_query = cfire_owned_str_copy(r.raw_query.data(), r.raw_query.size());
    out->body = cfire_owned_str_copy(r.body.data(), r.body.size());
    out->remote_addr = cfire_owned_str_copy(r.remote_addr.data(), r.remote_addr.size());
    out->packed_headers = pack_kv_map(r.headers);
    out->packed_query_params = pack_kv_map(r.query_params);
    out->packed_params = pack_kv_map(r.params);
}

void fill_resp_wire(const ParsedRespCpp& r, cfire_http_resp_wire* out) {
    if (!out) return;
    std::memset(out, 0, sizeof(*out));
    out->status_code = r.status_code;
    out->status_text = cfire_owned_str_copy(r.status_text.data(), r.status_text.size());
    out->body = cfire_owned_str_copy(r.body.data(), r.body.size());
    out->packed_headers = pack_kv_map(r.headers);
}

auto parse_request_impl(std::string_view raw, std::string& out_err, int& out_code) -> std::optional<ParsedReqCpp> {
    out_code = 400;
    std::size_t hdr_end = raw.find("\r\n\r\n");
    std::size_t sep = 4;
    if (hdr_end == std::string_view::npos) {
        out_err = "malformed HTTP request: missing CRLFCRLF header terminator";
        return std::nullopt;
    }
    if (hdr_end > kDefaultMaxHeaderBytes) {
        out_code = 431;
        out_err = "HTTP request headers exceed 64 KB limit";
        return std::nullopt;
    }
    std::string_view head = raw.substr(0, hdr_end);
    // Reject bare LF in request headers
    for (std::size_t i = 0; i < head.size(); ++i) {
        if (head[i] == '\n' && (i == 0 || head[i - 1] != '\r')) {
            out_err = "malformed HTTP request: bare LF in headers";
            return std::nullopt;
        }
    }
    std::size_t line_end = head.find("\r\n");
    std::string_view req_line = (line_end == std::string_view::npos) ? head : head.substr(0, line_end);
    std::size_t sp1 = req_line.find(' ');
    std::size_t sp2 = (sp1 == std::string_view::npos) ? std::string_view::npos : req_line.find(' ', sp1 + 1);
    if (sp1 == std::string_view::npos || sp2 == std::string_view::npos || sp1 == 0 || sp2 == sp1 + 1) {
        out_err = "malformed HTTP request line";
        return std::nullopt;
    }
    ParsedReqCpp req;
    req.method = std::string(req_line.substr(0, sp1));
    std::string_view target = req_line.substr(sp1 + 1, sp2 - (sp1 + 1));
    if (auto qm = target.find('?'); qm != std::string_view::npos) {
        req.path = url_decode_str(target.substr(0, qm));
        req.raw_query = std::string(target.substr(qm + 1));
        std::string_view qsv = req.raw_query;
        std::size_t pos = 0;
        while (pos < qsv.size()) {
            std::size_t amp = qsv.find('&', pos);
            if (amp == std::string_view::npos) amp = qsv.size();
            std::string_view pair = qsv.substr(pos, amp - pos);
            if (!pair.empty()) {
                auto eq = pair.find('=');
                if (eq != std::string_view::npos) {
                    req.query_params[url_decode_str(pair.substr(0, eq))] = url_decode_str(pair.substr(eq + 1));
                } else {
                    req.query_params[url_decode_str(pair)] = "";
                }
            }
            pos = amp + 1;
        }
    } else {
        req.path = url_decode_str(target);
    }

    if (line_end != std::string_view::npos) {
        std::size_t pos = line_end + 2;
        std::size_t hcount = 0;
        while (pos < head.size()) {
            std::size_t next = head.find("\r\n", pos);
            std::string_view hline = (next == std::string_view::npos) ? head.substr(pos) : head.substr(pos, next - pos);
            pos = (next == std::string_view::npos) ? head.size() : next + 2;
            if (hline.empty()) continue;
            if (++hcount > kMaxHttpHeaders) {
                out_code = 431;
                out_err = "HTTP request exceeds max header count (128)";
                return std::nullopt;
            }
            auto colon = hline.find(':');
            if (colon == std::string_view::npos || colon == 0) {
                out_err = "malformed HTTP header line";
                return std::nullopt;
            }
            std::string name = to_lower_ascii(trim_ascii(hline.substr(0, colon)));
            std::string val(trim_ascii(hline.substr(colon + 1)));
            req.headers[name] = val;
        }
    }
    std::string_view body_sv = raw.substr(hdr_end + sep);
    if (auto te_it = req.headers.find("transfer-encoding"); te_it != req.headers.end() && to_lower_ascii(te_it->second).contains("chunked")) {
        if (req.headers.contains("content-length")) {
            out_err = "HTTP request has both Content-Length and Transfer-Encoding";
            return std::nullopt;
        }
        req.body = decode_chunked_impl(body_sv);
    } else {
        req.body = std::string(body_sv);
    }
    return req;
}

auto parse_response_impl(std::string_view raw, std::string& out_err) -> std::optional<ParsedRespCpp> {
    std::size_t hdr_end = raw.find("\r\n\r\n");
    std::size_t sep = 4;
    if (hdr_end == std::string_view::npos) {
        hdr_end = raw.find("\n\n");
        sep = 2;
    }
    if (hdr_end == std::string_view::npos) {
        out_err = "malformed HTTP response: missing header terminator";
        return std::nullopt;
    }
    std::string_view head = raw.substr(0, hdr_end);
    std::size_t le = head.find("\r\n");
    std::size_t lsep = 2;
    if (le == std::string_view::npos) {
        le = head.find('\n');
        lsep = 1;
    }
    std::string_view status_line = (le == std::string_view::npos) ? head : head.substr(0, le);
    if (!status_line.starts_with("HTTP/")) {
        out_err = "malformed HTTP status line";
        return std::nullopt;
    }
    std::size_t sp1 = status_line.find(' ');
    if (sp1 == std::string_view::npos) {
        out_err = "HTTP status line missing status code";
        return std::nullopt;
    }
    std::string_view rest = trim_ascii(status_line.substr(sp1 + 1));
    int code = 0;
    std::size_t ci = 0;
    while (ci < rest.size() && std::isdigit(static_cast<unsigned char>(rest[ci]))) {
        code = code * 10 + (rest[ci] - '0');
        ++ci;
    }
    if (code < 100 || code > 599) {
        out_err = "invalid HTTP status code";
        return std::nullopt;
    }
    ParsedRespCpp resp;
    resp.status_code = code;
    std::string_view reason = trim_ascii(rest.substr(ci));
    resp.status_text = reason.empty() ? std::string(status_text_impl(code)) : std::string(reason);

    if (le != std::string_view::npos) {
        std::size_t pos = le + lsep;
        while (pos < head.size()) {
            std::size_t next = head.find(lsep == 2 ? "\r\n" : "\n", pos);
            std::string_view hline = (next == std::string_view::npos) ? head.substr(pos) : head.substr(pos, next - pos);
            pos = (next == std::string_view::npos) ? head.size() : next + lsep;
            if (hline.empty()) continue;
            auto colon = hline.find(':');
            if (colon == std::string_view::npos) continue;
            std::string name = to_lower_ascii(trim_ascii(hline.substr(0, colon)));
            std::string val(trim_ascii(hline.substr(colon + 1)));
            resp.headers[name] = val;
        }
    }
    std::string_view raw_body = raw.substr(hdr_end + sep);
    if (auto te_it = resp.headers.find("transfer-encoding"); te_it != resp.headers.end() && to_lower_ascii(te_it->second).contains("chunked")) {
        resp.body = decode_chunked_impl(raw_body);
    } else {
        resp.body = std::string(raw_body);
    }
    return resp;
}

auto response_complete_on_wire_impl(std::string_view method, std::string_view raw) -> bool {
    std::size_t hdr_end = raw.find("\r\n\r\n");
    std::size_t sep = 4;
    if (hdr_end == std::string_view::npos) {
        hdr_end = raw.find("\n\n");
        sep = 2;
    }
    if (hdr_end == std::string_view::npos) return false;
    std::string err;
    auto parsed = parse_response_impl(raw.substr(0, hdr_end + sep), err);
    if (!parsed) return false;
    if (to_lower_ascii(method) == "head" || (parsed->status_code >= 100 && parsed->status_code < 200) ||
        parsed->status_code == 204 || parsed->status_code == 304) {
        return true;
    }
    std::string_view body_sv = raw.substr(hdr_end + sep);
    if (auto te_it = parsed->headers.find("transfer-encoding"); te_it != parsed->headers.end() && to_lower_ascii(te_it->second).contains("chunked")) {
        std::string tmp;
        std::size_t consumed = 0;
        return decode_chunked_strict_impl(body_sv, tmp, consumed, 0) == ChunkDecodeStatus::Complete;
    }
    if (auto cl_it = parsed->headers.find("content-length"); cl_it != parsed->headers.end()) {
        std::size_t cl = 0;
        for (char c : cl_it->second) {
            if (!std::isdigit(static_cast<unsigned char>(c))) return false;
            cl = cl * 10 + static_cast<std::size_t>(c - '0');
        }
        return body_sv.size() >= cl;
    }
    return false;
}

auto response_to_wire_impl(
    int status_code,
    std::string_view status_text,
    std::string_view body,
    const std::unordered_map<std::string, std::string>& headers,
    bool keep_alive
) -> std::string {
    std::string reason = status_text.empty() ? std::string(status_text_impl(status_code)) : strip_crlf_impl(status_text);
    std::string wire = std::format("HTTP/1.1 {} {}\r\n", status_code, reason);
    bool has_cl = false;
    bool effective_keep_alive = keep_alive;
    for (const auto& [k, v] : headers) {
        std::string lk = to_lower_ascii(strip_crlf_impl(k));
        if (lk.empty() || is_reserved_header_impl(lk)) continue;
        if (lk == "content-length") has_cl = true;
        if (lk == "connection") {
            if (to_lower_ascii(v).contains("close")) effective_keep_alive = false;
            continue;
        }
        wire += std::format("{}: {}\r\n", strip_crlf_impl(k), strip_crlf_impl(v));
    }
    if (!has_cl) {
        wire += std::format("Content-Length: {}\r\n", body.size());
    }
    wire += effective_keep_alive ? "Connection: keep-alive\r\n" : "Connection: close\r\n";
    wire += "\r\n";
    wire += body;
    return wire;
}

#if defined(__APPLE__)
// Minimal Apple NSURLConnection synchronous helper loaded via dlopen (zero mandatory -lobjc/-framework Foundation link flags).
struct AppleObjcApi {
    using Id = void*;
    using Cls = void*;
    using Sel = void*;
    using Imp = void (*)();
    bool loaded = false;
    Cls (*get_class)(const char*) = nullptr;
    Sel (*reg_sel)(const char*) = nullptr;
    void* msg_send = nullptr;
    Cls (*alloc_pair)(Cls, const char*, size_t) = nullptr;
    void (*reg_pair)(Cls) = nullptr;
    int (*add_method)(Cls, Sel, Imp, const char*) = nullptr;
};

auto apple_objc() -> const AppleObjcApi& {
    static AppleObjcApi api = []() {
        AppleObjcApi a;
        void* objc_h = ::dlopen("/usr/lib/libobjc.A.dylib", RTLD_LAZY | RTLD_LOCAL);
        (void)::dlopen("/System/Library/Frameworks/Foundation.framework/Foundation", RTLD_LAZY | RTLD_LOCAL);
        if (!objc_h) return a;
        a.get_class = reinterpret_cast<AppleObjcApi::Cls (*)(const char*)>(::dlsym(objc_h, "objc_getClass"));
        a.reg_sel = reinterpret_cast<AppleObjcApi::Sel (*)(const char*)>(::dlsym(objc_h, "sel_registerName"));
        a.msg_send = ::dlsym(objc_h, "objc_msgSend");
        a.alloc_pair = reinterpret_cast<AppleObjcApi::Cls (*)(AppleObjcApi::Cls, const char*, size_t)>(::dlsym(objc_h, "objc_allocateClassPair"));
        a.reg_pair = reinterpret_cast<void (*)(AppleObjcApi::Cls)>(::dlsym(objc_h, "objc_registerClassPair"));
        a.add_method = reinterpret_cast<int (*)(AppleObjcApi::Cls, AppleObjcApi::Sel, AppleObjcApi::Imp, const char*)>(::dlsym(objc_h, "class_addMethod"));
        a.loaded = (a.get_class && a.reg_sel && a.msg_send && a.alloc_pair && a.reg_pair && a.add_method);
        return a;
    }();
    return api;
}

auto apple_cf_str(const AppleObjcApi& o, std::string_view s) -> AppleObjcApi::Id {
    return reinterpret_cast<AppleObjcApi::Id (*)(AppleObjcApi::Cls, AppleObjcApi::Sel, const void*, unsigned long, unsigned long)>(o.msg_send)(
        o.get_class("NSString"), o.reg_sel("stringWithBytes:length:encoding:"),
        s.data(), static_cast<unsigned long>(s.size()), 4UL);
}

auto apple_ns_str_to_utf8(const AppleObjcApi& o, AppleObjcApi::Id nsstr) -> std::string {
    if (!nsstr) return {};
    const char* p = reinterpret_cast<const char* (*)(AppleObjcApi::Id, AppleObjcApi::Sel)>(o.msg_send)(nsstr, o.reg_sel("UTF8String"));
    return p ? std::string(p) : std::string{};
}

auto cfire_redirect_block_class(const AppleObjcApi& o) -> AppleObjcApi::Cls {
    static AppleObjcApi::Cls cls = [&]() -> AppleObjcApi::Cls {
        AppleObjcApi::Cls base = o.get_class("NSObject");
        AppleObjcApi::Cls c = o.alloc_pair(base, "CfireHttpNoRedirectDelegate", 0);
        if (!c) return o.get_class("CfireHttpNoRedirectDelegate");
        auto will_redirect = +[](AppleObjcApi::Id, AppleObjcApi::Sel, AppleObjcApi::Id, AppleObjcApi::Id, AppleObjcApi::Id, AppleObjcApi::Id, void* completion_block) {
            if (completion_block) {
                using BlockInvoke = void (*)(void*, AppleObjcApi::Id);
                struct BlockLayout { void* isa; int flags; int reserved; BlockInvoke invoke; };
                auto* blk = reinterpret_cast<BlockLayout*>(completion_block);
                blk->invoke(blk, nullptr);
            }
        };
        o.add_method(c, o.reg_sel("URLSession:task:willPerformHTTPRedirection:newRequest:completionHandler:"),
                     reinterpret_cast<AppleObjcApi::Imp>(will_redirect), "v@:@@@@@?");
        o.reg_pair(c);
        return c;
    }();
    return cls;
}

auto request_apple_foundation_impl(
    std::string_view method,
    std::string_view url_str,
    std::string_view body,
    std::string_view content_type,
    const std::unordered_map<std::string, std::string>& headers,
    std::int64_t timeout_ms,
    std::size_t max_response_bytes,
    std::string& out_err,
    int& out_code
) -> std::optional<ParsedRespCpp> {
    const auto& o = apple_objc();
    if (!o.loaded) {
        out_code = 502;
        out_err = "Apple Objective-C runtime not available";
        return std::nullopt;
    }
    out_code = 502;
    auto send_void = [&](AppleObjcApi::Id obj, const char* sel) {
        reinterpret_cast<void (*)(AppleObjcApi::Id, AppleObjcApi::Sel)>(o.msg_send)(obj, o.reg_sel(sel));
    };
    AppleObjcApi::Id pool = reinterpret_cast<AppleObjcApi::Id (*)(AppleObjcApi::Cls, AppleObjcApi::Sel)>(o.msg_send)(
        o.get_class("NSAutoreleasePool"), o.reg_sel("new"));
    auto drain = cfire::scope_exit([&]() {
        if (pool) send_void(pool, "drain");
    });

    AppleObjcApi::Id ns_url_str = apple_cf_str(o, url_str);
    AppleObjcApi::Id ns_url = reinterpret_cast<AppleObjcApi::Id (*)(AppleObjcApi::Cls, AppleObjcApi::Sel, AppleObjcApi::Id)>(o.msg_send)(
        o.get_class("NSURL"), o.reg_sel("URLWithString:"), ns_url_str);
    if (!ns_url) {
        out_code = 400;
        out_err = "invalid URL for NSURLSession";
        return std::nullopt;
    }
    double timeout_sec = timeout_ms > 0 ? (static_cast<double>(timeout_ms) / 1000.0) : 30.0;
    AppleObjcApi::Id req = reinterpret_cast<AppleObjcApi::Id (*)(AppleObjcApi::Cls, AppleObjcApi::Sel, AppleObjcApi::Id, unsigned long, double)>(o.msg_send)(
        o.get_class("NSMutableURLRequest"), o.reg_sel("requestWithURL:cachePolicy:timeoutInterval:"),
        ns_url, 1UL, timeout_sec);
    reinterpret_cast<void (*)(AppleObjcApi::Id, AppleObjcApi::Sel, AppleObjcApi::Id)>(o.msg_send)(
        req, o.reg_sel("setHTTPMethod:"), apple_cf_str(o, strip_crlf_impl(method)));
    if (!content_type.empty()) {
        reinterpret_cast<void (*)(AppleObjcApi::Id, AppleObjcApi::Sel, AppleObjcApi::Id, AppleObjcApi::Id)>(o.msg_send)(
            req, o.reg_sel("setValue:forHTTPHeaderField:"),
            apple_cf_str(o, strip_crlf_impl(content_type)), apple_cf_str(o, "Content-Type"));
    }
    for (const auto& [k, v] : headers) {
        std::string lk = to_lower_ascii(strip_crlf_impl(k));
        if (lk.empty() || is_reserved_header_impl(lk)) continue;
        reinterpret_cast<void (*)(AppleObjcApi::Id, AppleObjcApi::Sel, AppleObjcApi::Id, AppleObjcApi::Id)>(o.msg_send)(
            req, o.reg_sel("setValue:forHTTPHeaderField:"),
            apple_cf_str(o, strip_crlf_impl(v)), apple_cf_str(o, strip_crlf_impl(k)));
    }
    if (!body.empty()) {
        AppleObjcApi::Id ns_data = reinterpret_cast<AppleObjcApi::Id (*)(AppleObjcApi::Cls, AppleObjcApi::Sel, const void*, unsigned long)>(o.msg_send)(
            o.get_class("NSData"), o.reg_sel("dataWithBytes:length:"),
            body.data(), static_cast<unsigned long>(body.size()));
        reinterpret_cast<void (*)(AppleObjcApi::Id, AppleObjcApi::Sel, AppleObjcApi::Id)>(o.msg_send)(
            req, o.reg_sel("setHTTPBody:"), ns_data);
    }

    (void)cfire_redirect_block_class(o);
    AppleObjcApi::Id ns_resp = nullptr;
    AppleObjcApi::Id ns_err = nullptr;
    AppleObjcApi::Id data = reinterpret_cast<AppleObjcApi::Id (*)(AppleObjcApi::Cls, AppleObjcApi::Sel, AppleObjcApi::Id, AppleObjcApi::Id*, AppleObjcApi::Id*)>(o.msg_send)(
        o.get_class("NSURLConnection"), o.reg_sel("sendSynchronousRequest:returningResponse:error:"),
        req, &ns_resp, &ns_err);

    if (ns_err) {
        AppleObjcApi::Id desc = reinterpret_cast<AppleObjcApi::Id (*)(AppleObjcApi::Id, AppleObjcApi::Sel)>(o.msg_send)(
            ns_err, o.reg_sel("localizedDescription"));
        long ecode = reinterpret_cast<long (*)(AppleObjcApi::Id, AppleObjcApi::Sel)>(o.msg_send)(
            ns_err, o.reg_sel("code"));
        out_code = (ecode == -1001) ? 408 : 502;
        out_err = apple_ns_str_to_utf8(o, desc);
        return std::nullopt;
    }
    ParsedRespCpp out;
    if (ns_resp) {
        long sc = reinterpret_cast<long (*)(AppleObjcApi::Id, AppleObjcApi::Sel)>(o.msg_send)(ns_resp, o.reg_sel("statusCode"));
        out.status_code = static_cast<int>(sc);
        out.status_text = std::string(status_text_impl(out.status_code));
        AppleObjcApi::Id all_hdrs = reinterpret_cast<AppleObjcApi::Id (*)(AppleObjcApi::Id, AppleObjcApi::Sel)>(o.msg_send)(
            ns_resp, o.reg_sel("allHeaderFields"));
        if (all_hdrs) {
            AppleObjcApi::Id keys = reinterpret_cast<AppleObjcApi::Id (*)(AppleObjcApi::Id, AppleObjcApi::Sel)>(o.msg_send)(
                all_hdrs, o.reg_sel("allKeys"));
            unsigned long cnt = reinterpret_cast<unsigned long (*)(AppleObjcApi::Id, AppleObjcApi::Sel)>(o.msg_send)(
                keys, o.reg_sel("count"));
            for (unsigned long i = 0; i < cnt; ++i) {
                AppleObjcApi::Id k = reinterpret_cast<AppleObjcApi::Id (*)(AppleObjcApi::Id, AppleObjcApi::Sel, unsigned long)>(o.msg_send)(
                    keys, o.reg_sel("objectAtIndex:"), i);
                AppleObjcApi::Id v = reinterpret_cast<AppleObjcApi::Id (*)(AppleObjcApi::Id, AppleObjcApi::Sel, AppleObjcApi::Id)>(o.msg_send)(
                    all_hdrs, o.reg_sel("objectForKey:"), k);
                out.headers[to_lower_ascii(apple_ns_str_to_utf8(o, k))] = apple_ns_str_to_utf8(o, v);
            }
        }
    }
    if (data) {
        unsigned long len = reinterpret_cast<unsigned long (*)(AppleObjcApi::Id, AppleObjcApi::Sel)>(o.msg_send)(
            data, o.reg_sel("length"));
        if (max_response_bytes > 0 && len > max_response_bytes) {
            out_code = 413;
            out_err = "http response body exceeds max_response_bytes limit";
            return std::nullopt;
        }
        const void* bytes = reinterpret_cast<const void* (*)(AppleObjcApi::Id, AppleObjcApi::Sel)>(o.msg_send)(
            data, o.reg_sel("bytes"));
        if (bytes && len > 0) out.body.assign(static_cast<const char*>(bytes), len);
    }
    return out;
}
#endif

auto client_read_chunk_impl(
    cfire_tcp_conn_t conn,
    bool has_deadline,
    std::chrono::steady_clock::time_point deadline,
    std::string& out_chunk,
    std::string& out_err,
    int& out_code
) -> bool {
    out_chunk.clear();
    if (has_deadline) {
        auto rem = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        if (rem <= 0) {
            out_code = 408;
            out_err = "http request timed out";
            return false;
        }
        cfire_tcp_conn_set_timeout_ms(conn, static_cast<int>(std::clamp<std::int64_t>(rem, 1, 2000000000LL)));
    }
    cfire_owned_str chunk{};
    cfire_error err{};
    if (!cfire_tcp_conn_read_text(conn, 65536, &chunk, &err)) {
        if (has_deadline && std::chrono::steady_clock::now() >= deadline) {
            out_code = 408;
            out_err = "http request timed out";
        } else {
            out_code = err.code != 0 ? err.code : 502;
            out_err = cfire::abi::to_sv(err.message);
        }
        cfire_error_free(&err);
        return false;
    }
    out_chunk = cfire::abi::take_str(chunk);
    return true;
}

auto http_request_impl(
    std::string_view method,
    std::string_view url_str,
    std::string_view body,
    std::string_view content_type,
    const std::unordered_map<std::string, std::string>& headers,
    bool verify_peer,
    std::string_view ca_file,
    std::int64_t timeout_ms,
    std::size_t max_response_bytes,
    std::string& out_err,
    int& out_code
) -> std::optional<ParsedRespCpp> {
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    (void)verify_peer; (void)ca_file; (void)max_response_bytes;
    std::string hdrs_str;
    for (const auto& [k, v] : headers) {
        std::string lk = to_lower_ascii(strip_crlf_impl(k));
        if (lk.empty() || is_reserved_header_impl(lk)) continue;
        hdrs_str += strip_crlf_impl(k) + ": " + strip_crlf_impl(v) + "\r\n";
    }
    if (!content_type.empty()) hdrs_str += "Content-Type: " + strip_crlf_impl(content_type) + "\r\n";
    std::string out_resp_body;
    int status = cfire_web_http_xhr_sync(
        std::string(method).c_str(), std::string(url_str).c_str(),
        body.data(), static_cast<int>(body.size()),
        hdrs_str.c_str(), static_cast<int>(timeout_ms), &out_resp_body);
    if (status <= 0) {
        out_code = 502;
        out_err = "wasm XHR request failed";
        return std::nullopt;
    }
    ParsedRespCpp r;
    r.status_code = status;
    r.status_text = std::string(status_text_impl(status));
    r.body = std::move(out_resp_body);
    return r;
#else
    if (timeout_ms < 0) {
        out_code = 408;
        out_err = "http request timed out";
        return std::nullopt;
    }
    const bool has_deadline = (timeout_ms != 0);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(has_deadline ? timeout_ms : 0);
    auto rem_ms = [&]() -> std::int64_t {
        if (!has_deadline) return 0;
        return std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
    };

    cfire_url_parts u{};
    cfire_error uerr{};
    if (!cfire_url_parse(url_str.data(), url_str.size(), &u, &uerr)) {
        out_code = 400;
        out_err = std::string(cfire::abi::to_sv(uerr.message));
        cfire_error_free(&uerr);
        cfire_url_parts_free(&u);
        return std::nullopt;
    }
    std::string scheme = cfire::abi::take_str(u.scheme);
    std::string host = cfire::abi::take_str(u.host);
    std::uint16_t port = u.port;
    std::string path = cfire::abi::take_str(u.path);
    std::string query = cfire::abi::take_str(u.query);
    cfire_url_parts_free(&u);

#if CFIRE_TARGET_IOS
    if (scheme == "https" && verify_peer && ca_file.empty()) {
        std::int64_t rem = has_deadline ? std::max<std::int64_t>(1, rem_ms()) : 0;
        return request_apple_foundation_impl(method, url_str, body, content_type, headers, rem, max_response_bytes, out_err, out_code);
    }
#endif

    cfire_tcp_conn_t conn = nullptr;
    cfire_error cerr{};
    if (!cfire_net_connect_tcp_timeout(host.data(), host.size(), port, has_deadline ? std::max<std::int64_t>(1, rem_ms()) : 0, &conn, &cerr)) {
        out_code = (cerr.code != 0) ? cerr.code : 502;
        out_err = std::string(cfire::abi::to_sv(cerr.message));
        cfire_error_free(&cerr);
        return std::nullopt;
    }
    auto close_conn = cfire::scope_exit([&]() {
        if (conn) cfire_tcp_conn_destroy(conn);
    });

    if (scheme == "https") {
        if (has_deadline) {
            std::int64_t r = rem_ms();
            if (r <= 0) {
                out_code = 408;
                out_err = "http request timed out";
                return std::nullopt;
            }
            cfire_tcp_conn_set_timeout_ms(conn, static_cast<int>(std::clamp<std::int64_t>(r, 1, 2000000000LL)));
        }
        cfire_error terr{};
        if (!cfire_tls_wrap_client(conn, host.data(), host.size(), verify_peer ? 1 : 0, ca_file.data(), ca_file.size(), &terr)) {
            std::string tmsg(cfire::abi::to_sv(terr.message));
            cfire_error_free(&terr);
#if defined(__APPLE__)
            if (!cfire_tls_available() && (!has_deadline || rem_ms() > 0) && verify_peer && ca_file.empty()) {
                std::int64_t rem = has_deadline ? std::max<std::int64_t>(1, rem_ms()) : 0;
                return request_apple_foundation_impl(method, url_str, body, content_type, headers, rem, max_response_bytes, out_err, out_code);
            }
#endif
            if (has_deadline && rem_ms() <= 0) {
                out_code = 408;
                out_err = "http request timed out";
            } else {
                out_code = 502;
                out_err = std::move(tmsg);
            }
            return std::nullopt;
        }
    }

    std::string full_path = path;
    if (!query.empty()) full_path += "?" + query;
    std::string req_wire;
    req_wire += std::format("{} {} HTTP/1.1\r\n", strip_crlf_impl(method), strip_crlf_impl(full_path));
    req_wire += std::format("Host: {}\r\n", strip_crlf_impl(host));
    req_wire += "Connection: close\r\n";
    if (!content_type.empty()) {
        req_wire += std::format("Content-Type: {}\r\n", strip_crlf_impl(content_type));
    }
    if (!body.empty() || method == "POST" || method == "PUT" || method == "PATCH") {
        req_wire += std::format("Content-Length: {}\r\n", body.size());
    }
    for (const auto& [k, v] : headers) {
        std::string lk = to_lower_ascii(strip_crlf_impl(k));
        if (lk.empty() || is_reserved_header_impl(lk) || lk == "host" || lk == "content-length" || lk == "connection") continue;
        if (!content_type.empty() && lk == "content-type") continue;
        req_wire += std::format("{}: {}\r\n", strip_crlf_impl(k), strip_crlf_impl(v));
    }
    req_wire += "\r\n";
    req_wire += body;

    if (has_deadline) {
        std::int64_t r = rem_ms();
        if (r <= 0) {
            out_code = 408;
            out_err = "http request timed out";
            return std::nullopt;
        }
        cfire_tcp_conn_set_timeout_ms(conn, static_cast<int>(std::clamp<std::int64_t>(r, 1, 2000000000LL)));
    }
    std::size_t written = 0;
    cfire_error werr{};
    if (!cfire_tcp_conn_write_text(conn, req_wire.data(), req_wire.size(), &written, &werr)) {
        out_code = (has_deadline && rem_ms() <= 0) ? 408 : 502;
        out_err = (out_code == 408) ? std::string("http request timed out") : std::string(cfire::abi::to_sv(werr.message));
        cfire_error_free(&werr);
        return std::nullopt;
    }

    std::string full_response;
    for (;;) {
        std::string chunk;
        if (!client_read_chunk_impl(conn, has_deadline, deadline, chunk, out_err, out_code)) {
            return std::nullopt;
        }
        if (chunk.empty()) break;
        full_response.append(chunk);
        if (max_response_bytes > 0) {
            std::size_t h_end = full_response.find("\r\n\r\n");
            std::size_t sep = 4;
            if (h_end == std::string::npos) {
                h_end = full_response.find("\n\n");
                sep = 2;
            }
            if (h_end != std::string::npos) {
                std::size_t raw_body_len = full_response.size() - (h_end + sep);
                if (raw_body_len > max_response_bytes + 16384) {
                    out_code = 413;
                    out_err = "http response body exceeds max_response_bytes limit";
                    return std::nullopt;
                }
            } else if (full_response.size() > max_response_bytes + 65536) {
                out_code = 413;
                out_err = "http response exceeds max_response_bytes limit";
                return std::nullopt;
            }
        }
        if (response_complete_on_wire_impl(method, full_response)) break;
    }

    std::string perr;
    auto parsed = parse_response_impl(full_response, perr);
    if (!parsed) {
        out_code = 502;
        out_err = perr;
        return std::nullopt;
    }
    if (max_response_bytes > 0 && parsed->body.size() > max_response_bytes) {
        out_code = 413;
        out_err = "http response body exceeds max_response_bytes limit";
        return std::nullopt;
    }
    return parsed;
#endif
}

} // namespace

struct cfire_http_assembler_s {
    explicit cfire_http_assembler_s(std::size_t mb, std::size_t mh)
        : max_body_(mb), max_header_(mh > 0 ? mh : kDefaultMaxHeaderBytes) {}

    std::size_t max_body_{kDefaultMaxBodyBytes};
    std::size_t max_header_{kDefaultMaxHeaderBytes};
    std::string buf_{};
    bool headers_done_{false};
    bool is_chunked_{false};
    bool keep_alive_{false};
    std::size_t header_end_{0};
    std::size_t content_len_{0};
    ParsedReqCpp req_{};
    int err_status_{0};
    std::string err_msg_{};
    bool ready_{false};

    void fail(int code, std::string msg) {
        err_status_ = code;
        err_msg_ = std::move(msg);
    }

    int step() {
        if (err_status_ != 0) return 2;
        if (ready_) return 1;
        if (!headers_done_) {
            std::size_t crlf_end = buf_.find("\r\n\r\n");
            if (crlf_end == std::string::npos) {
                // Reject bare LF in request headers early
                std::size_t check_len = std::min(buf_.size(), max_header_ + 1);
                for (std::size_t i = 0; i < check_len; ++i) {
                    if (buf_[i] == '\n' && (i == 0 || buf_[i - 1] != '\r')) {
                        fail(400, "malformed HTTP request: bare LF in headers");
                        return 2;
                    }
                }
                if (buf_.size() > max_header_) {
                    fail(431, "HTTP request headers exceed max_header_bytes");
                    return 2;
                }
                return 0;
            }
            if (crlf_end > max_header_) {
                fail(431, "HTTP request headers exceed max_header_bytes");
                return 2;
            }
            std::string_view head(buf_.data(), crlf_end);
            for (std::size_t i = 0; i < head.size(); ++i) {
                if (head[i] == '\n' && (i == 0 || head[i - 1] != '\r')) {
                    fail(400, "malformed HTTP request: bare LF in headers");
                    return 2;
                }
            }
            std::size_t line_end = head.find("\r\n");
            std::string_view req_line = (line_end == std::string_view::npos) ? head : head.substr(0, line_end);
            std::size_t sp1 = req_line.find(' ');
            std::size_t sp2 = (sp1 == std::string_view::npos) ? std::string_view::npos : req_line.find(' ', sp1 + 1);
            if (sp1 == std::string_view::npos || sp2 == std::string_view::npos || sp1 == 0 || sp2 == sp1 + 1) {
                fail(400, "malformed HTTP request line");
                return 2;
            }
            req_ = ParsedReqCpp{};
            req_.method = std::string(req_line.substr(0, sp1));
            std::string_view target = req_line.substr(sp1 + 1, sp2 - (sp1 + 1));
            std::string_view ver = trim_ascii(req_line.substr(sp2 + 1));
            bool is_http10 = (ver == "HTTP/1.0");
            if (auto qm = target.find('?'); qm != std::string_view::npos) {
                req_.path = url_decode_str(target.substr(0, qm));
                req_.raw_query = std::string(target.substr(qm + 1));
                std::string_view qsv = req_.raw_query;
                std::size_t pos = 0;
                while (pos < qsv.size()) {
                    std::size_t amp = qsv.find('&', pos);
                    if (amp == std::string_view::npos) amp = qsv.size();
                    std::string_view pair = qsv.substr(pos, amp - pos);
                    if (!pair.empty()) {
                        auto eq = pair.find('=');
                        if (eq != std::string_view::npos) {
                            req_.query_params[url_decode_str(pair.substr(0, eq))] = url_decode_str(pair.substr(eq + 1));
                        } else {
                            req_.query_params[url_decode_str(pair)] = "";
                        }
                    }
                    pos = amp + 1;
                }
            } else {
                req_.path = url_decode_str(target);
            }

            bool saw_cl = false;
            bool saw_te = false;
            if (line_end != std::string_view::npos) {
                std::size_t pos = line_end + 2;
                std::size_t hcount = 0;
                while (pos < head.size()) {
                    std::size_t next = head.find("\r\n", pos);
                    std::string_view hline = (next == std::string_view::npos) ? head.substr(pos) : head.substr(pos, next - pos);
                    pos = (next == std::string_view::npos) ? head.size() : next + 2;
                    if (hline.empty()) continue;
                    if (++hcount > kMaxHttpHeaders) {
                        fail(431, "too many HTTP headers");
                        return 2;
                    }
                    auto colon = hline.find(':');
                    if (colon == std::string_view::npos || colon == 0) {
                        fail(400, "malformed HTTP header");
                        return 2;
                    }
                    std::string name = to_lower_ascii(trim_ascii(hline.substr(0, colon)));
                    std::string val(trim_ascii(hline.substr(colon + 1)));
                    if (name == "content-length") {
                        if (saw_cl) {
                            fail(400, "duplicate Content-Length header");
                            return 2;
                        }
                        saw_cl = true;
                        std::size_t cl = 0;
                        if (val.empty()) { fail(400, "empty Content-Length"); return 2; }
                        for (char c : val) {
                            if (!std::isdigit(static_cast<unsigned char>(c))) {
                                fail(400, "invalid Content-Length");
                                return 2;
                            }
                            cl = cl * 10 + static_cast<std::size_t>(c - '0');
                        }
                        content_len_ = cl;
                    } else if (name == "transfer-encoding") {
                        saw_te = true;
                        if (to_lower_ascii(val).contains("chunked")) is_chunked_ = true;
                    }
                    req_.headers[name] = val;
                }
            }
            if (saw_cl && saw_te) {
                fail(400, "both Content-Length and Transfer-Encoding present");
                return 2;
            }
            if (max_body_ > 0 && content_len_ > max_body_) {
                fail(413, "Content-Length exceeds max_body_bytes");
                return 2;
            }
            std::string conn_hdr = req_.headers.contains("connection") ? to_lower_ascii(req_.headers["connection"]) : std::string{};
            if (is_http10) {
                keep_alive_ = conn_hdr.contains("keep-alive");
            } else {
                keep_alive_ = !conn_hdr.contains("close");
            }
            header_end_ = crlf_end + 4;
            headers_done_ = true;
        }

        if (is_chunked_) {
            std::string decoded;
            std::size_t consumed = 0;
            ChunkDecodeStatus st = decode_chunked_strict_impl(
                std::string_view(buf_).substr(header_end_), decoded, consumed, max_body_);
            if (st == ChunkDecodeStatus::NeedMore) return 0;
            if (st == ChunkDecodeStatus::TooLarge) {
                fail(413, "chunked request body exceeds max_body_bytes");
                return 2;
            }
            if (st == ChunkDecodeStatus::Invalid) {
                fail(400, "malformed chunked request body");
                return 2;
            }
            req_.body = std::move(decoded);
            buf_.erase(0, header_end_ + consumed);
            ready_ = true;
            return 1;
        }
        if (buf_.size() < header_end_ + content_len_) return 0;
        req_.body.assign(buf_.data() + header_end_, content_len_);
        buf_.erase(0, header_end_ + content_len_);
        ready_ = true;
        return 1;
    }

    ParsedReqCpp take() {
        ParsedReqCpp out = std::move(req_);
        req_ = ParsedReqCpp{};
        headers_done_ = false;
        is_chunked_ = false;
        header_end_ = 0;
        content_len_ = 0;
        err_status_ = 0;
        err_msg_.clear();
        ready_ = false;
        return out;
    }
};

struct cfire_http_sessions_s {
    struct Session {
        std::thread thread;
        cfire_close_guard_t guard{nullptr};
        std::shared_ptr<std::atomic<bool>> done;
    };

    ~cfire_http_sessions_s() {
        shutdown_all();
        join_all();
    }

    bool start(std::size_t cap, cfire_close_guard_t guard, cfire_closure_void fn) {
        std::lock_guard<std::mutex> lk(mu_);
        reap_locked();
        if (sessions_.size() >= cap) {
            if (fn.drop) fn.drop(fn.ctx);
            return false;
        }
        if (guard) cfire_close_guard_retain(guard);
        auto done = std::make_shared<std::atomic<bool>>(false);
        std::thread t([fn, done]() mutable {
            if (fn.fn) fn.fn(fn.ctx);
            if (fn.drop) fn.drop(fn.ctx);
            done->store(true);
        });
        sessions_.push_back(Session{std::move(t), guard, std::move(done)});
        return true;
    }

    void shutdown_all() noexcept {
        std::lock_guard<std::mutex> lk(mu_);
        for (auto& s : sessions_) {
            if (s.guard) cfire_close_guard_shutdown(s.guard);
        }
    }

    void join_all() noexcept {
        std::vector<Session> all;
        {
            std::lock_guard<std::mutex> lk(mu_);
            all.swap(sessions_);
        }
        for (auto& s : all) {
            if (s.thread.joinable()) s.thread.join();
            if (s.guard) cfire_close_guard_release(s.guard);
        }
    }

    std::size_t live() {
        std::lock_guard<std::mutex> lk(mu_);
        reap_locked();
        return sessions_.size();
    }

private:
    void reap_locked() {
        for (auto it = sessions_.begin(); it != sessions_.end();) {
            if (it->done->load()) {
                if (it->thread.joinable()) it->thread.join();
                if (it->guard) cfire_close_guard_release(it->guard);
                it = sessions_.erase(it);
            } else {
                ++it;
            }
        }
    }

    std::mutex mu_{};
    std::vector<Session> sessions_{};
};

struct LoopConnState {
    enum class Phase : std::uint8_t { Handshake, Reading, Idle, Busy };

    LoopConnState(cfire_tcp_conn_t c, std::size_t max_body, std::size_t max_hdr)
        : conn(c), as(max_body, max_hdr) {}
    ~LoopConnState() {
        if (conn) cfire_tcp_conn_destroy(conn);
    }
    LoopConnState(const LoopConnState&) = delete;
    auto operator=(const LoopConnState&) -> LoopConnState& = delete;

    cfire_tcp_conn_t conn{nullptr};
    cfire_http_assembler_s as;
    std::uint64_t token{0};
    Phase phase{Phase::Reading};
    bool want_write{false};
    bool in_body{false};
    std::chrono::steady_clock::time_point deadline{};
    std::size_t served{0};
    ParsedReqCpp req{};
    bool keep{false};
};

struct cfire_http_server_s {
    cfire_tcp_listener_t listener{nullptr};
    cfire_tls_ctx_t tls_ctx{nullptr};
    std::atomic<bool> running{false};
    std::thread worker{};
    cfire_http_server_limits limits{10000, 30000, 5000, 65536, 10485760, 4, 10000, 256, 1000, 1024};
    cfire_http_sessions_s ws_sessions;
    cfire_http_handler_vtable bg_handler{};

    ~cfire_http_server_s() {
        stop();
        if (tls_ctx) cfire_tls_ctx_release(std::exchange(tls_ctx, nullptr));
        if (listener) cfire_tcp_listener_destroy(std::exchange(listener, nullptr));
    }

    void clear_bg_handler() {
        if (bg_handler.drop) bg_handler.drop(bg_handler.ctx);
        bg_handler = {};
    }

    void stop() noexcept {
        running = false;
        if (worker.joinable()) worker.join();
        clear_bg_handler();
    }
};

namespace {

auto error_wire_str(int code, std::string_view msg) -> std::string {
    (void)msg;
    int st = code;
    if (st != 400 && st != 408 && st != 413 && st != 431) st = 400;
    return response_to_wire_impl(st, status_text_impl(st), std::format("{} {}", st, status_text_impl(st)), {}, false);
}

auto read_next_request_impl(
    cfire_tcp_conn_t conn,
    cfire_http_assembler_s& as,
    const cfire_http_server_limits& lim,
    ParsedReqCpp& out_req,
    std::string& out_err,
    int& out_code
) -> bool {
    const auto header_dl = std::chrono::steady_clock::now() + std::chrono::milliseconds(std::max(1, lim.header_timeout_ms));
    std::chrono::steady_clock::time_point body_dl = header_dl;
    bool in_body = false;

    for (;;) {
        int st = as.step();
        if (st == 1) {
            out_req = as.take();
            return true;
        }
        if (st == 2) {
            out_code = as.err_status_;
            out_err = as.err_msg_;
            return false;
        }
        if (!in_body && as.headers_done_) {
            in_body = true;
            body_dl = std::chrono::steady_clock::now() + std::chrono::milliseconds(std::max(1, lim.body_timeout_ms));
        }
        const auto dl = in_body ? body_dl : header_dl;
        const auto rem = std::chrono::duration_cast<std::chrono::milliseconds>(dl - std::chrono::steady_clock::now()).count();
        if (rem <= 0) {
            out_code = 408;
            out_err = in_body ? "request body deadline exceeded" : "request header deadline exceeded";
            return false;
        }
        cfire_tcp_conn_set_timeout_ms(conn, static_cast<int>(std::clamp<std::int64_t>(rem, 1, 2000000000LL)));
        cfire_owned_str chunk{};
        cfire_error rerr{};
        if (!cfire_tcp_conn_read_text(conn, 65536, &chunk, &rerr)) {
            cfire_error_free(&rerr);
            out_code = 408;
            out_err = in_body ? "request body deadline exceeded" : "request header deadline exceeded";
            return false;
        }
        std::string s = cfire::abi::take_str(chunk);
        if (s.empty()) {
            if (as.buf_.empty() && !as.headers_done_) {
                out_code = 0;
                out_err = "connection closed cleanly";
            } else {
                out_code = 400;
                out_err = "unexpected EOF while reading HTTP request";
            }
            return false;
        }
        as.buf_.append(s);
    }
}

auto invoke_http_handler(const cfire_http_handler_vtable& h, const ParsedReqCpp& req, bool keep_alive) -> std::string {
    cfire_http_req_wire wire_req{};
    fill_req_wire(req, &wire_req);
    cfire_http_resp_wire wire_resp{};
    h.on_req(h.ctx, &wire_req, &wire_resp);
    cfire_http_req_wire_free(&wire_req);

    auto hdrs = unpack_kv_map(wire_resp.packed_headers.ptr, wire_resp.packed_headers.len);
    std::string st_txt(cfire::abi::to_sv(wire_resp.status_text));
    std::string body(cfire::abi::to_sv(wire_resp.body));
    int code = wire_resp.status_code;
    cfire_http_resp_wire_free(&wire_resp);
    return response_to_wire_impl(code, st_txt, body, hdrs, keep_alive);
}

void serve_once_impl(cfire_http_server_s& st, const cfire_http_handler_vtable& handler) {
    cfire_tcp_conn_t conn = nullptr;
    cfire_error cerr{};
    if (!cfire_tcp_listener_accept(st.listener, &conn, &cerr)) {
        cfire_error_free(&cerr);
        return;
    }
    auto own_conn = cfire::scope_exit([&]() {
        if (conn) cfire_tcp_conn_destroy(conn);
    });
    if (st.tls_ctx && cfire_tls_ctx_valid(st.tls_ctx)) {
        cfire_error terr{};
        if (!cfire_tls_ctx_wrap_server(st.tls_ctx, conn, &terr)) {
            cfire_error_free(&terr);
            return;
        }
    }
    cfire_http_assembler_s as(st.limits.max_body_bytes, st.limits.max_header_bytes);
    ParsedReqCpp req;
    std::string rerr;
    int rcode = 0;
    if (!read_next_request_impl(conn, as, st.limits, req, rerr, rcode)) {
        if (rcode != 0) {
            std::string ew = error_wire_str(rcode, rerr);
            std::size_t w = 0;
            cfire_error werr{};
            (void)cfire_tcp_conn_write_text(conn, ew.data(), ew.size(), &w, &werr);
            cfire_error_free(&werr);
        }
        return;
    }
    cfire_owned_str ep{};
    cfire_tcp_conn_remote_addr(conn, &ep);
    req.remote_addr = cfire::abi::take_str(ep);
    if (handler.dispatch_ws) {
        cfire_http_req_wire wire_req{};
        fill_req_wire(req, &wire_req);
        int handled = handler.dispatch_ws(handler.ctx, &wire_req, conn);
        cfire_http_req_wire_free(&wire_req);
        if (handled) return;
    }
    std::string wire = invoke_http_handler(handler, req, false);
    std::size_t w = 0;
    cfire_error werr{};
    (void)cfire_tcp_conn_write_text(conn, wire.data(), wire.size(), &w, &werr);
    cfire_error_free(&werr);
}

auto serve_request_state_impl(cfire_http_server_s& st, LoopConnState& c, const cfire_http_handler_vtable& handler) -> bool {
    int fd = cfire_tcp_conn_fd(c.conn);
    cfire_net_set_nonblocking(fd, 0);
    cfire_tcp_conn_set_timeout_ms(c.conn, std::max(2000, st.limits.body_timeout_ms));

    if (handler.is_ws && handler.dispatch_ws) {
        cfire_http_req_wire wire_req{};
        fill_req_wire(c.req, &wire_req);
        int is_ws = handler.is_ws(handler.ctx, &wire_req);
        if (is_ws) {
            cfire_tcp_conn_t raw_conn = std::exchange(c.conn, nullptr);
            cfire_close_guard_t guard = cfire_tcp_conn_close_guard(raw_conn);
            std::shared_ptr<cfire_tcp_conn_t_s> shared_conn(raw_conn, cfire_tcp_conn_destroy);
            struct WsSessionCtx {
                const cfire_http_handler_vtable* h;
                std::shared_ptr<cfire_tcp_conn_t_s> conn;
                cfire_http_req_wire req;
            };
            auto* wctx = new WsSessionCtx{&handler, shared_conn, wire_req};
            cfire_closure_void cl{
                [](void* p) {
                    auto* x = static_cast<WsSessionCtx*>(p);
                    (void)x->h->dispatch_ws(x->h->ctx, &x->req, x->conn.get());
                },
                wctx,
                [](void* p) {
                    auto* x = static_cast<WsSessionCtx*>(p);
                    cfire_http_req_wire_free(&x->req);
                    delete x;
                }
            };
            if (!st.ws_sessions.start(st.limits.max_websockets, guard, cl)) {
                std::string busy = response_to_wire_impl(503, "Service Unavailable", "503 Service Unavailable", {}, false);
                std::size_t w = 0;
                cfire_error werr{};
                (void)cfire_tcp_conn_write_text(shared_conn.get(), busy.data(), busy.size(), &w, &werr);
                cfire_error_free(&werr);
            }
            return false;
        }
        cfire_http_req_wire_free(&wire_req);
    }

    ++c.served;
    cfire_http_req_wire wire_req{};
    fill_req_wire(c.req, &wire_req);
    cfire_http_resp_wire wire_resp{};
    handler.on_req(handler.ctx, &wire_req, &wire_resp);
    cfire_http_req_wire_free(&wire_req);
    c.req = ParsedReqCpp{};

    auto hdrs = unpack_kv_map(wire_resp.packed_headers.ptr, wire_resp.packed_headers.len);
    std::string st_txt(cfire::abi::to_sv(wire_resp.status_text));
    std::string body(cfire::abi::to_sv(wire_resp.body));
    int code = wire_resp.status_code;
    cfire_http_resp_wire_free(&wire_resp);

    std::string conn_hdr;
    if (auto it = hdrs.find("connection"); it != hdrs.end()) conn_hdr = to_lower_ascii(it->second);
    const bool keep = c.as.keep_alive_ && st.limits.keepalive_timeout_ms > 0 &&
                      c.served < st.limits.max_requests_per_conn &&
                      st.running.load() && !conn_hdr.contains("close");
    std::string wire = response_to_wire_impl(code, st_txt, body, hdrs, keep);
    std::size_t written = 0;
    cfire_error werr{};
    bool ok = cfire_tcp_conn_write_text(c.conn, wire.data(), wire.size(), &written, &werr) != 0;
    cfire_error_free(&werr);
    return ok && keep;
}

void listen_and_serve_impl(cfire_http_server_s& st, const cfire_http_handler_vtable& handler) {
    using clock = std::chrono::steady_clock;
    st.running = true;
    cfire_poller_t poller = cfire_poller_create();
    auto free_poller = cfire::scope_exit([&]() { cfire_poller_destroy(poller); });
    if (!cfire_poller_valid(poller)) {
        while (st.running) serve_once_impl(st, handler);
        return;
    }

    const bool tls = st.tls_ctx && cfire_tls_ctx_valid(st.tls_ctx);
    std::unordered_map<std::uint64_t, std::unique_ptr<LoopConnState>> conns;
    std::uint64_t next_token = 1;
    std::mutex mu;
    std::condition_variable cv;
    std::deque<LoopConnState*> jobs;
    std::vector<std::uint64_t> returned;
    bool closing = false;
    std::vector<std::uint8_t> buf(16384);

    auto best_effort = [](LoopConnState& c, std::string_view wire) {
        std::size_t w = 0;
        cfire_error werr{};
        (void)cfire_tcp_conn_write_text(c.conn, wire.data(), wire.size(), &w, &werr);
        cfire_error_free(&werr);
    };
    auto close_conn = [&](std::uint64_t token) {
        auto it = conns.find(token);
        if (it == conns.end()) return;
        int cfd = cfire_tcp_conn_fd(it->second->conn);
        if (cfd >= 0) cfire_poller_remove(poller, cfd);
        conns.erase(it);
    };
    auto watch = [&](LoopConnState& c, bool want_write) {
        if (c.want_write != want_write) {
            cfire_poller_modify(poller, cfire_tcp_conn_fd(c.conn), c.token, want_write ? 1 : 0);
        }
        c.want_write = want_write;
    };
    auto dispatch = [&](LoopConnState& c) {
        c.req = c.as.take();
        cfire_owned_str ep{};
        cfire_tcp_conn_remote_addr(c.conn, &ep);
        c.req.remote_addr = cfire::abi::take_str(ep);
        {
            std::lock_guard<std::mutex> lk(mu);
            if (jobs.size() < st.limits.max_pending) {
                cfire_poller_remove(poller, cfire_tcp_conn_fd(c.conn));
                c.phase = LoopConnState::Phase::Busy;
                jobs.push_back(&c);
                cv.notify_one();
                return;
            }
        }
        best_effort(c, response_to_wire_impl(503, "Service Unavailable", "503 Service Unavailable", {}, false));
        close_conn(c.token);
    };
    auto advance = [&](LoopConnState& c) -> bool {
        int step_res = c.as.step();
        if (step_res == 1) {
            dispatch(c);
            return false;
        }
        if (step_res == 2) {
            best_effort(c, error_wire_str(c.as.err_status_, c.as.err_msg_));
            close_conn(c.token);
            return false;
        }
        if (!c.in_body && c.as.headers_done_) {
            c.in_body = true;
            c.deadline = clock::now() + std::chrono::milliseconds(st.limits.body_timeout_ms);
        }
        return true;
    };
    auto on_ready = [&](LoopConnState& c) {
        if (c.phase == LoopConnState::Phase::Handshake) {
            int io = cfire_tls_continue_accept(c.conn);
            if (io == CFIRE_NET_IO_OK) c.phase = LoopConnState::Phase::Reading;
            else if (io == CFIRE_NET_IO_WANT_READ) { watch(c, false); return; }
            else if (io == CFIRE_NET_IO_WANT_WRITE) { watch(c, true); return; }
            else { close_conn(c.token); return; }
        }
        for (int round = 0; round < 8; ++round) {
            std::size_t n = 0;
            int io = tls ? cfire_tls_read_some(c.conn, buf.data(), buf.size(), &n)
                         : cfire_net_recv_some(cfire_tcp_conn_fd(c.conn), buf.data(), buf.size(), &n);
            if (io == CFIRE_NET_IO_WANT_READ || io == CFIRE_NET_IO_WANT_WRITE) {
                watch(c, io == CFIRE_NET_IO_WANT_WRITE);
                return;
            }
            if (io != CFIRE_NET_IO_OK) {
                bool had_partial = !c.as.buf_.empty() || c.as.headers_done_;
                if (c.phase == LoopConnState::Phase::Reading && had_partial) {
                    best_effort(c, error_wire_str(400, "unexpected EOF"));
                }
                close_conn(c.token);
                return;
            }
            if (c.phase == LoopConnState::Phase::Idle) {
                c.phase = LoopConnState::Phase::Reading;
                c.deadline = clock::now() + std::chrono::milliseconds(st.limits.header_timeout_ms);
            }
            c.as.buf_.append(reinterpret_cast<const char*>(buf.data()), n);
            if (!advance(c)) return;
        }
        watch(c, false);
    };
    auto accept_all = [&]() {
        while (cfire_tcp_conn_t acc = cfire_tcp_listener_try_accept(st.listener)) {
            if (conns.size() >= st.limits.max_connections) {
                std::string busy = response_to_wire_impl(503, "Service Unavailable", "503 Service Unavailable", {}, false);
                std::size_t w = 0;
                cfire_error werr{};
                (void)cfire_tcp_conn_write_text(acc, busy.data(), busy.size(), &w, &werr);
                cfire_error_free(&werr);
                cfire_tcp_conn_destroy(acc);
                continue;
            }
            cfire_net_set_nonblocking(cfire_tcp_conn_fd(acc), 1);
            auto c = std::make_unique<LoopConnState>(acc, st.limits.max_body_bytes, st.limits.max_header_bytes);
            c->token = next_token++;
            c->deadline = clock::now() + std::chrono::milliseconds(st.limits.header_timeout_ms);
            if (tls) {
                if (!cfire_tls_ctx_begin_accept(st.tls_ctx, c->conn)) continue;
                c->phase = LoopConnState::Phase::Handshake;
            }
            cfire_poller_add(poller, cfire_tcp_conn_fd(c->conn), c->token, 0);
            conns.emplace(c->token, std::move(c));
        }
    };
    auto resume = [&](LoopConnState& c) {
        if (!c.conn) return;
        cfire_net_set_nonblocking(cfire_tcp_conn_fd(c.conn), 1);
        c.in_body = false;
        c.want_write = false;
        bool has_started = !c.as.buf_.empty() || c.as.headers_done_;
        c.phase = has_started ? LoopConnState::Phase::Reading : LoopConnState::Phase::Idle;
        c.deadline = clock::now() + std::chrono::milliseconds(
            c.phase == LoopConnState::Phase::Idle ? st.limits.keepalive_timeout_ms : st.limits.header_timeout_ms);
        cfire_poller_add(poller, cfire_tcp_conn_fd(c.conn), c.token, 0);
        if (has_started && !advance(c)) return;
        if (tls && cfire_tls_pending(c.conn) > 0) on_ready(c);
    };

    std::vector<std::thread> pool;
    const std::size_t n_workers = std::max<std::size_t>(1, st.limits.workers);
    pool.reserve(n_workers);
    for (std::size_t i = 0; i < n_workers; ++i) {
        pool.emplace_back([&]() {
            for (;;) {
                LoopConnState* c = nullptr;
                {
                    std::unique_lock<std::mutex> lk(mu);
                    cv.wait(lk, [&]() { return closing || !jobs.empty(); });
                    if (jobs.empty()) return;
                    c = jobs.front();
                    jobs.pop_front();
                }
                c->keep = serve_request_state_impl(st, *c, handler);
                {
                    std::lock_guard<std::mutex> lk(mu);
                    returned.push_back(c->token);
                }
                cfire_poller_wake(poller);
            }
        });
    }

    int lfd = cfire_tcp_listener_fd(st.listener);
    if (lfd >= 0) {
        cfire_net_set_nonblocking(lfd, 1);
        cfire_poller_add(poller, lfd, 0, 0);
    }
    struct LoopWakeCtx {
        cfire_poller_t poller;
        std::atomic<bool> queued{true};
    } lwc{poller, true};
    cfire_tcp_listener_set_wake_hook(st.listener, cfire_closure_void{
        [](void* p) {
            auto* x = static_cast<LoopWakeCtx*>(p);
            x->queued = true;
            cfire_poller_wake(x->poller);
        },
        &lwc,
        nullptr
    });

    constexpr auto kSweep = std::chrono::milliseconds(100);
    auto next_sweep = clock::now() + kSweep;
    while (st.running) {
        const auto wait_ms = std::chrono::duration_cast<std::chrono::milliseconds>(next_sweep - clock::now()).count();
        std::size_t ev_len = 0;
        const cfire_poll_event* evs = cfire_poller_wait(poller, static_cast<int>(std::clamp<long long>(wait_ms, 0, 100)), &ev_len);
        bool accept_now = lwc.queued.exchange(false);
        for (std::size_t i = 0; i < ev_len; ++i) {
            if (evs[i].token == 0) {
                accept_now = true;
                continue;
            }
            auto it = conns.find(evs[i].token);
            if (it != conns.end() && it->second->phase != LoopConnState::Phase::Busy) {
                on_ready(*it->second);
            }
        }
        if (accept_now) accept_all();

        std::vector<std::uint64_t> back;
        {
            std::lock_guard<std::mutex> lk(mu);
            back.swap(returned);
        }
        for (auto tok : back) {
            auto it = conns.find(tok);
            if (it == conns.end()) continue;
            if (it->second->keep && st.running) resume(*it->second);
            else conns.erase(it);
        }

        const auto now = clock::now();
        if (now >= next_sweep) {
            next_sweep = now + kSweep;
            std::vector<std::uint64_t> expired;
            for (const auto& [tok, c] : conns) {
                if (c->phase != LoopConnState::Phase::Busy && now >= c->deadline) expired.push_back(tok);
            }
            for (auto tok : expired) {
                auto& c = *conns.at(tok);
                if (c.phase == LoopConnState::Phase::Reading) {
                    best_effort(c, error_wire_str(408, c.in_body ? "request body deadline exceeded" : "request header deadline exceeded"));
                }
                close_conn(tok);
            }
        }
    }

    cfire_tcp_listener_set_wake_hook(st.listener, cfire_closure_void{nullptr, nullptr, nullptr});
    {
        std::lock_guard<std::mutex> lk(mu);
        closing = true;
    }
    cv.notify_all();
    for (auto& t : pool) t.join();
    conns.clear();
    if (lfd >= 0) cfire_net_set_nonblocking(lfd, 0);
    st.ws_sessions.shutdown_all();
    st.ws_sessions.join_all();
}

} // namespace

extern "C" {

void cfire_http_req_wire_free(cfire_http_req_wire* r) {
    if (!r) return;
    cfire_owned_str_free(&r->method);
    cfire_owned_str_free(&r->path);
    cfire_owned_str_free(&r->raw_query);
    cfire_owned_str_free(&r->body);
    cfire_owned_str_free(&r->remote_addr);
    cfire_owned_bytes_free(&r->packed_headers);
    cfire_owned_bytes_free(&r->packed_query_params);
    cfire_owned_bytes_free(&r->packed_params);
    std::memset(r, 0, sizeof(*r));
}

void cfire_http_resp_wire_free(cfire_http_resp_wire* r) {
    if (!r) return;
    cfire_owned_str_free(&r->status_text);
    cfire_owned_str_free(&r->body);
    cfire_owned_bytes_free(&r->packed_headers);
    std::memset(r, 0, sizeof(*r));
}

void cfire_http_status_text(int code, cfire_owned_str* out) {
    if (!out) return;
    auto sv = status_text_impl(code);
    *out = cfire_owned_str_copy(sv.data(), sv.size());
}

void cfire_http_strip_crlf(const char* s, size_t len, cfire_owned_str* out) {
    if (!out) return;
    std::string r = strip_crlf_impl((s && len > 0) ? std::string_view(s, len) : std::string_view{});
    *out = cfire_owned_str_copy(r.data(), r.size());
}

int cfire_http_is_reserved_header(const char* lower_name, size_t len) {
    std::string_view sv = (lower_name && len > 0) ? std::string_view(lower_name, len) : std::string_view{};
    return is_reserved_header_impl(sv) ? 1 : 0;
}

void cfire_http_decode_chunked_body(const char* s, size_t len, cfire_owned_str* out) {
    if (!out) return;
    std::string r = decode_chunked_impl((s && len > 0) ? std::string_view(s, len) : std::string_view{});
    *out = cfire_owned_str_copy(r.data(), r.size());
}

int cfire_http_parse_response(const char* raw, size_t len, cfire_http_resp_wire* out, cfire_error* out_err) {
    std::string_view sv = (raw && len > 0) ? std::string_view(raw, len) : std::string_view{};
    std::string err;
    auto res = parse_response_impl(sv, err);
    if (!res) {
        cfire::abi::set_err(out_err, err, 400);
        return 0;
    }
    fill_resp_wire(*res, out);
    return 1;
}

int cfire_http_parse_request(const char* raw, size_t len, cfire_http_req_wire* out, cfire_error* out_err) {
    std::string_view sv = (raw && len > 0) ? std::string_view(raw, len) : std::string_view{};
    std::string err;
    int code = 400;
    auto res = parse_request_impl(sv, err, code);
    if (!res) {
        cfire::abi::set_err(out_err, err, code);
        return 0;
    }
    fill_req_wire(*res, out);
    return 1;
}

void cfire_http_response_to_wire(
    int status_code,
    const char* status_text,
    size_t status_text_len,
    const char* body,
    size_t body_len,
    const uint8_t* packed_headers,
    size_t packed_headers_len,
    int keep_alive,
    cfire_owned_str* out_wire
) {
    if (!out_wire) return;
    auto hdrs = unpack_kv_map(packed_headers, packed_headers_len);
    std::string_view st = (status_text && status_text_len > 0) ? std::string_view(status_text, status_text_len) : std::string_view{};
    std::string_view b = (body && body_len > 0) ? std::string_view(body, body_len) : std::string_view{};
    std::string w = response_to_wire_impl(status_code, st, b, hdrs, keep_alive != 0);
    *out_wire = cfire_owned_str_copy(w.data(), w.size());
}

cfire_http_assembler_t cfire_http_assembler_create(size_t max_body_bytes, size_t max_header_bytes) {
    return new cfire_http_assembler_s(max_body_bytes, max_header_bytes);
}

void cfire_http_assembler_destroy(cfire_http_assembler_t as) {
    delete as;
}

void cfire_http_assembler_feed(cfire_http_assembler_t as, const char* data, size_t len) {
    if (as && data && len > 0) as->buf_.append(data, len);
}

int cfire_http_assembler_step(cfire_http_assembler_t as) {
    return as ? as->step() : 2;
}

void cfire_http_assembler_take(cfire_http_assembler_t as, cfire_http_req_wire* out) {
    if (!as) return;
    fill_req_wire(as->take(), out);
}

int cfire_http_assembler_keep_alive(cfire_http_assembler_t as) { return (as && as->keep_alive_) ? 1 : 0; }
int cfire_http_assembler_started(cfire_http_assembler_t as) {
    return (as && (!as->buf_.empty() || as->headers_done_)) ? 1 : 0;
}
int cfire_http_assembler_headers_done(cfire_http_assembler_t as) { return (as && as->headers_done_) ? 1 : 0; }
int cfire_http_assembler_error_status(cfire_http_assembler_t as) { return as ? as->err_status_ : 400; }

void cfire_http_assembler_error_message(cfire_http_assembler_t as, cfire_owned_str* out) {
    if (!out) return;
    if (!as) { *out = cfire_owned_str{}; return; }
    *out = cfire_owned_str_copy(as->err_msg_.data(), as->err_msg_.size());
}

void cfire_http_assembler_eof_error(cfire_http_assembler_t as, int* out_code, cfire_owned_str* out_msg) {
    bool partial = as && (!as->buf_.empty() || as->headers_done_);
    if (out_code) *out_code = partial ? 400 : 0;
    if (out_msg) {
        std::string_view m = partial ? "unexpected EOF while reading HTTP request" : "connection closed cleanly";
        *out_msg = cfire_owned_str_copy(m.data(), m.size());
    }
}

void cfire_http_assembler_take_tail(cfire_http_assembler_t as, cfire_owned_bytes* out) {
    if (!out) return;
    *out = cfire_owned_bytes{};
    if (!as || as->buf_.empty()) return;
    *out = cfire_owned_bytes_copy(reinterpret_cast<const std::uint8_t*>(as->buf_.data()), as->buf_.size());
    as->buf_.clear();
}

int cfire_http_read_next_request(
    cfire_tcp_conn_t conn,
    cfire_http_assembler_t as,
    const cfire_http_server_limits* lim,
    cfire_http_req_wire* out,
    cfire_error* out_err
) {
    if (!conn || !as || !lim) return 0;
    ParsedReqCpp req;
    std::string err;
    int code = 0;
    if (!read_next_request_impl(conn, *as, *lim, req, err, code)) {
        cfire::abi::set_err(out_err, err, code);
        return 0;
    }
    fill_req_wire(req, out);
    return 1;
}

int cfire_http_read_request(
    cfire_tcp_conn_t conn,
    const cfire_http_server_limits* lim,
    cfire_http_req_wire* out,
    cfire_error* out_err
) {
    if (!conn || !lim) return 0;
    cfire_http_assembler_s as(lim->max_body_bytes, lim->max_header_bytes);
    return cfire_http_read_next_request(conn, &as, lim, out, out_err);
}

int cfire_http_request(
    const char* method, size_t method_len,
    const char* url, size_t url_len,
    const char* body, size_t body_len,
    const char* content_type, size_t ct_len,
    const uint8_t* packed_headers, size_t packed_headers_len,
    int verify_peer,
    const char* ca_file, size_t ca_len,
    int64_t timeout_ms,
    size_t max_response_bytes,
    cfire_http_resp_wire* out_resp,
    cfire_error* out_err
) {
    auto hdrs = unpack_kv_map(packed_headers, packed_headers_len);
    std::string err;
    int code = 502;
    auto res = http_request_impl(
        std::string_view(method ? method : "", method_len),
        std::string_view(url ? url : "", url_len),
        std::string_view(body ? body : "", body_len),
        std::string_view(content_type ? content_type : "", ct_len),
        hdrs, verify_peer != 0,
        std::string_view(ca_file ? ca_file : "", ca_len),
        timeout_ms, max_response_bytes, err, code);
    if (!res) {
        cfire::abi::set_err(out_err, err, code);
        return 0;
    }
    fill_resp_wire(*res, out_resp);
    return 1;
}

int cfire_http_request_apple_foundation(
    const char* method, size_t method_len,
    const char* url, size_t url_len,
    const char* body, size_t body_len,
    const char* content_type, size_t ct_len,
    const uint8_t* packed_headers, size_t packed_headers_len,
    int64_t timeout_ms,
    size_t max_response_bytes,
    cfire_http_resp_wire* out_resp,
    cfire_error* out_err
) {
#if defined(__APPLE__)
    auto hdrs = unpack_kv_map(packed_headers, packed_headers_len);
    std::string err;
    int code = 502;
    auto res = request_apple_foundation_impl(
        std::string_view(method ? method : "", method_len),
        std::string_view(url ? url : "", url_len),
        std::string_view(body ? body : "", body_len),
        std::string_view(content_type ? content_type : "", ct_len),
        hdrs, timeout_ms, max_response_bytes, err, code);
    if (!res) {
        cfire::abi::set_err(out_err, err, code);
        return 0;
    }
    fill_resp_wire(*res, out_resp);
    return 1;
#else
    (void)method; (void)method_len; (void)url; (void)url_len;
    (void)body; (void)body_len; (void)content_type; (void)ct_len;
    (void)packed_headers; (void)packed_headers_len;
    (void)timeout_ms; (void)max_response_bytes; (void)out_resp;
    cfire::abi::set_err(out_err, "NSURLSession is only available on Apple platforms", 501);
    return 0;
#endif
}

int cfire_http_post_sse(
    const char* url_ptr, size_t url_len,
    const char* body_ptr, size_t body_len,
    const uint8_t* packed_headers, size_t packed_headers_len,
    int verify_peer,
    const char* ca_ptr, size_t ca_len,
    int64_t timeout_ms,
    cfire_http_sse_event_cb on_event,
    void* user_ctx,
    cfire_http_resp_wire* out_resp,
    cfire_error* out_err
) {
    std::string_view url_str(url_ptr ? url_ptr : "", url_len);
    std::string_view body(body_ptr ? body_ptr : "", body_len);
    auto extra_headers = unpack_kv_map(packed_headers, packed_headers_len);

    struct SseCur { std::string event, id, data; } cur_ev;
    bool stop_flag = false;
    auto dispatch_sse_text = [&](std::string_view text, ParsedRespCpp& res_acc) -> std::size_t {
        std::size_t pos = 0;
        while (pos < text.size() && !stop_flag) {
            std::size_t nl = text.find('\n', pos);
            if (nl == std::string_view::npos) break;
            std::string_view line = text.substr(pos, nl - pos);
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            pos = nl + 1;
            if (line.empty()) {
                if (!cur_ev.data.empty() || !cur_ev.event.empty()) {
                    res_acc.body += cur_ev.data + "\n";
                    if (on_event && !on_event(user_ctx,
                                               cur_ev.event.data(), cur_ev.event.size(),
                                               cur_ev.id.data(), cur_ev.id.size(),
                                               cur_ev.data.data(), cur_ev.data.size())) {
                        stop_flag = true;
                    }
                    cur_ev = SseCur{};
                }
                continue;
            }
            if (line.starts_with(':')) continue;
            if (line.starts_with("event:")) {
                cur_ev.event = std::string(trim_ascii(line.substr(6)));
            } else if (line.starts_with("id:")) {
                cur_ev.id = std::string(trim_ascii(line.substr(3)));
            } else if (line.starts_with("data:")) {
                std::string_view v = line.substr(5);
                if (!v.empty() && v.front() == ' ') v.remove_prefix(1);
                if (!cur_ev.data.empty()) cur_ev.data += "\n";
                cur_ev.data.append(v);
            }
        }
        return pos;
    };

#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    extra_headers["Accept"] = "text/event-stream";
    std::string err;
    int code = 502;
    auto res = http_request_impl("POST", url_str, body, "application/json", extra_headers, verify_peer != 0,
                                 std::string_view(ca_ptr ? ca_ptr : "", ca_len), timeout_ms, 0, err, code);
    if (!res) {
        cfire::abi::set_err(out_err, err, code);
        return 0;
    }
    std::string raw_sse = std::move(res->body);
    if (!raw_sse.ends_with("\n\n")) raw_sse += "\n\n";
    res->body.clear();
    (void)dispatch_sse_text(raw_sse, *res);
    fill_resp_wire(*res, out_resp);
    return 1;
#else
    if (timeout_ms < 0) {
        cfire::abi::set_err(out_err, "http request timed out", 408);
        return 0;
    }
    const bool has_deadline = (timeout_ms != 0);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(has_deadline ? timeout_ms : 0);
    auto rem_ms = [&]() -> std::int64_t {
        if (!has_deadline) return 0;
        return std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
    };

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
    if (!cfire_net_connect_tcp_timeout(host.data(), host.size(), port, has_deadline ? std::max<std::int64_t>(1, rem_ms()) : 0, &conn, &cerr)) {
        cfire::abi::set_err(out_err, cfire::abi::to_sv(cerr.message), cerr.code != 0 ? cerr.code : 502);
        cfire_error_free(&cerr);
        return 0;
    }
    auto close_conn = cfire::scope_exit([&]() {
        if (conn) cfire_tcp_conn_destroy(conn);
    });

    if (scheme == "https") {
        if (has_deadline) {
            std::int64_t r = rem_ms();
            if (r <= 0) {
                cfire::abi::set_err(out_err, "http request timed out", 408);
                return 0;
            }
            cfire_tcp_conn_set_timeout_ms(conn, static_cast<int>(std::clamp<std::int64_t>(r, 1, 2000000000LL)));
        }
        cfire_error terr{};
        if (!cfire_tls_wrap_client(conn, host.data(), host.size(), verify_peer ? 1 : 0, ca_ptr, ca_len, &terr)) {
            std::string tmsg(cfire::abi::to_sv(terr.message));
            cfire_error_free(&terr);
            cfire::abi::set_err(out_err, (has_deadline && rem_ms() <= 0) ? "http request timed out" : tmsg,
                                (has_deadline && rem_ms() <= 0) ? 408 : 502);
            return 0;
        }
    }

    std::string full_path = path;
    if (!query.empty()) full_path += "?" + query;
    std::string req;
    req += std::format("POST {} HTTP/1.1\r\n", strip_crlf_impl(full_path));
    req += std::format("Host: {}\r\n", strip_crlf_impl(host));
    req += "Connection: close\r\n";
    req += "Accept: text/event-stream\r\n";
    req += "Content-Type: application/json\r\n";
    req += std::format("Content-Length: {}\r\n", body.size());
    for (const auto& [k, v] : extra_headers) {
        std::string lk = to_lower_ascii(strip_crlf_impl(k));
        if (is_reserved_header_impl(lk) || lk == "accept" || lk == "content-type" || lk == "host" || lk == "content-length" || lk == "connection") continue;
        req += std::format("{}: {}\r\n", strip_crlf_impl(k), strip_crlf_impl(v));
    }
    req += "\r\n";
    req += body;

    if (has_deadline) {
        std::int64_t r = rem_ms();
        if (r <= 0) {
            cfire::abi::set_err(out_err, "http request timed out", 408);
            return 0;
        }
        cfire_tcp_conn_set_timeout_ms(conn, static_cast<int>(std::clamp<std::int64_t>(r, 1, 2000000000LL)));
    }
    std::size_t written = 0;
    cfire_error werr{};
    if (!cfire_tcp_conn_write_text(conn, req.data(), req.size(), &written, &werr)) {
        cfire::abi::set_err(out_err, (has_deadline && rem_ms() <= 0) ? "http request timed out" : cfire::abi::to_sv(werr.message),
                            (has_deadline && rem_ms() <= 0) ? 408 : 502);
        cfire_error_free(&werr);
        return 0;
    }

    std::string raw_buf;
    std::size_t hdr_end = std::string::npos;
    std::size_t body_offset = 0;
    std::string cerr_str;
    int cerr_code = 502;
    for (;;) {
        std::string chunk;
        if (!client_read_chunk_impl(conn, has_deadline, deadline, chunk, cerr_str, cerr_code)) {
            cfire::abi::set_err(out_err, cerr_str, cerr_code);
            return 0;
        }
        if (chunk.empty()) break;
        raw_buf.append(chunk);
        if (auto p = raw_buf.find("\r\n\r\n"); p != std::string::npos) {
            hdr_end = p;
            body_offset = p + 4;
            break;
        }
        if (auto p = raw_buf.find("\n\n"); p != std::string::npos) {
            hdr_end = p;
            body_offset = p + 2;
            break;
        }
    }
    if (hdr_end == std::string::npos) {
        cfire::abi::set_err(out_err, "SSE response missing HTTP header delimiter", 502);
        return 0;
    }
    std::string perr;
    auto parsed_hdr = parse_response_impl(std::string_view(raw_buf).substr(0, body_offset), perr);
    if (!parsed_hdr) {
        cfire::abi::set_err(out_err, perr, 502);
        return 0;
    }
    ParsedRespCpp res = std::move(*parsed_hdr);
    std::string stream_buf = raw_buf.substr(body_offset);
    bool is_chunked = res.headers.contains("transfer-encoding") && to_lower_ascii(res.headers["transfer-encoding"]).contains("chunked");
    if (res.status_code >= 400) {
        for (;;) {
            std::string chunk;
            if (!client_read_chunk_impl(conn, has_deadline, deadline, chunk, cerr_str, cerr_code)) {
                cfire::abi::set_err(out_err, cerr_str, cerr_code);
                return 0;
            }
            if (chunk.empty()) break;
            stream_buf.append(chunk);
        }
        res.body = is_chunked ? decode_chunked_impl(stream_buf) : std::move(stream_buf);
        fill_resp_wire(res, out_resp);
        return 1;
    }

    bool chunked_done = false;
    std::string sse_pending;
    auto process_raw = [&]() {
        if (is_chunked) {
            std::size_t pos = 0;
            while (pos < stream_buf.size()) {
                std::size_t crlf = stream_buf.find("\r\n", pos);
                std::size_t dlen = 2;
                if (crlf == std::string::npos) { crlf = stream_buf.find('\n', pos); dlen = 1; }
                if (crlf == std::string::npos) break;
                std::string_view hex_sv = trim_ascii(std::string_view(stream_buf).substr(pos, crlf - pos));
                if (auto semi = hex_sv.find(';'); semi != std::string_view::npos) hex_sv = trim_ascii(hex_sv.substr(0, semi));
                if (hex_sv.empty()) { pos = crlf + dlen; continue; }
                std::size_t clen = 0;
                bool ok = true;
                for (char c : hex_sv) {
                    clen <<= 4;
                    if (c >= '0' && c <= '9') clen |= static_cast<std::size_t>(c - '0');
                    else if (c >= 'a' && c <= 'f') clen |= static_cast<std::size_t>(c - 'a' + 10);
                    else if (c >= 'A' && c <= 'F') clen |= static_cast<std::size_t>(c - 'A' + 10);
                    else { ok = false; break; }
                }
                if (!ok) { sse_pending.append(stream_buf.substr(pos)); pos = stream_buf.size(); break; }
                if (clen == 0) { pos = stream_buf.size(); chunked_done = true; break; }
                std::size_t dstart = crlf + dlen;
                if (dstart + clen + dlen > stream_buf.size()) break;
                sse_pending.append(stream_buf.data() + dstart, clen);
                pos = dstart + clen;
                if (pos + 2 <= stream_buf.size() && stream_buf[pos] == '\r' && stream_buf[pos + 1] == '\n') pos += 2;
                else if (pos < stream_buf.size() && stream_buf[pos] == '\n') pos += 1;
            }
            if (pos > 0) stream_buf.erase(0, pos);
        } else {
            sse_pending.append(stream_buf);
            stream_buf.clear();
        }
        std::size_t consumed = dispatch_sse_text(sse_pending, res);
        if (consumed > 0) sse_pending.erase(0, consumed);
    };

    process_raw();
    while (!stop_flag && !chunked_done) {
        std::string chunk;
        if (!client_read_chunk_impl(conn, has_deadline, deadline, chunk, cerr_str, cerr_code)) {
            cfire::abi::set_err(out_err, cerr_str, cerr_code);
            return 0;
        }
        if (chunk.empty()) break;
        stream_buf.append(chunk);
        process_raw();
    }
    if (!stop_flag && (!sse_pending.empty() || !cur_ev.data.empty())) {
        sse_pending += "\n\n";
        (void)dispatch_sse_text(sse_pending, res);
    }
    fill_resp_wire(res, out_resp);
    return 1;
#endif
}

cfire_http_sessions_t cfire_http_sessions_create(void) { return new cfire_http_sessions_s{}; }
void cfire_http_sessions_destroy(cfire_http_sessions_t s) { delete s; }
int cfire_http_sessions_start(cfire_http_sessions_t s, size_t cap, cfire_close_guard_t guard, cfire_closure_void fn) {
    if (!s) {
        if (fn.drop) fn.drop(fn.ctx);
        return 0;
    }
    return s->start(cap, guard, fn) ? 1 : 0;
}
void cfire_http_sessions_shutdown_all(cfire_http_sessions_t s) { if (s) s->shutdown_all(); }
void cfire_http_sessions_join_all(cfire_http_sessions_t s) { if (s) s->join_all(); }
size_t cfire_http_sessions_live(cfire_http_sessions_t s) { return s ? s->live() : 0; }

cfire_http_server_t cfire_http_server_create(cfire_tcp_listener_t listener, cfire_tls_ctx_t tls_ctx) {
    auto* srv = new cfire_http_server_s{};
    srv->listener = listener;
    if (tls_ctx) {
        cfire_tls_ctx_retain(tls_ctx);
        srv->tls_ctx = tls_ctx;
    }
    return srv;
}

void cfire_http_server_destroy(cfire_http_server_t srv) {
    delete srv;
}

uint16_t cfire_http_server_port(cfire_http_server_t srv) {
    return (srv && srv->listener) ? cfire_tcp_listener_port(srv->listener) : 0;
}

int cfire_http_server_is_tls(cfire_http_server_t srv) {
    return (srv && srv->tls_ctx && cfire_tls_ctx_valid(srv->tls_ctx)) ? 1 : 0;
}

void cfire_http_server_enable_tls(cfire_http_server_t srv, cfire_tls_ctx_t tls_ctx) {
    if (!srv) return;
    if (srv->tls_ctx) cfire_tls_ctx_release(std::exchange(srv->tls_ctx, nullptr));
    if (tls_ctx) {
        cfire_tls_ctx_retain(tls_ctx);
        srv->tls_ctx = tls_ctx;
    }
}

int cfire_http_server_enable_tls_files(cfire_http_server_t srv, const char* cert, size_t cert_len, const char* key, size_t key_len, cfire_error* out_err) {
    if (!srv) {
        cfire::abi::set_err(out_err, "server is moved-from");
        return 0;
    }
    cfire_tls_ctx_t ctx = nullptr;
    if (!cfire_tls_ctx_from_files(cert, cert_len, key, key_len, &ctx, out_err)) return 0;
    if (srv->tls_ctx) cfire_tls_ctx_release(std::exchange(srv->tls_ctx, nullptr));
    srv->tls_ctx = ctx;
    return 1;
}

int cfire_http_server_enable_tls_pem(cfire_http_server_t srv, const char* cert, size_t cert_len, const char* key, size_t key_len, cfire_error* out_err) {
    if (!srv) {
        cfire::abi::set_err(out_err, "server is moved-from");
        return 0;
    }
    cfire_tls_ctx_t ctx = nullptr;
    if (!cfire_tls_ctx_from_pem(cert, cert_len, key, key_len, &ctx, out_err)) return 0;
    if (srv->tls_ctx) cfire_tls_ctx_release(std::exchange(srv->tls_ctx, nullptr));
    srv->tls_ctx = ctx;
    return 1;
}

void cfire_http_server_set_limits(cfire_http_server_t srv, const cfire_http_server_limits* lim) {
    if (!srv || !lim) return;
    srv->limits = *lim;
    if (srv->limits.workers == 0) srv->limits.workers = 4;
    if (srv->limits.max_connections == 0) srv->limits.max_connections = 10000;
}

void cfire_http_server_get_limits(cfire_http_server_t srv, cfire_http_server_limits* out) {
    if (!out) return;
    if (!srv) {
        *out = cfire_http_server_limits{10000, 30000, 5000, 65536, 10485760, 4, 10000, 256, 1000, 1024};
    } else {
        *out = srv->limits;
    }
}

size_t cfire_http_server_websocket_sessions(cfire_http_server_t srv) {
    return srv ? srv->ws_sessions.live() : 0;
}

void cfire_http_server_stop(cfire_http_server_t srv) {
    if (srv) srv->stop();
}

void cfire_http_server_serve_once(cfire_http_server_t srv, cfire_http_handler_vtable handler) {
    if (srv) serve_once_impl(*srv, handler);
    if (handler.drop) handler.drop(handler.ctx);
}

void cfire_http_server_listen_and_serve(cfire_http_server_t srv, cfire_http_handler_vtable handler) {
    if (srv) listen_and_serve_impl(*srv, handler);
    if (handler.drop) handler.drop(handler.ctx);
}

void cfire_http_server_serve_in_background(cfire_http_server_t srv, cfire_http_handler_vtable handler) {
    if (!srv) {
        if (handler.drop) handler.drop(handler.ctx);
        return;
    }
    srv->stop();
    srv->bg_handler = handler;
    srv->running = true;
    srv->worker = std::thread([srv]() {
        listen_and_serve_impl(*srv, srv->bg_handler);
    });
}

} // extern "C"

namespace {

struct RouterClosureHolder {
    cfire_closure_void cl{};
    RouterClosureHolder() = default;
    explicit RouterClosureHolder(cfire_closure_void c) noexcept : cl(c) {}
    ~RouterClosureHolder() { reset(); }
    RouterClosureHolder(const RouterClosureHolder&) = delete;
    auto operator=(const RouterClosureHolder&) -> RouterClosureHolder& = delete;
    RouterClosureHolder(RouterClosureHolder&& o) noexcept
        : cl(std::exchange(o.cl, cfire_closure_void{nullptr, nullptr, nullptr})) {}
    auto operator=(RouterClosureHolder&& o) noexcept -> RouterClosureHolder& {
        if (this != &o) {
            reset();
            cl = std::exchange(o.cl, cfire_closure_void{nullptr, nullptr, nullptr});
        }
        return *this;
    }
    void reset() noexcept {
        if (cl.drop) cl.drop(cl.ctx);
        cl = {};
    }
};

struct RouterRouteEntry {
    std::string method;
    std::string pattern;
    std::vector<std::string> segments;
    cfire_http_route_tramp tramp{nullptr};
    RouterClosureHolder cl;
};

struct RouterWsRouteEntry {
    std::string pattern;
    std::vector<std::string> segments;
    cfire_http_ws_route_tramp tramp{nullptr};
    RouterClosureHolder cl;
};

struct RouterMwEntry {
    cfire_http_mw_tramp tramp{nullptr};
    RouterClosureHolder cl;
};

struct RouterNotFoundEntry {
    cfire_http_route_tramp tramp{nullptr};
    RouterClosureHolder cl;
};

auto router_split_path(std::string_view path) -> std::vector<std::string> {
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

auto router_match_route(
    const std::vector<std::string>& route_segs,
    const std::vector<std::string>& req_segs,
    std::unordered_map<std::string, std::string>& out_params
) -> bool {
    std::size_t r_idx = 0, p_idx = 0;
    while (r_idx < route_segs.size() && p_idx < req_segs.size()) {
        const auto& r_seg = route_segs[r_idx];
        if (!r_seg.empty() && r_seg.front() == '*') {
            std::string name = r_seg.substr(1);
            std::string val;
            for (std::size_t i = p_idx; i < req_segs.size(); ++i) {
                if (!val.empty()) val += "/";
                val += req_segs[i];
            }
            if (!name.empty()) out_params[name] = val;
            return true;
        }
        if (!r_seg.empty() && r_seg.front() == ':') {
            out_params[r_seg.substr(1)] = req_segs[p_idx];
            ++r_idx;
            ++p_idx;
        } else if (r_seg == req_segs[p_idx]) {
            ++r_idx;
            ++p_idx;
        } else {
            return false;
        }
    }
    if (r_idx < route_segs.size() && !route_segs[r_idx].empty() && route_segs[r_idx].front() == '*') {
        std::string name = route_segs[r_idx].substr(1);
        if (!name.empty()) out_params[name] = "";
        return true;
    }
    return r_idx == route_segs.size() && p_idx == req_segs.size();
}

auto clone_req_wire_cpp(const cfire_http_req_wire* src) -> cfire_http_req_wire {
    cfire_http_req_wire w{};
    if (!src) {
        w.method = cfire_owned_str_copy("GET", 3);
        w.path = cfire_owned_str_copy("/", 1);
        return w;
    }
    w.method = cfire_owned_str_copy(src->method.ptr ? src->method.ptr : "", src->method.len);
    w.path = cfire_owned_str_copy(src->path.ptr ? src->path.ptr : "", src->path.len);
    w.raw_query = cfire_owned_str_copy(src->raw_query.ptr ? src->raw_query.ptr : "", src->raw_query.len);
    w.body = cfire_owned_str_copy(src->body.ptr ? src->body.ptr : "", src->body.len);
    w.remote_addr = cfire_owned_str_copy(src->remote_addr.ptr ? src->remote_addr.ptr : "", src->remote_addr.len);
    w.packed_headers = cfire_owned_bytes_copy(src->packed_headers.ptr, src->packed_headers.len);
    w.packed_query_params = cfire_owned_bytes_copy(src->packed_query_params.ptr, src->packed_query_params.len);
    w.packed_params = cfire_owned_bytes_copy(src->packed_params.ptr, src->packed_params.len);
    return w;
}

void split_query_in_req_wire(cfire_http_req_wire& rw) {
    std::string_view psv(rw.path.ptr ? rw.path.ptr : "", rw.path.len);
    std::size_t qm = psv.find('?');
    if (qm == std::string_view::npos) return;
    std::string clean_path(psv.substr(0, qm));
    std::string qstr(psv.substr(qm + 1));
    cfire_owned_str_free(&rw.path);
    rw.path = cfire_owned_str_copy(clean_path.data(), clean_path.size());
    if (rw.raw_query.len == 0) {
        cfire_owned_str_free(&rw.raw_query);
        rw.raw_query = cfire_owned_str_copy(qstr.data(), qstr.size());
    }
    auto qp = unpack_kv_map(rw.packed_query_params.ptr, rw.packed_query_params.len);
    std::string_view qsv = qstr;
    std::size_t pos = 0;
    while (pos < qsv.size()) {
        std::size_t next_amp = qsv.find('&', pos);
        if (next_amp == std::string_view::npos) next_amp = qsv.size();
        std::string_view pair = qsv.substr(pos, next_amp - pos);
        if (auto eq = pair.find('='); eq != std::string_view::npos) {
            qp[url_decode_str(pair.substr(0, eq))] = url_decode_str(pair.substr(eq + 1));
        } else if (!pair.empty()) {
            qp[url_decode_str(pair)] = "";
        }
        pos = next_amp + 1;
    }
    cfire_owned_bytes_free(&rw.packed_query_params);
    rw.packed_query_params = pack_kv_map(qp);
}

void set_text_resp_wire(
    cfire_http_resp_wire* out_resp,
    int code,
    std::string_view body,
    const std::unordered_map<std::string, std::string>& extra_hdrs = {}
) {
    if (!out_resp) return;
    out_resp->status_code = code;
    cfire_http_status_text(code, &out_resp->status_text);
    out_resp->body = cfire_owned_str_copy(body.data(), body.size());
    auto hdrs = extra_hdrs;
    if (!hdrs.contains("content-type")) {
        hdrs.emplace("content-type", "text/plain; charset=utf-8");
    }
    out_resp->packed_headers = pack_kv_map(hdrs);
}

} // namespace

struct cfire_http_router_s {
    std::atomic<std::uint64_t> refcount{1};
    std::vector<RouterRouteEntry> routes;
    std::vector<RouterWsRouteEntry> ws_routes;
    std::vector<RouterMwEntry> middlewares;
    std::optional<RouterNotFoundEntry> not_found;
};

extern "C" {

cfire_http_router_t cfire_http_router_create(void) {
    return new cfire_http_router_s{};
}

cfire_http_router_t cfire_http_router_retain(cfire_http_router_t r) {
    if (r) r->refcount.fetch_add(1, std::memory_order_relaxed);
    return r;
}

void cfire_http_router_release(cfire_http_router_t r) {
    if (r && r->refcount.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        delete r;
    }
}

void cfire_http_router_add_route(
    cfire_http_router_t r,
    const char* method,
    size_t method_len,
    const char* pattern,
    size_t pattern_len,
    cfire_http_route_tramp tramp,
    cfire_closure_void cl
) {
    if (!r || !tramp) {
        if (cl.drop) cl.drop(cl.ctx);
        return;
    }
    RouterRouteEntry e;
    std::string_view msv(method ? method : "", method_len);
    e.method.reserve(msv.size());
    for (char c : msv) e.method.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    e.pattern.assign(pattern ? pattern : "", pattern_len);
    e.segments = router_split_path(e.pattern);
    e.tramp = tramp;
    e.cl = RouterClosureHolder(cl);
    r->routes.push_back(std::move(e));
}

void cfire_http_router_add_ws_route(
    cfire_http_router_t r,
    const char* pattern,
    size_t pattern_len,
    cfire_http_ws_route_tramp tramp,
    cfire_closure_void cl
) {
    if (!r || !tramp) {
        if (cl.drop) cl.drop(cl.ctx);
        return;
    }
    RouterWsRouteEntry e;
    e.pattern.assign(pattern ? pattern : "", pattern_len);
    e.segments = router_split_path(e.pattern);
    e.tramp = tramp;
    e.cl = RouterClosureHolder(cl);
    r->ws_routes.push_back(std::move(e));
}

void cfire_http_router_add_middleware(cfire_http_router_t r, cfire_http_mw_tramp tramp, cfire_closure_void cl) {
    if (!r || !tramp) {
        if (cl.drop) cl.drop(cl.ctx);
        return;
    }
    RouterMwEntry e;
    e.tramp = tramp;
    e.cl = RouterClosureHolder(cl);
    r->middlewares.push_back(std::move(e));
}

void cfire_http_router_set_not_found(cfire_http_router_t r, cfire_http_route_tramp tramp, cfire_closure_void cl) {
    if (!r) {
        if (cl.drop) cl.drop(cl.ctx);
        return;
    }
    if (!tramp) {
        r->not_found.reset();
        if (cl.drop) cl.drop(cl.ctx);
        return;
    }
    r->not_found = RouterNotFoundEntry{tramp, RouterClosureHolder(cl)};
}

void cfire_http_router_dispatch(cfire_http_router_t r, const cfire_http_req_wire* req, cfire_http_resp_wire* out_resp) {
    if (!out_resp) return;
    *out_resp = {};
    if (!r) {
        set_text_resp_wire(out_resp, 404, "404 Not Found: /");
        return;
    }
    cfire_http_req_wire rw = clone_req_wire_cpp(req);
    split_query_in_req_wire(rw);

    for (const auto& mw : r->middlewares) {
        cfire_http_resp_wire early{};
        if (mw.tramp(mw.cl.cl.fn, mw.cl.cl.ctx, &rw, &early)) {
            *out_resp = early;
            cfire_http_req_wire_free(&rw);
            return;
        }
        cfire_http_resp_wire_free(&early);
    }

    std::string_view msv(rw.method.ptr ? rw.method.ptr : "", rw.method.len);
    std::string method_up;
    method_up.reserve(msv.size());
    for (char c : msv) method_up.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));

    std::string path_str(rw.path.ptr ? rw.path.ptr : "", rw.path.len);
    auto path_segs = router_split_path(path_str);

    bool path_matched_any_method = false;
    std::vector<std::string> allowed_methods;
    for (const auto& route : r->routes) {
        std::unordered_map<std::string, std::string> params;
        if (router_match_route(route.segments, path_segs, params)) {
            path_matched_any_method = true;
            if (!route.method.empty() && route.method != "*") allowed_methods.push_back(route.method);
            if (route.method == "*" || route.method == method_up) {
                cfire_owned_bytes_free(&rw.packed_params);
                rw.packed_params = pack_kv_map(params);
                route.tramp(route.cl.cl.fn, route.cl.cl.ctx, &rw, out_resp);
                cfire_http_req_wire_free(&rw);
                return;
            }
        }
    }

    for (const auto& ws_route : r->ws_routes) {
        std::unordered_map<std::string, std::string> params;
        if (router_match_route(ws_route.segments, path_segs, params)) {
            set_text_resp_wire(out_resp, 426, "426 Upgrade Required: WebSocket connection expected");
            cfire_http_req_wire_free(&rw);
            return;
        }
    }

    if (path_matched_any_method && !allowed_methods.empty()) {
        std::string allow_hdr;
        for (std::size_t i = 0; i < allowed_methods.size(); ++i) {
            if (i > 0) allow_hdr += ", ";
            allow_hdr += allowed_methods[i];
        }
        set_text_resp_wire(out_resp, 405, "405 Method Not Allowed", {{"allow", allow_hdr}});
        cfire_http_req_wire_free(&rw);
        return;
    }

    if (r->not_found && r->not_found->tramp) {
        r->not_found->tramp(r->not_found->cl.cl.fn, r->not_found->cl.cl.ctx, &rw, out_resp);
        cfire_http_req_wire_free(&rw);
        return;
    }

    set_text_resp_wire(out_resp, 404, "404 Not Found: " + path_str);
    cfire_http_req_wire_free(&rw);
}

cfire_http_handler_vtable cfire_http_router_to_handler(cfire_http_router_t r) {
    if (!r) return {};
    cfire_http_router_retain(r);
    auto on_req = +[](void* ctx, const cfire_http_req_wire* req, cfire_http_resp_wire* out_resp) {
        cfire_http_router_dispatch(static_cast<cfire_http_router_t>(ctx), req, out_resp);
    };
    auto is_ws = +[](void* ctx, const cfire_http_req_wire* rw) -> int {
        auto* router = static_cast<cfire_http_router_t>(ctx);
        if (!router || router->ws_routes.empty() || !rw) return 0;
        auto hdrs = unpack_kv_map(rw->packed_headers.ptr, rw->packed_headers.len);
        std::string upg;
        if (auto it = hdrs.find("upgrade"); it != hdrs.end()) upg = to_lower_ascii(it->second);
        else {
            for (const auto& [k, v] : hdrs) {
                if (to_lower_ascii(k) == "upgrade") { upg = to_lower_ascii(v); break; }
            }
        }
        if (upg != "websocket") return 0;
        std::string_view psv(rw->path.ptr ? rw->path.ptr : "", rw->path.len);
        auto path_segs = router_split_path(psv);
        for (const auto& wsr : router->ws_routes) {
            std::unordered_map<std::string, std::string> params;
            if (router_match_route(wsr.segments, path_segs, params)) return 1;
        }
        return 0;
    };
    auto dispatch_ws = +[](void* ctx, const cfire_http_req_wire* rw, cfire_tcp_conn_t conn) -> int {
        auto* router = static_cast<cfire_http_router_t>(ctx);
        if (!router || router->ws_routes.empty() || !rw) return 0;
        auto hdrs = unpack_kv_map(rw->packed_headers.ptr, rw->packed_headers.len);
        std::string upg;
        if (auto it = hdrs.find("upgrade"); it != hdrs.end()) upg = to_lower_ascii(it->second);
        else {
            for (const auto& [k, v] : hdrs) {
                if (to_lower_ascii(k) == "upgrade") { upg = to_lower_ascii(v); break; }
            }
        }
        if (upg != "websocket") return 0;
        std::string_view psv(rw->path.ptr ? rw->path.ptr : "", rw->path.len);
        auto path_segs = router_split_path(psv);
        for (const auto& wsr : router->ws_routes) {
            std::unordered_map<std::string, std::string> params;
            if (router_match_route(wsr.segments, path_segs, params)) {
                cfire_http_req_wire mut_rw = clone_req_wire_cpp(rw);
                cfire_owned_bytes_free(&mut_rw.packed_params);
                mut_rw.packed_params = pack_kv_map(params);
                for (const auto& mw : router->middlewares) {
                    cfire_http_resp_wire early{};
                    if (mw.tramp(mw.cl.cl.fn, mw.cl.cl.ctx, &mut_rw, &early)) {
                        int code = early.status_code;
                        std::string_view stxt(early.status_text.ptr ? early.status_text.ptr : "", early.status_text.len);
                        std::string_view bdy(early.body.ptr ? early.body.ptr : "", early.body.len);
                        cfire_owned_str wire{};
                        cfire_http_response_to_wire(code, stxt.data(), stxt.size(), bdy.data(), bdy.size(),
                            early.packed_headers.ptr, early.packed_headers.len, 0, &wire);
                        std::size_t wr = 0;
                        cfire_error werr{};
                        (void)cfire_tcp_conn_write_text(conn, wire.ptr ? wire.ptr : "", wire.len, &wr, &werr);
                        cfire_error_free(&werr);
                        cfire_owned_str_free(&wire);
                        cfire_http_resp_wire_free(&early);
                        cfire_http_req_wire_free(&mut_rw);
                        return 1;
                    }
                    cfire_http_resp_wire_free(&early);
                }
                cfire_ws_conn_t ws = nullptr;
                cfire_error uerr{};
                if (cfire_ws_conn_upgrade_tcp(&mut_rw, conn, &ws, &uerr)) {
                    wsr.tramp(wsr.cl.cl.fn, wsr.cl.cl.ctx, &mut_rw, ws);
                    cfire_ws_conn_destroy(ws);
                } else {
                    cfire_error_free(&uerr);
                }
                cfire_http_req_wire_free(&mut_rw);
                return 1;
            }
        }
        return 0;
    };
    auto drop = +[](void* ctx) {
        cfire_http_router_release(static_cast<cfire_http_router_t>(ctx));
    };
    return cfire_http_handler_vtable{r, on_req, is_ws, dispatch_ws, drop};
}

cfire_http_handler_vtable cfire_http_closure_to_handler(cfire_http_route_tramp tramp, cfire_closure_void cl) {
    struct ClosureWrap {
        cfire_http_route_tramp tramp;
        cfire_closure_void cl;
    };
    if (!tramp) {
        if (cl.drop) cl.drop(cl.ctx);
        return {};
    }
    auto* wp = new ClosureWrap{tramp, cl};
    auto on_req = +[](void* ctx, const cfire_http_req_wire* req, cfire_http_resp_wire* out_resp) {
        auto* w = static_cast<ClosureWrap*>(ctx);
        *out_resp = {};
        w->tramp(w->cl.fn, w->cl.ctx, req, out_resp);
    };
    auto drop = +[](void* ctx) {
        auto* w = static_cast<ClosureWrap*>(ctx);
        if (w->cl.drop) w->cl.drop(w->cl.ctx);
        delete w;
    };
    return cfire_http_handler_vtable{wp, on_req, nullptr, nullptr, drop};
}

int cfire_http_server_bind(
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
    cfire_http_server_t* out_srv,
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
    cfire_http_server_t srv = cfire_http_server_create(listener, tls_ctx);
    if (tls_ctx) cfire_tls_ctx_release(tls_ctx);
    if (out_srv) *out_srv = srv;
    return srv ? 1 : 0;
}

} // extern "C"
