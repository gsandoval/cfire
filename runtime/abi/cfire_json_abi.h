#pragma once
// runtime/abi/cfire_json_abi.h — C11/C++23 ABI for core:json (libcfire_json.a)

#ifndef CFIRE_JSON_ABI_H
#define CFIRE_JSON_ABI_H

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cfire_json_value_s cfire_json_value_s;

// Pointer-sized ref-counted dynamic JSON DOM value handle.
// `{ NULL }` represents JSON null cleanly with zero heap allocation.
typedef struct cfire_json_value {
    cfire_json_value_s* ptr;
} cfire_json_value;

CFIRE_STATIC_ASSERT(sizeof(cfire_json_value) == sizeof(void*), "cfire_json_value must be pointer-sized");

// Ref-counting lifecycle & equality
cfire_json_value cfire_json_retain(cfire_json_value v);
void             cfire_json_release(cfire_json_value* v);
bool             cfire_json_eq(cfire_json_value a, cfire_json_value b);

// Dynamic parse, stringify, escape, and error construction
cfire_status_t   cfire_json_parse_dynamic(cfire_str_view payload, cfire_json_value* out, cfire_error* out_err);
cfire_owned_str  cfire_json_stringify_dynamic(cfire_json_value v, int32_t indent);
cfire_owned_str  cfire_json_escape_string(cfire_str_view s);
void             cfire_json_set_err(cfire_error* out_err, cfire_str_view msg);

// Type predicates
bool cfire_json_is_null(cfire_json_value v);
bool cfire_json_is_bool(cfire_json_value v);
bool cfire_json_is_int(cfire_json_value v);
bool cfire_json_is_float(cfire_json_value v);
bool cfire_json_is_number(cfire_json_value v);
bool cfire_json_is_string(cfire_json_value v);
bool cfire_json_is_array(cfire_json_value v);
bool cfire_json_is_object(cfire_json_value v);

// Dynamic accessors
bool             cfire_json_as_bool(cfire_json_value v);
int64_t          cfire_json_as_int(cfire_json_value v);
double           cfire_json_as_float(cfire_json_value v);
cfire_owned_str  cfire_json_as_str_owned(cfire_json_value v);
cfire_str_view   cfire_json_as_str_view(cfire_json_value v);
size_t           cfire_json_size(cfire_json_value v);
cfire_owned_vec  cfire_json_keys(cfire_json_value v);
cfire_owned_vec  cfire_json_as_array(cfire_json_value v);
bool             cfire_json_get_opt(cfire_json_value v, cfire_str_view key, cfire_json_value* out);
bool             cfire_json_at_opt(cfire_json_value v, size_t index, cfire_json_value* out);
cfire_json_value cfire_json_index_key_borrowed(cfire_json_value v, cfire_str_view key);
cfire_json_value cfire_json_index_at_borrowed(cfire_json_value v, size_t index);

// Typed reflection decode helpers (match runtime/core/json.hpp semantics)
bool           cfire_json_obj_lookup_borrowed(cfire_json_value obj, cfire_str_view key, cfire_json_value* out_borrowed);
cfire_status_t cfire_json_decode_bool(cfire_json_value v, cfire_str_view key, bool* out, cfire_error* out_err);
cfire_status_t cfire_json_decode_i64_range(cfire_json_value v, cfire_str_view key, int64_t min_v, int64_t max_v, cfire_str_view label, int64_t* out, cfire_error* out_err);
cfire_status_t cfire_json_decode_u64_range(cfire_json_value v, cfire_str_view key, uint64_t max_v, cfire_str_view label, uint64_t* out, cfire_error* out_err);
cfire_status_t cfire_json_decode_f64(cfire_json_value v, cfire_str_view key, double* out, cfire_error* out_err);
cfire_status_t cfire_json_decode_str(cfire_json_value v, cfire_str_view key, cfire_owned_str* out, cfire_error* out_err);
cfire_status_t cfire_json_check_known_keys(
    cfire_json_value v,
    const cfire_str_view* keys,
    size_t key_count,
    cfire_str_view type_name,
    cfire_error* out_err
);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_JSON_ABI_H
