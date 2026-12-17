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
bool cfire_async_scope_help_one(cfire_async_scope_t scope);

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
