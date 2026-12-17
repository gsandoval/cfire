#pragma once
// runtime/core/ai/vectors.hpp — Thin C++23 Wrapper for SIMD Vector Math, Chunking & Local Embeddings

#include "types.hpp"
#include "../../detail/cfire_simd_vec.hpp"

#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cfire::ai {

[[nodiscard]] inline auto dot_product(std::span<const float> a, std::span<const float> b) noexcept -> float {
    return static_cast<float>(cfire::detail::simd_dot_product(a, b));
}

[[nodiscard]] inline auto cosine_similarity(std::span<const float> a, std::span<const float> b) noexcept -> float {
    return static_cast<float>(cfire::detail::simd_cosine_similarity(a, b));
}

[[nodiscard]] inline auto l2_distance(std::span<const float> a, std::span<const float> b) noexcept -> float {
    return static_cast<float>(cfire::detail::simd_l2_distance(a, b));
}

[[nodiscard]] inline auto normalize(std::span<const float> v) -> std::vector<float> {
    std::vector<float> out(v.begin(), v.end());
    double norm_sq = 0.0;
    for (float x : out) norm_sq += static_cast<double>(x) * static_cast<double>(x);
    double inv = norm_sq > 1e-12 ? (1.0 / std::sqrt(norm_sq)) : 0.0;
    for (float& x : out) x = static_cast<float>(static_cast<double>(x) * inv);
    return out;
}

[[nodiscard]] inline auto chunk_text(std::string_view text, std::int32_t max_chars = 512, std::int32_t overlap = 64) -> std::vector<std::string> {
    cfire_owned_str* raw = nullptr;
    size_t count = 0;
    cfire_ai_chunk_text(cfire::abi::view(text), max_chars, overlap, &raw, &count);
    std::vector<std::string> out;
    out.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        out.emplace_back(cfire::abi::to_sv(raw[i]));
    }
    cfire_ai_free_str_array(raw, count);
    return out;
}

namespace detail {

[[nodiscard]] inline auto take_float_vec(float* raw, size_t len) -> std::vector<float> {
    std::vector<float> out;
    if (raw && len > 0) {
        out.assign(raw, raw + len);
    }
    cfire_ai_free_float_vec(raw, len);
    return out;
}

[[nodiscard]] inline auto embed_trigram_hash(std::string_view text, std::size_t dims = 384) -> std::vector<float> {
    float* raw = nullptr;
    size_t len = 0;
    cfire_ai_embed_trigram_hash(cfire::abi::view(text), dims, &raw, &len);
    return take_float_vec(raw, len);
}

[[nodiscard]] inline auto embed_apple_nl(std::string_view text) -> std::vector<float> {
    float* raw = nullptr;
    size_t len = 0;
    cfire_ai_embed_apple_nl(cfire::abi::view(text), &raw, &len);
    return take_float_vec(raw, len);
}

[[nodiscard]] inline auto strip_markdown_code_fence(std::string_view s) -> std::string {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    if (s.starts_with("```")) {
        auto nl = s.find('\n');
        if (nl != std::string_view::npos) {
            s.remove_prefix(nl + 1);
            if (s.ends_with("```")) s.remove_suffix(3);
            while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
            while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
        }
    }
    return std::string(s);
}

} // namespace detail
} // namespace cfire::ai
