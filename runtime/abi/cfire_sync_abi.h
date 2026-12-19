#pragma once
// runtime/abi/cfire_sync_abi.h — C11/C++23 ABI for core:sync (libcfire_sync.a)

#ifndef CFIRE_SYNC_ABI_H
#define CFIRE_SYNC_ABI_H

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef CFIRE_SYNC_ABI_NO_CTX_DECLS
typedef struct cfire_ctx_weak_s* cfire_ctx_weak_t;

// Context lifecycle & cancellation
cfire_ctx_t cfire_ctx_create(void);
void cfire_ctx_retain(cfire_ctx_t ctx);
void cfire_ctx_release(cfire_ctx_t ctx);

bool cfire_ctx_is_cancelled(cfire_ctx_t ctx);
cfire_owned_str cfire_ctx_reason(cfire_ctx_t ctx);
uint64_t cfire_ctx_on_cancel(cfire_ctx_t ctx, cfire_closure_void cb);
void cfire_ctx_remove_cancel_cb(cfire_ctx_t ctx, uint64_t cb_id);
void cfire_ctx_wait(cfire_ctx_t ctx);
bool cfire_ctx_wait_timeout(cfire_ctx_t ctx, int64_t ms);

cfire_ctx_t cfire_ctx_with_cancel(cfire_ctx_t parent);
cfire_ctx_t cfire_ctx_with_timeout(cfire_ctx_t parent, int64_t ms);
void cfire_ctx_cancel(cfire_ctx_t ctx, cfire_str_view reason);

// Weak handle & inspection helpers (for leak-free parent/child verification)
cfire_ctx_weak_t cfire_ctx_downgrade(cfire_ctx_t ctx);
bool cfire_ctx_weak_expired(cfire_ctx_weak_t weak);
void cfire_ctx_weak_release(cfire_ctx_weak_t weak);
size_t cfire_ctx_pending_callback_count(cfire_ctx_t ctx);
#endif // CFIRE_SYNC_ABI_NO_CTX_DECLS

typedef void (*cfire_sync_drop_fn)(void* elem_ptr);

// Opaque refcounted Mutex (core:sync Mutex / Mutex[void])
#ifndef CFIRE_MUTEX_ABI_DECLARED
#define CFIRE_MUTEX_ABI_DECLARED 1
typedef struct cfire_mutex_s* cfire_mutex_t;
cfire_mutex_t cfire_mutex_create(void);
void cfire_mutex_retain(cfire_mutex_t mu);
void cfire_mutex_release(cfire_mutex_t mu);
void cfire_mutex_lock(cfire_mutex_t mu);
void cfire_mutex_unlock(cfire_mutex_t mu);
bool cfire_mutex_try_lock(cfire_mutex_t mu);
#endif

// Type-erased ARC Mutex[T] & MutexGuard[T]
typedef struct cfire_mutex_box_s* cfire_mutex_box_t;
typedef struct cfire_mutex_guard_t {
    cfire_mutex_box_t box;
} cfire_mutex_guard_t;

cfire_mutex_box_t cfire_mutex_box_create(
    const void* init_val,
    size_t elem_size,
    size_t elem_align,
    cfire_sync_drop_fn elem_drop
);
void cfire_mutex_box_retain(cfire_mutex_box_t box);
void cfire_mutex_box_release(cfire_mutex_box_t box);
void* cfire_mutex_box_lock(cfire_mutex_box_t box);
void* cfire_mutex_box_try_lock(cfire_mutex_box_t box);
void cfire_mutex_box_unlock(cfire_mutex_box_t box);
void* cfire_mutex_box_data(cfire_mutex_box_t box);

// Type-erased ARC MPMC Channel[T]
typedef struct cfire_chan_s* cfire_chan_t;
cfire_chan_t cfire_chan_create(
    size_t capacity,
    size_t elem_size,
    size_t elem_align,
    cfire_sync_drop_fn elem_drop
);
void cfire_chan_retain(cfire_chan_t ch);
void cfire_chan_release(cfire_chan_t ch);
bool cfire_chan_send(cfire_chan_t ch, void* elem_in);
bool cfire_chan_recv(cfire_chan_t ch, void* elem_out);
bool cfire_chan_try_recv(cfire_chan_t ch, void* elem_out);
bool cfire_chan_recv_timeout(cfire_chan_t ch, int64_t timeout_ms, void* elem_out);
cfire_status_t cfire_chan_recv_ctx(
    cfire_chan_t ch,
    cfire_ctx_t ctx,
    void* elem_out,
    cfire_error* err_out
);
int64_t cfire_chan_length(cfire_chan_t ch);
void cfire_chan_close(cfire_chan_t ch);

// Type-erased ARC Atomic[T]
typedef struct cfire_atomic_s* cfire_atomic_t;
cfire_atomic_t cfire_atomic_create(uint64_t init, uint8_t width_bytes);
void cfire_atomic_retain(cfire_atomic_t a);
void cfire_atomic_release(cfire_atomic_t a);
uint64_t cfire_atomic_load(cfire_atomic_t a);
void cfire_atomic_store(cfire_atomic_t a, uint64_t v);
uint64_t cfire_atomic_add(cfire_atomic_t a, uint64_t delta);
uint64_t cfire_atomic_sub(cfire_atomic_t a, uint64_t delta);
uint64_t cfire_atomic_fetch_add(cfire_atomic_t a, uint64_t delta);
uint64_t cfire_atomic_fetch_sub(cfire_atomic_t a, uint64_t delta);
bool cfire_atomic_cas(cfire_atomic_t a, uint64_t expected, uint64_t desired);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_SYNC_ABI_H
