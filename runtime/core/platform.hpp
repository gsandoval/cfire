#pragma once
// runtime/core/platform.hpp — Thin C++23 Wrapper for ext:platform (libcfire_platform.a)

#include "../cfire_prelude.hpp"
#include "../abi/cfire_platform_abi.h"
#include "../abi/cfire_abi_cpp.hpp"
#include "fs.hpp"

#include <expected>
#include <filesystem>
#include <string_view>

namespace cfire::platform {

[[nodiscard]] inline auto is_share_supported() noexcept -> bool {
    return cfire_platform_is_share_supported() != 0;
}

[[nodiscard]] inline auto share_file(
    const std::filesystem::path& path,
    std::string_view title = ""
) -> std::expected<void, cfire::Error> {
    std::string ps = cfire::fs::detail::path_to_utf8(path);
    cfire_error err{};
    if (cfire_platform_share_file(cfire::abi::view(ps), cfire::abi::view(title), &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return {};
}

[[nodiscard]] inline auto share_text(
    std::string_view text,
    std::string_view title = ""
) -> std::expected<void, cfire::Error> {
    cfire_error err{};
    if (cfire_platform_share_text(cfire::abi::view(text), cfire::abi::view(title), &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return {};
}

[[nodiscard]] inline auto reveal_file(
    const std::filesystem::path& path
) -> std::expected<void, cfire::Error> {
    std::string ps = cfire::fs::detail::path_to_utf8(path);
    cfire_error err{};
    if (cfire_platform_reveal_file(cfire::abi::view(ps), &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return {};
}

} // namespace cfire::platform
