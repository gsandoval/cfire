#pragma once

#include "../cfire_prelude.hpp"

#include <filesystem>
#include <string_view>

namespace cfire {

#if defined(_WIN32)
[[nodiscard]] inline auto c_str(const std::filesystem::path& p) noexcept -> CStrViewHolder {
    auto u8 = p.u8string();
    return CStrViewHolder(std::string_view(reinterpret_cast<const char*>(u8.data()), u8.size()));
}
#else
[[nodiscard]] inline auto c_str(const std::filesystem::path& p CFIRE_LIFETIMEBOUND) noexcept -> const char* {
    return p.c_str();
}
#endif

#if defined(_WIN32)
[[nodiscard]] inline auto c_arg(const std::filesystem::path& p) noexcept -> CStrViewHolder {
    auto u8 = p.u8string();
    return CStrViewHolder(std::string_view(reinterpret_cast<const char*>(u8.data()), u8.size()));
}
#else
[[nodiscard]] inline auto c_arg(const std::filesystem::path& p CFIRE_LIFETIMEBOUND) noexcept -> const char* {
    return p.c_str();
}
#endif

[[nodiscard]] inline auto path_with_ext(std::filesystem::path p, std::string_view ext) -> std::filesystem::path {
    p.replace_extension(ext);
    return p;
}

} // namespace cfire
