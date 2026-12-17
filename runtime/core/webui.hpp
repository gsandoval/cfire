#pragma once

// cfire Standard Library — Native Desktop & Mobile WebUI Engine (`ext:webui`)

#if defined(CFIRE_TEST_LINUX_WEBKITGTK_BACKEND) || defined(CFIRE_TEST_WIN32_BACKEND) || defined(CFIRE_WEBUI_INLINE_BACKEND)

// Inline backend mode for mock-COM / mock-GTK / mock-Cocoa white-box unit tests
#include "webui/bridge.hpp"
#include "../detail/cfire_encoding_util.hpp"
#include "webui/macos_ios.hpp"
#include "webui/linux_gtk.hpp"
#include "webui/windows_webview2.hpp"

namespace cfire::webui {

namespace detail {
template <typename Fn, typename... Args>
[[nodiscard]] inline auto invoke_and_marshal_rpc(Fn&& f, Args&&... args) -> std::expected<std::string, cfire::Error> {
    using Ret = std::invoke_result_t<Fn, Args...>;
    if constexpr (std::is_void_v<Ret>) {
        std::forward<Fn>(f)(std::forward<Args>(args)...);
        return std::string("null");
    } else if constexpr (is_expected<Ret>::value) {
        auto res = std::forward<Fn>(f)(std::forward<Args>(args)...);
        if (!res) return std::unexpected(res.error());
        using ValT = typename Ret::value_type;
        if constexpr (std::is_void_v<ValT>) {
            return std::string("null");
        } else {
            return cfire::json::stringify(*res);
        }
    } else {
        auto res = std::forward<Fn>(f)(std::forward<Args>(args)...);
        return cfire::json::stringify(res);
    }
}
} // namespace detail

class App {
public:
    App() : state_(std::make_shared<detail::AppState>()) {
#if defined(CFIRE_HAS_WIN32_BACKEND)
        (void)detail::win32_enable_per_monitor_dpi_v2();
#endif
        register_default_serve_dirs();
    }

    App(std::string_view title, std::int32_t width, std::int32_t height)
        : state_(std::make_shared<detail::AppState>())
    {
#if defined(CFIRE_HAS_WIN32_BACKEND)
        (void)detail::win32_enable_per_monitor_dpi_v2();
#endif
        state_->title = std::string(title);
        state_->width = width > 0 ? width : 960;
        state_->height = height > 0 ? height : 640;
        register_default_serve_dirs();
    }

    // --- Typed Two-Way RPC Binding (`app.bind[ReqStruct]("method") |req| { ... }`) ---

    template <typename ReqStruct, typename Fn>
    void bind(std::string_view name, Fn&& fn) {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        state_->rpc_handlers[std::string(name)] =
            [f = std::forward<Fn>(fn)](std::string_view params_json) mutable -> std::expected<std::string, cfire::Error> {
                std::string payload = params_json.empty() ? "{}" : std::string(params_json);
                auto parsed = cfire::json::parse<ReqStruct>(payload);
                if (!parsed) return std::unexpected(parsed.error());
                return detail::invoke_and_marshal_rpc(f, *parsed);
            };
    }

    template <typename Fn>
    void bind_action(std::string_view name, Fn&& fn) {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        state_->rpc_handlers[std::string(name)] =
            [f = std::forward<Fn>(fn)](std::string_view params_json) mutable -> std::expected<std::string, cfire::Error> {
                if constexpr (std::is_invocable_v<decltype(f)&>) {
                    return detail::invoke_and_marshal_rpc(f);
                } else {
                    std::string arg(params_json.empty() ? "{}" : params_json);
                    return detail::invoke_and_marshal_rpc(f, arg);
                }
            };
    }

    template <typename Fn>
    void bind_raw(std::string_view name, Fn&& fn) {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        state_->rpc_handlers[std::string(name)] =
            [f = std::forward<Fn>(fn)](std::string_view params_json) mutable -> std::expected<std::string, cfire::Error> {
                std::string arg(params_json.empty() ? "{}" : params_json);
                using Ret = std::invoke_result_t<decltype(f)&, const std::string&>;
                if constexpr (detail::is_expected<Ret>::value) {
                    return f(arg);
                } else if constexpr (std::is_void_v<Ret>) {
                    f(arg);
                    return std::string("null");
                } else {
                    return std::string(f(arg));
                }
            };
    }

    template <typename ReqStruct, typename Fn>
    void bind_async(std::string_view name, Fn&& fn) {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        auto shared_fn = std::make_shared<std::decay_t<Fn>>(std::forward<Fn>(fn));
        state_->async_rpc_handlers[std::string(name)] =
            [shared_fn](std::string_view params_json, std::function<void(std::expected<std::string, cfire::Error>)> reply) {
                std::string payload = params_json.empty() ? "{}" : std::string(params_json);
                std::thread([shared_fn, payload = std::move(payload), reply = std::move(reply)]() mutable {
                    auto parsed = cfire::json::parse<ReqStruct>(payload);
                    if (!parsed) {
                        reply(std::unexpected(parsed.error()));
                        return;
                    }
                    reply(detail::invoke_and_marshal_rpc(*shared_fn, *parsed));
                }).detach();
            };
    }

    template <typename Fn>
    void bind_action_async(std::string_view name, Fn&& fn) {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        auto shared_fn = std::make_shared<std::decay_t<Fn>>(std::forward<Fn>(fn));
        state_->async_rpc_handlers[std::string(name)] =
            [shared_fn](std::string_view params_json, std::function<void(std::expected<std::string, cfire::Error>)> reply) {
                std::string payload = params_json.empty() ? "{}" : std::string(params_json);
                std::thread([shared_fn, payload = std::move(payload), reply = std::move(reply)]() mutable {
                    if constexpr (std::is_invocable_v<decltype(*shared_fn)&>) {
                        reply(detail::invoke_and_marshal_rpc(*shared_fn));
                    } else {
                        reply(detail::invoke_and_marshal_rpc(*shared_fn, payload));
                    }
                }).detach();
            };
    }

    // --- Bidirectional Event Bus (`app.on` & `app.emit`) ---

    template <typename Fn>
    void on(std::string_view event, Fn&& fn) {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        state_->event_listeners[std::string(event)].push_back(
            [f = std::forward<Fn>(fn)](const std::string& payload) mutable {
                if constexpr (std::is_invocable_v<decltype(f)&, const std::string&>) {
                    f(payload);
                } else {
                    f();
                }
            });
    }

    template <typename T>
    void emit(std::string_view event, const T& payload) {
        std::string json_val = cfire::json::stringify(payload);
        {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            state_->record_emitted(event, json_val);
        }
        std::string ev_escaped = cfire::json::escape_string(event);
        state_->eval_js(std::format("window.__cfire_event_dispatch(\"{}\", {});", ev_escaped, json_val));
    }

    void emit_bytes(std::string_view event, std::span<const std::uint8_t> data) {
        std::string b64 = cfire::detail::base64_encode(data);
        {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            state_->record_emitted(event, b64);
        }
        std::string ev_escaped = cfire::json::escape_string(event);
        state_->eval_js(std::format("window.__cfire_event_dispatch_bytes(\"{}\", \"{}\");", ev_escaped, b64));
    }


    void clear_history() {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        state_->emitted_history.clear();
        state_->eval_history.clear();
    }

    void set_max_history(std::size_t max_entries) {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        state_->max_history_entries = max_entries;
    }

    // --- Reactive Key-Value State Store ---

    void set_state(std::string_view key, std::string_view val) {
        {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            state_->kv_state[std::string(key)] = std::string(val);
        }
        std::string k_esc = cfire::json::escape_string(key);
        std::string v_esc = cfire::json::escape_string(val);
        std::string json_obj = std::format("{{\"key\":\"{}\",\"value\":\"{}\"}}", k_esc, v_esc);
        {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            state_->record_emitted("state:change", json_obj);
        }
        state_->eval_js(std::format("window.__cfire_event_dispatch(\"state:change\", {});", json_obj));
    }

    [[nodiscard]] auto get_state(std::string_view key) const -> std::string {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        if (auto it = state_->kv_state.find(std::string(key)); it != state_->kv_state.end()) {
            return it->second;
        }
        return "";
    }

    // --- Asset VFS (`app://localhost/`) ---

    void set_html(std::string_view html) {
        embed_asset("/index.html", html, "text/html; charset=utf-8");
    }

    void embed_asset(std::string_view path, std::string_view content, std::string_view mime = "") {
        std::string norm = detail::normalize_asset_path(path);
        std::string resolved_mime = mime.empty() ? detail::guess_mime_type(norm) : std::string(mime);
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        state_->embedded_assets[norm] = detail::AssetEntry{
            .content = std::string(content),
            .mime = std::move(resolved_mime)
        };
    }

    void serve_dir(std::string_view dir_path) {
        if (dir_path.empty()) return;
        std::filesystem::path p(dir_path);
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        if (p.is_absolute()) {
            state_->serve_dirs.insert(state_->serve_dirs.begin(), p);
            return;
        }
        auto exe = detail::executable_dir();
        state_->serve_dirs.insert(state_->serve_dirs.begin(), exe / p);
        state_->serve_dirs.insert(state_->serve_dirs.begin(), exe / ".." / "Resources" / p);
        std::error_code ec;
        auto cwd = std::filesystem::current_path(ec);
        if (!ec) {
            state_->serve_dirs.insert(state_->serve_dirs.begin(), cwd / p);
        }
    }

    void eval(std::string_view js) {
        state_->eval_js(std::string(js));
    }

    // --- Window Chrome, Menus, Icon, Lifecycle & Appearance Controls ---

    void set_title(std::string_view title) {
        std::function<void(const std::string&)> fn;
        std::string s(title);
        {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            state_->title = s;
            fn = state_->platform_set_title;
        }
        if (fn) fn(s);
    }

    [[nodiscard]] auto title() const -> std::string {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        return state_->title;
    }

    void set_icon(std::string_view icon_path) {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        state_->icon_path = std::string(icon_path);
    }

    [[nodiscard]] auto icon() const -> std::string {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        return state_->icon_path;
    }

    void add_menu_item(std::string_view menu, std::string_view title, std::string_view shortcut, std::string_view event) {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        state_->custom_menus.push_back(detail::MenuItemSpec{
            .menu = std::string(menu),
            .title = std::string(title),
            .shortcut = std::string(shortcut),
            .event = std::string(event)
        });
    }

    [[nodiscard]] auto menu_items_count() const -> std::size_t {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        return state_->custom_menus.size();
    }

    void set_size(std::int32_t width, std::int32_t height) {
        std::function<void(std::int32_t, std::int32_t)> fn;
        {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            state_->width = width;
            state_->height = height;
            fn = state_->platform_set_size;
        }
        if (fn) fn(width, height);
    }

    void set_min_size(std::int32_t min_w, std::int32_t min_h) {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        state_->min_width = min_w;
        state_->min_height = min_h;
    }

    void set_max_size(std::int32_t max_w, std::int32_t max_h) {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        state_->max_width = max_w;
        state_->max_height = max_h;
    }

    void set_frameless(bool frameless) {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        state_->frameless = frameless;
    }

    void set_transparent(bool transparent) {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        state_->transparent = transparent;
    }

    void set_dark_mode(bool dark) {
        std::function<void(bool)> fn;
        {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            state_->dark_mode = dark;
            fn = state_->platform_set_dark_mode;
        }
        if (fn) fn(dark);
    }

    void set_always_on_top(bool on_top) {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        state_->always_on_top = on_top;
    }

    void set_devtools(bool enabled) {
        std::function<void(bool)> fn;
        {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            state_->devtools_enabled = enabled;
            fn = state_->platform_set_devtools;
        }
        if (fn) fn(enabled);
    }

    [[nodiscard]] auto devtools_enabled() const -> bool {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        return state_->devtools_enabled;
    }

    void set_context_menu(bool enabled) {
        std::function<void(bool)> fn;
        {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            state_->context_menu_enabled = enabled;
            fn = state_->platform_set_context_menu;
        }
        if (fn) fn(enabled);
    }

    [[nodiscard]] auto context_menu_enabled() const -> bool {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        return state_->context_menu_enabled;
    }

    void set_browser_keys(bool enabled) {
        std::function<void(bool)> fn;
        {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            state_->browser_keys_enabled = enabled;
            fn = state_->platform_set_browser_keys;
        }
        if (fn) fn(enabled);
    }

    [[nodiscard]] auto browser_keys_enabled() const -> bool {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        return state_->browser_keys_enabled;
    }

    void set_autofill(bool enabled) {
        std::function<void(bool)> fn;
        {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            state_->autofill_enabled = enabled;
            fn = state_->platform_set_autofill;
        }
        if (fn) {
            fn(enabled);
        } else {
            state_->eval_js(std::format("if(window.__cfire_set_autofill)window.__cfire_set_autofill({});", enabled ? "true" : "false"));
        }
    }

    [[nodiscard]] auto autofill_enabled() const -> bool {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        return state_->autofill_enabled;
    }

    void set_fullscreen(bool on) {
        std::function<void(bool)> set_fn;
        std::function<void()> tog_fn;
        bool need_toggle = false;
        {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            need_toggle = (state_->is_fullscreen != on);
            state_->is_fullscreen = on;
            set_fn = state_->platform_set_fullscreen;
            tog_fn = state_->platform_fullscreen;
        }
        if (set_fn) {
            set_fn(on);
        } else if (tog_fn) {
            if (need_toggle) tog_fn();
        } else {
            state_->notify_fullscreen_changed(on);
        }
    }

    [[nodiscard]] auto is_fullscreen() const -> bool {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        return state_->is_fullscreen;
    }

    void fullscreen() {
        bool target = false;
        {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            target = !state_->is_fullscreen;
        }
        set_fullscreen(target);
    }

    void minimize() {
        std::function<void()> fn;
        {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            state_->is_minimized = true;
            fn = state_->platform_minimize;
        }
        if (fn) fn();
    }

    void maximize() {
        std::function<void()> fn;
        {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            state_->is_maximized = !state_->is_maximized;
            fn = state_->platform_maximize;
        }
        if (fn) fn();
    }

    void center() {
        std::function<void()> fn;
        {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            fn = state_->platform_center;
        }
        if (fn) fn();
    }

    void allow_navigation_origin(std::string_view origin) {
        state_->add_allowed_navigation_origin(origin);
    }

    [[nodiscard]] auto initial_url() const -> std::optional<std::string> {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        return state_->initial_url;
    }

    [[nodiscard]] auto native_window_handle() const -> void* {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        return state_->native_window_handle;
    }

    [[nodiscard]] auto native_webview_handle() const -> void* {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        return state_->native_webview_handle;
    }

    [[nodiscard]] auto native_controller_handle() const -> void* {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        return state_->native_controller_handle;
    }

    [[nodiscard]] auto native_view_controller_handle() const -> void* {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        return state_->native_view_controller_handle;
    }

    // --- System Tray / Menu Bar Icon & Hide-on-Close Lifecycle ---

    void set_tray(std::string_view icon_path, std::string_view tooltip = "") {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        state_->has_tray = true;
        state_->tray_icon_path = std::string(icon_path);
        state_->tray_tooltip = std::string(tooltip);
    }

    void add_tray_item(std::string_view title, std::string_view event) {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        state_->has_tray = true;
        state_->tray_items.push_back(detail::TrayItemSpec{
            .title = std::string(title),
            .event = std::string(event)
        });
    }

    [[nodiscard]] auto has_tray() const -> bool {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        return state_->has_tray;
    }

    [[nodiscard]] auto tray_shown() const -> bool {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        return state_->tray_shown;
    }

    void set_tray_item_title(std::string_view event, std::string_view title) {
        std::function<void(const std::string&, const std::string&)> fn;
        std::string ev_s(event);
        std::string title_s(title);
        {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            for (auto& item : state_->tray_items) {
                if (item.event == ev_s) {
                    item.title = title_s;
                }
            }
            fn = state_->platform_set_tray_item_title;
        }
        if (fn) fn(ev_s, title_s);
    }

    [[nodiscard]] auto tray_tooltip() const -> std::string {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        return state_->tray_tooltip;
    }

    [[nodiscard]] auto tray_items_count() const -> std::size_t {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        return state_->tray_items.size();
    }

    void hide_window() {
        std::function<void()> fn;
        {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            state_->window_hidden = true;
            fn = state_->platform_hide_window;
        }
        if (fn) fn();
    }

    void show_window() {
        std::function<void()> fn;
        {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            state_->window_hidden = false;
            fn = state_->platform_show_window;
        }
        if (fn) fn();
    }

    [[nodiscard]] auto is_window_hidden() const -> bool {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        return state_->window_hidden;
    }

    void set_hide_on_close(bool enabled) {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        state_->hide_on_close = enabled;
    }

    [[nodiscard]] auto hide_on_close() const -> bool {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        return state_->hide_on_close;
    }

    void quit() {
        state_->quit_requested.store(true, std::memory_order_relaxed);
        std::function<void()> fn;
        {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            fn = state_->platform_quit;
        }
        if (fn) fn();
    }

    void close() noexcept {
        if (!state_) return;
        state_->closed.store(true, std::memory_order_relaxed);
        quit();
    }

    // --- Native OS Dialogs ---

    [[nodiscard]] auto open_file_dialog(std::string_view dialog_title = "Open File") const -> std::string {
#if defined(CFIRE_TEST_MODE)
        if (const char* env_h = std::getenv("CFIRE_HEADLESS_TEST"); env_h && std::string_view(env_h) == "1") {
            return "";
        }
#endif
#if defined(__APPLE__) && defined(__OBJC__) && !CFIRE_WEBUI_IOS
        NSOpenPanel* panel = [NSOpenPanel openPanel];
        [panel setTitle:[NSString stringWithUTF8String:std::string(dialog_title).c_str()]];
        [panel setCanChooseFiles:YES];
        [panel setCanChooseDirectories:NO];
        [panel setAllowsMultipleSelection:NO];
        if ([panel runModal] == NSModalResponseOK) {
            NSURL* url = [[panel URLs] firstObject];
            if (url && url.path) return std::string([url.path UTF8String]);
        }
#elif defined(CFIRE_HAS_LINUX_WEBKITGTK) && !defined(CFIRE_TEST_LINUX_WEBKITGTK_BACKEND)
        if (gtk_init_check(nullptr, nullptr)) {
            GtkWindow* parent = nullptr;
            {
                std::lock_guard<std::recursive_mutex> lock(state_->mtx);
                if (state_->native_window_handle) {
                    parent = GTK_WINDOW(state_->native_window_handle);
                }
            }
            GtkWidget* dialog = gtk_file_chooser_dialog_new(
                std::string(dialog_title).c_str(),
                parent,
                GTK_FILE_CHOOSER_ACTION_OPEN,
                "_Cancel", GTK_RESPONSE_CANCEL,
                "_Open", GTK_RESPONSE_ACCEPT,
                nullptr);
            std::string chosen;
            if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
                char* filename = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
                if (filename) {
                    chosen = filename;
                    g_free(filename);
                }
            }
            gtk_widget_destroy(dialog);
            while (gtk_events_pending()) gtk_main_iteration();
            return chosen;
        }
#elif defined(_WIN32)
        HWND owner = nullptr;
        {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            owner = state_->win32_hwnd;
        }
        return detail::win32_open_file_dialog(dialog_title, owner);
#else
        (void)dialog_title;
#endif
        return "";
    }

    [[nodiscard]] auto save_file_dialog(std::string_view dialog_title = "Save File", std::string_view default_name = "") const -> std::string {
#if defined(CFIRE_TEST_MODE)
        if (const char* env_h = std::getenv("CFIRE_HEADLESS_TEST"); env_h && std::string_view(env_h) == "1") {
            return "";
        }
#endif
#if defined(__APPLE__) && defined(__OBJC__) && !CFIRE_WEBUI_IOS
        NSSavePanel* panel = [NSSavePanel savePanel];
        [panel setTitle:[NSString stringWithUTF8String:std::string(dialog_title).c_str()]];
        if (!default_name.empty()) {
            [panel setNameFieldStringValue:[NSString stringWithUTF8String:std::string(default_name).c_str()]];
        }
        if ([panel runModal] == NSModalResponseOK) {
            NSURL* url = [panel URL];
            if (url && url.path) return std::string([url.path UTF8String]);
        }
#elif defined(CFIRE_HAS_LINUX_WEBKITGTK) && !defined(CFIRE_TEST_LINUX_WEBKITGTK_BACKEND)
        if (gtk_init_check(nullptr, nullptr)) {
            GtkWindow* parent = nullptr;
            {
                std::lock_guard<std::recursive_mutex> lock(state_->mtx);
                if (state_->native_window_handle) {
                    parent = GTK_WINDOW(state_->native_window_handle);
                }
            }
            GtkWidget* dialog = gtk_file_chooser_dialog_new(
                std::string(dialog_title).c_str(),
                parent,
                GTK_FILE_CHOOSER_ACTION_SAVE,
                "_Cancel", GTK_RESPONSE_CANCEL,
                "_Save", GTK_RESPONSE_ACCEPT,
                nullptr);
            gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dialog), TRUE);
            if (!default_name.empty()) {
                gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dialog), std::string(default_name).c_str());
            }
            std::string chosen;
            if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
                char* filename = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
                if (filename) {
                    chosen = filename;
                    g_free(filename);
                }
            }
            gtk_widget_destroy(dialog);
            while (gtk_events_pending()) gtk_main_iteration();
            return chosen;
        }
#elif defined(_WIN32)
        HWND owner = nullptr;
        {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            owner = state_->win32_hwnd;
        }
        return detail::win32_save_file_dialog(dialog_title, default_name, owner);
#else
        (void)dialog_title;
        (void)default_name;
#endif
        return "";
    }

    // --- Native Clipboard & System Fonts ---

    void clipboard_set(std::string_view text, bool concealed = false, std::int64_t clear_after_ms = 0) const {
        bool is_headless = false;
#if defined(CFIRE_TEST_MODE)
        if (const char* env_h = std::getenv("CFIRE_HEADLESS_TEST"); env_h && std::string_view(env_h) == "1") {
            is_headless = true;
        }
#endif
        std::uint64_t gen = 0;
        {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            if (!state_->clipboard_fallback.empty()) {
                volatile char* p = state_->clipboard_fallback.data();
                for (std::size_t i = 0; i < state_->clipboard_fallback.size(); ++i) p[i] = 0;
                state_->clipboard_fallback.clear();
            }
            if (is_headless) {
                state_->clipboard_fallback = std::string(text);
            }
            state_->last_clipboard_concealed = concealed;
            gen = ++state_->clipboard_generation;
        }

#if defined(__APPLE__) && defined(__OBJC__) && !CFIRE_WEBUI_IOS
        NSInteger savedChangeCount = 0;
        if (!is_headless) {
            NSPasteboard* pb = [NSPasteboard generalPasteboard];
            [pb clearContents];
            NSString* ns = [NSString stringWithUTF8String:std::string(text).c_str()];
            if (ns) [pb setString:ns forType:NSPasteboardTypeString];
            if (concealed) {
                NSData* emptyData = [NSData data];
                [pb setData:emptyData forType:@"org.nspasteboard.ConcealedType"];
                [pb setData:emptyData forType:@"org.nspasteboard.TransientType"];
                [pb setData:emptyData forType:@"org.nspasteboard.AutoGeneratedType"];
            }
            savedChangeCount = [pb changeCount];
        }
#elif defined(__APPLE__) && defined(__OBJC__) && CFIRE_WEBUI_IOS
        if (!is_headless) {
            NSString* ns = [NSString stringWithUTF8String:std::string(text).c_str()];
            NSMutableDictionary<UIPasteboardOption, id>* opts = [NSMutableDictionary dictionary];
            if (concealed) {
                opts[UIPasteboardOptionLocalOnly] = @YES;
            }
            if (clear_after_ms > 0) {
                opts[UIPasteboardOptionExpirationDate] =
                    [NSDate dateWithTimeIntervalSinceNow:(static_cast<NSTimeInterval>(clear_after_ms) / 1000.0)];
            }
            void (^apply_pb)(void) = ^{
                UIPasteboard* pb = [UIPasteboard generalPasteboard];
                if (ns && [ns length] > 0) {
                    NSDictionary* item = @{ @"public.utf8-plain-text": ns };
                    [pb setItems:@[item] options:opts];
                } else {
                    pb.items = @[];
                }
            };
            if ([NSThread isMainThread]) {
                apply_pb();
            } else {
                dispatch_async(dispatch_get_main_queue(), apply_pb);
            }
        }
#elif defined(CFIRE_HAS_LINUX_WEBKITGTK) && !defined(CFIRE_TEST_LINUX_WEBKITGTK_BACKEND)
        std::uint64_t linux_clip_epoch = 0;
        if (!is_headless) {
            linux_clip_epoch = detail::linux_clipboard_set(text, concealed);
        }
#elif defined(_WIN32)
        if (!is_headless) {
            HWND owner = nullptr;
            {
                std::lock_guard<std::recursive_mutex> lock(state_->mtx);
                owner = state_->win32_hwnd;
            }
            detail::win32_clipboard_set(text, concealed, owner);
        }
#endif

        if (clear_after_ms > 0) {
            auto st = state_;
#if defined(__APPLE__) && defined(__OBJC__) && !CFIRE_WEBUI_IOS
            std::thread([st, gen, clear_after_ms, is_headless, savedChangeCount]() {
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
                    dispatch_async(dispatch_get_main_queue(), ^{
                        NSPasteboard* pb = [NSPasteboard generalPasteboard];
                        if ([pb changeCount] == savedChangeCount) {
                            [pb clearContents];
                        }
                    });
                }
            }).detach();
#elif defined(CFIRE_HAS_LINUX_WEBKITGTK) && !defined(CFIRE_TEST_LINUX_WEBKITGTK_BACKEND)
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
                        detail::linux_idle_clear_clipboard,
                        new detail::LinuxIdleClearClipPayload{linux_clip_epoch},
                        nullptr);
                }
            }).detach();
#else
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
                    detail::win32_clipboard_set("", false, owner);
                }
#endif
            }).detach();
#endif
        }
    }

    void clipboard_set_secret(std::string_view text, std::int64_t clear_after_ms = 30000) const {
        clipboard_set(text, true, clear_after_ms);
    }

    [[nodiscard]] auto is_clipboard_concealed() const -> bool {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        return state_->last_clipboard_concealed;
    }

    [[nodiscard]] auto clipboard_get() const -> std::string {
#if defined(CFIRE_TEST_MODE)
        if (const char* env_h = std::getenv("CFIRE_HEADLESS_TEST"); env_h && std::string_view(env_h) == "1") {
            std::lock_guard<std::recursive_mutex> lock(state_->mtx);
            return state_->clipboard_fallback;
        }
#endif
#if defined(__APPLE__) && defined(__OBJC__) && !CFIRE_WEBUI_IOS
        NSPasteboard* pb = [NSPasteboard generalPasteboard];
        NSString* ns = [pb stringForType:NSPasteboardTypeString];
        if (ns) return std::string([ns UTF8String]);
#elif defined(__APPLE__) && defined(__OBJC__) && CFIRE_WEBUI_IOS
        UIPasteboard* pb = [UIPasteboard generalPasteboard];
        NSString* ns = pb.string;
        if (ns && [ns UTF8String]) return std::string([ns UTF8String]);
#elif defined(CFIRE_HAS_LINUX_WEBKITGTK) && !defined(CFIRE_TEST_LINUX_WEBKITGTK_BACKEND)
        if (gtk_init_check(nullptr, nullptr)) {
            GtkClipboard* cb = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
            if (cb) {
                gchar* txt = gtk_clipboard_wait_for_text(cb);
                if (txt) {
                    std::string out(txt);
                    g_free(txt);
                    return out;
                }
            }
        }
#elif defined(_WIN32)
        std::string wclip = detail::win32_clipboard_get();
        if (!wclip.empty()) return wclip;
#endif
        return "";
    }

    [[nodiscard]] auto monospace_fonts() const -> std::vector<std::string> {
        std::vector<std::string> fonts;
#if defined(__APPLE__) && defined(__OBJC__) && !CFIRE_WEBUI_IOS
        NSFontManager* fm = [NSFontManager sharedFontManager];
        NSArray<NSString*>* names = [fm availableFontNamesWithTraits:NSFixedPitchFontMask];
        if (names) {
            std::set<std::string> unique_families;
            for (NSString* name in names) {
                if (!name) continue;
                NSFont* font = [NSFont fontWithName:name size:12.0];
                NSString* fam = font ? [font familyName] : name;
                if (fam && [fam length] > 0) {
                    const char* utf8 = [fam UTF8String];
                    if (utf8 && utf8[0] != '.' && utf8[0] != '\0') {
                        unique_families.emplace(utf8);
                    }
                }
            }
            fonts.assign(unique_families.begin(), unique_families.end());
        }
#elif defined(__APPLE__) && !CFIRE_WEBUI_IOS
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
                        fm, sel_reg("availableFontNamesWithTraits:"), 0x00000400UL /* NSFixedPitchFontMask */)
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
        fonts = detail::win32_monospace_fonts();
#endif
        return fonts;
    }

    // --- Headless Test & Inspection API (`cfire test`) ---

    [[nodiscard]] auto call_rpc(std::string_view method, std::string_view params_json = "{}")
        -> std::expected<std::string, cfire::Error>
    {
        return state_->call_rpc_internal(method, params_json);
    }

    void dispatch_event(std::string_view event, std::string_view data_json = "{}") {
        state_->dispatch_event_internal(event, std::string(data_json));
    }

    void handle_ipc(std::string_view raw_ipc_json) {
        state_->handle_ipc_message(raw_ipc_json);
    }

    [[nodiscard]] auto resolve_asset_content(std::string_view path) const -> std::string {
        if (auto a = state_->resolve_asset(path)) return a->content;
        return "";
    }

    [[nodiscard]] auto resolve_asset_mime(std::string_view path) const -> std::string {
        if (auto a = state_->resolve_asset(path)) return a->mime;
        return "";
    }

    [[nodiscard]] auto emitted_events_count(std::string_view event = "") const -> std::int64_t {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        if (event.empty()) {
            std::int64_t total = 0;
            for (const auto& [_, hist] : state_->emitted_history) total += hist.size();
            return total;
        }
        if (auto it = state_->emitted_history.find(std::string(event)); it != state_->emitted_history.end()) {
            return static_cast<std::int64_t>(it->second.size());
        }
        return 0;
    }

    [[nodiscard]] auto last_emitted_payload(std::string_view event) const -> std::string {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        if (auto it = state_->emitted_history.find(std::string(event)); it != state_->emitted_history.end() && !it->second.empty()) {
            return it->second.back();
        }
        return "";
    }

    [[nodiscard]] auto last_emitted_topic() const -> std::string {
        std::lock_guard<std::recursive_mutex> lock(state_->mtx);
        return state_->last_emitted_topic;
    }

    // --- Offscreen / Automated Live WebView Test Runner ---

    [[nodiscard]] auto run_webview_test(std::int32_t timeout_ms = 3000) -> std::expected<bool, cfire::Error> {
#if defined(__APPLE__) && defined(__OBJC__) && !CFIRE_WEBUI_IOS
        return detail::run_macos_webview_test(state_, timeout_ms);
#elif defined(CFIRE_HAS_LINUX_WEBKITGTK) && !defined(CFIRE_TEST_LINUX_WEBKITGTK_BACKEND)
        return detail::run_linux_webview_test(state_, timeout_ms);
#elif defined(_WIN32)
        detail::run_win32_webview2(state_, true, timeout_ms);
        return state_->quit_requested.load(std::memory_order_relaxed);
#else
        (void)timeout_ms;
        return true;
#endif
    }

    // --- Native Application Event Loop (`app.run()`) ---

    void run() {
        if (const char* env_h = std::getenv("CFIRE_HEADLESS_TEST"); env_h && std::string_view(env_h) == "1") {
            return;
        }
        state_->quit_requested.store(false, std::memory_order_relaxed);

#if defined(__APPLE__) && defined(__OBJC__)
#if CFIRE_WEBUI_IOS
        detail::active_ios_state() = state_;
        @autoreleasepool {
            char arg0[] = "cfire_webui";
            char* argv_dummy[] = {arg0, nullptr};
            UIApplicationMain(1, argv_dummy, nil, NSStringFromClass([CfireWebUIAppDelegate class]));
        }
#else
        detail::run_macos_app(state_);
#endif
#elif defined(CFIRE_HAS_LINUX_WEBKITGTK)
        detail::run_linux_webkitgtk(state_);
#elif defined(_WIN32)
        detail::run_win32_webview2(state_, false, 0);
#endif
    }

#if defined(CFIRE_HAS_LINUX_WEBKITGTK)
    void run_linux_webkitgtk() {
        detail::run_linux_webkitgtk(state_);
    }
#endif

#if defined(CFIRE_HAS_WIN32_BACKEND)
    void run_win32_webview2(bool offscreen_test = false, std::int32_t timeout_ms = 3000) {
        detail::run_win32_webview2(state_, offscreen_test, timeout_ms);
    }
#endif

private:
    std::shared_ptr<detail::AppState> state_;

    void register_default_serve_dirs() {
        auto exe = detail::executable_dir();
        state_->serve_dirs.push_back(exe / "ui");
        state_->serve_dirs.push_back(exe / ".." / "Resources" / "ui");
        std::error_code ec;
        auto cwd = std::filesystem::current_path(ec);
        if (!ec) {
            state_->serve_dirs.push_back(cwd / "ui");
        }
    }
};

[[nodiscard]] inline auto new_app(std::string_view title = "cfire WebUI",
                                  std::int32_t width = 960,
                                  std::int32_t height = 640) -> App
{
    return App(title, width, height);
}

inline void clipboard_set(std::string_view text, bool concealed = false, std::int64_t clear_after_ms = 0) {
    App tmp;
    tmp.clipboard_set(text, concealed, clear_after_ms);
}

inline void clipboard_set_secret(std::string_view text, std::int64_t clear_after_ms = 30000) {
    App tmp;
    tmp.clipboard_set_secret(text, clear_after_ms);
}

[[nodiscard]] inline auto clipboard_get() -> std::string {
    App tmp;
    return tmp.clipboard_get();
}

[[nodiscard]] inline auto monospace_fonts() -> std::vector<std::string> {
    App tmp;
    return tmp.monospace_fonts();
}

[[nodiscard]] inline auto runtime_version() -> std::optional<std::string> {
#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
    return std::nullopt;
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
                        if (utf8 && utf8[0] != '\0') return std::string(utf8);
                    }
                }
            }
        }
    }
    return std::nullopt;
#elif defined(CFIRE_HAS_LINUX_WEBKITGTK) && !defined(CFIRE_TEST_LINUX_WEBKITGTK_BACKEND)
    return std::format("{}.{}.{}",
        webkit_get_major_version(),
        webkit_get_minor_version(),
        webkit_get_micro_version());
#elif defined(__linux__)
    for (const char* so_name : {"libwebkit2gtk-4.1.so.0", "libwebkit2gtk-4.0.so.37"}) {
        if (void* wk = ::dlopen(so_name, RTLD_LAZY | RTLD_LOCAL)) {
            using VerPartFn = unsigned int(*)();
            auto maj = reinterpret_cast<VerPartFn>(::dlsym(wk, "webkit_get_major_version"));
            auto min = reinterpret_cast<VerPartFn>(::dlsym(wk, "webkit_get_minor_version"));
            auto mic = reinterpret_cast<VerPartFn>(::dlsym(wk, "webkit_get_micro_version"));
            if (maj && min && mic) {
                return std::format("{}.{}.{}", maj(), min(), mic());
            }
        }
    }
    return std::nullopt;
#elif defined(_WIN32)
    return detail::wv2_runtime_version();
#else
    return std::nullopt;
#endif
}

} // namespace cfire::webui

#else

#include "../abi/cfire_webui_abi.h"
#include "../abi/cfire_abi_cpp.hpp"
#include "json.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace cfire::webui {

#ifndef CFIRE_WEBUI_COMMON_TYPES_DEFINED
#define CFIRE_WEBUI_COMMON_TYPES_DEFINED 1
enum class StatusBarStyle {
    Auto = 0,
    Light,
    Dark,
    Hidden,
};

namespace detail {
template <typename T>
struct is_expected : std::false_type {};

template <typename V, typename E>
struct is_expected<std::expected<V, E>> : std::true_type {};
} // namespace detail
#endif // CFIRE_WEBUI_COMMON_TYPES_DEFINED

namespace detail {
template <typename Fn, typename... Args>
[[nodiscard]] inline auto invoke_and_marshal_rpc(Fn&& f, Args&&... args) -> std::expected<std::string, cfire::Error> {
    using Ret = std::invoke_result_t<Fn, Args...>;
    using DecayedRet = std::remove_cvref_t<Ret>;
    if constexpr (std::is_void_v<DecayedRet>) {
        std::forward<Fn>(f)(std::forward<Args>(args)...);
        return std::string("null");
    } else if constexpr (is_expected<DecayedRet>::value) {
        auto res = std::forward<Fn>(f)(std::forward<Args>(args)...);
        if (!res) return std::unexpected(res.error());
        using ValT = typename DecayedRet::value_type;
        if constexpr (std::is_void_v<ValT>) {
            return std::string("null");
        } else {
            return cfire::json::stringify(*res);
        }
    } else {
        auto res = std::forward<Fn>(f)(std::forward<Args>(args)...);
        return cfire::json::stringify(res);
    }
}

[[nodiscard]] inline auto marshal_rpc_to_cabi(
    const std::expected<std::string, cfire::Error>& res,
    cfire_owned_str* out_json,
    cfire_error* out_err
) -> cfire_status_t {
    if (!res) {
        cfire::abi::set_err(out_err, res.error());
        return res.error().code() != 0 ? res.error().code() : 1;
    }
    if (out_json) {
        *out_json = cfire_owned_str_copy(res->data(), res->size());
    }
    return CFIRE_OK;
}
} // namespace detail

class App {
public:
    App() : handle_(cfire_webui_app_new(cfire::abi::view(""), 960, 640)) {}

    App(std::string_view title, std::int32_t width, std::int32_t height)
        : handle_(cfire_webui_app_new(cfire::abi::view(title), width, height)) {}

    ~App() {
        cfire_webui_app_release(handle_);
        handle_ = nullptr;
    }

    App(const App& other) noexcept : handle_(other.handle_) {
        cfire_webui_app_retain(handle_);
    }

    App(App&& other) noexcept : handle_(std::exchange(other.handle_, nullptr)) {}

    auto operator=(const App& other) noexcept -> App& {
        if (this != &other) {
            cfire_webui_app_retain(other.handle_);
            cfire_webui_app_release(handle_);
            handle_ = other.handle_;
        }
        return *this;
    }

    auto operator=(App&& other) noexcept -> App& {
        if (this != &other) {
            cfire_webui_app_release(handle_);
            handle_ = std::exchange(other.handle_, nullptr);
        }
        return *this;
    }

    template <typename ReqStruct, typename Fn>
    void bind(std::string_view name, Fn&& fn) {
        struct Holder {
            std::decay_t<Fn> f;
        };
        auto* h = new Holder{std::forward<Fn>(fn)};
        auto cb = +[](void* ctx, cfire_str_view params_json, cfire_owned_str* out_json, cfire_error* out_err) -> cfire_status_t {
            auto sv = cfire::abi::to_sv(params_json);
            std::string payload = sv.empty() ? std::string("{}") : std::string(sv);
            auto parsed = cfire::json::parse<ReqStruct>(payload);
            if (!parsed) {
                cfire::abi::set_err(out_err, parsed.error());
                return parsed.error().code() != 0 ? parsed.error().code() : 1;
            }
            return detail::marshal_rpc_to_cabi(
                detail::invoke_and_marshal_rpc(static_cast<Holder*>(ctx)->f, *parsed),
                out_json,
                out_err
            );
        };
        auto drop = +[](void* ctx) { delete static_cast<Holder*>(ctx); };
        cfire_webui_bind_rpc(handle_, cfire::abi::view(name), cb, h, drop);
    }

    template <typename Fn>
    void bind_action(std::string_view name, Fn&& fn) {
        struct Holder {
            std::decay_t<Fn> f;
        };
        auto* h = new Holder{std::forward<Fn>(fn)};
        auto cb = +[](void* ctx, cfire_str_view params_json, cfire_owned_str* out_json, cfire_error* out_err) -> cfire_status_t {
            auto& f = static_cast<Holder*>(ctx)->f;
            if constexpr (std::is_invocable_v<decltype(f)&>) {
                return detail::marshal_rpc_to_cabi(detail::invoke_and_marshal_rpc(f), out_json, out_err);
            } else {
                auto sv = cfire::abi::to_sv(params_json);
                std::string arg = sv.empty() ? std::string("{}") : std::string(sv);
                return detail::marshal_rpc_to_cabi(detail::invoke_and_marshal_rpc(f, arg), out_json, out_err);
            }
        };
        auto drop = +[](void* ctx) { delete static_cast<Holder*>(ctx); };
        cfire_webui_bind_rpc(handle_, cfire::abi::view(name), cb, h, drop);
    }

    template <typename Fn>
    void bind_raw(std::string_view name, Fn&& fn) {
        struct Holder {
            std::decay_t<Fn> f;
        };
        auto* h = new Holder{std::forward<Fn>(fn)};
        auto cb = +[](void* ctx, cfire_str_view params_json, cfire_owned_str* out_json, cfire_error* out_err) -> cfire_status_t {
            auto sv = cfire::abi::to_sv(params_json);
            std::string arg = sv.empty() ? std::string("{}") : std::string(sv);
            auto& f = static_cast<Holder*>(ctx)->f;
            using Ret = std::invoke_result_t<decltype(f)&, const std::string&>;
            if constexpr (detail::is_expected<Ret>::value) {
                return detail::marshal_rpc_to_cabi(f(arg), out_json, out_err);
            } else if constexpr (std::is_void_v<Ret>) {
                f(arg);
                if (out_json) *out_json = cfire_owned_str_copy("null", 4);
                return CFIRE_OK;
            } else {
                std::string s(f(arg));
                if (out_json) *out_json = cfire_owned_str_copy(s.data(), s.size());
                return CFIRE_OK;
            }
        };
        auto drop = +[](void* ctx) { delete static_cast<Holder*>(ctx); };
        cfire_webui_bind_rpc(handle_, cfire::abi::view(name), cb, h, drop);
    }

    template <typename ReqStruct, typename Fn>
    void bind_async(std::string_view name, Fn&& fn) {
        struct Holder {
            std::decay_t<Fn> f;
        };
        auto* h = new Holder{std::forward<Fn>(fn)};
        auto cb = +[](void* ctx, cfire_str_view params_json, cfire_webui_async_reply_fn reply_cb, void* reply_ctx) {
            auto sv = cfire::abi::to_sv(params_json);
            std::string payload = sv.empty() ? std::string("{}") : std::string(sv);
            auto parsed = cfire::json::parse<ReqStruct>(payload);
            if (!parsed) {
                cfire_error err{};
                cfire::abi::set_err(&err, parsed.error());
                reply_cb(reply_ctx, err.code != 0 ? err.code : 1, cfire::abi::view(""), &err);
                cfire_error_free(&err);
                return;
            }
            auto res = detail::invoke_and_marshal_rpc(static_cast<Holder*>(ctx)->f, *parsed);
            if (!res) {
                cfire_error err{};
                cfire::abi::set_err(&err, res.error());
                reply_cb(reply_ctx, err.code != 0 ? err.code : 1, cfire::abi::view(""), &err);
                cfire_error_free(&err);
                return;
            }
            reply_cb(reply_ctx, CFIRE_OK, cfire::abi::view(*res), nullptr);
        };
        auto drop = +[](void* ctx) { delete static_cast<Holder*>(ctx); };
        cfire_webui_bind_async_rpc(handle_, cfire::abi::view(name), cb, h, drop);
    }

    template <typename Fn>
    void bind_action_async(std::string_view name, Fn&& fn) {
        struct Holder {
            std::decay_t<Fn> f;
        };
        auto* h = new Holder{std::forward<Fn>(fn)};
        auto cb = +[](void* ctx, cfire_str_view params_json, cfire_webui_async_reply_fn reply_cb, void* reply_ctx) {
            auto& f = static_cast<Holder*>(ctx)->f;
            auto send_res = [&](const std::expected<std::string, cfire::Error>& res) {
                if (!res) {
                    cfire_error err{};
                    cfire::abi::set_err(&err, res.error());
                    reply_cb(reply_ctx, err.code != 0 ? err.code : 1, cfire::abi::view(""), &err);
                    cfire_error_free(&err);
                    return;
                }
                reply_cb(reply_ctx, CFIRE_OK, cfire::abi::view(*res), nullptr);
            };
            if constexpr (std::is_invocable_v<decltype(f)&>) {
                send_res(detail::invoke_and_marshal_rpc(f));
            } else {
                auto sv = cfire::abi::to_sv(params_json);
                std::string arg = sv.empty() ? std::string("{}") : std::string(sv);
                send_res(detail::invoke_and_marshal_rpc(f, arg));
            }
        };
        auto drop = +[](void* ctx) { delete static_cast<Holder*>(ctx); };
        cfire_webui_bind_async_rpc(handle_, cfire::abi::view(name), cb, h, drop);
    }

    template <typename Fn>
    void on(std::string_view event, Fn&& fn) {
        struct Holder {
            std::decay_t<Fn> f;
        };
        auto* h = new Holder{std::forward<Fn>(fn)};
        auto cb = +[](void* ctx, cfire_str_view payload_json) {
            auto& f = static_cast<Holder*>(ctx)->f;
            if constexpr (std::is_invocable_v<decltype(f)&, const std::string&>) {
                f(std::string(cfire::abi::to_sv(payload_json)));
            } else {
                f();
            }
        };
        auto drop = +[](void* ctx) { delete static_cast<Holder*>(ctx); };
        cfire_webui_on_event(handle_, cfire::abi::view(event), cb, h, drop);
    }

    template <typename T>
    void emit(std::string_view event, const T& payload) {
        std::string json_val = cfire::json::stringify(payload);
        cfire_webui_emit_raw_json(handle_, cfire::abi::view(event), cfire::abi::view(json_val));
    }

    void emit_bytes(std::string_view event, std::span<const std::uint8_t> data) {
        cfire_webui_emit_bytes(handle_, cfire::abi::view(event), cfire::abi::bytes_view(data));
    }

    void clear_history() { cfire_webui_clear_history(handle_); }
    void set_max_history(std::size_t max_entries) { cfire_webui_set_max_history(handle_, max_entries); }
    void set_state(std::string_view key, std::string_view val) { cfire_webui_set_state(handle_, cfire::abi::view(key), cfire::abi::view(val)); }
    [[nodiscard]] auto get_state(std::string_view key) const -> std::string { return cfire::abi::take_str(cfire_webui_get_state(handle_, cfire::abi::view(key))); }

    void set_html(std::string_view html) { cfire_webui_set_html(handle_, cfire::abi::view(html)); }
    void embed_asset(std::string_view path, std::string_view content, std::string_view mime = "") {
        cfire_webui_embed_asset(handle_, cfire::abi::view(path), cfire::abi::view(content), cfire::abi::view(mime));
    }
    void serve_dir(std::string_view dir_path) { cfire_webui_serve_dir(handle_, cfire::abi::view(dir_path)); }
    void eval(std::string_view js) { cfire_webui_eval(handle_, cfire::abi::view(js)); }

    void set_title(std::string_view title) { cfire_webui_set_title(handle_, cfire::abi::view(title)); }
    [[nodiscard]] auto title() const -> std::string { return cfire::abi::take_str(cfire_webui_title(handle_)); }
    void set_icon(std::string_view icon_path) { cfire_webui_set_icon(handle_, cfire::abi::view(icon_path)); }
    [[nodiscard]] auto icon() const -> std::string { return cfire::abi::take_str(cfire_webui_icon(handle_)); }
    void add_menu_item(std::string_view menu, std::string_view title, std::string_view shortcut, std::string_view event) {
        cfire_webui_add_menu_item(handle_, cfire::abi::view(menu), cfire::abi::view(title), cfire::abi::view(shortcut), cfire::abi::view(event));
    }
    [[nodiscard]] auto menu_items_count() const -> std::size_t { return cfire_webui_menu_items_count(handle_); }
    void set_size(std::int32_t width, std::int32_t height) { cfire_webui_set_size(handle_, width, height); }
    void set_min_size(std::int32_t min_w, std::int32_t min_h) { cfire_webui_set_min_size(handle_, min_w, min_h); }
    void set_max_size(std::int32_t max_w, std::int32_t max_h) { cfire_webui_set_max_size(handle_, max_w, max_h); }
    void set_frameless(bool frameless) { cfire_webui_set_frameless(handle_, frameless); }
    void set_transparent(bool transparent) { cfire_webui_set_transparent(handle_, transparent); }
    void set_dark_mode(bool dark) { cfire_webui_set_dark_mode(handle_, dark); }
    void set_always_on_top(bool on_top) { cfire_webui_set_always_on_top(handle_, on_top); }
    void set_devtools(bool enabled) { cfire_webui_set_devtools(handle_, enabled); }
    [[nodiscard]] auto devtools_enabled() const -> bool { return cfire_webui_devtools_enabled(handle_); }
    void set_context_menu(bool enabled) { cfire_webui_set_context_menu(handle_, enabled); }
    [[nodiscard]] auto context_menu_enabled() const -> bool { return cfire_webui_context_menu_enabled(handle_); }
    void set_browser_keys(bool enabled) { cfire_webui_set_browser_keys(handle_, enabled); }
    [[nodiscard]] auto browser_keys_enabled() const -> bool { return cfire_webui_browser_keys_enabled(handle_); }
    void set_autofill(bool enabled) { cfire_webui_set_autofill(handle_, enabled); }
    [[nodiscard]] auto autofill_enabled() const -> bool { return cfire_webui_autofill_enabled(handle_); }
    void set_fullscreen(bool on) { cfire_webui_set_fullscreen(handle_, on); }
    [[nodiscard]] auto is_fullscreen() const -> bool { return cfire_webui_is_fullscreen(handle_); }
    void fullscreen() { cfire_webui_fullscreen(handle_); }
    void minimize() { cfire_webui_minimize(handle_); }
    void maximize() { cfire_webui_maximize(handle_); }
    void center() { cfire_webui_center(handle_); }
    void allow_navigation_origin(std::string_view origin) { cfire_webui_allow_navigation_origin(handle_, cfire::abi::view(origin)); }
    [[nodiscard]] auto initial_url() const -> std::optional<std::string> {
        cfire_owned_str u{};
        if (!cfire_webui_initial_url(handle_, &u)) {
            cfire_owned_str_free(&u);
            return std::nullopt;
        }
        return cfire::abi::take_str(u);
    }

    [[nodiscard]] auto native_window_handle() const -> void* { return cfire_webui_native_window_handle(handle_); }
    [[nodiscard]] auto native_webview_handle() const -> void* { return cfire_webui_native_webview_handle(handle_); }
    [[nodiscard]] auto native_controller_handle() const -> void* { return cfire_webui_native_controller_handle(handle_); }
    [[nodiscard]] auto native_view_controller_handle() const -> void* { return cfire_webui_native_view_controller_handle(handle_); }

    void set_tray(std::string_view icon_path, std::string_view tooltip = "") {
        cfire_webui_set_tray(handle_, cfire::abi::view(icon_path), cfire::abi::view(tooltip));
    }
    void add_tray_item(std::string_view title, std::string_view event) {
        cfire_webui_add_tray_item(handle_, cfire::abi::view(title), cfire::abi::view(event));
    }
    [[nodiscard]] auto has_tray() const -> bool { return cfire_webui_has_tray(handle_); }
    [[nodiscard]] auto tray_shown() const -> bool { return cfire_webui_tray_shown(handle_); }
    void set_tray_item_title(std::string_view event, std::string_view title) {
        cfire_webui_set_tray_item_title(handle_, cfire::abi::view(event), cfire::abi::view(title));
    }
    [[nodiscard]] auto tray_tooltip() const -> std::string { return cfire::abi::take_str(cfire_webui_tray_tooltip(handle_)); }
    [[nodiscard]] auto tray_items_count() const -> std::size_t { return cfire_webui_tray_items_count(handle_); }
    void hide_window() { cfire_webui_hide_window(handle_); }
    void show_window() { cfire_webui_show_window(handle_); }
    [[nodiscard]] auto is_window_hidden() const -> bool { return cfire_webui_is_window_hidden(handle_); }
    void set_hide_on_close(bool enabled) { cfire_webui_set_hide_on_close(handle_, enabled); }
    [[nodiscard]] auto hide_on_close() const -> bool { return cfire_webui_hide_on_close(handle_); }
    void quit() { cfire_webui_quit(handle_); }
    void close() noexcept { cfire_webui_close(handle_); }

    [[nodiscard]] auto open_file_dialog(std::string_view dialog_title = "Open File") const -> std::string {
        return cfire::abi::take_str(cfire_webui_open_file_dialog(handle_, cfire::abi::view(dialog_title)));
    }
    [[nodiscard]] auto save_file_dialog(std::string_view dialog_title = "Save File", std::string_view default_name = "") const -> std::string {
        return cfire::abi::take_str(cfire_webui_save_file_dialog(handle_, cfire::abi::view(dialog_title), cfire::abi::view(default_name)));
    }
    void clipboard_set(std::string_view text, bool concealed = false, std::int64_t clear_after_ms = 0) const {
        cfire_webui_clipboard_set(handle_, cfire::abi::view(text), concealed, clear_after_ms);
    }
    void clipboard_set_secret(std::string_view text, std::int64_t clear_after_ms = 30000) const {
        clipboard_set(text, true, clear_after_ms);
    }
    [[nodiscard]] auto is_clipboard_concealed() const -> bool { return cfire_webui_is_clipboard_concealed(handle_); }
    [[nodiscard]] auto clipboard_get() const -> std::string { return cfire::abi::take_str(cfire_webui_clipboard_get(handle_)); }
    [[nodiscard]] auto monospace_fonts() const -> std::vector<std::string> {
        cfire_owned_str* items = nullptr;
        std::size_t count = 0;
        cfire_webui_monospace_fonts(handle_, &items, &count);
        std::vector<std::string> out;
        if (items && count > 0) {
            out.reserve(count);
            for (std::size_t i = 0; i < count; ++i) {
                out.emplace_back(cfire::abi::to_sv(items[i]));
            }
            cfire_webui_free_str_list(items, count);
        }
        return out;
    }

    [[nodiscard]] auto call_rpc(std::string_view method, std::string_view params_json = "{}")
        -> std::expected<std::string, cfire::Error>
    {
        cfire_owned_str res{};
        cfire_error err{};
        if (cfire_webui_call_rpc(handle_, cfire::abi::view(method), cfire::abi::view(params_json), &res, &err) != CFIRE_OK) {
            return cfire::abi::take_err(err);
        }
        return cfire::abi::take_str(res);
    }
    void dispatch_event(std::string_view event, std::string_view data_json = "{}") {
        cfire_webui_dispatch_event(handle_, cfire::abi::view(event), cfire::abi::view(data_json));
    }
    void handle_ipc(std::string_view raw_ipc_json) {
        cfire_webui_handle_ipc(handle_, cfire::abi::view(raw_ipc_json));
    }
    [[nodiscard]] auto resolve_asset_content(std::string_view path) const -> std::string {
        return cfire::abi::take_str(cfire_webui_resolve_asset_content(handle_, cfire::abi::view(path)));
    }
    [[nodiscard]] auto resolve_asset_mime(std::string_view path) const -> std::string {
        return cfire::abi::take_str(cfire_webui_resolve_asset_mime(handle_, cfire::abi::view(path)));
    }
    [[nodiscard]] auto emitted_events_count(std::string_view event = "") const -> std::int64_t {
        return cfire_webui_emitted_events_count(handle_, cfire::abi::view(event));
    }
    [[nodiscard]] auto last_emitted_payload(std::string_view event) const -> std::string {
        return cfire::abi::take_str(cfire_webui_last_emitted_payload(handle_, cfire::abi::view(event)));
    }
    [[nodiscard]] auto last_emitted_topic() const -> std::string {
        return cfire::abi::take_str(cfire_webui_last_emitted_topic(handle_));
    }

    [[nodiscard]] auto run_webview_test(std::int32_t timeout_ms = 3000) -> std::expected<bool, cfire::Error> {
        bool ok = false;
        cfire_error err{};
        if (cfire_webui_run_webview_test(handle_, timeout_ms, &ok, &err) != CFIRE_OK) {
            return cfire::abi::take_err(err);
        }
        return ok;
    }

    void run() { cfire_webui_run(handle_); }

private:
    cfire_webui_app_t handle_{nullptr};
};

[[nodiscard]] inline auto new_app(
    std::string_view title = "cfire WebUI",
    std::int32_t width = 960,
    std::int32_t height = 640
) -> App {
    return App(title, width, height);
}

inline void clipboard_set(std::string_view text, bool concealed = false, std::int64_t clear_after_ms = 0) {
    App tmp;
    tmp.clipboard_set(text, concealed, clear_after_ms);
}

inline void clipboard_set_secret(std::string_view text, std::int64_t clear_after_ms = 30000) {
    App tmp;
    tmp.clipboard_set_secret(text, clear_after_ms);
}

[[nodiscard]] inline auto clipboard_get() -> std::string {
    App tmp;
    return tmp.clipboard_get();
}

[[nodiscard]] inline auto monospace_fonts() -> std::vector<std::string> {
    App tmp;
    return tmp.monospace_fonts();
}

[[nodiscard]] inline auto runtime_version() -> std::optional<std::string> {
    cfire_owned_str ver{};
    if (!cfire_webui_runtime_version(&ver)) {
        cfire_owned_str_free(&ver);
        return std::nullopt;
    }
    return cfire::abi::take_str(ver);
}

} // namespace cfire::webui

#endif // CFIRE_TEST_LINUX_WEBKITGTK_BACKEND || CFIRE_TEST_WIN32_BACKEND || CFIRE_WEBUI_INLINE_BACKEND

namespace cfire::core {
namespace webui = ::cfire::webui;
} // namespace cfire::core

namespace webui = ::cfire::webui;
