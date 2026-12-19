#pragma once
// runtime/abi/cfire_net_http_abi.h — C11 ABI for core:net/http & core:net/websocket (libcfire_net_http.a)

#include "../cfire_abi.h"
#include "cfire_net_tcp_abi.h"
#include "cfire_net_tls_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cfire_http_assembler_s* cfire_http_assembler_t;
typedef struct cfire_http_sessions_s* cfire_http_sessions_t;
typedef struct cfire_http_server_s* cfire_http_server_t;
typedef struct cfire_http_router_s* cfire_http_router_t;
typedef struct cfire_ws_server_s* cfire_ws_server_t;
// Note: cfire_ws_conn_t is already declared in cfire_abi.h via CFIRE_DEFINE_HANDLE(cfire_ws_conn_t).

// Packed key/value pairs format in cfire_owned_bytes:
//   [uint32_t count] followed by count * ([uint32_t klen][k bytes][uint32_t vlen][v bytes])
typedef struct cfire_http_req_wire {
    cfire_owned_str method;
    cfire_owned_str path;
    cfire_owned_str raw_query;
    cfire_owned_str body;
    cfire_owned_str remote_addr;
    cfire_owned_bytes packed_headers;
    cfire_owned_bytes packed_query_params;
    cfire_owned_bytes packed_params;
} cfire_http_req_wire;

typedef struct cfire_http_resp_wire {
    int status_code;
    cfire_owned_str status_text;
    cfire_owned_str body;
    cfire_owned_bytes packed_headers;
} cfire_http_resp_wire;

typedef struct cfire_http_server_limits {
    int header_timeout_ms;
    int body_timeout_ms;
    int keepalive_timeout_ms;
    size_t max_header_bytes;
    size_t max_body_bytes;
    size_t workers;
    size_t max_connections;
    size_t max_pending;
    size_t max_requests_per_conn;
    size_t max_websockets;
} cfire_http_server_limits;

typedef struct cfire_ws_server_limits {
    int header_timeout_ms;
    size_t max_header_bytes;
    size_t max_frame_size;
    size_t max_websockets;
} cfire_ws_server_limits;

void cfire_http_req_wire_free(cfire_http_req_wire* r);
void cfire_http_resp_wire_free(cfire_http_resp_wire* r);

void cfire_http_status_text(int code, cfire_owned_str* out);
void cfire_http_strip_crlf(const char* s, size_t len, cfire_owned_str* out);
int cfire_http_is_reserved_header(const char* lower_name, size_t len);
void cfire_http_decode_chunked_body(const char* s, size_t len, cfire_owned_str* out);

int cfire_http_parse_response(const char* raw, size_t len, cfire_http_resp_wire* out, cfire_error* out_err);
int cfire_http_parse_request(const char* raw, size_t len, cfire_http_req_wire* out, cfire_error* out_err);

void cfire_http_response_to_wire(
    int status_code,
    const char* status_text,
    size_t status_text_len,
    const char* body,
    size_t body_len,
    const uint8_t* packed_headers,
    size_t packed_headers_len,
    int keep_alive,
    cfire_owned_str* out_wire
);

// RequestAssembler state machine
cfire_http_assembler_t cfire_http_assembler_create(size_t max_body_bytes, size_t max_header_bytes);
void cfire_http_assembler_destroy(cfire_http_assembler_t as);
void cfire_http_assembler_feed(cfire_http_assembler_t as, const char* data, size_t len);
// Returns 0 = NeedMore, 1 = Ready, 2 = Error
int cfire_http_assembler_step(cfire_http_assembler_t as);
void cfire_http_assembler_take(cfire_http_assembler_t as, cfire_http_req_wire* out);
int cfire_http_assembler_keep_alive(cfire_http_assembler_t as);
int cfire_http_assembler_started(cfire_http_assembler_t as);
int cfire_http_assembler_headers_done(cfire_http_assembler_t as);
int cfire_http_assembler_error_status(cfire_http_assembler_t as);
void cfire_http_assembler_error_message(cfire_http_assembler_t as, cfire_owned_str* out);
void cfire_http_assembler_eof_error(cfire_http_assembler_t as, int* out_code, cfire_owned_str* out_msg);
void cfire_http_assembler_take_tail(cfire_http_assembler_t as, cfire_owned_bytes* out);

int cfire_http_read_next_request(
    cfire_tcp_conn_t conn,
    cfire_http_assembler_t as,
    const cfire_http_server_limits* lim,
    cfire_http_req_wire* out,
    cfire_error* out_err
);

int cfire_http_read_request(
    cfire_tcp_conn_t conn,
    const cfire_http_server_limits* lim,
    cfire_http_req_wire* out,
    cfire_error* out_err
);

// Client HTTP request / Apple NSURLSession / SSE streaming
int cfire_http_request(
    const char* method,
    size_t method_len,
    const char* url,
    size_t url_len,
    const char* body,
    size_t body_len,
    const char* content_type,
    size_t ct_len,
    const uint8_t* packed_headers,
    size_t packed_headers_len,
    int verify_peer,
    const char* ca_file,
    size_t ca_len,
    int64_t timeout_ms,
    size_t max_response_bytes,
    cfire_http_resp_wire* out_resp,
    cfire_error* out_err
);

int cfire_http_request_apple_foundation(
    const char* method,
    size_t method_len,
    const char* url,
    size_t url_len,
    const char* body,
    size_t body_len,
    const char* content_type,
    size_t ct_len,
    const uint8_t* packed_headers,
    size_t packed_headers_len,
    int64_t timeout_ms,
    size_t max_response_bytes,
    cfire_http_resp_wire* out_resp,
    cfire_error* out_err
);

typedef int (*cfire_http_sse_event_cb)(
    void* user_ctx,
    const char* event_ptr,
    size_t event_len,
    const char* id_ptr,
    size_t id_len,
    const char* data_ptr,
    size_t data_len
);

int cfire_http_post_sse(
    const char* url,
    size_t url_len,
    const char* body,
    size_t body_len,
    const uint8_t* packed_headers,
    size_t packed_headers_len,
    int verify_peer,
    const char* ca_file,
    size_t ca_len,
    int64_t timeout_ms,
    cfire_http_sse_event_cb on_event,
    void* user_ctx,
    cfire_http_resp_wire* out_resp,
    cfire_error* out_err
);

// SessionThreads
cfire_http_sessions_t cfire_http_sessions_create(void);
void cfire_http_sessions_destroy(cfire_http_sessions_t s);
int cfire_http_sessions_start(cfire_http_sessions_t s, size_t cap, cfire_close_guard_t guard, cfire_closure_void fn);
void cfire_http_sessions_shutdown_all(cfire_http_sessions_t s);
void cfire_http_sessions_join_all(cfire_http_sessions_t s);
size_t cfire_http_sessions_live(cfire_http_sessions_t s);

// HttpServer
typedef void (*cfire_http_srv_req_cb)(void* ctx, const cfire_http_req_wire* req, cfire_http_resp_wire* out_resp);
typedef int (*cfire_http_srv_is_ws_cb)(void* ctx, const cfire_http_req_wire* req);
typedef int (*cfire_http_srv_ws_dispatch_cb)(void* ctx, const cfire_http_req_wire* req, cfire_tcp_conn_t conn);

typedef struct cfire_http_handler_vtable {
    void* ctx;
    cfire_http_srv_req_cb on_req;
    cfire_http_srv_is_ws_cb is_ws;
    cfire_http_srv_ws_dispatch_cb dispatch_ws;
    void (*drop)(void*);
} cfire_http_handler_vtable;

cfire_http_server_t cfire_http_server_create(cfire_tcp_listener_t listener, cfire_tls_ctx_t tls_ctx);
void cfire_http_server_destroy(cfire_http_server_t srv);
uint16_t cfire_http_server_port(cfire_http_server_t srv);
int cfire_http_server_is_tls(cfire_http_server_t srv);
void cfire_http_server_enable_tls(cfire_http_server_t srv, cfire_tls_ctx_t tls_ctx);
int cfire_http_server_enable_tls_files(cfire_http_server_t srv, const char* cert, size_t cert_len, const char* key, size_t key_len, cfire_error* out_err);
int cfire_http_server_enable_tls_pem(cfire_http_server_t srv, const char* cert, size_t cert_len, const char* key, size_t key_len, cfire_error* out_err);
void cfire_http_server_set_limits(cfire_http_server_t srv, const cfire_http_server_limits* lim);
void cfire_http_server_get_limits(cfire_http_server_t srv, cfire_http_server_limits* out);
size_t cfire_http_server_websocket_sessions(cfire_http_server_t srv);
void cfire_http_server_stop(cfire_http_server_t srv);
void cfire_http_server_serve_once(cfire_http_server_t srv, cfire_http_handler_vtable handler);
void cfire_http_server_listen_and_serve(cfire_http_server_t srv, cfire_http_handler_vtable handler);
void cfire_http_server_serve_in_background(cfire_http_server_t srv, cfire_http_handler_vtable handler);

// WebSocket codec, Conn, and Server
void cfire_ws_compute_accept_key(const char* key, size_t len, cfire_owned_str* out);
void cfire_ws_generate_nonce(cfire_owned_str* out);
void cfire_ws_encode_frame(uint8_t opcode, int fin, const uint8_t* payload, size_t len, int mask, cfire_owned_bytes* out);
int cfire_ws_decode_frame(
    int fd,
    void* tls_ssl,
    cfire_close_guard_t guard,
    size_t max_frame_size,
    uint8_t* out_opcode,
    int* out_fin,
    cfire_owned_bytes* out_payload,
    cfire_error* out_err
);

cfire_ws_conn_t cfire_ws_conn_from_fd(int fd, int owning);
int cfire_ws_conn_pair(cfire_ws_conn_t* out_a, cfire_ws_conn_t* out_b, cfire_error* out_err);
int cfire_ws_conn_upgrade_tcp(const cfire_http_req_wire* req, cfire_tcp_conn_t conn, cfire_ws_conn_t* out_ws, cfire_error* out_err);
int cfire_ws_conn_upgrade_fd(const cfire_http_req_wire* req, int fd, void* tls_ssl, void* tls_ctx, cfire_close_guard_t guard, cfire_ws_conn_t* out_ws, cfire_error* out_err);
int cfire_ws_conn_connect(
    const char* url,
    size_t url_len,
    const uint8_t* packed_headers,
    size_t packed_headers_len,
    int verify_peer,
    const char* ca_file,
    size_t ca_len,
    int64_t timeout_ms,
    cfire_ws_conn_t* out_ws,
    cfire_error* out_err
);

void cfire_ws_conn_destroy(cfire_ws_conn_t ws);
int cfire_ws_conn_fd(cfire_ws_conn_t ws);
int cfire_ws_conn_is_open(cfire_ws_conn_t ws);
int cfire_ws_conn_is_tls(cfire_ws_conn_t ws);
int cfire_ws_conn_recv_binary(cfire_ws_conn_t ws, cfire_owned_bytes* out, cfire_error* out_err);
void cfire_ws_conn_set_timeout_ms(cfire_ws_conn_t ws, int ms);
void cfire_ws_conn_set_max_frame_size(cfire_ws_conn_t ws, size_t cap);
void cfire_ws_conn_set_close_guard(cfire_ws_conn_t ws, cfire_close_guard_t guard);
int cfire_ws_conn_send_text(cfire_ws_conn_t ws, const char* data, size_t len, cfire_error* out_err);
int cfire_ws_conn_send_binary(cfire_ws_conn_t ws, const uint8_t* data, size_t len, cfire_error* out_err);
int cfire_ws_conn_ping(cfire_ws_conn_t ws, const char* data, size_t len, cfire_error* out_err);
int cfire_ws_conn_pong(cfire_ws_conn_t ws, const char* data, size_t len, cfire_error* out_err);
int cfire_ws_conn_recv_frame(cfire_ws_conn_t ws, uint8_t* out_opcode, int* out_fin, cfire_owned_bytes* out_payload, cfire_error* out_err);
int cfire_ws_conn_recv_text(cfire_ws_conn_t ws, cfire_owned_str* out, cfire_error* out_err);
void cfire_ws_conn_close(cfire_ws_conn_t ws, uint16_t code, const char* reason, size_t reason_len);

typedef struct cfire_ws_handler_vtable {
    void* ctx;
    void (*on_session)(void* ctx, const cfire_http_req_wire* req, cfire_ws_conn_t ws);
    void (*drop)(void*);
} cfire_ws_handler_vtable;

cfire_ws_server_t cfire_ws_server_create(cfire_tcp_listener_t listener, cfire_tls_ctx_t tls_ctx);
void cfire_ws_server_destroy(cfire_ws_server_t srv);
uint16_t cfire_ws_server_port(cfire_ws_server_t srv);
int cfire_ws_server_is_tls(cfire_ws_server_t srv);
void cfire_ws_server_set_limits(cfire_ws_server_t srv, const cfire_ws_server_limits* lim);
size_t cfire_ws_server_sessions(cfire_ws_server_t srv);
void cfire_ws_server_stop(cfire_ws_server_t srv);
void cfire_ws_server_serve_once(cfire_ws_server_t srv, cfire_ws_handler_vtable handler);
void cfire_ws_server_listen_and_serve(cfire_ws_server_t srv, cfire_ws_handler_vtable handler);
void cfire_ws_server_serve_in_background(cfire_ws_server_t srv, cfire_ws_handler_vtable handler);

// Pure C11 Router & Server-Bind / Trampoline Adapters (Wave 6B-3)
typedef void (*cfire_http_route_tramp)(void (*fn_ptr)(void*), void* ctx, const cfire_http_req_wire* req, cfire_http_resp_wire* out_resp);
typedef int (*cfire_http_mw_tramp)(void (*fn_ptr)(void*), void* ctx, cfire_http_req_wire* req, cfire_http_resp_wire* out_early_resp);
typedef void (*cfire_http_ws_route_tramp)(void (*fn_ptr)(void*), void* ctx, const cfire_http_req_wire* req, cfire_ws_conn_t ws);

cfire_http_router_t cfire_http_router_create(void);
cfire_http_router_t cfire_http_router_retain(cfire_http_router_t r);
void cfire_http_router_release(cfire_http_router_t r);
void cfire_http_router_add_route(
    cfire_http_router_t r,
    const char* method,
    size_t method_len,
    const char* pattern,
    size_t pattern_len,
    cfire_http_route_tramp tramp,
    cfire_closure_void cl
);
void cfire_http_router_add_ws_route(
    cfire_http_router_t r,
    const char* pattern,
    size_t pattern_len,
    cfire_http_ws_route_tramp tramp,
    cfire_closure_void cl
);
void cfire_http_router_add_middleware(cfire_http_router_t r, cfire_http_mw_tramp tramp, cfire_closure_void cl);
void cfire_http_router_set_not_found(cfire_http_router_t r, cfire_http_route_tramp tramp, cfire_closure_void cl);
void cfire_http_router_dispatch(cfire_http_router_t r, const cfire_http_req_wire* req, cfire_http_resp_wire* out_resp);
cfire_http_handler_vtable cfire_http_router_to_handler(cfire_http_router_t r);
cfire_http_handler_vtable cfire_http_closure_to_handler(cfire_http_route_tramp tramp, cfire_closure_void cl);

int cfire_http_server_bind(
    uint16_t port,
    const char* host,
    size_t host_len,
    const char* cert_file,
    size_t cert_file_len,
    const char* key_file,
    size_t key_file_len,
    const char* cert_pem,
    size_t cert_pem_len,
    const char* key_pem,
    size_t key_pem_len,
    cfire_http_server_t* out_srv,
    cfire_error* out_err
);

int cfire_ws_server_bind(
    uint16_t port,
    const char* host,
    size_t host_len,
    const char* cert_file,
    size_t cert_file_len,
    const char* key_file,
    size_t key_file_len,
    const char* cert_pem,
    size_t cert_pem_len,
    const char* key_pem,
    size_t key_pem_len,
    cfire_ws_server_t* out_srv,
    cfire_error* out_err
);
int cfire_ws_server_enable_tls_files(cfire_ws_server_t srv, const char* cert, size_t cert_len, const char* key, size_t key_len, cfire_error* out_err);
int cfire_ws_server_enable_tls_pem(cfire_ws_server_t srv, const char* cert, size_t cert_len, const char* key, size_t key_len, cfire_error* out_err);
int cfire_ws_server_accept(cfire_ws_server_t srv, cfire_ws_conn_t* out_ws, cfire_error* out_err);
cfire_ws_handler_vtable cfire_ws_closure_to_handler(cfire_http_ws_route_tramp tramp, cfire_closure_void cl);

#ifdef __cplusplus
} // extern "C"
#endif
