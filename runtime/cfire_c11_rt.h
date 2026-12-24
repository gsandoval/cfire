// runtime/cfire_c11_rt.h — Strict ISO C11 PureBackend Runtime Helpers for cfire
//
// Zero C++ headers, zero GCC/Clang statement expressions, zero VLAs.
// Compiles cleanly under `clang -x c -std=c11 -Wall -Wextra -Werror`.

#ifndef CFIRE_C11_RT_H
#define CFIRE_C11_RT_H

#include "cfire_abi.h"

#include <ctype.h>
#include <errno.h>
#include <float.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <setjmp.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef CFIRE_TRAP_OVERFLOW
#define CFIRE_TRAP_OVERFLOW 1
#endif

// ---------------------------------------------------------------------------
// Panic & Assertions
// ---------------------------------------------------------------------------

static inline void cfire_c11_print_panic_prefix(const char* file, int line) {
    if (file && file[0] != '\0' && line > 0) {
        cfire_owned_str cf = cfire_rt_collapse_path((cfire_str_view){ file, strlen(file) });
        const char* fp = (cf.ptr && cf.len > 0) ? cf.ptr : file;
        int flen = (cf.ptr && cf.len > 0) ? (int)cf.len : (int)strlen(file);
        fprintf(stderr, "%.*s:%d: panic: ", flen, fp, line);
        cfire_owned_str_free(&cf);
    } else {
        fprintf(stderr, "panic: ");
    }
}

static jmp_buf* g_cfire_c11_test_jmp = NULL;
static char g_cfire_c11_test_fail_msg[512] = {0};

static inline void cfire_c11_record_test_fail(const char* msg, size_t mlen, const char* file, int line) {
    if (file && file[0] != '\0' && line > 0) {
        cfire_owned_str cf = cfire_rt_collapse_path((cfire_str_view){ file, strlen(file) });
        const char* fp = (cf.ptr && cf.len > 0) ? cf.ptr : file;
        int flen = (cf.ptr && cf.len > 0) ? (int)cf.len : (int)strlen(file);
        snprintf(g_cfire_c11_test_fail_msg, sizeof(g_cfire_c11_test_fail_msg), "%.*s:%d: %.*s", flen, fp, line, (int)mlen, msg ? msg : "panic");
        cfire_owned_str_free(&cf);
    } else {
        snprintf(g_cfire_c11_test_fail_msg, sizeof(g_cfire_c11_test_fail_msg), "%.*s", (int)mlen, msg ? msg : "panic");
    }
}

static inline _Noreturn void cfire_c11_panic_at(const char* msg, const char* file, int line) {
    const char* m = msg ? msg : "panic";
    if (g_cfire_c11_test_jmp != NULL) {
        cfire_c11_record_test_fail(m, strlen(m), file, line);
        longjmp(*g_cfire_c11_test_jmp, 1);
    }
    cfire_c11_print_panic_prefix(file, line);
    fprintf(stderr, "%s\n", m);
    cfire_rt_dump_backtrace();
    fflush(stderr);
    abort();
}

static inline _Noreturn void cfire_c11_panic_str(cfire_owned_str msg, const char* file, int line) {
    const char* m = (msg.ptr && msg.len > 0) ? msg.ptr : "";
    if (g_cfire_c11_test_jmp != NULL) {
        cfire_c11_record_test_fail(m, msg.len, file, line);
        cfire_owned_str_free(&msg);
        longjmp(*g_cfire_c11_test_jmp, 1);
    }
    cfire_c11_print_panic_prefix(file, line);
    fprintf(stderr, "%.*s\n", (int)msg.len, m);
    cfire_owned_str_free(&msg);
    cfire_rt_dump_backtrace();
    fflush(stderr);
    abort();
}

static inline void cfire_c11_assert_at(bool cond, const char* msg, const char* file, int line) {
    if (!cond) {
        const char* m = msg ? msg : "assertion failed";
        if (g_cfire_c11_test_jmp != NULL) {
            cfire_c11_record_test_fail(m, strlen(m), file, line);
            longjmp(*g_cfire_c11_test_jmp, 1);
        }
        if (file && file[0] != '\0' && line > 0) {
            cfire_c11_print_panic_prefix(file, line);
            if (strcmp(m, "assertion failed") == 0) {
                fprintf(stderr, "assertion failed\n");
            } else {
                fprintf(stderr, "assertion failed: %s\n", m);
            }
        } else {
            fprintf(stderr, "panic: %s\n", m);
        }
        cfire_rt_dump_backtrace();
        fflush(stderr);
        abort();
    }
}

static inline void cfire_c11_assert_str_at(bool cond, cfire_owned_str msg, const char* file, int line) {
    if (!cond) {
        cfire_c11_panic_str(msg, file, line);
    } else {
        cfire_owned_str_free(&msg);
    }
}

static inline void cfire_c11_print_json_escaped(const char* s) {
    if (!s) return;
    for (const char* p = s; *p; ++p) {
        unsigned char c = (unsigned char)*p;
        if (c == '"') fputs("\\\"", stdout);
        else if (c == '\\') fputs("\\\\", stdout);
        else if (c == '\n') fputs("\\n", stdout);
        else if (c == '\r') fputs("\\r", stdout);
        else if (c == '\t') fputs("\\t", stdout);
        else if (c < 0x20u) fprintf(stdout, "\\u%04x", (unsigned)c);
        else fputc((int)c, stdout);
    }
}

static inline void cfire_c11_report_error(cfire_error* err) {
    if (!err) return;
    if (err->trace != NULL) {
        cfire_owned_str tr = cfire_error_format_trace(err);
        if (tr.ptr && tr.len > 0) {
            fprintf(stderr, "Error: %.*s\n", (int)tr.len, tr.ptr);
        } else {
            fprintf(stderr, "Error: %.*s\n", (int)err->message.len, err->message.ptr ? err->message.ptr : "");
        }
        cfire_owned_str_free(&tr);
    } else {
        fprintf(stderr, "Error: %.*s\n", (int)err->message.len, err->message.ptr ? err->message.ptr : "");
    }
    fflush(stderr);
    cfire_error_free(err);
}

static inline void cfire_c11_print_str(cfire_owned_str s) {
    if (s.ptr && s.len > 0) {
        fwrite(s.ptr, 1, s.len, stdout);
    }
    fflush(stdout);
}

static inline void cfire_c11_println_str(cfire_owned_str s) {
    if (s.ptr && s.len > 0) {
        fwrite(s.ptr, 1, s.len, stdout);
    }
    fputc('\n', stdout);
    fflush(stdout);
}

static inline void cfire_c11_eprint_str(cfire_owned_str s) {
    if (s.ptr && s.len > 0) {
        fwrite(s.ptr, 1, s.len, stderr);
    }
    fflush(stderr);
}

static inline void cfire_c11_eprintln_str(cfire_owned_str s) {
    if (s.ptr && s.len > 0) {
        fwrite(s.ptr, 1, s.len, stderr);
    }
    fputc('\n', stderr);
    fflush(stderr);
}

// ---------------------------------------------------------------------------
// Formatting Buffer & Format Specifier Helpers
// ---------------------------------------------------------------------------

typedef struct cfire_c11_fmt_buf {
    char*  data;
    size_t len;
    size_t cap;
} cfire_c11_fmt_buf;

static inline cfire_c11_fmt_buf cfire_c11_fmt_buf_init(void) {
    cfire_c11_fmt_buf b;
    b.data = NULL;
    b.len = 0;
    b.cap = 0;
    return b;
}

static inline void cfire_c11_fmt_buf_reserve(cfire_c11_fmt_buf* b, size_t extra) {
    size_t need = b->len + extra + 1u;
    if (need <= b->cap) return;
    size_t new_cap = b->cap == 0 ? 64u : b->cap;
    while (new_cap < need) new_cap *= 2u;
    char* np = (char*)cfire_realloc(b->data, b->cap, new_cap, 1u);
    if (!np) cfire_c11_panic_at("out of memory in format buffer", "", 0);
    b->data = np;
    b->cap = new_cap;
}

static inline void cfire_c11_fmt_buf_append_bytes(cfire_c11_fmt_buf* b, const char* ptr, size_t len) {
    if (!ptr || len == 0) return;
    cfire_c11_fmt_buf_reserve(b, len);
    memcpy(b->data + b->len, ptr, len);
    b->len += len;
    b->data[b->len] = '\0';
}

static inline void cfire_c11_fmt_buf_append_owned(cfire_c11_fmt_buf* b, cfire_owned_str s) {
    cfire_c11_fmt_buf_append_bytes(b, s.ptr, s.len);
    cfire_owned_str_free(&s);
}

static inline cfire_owned_str cfire_c11_fmt_buf_finish(cfire_c11_fmt_buf* b) {
    if (!b->data || b->cap == 0) {
        cfire_owned_str empty = { (char*)"", 0u, 0u };
        return empty;
    }
    b->data[b->len] = '\0';
    cfire_owned_str out;
    out.ptr = b->data;
    out.len = b->len;
    out.cap = b->cap;
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
    return out;
}

static inline void cfire_c11_fmt_append_quoted_str(cfire_c11_fmt_buf* b, const char* ptr, size_t len) {
    cfire_c11_fmt_buf_append_bytes(b, "\"", 1u);
    if (ptr && len > 0u) {
        for (size_t i = 0u; i < len; ++i) {
            unsigned char ch = (unsigned char)ptr[i];
            if (ch == '"') cfire_c11_fmt_buf_append_bytes(b, "\\\"", 2u);
            else if (ch == '\\') cfire_c11_fmt_buf_append_bytes(b, "\\\\", 2u);
            else if (ch == '\n') cfire_c11_fmt_buf_append_bytes(b, "\\n", 2u);
            else if (ch == '\r') cfire_c11_fmt_buf_append_bytes(b, "\\r", 2u);
            else if (ch == '\t') cfire_c11_fmt_buf_append_bytes(b, "\\t", 2u);
            else cfire_c11_fmt_buf_append_bytes(b, &ptr[i], 1u);
        }
    }
    cfire_c11_fmt_buf_append_bytes(b, "\"", 1u);
}

static inline void cfire_c11_fmt_buf_drop(cfire_c11_fmt_buf* b) {
    if (b->data && b->cap > 0) {
        cfire_free(b->data, b->cap, 1u);
    }
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

static inline size_t cfire_c11_utf8_encode_cp(uint32_t cp, uint8_t utf8[4]) {
    if (cp < 0x80u) {
        utf8[0] = (uint8_t)cp;
        return 1u;
    }
    if (cp < 0x800u) {
        utf8[0] = (uint8_t)(0xC0u | (cp >> 6));
        utf8[1] = (uint8_t)(0x80u | (cp & 0x3Fu));
        return 2u;
    }
    if (cp < 0x10000u) {
        utf8[0] = (uint8_t)(0xE0u | (cp >> 12));
        utf8[1] = (uint8_t)(0x80u | ((cp >> 6) & 0x3Fu));
        utf8[2] = (uint8_t)(0x80u | (cp & 0x3Fu));
        return 3u;
    }
    utf8[0] = (uint8_t)(0xF0u | (cp >> 18));
    utf8[1] = (uint8_t)(0x80u | ((cp >> 12) & 0x3Fu));
    utf8[2] = (uint8_t)(0x80u | ((cp >> 6) & 0x3Fu));
    utf8[3] = (uint8_t)(0x80u | (cp & 0x3Fu));
    return 4u;
}

static inline cfire_owned_str cfire_c11_fmt_char_val(uint32_t cp, cfire_fmt_spec spec) {
    uint8_t utf8[4];
    size_t n = cfire_c11_utf8_encode_cp(cp, utf8);
    cfire_str_view sv = { (const char*)utf8, n };
    if (spec.type == '?') {
        cfire_c11_fmt_buf tb = cfire_c11_fmt_buf_init();
        cfire_c11_fmt_buf_append_bytes(&tb, "'", 1u);
        if (cp == '\'') cfire_c11_fmt_buf_append_bytes(&tb, "\\'", 2u);
        else if (cp == '\\') cfire_c11_fmt_buf_append_bytes(&tb, "\\\\", 2u);
        else if (cp == '\n') cfire_c11_fmt_buf_append_bytes(&tb, "\\n", 2u);
        else if (cp == '\r') cfire_c11_fmt_buf_append_bytes(&tb, "\\r", 2u);
        else if (cp == '\t') cfire_c11_fmt_buf_append_bytes(&tb, "\\t", 2u);
        else cfire_c11_fmt_buf_append_bytes(&tb, (const char*)utf8, n);
        cfire_c11_fmt_buf_append_bytes(&tb, "'", 1u);
        return cfire_c11_fmt_buf_finish(&tb);
    }
    return cfire_fmt_str(sv, spec);
}

static inline cfire_owned_str cfire_c11_fmt_rt(cfire_owned_str pat, const cfire_owned_str* vals, size_t nvals) {
    cfire_c11_fmt_buf b = cfire_c11_fmt_buf_init();
    const char* p = pat.ptr ? pat.ptr : "";
    size_t len = pat.len;
    size_t ai = 0;
    for (size_t i = 0; i < len; ++i) {
        if (p[i] == '{') {
            if (i + 1u < len && p[i + 1u] == '{') {
                cfire_c11_fmt_buf_append_bytes(&b, "{", 1u);
                ++i;
                continue;
            }
            size_t close = i + 1u;
            while (close < len && p[close] != '}') ++close;
            if (close < len && ai < nvals) {
                const cfire_owned_str v = vals[ai++];
                if (v.ptr && v.len > 0) {
                    cfire_c11_fmt_buf_append_bytes(&b, v.ptr, v.len);
                }
                i = close;
                continue;
            }
        } else if (p[i] == '}' && i + 1u < len && p[i + 1u] == '}') {
            cfire_c11_fmt_buf_append_bytes(&b, "}", 1u);
            ++i;
            continue;
        }
        cfire_c11_fmt_buf_append_bytes(&b, &p[i], 1u);
    }
    return cfire_c11_fmt_buf_finish(&b);
}

// ---------------------------------------------------------------------------
// String Helpers (uniform `cfire_owned_str`, cap == 0 => non-owning sentinel)
// ---------------------------------------------------------------------------

static inline cfire_owned_str cfire_c11_str_lit(const char* lit, size_t len) {
    cfire_owned_str s;
    s.ptr = (char*)(lit ? lit : "");
    s.len = len;
    s.cap = 0u;
    return s;
}

static inline cfire_str_view cfire_c11_str_view_of(cfire_owned_str s) {
    cfire_str_view sv;
    sv.ptr = (s.ptr && s.len > 0) ? s.ptr : "";
    sv.len = s.len;
    return sv;
}

static inline cfire_owned_str cfire_c11_str_from_cstr(const char* s) {
    if (!s || !*s) return (cfire_owned_str){ (char*)"", 0u, 0u };
    size_t n = strlen(s);
    cfire_owned_str out = cfire_owned_str_alloc(n);
    memcpy(out.ptr, s, n);
    out.ptr[n] = '\0';
    return out;
}

/* Non-owning cap=0 wrapper for read-only in-statement helpers ONLY; never store or return as an owned str (use cfire_c11_str_materialize_view). */
static inline cfire_owned_str cfire_c11_str_borrow_view(cfire_str_view sv) {
    cfire_owned_str s;
    s.ptr = (char*)(sv.ptr ? sv.ptr : "");
    s.len = sv.len;
    s.cap = 0u;
    return s;
}

static inline cfire_owned_str cfire_c11_str_materialize_view(cfire_str_view sv) {
    if (!sv.ptr || sv.len == 0u) {
        cfire_owned_str empty = { (char*)"", 0u, 0u };
        return empty;
    }
    return cfire_owned_str_copy(sv.ptr, sv.len);
}

static inline cfire_owned_str cfire_c11_str_materialize(cfire_owned_str s) {
    if (s.cap > 0u) return s;
    if (s.len == 0) {
        cfire_owned_str empty = { (char*)"", 0u, 0u };
        return empty;
    }
    return cfire_owned_str_copy(s.ptr, s.len);
}

static inline cfire_owned_str cfire_c11_str_copy_if_owned(cfire_owned_str s) {
    if (s.cap == 0u) return s;
    return cfire_owned_str_copy(s.ptr, s.len);
}

static inline cfire_owned_str cfire_c11_str_clone_owned(cfire_owned_str s) {
    if (!s.ptr || s.len == 0u) {
        cfire_owned_str empty = { (char*)"", 0u, 0u };
        return empty;
    }
    return cfire_owned_str_copy(s.ptr, s.len);
}

static inline bool cfire_c11_str_eq(cfire_owned_str a, cfire_owned_str b) {
    if (a.len != b.len) return false;
    if (a.len == 0) return true;
    return memcmp(a.ptr, b.ptr, a.len) == 0;
}

static inline int cfire_c11_str_cmp(cfire_owned_str a, cfire_owned_str b) {
    size_t min_len = a.len < b.len ? a.len : b.len;
    int r = (min_len > 0) ? memcmp(a.ptr, b.ptr, min_len) : 0;
    if (r != 0) return r;
    if (a.len < b.len) return -1;
    if (a.len > b.len) return 1;
    return 0;
}

static inline cfire_owned_str cfire_c11_str_concat(cfire_owned_str a, cfire_owned_str b) {
    size_t total = a.len + b.len;
    if (total == 0) {
        cfire_owned_str empty = { (char*)"", 0u, 0u };
        return empty;
    }
    cfire_owned_str out = cfire_owned_str_alloc(total);
    if (a.len > 0) memcpy(out.ptr, a.ptr, a.len);
    if (b.len > 0) memcpy(out.ptr + a.len, b.ptr, b.len);
    out.ptr[total] = '\0';
    return out;
}

static inline bool cfire_c11_utf8_is_ascii(const char* p, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        if (((unsigned char)p[i]) >= 0x80u) return false;
    }
    return true;
}

static inline uint32_t cfire_c11_utf8_decode_one(const char* p, size_t n, size_t* pos) {
    size_t i = *pos;
    if (i >= n) return 0xFFFDu;
    unsigned char c0 = (unsigned char)p[i];
    if (c0 < 0x80u) {
        *pos = i + 1u;
        return (uint32_t)c0;
    }
    if ((c0 & 0xE0u) == 0xC0u && i + 1u < n) {
        unsigned char c1 = (unsigned char)p[i + 1u];
        if ((c1 & 0xC0u) == 0x80u) {
            uint32_t cp = ((uint32_t)(c0 & 0x1Fu) << 6) | (uint32_t)(c1 & 0x3Fu);
            if (cp >= 0x80u) {
                *pos = i + 2u;
                return cp;
            }
        }
    } else if ((c0 & 0xF0u) == 0xE0u && i + 2u < n) {
        unsigned char c1 = (unsigned char)p[i + 1u];
        unsigned char c2 = (unsigned char)p[i + 2u];
        if ((c1 & 0xC0u) == 0x80u && (c2 & 0xC0u) == 0x80u) {
            uint32_t cp = ((uint32_t)(c0 & 0x0Fu) << 12) | ((uint32_t)(c1 & 0x3Fu) << 6) | (uint32_t)(c2 & 0x3Fu);
            if (cp >= 0x800u && (cp < 0xD800u || cp > 0xDFFFu)) {
                *pos = i + 3u;
                return cp;
            }
        }
    } else if ((c0 & 0xF8u) == 0xF0u && i + 3u < n) {
        unsigned char c1 = (unsigned char)p[i + 1u];
        unsigned char c2 = (unsigned char)p[i + 2u];
        unsigned char c3 = (unsigned char)p[i + 3u];
        if ((c1 & 0xC0u) == 0x80u && (c2 & 0xC0u) == 0x80u && (c3 & 0xC0u) == 0x80u) {
            uint32_t cp = ((uint32_t)(c0 & 0x07u) << 18) | ((uint32_t)(c1 & 0x3Fu) << 12) |
                          ((uint32_t)(c2 & 0x3Fu) << 6) | (uint32_t)(c3 & 0x3Fu);
            if (cp >= 0x10000u && cp <= 0x10FFFFu) {
                *pos = i + 4u;
                return cp;
            }
        }
    }
    *pos = i + 1u;
    return 0xFFFDu;
}

static inline int64_t cfire_c11_str_char_len(cfire_owned_str s) {
    if (!s.ptr || s.len == 0) return 0;
    size_t pos = 0;
    int64_t count = 0;
    while (pos < s.len) {
        (void)cfire_c11_utf8_decode_one(s.ptr, s.len, &pos);
        ++count;
    }
    return count;
}

static inline size_t cfire_c11_utf8_nth_boundary(cfire_owned_str s, int64_t cp_idx, const char* file, int line, bool for_slice) {
    if (cp_idx < 0) {
        char msg[128];
        snprintf(msg, sizeof(msg), "%s %" PRId64 " out of bounds", for_slice ? "negative slice bound" : "negative index", cp_idx);
        cfire_c11_panic_at(msg, file, line);
    }
    size_t i = 0;
    int64_t rem = cp_idx;
    while (rem > 0 && i < s.len) {
        (void)cfire_c11_utf8_decode_one(s.ptr, s.len, &i);
        --rem;
    }
    if (rem > 0) {
        int64_t clen = cfire_c11_str_char_len(s);
        char msg[160];
        snprintf(msg, sizeof(msg), "%s %" PRId64 " out of bounds for length %" PRId64,
            for_slice ? "slice bound" : "index", cp_idx, clen);
        cfire_c11_panic_at(msg, file, line);
    }
    return i;
}

static inline uint32_t cfire_c11_str_char_at(cfire_owned_str s, int64_t idx, const char* file, int line) {
    size_t start = cfire_c11_utf8_nth_boundary(s, idx, file, line, false);
    if (start >= s.len) {
        int64_t clen = cfire_c11_str_char_len(s);
        char msg[160];
        snprintf(msg, sizeof(msg), "index out of bounds: index %" PRId64 " out of bounds for length %" PRId64, idx, clen);
        cfire_c11_panic_at(msg, file, line);
    }
    size_t pos = start;
    return cfire_c11_utf8_decode_one(s.ptr, s.len, &pos);
}

static inline cfire_str_view cfire_c11_str_slice_view(cfire_owned_str s, bool has_start, int64_t start, bool has_end, int64_t end, const char* file, int line) {
    int64_t st = has_start ? start : 0;
    int64_t en = has_end ? end : cfire_c11_str_char_len(s);
    if (st < 0 || en < 0 || st > en) {
        char msg[160];
        snprintf(msg, sizeof(msg), "slice range %" PRId64 "..%" PRId64 " out of bounds", st, en);
        cfire_c11_panic_at(msg, file, line);
    }
    size_t s_off = cfire_c11_utf8_nth_boundary(s, st, file, line, true);
    cfire_owned_str rest = { s.ptr ? (s.ptr + s_off) : NULL, s.len - s_off, 0u };
    size_t e_rel = cfire_c11_utf8_nth_boundary(rest, en - st, file, line, true);
    return (cfire_str_view){ (s.ptr && e_rel > 0u) ? (s.ptr + s_off) : "", e_rel };
}

static inline cfire_owned_str cfire_c11_str_slice(cfire_owned_str s, bool has_start, int64_t start, bool has_end, int64_t end, const char* file, int line) {
    cfire_str_view sv = cfire_c11_str_slice_view(s, has_start, start, has_end, end, file, line);
    return cfire_owned_str_copy(sv.ptr, sv.len);
}

static inline bool cfire_c11_str_contains(cfire_owned_str s, cfire_owned_str needle) {
    if (needle.len == 0) return true;
    if (needle.len > s.len || !s.ptr || !needle.ptr) return false;
    for (size_t i = 0; i + needle.len <= s.len; ++i) {
        if (memcmp(s.ptr + i, needle.ptr, needle.len) == 0) return true;
    }
    return false;
}

static inline bool cfire_c11_str_starts_with(cfire_owned_str s, cfire_owned_str prefix) {
    if (prefix.len == 0) return true;
    if (prefix.len > s.len) return false;
    return memcmp(s.ptr, prefix.ptr, prefix.len) == 0;
}

static inline bool cfire_c11_str_ends_with(cfire_owned_str s, cfire_owned_str suffix) {
    if (suffix.len == 0) return true;
    if (suffix.len > s.len) return false;
    return memcmp(s.ptr + (s.len - suffix.len), suffix.ptr, suffix.len) == 0;
}

static inline int64_t cfire_c11_count_utf8_prefix(const char* ptr, size_t n) {
    int64_t cps = 0;
    for (size_t i = 0; i < n; ++i) {
        if ((((unsigned char)ptr[i]) & 0xC0u) != 0x80u) ++cps;
    }
    return cps;
}

static inline bool cfire_c11_str_index_of(cfire_owned_str s, cfire_owned_str needle, int64_t* out_idx) {
    if (needle.len == 0) {
        *out_idx = 0;
        return true;
    }
    if (needle.len > s.len || !s.ptr || !needle.ptr) return false;
    for (size_t i = 0; i + needle.len <= s.len; ++i) {
        if (memcmp(s.ptr + i, needle.ptr, needle.len) == 0) {
            *out_idx = cfire_c11_count_utf8_prefix(s.ptr, i);
            return true;
        }
    }
    return false;
}

static inline bool cfire_c11_str_last_index_of(cfire_owned_str s, cfire_owned_str needle, int64_t* out_idx) {
    if (needle.len == 0) {
        *out_idx = cfire_c11_str_char_len(s);
        return true;
    }
    if (needle.len > s.len || !s.ptr || !needle.ptr) return false;
    for (size_t i = s.len - needle.len + 1u; i > 0; --i) {
        size_t pos = i - 1u;
        if (memcmp(s.ptr + pos, needle.ptr, needle.len) == 0) {
            *out_idx = cfire_c11_count_utf8_prefix(s.ptr, pos);
            return true;
        }
    }
    return false;
}

static inline bool cfire_c11_is_ascii_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

static inline cfire_str_view cfire_c11_str_trim_start_view(cfire_owned_str s) {
    size_t b = 0;
    while (b < s.len && s.ptr && cfire_c11_is_ascii_space((unsigned char)s.ptr[b])) ++b;
    return (cfire_str_view){ (s.ptr && s.len > b) ? (s.ptr + b) : "", s.len - b };
}

static inline cfire_str_view cfire_c11_str_trim_end_view(cfire_owned_str s) {
    size_t e = s.len;
    while (e > 0 && s.ptr && cfire_c11_is_ascii_space((unsigned char)s.ptr[e - 1u])) --e;
    return (cfire_str_view){ (s.ptr && e > 0) ? s.ptr : "", e };
}

static inline cfire_str_view cfire_c11_str_trim_view(cfire_owned_str s) {
    cfire_str_view st = cfire_c11_str_trim_start_view(s);
    return cfire_c11_str_trim_end_view(cfire_c11_str_borrow_view(st));
}

static inline cfire_owned_str cfire_c11_str_trim(cfire_owned_str s) {
    return cfire_c11_str_materialize_view(cfire_c11_str_trim_view(s));
}

static inline cfire_owned_str cfire_c11_str_trim_start(cfire_owned_str s) {
    return cfire_c11_str_materialize_view(cfire_c11_str_trim_start_view(s));
}

static inline cfire_owned_str cfire_c11_str_trim_end(cfire_owned_str s) {
    return cfire_c11_str_materialize_view(cfire_c11_str_trim_end_view(s));
}

static inline bool cfire_c11_str_strip_prefix_view(cfire_owned_str s, cfire_owned_str pfx, cfire_str_view* out) {
    if (!cfire_c11_str_starts_with(s, pfx)) return false;
    size_t rem = s.len - pfx.len;
    *out = (cfire_str_view){ (s.ptr && rem > 0) ? (s.ptr + pfx.len) : "", rem };
    return true;
}

static inline bool cfire_c11_str_strip_suffix_view(cfire_owned_str s, cfire_owned_str sfx, cfire_str_view* out) {
    if (!cfire_c11_str_ends_with(s, sfx)) return false;
    size_t rem = s.len - sfx.len;
    *out = (cfire_str_view){ (s.ptr && rem > 0) ? s.ptr : "", rem };
    return true;
}

static inline bool cfire_c11_str_index_of_from(cfire_owned_str s, cfire_owned_str needle, int64_t start_cp, int64_t* out_idx, const char* file, int line) {
    if (start_cp < 0) cfire_c11_panic_at("'index_of' with a negative start index", file, line);
    int64_t clen = cfire_c11_str_char_len(s);
    if (start_cp > clen) return false;
    if (start_cp == 0) return cfire_c11_str_index_of(s, needle, out_idx);
    size_t start_byte = cfire_c11_utf8_nth_boundary(s, start_cp, file, line, true);
    if (needle.len == 0u) {
        *out_idx = start_cp;
        return true;
    }
    if (!s.ptr || !needle.ptr || start_byte + needle.len > s.len) return false;
    for (size_t i = start_byte; i + needle.len <= s.len; ++i) {
        if (memcmp(s.ptr + i, needle.ptr, needle.len) == 0) {
            *out_idx = start_cp + cfire_c11_count_utf8_prefix(s.ptr + start_byte, i - start_byte);
            return true;
        }
    }
    return false;
}

static inline cfire_owned_str cfire_c11_str_replace(cfire_owned_str s, cfire_owned_str from, cfire_owned_str to) {
    if (!s.ptr || s.len == 0u) {
        if (from.len == 0u && to.len > 0u) return cfire_owned_str_copy(to.ptr, to.len);
        return (cfire_owned_str){ (char*)"", 0u, 0u };
    }
    if (from.len == 0u || !from.ptr || from.len > s.len) {
        return cfire_owned_str_copy(s.ptr, s.len);
    }
    for (size_t i = 0; i + from.len <= s.len; ++i) {
        if (memcmp(s.ptr + i, from.ptr, from.len) == 0) {
            cfire_c11_fmt_buf b = cfire_c11_fmt_buf_init();
            if (i > 0u) cfire_c11_fmt_buf_append_bytes(&b, s.ptr, i);
            if (to.ptr && to.len > 0u) cfire_c11_fmt_buf_append_bytes(&b, to.ptr, to.len);
            size_t tail = i + from.len;
            if (tail < s.len) cfire_c11_fmt_buf_append_bytes(&b, s.ptr + tail, s.len - tail);
            return cfire_c11_fmt_buf_finish(&b);
        }
    }
    return cfire_owned_str_copy(s.ptr, s.len);
}

static inline cfire_owned_str cfire_c11_str_replace_all(cfire_owned_str s, cfire_owned_str from, cfire_owned_str to) {
    if (!s.ptr || s.len == 0u) return (cfire_owned_str){ (char*)"", 0u, 0u };
    if (from.len == 0u || !from.ptr || from.len > s.len) {
        return cfire_owned_str_copy(s.ptr, s.len);
    }
    cfire_c11_fmt_buf b = cfire_c11_fmt_buf_init();
    size_t pos = 0u;
    while (pos + from.len <= s.len) {
        if (memcmp(s.ptr + pos, from.ptr, from.len) == 0) {
            if (to.ptr && to.len > 0u) cfire_c11_fmt_buf_append_bytes(&b, to.ptr, to.len);
            pos += from.len;
        } else {
            cfire_c11_fmt_buf_append_bytes(&b, s.ptr + pos, 1u);
            pos += 1u;
        }
    }
    if (pos < s.len) cfire_c11_fmt_buf_append_bytes(&b, s.ptr + pos, s.len - pos);
    return cfire_c11_fmt_buf_finish(&b);
}

static inline void cfire_c11_str_replace_range(cfire_owned_str* s, int64_t start, int64_t end, cfire_owned_str repl, const char* file, int line) {
    if (!s) return;
    if (start < 0 || end < 0 || start > end) {
        char msg[160];
        snprintf(msg, sizeof(msg), "replace_range bounds %" PRId64 "..%" PRId64 " out of bounds", start, end);
        cfire_c11_panic_at(msg, file, line);
    }
    size_t s_off = cfire_c11_utf8_nth_boundary(*s, start, file, line, true);
    cfire_owned_str rest = { s->ptr ? (s->ptr + s_off) : NULL, s->len - s_off, 0u };
    size_t e_rel = cfire_c11_utf8_nth_boundary(rest, end - start, file, line, true);
    size_t tail_off = s_off + e_rel;
    size_t new_len = s_off + repl.len + (s->len - tail_off);
    cfire_owned_str out = (new_len == 0u)
        ? (cfire_owned_str){ (char*)"", 0u, 0u }
        : cfire_owned_str_alloc(new_len);
    if (new_len > 0u) {
        if (s_off > 0u && s->ptr) memcpy(out.ptr, s->ptr, s_off);
        if (repl.len > 0u && repl.ptr) memcpy(out.ptr + s_off, repl.ptr, repl.len);
        if (tail_off < s->len && s->ptr) memcpy(out.ptr + s_off + repl.len, s->ptr + tail_off, s->len - tail_off);
        out.ptr[new_len] = '\0';
    }
    cfire_owned_str_free(s);
    *s = out;
}

static inline cfire_owned_str cfire_c11_str_repeat(cfire_owned_str s, int64_t n, const char* file, int line) {
    if (n < 0) cfire_c11_panic_at("'repeat' with a negative count", file, line);
    if (n == 0 || s.len == 0u || !s.ptr) return (cfire_owned_str){ (char*)"", 0u, 0u };
    size_t un = (size_t)n;
    if (s.len > SIZE_MAX / un) cfire_c11_panic_at("'repeat' result size overflows", file, line);
    size_t total = s.len * un;
    cfire_owned_str out = cfire_owned_str_alloc(total);
    for (size_t i = 0; i < un; ++i) memcpy(out.ptr + i * s.len, s.ptr, s.len);
    out.ptr[total] = '\0';
    return out;
}

static inline cfire_owned_str cfire_c11_str_to_upper(cfire_owned_str s) {
    if (!s.ptr || s.len == 0u) return (cfire_owned_str){ (char*)"", 0u, 0u };
    cfire_owned_str out = cfire_owned_str_copy(s.ptr, s.len);
    for (size_t i = 0; i < out.len; ++i) {
        if (out.ptr[i] >= 'a' && out.ptr[i] <= 'z') out.ptr[i] = (char)(out.ptr[i] - 'a' + 'A');
    }
    return out;
}

static inline cfire_owned_str cfire_c11_str_to_lower(cfire_owned_str s) {
    if (!s.ptr || s.len == 0u) return (cfire_owned_str){ (char*)"", 0u, 0u };
    cfire_owned_str out = cfire_owned_str_copy(s.ptr, s.len);
    for (size_t i = 0; i < out.len; ++i) {
        if (out.ptr[i] >= 'A' && out.ptr[i] <= 'Z') out.ptr[i] = (char)(out.ptr[i] - 'A' + 'a');
    }
    return out;
}

static inline bool cfire_c11_str_get(cfire_owned_str s, int64_t idx, uint32_t* out_cp) {
    if (idx < 0 || !s.ptr) return false;
    size_t u = (size_t)idx;
    if (cfire_c11_utf8_is_ascii(s.ptr, s.len)) {
        if (u >= s.len) return false;
        *out_cp = (uint32_t)(unsigned char)s.ptr[u];
        return true;
    }
    size_t off = 0u, cp_idx = 0u;
    while (off < s.len) {
        uint32_t cp = cfire_c11_utf8_decode_one(s.ptr, s.len, &off);
        if (cp_idx == u) {
            *out_cp = cp;
            return true;
        }
        ++cp_idx;
    }
    return false;
}

static inline void cfire_c11_str_push_char(cfire_owned_str* s, uint32_t cp) {
    if (!s) return;
    uint8_t u8[4];
    size_t n = cfire_c11_utf8_encode_cp(cp, u8);
    if (s->cap == 0u) {
        size_t new_len = s->len + n;
        size_t new_cap = new_len + 16u;
        cfire_owned_str out = cfire_owned_str_alloc(new_cap);
        if (s->len > 0u && s->ptr) memcpy(out.ptr, s->ptr, s->len);
        memcpy(out.ptr + s->len, u8, n);
        out.len = new_len;
        out.ptr[new_len] = '\0';
        *s = out;
        return;
    }
    if (s->len + n >= s->cap) {
        size_t old_len = s->len;
        size_t new_cap = s->cap * 2u;
        while (new_cap <= old_len + n) new_cap *= 2u;
        cfire_owned_str out = cfire_owned_str_alloc(new_cap);
        if (old_len > 0u && s->ptr) memcpy(out.ptr, s->ptr, old_len);
        cfire_owned_str_free(s);
        out.len = old_len;
        *s = out;
    }
    memcpy(s->ptr + s->len, u8, n);
    s->len += n;
    s->ptr[s->len] = '\0';
}

static inline bool cfire_c11_str_pop_char(cfire_owned_str* s, uint32_t* out_cp) {
    if (!s || s->len == 0u || !s->ptr) return false;
    if (s->cap == 0u) *s = cfire_owned_str_copy(s->ptr, s->len);
    unsigned char last = (unsigned char)s->ptr[s->len - 1u];
    if (last < 0x80u) {
        *out_cp = (uint32_t)last;
        s->len -= 1u;
        s->ptr[s->len] = '\0';
        return true;
    }
    size_t start = s->len - 1u;
    size_t walked = 0u;
    while (start > 0u && walked < 3u && (((unsigned char)s->ptr[start]) & 0xC0u) == 0x80u) {
        --start;
        ++walked;
    }
    size_t pos = start;
    uint32_t cp = cfire_c11_utf8_decode_one(s->ptr, s->len, &pos);
    if (pos == s->len) {
        *out_cp = cp;
        s->len = start;
        s->ptr[s->len] = '\0';
        return true;
    }
    *out_cp = 0xFFFDu;
    s->len -= 1u;
    s->ptr[s->len] = '\0';
    return true;
}

static inline bool cfire_c11_char_is_ascii(uint32_t c) { return c <= 0x7Fu; }
static inline bool cfire_c11_char_is_whitespace(uint32_t c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v' ||
           c == 0x0085u || c == 0x00A0u || c == 0x2000u ||
           (c >= 0x2001u && c <= 0x200Au) ||
           c == 0x2028u || c == 0x2029u || c == 0x202Fu || c == 0x205Fu || c == 0x3000u;
}
static inline bool cfire_c11_char_is_alphabetic(uint32_t c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}
static inline bool cfire_c11_char_is_digit(uint32_t c) {
    return c >= '0' && c <= '9';
}
static inline bool cfire_c11_char_is_alphanumeric(uint32_t c) {
    return cfire_c11_char_is_alphabetic(c) || cfire_c11_char_is_digit(c);
}
static inline int64_t cfire_c11_char_len_utf8(uint32_t c) {
    if (c <= 0x7Fu) return 1;
    if (c <= 0x7FFu) return 2;
    if (c <= 0xFFFFu) return 3;
    return 4;
}
static inline uint32_t cfire_c11_char_to_lower(uint32_t c) {
    return (c >= 'A' && c <= 'Z') ? (c + ('a' - 'A')) : c;
}
static inline uint32_t cfire_c11_char_to_upper(uint32_t c) {
    return (c >= 'a' && c <= 'z') ? (c - ('a' - 'A')) : c;
}

static inline void cfire_c11_set_parse_err(cfire_error* out_err, const char* fmt, const char* type_name) {
    char buf[160];
    int n = snprintf(buf, sizeof(buf), fmt, type_name ? type_name : "value");
    size_t len = (n > 0 && (size_t)n < sizeof(buf)) ? (size_t)n : (n > 0 ? sizeof(buf) - 1u : 0u);
    *out_err = cfire_error_make(1, (cfire_str_view){ buf, len });
}

static inline bool cfire_c11_str_parse_i64(cfire_owned_str s, int64_t* out_val, const char* type_name, cfire_error* out_err) {
    cfire_owned_str tr = cfire_c11_str_trim(s);
    if (!tr.ptr || tr.len == 0) {
        cfire_owned_str_free(&tr);
        cfire_c11_set_parse_err(out_err, "cannot parse empty string as %s", type_name);
        return false;
    }
    cfire_owned_str tmp = cfire_owned_str_copy(tr.ptr, tr.len);
    cfire_owned_str_free(&tr);
    char* endp = NULL;
    errno = 0;
    long long v = strtoll(tmp.ptr, &endp, 10);
    if (errno == ERANGE) {
        cfire_owned_str_free(&tmp);
        cfire_c11_set_parse_err(out_err, "%s value out of range", type_name);
        return false;
    }
    bool ok = (errno == 0 && endp == tmp.ptr + tmp.len && v >= INT64_MIN && v <= INT64_MAX);
    cfire_owned_str_free(&tmp);
    if (!ok) {
        cfire_c11_set_parse_err(out_err, "invalid %s", type_name);
        return false;
    }
    *out_val = (int64_t)v;
    return true;
}

static inline bool cfire_c11_str_parse_u64(cfire_owned_str s, uint64_t* out_val, uint64_t max_val, const char* type_name, cfire_error* out_err) {
    cfire_owned_str tr = cfire_c11_str_trim(s);
    if (!tr.ptr || tr.len == 0) {
        cfire_owned_str_free(&tr);
        cfire_c11_set_parse_err(out_err, "cannot parse empty string as %s", type_name);
        return false;
    }
    if (tr.ptr[0] == '-' || tr.ptr[0] == '+') {
        cfire_owned_str_free(&tr);
        cfire_c11_set_parse_err(out_err, "invalid %s", type_name);
        return false;
    }
    cfire_owned_str tmp = cfire_owned_str_copy(tr.ptr, tr.len);
    cfire_owned_str_free(&tr);
    char* endp = NULL;
    errno = 0;
    unsigned long long v = strtoull(tmp.ptr, &endp, 10);
    if (errno == ERANGE || (errno == 0 && endp == tmp.ptr + tmp.len && (uint64_t)v > max_val)) {
        cfire_owned_str_free(&tmp);
        cfire_c11_set_parse_err(out_err, "%s value out of range", type_name);
        return false;
    }
    bool ok = (errno == 0 && endp == tmp.ptr + tmp.len);
    cfire_owned_str_free(&tmp);
    if (!ok) {
        cfire_c11_set_parse_err(out_err, "invalid %s", type_name);
        return false;
    }
    *out_val = (uint64_t)v;
    return true;
}

static inline bool cfire_c11_str_parse_signed_range(cfire_owned_str s, int64_t* out_val, int64_t lo, int64_t hi, const char* type_name, cfire_error* out_err) {
    int64_t v = 0;
    if (!cfire_c11_str_parse_i64(s, &v, type_name, out_err)) return false;
    if (v < lo || v > hi) {
        cfire_c11_set_parse_err(out_err, "%s value out of range", type_name);
        return false;
    }
    *out_val = v;
    return true;
}

static inline bool cfire_c11_str_parse_f64(cfire_owned_str s, double* out_val, bool is_f32, const char* type_name, cfire_error* out_err) {
    cfire_owned_str tr = cfire_c11_str_trim(s);
    if (!tr.ptr || tr.len == 0) {
        cfire_owned_str_free(&tr);
        cfire_c11_set_parse_err(out_err, "cannot parse empty string as %s", type_name);
        return false;
    }
    cfire_owned_str tmp = cfire_owned_str_copy(tr.ptr, tr.len);
    cfire_owned_str_free(&tr);
    char* endp = NULL;
    errno = 0;
    double v = strtod(tmp.ptr, &endp);
    if (endp != tmp.ptr + tmp.len) {
        cfire_owned_str_free(&tmp);
        cfire_c11_set_parse_err(out_err, "invalid %s", type_name);
        return false;
    }
    cfire_owned_str_free(&tmp);
    if (errno == ERANGE || (is_f32 && isfinite(v) && !isfinite((float)v))) {
        cfire_c11_set_parse_err(out_err, "%s value out of range", type_name);
        return false;
    }
    *out_val = v;
    return true;
}

static inline bool cfire_c11_str_parse_bool(cfire_owned_str s, bool* out_val, cfire_error* out_err) {
    cfire_owned_str tr = cfire_c11_str_trim(s);
    if (!tr.ptr || tr.len == 0) {
        cfire_owned_str_free(&tr);
        cfire_c11_set_parse_err(out_err, "cannot parse empty string as %s", "bool");
        return false;
    }
    if (tr.len == 1u) {
        if (tr.ptr[0] == '1') { cfire_owned_str_free(&tr); *out_val = true; return true; }
        if (tr.ptr[0] == '0') { cfire_owned_str_free(&tr); *out_val = false; return true; }
    }
    if (tr.len == 4u &&
        tolower((unsigned char)tr.ptr[0]) == 't' &&
        tolower((unsigned char)tr.ptr[1]) == 'r' &&
        tolower((unsigned char)tr.ptr[2]) == 'u' &&
        tolower((unsigned char)tr.ptr[3]) == 'e') {
        cfire_owned_str_free(&tr);
        *out_val = true;
        return true;
    }
    if (tr.len == 5u &&
        tolower((unsigned char)tr.ptr[0]) == 'f' &&
        tolower((unsigned char)tr.ptr[1]) == 'a' &&
        tolower((unsigned char)tr.ptr[2]) == 'l' &&
        tolower((unsigned char)tr.ptr[3]) == 's' &&
        tolower((unsigned char)tr.ptr[4]) == 'e') {
        cfire_owned_str_free(&tr);
        *out_val = false;
        return true;
    }
    cfire_owned_str_free(&tr);
    cfire_c11_set_parse_err(out_err, "invalid %s", "bool");
    return false;
}

static inline bool cfire_c11_is_valid_utf8_bytes(const uint8_t* p, size_t n) {
    size_t i = 0;
    while (i < n) {
        uint8_t c0 = p[i];
        if (c0 < 0x80u) {
            ++i;
        } else if ((c0 & 0xE0u) == 0xC0u) {
            if (i + 1u >= n) return false;
            uint8_t c1 = p[i + 1u];
            if ((c1 & 0xC0u) != 0x80u) return false;
            uint32_t cp = ((uint32_t)(c0 & 0x1Fu) << 6) | (uint32_t)(c1 & 0x3Fu);
            if (cp < 0x80u) return false;
            i += 2u;
        } else if ((c0 & 0xF0u) == 0xE0u) {
            if (i + 2u >= n) return false;
            uint8_t c1 = p[i + 1u], c2 = p[i + 2u];
            if ((c1 & 0xC0u) != 0x80u || (c2 & 0xC0u) != 0x80u) return false;
            uint32_t cp = ((uint32_t)(c0 & 0x0Fu) << 12) | ((uint32_t)(c1 & 0x3Fu) << 6) | (uint32_t)(c2 & 0x3Fu);
            if (cp < 0x800u || (cp >= 0xD800u && cp <= 0xDFFFu)) return false;
            i += 3u;
        } else if ((c0 & 0xF8u) == 0xF0u) {
            if (i + 3u >= n) return false;
            uint8_t c1 = p[i + 1u], c2 = p[i + 2u], c3 = p[i + 3u];
            if ((c1 & 0xC0u) != 0x80u || (c2 & 0xC0u) != 0x80u || (c3 & 0xC0u) != 0x80u) return false;
            uint32_t cp = ((uint32_t)(c0 & 0x07u) << 18) | ((uint32_t)(c1 & 0x3Fu) << 12) |
                          ((uint32_t)(c2 & 0x3Fu) << 6) | (uint32_t)(c3 & 0x3Fu);
            if (cp < 0x10000u || cp > 0x10FFFFu) return false;
            i += 4u;
        } else {
            return false;
        }
    }
    return true;
}

static inline bool cfire_c11_str_from_utf8(cfire_owned_vec v, cfire_owned_str* out_str, cfire_error* out_err) {
    if (v.len == 0 || !v.ptr) {
        cfire_owned_str empty = { (char*)"", 0u, 0u };
        *out_str = empty;
        return true;
    }
    if (!cfire_c11_is_valid_utf8_bytes((const uint8_t*)v.ptr, v.len)) {
        *out_err = cfire_error_make(1, (cfire_str_view){ "invalid UTF-8 byte sequence", 27u });
        return false;
    }
    *out_str = cfire_owned_str_copy((const char*)v.ptr, v.len);
    return true;
}

static inline cfire_owned_str cfire_c11_str_from_bytes_unchecked(cfire_owned_vec v) {
    if (v.len == 0 || !v.ptr) {
        cfire_owned_str empty = { (char*)"", 0u, 0u };
        return empty;
    }
    return cfire_owned_str_copy((const char*)v.ptr, v.len);
}

static inline cfire_owned_str cfire_c11_str_from_utf8_lossy(cfire_owned_vec v) {
    if (v.len == 0 || !v.ptr) {
        cfire_owned_str empty = { (char*)"", 0u, 0u };
        return empty;
    }
    const uint8_t* p = (const uint8_t*)v.ptr;
    if (cfire_c11_is_valid_utf8_bytes(p, v.len)) {
        return cfire_owned_str_copy((const char*)p, v.len);
    }
    cfire_c11_fmt_buf tb = cfire_c11_fmt_buf_init();
    size_t i = 0;
    while (i < v.len) {
        size_t before = i;
        uint32_t cp = cfire_c11_utf8_decode_one((const char*)p, v.len, &i);
        if (cp == 0xFFFDu && (i - before) == 1u && p[before] >= 0x80u) {
            cfire_c11_fmt_buf_append_bytes(&tb, "\xEF\xBF\xBD", 3u);
        } else if (i > before) {
            cfire_c11_fmt_buf_append_bytes(&tb, (const char*)(p + before), i - before);
        }
    }
    return cfire_c11_fmt_buf_finish(&tb);
}

static inline cfire_owned_vec cfire_c11_str_bytes(cfire_owned_str s) {
    if (s.len == 0 || !s.ptr) {
        cfire_owned_vec empty = { NULL, 0u, 0u };
        return empty;
    }
    cfire_owned_vec out = { NULL, s.len, 0u };
    out.ptr = cfire_alloc(s.len, 1u);
    if (!out.ptr) cfire_c11_panic_at("out of memory in str.bytes", "", 0);
    memcpy(out.ptr, s.ptr, s.len);
    out.cap = s.len;
    return out;
}

static inline cfire_owned_vec cfire_c11_bytes_view_from_str(cfire_owned_str s) {
    cfire_owned_vec v = { (void*)s.ptr, s.len, 0u };
    return v;
}

static inline cfire_owned_vec cfire_c11_bytes_view_from_view(cfire_str_view sv) {
    cfire_owned_vec v = { (void*)sv.ptr, sv.len, 0u };
    return v;
}

// ---------------------------------------------------------------------------
// Dynamic Slice / Vector Helpers (`cfire_owned_vec`, cap == 0 => view sentinel)
// ---------------------------------------------------------------------------

static inline cfire_owned_vec cfire_c11_vec_alloc_exact(size_t elem_size, size_t elem_align, size_t len, size_t cap) {
    cfire_owned_vec v = { NULL, len, cap };
    if (cap == 0) return v;
    size_t sz = elem_size * cap;
    v.ptr = cfire_alloc(sz > 0 ? sz : 1u, elem_align > 0 ? elem_align : 1u);
    if (!v.ptr) cfire_c11_panic_at("out of memory allocating slice", "", 0);
    memset(v.ptr, 0, sz > 0 ? sz : 1u);
    return v;
}

static inline cfire_owned_vec cfire_c11_vec_make_len_cap(int64_t len, int64_t cap, size_t elem_size, size_t elem_align, const char* file, int line) {
    if (len < 0 || cap < len) {
        cfire_c11_panic_at("invalid slice length/capacity in make", file, line);
    }
    size_t ulen = (size_t)len;
    size_t ucap = (size_t)(cap > 0 ? cap : len);
    return cfire_c11_vec_alloc_exact(elem_size, elem_align, ulen, ucap);
}

static inline cfire_owned_vec cfire_c11_vec_clone(cfire_owned_vec v, size_t elem_size, size_t elem_align) {
    if (v.len == 0 || !v.ptr) {
        cfire_owned_vec empty = { NULL, 0u, 0u };
        return empty;
    }
    cfire_owned_vec out = cfire_c11_vec_alloc_exact(elem_size, elem_align, v.len, v.len);
    memcpy(out.ptr, v.ptr, v.len * elem_size);
    return out;
}

static inline cfire_owned_vec cfire_c11_vec_materialize_owned(cfire_owned_vec v, size_t elem_size, size_t elem_align) {
    if (v.cap > 0u) return v;
    return cfire_c11_vec_clone(v, elem_size, elem_align);
}

static inline void cfire_c11_vec_free_elems(cfire_owned_vec* v, size_t elem_size, size_t elem_align) {
    if (v->ptr && v->cap > 0) {
        cfire_free(v->ptr, v->cap * elem_size, elem_align > 0 ? elem_align : 1u);
    }
    v->ptr = NULL;
    v->len = 0;
    v->cap = 0;
}

static inline void cfire_c11_vec_ensure_owned_cap(cfire_owned_vec* v, size_t min_cap, size_t elem_size, size_t elem_align) {
    if (v->cap >= min_cap && (v->cap > 0 || min_cap == 0)) return;
    size_t new_cap = v->cap == 0 ? 4u : v->cap;
    while (new_cap < min_cap) new_cap *= 2u;
    void* np = cfire_alloc(new_cap * elem_size, elem_align > 0 ? elem_align : 1u);
    if (!np) cfire_c11_panic_at("out of memory growing slice", "", 0);
    if (v->ptr && v->len > 0) {
        memcpy(np, v->ptr, v->len * elem_size);
    }
    if (v->ptr && v->cap > 0) {
        cfire_free(v->ptr, v->cap * elem_size, elem_align > 0 ? elem_align : 1u);
    }
    v->ptr = np;
    v->cap = new_cap;
}

static inline void cfire_c11_vec_push(cfire_owned_vec* v, const void* elem, size_t elem_size, size_t elem_align) {
    cfire_c11_vec_ensure_owned_cap(v, v->len + 1u, elem_size, elem_align);
    memcpy((uint8_t*)v->ptr + (v->len * elem_size), elem, elem_size);
    v->len += 1u;
}

static inline cfire_owned_vec cfire_c11_str_split(cfire_owned_str s, cfire_owned_str sep) {
    cfire_owned_vec out = { NULL, 0u, 0u };
    const char* sp = s.ptr ? s.ptr : "";
    const size_t slen = s.len;
    const char* dp = sep.ptr ? sep.ptr : "";
    const size_t dlen = sep.len;
    if (dlen == 0u) {
        size_t i = 0u;
        while (i < slen) {
            size_t prev = i;
            size_t b0 = (unsigned char)sp[i];
            size_t adv = (b0 < 0x80u) ? 1u : ((b0 & 0xE0u) == 0xC0u ? 2u : ((b0 & 0xF0u) == 0xE0u ? 3u : 4u));
            if (prev + adv > slen) adv = slen - prev;
            i = prev + adv;
            cfire_owned_str part = cfire_owned_str_copy(sp + prev, i - prev);
            cfire_c11_vec_push(&out, &part, sizeof(cfire_owned_str), _Alignof(cfire_owned_str));
        }
        return out;
    }
    size_t start = 0u;
    while (start + dlen <= slen) {
        size_t pos = start;
        bool found = false;
        while (pos + dlen <= slen) {
            if (memcmp(sp + pos, dp, dlen) == 0) { found = true; break; }
            ++pos;
        }
        if (!found) break;
        cfire_owned_str part = cfire_owned_str_copy(sp + start, pos - start);
        cfire_c11_vec_push(&out, &part, sizeof(cfire_owned_str), _Alignof(cfire_owned_str));
        start = pos + dlen;
    }
    cfire_owned_str tail = cfire_owned_str_copy(sp + start, slen - start);
    cfire_c11_vec_push(&out, &tail, sizeof(cfire_owned_str), _Alignof(cfire_owned_str));
    return out;
}

static inline cfire_owned_vec cfire_c11_str_split_n(cfire_owned_str s, cfire_owned_str sep, int64_t n_in, const char* file, int line) {
    if (n_in < 0) cfire_c11_panic_at("'split_n' with a negative count", file, line);
    cfire_owned_vec out = { NULL, 0u, 0u };
    if (n_in == 0) return out;
    size_t n = (size_t)n_in;
    const char* sp = s.ptr ? s.ptr : "";
    const size_t slen = s.len;
    const char* dp = sep.ptr ? sep.ptr : "";
    const size_t dlen = sep.len;
    if (dlen == 0u) {
        size_t i = 0u;
        while (i < slen) {
            if (out.len + 1u == n) {
                cfire_owned_str rem = cfire_owned_str_copy(sp + i, slen - i);
                cfire_c11_vec_push(&out, &rem, sizeof(cfire_owned_str), _Alignof(cfire_owned_str));
                return out;
            }
            size_t prev = i;
            (void)cfire_c11_utf8_decode_one(sp, slen, &i);
            cfire_owned_str part = cfire_owned_str_copy(sp + prev, i - prev);
            cfire_c11_vec_push(&out, &part, sizeof(cfire_owned_str), _Alignof(cfire_owned_str));
        }
        return out;
    }
    size_t start = 0u;
    while (out.len + 1u < n && start + dlen <= slen) {
        size_t pos = start;
        bool found = false;
        while (pos + dlen <= slen) {
            if (memcmp(sp + pos, dp, dlen) == 0) { found = true; break; }
            ++pos;
        }
        if (!found) break;
        cfire_owned_str part = cfire_owned_str_copy(sp + start, pos - start);
        cfire_c11_vec_push(&out, &part, sizeof(cfire_owned_str), _Alignof(cfire_owned_str));
        start = pos + dlen;
    }
    cfire_owned_str tail = cfire_owned_str_copy(sp + start, slen - start);
    cfire_c11_vec_push(&out, &tail, sizeof(cfire_owned_str), _Alignof(cfire_owned_str));
    return out;
}

static inline cfire_owned_vec cfire_c11_str_lines(cfire_owned_str s) {
    cfire_owned_vec out = { NULL, 0u, 0u };
    if (!s.ptr || s.len == 0u) return out;
    size_t start = 0u;
    while (start < s.len) {
        size_t pos = start;
        while (pos < s.len && s.ptr[pos] != '\n') ++pos;
        size_t end = pos;
        if (end > start && s.ptr[end - 1u] == '\r') --end;
        cfire_owned_str line = cfire_owned_str_copy(s.ptr + start, end - start);
        cfire_c11_vec_push(&out, &line, sizeof(cfire_owned_str), _Alignof(cfire_owned_str));
        if (pos >= s.len) break;
        start = pos + 1u;
    }
    return out;
}

static inline cfire_owned_vec cfire_c11_str_chars(cfire_owned_str s) {
    cfire_owned_vec out = { NULL, 0u, 0u };
    if (!s.ptr || s.len == 0u) return out;
    cfire_c11_vec_ensure_owned_cap(&out, s.len, sizeof(uint32_t), _Alignof(uint32_t));
    size_t pos = 0u;
    while (pos < s.len) {
        uint32_t cp = cfire_c11_utf8_decode_one(s.ptr, s.len, &pos);
        cfire_c11_vec_push(&out, &cp, sizeof(uint32_t), _Alignof(uint32_t));
    }
    return out;
}

static inline bool cfire_c11_vec_pop(cfire_owned_vec* v, void* out_elem, size_t elem_size) {
    if (v->len == 0 || !v->ptr) return false;
    v->len -= 1u;
    if (out_elem) {
        memcpy(out_elem, (const uint8_t*)v->ptr + (v->len * elem_size), elem_size);
    }
    return true;
}

static inline const void* cfire_c11_vec_get_ptr(const cfire_owned_vec* v, int64_t idx, size_t elem_size, const char* file, int line) {
    if (idx < 0 || (uint64_t)idx >= (uint64_t)v->len) {
        char msg[160];
        snprintf(msg, sizeof(msg), "index out of bounds: index %" PRId64 " out of bounds for length %zu", idx, v->len);
        cfire_c11_panic_at(msg, file, line);
    }
    return (const uint8_t*)v->ptr + ((size_t)idx * elem_size);
}

static inline void* cfire_c11_vec_mut_ptr(cfire_owned_vec* v, int64_t idx, size_t elem_size, const char* file, int line) {
    if (idx < 0 || (uint64_t)idx >= (uint64_t)v->len) {
        char msg[160];
        snprintf(msg, sizeof(msg), "index out of bounds: index %" PRId64 " out of bounds for length %zu", idx, v->len);
        cfire_c11_panic_at(msg, file, line);
    }
    return (uint8_t*)v->ptr + ((size_t)idx * elem_size);
}

static inline cfire_owned_vec cfire_c11_vec_slice_view(cfire_owned_vec v, bool has_start, int64_t start, bool has_end, int64_t end, size_t elem_size, const char* file, int line) {
    int64_t st = has_start ? start : 0;
    int64_t en = has_end ? end : (int64_t)v.len;
    if (st < 0 || en < 0 || st > en || (uint64_t)en > (uint64_t)v.len) {
        char msg[160];
        snprintf(msg, sizeof(msg), "slice range %" PRId64 "..%" PRId64 " out of bounds for length %zu", st, en, v.len);
        cfire_c11_panic_at(msg, file, line);
    }
    size_t n = (size_t)(en - st);
    if (n == 0 || !v.ptr) {
        cfire_owned_vec empty = { NULL, 0u, 0u };
        return empty;
    }
    cfire_owned_vec sv = { (uint8_t*)v.ptr + ((size_t)st * elem_size), n, 0u };
    return sv;
}

static inline cfire_owned_vec cfire_c11_vec_slice(cfire_owned_vec v, bool has_start, int64_t start, bool has_end, int64_t end, size_t elem_size, size_t elem_align, const char* file, int line) {
    cfire_owned_vec sv = cfire_c11_vec_slice_view(v, has_start, start, has_end, end, elem_size, file, line);
    return cfire_c11_vec_clone(sv, elem_size, elem_align);
}

static inline void cfire_c11_vec_reverse(void* data, size_t len, size_t elem_size) {
    if (!data || len < 2u || elem_size == 0u) return;
    uint8_t stack_buf[256];
    uint8_t* tmp = (elem_size <= sizeof(stack_buf)) ? stack_buf : (uint8_t*)cfire_alloc(elem_size, 16u);
    if (!tmp) cfire_c11_panic_at("out of memory in vec_reverse", "", 0);
    size_t lo = 0u, hi = len - 1u;
    uint8_t* base = (uint8_t*)data;
    while (lo < hi) {
        uint8_t* a = base + lo * elem_size;
        uint8_t* b = base + hi * elem_size;
        memcpy(tmp, a, elem_size);
        memcpy(a, b, elem_size);
        memcpy(b, tmp, elem_size);
        ++lo;
        --hi;
    }
    if (tmp != stack_buf) cfire_free(tmp, elem_size, 16u);
}

static inline void cfire_c11_vec_insert(cfire_owned_vec* v, int64_t idx, const void* elem, size_t elem_size, size_t elem_align, const char* file, int line) {
    if (idx < 0 || (uint64_t)idx > (uint64_t)v->len) {
        char msg[160];
        snprintf(msg, sizeof(msg), "insert index %" PRId64 " out of bounds for length %zu", idx, v->len);
        cfire_c11_panic_at(msg, file, line);
    }
    size_t u = (size_t)idx;
    cfire_c11_vec_ensure_owned_cap(v, v->len + 1u, elem_size, elem_align);
    uint8_t* base = (uint8_t*)v->ptr;
    if (u < v->len) {
        memmove(base + (u + 1u) * elem_size, base + u * elem_size, (v->len - u) * elem_size);
    }
    memcpy(base + u * elem_size, elem, elem_size);
    v->len += 1u;
}

static inline void cfire_c11_vec_remove(cfire_owned_vec* v, int64_t idx, void* out_elem, size_t elem_size, const char* file, int line) {
    if (idx < 0 || (uint64_t)idx >= (uint64_t)v->len || !v->ptr) {
        char msg[160];
        snprintf(msg, sizeof(msg), "remove index %" PRId64 " out of bounds for length %zu", idx, v->len);
        cfire_c11_panic_at(msg, file, line);
    }
    size_t u = (size_t)idx;
    uint8_t* base = (uint8_t*)v->ptr;
    if (out_elem) memcpy(out_elem, base + u * elem_size, elem_size);
    if (u + 1u < v->len) {
        memmove(base + u * elem_size, base + (u + 1u) * elem_size, (v->len - u - 1u) * elem_size);
    }
    v->len -= 1u;
}

static inline void cfire_c11_vec_swap_remove(cfire_owned_vec* v, int64_t idx, void* out_elem, size_t elem_size, const char* file, int line) {
    if (idx < 0 || (uint64_t)idx >= (uint64_t)v->len || !v->ptr) {
        char msg[160];
        snprintf(msg, sizeof(msg), "swap_remove index %" PRId64 " out of bounds for length %zu", idx, v->len);
        cfire_c11_panic_at(msg, file, line);
    }
    size_t u = (size_t)idx;
    uint8_t* base = (uint8_t*)v->ptr;
    if (out_elem) memcpy(out_elem, base + u * elem_size, elem_size);
    if (u + 1u < v->len) {
        memcpy(base + u * elem_size, base + (v->len - 1u) * elem_size, elem_size);
    }
    v->len -= 1u;
}

// ---------------------------------------------------------------------------
// Arithmetic, Bitwise Shifts & Checked Conversions (100% parity with C++ backend)
// ---------------------------------------------------------------------------

static inline int64_t cfire_c11_neg_i64(int64_t a, const char* file, int line) {
    if (CFIRE_TRAP_OVERFLOW && a == INT64_MIN) cfire_c11_panic_at("integer overflow in unary '-'", file, line);
    return (int64_t)(0ULL - (uint64_t)a);
}

static inline int64_t cfire_c11_add_i64(int64_t a, int64_t b, const char* file, int line) {
    int64_t r = (int64_t)((uint64_t)a + (uint64_t)b);
    if (CFIRE_TRAP_OVERFLOW) {
        if ((b > 0 && a > INT64_MAX - b) || (b < 0 && a < INT64_MIN - b)) {
            cfire_c11_panic_at("integer overflow in '+'", file, line);
        }
    }
    return r;
}

static inline int64_t cfire_c11_sub_i64(int64_t a, int64_t b, const char* file, int line) {
    int64_t r = (int64_t)((uint64_t)a - (uint64_t)b);
    if (CFIRE_TRAP_OVERFLOW) {
        if ((b < 0 && a > INT64_MAX + b) || (b > 0 && a < INT64_MIN + b)) {
            cfire_c11_panic_at("integer overflow in '-'", file, line);
        }
    }
    return r;
}

static inline int64_t cfire_c11_mul_i64(int64_t a, int64_t b, const char* file, int line) {
    if (CFIRE_TRAP_OVERFLOW) {
        if ((a == -1 && b == INT64_MIN) || (b == -1 && a == INT64_MIN)) {
            cfire_c11_panic_at("integer overflow in '*'", file, line);
        }
        if (a != 0 && b != 0) {
            if (a > 0) {
                if (b > 0 && a > INT64_MAX / b) cfire_c11_panic_at("integer overflow in '*'", file, line);
                if (b < 0 && b < INT64_MIN / a) cfire_c11_panic_at("integer overflow in '*'", file, line);
            } else {
                if (b > 0 && a < INT64_MIN / b) cfire_c11_panic_at("integer overflow in '*'", file, line);
                if (b < 0 && a < INT64_MAX / b) cfire_c11_panic_at("integer overflow in '*'", file, line);
            }
        }
    }
    return (int64_t)((uint64_t)a * (uint64_t)b);
}

static inline int64_t cfire_c11_div_i64(int64_t a, int64_t b, const char* file, int line) {
    if (b == 0) cfire_c11_panic_at("division by zero", file, line);
    if (a == INT64_MIN && b == -1) return INT64_MIN;
    return a / b;
}

static inline int64_t cfire_c11_mod_i64(int64_t a, int64_t b, const char* file, int line) {
    if (b == 0) cfire_c11_panic_at("division by zero", file, line);
    if (a == INT64_MIN && b == -1) return 0;
    return a % b;
}

static inline int64_t cfire_c11_checked_signed_val(int64_t r, int64_t lo, int64_t hi, const char* op, const char* file, int line) {
    if (CFIRE_TRAP_OVERFLOW && (r < lo || r > hi)) {
        char msg[64];
        snprintf(msg, sizeof(msg), "integer overflow in '%s'", op);
        cfire_c11_panic_at(msg, file, line);
    }
    return r;
}

static inline uint64_t cfire_c11_checked_unsigned_val(uint64_t r, uint64_t hi, const char* op, const char* file, int line) {
    (void)op; (void)file; (void)line;
    return r & hi;
}

static inline uint64_t cfire_c11_add_u64(uint64_t a, uint64_t b, const char* file, int line) {
    (void)file; (void)line;
    return a + b;
}

static inline uint64_t cfire_c11_sub_u64(uint64_t a, uint64_t b, const char* file, int line) {
    (void)file; (void)line;
    return a - b;
}

static inline uint64_t cfire_c11_mul_u64(uint64_t a, uint64_t b, const char* file, int line) {
    (void)file; (void)line;
    return a * b;
}

static inline uint64_t cfire_c11_div_u64(uint64_t a, uint64_t b, const char* file, int line) {
    if (b == 0) cfire_c11_panic_at("division by zero", file, line);
    return a / b;
}

static inline uint64_t cfire_c11_mod_u64(uint64_t a, uint64_t b, const char* file, int line) {
    if (b == 0) cfire_c11_panic_at("division by zero", file, line);
    return a % b;
}

static inline int64_t cfire_c11_shl_i64(int64_t a, int64_t b, unsigned width, const char* file, int line) {
    if (b < 0 || (uint64_t)b >= width) cfire_c11_panic_at("shift count out of range", file, line);
    return (int64_t)(((uint64_t)a) << (unsigned)b);
}

static inline int64_t cfire_c11_shr_i64(int64_t a, int64_t b, unsigned width, const char* file, int line) {
    if (b < 0 || (uint64_t)b >= width) cfire_c11_panic_at("shift count out of range", file, line);
    if (a >= 0) return (int64_t)(((uint64_t)a) >> (unsigned)b);
    return (int64_t)(~((~(uint64_t)a) >> (unsigned)b));
}

static inline uint64_t cfire_c11_shl_u64(uint64_t a, uint64_t b, unsigned width, const char* file, int line) {
    if (b >= width) cfire_c11_panic_at("shift count out of range", file, line);
    return a << (unsigned)b;
}

static inline uint64_t cfire_c11_shr_u64(uint64_t a, uint64_t b, unsigned width, const char* file, int line) {
    if (b >= width) cfire_c11_panic_at("shift count out of range", file, line);
    return a >> (unsigned)b;
}

static inline int64_t cfire_c11_narrow_signed(int64_t v, int64_t lo, int64_t hi, const char* file, int line) {
    if (v < lo || v > hi) cfire_c11_panic_at("integer conversion out of range", file, line);
    return v;
}

static inline uint64_t cfire_c11_narrow_s2u(int64_t v, uint64_t hi, const char* file, int line) {
    if (v < 0 || (uint64_t)v > hi) cfire_c11_panic_at("integer conversion out of range", file, line);
    return (uint64_t)v;
}

static inline int64_t cfire_c11_narrow_u2s(uint64_t v, int64_t hi, const char* file, int line) {
    if (v > (uint64_t)hi) cfire_c11_panic_at("integer conversion out of range", file, line);
    return (int64_t)v;
}

static inline uint64_t cfire_c11_narrow_u2u(uint64_t v, uint64_t hi, const char* file, int line) {
    if (v > hi) cfire_c11_panic_at("integer conversion out of range", file, line);
    return v;
}

static inline int64_t cfire_c11_f64_to_signed(double v, int64_t lo, int64_t hi, const char* file, int line) {
    if (isnan(v) || isinf(v) || v < (double)lo || v >= 9223372036854775808.0) {
        cfire_c11_panic_at("float conversion out of range", file, line);
    }
    int64_t r = (int64_t)v;
    if (r < lo || r > hi) cfire_c11_panic_at("float conversion out of range", file, line);
    return r;
}

static inline uint64_t cfire_c11_wrapping_shl_u64(uint64_t a, int64_t b, unsigned width) {
    unsigned sh = (unsigned)((uint64_t)b & (uint64_t)(width - 1u));
    uint64_t mask = (width == 64u) ? UINT64_MAX : ((UINT64_C(1) << width) - 1u);
    return (a << sh) & mask;
}

static inline int64_t cfire_c11_wrapping_shl_i64(int64_t a, int64_t b, unsigned width) {
    unsigned sh = (unsigned)((uint64_t)b & (uint64_t)(width - 1u));
    uint64_t u = ((uint64_t)a) << sh;
    if (width < 64u) {
        uint64_t sign_bit = UINT64_C(1) << (width - 1u);
        uint64_t mask = (UINT64_C(1) << width) - 1u;
        u &= mask;
        if (u & sign_bit) u |= ~mask;
    }
    return (int64_t)u;
}

static inline uint64_t cfire_c11_wrapping_shr_u64(uint64_t a, int64_t b, unsigned width) {
    unsigned sh = (unsigned)((uint64_t)b & (uint64_t)(width - 1u));
    uint64_t mask = (width == 64u) ? UINT64_MAX : ((UINT64_C(1) << width) - 1u);
    return (a & mask) >> sh;
}

static inline int64_t cfire_c11_wrapping_shr_i64(int64_t a, int64_t b, unsigned width) {
    unsigned sh = (unsigned)((uint64_t)b & (uint64_t)(width - 1u));
    if (a >= 0) return (int64_t)(((uint64_t)a) >> sh);
    return (int64_t)(~((~(uint64_t)a) >> sh));
}

static inline bool cfire_c11_checked_shl_i64(int64_t a, int64_t b, unsigned width, int64_t* out) {
    if (b < 0 || (uint64_t)b >= width) return false;
    uint64_t u = ((uint64_t)a) << (unsigned)b;
    if (width < 64u) {
        uint64_t sign_bit = UINT64_C(1) << (width - 1u);
        uint64_t mask = (UINT64_C(1) << width) - 1u;
        u &= mask;
        if (u & sign_bit) u |= ~mask;
    }
    *out = (int64_t)u;
    return true;
}

static inline bool cfire_c11_checked_shl_u64(uint64_t a, int64_t b, unsigned width, uint64_t* out) {
    if (b < 0 || (uint64_t)b >= width) return false;
    uint64_t mask = (width == 64u) ? UINT64_MAX : ((UINT64_C(1) << width) - 1u);
    *out = (a << (unsigned)b) & mask;
    return true;
}

static inline bool cfire_c11_checked_shr_i64(int64_t a, int64_t b, unsigned width, int64_t* out) {
    if (b < 0 || (uint64_t)b >= width) return false;
    *out = (a >= 0) ? (int64_t)(((uint64_t)a) >> (unsigned)b)
                    : (int64_t)(~((~(uint64_t)a) >> (unsigned)b));
    return true;
}

static inline bool cfire_c11_checked_shr_u64(uint64_t a, int64_t b, unsigned width, uint64_t* out) {
    if (b < 0 || (uint64_t)b >= width) return false;
    uint64_t mask = (width == 64u) ? UINT64_MAX : ((UINT64_C(1) << width) - 1u);
    *out = (a & mask) >> (unsigned)b;
    return true;
}

static inline bool cfire_c11_try_signed(int64_t v, int64_t lo, int64_t hi, int64_t* out) {
    if (v < lo || v > hi) return false;
    *out = v;
    return true;
}

static inline bool cfire_c11_try_s2u(int64_t v, uint64_t hi, uint64_t* out) {
    if (v < 0 || (uint64_t)v > hi) return false;
    *out = (uint64_t)v;
    return true;
}

static inline bool cfire_c11_try_u2s(uint64_t v, int64_t hi, int64_t* out) {
    if (v > (uint64_t)hi) return false;
    *out = (int64_t)v;
    return true;
}

static inline bool cfire_c11_try_u2u(uint64_t v, uint64_t hi, uint64_t* out) {
    if (v > hi) return false;
    *out = v;
    return true;
}

static inline bool cfire_c11_try_f64_to_signed(double v, int64_t lo, int64_t hi, int64_t* out) {
    if (isnan(v) || isinf(v) || v < (double)lo || v >= 9223372036854775808.0) return false;
    double t = trunc(v);
    if (t != v) return false;
    int64_t r = (int64_t)t;
    if (r < lo || r > hi) return false;
    *out = r;
    return true;
}

static inline bool cfire_c11_try_f64_to_unsigned(double v, uint64_t hi, uint64_t* out) {
    if (isnan(v) || isinf(v) || v < 0.0 || v >= 18446744073709551616.0) return false;
    double t = trunc(v);
    if (t != v) return false;
    uint64_t r = (uint64_t)t;
    if (r > hi) return false;
    *out = r;
    return true;
}


static inline uint64_t cfire_c11_f64_to_unsigned(double v, uint64_t hi, const char* file, int line) {
    if (isnan(v) || isinf(v) || v <= -1.0 || v >= 18446744073709551616.0) {
        cfire_c11_panic_at("float conversion out of range", file, line);
    }
    double t = trunc(v);
    if (t < 0.0) cfire_c11_panic_at("float conversion out of range", file, line);
    uint64_t r = (uint64_t)t;
    if (r > hi) cfire_c11_panic_at("float conversion out of range", file, line);
    return r;
}

static inline cfire_owned_vec cfire_c11_take_owned_str_array(const cfire_owned_str* items, size_t count) {
    cfire_owned_vec out = { NULL, 0u, 0u };
    if (!items || count == 0u) return out;
    size_t elem_sz = sizeof(cfire_owned_str);
    cfire_owned_str* dst = (cfire_owned_str*)cfire_alloc(count * elem_sz, _Alignof(cfire_owned_str));
    if (!dst) cfire_c11_panic_at("out of memory in take_owned_str_array", __FILE__, __LINE__);
    for (size_t i = 0; i < count; ++i) {
        const char* p = items[i].ptr ? items[i].ptr : "";
        dst[i] = cfire_owned_str_copy(p, items[i].len);
    }
    out.ptr = (void*)dst;
    out.len = count;
    out.cap = count;
    return out;
}

static inline bool cfire_c11_checked_add_i64(int64_t a, int64_t b, int64_t lo, int64_t hi, int64_t* out) {
    if ((b > 0 && a > INT64_MAX - b) || (b < 0 && a < INT64_MIN - b)) return false;
    int64_t r = (int64_t)((uint64_t)a + (uint64_t)b);
    if (r < lo || r > hi) return false;
    *out = r;
    return true;
}

static inline bool cfire_c11_checked_sub_i64(int64_t a, int64_t b, int64_t lo, int64_t hi, int64_t* out) {
    if ((b < 0 && a > INT64_MAX + b) || (b > 0 && a < INT64_MIN + b)) return false;
    int64_t r = (int64_t)((uint64_t)a - (uint64_t)b);
    if (r < lo || r > hi) return false;
    *out = r;
    return true;
}

static inline bool cfire_c11_checked_mul_i64(int64_t a, int64_t b, int64_t lo, int64_t hi, int64_t* out) {
    if ((a == -1 && b == INT64_MIN) || (b == -1 && a == INT64_MIN)) return false;
    if (a != 0 && b != 0) {
        if (a > 0) {
            if ((b > 0 && a > INT64_MAX / b) || (b < 0 && b < INT64_MIN / a)) return false;
        } else {
            if ((b > 0 && a < INT64_MIN / b) || (b < 0 && a < INT64_MAX / b)) return false;
        }
    }
    int64_t r = (int64_t)((uint64_t)a * (uint64_t)b);
    if (r < lo || r > hi) return false;
    *out = r;
    return true;
}

static inline bool cfire_c11_checked_div_i64(int64_t a, int64_t b, int64_t lo, int64_t hi, int64_t* out) {
    if (b == 0 || (a == INT64_MIN && b == -1)) return false;
    int64_t r = a / b;
    if (r < lo || r > hi) return false;
    *out = r;
    return true;
}

static inline bool cfire_c11_checked_add_u64(uint64_t a, uint64_t b, uint64_t hi, uint64_t* out) {
    if (a > UINT64_MAX - b) return false;
    uint64_t r = a + b;
    if (r > hi) return false;
    *out = r;
    return true;
}


static inline bool cfire_c11_checked_sub_u64(uint64_t a, uint64_t b, uint64_t hi, uint64_t* out) {
    if (a < b) return false;
    uint64_t r = a - b;
    if (r > hi) return false;
    *out = r;
    return true;
}


static inline bool cfire_c11_checked_mul_u64(uint64_t a, uint64_t b, uint64_t hi, uint64_t* out) {
    if (b != 0u && a > UINT64_MAX / b) return false;
    uint64_t r = a * b;
    if (r > hi) return false;
    *out = r;
    return true;
}


static inline bool cfire_c11_checked_div_u64(uint64_t a, uint64_t b, uint64_t hi, uint64_t* out) {
    if (b == 0u) return false;
    uint64_t r = a / b;
    if (r > hi) return false;
    *out = r;
    return true;
}

static inline int64_t cfire_c11_pow_i64(int64_t base, int64_t exp_in, int64_t lo, int64_t hi, const char* file, int line) {
    if (exp_in < 0) cfire_c11_panic_at("integer 'pow' with a negative exponent", file, line);
    int64_t result = 1;
    int64_t b = base;
    uint64_t e = (uint64_t)exp_in;
    while (e > 0u) {
        if (e & 1u) {
            if (!cfire_c11_checked_mul_i64(result, b, lo, hi, &result)) {
                cfire_c11_panic_at("integer overflow in 'pow'", file, line);
            }
        }
        e >>= 1u;
        if (e > 0u && !cfire_c11_checked_mul_i64(b, b, lo, hi, &b)) {
            cfire_c11_panic_at("integer overflow in 'pow'", file, line);
        }
    }
    if (result < lo || result > hi) cfire_c11_panic_at("integer overflow in 'pow'", file, line);
    return result;
}

static inline uint64_t cfire_c11_pow_u64(uint64_t base, int64_t exp_in, bool exp_signed, uint64_t hi, const char* file, int line) {
    if (exp_signed && exp_in < 0) cfire_c11_panic_at("integer 'pow' with a negative exponent", file, line);
    uint64_t result = 1u;
    uint64_t b = base;
    uint64_t e = (uint64_t)exp_in;
    while (e > 0u) {
        if (e & 1u) {
            if (!cfire_c11_checked_mul_u64(result, b, hi, &result)) {
                cfire_c11_panic_at("integer overflow in 'pow'", file, line);
            }
        }
        e >>= 1u;
        if (e > 0u && !cfire_c11_checked_mul_u64(b, b, hi, &b)) {
            cfire_c11_panic_at("integer overflow in 'pow'", file, line);
        }
    }
    if (result > hi) cfire_c11_panic_at("integer overflow in 'pow'", file, line);
    return result;
}

static inline uint32_t cfire_c11_count_ones(uint64_t x, unsigned bits) {
    uint64_t mask = (bits >= 64u) ? UINT64_MAX : ((UINT64_C(1) << bits) - 1u);
    uint64_t v = x & mask;
    uint32_t cnt = 0u;
    while (v != 0u) { v &= (v - 1u); ++cnt; }
    return cnt;
}

static inline uint32_t cfire_c11_leading_zeros(uint64_t x, unsigned bits) {
    uint64_t mask = (bits >= 64u) ? UINT64_MAX : ((UINT64_C(1) << bits) - 1u);
    uint64_t v = x & mask;
    if (v == 0u) return (uint32_t)bits;
    uint32_t lz = 0u;
    uint64_t bit = UINT64_C(1) << (bits - 1u);
    while ((v & bit) == 0u) { ++lz; bit >>= 1u; }
    return lz;
}

static inline uint32_t cfire_c11_trailing_zeros(uint64_t x, unsigned bits) {
    uint64_t mask = (bits >= 64u) ? UINT64_MAX : ((UINT64_C(1) << bits) - 1u);
    uint64_t v = x & mask;
    if (v == 0u) return (uint32_t)bits;
    uint32_t tz = 0u;
    while ((v & 1u) == 0u) { ++tz; v >>= 1u; }
    return tz;
}

static inline bool cfire_c11_is_power_of_two_u(uint64_t x, unsigned bits) {
    uint64_t mask = (bits >= 64u) ? UINT64_MAX : ((UINT64_C(1) << bits) - 1u);
    uint64_t v = x & mask;
    return v != 0u && ((v & (v - 1u)) == 0u);
}

static inline int64_t cfire_c11_div_euclid_i64(int64_t a, int64_t b, int64_t lo, const char* file, int line) {
    if (b == 0) cfire_c11_panic_at("division by zero in 'div_euclid'", file, line);
    if (a == lo && b == -1) cfire_c11_panic_at("integer overflow in 'div_euclid'", file, line);
    int64_t q = a / b;
    if (a % b < 0) q = (b > 0) ? (q - 1) : (q + 1);
    return q;
}

static inline int64_t cfire_c11_rem_euclid_i64(int64_t a, int64_t b, const char* file, int line) {
    if (b == 0) cfire_c11_panic_at("division by zero in 'rem_euclid'", file, line);
    if (b == -1) return 0;
    int64_t r = a % b;
    if (r < 0) r = (b < 0) ? (r - b) : (r + b);
    return r;
}

static inline double cfire_c11_rem_euclid_f64(double a, double b) {
    double r = fmod(a, b);
    if (r < 0.0) r += fabs(b);
    return r;
}

static inline float cfire_c11_rem_euclid_f32(float a, float b) {
    float r = fmodf(a, b);
    if (r < 0.0f) r += fabsf(b);
    return r;
}

static inline int64_t cfire_c11_wrapping_div_i64(int64_t a, int64_t b, int64_t lo, const char* file, int line) {
    if (b == 0) cfire_c11_panic_at("division by zero in 'wrapping_div'", file, line);
    if (a == lo && b == -1) return a;
    return a / b;
}

static inline uint64_t cfire_c11_wrapping_div_u64(uint64_t a, uint64_t b, const char* file, int line) {
    if (b == 0u) cfire_c11_panic_at("division by zero in 'wrapping_div'", file, line);
    return a / b;
}

static inline int64_t cfire_c11_sat_add_i64(int64_t a, int64_t b, int64_t lo, int64_t hi) {
    int64_t r = 0;
    if (cfire_c11_checked_add_i64(a, b, lo, hi, &r)) return r;
    return (b < 0) ? lo : hi;
}

static inline int64_t cfire_c11_sat_sub_i64(int64_t a, int64_t b, int64_t lo, int64_t hi) {
    int64_t r = 0;
    if (cfire_c11_checked_sub_i64(a, b, lo, hi, &r)) return r;
    return (b < 0) ? hi : lo;
}

static inline int64_t cfire_c11_sat_mul_i64(int64_t a, int64_t b, int64_t lo, int64_t hi) {
    int64_t r = 0;
    if (cfire_c11_checked_mul_i64(a, b, lo, hi, &r)) return r;
    return ((a < 0) != (b < 0)) ? lo : hi;
}

static inline int64_t cfire_c11_sat_div_i64(int64_t a, int64_t b, int64_t lo, int64_t hi, const char* file, int line) {
    if (b == 0) cfire_c11_panic_at("division by zero in 'saturating_div'", file, line);
    if (a == lo && b == -1) return hi;
    int64_t r = a / b;
    if (r < lo) return lo;
    if (r > hi) return hi;
    return r;
}

static inline uint64_t cfire_c11_sat_add_u64(uint64_t a, uint64_t b, uint64_t hi) {
    uint64_t r = 0u;
    if (cfire_c11_checked_add_u64(a, b, hi, &r)) return r;
    return hi;
}

static inline uint64_t cfire_c11_sat_sub_u64(uint64_t a, uint64_t b) {
    return (a >= b) ? (a - b) : 0u;
}

static inline uint64_t cfire_c11_sat_mul_u64(uint64_t a, uint64_t b, uint64_t hi) {
    uint64_t r = 0u;
    if (cfire_c11_checked_mul_u64(a, b, hi, &r)) return r;
    return hi;
}


static inline cfire_owned_vec cfire_c11_str_views_from_vec(cfire_owned_vec xs) {
    cfire_owned_vec out = { NULL, 0u, 0u };
    if (!xs.ptr || xs.len == 0u) return out;
    cfire_str_view* dst = (cfire_str_view*)cfire_alloc(
        xs.len * sizeof(cfire_str_view), _Alignof(cfire_str_view));
    if (!dst) cfire_c11_panic_at("out of memory in str_views", __FILE__, __LINE__);
    const cfire_owned_str* src = (const cfire_owned_str*)xs.ptr;
    for (size_t i = 0; i < xs.len; ++i) {
        dst[i].ptr = src[i].ptr ? src[i].ptr : "";
        dst[i].len = src[i].len;
    }
    out.ptr = (void*)dst;
    out.len = xs.len;
    out.cap = xs.len;
    return out;
}

static inline cfire_owned_vec cfire_c11_take_f32_from_bytes(cfire_owned_bytes* b) {
    cfire_owned_vec out = { NULL, 0u, 0u };
    if (b && b->ptr && b->len >= sizeof(float)) {
        size_t count = b->len / sizeof(float);
        float* dst = (float*)cfire_alloc(count * sizeof(float), _Alignof(float));
        if (!dst) cfire_c11_panic_at("out of memory in take_f32_from_bytes", __FILE__, __LINE__);
        memcpy(dst, b->ptr, count * sizeof(float));
        out.ptr = (void*)dst;
        out.len = count;
        out.cap = count;
    }
    if (b) cfire_owned_bytes_free(b);
    return out;
}

static inline cfire_owned_vec cfire_c11_unpack_str_list(cfire_owned_bytes* b) {
    cfire_owned_vec out = { NULL, 0u, 0u };
    if (!b || !b->ptr || b->len < 4u) {
        if (b) cfire_owned_bytes_free(b);
        return out;
    }
    const uint8_t* p = b->ptr;
    size_t total = b->len;
    size_t off = 0u;
    uint32_t count = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    off = 4u;
    if (count > 0u) {
        cfire_owned_str* dst = (cfire_owned_str*)cfire_alloc(
            (size_t)count * sizeof(cfire_owned_str), _Alignof(cfire_owned_str));
        if (!dst) cfire_c11_panic_at("out of memory in unpack_str_list", __FILE__, __LINE__);
        size_t actual = 0u;
        for (uint32_t i = 0u; i < count && off + 4u <= total; ++i) {
            uint32_t slen = (uint32_t)p[off] | ((uint32_t)p[off + 1u] << 8) |
                            ((uint32_t)p[off + 2u] << 16) | ((uint32_t)p[off + 3u] << 24);
            off += 4u;
            if (off + (size_t)slen > total) break;
            dst[actual++] = cfire_owned_str_copy((const char*)(p + off), (size_t)slen);
            off += (size_t)slen;
        }
        out.ptr = (void*)dst;
        out.len = actual;
        out.cap = (size_t)count;
    }
    cfire_owned_bytes_free(b);
    return out;
}

static inline cfire_owned_str cfire_c11_str_slice_from_ptr(const void* ptr, size_t len) {
    if (!ptr || len == 0u) {
        cfire_owned_str empty = { (char*)"", 0u, 0u };
        return empty;
    }
    return cfire_owned_str_copy((const char*)ptr, len);
}

static inline cfire_owned_vec cfire_c11_bytes_slice_from_ptr(const void* ptr, size_t len) {
    cfire_owned_vec out = { NULL, 0u, 0u };
    if (!ptr || len == 0u) return out;
    uint8_t* dst = (uint8_t*)cfire_alloc(len, _Alignof(uint8_t));
    if (!dst) cfire_c11_panic_at("out of memory in bytes_slice", __FILE__, __LINE__);
    memcpy(dst, ptr, len);
    out.ptr = (void*)dst;
    out.len = len;
    out.cap = len;
    return out;
}

static inline void cfire_c11_write_f32_rgba(float* out, float r, float g, float b, float a) {
    if (!out) return;
    out[0] = r;
    out[1] = g;
    out[2] = b;
    out[3] = a;
}

typedef struct cfire_sqlite_conn {
    void* db;
} cfire_sqlite_conn;

static inline void* cfire_c11_closure_heap_alloc(cfire_closure_void cl) {
    if (!cl.fn) return NULL;
    cfire_closure_void* hp = (cfire_closure_void*)cfire_alloc(
        sizeof(cfire_closure_void), _Alignof(cfire_closure_void));
    if (!hp) cfire_c11_panic_at("out of memory in closure_heap_alloc", __FILE__, __LINE__);
    *hp = cl;
    return (void*)hp;
}

static inline void cfire_c11_closure_heap_drop(void* ud) {
    if (!ud) return;
    cfire_closure_void* cl = (cfire_closure_void*)ud;
    if (cl->drop) cl->drop(cl->ctx);
    cfire_free(cl, sizeof(cfire_closure_void), _Alignof(cfire_closure_void));
}

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wcast-function-type-mismatch"
#endif

typedef void (*cfire_c11_sig_fn)(void*, int32_t);
static inline void cfire_c11_sig_trampoline(int32_t sig, void* ud) {
    cfire_closure_void* cl = (cfire_closure_void*)ud;
    if (cl && cl->fn) ((cfire_c11_sig_fn)(cl->fn))(cl->ctx, sig);
}

typedef void (*cfire_c11_frame_fn)(void*, float);
static inline void cfire_c11_surface_frame_trampoline(void* ud, float dt) {
    cfire_closure_void* cl = (cfire_closure_void*)ud;
    if (cl && cl->fn) ((cfire_c11_frame_fn)(cl->fn))(cl->ctx, dt);
}

typedef void (*cfire_c11_life_fn)(void*, bool);
static inline void cfire_c11_surface_life_trampoline(void* ud, bool active) {
    cfire_closure_void* cl = (cfire_closure_void*)ud;
    if (cl && cl->fn) ((cfire_c11_life_fn)(cl->fn))(cl->ctx, active);
}

typedef void (*cfire_c11_eval21_fn)(
    void*,
    float, float, float, float,
    float, float, float, float,
    float, float, float, float,
    float, float, float, float,
    float, float, float, float,
    float*
);
static inline void cfire_c11_surface_eval_trampoline(
    void* ud,
    float lx, float ly, float sw, float sh,
    float fr, float fg, float fb, float fa,
    float br, float bg, float bb, float ba,
    float p0x, float p0y, float p0z, float p0w,
    float p1x, float p1y, float ts, float aa,
    float* out_r, float* out_g, float* out_b, float* out_a
) {
    cfire_closure_void* cl = (cfire_closure_void*)ud;
    float rgba[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    if (cl && cl->fn) {
        ((cfire_c11_eval21_fn)(cl->fn))(
            cl->ctx,
            lx, ly, sw, sh,
            fr, fg, fb, fa,
            br, bg, bb, ba,
            p0x, p0y, p0z, p0w,
            p1x, p1y, ts, aa,
            rgba);
    }
    if (out_r) *out_r = rgba[0];
    if (out_g) *out_g = rgba[1];
    if (out_b) *out_b = rgba[2];
    if (out_a) *out_a = rgba[3];
}

#if defined(__clang__)
#pragma clang diagnostic pop
#endif

// ---------------------------------------------------------------------------
// Portable Hashing & Merge Sort Helpers (ISO C11)
// ---------------------------------------------------------------------------

static inline uint64_t cfire_c11_hash_bytes(const void* ptr, size_t len) {
    uint64_t h = UINT64_C(14695981039346656037);
    const unsigned char* p = (const unsigned char*)ptr;
    for (size_t i = 0u; i < len; ++i) {
        h ^= (uint64_t)p[i];
        h *= UINT64_C(1099511628211);
    }
    return h;
}

static inline uint64_t cfire_c11_hash_u64(uint64_t v) {
    v ^= v >> 30u;
    v *= UINT64_C(0xbf58476d1ce4e5b9);
    v ^= v >> 27u;
    v *= UINT64_C(0x94d049bb133111eb);
    v ^= v >> 31u;
    return v;
}

static inline uint64_t cfire_c11_hash_f64(double v) {
    if (v == 0.0) v = 0.0;
    uint64_t bits = 0u;
    memcpy(&bits, &v, sizeof(bits));
    return cfire_c11_hash_u64(bits);
}

static inline uint64_t cfire_c11_hash_f32(float v) {
    if (v == 0.0f) v = 0.0f;
    uint32_t bits = 0u;
    memcpy(&bits, &v, sizeof(bits));
    return cfire_c11_hash_u64((uint64_t)bits);
}

static inline uint64_t cfire_c11_hash_combine(uint64_t seed, uint64_t h) {
    return seed ^ (h + UINT64_C(0x9e3779b97f4a7c15) + (seed << 6u) + (seed >> 2u));
}

typedef bool (*cfire_c11_sort_less_fn)(const void* a, const void* b, void* fn_ptr, void* ctx);

static inline void cfire_c11_msort_rec(
    uint8_t* arr,
    uint8_t* tmp,
    size_t left,
    size_t right,
    size_t elem_size,
    cfire_c11_sort_less_fn less,
    void* fn_ptr,
    void* ctx
) {
    if (right - left <= 1u) return;
    size_t mid = left + (right - left) / 2u;
    cfire_c11_msort_rec(arr, tmp, left, mid, elem_size, less, fn_ptr, ctx);
    cfire_c11_msort_rec(arr, tmp, mid, right, elem_size, less, fn_ptr, ctx);
    size_t i = left;
    size_t j = mid;
    size_t k = 0u;
    while (i < mid && j < right) {
        if (!less(arr + j * elem_size, arr + i * elem_size, fn_ptr, ctx)) {
            memcpy(tmp + k * elem_size, arr + i * elem_size, elem_size);
            ++i;
        } else {
            memcpy(tmp + k * elem_size, arr + j * elem_size, elem_size);
            ++j;
        }
        ++k;
    }
    while (i < mid) {
        memcpy(tmp + k * elem_size, arr + i * elem_size, elem_size);
        ++i;
        ++k;
    }
    while (j < right) {
        memcpy(tmp + k * elem_size, arr + j * elem_size, elem_size);
        ++j;
        ++k;
    }
    memcpy(arr + left * elem_size, tmp, (right - left) * elem_size);
}

static inline void cfire_c11_msort(
    void* ptr,
    size_t len,
    size_t elem_size,
    cfire_c11_sort_less_fn less,
    void* fn_ptr,
    void* ctx
) {
    if (!ptr || len < 2u || elem_size == 0u || !less) return;
    uint8_t* tmp = (uint8_t*)cfire_alloc(len * elem_size, _Alignof(void*));
    if (!tmp) cfire_c11_panic_at("out of memory in cfire_c11_msort", __FILE__, __LINE__);
    cfire_c11_msort_rec((uint8_t*)ptr, tmp, 0u, len, elem_size, less, fn_ptr, ctx);
    cfire_free(tmp, len * elem_size, _Alignof(void*));
}

#endif // CFIRE_C11_RT_H
