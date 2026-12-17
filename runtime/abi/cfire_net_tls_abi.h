#pragma once
// runtime/abi/cfire_net_tls_abi.h — C11 ABI for core:net/tls (libcfire_net_tls.a)

#include "../cfire_abi.h"
#include "cfire_net_tcp_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cfire_tls_ctx_s* cfire_tls_ctx_t;

int cfire_tls_available(void);

int cfire_tls_generate_self_signed_pem(
    const char* common_name,
    size_t common_name_len,
    int days,
    cfire_owned_str* out_cert_pem,
    cfire_owned_str* out_key_pem,
    cfire_error* out_err
);

int cfire_tls_ctx_from_files(
    const char* cert_file,
    size_t cert_len,
    const char* key_file,
    size_t key_len,
    cfire_tls_ctx_t* out_ctx,
    cfire_error* out_err
);

int cfire_tls_ctx_from_pem(
    const char* cert_pem,
    size_t cert_len,
    const char* key_pem,
    size_t key_len,
    cfire_tls_ctx_t* out_ctx,
    cfire_error* out_err
);

void cfire_tls_ctx_retain(cfire_tls_ctx_t ctx);
void cfire_tls_ctx_release(cfire_tls_ctx_t ctx);
int cfire_tls_ctx_valid(cfire_tls_ctx_t ctx);

int cfire_tls_ctx_wrap_server(cfire_tls_ctx_t ctx, cfire_tcp_conn_t conn, cfire_error* out_err);
int cfire_tls_ctx_begin_accept(cfire_tls_ctx_t ctx, cfire_tcp_conn_t conn);

int cfire_tls_continue_accept(cfire_tcp_conn_t conn);
int cfire_tls_read_some(cfire_tcp_conn_t conn, uint8_t* buf, size_t cap, size_t* out_n);
int cfire_tls_pending(cfire_tcp_conn_t conn);
int cfire_tls_ssl_read(void* ssl, void* buf, int n);
int cfire_tls_ssl_write(void* ssl, const void* buf, int n);
void cfire_tls_ssl_free(void* ssl, void* ctx);

int cfire_tls_wrap_client(
    cfire_tcp_conn_t conn,
    const char* server_name,
    size_t server_name_len,
    int verify_peer,
    const char* ca_file,
    size_t ca_file_len,
    cfire_error* out_err
);

#ifdef __cplusplus
} // extern "C"
#endif
