#pragma once
// runtime/abi/cfire_net_tcp_abi.h — C11 ABI for core:net/tcp & poller (libcfire_net_tcp.a)

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

// Reuses cfire_tcp_conn_t, cfire_tcp_listener_t, cfire_poller_t from cfire_abi.h.
typedef struct cfire_close_guard_s* cfire_close_guard_t;

typedef enum cfire_net_io_t {
    CFIRE_NET_IO_OK = 0,
    CFIRE_NET_IO_WANT_READ = 1,
    CFIRE_NET_IO_WANT_WRITE = 2,
    CFIRE_NET_IO_EOF = 3,
    CFIRE_NET_IO_ERROR = 4
} cfire_net_io_t;

typedef struct cfire_tls_stream_vtable {
    void* ssl;
    void* ctx;
    int (*read_fn)(void*, void*, int);
    int (*write_fn)(void*, const void*, int);
    void (*free_fn)(void*, void*);
    int (*pending_fn)(void*);
} cfire_tls_stream_vtable;

typedef struct cfire_poll_event {
    uint64_t token;
    int readable;
    int writable;
} cfire_poll_event;

// Socket & loopback low-level helpers
void cfire_net_ensure_winsock(void);
void cfire_net_close_sock(int fd);
void cfire_net_shutdown_sock(int fd);
int cfire_net_set_sock_timeout_ms(int fd, int ms);
void cfire_net_set_dual_stack(int fd);
void cfire_net_peer_address_text(int fd, cfire_owned_str* out);
void cfire_net_set_reuseaddr(int fd);
int cfire_net_is_sock_eintr(void);
void cfire_net_set_nonblocking(int fd, int on);
int cfire_net_is_would_block(void);
int cfire_net_recv_some(int fd, uint8_t* buf, size_t cap, size_t* out_n);
int cfire_net_poll_sock_read(int fd, int timeout_ms);
int cfire_net_open_tcp_socket(int family, int socktype, int proto);
int cfire_net_create_loopback_pair(int sv[2]);
void cfire_net_register_loopback_port(uint16_t port);
void cfire_net_register_virtual_loopback_port(uint16_t port);
void cfire_net_unregister_loopback_port(uint16_t port);
int cfire_net_has_loopback_listener(uint16_t port);
int cfire_net_is_virtual_loopback(uint16_t port);
void cfire_net_push_loopback_fd(uint16_t port, int fd);
int cfire_net_pop_loopback_fd(uint16_t port);
void cfire_net_set_loopback_wake_hook(uint16_t port, cfire_closure_void hook);

// CloseGuard
cfire_close_guard_t cfire_close_guard_create(int fd);
void cfire_close_guard_retain(cfire_close_guard_t g);
void cfire_close_guard_release(cfire_close_guard_t g);
void cfire_close_guard_set(cfire_close_guard_t g, int fd);
int cfire_close_guard_take(cfire_close_guard_t g);
int cfire_close_guard_fd(cfire_close_guard_t g);
void cfire_close_guard_shutdown(cfire_close_guard_t g);
void cfire_net_close_guarded(int fd, cfire_close_guard_t guard);

// Poller
cfire_poller_t cfire_poller_create(void);
void cfire_poller_destroy(cfire_poller_t p);
int cfire_poller_valid(cfire_poller_t p);
void cfire_poller_add(cfire_poller_t p, int fd, uint64_t token, int want_write);
void cfire_poller_modify(cfire_poller_t p, int fd, uint64_t token, int want_write);
void cfire_poller_remove(cfire_poller_t p, int fd);
const cfire_poll_event* cfire_poller_wait(cfire_poller_t p, int timeout_ms, size_t* out_len);
void cfire_poller_wake(cfire_poller_t p);

// TcpConn
cfire_tcp_conn_t cfire_tcp_conn_from_fd(int fd, const char* ep, size_t ep_len, uint16_t loopback_port);
void cfire_tcp_conn_destroy(cfire_tcp_conn_t c);
int cfire_tcp_conn_fd(cfire_tcp_conn_t c);
int cfire_tcp_conn_is_open(cfire_tcp_conn_t c);
void cfire_tcp_conn_endpoint(cfire_tcp_conn_t c, cfire_owned_str* out);
void cfire_tcp_conn_remote_addr(cfire_tcp_conn_t c, cfire_owned_str* out);
void cfire_tcp_conn_set_timeout_ms(cfire_tcp_conn_t c, int ms);
int cfire_tcp_conn_poll(cfire_tcp_conn_t c, int timeout_ms);
cfire_close_guard_t cfire_tcp_conn_close_guard(cfire_tcp_conn_t c);
void cfire_tcp_conn_enable_tls(cfire_tcp_conn_t c, cfire_tls_stream_vtable vt);
int cfire_tcp_conn_is_tls(cfire_tcp_conn_t c);
void* cfire_tcp_conn_tls_handle(cfire_tcp_conn_t c);
void* cfire_tcp_conn_tls_ctx(cfire_tcp_conn_t c);
void cfire_tcp_conn_release_tls(cfire_tcp_conn_t c);
int cfire_tcp_conn_release_fd(cfire_tcp_conn_t c);
int cfire_tcp_conn_read_bytes(cfire_tcp_conn_t c, size_t max_bytes, cfire_owned_bytes* out, cfire_error* out_err);
int cfire_tcp_conn_read_into(cfire_tcp_conn_t c, uint8_t* buf, size_t cap, size_t* out_n, cfire_error* out_err);
int cfire_tcp_conn_read_bytes_until(cfire_tcp_conn_t c, uint8_t delim, size_t max_bytes, cfire_owned_bytes* out, cfire_error* out_err);
int cfire_tcp_conn_read_exact(cfire_tcp_conn_t c, size_t n, cfire_owned_bytes* out, cfire_error* out_err);
int cfire_tcp_conn_read_text(cfire_tcp_conn_t c, size_t max_bytes, cfire_owned_str* out, cfire_error* out_err);
int cfire_tcp_conn_read_line(cfire_tcp_conn_t c, size_t max_bytes, cfire_owned_str* out, cfire_error* out_err);
int cfire_tcp_conn_write_bytes(cfire_tcp_conn_t c, const uint8_t* data, size_t len, size_t* out_written, cfire_error* out_err);
int cfire_tcp_conn_write_text(cfire_tcp_conn_t c, const char* data, size_t len, size_t* out_written, cfire_error* out_err);
void cfire_tcp_conn_close(cfire_tcp_conn_t c);

// TcpListener
cfire_tcp_listener_t cfire_tcp_listener_from_fd(int fd, uint16_t port);
void cfire_tcp_listener_destroy(cfire_tcp_listener_t l);
uint16_t cfire_tcp_listener_port(cfire_tcp_listener_t l);
int cfire_tcp_listener_fd(cfire_tcp_listener_t l);
int cfire_tcp_listener_is_open(cfire_tcp_listener_t l);
int cfire_tcp_listener_accept(cfire_tcp_listener_t l, cfire_tcp_conn_t* out_conn, cfire_error* out_err);
cfire_tcp_conn_t cfire_tcp_listener_try_accept(cfire_tcp_listener_t l);
void cfire_tcp_listener_set_wake_hook(cfire_tcp_listener_t l, cfire_closure_void hook);
void cfire_tcp_listener_close(cfire_tcp_listener_t l);

// Top-level TCP operations
int cfire_net_listen_tcp_addr(const char* host, size_t host_len, uint16_t port, cfire_tcp_listener_t* out_listener, cfire_error* out_err);
int cfire_net_connect_tcp_timeout(const char* host, size_t host_len, uint16_t port, int64_t timeout_ms, cfire_tcp_conn_t* out_conn, cfire_error* out_err);
int cfire_net_socketpair(cfire_tcp_conn_t* out_a, cfire_tcp_conn_t* out_b, cfire_error* out_err);

#ifdef __cplusplus
} // extern "C"
#endif
