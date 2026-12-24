// runtime/src/rt_core.cpp — Tier 0 Core C-ABI Runtime Implementation (libcfire_rt_core.a)

#include "../cfire_abi.h"
#include "../detail/cfire_fmt.hpp"
#include "../detail/cfire_demangle.hpp"
#include "../detail/cfire_crash_guard.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <new>
#include <random>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#if defined(__AVX2__) || defined(__SSE2__)
#include <immintrin.h>
#elif defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#elif defined(__wasm_simd128__)
#include <wasm_simd128.h>
#endif

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
#include <dirent.h>
#include <termios.h>
#endif
#if defined(_WIN32)
#include <io.h>
#endif
#if defined(_MSC_VER)
#include <intrin.h>
#endif

namespace {

inline constexpr std::size_t kDefaultAlign = alignof(std::max_align_t);

[[nodiscard]] inline auto normalize_align(std::size_t align) noexcept -> std::size_t {
    if (align <= kDefaultAlign) return kDefaultAlign;
    // Ensure power-of-two alignment
    std::size_t a = kDefaultAlign;
    while (a < align && a < (std::size_t{1} << 20)) {
        a <<= 1;
    }
    return a;
}

inline auto str_view_to_cpp(cfire_str_view sv) noexcept -> std::string_view {
    return (sv.ptr && sv.len > 0) ? std::string_view(sv.ptr, sv.len) : std::string_view{};
}

inline auto make_owned_str_from_sv(std::string_view sv) noexcept -> cfire_owned_str {
    return cfire_owned_str_copy(sv.data(), sv.size());
}

} // namespace

struct cfire_error_trace_t_s {
    struct Frame {
        std::string func;
        std::string file;
        std::uint32_t line = 0;
    };
    std::vector<Frame> frames;
};

namespace {

std::atomic<std::int32_t> g_rt_test_mode{0};
std::atomic<std::int32_t> g_rt_release_build{0};
std::mutex g_icon_mu;
std::unordered_set<std::string> g_icon_pool;
std::atomic<const char*> g_rt_app_icon_path{""};
std::once_flag g_rt_init_once;

std::atomic<std::int32_t> g_log_level{1};  // Info
std::atomic<std::int32_t> g_log_format{0}; // Text
std::mutex g_log_mu;

std::mutex g_cli_args_mu;
std::vector<std::string> g_cli_process_args;

struct DisplayPrefixSlot {
    std::string prefix;
    std::string replacement;
};
std::mutex g_display_prefix_mu;
std::vector<DisplayPrefixSlot> g_rt_display_prefixes;

[[nodiscard]] inline auto normalize_lexical_slashes(std::string_view input) -> std::string {
    std::string s(input);
    std::replace(s.begin(), s.end(), '\\', '/');
    std::string prefix;
    std::size_t pos = 0;
    if (s.size() >= 2 && s[0] == '/' && s[1] == '/') {
        prefix = "//";
        pos = 2;
    } else if (s.size() >= 3 && std::isalpha(static_cast<unsigned char>(s[0])) && s[1] == ':' && s[2] == '/') {
        prefix = s.substr(0, 3);
        pos = 3;
    } else if (!s.empty() && s[0] == '/') {
        prefix = "/";
        pos = 1;
    }
    const bool is_abs = !prefix.empty();
    std::vector<std::string_view> parts;
    while (pos <= s.size()) {
        std::size_t slash = s.find('/', pos);
        std::string_view seg = (slash == std::string::npos)
            ? std::string_view(s).substr(pos)
            : std::string_view(s).substr(pos, slash - pos);
        if (seg.empty() || seg == ".") {
            // skip
        } else if (seg == "..") {
            if (!parts.empty() && parts.back() != "..") {
                parts.pop_back();
            } else if (!is_abs) {
                parts.push_back(seg);
            }
        } else {
            parts.push_back(seg);
        }
        if (slash == std::string::npos) break;
        pos = slash + 1;
    }
    std::string out = prefix;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) out.push_back('/');
        out.append(parts[i]);
    }
    return out;
}

[[nodiscard]] inline auto collapse_path_cpp(std::string_view file) -> std::string {
    if (file.empty()) return {};
    std::string norm = normalize_lexical_slashes(file);
    std::lock_guard<std::mutex> lk(g_display_prefix_mu);
    for (const auto& entry : g_rt_display_prefixes) {
        if (norm.size() > entry.prefix.size()) {
            bool match = true;
            for (std::size_t k = 0; k < entry.prefix.size(); ++k) {
#if defined(_WIN32)
                auto ca = static_cast<unsigned char>(norm[k]);
                auto cb = static_cast<unsigned char>(entry.prefix[k]);
                if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca + 32);
                if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb + 32);
                if (ca != cb) { match = false; break; }
#else
                if (norm[k] != entry.prefix[k]) { match = false; break; }
#endif
            }
            if (match) {
                return entry.replacement + norm.substr(entry.prefix.size());
            }
        }
    }
    return norm;
}

inline auto thread_rng() -> std::mt19937_64& {
    thread_local std::mt19937_64 rng{[] {
        try {
            return std::random_device{}();
        } catch (...) {
            return static_cast<unsigned int>(std::chrono::steady_clock::now().time_since_epoch().count());
        }
    }()};
    return rng;
}

inline void rt_write_stderr_sv(std::string_view sv) noexcept {
    if (sv.empty()) return;
#if defined(_WIN32)
    std::size_t total = 0;
    while (total < sv.size()) {
        unsigned int chunk = static_cast<unsigned int>(std::min<std::size_t>(sv.size() - total, 0x7fffffffU));
        int n = ::_write(2, sv.data() + total, chunk);
        if (n <= 0) break;
        total += static_cast<std::size_t>(n);
    }
#else
    std::size_t total = 0;
    while (total < sv.size()) {
        ssize_t n = ::write(2, sv.data() + total, sv.size() - total);
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (n == 0) break;
        total += static_cast<std::size_t>(n);
    }
#endif
}

inline auto rt_read_stdin_line(cfire_owned_str* out_line) -> std::int32_t {
    if (!out_line) return 0;
    *out_line = cfire_owned_str{nullptr, 0, 0};
    std::string line;
    char ch = '\0';
    bool got_any = false;
    while (line.size() < 1024ULL * 1024ULL) {
#if defined(_WIN32)
        int n = ::_read(0, &ch, 1);
        if (n <= 0) break;
#else
        ssize_t n = ::read(STDIN_FILENO, &ch, 1);
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (n == 0) break;
#endif
        got_any = true;
        if (ch == '\n') {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            *out_line = cfire_owned_str_copy(line.data(), line.size());
            return 1;
        }
        line.push_back(ch);
    }
    if (!got_any) return 0;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    *out_line = cfire_owned_str_copy(line.data(), line.size());
    return 1;
}

} // namespace

extern "C" {

void* cfire_alloc(size_t size, size_t align) {
    const std::size_t sz = size == 0 ? 1 : size;
    const std::size_t al = normalize_align(align);
    if (al <= __STDCPP_DEFAULT_NEW_ALIGNMENT__) {
        return std::malloc(sz);
    }
    return ::operator new(sz, std::align_val_t(al), std::nothrow);
}

void* cfire_realloc(void* ptr, size_t old_size, size_t new_size, size_t align) {
    if (!ptr) {
        return cfire_alloc(new_size, align);
    }
    if (new_size == 0) {
        cfire_free(ptr, old_size, align);
        return nullptr;
    }
    const std::size_t al = normalize_align(align);
    if (al <= __STDCPP_DEFAULT_NEW_ALIGNMENT__) {
        return std::realloc(ptr, new_size);
    }
    void* fresh = ::operator new(new_size, std::align_val_t(al), std::nothrow);
    if (!fresh) return nullptr;
    const std::size_t copy_n = old_size < new_size ? old_size : new_size;
    if (copy_n > 0) {
        std::memcpy(fresh, ptr, copy_n);
    }
    ::operator delete(ptr, std::align_val_t(al));
    return fresh;
}

void cfire_free(void* ptr, size_t size, size_t align) {
    (void)size;
    if (!ptr) return;
    const std::size_t al = normalize_align(align);
    if (al <= __STDCPP_DEFAULT_NEW_ALIGNMENT__) {
        std::free(ptr);
    } else {
        ::operator delete(ptr, std::align_val_t(al));
    }
}

void cfire_arc_retain(uint64_t* rc) {
    if (!rc) return;
#if defined(_MSC_VER)
    _InterlockedIncrement64(reinterpret_cast<volatile long long*>(rc));
#else
    __atomic_fetch_add(rc, 1ULL, __ATOMIC_RELAXED);
#endif
}

int32_t cfire_arc_release(uint64_t* rc) {
    if (!rc) return 0;
#if defined(_MSC_VER)
    return (_InterlockedDecrement64(reinterpret_cast<volatile long long*>(rc)) == 0) ? 1 : 0;
#else
    return (__atomic_sub_fetch(rc, 1ULL, __ATOMIC_ACQ_REL) == 0ULL) ? 1 : 0;
#endif
}

cfire_owned_str cfire_owned_str_alloc(size_t len) {
    const std::size_t cap = len + 1;
    char* buf = static_cast<char*>(cfire_alloc(cap, 1));
    if (!buf) {
        return cfire_owned_str{nullptr, 0, 0};
    }
    buf[0] = '\0';
    buf[len] = '\0';
    return cfire_owned_str{buf, len, cap};
}

cfire_owned_str cfire_owned_str_copy(const char* ptr, size_t len) {
    cfire_owned_str out = cfire_owned_str_alloc(len);
    if (!out.ptr) return out;
    if (ptr && len > 0) {
        std::memcpy(out.ptr, ptr, len);
    }
    out.ptr[len] = '\0';
    return out;
}

void cfire_owned_str_free(cfire_owned_str* s) {
    if (!s) return;
    if (s->ptr && s->cap > 0) {
        cfire_free(s->ptr, s->cap, 1);
    }
    s->ptr = nullptr;
    s->len = 0;
    s->cap = 0;
}

cfire_owned_bytes cfire_owned_bytes_alloc(size_t len) {
    if (len == 0) {
        return cfire_owned_bytes{nullptr, 0, 0};
    }
    uint8_t* buf = static_cast<uint8_t*>(cfire_alloc(len, 1));
    if (!buf) {
        return cfire_owned_bytes{nullptr, 0, 0};
    }
    return cfire_owned_bytes{buf, len, len};
}

cfire_owned_bytes cfire_owned_bytes_copy(const uint8_t* ptr, size_t len) {
    if (len == 0 || !ptr) {
        return cfire_owned_bytes{nullptr, 0, 0};
    }
    cfire_owned_bytes out = cfire_owned_bytes_alloc(len);
    if (!out.ptr) return out;
    std::memcpy(out.ptr, ptr, len);
    return out;
}

void cfire_owned_bytes_free(cfire_owned_bytes* b) {
    if (!b) return;
    if (b->ptr && b->cap > 0) {
        cfire_free(b->ptr, b->cap, 1);
    }
    b->ptr = nullptr;
    b->len = 0;
    b->cap = 0;
}

void cfire_owned_vec_free(cfire_owned_vec* v, size_t elem_size) {
    if (!v) return;
    if (v->ptr && v->cap > 0) {
        cfire_free(v->ptr, v->cap * (elem_size ? elem_size : 1), kDefaultAlign);
    }
    v->ptr = nullptr;
    v->len = 0;
    v->cap = 0;
}

cfire_error cfire_error_make(cfire_status_t code, cfire_str_view msg) {
    cfire_error err{};
    err.code = code;
    err._pad = 0;
    err.message = cfire_owned_str_copy(msg.ptr, msg.len);
    err.trace = nullptr;
    return err;
}

void cfire_error_push_frame(cfire_error* err, cfire_str_view func, cfire_str_view file, uint32_t line) {
    if (!err) return;
    const auto fn_sv = str_view_to_cpp(func);
    const auto file_sv = str_view_to_cpp(file);
    if (file_sv.empty() && line == 0) return;
    std::string collapsed = collapse_path_cpp(file_sv);
    if (!err->trace) {
        err->trace = new cfire_error_trace_t_s{};
    }
    auto& frames = err->trace->frames;
    if (!frames.empty()) {
        const auto& back = frames.back();
        if (back.file == collapsed && back.line == line && back.func == fn_sv) {
            return;
        }
    }
    if (frames.size() < 64) {
        frames.push_back(cfire_error_trace_t_s::Frame{
            std::string(fn_sv),
            std::move(collapsed),
            line,
        });
    }
}

cfire_owned_str cfire_error_format_trace(const cfire_error* err) {
    if (!err) {
        return cfire_owned_str_alloc(0);
    }
    std::string out;
    if (err->message.ptr && err->message.len > 0) {
        out.assign(err->message.ptr, err->message.len);
    }
    if (err->trace) {
        for (const auto& f : err->trace->frames) {
            out += "\n  at ";
            out += f.file.empty() ? std::string("<unknown>") : collapse_path_cpp(f.file);
            if (f.line > 0) {
                out += ":";
                out += std::to_string(f.line);
            }
            if (!f.func.empty()) {
                out += " in ";
                out += f.func;
            }
        }
    }
    return make_owned_str_from_sv(out);
}

cfire_owned_str cfire_error_file(const cfire_error* err) {
    if (!err || !err->trace || err->trace->frames.empty()) {
        return cfire_owned_str_alloc(0);
    }
    return make_owned_str_from_sv(collapse_path_cpp(err->trace->frames.front().file));
}

uint32_t cfire_error_line(const cfire_error* err) {
    if (!err || !err->trace || err->trace->frames.empty()) {
        return 0u;
    }
    return err->trace->frames.front().line;
}

cfire_error_trace_t cfire_error_trace_clone(cfire_error_trace_t trace) {
    if (!trace) return nullptr;
    return new cfire_error_trace_t_s(*trace);
}

void cfire_error_free(cfire_error* err) {
    if (!err) return;
    cfire_owned_str_free(&err->message);
    if (err->trace) {
        delete err->trace;
        err->trace = nullptr;
    }
    err->code = 0;
    err->_pad = 0;
}

void cfire_rt_init(void) {
    std::call_once(g_rt_init_once, []() {
#if defined(_WIN32)
        ::SetConsoleOutputCP(CP_UTF8);
        ::SetConsoleCP(CP_UTF8);
        HANDLE hout = ::GetStdHandle(STD_OUTPUT_HANDLE);
        if (hout && hout != INVALID_HANDLE_VALUE) {
            DWORD mode = 0;
            if (::GetConsoleMode(hout, &mode)) {
                ::SetConsoleMode(hout, mode | 0x0004 /* ENABLE_VIRTUAL_TERMINAL_PROCESSING */);
            }
        }
#endif
    });
}

void cfire_rt_set_test_mode(int32_t enabled) {
    g_rt_test_mode.store(enabled ? 1 : 0, std::memory_order_release);
}

int32_t cfire_rt_is_test_mode(void) {
    return g_rt_test_mode.load(std::memory_order_acquire);
}

void cfire_rt_set_release_build(int32_t enabled) {
    g_rt_release_build.store(enabled ? 1 : 0, std::memory_order_release);
}

int32_t cfire_rt_is_release_build(void) {
    return g_rt_release_build.load(std::memory_order_acquire);
}

void cfire_rt_set_app_icon_path(const char* path) {
    if (!path || !*path) {
        g_rt_app_icon_path.store("", std::memory_order_release);
        return;
    }
    std::lock_guard<std::mutex> lk(g_icon_mu);
    auto [it, _] = g_icon_pool.emplace(path);
    g_rt_app_icon_path.store(it->c_str(), std::memory_order_release);
}

const char* cfire_rt_app_icon_path(void) {
    return g_rt_app_icon_path.load(std::memory_order_acquire);
}

void cfire_rt_install_crash_guards(void) {
    cfire::detail::install_main_crash_guards_core();
}

void cfire_rt_dump_backtrace(void) {
    (void)cfire::detail::detect_repeating_frame_and_dump_bt(2, false, false, nullptr);
}

void cfire_rt_register_display_prefix(cfire_str_view prefix, cfire_str_view replacement) {
    auto psv = str_view_to_cpp(prefix);
    if (psv.empty()) return;
    std::string p(psv);
    std::replace(p.begin(), p.end(), '\\', '/');
    std::string r(str_view_to_cpp(replacement));
    std::lock_guard<std::mutex> lk(g_display_prefix_mu);
    if (g_rt_display_prefixes.size() >= 32) return;
    for (const auto& existing : g_rt_display_prefixes) {
        if (existing.prefix == p) return;
    }
    g_rt_display_prefixes.push_back(DisplayPrefixSlot{std::move(p), std::move(r)});
}

cfire_owned_str cfire_rt_collapse_path(cfire_str_view path) {
    return make_owned_str_from_sv(collapse_path_cpp(str_view_to_cpp(path)));
}

cfire_owned_str cfire_fmt_i64(int64_t val, cfire_fmt_spec spec) {
    cfire::rt_fmt::Buf b;
    b.fmt(val, cfire::rt_fmt::Spec(spec));
    return make_owned_str_from_sv(b.view());
}

cfire_owned_str cfire_fmt_u64(uint64_t val, cfire_fmt_spec spec) {
    cfire::rt_fmt::Buf b;
    b.fmt(val, cfire::rt_fmt::Spec(spec));
    return make_owned_str_from_sv(b.view());
}

cfire_owned_str cfire_fmt_f32(float val, cfire_fmt_spec spec) {
    cfire::rt_fmt::Buf b;
    b.fmt(val, cfire::rt_fmt::Spec(spec));
    return make_owned_str_from_sv(b.view());
}

cfire_owned_str cfire_fmt_f64(double val, cfire_fmt_spec spec) {
    cfire::rt_fmt::Buf b;
    b.fmt(val, cfire::rt_fmt::Spec(spec));
    return make_owned_str_from_sv(b.view());
}

cfire_owned_str cfire_fmt_bool(int32_t val, cfire_fmt_spec spec) {
    cfire::rt_fmt::Buf b;
    b.fmt(val != 0, cfire::rt_fmt::Spec(spec));
    return make_owned_str_from_sv(b.view());
}

cfire_owned_str cfire_fmt_str(cfire_str_view val, cfire_fmt_spec spec) {
    cfire::rt_fmt::Buf b;
    b.fmt(str_view_to_cpp(val), cfire::rt_fmt::Spec(spec));
    return make_owned_str_from_sv(b.view());
}

cfire_owned_str cfire_fmt_ptr(const void* val, cfire_fmt_spec spec) {
    cfire::rt_fmt::Buf b;
    b.fmt(val, cfire::rt_fmt::Spec(spec));
    return make_owned_str_from_sv(b.view());
}

double cfire_simd_dot_f32_f64(const float* a, const float* b, size_t n) {
    if (!a || !b || n == 0) return 0.0;
    std::size_t i = 0;
    double sum = 0.0;
#if defined(__AVX2__)
    __m256 v_sum = _mm256_setzero_ps();
    for (; i + 8 <= n; i += 8) {
        v_sum = _mm256_add_ps(v_sum, _mm256_mul_ps(_mm256_loadu_ps(a + i), _mm256_loadu_ps(b + i)));
    }
    alignas(32) float tmp[8];
    _mm256_store_ps(tmp, v_sum);
    for (int k = 0; k < 8; ++k) sum += tmp[k];
#elif defined(__ARM_NEON) || defined(__ARM_NEON__)
    float32x4_t v_sum = vdupq_n_f32(0.0f);
    for (; i + 4 <= n; i += 4) {
        v_sum = vfmaq_f32(v_sum, vld1q_f32(a + i), vld1q_f32(b + i));
    }
    sum += static_cast<double>(vaddvq_f32(v_sum));
#elif defined(__wasm_simd128__)
    v128_t v_sum = wasm_f32x4_splat(0.0f);
    for (; i + 4 <= n; i += 4) {
        v_sum = wasm_f32x4_add(v_sum, wasm_f32x4_mul(wasm_v128_load(a + i), wasm_v128_load(b + i)));
    }
    alignas(16) float tmp[4];
    wasm_v128_store(tmp, v_sum);
    for (int k = 0; k < 4; ++k) sum += tmp[k];
#endif
    for (; i < n; ++i) {
        sum += static_cast<double>(a[i]) * static_cast<double>(b[i]);
    }
    return sum;
}

double cfire_simd_cosine_f32_f64(const float* a, const float* b, size_t n) {
    if (!a || !b || n == 0) return 0.0;
    std::size_t i = 0;
    double dot = 0.0;
    double na = 0.0;
    double nb = 0.0;
#if defined(__AVX2__)
    __m256 v_dot = _mm256_setzero_ps();
    __m256 v_na  = _mm256_setzero_ps();
    __m256 v_nb  = _mm256_setzero_ps();
    for (; i + 8 <= n; i += 8) {
        __m256 va = _mm256_loadu_ps(a + i);
        __m256 vb = _mm256_loadu_ps(b + i);
        v_dot = _mm256_add_ps(v_dot, _mm256_mul_ps(va, vb));
        v_na  = _mm256_add_ps(v_na,  _mm256_mul_ps(va, va));
        v_nb  = _mm256_add_ps(v_nb,  _mm256_mul_ps(vb, vb));
    }
    alignas(32) float t_dot[8], t_na[8], t_nb[8];
    _mm256_store_ps(t_dot, v_dot);
    _mm256_store_ps(t_na,  v_na);
    _mm256_store_ps(t_nb,  v_nb);
    for (int k = 0; k < 8; ++k) { dot += t_dot[k]; na += t_na[k]; nb += t_nb[k]; }
#elif defined(__ARM_NEON) || defined(__ARM_NEON__)
    float32x4_t v_dot = vdupq_n_f32(0.0f);
    float32x4_t v_na  = vdupq_n_f32(0.0f);
    float32x4_t v_nb  = vdupq_n_f32(0.0f);
    for (; i + 4 <= n; i += 4) {
        float32x4_t va = vld1q_f32(a + i);
        float32x4_t vb = vld1q_f32(b + i);
        v_dot = vfmaq_f32(v_dot, va, vb);
        v_na  = vfmaq_f32(v_na,  va, va);
        v_nb  = vfmaq_f32(v_nb,  vb, vb);
    }
    dot += static_cast<double>(vaddvq_f32(v_dot));
    na  += static_cast<double>(vaddvq_f32(v_na));
    nb  += static_cast<double>(vaddvq_f32(v_nb));
#elif defined(__wasm_simd128__)
    v128_t v_dot = wasm_f32x4_splat(0.0f);
    v128_t v_na  = wasm_f32x4_splat(0.0f);
    v128_t v_nb  = wasm_f32x4_splat(0.0f);
    for (; i + 4 <= n; i += 4) {
        v128_t va = wasm_v128_load(a + i);
        v128_t vb = wasm_v128_load(b + i);
        v_dot = wasm_f32x4_add(v_dot, wasm_f32x4_mul(va, vb));
        v_na  = wasm_f32x4_add(v_na,  wasm_f32x4_mul(va, va));
        v_nb  = wasm_f32x4_add(v_nb,  wasm_f32x4_mul(vb, vb));
    }
    alignas(16) float t_dot[4], t_na[4], t_nb[4];
    wasm_v128_store(t_dot, v_dot);
    wasm_v128_store(t_na,  v_na);
    wasm_v128_store(t_nb,  v_nb);
    for (int k = 0; k < 4; ++k) { dot += t_dot[k]; na += t_na[k]; nb += t_nb[k]; }
#endif
    for (; i < n; ++i) {
        double va = static_cast<double>(a[i]);
        double vb = static_cast<double>(b[i]);
        dot += va * vb;
        na += va * va;
        nb += vb * vb;
    }
    double denom = std::sqrt(na) * std::sqrt(nb);
    return denom > 1e-12 ? (dot / denom) : 0.0;
}

double cfire_simd_l2_f32_f64(const float* a, const float* b, size_t n) {
    if (!a || !b || n == 0) return 0.0;
    std::size_t i = 0;
    double sum_sq = 0.0;
#if defined(__AVX2__)
    __m256 v_sq = _mm256_setzero_ps();
    for (; i + 8 <= n; i += 8) {
        __m256 d = _mm256_sub_ps(_mm256_loadu_ps(a + i), _mm256_loadu_ps(b + i));
        v_sq = _mm256_add_ps(v_sq, _mm256_mul_ps(d, d));
    }
    alignas(32) float tmp[8];
    _mm256_store_ps(tmp, v_sq);
    for (int k = 0; k < 8; ++k) sum_sq += tmp[k];
#elif defined(__ARM_NEON) || defined(__ARM_NEON__)
    float32x4_t v_sq = vdupq_n_f32(0.0f);
    for (; i + 4 <= n; i += 4) {
        float32x4_t d = vsubq_f32(vld1q_f32(a + i), vld1q_f32(b + i));
        v_sq = vfmaq_f32(v_sq, d, d);
    }
    sum_sq += static_cast<double>(vaddvq_f32(v_sq));
#elif defined(__wasm_simd128__)
    v128_t v_sq = wasm_f32x4_splat(0.0f);
    for (; i + 4 <= n; i += 4) {
        v128_t d = wasm_f32x4_sub(wasm_v128_load(a + i), wasm_v128_load(b + i));
        v_sq = wasm_f32x4_add(v_sq, wasm_f32x4_mul(d, d));
    }
    alignas(16) float tmp[4];
    wasm_v128_store(tmp, v_sq);
    for (int k = 0; k < 4; ++k) sum_sq += tmp[k];
#endif
    for (; i < n; ++i) {
        double d = static_cast<double>(a[i]) - static_cast<double>(b[i]);
        sum_sq += d * d;
    }
    return std::sqrt(sum_sq);
}

float cfire_simd_dot_f32(const float* a, const float* b, size_t n) {
    return static_cast<float>(cfire_simd_dot_f32_f64(a, b, n));
}

float cfire_simd_cosine_f32(const float* a, const float* b, size_t n) {
    return static_cast<float>(cfire_simd_cosine_f32_f64(a, b, n));
}

float cfire_simd_l2_f32(const float* a, const float* b, size_t n) {
    return static_cast<float>(cfire_simd_l2_f32_f64(a, b, n));
}

int32_t cfire_ct_memeq(const uint8_t* a, const uint8_t* b, size_t n) {
    if (n == 0) return 1;
    if (!a || !b) return 0;
    volatile uint8_t diff = 0;
    for (size_t i = 0; i < n; ++i) {
        diff = static_cast<uint8_t>(diff | static_cast<uint8_t>(a[i] ^ b[i]));
    }
    return diff == 0 ? 1 : 0;
}

cfire_owned_str cfire_demangle(cfire_str_view sym) {
    const std::string raw(str_view_to_cpp(sym));
    char buf[512]{};
    const std::size_t n = cfire::detail::demangle::demangle_cfire_symbol(
        raw.c_str(), buf, sizeof(buf), {});
    return cfire_owned_str_copy(buf, n);
}

int32_t cfire_ct_bytes_eq(cfire_bytes_view a, cfire_bytes_view b) {
    if (a.len != b.len) return 0;
    return cfire_ct_memeq(a.ptr, b.ptr, a.len);
}

double cfire_math_atan2(double y, double x) {
    return std::atan2(y, x);
}

double cfire_math_hypot(double x, double y) {
    return std::hypot(x, y);
}

uint64_t cfire_rand_u64(void) {
    std::uniform_int_distribution<std::uint64_t> dist;
    return dist(thread_rng());
}

double cfire_rand_f64_unit(void) {
    std::uniform_real_distribution<double> dist(0.0, 1.0);
    return dist(thread_rng());
}

int64_t cfire_rand_range_i64(int64_t lo, int64_t hi) {
    if (hi < lo) return lo;
    std::uniform_int_distribution<std::int64_t> dist(lo, hi);
    return dist(thread_rng());
}

cfire_owned_bytes cfire_rand_bytes(size_t n) {
    if (n == 0) return cfire_owned_bytes{nullptr, 0, 0};
    cfire_owned_bytes out = cfire_owned_bytes_alloc(n);
    if (!out.ptr) return out;
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__)
    ::arc4random_buf(out.ptr, n);
#elif defined(_WIN32)
    std::random_device rd;
    for (std::size_t i = 0; i < n; i += sizeof(unsigned int)) {
        unsigned int v = rd();
        std::size_t chunk = std::min<std::size_t>(sizeof(unsigned int), n - i);
        std::memcpy(out.ptr + i, &v, chunk);
    }
#else
    std::ifstream urand("/dev/urandom", std::ios::binary);
    if (urand) {
        urand.read(reinterpret_cast<char*>(out.ptr), static_cast<std::streamsize>(n));
    } else {
        auto& rng = thread_rng();
        for (std::size_t i = 0; i < n; ++i) {
            out.ptr[i] = static_cast<std::uint8_t>(rng() & 0xFF);
        }
    }
#endif
    return out;
}

int32_t cfire_log_get_level(void) {
    return g_log_level.load(std::memory_order_relaxed);
}

void cfire_log_set_level(int32_t level) {
    g_log_level.store(level, std::memory_order_relaxed);
}

int32_t cfire_log_get_format(void) {
    return g_log_format.load(std::memory_order_relaxed);
}

void cfire_log_set_format(int32_t fmt) {
    g_log_format.store(fmt, std::memory_order_relaxed);
}

void cfire_log_write_stderr(cfire_str_view line) {
    std::lock_guard<std::mutex> lock(g_log_mu);
    rt_write_stderr_sv(str_view_to_cpp(line));
}

void cfire_rt_set_process_args(int32_t argc, const cfire_str_view* argv) {
    std::lock_guard<std::mutex> lock(g_cli_args_mu);
    g_cli_process_args.clear();
    if (argc > 0 && argv) {
        g_cli_process_args.reserve(static_cast<std::size_t>(argc));
        for (std::int32_t i = 0; i < argc; ++i) {
            g_cli_process_args.emplace_back(str_view_to_cpp(argv[i]));
        }
    }
}

size_t cfire_cli_argc(void) {
    std::lock_guard<std::mutex> lock(g_cli_args_mu);
    return g_cli_process_args.size();
}

cfire_owned_str cfire_cli_arg(size_t idx) {
    std::lock_guard<std::mutex> lock(g_cli_args_mu);
    if (idx >= g_cli_process_args.size()) {
        return cfire_owned_str{nullptr, 0, 0};
    }
    return cfire_owned_str_copy(g_cli_process_args[idx].data(), g_cli_process_args[idx].size());
}

int32_t cfire_cli_prompt(cfire_str_view msg, cfire_owned_str* out_line) {
    rt_write_stderr_sv(str_view_to_cpp(msg));
    return rt_read_stdin_line(out_line);
}

int32_t cfire_cli_prompt_password(cfire_str_view msg, cfire_owned_str* out_line) {
    if (msg.ptr && msg.len > 0) {
        std::fflush(stderr);
        rt_write_stderr_sv(str_view_to_cpp(msg));
    }
#if defined(_WIN32)
    HANDLE hIn = ::GetStdHandle(STD_INPUT_HANDLE);
    DWORD origMode = 0;
    bool hasMode = (hIn != INVALID_HANDLE_VALUE && ::GetConsoleMode(hIn, &origMode) != 0);
    if (hasMode) {
        ::SetConsoleMode(hIn, origMode & ~static_cast<DWORD>(ENABLE_ECHO_INPUT));
    }
    std::int32_t rc = rt_read_stdin_line(out_line);
    if (hasMode) {
        ::SetConsoleMode(hIn, origMode);
        rt_write_stderr_sv("\n");
    }
    return rc;
#elif defined(__EMSCRIPTEN__)
    return rt_read_stdin_line(out_line);
#else
    struct TermiosEchoGuard {
        struct termios orig{};
        bool active = false;
        TermiosEchoGuard() noexcept {
            if (::tcgetattr(STDIN_FILENO, &orig) == 0) {
                struct termios noecho = orig;
                noecho.c_lflag &= ~static_cast<tcflag_t>(ECHO);
                if (::tcsetattr(STDIN_FILENO, TCSANOW, &noecho) == 0) {
                    active = true;
                }
            }
        }
        ~TermiosEchoGuard() noexcept {
            if (active) {
                (void)::tcsetattr(STDIN_FILENO, TCSANOW, &orig);
                rt_write_stderr_sv("\n");
            }
        }
    } echo_guard;
    return rt_read_stdin_line(out_line);
#endif
}

static char g_rt_test_crash_line[512] = {0};
static std::size_t g_rt_test_crash_len = 0;

static const char* rt_test_crash_reason(int sig) noexcept {
    switch (sig) {
#if defined(SIGTRAP)
        case SIGTRAP:
#endif
        case SIGILL: return "sanitizer trap: signed integer overflow, out-of-range shift, or integer division by zero)\n";
        case SIGSEGV: return "invalid memory access (SIGSEGV))\n";
#if defined(SIGBUS)
        case SIGBUS: return "invalid memory access (SIGBUS))\n";
#endif
        case SIGFPE: return "arithmetic exception (SIGFPE))\n";
        case SIGABRT: return "aborted (SIGABRT))\n";
        default: return "fatal signal)\n";
    }
}

static void rt_test_crash_signal_handler(int sig) {
    auto put = [](const char* s, std::size_t n) {
#if defined(_WIN32)
        (void)::_write(1, s, static_cast<unsigned>(n));
#else
        (void)!::write(1, s, n);
#endif
    };
    if (g_rt_test_crash_len > 0) {
        put(g_rt_test_crash_line, g_rt_test_crash_len);
        const char* reason = rt_test_crash_reason(sig);
        put(reason, std::strlen(reason));
        (void)cfire::detail::detect_repeating_frame_and_dump_bt(1, true, true, nullptr);
        static constexpr char tail[] = "FAIL (test runner crashed; remaining tests were not run)\n";
        put(tail, sizeof(tail) - 1);
    } else {
        (void)cfire::detail::detect_repeating_frame_and_dump_bt(2, true, false, nullptr);
    }
#if defined(_WIN32)
    std::signal(sig, SIG_DFL);
    std::raise(sig);
    std::_Exit(3);
#else
    struct sigaction sa{};
    sa.sa_handler = SIG_DFL;
    sigemptyset(&sa.sa_mask);
    ::sigaction(sig, &sa, nullptr);
    ::raise(sig);
    std::_Exit(128 + sig);
#endif
}

void cfire_rt_test_install_crash_handlers(void) {
    cfire::detail::install_posix_altstack_once();
    cfire::detail::install_watchdog_usr2_handler(1);
    const int sigs[] = {
#if defined(SIGTRAP)
        SIGTRAP,
#endif
#if defined(SIGBUS)
        SIGBUS,
#endif
        SIGILL, SIGSEGV, SIGFPE, SIGABRT
    };
    for (int sig : sigs) {
#if defined(_WIN32)
        std::signal(sig, rt_test_crash_signal_handler);
#else
        struct sigaction sa{};
        sa.sa_handler = rt_test_crash_signal_handler;
        sigemptyset(&sa.sa_mask);
        sa.sa_flags = SA_RESETHAND | SA_ONSTACK;
        ::sigaction(sig, &sa, nullptr);
#endif
    }
}

void cfire_rt_test_begin(cfire_str_view name, cfire_str_view file, int32_t line) {
    std::fflush(stdout);
    std::string collapsed = collapse_path_cpp(str_view_to_cpp(file));
    std::string msg = "--- FAIL: ";
    msg.append(str_view_to_cpp(name));
    msg += " (";
    msg += collapsed;
    msg += ':';
    msg += std::to_string(line);
    msg += ": test crashed: ";
    g_rt_test_crash_len = std::min(msg.size(), sizeof(g_rt_test_crash_line) - 1);
    std::memcpy(g_rt_test_crash_line, msg.data(), g_rt_test_crash_len);
}

void cfire_rt_test_end(void) {
    g_rt_test_crash_len = 0;
}

size_t cfire_rt_count_open_fds(void) {
    size_t count = 0;
#if defined(_WIN32)
    auto prev = ::_set_invalid_parameter_handler(
        [](const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, std::uintptr_t) {});
    for (int fd = 0; fd < 2048; ++fd) {
        if (::_get_osfhandle(fd) != -1) ++count;
    }
    ::_set_invalid_parameter_handler(prev);
    return count;
#elif defined(__EMSCRIPTEN__)
    return 0;
#else
#if defined(__APPLE__)
    static constexpr const char* kFdDir = "/dev/fd";
#else
    static constexpr const char* kFdDir = "/proc/self/fd";
#endif
    if (DIR* dir = ::opendir(kFdDir)) {
        while (struct dirent* ent = ::readdir(dir)) {
            if (std::strcmp(ent->d_name, ".") == 0 || std::strcmp(ent->d_name, "..") == 0) continue;
            ++count;
        }
        ::closedir(dir);
    }
    return count;
#endif
}

} // extern "C"
