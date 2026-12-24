// runtime/src/wasm_standalone_rt.c — Freestanding C11 Runtime for Standalone wasm32-unknown-unknown
//
// Zero libc, zero Emscripten required. Linked directly by `wasm-ld` with `.ll.o`.
// Host imports are declared in runtime/cfire_web_host.h under module "cfire":
//   cfire.write(ptr, len)
//   cfire.eprint(ptr, len)
//   cfire.trap(ptr, len)
//   cfire.clock_ns() -> i64

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "../cfire_web_host.h"

// ---------------------------------------------------------------------------
// Freestanding compiler-provided memory/string primitives
// ---------------------------------------------------------------------------

void* memcpy(void* dst, const void* src, size_t n) {
    uint8_t* d = (uint8_t*)dst;
    const uint8_t* s = (const uint8_t*)src;
    for (size_t i = 0; i < n; ++i) d[i] = s[i];
    return dst;
}

void* memmove(void* dst, const void* src, size_t n) {
    uint8_t* d = (uint8_t*)dst;
    const uint8_t* s = (const uint8_t*)src;
    if (d < s) {
        for (size_t i = 0; i < n; ++i) d[i] = s[i];
    } else if (d > s) {
        for (size_t i = n; i > 0; --i) d[i - 1] = s[i - 1];
    }
    return dst;
}

void* memset(void* dst, int c, size_t n) {
    uint8_t* d = (uint8_t*)dst;
    uint8_t v = (uint8_t)c;
    for (size_t i = 0; i < n; ++i) d[i] = v;
    return dst;
}

int memcmp(const void* a, const void* b, size_t n) {
    const uint8_t* pa = (const uint8_t*)a;
    const uint8_t* pb = (const uint8_t*)b;
    for (size_t i = 0; i < n; ++i) {
        if (pa[i] != pb[i]) return (pa[i] < pb[i]) ? -1 : 1;
    }
    return 0;
}

size_t strlen(const char* s) {
    if (!s) return 0;
    size_t n = 0;
    while (s[n] != '\0') ++n;
    return n;
}

// ---------------------------------------------------------------------------
// 32-bit ABI struct layouts (must match llvm_emitter_impl.hpp on wasm32)
// ---------------------------------------------------------------------------

typedef struct cfire_owned_str {
    char*    ptr;
    uint32_t len;
    uint32_t cap;
} cfire_owned_str;

typedef struct cfire_str_view {
    const char* ptr;
    uint32_t    len;
} cfire_str_view;

typedef struct cfire_owned_vec {
    void*    ptr;
    uint32_t len;
    uint32_t cap;
} cfire_owned_vec;

typedef struct cfire_error {
    int32_t         code;
    uint32_t        _pad;
    cfire_owned_str msg;
    void*           frames;
} cfire_error;

typedef struct cfire_c11_fmt_buf {
    char*    ptr;
    uint32_t len;
    uint32_t cap;
} cfire_c11_fmt_buf;

typedef struct cfire_closure_void {
    void* fn;
    void* ctx;
    void (*drop)(void*);
} cfire_closure_void;

// ---------------------------------------------------------------------------
// Linear-memory bump + free-list allocator
// ---------------------------------------------------------------------------

extern unsigned char __heap_base;

typedef struct cfire_free_node {
    size_t                  size;
    struct cfire_free_node* next;
} cfire_free_node;

static uintptr_t        g_heap_cur = 0;
static uintptr_t        g_heap_end = 0;
static cfire_free_node* g_free_list = NULL;

static inline size_t align_up_sz(size_t v, size_t a) {
    if (a <= 1u) return v;
    size_t m = a - 1u;
    return (v + m) & ~m;
}

static void heap_init(void) {
    if (g_heap_cur != 0) return;
    g_heap_cur = align_up_sz((uintptr_t)&__heap_base, 16u);
    g_heap_end = (uintptr_t)__builtin_wasm_memory_size(0) * 65536u;
}

static bool heap_ensure(size_t need_bytes) {
    heap_init();
    if (g_heap_cur + need_bytes <= g_heap_end) return true;
    size_t deficit = (g_heap_cur + need_bytes) - g_heap_end;
    size_t pages = (deficit + 65535u) / 65536u;
    if (pages < 1u) pages = 1u;
    int32_t prev = __builtin_wasm_memory_grow(0, (int32_t)pages);
    if (prev < 0) return false;
    g_heap_end = (uintptr_t)(prev + (int32_t)pages) * 65536u;
    return true;
}

static _Noreturn void wasm_trap_cstr(const char* msg, size_t len) {
    cfire_host_trap(msg ? msg : "trap", len);
}

__attribute__((export_name("cfire_wasm_alloc")))
void* cfire_wasm_alloc(size_t size, size_t align) {
    if (size == 0u) size = 1u;
    if (align < 8u) align = 8u;
    size_t block_sz = align_up_sz(size, 8u);
    if (block_sz < sizeof(cfire_free_node)) block_sz = sizeof(cfire_free_node);

    // Try exact-fit or first-fit aligned free block
    cfire_free_node** pp = &g_free_list;
    while (*pp) {
        cfire_free_node* n = *pp;
        uintptr_t addr = (uintptr_t)n;
        if (n->size >= block_sz && (addr % align) == 0u) {
            *pp = n->next;
            return (void*)n;
        }
        pp = &n->next;
    }

    heap_init();
    uintptr_t aligned = align_up_sz(g_heap_cur, align);
    size_t total = (aligned - g_heap_cur) + block_sz;
    if (!heap_ensure(total)) {
        static const char kOom[] = "out of wasm linear memory";
        wasm_trap_cstr(kOom, sizeof(kOom) - 1u);
    }
    g_heap_cur = aligned + block_sz;
    return (void*)aligned;
}

__attribute__((export_name("cfire_wasm_free")))
void cfire_wasm_free(void* p, size_t size, size_t align) {
    (void)align;
    if (!p || size == 0u) return;
    size_t block_sz = align_up_sz(size, 8u);
    if (block_sz < sizeof(cfire_free_node)) block_sz = sizeof(cfire_free_node);
    cfire_free_node* n = (cfire_free_node*)p;
    n->size = block_sz;
    n->next = g_free_list;
    g_free_list = n;
}

static void* cfire_wasm_realloc(void* p, size_t old_sz, size_t new_sz, size_t align) {
    if (!p) return cfire_wasm_alloc(new_sz, align);
    if (new_sz == 0u) {
        cfire_wasm_free(p, old_sz, align);
        return NULL;
    }
    if (new_sz <= old_sz) return p;
    void* np = cfire_wasm_alloc(new_sz, align);
    memcpy(np, p, old_sz);
    cfire_wasm_free(p, old_sz, align);
    return np;
}

void* cfire_ll_alloc(size_t size, size_t align) {
    return cfire_wasm_alloc(size, align);
}

void cfire_ll_free(void* p, size_t size, size_t align) {
    cfire_wasm_free(p, size, align);
}

// ---------------------------------------------------------------------------
// Internal helpers
// ---------------------------------------------------------------------------

static inline void host_write_nl(bool is_err) {
    static const char kNl[1] = { '\n' };
    if (is_err) cfire_host_eprint(kNl, 1u);
    else cfire_host_write(kNl, 1u);
}

static void str_set_copy(cfire_owned_str* out, const char* ptr, size_t len) {
    if (!out) return;
    if (len == 0u || !ptr) {
        out->ptr = NULL;
        out->len = 0u;
        out->cap = 0u;
        return;
    }
    char* buf = (char*)cfire_wasm_alloc(len + 1u, 1u);
    memcpy(buf, ptr, len);
    buf[len] = '\0';
    out->ptr = buf;
    out->len = (uint32_t)len;
    out->cap = (uint32_t)(len + 1u);
}

// ---------------------------------------------------------------------------
// Init, Panic, Assertions, Errors
// ---------------------------------------------------------------------------

void cfire_ll_init_args(int32_t argc, char** argv) {
    (void)argc; (void)argv;
    heap_init();
}

_Noreturn void cfire_ll_panic_at(const char* msg, const char* file, int32_t line) {
    (void)file; (void)line;
    const char* m = msg ? msg : "panic";
    size_t n = strlen(m);
    cfire_host_eprint(m, n);
    host_write_nl(true);
    wasm_trap_cstr(m, n);
}

_Noreturn void cfire_ll_panic_str(cfire_owned_str* msg, const char* file, int32_t line) {
    (void)file; (void)line;
    const char* m = (msg && msg->ptr) ? msg->ptr : "panic";
    size_t n = (msg && msg->ptr) ? (size_t)msg->len : 5u;
    cfire_host_eprint(m, n);
    host_write_nl(true);
    wasm_trap_cstr(m, n);
}

void cfire_ll_assert_at(int8_t cond, const char* msg, const char* file, int32_t line) {
    if (!cond) cfire_ll_panic_at(msg ? msg : "assertion failed", file, line);
}

void cfire_ll_assert_str_at(int8_t cond, cfire_owned_str* msg, const char* file, int32_t line) {
    if (!cond) cfire_ll_panic_str(msg, file, line);
}

void cfire_ll_error_make(const cfire_owned_str* msg, cfire_error* out) {
    if (!out) return;
    out->code = 1;
    out->_pad = 0u;
    out->frames = NULL;
    if (msg && msg->ptr && msg->len > 0u) str_set_copy(&out->msg, msg->ptr, msg->len);
    else str_set_copy(&out->msg, "", 0u);
}

void cfire_ll_error_make_code(int32_t code, const char* ptr, size_t len, cfire_error* out) {
    if (!out) return;
    out->code = code;
    out->_pad = 0u;
    out->frames = NULL;
    str_set_copy(&out->msg, ptr, len);
}

void cfire_ll_error_from_cstr(const char* msg, size_t len, cfire_error* out) {
    cfire_ll_error_make_code(1, msg, len, out);
}

void cfire_ll_error_clone(const cfire_error* src, cfire_error* out) {
    if (!out) return;
    if (!src) {
        memset(out, 0, sizeof(*out));
        return;
    }
    out->code = src->code;
    out->_pad = 0u;
    out->frames = NULL;
    str_set_copy(&out->msg, src->msg.ptr, src->msg.len);
}

void cfire_ll_error_free(cfire_error* err) {
    if (!err) return;
    if (err->msg.ptr && err->msg.cap > 0u) {
        cfire_wasm_free(err->msg.ptr, err->msg.cap, 1u);
    }
    memset(err, 0, sizeof(*err));
}

void cfire_ll_error_push_frame(cfire_error* err, const char* file, int32_t line, const char* fn_name) {
    (void)err; (void)file; (void)line; (void)fn_name;
}

void cfire_ll_error_message(const cfire_error* err, cfire_owned_str* out) {
    if (!out) return;
    if (err && err->msg.ptr && err->msg.len > 0u) str_set_copy(out, err->msg.ptr, err->msg.len);
    else str_set_copy(out, "", 0u);
}

void cfire_ll_error_file(const cfire_error* err, cfire_owned_str* out) {
    (void)err;
    str_set_copy(out, "", 0u);
}

uint32_t cfire_ll_error_line(const cfire_error* err) {
    (void)err;
    return 0u;
}

void cfire_ll_error_trace(const cfire_error* err, cfire_owned_str* out) {
    (void)err;
    str_set_copy(out, "", 0u);
}

void cfire_ll_report_error(cfire_error* err) {
    static const char kPre[] = "error: ";
    cfire_host_eprint(kPre, sizeof(kPre) - 1u);
    const char* m = (err && err->msg.ptr) ? err->msg.ptr : "error";
    size_t n = (err && err->msg.ptr) ? (size_t)err->msg.len : 5u;
    cfire_host_eprint(m, n);
    host_write_nl(true);
    wasm_trap_cstr(m, n);
}

// ---------------------------------------------------------------------------
// Printing
// ---------------------------------------------------------------------------

void cfire_ll_print_str(const cfire_owned_str* s) {
    if (s && s->ptr && s->len > 0u) cfire_host_write(s->ptr, s->len);
}
void cfire_ll_println_str(const cfire_owned_str* s) {
    cfire_ll_print_str(s);
    host_write_nl(false);
}
void cfire_ll_eprint_str(const cfire_owned_str* s) {
    if (s && s->ptr && s->len > 0u) cfire_host_eprint(s->ptr, s->len);
}
void cfire_ll_eprintln_str(const cfire_owned_str* s) {
    cfire_ll_eprint_str(s);
    host_write_nl(true);
}
void cfire_ll_print_view(const cfire_str_view* v) {
    if (v && v->ptr && v->len > 0u) cfire_host_write(v->ptr, v->len);
}
void cfire_ll_println_view(const cfire_str_view* v) {
    cfire_ll_print_view(v);
    host_write_nl(false);
}
void cfire_ll_eprint_view(const cfire_str_view* v) {
    if (v && v->ptr && v->len > 0u) cfire_host_eprint(v->ptr, v->len);
}
void cfire_ll_eprintln_view(const cfire_str_view* v) {
    cfire_ll_eprint_view(v);
    host_write_nl(true);
}

// ---------------------------------------------------------------------------
// Format buffer
// ---------------------------------------------------------------------------

static void fmt_reserve(cfire_c11_fmt_buf* b, size_t extra) {
    size_t need = (size_t)b->len + extra + 1u;
    if (need <= (size_t)b->cap) return;
    size_t ncap = b->cap ? (size_t)b->cap * 2u : 64u;
    if (ncap < need) ncap = need;
    b->ptr = (char*)cfire_wasm_realloc(b->ptr, b->cap, ncap, 1u);
    b->cap = (uint32_t)ncap;
}

void cfire_ll_fmt_buf_init(cfire_c11_fmt_buf* b) {
    if (!b) return;
    b->ptr = NULL;
    b->len = 0u;
    b->cap = 0u;
}

void cfire_ll_fmt_buf_append_bytes(cfire_c11_fmt_buf* b, const char* ptr, size_t len) {
    if (!b || !ptr || len == 0u) return;
    fmt_reserve(b, len);
    memcpy(b->ptr + b->len, ptr, len);
    b->len += (uint32_t)len;
    b->ptr[b->len] = '\0';
}

void cfire_ll_fmt_buf_append_quoted_str(cfire_c11_fmt_buf* b, const char* ptr, size_t len) {
    cfire_ll_fmt_buf_append_bytes(b, "\"", 1u);
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)ptr[i];
        if (c == '"') cfire_ll_fmt_buf_append_bytes(b, "\\\"", 2u);
        else if (c == '\\') cfire_ll_fmt_buf_append_bytes(b, "\\\\", 2u);
        else if (c == '\n') cfire_ll_fmt_buf_append_bytes(b, "\\n", 2u);
        else if (c == '\r') cfire_ll_fmt_buf_append_bytes(b, "\\r", 2u);
        else if (c == '\t') cfire_ll_fmt_buf_append_bytes(b, "\\t", 2u);
        else cfire_ll_fmt_buf_append_bytes(b, (const char*)&c, 1u);
    }
    cfire_ll_fmt_buf_append_bytes(b, "\"", 1u);
}

static void fmt_append_padded(
    cfire_c11_fmt_buf* b, const char* ptr, size_t len,
    uint8_t fill, uint8_t align, int32_t width
) {
    if (width <= 0 || (size_t)width <= len) {
        cfire_ll_fmt_buf_append_bytes(b, ptr, len);
        return;
    }
    size_t pad = (size_t)width - len;
    char fc = (fill != 0u) ? (char)fill : ' ';
    size_t left = 0u, right = 0u;
    if (align == '<') right = pad;
    else if (align == '^') { left = pad / 2u; right = pad - left; }
    else left = pad;
    for (size_t i = 0; i < left; ++i) cfire_ll_fmt_buf_append_bytes(b, &fc, 1u);
    cfire_ll_fmt_buf_append_bytes(b, ptr, len);
    for (size_t i = 0; i < right; ++i) cfire_ll_fmt_buf_append_bytes(b, &fc, 1u);
}

void cfire_ll_fmt_buf_append_str(
    cfire_c11_fmt_buf* b, const cfire_owned_str* s,
    uint8_t fill, uint8_t align, uint8_t sign, uint8_t type,
    uint8_t alt, uint8_t zero, int32_t width, int32_t prec
) {
    (void)sign; (void)type; (void)alt; (void)zero;
    const char* p = (s && s->ptr) ? s->ptr : "";
    size_t n = (s && s->ptr) ? (size_t)s->len : 0u;
    if (prec >= 0 && (size_t)prec < n) n = (size_t)prec;
    fmt_append_padded(b, p, n, fill, align, width);
}

void cfire_ll_fmt_buf_append_view(
    cfire_c11_fmt_buf* b, const cfire_str_view* v,
    uint8_t fill, uint8_t align, uint8_t sign, uint8_t type,
    uint8_t alt, uint8_t zero, int32_t width, int32_t prec
) {
    (void)sign; (void)type; (void)alt; (void)zero;
    const char* p = (v && v->ptr) ? v->ptr : "";
    size_t n = (v && v->ptr) ? (size_t)v->len : 0u;
    if (prec >= 0 && (size_t)prec < n) n = (size_t)prec;
    fmt_append_padded(b, p, n, fill, align, width);
}

static size_t fmt_u64_base(uint64_t v, unsigned base, bool upper, char* out_rev) {
    static const char kLo[] = "0123456789abcdef";
    static const char kHi[] = "0123456789ABCDEF";
    const char* digs = upper ? kHi : kLo;
    char tmp[70];
    size_t n = 0;
    if (v == 0u) tmp[n++] = '0';
    while (v != 0u) {
        tmp[n++] = digs[v % base];
        v /= base;
    }
    for (size_t i = 0; i < n; ++i) out_rev[i] = tmp[n - 1u - i];
    return n;
}

void cfire_ll_fmt_buf_append_u64(
    cfire_c11_fmt_buf* b, uint64_t v,
    uint8_t fill, uint8_t align, uint8_t sign, uint8_t type,
    uint8_t alt, uint8_t zero, int32_t width, int32_t prec
) {
    (void)prec;
    char buf[80];
    size_t pos = 0;
    unsigned base = 10u;
    bool upper = false;
    if (sign == '+') buf[pos++] = '+';
    else if (sign == ' ') buf[pos++] = ' ';
    if (type == 'x') { base = 16u; if (alt) { buf[pos++] = '0'; buf[pos++] = 'x'; } }
    else if (type == 'X') { base = 16u; upper = true; if (alt) { buf[pos++] = '0'; buf[pos++] = 'X'; } }
    else if (type == 'b') { base = 2u; if (alt) { buf[pos++] = '0'; buf[pos++] = 'b'; } }
    else if (type == 'o') { base = 8u; if (alt) { buf[pos++] = '0'; buf[pos++] = 'o'; } }
    size_t dn = fmt_u64_base(v, base, upper, buf + pos);
    if (zero && width > 0 && (size_t)width > pos + dn) {
        cfire_ll_fmt_buf_append_bytes(b, buf, pos);
        size_t z = (size_t)width - (pos + dn);
        for (size_t i = 0; i < z; ++i) cfire_ll_fmt_buf_append_bytes(b, "0", 1u);
        cfire_ll_fmt_buf_append_bytes(b, buf + pos, dn);
        return;
    }
    fmt_append_padded(b, buf, pos + dn, fill, align, width);
}

void cfire_ll_fmt_buf_append_i64(
    cfire_c11_fmt_buf* b, int64_t v,
    uint8_t fill, uint8_t align, uint8_t sign, uint8_t type,
    uint8_t alt, uint8_t zero, int32_t width, int32_t prec
) {
    (void)prec;
    char buf[80];
    size_t pos = 0;
    uint64_t mag = 0;
    if (v < 0) {
        buf[pos++] = '-';
        mag = (uint64_t)(-(v + 1)) + 1u;
    } else {
        if (sign == '+') buf[pos++] = '+';
        else if (sign == ' ') buf[pos++] = ' ';
        mag = (uint64_t)v;
    }
    unsigned base = 10u;
    bool upper = false;
    if (type == 'x') { base = 16u; if (alt) { buf[pos++] = '0'; buf[pos++] = 'x'; } }
    else if (type == 'X') { base = 16u; upper = true; if (alt) { buf[pos++] = '0'; buf[pos++] = 'X'; } }
    else if (type == 'b') { base = 2u; if (alt) { buf[pos++] = '0'; buf[pos++] = 'b'; } }
    else if (type == 'o') { base = 8u; if (alt) { buf[pos++] = '0'; buf[pos++] = 'o'; } }
    size_t dn = fmt_u64_base(mag, base, upper, buf + pos);
    if (zero && width > 0 && (size_t)width > pos + dn) {
        cfire_ll_fmt_buf_append_bytes(b, buf, pos);
        size_t z = (size_t)width - (pos + dn);
        for (size_t i = 0; i < z; ++i) cfire_ll_fmt_buf_append_bytes(b, "0", 1u);
        cfire_ll_fmt_buf_append_bytes(b, buf + pos, dn);
        return;
    }
    fmt_append_padded(b, buf, pos + dn, fill, align, width);
}

void cfire_ll_fmt_buf_append_f64(
    cfire_c11_fmt_buf* b, double v,
    uint8_t fill, uint8_t align, uint8_t sign, uint8_t type,
    uint8_t alt, uint8_t zero, int32_t width, int32_t prec
) {
    (void)type; (void)alt; (void)zero;
    if (v != v) { fmt_append_padded(b, "NaN", 3u, fill, align, width); return; }
    char buf[128];
    size_t pos = 0;
    if (v < 0.0) { buf[pos++] = '-'; v = -v; }
    else if (sign == '+') buf[pos++] = '+';
    if (v == (1.0 / 0.0)) {
        buf[pos++] = 'i'; buf[pos++] = 'n'; buf[pos++] = 'f';
        fmt_append_padded(b, buf, pos, fill, align, width);
        return;
    }
    int p = (prec >= 0) ? prec : -1;
    int frac_digits = (p >= 0) ? (p > 9 ? 9 : p) : 6;
    uint64_t scale = 1u;
    for (int i = 0; i < frac_digits; ++i) scale *= 10u;
    uint64_t ip = (uint64_t)v;
    double frac = (v - (double)ip) * (double)scale + 0.5;
    uint64_t fp = (uint64_t)frac;
    if (fp >= scale) { ip += 1u; fp -= scale; }
    pos += fmt_u64_base(ip, 10u, false, buf + pos);
    if (frac_digits > 0) {
        char fbuf[16];
        size_t fn = fmt_u64_base(fp, 10u, false, fbuf);
        size_t fpos = pos;
        buf[pos++] = '.';
        for (size_t i = fn; i < (size_t)frac_digits; ++i) buf[pos++] = '0';
        for (size_t i = 0; i < fn; ++i) buf[pos++] = fbuf[i];
        if (p < 0) {
            while (pos > fpos + 2u && buf[pos - 1u] == '0') --pos;
        }
    }
    fmt_append_padded(b, buf, pos, fill, align, width);
}

void cfire_ll_fmt_buf_append_f32(
    cfire_c11_fmt_buf* b, float v,
    uint8_t fill, uint8_t align, uint8_t sign, uint8_t type,
    uint8_t alt, uint8_t zero, int32_t width, int32_t prec
) {
    cfire_ll_fmt_buf_append_f64(b, (double)v, fill, align, sign, type, alt, zero, width, prec);
}

void cfire_ll_fmt_buf_append_bool(
    cfire_c11_fmt_buf* b, int8_t v,
    uint8_t fill, uint8_t align, uint8_t sign, uint8_t type,
    uint8_t alt, uint8_t zero, int32_t width, int32_t prec
) {
    (void)sign; (void)type; (void)alt; (void)zero; (void)prec;
    if (v) fmt_append_padded(b, "true", 4u, fill, align, width);
    else fmt_append_padded(b, "false", 5u, fill, align, width);
}

static size_t encode_utf8(uint32_t cp, char out[4]) {
    if (cp < 0x80u) { out[0] = (char)cp; return 1u; }
    if (cp < 0x800u) {
        out[0] = (char)(0xC0u | (cp >> 6));
        out[1] = (char)(0x80u | (cp & 0x3Fu));
        return 2u;
    }
    if (cp < 0x10000u) {
        out[0] = (char)(0xE0u | (cp >> 12));
        out[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[2] = (char)(0x80u | (cp & 0x3Fu));
        return 3u;
    }
    out[0] = (char)(0xF0u | (cp >> 18));
    out[1] = (char)(0x80u | ((cp >> 12) & 0x3Fu));
    out[2] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
    out[3] = (char)(0x80u | (cp & 0x3Fu));
    return 4u;
}

void cfire_ll_fmt_buf_append_char(
    cfire_c11_fmt_buf* b, uint32_t cp,
    uint8_t fill, uint8_t align, uint8_t sign, uint8_t type,
    uint8_t alt, uint8_t zero, int32_t width, int32_t prec
) {
    (void)sign; (void)type; (void)alt; (void)zero; (void)prec;
    char tmp[4];
    size_t n = encode_utf8(cp, tmp);
    fmt_append_padded(b, tmp, n, fill, align, width);
}

void cfire_ll_fmt_buf_append_ptr(cfire_c11_fmt_buf* b, const void* p) {
    char buf[20];
    buf[0] = '0'; buf[1] = 'x';
    size_t n = fmt_u64_base((uint64_t)(uintptr_t)p, 16u, false, buf + 2u);
    cfire_ll_fmt_buf_append_bytes(b, buf, 2u + n);
}

void cfire_ll_fmt_buf_finish(cfire_c11_fmt_buf* b, cfire_owned_str* out) {
    if (!out) return;
    if (!b || !b->ptr) {
        out->ptr = NULL;
        out->len = 0u;
        out->cap = 0u;
        return;
    }
    out->ptr = b->ptr;
    out->len = b->len;
    out->cap = b->cap;
    b->ptr = NULL;
    b->len = 0u;
    b->cap = 0u;
}

// ---------------------------------------------------------------------------
// Strings
// ---------------------------------------------------------------------------

void cfire_ll_str_from_lit(const char* ptr, size_t len, cfire_owned_str* out) {
    str_set_copy(out, ptr, len);
}

void cfire_ll_str_from_view(const cfire_str_view* v, cfire_owned_str* out) {
    if (!v) { str_set_copy(out, "", 0u); return; }
    str_set_copy(out, v->ptr, v->len);
}

void cfire_ll_str_from_cstr(const char* s, cfire_owned_str* out) {
    str_set_copy(out, s, strlen(s));
}

void cfire_ll_str_clone(const cfire_owned_str* s, cfire_owned_str* out) {
    if (!s) { str_set_copy(out, "", 0u); return; }
    str_set_copy(out, s->ptr, s->len);
}

void cfire_ll_str_free(cfire_owned_str* s) {
    if (!s) return;
    if (s->ptr && s->cap > 0u) cfire_wasm_free(s->ptr, s->cap, 1u);
    s->ptr = NULL;
    s->len = 0u;
    s->cap = 0u;
}

void cfire_ll_str_concat(const char* a_ptr, size_t a_len, const char* b_ptr, size_t b_len, cfire_owned_str* out) {
    if (!out) return;
    size_t n = a_len + b_len;
    if (n == 0u) { str_set_copy(out, "", 0u); return; }
    char* buf = (char*)cfire_wasm_alloc(n + 1u, 1u);
    if (a_ptr && a_len > 0u) memcpy(buf, a_ptr, a_len);
    if (b_ptr && b_len > 0u) memcpy(buf + a_len, b_ptr, b_len);
    buf[n] = '\0';
    out->ptr = buf;
    out->len = (uint32_t)n;
    out->cap = (uint32_t)(n + 1u);
}

int8_t cfire_ll_str_eq(const char* a_ptr, size_t a_len, const char* b_ptr, size_t b_len) {
    if (a_len != b_len) return 0;
    if (a_len == 0u) return 1;
    return memcmp(a_ptr, b_ptr, a_len) == 0 ? 1 : 0;
}

int32_t cfire_ll_str_cmp(const char* a_ptr, size_t a_len, const char* b_ptr, size_t b_len) {
    size_t m = a_len < b_len ? a_len : b_len;
    if (m > 0u) {
        int c = memcmp(a_ptr, b_ptr, m);
        if (c != 0) return c;
    }
    return (a_len < b_len) ? -1 : ((a_len > b_len) ? 1 : 0);
}

void cfire_ll_str_slice(
    const char* ptr, size_t len, int64_t lo, int64_t hi,
    int8_t has_lo, int8_t has_hi, const char* file, int32_t line, cfire_owned_str* out
) {
    int64_t n = (int64_t)len;
    int64_t a = has_lo ? lo : 0;
    int64_t b = has_hi ? hi : n;
    if (a < 0) a = 0;
    if (b > n) b = n;
    if (a > b || a > n) cfire_ll_panic_at("string slice out of bounds", file, line);
    str_set_copy(out, ptr + (size_t)a, (size_t)(b - a));
}

static bool bytes_find(const char* p, size_t n, const char* sub, size_t sn, size_t start, size_t* out) {
    if (sn == 0u) { if (out) *out = start; return true; }
    if (sn > n || start > n - sn) return false;
    for (size_t i = start; i <= n - sn; ++i) {
        if (memcmp(p + i, sub, sn) == 0) {
            if (out) *out = i;
            return true;
        }
    }
    return false;
}

int8_t cfire_ll_str_contains(const char* p, size_t n, const char* sub, size_t sn) {
    return bytes_find(p, n, sub, sn, 0u, NULL) ? 1 : 0;
}

int8_t cfire_ll_str_starts_with(const char* p, size_t n, const char* pre, size_t pn) {
    if (pn > n) return 0;
    return (pn == 0u || memcmp(p, pre, pn) == 0) ? 1 : 0;
}

int8_t cfire_ll_str_ends_with(const char* p, size_t n, const char* suf, size_t sn) {
    if (sn > n) return 0;
    return (sn == 0u || memcmp(p + (n - sn), suf, sn) == 0) ? 1 : 0;
}

static bool is_ascii_ws(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

void cfire_ll_str_trim(const char* p, size_t n, cfire_owned_str* out) {
    size_t a = 0, b = n;
    while (a < b && is_ascii_ws(p[a])) ++a;
    while (b > a && is_ascii_ws(p[b - 1u])) --b;
    str_set_copy(out, p + a, b - a);
}

void cfire_ll_str_to_upper(const char* p, size_t n, cfire_owned_str* out) {
    str_set_copy(out, p, n);
    for (uint32_t i = 0; i < out->len; ++i) {
        if (out->ptr[i] >= 'a' && out->ptr[i] <= 'z') out->ptr[i] = (char)(out->ptr[i] - 32);
    }
}

void cfire_ll_str_to_lower(const char* p, size_t n, cfire_owned_str* out) {
    str_set_copy(out, p, n);
    for (uint32_t i = 0; i < out->len; ++i) {
        if (out->ptr[i] >= 'A' && out->ptr[i] <= 'Z') out->ptr[i] = (char)(out->ptr[i] + 32);
    }
}

uint32_t cfire_ll_str_utf8_next(const char* ptr, size_t len, size_t* idx) {
    if (!ptr || !idx || *idx >= len) return 0u;
    size_t i = *idx;
    uint8_t b0 = (uint8_t)ptr[i];
    if (b0 < 0x80u) { *idx = i + 1u; return b0; }
    if ((b0 & 0xE0u) == 0xC0u && i + 1u < len) {
        *idx = i + 2u;
        return ((uint32_t)(b0 & 0x1Fu) << 6) | (uint32_t)((uint8_t)ptr[i + 1u] & 0x3Fu);
    }
    if ((b0 & 0xF0u) == 0xE0u && i + 2u < len) {
        *idx = i + 3u;
        return ((uint32_t)(b0 & 0x0Fu) << 12) |
               ((uint32_t)((uint8_t)ptr[i + 1u] & 0x3Fu) << 6) |
               (uint32_t)((uint8_t)ptr[i + 2u] & 0x3Fu);
    }
    if ((b0 & 0xF8u) == 0xF0u && i + 3u < len) {
        *idx = i + 4u;
        return ((uint32_t)(b0 & 0x07u) << 18) |
               ((uint32_t)((uint8_t)ptr[i + 1u] & 0x3Fu) << 12) |
               ((uint32_t)((uint8_t)ptr[i + 2u] & 0x3Fu) << 6) |
               (uint32_t)((uint8_t)ptr[i + 3u] & 0x3Fu);
    }
    *idx = i + 1u;
    return 0xFFFDu;
}

int64_t cfire_ll_str_char_len(const char* ptr, size_t len) {
    size_t i = 0;
    int64_t cnt = 0;
    while (i < len) {
        (void)cfire_ll_str_utf8_next(ptr, len, &i);
        ++cnt;
    }
    return cnt;
}

uint32_t cfire_ll_str_char_at(const char* ptr, size_t len, int64_t idx, const char* file, int32_t line) {
    size_t i = 0;
    int64_t cur = 0;
    while (i < len) {
        uint32_t cp = cfire_ll_str_utf8_next(ptr, len, &i);
        if (cur == idx) return cp;
        ++cur;
    }
    cfire_ll_panic_at("string char index out of bounds", file, line);
}

void cfire_ll_str_slice_from_ptr(const char* ptr, size_t len, cfire_owned_str* out) {
    str_set_copy(out, ptr, len);
}

int8_t cfire_ll_str_index_of(const char* p, size_t n, const char* needle, size_t nn, int64_t* out_idx) {
    size_t pos = 0;
    if (bytes_find(p, n, needle, nn, 0u, &pos)) {
        if (out_idx) *out_idx = (int64_t)pos;
        return 1;
    }
    return 0;
}

int8_t cfire_ll_str_last_index_of(const char* p, size_t n, const char* needle, size_t nn, int64_t* out_idx) {
    if (nn == 0u) { if (out_idx) *out_idx = (int64_t)n; return 1; }
    if (nn > n) return 0;
    for (size_t i = n - nn + 1u; i > 0u; --i) {
        if (memcmp(p + (i - 1u), needle, nn) == 0) {
            if (out_idx) *out_idx = (int64_t)(i - 1u);
            return 1;
        }
    }
    return 0;
}

void cfire_ll_str_replace(const char* p, size_t n, const char* from, size_t fn, const char* to, size_t tn, cfire_owned_str* out) {
    size_t pos = 0;
    if (fn == 0u || !bytes_find(p, n, from, fn, 0u, &pos)) {
        str_set_copy(out, p, n);
        return;
    }
    cfire_c11_fmt_buf b; cfire_ll_fmt_buf_init(&b);
    cfire_ll_fmt_buf_append_bytes(&b, p, pos);
    cfire_ll_fmt_buf_append_bytes(&b, to, tn);
    cfire_ll_fmt_buf_append_bytes(&b, p + pos + fn, n - (pos + fn));
    cfire_ll_fmt_buf_finish(&b, out);
}

void cfire_ll_str_replace_all(const char* p, size_t n, const char* from, size_t fn, const char* to, size_t tn, cfire_owned_str* out) {
    if (fn == 0u) { str_set_copy(out, p, n); return; }
    cfire_c11_fmt_buf b; cfire_ll_fmt_buf_init(&b);
    size_t cur = 0, pos = 0;
    while (bytes_find(p, n, from, fn, cur, &pos)) {
        cfire_ll_fmt_buf_append_bytes(&b, p + cur, pos - cur);
        cfire_ll_fmt_buf_append_bytes(&b, to, tn);
        cur = pos + fn;
    }
    cfire_ll_fmt_buf_append_bytes(&b, p + cur, n - cur);
    cfire_ll_fmt_buf_finish(&b, out);
}

// ---------------------------------------------------------------------------
// Vectors
// ---------------------------------------------------------------------------

void cfire_ll_vec_init_cap(cfire_owned_vec* v, size_t elem_size, size_t elem_align, size_t len, size_t cap) {
    if (!v) return;
    if (elem_size == 0u) elem_size = 1u;
    if (elem_align == 0u) elem_align = 1u;
    if (cap < len) cap = len;
    if (cap == 0u) { v->ptr = NULL; v->len = 0u; v->cap = 0u; return; }
    size_t bytes = cap * elem_size;
    void* p = cfire_wasm_alloc(bytes, elem_align);
    memset(p, 0, bytes);
    v->ptr = p;
    v->len = (uint32_t)len;
    v->cap = (uint32_t)cap;
}

void cfire_ll_vec_reserve(cfire_owned_vec* v, size_t elem_size, size_t elem_align, size_t new_cap) {
    if (!v || new_cap <= (size_t)v->cap) return;
    if (elem_size == 0u) elem_size = 1u;
    if (elem_align == 0u) elem_align = 1u;
    size_t ncap = v->cap ? (size_t)v->cap * 2u : 4u;
    if (ncap < new_cap) ncap = new_cap;
    size_t old_b = (size_t)v->cap * elem_size;
    size_t new_b = ncap * elem_size;
    v->ptr = cfire_wasm_realloc(v->ptr, old_b, new_b, elem_align);
    v->cap = (uint32_t)ncap;
}

void* cfire_ll_vec_push_slot(cfire_owned_vec* v, size_t elem_size, size_t elem_align) {
    if (!v) return NULL;
    if (elem_size == 0u) elem_size = 1u;
    if (v->len >= v->cap) cfire_ll_vec_reserve(v, elem_size, elem_align, (size_t)v->len + 1u);
    uint8_t* slot = (uint8_t*)v->ptr + (size_t)v->len * elem_size;
    memset(slot, 0, elem_size);
    v->len += 1u;
    return slot;
}

void cfire_ll_vec_pop_into(cfire_owned_vec* v, size_t elem_size, void* out_elem, const char* file, int32_t line) {
    if (!v || v->len == 0u) cfire_ll_panic_at("pop on empty slice", file, line);
    v->len -= 1u;
    if (out_elem && elem_size > 0u) {
        memcpy(out_elem, (uint8_t*)v->ptr + (size_t)v->len * elem_size, elem_size);
    }
}

int8_t cfire_ll_vec_try_pop_into(cfire_owned_vec* v, size_t elem_size, void* out_elem) {
    if (!v || v->len == 0u) return 0;
    v->len -= 1u;
    if (out_elem && elem_size > 0u) {
        memcpy(out_elem, (uint8_t*)v->ptr + (size_t)v->len * elem_size, elem_size);
    }
    return 1;
}

void* cfire_ll_vec_elem_ptr(const cfire_owned_vec* v, size_t elem_size, int64_t idx, const char* file, int32_t line) {
    if (!v || idx < 0 || idx >= (int64_t)v->len) cfire_ll_panic_at("slice index out of bounds", file, line);
    return (uint8_t*)v->ptr + (size_t)idx * elem_size;
}

void cfire_ll_vec_clone_raw(const cfire_owned_vec* src, size_t elem_size, size_t elem_align, cfire_owned_vec* out) {
    if (!out) return;
    if (!src || src->len == 0u || !src->ptr) { out->ptr = NULL; out->len = 0u; out->cap = 0u; return; }
    cfire_ll_vec_init_cap(out, elem_size, elem_align, src->len, src->len);
    memcpy(out->ptr, src->ptr, (size_t)src->len * elem_size);
}

void cfire_ll_vec_slice_copy(
    const cfire_owned_vec* src, size_t elem_size, size_t elem_align,
    int64_t lo, int64_t hi, int8_t has_lo, int8_t has_hi,
    const char* file, int32_t line, cfire_owned_vec* out
) {
    int64_t n = src ? (int64_t)src->len : 0;
    int64_t a = has_lo ? lo : 0;
    int64_t b = has_hi ? hi : n;
    if (a < 0) a = 0;
    if (b > n) b = n;
    if (a > b || a > n) cfire_ll_panic_at("slice range out of bounds", file, line);
    size_t cnt = (size_t)(b - a);
    cfire_ll_vec_init_cap(out, elem_size, elem_align, cnt, cnt);
    if (cnt > 0u && src && src->ptr) {
        memcpy(out->ptr, (const uint8_t*)src->ptr + (size_t)a * elem_size, cnt * elem_size);
    }
}

void cfire_ll_vec_slice_view(
    const cfire_owned_vec* src, size_t elem_size,
    int64_t lo, int64_t hi, int8_t has_lo, int8_t has_hi,
    const char* file, int32_t line, cfire_str_view* out
) {
    int64_t n = src ? (int64_t)src->len : 0;
    int64_t a = has_lo ? lo : 0;
    int64_t b = has_hi ? hi : n;
    if (a < 0) a = 0;
    if (b > n) b = n;
    if (a > b || a > n) cfire_ll_panic_at("slice view out of bounds", file, line);
    out->ptr = (src && src->ptr) ? ((const char*)src->ptr + (size_t)a * elem_size) : NULL;
    out->len = (uint32_t)(b - a);
}

void cfire_ll_vec_clear(cfire_owned_vec* v) {
    if (v) v->len = 0u;
}

void cfire_ll_vec_free(cfire_owned_vec* v, size_t elem_size, size_t elem_align) {
    if (!v) return;
    if (v->ptr && v->cap > 0u) cfire_wasm_free(v->ptr, (size_t)v->cap * elem_size, elem_align);
    v->ptr = NULL;
    v->len = 0u;
    v->cap = 0u;
}

void cfire_ll_bytes_slice_from_ptr(const uint8_t* ptr, size_t len, cfire_owned_vec* out) {
    cfire_ll_vec_init_cap(out, 1u, 1u, len, len);
    if (len > 0u && ptr) memcpy(out->ptr, ptr, len);
}

void cfire_ll_str_bytes(const char* p, size_t n, cfire_owned_vec* out) {
    cfire_ll_bytes_slice_from_ptr((const uint8_t*)p, n, out);
}

void cfire_ll_str_split(const char* p, size_t n, const char* sep, size_t sn, cfire_owned_vec* out) {
    out->ptr = NULL; out->len = 0u; out->cap = 0u;
    if (sn == 0u) {
        cfire_owned_str* slot = (cfire_owned_str*)cfire_ll_vec_push_slot(out, sizeof(cfire_owned_str), _Alignof(cfire_owned_str));
        str_set_copy(slot, p, n);
        return;
    }
    size_t cur = 0, pos = 0;
    while (bytes_find(p, n, sep, sn, cur, &pos)) {
        cfire_owned_str* slot = (cfire_owned_str*)cfire_ll_vec_push_slot(out, sizeof(cfire_owned_str), _Alignof(cfire_owned_str));
        str_set_copy(slot, p + cur, pos - cur);
        cur = pos + sn;
    }
    cfire_owned_str* slot = (cfire_owned_str*)cfire_ll_vec_push_slot(out, sizeof(cfire_owned_str), _Alignof(cfire_owned_str));
    str_set_copy(slot, p + cur, n - cur);
}

void cfire_ll_str_lines(const char* p, size_t n, cfire_owned_vec* out) {
    out->ptr = NULL; out->len = 0u; out->cap = 0u;
    size_t cur = 0;
    while (cur < n) {
        size_t end = cur;
        while (end < n && p[end] != '\n') ++end;
        size_t ln = end - cur;
        if (ln > 0u && p[cur + ln - 1u] == '\r') --ln;
        cfire_owned_str* slot = (cfire_owned_str*)cfire_ll_vec_push_slot(out, sizeof(cfire_owned_str), _Alignof(cfire_owned_str));
        str_set_copy(slot, p + cur, ln);
        cur = (end < n) ? (end + 1u) : n;
    }
}

void cfire_ll_str_views_from_vec(const cfire_owned_vec* v, cfire_owned_vec* out) {
    out->ptr = NULL; out->len = 0u; out->cap = 0u;
    if (!v || !v->ptr) return;
    cfire_ll_vec_init_cap(out, sizeof(cfire_str_view), _Alignof(cfire_str_view), v->len, v->len);
    const cfire_owned_str* s = (const cfire_owned_str*)v->ptr;
    cfire_str_view* dst = (cfire_str_view*)out->ptr;
    for (uint32_t i = 0; i < v->len; ++i) {
        dst[i].ptr = s[i].ptr;
        dst[i].len = s[i].len;
    }
}

void cfire_ll_take_f32_from_bytes(cfire_owned_vec* ob, cfire_owned_vec* out) {
    if (!ob || !out) return;
    size_t cnt = (size_t)ob->len / 4u;
    cfire_ll_vec_init_cap(out, 4u, 4u, cnt, cnt);
    if (cnt > 0u && ob->ptr) memcpy(out->ptr, ob->ptr, cnt * 4u);
    cfire_ll_vec_free(ob, 1u, 1u);
}

void cfire_ll_unpack_str_list(cfire_owned_vec* ob, cfire_owned_vec* out) {
    (void)ob;
    out->ptr = NULL; out->len = 0u; out->cap = 0u;
}

void cfire_ll_take_owned_str_array(cfire_owned_str* arr, size_t count, cfire_owned_vec* out) {
    out->ptr = NULL; out->len = 0u; out->cap = 0u;
    if (!arr || count == 0u) return;
    cfire_ll_vec_init_cap(out, sizeof(cfire_owned_str), _Alignof(cfire_owned_str), count, count);
    memcpy(out->ptr, arr, count * sizeof(cfire_owned_str));
}

void cfire_ll_str_from_bytes_unchecked(const cfire_owned_vec* bytes, cfire_owned_str* out) {
    if (!bytes || !bytes->ptr) { str_set_copy(out, "", 0u); return; }
    str_set_copy(out, (const char*)bytes->ptr, bytes->len);
}

void cfire_ll_str_from_utf8_lossy(const cfire_owned_vec* bytes, cfire_owned_str* out) {
    if (!bytes || !bytes->ptr) { str_set_copy(out, "", 0u); return; }
    str_set_copy(out, (const char*)bytes->ptr, bytes->len);
}

int8_t cfire_ll_str_from_utf8(const cfire_owned_vec* bytes, cfire_owned_str* out_str, cfire_error* out_err) {
    (void)out_err;
    cfire_ll_str_from_utf8_lossy(bytes, out_str);
    return 1;
}

typedef int8_t (*cfire_ll_less_tramp)(const void* a, const void* b, void* fn_ptr, void* ctx);

static void wasm_swap_bytes(uint8_t* a, uint8_t* b, size_t sz) {
    for (size_t i = 0; i < sz; ++i) { uint8_t t = a[i]; a[i] = b[i]; b[i] = t; }
}

static void wasm_sift_down(
    uint8_t* base, size_t start, size_t end, size_t sz,
    cfire_ll_less_tramp less, void* fn_ptr, void* ctx
) {
    size_t root = start;
    while (root * 2u + 1u < end) {
        size_t child = root * 2u + 1u;
        size_t sw = root;
        if (less(base + sw * sz, base + child * sz, fn_ptr, ctx)) sw = child;
        if (child + 1u < end && less(base + sw * sz, base + (child + 1u) * sz, fn_ptr, ctx)) sw = child + 1u;
        if (sw == root) return;
        wasm_swap_bytes(base + root * sz, base + sw * sz, sz);
        root = sw;
    }
}

void cfire_ll_vec_sort_by(
    cfire_owned_vec* v, size_t elem_size,
    cfire_ll_less_tramp less, void* fn_ptr, void* ctx
) {
    if (!v || !v->ptr || v->len < 2u || !less) return;
    uint8_t* base = (uint8_t*)v->ptr;
    size_t n = (size_t)v->len;
    for (size_t start = n / 2u; start > 0u; --start) {
        wasm_sift_down(base, start - 1u, n, elem_size, less, fn_ptr, ctx);
    }
    for (size_t end = n; end > 1u; --end) {
        wasm_swap_bytes(base, base + (end - 1u) * elem_size, elem_size);
        wasm_sift_down(base, 0u, end - 1u, elem_size, less, fn_ptr, ctx);
    }
}

// ---------------------------------------------------------------------------
// ARC & Closures (single-threaded wasm32)
// ---------------------------------------------------------------------------

void cfire_ll_arc_retain(uint64_t* rc) {
    if (rc) *rc += 1u;
}

int8_t cfire_ll_arc_release(uint64_t* rc) {
    if (!rc) return 0;
    if (*rc <= 1u) { *rc = 0u; return 1; }
    *rc -= 1u;
    return 0;
}

void* cfire_ll_closure_heap_alloc(const cfire_closure_void* cl) {
    cfire_closure_void* p = (cfire_closure_void*)cfire_wasm_alloc(sizeof(cfire_closure_void), _Alignof(cfire_closure_void));
    if (cl) *p = *cl;
    else memset(p, 0, sizeof(*p));
    return p;
}

void cfire_ll_closure_heap_drop(void* ud) {
    if (!ud) return;
    cfire_closure_void* p = (cfire_closure_void*)ud;
    if (p->drop) p->drop(p->ctx);
    cfire_wasm_free(p, sizeof(cfire_closure_void), _Alignof(cfire_closure_void));
}

void cfire_ll_sig_trampoline(int32_t sig, void* ud) { (void)sig; (void)ud; }
void cfire_ll_os_exit(int32_t code) {
    (void)code;
    static const char kExit[] = "exit";
    wasm_trap_cstr(kExit, sizeof(kExit) - 1u);
}
void cfire_ll_write_f32_rgba(float* dst, float r, float g, float b, float a) {
    if (!dst) return;
    dst[0] = r; dst[1] = g; dst[2] = b; dst[3] = a;
}

int32_t cfire_ll_run_tests(int32_t argc, char** argv, const void* entries, size_t count) {
    (void)argc; (void)argv; (void)entries; (void)count;
    return 0;
}

// ---------------------------------------------------------------------------
// Arithmetic & parsing
// ---------------------------------------------------------------------------

int64_t cfire_ll_sdiv_i64(int64_t a, int64_t b, const char* file, int32_t line) {
    if (b == 0) cfire_ll_panic_at("division by zero", file, line);
    if (a == INT64_MIN && b == -1) return INT64_MIN;
    return a / b;
}
int64_t cfire_ll_srem_i64(int64_t a, int64_t b, const char* file, int32_t line) {
    if (b == 0) cfire_ll_panic_at("remainder by zero", file, line);
    if (a == INT64_MIN && b == -1) return 0;
    return a % b;
}
uint64_t cfire_ll_udiv_u64(uint64_t a, uint64_t b, const char* file, int32_t line) {
    if (b == 0u) cfire_ll_panic_at("division by zero", file, line);
    return a / b;
}
uint64_t cfire_ll_urem_u64(uint64_t a, uint64_t b, const char* file, int32_t line) {
    if (b == 0u) cfire_ll_panic_at("remainder by zero", file, line);
    return a % b;
}
int64_t cfire_ll_neg_i64(int64_t a, const char* file, int32_t line) {
    if (a == INT64_MIN) cfire_ll_panic_at("integer overflow on negation", file, line);
    return -a;
}

int64_t cfire_ll_pow_i64(int64_t base, int64_t exp_in, int64_t lo, int64_t hi, const char* file, int32_t line) {
    if (exp_in < 0) cfire_ll_panic_at("negative exponent in integer pow", file, line);
    int64_t result = 1;
    int64_t b = base;
    uint64_t e = (uint64_t)exp_in;
    while (e > 0u) {
        if (e & 1u) result *= b;
        e >>= 1u;
        if (e > 0u) b *= b;
    }
    if (result < lo || result > hi) cfire_ll_panic_at("integer overflow in pow", file, line);
    return result;
}

uint64_t cfire_ll_pow_u64(uint64_t base, int64_t exp_in, int8_t exp_signed, uint64_t hi, const char* file, int32_t line) {
    if (exp_signed && exp_in < 0) cfire_ll_panic_at("negative exponent in integer pow", file, line);
    uint64_t result = 1u;
    uint64_t b = base;
    uint64_t e = (uint64_t)exp_in;
    while (e > 0u) {
        if (e & 1u) result *= b;
        e >>= 1u;
        if (e > 0u) b *= b;
    }
    if (result > hi) cfire_ll_panic_at("integer overflow in pow", file, line);
    return result;
}

int64_t cfire_ll_div_euclid_i64(int64_t a, int64_t b, int64_t lo, const char* file, int32_t line) {
    if (b == 0) cfire_ll_panic_at("division by zero in 'div_euclid'", file, line);
    if (a == lo && b == -1) cfire_ll_panic_at("integer overflow in 'div_euclid'", file, line);
    int64_t q = a / b;
    if (a % b < 0) q += (b > 0) ? -1 : 1;
    return q;
}

int64_t cfire_ll_rem_euclid_i64(int64_t a, int64_t b, const char* file, int32_t line) {
    if (b == 0) cfire_ll_panic_at("division by zero in 'rem_euclid'", file, line);
    if (a == INT64_MIN && b == -1) return 0;
    int64_t r = a % b;
    if (r < 0) r += (b > 0) ? b : -b;
    return r;
}

static double wasm_fmod(double a, double b) {
    if (b == 0.0) return (0.0 / 0.0);
    double q = __builtin_trunc(a / b);
    return a - q * b;
}

double cfire_ll_rem_euclid_f64(double a, double b) {
    double r = wasm_fmod(a, b);
    if (r < 0.0) r += (b < 0.0 ? -b : b);
    return r;
}

float cfire_ll_rem_euclid_f32(float a, float b) {
    return (float)cfire_ll_rem_euclid_f64((double)a, (double)b);
}

int64_t cfire_ll_wrapping_div_i64(int64_t a, int64_t b, int64_t lo, const char* file, int32_t line) {
    if (b == 0) cfire_ll_panic_at("division by zero in 'wrapping_div'", file, line);
    if (a == lo && b == -1) return lo;
    return a / b;
}

uint64_t cfire_ll_wrapping_div_u64(uint64_t a, uint64_t b, const char* file, int32_t line) {
    if (b == 0u) cfire_ll_panic_at("division by zero in 'wrapping_div'", file, line);
    return a / b;
}

int64_t cfire_ll_sat_add_i64(int64_t a, int64_t b, int64_t lo, int64_t hi) {
    int64_t r = 0;
    if (__builtin_add_overflow(a, b, &r)) return (b > 0) ? hi : lo;
    if (r < lo) return lo;
    if (r > hi) return hi;
    return r;
}

int64_t cfire_ll_sat_sub_i64(int64_t a, int64_t b, int64_t lo, int64_t hi) {
    int64_t r = 0;
    if (__builtin_sub_overflow(a, b, &r)) return (b < 0) ? hi : lo;
    if (r < lo) return lo;
    if (r > hi) return hi;
    return r;
}

int64_t cfire_ll_sat_mul_i64(int64_t a, int64_t b, int64_t lo, int64_t hi) {
    int64_t r = 0;
    if (__builtin_mul_overflow(a, b, &r)) return ((a < 0) != (b < 0)) ? lo : hi;
    if (r < lo) return lo;
    if (r > hi) return hi;
    return r;
}

uint64_t cfire_ll_sat_add_u64(uint64_t a, uint64_t b, uint64_t hi) {
    uint64_t r = a + b;
    if (r < a || r > hi) return hi;
    return r;
}

uint64_t cfire_ll_sat_sub_u64(uint64_t a, uint64_t b) {
    return (a > b) ? (a - b) : 0u;
}

uint64_t cfire_ll_sat_mul_u64(uint64_t a, uint64_t b, uint64_t hi) {
    if (a == 0u || b == 0u) return 0u;
    if (a > hi / b) return hi;
    return a * b;
}

int64_t cfire_ll_parse_i64(const char* p, size_t n, int8_t* out_ok) {
    if (out_ok) *out_ok = 0;
    if (!p || n == 0u) return 0;
    size_t i = 0;
    while (i < n && is_ascii_ws(p[i])) ++i;
    bool neg = false;
    if (i < n && (p[i] == '-' || p[i] == '+')) { neg = (p[i] == '-'); ++i; }
    if (i >= n || p[i] < '0' || p[i] > '9') return 0;
    uint64_t acc = 0;
    while (i < n && p[i] >= '0' && p[i] <= '9') {
        acc = acc * 10u + (uint64_t)(p[i] - '0');
        ++i;
    }
    while (i < n && is_ascii_ws(p[i])) ++i;
    if (i != n) return 0;
    if (out_ok) *out_ok = 1;
    return neg ? -(int64_t)acc : (int64_t)acc;
}

double cfire_ll_parse_f64(const char* p, size_t n, int8_t* out_ok) {
    if (out_ok) *out_ok = 0;
    if (!p || n == 0u) return 0.0;
    size_t i = 0;
    while (i < n && is_ascii_ws(p[i])) ++i;
    bool neg = false;
    if (i < n && (p[i] == '-' || p[i] == '+')) { neg = (p[i] == '-'); ++i; }
    bool any = false;
    double val = 0.0;
    while (i < n && p[i] >= '0' && p[i] <= '9') {
        val = val * 10.0 + (double)(p[i] - '0');
        any = true;
        ++i;
    }
    if (i < n && p[i] == '.') {
        ++i;
        double scale = 0.1;
        while (i < n && p[i] >= '0' && p[i] <= '9') {
            val += (double)(p[i] - '0') * scale;
            scale *= 0.1;
            any = true;
            ++i;
        }
    }
    while (i < n && is_ascii_ws(p[i])) ++i;
    if (!any || i != n) return 0.0;
    if (out_ok) *out_ok = 1;
    return neg ? -val : val;
}

int8_t cfire_ll_parse_signed_range(
    const char* p, size_t n, int64_t lo, int64_t hi,
    int64_t* out_val, const char* type_name, cfire_error* out_err
) {
    (void)type_name;
    int8_t ok = 0;
    int64_t v = cfire_ll_parse_i64(p, n, &ok);
    if (!ok || v < lo || v > hi) {
        cfire_ll_error_from_cstr("invalid integer literal", 23u, out_err);
        return 0;
    }
    if (out_val) *out_val = v;
    return 1;
}

int8_t cfire_ll_parse_u64_range(
    const char* p, size_t n, uint64_t hi,
    uint64_t* out_val, const char* type_name, cfire_error* out_err
) {
    (void)type_name;
    if (!p || n == 0u || p[0] == '-') {
        cfire_ll_error_from_cstr("invalid unsigned integer literal", 32u, out_err);
        return 0;
    }
    int8_t ok = 0;
    int64_t v = cfire_ll_parse_i64(p, n, &ok);
    uint64_t uv = (uint64_t)v;
    if (!ok || uv > hi) {
        cfire_ll_error_from_cstr("invalid unsigned integer literal", 32u, out_err);
        return 0;
    }
    if (out_val) *out_val = uv;
    return 1;
}

int8_t cfire_ll_parse_f64_checked(
    const char* p, size_t n, int8_t is_f32,
    double* out_val, const char* type_name, cfire_error* out_err
) {
    (void)is_f32; (void)type_name;
    int8_t ok = 0;
    double v = cfire_ll_parse_f64(p, n, &ok);
    if (!ok) {
        cfire_ll_error_from_cstr("invalid float literal", 21u, out_err);
        return 0;
    }
    if (out_val) *out_val = v;
    return 1;
}

int8_t cfire_ll_parse_bool_checked(
    const char* p, size_t n, int8_t* out_val, cfire_error* out_err
) {
    if (n == 4u && memcmp(p, "true", 4u) == 0) { if (out_val) *out_val = 1; return 1; }
    if (n == 5u && memcmp(p, "false", 5u) == 0) { if (out_val) *out_val = 0; return 1; }
    cfire_ll_error_from_cstr("invalid bool literal", 20u, out_err);
    return 0;
}

int64_t cfire_ll_f64_to_i64_sat(double x, int64_t lo, int64_t hi) {
    if (x != x) return 0;
    if (x <= (double)lo) return lo;
    if (x >= (double)hi) return hi;
    return (int64_t)x;
}

uint64_t cfire_ll_f64_to_u64_sat(double x, uint64_t hi) {
    if (x != x || x <= 0.0) return 0u;
    if (x >= (double)hi) return hi;
    return (uint64_t)x;
}

int8_t cfire_ll_f64_to_i64_try(double x, int64_t lo, int64_t hi, int64_t* out) {
    if (x != x || x == (1.0 / 0.0) || x == (-1.0 / 0.0)) return 0;
    double tx = __builtin_trunc(x);
    if (tx < (double)lo || tx > (double)hi) return 0;
    if (out) *out = (int64_t)tx;
    return 1;
}

int8_t cfire_ll_f64_to_u64_try(double x, uint64_t hi, uint64_t* out) {
    if (x != x || x == (1.0 / 0.0) || x == (-1.0 / 0.0)) return 0;
    double tx = __builtin_trunc(x);
    if (tx < 0.0 || tx > (double)hi) return 0;
    if (out) *out = (uint64_t)tx;
    return 1;
}

// ---------------------------------------------------------------------------
// Minimal freestanding math fallbacks (for LLVM math intrinsics on wasm32)
// ---------------------------------------------------------------------------

static double wasm_wrap_pi(double x) {
    const double kTwoPi = 6.28318530717958647692;
    const double kPi = 3.14159265358979323846;
    x = wasm_fmod(x, kTwoPi);
    if (x > kPi) x -= kTwoPi;
    if (x < -kPi) x += kTwoPi;
    return x;
}

double sin(double x) {
    x = wasm_wrap_pi(x);
    double term = x, sum = x, x2 = x * x;
    for (int i = 1; i <= 12; ++i) {
        term *= -x2 / (double)((2 * i) * (2 * i + 1));
        sum += term;
    }
    return sum;
}
float sinf(float x) { return (float)sin((double)x); }

double cos(double x) {
    x = wasm_wrap_pi(x);
    double term = 1.0, sum = 1.0, x2 = x * x;
    for (int i = 1; i <= 12; ++i) {
        term *= -x2 / (double)((2 * i - 1) * (2 * i));
        sum += term;
    }
    return sum;
}
float cosf(float x) { return (float)cos((double)x); }

double tan(double x) { return sin(x) / cos(x); }
float tanf(float x) { return (float)tan((double)x); }

double exp(double x) {
    double term = 1.0, sum = 1.0;
    for (int i = 1; i <= 24; ++i) {
        term *= x / (double)i;
        sum += term;
    }
    return sum;
}
float expf(float x) { return (float)exp((double)x); }

double log(double x) {
    if (x <= 0.0) return -1.0 / 0.0;
    double y = 0.0;
    while (x > 2.0) { x *= 0.5; y += 0.69314718055994530942; }
    while (x < 0.5) { x *= 2.0; y -= 0.69314718055994530942; }
    double t = (x - 1.0) / (x + 1.0);
    double t2 = t * t, p = t, sum = 0.0;
    for (int i = 0; i < 16; ++i) {
        sum += p / (double)(2 * i + 1);
        p *= t2;
    }
    return y + 2.0 * sum;
}
float logf(float x) { return (float)log((double)x); }
double log2(double x) { return log(x) / 0.69314718055994530942; }
float log2f(float x) { return (float)log2((double)x); }
double log10(double x) { return log(x) / 2.30258509299404568402; }
float log10f(float x) { return (float)log10((double)x); }

double pow(double a, double b) {
    if (b == 0.0) return 1.0;
    if (a == 0.0) return 0.0;
    double tb = __builtin_trunc(b);
    if (tb == b && tb >= -64.0 && tb <= 64.0) {
        int n = (int)tb;
        bool neg = n < 0;
        if (neg) n = -n;
        double r = 1.0, cur = a;
        while (n > 0) {
            if (n & 1) r *= cur;
            cur *= cur;
            n >>= 1;
        }
        return neg ? (1.0 / r) : r;
    }
    return exp(b * log(a));
}
float powf(float a, float b) { return (float)pow((double)a, (double)b); }

double cbrt(double x) {
    if (x == 0.0) return 0.0;
    bool neg = x < 0.0;
    if (neg) x = -x;
    double r = exp(log(x) / 3.0);
    return neg ? -r : r;
}
float cbrtf(float x) { return (float)cbrt((double)x); }

double sinh(double x) { double e = exp(x); return 0.5 * (e - 1.0 / e); }
float sinhf(float x) { return (float)sinh((double)x); }
double cosh(double x) { double e = exp(x); return 0.5 * (e + 1.0 / e); }
float coshf(float x) { return (float)cosh((double)x); }
double tanh(double x) { double e = exp(2.0 * x); return (e - 1.0) / (e + 1.0); }
float tanhf(float x) { return (float)tanh((double)x); }

// ---------------------------------------------------------------------------
// Exported entry point
// ---------------------------------------------------------------------------

extern int main(int argc, char** argv);

__attribute__((export_name("_start")))
int32_t cfire_wasm_start(void) {
    return (int32_t)main(0, NULL);
}
