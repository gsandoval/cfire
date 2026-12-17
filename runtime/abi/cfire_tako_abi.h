#pragma once
// runtime/abi/cfire_tako_abi.h — C11/C++23 ABI for ext:tako (libtako / libcfire_tako_local.a)

#ifndef CFIRE_TAKO_ABI_H
#define CFIRE_TAKO_ABI_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char*   data;
    int32_t len;
    int32_t status;
    char*   err;
} tako_buf_t;

typedef struct {
    const char* method;
    const char* path;
    const char* raw_query;
    const char* body;
    int32_t     body_len;
    uint64_t    ctx_id;
} tako_http_req_t;

typedef tako_buf_t (*tako_http_cb)(tako_http_req_t req, void* user_data);
typedef tako_buf_t (*tako_async_cb)(uint64_t ctx_id, const char* payload, int32_t payload_len, void* user_data);
typedef tako_buf_t (*tako_cron_cb)(uint64_t ctx_id, void* user_data);
typedef tako_buf_t (*tako_tx_cb)(uint64_t tx_id, void* user_data);

void       tako_c_free(tako_buf_t buf);
void       tako_c_warmup(void);
void       tako_c_boot(void);
void       tako_c_set_queue_rate(const char* queue_name, int32_t rate_limit);
void       tako_c_register_roles(const char* roles_csv);
void       tako_c_mount_json(const char* pattern, tako_http_cb cb, void* user_data, int32_t require_auth, const char* policy_name, int32_t cache_sec);
void       tako_c_mount_json_opts(const char* pattern, tako_http_cb cb, void* user_data, const char* opts_json);
void       tako_c_mount_webhook(const char* pattern, tako_http_cb cb, void* user_data, const char* opts_json);
void       tako_c_mount_page(const char* pattern, tako_http_cb cb, void* user_data, const char* opts_json);
void       tako_c_mount_blob(const char* pattern, tako_http_cb cb, void* user_data, const char* opts_json);
void       tako_c_mount_site(const char* dir, const char* opts_json);
void       tako_c_mount_oauth(const char* providers_csv);
void       tako_c_register_worker(const char* var_name, const char* queue_name, tako_async_cb cb, void* user_data);
void       tako_c_register_cron(const char* var_name, const char* schedule, int32_t singleflight, tako_cron_cb cb, void* user_data);
int32_t    tako_c_serve(int32_t has_auth, const char* auth_providers_csv, int32_t has_bucket, int32_t has_cron, const char* site_dir, const char* site_opts_json);

tako_buf_t tako_c_req_param(uint64_t ctx_id, const char* kind, const char* name);
tako_buf_t tako_c_ctx_host(uint64_t ctx_id);
tako_buf_t tako_c_req_header(uint64_t ctx_id, const char* name);
tako_buf_t tako_c_site_prepare_set(const char* set_key, const char* base_dir, const char* overlay_json);
tako_buf_t tako_c_site_render_set(uint64_t ctx_id, const char* set_key, const char* tmpl_name, int32_t with_layout, const char* view_model_json);
tako_buf_t tako_c_ctx_user_json(uint64_t ctx_id);
int64_t    tako_c_ctx_now_unix(uint64_t ctx_id);
void       tako_c_ctx_log(uint64_t ctx_id, const char* level, const char* msg, const char* kvs_json);

void       tako_c_entity_register(const char* name, const char* id_field, const char* indexes_csv, const char* composites_json);
tako_buf_t tako_c_entity_get(uint64_t ctx_id, const char* entity_name, const char* id);
tako_buf_t tako_c_entity_put(uint64_t ctx_id, const char* entity_name, const char* id, const char* json_data, int32_t json_len);
tako_buf_t tako_c_entity_delete(uint64_t ctx_id, const char* entity_name, const char* id);
tako_buf_t tako_c_entity_query(uint64_t ctx_id, const char* entity_name, const char* query_spec_json);
tako_buf_t tako_c_entity_tx(uint64_t ctx_id, const char* entity_name, tako_tx_cb cb, void* user_data);
tako_buf_t tako_c_tx_get(uint64_t tx_id, const char* entity_name, const char* id);
tako_buf_t tako_c_tx_put(uint64_t tx_id, const char* entity_name, const char* id, const char* json_data, int32_t json_len);
tako_buf_t tako_c_tx_delete(uint64_t tx_id, const char* entity_name, const char* id);

tako_buf_t tako_c_bucket_put(uint64_t ctx_id, const char* bucket_name, const char* key, const char* data, int32_t len, const char* content_type);
tako_buf_t tako_c_bucket_get(uint64_t ctx_id, const char* bucket_name, const char* key);
tako_buf_t tako_c_bucket_delete(uint64_t ctx_id, const char* bucket_name, const char* key);
tako_buf_t tako_c_bucket_signed_url(uint64_t ctx_id, const char* bucket_name, const char* key, const char* method, const char* content_type, int32_t ttl_sec);

tako_buf_t tako_c_queue_publish(uint64_t ctx_id, const char* queue_name, const char* json_data, int32_t len, int32_t delay_sec);
tako_buf_t tako_c_topic_publish(uint64_t ctx_id, const char* topic_name, const char* json_data, int32_t len);

tako_buf_t tako_c_cache_get(uint64_t ctx_id, const char* cache_name, const char* key);
tako_buf_t tako_c_cache_set(uint64_t ctx_id, const char* cache_name, const char* key, const char* val_json, int32_t len, int32_t ttl_sec);
tako_buf_t tako_c_cache_delete(uint64_t ctx_id, const char* cache_name, const char* key);
tako_buf_t tako_c_lock_with_lease(uint64_t ctx_id, const char* lock_name, int32_t ttl_sec, tako_cron_cb cb, void* user_data);
tako_buf_t tako_c_secret_get(uint64_t ctx_id, const char* secret_name);
void       tako_c_metric_inc(uint64_t ctx_id, const char* counter_name, int64_t delta);
void       tako_c_metric_observe(uint64_t ctx_id, const char* hist_name, double val);

uint64_t   tako_c_testapp_new(void);
void       tako_c_testapp_close(uint64_t app_id);
tako_buf_t tako_c_testapp_request(uint64_t app_id, const char* method, const char* path, const char* body, int32_t body_len, const char* user_json);
tako_buf_t tako_c_testapp_drain(uint64_t app_id);
void       tako_c_testapp_set_host(uint64_t app_id, const char* host);
void       tako_c_testapp_advance_clock(uint64_t app_id, int64_t ms);
tako_buf_t tako_c_testapp_advance_cron(uint64_t app_id, const char* name);
void       tako_c_testapp_fail_next(uint64_t app_id, const char* backend, int32_t n);
void       tako_c_testapp_clear_faults(uint64_t app_id);

// Local in-memory runtime extensions (implemented in libcfire_tako_local.a)
void       tako_c_local_reset(void);
void       tako_c_local_set_secret(const char* name, const char* value);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_TAKO_ABI_H
