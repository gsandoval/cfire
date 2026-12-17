#pragma once
// runtime/abi/cfire_abi_cpp.hpp — Thin C++23 helpers over runtime/cfire_abi.h

#include "../cfire_prelude.hpp"
#if !defined(CFIRE_ABI_NO_SUBSYSTEM_HEADERS)
#include "cfire_fs_abi.h"
#include "cfire_gfx_surface_abi.h"
#include "cfire_os_abi.h"
#include "cfire_sync_abi.h"
#include "cfire_time_abi.h"
#else
#ifndef CFIRE_FS_STAT_INFO_DEFINED
#define CFIRE_FS_STAT_INFO_DEFINED 1
typedef struct cfire_fs_stat_info {
    uint64_t size;
    int64_t  mtime_ms;
    uint32_t mode;
    uint8_t  is_dir;
    uint8_t  is_symlink;
    uint8_t  _pad[2];
} cfire_fs_stat_info;
#endif

#ifndef CFIRE_TIME_CALENDAR_DEFINED
#define CFIRE_TIME_CALENDAR_DEFINED 1
typedef struct cfire_time_calendar {
    int32_t year;
    int32_t month;
    int32_t day;
    int32_t hour;
    int32_t minute;
    int32_t second;
    int32_t weekday;
    int32_t day_of_year;
} cfire_time_calendar;
#endif

#ifdef __cplusplus
extern "C" {
#endif
void cfire_os_on_signal(int32_t sig, void (*cb)(int32_t, void*), void* userdata, void (*drop)(void*));
uint64_t cfire_ctx_on_cancel(void* ctx, cfire_closure_void cb);
cfire_status_t cfire_os_pipe(int32_t out_fds[2], cfire_error* out_err);
cfire_status_t cfire_fs_stat(cfire_str_view path, cfire_fs_stat_info* out_info, cfire_error* out_err);
cfire_time_calendar cfire_time_calendar_from_utc(int64_t unix_sec, int32_t offset_sec);
cfire_status_t cfire_surface_run(
    cfire_str_view title,
    int32_t width,
    int32_t height,
    void (*on_frame)(void*, float),
    void* frame_ctx,
    cfire_drop_fn frame_drop,
    void (*on_lifecycle)(void*, bool),
    void* life_ctx,
    cfire_drop_fn life_drop,
    cfire_error* out_err
);
void cfire_surface_set_custom_cpu_fallback_scalars(
    int32_t effect_id,
    void (*fn)(
        void*,
        float, float, float, float,
        float, float, float, float,
        float, float, float, float,
        float, float, float, float,
        float, float, float, float,
        float*, float*, float*, float*
    ),
    void* ctx,
    cfire_drop_fn drop
);
#ifdef __cplusplus
} // extern "C"
#endif
#endif

#include <cstdint>
#include <cstdlib>
#include <expected>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cfire::abi {

[[nodiscard]] inline auto empty_error() noexcept -> cfire_error {
    return cfire_error{};
}

[[nodiscard]] inline auto ok(cfire_status_t st) noexcept -> bool {
    return st == CFIRE_OK;
}

[[nodiscard]] inline auto owned_str_empty() noexcept -> cfire_owned_str {
    return cfire_owned_str{};
}

[[nodiscard]] inline auto owned_bytes_empty() noexcept -> cfire_owned_bytes {
    return cfire_owned_bytes{};
}

[[nodiscard]] inline auto view(std::string_view sv) noexcept -> cfire_str_view {
    return cfire_str_view{sv.data(), sv.size()};
}

[[nodiscard]] inline auto bytes_view(std::span<const std::uint8_t> sp) noexcept -> cfire_bytes_view {
    return cfire_bytes_view{sp.data(), sp.size()};
}

[[nodiscard]] inline auto bytes_view(std::string_view sv) noexcept -> cfire_bytes_view {
    return cfire_bytes_view{reinterpret_cast<const std::uint8_t*>(sv.data()), sv.size()};
}

[[nodiscard]] inline auto to_sv(cfire_str_view sv) noexcept -> std::string_view {
    return (sv.ptr && sv.len > 0) ? std::string_view(sv.ptr, sv.len) : std::string_view{};
}

[[nodiscard]] inline auto to_sv(const cfire_owned_str& s) noexcept -> std::string_view {
    return (s.ptr && s.len > 0) ? std::string_view(s.ptr, s.len) : std::string_view{};
}

[[nodiscard]] inline auto take_str(cfire_owned_str& s) -> std::string {
    std::string out;
    if (s.ptr && s.len > 0) {
        out.assign(s.ptr, s.len);
    }
    cfire_owned_str_free(&s);
    return out;
}

[[nodiscard]] inline auto take_str(cfire_owned_str&& s) -> std::string {
    return take_str(s);
}

[[nodiscard]] inline auto take_bytes(cfire_owned_bytes& b) -> std::vector<std::uint8_t> {
    std::vector<std::uint8_t> out;
    if (b.ptr && b.len > 0) {
        out.assign(b.ptr, b.ptr + b.len);
    }
    cfire_owned_bytes_free(&b);
    return out;
}

[[nodiscard]] inline auto take_bytes(cfire_owned_bytes&& b) -> std::vector<std::uint8_t> {
    return take_bytes(b);
}

[[nodiscard]] inline auto take_err(cfire_error& err) -> std::unexpected<cfire::Error> {
    const int code = static_cast<int>(err.code);
    std::string msg = take_str(err.message);
    if (err.trace) {
        cfire_owned_str traced = cfire_error_format_trace(&err);
        std::string full = take_str(traced);
        if (!full.empty()) {
            msg = std::move(full);
        }
    }
    cfire_error_free(&err);
    return cfire::make_error(std::move(msg), code);
}

inline void set_err(cfire_error* out_err, const cfire::Error& e) noexcept {
    if (!out_err) return;
    *out_err = cfire_error_make(static_cast<cfire_status_t>(e.code()), view(e.message()));
    for (const auto& f : e.frames()) {
        cfire_error_push_frame(
            out_err,
            view(f.fn),
            view(f.file),
            static_cast<uint32_t>(f.line > 0 ? f.line : 0));
    }
}

inline void set_err(cfire_error* out_err, std::string_view msg, std::int32_t code) noexcept {
    if (!out_err) return;
    *out_err = cfire_error_make(static_cast<cfire_status_t>(code), view(msg));
}

[[nodiscard]] inline auto null_handle() noexcept -> void* {
    return nullptr;
}

[[nodiscard]] inline auto is_null(const void* h) noexcept -> bool {
    return h == nullptr;
}

template <typename Container>
[[nodiscard]] inline auto slice_data(const Container& c) noexcept -> const void* {
    return c.empty() ? nullptr : static_cast<const void*>(c.data());
}

template <typename Container>
[[nodiscard]] inline auto slice_len(const Container& c) noexcept -> std::size_t {
    return c.size();
}

[[nodiscard]] inline auto str_slice(const void* ptr, std::size_t len) -> std::string {
    return (ptr && len > 0) ? std::string(static_cast<const char*>(ptr), len) : std::string{};
}

[[nodiscard]] inline auto bytes_slice(const void* ptr, std::size_t len) -> std::vector<std::uint8_t> {
    if (!ptr || len == 0) return {};
    const auto* p = static_cast<const std::uint8_t*>(ptr);
    return std::vector<std::uint8_t>(p, p + len);
}

[[nodiscard]] inline auto to_str(cfire_str_view sv) -> std::string {
    return (sv.ptr && sv.len > 0) ? std::string(sv.ptr, sv.len) : std::string{};
}

[[nodiscard]] inline auto to_str(const cfire_owned_str& s) -> std::string {
    return (s.ptr && s.len > 0) ? std::string(s.ptr, s.len) : std::string{};
}

[[nodiscard]] inline auto null_owned_str_ptr() noexcept -> cfire_owned_str* {
    return nullptr;
}

[[nodiscard]] inline auto take_owned_str_array(const cfire_owned_str* items, std::size_t count) -> std::vector<std::string> {
    std::vector<std::string> out;
    out.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        out.emplace_back(to_sv(items[i]));
    }
    return out;
}

template <typename Container>
[[nodiscard]] inline auto str_views(const Container& xs) -> std::vector<cfire_str_view> {
    std::vector<cfire_str_view> out;
    out.reserve(xs.size());
    for (const auto& s : xs) {
        out.push_back(view(s));
    }
    return out;
}

[[nodiscard]] inline auto str_views_ptr(const std::vector<cfire_str_view>& v) noexcept -> const cfire_str_view* {
    return v.empty() ? nullptr : v.data();
}

[[nodiscard]] inline auto bytes_mut_ptr(std::span<std::uint8_t> sp) noexcept -> std::uint8_t* {
    return sp.empty() ? nullptr : sp.data();
}

[[nodiscard]] inline auto borrow_handle(const void* h) noexcept -> void* {
    return const_cast<void*>(h);
}

[[nodiscard]] inline auto bytes_mut_ptr(std::vector<std::uint8_t>& v) noexcept -> std::uint8_t* {
    return v.empty() ? nullptr : v.data();
}

[[nodiscard]] inline auto f32_ptr(std::span<const float> sp) noexcept -> const float* {
    return sp.empty() ? nullptr : sp.data();
}

[[nodiscard]] inline auto f32_mut_ptr(std::span<float> sp) noexcept -> float* {
    return sp.empty() ? nullptr : sp.data();
}

[[nodiscard]] inline auto f32_mut_ptr(std::vector<float>& v) noexcept -> float* {
    return v.empty() ? nullptr : v.data();
}

[[nodiscard]] inline auto take_f32_from_bytes(cfire_owned_bytes& b) -> std::vector<float> {
    std::vector<float> out;
    if (b.ptr && b.len >= sizeof(float)) {
        std::size_t count = b.len / sizeof(float);
        out.resize(count);
        std::memcpy(out.data(), b.ptr, count * sizeof(float));
    }
    cfire_owned_bytes_free(&b);
    return out;
}

[[nodiscard]] inline auto take_f32_from_bytes(cfire_owned_bytes&& b) -> std::vector<float> {
    return take_f32_from_bytes(b);
}

inline void register_signal(std::int32_t sig, std::function<void(std::int32_t)> cb) {
    if (!cb) {
        cfire_os_on_signal(sig, nullptr, nullptr, nullptr);
        return;
    }
    auto* heap_fn = new std::function<void(std::int32_t)>(std::move(cb));
    cfire_os_on_signal(
        sig,
        [](int32_t s, void* userdata) {
            (*static_cast<std::function<void(std::int32_t)>*>(userdata))(s);
        },
        heap_fn,
        [](void* userdata) {
            delete static_cast<std::function<void(std::int32_t)>*>(userdata);
        });
}

[[nodiscard]] inline auto ctx_on_cancel(void* ctx_handle, std::function<void()> cb) -> std::uint64_t {
    if (!ctx_handle || !cb) return 0;
    auto* heap_fn = new std::function<void()>(std::move(cb));
    cfire_closure_void closure{
        [](void* p) { (*static_cast<std::function<void()>*>(p))(); },
        heap_fn,
        [](void* p) { delete static_cast<std::function<void()>*>(p); },
    };
#if defined(CFIRE_ABI_NO_SUBSYSTEM_HEADERS)
    return cfire_ctx_on_cancel(ctx_handle, closure);
#else
    return cfire_ctx_on_cancel(static_cast<cfire_ctx_t>(ctx_handle), closure);
#endif
}

[[nodiscard]] inline auto app_version() -> std::string {
    return cfire::detail::app_version_storage();
}

[[nodiscard]] inline auto app_build() -> std::string {
    return cfire::detail::app_build_storage();
}

[[nodiscard]] inline auto pipe_open(std::int32_t* out_rd, std::int32_t* out_wr, cfire_error* out_err) -> cfire_status_t {
    int32_t fds[2]{-1, -1};
    const cfire_status_t st = cfire_os_pipe(fds, out_err);
    if (st == CFIRE_OK) {
        if (out_rd) *out_rd = fds[0];
        if (out_wr) *out_wr = fds[1];
    }
    return st;
}

[[nodiscard]] inline auto fs_stat_into(
    cfire_str_view path,
    std::uint64_t* out_size,
    std::int64_t* out_mtime_ms,
    std::uint32_t* out_mode,
    bool* out_is_dir,
    bool* out_is_symlink,
    cfire_error* out_err
) -> cfire_status_t {
    cfire_fs_stat_info info{};
    const cfire_status_t st = cfire_fs_stat(path, &info, out_err);
    if (st == CFIRE_OK) {
        if (out_size) *out_size = info.size;
        if (out_mtime_ms) *out_mtime_ms = info.mtime_ms;
        if (out_mode) *out_mode = info.mode;
        if (out_is_dir) *out_is_dir = (info.is_dir != 0);
        if (out_is_symlink) *out_is_symlink = (info.is_symlink != 0);
    }
    return st;
}

[[nodiscard]] inline auto time_cal_field(std::int64_t unix_sec, std::int32_t offset_sec, std::int32_t which) noexcept -> std::int32_t {
    const cfire_time_calendar cal = cfire_time_calendar_from_utc(unix_sec, offset_sec);
    switch (which) {
        case 0: return cal.year;
        case 1: return cal.month;
        case 2: return cal.day;
        case 3: return cal.hour;
        case 4: return cal.minute;
        case 5: return cal.second;
        case 6: return cal.weekday;
        case 7: return cal.day_of_year;
        default: return 0;
    }
}

[[noreturn]] inline void os_exit(std::int32_t code) {
    std::exit(static_cast<int>(code));
}

[[nodiscard]] inline auto unpack_str_list(cfire_owned_bytes& b) -> std::vector<std::string> {
    std::vector<std::string> out;
    if (!b.ptr || b.len < 4) {
        cfire_owned_bytes_free(&b);
        return out;
    }
    const auto* p = b.ptr;
    const std::size_t total = b.len;
    auto read_u32 = [&](std::size_t& off) -> std::uint32_t {
        if (off + 4 > total) return 0;
        std::uint32_t v = static_cast<std::uint32_t>(p[off]) |
                          (static_cast<std::uint32_t>(p[off + 1]) << 8) |
                          (static_cast<std::uint32_t>(p[off + 2]) << 16) |
                          (static_cast<std::uint32_t>(p[off + 3]) << 24);
        off += 4;
        return v;
    };
    std::size_t off = 0;
    std::uint32_t count = read_u32(off);
    out.reserve(count);
    for (std::uint32_t i = 0; i < count && off + 4 <= total; ++i) {
        std::uint32_t len = read_u32(off);
        if (off + len > total) break;
        out.emplace_back(reinterpret_cast<const char*>(p + off), len);
        off += len;
    }
    cfire_owned_bytes_free(&b);
    return out;
}

[[nodiscard]] inline auto unpack_str_list(cfire_owned_bytes&& b) -> std::vector<std::string> {
    return unpack_str_list(b);
}

[[nodiscard]] inline auto surface_run(
    cfire_str_view title,
    std::int32_t width,
    std::int32_t height,
    std::function<void(float)> on_frame,
    std::function<void(bool)> on_lifecycle,
    cfire_error* out_err
) -> cfire_status_t {
    auto* f_fn = on_frame ? new std::function<void(float)>(std::move(on_frame)) : nullptr;
    auto* l_fn = on_lifecycle ? new std::function<void(bool)>(std::move(on_lifecycle)) : nullptr;
    return cfire_surface_run(
        title, width, height,
        f_fn ? +[](void* ctx, float dt) { (*static_cast<std::function<void(float)>*>(ctx))(dt); } : nullptr,
        f_fn,
        f_fn ? +[](void* ctx) { delete static_cast<std::function<void(float)>*>(ctx); } : nullptr,
        l_fn ? +[](void* ctx, bool act) { (*static_cast<std::function<void(bool)>*>(ctx))(act); } : nullptr,
        l_fn,
        l_fn ? +[](void* ctx) { delete static_cast<std::function<void(bool)>*>(ctx); } : nullptr,
        out_err
    );
}

using surface_eval_scalars_fn = std::function<void(
    float, float, float, float,
    float, float, float, float,
    float, float, float, float,
    float, float, float, float,
    float, float, float, float,
    float*
)>;

inline void write_f32_rgba(float* out, float r, float g, float b, float a) noexcept {
    if (!out) return;
    out[0] = r;
    out[1] = g;
    out[2] = b;
    out[3] = a;
}

inline void surface_set_custom_cpu_fallback(std::int32_t effect_id, surface_eval_scalars_fn cb) {
    if (!cb) {
        cfire_surface_set_custom_cpu_fallback_scalars(effect_id, nullptr, nullptr, nullptr);
        return;
    }
    auto* heap_fn = new surface_eval_scalars_fn(std::move(cb));
    cfire_surface_set_custom_cpu_fallback_scalars(
        effect_id,
        +[](void* ctx,
             float lx, float ly, float sw, float sh,
             float fr, float fg, float fb, float fa,
             float br, float bg, float bb, float ba,
             float p0x, float p0y, float p0z, float p0w,
             float p1x, float p1y, float ts, float aa,
             float* or_, float* og, float* ob, float* oa) {
            float rgba[4]{0.0f, 0.0f, 0.0f, 1.0f};
            (*static_cast<surface_eval_scalars_fn*>(ctx))(
                lx, ly, sw, sh, fr, fg, fb, fa, br, bg, bb, ba,
                p0x, p0y, p0z, p0w, p1x, p1y, ts, aa, rgba);
            if (or_) *or_ = rgba[0];
            if (og) *og = rgba[1];
            if (ob) *ob = rgba[2];
            if (oa) *oa = rgba[3];
        },
        heap_fn,
        +[](void* ctx) { delete static_cast<surface_eval_scalars_fn*>(ctx); }
    );
}

} // namespace cfire::abi
