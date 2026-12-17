#pragma once
// runtime/src/webui_apple_hooks.hpp — Internal ObjC++ hook table inside libcfire_webui.a

#include "../core/webui/bridge.hpp"

#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace cfire::webui::internal {

struct AppleOps {
    void (*run)(const std::shared_ptr<cfire::webui::detail::AppState>& state) = nullptr;
    std::expected<bool, cfire::Error> (*run_webview_test)(
        const std::shared_ptr<cfire::webui::detail::AppState>& state,
        std::int32_t timeout_ms
    ) = nullptr;
    std::string (*open_file_dialog)(
        const std::shared_ptr<cfire::webui::detail::AppState>& state,
        std::string_view dialog_title
    ) = nullptr;
    std::string (*save_file_dialog)(
        const std::shared_ptr<cfire::webui::detail::AppState>& state,
        std::string_view dialog_title,
        std::string_view default_name
    ) = nullptr;
    void (*clipboard_set)(
        const std::shared_ptr<cfire::webui::detail::AppState>& state,
        std::string_view text,
        bool concealed,
        std::int64_t clear_after_ms,
        bool is_headless,
        std::uint64_t gen
    ) = nullptr;
    std::string (*clipboard_get)(
        const std::shared_ptr<cfire::webui::detail::AppState>& state
    ) = nullptr;
    std::vector<std::string> (*monospace_fonts)(void) = nullptr;
};

void register_apple_ops(const AppleOps& ops) noexcept;

} // namespace cfire::webui::internal
