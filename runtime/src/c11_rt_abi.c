// runtime/src/c11_rt_abi.c — Precompiled Pointer-and-Scalar C-ABI Shim for Direct LLVM IR Backend
//
// Invariant: EVERY exported `cfire_ll_*` function passes and returns ONLY pointers and primitive
// scalars (`int8_t`..`int64_t`, `uint8_t`..`uint64_t`, `size_t`, `float`, `double`, `void`).
// Zero structs are passed or returned by value across `.ll` <-> C boundaries, eliminating
// SysV / Win64 / DarwinArm64 / Wasm32 struct-coercion ABI mismatches.

#include "../cfire_c11_rt.h"

static inline cfire_fmt_spec cfire_ll_make_spec(
    uint8_t fill, uint8_t align, uint8_t sign, uint8_t type,
    uint8_t alt, uint8_t zero, int32_t width, int32_t prec
) {
    cfire_fmt_spec spec;
    spec.fill = (char)fill;
    spec.align = (char)align;
    spec.sign = (char)sign;
    spec.type = (char)type;
    spec.alt = alt;
    spec.zero = zero;
    spec._pad = 0u;
    spec.width = width;
    spec.prec = prec;
    return spec;
}

static inline cfire_owned_str cfire_ll_view_as_tmp(const char* ptr, size_t len) {
    cfire_owned_str s;
    s.ptr = (char*)(ptr ? ptr : "");
    s.len = len;
    s.cap = 0u;
    return s;
}

// ---------------------------------------------------------------------------
// Process Init, Panic, Assertions & Errors
// ---------------------------------------------------------------------------

void cfire_ll_init_args(int32_t argc, char** argv) {
    cfire_rt_init();
    if (argc > 0 && argv != NULL) {
        size_t n = (size_t)argc;
        cfire_str_view stack_args[32];
        cfire_str_view* views = (n <= 32u)
            ? stack_args
            : (cfire_str_view*)cfire_alloc(n * sizeof(cfire_str_view), _Alignof(cfire_str_view));
        for (size_t i = 0u; i < n; ++i) {
            const char* a = argv[i] ? argv[i] : "";
            views[i].ptr = a;
            views[i].len = strlen(a);
        }
        cfire_rt_set_process_args(argc, views);
        if (views != stack_args) {
            cfire_free(views, n * sizeof(cfire_str_view), _Alignof(cfire_str_view));
        }
    }
}

_Noreturn void cfire_ll_panic_at(const char* msg, const char* file, int32_t line) {
    cfire_c11_panic_at(msg, file, (int)line);
}

_Noreturn void cfire_ll_panic_str(cfire_owned_str* msg, const char* file, int32_t line) {
    cfire_owned_str owned = { NULL, 0u, 0u };
    if (msg != NULL) {
        owned = *msg;
        msg->ptr = NULL;
        msg->len = 0u;
        msg->cap = 0u;
    }
    cfire_c11_panic_str(owned, file, (int)line);
}

void cfire_ll_assert_at(int8_t cond, const char* msg, const char* file, int32_t line) {
    cfire_c11_assert_at(cond != 0, msg, file, (int)line);
}

void cfire_ll_assert_str_at(int8_t cond, cfire_owned_str* msg, const char* file, int32_t line) {
    cfire_owned_str owned = { NULL, 0u, 0u };
    if (msg != NULL) {
        owned = *msg;
        msg->ptr = NULL;
        msg->len = 0u;
        msg->cap = 0u;
    }
    cfire_c11_assert_str_at(cond != 0, owned, file, (int)line);
}

void cfire_ll_report_error(cfire_error* err) {
    cfire_c11_report_error(err);
}

void cfire_ll_error_make(const cfire_owned_str* msg, cfire_error* out) {
    if (!out) return;
    cfire_str_view sv = (msg && msg->ptr && msg->len > 0u)
        ? (cfire_str_view){ msg->ptr, msg->len }
        : (cfire_str_view){ "", 0u };
    *out = cfire_error_make(1, sv);
}

void cfire_ll_error_from_cstr(const char* msg, size_t len, cfire_error* out) {
    if (!out) return;
    cfire_str_view sv = { msg ? msg : "", len };
    *out = cfire_error_make(1, sv);
}

void cfire_ll_error_clone(const cfire_error* src, cfire_error* out) {
    if (!out) return;
    if (!src) {
        memset(out, 0, sizeof(*out));
        return;
    }
    out->code = src->code;
    out->_pad = 0u;
    out->message = cfire_c11_str_clone_owned(src->message);
    out->trace = src->trace ? cfire_error_trace_clone(src->trace) : NULL;
}

void cfire_ll_error_free(cfire_error* err) {
    if (!err) return;
    cfire_error_free(err);
}

void cfire_ll_error_push_frame(cfire_error* err, const char* file, int32_t line, const char* fn_name) {
    if (!err) return;
    const char* f = file ? file : "";
    const char* fn = fn_name ? fn_name : "";
    cfire_str_view fn_sv = { fn, strlen(fn) };
    cfire_str_view f_sv = { f, strlen(f) };
    cfire_error_push_frame(err, fn_sv, f_sv, line > 0 ? (uint32_t)line : 0u);
}

void cfire_ll_error_message(const cfire_error* err, cfire_owned_str* out) {
    if (!out) return;
    if (!err) {
        *out = (cfire_owned_str){ (char*)"", 0u, 0u };
        return;
    }
    *out = cfire_c11_str_clone_owned(err->message);
}

// ---------------------------------------------------------------------------
// Printing
// ---------------------------------------------------------------------------

void cfire_ll_print_str(const cfire_owned_str* s) {
    cfire_c11_print_str(s ? *s : (cfire_owned_str){ (char*)"", 0u, 0u });
}

void cfire_ll_println_str(const cfire_owned_str* s) {
    cfire_c11_println_str(s ? *s : (cfire_owned_str){ (char*)"", 0u, 0u });
}

void cfire_ll_eprint_str(const cfire_owned_str* s) {
    cfire_c11_eprint_str(s ? *s : (cfire_owned_str){ (char*)"", 0u, 0u });
}

void cfire_ll_eprintln_str(const cfire_owned_str* s) {
    cfire_c11_eprintln_str(s ? *s : (cfire_owned_str){ (char*)"", 0u, 0u });
}

void cfire_ll_print_view(const cfire_str_view* v) {
    if (v && v->ptr && v->len > 0u) fwrite(v->ptr, 1u, v->len, stdout);
    fflush(stdout);
}

void cfire_ll_println_view(const cfire_str_view* v) {
    if (v && v->ptr && v->len > 0u) fwrite(v->ptr, 1u, v->len, stdout);
    fputc('\n', stdout);
    fflush(stdout);
}

void cfire_ll_eprint_view(const cfire_str_view* v) {
    if (v && v->ptr && v->len > 0u) fwrite(v->ptr, 1u, v->len, stderr);
    fflush(stderr);
}

void cfire_ll_eprintln_view(const cfire_str_view* v) {
    if (v && v->ptr && v->len > 0u) fwrite(v->ptr, 1u, v->len, stderr);
    fputc('\n', stderr);
    fflush(stderr);
}

// ---------------------------------------------------------------------------
// Format Buffer (scalar spec fields — zero struct-by-value ABI exposure)
// ---------------------------------------------------------------------------

void cfire_ll_fmt_buf_init(cfire_c11_fmt_buf* b) {
    if (!b) return;
    *b = cfire_c11_fmt_buf_init();
}

void cfire_ll_fmt_buf_append_bytes(cfire_c11_fmt_buf* b, const char* ptr, size_t len) {
    if (!b) return;
    cfire_c11_fmt_buf_append_bytes(b, ptr, len);
}

void cfire_ll_fmt_buf_append_quoted_str(cfire_c11_fmt_buf* b, const char* ptr, size_t len) {
    if (!b) return;
    cfire_c11_fmt_append_quoted_str(b, ptr, len);
}

void cfire_ll_fmt_buf_append_str(
    cfire_c11_fmt_buf* b, const cfire_owned_str* s,
    uint8_t fill, uint8_t align, uint8_t sign, uint8_t type,
    uint8_t alt, uint8_t zero, int32_t width, int32_t prec
) {
    if (!b || !s) return;
    if (type == '?') {
        cfire_c11_fmt_append_quoted_str(b, s->ptr, s->len);
        return;
    }
    if (align == 0u && width < 0 && prec < 0 && type == 0u) {
        cfire_c11_fmt_buf_append_bytes(b, s->ptr, s->len);
        return;
    }
    cfire_str_view sv = { s->ptr ? s->ptr : "", s->len };
    cfire_fmt_spec spec = cfire_ll_make_spec(fill, align, sign, type, alt, zero, width, prec);
    cfire_c11_fmt_buf_append_owned(b, cfire_fmt_str(sv, spec));
}

void cfire_ll_fmt_buf_append_view(
    cfire_c11_fmt_buf* b, const cfire_str_view* v,
    uint8_t fill, uint8_t align, uint8_t sign, uint8_t type,
    uint8_t alt, uint8_t zero, int32_t width, int32_t prec
) {
    if (!b || !v) return;
    cfire_owned_str tmp = cfire_ll_view_as_tmp(v->ptr, v->len);
    cfire_ll_fmt_buf_append_str(b, &tmp, fill, align, sign, type, alt, zero, width, prec);
}

void cfire_ll_fmt_buf_append_i64(
    cfire_c11_fmt_buf* b, int64_t val,
    uint8_t fill, uint8_t align, uint8_t sign, uint8_t type,
    uint8_t alt, uint8_t zero, int32_t width, int32_t prec
) {
    if (!b) return;
    cfire_fmt_spec spec = cfire_ll_make_spec(fill, align, sign, type, alt, zero, width, prec);
    cfire_c11_fmt_buf_append_owned(b, cfire_fmt_i64(val, spec));
}

void cfire_ll_fmt_buf_append_u64(
    cfire_c11_fmt_buf* b, uint64_t val,
    uint8_t fill, uint8_t align, uint8_t sign, uint8_t type,
    uint8_t alt, uint8_t zero, int32_t width, int32_t prec
) {
    if (!b) return;
    cfire_fmt_spec spec = cfire_ll_make_spec(fill, align, sign, type, alt, zero, width, prec);
    cfire_c11_fmt_buf_append_owned(b, cfire_fmt_u64(val, spec));
}

void cfire_ll_fmt_buf_append_f32(
    cfire_c11_fmt_buf* b, float val,
    uint8_t fill, uint8_t align, uint8_t sign, uint8_t type,
    uint8_t alt, uint8_t zero, int32_t width, int32_t prec
) {
    if (!b) return;
    cfire_fmt_spec spec = cfire_ll_make_spec(fill, align, sign, type, alt, zero, width, prec);
    cfire_c11_fmt_buf_append_owned(b, cfire_fmt_f32(val, spec));
}

void cfire_ll_fmt_buf_append_f64(
    cfire_c11_fmt_buf* b, double val,
    uint8_t fill, uint8_t align, uint8_t sign, uint8_t type,
    uint8_t alt, uint8_t zero, int32_t width, int32_t prec
) {
    if (!b) return;
    cfire_fmt_spec spec = cfire_ll_make_spec(fill, align, sign, type, alt, zero, width, prec);
    cfire_c11_fmt_buf_append_owned(b, cfire_fmt_f64(val, spec));
}

void cfire_ll_fmt_buf_append_bool(
    cfire_c11_fmt_buf* b, int8_t val,
    uint8_t fill, uint8_t align, uint8_t sign, uint8_t type,
    uint8_t alt, uint8_t zero, int32_t width, int32_t prec
) {
    if (!b) return;
    cfire_fmt_spec spec = cfire_ll_make_spec(fill, align, sign, type, alt, zero, width, prec);
    cfire_c11_fmt_buf_append_owned(b, cfire_fmt_bool(val != 0 ? 1 : 0, spec));
}

void cfire_ll_fmt_buf_append_char(
    cfire_c11_fmt_buf* b, uint32_t cp,
    uint8_t fill, uint8_t align, uint8_t sign, uint8_t type,
    uint8_t alt, uint8_t zero, int32_t width, int32_t prec
) {
    if (!b) return;
    cfire_fmt_spec spec = cfire_ll_make_spec(fill, align, sign, type, alt, zero, width, prec);
    cfire_c11_fmt_buf_append_owned(b, cfire_c11_fmt_char_val(cp, spec));
}

void cfire_ll_fmt_buf_append_ptr(cfire_c11_fmt_buf* b, const void* p) {
    if (!b) return;
    cfire_fmt_spec spec = cfire_ll_make_spec(' ', 0u, 0u, 'p', 0u, 0u, -1, -1);
    cfire_c11_fmt_buf_append_owned(b, cfire_fmt_ptr(p, spec));
}

void cfire_ll_fmt_buf_finish(cfire_c11_fmt_buf* b, cfire_owned_str* out) {
    if (!out) return;
    if (!b) {
        *out = (cfire_owned_str){ (char*)"", 0u, 0u };
        return;
    }
    *out = cfire_c11_fmt_buf_finish(b);
}

// ---------------------------------------------------------------------------
// Strings (`cfire_owned_str` & `cfire_str_view`)
// ---------------------------------------------------------------------------

void cfire_ll_str_from_lit(const char* ptr, size_t len, cfire_owned_str* out) {
    if (!out) return;
    if (!ptr || len == 0u) {
        *out = (cfire_owned_str){ (char*)"", 0u, 0u };
        return;
    }
    *out = cfire_owned_str_copy(ptr, len);
}

void cfire_ll_str_from_view(const cfire_str_view* v, cfire_owned_str* out) {
    if (!out) return;
    if (!v || !v->ptr || v->len == 0u) {
        *out = (cfire_owned_str){ (char*)"", 0u, 0u };
        return;
    }
    *out = cfire_owned_str_copy(v->ptr, v->len);
}

void cfire_ll_str_clone(const cfire_owned_str* s, cfire_owned_str* out) {
    if (!out) return;
    if (!s || !s->ptr || s->len == 0u) {
        *out = (cfire_owned_str){ (char*)"", 0u, 0u };
        return;
    }
    *out = cfire_c11_str_clone_owned(*s);
}

void cfire_ll_str_free(cfire_owned_str* s) {
    if (!s) return;
    cfire_owned_str_free(s);
}

void cfire_ll_str_concat(const char* a_ptr, size_t a_len, const char* b_ptr, size_t b_len, cfire_owned_str* out) {
    if (!out) return;
    *out = cfire_c11_str_concat(
        cfire_ll_view_as_tmp(a_ptr, a_len),
        cfire_ll_view_as_tmp(b_ptr, b_len));
}

int8_t cfire_ll_str_eq(const char* a_ptr, size_t a_len, const char* b_ptr, size_t b_len) {
    return cfire_c11_str_eq(
        cfire_ll_view_as_tmp(a_ptr, a_len),
        cfire_ll_view_as_tmp(b_ptr, b_len)) ? 1 : 0;
}

int32_t cfire_ll_str_cmp(const char* a_ptr, size_t a_len, const char* b_ptr, size_t b_len) {
    return (int32_t)cfire_c11_str_cmp(
        cfire_ll_view_as_tmp(a_ptr, a_len),
        cfire_ll_view_as_tmp(b_ptr, b_len));
}

void cfire_ll_str_slice(
    const char* ptr, size_t len,
    int64_t start, int64_t end,
    int8_t has_start, int8_t has_end,
    const char* file, int32_t line,
    cfire_str_view* out
) {
    if (!out) return;
    *out = cfire_c11_str_slice_view(
        cfire_ll_view_as_tmp(ptr, len),
        has_start != 0, start, has_end != 0, end,
        file, (int)line);
}

int8_t cfire_ll_str_contains(const char* p, size_t n, const char* sub, size_t sn) {
    return cfire_c11_str_contains(
        cfire_ll_view_as_tmp(p, n),
        cfire_ll_view_as_tmp(sub, sn)) ? 1 : 0;
}

int8_t cfire_ll_str_starts_with(const char* p, size_t n, const char* pre, size_t pn) {
    return cfire_c11_str_starts_with(
        cfire_ll_view_as_tmp(p, n),
        cfire_ll_view_as_tmp(pre, pn)) ? 1 : 0;
}

int8_t cfire_ll_str_ends_with(const char* p, size_t n, const char* suf, size_t sn) {
    return cfire_c11_str_ends_with(
        cfire_ll_view_as_tmp(p, n),
        cfire_ll_view_as_tmp(suf, sn)) ? 1 : 0;
}

void cfire_ll_str_trim(const char* p, size_t n, cfire_owned_str* out) {
    if (!out) return;
    *out = cfire_c11_str_trim(cfire_ll_view_as_tmp(p, n));
}

void cfire_ll_str_to_upper(const char* p, size_t n, cfire_owned_str* out) {
    if (!out) return;
    *out = cfire_c11_str_to_upper(cfire_ll_view_as_tmp(p, n));
}

void cfire_ll_str_to_lower(const char* p, size_t n, cfire_owned_str* out) {
    if (!out) return;
    *out = cfire_c11_str_to_lower(cfire_ll_view_as_tmp(p, n));
}

uint32_t cfire_ll_str_utf8_next(const char* ptr, size_t len, size_t* idx) {
    if (!ptr || !idx || *idx >= len) return 0u;
    return cfire_c11_utf8_decode_one(ptr, len, idx);
}

int64_t cfire_ll_str_char_len(const char* ptr, size_t len) {
    return cfire_c11_str_char_len(cfire_ll_view_as_tmp(ptr, len));
}

uint32_t cfire_ll_str_char_at(const char* ptr, size_t len, int64_t idx, const char* file, int32_t line) {
    return cfire_c11_str_char_at(cfire_ll_view_as_tmp(ptr, len), idx, file, (int)line);
}

// ---------------------------------------------------------------------------
// Dynamic Slices / Vectors (`cfire_owned_vec`)
// ---------------------------------------------------------------------------

void cfire_ll_vec_init_cap(cfire_owned_vec* v, size_t elem_size, size_t elem_align, size_t len, size_t cap) {
    if (!v) return;
    *v = cfire_c11_vec_alloc_exact(elem_size > 0u ? elem_size : 1u, elem_align > 0u ? elem_align : 1u, len, cap);
}

void cfire_ll_vec_reserve(cfire_owned_vec* v, size_t elem_size, size_t elem_align, size_t new_cap) {
    if (!v) return;
    cfire_c11_vec_ensure_owned_cap(v, new_cap, elem_size > 0u ? elem_size : 1u, elem_align > 0u ? elem_align : 1u);
}

void* cfire_ll_vec_push_slot(cfire_owned_vec* v, size_t elem_size, size_t elem_align) {
    if (!v) return NULL;
    size_t es = elem_size > 0u ? elem_size : 1u;
    size_t ea = elem_align > 0u ? elem_align : 1u;
    cfire_c11_vec_ensure_owned_cap(v, v->len + 1u, es, ea);
    void* slot = (uint8_t*)v->ptr + (v->len * es);
    v->len += 1u;
    memset(slot, 0, es);
    return slot;
}

void cfire_ll_vec_pop_into(cfire_owned_vec* v, size_t elem_size, void* out_elem, const char* file, int32_t line) {
    if (!v || !cfire_c11_vec_pop(v, out_elem, elem_size > 0u ? elem_size : 1u)) {
        cfire_c11_panic_at("pop on empty slice", file, (int)line);
    }
}

int8_t cfire_ll_vec_try_pop_into(cfire_owned_vec* v, size_t elem_size, void* out_elem) {
    if (!v) return 0;
    return cfire_c11_vec_pop(v, out_elem, elem_size > 0u ? elem_size : 1u) ? 1 : 0;
}

void* cfire_ll_vec_elem_ptr(const cfire_owned_vec* v, size_t elem_size, int64_t idx, const char* file, int32_t line) {
    if (!v) {
        cfire_c11_panic_at("index on null slice", file, (int)line);
    }
    return (void*)cfire_c11_vec_get_ptr(v, idx, elem_size > 0u ? elem_size : 1u, file, (int)line);
}

void cfire_ll_vec_clone_raw(const cfire_owned_vec* src, size_t elem_size, size_t elem_align, cfire_owned_vec* out) {
    if (!out) return;
    if (!src) {
        out->ptr = NULL;
        out->len = 0u;
        out->cap = 0u;
        return;
    }
    *out = cfire_c11_vec_clone(*src, elem_size > 0u ? elem_size : 1u, elem_align > 0u ? elem_align : 1u);
}

void cfire_ll_vec_slice_copy(
    const cfire_owned_vec* src, size_t elem_size, size_t elem_align,
    int64_t start, int64_t end, int8_t has_start, int8_t has_end,
    const char* file, int32_t line,
    cfire_owned_vec* out
) {
    if (!out) return;
    if (!src) {
        out->ptr = NULL;
        out->len = 0u;
        out->cap = 0u;
        return;
    }
    *out = cfire_c11_vec_slice(
        *src, has_start != 0, start, has_end != 0, end,
        elem_size > 0u ? elem_size : 1u,
        elem_align > 0u ? elem_align : 1u,
        file, (int)line);
}

void cfire_ll_vec_slice_view(
    const cfire_owned_vec* src, size_t elem_size,
    int64_t start, int64_t end, int8_t has_start, int8_t has_end,
    const char* file, int32_t line,
    cfire_owned_vec* out
) {
    if (!out) return;
    if (!src) {
        out->ptr = NULL;
        out->len = 0u;
        out->cap = 0u;
        return;
    }
    *out = cfire_c11_vec_slice_view(
        *src, has_start != 0, start, has_end != 0, end,
        elem_size > 0u ? elem_size : 1u,
        file, (int)line);
}

void cfire_ll_vec_clear(cfire_owned_vec* v) {
    if (!v) return;
    v->len = 0u;
}

void cfire_ll_vec_free(cfire_owned_vec* v, size_t elem_size, size_t elem_align) {
    if (!v) return;
    cfire_c11_vec_free_elems(v, elem_size > 0u ? elem_size : 1u, elem_align > 0u ? elem_align : 1u);
}

// ---------------------------------------------------------------------------
// Heap Allocator (`own[T]`)
// ---------------------------------------------------------------------------

void* cfire_ll_alloc(size_t size, size_t align) {
    return cfire_alloc(size > 0u ? size : 1u, align > 0u ? align : 1u);
}

void cfire_ll_free(void* p, size_t size, size_t align) {
    if (!p) return;
    cfire_free(p, size > 0u ? size : 1u, align > 0u ? align : 1u);
}

// ---------------------------------------------------------------------------
// Checked Division / Remainder & Parsing
// ---------------------------------------------------------------------------

int64_t cfire_ll_sdiv_i64(int64_t a, int64_t b, const char* file, int32_t line) {
    if (b == 0) cfire_c11_panic_at("division by zero", file, (int)line);
    if (a == INT64_MIN && b == -1) return INT64_MIN;
    return a / b;
}

int64_t cfire_ll_srem_i64(int64_t a, int64_t b, const char* file, int32_t line) {
    if (b == 0) cfire_c11_panic_at("division by zero", file, (int)line);
    if (a == INT64_MIN && b == -1) return 0;
    return a % b;
}

uint64_t cfire_ll_udiv_u64(uint64_t a, uint64_t b, const char* file, int32_t line) {
    if (b == 0u) cfire_c11_panic_at("division by zero", file, (int)line);
    return a / b;
}

uint64_t cfire_ll_urem_u64(uint64_t a, uint64_t b, const char* file, int32_t line) {
    if (b == 0u) cfire_c11_panic_at("division by zero", file, (int)line);
    return a % b;
}

int64_t cfire_ll_parse_i64(const char* p, size_t n, int8_t* out_ok) {
    int64_t v = 0;
    cfire_error err;
    memset(&err, 0, sizeof(err));
    bool ok = cfire_c11_str_parse_i64(cfire_ll_view_as_tmp(p, n), &v, "i64", &err);
    if (!ok) cfire_error_free(&err);
    if (out_ok) *out_ok = ok ? 1 : 0;
    return v;
}

double cfire_ll_parse_f64(const char* p, size_t n, int8_t* out_ok) {
    double v = 0.0;
    cfire_error err;
    memset(&err, 0, sizeof(err));
    bool ok = cfire_c11_str_parse_f64(cfire_ll_view_as_tmp(p, n), &v, false, "f64", &err);
    if (!ok) cfire_error_free(&err);
    if (out_ok) *out_ok = ok ? 1 : 0;
    return v;
}

// ---------------------------------------------------------------------------
// Phase 8 Wave 8B-1: Closures, `import c`, and C-ABI Stdlib Helpers
// ---------------------------------------------------------------------------

void cfire_ll_str_from_cstr(const char* s, cfire_owned_str* out) {
    if (!out) return;
    *out = cfire_c11_str_from_cstr(s);
}

void cfire_ll_arc_retain(uint64_t* rc) {
    if (!rc) return;
    cfire_arc_retain(rc);
}

int8_t cfire_ll_arc_release(uint64_t* rc) {
    if (!rc) return 0;
    return cfire_arc_release(rc) ? 1 : 0;
}

void cfire_ll_str_slice_from_ptr(const char* ptr, size_t len, cfire_owned_str* out) {
    if (!out) return;
    *out = cfire_c11_str_slice_from_ptr(ptr, len);
}

void cfire_ll_bytes_slice_from_ptr(const uint8_t* ptr, size_t len, cfire_owned_vec* out) {
    if (!out) return;
    *out = cfire_c11_bytes_slice_from_ptr(ptr, len);
}

void cfire_ll_str_views_from_vec(const cfire_owned_vec* v, cfire_owned_vec* out) {
    if (!out) return;
    cfire_owned_vec empty = { NULL, 0u, 0u };
    *out = cfire_c11_str_views_from_vec(v ? *v : empty);
}

void cfire_ll_take_f32_from_bytes(cfire_owned_bytes* ob, cfire_owned_vec* out) {
    if (!out) return;
    *out = cfire_c11_take_f32_from_bytes(ob);
}

void cfire_ll_unpack_str_list(cfire_owned_bytes* ob, cfire_owned_vec* out) {
    if (!out) return;
    *out = cfire_c11_unpack_str_list(ob);
}

void cfire_ll_take_owned_str_array(cfire_owned_str* arr, size_t count, cfire_owned_vec* out) {
    if (!out) return;
    *out = cfire_c11_take_owned_str_array(arr, count);
}

void cfire_ll_str_from_bytes_unchecked(const cfire_owned_vec* bytes, cfire_owned_str* out) {
    if (!out) return;
    cfire_owned_vec empty = { NULL, 0u, 0u };
    *out = cfire_c11_str_from_bytes_unchecked(bytes ? *bytes : empty);
}

void cfire_ll_str_from_utf8_lossy(const cfire_owned_vec* bytes, cfire_owned_str* out) {
    if (!out) return;
    cfire_owned_vec empty = { NULL, 0u, 0u };
    *out = cfire_c11_str_from_utf8_lossy(bytes ? *bytes : empty);
}

int8_t cfire_ll_str_from_utf8(const cfire_owned_vec* bytes, cfire_owned_str* out_str, cfire_error* out_err) {
    cfire_owned_vec empty = { NULL, 0u, 0u };
    cfire_owned_str dummy_s = { NULL, 0u, 0u };
    cfire_error dummy_e;
    memset(&dummy_e, 0, sizeof(dummy_e));
    bool ok = cfire_c11_str_from_utf8(bytes ? *bytes : empty, out_str ? out_str : &dummy_s, out_err ? out_err : &dummy_e);
    if (!out_str && ok) cfire_owned_str_free(&dummy_s);
    if (!out_err && !ok) cfire_error_free(&dummy_e);
    return ok ? 1 : 0;
}

void cfire_ll_os_exit(int32_t code) {
    exit((int)code);
}

void cfire_ll_write_f32_rgba(float* dst, float r, float g, float b, float a) {
    cfire_c11_write_f32_rgba(dst, r, g, b, a);
}

void cfire_ll_error_make_code(int32_t code, const char* ptr, size_t len, cfire_error* out) {
    if (!out) return;
    cfire_str_view sv = { ptr ? ptr : "", len };
    *out = cfire_error_make((cfire_status_t)code, sv);
}

void cfire_ll_str_split(const char* p, size_t n, const char* sep, size_t sn, cfire_owned_vec* out) {
    if (!out) return;
    *out = cfire_c11_str_split(cfire_ll_view_as_tmp(p, n), cfire_ll_view_as_tmp(sep, sn));
}

void cfire_ll_str_lines(const char* p, size_t n, cfire_owned_vec* out) {
    if (!out) return;
    *out = cfire_c11_str_lines(cfire_ll_view_as_tmp(p, n));
}

void cfire_ll_str_replace(const char* p, size_t n, const char* from, size_t fn, const char* to, size_t tn, cfire_owned_str* out) {
    if (!out) return;
    *out = cfire_c11_str_replace(cfire_ll_view_as_tmp(p, n), cfire_ll_view_as_tmp(from, fn), cfire_ll_view_as_tmp(to, tn));
}

void cfire_ll_str_replace_all(const char* p, size_t n, const char* from, size_t fn, const char* to, size_t tn, cfire_owned_str* out) {
    if (!out) return;
    *out = cfire_c11_str_replace_all(cfire_ll_view_as_tmp(p, n), cfire_ll_view_as_tmp(from, fn), cfire_ll_view_as_tmp(to, tn));
}

void cfire_ll_str_bytes(const char* p, size_t n, cfire_owned_vec* out) {
    if (!out) return;
    *out = cfire_c11_bytes_slice_from_ptr(p, n);
}

void* cfire_ll_closure_heap_alloc(const cfire_closure_void* cl) {
    return cl ? cfire_c11_closure_heap_alloc(*cl) : NULL;
}

void cfire_ll_closure_heap_drop(void* ud) {
    cfire_c11_closure_heap_drop(ud);
}

void cfire_ll_sig_trampoline(int32_t sig, void* ud) {
    cfire_c11_sig_trampoline(sig, ud);
}

void cfire_ll_surface_frame_trampoline(void* ud, float dt) {
    cfire_c11_surface_frame_trampoline(ud, dt);
}

void cfire_ll_surface_life_trampoline(void* ud, bool active) {
    cfire_c11_surface_life_trampoline(ud, active);
}

void cfire_ll_surface_eval_trampoline(
    void* ud,
    float lx, float ly, float sw, float sh,
    float fr, float fg, float fb, float fa,
    float br, float bg, float bb, float ba,
    float p0x, float p0y, float p0z, float p0w,
    float p1x, float p1y, float ts, float aa,
    float* out_r, float* out_g, float* out_b, float* out_a
) {
    cfire_c11_surface_eval_trampoline(
        ud, lx, ly, sw, sh, fr, fg, fb, fa, br, bg, bb, ba,
        p0x, p0y, p0z, p0w, p1x, p1y, ts, aa,
        out_r, out_g, out_b, out_a
    );
}

int8_t cfire_ll_str_index_of(const char* p, size_t n, const char* needle, size_t nn, int64_t* out_idx) {
    return cfire_c11_str_index_of(cfire_ll_view_as_tmp(p, n), cfire_ll_view_as_tmp(needle, nn), out_idx) ? 1 : 0;
}

int8_t cfire_ll_str_last_index_of(const char* p, size_t n, const char* needle, size_t nn, int64_t* out_idx) {
    return cfire_c11_str_last_index_of(cfire_ll_view_as_tmp(p, n), cfire_ll_view_as_tmp(needle, nn), out_idx) ? 1 : 0;
}

// ---------------------------------------------------------------------------
// Phase 8 Wave 8B-2a: Direct LLVM Test Runner (`cfire test --backend=llvm`)
// ---------------------------------------------------------------------------

typedef int8_t (*cfire_ll_test_fn)(cfire_error* out_err);

typedef struct cfire_ll_test_entry {
    const char*      name;
    const char*      file;
    int32_t          line;
    int8_t           is_fallible;
    cfire_ll_test_fn fn;
} cfire_ll_test_entry;

typedef struct cfire_ll_test_rec {
    const char* name;
    int32_t     passed;
    const char* file;
    int32_t     line;
    char        error[512];
} cfire_ll_test_rec;

int32_t cfire_ll_run_tests(int32_t argc, char** argv, const cfire_ll_test_entry* entries, size_t count) {
    cfire_rt_set_test_mode(1);
    const char* filter = NULL;
    int is_json = 0;
    for (int32_t ai = 1; ai < argc; ++ai) {
        if (!argv[ai]) continue;
        if (strcmp(argv[ai], "--filter") == 0 && ai + 1 < argc) {
            filter = argv[++ai];
        } else if (strncmp(argv[ai], "--filter=", 9) == 0) {
            filter = argv[ai] + 9;
        } else if (strncmp(argv[ai], "--cfire-test-filter=", 20) == 0) {
            filter = argv[ai] + 20;
        } else if (strcmp(argv[ai], "--cfire-test-json") == 0 || strcmp(argv[ai], "--json") == 0) {
            is_json = 1;
        }
    }

    cfire_rt_test_install_crash_handlers();

    size_t cap = count + 1u;
    cfire_ll_test_rec* recs = (cfire_ll_test_rec*)cfire_alloc(cap * sizeof(cfire_ll_test_rec), _Alignof(cfire_ll_test_rec));
    if (!recs) return 1;
    memset(recs, 0, cap * sizeof(cfire_ll_test_rec));

    int32_t passed = 0;
    int32_t failed = 0;
    size_t rec_n = 0u;

    for (size_t i = 0u; i < count; ++i) {
        const cfire_ll_test_entry* e = &entries[i];
        const char* tname = e->name ? e->name : "";
        const char* tfile = e->file ? e->file : "";
        if (filter && strstr(tname, filter) == NULL) continue;

        cfire_rt_test_begin(
            (cfire_str_view){ tname, strlen(tname) },
            (cfire_str_view){ tfile, strlen(tfile) },
            e->line);

        jmp_buf jb;
        g_cfire_c11_test_fail_msg[0] = '\0';
        g_cfire_c11_test_jmp = &jb;
        if (setjmp(jb) != 0) {
            g_cfire_c11_test_jmp = NULL;
            cfire_rt_test_end();
            if (!is_json) {
                printf("--- FAIL: %s (%s)\n", tname, g_cfire_c11_test_fail_msg);
            }
            recs[rec_n].name = tname;
            recs[rec_n].passed = 0;
            recs[rec_n].file = tfile;
            recs[rec_n].line = e->line;
            snprintf(recs[rec_n].error, sizeof(recs[rec_n].error), "%s", g_cfire_c11_test_fail_msg);
            ++rec_n;
            ++failed;
        } else {
            cfire_error err;
            memset(&err, 0, sizeof(err));
            int8_t ok = e->fn ? e->fn(&err) : 1;
            g_cfire_c11_test_jmp = NULL;
            cfire_rt_test_end();
            if (e->is_fallible && !ok) {
                cfire_owned_str msg = cfire_error_format_trace(&err);
                if (!is_json) {
                    printf("--- FAIL: %s (%.*s)\n", tname, (int)msg.len, msg.ptr ? msg.ptr : "");
                }
                recs[rec_n].name = tname;
                recs[rec_n].passed = 0;
                recs[rec_n].file = tfile;
                recs[rec_n].line = e->line;
                snprintf(recs[rec_n].error, sizeof(recs[rec_n].error), "%.*s", (int)msg.len, msg.ptr ? msg.ptr : "");
                ++rec_n;
                cfire_owned_str_free(&msg);
                cfire_error_free(&err);
                ++failed;
            } else {
                if (!is_json) {
                    printf("--- PASS: %s\n", tname);
                }
                recs[rec_n].name = tname;
                recs[rec_n].passed = 1;
                recs[rec_n].file = "";
                recs[rec_n].line = 0;
                recs[rec_n].error[0] = '\0';
                ++rec_n;
                ++passed;
            }
        }
    }

    if (is_json) {
        printf("{\"success\": %s, \"passed\": %d, \"failed\": %d, \"tests\": [",
               failed == 0 ? "true" : "false", (int)passed, (int)failed);
        for (size_t ri = 0u; ri < rec_n; ++ri) {
            if (ri > 0u) fputs(", ", stdout);
            fputs("{\"name\": \"", stdout);
            cfire_c11_print_json_escaped(recs[ri].name);
            printf("\", \"status\": \"%s\", \"duration_ms\": 0.00, \"file\": \"", recs[ri].passed ? "pass" : "fail");
            cfire_c11_print_json_escaped(recs[ri].file);
            printf("\", \"line\": %d, \"error\": \"", (int)recs[ri].line);
            cfire_c11_print_json_escaped(recs[ri].error);
            fputs("\"}", stdout);
        }
        puts("], \"benchmarks\": []}");
    } else if (failed == 0) {
        printf("PASS (%d cfire tests succeeded)\n", (int)passed);
    } else {
        printf("FAIL (%d of %d cfire tests failed)\n", (int)failed, (int)(passed + failed));
    }

    cfire_free(recs, cap * sizeof(cfire_ll_test_rec), _Alignof(cfire_ll_test_rec));
    return failed != 0 ? 1 : 0;
}

// ---------------------------------------------------------------------------
// Phase 8 Wave 8B-2b: Range Parse, Error Trace, Sort & Float-to-Int Helpers
// ---------------------------------------------------------------------------

int8_t cfire_ll_parse_signed_range(
    const char* p, size_t n, int64_t lo, int64_t hi,
    const char* tname, int64_t* out_val, cfire_error* out_err
) {
    int64_t v = 0;
    cfire_error err;
    memset(&err, 0, sizeof(err));
    bool ok = cfire_c11_str_parse_signed_range(
        cfire_ll_view_as_tmp(p, n), &v, lo, hi, tname ? tname : "i64", &err);
    if (ok) {
        if (out_val) *out_val = v;
        return 1;
    }
    if (out_err) *out_err = err;
    else cfire_error_free(&err);
    return 0;
}

int8_t cfire_ll_parse_u64_range(
    const char* p, size_t n, uint64_t hi,
    const char* tname, uint64_t* out_val, cfire_error* out_err
) {
    uint64_t v = 0u;
    cfire_error err;
    memset(&err, 0, sizeof(err));
    bool ok = cfire_c11_str_parse_u64(
        cfire_ll_view_as_tmp(p, n), &v, hi, tname ? tname : "u64", &err);
    if (ok) {
        if (out_val) *out_val = v;
        return 1;
    }
    if (out_err) *out_err = err;
    else cfire_error_free(&err);
    return 0;
}

int8_t cfire_ll_parse_f64_checked(
    const char* p, size_t n, int8_t is_f32,
    const char* tname, double* out_val, cfire_error* out_err
) {
    double v = 0.0;
    cfire_error err;
    memset(&err, 0, sizeof(err));
    bool ok = cfire_c11_str_parse_f64(
        cfire_ll_view_as_tmp(p, n), &v, is_f32 != 0, tname ? tname : "f64", &err);
    if (ok) {
        if (out_val) *out_val = v;
        return 1;
    }
    if (out_err) *out_err = err;
    else cfire_error_free(&err);
    return 0;
}

int8_t cfire_ll_parse_bool_checked(
    const char* p, size_t n, int8_t* out_val, cfire_error* out_err
) {
    bool v = false;
    cfire_error err;
    memset(&err, 0, sizeof(err));
    bool ok = cfire_c11_str_parse_bool(cfire_ll_view_as_tmp(p, n), &v, &err);
    if (ok) {
        if (out_val) *out_val = v ? 1 : 0;
        return 1;
    }
    if (out_err) *out_err = err;
    else cfire_error_free(&err);
    return 0;
}

void cfire_ll_error_file(const cfire_error* err, cfire_owned_str* out) {
    if (!out) return;
    if (!err) {
        *out = (cfire_owned_str){ (char*)"", 0u, 0u };
        return;
    }
    *out = cfire_error_file(err);
}

uint32_t cfire_ll_error_line(const cfire_error* err) {
    return err ? cfire_error_line(err) : 0u;
}

void cfire_ll_error_trace(const cfire_error* err, cfire_owned_str* out) {
    if (!out) return;
    if (!err) {
        *out = (cfire_owned_str){ (char*)"", 0u, 0u };
        return;
    }
    *out = cfire_error_format_trace(err);
}

typedef int8_t (*cfire_ll_less_tramp)(const void* a, const void* b, void* fn_ptr, void* ctx);

static void cfire_ll_swap_bytes(uint8_t* a, uint8_t* b, size_t sz, uint8_t* tmp) {
    if (a == b || sz == 0u) return;
    memcpy(tmp, a, sz);
    memcpy(a, b, sz);
    memcpy(b, tmp, sz);
}

static void cfire_ll_sift_down(
    uint8_t* base, size_t n, size_t start, size_t es, uint8_t* tmp,
    cfire_ll_less_tramp less_fn, void* fn_ptr, void* ctx
) {
    size_t root = start;
    for (;;) {
        size_t left = root * 2u + 1u;
        if (left >= n) break;
        size_t best = root;
        if (less_fn(base + best * es, base + left * es, fn_ptr, ctx) != 0) {
            best = left;
        }
        size_t right = left + 1u;
        if (right < n && less_fn(base + best * es, base + right * es, fn_ptr, ctx) != 0) {
            best = right;
        }
        if (best == root) break;
        cfire_ll_swap_bytes(base + root * es, base + best * es, es, tmp);
        root = best;
    }
}

void cfire_ll_vec_sort_by(
    cfire_owned_vec* v, size_t elem_size,
    cfire_ll_less_tramp less_fn, void* fn_ptr, void* ctx
) {
    if (!v || !v->ptr || v->len < 2u || !less_fn) return;
    size_t es = elem_size > 0u ? elem_size : 1u;
    size_t n = v->len;
    uint8_t stack_tmp[128];
    uint8_t* tmp = (es <= sizeof(stack_tmp)) ? stack_tmp : (uint8_t*)cfire_alloc(es, 16u);
    uint8_t* base = (uint8_t*)v->ptr;
    for (size_t i = n / 2u; i > 0u; --i) {
        cfire_ll_sift_down(base, n, i - 1u, es, tmp, less_fn, fn_ptr, ctx);
    }
    for (size_t end = n; end > 1u; --end) {
        cfire_ll_swap_bytes(base, base + (end - 1u) * es, es, tmp);
        cfire_ll_sift_down(base, end - 1u, 0u, es, tmp, less_fn, fn_ptr, ctx);
    }
    if (tmp != stack_tmp) cfire_free(tmp, es, 16u);
}

int64_t cfire_ll_f64_to_i64_sat(double x, int64_t lo, int64_t hi) {
    if (isnan(x)) return 0;
    if (x <= (double)lo) return lo;
    if (hi == INT64_MAX) {
        if (x >= 9223372036854775808.0) return hi;
    } else if (x >= (double)hi) {
        return hi;
    }
    return (int64_t)x;
}

uint64_t cfire_ll_f64_to_u64_sat(double x, uint64_t hi) {
    if (isnan(x) || x <= 0.0) return 0u;
    if (hi == UINT64_MAX) {
        if (x >= 18446744073709551616.0) return hi;
    } else if (x >= (double)hi) {
        return hi;
    }
    return (uint64_t)x;
}

int8_t cfire_ll_f64_to_i64_try(double x, int64_t lo, int64_t hi, int64_t* out) {
    if (!isfinite(x)) return 0;
    double tx = trunc(x);
    if (tx < (double)lo) return 0;
    if (hi == INT64_MAX) {
        if (tx >= 9223372036854775808.0) return 0;
    } else if (tx > (double)hi) {
        return 0;
    }
    if (out) *out = (int64_t)tx;
    return 1;
}

int8_t cfire_ll_f64_to_u64_try(double x, uint64_t hi, uint64_t* out) {
    if (!isfinite(x)) return 0;
    double tx = trunc(x);
    if (tx < 0.0) return 0;
    if (hi == UINT64_MAX) {
        if (tx >= 18446744073709551616.0) return 0;
    } else if (tx > (double)hi) {
        return 0;
    }
    if (out) *out = (uint64_t)tx;
    return 1;
}

// ---------------------------------------------------------------------------
// Phase 8 Wave 8B-2d: Hash helpers for `core:collections` default trampolines
// ---------------------------------------------------------------------------

uint64_t cfire_ll_hash_bytes(const void* p, size_t n) {
    return cfire_c11_hash_bytes(p, n);
}

uint64_t cfire_ll_hash_u64(uint64_t v) {
    return cfire_c11_hash_u64(v);
}

uint64_t cfire_ll_hash_f64(double v) {
    return cfire_c11_hash_f64(v);
}

uint64_t cfire_ll_hash_f32(float v) {
    return cfire_c11_hash_f32(v);
}

uint64_t cfire_ll_hash_combine(uint64_t h, uint64_t k) {
    return cfire_c11_hash_combine(h, k);
}

// ---------------------------------------------------------------------------
// Phase 8 Wave 8C: Numeric builtin method wrappers (euclid, pow, neg, sat)
// ---------------------------------------------------------------------------

float cfire_ll_rem_euclid_f32(float a, float b) {
    return cfire_c11_rem_euclid_f32(a, b);
}

double cfire_ll_rem_euclid_f64(double a, double b) {
    return cfire_c11_rem_euclid_f64(a, b);
}

int64_t cfire_ll_neg_i64(int64_t a, const char* file, int32_t line) {
    return cfire_c11_neg_i64(a, file, (int)line);
}

int64_t cfire_ll_pow_i64(int64_t base, int64_t exp_in, int64_t lo, int64_t hi, const char* file, int32_t line) {
    return cfire_c11_pow_i64(base, exp_in, lo, hi, file, (int)line);
}

uint64_t cfire_ll_pow_u64(uint64_t base, int64_t exp_in, int8_t exp_signed, uint64_t hi, const char* file, int32_t line) {
    return cfire_c11_pow_u64(base, exp_in, exp_signed != 0, hi, file, (int)line);
}

int64_t cfire_ll_div_euclid_i64(int64_t a, int64_t b, int64_t lo, const char* file, int32_t line) {
    return cfire_c11_div_euclid_i64(a, b, lo, file, (int)line);
}

int64_t cfire_ll_rem_euclid_i64(int64_t a, int64_t b, const char* file, int32_t line) {
    return cfire_c11_rem_euclid_i64(a, b, file, (int)line);
}

int64_t cfire_ll_wrapping_div_i64(int64_t a, int64_t b, int64_t lo, const char* file, int32_t line) {
    return cfire_c11_wrapping_div_i64(a, b, lo, file, (int)line);
}

uint64_t cfire_ll_wrapping_div_u64(uint64_t a, uint64_t b, const char* file, int32_t line) {
    return cfire_c11_wrapping_div_u64(a, b, file, (int)line);
}

int64_t cfire_ll_sat_add_i64(int64_t a, int64_t b, int64_t lo, int64_t hi) {
    return cfire_c11_sat_add_i64(a, b, lo, hi);
}

int64_t cfire_ll_sat_sub_i64(int64_t a, int64_t b, int64_t lo, int64_t hi) {
    return cfire_c11_sat_sub_i64(a, b, lo, hi);
}

int64_t cfire_ll_sat_mul_i64(int64_t a, int64_t b, int64_t lo, int64_t hi) {
    return cfire_c11_sat_mul_i64(a, b, lo, hi);
}

uint64_t cfire_ll_sat_add_u64(uint64_t a, uint64_t b, uint64_t hi) {
    return cfire_c11_sat_add_u64(a, b, hi);
}

uint64_t cfire_ll_sat_sub_u64(uint64_t a, uint64_t b) {
    return cfire_c11_sat_sub_u64(a, b);
}

uint64_t cfire_ll_sat_mul_u64(uint64_t a, uint64_t b, uint64_t hi) {
    return cfire_c11_sat_mul_u64(a, b, hi);
}
