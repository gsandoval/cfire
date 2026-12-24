#pragma once
// sdk/cfire/include/tako.hpp — Thin C-ABI Wrapper for Tako Cloud SDK Surface (`ext:tako`)
// Unconditionally dispatches through tako_c_* (backed by Go libtako or libcfire_tako_local.a).

#include "cfire_prelude.hpp"
#include "abi/cfire_tako_abi.h"
#include "core/json.hpp"

#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <expected>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cfire::tako {
namespace detail {

inline void retain_callback(std::shared_ptr<void> cb) {
    static std::mutex mtx;
    static std::vector<std::shared_ptr<void>> retained;
    std::lock_guard<std::mutex> lock(mtx);
    retained.push_back(std::move(cb));
}

struct PendingWorkerReg {
    std::string var_name;
    std::string queue_name;
    tako_async_cb cb;
    void* user_data;
    bool is_topic{false};
};

inline auto pending_workers_mutex() -> std::mutex& {
    static std::mutex mtx;
    return mtx;
}

inline auto pending_workers() -> std::vector<PendingWorkerReg>& {
    static std::vector<PendingWorkerReg> regs;
    return regs;
}

inline void queue_deferred_worker(std::string var_name, std::string queue_name, tako_async_cb cb, void* user_data, bool is_topic = false) {
    std::lock_guard<std::mutex> lock(pending_workers_mutex());
    pending_workers().push_back(PendingWorkerReg{
        .var_name = std::move(var_name),
        .queue_name = std::move(queue_name),
        .cb = cb,
        .user_data = user_data,
        .is_topic = is_topic,
    });
}

inline auto pending_topic_mutex() -> std::mutex& {
    static std::mutex mtx;
    return mtx;
}

inline auto pending_topic_messages() -> std::vector<std::pair<std::string, std::string>>& {
    static std::vector<std::pair<std::string, std::string>> msgs;
    return msgs;
}

inline void enqueue_test_topic_message(std::string topic_name, std::string payload) {
    std::lock_guard<std::mutex> lock(pending_topic_mutex());
    pending_topic_messages().emplace_back(std::move(topic_name), std::move(payload));
}

inline void clear_test_topic_messages() {
    std::lock_guard<std::mutex> lock(pending_topic_mutex());
    pending_topic_messages().clear();
}

inline auto take_tako_buf_err(tako_buf_t& res, const char* fallback) -> cfire::Error;

inline std::expected<bool, cfire::Error> drain_test_topic_messages() {
    std::vector<std::pair<std::string, std::string>> batch;
    {
        std::lock_guard<std::mutex> lock(pending_topic_mutex());
        if (pending_topic_messages().empty()) return false;
        batch.swap(pending_topic_messages());
    }
    std::vector<PendingWorkerReg> regs;
    {
        std::lock_guard<std::mutex> lock(pending_workers_mutex());
        regs = pending_workers();
    }
    for (const auto& [tname, payload] : batch) {
        for (const auto& reg : regs) {
            if (reg.is_topic && reg.queue_name == tname) {
                tako_buf_t r = reg.cb(0, payload.data(), static_cast<int32_t>(payload.size()), reg.user_data);
                if (r.status != 0) {
                    return std::unexpected(take_tako_buf_err(r, "topic subscriber failed"));
                }
                tako_c_free(r);
            }
        }
    }
    return true;
}

inline void flush_pending_workers() {
    std::vector<PendingWorkerReg> snapshot;
    {
        std::lock_guard<std::mutex> lock(pending_workers_mutex());
        snapshot = pending_workers();
    }
    for (const auto& reg : snapshot) {
        tako_c_register_worker(reg.var_name.c_str(), reg.queue_name.c_str(), reg.cb, reg.user_data);
    }
}

inline auto test_secrets_mutex() -> std::mutex& {
    static std::mutex mtx;
    return mtx;
}

inline auto test_secrets() -> std::unordered_map<std::string, std::string>& {
    static std::unordered_map<std::string, std::string> m;
    return m;
}

[[nodiscard]] inline auto take_tako_buf_err(tako_buf_t& res, const char* fallback) -> cfire::Error {
    std::string err = (res.err && *res.err) ? std::string(res.err) : std::string(fallback);
    tako_c_free(res);
    return cfire::Error(std::move(err));
}

[[nodiscard]] inline auto make_cb_err_buf(const cfire::Error& e, bool parse_tako_status = false) -> tako_buf_t {
    std::string msg = e.message();
    int32_t err_status = 500;
    if (parse_tako_status && msg.starts_with("__tako_status:") && msg.size() >= 18 && msg[17] == ':') {
        err_status = static_cast<int32_t>(std::strtol(msg.substr(14, 3).c_str(), nullptr, 10));
        if (err_status < 400 || err_status > 599) err_status = 500;
        msg = msg.substr(18);
    }
    char* cErr = static_cast<char*>(std::malloc(msg.size() + 1));
    if (cErr) {
        if (!msg.empty()) std::memcpy(cErr, msg.data(), msg.size());
        cErr[msg.size()] = '\0';
    }
    return tako_buf_t{.data = nullptr, .len = 0, .status = err_status, .err = cErr};
}

template <typename T>
inline std::string extract_entity_id(const std::string& json_str) {
    auto dyn = cfire::json::parse_dynamic(json_str);
    if (!dyn || !dyn->is_object()) return "id";
    if constexpr (requires { cfire::reflect_struct<T>::field_count; }) {
        for (std::size_t i = 0; i < cfire::reflect_struct<T>::field_count; ++i) {
            std::string_view tag = cfire::reflect_struct<T>::field_tags[i];
            if (tag.find("entity:\"id\"") != std::string_view::npos) {
                std::string_view fname = cfire::reflect_struct<T>::field_names[i];
                std::string jkey(fname);
                if (auto jpos = tag.find("json:\""); jpos != std::string_view::npos) {
                    auto rest = tag.substr(jpos + 6);
                    if (auto endq = rest.find('"'); endq != std::string_view::npos) {
                        jkey = std::string(rest.substr(0, endq));
                    }
                }
                const auto& fval = (*dyn)[jkey];
                if (fval.is_string() && !fval.as_str().empty()) {
                    return std::string(fval.as_str());
                }
            }
        }
    }
    for (const char* candidate : {"id", "code", "slug", "key", "from_slug"}) {
        const auto& v = (*dyn)[candidate];
        if (v.is_string() && !v.as_str().empty()) {
            return std::string(v.as_str());
        }
    }
    return "id";
}

inline std::string parse_query_param(std::string_view raw_query, std::string_view key) {
    std::size_t pos = 0;
    while (pos < raw_query.size()) {
        auto amp = raw_query.find('&', pos);
        auto pair = (amp == std::string_view::npos) ? raw_query.substr(pos) : raw_query.substr(pos, amp - pos);
        auto eq = pair.find('=');
        if (eq != std::string_view::npos && pair.substr(0, eq) == key) {
            return std::string(pair.substr(eq + 1));
        }
        if (amp == std::string_view::npos) break;
        pos = amp + 1;
    }
    return "";
}

} // namespace detail

struct Empty {};

struct User {
    std::string id;
    std::string email;
    std::string name;
    std::string provider;
    std::vector<std::string> roles;
};

struct HTML {
    std::string raw;
};

struct BucketEvent {
    std::string key;
    int64_t size{0};
    std::string content_type;
};

struct HttpReq {
    std::string method;
    std::string path;
    std::string raw_query;
    std::string body;
    uint64_t ctx_id{0};
    std::unordered_map<std::string, std::string> path_params{};
    std::unordered_map<std::string, std::string> headers{};

    std::string path_string(std::string_view name) const {
        if (ctx_id != 0) {
            tako_buf_t res = tako_c_req_param(ctx_id, "path", std::string(name).c_str());
            std::string s;
            if (res.data && res.len > 0) s.assign(res.data, static_cast<std::size_t>(res.len));
            tako_c_free(res);
            if (!s.empty()) return s;
        }
        if (auto it = path_params.find(std::string(name)); it != path_params.end()) {
            return it->second;
        }
        return "";
    }

    std::string query_string(std::string_view name) const {
        if (ctx_id != 0) {
            tako_buf_t res = tako_c_req_param(ctx_id, "query", std::string(name).c_str());
            std::string s;
            if (res.data && res.len > 0) s.assign(res.data, static_cast<std::size_t>(res.len));
            tako_c_free(res);
            if (!s.empty()) return s;
        }
        return detail::parse_query_param(raw_query, name);
    }

    bool query_bool(std::string_view name) const {
        auto s = query_string(name);
        return s == "true" || s == "1" || s == "yes";
    }

    int64_t query_i64(std::string_view name) const {
        auto s = query_string(name);
        if (s.empty()) return 0;
        return std::strtoll(s.c_str(), nullptr, 10);
    }

    double query_f64(std::string_view name) const {
        auto s = query_string(name);
        if (s.empty()) return 0.0;
        return std::strtod(s.c_str(), nullptr);
    }

    std::string form_string(std::string_view name) const {
        if (ctx_id != 0) {
            tako_buf_t res = tako_c_req_param(ctx_id, "form", std::string(name).c_str());
            std::string s;
            if (res.data && res.len > 0) s.assign(res.data, static_cast<std::size_t>(res.len));
            tako_c_free(res);
            if (!s.empty()) return s;
        }
        return detail::parse_query_param(body, name);
    }

    std::string header_string(std::string_view name) const {
        if (ctx_id != 0) {
            tako_buf_t res = tako_c_req_param(ctx_id, "header", std::string(name).c_str());
            std::string s;
            if (res.data && res.len > 0) s.assign(res.data, static_cast<std::size_t>(res.len));
            tako_c_free(res);
            if (!s.empty()) return s;
        }
        if (auto it = headers.find(std::string(name)); it != headers.end()) {
            return it->second;
        }
        return "";
    }
};

struct HttpRes {
    int32_t status{200};
    std::string body;
    std::string content_type{"application/json"};
};

struct Blob {
    std::string data;
    std::string content_type{"application/octet-stream"};
    std::string filename;
};

struct WebhookReq {
    std::string body;
    std::string raw_query;
    uint64_t ctx_id{0};
    std::unordered_map<std::string, std::string> headers{};

    std::string header_string(std::string_view name) const {
        if (ctx_id != 0) {
            tako_buf_t res = tako_c_req_header(ctx_id, std::string(name).c_str());
            std::string s;
            if (res.data && res.len > 0) s.assign(res.data, static_cast<std::size_t>(res.len));
            tako_c_free(res);
            if (!s.empty()) return s;
        }
        for (const auto& [k, v] : headers) {
            if (k.size() == name.size()) {
                bool eq = true;
                for (std::size_t i = 0; i < k.size(); ++i) {
                    if (std::tolower(static_cast<unsigned char>(k[i])) != std::tolower(static_cast<unsigned char>(name[i]))) {
                        eq = false;
                        break;
                    }
                }
                if (eq) return v;
            }
        }
        return "";
    }

    std::string path_string(std::string_view name) const {
        if (ctx_id != 0) {
            tako_buf_t res = tako_c_req_param(ctx_id, "path", std::string(name).c_str());
            std::string s;
            if (res.data && res.len > 0) s.assign(res.data, static_cast<std::size_t>(res.len));
            tako_c_free(res);
            return s;
        }
        return "";
    }

    std::string query_string(std::string_view name) const {
        return detail::parse_query_param(raw_query, name);
    }
};

inline HttpRes blob_res(const Blob& b) {
    std::string ct = b.content_type.empty() ? "application/octet-stream" : b.content_type;
    return HttpRes{.status = 200, .body = "__tako_blob:" + ct + "\n" + b.data, .content_type = ct};
}

inline HttpRes json_res(int32_t status, std::string body) {
    return HttpRes{.status = status, .body = std::move(body), .content_type = "application/json"};
}

template <typename T>
inline HttpRes page_res(int32_t status, const T& val) {
    using D = std::decay_t<T>;
    if constexpr (std::is_same_v<D, std::string> || std::is_same_v<D, std::string_view> || std::is_same_v<D, const char*>) {
        std::string s(val);
        if (s.starts_with("__tako_redirect:")) {
            return HttpRes{.status = status, .body = std::move(s), .content_type = "text/plain; charset=utf-8"};
        }
        if (s.starts_with("<?xml")) {
            return HttpRes{.status = status, .body = std::move(s), .content_type = "application/xml; charset=utf-8"};
        }
        return HttpRes{.status = status, .body = std::move(s), .content_type = "text/html; charset=utf-8"};
    } else {
        return HttpRes{.status = status, .body = cfire::json::stringify(val), .content_type = "application/json"};
    }
}

inline std::string redirect(int32_t status_code, std::string_view location) {
    return std::string("__tako_redirect:") + std::to_string(status_code) + ":" + std::string(location);
}

struct Ctx {
    uint64_t id{0};
    std::optional<User> current_user{};
    std::unordered_map<std::string, std::string> headers{};
    std::string request_host{};

    std::string host() const {
        if (!request_host.empty()) return request_host;
        std::string h = header("Host");
        if (!h.empty()) {
            if (auto colon = h.rfind(':'); colon != std::string::npos) {
                h = h.substr(0, colon);
            }
            for (char& c : h) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return h;
        }
        tako_buf_t res = tako_c_ctx_host(id);
        std::string s;
        if (res.data && res.len > 0) s.assign(res.data, static_cast<std::size_t>(res.len));
        tako_c_free(res);
        return s;
    }

    std::string req_header(std::string_view name) const { return header(name); }

    std::string header(std::string_view name) const {
        if (id != 0) {
            tako_buf_t res = tako_c_req_param(id, "header", std::string(name).c_str());
            std::string s;
            if (res.data && res.len > 0) s.assign(res.data, static_cast<std::size_t>(res.len));
            tako_c_free(res);
            if (!s.empty()) return s;
        }
        for (const auto& [k, v] : headers) {
            if (k.size() == name.size()) {
                bool eq = true;
                for (std::size_t i = 0; i < k.size(); ++i) {
                    if (std::tolower(static_cast<unsigned char>(k[i])) != std::tolower(static_cast<unsigned char>(name[i]))) {
                        eq = false;
                        break;
                    }
                }
                if (eq) return v;
            }
        }
        return "";
    }

    std::optional<User> user() const {
        if (current_user.has_value()) return current_user;
        tako_buf_t res = tako_c_ctx_user_json(id);
        if (res.status != 0 || !res.data) {
            tako_c_free(res);
            return std::nullopt;
        }
        std::string s(res.data, static_cast<std::size_t>(res.len));
        tako_c_free(res);
        User u;
        u.id = std::move(s);
        return u;
    }

    int64_t now_unix() const {
        return tako_c_ctx_now_unix(id);
    }

    void log_info(std::string_view msg, auto&&... /*kvs*/) const {
        tako_c_ctx_log(id, "INFO", std::string(msg).c_str(), nullptr);
    }
};

inline Ctx ctx_from_req(const HttpReq& req) {
    return Ctx{.id = req.ctx_id, .headers = req.headers};
}

inline cfire::Error bad_request(std::string_view msg) { return cfire::Error(std::string("__tako_status:400:") + std::string(msg)); }
inline cfire::Error unauthorized(std::string_view msg) { return cfire::Error(std::string("__tako_status:401:") + std::string(msg)); }
inline cfire::Error forbidden(std::string_view msg) { return cfire::Error(std::string("__tako_status:403:") + std::string(msg)); }
inline cfire::Error not_found(std::string_view msg) { return cfire::Error(std::string("__tako_status:404:") + std::string(msg)); }
inline cfire::Error conflict(std::string_view msg) { return cfire::Error(std::string("__tako_status:409:") + std::string(msg)); }

struct ServiceOpts {
    std::string profile;
    std::string domain;
    std::vector<std::string> domains{};
};

struct RouteOpts {
    bool sign_in{false};
    std::string allow;
    bool private_route{false};
    int32_t max_age{0};
    bool idempotent{false};
    std::string tool;
};

struct AuthOpts {
    bool google{false};
    bool password{false};
    bool oauth{false};
};

struct CronOpts {
    std::string timezone;
    bool singleflight{false};
};

struct QueueOpts {
    int32_t rate_limit{0};
    int32_t max_attempts{5};
};

struct SiteOpts {
    std::string build;
    std::string build_out;
    bool spa{false};
};

struct MountOpts {
    bool require_auth{false};
    std::string policy;
    int32_t cache_sec{0};
};

struct ServeOpts {
    bool has_auth{false};
    std::string auth_providers;
    bool has_bucket{false};
    bool has_cron{false};
    std::string site_dir;
};

inline void boot() {
    tako_c_boot();
    detail::flush_pending_workers();
}

inline void register_entity(std::string_view name, std::string_view id_field, std::string_view indexes, std::string_view composites) {
    tako_c_entity_register(
        std::string(name).c_str(),
        std::string(id_field).c_str(),
        std::string(indexes).c_str(),
        std::string(composites).c_str());
}

inline void register_roles(std::string_view roles_csv) {
    tako_c_register_roles(std::string(roles_csv).c_str());
}

template <typename Fn>
inline auto make_http_trampoline(Fn&& fn) {
    auto shared_fn = std::make_shared<std::function<std::expected<HttpRes, cfire::Error>(HttpReq)>>(std::forward<Fn>(fn));
    detail::retain_callback(shared_fn);
    auto cb = +[](tako_http_req_t req, void* user_data) -> tako_buf_t {
        auto* fp = static_cast<std::function<std::expected<HttpRes, cfire::Error>(HttpReq)>*>(user_data);
        HttpReq hreq{
            .method = req.method ? req.method : "",
            .path = req.path ? req.path : "",
            .raw_query = req.raw_query ? req.raw_query : "",
            .body = (req.body && req.body_len > 0) ? std::string(req.body, static_cast<std::size_t>(req.body_len)) : "",
            .ctx_id = req.ctx_id,
        };
        auto res = (*fp)(hreq);
        if (!res.has_value()) {
            return detail::make_cb_err_buf(res.error(), true);
        }
        char* cData = res->body.empty() ? nullptr : static_cast<char*>(std::malloc(res->body.size()));
        if (cData) std::memcpy(cData, res->body.data(), res->body.size());
        return tako_buf_t{
            .data = cData,
            .len = static_cast<int32_t>(res->body.size()),
            .status = res->status,
            .err = nullptr,
        };
    };
    return std::pair{cb, static_cast<void*>(shared_fn.get())};
}

template <typename Fn>
inline void mount_json_opts(std::string_view pattern, Fn&& fn, std::string_view opts_json) {
    auto [cb, heap_fn] = make_http_trampoline(std::forward<Fn>(fn));
    tako_c_mount_json_opts(std::string(pattern).c_str(), cb, heap_fn, std::string(opts_json).c_str());
}

template <typename Fn>
inline void mount_webhook(std::string_view pattern, Fn&& fn, std::string_view opts_json) {
    auto [cb, heap_fn] = make_http_trampoline(std::forward<Fn>(fn));
    tako_c_mount_webhook(std::string(pattern).c_str(), cb, heap_fn, std::string(opts_json).c_str());
}

template <typename Fn>
inline void mount_page(std::string_view pattern, Fn&& fn, std::string_view opts_json) {
    auto [cb, heap_fn] = make_http_trampoline(std::forward<Fn>(fn));
    tako_c_mount_page(std::string(pattern).c_str(), cb, heap_fn, std::string(opts_json).c_str());
}

template <typename Fn>
inline void mount_blob(std::string_view pattern, Fn&& fn, std::string_view opts_json) {
    auto [cb, heap_fn] = make_http_trampoline(std::forward<Fn>(fn));
    tako_c_mount_blob(std::string(pattern).c_str(), cb, heap_fn, std::string(opts_json).c_str());
}

inline void mount_site(std::string_view dir, std::string_view opts_json = "{}") {
    tako_c_mount_site(std::string(dir).c_str(), std::string(opts_json).c_str());
}

inline void mount_oauth(std::string_view providers_csv) {
    tako_c_mount_oauth(std::string(providers_csv).c_str());
}

inline std::expected<void, cfire::Error> prepare_site_set(std::string_view set_key, std::string_view base_dir, std::string_view overlay_json) {
    tako_buf_t res = tako_c_site_prepare_set(
        std::string(set_key).c_str(),
        std::string(base_dir).c_str(),
        std::string(overlay_json).c_str());
    std::string body(res.data ? res.data : "", res.len > 0 ? static_cast<std::size_t>(res.len) : 0);
    tako_c_free(res);
    if (body.find("\"ok\":false") != std::string::npos) {
        return cfire::make_error(body);
    }
    return {};
}

inline std::expected<std::string, cfire::Error> render_site_set(Ctx ctx, std::string_view set_key, std::string_view tmpl_name, bool with_layout, std::string_view view_model_json) {
    tako_buf_t res = tako_c_site_render_set(
        ctx.id,
        std::string(set_key).c_str(),
        std::string(tmpl_name).c_str(),
        with_layout ? 1 : 0,
        std::string(view_model_json).c_str());
    if (res.status != 0) {
        return std::unexpected(detail::take_tako_buf_err(res, "render failed"));
    }
    std::string s(res.data ? res.data : "", res.len > 0 ? static_cast<std::size_t>(res.len) : 0);
    tako_c_free(res);
    return s;
}

template <typename Fn>
inline void mount_json(std::string_view pattern, Fn&& fn, MountOpts opts = {}) {
    auto [cb, heap_fn] = make_http_trampoline(std::forward<Fn>(fn));
    tako_c_mount_json(
        std::string(pattern).c_str(),
        cb,
        heap_fn,
        opts.require_auth ? 1 : 0,
        opts.policy.empty() ? nullptr : opts.policy.c_str(),
        opts.cache_sec);
}

template <typename Fn>
inline void register_worker(std::string_view var_name, std::string_view queue_name, Fn&& fn) {
    auto shared_fn = std::make_shared<std::function<std::expected<void, cfire::Error>(Ctx, std::string)>>(
        [f = std::forward<Fn>(fn)](Ctx c, std::string pay) -> std::expected<void, cfire::Error> {
            return f(c, std::move(pay));
        });
    detail::retain_callback(shared_fn);
    auto cb = +[](uint64_t ctx_id, const char* payload, int32_t payload_len, void* user_data) -> tako_buf_t {
        auto* fp = static_cast<std::function<std::expected<void, cfire::Error>(Ctx, std::string)>*>(user_data);
        Ctx ctx{.id = ctx_id};
        std::string pay(payload ? payload : "", payload_len > 0 ? static_cast<std::size_t>(payload_len) : 0);
        auto res = (*fp)(ctx, std::move(pay));
        if (!res.has_value()) {
            return detail::make_cb_err_buf(res.error());
        }
        return tako_buf_t{.data = nullptr, .len = 0, .status = 0, .err = nullptr};
    };
    tako_c_register_worker(std::string(var_name).c_str(), std::string(queue_name).c_str(), cb, shared_fn.get());
}

template <typename Fn>
inline void defer_register_worker(std::string_view var_name, std::string_view queue_name, Fn&& fn, bool is_topic = false) {
    auto shared_fn = std::make_shared<std::function<std::expected<void, cfire::Error>(Ctx, std::string)>>(
        [f = std::forward<Fn>(fn)](Ctx c, std::string pay) -> std::expected<void, cfire::Error> {
            return f(c, std::move(pay));
        });
    detail::retain_callback(shared_fn);
    auto cb = +[](uint64_t ctx_id, const char* payload, int32_t payload_len, void* user_data) -> tako_buf_t {
        auto* fp = static_cast<std::function<std::expected<void, cfire::Error>(Ctx, std::string)>*>(user_data);
        Ctx ctx{.id = ctx_id};
        std::string pay(payload ? payload : "", payload_len > 0 ? static_cast<std::size_t>(payload_len) : 0);
        auto res = (*fp)(ctx, std::move(pay));
        if (!res.has_value()) {
            return detail::make_cb_err_buf(res.error());
        }
        return tako_buf_t{.data = nullptr, .len = 0, .status = 0, .err = nullptr};
    };
    detail::queue_deferred_worker(std::string(var_name), std::string(queue_name), cb, shared_fn.get(), is_topic);
}

template <typename Fn>
inline void register_cron(std::string_view var_name, std::string_view schedule, bool singleflight, Fn&& fn) {
    auto shared_fn = std::make_shared<std::function<std::expected<void, cfire::Error>(Ctx)>>(std::forward<Fn>(fn));
    detail::retain_callback(shared_fn);
    auto cb = +[](uint64_t ctx_id, void* user_data) -> tako_buf_t {
        auto* fp = static_cast<std::function<std::expected<void, cfire::Error>(Ctx)>*>(user_data);
        Ctx ctx{.id = ctx_id};
        auto res = (*fp)(ctx);
        if (!res.has_value()) {
            return detail::make_cb_err_buf(res.error());
        }
        return tako_buf_t{.data = nullptr, .len = 0, .status = 0, .err = nullptr};
    };
    tako_c_register_cron(
        std::string(var_name).c_str(),
        std::string(schedule).c_str(),
        singleflight ? 1 : 0,
        cb,
        shared_fn.get());
}

inline int32_t serve(ServeOpts opts = {}) {
    return tako_c_serve(
        opts.has_auth ? 1 : 0,
        opts.auth_providers.c_str(),
        opts.has_bucket ? 1 : 0,
        opts.has_cron ? 1 : 0,
        opts.site_dir.c_str(),
        nullptr);
}

template <typename T>
class Tx {
public:
    uint64_t tx_id{0};
    std::string entity_name_;

    std::expected<T, cfire::Error> get(std::string_view id) const {
        tako_buf_t res = tako_c_tx_get(tx_id, entity_name_.c_str(), std::string(id).c_str());
        if (res.status != 0) {
            return std::unexpected(detail::take_tako_buf_err(res, "error"));
        }
        std::string s(res.data ? res.data : "", res.len > 0 ? static_cast<std::size_t>(res.len) : 0);
        tako_c_free(res);
        return cfire::json::parse<T>(s);
    }

    std::expected<void, cfire::Error> put(const T& val) const {
        std::string json_str = cfire::json::stringify(val);
        std::string id = detail::extract_entity_id<T>(json_str);
        return put(id, val);
    }

    std::expected<void, cfire::Error> put(std::string_view id, const T& val) const {
        std::string json_str = cfire::json::stringify(val);
        tako_buf_t res = tako_c_tx_put(
            tx_id,
            entity_name_.c_str(),
            std::string(id).c_str(),
            json_str.data(),
            static_cast<int32_t>(json_str.size()));
        if (res.status != 0) {
            return std::unexpected(detail::take_tako_buf_err(res, "error"));
        }
        tako_c_free(res);
        return {};
    }

    std::expected<void, cfire::Error> delete_entity(std::string_view id) const {
        tako_buf_t res = tako_c_tx_delete(tx_id, entity_name_.c_str(), std::string(id).c_str());
        if (res.status != 0) {
            return std::unexpected(detail::take_tako_buf_err(res, "error"));
        }
        tako_c_free(res);
        return {};
    }

    std::expected<void, cfire::Error> remove(std::string_view id) const { return delete_entity(id); }
    std::expected<void, cfire::Error> del(std::string_view id) const { return delete_entity(id); }
};

template <typename T>
class Query {
public:
    struct FilterClause {
        std::string field;
        std::string op;
        std::string val_json;
    };
    std::string kind_;
    int32_t limit_{0};
    std::string order_{};
    std::vector<FilterClause> filters_{};

    explicit Query(std::string kind) : kind_(std::move(kind)) {}

    Query& where(std::string_view field, std::string_view op, auto&& val) {
        std::string vj = cfire::json::stringify(val);
        filters_.push_back(FilterClause{
            .field = std::string(field),
            .op = std::string(op),
            .val_json = std::move(vj),
        });
        return *this;
    }

    Query& order_by(std::string_view field) {
        order_ = std::string(field);
        return *this;
    }

    Query& limit(int32_t n) {
        limit_ = n;
        return *this;
    }

    std::expected<std::vector<T>, cfire::Error> all(Ctx ctx) const {
        std::string f_json = "[";
        for (std::size_t i = 0; i < filters_.size(); ++i) {
            if (i > 0) f_json += ",";
            f_json += std::string(R"({"field":")") + cfire::json::escape_string(filters_[i].field) +
                R"(","op":")" + cfire::json::escape_string(filters_[i].op) +
                R"(","value":)" + filters_[i].val_json + "}";
        }
        f_json += "]";
        std::string qSpec = std::string(R"({"filters":)") + f_json +
            R"(,"order":")" + cfire::json::escape_string(order_) +
            R"(","limit":)" + std::to_string(limit_) + "}";

        tako_buf_t res = tako_c_entity_query(ctx.id, kind_.c_str(), qSpec.c_str());
        if (res.status != 0) {
            return std::unexpected(detail::take_tako_buf_err(res, "error"));
        }
        if (!res.data || res.len <= 0) {
            tako_c_free(res);
            return std::vector<T>{};
        }
        std::string raw(res.data, static_cast<std::size_t>(res.len));
        tako_c_free(res);
        return cfire::json::parse<std::vector<T>>(raw);
    }
};

template <typename T>
class Entity {
public:
    std::string name_;

    explicit Entity(std::string name) : name_(std::move(name)) {}

    std::expected<T, cfire::Error> get(Ctx ctx, std::string_view id) const {
        tako_buf_t res = tako_c_entity_get(ctx.id, name_.c_str(), std::string(id).c_str());
        if (res.status != 0) {
            return std::unexpected(detail::take_tako_buf_err(res, "not found"));
        }
        std::string s(res.data ? res.data : "", res.len > 0 ? static_cast<std::size_t>(res.len) : 0);
        tako_c_free(res);
        return cfire::json::parse<T>(s);
    }

    std::expected<void, cfire::Error> put(Ctx ctx, const T& val) const {
        std::string json_str = cfire::json::stringify(val);
        std::string id = detail::extract_entity_id<T>(json_str);
        return put(ctx, id, val);
    }

    std::expected<void, cfire::Error> put(Ctx ctx, std::string_view id, const T& val) const {
        std::string json_str = cfire::json::stringify(val);
        tako_buf_t res = tako_c_entity_put(
            ctx.id,
            name_.c_str(),
            std::string(id).c_str(),
            json_str.data(),
            static_cast<int32_t>(json_str.size()));
        if (res.status != 0) {
            return std::unexpected(detail::take_tako_buf_err(res, "error"));
        }
        tako_c_free(res);
        return {};
    }

    std::expected<void, cfire::Error> delete_entity(Ctx ctx, std::string_view id) const {
        tako_buf_t res = tako_c_entity_delete(ctx.id, name_.c_str(), std::string(id).c_str());
        if (res.status != 0) {
            return std::unexpected(detail::take_tako_buf_err(res, "error"));
        }
        tako_c_free(res);
        return {};
    }

    std::expected<void, cfire::Error> remove(Ctx ctx, std::string_view id) const { return delete_entity(ctx, id); }
    std::expected<void, cfire::Error> del(Ctx ctx, std::string_view id) const { return delete_entity(ctx, id); }

    template <typename Fn>
    std::expected<void, cfire::Error> tx(Ctx ctx, Fn&& fn) const {
        struct TxWrap {
            std::function<std::expected<void, cfire::Error>(Tx<T>)> fn;
            std::string entity_name;
        };
        TxWrap wrap{
            .fn = [&](Tx<T> t) -> std::expected<void, cfire::Error> {
                auto r = fn(t);
                if (!r.has_value()) return std::unexpected(r.error());
                return {};
            },
            .entity_name = name_,
        };
        auto trampoline = +[](uint64_t tx_id, void* user_data) -> tako_buf_t {
            auto* wp = static_cast<TxWrap*>(user_data);
            Tx<T> tx_handle{.tx_id = tx_id, .entity_name_ = wp->entity_name};
            auto res = wp->fn(tx_handle);
            if (!res.has_value()) {
                return detail::make_cb_err_buf(res.error());
            }
            return tako_buf_t{.data = nullptr, .len = 0, .status = 0, .err = nullptr};
        };
        tako_buf_t res = tako_c_entity_tx(ctx.id, name_.c_str(), trampoline, &wrap);
        if (res.status != 0) {
            return std::unexpected(detail::take_tako_buf_err(res, "error"));
        }
        tako_c_free(res);
        return {};
    }

    Query<T> query() const {
        return Query<T>(name_);
    }
};

class Bucket {
public:
    std::string name_;

    explicit Bucket(std::string name) : name_(std::move(name)) {}

    std::expected<void, cfire::Error> put(Ctx ctx, std::string_view key, std::string_view data, std::string_view content_type = "application/octet-stream") const {
        tako_buf_t res = tako_c_bucket_put(
            ctx.id,
            name_.c_str(),
            std::string(key).c_str(),
            data.data(),
            static_cast<int32_t>(data.size()),
            std::string(content_type).c_str());
        if (res.status != 0) {
            return std::unexpected(detail::take_tako_buf_err(res, "error"));
        }
        tako_c_free(res);
        return {};
    }

    std::expected<void, cfire::Error> put(Ctx ctx, std::string_view key, const std::vector<std::uint8_t>& data, std::string_view content_type = "application/octet-stream") const {
        std::string_view sv(reinterpret_cast<const char*>(data.data()), data.size());
        return put(ctx, key, sv, content_type);
    }

    std::expected<Blob, cfire::Error> get(Ctx ctx, std::string_view key) const {
        tako_buf_t res = tako_c_bucket_get(ctx.id, name_.c_str(), std::string(key).c_str());
        if (res.status != 0) {
            return std::unexpected(detail::take_tako_buf_err(res, "not found"));
        }
        std::string bytes;
        if (res.len > 0 && res.data) {
            bytes.assign(res.data, static_cast<std::size_t>(res.len));
        }
        tako_c_free(res);
        return Blob{.data = std::move(bytes), .content_type = "application/octet-stream", .filename = ""};
    }

    std::expected<void, cfire::Error> remove(Ctx ctx, std::string_view key) const {
        tako_buf_t res = tako_c_bucket_delete(ctx.id, name_.c_str(), std::string(key).c_str());
        if (res.status != 0) {
            return std::unexpected(detail::take_tako_buf_err(res, "error"));
        }
        tako_c_free(res);
        return {};
    }

    std::expected<std::string, cfire::Error> signed_url(Ctx ctx, std::string_view key, std::string_view method = "GET", int32_t ttl_sec = 900, std::string_view content_type = "") const {
        tako_buf_t res = tako_c_bucket_signed_url(
            ctx.id,
            name_.c_str(),
            std::string(key).c_str(),
            std::string(method).c_str(),
            std::string(content_type).c_str(),
            ttl_sec);
        if (res.status != 0) {
            return std::unexpected(detail::take_tako_buf_err(res, "error"));
        }
        std::string s(res.data ? res.data : "", res.len > 0 ? static_cast<std::size_t>(res.len) : 0);
        tako_c_free(res);
        return s;
    }
};

template <typename T>
class Queue {
public:
    std::string name_;

    explicit Queue(std::string name) : name_(std::move(name)) {}

    std::expected<void, cfire::Error> publish(Ctx ctx, const T& val, int32_t delay_sec = 0) const {
        std::string json_str = cfire::json::stringify(val);
        tako_buf_t res = tako_c_queue_publish(
            ctx.id,
            name_.c_str(),
            json_str.data(),
            static_cast<int32_t>(json_str.size()),
            delay_sec);
        if (res.status != 0) {
            return std::unexpected(detail::take_tako_buf_err(res, "error"));
        }
        tako_c_free(res);
        return {};
    }
};

template <typename T>
class Topic {
public:
    std::string name_;

    explicit Topic(std::string name) : name_(std::move(name)) {}

    std::expected<void, cfire::Error> publish(Ctx ctx, const T& val) const {
        std::string json_str = cfire::json::stringify(val);
        tako_buf_t res = tako_c_topic_publish(
            ctx.id,
            name_.c_str(),
            json_str.data(),
            static_cast<int32_t>(json_str.size()));
        if (res.status != 0) {
            return std::unexpected(detail::take_tako_buf_err(res, "error"));
        }
        tako_c_free(res);
        if (ctx.id == 0) {
            detail::enqueue_test_topic_message(name_, std::move(json_str));
        }
        return {};
    }
};

template <typename T>
class Job {
public:
    std::string name_;

    explicit Job(std::string name) : name_(std::move(name)) {}

    std::expected<std::string, cfire::Error> start(Ctx ctx, const T& params) const {
        std::string json_str = cfire::json::stringify(params);
        tako_buf_t res = tako_c_queue_publish(
            ctx.id,
            name_.c_str(),
            json_str.data(),
            static_cast<int32_t>(json_str.size()),
            0);
        if (res.status != 0) {
            return std::unexpected(detail::take_tako_buf_err(res, "error"));
        }
        tako_c_free(res);
        return std::string("job_exec_1");
    }
};

template <typename T>
class Cache {
public:
    std::string name_;

    explicit Cache(std::string name) : name_(std::move(name)) {}

    std::optional<T> get(Ctx ctx, std::string_view key) const {
        tako_buf_t res = tako_c_cache_get(ctx.id, name_.c_str(), std::string(key).c_str());
        if (res.status != 0 || !res.data) {
            tako_c_free(res);
            return std::nullopt;
        }
        std::string s(res.data, static_cast<std::size_t>(res.len));
        tako_c_free(res);
        auto parsed = cfire::json::parse<T>(s);
        if (!parsed.has_value()) return std::nullopt;
        return *parsed;
    }

    std::expected<void, cfire::Error> set(Ctx ctx, std::string_view key, const T& val, int32_t ttl_sec = 300) const {
        std::string json_str = cfire::json::stringify(val);
        tako_buf_t res = tako_c_cache_set(
            ctx.id,
            name_.c_str(),
            std::string(key).c_str(),
            json_str.data(),
            static_cast<int32_t>(json_str.size()),
            ttl_sec);
        if (res.status != 0) {
            return std::unexpected(detail::take_tako_buf_err(res, "error"));
        }
        tako_c_free(res);
        return {};
    }

    std::expected<void, cfire::Error> remove(Ctx ctx, std::string_view key) const {
        tako_buf_t res = tako_c_cache_delete(ctx.id, name_.c_str(), std::string(key).c_str());
        if (res.status != 0) {
            return std::unexpected(detail::take_tako_buf_err(res, "error"));
        }
        tako_c_free(res);
        return {};
    }
};

class Lock {
public:
    std::string name_;
    explicit Lock(std::string name) : name_(std::move(name)) {}

    template <typename Fn>
    std::expected<void, cfire::Error> with_lease(Ctx ctx, int32_t ttl_sec, Fn&& fn) const {
        std::function<std::expected<void, cfire::Error>()> fn_wrap = [&]() -> std::expected<void, cfire::Error> {
            auto r = fn();
            if (!r.has_value()) return std::unexpected(r.error());
            return {};
        };
        auto trampoline = +[](uint64_t /*ctx_id*/, void* user_data) -> tako_buf_t {
            auto* fp = static_cast<std::function<std::expected<void, cfire::Error>()>*>(user_data);
            auto res = (*fp)();
            if (!res.has_value()) {
                return detail::make_cb_err_buf(res.error());
            }
            return tako_buf_t{.data = nullptr, .len = 0, .status = 0, .err = nullptr};
        };
        tako_buf_t res = tako_c_lock_with_lease(ctx.id, name_.c_str(), ttl_sec, trampoline, &fn_wrap);
        if (res.status != 0) {
            return std::unexpected(detail::take_tako_buf_err(res, "error"));
        }
        tako_c_free(res);
        return {};
    }
};

class Secret {
public:
    std::string name_;
    explicit Secret(std::string name) : name_(std::move(name)) {}

    std::expected<std::string, cfire::Error> get(Ctx ctx = {}) const {
        {
            std::lock_guard<std::mutex> lock(detail::test_secrets_mutex());
            auto it = detail::test_secrets().find(name_);
            if (it != detail::test_secrets().end()) {
                return it->second;
            }
        }
        tako_buf_t res = tako_c_secret_get(ctx.id, name_.c_str());
        if (res.status != 0) {
            return std::unexpected(detail::take_tako_buf_err(res, "secret not set"));
        }
        std::string s(res.data ? res.data : "", res.len > 0 ? static_cast<std::size_t>(res.len) : 0);
        tako_c_free(res);
        return s;
    }

    std::expected<std::string, cfire::Error> value() const { return get(); }
};

class Counter {
public:
    std::string name_;
    explicit Counter(std::string name) : name_(std::move(name)) {}

    void inc(Ctx ctx, int64_t delta = 1) const {
        tako_c_metric_inc(ctx.id, name_.c_str(), delta);
    }

    void inc(int64_t delta = 1) const {
        tako_c_metric_inc(0, name_.c_str(), delta);
    }
};

class Histogram {
public:
    std::string name_;
    explicit Histogram(std::string name) : name_(std::move(name)) {}

    void observe(Ctx ctx, double val) const {
        tako_c_metric_observe(ctx.id, name_.c_str(), val);
    }

    void observe(double val) const {
        tako_c_metric_observe(0, name_.c_str(), val);
    }
};

struct Site {
    std::string dir;
    SiteOpts opts;
};

class TestApp {
public:
    uint64_t app_id{0};

    TestApp() {
        {
            std::lock_guard<std::mutex> lock(detail::test_secrets_mutex());
            detail::test_secrets().clear();
        }
        detail::clear_test_topic_messages();
        app_id = tako_c_testapp_new();
        detail::flush_pending_workers();
    }

    ~TestApp() {
        close();
    }

    TestApp(const TestApp&) = delete;
    TestApp& operator=(const TestApp&) = delete;
    TestApp(TestApp&& other) noexcept : app_id(other.app_id) { other.app_id = 0; }
    TestApp& operator=(TestApp&& other) noexcept {
        if (this != &other) {
            close();
            app_id = other.app_id;
            other.app_id = 0;
        }
        return *this;
    }

    Ctx ctx() const {
        return Ctx{.id = 0};
    }

    Ctx ctx(User u) const {
        return Ctx{.id = 0, .current_user = std::move(u)};
    }

    User sign_in(std::string_view name) const {
        std::string n(name);
        return User{.id = n, .email = n + "@example.test", .name = n, .provider = "test", .roles = {}};
    }

    void set_secret(std::string_view name, std::string_view val) const {
        {
            std::lock_guard<std::mutex> lock(detail::test_secrets_mutex());
            detail::test_secrets()[std::string(name)] = std::string(val);
        }
#ifndef CFIRE_HAS_LIBTAKO
        tako_c_local_set_secret(std::string(name).c_str(), std::string(val).c_str());
#endif
    }

    std::expected<void, cfire::Error> drain() const {
        for (int iter = 0; iter < 16; ++iter) {
            auto topic_ran = detail::drain_test_topic_messages();
            if (!topic_ran.has_value()) {
                return std::unexpected(topic_ran.error());
            }
            if (app_id != 0) {
                tako_buf_t res = tako_c_testapp_drain(app_id);
                if (res.status != 0) {
                    return std::unexpected(detail::take_tako_buf_err(res, "drain failed"));
                }
                tako_c_free(res);
            }
            bool more_topics = false;
            {
                std::lock_guard<std::mutex> lock(detail::pending_topic_mutex());
                more_topics = !detail::pending_topic_messages().empty();
            }
            if (!more_topics) break;
        }
        return {};
    }

    std::expected<void, cfire::Error> drain_queues() const { return drain(); }

    void set_host(std::string_view host) const {
        if (app_id != 0) tako_c_testapp_set_host(app_id, std::string(host).c_str());
    }

    void advance(int64_t ms) const {
        if (app_id != 0) tako_c_testapp_advance_clock(app_id, ms);
    }

    std::expected<void, cfire::Error> advance_cron(std::string_view name) const {
        if (app_id != 0) {
            tako_buf_t res = tako_c_testapp_advance_cron(app_id, std::string(name).c_str());
            if (res.status != 0) {
                return std::unexpected(detail::take_tako_buf_err(res, "advance_cron failed"));
            }
            tako_c_free(res);
        }
        return {};
    }

    void fail_next(std::string_view backend, int32_t n = 1) const {
        if (app_id != 0) tako_c_testapp_fail_next(app_id, std::string(backend).c_str(), n);
    }

    void clear_faults() const {
        if (app_id != 0) tako_c_testapp_clear_faults(app_id);
    }

    void close() {
        if (app_id != 0) {
            tako_c_testapp_close(app_id);
            app_id = 0;
        }
    }
};

inline TestApp new_test_app() {
    return TestApp{};
}

template <typename T>
inline Entity<T> entity(std::string_view name) { return Entity<T>(std::string(name)); }

inline Bucket bucket(std::string_view name) { return Bucket(std::string(name)); }

struct DiskOpts {
    bool read_only = false;
    bool ephemeral = false;
    std::string size_limit = "";
};

class Disk {
public:
    std::string name_;
    DiskOpts opts_;

    explicit Disk(std::string name, DiskOpts opts = {}) : name_(std::move(name)), opts_(std::move(opts)) {}

    std::string path(Ctx /*ctx*/, std::string_view rel) const {
        return "/mnt/tako/" + name_ + "/" + std::string(rel);
    }

    std::expected<std::string, cfire::Error> read_file(Ctx ctx, std::string_view rel) const {
        std::string bname = "disk:" + name_;
        tako_buf_t res = tako_c_bucket_get(ctx.id, bname.c_str(), std::string(rel).c_str());
        if (res.status != 0) {
            return std::unexpected(detail::take_tako_buf_err(res, "not found"));
        }
        std::string s(res.data ? res.data : "", res.len > 0 ? static_cast<std::size_t>(res.len) : 0);
        tako_c_free(res);
        return s;
    }

    std::expected<void, cfire::Error> write_file(Ctx ctx, std::string_view rel, std::string_view data) const {
        if (opts_.read_only) return cfire::make_error("write to read-only disk");
        std::string bname = "disk:" + name_;
        tako_buf_t res = tako_c_bucket_put(
            ctx.id,
            bname.c_str(),
            std::string(rel).c_str(),
            data.data(),
            static_cast<int32_t>(data.size()),
            "application/octet-stream");
        if (res.status != 0) {
            return std::unexpected(detail::take_tako_buf_err(res, "error"));
        }
        tako_c_free(res);
        return {};
    }

    std::expected<void, cfire::Error> remove(Ctx ctx, std::string_view rel) const {
        if (opts_.read_only) return cfire::make_error("write to read-only disk");
        std::string bname = "disk:" + name_;
        tako_buf_t res = tako_c_bucket_delete(ctx.id, bname.c_str(), std::string(rel).c_str());
        if (res.status != 0) {
            return std::unexpected(detail::take_tako_buf_err(res, "error"));
        }
        tako_c_free(res);
        return {};
    }
};

inline Disk disk(std::string_view name, DiskOpts opts = {}) { return Disk(std::string(name), std::move(opts)); }

template <typename T>
inline Queue<T> queue(std::string_view name, QueueOpts /*opts*/ = {}) { return Queue<T>(std::string(name)); }

template <typename T>
inline Topic<T> topic(std::string_view name) { return Topic<T>(std::string(name)); }

template <typename T>
inline Job<T> job(std::string_view name) { return Job<T>(std::string(name)); }

template <typename T>
inline Cache<T> cache(std::string_view name, int32_t /*ttl_sec*/ = 300) { return Cache<T>(std::string(name)); }

inline Lock lock(std::string_view name) { return Lock(std::string(name)); }
inline Secret secret(std::string_view name) { return Secret(std::string(name)); }
inline Counter counter(std::string_view name) { return Counter(std::string(name)); }
inline Histogram histogram(std::string_view name) { return Histogram(std::string(name)); }
inline Site site(std::string_view dir, SiteOpts opts = {}) { return Site{.dir = std::string(dir), .opts = std::move(opts)}; }

template <typename Fn>
inline auto api(std::string_view /*route*/, Fn&& fn, RouteOpts /*opts*/ = {}) { return std::forward<Fn>(fn); }

template <typename Fn>
inline auto page(std::string_view /*route*/, Fn&& fn, RouteOpts /*opts*/ = {}) { return std::forward<Fn>(fn); }

template <typename Fn>
inline auto webhook(std::string_view /*route*/, Fn&& fn, RouteOpts /*opts*/ = {}) { return std::forward<Fn>(fn); }

template <typename Q, typename Fn>
inline auto worker(const Q& q, Fn&& fn) {
    if constexpr (requires { q.name_; }) {
        using MsgT = decltype([]<typename T>(const Queue<T>&) -> T { return T{}; }(q));
        defer_register_worker(q.name_, q.name_, [f = fn](Ctx c, std::string pay) -> std::expected<void, cfire::Error> {
            auto parsed = cfire::json::parse<MsgT>(pay);
            if (!parsed.has_value()) return std::unexpected(parsed.error());
            auto r = f(c, *parsed);
            if (!r.has_value()) return std::unexpected(r.error());
            return {};
        });
    }
    return std::forward<Fn>(fn);
}

template <typename T, typename Fn>
inline auto subscribe(const T& t, Fn&& fn) {
    if constexpr (requires { t.name_; }) {
        using MsgT = decltype([]<typename U>(const Topic<U>&) -> U { return U{}; }(t));
        defer_register_worker(t.name_, t.name_, [f = fn](Ctx c, std::string pay) -> std::expected<void, cfire::Error> {
            auto parsed = cfire::json::parse<MsgT>(pay);
            if (!parsed.has_value()) return std::unexpected(parsed.error());
            auto r = f(c, *parsed);
            if (!r.has_value()) return std::unexpected(r.error());
            return {};
        }, true);
    }
    return std::forward<Fn>(fn);
}

template <typename B, typename Fn>
inline auto subscribe_bucket(const B& /*b*/, Fn&& fn) { return std::forward<Fn>(fn); }

template <typename Fn>
inline auto cron(std::string_view /*sched*/, Fn&& fn, CronOpts /*opts*/ = {}) { return std::forward<Fn>(fn); }

template <typename J, typename Fn>
inline auto runner(const J& /*j*/, Fn&& fn) { return std::forward<Fn>(fn); }

template <typename Fn>
inline auto singleton(Fn&& fn) { return std::forward<Fn>(fn); }

inline ServiceOpts service(std::string_view /*name*/, ServiceOpts opts = {}) { return opts; }
inline ServiceOpts service(ServiceOpts opts) { return opts; }

inline std::string role(std::string_view r) { return std::string(r); }
inline std::string require_role(std::string_view r) { return std::string(r); }
inline std::string auth(auto&&... /*providers*/) { return "auth"; }
inline std::string alert_email(std::string_view /*addr*/) { return "email"; }
inline std::string alert_webhook(std::string_view /*url*/) { return "webhook"; }
inline std::string alert_topic(const auto& /*topic*/) { return "topic"; }
inline std::string alert(auto&&... /*args*/) { return "alert"; }

struct S3Object {
    std::string Body{};
    std::string ContentType{};
    std::string ETag{};
};

struct S3Service {
    std::unordered_map<std::string, std::unordered_map<std::string, S3Object>> buckets{};

    auto CreateBucket(std::string_view name) -> std::expected<void, cfire::Error> {
        buckets[std::string(name)] = {};
        return {};
    }

    auto PutObject(std::string_view bucket, std::string_view key, std::string_view data, std::string_view content_type) -> std::expected<std::string, cfire::Error> {
        std::string etag = "\"etag-mock-" + std::to_string(data.size()) + "\"";
        buckets[std::string(bucket)][std::string(key)] = S3Object{
            .Body = std::string(data),
            .ContentType = std::string(content_type),
            .ETag = etag
        };
        return etag;
    }

    auto GetObject(std::string_view bucket, std::string_view key) -> std::expected<S3Object, cfire::Error> {
        auto b_it = buckets.find(std::string(bucket));
        if (b_it == buckets.end()) return cfire::make_error("bucket not found");
        auto k_it = b_it->second.find(std::string(key));
        if (k_it == b_it->second.end()) return cfire::make_error("key not found");
        return k_it->second;
    }
};

struct SQSMessage {
    std::string MessageId{};
    std::string Body{};
};

struct SQSService {
    std::unordered_map<std::string, std::vector<SQSMessage>> queues{};

    auto CreateQueue(std::string_view name, bool = false) -> std::expected<std::string, cfire::Error> {
        std::string url = "https://sqs.mock.internal/123456789012/" + std::string(name);
        queues[url] = {};
        return url;
    }

    auto SendMessage(std::string_view queue_url, std::string_view body, std::string_view = "", std::string_view = "") -> std::expected<std::string, cfire::Error> {
        auto it = queues.find(std::string(queue_url));
        if (it == queues.end()) queues[std::string(queue_url)] = {};
        std::string msg_id = "msg-" + std::to_string(queues[std::string(queue_url)].size() + 1);
        queues[std::string(queue_url)].push_back(SQSMessage{ .MessageId = msg_id, .Body = std::string(body) });
        return msg_id;
    }

    auto ReceiveMessages(std::string_view queue_url, int max_messages = 1) -> std::expected<std::vector<SQSMessage>, cfire::Error> {
        auto it = queues.find(std::string(queue_url));
        if (it == queues.end() || it->second.empty()) return std::vector<SQSMessage>{};
        std::vector<SQSMessage> out;
        for (int i = 0; i < max_messages && !it->second.empty(); ++i) {
            out.push_back(std::move(it->second.front()));
            it->second.erase(it->second.begin());
        }
        return out;
    }
};

inline auto NewS3Service() -> S3Service { return S3Service{}; }
inline auto NewSQSService() -> SQSService { return SQSService{}; }

} // namespace cfire::tako

namespace cfire::core {
namespace tako = ::cfire::tako;
} // namespace cfire::core

namespace tako = ::cfire::tako;
