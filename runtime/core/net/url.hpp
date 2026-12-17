#pragma once
// runtime/core/net/url.hpp — Thin C++23 Wrapper for core:net/url (libcfire_net_url.a)

#include "../../cfire_prelude.hpp"
#include "../../abi/cfire_net_url_abi.h"
#include "../../abi/cfire_abi_cpp.hpp"

#include <cstdint>
#include <cstring>
#include <expected>
#include <string>
#include <string_view>
#include <unordered_map>

namespace cfire::url {

inline constexpr std::size_t kMaxUrlLength = 65536;
inline constexpr std::size_t kMaxQueryParams = 256;

struct Url {
    std::string scheme{};
    std::string host{};
    std::uint16_t port = 0;
    std::string path{"/"};
    std::string query{};
    std::string fragment{};
    std::unordered_map<std::string, std::string> query_params{};
};

[[nodiscard]] inline auto encode(std::string_view input) -> std::string {
    cfire_owned_str out{};
    cfire_url_encode(input.data(), input.size(), &out);
    return cfire::abi::take_str(out);
}

[[nodiscard]] inline auto decode(std::string_view input) -> std::string {
    cfire_owned_str out{};
    cfire_url_decode(input.data(), input.size(), &out);
    return cfire::abi::take_str(out);
}

[[nodiscard]] inline auto parse(std::string_view raw) -> std::expected<Url, cfire::Error> {
    cfire_url_parts parts{};
    cfire_error err{};
    if (!cfire_url_parse(raw.data(), raw.size(), &parts, &err)) {
        cfire_url_parts_free(&parts);
        return std::unexpected(cfire::abi::take_err(err));
    }
    Url u;
    u.scheme = cfire::abi::take_str(parts.scheme);
    u.host = cfire::abi::take_str(parts.host);
    u.port = parts.port;
    u.path = cfire::abi::take_str(parts.path);
    u.query = cfire::abi::take_str(parts.query);
    u.fragment = cfire::abi::take_str(parts.fragment);

    auto packed = cfire::abi::take_bytes(parts.packed_query_params);
    if (packed.size() >= 4) {
        const auto* p = packed.data();
        const std::size_t total = packed.size();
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
            u.query_params.emplace(std::move(k), std::move(v));
        }
    }
    return u;
}

} // namespace cfire::url
