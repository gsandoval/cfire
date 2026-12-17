#pragma once
// runtime/detail/cfire_simd_vec.hpp — Thin inline wrappers over libcfire_rt_core.a SIMD kernels

#include "../cfire_abi.h"

#include <cstddef>
#include <span>

namespace cfire::detail {

[[nodiscard]] inline auto simd_dot_product(std::span<const float> a, std::span<const float> b) noexcept -> double {
    const std::size_t n = a.size() < b.size() ? a.size() : b.size();
    return cfire_simd_dot_f32_f64(a.data(), b.data(), n);
}

[[nodiscard]] inline auto simd_cosine_similarity(std::span<const float> a, std::span<const float> b) noexcept -> double {
    const std::size_t n = a.size() < b.size() ? a.size() : b.size();
    return cfire_simd_cosine_f32_f64(a.data(), b.data(), n);
}

[[nodiscard]] inline auto simd_l2_distance(std::span<const float> a, std::span<const float> b) noexcept -> double {
    const std::size_t n = a.size() < b.size() ? a.size() : b.size();
    return cfire_simd_l2_f32_f64(a.data(), b.data(), n);
}

} // namespace cfire::detail
