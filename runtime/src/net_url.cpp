// runtime/src/net_url.cpp — core:net/url C-ABI Implementation (libcfire_net_url.a)

#include "../abi/cfire_net_url_abi.h"
#include "../abi/cfire_abi_cpp.hpp"

#include <cctype>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr std::size_t kMaxUrlLength = 65536;
constexpr std::size_t kMaxQueryParams = 256;

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFF));
}

auto decode_str(std::string_view input) -> std::string {
    std::string out;
    out.reserve(input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        if (input[i] == '+') {
            out.push_back(' ');
        } else if (input[i] == '%' && i + 2 < input.size()) {
            auto hex_val = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                return -1;
            };
            int hi = hex_val(input[i + 1]);
            int lo = hex_val(input[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
            out.push_back('%');
        } else {
            out.push_back(input[i]);
        }
    }
    return out;
}

auto encode_str(std::string_view input) -> std::string {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(input.size() * 3 / 2);
    for (unsigned char c : input) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(kHex[(c >> 4) & 0xF]);
            out.push_back(kHex[c & 0xF]);
        }
    }
    return out;
}

} // namespace

extern "C" {

void cfire_url_parts_free(cfire_url_parts* parts) {
    if (!parts) return;
    cfire_owned_str_free(&parts->scheme);
    cfire_owned_str_free(&parts->host);
    cfire_owned_str_free(&parts->path);
    cfire_owned_str_free(&parts->query);
    cfire_owned_str_free(&parts->fragment);
    cfire_owned_bytes_free(&parts->packed_query_params);
    std::memset(parts, 0, sizeof(*parts));
}

void cfire_url_encode(const char* s, size_t len, cfire_owned_str* out) {
    if (!out) return;
    std::string_view sv = (s && len > 0) ? std::string_view(s, len) : std::string_view{};
    std::string res = encode_str(sv);
    *out = cfire_owned_str_copy(res.data(), res.size());
}

void cfire_url_decode(const char* s, size_t len, cfire_owned_str* out) {
    if (!out) return;
    std::string_view sv = (s && len > 0) ? std::string_view(s, len) : std::string_view{};
    std::string res = decode_str(sv);
    *out = cfire_owned_str_copy(res.data(), res.size());
}

int cfire_url_parse(
    const char* raw_ptr,
    size_t raw_len,
    cfire_url_parts* out,
    cfire_error* out_err
) {
    if (!out) return 0;
    std::memset(out, 0, sizeof(*out));
    std::string_view raw = (raw_ptr && raw_len > 0) ? std::string_view(raw_ptr, raw_len) : std::string_view{};
    if (raw.empty()) {
        cfire::abi::set_err(out_err, "URL is empty", 400);
        return 0;
    }
    if (raw.size() > kMaxUrlLength) {
        cfire::abi::set_err(out_err, "URL exceeds maximum allowed length (65536 bytes)", 414);
        return 0;
    }
    for (unsigned char c : raw) {
        if (c < 0x20 || c == 0x7F) {
            cfire::abi::set_err(out_err, "URL contains illegal ASCII control characters", 400);
            return 0;
        }
    }

    auto pos = raw.find("://");
    if (pos == std::string_view::npos || pos == 0) {
        cfire::abi::set_err(out_err, "URL missing scheme (expected e.g. http:// or https://)", 400);
        return 0;
    }

    std::string scheme;
    scheme.reserve(pos);
    for (char c : raw.substr(0, pos)) {
        scheme.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    std::string_view rest = raw.substr(pos + 3);

    std::string fragment;
    if (auto frag_pos = rest.find('#'); frag_pos != std::string_view::npos) {
        fragment = std::string(rest.substr(frag_pos + 1));
        rest = rest.substr(0, frag_pos);
    }

    std::string query;
    std::vector<std::pair<std::string, std::string>> qparams;
    if (auto q_pos = rest.find('?'); q_pos != std::string_view::npos) {
        query = std::string(rest.substr(q_pos + 1));
        rest = rest.substr(0, q_pos);
        std::string_view qsv = query;
        std::size_t idx = 0;
        while (idx < qsv.size()) {
            std::size_t amp = qsv.find('&', idx);
            std::string_view pair = (amp == std::string_view::npos) ? qsv.substr(idx) : qsv.substr(idx, amp - idx);
            if (!pair.empty()) {
                if (qparams.size() >= kMaxQueryParams) {
                    cfire::abi::set_err(out_err, "URL query parameters exceed maximum cap (256)", 400);
                    return 0;
                }
                auto eq = pair.find('=');
                if (eq != std::string_view::npos) {
                    qparams.emplace_back(decode_str(pair.substr(0, eq)), decode_str(pair.substr(eq + 1)));
                } else {
                    qparams.emplace_back(decode_str(pair), std::string{});
                }
            }
            if (amp == std::string_view::npos) break;
            idx = amp + 1;
        }
    }

    std::string_view authority;
    std::string path = "/";
    if (auto slash_pos = rest.find('/'); slash_pos != std::string_view::npos) {
        authority = rest.substr(0, slash_pos);
        path = std::string(rest.substr(slash_pos));
    } else {
        authority = rest;
    }

    if (authority.empty()) {
        cfire::abi::set_err(out_err, "URL missing host", 400);
        return 0;
    }

    if (auto at_pos = authority.rfind('@'); at_pos != std::string_view::npos) {
        authority = authority.substr(at_pos + 1);
    }

    std::string host;
    std::uint16_t port = (scheme == "https" || scheme == "wss") ? 443 : 80;

    if (!authority.empty() && authority.front() == '[') {
        auto close_bracket = authority.find(']');
        if (close_bracket == std::string_view::npos) {
            cfire::abi::set_err(out_err, "unclosed IPv6 bracket in URL host", 400);
            return 0;
        }
        host = std::string(authority.substr(1, close_bracket - 1));
        if (close_bracket + 1 < authority.size() && authority[close_bracket + 1] == ':') {
            std::string_view port_sv = authority.substr(close_bracket + 2);
            if (port_sv.empty()) {
                cfire::abi::set_err(out_err, "empty port in URL", 400);
                return 0;
            }
            std::uint32_t p = 0;
            for (char c : port_sv) {
                if (!std::isdigit(static_cast<unsigned char>(c))) {
                    cfire::abi::set_err(out_err, "invalid URL port character", 400);
                    return 0;
                }
                p = p * 10 + static_cast<std::uint32_t>(c - '0');
                if (p > 65535) {
                    cfire::abi::set_err(out_err, "URL port out of range (1..65535)", 400);
                    return 0;
                }
            }
            if (p == 0) {
                cfire::abi::set_err(out_err, "URL port cannot be 0", 400);
                return 0;
            }
            port = static_cast<std::uint16_t>(p);
        }
    } else if (auto colon_pos = authority.rfind(':'); colon_pos != std::string_view::npos) {
        host = std::string(authority.substr(0, colon_pos));
        std::string_view port_sv = authority.substr(colon_pos + 1);
        if (port_sv.empty()) {
            cfire::abi::set_err(out_err, "empty port in URL", 400);
            return 0;
        }
        std::uint32_t p = 0;
        for (char c : port_sv) {
            if (!std::isdigit(static_cast<unsigned char>(c))) {
                cfire::abi::set_err(out_err, "invalid URL port character", 400);
                return 0;
            }
            p = p * 10 + static_cast<std::uint32_t>(c - '0');
            if (p > 65535) {
                cfire::abi::set_err(out_err, "URL port out of range (1..65535)", 400);
                return 0;
            }
        }
        if (p == 0) {
            cfire::abi::set_err(out_err, "URL port cannot be 0", 400);
            return 0;
        }
        port = static_cast<std::uint16_t>(p);
    } else {
        host = std::string(authority);
    }

    if (host.empty()) {
        cfire::abi::set_err(out_err, "URL missing host", 400);
        return 0;
    }

    std::vector<std::uint8_t> packed;
    append_u32(packed, static_cast<std::uint32_t>(qparams.size()));
    for (const auto& [k, v] : qparams) {
        append_u32(packed, static_cast<std::uint32_t>(k.size()));
        packed.insert(packed.end(), k.begin(), k.end());
        append_u32(packed, static_cast<std::uint32_t>(v.size()));
        packed.insert(packed.end(), v.begin(), v.end());
    }

    out->scheme = cfire_owned_str_copy(scheme.data(), scheme.size());
    out->host = cfire_owned_str_copy(host.data(), host.size());
    out->port = port;
    out->path = cfire_owned_str_copy(path.data(), path.size());
    out->query = cfire_owned_str_copy(query.data(), query.size());
    out->fragment = cfire_owned_str_copy(fragment.data(), fragment.size());
    out->packed_query_params = cfire_owned_bytes_copy(packed.data(), packed.size());
    return 1;
}

} // extern "C"
