#pragma once
// runtime/abi/cfire_net_ipc_abi.h — C11 ABI for core:net/ipc (libcfire_net_ipc.a)

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

// Reuses cfire_ipc_conn_t and cfire_ipc_server_t from cfire_abi.h.
typedef struct cfire_ipc_peer_cred {
    int64_t pid;
    int same_user;
    int64_t uid;
    int64_t gid;
} cfire_ipc_peer_cred;

void cfire_ipc_endpoint(const char* name, size_t len, cfire_owned_str* out);

int cfire_ipc_listen(const char* ep, size_t len, cfire_ipc_server_t* out_srv, cfire_error* out_err);
int cfire_ipc_connect(const char* ep, size_t len, int32_t timeout_ms, cfire_ipc_conn_t* out_conn, cfire_error* out_err);

void cfire_ipc_server_destroy(cfire_ipc_server_t srv);
int cfire_ipc_server_accept(cfire_ipc_server_t srv, cfire_ipc_conn_t* out_conn, cfire_error* out_err);
void cfire_ipc_server_close(cfire_ipc_server_t srv);
int cfire_ipc_server_is_open(cfire_ipc_server_t srv);
void cfire_ipc_server_endpoint(cfire_ipc_server_t srv, cfire_owned_str* out);

void cfire_ipc_conn_destroy(cfire_ipc_conn_t conn);
int cfire_ipc_conn_read_bytes(cfire_ipc_conn_t conn, size_t max_bytes, cfire_owned_bytes* out, cfire_error* out_err);
int cfire_ipc_conn_read_into(cfire_ipc_conn_t conn, uint8_t* buf, size_t cap, size_t* out_n, cfire_error* out_err);
int cfire_ipc_conn_read_bytes_until(cfire_ipc_conn_t conn, uint8_t delim, size_t max_bytes, cfire_owned_bytes* out, cfire_error* out_err);
int cfire_ipc_conn_read_line(cfire_ipc_conn_t conn, size_t max_bytes, cfire_owned_str* out, cfire_error* out_err);
int cfire_ipc_conn_read_exact(cfire_ipc_conn_t conn, size_t n, cfire_owned_bytes* out, cfire_error* out_err);
int cfire_ipc_conn_read_text(cfire_ipc_conn_t conn, size_t max_bytes, cfire_owned_str* out, cfire_error* out_err);
int cfire_ipc_conn_write_bytes(cfire_ipc_conn_t conn, const uint8_t* data, size_t len, size_t* out_written, cfire_error* out_err);
int cfire_ipc_conn_write_text(cfire_ipc_conn_t conn, const char* data, size_t len, size_t* out_written, cfire_error* out_err);
void cfire_ipc_conn_set_timeout_ms(cfire_ipc_conn_t conn, int ms);
int cfire_ipc_conn_poll(cfire_ipc_conn_t conn, int timeout_ms);
int cfire_ipc_conn_peer_credentials(cfire_ipc_conn_t conn, cfire_ipc_peer_cred* out_cred, cfire_error* out_err);
int cfire_ipc_conn_peer_credentials_fields(
    cfire_ipc_conn_t conn,
    int64_t* out_pid,
    int* out_same_user,
    int64_t* out_uid,
    int64_t* out_gid,
    cfire_error* out_err
);
void cfire_ipc_conn_close(cfire_ipc_conn_t conn);
int cfire_ipc_conn_is_open(cfire_ipc_conn_t conn);
void cfire_ipc_conn_endpoint(cfire_ipc_conn_t conn, cfire_owned_str* out);

#ifdef __cplusplus
} // extern "C"
#endif
