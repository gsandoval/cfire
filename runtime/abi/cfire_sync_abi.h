#pragma once
// runtime/abi/cfire_sync_abi.h — C11/C++23 ABI for core:sync (libcfire_sync.a)

#ifndef CFIRE_SYNC_ABI_H
#define CFIRE_SYNC_ABI_H

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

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

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_SYNC_ABI_H
