#pragma once
// runtime/cfire_abi.h — Canonical C11 / C++23 C-ABI Foundation Types for cfire

#ifndef CFIRE_ABI_H
#define CFIRE_ABI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CFIRE_ABI_VERSION 1u
#define CFIRE_OK ((int32_t)0)

#ifndef CFIRE_TARGET_IOS
#  if defined(PLATFORM_IOS) && PLATFORM_IOS
#    define CFIRE_TARGET_IOS 1
#  elif defined(__APPLE__)
#    include <TargetConditionals.h>
#    if defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
#      define CFIRE_TARGET_IOS 1
#    else
#      define CFIRE_TARGET_IOS 0
#    endif
#  else
#    define CFIRE_TARGET_IOS 0
#  endif
#endif

#ifdef __cplusplus
#  define CFIRE_STATIC_ASSERT(cond, msg) static_assert((cond), msg)
extern "C" {
#else
#  define CFIRE_STATIC_ASSERT(cond, msg) _Static_assert((cond), msg)
#endif

// Borrowed UTF-8 view (not guaranteed NUL-terminated; ptr may be NULL iff len == 0)
typedef struct cfire_str_view {
    const char* ptr;
    size_t      len;
} cfire_str_view;

// Heap-owned UTF-8 string (always NUL-terminated at ptr[len] when ptr != NULL; freed via cfire_owned_str_free)
typedef struct cfire_owned_str {
    char*  ptr;
    size_t len;
    size_t cap; // 0 => static/borrowed sentinel (free is a no-op)
} cfire_owned_str;

// Borrowed & owned byte buffers
typedef struct cfire_bytes_view {
    const uint8_t* ptr;
    size_t         len;
} cfire_bytes_view;

typedef struct cfire_owned_bytes {
    uint8_t* ptr;
    size_t   len;
    size_t   cap;
} cfire_owned_bytes;

// Generic type-erased contiguous slice / owned vector
typedef struct cfire_slice {
    const void* ptr;
    size_t      len;
} cfire_slice;

typedef struct cfire_owned_vec {
    void*  ptr;
    size_t len;
    size_t cap;
} cfire_owned_vec;

typedef struct cfire_kv_view {
    cfire_str_view key;
    cfire_str_view val;
} cfire_kv_view;

typedef struct cfire_kv_owned {
    cfire_owned_str key;
    cfire_owned_str val;
} cfire_kv_owned;

// Typed opaque handles (pointer-sized across 32-bit wasm32 and 64-bit targets)
#define CFIRE_DEFINE_HANDLE(name) typedef struct name##_s* name
CFIRE_DEFINE_HANDLE(cfire_handle_t);
CFIRE_DEFINE_HANDLE(cfire_error_trace_t);
CFIRE_DEFINE_HANDLE(cfire_ctx_t);
CFIRE_DEFINE_HANDLE(cfire_tcp_conn_t);
CFIRE_DEFINE_HANDLE(cfire_tcp_listener_t);
CFIRE_DEFINE_HANDLE(cfire_tls_conn_t);
CFIRE_DEFINE_HANDLE(cfire_ws_conn_t);
CFIRE_DEFINE_HANDLE(cfire_ipc_conn_t);
CFIRE_DEFINE_HANDLE(cfire_ipc_server_t);
CFIRE_DEFINE_HANDLE(cfire_sqlite_db_t);
CFIRE_DEFINE_HANDLE(cfire_sqlite_stmt_t);
CFIRE_DEFINE_HANDLE(cfire_ssh_session_t);
CFIRE_DEFINE_HANDLE(cfire_ssh_channel_t);
CFIRE_DEFINE_HANDLE(cfire_webui_app_t);
CFIRE_DEFINE_HANDLE(cfire_proc_t);
CFIRE_DEFINE_HANDLE(cfire_poller_t);

// Canonical fallible return status and error struct (trace is NULL unless frames are pushed on `try`)
typedef int32_t cfire_status_t;

typedef struct cfire_error {
    cfire_status_t      code;
    uint32_t            _pad;
    cfire_owned_str     message;
    cfire_error_trace_t trace;
} cfire_error;

// Canonical fat closure layout (`ctx` always param 0)
typedef void (*cfire_drop_fn)(void* ctx);

typedef struct cfire_closure_void {
    void        (*fn)(void* ctx);
    void*         ctx;
    cfire_drop_fn drop;
} cfire_closure_void;

// Canonical formatting specifier POD (`[fill][align][sign][#][0][width][.prec][type]`)
typedef struct cfire_fmt_spec {
    char     fill;
    char     align;   // '\0', '<', '>', '^'
    char     sign;    // '\0', '+', '-', ' '
    char     type;    // '\0', b,B,c,d,e,E,f,F,g,G,o,p,P,s,x,X,a,A,?
    uint8_t  alt;     // '#'
    uint8_t  zero;    // '0'
    uint16_t _pad;
    int32_t  width;   // -1 if unspecified
    int32_t  prec;    // -1 if unspecified
} cfire_fmt_spec;

// ABI layout invariants
CFIRE_STATIC_ASSERT(sizeof(cfire_str_view) == 2u * sizeof(size_t), "cfire_str_view layout mismatch");
CFIRE_STATIC_ASSERT(sizeof(cfire_owned_str) == 3u * sizeof(size_t), "cfire_owned_str layout mismatch");
CFIRE_STATIC_ASSERT(sizeof(cfire_bytes_view) == 2u * sizeof(size_t), "cfire_bytes_view layout mismatch");
CFIRE_STATIC_ASSERT(sizeof(cfire_owned_bytes) == 3u * sizeof(size_t), "cfire_owned_bytes layout mismatch");
CFIRE_STATIC_ASSERT(sizeof(cfire_slice) == 2u * sizeof(size_t), "cfire_slice layout mismatch");
CFIRE_STATIC_ASSERT(sizeof(cfire_owned_vec) == 3u * sizeof(size_t), "cfire_owned_vec layout mismatch");
CFIRE_STATIC_ASSERT(sizeof(cfire_handle_t) == sizeof(void*), "cfire_handle_t must be pointer-sized");
CFIRE_STATIC_ASSERT(sizeof(cfire_fmt_spec) == 16u, "cfire_fmt_spec must be 16 bytes");
CFIRE_STATIC_ASSERT(sizeof(cfire_error) == 8u + 3u * sizeof(size_t) + sizeof(void*), "cfire_error layout mismatch");

// Canonical sized allocator & buffer ownership (implemented in libcfire_rt_core.a)
void* cfire_alloc(size_t size, size_t align);
void* cfire_realloc(void* ptr, size_t old_size, size_t new_size, size_t align);
void  cfire_free(void* ptr, size_t size, size_t align);

cfire_owned_str   cfire_owned_str_alloc(size_t len);
cfire_owned_str   cfire_owned_str_copy(const char* ptr, size_t len);
void              cfire_owned_str_free(cfire_owned_str* s);

cfire_owned_bytes cfire_owned_bytes_alloc(size_t len);
cfire_owned_bytes cfire_owned_bytes_copy(const uint8_t* ptr, size_t len);
void              cfire_owned_bytes_free(cfire_owned_bytes* b);

void              cfire_owned_vec_free(cfire_owned_vec* v, size_t elem_size);

// Atomic reference counting primitives for shared[T] control blocks
void              cfire_arc_retain(uint64_t* rc);
int32_t           cfire_arc_release(uint64_t* rc);

// Canonical error & stack trace lifecycle
cfire_error     cfire_error_make(cfire_status_t code, cfire_str_view msg);
void            cfire_error_push_frame(cfire_error* err, cfire_str_view func, cfire_str_view file, uint32_t line);
cfire_owned_str cfire_error_format_trace(const cfire_error* err);
cfire_owned_str cfire_error_file(const cfire_error* err);
uint32_t        cfire_error_line(const cfire_error* err);
cfire_error_trace_t cfire_error_trace_clone(cfire_error_trace_t trace);
void            cfire_error_free(cfire_error* err);

// Runtime initialization & process configuration (strong symbols in libcfire_rt_core.a)
void        cfire_rt_init(void);
void        cfire_rt_set_test_mode(int32_t enabled);
int32_t     cfire_rt_is_test_mode(void);
void        cfire_rt_test_install_crash_handlers(void);
void        cfire_rt_test_begin(cfire_str_view name, cfire_str_view file, int32_t line);
void        cfire_rt_test_end(void);
size_t      cfire_rt_count_open_fds(void);
void        cfire_rt_set_release_build(int32_t enabled);
int32_t     cfire_rt_is_release_build(void);
void        cfire_rt_set_app_icon_path(const char* path);
const char* cfire_rt_app_icon_path(void);
void            cfire_rt_install_crash_guards(void);
void            cfire_rt_dump_backtrace(void);
void            cfire_rt_register_display_prefix(cfire_str_view prefix, cfire_str_view replacement);
cfire_owned_str cfire_rt_collapse_path(cfire_str_view path);

// Formatting C-ABI primitives
cfire_owned_str cfire_fmt_i64(int64_t val, cfire_fmt_spec spec);
cfire_owned_str cfire_fmt_u64(uint64_t val, cfire_fmt_spec spec);
cfire_owned_str cfire_fmt_f32(float val, cfire_fmt_spec spec);
cfire_owned_str cfire_fmt_f64(double val, cfire_fmt_spec spec);
cfire_owned_str cfire_fmt_bool(int32_t val, cfire_fmt_spec spec);
cfire_owned_str cfire_fmt_str(cfire_str_view val, cfire_fmt_spec spec);
cfire_owned_str cfire_fmt_ptr(const void* val, cfire_fmt_spec spec);

// SIMD vector kernels
float  cfire_simd_dot_f32(const float* a, const float* b, size_t n);
float  cfire_simd_cosine_f32(const float* a, const float* b, size_t n);
float  cfire_simd_l2_f32(const float* a, const float* b, size_t n);
double cfire_simd_dot_f32_f64(const float* a, const float* b, size_t n);
double cfire_simd_cosine_f32_f64(const float* a, const float* b, size_t n);
double cfire_simd_l2_f32_f64(const float* a, const float* b, size_t n);

// Cryptographic constant-time equality & symbol demangling
int32_t         cfire_ct_memeq(const uint8_t* a, const uint8_t* b, size_t n);
int32_t         cfire_ct_bytes_eq(cfire_bytes_view a, cfire_bytes_view b);
cfire_owned_str cfire_demangle(cfire_str_view sym);

// Core math C-ABI helpers
double          cfire_math_atan2(double y, double x);
double          cfire_math_hypot(double x, double y);

// Core random C-ABI helpers (thread-local PRNG + OS CSPRNG)
uint64_t          cfire_rand_u64(void);
double            cfire_rand_f64_unit(void);
int64_t           cfire_rand_range_i64(int64_t lo, int64_t hi);
cfire_owned_bytes cfire_rand_bytes(size_t n);

// Core log state & stderr writer
int32_t         cfire_log_get_level(void);
void            cfire_log_set_level(int32_t level);
int32_t         cfire_log_get_format(void);
void            cfire_log_set_format(int32_t fmt);
void            cfire_log_write_stderr(cfire_str_view line);

// Core CLI process args & interactive prompts
void            cfire_rt_set_process_args(int32_t argc, const cfire_str_view* argv);
size_t          cfire_cli_argc(void);
cfire_owned_str cfire_cli_arg(size_t idx);
int32_t         cfire_cli_prompt(cfire_str_view msg, cfire_owned_str* out_line);
int32_t         cfire_cli_prompt_password(cfire_str_view msg, cfire_owned_str* out_line);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_ABI_H
