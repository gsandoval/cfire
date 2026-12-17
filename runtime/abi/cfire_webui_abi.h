#pragma once
// runtime/abi/cfire_webui_abi.h — C11/C++23 ABI for ext:webui (libcfire_webui.a)

#ifndef CFIRE_WEBUI_ABI_H
#define CFIRE_WEBUI_ABI_H

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef cfire_status_t (*cfire_webui_sync_rpc_fn)(
    void* ctx,
    cfire_str_view params_json,
    cfire_owned_str* out_json,
    cfire_error* out_err
);
typedef void (*cfire_webui_async_reply_fn)(
    void* reply_ctx,
    cfire_status_t status,
    cfire_str_view result_json,
    const cfire_error* err
);
typedef void (*cfire_webui_async_rpc_fn)(
    void* ctx,
    cfire_str_view params_json,
    cfire_webui_async_reply_fn reply_cb,
    void* reply_ctx
);
typedef void (*cfire_webui_event_fn)(void* ctx, cfire_str_view payload_json);

// Handle lifecycle & refcounting
cfire_webui_app_t cfire_webui_app_new(cfire_str_view title, int32_t width, int32_t height);
void cfire_webui_app_retain(cfire_webui_app_t app);
void cfire_webui_app_release(cfire_webui_app_t app);

// RPC, Event Bus & State
void cfire_webui_bind_rpc(
    cfire_webui_app_t app,
    cfire_str_view name,
    cfire_webui_sync_rpc_fn fn,
    void* ctx,
    cfire_drop_fn drop
);
void cfire_webui_bind_async_rpc(
    cfire_webui_app_t app,
    cfire_str_view name,
    cfire_webui_async_rpc_fn fn,
    void* ctx,
    cfire_drop_fn drop
);
void cfire_webui_on_event(
    cfire_webui_app_t app,
    cfire_str_view event,
    cfire_webui_event_fn fn,
    void* ctx,
    cfire_drop_fn drop
);
void cfire_webui_emit_raw_json(cfire_webui_app_t app, cfire_str_view event, cfire_str_view json_val);
void cfire_webui_emit_bytes(cfire_webui_app_t app, cfire_str_view event, cfire_bytes_view data);
void cfire_webui_clear_history(cfire_webui_app_t app);
void cfire_webui_set_max_history(cfire_webui_app_t app, size_t max_entries);
void cfire_webui_set_state(cfire_webui_app_t app, cfire_str_view key, cfire_str_view val);
cfire_owned_str cfire_webui_get_state(cfire_webui_app_t app, cfire_str_view key);

// Asset VFS & Script Evaluation
void cfire_webui_set_html(cfire_webui_app_t app, cfire_str_view html);
void cfire_webui_embed_asset(cfire_webui_app_t app, cfire_str_view path, cfire_str_view content, cfire_str_view mime);
void cfire_webui_serve_dir(cfire_webui_app_t app, cfire_str_view dir_path);
void cfire_webui_eval(cfire_webui_app_t app, cfire_str_view js);

// Window Chrome, Menus, Tray & Appearance
void cfire_webui_set_title(cfire_webui_app_t app, cfire_str_view title);
cfire_owned_str cfire_webui_title(cfire_webui_app_t app);
void cfire_webui_set_icon(cfire_webui_app_t app, cfire_str_view icon_path);
cfire_owned_str cfire_webui_icon(cfire_webui_app_t app);
void cfire_webui_add_menu_item(
    cfire_webui_app_t app,
    cfire_str_view menu,
    cfire_str_view title,
    cfire_str_view shortcut,
    cfire_str_view event
);
size_t cfire_webui_menu_items_count(cfire_webui_app_t app);
void cfire_webui_set_size(cfire_webui_app_t app, int32_t width, int32_t height);
void cfire_webui_set_min_size(cfire_webui_app_t app, int32_t min_w, int32_t min_h);
void cfire_webui_set_max_size(cfire_webui_app_t app, int32_t max_w, int32_t max_h);
void cfire_webui_set_frameless(cfire_webui_app_t app, bool frameless);
void cfire_webui_set_transparent(cfire_webui_app_t app, bool transparent);
void cfire_webui_set_dark_mode(cfire_webui_app_t app, bool dark);
void cfire_webui_set_always_on_top(cfire_webui_app_t app, bool on_top);
void cfire_webui_set_devtools(cfire_webui_app_t app, bool enabled);
bool cfire_webui_devtools_enabled(cfire_webui_app_t app);
void cfire_webui_set_context_menu(cfire_webui_app_t app, bool enabled);
bool cfire_webui_context_menu_enabled(cfire_webui_app_t app);
void cfire_webui_set_browser_keys(cfire_webui_app_t app, bool enabled);
bool cfire_webui_browser_keys_enabled(cfire_webui_app_t app);
void cfire_webui_set_autofill(cfire_webui_app_t app, bool enabled);
bool cfire_webui_autofill_enabled(cfire_webui_app_t app);
void cfire_webui_set_fullscreen(cfire_webui_app_t app, bool on);
bool cfire_webui_is_fullscreen(cfire_webui_app_t app);
void cfire_webui_fullscreen(cfire_webui_app_t app);
void cfire_webui_minimize(cfire_webui_app_t app);
void cfire_webui_maximize(cfire_webui_app_t app);
void cfire_webui_center(cfire_webui_app_t app);
void cfire_webui_allow_navigation_origin(cfire_webui_app_t app, cfire_str_view origin);
bool cfire_webui_initial_url(cfire_webui_app_t app, cfire_owned_str* out_url);

void* cfire_webui_native_window_handle(cfire_webui_app_t app);
void* cfire_webui_native_webview_handle(cfire_webui_app_t app);
void* cfire_webui_native_controller_handle(cfire_webui_app_t app);
void* cfire_webui_native_view_controller_handle(cfire_webui_app_t app);

// System Tray & Window Visibility
void cfire_webui_set_tray(cfire_webui_app_t app, cfire_str_view icon_path, cfire_str_view tooltip);
void cfire_webui_add_tray_item(cfire_webui_app_t app, cfire_str_view title, cfire_str_view event);
bool cfire_webui_has_tray(cfire_webui_app_t app);
bool cfire_webui_tray_shown(cfire_webui_app_t app);
void cfire_webui_set_tray_item_title(cfire_webui_app_t app, cfire_str_view event, cfire_str_view title);
cfire_owned_str cfire_webui_tray_tooltip(cfire_webui_app_t app);
size_t cfire_webui_tray_items_count(cfire_webui_app_t app);
void cfire_webui_hide_window(cfire_webui_app_t app);
void cfire_webui_show_window(cfire_webui_app_t app);
bool cfire_webui_is_window_hidden(cfire_webui_app_t app);
void cfire_webui_set_hide_on_close(cfire_webui_app_t app, bool enabled);
bool cfire_webui_hide_on_close(cfire_webui_app_t app);
void cfire_webui_quit(cfire_webui_app_t app);
void cfire_webui_close(cfire_webui_app_t app);

// Native Dialogs & Clipboard
cfire_owned_str cfire_webui_open_file_dialog(cfire_webui_app_t app, cfire_str_view dialog_title);
cfire_owned_str cfire_webui_save_file_dialog(
    cfire_webui_app_t app,
    cfire_str_view dialog_title,
    cfire_str_view default_name
);
void cfire_webui_clipboard_set(
    cfire_webui_app_t app,
    cfire_str_view text,
    bool concealed,
    int64_t clear_after_ms
);
bool cfire_webui_is_clipboard_concealed(cfire_webui_app_t app);
cfire_owned_str cfire_webui_clipboard_get(cfire_webui_app_t app);
void cfire_webui_monospace_fonts(
    cfire_webui_app_t app,
    cfire_owned_str** out_fonts,
    size_t* out_count
);
void cfire_webui_free_str_list(cfire_owned_str* items, size_t count);
bool cfire_webui_runtime_version(cfire_owned_str* out_ver);

// Headless Test / Inspection & Runloop
cfire_status_t cfire_webui_call_rpc(
    cfire_webui_app_t app,
    cfire_str_view method,
    cfire_str_view params_json,
    cfire_owned_str* out_result,
    cfire_error* out_err
);
void cfire_webui_dispatch_event(cfire_webui_app_t app, cfire_str_view event, cfire_str_view data_json);
void cfire_webui_handle_ipc(cfire_webui_app_t app, cfire_str_view raw_ipc_json);
cfire_owned_str cfire_webui_resolve_asset_content(cfire_webui_app_t app, cfire_str_view path);
cfire_owned_str cfire_webui_resolve_asset_mime(cfire_webui_app_t app, cfire_str_view path);
int64_t cfire_webui_emitted_events_count(cfire_webui_app_t app, cfire_str_view event);
cfire_owned_str cfire_webui_last_emitted_payload(cfire_webui_app_t app, cfire_str_view event);
cfire_owned_str cfire_webui_last_emitted_topic(cfire_webui_app_t app);
cfire_status_t cfire_webui_run_webview_test(
    cfire_webui_app_t app,
    int32_t timeout_ms,
    bool* out_ok,
    cfire_error* out_err
);
void cfire_webui_run(cfire_webui_app_t app);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_WEBUI_ABI_H
