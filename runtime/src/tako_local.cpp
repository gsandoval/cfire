// runtime/src/tako_local.cpp — In-Memory Local C-ABI Runtime for ext:tako (libcfire_tako_local.a)

#include "../abi/cfire_tako_abi.h"
#include "../core/json.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <format>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cfire::tako::local {

struct WorkerHook {
    tako_async_cb cb = nullptr;
    void* user_data = nullptr;
};

struct CronHook {
    tako_cron_cb cb = nullptr;
    void* user_data = nullptr;
};

struct LocalStore {
    std::recursive_mutex mtx;
    std::unordered_map<std::string, std::unordered_map<std::string, std::string>> entities;
    std::unordered_map<std::string, std::unordered_map<std::string, std::pair<std::string, std::string>>> buckets;
    std::unordered_map<std::string, std::unordered_map<std::string, std::string>> caches;
    std::unordered_map<std::string, std::vector<std::string>> queues;
    std::unordered_map<std::string, std::vector<WorkerHook>> workers;
    std::unordered_map<std::string, CronHook> crons;
    std::unordered_map<std::string, std::string> secrets;
    std::unordered_map<std::string, int64_t> counters;
    std::unordered_map<std::string, std::vector<double>> histograms;
    std::string host{"tako.test"};
    int64_t clock_offset_ms{0};

    void reset() {
        std::lock_guard<std::recursive_mutex> lock(mtx);
        entities.clear();
        buckets.clear();
        caches.clear();
        queues.clear();
        secrets.clear();
        counters.clear();
        histograms.clear();
        host = "tako.test";
        clock_offset_ms = 0;
    }
};

[[nodiscard]] inline auto store() -> LocalStore& {
    static LocalStore s;
    return s;
}

[[nodiscard]] inline auto safe_sv(const char* p) noexcept -> std::string_view {
    return p ? std::string_view(p) : std::string_view{};
}

[[nodiscard]] inline auto make_ok_buf(std::string_view s) -> tako_buf_t {
    if (s.empty()) {
        return tako_buf_t{.data = nullptr, .len = 0, .status = 0, .err = nullptr};
    }
    char* ptr = static_cast<char*>(std::malloc(s.size()));
    if (ptr) std::memcpy(ptr, s.data(), s.size());
    return tako_buf_t{.data = ptr, .len = static_cast<int32_t>(s.size()), .status = 0, .err = nullptr};
}

[[nodiscard]] inline auto make_err_buf(int32_t status, std::string_view msg) -> tako_buf_t {
    char* err = static_cast<char*>(std::malloc(msg.size() + 1));
    if (err) {
        if (!msg.empty()) std::memcpy(err, msg.data(), msg.size());
        err[msg.size()] = '\0';
    }
    return tako_buf_t{.data = nullptr, .len = 0, .status = status != 0 ? status : 500, .err = err};
}

template <typename DynVal>
[[nodiscard]] inline auto json_val_to_cmp_str(const DynVal& v) -> std::string {
    if (v.is_string()) return std::string(v.as_str());
    if (v.is_bool()) return v.as_bool() ? "true" : "false";
    if (v.is_int()) return std::to_string(v.as_int());
    if (v.is_float()) return std::format("{}", v.as_float());
    return cfire::json::stringify_dynamic(v, 0);
}

inline std::atomic<uint64_t> g_next_app_id{1};

} // namespace cfire::tako::local

extern "C" {

void tako_c_free(tako_buf_t buf) {
    if (buf.data) std::free(buf.data);
    if (buf.err) std::free(buf.err);
}

void tako_c_warmup(void) {}
void tako_c_boot(void) {}
void tako_c_set_queue_rate(const char* /*queue_name*/, int32_t /*rate_limit*/) {}
void tako_c_register_roles(const char* /*roles_csv*/) {}

void tako_c_mount_json(const char* /*pattern*/, tako_http_cb /*cb*/, void* /*user_data*/, int32_t /*require_auth*/, const char* /*policy_name*/, int32_t /*cache_sec*/) {}
void tako_c_mount_json_opts(const char* /*pattern*/, tako_http_cb /*cb*/, void* /*user_data*/, const char* /*opts_json*/) {}
void tako_c_mount_webhook(const char* /*pattern*/, tako_http_cb /*cb*/, void* /*user_data*/, const char* /*opts_json*/) {}
void tako_c_mount_page(const char* /*pattern*/, tako_http_cb /*cb*/, void* /*user_data*/, const char* /*opts_json*/) {}
void tako_c_mount_blob(const char* /*pattern*/, tako_http_cb /*cb*/, void* /*user_data*/, const char* /*opts_json*/) {}
void tako_c_mount_site(const char* /*dir*/, const char* /*opts_json*/) {}
void tako_c_mount_oauth(const char* /*providers_csv*/) {}

void tako_c_register_worker(const char* /*var_name*/, const char* queue_name, tako_async_cb cb, void* user_data) {
    if (!queue_name || !cb) return;
    auto& s = cfire::tako::local::store();
    std::lock_guard<std::recursive_mutex> lock(s.mtx);
    s.workers[queue_name].push_back(cfire::tako::local::WorkerHook{cb, user_data});
}

void tako_c_register_cron(const char* var_name, const char* /*schedule*/, int32_t /*singleflight*/, tako_cron_cb cb, void* user_data) {
    if (!var_name || !cb) return;
    auto& s = cfire::tako::local::store();
    std::lock_guard<std::recursive_mutex> lock(s.mtx);
    s.crons[var_name] = cfire::tako::local::CronHook{cb, user_data};
}

int32_t tako_c_serve(int32_t /*has_auth*/, const char* /*auth_providers_csv*/, int32_t /*has_bucket*/, int32_t /*has_cron*/, const char* /*site_dir*/, const char* /*site_opts_json*/) {
    return 0;
}

tako_buf_t tako_c_req_param(uint64_t /*ctx_id*/, const char* /*kind*/, const char* /*name*/) {
    return cfire::tako::local::make_ok_buf("");
}

tako_buf_t tako_c_ctx_host(uint64_t /*ctx_id*/) {
    auto& s = cfire::tako::local::store();
    std::lock_guard<std::recursive_mutex> lock(s.mtx);
    return cfire::tako::local::make_ok_buf(s.host);
}

tako_buf_t tako_c_req_header(uint64_t /*ctx_id*/, const char* /*name*/) {
    return cfire::tako::local::make_ok_buf("");
}

tako_buf_t tako_c_site_prepare_set(const char* /*set_key*/, const char* /*base_dir*/, const char* /*overlay_json*/) {
    return cfire::tako::local::make_ok_buf(R"({"ok":true})");
}

tako_buf_t tako_c_site_render_set(uint64_t /*ctx_id*/, const char* /*set_key*/, const char* /*tmpl_name*/, int32_t /*with_layout*/, const char* /*view_model_json*/) {
    return cfire::tako::local::make_err_buf(500, "template rendering requires libtako");
}

tako_buf_t tako_c_ctx_user_json(uint64_t /*ctx_id*/) {
    return tako_buf_t{.data = nullptr, .len = 0, .status = 1, .err = nullptr};
}

int64_t tako_c_ctx_now_unix(uint64_t /*ctx_id*/) {
    auto& s = cfire::tako::local::store();
    std::lock_guard<std::recursive_mutex> lock(s.mtx);
    int64_t base = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    return base + (s.clock_offset_ms / 1000);
}

void tako_c_ctx_log(uint64_t /*ctx_id*/, const char* /*level*/, const char* /*msg*/, const char* /*kvs_json*/) {}

void tako_c_entity_register(const char* /*name*/, const char* /*id_field*/, const char* /*indexes_csv*/, const char* /*composites_json*/) {}

tako_buf_t tako_c_entity_get(uint64_t /*ctx_id*/, const char* entity_name, const char* id) {
    auto& s = cfire::tako::local::store();
    std::lock_guard<std::recursive_mutex> lock(s.mtx);
    auto& tbl = s.entities[std::string(cfire::tako::local::safe_sv(entity_name))];
    auto it = tbl.find(std::string(cfire::tako::local::safe_sv(id)));
    if (it == tbl.end()) {
        return cfire::tako::local::make_err_buf(404, "__tako_status:404:not found");
    }
    return cfire::tako::local::make_ok_buf(it->second);
}

tako_buf_t tako_c_entity_put(uint64_t /*ctx_id*/, const char* entity_name, const char* id, const char* json_data, int32_t json_len) {
    auto& s = cfire::tako::local::store();
    std::lock_guard<std::recursive_mutex> lock(s.mtx);
    std::string payload(json_data ? json_data : "", json_len > 0 ? static_cast<size_t>(json_len) : 0);
    s.entities[std::string(cfire::tako::local::safe_sv(entity_name))][std::string(cfire::tako::local::safe_sv(id))] =
        std::move(payload);
    return cfire::tako::local::make_ok_buf("");
}

tako_buf_t tako_c_entity_delete(uint64_t /*ctx_id*/, const char* entity_name, const char* id) {
    auto& s = cfire::tako::local::store();
    std::lock_guard<std::recursive_mutex> lock(s.mtx);
    s.entities[std::string(cfire::tako::local::safe_sv(entity_name))].erase(
        std::string(cfire::tako::local::safe_sv(id)));
    return cfire::tako::local::make_ok_buf("");
}

tako_buf_t tako_c_entity_query(uint64_t /*ctx_id*/, const char* entity_name, const char* query_spec_json) {
    struct Filter {
        std::string field;
        std::string op;
        std::string val_str;
    };
    std::vector<Filter> filters;
    int64_t limit = 0;

    if (query_spec_json && *query_spec_json) {
        if (auto spec = cfire::json::parse_dynamic(query_spec_json); spec && spec->is_object()) {
            if (auto lval = spec->get("limit"); lval && lval->is_int()) {
                limit = lval->as_int();
            }
            if (auto farr = spec->get("filters"); farr && farr->is_array()) {
                for (const auto& item : farr->as_array()) {
                    if (!item.is_object()) continue;
                    Filter f;
                    if (auto fv = item.get("field"); fv && fv->is_string()) f.field = std::string(fv->as_str());
                    if (auto ov = item.get("op"); ov && ov->is_string()) f.op = std::string(ov->as_str());
                    if (auto vv = item.get("value")) f.val_str = cfire::tako::local::json_val_to_cmp_str(*vv);
                    filters.push_back(std::move(f));
                }
            }
        }
    }

    auto& s = cfire::tako::local::store();
    std::lock_guard<std::recursive_mutex> lock(s.mtx);
    const auto& tbl = s.entities[std::string(cfire::tako::local::safe_sv(entity_name))];

    std::string out = "[";
    int64_t count = 0;
    for (const auto& [k, v] : tbl) {
        (void)k;
        if (!filters.empty()) {
            auto dyn = cfire::json::parse_dynamic(v);
            if (!dyn || !dyn->is_object()) continue;
            bool match = true;
            for (const auto& fc : filters) {
                auto fv = dyn->get(fc.field);
                if (!fv) { match = false; break; }
                std::string actual_s = cfire::tako::local::json_val_to_cmp_str(*fv);
                if (fc.op == "==" || fc.op == "=") {
                    if (actual_s != fc.val_str) { match = false; break; }
                } else if (fc.op == "!=") {
                    if (actual_s == fc.val_str) { match = false; break; }
                }
            }
            if (!match) continue;
        }
        if (count > 0) out += ",";
        out += v;
        ++count;
        if (limit > 0 && count >= limit) break;
    }
    out += "]";
    return cfire::tako::local::make_ok_buf(out);
}

tako_buf_t tako_c_entity_tx(uint64_t /*ctx_id*/, const char* /*entity_name*/, tako_tx_cb cb, void* user_data) {
    if (!cb) return cfire::tako::local::make_err_buf(500, "missing tx callback");
    tako_buf_t res = cb(1, user_data);
    if (res.status != 0) {
        return res;
    }
    tako_c_free(res);
    return cfire::tako::local::make_ok_buf("");
}

tako_buf_t tako_c_tx_get(uint64_t /*tx_id*/, const char* entity_name, const char* id) {
    return tako_c_entity_get(0, entity_name, id);
}

tako_buf_t tako_c_tx_put(uint64_t /*tx_id*/, const char* entity_name, const char* id, const char* json_data, int32_t json_len) {
    return tako_c_entity_put(0, entity_name, id, json_data, json_len);
}

tako_buf_t tako_c_tx_delete(uint64_t /*tx_id*/, const char* entity_name, const char* id) {
    return tako_c_entity_delete(0, entity_name, id);
}

tako_buf_t tako_c_bucket_put(uint64_t /*ctx_id*/, const char* bucket_name, const char* key, const char* data, int32_t len, const char* content_type) {
    auto& s = cfire::tako::local::store();
    std::lock_guard<std::recursive_mutex> lock(s.mtx);
    std::string body(data ? data : "", len > 0 ? static_cast<size_t>(len) : 0);
    std::string ct = content_type ? content_type : "application/octet-stream";
    s.buckets[std::string(cfire::tako::local::safe_sv(bucket_name))][std::string(cfire::tako::local::safe_sv(key))] =
        {std::move(body), std::move(ct)};
    return cfire::tako::local::make_ok_buf("");
}

tako_buf_t tako_c_bucket_get(uint64_t /*ctx_id*/, const char* bucket_name, const char* key) {
    auto& s = cfire::tako::local::store();
    std::lock_guard<std::recursive_mutex> lock(s.mtx);
    auto& b = s.buckets[std::string(cfire::tako::local::safe_sv(bucket_name))];
    auto it = b.find(std::string(cfire::tako::local::safe_sv(key)));
    if (it == b.end()) {
        return cfire::tako::local::make_err_buf(404, "__tako_status:404:not found");
    }
    return cfire::tako::local::make_ok_buf(it->second.first);
}

tako_buf_t tako_c_bucket_delete(uint64_t /*ctx_id*/, const char* bucket_name, const char* key) {
    auto& s = cfire::tako::local::store();
    std::lock_guard<std::recursive_mutex> lock(s.mtx);
    s.buckets[std::string(cfire::tako::local::safe_sv(bucket_name))].erase(
        std::string(cfire::tako::local::safe_sv(key)));
    return cfire::tako::local::make_ok_buf("");
}

tako_buf_t tako_c_bucket_signed_url(uint64_t /*ctx_id*/, const char* bucket_name, const char* key, const char* /*method*/, const char* /*content_type*/, int32_t /*ttl_sec*/) {
    std::string url = std::format("http://tako.test/_tako/bucket/{}/{}",
        cfire::tako::local::safe_sv(bucket_name), cfire::tako::local::safe_sv(key));
    return cfire::tako::local::make_ok_buf(url);
}

tako_buf_t tako_c_queue_publish(uint64_t /*ctx_id*/, const char* queue_name, const char* json_data, int32_t len, int32_t /*delay_sec*/) {
    auto& s = cfire::tako::local::store();
    std::lock_guard<std::recursive_mutex> lock(s.mtx);
    std::string payload(json_data ? json_data : "", len > 0 ? static_cast<size_t>(len) : 0);
    s.queues[std::string(cfire::tako::local::safe_sv(queue_name))].push_back(std::move(payload));
    return cfire::tako::local::make_ok_buf("");
}

tako_buf_t tako_c_topic_publish(uint64_t ctx_id, const char* topic_name, const char* json_data, int32_t len) {
    return tako_c_queue_publish(ctx_id, topic_name, json_data, len, 0);
}

tako_buf_t tako_c_cache_get(uint64_t /*ctx_id*/, const char* cache_name, const char* key) {
    auto& s = cfire::tako::local::store();
    std::lock_guard<std::recursive_mutex> lock(s.mtx);
    auto& c = s.caches[std::string(cfire::tako::local::safe_sv(cache_name))];
    auto it = c.find(std::string(cfire::tako::local::safe_sv(key)));
    if (it == c.end()) {
        return tako_buf_t{.data = nullptr, .len = 0, .status = 404, .err = nullptr};
    }
    return cfire::tako::local::make_ok_buf(it->second);
}

tako_buf_t tako_c_cache_set(uint64_t /*ctx_id*/, const char* cache_name, const char* key, const char* val_json, int32_t len, int32_t /*ttl_sec*/) {
    auto& s = cfire::tako::local::store();
    std::lock_guard<std::recursive_mutex> lock(s.mtx);
    std::string val(val_json ? val_json : "", len > 0 ? static_cast<size_t>(len) : 0);
    s.caches[std::string(cfire::tako::local::safe_sv(cache_name))][std::string(cfire::tako::local::safe_sv(key))] =
        std::move(val);
    return cfire::tako::local::make_ok_buf("");
}

tako_buf_t tako_c_cache_delete(uint64_t /*ctx_id*/, const char* cache_name, const char* key) {
    auto& s = cfire::tako::local::store();
    std::lock_guard<std::recursive_mutex> lock(s.mtx);
    s.caches[std::string(cfire::tako::local::safe_sv(cache_name))].erase(
        std::string(cfire::tako::local::safe_sv(key)));
    return cfire::tako::local::make_ok_buf("");
}

tako_buf_t tako_c_lock_with_lease(uint64_t ctx_id, const char* /*lock_name*/, int32_t /*ttl_sec*/, tako_cron_cb cb, void* user_data) {
    if (!cb) return cfire::tako::local::make_ok_buf("");
    tako_buf_t res = cb(ctx_id, user_data);
    if (res.status != 0) {
        return res;
    }
    tako_c_free(res);
    return cfire::tako::local::make_ok_buf("");
}

tako_buf_t tako_c_secret_get(uint64_t /*ctx_id*/, const char* secret_name) {
    std::string name(cfire::tako::local::safe_sv(secret_name));
    auto& s = cfire::tako::local::store();
    std::lock_guard<std::recursive_mutex> lock(s.mtx);
    if (auto it = s.secrets.find(name); it != s.secrets.end()) {
        return cfire::tako::local::make_ok_buf(it->second);
    }
    if (const char* env_v = std::getenv(name.c_str())) {
        return cfire::tako::local::make_ok_buf(env_v);
    }
    return cfire::tako::local::make_err_buf(404, std::format("secret \"{}\" is not set", name));
}

void tako_c_metric_inc(uint64_t /*ctx_id*/, const char* counter_name, int64_t delta) {
    auto& s = cfire::tako::local::store();
    std::lock_guard<std::recursive_mutex> lock(s.mtx);
    s.counters[std::string(cfire::tako::local::safe_sv(counter_name))] += delta;
}

void tako_c_metric_observe(uint64_t /*ctx_id*/, const char* hist_name, double val) {
    auto& s = cfire::tako::local::store();
    std::lock_guard<std::recursive_mutex> lock(s.mtx);
    s.histograms[std::string(cfire::tako::local::safe_sv(hist_name))].push_back(val);
}

uint64_t tako_c_testapp_new(void) {
    cfire::tako::local::store().reset();
    return cfire::tako::local::g_next_app_id.fetch_add(1, std::memory_order_relaxed);
}

void tako_c_testapp_close(uint64_t /*app_id*/) {}

tako_buf_t tako_c_testapp_request(uint64_t /*app_id*/, const char* /*method*/, const char* /*path*/, const char* /*body*/, int32_t /*body_len*/, const char* /*user_json*/) {
    return cfire::tako::local::make_ok_buf("{}");
}

tako_buf_t tako_c_testapp_drain(uint64_t /*app_id*/) {
    auto& s = cfire::tako::local::store();
    std::lock_guard<std::recursive_mutex> lock(s.mtx);
    for (auto& [qname, msgs] : s.queues) {
        if (auto wit = s.workers.find(qname); wit != s.workers.end()) {
            for (const auto& m : msgs) {
                for (const auto& wh : wit->second) {
                    if (!wh.cb) continue;
                    tako_buf_t res = wh.cb(0, m.data(), static_cast<int32_t>(m.size()), wh.user_data);
                    if (res.status != 0) {
                        return res;
                    }
                    tako_c_free(res);
                }
            }
        }
        msgs.clear();
    }
    return cfire::tako::local::make_ok_buf("");
}

void tako_c_testapp_set_host(uint64_t /*app_id*/, const char* host) {
    auto& s = cfire::tako::local::store();
    std::lock_guard<std::recursive_mutex> lock(s.mtx);
    s.host = std::string(cfire::tako::local::safe_sv(host));
}

void tako_c_testapp_advance_clock(uint64_t /*app_id*/, int64_t ms) {
    auto& s = cfire::tako::local::store();
    std::lock_guard<std::recursive_mutex> lock(s.mtx);
    s.clock_offset_ms += ms;
}

tako_buf_t tako_c_testapp_advance_cron(uint64_t /*app_id*/, const char* name) {
    auto& s = cfire::tako::local::store();
    std::lock_guard<std::recursive_mutex> lock(s.mtx);
    if (name) {
        if (auto it = s.crons.find(name); it != s.crons.end() && it->second.cb) {
            tako_buf_t res = it->second.cb(0, it->second.user_data);
            if (res.status != 0) return res;
            tako_c_free(res);
        }
    }
    return cfire::tako::local::make_ok_buf("");
}

void tako_c_testapp_fail_next(uint64_t /*app_id*/, const char* /*backend*/, int32_t /*n*/) {}
void tako_c_testapp_clear_faults(uint64_t /*app_id*/) {}

void tako_c_local_reset(void) {
    cfire::tako::local::store().reset();
}

void tako_c_local_set_secret(const char* name, const char* value) {
    if (!name) return;
    auto& s = cfire::tako::local::store();
    std::lock_guard<std::recursive_mutex> lock(s.mtx);
    s.secrets[name] = value ? value : "";
}

} // extern "C"
