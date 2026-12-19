#pragma once
// runtime/abi/cfire_collections_abi.h — C11/C++23 ABI for core:collections (libcfire_collections.a)

#ifndef CFIRE_COLLECTIONS_ABI_H
#define CFIRE_COLLECTIONS_ABI_H

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cfire_col_set*        cfire_col_set_t;
typedef struct cfire_col_map*        cfire_col_map_t;
typedef struct cfire_col_sorted_set* cfire_col_sorted_set_t;
typedef struct cfire_col_sorted_map* cfire_col_sorted_map_t;
typedef struct cfire_col_pq*         cfire_col_pq_t;
typedef struct cfire_col_deque*      cfire_col_deque_t;
typedef struct cfire_col_iter*       cfire_col_iter_t;

CFIRE_STATIC_ASSERT(sizeof(cfire_col_set_t) == sizeof(void*), "cfire_col_set_t must be pointer-sized");
CFIRE_STATIC_ASSERT(sizeof(cfire_col_map_t) == sizeof(void*), "cfire_col_map_t must be pointer-sized");
CFIRE_STATIC_ASSERT(sizeof(cfire_col_sorted_set_t) == sizeof(void*), "cfire_col_sorted_set_t must be pointer-sized");
CFIRE_STATIC_ASSERT(sizeof(cfire_col_sorted_map_t) == sizeof(void*), "cfire_col_sorted_map_t must be pointer-sized");
CFIRE_STATIC_ASSERT(sizeof(cfire_col_pq_t) == sizeof(void*), "cfire_col_pq_t must be pointer-sized");
CFIRE_STATIC_ASSERT(sizeof(cfire_col_deque_t) == sizeof(void*), "cfire_col_deque_t must be pointer-sized");
CFIRE_STATIC_ASSERT(sizeof(cfire_col_iter_t) == sizeof(void*), "cfire_col_iter_t must be pointer-sized");

typedef void (*cfire_col_drop_fn)(void* elem);
typedef void (*cfire_col_clone_fn)(void* dst, const void* src);
typedef void (*cfire_col_default_fn)(void* dst);
typedef uint64_t (*cfire_col_hash_fn)(const void* elem, void* fn_ptr, void* ctx);
typedef bool (*cfire_col_eq_fn)(const void* a, const void* b, void* fn_ptr, void* ctx);
typedef bool (*cfire_col_less_fn)(const void* a, const void* b, void* fn_ptr, void* ctx);

typedef struct cfire_col_type_ops {
    size_t               size;
    size_t               align;
    cfire_col_drop_fn    drop_fn;    // NULL => trivial drop
    cfire_col_clone_fn   clone_fn;   // NULL => memcpy
    cfire_col_default_fn default_fn; // NULL => zero-init
} cfire_col_type_ops;

typedef struct cfire_col_pred {
    void*              tramp; // cast to cfire_col_{hash,eq,less}_fn
    cfire_closure_void cl;    // moved into runtime handle on *_new
} cfire_col_pred;

// --- Hash Set (`collections.Set[T]`) ---
cfire_col_set_t cfire_col_set_new(cfire_col_type_ops elem_ops, cfire_col_pred hash_pred, cfire_col_pred eq_pred);
cfire_col_set_t cfire_col_set_clone(cfire_col_set_t s);
void            cfire_col_set_free(cfire_col_set_t s);
bool            cfire_col_set_insert_take(cfire_col_set_t s, void* val);
bool            cfire_col_set_upsert_take(cfire_col_set_t s, void* val);
bool            cfire_col_set_contains(cfire_col_set_t s, const void* val);
bool            cfire_col_set_remove(cfire_col_set_t s, const void* val);
int64_t         cfire_col_set_length(cfire_col_set_t s);
bool            cfire_col_set_is_empty(cfire_col_set_t s);
void            cfire_col_set_clear(cfire_col_set_t s);
void            cfire_col_set_extend(cfire_col_set_t s, cfire_col_set_t other);
cfire_col_set_t cfire_col_set_union(cfire_col_set_t a, cfire_col_set_t b);
cfire_col_set_t cfire_col_set_intersection(cfire_col_set_t a, cfire_col_set_t b);
cfire_col_set_t cfire_col_set_difference(cfire_col_set_t a, cfire_col_set_t b);
cfire_col_set_t cfire_col_set_symmetric_difference(cfire_col_set_t a, cfire_col_set_t b);
bool            cfire_col_set_is_subset(cfire_col_set_t a, cfire_col_set_t b);
bool            cfire_col_set_is_superset(cfire_col_set_t a, cfire_col_set_t b);
bool            cfire_col_set_is_disjoint(cfire_col_set_t a, cfire_col_set_t b);
cfire_owned_vec cfire_col_set_to_vec(cfire_col_set_t s);
cfire_col_iter_t cfire_col_set_iter_new(cfire_col_set_t s);

// --- Hash Map (`collections.Map[K, V]`) ---
cfire_col_map_t  cfire_col_map_new(cfire_col_type_ops key_ops, cfire_col_type_ops val_ops, cfire_col_pred hash_pred, cfire_col_pred eq_pred);
cfire_col_map_t  cfire_col_map_clone(cfire_col_map_t m);
void             cfire_col_map_free(cfire_col_map_t m);
const void*      cfire_col_map_get_ptr(cfire_col_map_t m, const void* key);
void*            cfire_col_map_get_or_insert_mut(cfire_col_map_t m, const void* key);
bool             cfire_col_map_contains(cfire_col_map_t m, const void* key);
bool             cfire_col_map_get_clone(cfire_col_map_t m, const void* key, void* out_val);
bool             cfire_col_map_insert_take(cfire_col_map_t m, void* key, void* val, void* out_prev);
bool             cfire_col_map_remove_take(cfire_col_map_t m, const void* key, void* out_prev);
cfire_owned_vec  cfire_col_map_keys_vec(cfire_col_map_t m);
cfire_owned_vec  cfire_col_map_values_vec(cfire_col_map_t m);
cfire_owned_vec  cfire_col_map_entries_vec(cfire_col_map_t m, size_t entry_size, size_t entry_align, size_t key_off, size_t val_off);
int64_t          cfire_col_map_length(cfire_col_map_t m);
bool             cfire_col_map_is_empty(cfire_col_map_t m);
void             cfire_col_map_clear(cfire_col_map_t m);
cfire_col_iter_t cfire_col_map_iter_new(cfire_col_map_t m);

// --- Ordered Set (`collections.SortedSet[T]`) ---
cfire_col_sorted_set_t cfire_col_sorted_set_new(cfire_col_type_ops elem_ops, cfire_col_pred less_pred, bool has_unique, cfire_col_pred hash_pred, cfire_col_pred eq_pred);
cfire_col_sorted_set_t cfire_col_sorted_set_clone(cfire_col_sorted_set_t s);
void                   cfire_col_sorted_set_free(cfire_col_sorted_set_t s);
bool                   cfire_col_sorted_set_insert_take(cfire_col_sorted_set_t s, void* val);
bool                   cfire_col_sorted_set_upsert_take(cfire_col_sorted_set_t s, void* val);
bool                   cfire_col_sorted_set_contains(cfire_col_sorted_set_t s, const void* val);
bool                   cfire_col_sorted_set_remove(cfire_col_sorted_set_t s, const void* val);
bool                   cfire_col_sorted_set_first_clone(cfire_col_sorted_set_t s, void* out);
bool                   cfire_col_sorted_set_last_clone(cfire_col_sorted_set_t s, void* out);
int64_t                cfire_col_sorted_set_length(cfire_col_sorted_set_t s);
bool                   cfire_col_sorted_set_is_empty(cfire_col_sorted_set_t s);
void                   cfire_col_sorted_set_clear(cfire_col_sorted_set_t s);
void                   cfire_col_sorted_set_extend(cfire_col_sorted_set_t s, cfire_col_sorted_set_t other);
cfire_col_sorted_set_t cfire_col_sorted_set_union(cfire_col_sorted_set_t a, cfire_col_sorted_set_t b);
cfire_col_sorted_set_t cfire_col_sorted_set_intersection(cfire_col_sorted_set_t a, cfire_col_sorted_set_t b);
cfire_col_sorted_set_t cfire_col_sorted_set_difference(cfire_col_sorted_set_t a, cfire_col_sorted_set_t b);
cfire_col_sorted_set_t cfire_col_sorted_set_symmetric_difference(cfire_col_sorted_set_t a, cfire_col_sorted_set_t b);
bool                   cfire_col_sorted_set_is_subset(cfire_col_sorted_set_t a, cfire_col_sorted_set_t b);
bool                   cfire_col_sorted_set_is_superset(cfire_col_sorted_set_t a, cfire_col_sorted_set_t b);
bool                   cfire_col_sorted_set_is_disjoint(cfire_col_sorted_set_t a, cfire_col_sorted_set_t b);
cfire_owned_vec        cfire_col_sorted_set_to_vec(cfire_col_sorted_set_t s);
cfire_col_iter_t       cfire_col_sorted_set_iter_new(cfire_col_sorted_set_t s);

// --- Ordered Map (`collections.SortedMap[K, V]`) ---
cfire_col_sorted_map_t cfire_col_sorted_map_new(cfire_col_type_ops key_ops, cfire_col_type_ops val_ops, cfire_col_pred less_pred, bool has_unique, cfire_col_pred hash_pred, cfire_col_pred eq_pred);
cfire_col_sorted_map_t cfire_col_sorted_map_clone(cfire_col_sorted_map_t m);
void                   cfire_col_sorted_map_free(cfire_col_sorted_map_t m);
const void*            cfire_col_sorted_map_get_ptr(cfire_col_sorted_map_t m, const void* key);
void*                  cfire_col_sorted_map_get_or_insert_mut(cfire_col_sorted_map_t m, const void* key);
bool                   cfire_col_sorted_map_contains(cfire_col_sorted_map_t m, const void* key);
bool                   cfire_col_sorted_map_get_clone(cfire_col_sorted_map_t m, const void* key, void* out_val);
bool                   cfire_col_sorted_map_insert_take(cfire_col_sorted_map_t m, void* key, void* val, void* out_prev);
bool                   cfire_col_sorted_map_remove_take(cfire_col_sorted_map_t m, const void* key, void* out_prev);
bool                   cfire_col_sorted_map_first_entry_clone(cfire_col_sorted_map_t m, void* out_entry, size_t entry_size, size_t key_off, size_t val_off);
bool                   cfire_col_sorted_map_last_entry_clone(cfire_col_sorted_map_t m, void* out_entry, size_t entry_size, size_t key_off, size_t val_off);
cfire_owned_vec        cfire_col_sorted_map_keys_vec(cfire_col_sorted_map_t m);
cfire_owned_vec        cfire_col_sorted_map_values_vec(cfire_col_sorted_map_t m);
cfire_owned_vec        cfire_col_sorted_map_entries_vec(cfire_col_sorted_map_t m, size_t entry_size, size_t entry_align, size_t key_off, size_t val_off);
int64_t                cfire_col_sorted_map_length(cfire_col_sorted_map_t m);
bool                   cfire_col_sorted_map_is_empty(cfire_col_sorted_map_t m);
void                   cfire_col_sorted_map_clear(cfire_col_sorted_map_t m);
cfire_col_iter_t       cfire_col_sorted_map_iter_new(cfire_col_sorted_map_t m);

// --- Priority Queues (`collections.PriorityQueue[T]` & `collections.MinQueue[T]`) ---
cfire_col_pq_t  cfire_col_pq_new(cfire_col_type_ops elem_ops, cfire_col_pred less_pred, bool is_min);
cfire_col_pq_t  cfire_col_pq_clone(cfire_col_pq_t q);
void            cfire_col_pq_free(cfire_col_pq_t q);
void            cfire_col_pq_push_take(cfire_col_pq_t q, void* val);
bool            cfire_col_pq_peek_clone(cfire_col_pq_t q, void* out);
bool            cfire_col_pq_pop_take(cfire_col_pq_t q, void* out);
int64_t         cfire_col_pq_length(cfire_col_pq_t q);
bool            cfire_col_pq_is_empty(cfire_col_pq_t q);
void            cfire_col_pq_clear(cfire_col_pq_t q);
cfire_owned_vec cfire_col_pq_to_sorted_vec(cfire_col_pq_t q);

// --- Double-Ended Queue (`collections.Deque[T]`) ---
cfire_col_deque_t cfire_col_deque_new(cfire_col_type_ops elem_ops);
cfire_col_deque_t cfire_col_deque_clone(cfire_col_deque_t d);
void              cfire_col_deque_free(cfire_col_deque_t d);
void              cfire_col_deque_push_back_take(cfire_col_deque_t d, void* val);
void              cfire_col_deque_push_front_take(cfire_col_deque_t d, void* val);
bool              cfire_col_deque_pop_back_take(cfire_col_deque_t d, void* out);
bool              cfire_col_deque_pop_front_take(cfire_col_deque_t d, void* out);
bool              cfire_col_deque_front_clone(cfire_col_deque_t d, void* out);
bool              cfire_col_deque_back_clone(cfire_col_deque_t d, void* out);
bool              cfire_col_deque_get_clone(cfire_col_deque_t d, int64_t idx, void* out);
const void*       cfire_col_deque_at_ptr(cfire_col_deque_t d, size_t idx);
int64_t           cfire_col_deque_length(cfire_col_deque_t d);
bool              cfire_col_deque_is_empty(cfire_col_deque_t d);
void              cfire_col_deque_clear(cfire_col_deque_t d);

// --- Uniform Snapshot Iterator (`Set`, `SortedSet`, `Map`, `SortedMap`) ---
bool cfire_col_iter_next_elem(cfire_col_iter_t it, const void** out_elem);
bool cfire_col_iter_next_kv(cfire_col_iter_t it, const void** out_key, const void** out_val);
void cfire_col_iter_free(cfire_col_iter_t it);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_COLLECTIONS_ABI_H
