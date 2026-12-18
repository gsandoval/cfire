// runtime/cfire_c11_rt.h — Strict ISO C11 PureBackend Runtime Helpers for cfire
//
// Zero C++ headers, zero GCC/Clang statement expressions, zero VLAs.
// Compiles cleanly under `clang -x c -std=c11 -Wall -Wextra -Werror`.

#ifndef CFIRE_C11_RT_H
#define CFIRE_C11_RT_H

#include "cfire_abi.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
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

static inline _Noreturn void cfire_c11_panic_at(const char* msg, const char* file, int line) {
    const char* m = msg ? msg : "panic";
    cfire_c11_print_panic_prefix(file, line);
    fprintf(stderr, "%s\n", m);
    cfire_rt_dump_backtrace();
    fflush(stderr);
    abort();
}

static inline _Noreturn void cfire_c11_panic_str(cfire_owned_str msg, const char* file, int line) {
    const char* m = (msg.ptr && msg.len > 0) ? msg.ptr : "";
    cfire_c11_print_panic_prefix(file, line);
    fprintf(stderr, "%.*s\n", (int)msg.len, m);
    cfire_owned_str_free(&msg);
    cfire_rt_dump_backtrace();
    fflush(stderr);
    abort();
}

static inline void cfire_c11_assert_at(bool cond, const char* msg, const char* file, int line) {
    if (!cond) {
        if (file && file[0] != '\0' && line > 0) {
            cfire_c11_print_panic_prefix(file, line);
            fprintf(stderr, "assertion failed: %s\n", msg ? msg : "assertion failed");
        } else {
            fprintf(stderr, "panic: %s\n", msg ? msg : "assertion failed");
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

static inline void cfire_c11_fmt_buf_drop(cfire_c11_fmt_buf* b) {
    if (b->data && b->cap > 0) {
        cfire_free(b->data, b->cap, 1u);
    }
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

static inline cfire_owned_str cfire_c11_fmt_char_val(uint32_t cp, cfire_fmt_spec spec) {
    uint8_t utf8[4];
    size_t n = 0;
    if (cp < 0x80u) {
        utf8[0] = (uint8_t)cp;
        n = 1;
    } else if (cp < 0x800u) {
        utf8[0] = (uint8_t)(0xC0u | (cp >> 6));
        utf8[1] = (uint8_t)(0x80u | (cp & 0x3Fu));
        n = 2;
    } else if (cp < 0x10000u) {
        utf8[0] = (uint8_t)(0xE0u | (cp >> 12));
        utf8[1] = (uint8_t)(0x80u | ((cp >> 6) & 0x3Fu));
        utf8[2] = (uint8_t)(0x80u | (cp & 0x3Fu));
        n = 3;
    } else {
        utf8[0] = (uint8_t)(0xF0u | (cp >> 18));
        utf8[1] = (uint8_t)(0x80u | ((cp >> 12) & 0x3Fu));
        utf8[2] = (uint8_t)(0x80u | ((cp >> 6) & 0x3Fu));
        utf8[3] = (uint8_t)(0x80u | (cp & 0x3Fu));
        n = 4;
    }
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

static inline cfire_owned_str cfire_c11_str_from_view(cfire_str_view sv) {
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

static inline cfire_owned_str cfire_c11_str_trim(cfire_owned_str s) {
    size_t b = 0;
    while (b < s.len && isspace((unsigned char)s.ptr[b])) ++b;
    size_t e = s.len;
    while (e > b && isspace((unsigned char)s.ptr[e - 1])) --e;
    if (b == e) {
        cfire_owned_str empty = { (char*)"", 0u, 0u };
        return empty;
    }
    return cfire_owned_str_copy(s.ptr + b, e - b);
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
    if (CFIRE_TRAP_OVERFLOW && r > hi) {
        char msg[64];
        snprintf(msg, sizeof(msg), "integer overflow in '%s'", op);
        cfire_c11_panic_at(msg, file, line);
    }
    return r & hi;
}

static inline uint64_t cfire_c11_add_u64(uint64_t a, uint64_t b, const char* file, int line) {
    if (CFIRE_TRAP_OVERFLOW && a > UINT64_MAX - b) cfire_c11_panic_at("integer overflow in '+'", file, line);
    return a + b;
}

static inline uint64_t cfire_c11_sub_u64(uint64_t a, uint64_t b, const char* file, int line) {
    if (CFIRE_TRAP_OVERFLOW && a < b) cfire_c11_panic_at("integer overflow in '-'", file, line);
    return a - b;
}

static inline uint64_t cfire_c11_mul_u64(uint64_t a, uint64_t b, const char* file, int line) {
    if (CFIRE_TRAP_OVERFLOW && b != 0 && a > UINT64_MAX / b) cfire_c11_panic_at("integer overflow in '*'", file, line);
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

#endif // CFIRE_C11_RT_H
