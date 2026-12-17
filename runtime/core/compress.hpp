#pragma once
// runtime/core/compress.hpp — Thin C++23 Wrapper for ext:compress/zstd (libcfire_compress.a)

#include "../cfire_prelude.hpp"
#include "../abi/cfire_compress_abi.h"
#include "../abi/cfire_abi_cpp.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#ifdef CFIRE_USE_ZSTD
namespace cfire::zstd {

[[nodiscard]] inline auto compress(
    std::span<const std::uint8_t> src,
    std::int32_t level = 3
) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
    cfire_owned_bytes out{};
    cfire_error err{};
    if (cfire_zstd_compress(cfire::abi::bytes_view(src), level, &out, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_bytes(out);
}

[[nodiscard]] inline auto decompress(
    std::span<const std::uint8_t> src,
    std::size_t max_output_bytes = 64 * 1024 * 1024
) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
    cfire_owned_bytes out{};
    cfire_error err{};
    if (cfire_zstd_decompress(cfire::abi::bytes_view(src), max_output_bytes, &out, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_bytes(out);
}

[[nodiscard]] inline auto compress(
    std::string_view src,
    std::int32_t level = 3
) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
    return compress(cfire::as_u8(std::span<const char>(src.data(), src.size())), level);
}

[[nodiscard]] inline auto compress_str(
    std::string_view src,
    std::int32_t level = 3
) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
    return compress(src, level);
}

[[nodiscard]] inline auto decompress_str(
    std::span<const std::uint8_t> src,
    std::size_t max_output_bytes = 64 * 1024 * 1024
) -> std::expected<std::string, cfire::Error> {
    auto res = decompress(src, max_output_bytes);
    if (!res) return std::unexpected(res.error());
    return std::string(reinterpret_cast<const char*>(res->data()), res->size());
}

[[nodiscard]] inline auto decompress_str(
    const std::vector<std::uint8_t>& src,
    std::size_t max_output_bytes = 64 * 1024 * 1024
) -> std::expected<std::string, cfire::Error> {
    return decompress_str(std::span<const std::uint8_t>(src.data(), src.size()), max_output_bytes);
}

} // namespace cfire::zstd
#endif // CFIRE_USE_ZSTD
