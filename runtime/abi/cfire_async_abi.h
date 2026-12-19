#pragma once
// runtime/abi/cfire_async_abi.h — C11/C++23 ABI for async.scope (libcfire_async.a)

#ifndef CFIRE_ASYNC_ABI_H
#define CFIRE_ASYNC_ABI_H

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cfire_async_scope_s* cfire_async_scope_t;
typedef void (*cfire_async_err_throw_fn)(void* err_ptr);
typedef void (*cfire_async_err_free_fn)(void* err_ptr);

cfire_async_scope_t cfire_async_scope_create(size_t max_workers);
void cfire_async_scope_retain(cfire_async_scope_t scope);
void cfire_async_scope_release(cfire_async_scope_t scope);

void cfire_async_scope_post(cfire_async_scope_t scope, cfire_closure_void task);
void cfire_async_scope_defer(cfire_async_scope_t scope, cfire_closure_void fn);

bool cfire_async_scope_is_current(cfire_async_scope_t scope);
cfire_async_scope_t cfire_async_scope_current(void);
bool cfire_async_scope_help_one(cfire_async_scope_t scope);

typedef struct cfire_async_task_s* cfire_async_task_t;
typedef void (*cfire_async_task_fn)(void* ctx, void* out_val);
typedef void (*cfire_async_val_drop_fn)(void* val_ptr);

cfire_async_task_t cfire_async_scope_spawn_task(
    cfire_async_scope_t scope,
    cfire_async_task_fn fn,
    void* ctx,
    void (*ctx_drop)(void*),
    size_t val_size,
    size_t val_align,
    cfire_async_val_drop_fn val_drop
);
void cfire_async_task_retain(cfire_async_task_t task);
void cfire_async_task_release(cfire_async_task_t task);
void cfire_async_task_join(cfire_async_task_t task, void* out_val);

void cfire_async_scope_track_result(cfire_async_scope_t scope, cfire_async_task_t task);
cfire_owned_vec cfire_async_scope_collect_results(
    cfire_async_scope_t scope,
    size_t elem_size,
    size_t elem_align
);

void cfire_async_scope_record_error(
    cfire_async_scope_t scope,
    void* err_ptr,
    cfire_async_err_throw_fn throw_fn,
    cfire_async_err_free_fn free_fn
);

// Waits/helps all active tasks, joins workers, runs defers in LIFO order,
// and returns the first recorded error (if any) via out_err + out_throw_fn.
void cfire_async_scope_finish(
    cfire_async_scope_t scope,
    void** out_err,
    cfire_async_err_throw_fn* out_throw_fn
);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_ASYNC_ABI_H
