// runtime/src/webui.cpp — ext:webui C-ABI Implementation (libcfire_webui.a)

#define CFIRE_WEBUI_ARCHIVE_IMPL 1

#include "../abi/cfire_webui_abi.h"
#include "../abi/cfire_abi_cpp.hpp"
#include "../core/webui/bridge.hpp"
#include "../core/webui/linux_gtk.hpp"
#include "../core/webui/windows_webview2.hpp"
#include "webui_apple_hooks.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <format>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

struct cfire_webui_app_t_s {
    std::atomic<std::size_t> refs{1};
    std::shared_ptr<cfire::webui::detail::AppState> state;
};

namespace cfire::webui::internal {

namespace {
std::mutex g_apple_ops_mtx;
AppleOps g_apple_ops{};

#if defined(__APPLE__)
auto get_apple_ops() -> AppleOps {
    std::lock_guard<std::mutex> lk(g_apple_ops_mtx);
    return g_apple_ops;
}
#endif
} // namespace

void register_apple_ops(const AppleOps& ops) noexcept {
    std::lock_guard<std::mutex> lk(g_apple_ops_mtx);
    g_apple_ops = ops;
}

} // namespace cfire::webui::internal

namespace {

void register_default_serve_dirs(const std::shared_ptr<cfire::webui::detail::AppState>& state) {
    auto exe = cfire::webui::detail::executable_dir();
    state->serve_dirs.push_back(exe / "ui");
    state->serve_dirs.push_back(exe / ".." / "Resources" / "ui");
    std::error_code ec;
    auto cwd = std::filesystem::current_path(ec);
    if (!ec) {
        state->serve_dirs.push_back(cwd / "ui");
    }
}

auto is_headless_test_env() -> bool {
    if (cfire_rt_is_test_mode() == 0) return false;
    const char* env_h = std::getenv("CFIRE_HEADLESS_TEST");
    return env_h && std::string_view(env_h) == "1";
}

} // namespace

extern "C" {

cfire_webui_app_t cfire_webui_app_new(cfire_str_view title, int32_t width, int32_t height) {
    auto st = std::make_shared<cfire::webui::detail::AppState>();
#if defined(CFIRE_HAS_WIN32_BACKEND)
    (void)cfire::webui::detail::win32_enable_per_monitor_dpi_v2();
#endif
    auto title_sv = cfire::abi::to_sv(title);
    if (!title_sv.empty()) st->title = std::string(title_sv);
    st->width = width > 0 ? width : 960;
    st->height = height > 0 ? height : 640;
    register_default_serve_dirs(st);
    return new cfire_webui_app_t_s{1, std::move(st)};
}

void cfire_webui_app_retain(cfire_webui_app_t app) {
    if (app) app->refs.fetch_add(1, std::memory_order_relaxed);
}

void cfire_webui_app_release(cfire_webui_app_t app) {
    if (app && app->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        delete app;
    }
}

void cfire_webui_bind_rpc(
    cfire_webui_app_t app,
    cfire_str_view name,
    cfire_webui_sync_rpc_fn fn,
    void* ctx,
    cfire_drop_fn drop
) {
    if (!app || !app->state || !fn) {
        if (drop && ctx) drop(ctx);
        return;
    }
    std::shared_ptr<void> shared_ctx(ctx, [drop](void* p) {
        if (drop && p) drop(p);
    });
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    app->state->rpc_handlers[std::string(cfire::abi::to_sv(name))] =
        [fn, shared_ctx = std::move(shared_ctx)](std::string_view params_json) -> std::expected<std::string, cfire::Error> {
            cfire_owned_str out_json{};
            cfire_error err{};
            if (fn(shared_ctx.get(), cfire::abi::view(params_json), &out_json, &err) != CFIRE_OK) {
                return cfire::abi::take_err(err);
            }
            std::string s = cfire::abi::take_str(out_json);
            return s.empty() ? std::string("null") : s;
        };
}

void cfire_webui_bind_async_rpc(
    cfire_webui_app_t app,
    cfire_str_view name,
    cfire_webui_async_rpc_fn fn,
    void* ctx,
    cfire_drop_fn drop
) {
    if (!app || !app->state || !fn) {
        if (drop && ctx) drop(ctx);
        return;
    }
    std::shared_ptr<void> shared_ctx(ctx, [drop](void* p) {
        if (drop && p) drop(p);
    });
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    app->state->async_rpc_handlers[std::string(cfire::abi::to_sv(name))] =
        [fn, shared_ctx = std::move(shared_ctx)](
            std::string_view params_json,
            std::function<void(std::expected<std::string, cfire::Error>)> reply
        ) {
            std::string payload = params_json.empty() ? "{}" : std::string(params_json);
            std::thread([fn, shared_ctx, payload = std::move(payload), reply = std::move(reply)]() mutable {
                struct ReplyBox {
                    std::function<void(std::expected<std::string, cfire::Error>)> cb;
                };
                auto* rbox = new ReplyBox{std::move(reply)};
                auto reply_cb = +[](
                    void* reply_ctx,
                    cfire_status_t status,
                    cfire_str_view result_json,
                    const cfire_error* err
                ) {
                    std::unique_ptr<ReplyBox> box(static_cast<ReplyBox*>(reply_ctx));
                    if (!box || !box->cb) return;
                    if (status == CFIRE_OK) {
                        auto sv = cfire::abi::to_sv(result_json);
                        box->cb(sv.empty() ? std::string("null") : std::string(sv));
                    } else if (err) {
                        std::string msg(cfire::abi::to_sv(err->message));
                        box->cb(cfire::make_error(std::move(msg), static_cast<int>(err->code != 0 ? err->code : status)));
                    } else {
                        box->cb(cfire::make_error("async RPC failed", static_cast<int>(status)));
                    }
                };
                fn(shared_ctx.get(), cfire::abi::view(payload), reply_cb, rbox);
            }).detach();
        };
}

void cfire_webui_on_event(
    cfire_webui_app_t app,
    cfire_str_view event,
    cfire_webui_event_fn fn,
    void* ctx,
    cfire_drop_fn drop
) {
    if (!app || !app->state || !fn) {
        if (drop && ctx) drop(ctx);
        return;
    }
    std::shared_ptr<void> shared_ctx(ctx, [drop](void* p) {
        if (drop && p) drop(p);
    });
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    app->state->event_listeners[std::string(cfire::abi::to_sv(event))].push_back(
        [fn, shared_ctx = std::move(shared_ctx)](const std::string& payload) {
            fn(shared_ctx.get(), cfire::abi::view(payload));
        }
    );
}

void cfire_webui_emit_raw_json(cfire_webui_app_t app, cfire_str_view event, cfire_str_view json_val) {
    if (!app || !app->state) return;
    auto ev_sv = cfire::abi::to_sv(event);
    std::string json_str(cfire::abi::to_sv(json_val));
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        app->state->record_emitted(ev_sv, json_str);
    }
    std::string ev_escaped = cfire::json::escape_string(ev_sv);
    app->state->eval_js(std::format("window.__cfire_event_dispatch(\"{}\", {});", ev_escaped, json_str));
}

void cfire_webui_emit_bytes(cfire_webui_app_t app, cfire_str_view event, cfire_bytes_view data) {
    if (!app || !app->state) return;
    auto ev_sv = cfire::abi::to_sv(event);
    std::span<const std::uint8_t> sp = (data.ptr && data.len > 0)
        ? std::span<const std::uint8_t>(data.ptr, data.len)
        : std::span<const std::uint8_t>{};
    std::string b64 = cfire::detail::base64_encode(sp);
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        app->state->record_emitted(ev_sv, b64);
    }
    std::string ev_escaped = cfire::json::escape_string(ev_sv);
    app->state->eval_js(std::format("window.__cfire_event_dispatch_bytes(\"{}\", \"{}\");", ev_escaped, b64));
}

void cfire_webui_clear_history(cfire_webui_app_t app) {
    if (!app || !app->state) return;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    app->state->emitted_history.clear();
    app->state->eval_history.clear();
}

void cfire_webui_set_max_history(cfire_webui_app_t app, size_t max_entries) {
    if (!app || !app->state) return;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    app->state->max_history_entries = max_entries;
}

void cfire_webui_set_state(cfire_webui_app_t app, cfire_str_view key, cfire_str_view val) {
    if (!app || !app->state) return;
    auto k_sv = cfire::abi::to_sv(key);
    auto v_sv = cfire::abi::to_sv(val);
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        app->state->kv_state[std::string(k_sv)] = std::string(v_sv);
    }
    std::string k_esc = cfire::json::escape_string(k_sv);
    std::string v_esc = cfire::json::escape_string(v_sv);
    std::string json_obj = std::format("{{\"key\":\"{}\",\"value\":\"{}\"}}", k_esc, v_esc);
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        app->state->record_emitted("state:change", json_obj);
    }
    app->state->eval_js(std::format("window.__cfire_event_dispatch(\"state:change\", {});", json_obj));
}

cfire_owned_str cfire_webui_get_state(cfire_webui_app_t app, cfire_str_view key) {
    if (!app || !app->state) return cfire_owned_str_copy("", 0);
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    if (auto it = app->state->kv_state.find(std::string(cfire::abi::to_sv(key))); it != app->state->kv_state.end()) {
        return cfire_owned_str_copy(it->second.data(), it->second.size());
    }
    return cfire_owned_str_copy("", 0);
}

void cfire_webui_set_html(cfire_webui_app_t app, cfire_str_view html) {
    cfire_webui_embed_asset(app, cfire::abi::view("/index.html"), html, cfire::abi::view("text/html; charset=utf-8"));
}

void cfire_webui_embed_asset(cfire_webui_app_t app, cfire_str_view path, cfire_str_view content, cfire_str_view mime) {
    if (!app || !app->state) return;
    std::string norm = cfire::webui::detail::normalize_asset_path(cfire::abi::to_sv(path));
    auto mime_sv = cfire::abi::to_sv(mime);
    std::string resolved_mime = mime_sv.empty() ? cfire::webui::detail::guess_mime_type(norm) : std::string(mime_sv);
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    app->state->embedded_assets[norm] = cfire::webui::detail::AssetEntry{
        .content = std::string(cfire::abi::to_sv(content)),
        .mime = std::move(resolved_mime)
    };
}

void cfire_webui_serve_dir(cfire_webui_app_t app, cfire_str_view dir_path) {
    if (!app || !app->state) return;
    auto dp = cfire::abi::to_sv(dir_path);
    if (dp.empty()) return;
    std::filesystem::path p(dp);
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    if (p.is_absolute()) {
        app->state->serve_dirs.insert(app->state->serve_dirs.begin(), p);
        return;
    }
    auto exe = cfire::webui::detail::executable_dir();
    app->state->serve_dirs.insert(app->state->serve_dirs.begin(), exe / p);
    app->state->serve_dirs.insert(app->state->serve_dirs.begin(), exe / ".." / "Resources" / p);
    std::error_code ec;
    auto cwd = std::filesystem::current_path(ec);
    if (!ec) {
        app->state->serve_dirs.insert(app->state->serve_dirs.begin(), cwd / p);
    }
}

void cfire_webui_eval(cfire_webui_app_t app, cfire_str_view js) {
    if (!app || !app->state) return;
    app->state->eval_js(std::string(cfire::abi::to_sv(js)));
}

void cfire_webui_set_title(cfire_webui_app_t app, cfire_str_view title) {
    if (!app || !app->state) return;
    std::function<void(const std::string&)> fn;
    std::string s(cfire::abi::to_sv(title));
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        app->state->title = s;
        fn = app->state->platform_set_title;
    }
    if (fn) fn(s);
}

cfire_owned_str cfire_webui_title(cfire_webui_app_t app) {
    if (!app || !app->state) return cfire_owned_str_copy("", 0);
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    return cfire_owned_str_copy(app->state->title.data(), app->state->title.size());
}

void cfire_webui_set_icon(cfire_webui_app_t app, cfire_str_view icon_path) {
    if (!app || !app->state) return;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    app->state->icon_path = std::string(cfire::abi::to_sv(icon_path));
}

cfire_owned_str cfire_webui_icon(cfire_webui_app_t app) {
    if (!app || !app->state) return cfire_owned_str_copy("", 0);
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    return cfire_owned_str_copy(app->state->icon_path.data(), app->state->icon_path.size());
}

void cfire_webui_add_menu_item(
    cfire_webui_app_t app,
    cfire_str_view menu,
    cfire_str_view title,
    cfire_str_view shortcut,
    cfire_str_view event
) {
    if (!app || !app->state) return;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    app->state->custom_menus.push_back(cfire::webui::detail::MenuItemSpec{
        .menu = std::string(cfire::abi::to_sv(menu)),
        .title = std::string(cfire::abi::to_sv(title)),
        .shortcut = std::string(cfire::abi::to_sv(shortcut)),
        .event = std::string(cfire::abi::to_sv(event))
    });
}

size_t cfire_webui_menu_items_count(cfire_webui_app_t app) {
    if (!app || !app->state) return 0;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    return app->state->custom_menus.size();
}

void cfire_webui_set_size(cfire_webui_app_t app, int32_t width, int32_t height) {
    if (!app || !app->state) return;
    std::function<void(std::int32_t, std::int32_t)> fn;
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        app->state->width = width;
        app->state->height = height;
        fn = app->state->platform_set_size;
    }
    if (fn) fn(width, height);
}

void cfire_webui_set_min_size(cfire_webui_app_t app, int32_t min_w, int32_t min_h) {
    if (!app || !app->state) return;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    app->state->min_width = min_w;
    app->state->min_height = min_h;
}

void cfire_webui_set_max_size(cfire_webui_app_t app, int32_t max_w, int32_t max_h) {
    if (!app || !app->state) return;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    app->state->max_width = max_w;
    app->state->max_height = max_h;
}

void cfire_webui_set_frameless(cfire_webui_app_t app, bool frameless) {
    if (!app || !app->state) return;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    app->state->frameless = frameless;
}

void cfire_webui_set_transparent(cfire_webui_app_t app, bool transparent) {
    if (!app || !app->state) return;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    app->state->transparent = transparent;
}

void cfire_webui_set_dark_mode(cfire_webui_app_t app, bool dark) {
    if (!app || !app->state) return;
    std::function<void(bool)> fn;
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        app->state->dark_mode = dark;
        fn = app->state->platform_set_dark_mode;
    }
    if (fn) fn(dark);
}

void cfire_webui_set_always_on_top(cfire_webui_app_t app, bool on_top) {
    if (!app || !app->state) return;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    app->state->always_on_top = on_top;
}

void cfire_webui_set_devtools(cfire_webui_app_t app, bool enabled) {
    if (!app || !app->state) return;
    std::function<void(bool)> fn;
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        app->state->devtools_enabled = enabled;
        fn = app->state->platform_set_devtools;
    }
    if (fn) fn(enabled);
}

bool cfire_webui_devtools_enabled(cfire_webui_app_t app) {
    if (!app || !app->state) return false;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    return app->state->devtools_enabled;
}

void cfire_webui_set_context_menu(cfire_webui_app_t app, bool enabled) {
    if (!app || !app->state) return;
    std::function<void(bool)> fn;
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        app->state->context_menu_enabled = enabled;
        fn = app->state->platform_set_context_menu;
    }
    if (fn) fn(enabled);
}

bool cfire_webui_context_menu_enabled(cfire_webui_app_t app) {
    if (!app || !app->state) return false;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    return app->state->context_menu_enabled;
}

void cfire_webui_set_browser_keys(cfire_webui_app_t app, bool enabled) {
    if (!app || !app->state) return;
    std::function<void(bool)> fn;
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        app->state->browser_keys_enabled = enabled;
        fn = app->state->platform_set_browser_keys;
    }
    if (fn) fn(enabled);
}

bool cfire_webui_browser_keys_enabled(cfire_webui_app_t app) {
    if (!app || !app->state) return false;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    return app->state->browser_keys_enabled;
}

void cfire_webui_set_autofill(cfire_webui_app_t app, bool enabled) {
    if (!app || !app->state) return;
    std::function<void(bool)> fn;
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        app->state->autofill_enabled = enabled;
        fn = app->state->platform_set_autofill;
    }
    if (fn) {
        fn(enabled);
    } else {
        app->state->eval_js(std::format("if(window.__cfire_set_autofill)window.__cfire_set_autofill({});", enabled ? "true" : "false"));
    }
}

bool cfire_webui_autofill_enabled(cfire_webui_app_t app) {
    if (!app || !app->state) return false;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    return app->state->autofill_enabled;
}

void cfire_webui_set_fullscreen(cfire_webui_app_t app, bool on) {
    if (!app || !app->state) return;
    std::function<void(bool)> set_fn;
    std::function<void()> tog_fn;
    bool need_toggle = false;
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        need_toggle = (app->state->is_fullscreen != on);
        app->state->is_fullscreen = on;
        set_fn = app->state->platform_set_fullscreen;
        tog_fn = app->state->platform_fullscreen;
    }
    if (set_fn) {
        set_fn(on);
    } else if (tog_fn) {
        if (need_toggle) tog_fn();
    } else {
        app->state->notify_fullscreen_changed(on);
    }
}

bool cfire_webui_is_fullscreen(cfire_webui_app_t app) {
    if (!app || !app->state) return false;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    return app->state->is_fullscreen;
}

void cfire_webui_fullscreen(cfire_webui_app_t app) {
    if (!app || !app->state) return;
    bool target = false;
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        target = !app->state->is_fullscreen;
    }
    cfire_webui_set_fullscreen(app, target);
}

void cfire_webui_minimize(cfire_webui_app_t app) {
    if (!app || !app->state) return;
    std::function<void()> fn;
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        app->state->is_minimized = true;
        fn = app->state->platform_minimize;
    }
    if (fn) fn();
}

void cfire_webui_maximize(cfire_webui_app_t app) {
    if (!app || !app->state) return;
    std::function<void()> fn;
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        app->state->is_maximized = !app->state->is_maximized;
        fn = app->state->platform_maximize;
    }
    if (fn) fn();
}

void cfire_webui_center(cfire_webui_app_t app) {
    if (!app || !app->state) return;
    std::function<void()> fn;
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        fn = app->state->platform_center;
    }
    if (fn) fn();
}

void cfire_webui_allow_navigation_origin(cfire_webui_app_t app, cfire_str_view origin) {
    if (!app || !app->state) return;
    app->state->add_allowed_navigation_origin(cfire::abi::to_sv(origin));
}

bool cfire_webui_initial_url(cfire_webui_app_t app, cfire_owned_str* out_url) {
    if (out_url) *out_url = cfire_owned_str{nullptr, 0, 0};
    if (!app || !app->state) return false;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    if (!app->state->initial_url.has_value()) return false;
    if (out_url) *out_url = cfire_owned_str_copy(app->state->initial_url->data(), app->state->initial_url->size());
    return true;
}

void* cfire_webui_native_window_handle(cfire_webui_app_t app) {
    if (!app || !app->state) return nullptr;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    return app->state->native_window_handle;
}

void* cfire_webui_native_webview_handle(cfire_webui_app_t app) {
    if (!app || !app->state) return nullptr;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    return app->state->native_webview_handle;
}

void* cfire_webui_native_controller_handle(cfire_webui_app_t app) {
    if (!app || !app->state) return nullptr;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    return app->state->native_controller_handle;
}

void* cfire_webui_native_view_controller_handle(cfire_webui_app_t app) {
    if (!app || !app->state) return nullptr;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    return app->state->native_view_controller_handle;
}

void cfire_webui_set_tray(cfire_webui_app_t app, cfire_str_view icon_path, cfire_str_view tooltip) {
    if (!app || !app->state) return;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    app->state->has_tray = true;
    app->state->tray_icon_path = std::string(cfire::abi::to_sv(icon_path));
    app->state->tray_tooltip = std::string(cfire::abi::to_sv(tooltip));
}

void cfire_webui_add_tray_item(cfire_webui_app_t app, cfire_str_view title, cfire_str_view event) {
    if (!app || !app->state) return;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    app->state->has_tray = true;
    app->state->tray_items.push_back(cfire::webui::detail::TrayItemSpec{
        .title = std::string(cfire::abi::to_sv(title)),
        .event = std::string(cfire::abi::to_sv(event))
    });
}

bool cfire_webui_has_tray(cfire_webui_app_t app) {
    if (!app || !app->state) return false;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    return app->state->has_tray;
}

bool cfire_webui_tray_shown(cfire_webui_app_t app) {
    if (!app || !app->state) return false;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    return app->state->tray_shown;
}

void cfire_webui_set_tray_item_title(cfire_webui_app_t app, cfire_str_view event, cfire_str_view title) {
    if (!app || !app->state) return;
    std::function<void(const std::string&, const std::string&)> fn;
    std::string ev_s(cfire::abi::to_sv(event));
    std::string title_s(cfire::abi::to_sv(title));
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        for (auto& item : app->state->tray_items) {
            if (item.event == ev_s) {
                item.title = title_s;
            }
        }
        fn = app->state->platform_set_tray_item_title;
    }
    if (fn) fn(ev_s, title_s);
}

cfire_owned_str cfire_webui_tray_tooltip(cfire_webui_app_t app) {
    if (!app || !app->state) return cfire_owned_str_copy("", 0);
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    return cfire_owned_str_copy(app->state->tray_tooltip.data(), app->state->tray_tooltip.size());
}

size_t cfire_webui_tray_items_count(cfire_webui_app_t app) {
    if (!app || !app->state) return 0;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    return app->state->tray_items.size();
}

void cfire_webui_hide_window(cfire_webui_app_t app) {
    if (!app || !app->state) return;
    std::function<void()> fn;
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        app->state->window_hidden = true;
        fn = app->state->platform_hide_window;
    }
    if (fn) fn();
}

void cfire_webui_show_window(cfire_webui_app_t app) {
    if (!app || !app->state) return;
    std::function<void()> fn;
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        app->state->window_hidden = false;
        fn = app->state->platform_show_window;
    }
    if (fn) fn();
}

bool cfire_webui_is_window_hidden(cfire_webui_app_t app) {
    if (!app || !app->state) return false;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    return app->state->window_hidden;
}

void cfire_webui_set_hide_on_close(cfire_webui_app_t app, bool enabled) {
    if (!app || !app->state) return;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    app->state->hide_on_close = enabled;
}

bool cfire_webui_hide_on_close(cfire_webui_app_t app) {
    if (!app || !app->state) return false;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    return app->state->hide_on_close;
}

void cfire_webui_quit(cfire_webui_app_t app) {
    if (!app || !app->state) return;
    app->state->quit_requested.store(true, std::memory_order_relaxed);
    std::function<void()> fn;
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        fn = app->state->platform_quit;
    }
    if (fn) fn();
}

void cfire_webui_close(cfire_webui_app_t app) {
    if (!app || !app->state) return;
    app->state->closed.store(true, std::memory_order_relaxed);
    cfire_webui_quit(app);
    decltype(app->state->rpc_handlers) dead_rpc;
    decltype(app->state->async_rpc_handlers) dead_async_rpc;
    decltype(app->state->event_listeners) dead_events;
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        dead_rpc.swap(app->state->rpc_handlers);
        dead_async_rpc.swap(app->state->async_rpc_handlers);
        dead_events.swap(app->state->event_listeners);
    }
}

cfire_owned_str cfire_webui_open_file_dialog(cfire_webui_app_t app, cfire_str_view dialog_title) {
    if (!app || !app->state || is_headless_test_env()) {
        return cfire_owned_str_copy("", 0);
    }
    auto title_sv = cfire::abi::to_sv(dialog_title);
    std::string chosen;
#if defined(__APPLE__)
    auto ops = cfire::webui::internal::get_apple_ops();
    if (ops.open_file_dialog) {
        chosen = ops.open_file_dialog(app->state, title_sv);
    }
#elif defined(CFIRE_HAS_LINUX_WEBKITGTK)
    if (gtk_init_check(nullptr, nullptr)) {
        GtkWindow* parent = nullptr;
        {
            std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
            if (app->state->native_window_handle) {
                parent = GTK_WINDOW(app->state->native_window_handle);
            }
        }
        GtkWidget* dialog = gtk_file_chooser_dialog_new(
            std::string(title_sv).c_str(),
            parent,
            GTK_FILE_CHOOSER_ACTION_OPEN,
            "_Cancel", GTK_RESPONSE_CANCEL,
            "_Open", GTK_RESPONSE_ACCEPT,
            nullptr);
        if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
            char* filename = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
            if (filename) {
                chosen = filename;
                g_free(filename);
            }
        }
        gtk_widget_destroy(dialog);
        while (gtk_events_pending()) gtk_main_iteration();
    }
#elif defined(_WIN32)
    HWND owner = nullptr;
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        owner = app->state->win32_hwnd;
    }
    chosen = cfire::webui::detail::win32_open_file_dialog(title_sv, owner);
#else
    (void)title_sv;
#endif
    return cfire_owned_str_copy(chosen.data(), chosen.size());
}

cfire_owned_str cfire_webui_save_file_dialog(
    cfire_webui_app_t app,
    cfire_str_view dialog_title,
    cfire_str_view default_name
) {
    if (!app || !app->state || is_headless_test_env()) {
        return cfire_owned_str_copy("", 0);
    }
    auto title_sv = cfire::abi::to_sv(dialog_title);
    auto def_sv = cfire::abi::to_sv(default_name);
    std::string chosen;
#if defined(__APPLE__)
    auto ops = cfire::webui::internal::get_apple_ops();
    if (ops.save_file_dialog) {
        chosen = ops.save_file_dialog(app->state, title_sv, def_sv);
    }
#elif defined(CFIRE_HAS_LINUX_WEBKITGTK)
    if (gtk_init_check(nullptr, nullptr)) {
        GtkWindow* parent = nullptr;
        {
            std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
            if (app->state->native_window_handle) {
                parent = GTK_WINDOW(app->state->native_window_handle);
            }
        }
        GtkWidget* dialog = gtk_file_chooser_dialog_new(
            std::string(title_sv).c_str(),
            parent,
            GTK_FILE_CHOOSER_ACTION_SAVE,
            "_Cancel", GTK_RESPONSE_CANCEL,
            "_Save", GTK_RESPONSE_ACCEPT,
            nullptr);
        gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dialog), TRUE);
        if (!def_sv.empty()) {
            gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dialog), std::string(def_sv).c_str());
        }
        if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
            char* filename = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
            if (filename) {
                chosen = filename;
                g_free(filename);
            }
        }
        gtk_widget_destroy(dialog);
        while (gtk_events_pending()) gtk_main_iteration();
    }
#elif defined(_WIN32)
    HWND owner = nullptr;
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        owner = app->state->win32_hwnd;
    }
    chosen = cfire::webui::detail::win32_save_file_dialog(title_sv, def_sv, owner);
#else
    (void)title_sv;
    (void)def_sv;
#endif
    return cfire_owned_str_copy(chosen.data(), chosen.size());
}

void cfire_webui_clipboard_set(
    cfire_webui_app_t app,
    cfire_str_view text,
    bool concealed,
    int64_t clear_after_ms
) {
    if (!app || !app->state) return;
    const bool is_headless = is_headless_test_env();
    auto text_sv = cfire::abi::to_sv(text);
    std::uint64_t gen = 0;
    {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        if (!app->state->clipboard_fallback.empty()) {
            volatile char* p = app->state->clipboard_fallback.data();
            for (std::size_t i = 0; i < app->state->clipboard_fallback.size(); ++i) p[i] = 0;
            app->state->clipboard_fallback.clear();
        }
        if (is_headless) {
            app->state->clipboard_fallback = std::string(text_sv);
        }
        app->state->last_clipboard_concealed = concealed;
        gen = ++app->state->clipboard_generation;
    }

#if defined(__APPLE__)
    auto ops = cfire::webui::internal::get_apple_ops();
    if (ops.clipboard_set) {
        ops.clipboard_set(app->state, text_sv, concealed, clear_after_ms, is_headless, gen);
        return;
    }
#elif defined(CFIRE_HAS_LINUX_WEBKITGTK)
    std::uint64_t linux_clip_epoch = 0;
    if (!is_headless) {
        linux_clip_epoch = cfire::webui::detail::linux_clipboard_set(text_sv, concealed);
    }
    if (clear_after_ms > 0) {
        auto st = app->state;
        std::thread([st, gen, clear_after_ms, is_headless, linux_clip_epoch]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(clear_after_ms));
            {
                std::lock_guard<std::recursive_mutex> lock(st->mtx);
                if (st->clipboard_generation != gen) return;
                if (!st->clipboard_fallback.empty()) {
                    volatile char* p = st->clipboard_fallback.data();
                    for (std::size_t i = 0; i < st->clipboard_fallback.size(); ++i) p[i] = 0;
                    st->clipboard_fallback.clear();
                }
                st->last_clipboard_concealed = false;
            }
            if (!is_headless) {
                g_idle_add_full(
                    G_PRIORITY_DEFAULT,
                    cfire::webui::detail::linux_idle_clear_clipboard,
                    new cfire::webui::detail::LinuxIdleClearClipPayload{linux_clip_epoch},
                    nullptr);
            }
        }).detach();
    }
    return;
#elif defined(_WIN32)
    if (!is_headless) {
        HWND owner = nullptr;
        {
            std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
            owner = app->state->win32_hwnd;
        }
        cfire::webui::detail::win32_clipboard_set(text_sv, concealed, owner);
    }
#else
    (void)text_sv;
#endif

    if (clear_after_ms > 0) {
        auto st = app->state;
        std::thread([st, gen, clear_after_ms, is_headless]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(clear_after_ms));
            {
                std::lock_guard<std::recursive_mutex> lock(st->mtx);
                if (st->clipboard_generation != gen) return;
                if (!st->clipboard_fallback.empty()) {
                    volatile char* p = st->clipboard_fallback.data();
                    for (std::size_t i = 0; i < st->clipboard_fallback.size(); ++i) p[i] = 0;
                    st->clipboard_fallback.clear();
                }
                st->last_clipboard_concealed = false;
            }
            (void)is_headless;
#if defined(_WIN32)
            if (!is_headless) {
                HWND owner = nullptr;
                {
                    std::lock_guard<std::recursive_mutex> lock(st->mtx);
                    owner = st->win32_hwnd;
                }
                cfire::webui::detail::win32_clipboard_set("", false, owner);
            }
#endif
        }).detach();
    }
}

bool cfire_webui_is_clipboard_concealed(cfire_webui_app_t app) {
    if (!app || !app->state) return false;
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    return app->state->last_clipboard_concealed;
}

cfire_owned_str cfire_webui_clipboard_get(cfire_webui_app_t app) {
    if (!app || !app->state) return cfire_owned_str_copy("", 0);
    if (is_headless_test_env()) {
        std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
        return cfire_owned_str_copy(app->state->clipboard_fallback.data(), app->state->clipboard_fallback.size());
    }
    std::string out;
#if defined(__APPLE__)
    auto ops = cfire::webui::internal::get_apple_ops();
    if (ops.clipboard_get) {
        out = ops.clipboard_get(app->state);
    }
#elif defined(CFIRE_HAS_LINUX_WEBKITGTK)
    if (gtk_init_check(nullptr, nullptr)) {
        GtkClipboard* cb = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
        if (cb) {
            gchar* txt = gtk_clipboard_wait_for_text(cb);
            if (txt) {
                out = txt;
                g_free(txt);
            }
        }
    }
#elif defined(_WIN32)
    out = cfire::webui::detail::win32_clipboard_get();
#endif
    return cfire_owned_str_copy(out.data(), out.size());
}

void cfire_webui_monospace_fonts(
    cfire_webui_app_t app,
    cfire_owned_str** out_fonts,
    size_t* out_count
) {
    (void)app;
    if (out_fonts) *out_fonts = nullptr;
    if (out_count) *out_count = 0;
    std::vector<std::string> fonts;
#if defined(__APPLE__)
    auto ops = cfire::webui::internal::get_apple_ops();
    if (ops.monospace_fonts) {
        fonts = ops.monospace_fonts();
    }
    if (fonts.empty() && !CFIRE_WEBUI_IOS) {
        if (void* objc_lib = ::dlopen("/usr/lib/libobjc.A.dylib", RTLD_LAZY | RTLD_LOCAL)) {
            (void)::dlopen("/System/Library/Frameworks/AppKit.framework/AppKit", RTLD_LAZY | RTLD_LOCAL);
            using ObjcGetClassFn = void*(*)(const char*);
            using SelRegisterNameFn = void*(*)(const char*);
            using ObjcMsgSendFn = void(*)();
            auto get_class = reinterpret_cast<ObjcGetClassFn>(::dlsym(objc_lib, "objc_getClass"));
            auto sel_reg = reinterpret_cast<SelRegisterNameFn>(::dlsym(objc_lib, "sel_registerName"));
            auto msg_send = reinterpret_cast<ObjcMsgSendFn>(::dlsym(objc_lib, "objc_msgSend"));
            if (get_class && sel_reg && msg_send) {
                void* fmCls = get_class("NSFontManager");
                void* fontCls = get_class("NSFont");
                void* poolCls = get_class("NSAutoreleasePool");
                void* pool = poolCls
                    ? reinterpret_cast<void*(*)(void*, void*)>(msg_send)(
                        reinterpret_cast<void*(*)(void*, void*)>(msg_send)(poolCls, sel_reg("alloc")),
                        sel_reg("init"))
                    : nullptr;
                void* fm = fmCls ? reinterpret_cast<void*(*)(void*, void*)>(msg_send)(fmCls, sel_reg("sharedFontManager")) : nullptr;
                void* names = fm
                    ? reinterpret_cast<void*(*)(void*, void*, unsigned long)>(msg_send)(
                        fm, sel_reg("availableFontNamesWithTraits:"), 0x00000400UL)
                    : nullptr;
                if (names) {
                    unsigned long count = reinterpret_cast<unsigned long(*)(void*, void*)>(msg_send)(names, sel_reg("count"));
                    std::set<std::string> unique_families;
                    for (unsigned long i = 0; i < count; ++i) {
                        void* nameObj = reinterpret_cast<void*(*)(void*, void*, unsigned long)>(msg_send)(
                            names, sel_reg("objectAtIndex:"), i);
                        if (!nameObj) continue;
                        void* fontObj = fontCls
                            ? reinterpret_cast<void*(*)(void*, void*, void*, double)>(msg_send)(
                                fontCls, sel_reg("fontWithName:size:"), nameObj, 12.0)
                            : nullptr;
                        void* famObj = fontObj
                            ? reinterpret_cast<void*(*)(void*, void*)>(msg_send)(fontObj, sel_reg("familyName"))
                            : nameObj;
                        const char* utf8 = famObj
                            ? reinterpret_cast<const char*(*)(void*, void*)>(msg_send)(famObj, sel_reg("UTF8String"))
                            : nullptr;
                        if (utf8 && utf8[0] != '.' && utf8[0] != '\0') {
                            unique_families.emplace(utf8);
                        }
                    }
                    fonts.assign(unique_families.begin(), unique_families.end());
                }
                if (pool) {
                    reinterpret_cast<void(*)(void*, void*)>(msg_send)(pool, sel_reg("drain"));
                }
            }
        }
    }
#elif defined(__linux__)
    FILE* fp = ::popen("fc-list :spacing=mono family 2>/dev/null", "r");
    if (fp) {
        std::set<std::string> unique_families;
        char line[1024];
        while (std::fgets(line, sizeof(line), fp) != nullptr) {
            std::string_view sv(line);
            while (!sv.empty() && (sv.back() == '\n' || sv.back() == '\r' || sv.back() == ' ')) sv.remove_suffix(1);
            std::size_t pos = 0;
            while (pos < sv.size()) {
                auto comma = sv.find(',', pos);
                std::string_view part = (comma == std::string_view::npos) ? sv.substr(pos) : sv.substr(pos, comma - pos);
                while (!part.empty() && part.front() == ' ') part.remove_prefix(1);
                while (!part.empty() && part.back() == ' ') part.remove_suffix(1);
                if (!part.empty()) unique_families.emplace(part);
                if (comma == std::string_view::npos) break;
                pos = comma + 1;
            }
        }
        ::pclose(fp);
        fonts.assign(unique_families.begin(), unique_families.end());
    }
#elif defined(_WIN32)
    fonts = cfire::webui::detail::win32_monospace_fonts();
#endif
    if (!out_fonts || !out_count || fonts.empty()) return;
    auto* arr = static_cast<cfire_owned_str*>(cfire_alloc(fonts.size() * sizeof(cfire_owned_str), alignof(cfire_owned_str)));
    if (!arr) return;
    for (std::size_t i = 0; i < fonts.size(); ++i) {
        arr[i] = cfire_owned_str_copy(fonts[i].data(), fonts[i].size());
    }
    *out_fonts = arr;
    *out_count = fonts.size();
}

void cfire_webui_free_str_list(cfire_owned_str* items, size_t count) {
    if (!items) return;
    for (std::size_t i = 0; i < count; ++i) {
        cfire_owned_str_free(&items[i]);
    }
    cfire_free(items, count * sizeof(cfire_owned_str), alignof(cfire_owned_str));
}

bool cfire_webui_runtime_version(cfire_owned_str* out_ver) {
    if (out_ver) *out_ver = cfire_owned_str{nullptr, 0, 0};
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    return false;
#elif defined(__APPLE__) && !CFIRE_WEBUI_IOS
    if (void* objc_lib = ::dlopen("/usr/lib/libobjc.A.dylib", RTLD_LAZY | RTLD_LOCAL)) {
        (void)::dlopen("/System/Library/Frameworks/WebKit.framework/WebKit", RTLD_LAZY | RTLD_LOCAL);
        using ObjcGetClassFn = void*(*)(const char*);
        using SelRegisterNameFn = void*(*)(const char*);
        using ObjcMsgSendFn = void(*)();
        auto get_class = reinterpret_cast<ObjcGetClassFn>(::dlsym(objc_lib, "objc_getClass"));
        auto sel_reg = reinterpret_cast<SelRegisterNameFn>(::dlsym(objc_lib, "sel_registerName"));
        auto msg_send = reinterpret_cast<ObjcMsgSendFn>(::dlsym(objc_lib, "objc_msgSend"));
        if (get_class && sel_reg && msg_send) {
            void* nsStrCls = get_class("NSString");
            void* nsBundleCls = get_class("NSBundle");
            if (nsStrCls && nsBundleCls) {
                auto mk_str = [&](const char* s) -> void* {
                    return reinterpret_cast<void*(*)(void*, void*, const char*)>(msg_send)(
                        nsStrCls, sel_reg("stringWithUTF8String:"), s);
                };
                void* bid = mk_str("com.apple.WebKit");
                void* bundle = bid
                    ? reinterpret_cast<void*(*)(void*, void*, void*)>(msg_send)(
                        nsBundleCls, sel_reg("bundleWithIdentifier:"), bid)
                    : nullptr;
                if (!bundle) {
                    void* bpath = mk_str("/System/Library/Frameworks/WebKit.framework");
                    bundle = bpath
                        ? reinterpret_cast<void*(*)(void*, void*, void*)>(msg_send)(
                            nsBundleCls, sel_reg("bundleWithPath:"), bpath)
                        : nullptr;
                }
                if (bundle) {
                    for (const char* k : {"CFBundleShortVersionString", "CFBundleVersion"}) {
                        void* key = mk_str(k);
                        void* val = key
                            ? reinterpret_cast<void*(*)(void*, void*, void*)>(msg_send)(
                                bundle, sel_reg("objectForInfoDictionaryKey:"), key)
                            : nullptr;
                        const char* utf8 = val
                            ? reinterpret_cast<const char*(*)(void*, void*)>(msg_send)(val, sel_reg("UTF8String"))
                            : nullptr;
                        if (utf8 && utf8[0] != '\0') {
                            if (out_ver) *out_ver = cfire_owned_str_copy(utf8, std::strlen(utf8));
                            return true;
                        }
                    }
                }
            }
        }
    }
    return false;
#elif defined(CFIRE_HAS_LINUX_WEBKITGTK)
    std::string v = std::format("{}.{}.{}",
        webkit_get_major_version(),
        webkit_get_minor_version(),
        webkit_get_micro_version());
    if (out_ver) *out_ver = cfire_owned_str_copy(v.data(), v.size());
    return true;
#elif defined(__linux__)
    for (const char* so_name : {"libwebkit2gtk-4.1.so.0", "libwebkit2gtk-4.0.so.37"}) {
        if (void* wk = ::dlopen(so_name, RTLD_LAZY | RTLD_LOCAL)) {
            using VerPartFn = unsigned int(*)();
            auto maj = reinterpret_cast<VerPartFn>(::dlsym(wk, "webkit_get_major_version"));
            auto min = reinterpret_cast<VerPartFn>(::dlsym(wk, "webkit_get_minor_version"));
            auto mic = reinterpret_cast<VerPartFn>(::dlsym(wk, "webkit_get_micro_version"));
            if (maj && min && mic) {
                std::string v = std::format("{}.{}.{}", maj(), min(), mic());
                if (out_ver) *out_ver = cfire_owned_str_copy(v.data(), v.size());
                return true;
            }
        }
    }
    return false;
#elif defined(_WIN32)
    if (auto v = cfire::webui::detail::wv2_runtime_version(); v.has_value()) {
        if (out_ver) *out_ver = cfire_owned_str_copy(v->data(), v->size());
        return true;
    }
    return false;
#else
    return false;
#endif
}

cfire_status_t cfire_webui_call_rpc(
    cfire_webui_app_t app,
    cfire_str_view method,
    cfire_str_view params_json,
    cfire_owned_str* out_result,
    cfire_error* out_err
) {
    if (!app || !app->state) {
        cfire::abi::set_err(out_err, "invalid webui app handle", 1);
        return 1;
    }
    auto res = app->state->call_rpc_internal(cfire::abi::to_sv(method), cfire::abi::to_sv(params_json));
    if (!res) {
        cfire::abi::set_err(out_err, res.error());
        return res.error().code() != 0 ? res.error().code() : 1;
    }
    if (out_result) *out_result = cfire_owned_str_copy(res->data(), res->size());
    return CFIRE_OK;
}

void cfire_webui_dispatch_event(cfire_webui_app_t app, cfire_str_view event, cfire_str_view data_json) {
    if (!app || !app->state) return;
    app->state->dispatch_event_internal(cfire::abi::to_sv(event), std::string(cfire::abi::to_sv(data_json)));
}

void cfire_webui_handle_ipc(cfire_webui_app_t app, cfire_str_view raw_ipc_json) {
    if (!app || !app->state) return;
    app->state->handle_ipc_message(cfire::abi::to_sv(raw_ipc_json));
}

cfire_owned_str cfire_webui_resolve_asset_content(cfire_webui_app_t app, cfire_str_view path) {
    if (!app || !app->state) return cfire_owned_str_copy("", 0);
    if (auto a = app->state->resolve_asset(cfire::abi::to_sv(path))) {
        return cfire_owned_str_copy(a->content.data(), a->content.size());
    }
    return cfire_owned_str_copy("", 0);
}

cfire_owned_str cfire_webui_resolve_asset_mime(cfire_webui_app_t app, cfire_str_view path) {
    if (!app || !app->state) return cfire_owned_str_copy("", 0);
    if (auto a = app->state->resolve_asset(cfire::abi::to_sv(path))) {
        return cfire_owned_str_copy(a->mime.data(), a->mime.size());
    }
    return cfire_owned_str_copy("", 0);
}

int64_t cfire_webui_emitted_events_count(cfire_webui_app_t app, cfire_str_view event) {
    if (!app || !app->state) return 0;
    auto ev_sv = cfire::abi::to_sv(event);
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    if (ev_sv.empty()) {
        std::int64_t total = 0;
        for (const auto& [_, hist] : app->state->emitted_history) total += hist.size();
        return total;
    }
    if (auto it = app->state->emitted_history.find(std::string(ev_sv)); it != app->state->emitted_history.end()) {
        return static_cast<std::int64_t>(it->second.size());
    }
    return 0;
}

cfire_owned_str cfire_webui_last_emitted_payload(cfire_webui_app_t app, cfire_str_view event) {
    if (!app || !app->state) return cfire_owned_str_copy("", 0);
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    if (auto it = app->state->emitted_history.find(std::string(cfire::abi::to_sv(event)));
        it != app->state->emitted_history.end() && !it->second.empty()) {
        return cfire_owned_str_copy(it->second.back().data(), it->second.back().size());
    }
    return cfire_owned_str_copy("", 0);
}

cfire_owned_str cfire_webui_last_emitted_topic(cfire_webui_app_t app) {
    if (!app || !app->state) return cfire_owned_str_copy("", 0);
    std::lock_guard<std::recursive_mutex> lock(app->state->mtx);
    return cfire_owned_str_copy(app->state->last_emitted_topic.data(), app->state->last_emitted_topic.size());
}

cfire_status_t cfire_webui_run_webview_test(
    cfire_webui_app_t app,
    int32_t timeout_ms,
    bool* out_ok,
    cfire_error* out_err
) {
    if (!app || !app->state) {
        cfire::abi::set_err(out_err, "invalid webui app handle", 1);
        return 1;
    }
#if defined(__APPLE__)
    auto ops = cfire::webui::internal::get_apple_ops();
    if (ops.run_webview_test) {
        auto res = ops.run_webview_test(app->state, timeout_ms);
        if (!res) {
            cfire::abi::set_err(out_err, res.error());
            return res.error().code() != 0 ? res.error().code() : 1;
        }
        if (out_ok) *out_ok = *res;
        return CFIRE_OK;
    }
    (void)timeout_ms;
    if (out_ok) *out_ok = true;
    return CFIRE_OK;
#elif defined(CFIRE_HAS_LINUX_WEBKITGTK)
    auto res = cfire::webui::detail::run_linux_webview_test(app->state, timeout_ms);
    if (!res) {
        cfire::abi::set_err(out_err, res.error());
        return res.error().code() != 0 ? res.error().code() : 1;
    }
    if (out_ok) *out_ok = *res;
    return CFIRE_OK;
#elif defined(_WIN32)
    cfire::webui::detail::run_win32_webview2(app->state, true, timeout_ms);
    if (out_ok) *out_ok = app->state->quit_requested.load(std::memory_order_relaxed);
    return CFIRE_OK;
#else
    (void)timeout_ms;
    if (out_ok) *out_ok = true;
    return CFIRE_OK;
#endif
}

void cfire_webui_run(cfire_webui_app_t app) {
    if (!app || !app->state) return;
    if (const char* env_h = std::getenv("CFIRE_HEADLESS_TEST"); env_h && std::string_view(env_h) == "1") {
        return;
    }
    app->state->quit_requested.store(false, std::memory_order_relaxed);
#if defined(__APPLE__)
    auto ops = cfire::webui::internal::get_apple_ops();
    if (ops.run) ops.run(app->state);
#elif defined(CFIRE_HAS_LINUX_WEBKITGTK)
    cfire::webui::detail::run_linux_webkitgtk(app->state);
#elif defined(_WIN32)
    cfire::webui::detail::run_win32_webview2(app->state, false, 0);
#endif
}

} // extern "C"
