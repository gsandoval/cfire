#pragma once
// runtime/core/ai/doc_zip_deflate.hpp — Thin C-ABI Wrapper for DEFLATE, ZLIB, ZIP & XML Helpers

#include "vectors.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace cfire::ai::detail {

[[nodiscard]] inline auto inflate_raw(std::span<const std::uint8_t> src, std::size_t max_out = 64 * 1024 * 1024) -> std::vector<std::uint8_t> {
    return cfire::abi::take_bytes(cfire_ai_inflate_raw(cfire::abi::bytes_view(src), max_out));
}

[[nodiscard]] inline auto inflate_zlib_or_raw(std::span<const std::uint8_t> src) -> std::vector<std::uint8_t> {
    return cfire::abi::take_bytes(cfire_ai_inflate_zlib_or_raw(cfire::abi::bytes_view(src)));
}

inline void append_u16_le(std::vector<std::uint8_t>& buf, std::uint16_t v) {
    buf.push_back(static_cast<std::uint8_t>(v & 0xFF));
    buf.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
}

inline void append_u32_le(std::vector<std::uint8_t>& buf, std::uint32_t v) {
    buf.push_back(static_cast<std::uint8_t>(v & 0xFF));
    buf.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
    buf.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFF));
    buf.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFF));
}

[[nodiscard]] inline auto crc32_bytes(std::string_view s) noexcept -> std::uint32_t {
    return cfire_ai_crc32_bytes(cfire::abi::view(s));
}

[[nodiscard]] inline auto extract_zip_entries(std::span<const std::uint8_t> zip_bytes) -> std::unordered_map<std::string, std::string> {
    cfire_ai_kv_entry* raw = nullptr;
    size_t count = 0;
    cfire_ai_extract_zip_entries(cfire::abi::bytes_view(zip_bytes), &raw, &count);
    std::unordered_map<std::string, std::string> files;
    files.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        files.emplace(std::string(cfire::abi::to_sv(raw[i].key)), std::string(cfire::abi::to_sv(raw[i].val)));
    }
    cfire_ai_free_kv_entries(raw, count);
    return files;
}

[[nodiscard]] inline auto xml_unescape(std::string_view s) -> std::string {
    return cfire::abi::take_str(cfire_ai_xml_unescape(cfire::abi::view(s)));
}

[[nodiscard]] inline auto trim_ws(std::string_view sv) -> std::string {
    return cfire::abi::take_str(cfire_ai_trim_ws(cfire::abi::view(sv)));
}

[[nodiscard]] inline auto extract_xml_text_runs(std::string_view xml, std::string_view tag_name) -> std::string {
    return cfire::abi::take_str(cfire_ai_extract_xml_text_runs(cfire::abi::view(xml), cfire::abi::view(tag_name)));
}

} // namespace cfire::ai::detail
