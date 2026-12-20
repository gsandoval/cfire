    void emit_http_ws_runtime_helpers(std::ostringstream& out) {
        out <<
R"C11HTTP(
static inline void cfire_http_str_drop(void* p) {
    cfire_owned_str_free((cfire_owned_str*)p);
}
static inline void cfire_http_str_clone(void* dst, const void* src) {
    *(cfire_owned_str*)dst = cfire_c11_str_copy_if_owned(*(const cfire_owned_str*)src);
}
static inline uint64_t cfire_http_str_hash(const void* el, void* fn_ptr, void* ctx) {
    (void)fn_ptr; (void)ctx;
    const cfire_owned_str* s = (const cfire_owned_str*)el;
    return cfire_c11_hash_bytes(s->ptr, s->len);
}
static inline bool cfire_http_str_eq(const void* a, const void* b, void* fn_ptr, void* ctx) {
    (void)fn_ptr; (void)ctx;
    return cfire_c11_str_eq(*(const cfire_owned_str*)a, *(const cfire_owned_str*)b);
}
static inline cfire_col_type_ops cfire_http_str_ops(void) {
    return (cfire_col_type_ops){
        sizeof(cfire_owned_str), _Alignof(cfire_owned_str),
        cfire_http_str_drop, cfire_http_str_clone, NULL
    };
}
static inline cfire_col_map_t cfire_http_str_map_new(void) {
    cfire_col_pred hp = { (void*)cfire_http_str_hash, { NULL, NULL, NULL } };
    cfire_col_pred eqp = { (void*)cfire_http_str_eq, { NULL, NULL, NULL } };
    return cfire_col_map_new(cfire_http_str_ops(), cfire_http_str_ops(), hp, eqp);
}
static inline void cfire_http_request_val_free(cfire_http_request_val* r) {
    if (!r) return;
    cfire_owned_str_free(&r->remote_addr);
    cfire_owned_str_free(&r->method);
    cfire_owned_str_free(&r->path);
    cfire_owned_str_free(&r->raw_query);
    cfire_owned_str_free(&r->body);
    if (r->query_params) { cfire_col_map_free(r->query_params); r->query_params = NULL; }
    if (r->headers) { cfire_col_map_free(r->headers); r->headers = NULL; }
    if (r->params) { cfire_col_map_free(r->params); r->params = NULL; }
}
static inline cfire_http_request_val cfire_http_request_val_clone(cfire_http_request_val r) {
    r.remote_addr = cfire_c11_str_copy_if_owned(r.remote_addr);
    r.method = cfire_c11_str_copy_if_owned(r.method);
    r.path = cfire_c11_str_copy_if_owned(r.path);
    r.raw_query = cfire_c11_str_copy_if_owned(r.raw_query);
    r.body = cfire_c11_str_copy_if_owned(r.body);
    r.query_params = r.query_params ? cfire_col_map_clone(r.query_params) : cfire_http_str_map_new();
    r.headers = r.headers ? cfire_col_map_clone(r.headers) : cfire_http_str_map_new();
    r.params = r.params ? cfire_col_map_clone(r.params) : cfire_http_str_map_new();
    return r;
}
static inline void cfire_http_response_val_free(cfire_http_response_val* r) {
    if (!r) return;
    cfire_owned_str_free(&r->status_text);
    cfire_owned_str_free(&r->body);
    if (r->headers) { cfire_col_map_free(r->headers); r->headers = NULL; }
}
static inline cfire_http_response_val cfire_http_response_val_clone(cfire_http_response_val r) {
    r.status_text = cfire_c11_str_copy_if_owned(r.status_text);
    r.body = cfire_c11_str_copy_if_owned(r.body);
    r.headers = r.headers ? cfire_col_map_clone(r.headers) : cfire_http_str_map_new();
    return r;
}
static inline void cfire_http_write_u32_le(uint8_t* dst, uint32_t v) {
    dst[0] = (uint8_t)(v & 0xFFu);
    dst[1] = (uint8_t)((v >> 8) & 0xFFu);
    dst[2] = (uint8_t)((v >> 16) & 0xFFu);
    dst[3] = (uint8_t)((v >> 24) & 0xFFu);
}
static inline uint32_t cfire_http_read_u32_le(const uint8_t* p, size_t total, size_t* off) {
    if (*off + 4u > total) return 0u;
    uint32_t v = (uint32_t)p[*off] |
                 ((uint32_t)p[*off + 1u] << 8) |
                 ((uint32_t)p[*off + 2u] << 16) |
                 ((uint32_t)p[*off + 3u] << 24);
    *off += 4u;
    return v;
}
static inline cfire_owned_bytes cfire_http_pack_kv(cfire_col_map_t m) {
    if (!m || cfire_col_map_length(m) <= 0) {
        return (cfire_owned_bytes){ NULL, 0u, 0u };
    }
    uint32_t cnt = 0u;
    size_t total = 4u;
    cfire_col_iter_t it1 = cfire_col_map_iter_new(m);
    const void* kp = NULL;
    const void* vp = NULL;
    while (cfire_col_iter_next_kv(it1, &kp, &vp)) {
        const cfire_owned_str* ks = (const cfire_owned_str*)kp;
        const cfire_owned_str* vs = (const cfire_owned_str*)vp;
        cnt += 1u;
        total += 8u + ks->len + vs->len;
    }
    cfire_col_iter_free(it1);
    cfire_owned_bytes b = cfire_owned_bytes_alloc(total);
    cfire_http_write_u32_le(b.ptr, cnt);
    size_t off = 4u;
    cfire_col_iter_t it2 = cfire_col_map_iter_new(m);
    while (cfire_col_iter_next_kv(it2, &kp, &vp)) {
        const cfire_owned_str* ks = (const cfire_owned_str*)kp;
        const cfire_owned_str* vs = (const cfire_owned_str*)vp;
        cfire_http_write_u32_le(b.ptr + off, (uint32_t)ks->len);
        off += 4u;
        if (ks->len > 0u && ks->ptr) { memcpy(b.ptr + off, ks->ptr, ks->len); off += ks->len; }
        cfire_http_write_u32_le(b.ptr + off, (uint32_t)vs->len);
        off += 4u;
        if (vs->len > 0u && vs->ptr) { memcpy(b.ptr + off, vs->ptr, vs->len); off += vs->len; }
    }
    cfire_col_iter_free(it2);
    return b;
}
static inline void cfire_http_unpack_kv_into(const uint8_t* ptr, size_t len, cfire_col_map_t m) {
    if (!ptr || len < 4u || !m) return;
    size_t off = 0u;
    uint32_t cnt = cfire_http_read_u32_le(ptr, len, &off);
    for (uint32_t i = 0u; i < cnt && off + 4u <= len; ++i) {
        uint32_t kl = cfire_http_read_u32_le(ptr, len, &off);
        if (off + kl > len) break;
        cfire_owned_str k = cfire_owned_str_copy((const char*)(ptr + off), kl);
        off += kl;
        if (off + 4u > len) { cfire_owned_str_free(&k); break; }
        uint32_t vl = cfire_http_read_u32_le(ptr, len, &off);
        if (off + vl > len) { cfire_owned_str_free(&k); break; }
        cfire_owned_str v = cfire_owned_str_copy((const char*)(ptr + off), vl);
        off += vl;
        cfire_owned_str prev = {0};
        if (cfire_col_map_insert_take(m, &k, &v, &prev)) cfire_owned_str_free(&prev);
    }
}
static inline cfire_http_request_val cfire_http_unpack_req_wire(const cfire_http_req_wire* rw) {
    cfire_http_request_val out;
    out.remote_addr = cfire_c11_str_copy_if_owned(rw->remote_addr);
    out.method = cfire_c11_str_copy_if_owned(rw->method);
    out.path = cfire_c11_str_copy_if_owned(rw->path);
    out.raw_query = cfire_c11_str_copy_if_owned(rw->raw_query);
    out.body = cfire_c11_str_copy_if_owned(rw->body);
    out.query_params = cfire_http_str_map_new();
    out.headers = cfire_http_str_map_new();
    out.params = cfire_http_str_map_new();
    cfire_http_unpack_kv_into(rw->packed_query_params.ptr, rw->packed_query_params.len, out.query_params);
    cfire_http_unpack_kv_into(rw->packed_headers.ptr, rw->packed_headers.len, out.headers);
    cfire_http_unpack_kv_into(rw->packed_params.ptr, rw->packed_params.len, out.params);
    return out;
}
static inline cfire_http_request_val cfire_http_unpack_req_wire_take(cfire_http_req_wire* rw) {
    cfire_http_request_val out = cfire_http_unpack_req_wire(rw);
    cfire_http_req_wire_free(rw);
    return out;
}
static inline void cfire_http_pack_req_val(const cfire_http_request_val* r, cfire_http_req_wire* out) {
    memset(out, 0, sizeof(*out));
    out->method = cfire_c11_str_copy_if_owned(r->method);
    out->path = cfire_c11_str_copy_if_owned(r->path);
    out->raw_query = cfire_c11_str_copy_if_owned(r->raw_query);
    out->body = cfire_c11_str_copy_if_owned(r->body);
    out->remote_addr = cfire_c11_str_copy_if_owned(r->remote_addr);
    out->packed_headers = cfire_http_pack_kv(r->headers);
    out->packed_query_params = cfire_http_pack_kv(r->query_params);
    out->packed_params = cfire_http_pack_kv(r->params);
}
static inline cfire_http_response_val cfire_http_unpack_resp_wire_take(cfire_http_resp_wire* rw) {
    cfire_http_response_val out;
    out.status = rw->status_code;
    out.status_code = rw->status_code;
    out.status_text = cfire_c11_str_copy_if_owned(rw->status_text);
    out.headers = cfire_http_str_map_new();
    cfire_http_unpack_kv_into(rw->packed_headers.ptr, rw->packed_headers.len, out.headers);
    out.body = cfire_c11_str_copy_if_owned(rw->body);
    cfire_http_resp_wire_free(rw);
    return out;
}
static inline void cfire_http_pack_resp_val(const cfire_http_response_val* r, cfire_http_resp_wire* out) {
    memset(out, 0, sizeof(*out));
    int code = (r->status_code != 200) ? r->status_code : r->status;
    out->status_code = code;
    if (r->status_text.ptr && r->status_text.len > 0u) {
        out->status_text = cfire_c11_str_copy_if_owned(r->status_text);
    } else {
        cfire_http_status_text(code, &out->status_text);
    }
    out->body = cfire_c11_str_copy_if_owned(r->body);
    out->packed_headers = cfire_http_pack_kv(r->headers);
}
static inline bool cfire_http_str_eq_ci(cfire_owned_str a, cfire_owned_str b) {
    if (a.len != b.len) return false;
    for (size_t i = 0u; i < a.len; ++i) {
        unsigned char ca = (unsigned char)a.ptr[i];
        unsigned char cb = (unsigned char)b.ptr[i];
        if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb + ('a' - 'A'));
        if (ca != cb) return false;
    }
    return true;
}
static inline cfire_owned_str cfire_http_header_lookup(cfire_col_map_t headers, cfire_str_view key, cfire_str_view fallback) {
    if (headers && key.ptr && key.len > 0u) {
        cfire_owned_str ks = { (char*)key.ptr, key.len, 0u };
        cfire_owned_str val = {0};
        if (cfire_col_map_get_clone(headers, &ks, &val)) return val;
        cfire_owned_str lk = cfire_c11_str_to_lower(ks);
        bool ok = cfire_col_map_get_clone(headers, &lk, &val);
        cfire_owned_str_free(&lk);
        if (ok) return val;
        cfire_col_iter_t it = cfire_col_map_iter_new(headers);
        const void* kp = NULL;
        const void* vp = NULL;
        while (cfire_col_iter_next_kv(it, &kp, &vp)) {
            if (cfire_http_str_eq_ci(*(const cfire_owned_str*)kp, ks)) {
                cfire_owned_str res = cfire_c11_str_copy_if_owned(*(const cfire_owned_str*)vp);
                cfire_col_iter_free(it);
                return res;
            }
        }
        cfire_col_iter_free(it);
    }
    return cfire_owned_str_copy(fallback.ptr ? fallback.ptr : "", fallback.len);
}
static inline cfire_owned_str cfire_http_map_lookup_or(cfire_col_map_t m, cfire_str_view key, cfire_str_view fallback) {
    if (m && key.ptr) {
        cfire_owned_str ks = { (char*)key.ptr, key.len, 0u };
        cfire_owned_str val = {0};
        if (cfire_col_map_get_clone(m, &ks, &val)) return val;
    }
    return cfire_owned_str_copy(fallback.ptr ? fallback.ptr : "", fallback.len);
}
static inline cfire_http_server_limits cfire_http_pack_server_limits(cfire_http_server_limits_val v) {
    cfire_http_server_limits out;
    out.header_timeout_ms = v.header_timeout_ms;
    out.body_timeout_ms = v.body_timeout_ms;
    out.keepalive_timeout_ms = v.keepalive_timeout_ms;
    out.max_header_bytes = 65536u;
    out.max_body_bytes = v.max_body_bytes;
    out.workers = v.workers;
    out.max_connections = v.max_connections;
    out.max_pending = v.max_pending;
    out.max_requests_per_conn = v.max_requests_per_conn;
    out.max_websockets = v.max_websockets;
    return out;
}
static inline cfire_ws_server_limits cfire_http_pack_ws_limits(cfire_ws_server_limits_val v) {
    cfire_ws_server_limits out;
    out.header_timeout_ms = v.header_timeout_ms;
    out.max_header_bytes = 65536u;
    out.max_frame_size = v.max_frame_size;
    out.max_websockets = v.max_websockets;
    return out;
}
static inline cfire_http_response_val cfire_http_make_response(int32_t code, cfire_str_view ctype, cfire_str_view body) {
    cfire_http_response_val r;
    r.status = code;
    r.status_code = code;
    cfire_http_status_text(code, &r.status_text);
    r.headers = cfire_http_str_map_new();
    if (ctype.ptr && ctype.len > 0u) {
        cfire_owned_str hk = cfire_owned_str_copy("content-type", 12u);
        cfire_owned_str hv = cfire_owned_str_copy(ctype.ptr, ctype.len);
        cfire_owned_str prev = {0};
        if (cfire_col_map_insert_take(r.headers, &hk, &hv, &prev)) cfire_owned_str_free(&prev);
    }
    r.body = cfire_owned_str_copy(body.ptr ? body.ptr : "", body.len);
    return r;
}
static inline cfire_http_response_val cfire_http_make_redirect(cfire_str_view loc, int32_t code) {
    cfire_http_response_val r = cfire_http_make_response(code, (cfire_str_view){ "text/plain; charset=utf-8", 25u }, (cfire_str_view){ "", 0u });
    cfire_owned_str hk = cfire_owned_str_copy("location", 8u);
    cfire_owned_str hv = cfire_owned_str_copy(loc.ptr ? loc.ptr : "", loc.len);
    cfire_owned_str prev = {0};
    if (cfire_col_map_insert_take(r.headers, &hk, &hv, &prev)) cfire_owned_str_free(&prev);
    return r;
}
static inline void cfire_http_resp_set_header(cfire_http_response_val* r, cfire_str_view k, cfire_str_view v) {
    if (!r) return;
    if (!r->headers) r->headers = cfire_http_str_map_new();
    cfire_owned_str ks = { (char*)(k.ptr ? k.ptr : ""), k.len, 0u };
    cfire_owned_str hk = cfire_c11_str_to_lower(ks);
    cfire_owned_str hv = cfire_owned_str_copy(v.ptr ? v.ptr : "", v.len);
    cfire_owned_str prev = {0};
    if (cfire_col_map_insert_take(r->headers, &hk, &hv, &prev)) cfire_owned_str_free(&prev);
}
static inline void cfire_http_route_tramp_fn(void (*fn_ptr)(void*), void* ctx, const cfire_http_req_wire* req, cfire_http_resp_wire* out_resp) {
    cfire_http_request_val rv = cfire_http_unpack_req_wire(req);
    cfire_http_response_val resp = ((cfire_http_response_val (*)(void*, cfire_http_request_val))fn_ptr)(ctx, rv);
    cfire_http_request_val_free(&rv);
    cfire_http_pack_resp_val(&resp, out_resp);
    cfire_http_response_val_free(&resp);
}
static inline void cfire_http_ws_tramp_fn(void (*fn_ptr)(void*), void* ctx, const cfire_http_req_wire* req, cfire_ws_conn_t ws) {
    cfire_http_request_val rv = req ? cfire_http_unpack_req_wire(req) : (cfire_http_request_val){0};
    cfire_ws_conn_t ws_local = ws;
    ((void (*)(void*, cfire_http_request_val, cfire_ws_conn_t*))fn_ptr)(ctx, rv, &ws_local);
    cfire_http_request_val_free(&rv);
}
static inline void cfire_ws_session_tramp_fn(void (*fn_ptr)(void*), void* ctx, const cfire_http_req_wire* req, cfire_ws_conn_t ws) {
    (void)req;
    cfire_ws_conn_t ws_local = ws;
    ((void (*)(void*, cfire_ws_conn_t*))fn_ptr)(ctx, &ws_local);
}
static inline int cfire_http_sse_cb_tramp(void* user_ctx, const char* ev_p, size_t ev_l, const char* id_p, size_t id_l, const char* da_p, size_t da_l) {
    const cfire_closure_void* cl = (const cfire_closure_void*)user_ctx;
    if (!cl || !cl->fn) return 1;
    cfire_http_sse_event_val ev;
    ev.event = cfire_owned_str_copy(ev_p ? ev_p : "", ev_l);
    ev.id = cfire_owned_str_copy(id_p ? id_p : "", id_l);
    ev.data = cfire_owned_str_copy(da_p ? da_p : "", da_l);
    bool keep = ((bool (*)(void*, cfire_http_sse_event_val))cl->fn)(cl->ctx, ev);
    cfire_owned_str_free(&ev.event);
    cfire_owned_str_free(&ev.id);
    cfire_owned_str_free(&ev.data);
    return keep ? 1 : 0;
}
)C11HTTP";
    }

    void emit_webui_runtime_helpers(std::ostringstream& out) {
        out <<
R"C11WEBUI(
static inline void* cfire_webui_closure_box_alloc(cfire_closure_void cl) {
    cfire_closure_void* box = (cfire_closure_void*)cfire_alloc(sizeof(cfire_closure_void), _Alignof(cfire_closure_void));
    if (!box) cfire_c11_panic_at("out of memory in webui closure box", "", 0);
    *box = cl;
    return box;
}
static inline void cfire_webui_closure_box_drop(void* p) {
    if (!p) return;
    cfire_closure_void* box = (cfire_closure_void*)p;
    if (box->drop) box->drop(box->ctx);
    cfire_free(box, sizeof(cfire_closure_void), _Alignof(cfire_closure_void));
}
static inline cfire_owned_vec cfire_webui_take_str_list(cfire_owned_str* items, size_t count) {
    if (!items || count == 0u) {
        if (items) cfire_webui_free_str_list(items, count);
        return (cfire_owned_vec){ NULL, 0u, 0u };
    }
    cfire_owned_vec vec = cfire_c11_vec_alloc_exact(sizeof(cfire_owned_str), _Alignof(cfire_owned_str), count, count);
    cfire_owned_str* dst = (cfire_owned_str*)vec.ptr;
    for (size_t i = 0u; i < count; ++i) {
        dst[i] = items[i];
        items[i] = (cfire_owned_str){ NULL, 0u, 0u };
    }
    cfire_webui_free_str_list(items, count);
    return vec;
}
static inline void cfire_webui_free_clipboard_set(cfire_str_view text, bool concealed, int64_t clear_after_ms) {
    cfire_webui_app_t tmp = cfire_webui_app_new((cfire_str_view){ "cfire WebUI", 11u }, 960, 640);
    cfire_webui_clipboard_set(tmp, text, concealed, clear_after_ms);
    cfire_webui_app_release(tmp);
}
static inline cfire_owned_str cfire_webui_free_clipboard_get(void) {
    cfire_webui_app_t tmp = cfire_webui_app_new((cfire_str_view){ "cfire WebUI", 11u }, 960, 640);
    cfire_owned_str res = cfire_webui_clipboard_get(tmp);
    cfire_webui_app_release(tmp);
    return res;
}
static inline cfire_owned_vec cfire_webui_free_monospace_fonts(void) {
    cfire_webui_app_t tmp = cfire_webui_app_new((cfire_str_view){ "cfire WebUI", 11u }, 960, 640);
    cfire_owned_str* items = NULL;
    size_t count = 0u;
    cfire_webui_monospace_fonts(tmp, &items, &count);
    cfire_webui_app_release(tmp);
    return cfire_webui_take_str_list(items, count);
}
)C11WEBUI";
    }

    void emit_ai_runtime_helpers(std::ostringstream& out) {
        out <<
R"C11AI(
typedef struct cfire_ai_attachment_val {
    cfire_owned_str filename;
    cfire_owned_str mime_type;
    cfire_owned_str extracted_text;
    cfire_owned_vec data;
} cfire_ai_attachment_val;

typedef struct cfire_ai_tool_call_val {
    cfire_owned_str id;
    cfire_owned_str name;
    cfire_owned_str arguments_json;
} cfire_ai_tool_call_val;

typedef struct cfire_ai_message_val {
    cfire_owned_str role;
    cfire_owned_str content;
    cfire_owned_vec attachments;
    cfire_owned_vec tool_calls;
    cfire_owned_str tool_call_id;
    cfire_owned_str tool_name;
    bool            is_error;
} cfire_ai_message_val;

typedef struct cfire_ai_tool_val {
    cfire_owned_str name;
    cfire_owned_str description;
    cfire_owned_str schema_json;
    cfire_owned_str parameters_schema;
} cfire_ai_tool_val;

typedef struct cfire_ai_chat_response_val {
    cfire_owned_str text;
    cfire_owned_str model;
    cfire_owned_vec tool_calls;
    int64_t         input_tokens;
    int64_t         output_tokens;
} cfire_ai_chat_response_val;

typedef struct cfire_ai_doc_section_val {
    int32_t         index;
    cfire_owned_str title;
    cfire_owned_str text;
} cfire_ai_doc_section_val;

typedef struct cfire_ai_document_val {
    cfire_owned_str path;
    cfire_owned_str mime_type;
    cfire_owned_str format;
    cfire_owned_str text;
    cfire_owned_vec sections;
} cfire_ai_document_val;

typedef struct cfire_ai_zip_entry_val {
    cfire_owned_str name;
    cfire_owned_str content;
} cfire_ai_zip_entry_val;

static inline void cfire_ai_attachment_val_free(cfire_ai_attachment_val* a) {
    if (!a) return;
    cfire_owned_str_free(&a->filename);
    cfire_owned_str_free(&a->mime_type);
    cfire_owned_str_free(&a->extracted_text);
    cfire_c11_vec_free_elems(&a->data, 1u, 1u);
}
static inline cfire_ai_attachment_val cfire_ai_attachment_val_clone(cfire_ai_attachment_val a) {
    a.filename = cfire_c11_str_copy_if_owned(a.filename);
    a.mime_type = cfire_c11_str_copy_if_owned(a.mime_type);
    a.extracted_text = cfire_c11_str_copy_if_owned(a.extracted_text);
    a.data = cfire_c11_vec_clone(a.data, 1u, 1u);
    return a;
}

static inline void cfire_ai_tool_call_val_free(cfire_ai_tool_call_val* tc) {
    if (!tc) return;
    cfire_owned_str_free(&tc->id);
    cfire_owned_str_free(&tc->name);
    cfire_owned_str_free(&tc->arguments_json);
}
static inline cfire_ai_tool_call_val cfire_ai_tool_call_val_clone(cfire_ai_tool_call_val tc) {
    tc.id = cfire_c11_str_copy_if_owned(tc.id);
    tc.name = cfire_c11_str_copy_if_owned(tc.name);
    tc.arguments_json = cfire_c11_str_copy_if_owned(tc.arguments_json);
    return tc;
}

static inline void cfire_ai_message_val_free(cfire_ai_message_val* m) {
    if (!m) return;
    cfire_owned_str_free(&m->role);
    cfire_owned_str_free(&m->content);
    if (m->attachments.ptr && m->attachments.cap > 0u) {
        cfire_ai_attachment_val* arr = (cfire_ai_attachment_val*)m->attachments.ptr;
        for (size_t i = 0u; i < m->attachments.len; ++i) cfire_ai_attachment_val_free(&arr[i]);
        cfire_c11_vec_free_elems(&m->attachments, sizeof(cfire_ai_attachment_val), _Alignof(cfire_ai_attachment_val));
    } else {
        m->attachments = (cfire_owned_vec){ NULL, 0u, 0u };
    }
    if (m->tool_calls.ptr && m->tool_calls.cap > 0u) {
        cfire_ai_tool_call_val* arr = (cfire_ai_tool_call_val*)m->tool_calls.ptr;
        for (size_t i = 0u; i < m->tool_calls.len; ++i) cfire_ai_tool_call_val_free(&arr[i]);
        cfire_c11_vec_free_elems(&m->tool_calls, sizeof(cfire_ai_tool_call_val), _Alignof(cfire_ai_tool_call_val));
    } else {
        m->tool_calls = (cfire_owned_vec){ NULL, 0u, 0u };
    }
    cfire_owned_str_free(&m->tool_call_id);
    cfire_owned_str_free(&m->tool_name);
}
static inline cfire_ai_message_val cfire_ai_message_val_clone(cfire_ai_message_val m) {
    m.role = cfire_c11_str_copy_if_owned(m.role);
    m.content = cfire_c11_str_copy_if_owned(m.content);
    if (m.attachments.len > 0u && m.attachments.ptr) {
        cfire_owned_vec nv = cfire_c11_vec_alloc_exact(sizeof(cfire_ai_attachment_val), _Alignof(cfire_ai_attachment_val), m.attachments.len, m.attachments.len);
        const cfire_ai_attachment_val* src = (const cfire_ai_attachment_val*)m.attachments.ptr;
        cfire_ai_attachment_val* dst = (cfire_ai_attachment_val*)nv.ptr;
        for (size_t i = 0u; i < m.attachments.len; ++i) dst[i] = cfire_ai_attachment_val_clone(src[i]);
        m.attachments = nv;
    } else {
        m.attachments = (cfire_owned_vec){ NULL, 0u, 0u };
    }
    if (m.tool_calls.len > 0u && m.tool_calls.ptr) {
        cfire_owned_vec nv = cfire_c11_vec_alloc_exact(sizeof(cfire_ai_tool_call_val), _Alignof(cfire_ai_tool_call_val), m.tool_calls.len, m.tool_calls.len);
        const cfire_ai_tool_call_val* src = (const cfire_ai_tool_call_val*)m.tool_calls.ptr;
        cfire_ai_tool_call_val* dst = (cfire_ai_tool_call_val*)nv.ptr;
        for (size_t i = 0u; i < m.tool_calls.len; ++i) dst[i] = cfire_ai_tool_call_val_clone(src[i]);
        m.tool_calls = nv;
    } else {
        m.tool_calls = (cfire_owned_vec){ NULL, 0u, 0u };
    }
    m.tool_call_id = cfire_c11_str_copy_if_owned(m.tool_call_id);
    m.tool_name = cfire_c11_str_copy_if_owned(m.tool_name);
    return m;
}

static inline void cfire_ai_tool_val_free(cfire_ai_tool_val* t) {
    if (!t) return;
    cfire_owned_str_free(&t->name);
    cfire_owned_str_free(&t->description);
    cfire_owned_str_free(&t->schema_json);
    cfire_owned_str_free(&t->parameters_schema);
}
static inline cfire_ai_tool_val cfire_ai_tool_val_clone(cfire_ai_tool_val t) {
    t.name = cfire_c11_str_copy_if_owned(t.name);
    t.description = cfire_c11_str_copy_if_owned(t.description);
    t.schema_json = cfire_c11_str_copy_if_owned(t.schema_json);
    t.parameters_schema = cfire_c11_str_copy_if_owned(t.parameters_schema);
    return t;
}

static inline void cfire_ai_chat_response_val_free(cfire_ai_chat_response_val* r) {
    if (!r) return;
    cfire_owned_str_free(&r->text);
    cfire_owned_str_free(&r->model);
    if (r->tool_calls.ptr && r->tool_calls.cap > 0u) {
        cfire_ai_tool_call_val* arr = (cfire_ai_tool_call_val*)r->tool_calls.ptr;
        for (size_t i = 0u; i < r->tool_calls.len; ++i) cfire_ai_tool_call_val_free(&arr[i]);
        cfire_c11_vec_free_elems(&r->tool_calls, sizeof(cfire_ai_tool_call_val), _Alignof(cfire_ai_tool_call_val));
    } else {
        r->tool_calls = (cfire_owned_vec){ NULL, 0u, 0u };
    }
}
static inline cfire_ai_chat_response_val cfire_ai_chat_response_val_clone(cfire_ai_chat_response_val r) {
    r.text = cfire_c11_str_copy_if_owned(r.text);
    r.model = cfire_c11_str_copy_if_owned(r.model);
    if (r.tool_calls.len > 0u && r.tool_calls.ptr) {
        cfire_owned_vec nv = cfire_c11_vec_alloc_exact(sizeof(cfire_ai_tool_call_val), _Alignof(cfire_ai_tool_call_val), r.tool_calls.len, r.tool_calls.len);
        const cfire_ai_tool_call_val* src = (const cfire_ai_tool_call_val*)r.tool_calls.ptr;
        cfire_ai_tool_call_val* dst = (cfire_ai_tool_call_val*)nv.ptr;
        for (size_t i = 0u; i < r.tool_calls.len; ++i) dst[i] = cfire_ai_tool_call_val_clone(src[i]);
        r.tool_calls = nv;
    } else {
        r.tool_calls = (cfire_owned_vec){ NULL, 0u, 0u };
    }
    return r;
}

static inline void cfire_ai_doc_section_val_free(cfire_ai_doc_section_val* s) {
    if (!s) return;
    cfire_owned_str_free(&s->title);
    cfire_owned_str_free(&s->text);
}
static inline cfire_ai_doc_section_val cfire_ai_doc_section_val_clone(cfire_ai_doc_section_val s) {
    s.title = cfire_c11_str_copy_if_owned(s.title);
    s.text = cfire_c11_str_copy_if_owned(s.text);
    return s;
}

static inline void cfire_ai_document_val_free(cfire_ai_document_val* d) {
    if (!d) return;
    cfire_owned_str_free(&d->path);
    cfire_owned_str_free(&d->mime_type);
    cfire_owned_str_free(&d->format);
    cfire_owned_str_free(&d->text);
    if (d->sections.ptr && d->sections.cap > 0u) {
        cfire_ai_doc_section_val* arr = (cfire_ai_doc_section_val*)d->sections.ptr;
        for (size_t i = 0u; i < d->sections.len; ++i) cfire_ai_doc_section_val_free(&arr[i]);
        cfire_c11_vec_free_elems(&d->sections, sizeof(cfire_ai_doc_section_val), _Alignof(cfire_ai_doc_section_val));
    } else {
        d->sections = (cfire_owned_vec){ NULL, 0u, 0u };
    }
}
static inline cfire_ai_document_val cfire_ai_document_val_clone(cfire_ai_document_val d) {
    d.path = cfire_c11_str_copy_if_owned(d.path);
    d.mime_type = cfire_c11_str_copy_if_owned(d.mime_type);
    d.format = cfire_c11_str_copy_if_owned(d.format);
    d.text = cfire_c11_str_copy_if_owned(d.text);
    if (d.sections.len > 0u && d.sections.ptr) {
        cfire_owned_vec nv = cfire_c11_vec_alloc_exact(sizeof(cfire_ai_doc_section_val), _Alignof(cfire_ai_doc_section_val), d.sections.len, d.sections.len);
        const cfire_ai_doc_section_val* src = (const cfire_ai_doc_section_val*)d.sections.ptr;
        cfire_ai_doc_section_val* dst = (cfire_ai_doc_section_val*)nv.ptr;
        for (size_t i = 0u; i < d.sections.len; ++i) dst[i] = cfire_ai_doc_section_val_clone(src[i]);
        d.sections = nv;
    } else {
        d.sections = (cfire_owned_vec){ NULL, 0u, 0u };
    }
    return d;
}

static inline void cfire_ai_zip_entry_val_free(cfire_ai_zip_entry_val* z) {
    if (!z) return;
    cfire_owned_str_free(&z->name);
    cfire_owned_str_free(&z->content);
}
static inline cfire_ai_zip_entry_val cfire_ai_zip_entry_val_clone(cfire_ai_zip_entry_val z) {
    z.name = cfire_c11_str_copy_if_owned(z.name);
    z.content = cfire_c11_str_copy_if_owned(z.content);
    return z;
}

typedef struct cfire_ai_closure_box {
    size_t             refs;
    cfire_closure_void cl;
} cfire_ai_closure_box;

static inline cfire_ai_closure_box* cfire_ai_closure_box_alloc(cfire_closure_void cl) {
    cfire_ai_closure_box* b = (cfire_ai_closure_box*)cfire_alloc(sizeof(cfire_ai_closure_box), _Alignof(cfire_ai_closure_box));
    if (!b) cfire_c11_panic_at("out of memory in ai closure box", "", 0);
    b->refs = 1u;
    b->cl = cl;
    return b;
}
static inline void cfire_ai_closure_box_retain(cfire_ai_closure_box* b) {
    if (b) ++b->refs;
}
static inline void cfire_ai_closure_box_release(cfire_ai_closure_box* b) {
    if (!b) return;
    if (--b->refs == 0u) {
        if (b->cl.drop && b->cl.ctx) b->cl.drop(b->cl.ctx);
        cfire_free(b, sizeof(cfire_ai_closure_box), _Alignof(cfire_ai_closure_box));
    }
}

typedef bool (*cfire_ai_mock_tramp_fn)(
    void* ctx,
    cfire_owned_vec messages,
    cfire_owned_vec tools,
    cfire_ai_chat_response_val* out_resp,
    cfire_error* out_err
);

typedef struct cfire_ai_mock_box {
    size_t                 refs;
    cfire_ai_mock_tramp_fn tramp;
    cfire_ai_closure_box*  closure;
    cfire_owned_vec        seq;
    size_t                 idx;
} cfire_ai_mock_box;

static inline cfire_ai_mock_box* cfire_ai_mock_handler_new(cfire_ai_mock_tramp_fn tramp, cfire_closure_void cl) {
    cfire_ai_mock_box* m = (cfire_ai_mock_box*)cfire_alloc(sizeof(cfire_ai_mock_box), _Alignof(cfire_ai_mock_box));
    if (!m) cfire_c11_panic_at("out of memory in ai mock", "", 0);
    m->refs = 1u;
    m->tramp = tramp;
    m->closure = cfire_ai_closure_box_alloc(cl);
    m->seq = (cfire_owned_vec){ NULL, 0u, 0u };
    m->idx = 0u;
    return m;
}
static inline cfire_ai_mock_box* cfire_ai_mock_sequence_new(cfire_owned_vec seq) {
    cfire_ai_mock_box* m = (cfire_ai_mock_box*)cfire_alloc(sizeof(cfire_ai_mock_box), _Alignof(cfire_ai_mock_box));
    if (!m) cfire_c11_panic_at("out of memory in ai mock_sequence", "", 0);
    m->refs = 1u;
    m->tramp = NULL;
    m->closure = NULL;
    m->idx = 0u;
    if (seq.len > 0u && seq.ptr) {
        m->seq = cfire_c11_vec_alloc_exact(sizeof(cfire_ai_chat_response_val), _Alignof(cfire_ai_chat_response_val), seq.len, seq.len);
        const cfire_ai_chat_response_val* src = (const cfire_ai_chat_response_val*)seq.ptr;
        cfire_ai_chat_response_val* dst = (cfire_ai_chat_response_val*)m->seq.ptr;
        for (size_t i = 0u; i < seq.len; ++i) dst[i] = cfire_ai_chat_response_val_clone(src[i]);
    } else {
        m->seq = (cfire_owned_vec){ NULL, 0u, 0u };
    }
    return m;
}
static inline void cfire_ai_mock_box_retain(cfire_ai_mock_box* m) { if (m) ++m->refs; }
static inline void cfire_ai_mock_box_release(cfire_ai_mock_box* m) {
    if (!m) return;
    if (--m->refs == 0u) {
        cfire_ai_closure_box_release(m->closure);
        if (m->seq.ptr && m->seq.cap > 0u) {
            cfire_ai_chat_response_val* arr = (cfire_ai_chat_response_val*)m->seq.ptr;
            for (size_t i = 0u; i < m->seq.len; ++i) cfire_ai_chat_response_val_free(&arr[i]);
            cfire_c11_vec_free_elems(&m->seq, sizeof(cfire_ai_chat_response_val), _Alignof(cfire_ai_chat_response_val));
        }
        cfire_free(m, sizeof(cfire_ai_mock_box), _Alignof(cfire_ai_mock_box));
    }
}

typedef struct cfire_ai_client_s {
    int32_t            provider;
    cfire_owned_str    api_key;
    cfire_owned_str    base_url;
    cfire_owned_str    default_model;
    cfire_ai_mock_box* mock;
} cfire_ai_client_s;
typedef cfire_ai_client_s* cfire_ai_client_t;

static inline cfire_ai_client_t cfire_ai_client_new(
    int32_t provider,
    cfire_owned_str api_key,
    cfire_str_view base_url,
    cfire_str_view default_model,
    cfire_ai_mock_box* mock
) {
    cfire_ai_client_t c = (cfire_ai_client_t)cfire_alloc(sizeof(cfire_ai_client_s), _Alignof(cfire_ai_client_s));
    if (!c) cfire_c11_panic_at("out of memory in ai Client", "", 0);
    c->provider = provider;
    c->api_key = cfire_c11_str_copy_if_owned(api_key);
    cfire_owned_str_free(&api_key);
    c->base_url = cfire_owned_str_copy(base_url.ptr ? base_url.ptr : "", base_url.len);
    c->default_model = cfire_owned_str_copy(default_model.ptr ? default_model.ptr : "", default_model.len);
    c->mock = mock;
    return c;
}
static inline cfire_ai_client_t cfire_ai_client_new_trimmed_url(
    int32_t provider,
    cfire_str_view api_key,
    cfire_str_view base_url,
    cfire_str_view model
) {
    while (base_url.len > 0u && base_url.ptr[base_url.len - 1u] == '/') --base_url.len;
    cfire_owned_str k = cfire_owned_str_copy(api_key.ptr ? api_key.ptr : "", api_key.len);
    return cfire_ai_client_new(provider, k, base_url, model, NULL);
}
static inline cfire_ai_client_t cfire_ai_client_new_env_key(
    int32_t provider,
    cfire_str_view api_key,
    const char* env_name,
    const char* base_url_lit,
    cfire_str_view model
) {
    cfire_owned_str k = (api_key.len == 0u)
        ? cfire_ai_getenv((cfire_str_view){ env_name, strlen(env_name) })
        : cfire_owned_str_copy(api_key.ptr, api_key.len);
    return cfire_ai_client_new(provider, k, (cfire_str_view){ base_url_lit, strlen(base_url_lit) }, model, NULL);
}
static inline cfire_ai_client_t cfire_ai_client_clone(cfire_ai_client_t src) {
    if (!src) return NULL;
    cfire_ai_client_t c = (cfire_ai_client_t)cfire_alloc(sizeof(cfire_ai_client_s), _Alignof(cfire_ai_client_s));
    if (!c) cfire_c11_panic_at("out of memory in ai Client clone", "", 0);
    c->provider = src->provider;
    c->api_key = cfire_c11_str_copy_if_owned(src->api_key);
    c->base_url = cfire_c11_str_copy_if_owned(src->base_url);
    c->default_model = cfire_c11_str_copy_if_owned(src->default_model);
    c->mock = src->mock;
    cfire_ai_mock_box_retain(c->mock);
    return c;
}
static inline void cfire_ai_client_release(cfire_ai_client_t c) {
    if (!c) return;
    cfire_owned_str_free(&c->api_key);
    cfire_owned_str_free(&c->base_url);
    cfire_owned_str_free(&c->default_model);
    cfire_ai_mock_box_release(c->mock);
    cfire_free(c, sizeof(cfire_ai_client_s), _Alignof(cfire_ai_client_s));
}
static inline void cfire_ai_client_set_model(cfire_ai_client_t c, cfire_str_view m) {
    if (!c) return;
    cfire_owned_str_free(&c->default_model);
    c->default_model = cfire_owned_str_copy(m.ptr ? m.ptr : "", m.len);
}
static inline cfire_owned_str cfire_ai_client_model_str(cfire_ai_client_t c) {
    if (!c) return cfire_c11_str_lit("local", 5u);
    return cfire_c11_str_copy_if_owned(c->default_model);
}

static inline cfire_ai_attachment_val cfire_ai_unpack_att(cfire_ai_attachment raw) {
    cfire_ai_attachment_val a;
    a.filename = cfire_c11_str_copy_if_owned((cfire_owned_str){ raw.filename.ptr, raw.filename.len, raw.filename.cap });
    a.mime_type = cfire_c11_str_copy_if_owned((cfire_owned_str){ raw.mime_type.ptr, raw.mime_type.len, raw.mime_type.cap });
    a.extracted_text = cfire_c11_str_copy_if_owned((cfire_owned_str){ raw.extracted_text.ptr, raw.extracted_text.len, raw.extracted_text.cap });
    if (raw.data.len > 0u && raw.data.ptr) {
        a.data = cfire_c11_vec_alloc_exact(1u, 1u, raw.data.len, raw.data.len);
        memcpy(a.data.ptr, raw.data.ptr, raw.data.len);
    } else {
        a.data = (cfire_owned_vec){ NULL, 0u, 0u };
    }
    cfire_ai_attachment_free(&raw);
    return a;
}

static inline cfire_ai_document_val cfire_ai_unpack_doc(cfire_ai_document raw) {
    cfire_ai_document_val d;
    d.path = cfire_c11_str_copy_if_owned((cfire_owned_str){ raw.path.ptr, raw.path.len, raw.path.cap });
    d.mime_type = cfire_c11_str_copy_if_owned((cfire_owned_str){ raw.mime_type.ptr, raw.mime_type.len, raw.mime_type.cap });
    d.format = cfire_c11_str_copy_if_owned((cfire_owned_str){ raw.format.ptr, raw.format.len, raw.format.cap });
    d.text = cfire_c11_str_copy_if_owned((cfire_owned_str){ raw.text.ptr, raw.text.len, raw.text.cap });
    if (raw.section_count > 0u && raw.sections) {
        d.sections = cfire_c11_vec_alloc_exact(sizeof(cfire_ai_doc_section_val), _Alignof(cfire_ai_doc_section_val), raw.section_count, raw.section_count);
        cfire_ai_doc_section_val* arr = (cfire_ai_doc_section_val*)d.sections.ptr;
        for (size_t i = 0u; i < raw.section_count; ++i) {
            arr[i].index = raw.sections[i].index;
            arr[i].title = cfire_owned_str_copy(raw.sections[i].title.ptr ? raw.sections[i].title.ptr : "", raw.sections[i].title.len);
            arr[i].text = cfire_owned_str_copy(raw.sections[i].text.ptr ? raw.sections[i].text.ptr : "", raw.sections[i].text.len);
        }
    } else {
        d.sections = (cfire_owned_vec){ NULL, 0u, 0u };
    }
    cfire_ai_document_free(&raw);
    return d;
}

static inline cfire_owned_vec cfire_ai_take_float_vec(float* raw, size_t len) {
    cfire_owned_vec out = { NULL, 0u, 0u };
    if (raw && len > 0u) {
        out = cfire_c11_vec_alloc_exact(sizeof(float), _Alignof(float), len, len);
        memcpy(out.ptr, raw, len * sizeof(float));
    }
    cfire_ai_free_float_vec(raw, len);
    return out;
}

static inline cfire_owned_vec cfire_ai_chunk_text_val(cfire_str_view text, int32_t max_chars, int32_t overlap) {
    cfire_owned_str* items = NULL;
    size_t count = 0u;
    cfire_ai_chunk_text(text, max_chars, overlap, &items, &count);
    cfire_owned_vec out = { NULL, 0u, 0u };
    if (items && count > 0u) {
        out = cfire_c11_vec_alloc_exact(sizeof(cfire_owned_str), _Alignof(cfire_owned_str), count, count);
        cfire_owned_str* dst = (cfire_owned_str*)out.ptr;
        for (size_t i = 0u; i < count; ++i) {
            dst[i] = cfire_owned_str_copy(items[i].ptr ? items[i].ptr : "", items[i].len);
        }
    }
    cfire_ai_free_str_array(items, count);
    return out;
}

static inline cfire_owned_vec cfire_ai_chunk_document_val(cfire_ai_document_val doc, int32_t max_chars, int32_t overlap) {
    cfire_owned_vec out = { NULL, 0u, 0u };
    if (doc.sections.len == 0u || !doc.sections.ptr) {
        cfire_owned_vec pieces = cfire_ai_chunk_text_val(cfire_c11_str_view_of(doc.text), max_chars, overlap);
        if (pieces.len > 0u && pieces.ptr) {
            out = cfire_c11_vec_alloc_exact(sizeof(cfire_ai_doc_section_val), _Alignof(cfire_ai_doc_section_val), pieces.len, pieces.len);
            cfire_owned_str* ps = (cfire_owned_str*)pieces.ptr;
            cfire_ai_doc_section_val* ds = (cfire_ai_doc_section_val*)out.ptr;
            for (size_t i = 0u; i < pieces.len; ++i) {
                ds[i].index = 1;
                ds[i].title = cfire_c11_str_copy_if_owned(doc.path);
                ds[i].text = ps[i];
                ps[i] = (cfire_owned_str){ NULL, 0u, 0u };
            }
        }
        cfire_c11_vec_free_elems(&pieces, sizeof(cfire_owned_str), _Alignof(cfire_owned_str));
        return out;
    }
    const cfire_ai_doc_section_val* secs = (const cfire_ai_doc_section_val*)doc.sections.ptr;
    for (size_t si = 0u; si < doc.sections.len; ++si) {
        cfire_owned_vec pieces = cfire_ai_chunk_text_val(cfire_c11_str_view_of(secs[si].text), max_chars, overlap);
        if (pieces.len == 0u && secs[si].text.len > 0u) {
            cfire_ai_doc_section_val copy = cfire_ai_doc_section_val_clone(secs[si]);
            cfire_c11_vec_push(&out, &copy, sizeof(cfire_ai_doc_section_val), _Alignof(cfire_ai_doc_section_val));
        } else if (pieces.ptr) {
            cfire_owned_str* ps = (cfire_owned_str*)pieces.ptr;
            for (size_t pi = 0u; pi < pieces.len; ++pi) {
                cfire_ai_doc_section_val item;
                item.index = secs[si].index;
                item.title = cfire_c11_str_copy_if_owned(secs[si].title);
                item.text = ps[pi];
                ps[pi] = (cfire_owned_str){ NULL, 0u, 0u };
                cfire_c11_vec_push(&out, &item, sizeof(cfire_ai_doc_section_val), _Alignof(cfire_ai_doc_section_val));
            }
        }
        cfire_c11_vec_free_elems(&pieces, sizeof(cfire_owned_str), _Alignof(cfire_owned_str));
    }
    return out;
}

static inline cfire_owned_vec cfire_ai_create_zip_val(cfire_owned_vec entries) {
    cfire_ai_zip_entry_view* views = NULL;
    if (entries.len > 0u && entries.ptr) {
        views = (cfire_ai_zip_entry_view*)cfire_alloc(entries.len * sizeof(cfire_ai_zip_entry_view), _Alignof(cfire_ai_zip_entry_view));
        if (!views) cfire_c11_panic_at("out of memory in create_zip", "", 0);
        const cfire_ai_zip_entry_val* es = (const cfire_ai_zip_entry_val*)entries.ptr;
        for (size_t i = 0u; i < entries.len; ++i) {
            views[i].name = cfire_c11_str_view_of(es[i].name);
            views[i].content = cfire_c11_str_view_of(es[i].content);
        }
    }
    cfire_owned_bytes raw = cfire_ai_create_zip(views, entries.len);
    if (views) cfire_free(views, entries.len * sizeof(cfire_ai_zip_entry_view), _Alignof(cfire_ai_zip_entry_view));
    cfire_owned_vec out = { NULL, 0u, 0u };
    if (raw.len > 0u && raw.ptr) {
        out = cfire_c11_vec_alloc_exact(1u, 1u, raw.len, raw.len);
        memcpy(out.ptr, raw.ptr, raw.len);
    }
    cfire_owned_bytes_free(&raw);
    return out;
}

static inline cfire_owned_vec cfire_ai_normalize_val(cfire_owned_vec v) {
    float* raw = NULL;
    size_t len = 0u;
    cfire_ai_normalize((const float*)v.ptr, v.len, &raw, &len);
    return cfire_ai_take_float_vec(raw, len);
}

static inline cfire_ai_message_val cfire_ai_user_val(cfire_str_view content) {
    cfire_ai_message_val m = {0};
    m.role = cfire_c11_str_lit("user", 4u);
    m.content = cfire_owned_str_copy(content.ptr ? content.ptr : "", content.len);
    return m;
}
static inline cfire_ai_message_val cfire_ai_system_val(cfire_str_view content) {
    cfire_ai_message_val m = {0};
    m.role = cfire_c11_str_lit("system", 6u);
    m.content = cfire_owned_str_copy(content.ptr ? content.ptr : "", content.len);
    return m;
}
static inline cfire_ai_message_val cfire_ai_assistant_val(cfire_str_view content) {
    cfire_ai_message_val m = {0};
    m.role = cfire_c11_str_lit("assistant", 9u);
    m.content = cfire_owned_str_copy(content.ptr ? content.ptr : "", content.len);
    return m;
}
static inline cfire_ai_message_val cfire_ai_assistant_tool_calls_val(cfire_owned_vec calls, cfire_str_view content) {
    cfire_ai_message_val m = {0};
    m.role = cfire_c11_str_lit("assistant", 9u);
    m.content = cfire_owned_str_copy(content.ptr ? content.ptr : "", content.len);
    if (calls.len > 0u && calls.ptr) {
        m.tool_calls = cfire_c11_vec_alloc_exact(sizeof(cfire_ai_tool_call_val), _Alignof(cfire_ai_tool_call_val), calls.len, calls.len);
        const cfire_ai_tool_call_val* src = (const cfire_ai_tool_call_val*)calls.ptr;
        cfire_ai_tool_call_val* dst = (cfire_ai_tool_call_val*)m.tool_calls.ptr;
        for (size_t i = 0u; i < calls.len; ++i) dst[i] = cfire_ai_tool_call_val_clone(src[i]);
    }
    return m;
}
static inline cfire_ai_message_val cfire_ai_tool_result_val(cfire_str_view id, cfire_str_view name, cfire_str_view content, bool is_err) {
    cfire_ai_message_val m = {0};
    m.role = cfire_c11_str_lit("tool", 4u);
    m.content = cfire_owned_str_copy(content.ptr ? content.ptr : "", content.len);
    m.tool_call_id = cfire_owned_str_copy(id.ptr ? id.ptr : "", id.len);
    m.tool_name = cfire_owned_str_copy(name.ptr ? name.ptr : "", name.len);
    m.is_error = is_err;
    return m;
}

static inline cfire_owned_str cfire_ai_strip_code_fence(cfire_str_view sv) {
    while (sv.len > 0u && (sv.ptr[0] == ' ' || sv.ptr[0] == '\t' || sv.ptr[0] == '\r' || sv.ptr[0] == '\n')) { ++sv.ptr; --sv.len; }
    while (sv.len > 0u && (sv.ptr[sv.len - 1u] == ' ' || sv.ptr[sv.len - 1u] == '\t' || sv.ptr[sv.len - 1u] == '\r' || sv.ptr[sv.len - 1u] == '\n')) { --sv.len; }
    if (sv.len >= 3u && sv.ptr[0] == '`' && sv.ptr[1] == '`' && sv.ptr[2] == '`') {
        const char* nl = (const char*)memchr(sv.ptr, '\n', sv.len);
        if (nl) {
            size_t adv = (size_t)(nl - sv.ptr) + 1u;
            sv.ptr += adv;
            sv.len -= adv;
            if (sv.len >= 3u && sv.ptr[sv.len - 3u] == '`' && sv.ptr[sv.len - 2u] == '`' && sv.ptr[sv.len - 1u] == '`') {
                sv.len -= 3u;
            }
            while (sv.len > 0u && (sv.ptr[0] == ' ' || sv.ptr[0] == '\t' || sv.ptr[0] == '\r' || sv.ptr[0] == '\n')) { ++sv.ptr; --sv.len; }
            while (sv.len > 0u && (sv.ptr[sv.len - 1u] == ' ' || sv.ptr[sv.len - 1u] == '\t' || sv.ptr[sv.len - 1u] == '\r' || sv.ptr[sv.len - 1u] == '\n')) { --sv.len; }
        }
    }
    return cfire_owned_str_copy(sv.ptr ? sv.ptr : "", sv.len);
}

static inline cfire_owned_str cfire_ai_concat2_sv(cfire_str_view a, cfire_str_view b) {
    size_t tot = a.len + b.len;
    cfire_owned_str out = cfire_owned_str_alloc(tot);
    if (a.len > 0u && a.ptr) memcpy(out.ptr, a.ptr, a.len);
    if (b.len > 0u && b.ptr) memcpy(out.ptr + a.len, b.ptr, b.len);
    out.len = tot;
    out.ptr[tot] = '\0';
    return out;
}

static inline bool cfire_ai_client_chat_val(
    cfire_ai_client_t client,
    cfire_str_view model,
    cfire_owned_vec messages,
    cfire_owned_vec tools,
    cfire_str_view system_prompt,
    cfire_str_view response_schema_json,
    cfire_ai_chat_response_val* out_resp,
    cfire_error* out_err
) {
    if (!client) {
        cfire_owned_str ms = cfire_c11_str_lit("null ai.Client", 14u);
        *out_err = cfire_error_make(1, cfire_c11_str_view_of(ms));
        return false;
    }
    if (client->provider == 6 && client->mock) {
        cfire_ai_mock_box* mb = client->mock;
        if (mb->tramp && mb->closure) {
            return mb->tramp(&mb->closure->cl, messages, tools, out_resp, out_err);
        }
        if (mb->seq.len == 0u || !mb->seq.ptr) {
            cfire_owned_str ms = cfire_c11_str_lit("ai.mock_sequence configured with empty response list", 50u);
            *out_err = cfire_error_make(1, cfire_c11_str_view_of(ms));
            return false;
        }
        size_t cur = (mb->idx < mb->seq.len) ? mb->idx++ : (mb->seq.len - 1u);
        *out_resp = cfire_ai_chat_response_val_clone(((const cfire_ai_chat_response_val*)mb->seq.ptr)[cur]);
        return true;
    }
    size_t tot_atts = 0u;
    size_t tot_tcs = 0u;
    const cfire_ai_message_val* ms = (const cfire_ai_message_val*)messages.ptr;
    for (size_t i = 0u; i < messages.len; ++i) {
        tot_atts += ms[i].attachments.len;
        tot_tcs += ms[i].tool_calls.len;
    }
    cfire_ai_attachment_view* att_views = tot_atts > 0u
        ? (cfire_ai_attachment_view*)cfire_alloc(tot_atts * sizeof(cfire_ai_attachment_view), _Alignof(cfire_ai_attachment_view))
        : NULL;
    cfire_ai_tool_call_view* tc_views = tot_tcs > 0u
        ? (cfire_ai_tool_call_view*)cfire_alloc(tot_tcs * sizeof(cfire_ai_tool_call_view), _Alignof(cfire_ai_tool_call_view))
        : NULL;
    cfire_ai_message_view* msg_views = messages.len > 0u
        ? (cfire_ai_message_view*)cfire_alloc(messages.len * sizeof(cfire_ai_message_view), _Alignof(cfire_ai_message_view))
        : NULL;
    size_t att_cur = 0u;
    size_t tc_cur = 0u;
    for (size_t i = 0u; i < messages.len; ++i) {
        const cfire_ai_attachment_view* ap = NULL;
        if (ms[i].attachments.len > 0u && ms[i].attachments.ptr) {
            ap = att_views + att_cur;
            const cfire_ai_attachment_val* src = (const cfire_ai_attachment_val*)ms[i].attachments.ptr;
            for (size_t j = 0u; j < ms[i].attachments.len; ++j) {
                att_views[att_cur++] = (cfire_ai_attachment_view){
                    .filename = cfire_c11_str_view_of(src[j].filename),
                    .mime_type = cfire_c11_str_view_of(src[j].mime_type),
                    .data = (cfire_bytes_view){ (const uint8_t*)src[j].data.ptr, src[j].data.len },
                    .extracted_text = cfire_c11_str_view_of(src[j].extracted_text),
                };
            }
        }
        const cfire_ai_tool_call_view* tp = NULL;
        if (ms[i].tool_calls.len > 0u && ms[i].tool_calls.ptr) {
            tp = tc_views + tc_cur;
            const cfire_ai_tool_call_val* src = (const cfire_ai_tool_call_val*)ms[i].tool_calls.ptr;
            for (size_t j = 0u; j < ms[i].tool_calls.len; ++j) {
                tc_views[tc_cur++] = (cfire_ai_tool_call_view){
                    .id = cfire_c11_str_view_of(src[j].id),
                    .name = cfire_c11_str_view_of(src[j].name),
                    .arguments_json = cfire_c11_str_view_of(src[j].arguments_json),
                };
            }
        }
        msg_views[i] = (cfire_ai_message_view){
            .role = cfire_c11_str_view_of(ms[i].role),
            .content = cfire_c11_str_view_of(ms[i].content),
            .attachments = ap,
            .attachment_count = ms[i].attachments.len,
            .tool_calls = tp,
            .tool_call_count = ms[i].tool_calls.len,
            .tool_call_id = cfire_c11_str_view_of(ms[i].tool_call_id),
            .tool_name = cfire_c11_str_view_of(ms[i].tool_name),
            .is_error = ms[i].is_error ? 1 : 0,
        };
    }
    cfire_ai_tool_view* tool_views = tools.len > 0u
        ? (cfire_ai_tool_view*)cfire_alloc(tools.len * sizeof(cfire_ai_tool_view), _Alignof(cfire_ai_tool_view))
        : NULL;
    if (tools.len > 0u && tools.ptr) {
        const cfire_ai_tool_val* ts = (const cfire_ai_tool_val*)tools.ptr;
        for (size_t i = 0u; i < tools.len; ++i) {
            tool_views[i] = (cfire_ai_tool_view){
                .name = cfire_c11_str_view_of(ts[i].name),
                .description = cfire_c11_str_view_of(ts[i].description),
                .schema_json = cfire_c11_str_view_of(ts[i].schema_json),
            };
        }
    }
    cfire_ai_chat_response raw = {0};
    cfire_status_t st = cfire_ai_client_chat(
        client->provider,
        cfire_c11_str_view_of(client->api_key),
        cfire_c11_str_view_of(client->base_url),
        model,
        msg_views,
        messages.len,
        tool_views,
        tools.len,
        system_prompt,
        response_schema_json,
        &raw,
        out_err);
    if (tool_views) cfire_free(tool_views, tools.len * sizeof(cfire_ai_tool_view), _Alignof(cfire_ai_tool_view));
    if (msg_views) cfire_free(msg_views, messages.len * sizeof(cfire_ai_message_view), _Alignof(cfire_ai_message_view));
    if (tc_views) cfire_free(tc_views, tot_tcs * sizeof(cfire_ai_tool_call_view), _Alignof(cfire_ai_tool_call_view));
    if (att_views) cfire_free(att_views, tot_atts * sizeof(cfire_ai_attachment_view), _Alignof(cfire_ai_attachment_view));
    if (st != CFIRE_OK) {
        cfire_ai_chat_response_free(&raw);
        return false;
    }
    out_resp->text = cfire_c11_str_copy_if_owned((cfire_owned_str){ raw.text.ptr, raw.text.len, raw.text.cap });
    out_resp->model = cfire_c11_str_copy_if_owned((cfire_owned_str){ raw.model.ptr, raw.model.len, raw.model.cap });
    out_resp->input_tokens = raw.input_tokens;
    out_resp->output_tokens = raw.output_tokens;
    if (raw.tool_call_count > 0u && raw.tool_calls) {
        out_resp->tool_calls = cfire_c11_vec_alloc_exact(sizeof(cfire_ai_tool_call_val), _Alignof(cfire_ai_tool_call_val), raw.tool_call_count, raw.tool_call_count);
        cfire_ai_tool_call_val* dst = (cfire_ai_tool_call_val*)out_resp->tool_calls.ptr;
        for (size_t i = 0u; i < raw.tool_call_count; ++i) {
            dst[i].id = cfire_owned_str_copy(raw.tool_calls[i].id.ptr ? raw.tool_calls[i].id.ptr : "", raw.tool_calls[i].id.len);
            dst[i].name = cfire_owned_str_copy(raw.tool_calls[i].name.ptr ? raw.tool_calls[i].name.ptr : "", raw.tool_calls[i].name.len);
            dst[i].arguments_json = cfire_owned_str_copy(raw.tool_calls[i].arguments_json.ptr ? raw.tool_calls[i].arguments_json.ptr : "", raw.tool_calls[i].arguments_json.len);
        }
    } else {
        out_resp->tool_calls = (cfire_owned_vec){ NULL, 0u, 0u };
    }
    cfire_ai_chat_response_free(&raw);
    return true;
}

static inline bool cfire_ai_client_stream_val(
    cfire_ai_client_t client,
    cfire_str_view model,
    cfire_owned_vec messages,
    cfire_ai_token_cb tok_cb,
    void* tok_ctx,
    cfire_owned_str* out_full,
    cfire_error* out_err
) {
    if (!client) {
        cfire_owned_str ms = cfire_c11_str_lit("null ai.Client", 14u);
        *out_err = cfire_error_make(1, cfire_c11_str_view_of(ms));
        return false;
    }
    if (client->provider == 6 && client->mock) {
        cfire_ai_chat_response_val r = {0};
        if (!cfire_ai_client_chat_val(client, model, messages, (cfire_owned_vec){ NULL, 0u, 0u },
                (cfire_str_view){ "", 0u }, (cfire_str_view){ "", 0u }, &r, out_err)) {
            return false;
        }
        if (tok_cb) tok_cb(cfire_c11_str_view_of(r.text), tok_ctx);
        *out_full = cfire_c11_str_copy_if_owned(r.text);
        cfire_ai_chat_response_val_free(&r);
        return true;
    }
    size_t tot_atts = 0u;
    size_t tot_tcs = 0u;
    const cfire_ai_message_val* ms = (const cfire_ai_message_val*)messages.ptr;
    for (size_t i = 0u; i < messages.len; ++i) {
        tot_atts += ms[i].attachments.len;
        tot_tcs += ms[i].tool_calls.len;
    }
    cfire_ai_attachment_view* att_views = tot_atts > 0u
        ? (cfire_ai_attachment_view*)cfire_alloc(tot_atts * sizeof(cfire_ai_attachment_view), _Alignof(cfire_ai_attachment_view))
        : NULL;
    cfire_ai_tool_call_view* tc_views = tot_tcs > 0u
        ? (cfire_ai_tool_call_view*)cfire_alloc(tot_tcs * sizeof(cfire_ai_tool_call_view), _Alignof(cfire_ai_tool_call_view))
        : NULL;
    cfire_ai_message_view* msg_views = messages.len > 0u
        ? (cfire_ai_message_view*)cfire_alloc(messages.len * sizeof(cfire_ai_message_view), _Alignof(cfire_ai_message_view))
        : NULL;
    size_t att_cur = 0u;
    size_t tc_cur = 0u;
    for (size_t i = 0u; i < messages.len; ++i) {
        const cfire_ai_attachment_view* ap = NULL;
        if (ms[i].attachments.len > 0u && ms[i].attachments.ptr) {
            ap = att_views + att_cur;
            const cfire_ai_attachment_val* src = (const cfire_ai_attachment_val*)ms[i].attachments.ptr;
            for (size_t j = 0u; j < ms[i].attachments.len; ++j) {
                att_views[att_cur++] = (cfire_ai_attachment_view){
                    .filename = cfire_c11_str_view_of(src[j].filename),
                    .mime_type = cfire_c11_str_view_of(src[j].mime_type),
                    .data = (cfire_bytes_view){ (const uint8_t*)src[j].data.ptr, src[j].data.len },
                    .extracted_text = cfire_c11_str_view_of(src[j].extracted_text),
                };
            }
        }
        const cfire_ai_tool_call_view* tp = NULL;
        if (ms[i].tool_calls.len > 0u && ms[i].tool_calls.ptr) {
            tp = tc_views + tc_cur;
            const cfire_ai_tool_call_val* src = (const cfire_ai_tool_call_val*)ms[i].tool_calls.ptr;
            for (size_t j = 0u; j < ms[i].tool_calls.len; ++j) {
                tc_views[tc_cur++] = (cfire_ai_tool_call_view){
                    .id = cfire_c11_str_view_of(src[j].id),
                    .name = cfire_c11_str_view_of(src[j].name),
                    .arguments_json = cfire_c11_str_view_of(src[j].arguments_json),
                };
            }
        }
        msg_views[i] = (cfire_ai_message_view){
            .role = cfire_c11_str_view_of(ms[i].role),
            .content = cfire_c11_str_view_of(ms[i].content),
            .attachments = ap,
            .attachment_count = ms[i].attachments.len,
            .tool_calls = tp,
            .tool_call_count = ms[i].tool_calls.len,
            .tool_call_id = cfire_c11_str_view_of(ms[i].tool_call_id),
            .tool_name = cfire_c11_str_view_of(ms[i].tool_name),
            .is_error = ms[i].is_error ? 1 : 0,
        };
    }
    cfire_status_t st = cfire_ai_client_stream(
        client->provider,
        cfire_c11_str_view_of(client->api_key),
        cfire_c11_str_view_of(client->base_url),
        model,
        msg_views,
        messages.len,
        tok_cb,
        tok_ctx,
        out_full,
        out_err);
    if (msg_views) cfire_free(msg_views, messages.len * sizeof(cfire_ai_message_view), _Alignof(cfire_ai_message_view));
    if (tc_views) cfire_free(tc_views, tot_tcs * sizeof(cfire_ai_tool_call_view), _Alignof(cfire_ai_tool_call_view));
    if (att_views) cfire_free(att_views, tot_atts * sizeof(cfire_ai_attachment_view), _Alignof(cfire_ai_attachment_view));
    return st == CFIRE_OK;
}

typedef struct cfire_ai_reg_tool {
    cfire_ai_tool_val       spec;
    cfire_ai_mcp_invoke_fn  tramp;
    cfire_ai_closure_box*   box;
} cfire_ai_reg_tool;

typedef struct cfire_ai_mcp_s {
    size_t             refs;
    cfire_owned_str    name;
    cfire_owned_str    version;
    cfire_ai_reg_tool* tools;
    size_t             tool_count;
    size_t             tool_cap;
} cfire_ai_mcp_s;
typedef cfire_ai_mcp_s* cfire_ai_mcp_t;

static inline cfire_ai_mcp_t cfire_ai_mcp_new(cfire_str_view name, cfire_str_view version) {
    cfire_ai_mcp_t m = (cfire_ai_mcp_t)cfire_alloc(sizeof(cfire_ai_mcp_s), _Alignof(cfire_ai_mcp_s));
    if (!m) cfire_c11_panic_at("out of memory in ai.McpServer", "", 0);
    m->refs = 1u;
    m->name = cfire_owned_str_copy(name.ptr ? name.ptr : "cfire-mcp", name.ptr ? name.len : 9u);
    m->version = cfire_owned_str_copy(version.ptr && version.len > 0u ? version.ptr : "1.0.0", version.ptr && version.len > 0u ? version.len : 5u);
    m->tools = NULL;
    m->tool_count = 0u;
    m->tool_cap = 0u;
    return m;
}
static inline void cfire_ai_mcp_retain(cfire_ai_mcp_t m) { if (m) ++m->refs; }
static inline void cfire_ai_mcp_release(cfire_ai_mcp_t m) {
    if (!m) return;
    if (--m->refs == 0u) {
        cfire_owned_str_free(&m->name);
        cfire_owned_str_free(&m->version);
        for (size_t i = 0u; i < m->tool_count; ++i) {
            cfire_ai_tool_val_free(&m->tools[i].spec);
            cfire_ai_closure_box_release(m->tools[i].box);
        }
        if (m->tools) cfire_free(m->tools, m->tool_cap * sizeof(cfire_ai_reg_tool), _Alignof(cfire_ai_reg_tool));
        cfire_free(m, sizeof(cfire_ai_mcp_s), _Alignof(cfire_ai_mcp_s));
    }
}
static inline void cfire_ai_reg_tool_push(
    cfire_ai_reg_tool** tools,
    size_t* count,
    size_t* cap,
    cfire_str_view name,
    cfire_str_view desc,
    cfire_str_view schema_json,
    cfire_ai_mcp_invoke_fn tramp,
    cfire_ai_closure_box* box
) {
    if (*count == *cap) {
        size_t ncap = (*cap == 0u) ? 4u : (*cap * 2u);
        cfire_ai_reg_tool* nt = (cfire_ai_reg_tool*)cfire_alloc(ncap * sizeof(cfire_ai_reg_tool), _Alignof(cfire_ai_reg_tool));
        if (!nt) cfire_c11_panic_at("out of memory in reg_tool", "", 0);
        if (*tools && *count > 0u) memcpy(nt, *tools, (*count) * sizeof(cfire_ai_reg_tool));
        if (*tools) cfire_free(*tools, (*cap) * sizeof(cfire_ai_reg_tool), _Alignof(cfire_ai_reg_tool));
        *tools = nt;
        *cap = ncap;
    }
    cfire_ai_reg_tool* dst = &(*tools)[(*count)++];
    dst->spec.name = cfire_owned_str_copy(name.ptr ? name.ptr : "", name.len);
    dst->spec.description = cfire_owned_str_copy(desc.ptr ? desc.ptr : "", desc.len);
    dst->spec.schema_json = cfire_owned_str_copy(schema_json.ptr ? schema_json.ptr : "", schema_json.len);
    dst->spec.parameters_schema = cfire_c11_str_copy_if_owned(dst->spec.schema_json);
    dst->tramp = tramp;
    dst->box = box;
    cfire_ai_closure_box_retain(box);
}
static inline void cfire_ai_mcp_add_tool(
    cfire_ai_mcp_t m,
    cfire_str_view name,
    cfire_str_view desc,
    cfire_str_view schema_json,
    cfire_ai_mcp_invoke_fn tramp,
    cfire_closure_void cl
) {
    if (!m) { if (cl.drop && cl.ctx) cl.drop(cl.ctx); return; }
    cfire_ai_closure_box* box = cfire_ai_closure_box_alloc(cl);
    cfire_ai_reg_tool_push(&m->tools, &m->tool_count, &m->tool_cap, name, desc, schema_json, tramp, box);
    cfire_ai_closure_box_release(box);
}
static inline cfire_status_t cfire_ai_mcp_invoke_dispatch(
    void* ctx,
    cfire_str_view tool_name,
    cfire_str_view args_json,
    cfire_owned_str* out_text,
    cfire_error* out_err
) {
    const cfire_ai_mcp_s* m = (const cfire_ai_mcp_s*)ctx;
    if (!m) return CFIRE_AI_ERR_NOT_FOUND;
    for (size_t i = 0u; i < m->tool_count; ++i) {
        cfire_str_view nm = cfire_c11_str_view_of(m->tools[i].spec.name);
        if (nm.len == tool_name.len && (nm.len == 0u || memcmp(nm.ptr, tool_name.ptr, nm.len) == 0)) {
            if (!m->tools[i].tramp || !m->tools[i].box) return CFIRE_AI_ERR;
            return m->tools[i].tramp(&m->tools[i].box->cl, tool_name, args_json, out_text, out_err);
        }
    }
    return CFIRE_AI_ERR_NOT_FOUND;
}
static inline cfire_owned_str cfire_ai_mcp_handle_jsonrpc_val(cfire_ai_mcp_t m, cfire_str_view line) {
    if (!m) return cfire_c11_str_lit("{}", 2u);
    cfire_ai_tool_view* tviews = m->tool_count > 0u
        ? (cfire_ai_tool_view*)cfire_alloc(m->tool_count * sizeof(cfire_ai_tool_view), _Alignof(cfire_ai_tool_view))
        : NULL;
    for (size_t i = 0u; i < m->tool_count; ++i) {
        tviews[i] = (cfire_ai_tool_view){
            .name = cfire_c11_str_view_of(m->tools[i].spec.name),
            .description = cfire_c11_str_view_of(m->tools[i].spec.description),
            .schema_json = cfire_c11_str_view_of(m->tools[i].spec.schema_json),
        };
    }
    cfire_owned_str res = cfire_ai_mcp_handle_jsonrpc(
        cfire_c11_str_view_of(m->name),
        cfire_c11_str_view_of(m->version),
        line,
        tviews,
        m->tool_count,
        cfire_ai_mcp_invoke_dispatch,
        (void*)m);
    if (tviews) cfire_free(tviews, m->tool_count * sizeof(cfire_ai_tool_view), _Alignof(cfire_ai_tool_view));
    return res;
}
static inline int32_t cfire_ai_mcp_serve_stdio_val(cfire_ai_mcp_t m) {
    if (!m) return 1;
    cfire_ai_tool_view* tviews = m->tool_count > 0u
        ? (cfire_ai_tool_view*)cfire_alloc(m->tool_count * sizeof(cfire_ai_tool_view), _Alignof(cfire_ai_tool_view))
        : NULL;
    for (size_t i = 0u; i < m->tool_count; ++i) {
        tviews[i] = (cfire_ai_tool_view){
            .name = cfire_c11_str_view_of(m->tools[i].spec.name),
            .description = cfire_c11_str_view_of(m->tools[i].spec.description),
            .schema_json = cfire_c11_str_view_of(m->tools[i].spec.schema_json),
        };
    }
    int32_t rc = cfire_ai_mcp_serve_stdio(
        cfire_c11_str_view_of(m->name),
        cfire_c11_str_view_of(m->version),
        tviews,
        m->tool_count,
        cfire_ai_mcp_invoke_dispatch,
        (void*)m);
    if (tviews) cfire_free(tviews, m->tool_count * sizeof(cfire_ai_tool_view), _Alignof(cfire_ai_tool_view));
    return rc;
}

typedef struct cfire_ai_agent_s {
    size_t             refs;
    cfire_owned_str    model;
    cfire_ai_client_t  client;
    cfire_owned_str    system_prompt;
    cfire_ai_reg_tool* tools;
    size_t             tool_count;
    size_t             tool_cap;
    cfire_owned_vec    history;
    int32_t            max_steps;
    int32_t            max_retries;
} cfire_ai_agent_s;
typedef cfire_ai_agent_s* cfire_ai_agent_t;

static inline cfire_ai_agent_t cfire_ai_agent_new(cfire_ai_client_t client, cfire_str_view model, cfire_str_view sys_prompt) {
    cfire_ai_agent_t a = (cfire_ai_agent_t)cfire_alloc(sizeof(cfire_ai_agent_s), _Alignof(cfire_ai_agent_s));
    if (!a) cfire_c11_panic_at("out of memory in ai.Agent", "", 0);
    a->refs = 1u;
    a->client = cfire_ai_client_clone(client);
    if (model.len > 0u && model.ptr) {
        a->model = cfire_owned_str_copy(model.ptr, model.len);
    } else if (client) {
        a->model = cfire_c11_str_copy_if_owned(client->default_model);
    } else {
        a->model = cfire_c11_str_lit("local", 5u);
    }
    a->system_prompt = cfire_owned_str_copy(sys_prompt.ptr ? sys_prompt.ptr : "", sys_prompt.len);
    a->tools = NULL;
    a->tool_count = 0u;
    a->tool_cap = 0u;
    a->history = (cfire_owned_vec){ NULL, 0u, 0u };
    a->max_steps = 8;
    a->max_retries = 2;
    return a;
}
static inline void cfire_ai_agent_retain(cfire_ai_agent_t a) { if (a) ++a->refs; }
static inline void cfire_ai_agent_clear_history(cfire_ai_agent_t a) {
    if (!a) return;
    if (a->history.ptr && a->history.cap > 0u) {
        cfire_ai_message_val* ms = (cfire_ai_message_val*)a->history.ptr;
        for (size_t i = 0u; i < a->history.len; ++i) cfire_ai_message_val_free(&ms[i]);
        cfire_c11_vec_free_elems(&a->history, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val));
    } else {
        a->history = (cfire_owned_vec){ NULL, 0u, 0u };
    }
}
static inline void cfire_ai_agent_release(cfire_ai_agent_t a) {
    if (!a) return;
    if (--a->refs == 0u) {
        cfire_owned_str_free(&a->model);
        cfire_ai_client_release(a->client);
        cfire_owned_str_free(&a->system_prompt);
        for (size_t i = 0u; i < a->tool_count; ++i) {
            cfire_ai_tool_val_free(&a->tools[i].spec);
            cfire_ai_closure_box_release(a->tools[i].box);
        }
        if (a->tools) cfire_free(a->tools, a->tool_cap * sizeof(cfire_ai_reg_tool), _Alignof(cfire_ai_reg_tool));
        cfire_ai_agent_clear_history(a);
        cfire_free(a, sizeof(cfire_ai_agent_s), _Alignof(cfire_ai_agent_s));
    }
}
static inline void cfire_ai_agent_add_tool(
    cfire_ai_agent_t a,
    cfire_str_view name,
    cfire_str_view desc,
    cfire_str_view schema_json,
    cfire_ai_mcp_invoke_fn tramp,
    cfire_closure_void cl
) {
    if (!a) { if (cl.drop && cl.ctx) cl.drop(cl.ctx); return; }
    cfire_ai_closure_box* box = cfire_ai_closure_box_alloc(cl);
    cfire_ai_reg_tool_push(&a->tools, &a->tool_count, &a->tool_cap, name, desc, schema_json, tramp, box);
    cfire_ai_closure_box_release(box);
}
static inline void cfire_ai_agent_use_mcp(cfire_ai_agent_t a, cfire_ai_mcp_t m) {
    if (!a || !m) return;
    for (size_t i = 0u; i < m->tool_count; ++i) {
        cfire_ai_reg_tool_push(
            &a->tools,
            &a->tool_count,
            &a->tool_cap,
            cfire_c11_str_view_of(m->tools[i].spec.name),
            cfire_c11_str_view_of(m->tools[i].spec.description),
            cfire_c11_str_view_of(m->tools[i].spec.schema_json),
            m->tools[i].tramp,
            m->tools[i].box);
    }
}
static inline cfire_owned_vec cfire_ai_agent_history_val(cfire_ai_agent_t a) {
    cfire_owned_vec out = { NULL, 0u, 0u };
    if (!a || a->history.len == 0u || !a->history.ptr) return out;
    out = cfire_c11_vec_alloc_exact(sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val), a->history.len, a->history.len);
    const cfire_ai_message_val* src = (const cfire_ai_message_val*)a->history.ptr;
    cfire_ai_message_val* dst = (cfire_ai_message_val*)out.ptr;
    for (size_t i = 0u; i < a->history.len; ++i) dst[i] = cfire_ai_message_val_clone(src[i]);
    return out;
}
static inline bool cfire_ai_agent_run_messages_val(
    cfire_ai_agent_t a,
    cfire_owned_vec messages,
    cfire_ai_chat_response_val* out_resp,
    cfire_error* out_err
) {
    if (!a) {
        cfire_owned_str ms = cfire_c11_str_lit("null ai.Agent", 13u);
        *out_err = cfire_error_make(1, cfire_c11_str_view_of(ms));
        return false;
    }
    const cfire_ai_message_val* init_ms = (const cfire_ai_message_val*)messages.ptr;
    for (size_t i = 0u; i < messages.len; ++i) {
        cfire_ai_message_val cm = cfire_ai_message_val_clone(init_ms[i]);
        cfire_c11_vec_push(&a->history, &cm, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val));
    }
    cfire_owned_vec tool_specs = { NULL, 0u, 0u };
    if (a->tool_count > 0u) {
        tool_specs = cfire_c11_vec_alloc_exact(sizeof(cfire_ai_tool_val), _Alignof(cfire_ai_tool_val), a->tool_count, a->tool_count);
        cfire_ai_tool_val* dst = (cfire_ai_tool_val*)tool_specs.ptr;
        for (size_t i = 0u; i < a->tool_count; ++i) dst[i] = cfire_ai_tool_val_clone(a->tools[i].spec);
    }
    int32_t tool_error_retries = 0;
    for (int32_t step = 0; step < a->max_steps; ++step) {
        cfire_ai_chat_response_val r = {0};
        if (!cfire_ai_client_chat_val(a->client, cfire_c11_str_view_of(a->model),
                a->history, tool_specs, cfire_c11_str_view_of(a->system_prompt),
                (cfire_str_view){ "", 0u }, &r, out_err)) {
            if (tool_specs.ptr) {
                cfire_ai_tool_val* td = (cfire_ai_tool_val*)tool_specs.ptr;
                for (size_t i = 0u; i < tool_specs.len; ++i) cfire_ai_tool_val_free(&td[i]);
                cfire_c11_vec_free_elems(&tool_specs, sizeof(cfire_ai_tool_val), _Alignof(cfire_ai_tool_val));
            }
            return false;
        }
        if (r.tool_calls.len == 0u) {
            cfire_ai_message_val am = cfire_ai_assistant_val(cfire_c11_str_view_of(r.text));
            cfire_c11_vec_push(&a->history, &am, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val));
            if (tool_specs.ptr) {
                cfire_ai_tool_val* td = (cfire_ai_tool_val*)tool_specs.ptr;
                for (size_t i = 0u; i < tool_specs.len; ++i) cfire_ai_tool_val_free(&td[i]);
                cfire_c11_vec_free_elems(&tool_specs, sizeof(cfire_ai_tool_val), _Alignof(cfire_ai_tool_val));
            }
            *out_resp = r;
            return true;
        }
        cfire_ai_message_val am = cfire_ai_assistant_tool_calls_val(r.tool_calls, cfire_c11_str_view_of(r.text));
        cfire_c11_vec_push(&a->history, &am, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val));
        const cfire_ai_tool_call_val* tcs = (const cfire_ai_tool_call_val*)r.tool_calls.ptr;
        for (size_t ti = 0u; ti < r.tool_calls.len; ++ti) {
            const cfire_ai_reg_tool* matched = NULL;
            cfire_str_view tc_nm = cfire_c11_str_view_of(tcs[ti].name);
            for (size_t k = 0u; k < a->tool_count; ++k) {
                cfire_str_view snm = cfire_c11_str_view_of(a->tools[k].spec.name);
                if (snm.len == tc_nm.len && (snm.len == 0u || memcmp(snm.ptr, tc_nm.ptr, snm.len) == 0)) {
                    matched = &a->tools[k];
                    break;
                }
            }
            if (!matched) {
                ++tool_error_retries;
                cfire_c11_fmt_buf eb = cfire_c11_fmt_buf_init();
                cfire_c11_fmt_buf_append_bytes(&eb, "Unknown tool '", 14u);
                cfire_c11_fmt_buf_append_bytes(&eb, tc_nm.ptr, tc_nm.len);
                cfire_c11_fmt_buf_append_bytes(&eb, "' requested; please call a registered tool.", 43u);
                cfire_owned_str emsg = cfire_c11_fmt_buf_finish(&eb);
                if (tool_error_retries > a->max_retries) {
                    cfire_owned_str full = cfire_ai_concat2_sv((cfire_str_view){ "ai.Agent: ", 10u }, cfire_c11_str_view_of(emsg));
                    *out_err = cfire_error_make(1, cfire_c11_str_view_of(full));
                    cfire_owned_str_free(&full);
                    cfire_owned_str_free(&emsg);
                    cfire_ai_chat_response_val_free(&r);
                    if (tool_specs.ptr) {
                        cfire_ai_tool_val* td = (cfire_ai_tool_val*)tool_specs.ptr;
                        for (size_t i = 0u; i < tool_specs.len; ++i) cfire_ai_tool_val_free(&td[i]);
                        cfire_c11_vec_free_elems(&tool_specs, sizeof(cfire_ai_tool_val), _Alignof(cfire_ai_tool_val));
                    }
                    return false;
                }
                cfire_ai_message_val tm = cfire_ai_tool_result_val(cfire_c11_str_view_of(tcs[ti].id), tc_nm, cfire_c11_str_view_of(emsg), true);
                cfire_owned_str_free(&emsg);
                cfire_c11_vec_push(&a->history, &tm, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val));
                continue;
            }
            cfire_str_view args_sv = tcs[ti].arguments_json.len > 0u
                ? cfire_c11_str_view_of(tcs[ti].arguments_json)
                : (cfire_str_view){ "{}", 2u };
            cfire_owned_str t_out = { NULL, 0u, 0u };
            cfire_error t_err = {0};
            if (!matched->tramp || !matched->box || matched->tramp(&matched->box->cl, tc_nm, args_sv, &t_out, &t_err) != CFIRE_OK) {
                ++tool_error_retries;
                cfire_c11_fmt_buf eb = cfire_c11_fmt_buf_init();
                cfire_c11_fmt_buf_append_bytes(&eb, "Tool '", 6u);
                cfire_c11_fmt_buf_append_bytes(&eb, tc_nm.ptr, tc_nm.len);
                cfire_c11_fmt_buf_append_bytes(&eb, "' failed validation or execution: ", 33u);
                cfire_str_view tmsg = cfire_c11_str_view_of(t_err.message);
                cfire_c11_fmt_buf_append_bytes(&eb, tmsg.ptr, tmsg.len);
                cfire_c11_fmt_buf_append_bytes(&eb, ". Fix arguments and retry.", 26u);
                cfire_owned_str emsg = cfire_c11_fmt_buf_finish(&eb);
                cfire_error_free(&t_err);
                cfire_owned_str_free(&t_out);
                if (tool_error_retries > a->max_retries) {
                    cfire_owned_str full = cfire_ai_concat2_sv((cfire_str_view){ "ai.Agent: ", 10u }, cfire_c11_str_view_of(emsg));
                    *out_err = cfire_error_make(1, cfire_c11_str_view_of(full));
                    cfire_owned_str_free(&full);
                    cfire_owned_str_free(&emsg);
                    cfire_ai_chat_response_val_free(&r);
                    if (tool_specs.ptr) {
                        cfire_ai_tool_val* td = (cfire_ai_tool_val*)tool_specs.ptr;
                        for (size_t i = 0u; i < tool_specs.len; ++i) cfire_ai_tool_val_free(&td[i]);
                        cfire_c11_vec_free_elems(&tool_specs, sizeof(cfire_ai_tool_val), _Alignof(cfire_ai_tool_val));
                    }
                    return false;
                }
                cfire_ai_message_val tm = cfire_ai_tool_result_val(cfire_c11_str_view_of(tcs[ti].id), tc_nm, cfire_c11_str_view_of(emsg), true);
                cfire_owned_str_free(&emsg);
                cfire_c11_vec_push(&a->history, &tm, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val));
            } else {
                cfire_ai_message_val tm = cfire_ai_tool_result_val(cfire_c11_str_view_of(tcs[ti].id), tc_nm, cfire_c11_str_view_of(t_out), false);
                cfire_owned_str_free(&t_out);
                cfire_c11_vec_push(&a->history, &tm, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val));
            }
        }
        cfire_ai_chat_response_val_free(&r);
    }
    if (tool_specs.ptr) {
        cfire_ai_tool_val* td = (cfire_ai_tool_val*)tool_specs.ptr;
        for (size_t i = 0u; i < tool_specs.len; ++i) cfire_ai_tool_val_free(&td[i]);
        cfire_c11_vec_free_elems(&tool_specs, sizeof(cfire_ai_tool_val), _Alignof(cfire_ai_tool_val));
    }
    cfire_owned_str ms = cfire_c11_str_lit("ai.Agent: exceeded max_steps without reaching a final response", 62u);
    *out_err = cfire_error_make(1, cfire_c11_str_view_of(ms));
    return false;
}
)C11AI";
    }

    void emit_tako_runtime_helpers(std::ostringstream& out) {
        out <<
R"C11TAKO(
typedef struct cfire_tako_named_handle {
    cfire_owned_str name;
} cfire_tako_named_handle;

typedef struct cfire_tako_tx {
    uint64_t        tx_id;
    cfire_owned_str entity_name;
} cfire_tako_tx;

typedef struct cfire_tako_filter_clause {
    cfire_owned_str field;
    cfire_owned_str op;
    cfire_owned_str val_json;
} cfire_tako_filter_clause;

typedef struct cfire_tako_query {
    cfire_owned_str kind;
    int32_t         limit;
    cfire_owned_str order;
    cfire_owned_vec filters;
} cfire_tako_query;

typedef struct cfire_tako_disk_opts {
    bool            read_only;
    bool            ephemeral;
    cfire_owned_str size_limit;
} cfire_tako_disk_opts;

typedef struct cfire_tako_disk {
    cfire_owned_str      name;
    cfire_tako_disk_opts opts;
} cfire_tako_disk;

typedef struct cfire_tako_empty {
    uint8_t _unused;
} cfire_tako_empty;

typedef struct cfire_tako_user {
    cfire_owned_str id;
    cfire_owned_str email;
    cfire_owned_str name;
    cfire_owned_str provider;
    cfire_owned_vec roles;
} cfire_tako_user;

typedef struct cfire_tako_html {
    cfire_owned_str raw;
} cfire_tako_html;

typedef struct cfire_tako_bucket_event {
    cfire_owned_str key;
    int64_t         size;
    cfire_owned_str content_type;
} cfire_tako_bucket_event;

typedef struct cfire_tako_http_req {
    cfire_owned_str method;
    cfire_owned_str path;
    cfire_owned_str raw_query;
    cfire_owned_str body;
    uint64_t        ctx_id;
} cfire_tako_http_req;

typedef struct cfire_tako_http_res {
    int32_t         status;
    cfire_owned_str body;
    cfire_owned_str content_type;
} cfire_tako_http_res;

typedef struct cfire_tako_blob {
    cfire_owned_str data;
    cfire_owned_str content_type;
    cfire_owned_str filename;
} cfire_tako_blob;

typedef struct cfire_tako_webhook_req {
    cfire_owned_str body;
    cfire_owned_str raw_query;
    uint64_t        ctx_id;
} cfire_tako_webhook_req;

typedef struct cfire_tako_ctx {
    uint64_t        id;
    bool            has_user;
    cfire_tako_user current_user;
    cfire_owned_str request_host;
} cfire_tako_ctx;

typedef struct cfire_tako_service_opts {
    cfire_owned_str profile;
    cfire_owned_str domain;
    cfire_owned_vec domains;
} cfire_tako_service_opts;

typedef struct cfire_tako_route_opts {
    bool            sign_in;
    cfire_owned_str allow;
    bool            private_route;
    int32_t         max_age;
    bool            idempotent;
    cfire_owned_str tool;
} cfire_tako_route_opts;

typedef struct cfire_tako_auth_opts {
    bool google;
    bool password;
    bool oauth;
} cfire_tako_auth_opts;

typedef struct cfire_tako_cron_opts {
    cfire_owned_str timezone;
    bool            singleflight;
} cfire_tako_cron_opts;

typedef struct cfire_tako_queue_opts {
    int32_t rate_limit;
    int32_t max_attempts;
} cfire_tako_queue_opts;

typedef struct cfire_tako_site_opts {
    cfire_owned_str build;
    cfire_owned_str build_out;
    bool            spa;
} cfire_tako_site_opts;

typedef struct cfire_tako_mount_opts {
    bool            require_auth;
    cfire_owned_str policy;
    int32_t         cache_sec;
} cfire_tako_mount_opts;

typedef struct cfire_tako_serve_opts {
    bool            has_auth;
    cfire_owned_str auth_providers;
    bool            has_bucket;
    bool            has_cron;
    cfire_owned_str site_dir;
} cfire_tako_serve_opts;

typedef struct cfire_tako_site {
    cfire_owned_str      dir;
    cfire_tako_site_opts opts;
} cfire_tako_site;

typedef struct cfire_tako_s3_object {
    cfire_owned_str Body;
    cfire_owned_str ContentType;
    cfire_owned_str ETag;
} cfire_tako_s3_object;

typedef struct cfire_tako_sqs_message {
    cfire_owned_str MessageId;
    cfire_owned_str Body;
} cfire_tako_sqs_message;

typedef struct cfire_tako_s3_entry {
    cfire_owned_str      key;
    cfire_tako_s3_object obj;
} cfire_tako_s3_entry;

typedef struct cfire_tako_s3_bucket {
    cfire_owned_str     name;
    cfire_tako_s3_entry* entries;
    size_t              len;
    size_t              cap;
} cfire_tako_s3_bucket;

typedef struct cfire_tako_s3_service_s {
    uint64_t              rc;
    cfire_tako_s3_bucket* buckets;
    size_t                len;
    size_t                cap;
} cfire_tako_s3_service_s;
typedef cfire_tako_s3_service_s* cfire_tako_s3_t;

typedef struct cfire_tako_sqs_queue {
    cfire_owned_str         url;
    cfire_tako_sqs_message* msgs;
    size_t                  len;
    size_t                  cap;
    size_t                  seq;
} cfire_tako_sqs_queue;

typedef struct cfire_tako_sqs_service_s {
    uint64_t              rc;
    cfire_tako_sqs_queue* queues;
    size_t                len;
    size_t                cap;
} cfire_tako_sqs_service_s;
typedef cfire_tako_sqs_service_s* cfire_tako_sqs_t;

typedef struct cfire_tako_testapp_s {
    uint64_t rc;
    uint64_t app_id;
} cfire_tako_testapp_s;
typedef cfire_tako_testapp_s* cfire_tako_testapp_t;

typedef struct cfire_tako_cb_box {
    cfire_closure_void      cl;
    struct cfire_tako_cb_box* next;
} cfire_tako_cb_box;

static cfire_tako_cb_box* g_cfire_tako_cb_head = NULL;

static inline void* cfire_tako_retain_cb(cfire_closure_void cl) {
    cfire_tako_cb_box* b = (cfire_tako_cb_box*)malloc(sizeof(cfire_tako_cb_box));
    if (!b) return NULL;
    b->cl = cl;
    b->next = g_cfire_tako_cb_head;
    g_cfire_tako_cb_head = b;
    return b;
}

static inline char* cfire_tako_dup_cstr(cfire_str_view sv) {
    char* p = (char*)malloc(sv.len + 1u);
    if (!p) return NULL;
    if (sv.ptr && sv.len > 0u) memcpy(p, sv.ptr, sv.len);
    p[sv.len] = '\0';
    return p;
}

static inline cfire_owned_str cfire_tako_buf_to_str(tako_buf_t res) {
    cfire_owned_str out = { NULL, 0u, 0u };
    if (res.data && res.len > 0) {
        out = cfire_owned_str_copy(res.data, (size_t)res.len);
    }
    tako_c_free(res);
    return out;
}

static inline cfire_error cfire_tako_take_err(tako_buf_t res, const char* fallback) {
    cfire_str_view sv;
    if (res.err && res.err[0] != '\0') {
        sv = (cfire_str_view){ res.err, strlen(res.err) };
    } else {
        sv = (cfire_str_view){ fallback, strlen(fallback) };
    }
    cfire_error e = cfire_error_make(res.status != 0 ? res.status : 1, sv);
    tako_c_free(res);
    return e;
}

static inline tako_buf_t cfire_tako_make_cb_err_buf(cfire_error* e, bool parse_status) {
    cfire_str_view msg = e ? cfire_c11_str_view_of(e->message) : (cfire_str_view){ "error", 5u };
    int32_t st = 500;
    if (parse_status && msg.ptr && msg.len >= 18u &&
        memcmp(msg.ptr, "__tako_status:", 14u) == 0 && msg.ptr[17] == ':') {
        char tmp[4];
        tmp[0] = msg.ptr[14]; tmp[1] = msg.ptr[15]; tmp[2] = msg.ptr[16]; tmp[3] = '\0';
        int32_t parsed = (int32_t)strtol(tmp, NULL, 10);
        if (parsed >= 400 && parsed <= 599) st = parsed;
        msg.ptr += 18u;
        msg.len -= 18u;
    }
    char* ce = cfire_tako_dup_cstr(msg);
    if (e) cfire_error_free(e);
    return (tako_buf_t){ .data = NULL, .len = 0, .status = st, .err = ce };
}

static inline cfire_owned_str cfire_tako_parse_query_param(cfire_str_view raw, cfire_str_view key) {
    if (!raw.ptr || raw.len == 0u || !key.ptr || key.len == 0u) return (cfire_owned_str){ NULL, 0u, 0u };
    size_t pos = 0u;
    while (pos < raw.len) {
        size_t amp = pos;
        while (amp < raw.len && raw.ptr[amp] != '&') ++amp;
        size_t eq = pos;
        while (eq < amp && raw.ptr[eq] != '=') ++eq;
        if (eq < amp && (eq - pos) == key.len && memcmp(raw.ptr + pos, key.ptr, key.len) == 0) {
            return cfire_owned_str_copy(raw.ptr + eq + 1u, amp - (eq + 1u));
        }
        if (amp == raw.len) break;
        pos = amp + 1u;
    }
    return (cfire_owned_str){ NULL, 0u, 0u };
}

static inline cfire_owned_str cfire_tako_extract_entity_id(cfire_str_view json_str) {
    cfire_json_value jv = { NULL };
    cfire_error err = { 0 };
    if (cfire_json_parse_dynamic(json_str, &jv, &err) != CFIRE_OK) {
        cfire_error_free(&err);
        return cfire_owned_str_copy("id", 2u);
    }
    if (!cfire_json_is_object(jv)) {
        cfire_json_release(&jv);
        return cfire_owned_str_copy("id", 2u);
    }
    static const char* const kCands[] = { "id", "code", "slug", "key", "from_slug" };
    for (size_t i = 0u; i < 5u; ++i) {
        cfire_json_value fv = { NULL };
        if (cfire_json_get_opt(jv, (cfire_str_view){ kCands[i], strlen(kCands[i]) }, &fv)) {
            if (cfire_json_is_string(fv)) {
                cfire_owned_str s = cfire_json_as_str_owned(fv);
                cfire_json_release(&fv);
                if (s.len > 0u) {
                    cfire_json_release(&jv);
                    return s;
                }
                cfire_owned_str_free(&s);
            } else {
                cfire_json_release(&fv);
            }
        }
    }
    cfire_json_release(&jv);
    return cfire_owned_str_copy("id", 2u);
}

static inline cfire_owned_str cfire_tako_req_param_str(uint64_t ctx_id, const char* kind, cfire_str_view name) {
    if (ctx_id == 0u) return (cfire_owned_str){ NULL, 0u, 0u };
    char* cn = cfire_tako_dup_cstr(name);
    tako_buf_t res = tako_c_req_param(ctx_id, kind, cn ? cn : "");
    free(cn);
    return cfire_tako_buf_to_str(res);
}

static inline cfire_owned_str cfire_tako_str_concat_parts(cfire_str_view a, cfire_str_view b, cfire_str_view c) {
    size_t tot = a.len + b.len + c.len;
    cfire_owned_str out = cfire_owned_str_alloc(tot);
    if (!out.ptr) return out;
    size_t off = 0u;
    if (a.ptr && a.len > 0u) { memcpy(out.ptr + off, a.ptr, a.len); off += a.len; }
    if (b.ptr && b.len > 0u) { memcpy(out.ptr + off, b.ptr, b.len); off += b.len; }
    if (c.ptr && c.len > 0u) { memcpy(out.ptr + off, c.ptr, c.len); off += c.len; }
    out.ptr[tot] = '\0';
    out.len = tot;
    return out;
}

static inline cfire_owned_str cfire_tako_status_msg(const char* prefix, cfire_str_view msg) {
    return cfire_tako_str_concat_parts((cfire_str_view){ prefix, strlen(prefix) }, msg, (cfire_str_view){ "", 0u });
}

static inline void cfire_tako_user_free(cfire_tako_user* u) {
    if (!u) return;
    cfire_owned_str_free(&u->id);
    cfire_owned_str_free(&u->email);
    cfire_owned_str_free(&u->name);
    cfire_owned_str_free(&u->provider);
    if (u->roles.ptr) {
        cfire_owned_str* rs = (cfire_owned_str*)u->roles.ptr;
        for (size_t i = 0u; i < u->roles.len; ++i) cfire_owned_str_free(&rs[i]);
        cfire_c11_vec_free_elems(&u->roles, sizeof(cfire_owned_str), _Alignof(cfire_owned_str));
    }
}
static inline cfire_tako_user cfire_tako_user_clone(cfire_tako_user u) {
    u.id = cfire_c11_str_copy_if_owned(u.id);
    u.email = cfire_c11_str_copy_if_owned(u.email);
    u.name = cfire_c11_str_copy_if_owned(u.name);
    u.provider = cfire_c11_str_copy_if_owned(u.provider);
    if (u.roles.ptr && u.roles.len > 0u) {
        cfire_owned_vec nv = cfire_c11_vec_alloc_exact(sizeof(cfire_owned_str), _Alignof(cfire_owned_str), u.roles.len, u.roles.len);
        cfire_owned_str* src = (cfire_owned_str*)u.roles.ptr;
        cfire_owned_str* dst = (cfire_owned_str*)nv.ptr;
        for (size_t i = 0u; i < u.roles.len; ++i) dst[i] = cfire_c11_str_copy_if_owned(src[i]);
        u.roles = nv;
    } else {
        u.roles = (cfire_owned_vec){ NULL, 0u, 0u };
    }
    return u;
}

static inline void cfire_tako_ctx_free(cfire_tako_ctx* c) {
    if (!c) return;
    if (c->has_user) cfire_tako_user_free(&c->current_user);
    cfire_owned_str_free(&c->request_host);
}
static inline cfire_tako_ctx cfire_tako_ctx_clone(cfire_tako_ctx c) {
    if (c.has_user) c.current_user = cfire_tako_user_clone(c.current_user);
    c.request_host = cfire_c11_str_copy_if_owned(c.request_host);
    return c;
}

static inline void cfire_tako_http_req_free(cfire_tako_http_req* r) {
    if (!r) return;
    cfire_owned_str_free(&r->method);
    cfire_owned_str_free(&r->path);
    cfire_owned_str_free(&r->raw_query);
    cfire_owned_str_free(&r->body);
}
static inline cfire_tako_http_req cfire_tako_http_req_clone(cfire_tako_http_req r) {
    r.method = cfire_c11_str_copy_if_owned(r.method);
    r.path = cfire_c11_str_copy_if_owned(r.path);
    r.raw_query = cfire_c11_str_copy_if_owned(r.raw_query);
    r.body = cfire_c11_str_copy_if_owned(r.body);
    return r;
}

static inline void cfire_tako_http_res_free(cfire_tako_http_res* r) {
    if (!r) return;
    cfire_owned_str_free(&r->body);
    cfire_owned_str_free(&r->content_type);
}
static inline cfire_tako_http_res cfire_tako_http_res_clone(cfire_tako_http_res r) {
    r.body = cfire_c11_str_copy_if_owned(r.body);
    r.content_type = cfire_c11_str_copy_if_owned(r.content_type);
    return r;
}

static inline void cfire_tako_blob_free(cfire_tako_blob* b) {
    if (!b) return;
    cfire_owned_str_free(&b->data);
    cfire_owned_str_free(&b->content_type);
    cfire_owned_str_free(&b->filename);
}
static inline cfire_tako_blob cfire_tako_blob_clone(cfire_tako_blob b) {
    b.data = cfire_c11_str_copy_if_owned(b.data);
    b.content_type = cfire_c11_str_copy_if_owned(b.content_type);
    b.filename = cfire_c11_str_copy_if_owned(b.filename);
    return b;
}

static inline void cfire_tako_webhook_req_free(cfire_tako_webhook_req* r) {
    if (!r) return;
    cfire_owned_str_free(&r->body);
    cfire_owned_str_free(&r->raw_query);
}
static inline cfire_tako_webhook_req cfire_tako_webhook_req_clone(cfire_tako_webhook_req r) {
    r.body = cfire_c11_str_copy_if_owned(r.body);
    r.raw_query = cfire_c11_str_copy_if_owned(r.raw_query);
    return r;
}

static inline void cfire_tako_query_free(cfire_tako_query* q) {
    if (!q) return;
    cfire_owned_str_free(&q->kind);
    cfire_owned_str_free(&q->order);
    if (q->filters.ptr) {
        cfire_tako_filter_clause* fs = (cfire_tako_filter_clause*)q->filters.ptr;
        for (size_t i = 0u; i < q->filters.len; ++i) {
            cfire_owned_str_free(&fs[i].field);
            cfire_owned_str_free(&fs[i].op);
            cfire_owned_str_free(&fs[i].val_json);
        }
        cfire_c11_vec_free_elems(&q->filters, sizeof(cfire_tako_filter_clause), _Alignof(cfire_tako_filter_clause));
    }
}
static inline cfire_tako_query cfire_tako_query_clone(cfire_tako_query q) {
    q.kind = cfire_c11_str_copy_if_owned(q.kind);
    q.order = cfire_c11_str_copy_if_owned(q.order);
    if (q.filters.ptr && q.filters.len > 0u) {
        cfire_owned_vec nv = cfire_c11_vec_alloc_exact(sizeof(cfire_tako_filter_clause), _Alignof(cfire_tako_filter_clause), q.filters.len, q.filters.len);
        cfire_tako_filter_clause* src = (cfire_tako_filter_clause*)q.filters.ptr;
        cfire_tako_filter_clause* dst = (cfire_tako_filter_clause*)nv.ptr;
        for (size_t i = 0u; i < q.filters.len; ++i) {
            dst[i].field = cfire_c11_str_copy_if_owned(src[i].field);
            dst[i].op = cfire_c11_str_copy_if_owned(src[i].op);
            dst[i].val_json = cfire_c11_str_copy_if_owned(src[i].val_json);
        }
        q.filters = nv;
    } else {
        q.filters = (cfire_owned_vec){ NULL, 0u, 0u };
    }
    return q;
}

static inline void cfire_tako_query_add_filter(cfire_tako_query* q, cfire_str_view field, cfire_str_view op, cfire_owned_str val_json) {
    if (!q) { cfire_owned_str_free(&val_json); return; }
    size_t n = q->filters.len;
    if (n >= q->filters.cap) {
        size_t nc = q->filters.cap == 0u ? 4u : q->filters.cap * 2u;
        q->filters.ptr = cfire_realloc(q->filters.ptr, q->filters.cap * sizeof(cfire_tako_filter_clause), nc * sizeof(cfire_tako_filter_clause), _Alignof(cfire_tako_filter_clause));
        q->filters.cap = nc;
    }
    cfire_tako_filter_clause* arr = (cfire_tako_filter_clause*)q->filters.ptr;
    arr[n].field = cfire_owned_str_copy(field.ptr ? field.ptr : "", field.len);
    arr[n].op = cfire_owned_str_copy(op.ptr ? op.ptr : "", op.len);
    arr[n].val_json = val_json;
    q->filters.len = n + 1u;
}

static inline cfire_owned_str cfire_tako_query_build_spec(const cfire_tako_query* q) {
    cfire_c11_fmt_buf fb = cfire_c11_fmt_buf_init();
    cfire_c11_fmt_buf_append_bytes(&fb, "{\"filters\":[", 12u);
    if (q && q->filters.ptr) {
        cfire_tako_filter_clause* fs = (cfire_tako_filter_clause*)q->filters.ptr;
        for (size_t i = 0u; i < q->filters.len; ++i) {
            if (i > 0u) cfire_c11_fmt_buf_append_bytes(&fb, ",", 1u);
            cfire_owned_str ef = cfire_json_escape_string(cfire_c11_str_view_of(fs[i].field));
            cfire_owned_str eo = cfire_json_escape_string(cfire_c11_str_view_of(fs[i].op));
            cfire_c11_fmt_buf_append_bytes(&fb, "{\"field\":\"", 10u);
            cfire_c11_fmt_buf_append_bytes(&fb, ef.ptr ? ef.ptr : "", ef.len);
            cfire_c11_fmt_buf_append_bytes(&fb, "\",\"op\":\"", 8u);
            cfire_c11_fmt_buf_append_bytes(&fb, eo.ptr ? eo.ptr : "", eo.len);
            cfire_c11_fmt_buf_append_bytes(&fb, "\",\"value\":", 10u);
            cfire_c11_fmt_buf_append_bytes(&fb, fs[i].val_json.ptr ? fs[i].val_json.ptr : "null", fs[i].val_json.ptr ? fs[i].val_json.len : 4u);
            cfire_c11_fmt_buf_append_bytes(&fb, "}", 1u);
            cfire_owned_str_free(&ef);
            cfire_owned_str_free(&eo);
        }
    }
    cfire_c11_fmt_buf_append_bytes(&fb, "],\"order\":\"", 11u);
    if (q) {
        cfire_owned_str eord = cfire_json_escape_string(cfire_c11_str_view_of(q->order));
        cfire_c11_fmt_buf_append_bytes(&fb, eord.ptr ? eord.ptr : "", eord.len);
        cfire_owned_str_free(&eord);
    }
    cfire_c11_fmt_buf_append_bytes(&fb, "\",\"limit\":", 10u);
    char lbuf[32];
    int lln = snprintf(lbuf, sizeof(lbuf), "%d}", q ? (int)q->limit : 0);
    if (lln > 0) cfire_c11_fmt_buf_append_bytes(&fb, lbuf, (size_t)lln);
    return cfire_c11_fmt_buf_finish(&fb);
}

static inline void cfire_tako_disk_free(cfire_tako_disk* d) {
    if (!d) return;
    cfire_owned_str_free(&d->name);
    cfire_owned_str_free(&d->opts.size_limit);
}
static inline cfire_tako_disk cfire_tako_disk_clone(cfire_tako_disk d) {
    d.name = cfire_c11_str_copy_if_owned(d.name);
    d.opts.size_limit = cfire_c11_str_copy_if_owned(d.opts.size_limit);
    return d;
}

static inline void cfire_tako_site_free(cfire_tako_site* s) {
    if (!s) return;
    cfire_owned_str_free(&s->dir);
    cfire_owned_str_free(&s->opts.build);
    cfire_owned_str_free(&s->opts.build_out);
}
static inline cfire_tako_site cfire_tako_site_clone(cfire_tako_site s) {
    s.dir = cfire_c11_str_copy_if_owned(s.dir);
    s.opts.build = cfire_c11_str_copy_if_owned(s.opts.build);
    s.opts.build_out = cfire_c11_str_copy_if_owned(s.opts.build_out);
    return s;
}

static inline void cfire_tako_service_opts_free(cfire_tako_service_opts* s) {
    if (!s) return;
    cfire_owned_str_free(&s->profile);
    cfire_owned_str_free(&s->domain);
    if (s->domains.ptr) {
        cfire_owned_str* ds = (cfire_owned_str*)s->domains.ptr;
        for (size_t i = 0u; i < s->domains.len; ++i) cfire_owned_str_free(&ds[i]);
        cfire_c11_vec_free_elems(&s->domains, sizeof(cfire_owned_str), _Alignof(cfire_owned_str));
    }
}
static inline cfire_tako_service_opts cfire_tako_service_opts_clone(cfire_tako_service_opts s) {
    s.profile = cfire_c11_str_copy_if_owned(s.profile);
    s.domain = cfire_c11_str_copy_if_owned(s.domain);
    if (s.domains.ptr && s.domains.len > 0u) {
        cfire_owned_vec nv = cfire_c11_vec_alloc_exact(sizeof(cfire_owned_str), _Alignof(cfire_owned_str), s.domains.len, s.domains.len);
        cfire_owned_str* src = (cfire_owned_str*)s.domains.ptr;
        cfire_owned_str* dst = (cfire_owned_str*)nv.ptr;
        for (size_t i = 0u; i < s.domains.len; ++i) dst[i] = cfire_c11_str_copy_if_owned(src[i]);
        s.domains = nv;
    } else {
        s.domains = (cfire_owned_vec){ NULL, 0u, 0u };
    }
    return s;
}

static inline void cfire_tako_s3_object_free(cfire_tako_s3_object* o) {
    if (!o) return;
    cfire_owned_str_free(&o->Body);
    cfire_owned_str_free(&o->ContentType);
    cfire_owned_str_free(&o->ETag);
}
static inline cfire_tako_s3_object cfire_tako_s3_object_clone(cfire_tako_s3_object o) {
    o.Body = cfire_c11_str_copy_if_owned(o.Body);
    o.ContentType = cfire_c11_str_copy_if_owned(o.ContentType);
    o.ETag = cfire_c11_str_copy_if_owned(o.ETag);
    return o;
}

static inline void cfire_tako_sqs_message_free(cfire_tako_sqs_message* m) {
    if (!m) return;
    cfire_owned_str_free(&m->MessageId);
    cfire_owned_str_free(&m->Body);
}
static inline cfire_tako_sqs_message cfire_tako_sqs_message_clone(cfire_tako_sqs_message m) {
    m.MessageId = cfire_c11_str_copy_if_owned(m.MessageId);
    m.Body = cfire_c11_str_copy_if_owned(m.Body);
    return m;
}

static inline cfire_tako_testapp_t cfire_tako_testapp_new(void) {
    cfire_tako_testapp_t a = (cfire_tako_testapp_t)cfire_alloc(sizeof(cfire_tako_testapp_s), _Alignof(cfire_tako_testapp_s));
    if (!a) return NULL;
    a->rc = 1u;
    a->app_id = tako_c_testapp_new();
    return a;
}
static inline void cfire_tako_testapp_retain(cfire_tako_testapp_t a) {
    if (a) cfire_arc_retain(&a->rc);
}
static inline void cfire_tako_testapp_close(cfire_tako_testapp_t a) {
    if (a && a->app_id != 0u) {
        tako_c_testapp_close(a->app_id);
        a->app_id = 0u;
    }
}
static inline void cfire_tako_testapp_release(cfire_tako_testapp_t a) {
    if (!a) return;
    if (cfire_arc_release(&a->rc)) {
        cfire_tako_testapp_close(a);
        cfire_free(a, sizeof(cfire_tako_testapp_s), _Alignof(cfire_tako_testapp_s));
    }
}

static inline cfire_tako_s3_t cfire_tako_s3_new(void) {
    cfire_tako_s3_t s = (cfire_tako_s3_t)cfire_alloc(sizeof(cfire_tako_s3_service_s), _Alignof(cfire_tako_s3_service_s));
    if (!s) return NULL;
    s->rc = 1u; s->buckets = NULL; s->len = 0u; s->cap = 0u;
    return s;
}
static inline void cfire_tako_s3_retain(cfire_tako_s3_t s) { if (s) cfire_arc_retain(&s->rc); }
static inline void cfire_tako_s3_release(cfire_tako_s3_t s) {
    if (!s) return;
    if (cfire_arc_release(&s->rc)) {
        for (size_t i = 0u; i < s->len; ++i) {
            cfire_owned_str_free(&s->buckets[i].name);
            for (size_t j = 0u; j < s->buckets[i].len; ++j) {
                cfire_owned_str_free(&s->buckets[i].entries[j].key);
                cfire_tako_s3_object_free(&s->buckets[i].entries[j].obj);
            }
            if (s->buckets[i].entries) free(s->buckets[i].entries);
        }
        if (s->buckets) free(s->buckets);
        cfire_free(s, sizeof(cfire_tako_s3_service_s), _Alignof(cfire_tako_s3_service_s));
    }
}
static inline cfire_tako_s3_bucket* cfire_tako_s3_find_bucket(cfire_tako_s3_t s, cfire_str_view name, bool create) {
    if (!s) return NULL;
    for (size_t i = 0u; i < s->len; ++i) {
        if (s->buckets[i].name.len == name.len &&
            (name.len == 0u || memcmp(s->buckets[i].name.ptr, name.ptr, name.len) == 0)) {
            return &s->buckets[i];
        }
    }
    if (!create) return NULL;
    if (s->len >= s->cap) {
        size_t nc = s->cap == 0u ? 4u : s->cap * 2u;
        s->buckets = (cfire_tako_s3_bucket*)realloc(s->buckets, nc * sizeof(cfire_tako_s3_bucket));
        s->cap = nc;
    }
    cfire_tako_s3_bucket* b = &s->buckets[s->len++];
    b->name = cfire_owned_str_copy(name.ptr ? name.ptr : "", name.len);
    b->entries = NULL; b->len = 0u; b->cap = 0u;
    return b;
}
static inline void cfire_tako_s3_create_bucket(cfire_tako_s3_t s, cfire_str_view name) {
    cfire_tako_s3_bucket* b = cfire_tako_s3_find_bucket(s, name, true);
    if (!b) return;
    for (size_t j = 0u; j < b->len; ++j) {
        cfire_owned_str_free(&b->entries[j].key);
        cfire_tako_s3_object_free(&b->entries[j].obj);
    }
    b->len = 0u;
}
static inline cfire_owned_str cfire_tako_s3_put_object(cfire_tako_s3_t s, cfire_str_view bucket, cfire_str_view key, cfire_str_view data, cfire_str_view ctype) {
    cfire_tako_s3_bucket* b = cfire_tako_s3_find_bucket(s, bucket, true);
    char ebuf[64];
    int eln = snprintf(ebuf, sizeof(ebuf), "\"etag-mock-%zu\"", data.len);
    cfire_owned_str etag = cfire_owned_str_copy(ebuf, eln > 0 ? (size_t)eln : 0u);
    if (!b) return etag;
    for (size_t j = 0u; j < b->len; ++j) {
        if (b->entries[j].key.len == key.len &&
            (key.len == 0u || memcmp(b->entries[j].key.ptr, key.ptr, key.len) == 0)) {
            cfire_tako_s3_object_free(&b->entries[j].obj);
            b->entries[j].obj.Body = cfire_owned_str_copy(data.ptr ? data.ptr : "", data.len);
            b->entries[j].obj.ContentType = cfire_owned_str_copy(ctype.ptr ? ctype.ptr : "", ctype.len);
            b->entries[j].obj.ETag = cfire_c11_str_copy_if_owned(etag);
            return etag;
        }
    }
    if (b->len >= b->cap) {
        size_t nc = b->cap == 0u ? 4u : b->cap * 2u;
        b->entries = (cfire_tako_s3_entry*)realloc(b->entries, nc * sizeof(cfire_tako_s3_entry));
        b->cap = nc;
    }
    cfire_tako_s3_entry* e = &b->entries[b->len++];
    e->key = cfire_owned_str_copy(key.ptr ? key.ptr : "", key.len);
    e->obj.Body = cfire_owned_str_copy(data.ptr ? data.ptr : "", data.len);
    e->obj.ContentType = cfire_owned_str_copy(ctype.ptr ? ctype.ptr : "", ctype.len);
    e->obj.ETag = cfire_c11_str_copy_if_owned(etag);
    return etag;
}
static inline bool cfire_tako_s3_get_object(cfire_tako_s3_t s, cfire_str_view bucket, cfire_str_view key, cfire_tako_s3_object* out_obj, cfire_error* out_err) {
    cfire_tako_s3_bucket* b = cfire_tako_s3_find_bucket(s, bucket, false);
    if (!b) {
        *out_err = cfire_error_make(1, (cfire_str_view){ "bucket not found", 16u });
        return false;
    }
    for (size_t j = 0u; j < b->len; ++j) {
        if (b->entries[j].key.len == key.len &&
            (key.len == 0u || memcmp(b->entries[j].key.ptr, key.ptr, key.len) == 0)) {
            *out_obj = cfire_tako_s3_object_clone(b->entries[j].obj);
            return true;
        }
    }
    *out_err = cfire_error_make(1, (cfire_str_view){ "key not found", 13u });
    return false;
}

static inline cfire_tako_sqs_t cfire_tako_sqs_new(void) {
    cfire_tako_sqs_t s = (cfire_tako_sqs_t)cfire_alloc(sizeof(cfire_tako_sqs_service_s), _Alignof(cfire_tako_sqs_service_s));
    if (!s) return NULL;
    s->rc = 1u; s->queues = NULL; s->len = 0u; s->cap = 0u;
    return s;
}
static inline void cfire_tako_sqs_retain(cfire_tako_sqs_t s) { if (s) cfire_arc_retain(&s->rc); }
static inline void cfire_tako_sqs_release(cfire_tako_sqs_t s) {
    if (!s) return;
    if (cfire_arc_release(&s->rc)) {
        for (size_t i = 0u; i < s->len; ++i) {
            cfire_owned_str_free(&s->queues[i].url);
            for (size_t j = 0u; j < s->queues[i].len; ++j) cfire_tako_sqs_message_free(&s->queues[i].msgs[j]);
            if (s->queues[i].msgs) free(s->queues[i].msgs);
        }
        if (s->queues) free(s->queues);
        cfire_free(s, sizeof(cfire_tako_sqs_service_s), _Alignof(cfire_tako_sqs_service_s));
    }
}
static inline cfire_tako_sqs_queue* cfire_tako_sqs_find_queue(cfire_tako_sqs_t s, cfire_str_view url, bool create) {
    if (!s) return NULL;
    for (size_t i = 0u; i < s->len; ++i) {
        if (s->queues[i].url.len == url.len &&
            (url.len == 0u || memcmp(s->queues[i].url.ptr, url.ptr, url.len) == 0)) {
            return &s->queues[i];
        }
    }
    if (!create) return NULL;
    if (s->len >= s->cap) {
        size_t nc = s->cap == 0u ? 4u : s->cap * 2u;
        s->queues = (cfire_tako_sqs_queue*)realloc(s->queues, nc * sizeof(cfire_tako_sqs_queue));
        s->cap = nc;
    }
    cfire_tako_sqs_queue* q = &s->queues[s->len++];
    q->url = cfire_owned_str_copy(url.ptr ? url.ptr : "", url.len);
    q->msgs = NULL; q->len = 0u; q->cap = 0u; q->seq = 0u;
    return q;
}
static inline cfire_owned_str cfire_tako_sqs_create_queue(cfire_tako_sqs_t s, cfire_str_view name) {
    cfire_owned_str url = cfire_tako_status_msg("https://sqs.mock.internal/123456789012/", name);
    cfire_tako_sqs_queue* q = cfire_tako_sqs_find_queue(s, cfire_c11_str_view_of(url), true);
    if (q) {
        for (size_t j = 0u; j < q->len; ++j) cfire_tako_sqs_message_free(&q->msgs[j]);
        q->len = 0u;
    }
    return url;
}
static inline cfire_owned_str cfire_tako_sqs_send_message(cfire_tako_sqs_t s, cfire_str_view url, cfire_str_view body) {
    cfire_tako_sqs_queue* q = cfire_tako_sqs_find_queue(s, url, true);
    char mbuf[64];
    size_t idx = q ? (q->len + 1u) : 1u;
    int mln = snprintf(mbuf, sizeof(mbuf), "msg-%zu", idx);
    cfire_owned_str mid = cfire_owned_str_copy(mbuf, mln > 0 ? (size_t)mln : 0u);
    if (!q) return mid;
    if (q->len >= q->cap) {
        size_t nc = q->cap == 0u ? 4u : q->cap * 2u;
        q->msgs = (cfire_tako_sqs_message*)realloc(q->msgs, nc * sizeof(cfire_tako_sqs_message));
        q->cap = nc;
    }
    cfire_tako_sqs_message* m = &q->msgs[q->len++];
    m->MessageId = cfire_c11_str_copy_if_owned(mid);
    m->Body = cfire_owned_str_copy(body.ptr ? body.ptr : "", body.len);
    return mid;
}
static inline cfire_owned_vec cfire_tako_sqs_receive(cfire_tako_sqs_t s, cfire_str_view url, int32_t max_msgs) {
    cfire_tako_sqs_queue* q = cfire_tako_sqs_find_queue(s, url, false);
    if (!q || q->len == 0u || max_msgs <= 0) return (cfire_owned_vec){ NULL, 0u, 0u };
    size_t take = (size_t)max_msgs < q->len ? (size_t)max_msgs : q->len;
    cfire_owned_vec out = cfire_c11_vec_alloc_exact(sizeof(cfire_tako_sqs_message), _Alignof(cfire_tako_sqs_message), take, take);
    cfire_tako_sqs_message* dst = (cfire_tako_sqs_message*)out.ptr;
    for (size_t i = 0u; i < take; ++i) dst[i] = q->msgs[i];
    if (take < q->len) {
        memmove(q->msgs, q->msgs + take, (q->len - take) * sizeof(cfire_tako_sqs_message));
    }
    q->len -= take;
    return out;
}
)C11TAKO";
    }

