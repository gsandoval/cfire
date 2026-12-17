#pragma once
// runtime/core/time.hpp — Thin C++23 Wrapper for core:time (libcfire_time.a)

#include "../cfire_prelude.hpp"
#include "../abi/cfire_time_abi.h"
#include "../abi/cfire_abi_cpp.hpp"
#include "sync.hpp"

#include <chrono>
#include <cstdint>
#include <ctime>
#include <expected>
#include <string>
#include <string_view>

namespace cfire::time {

struct Duration {
    std::int64_t nanos{0};

    [[nodiscard]] constexpr auto as_nanos() const noexcept -> std::int64_t { return nanos; }
    [[nodiscard]] constexpr auto as_micros() const noexcept -> std::int64_t { return nanos / 1'000; }
    [[nodiscard]] constexpr auto as_millis() const noexcept -> std::int64_t { return nanos / 1'000'000; }
    [[nodiscard]] constexpr auto as_seconds() const noexcept -> double { return static_cast<double>(nanos) / 1'000'000'000.0; }

    [[nodiscard]] constexpr auto nanos_val() const noexcept -> std::int64_t { return as_nanos(); }
    [[nodiscard]] constexpr auto micros() const noexcept -> std::int64_t { return as_micros(); }
    [[nodiscard]] constexpr auto millis() const noexcept -> std::int64_t { return as_millis(); }
    [[nodiscard]] constexpr auto seconds() const noexcept -> double { return as_seconds(); }

    constexpr auto operator+=(const Duration& other) noexcept -> Duration& { nanos += other.nanos; return *this; }
    constexpr auto operator-=(const Duration& other) noexcept -> Duration& { nanos -= other.nanos; return *this; }
    constexpr auto operator*=(std::int64_t factor) noexcept -> Duration& { nanos *= factor; return *this; }

    friend constexpr auto operator+(Duration a, const Duration& b) noexcept -> Duration { return Duration{a.nanos + b.nanos}; }
    friend constexpr auto operator-(Duration a, const Duration& b) noexcept -> Duration { return Duration{a.nanos - b.nanos}; }
    friend constexpr auto operator*(Duration a, std::int64_t factor) noexcept -> Duration { return Duration{a.nanos * factor}; }
    friend constexpr auto operator*(std::int64_t factor, Duration a) noexcept -> Duration { return Duration{a.nanos * factor}; }
    friend constexpr auto operator==(const Duration& a, const Duration& b) noexcept -> bool = default;
    friend constexpr auto operator<=>(const Duration& a, const Duration& b) noexcept = default;

    [[nodiscard]] static constexpr auto from_nanos(std::int64_t n) noexcept -> Duration { return Duration{n}; }
    [[nodiscard]] static constexpr auto from_micros(std::int64_t us) noexcept -> Duration { return Duration{us * 1'000}; }
    [[nodiscard]] static constexpr auto from_millis(std::int64_t ms) noexcept -> Duration { return Duration{ms * 1'000'000}; }
    [[nodiscard]] static constexpr auto from_secs(std::int64_t s) noexcept -> Duration { return Duration{s * 1'000'000'000}; }
};

[[nodiscard]] inline constexpr auto duration_nanos(std::int64_t n) noexcept -> Duration { return Duration{n}; }
[[nodiscard]] inline constexpr auto duration_micros(std::int64_t us) noexcept -> Duration { return Duration{us * 1'000}; }
[[nodiscard]] inline constexpr auto duration_millis(std::int64_t ms) noexcept -> Duration { return Duration{ms * 1'000'000}; }
[[nodiscard]] inline constexpr auto duration_seconds(std::int64_t s) noexcept -> Duration { return Duration{s * 1'000'000'000}; }
[[nodiscard]] inline constexpr auto duration_minutes(std::int64_t m) noexcept -> Duration { return Duration{m * 60 * 1'000'000'000}; }
[[nodiscard]] inline constexpr auto duration_hours(std::int64_t h) noexcept -> Duration { return Duration{h * 3600 * 1'000'000'000}; }

struct Time {
    std::chrono::system_clock::time_point tp{};
    std::int32_t offset_sec_{0};
    bool is_local_{false};

    [[nodiscard]] inline auto unix_seconds() const noexcept -> std::int64_t {
        return std::chrono::duration_cast<std::chrono::seconds>(tp.time_since_epoch()).count();
    }
    [[nodiscard]] inline auto unix_millis() const noexcept -> std::int64_t {
        return std::chrono::duration_cast<std::chrono::milliseconds>(tp.time_since_epoch()).count();
    }
    [[nodiscard]] inline auto unix_nanos() const noexcept -> std::int64_t {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(tp.time_since_epoch()).count();
    }

    [[nodiscard]] inline auto add(const Duration& d) const noexcept -> Time {
        auto dur = std::chrono::duration_cast<std::chrono::system_clock::duration>(std::chrono::nanoseconds(d.nanos));
        return Time{tp + dur, offset_sec_, is_local_};
    }
    [[nodiscard]] inline auto sub(const Time& other) const noexcept -> Duration {
        auto diff = std::chrono::duration_cast<std::chrono::nanoseconds>(tp - other.tp).count();
        return Duration{diff};
    }

    [[nodiscard]] inline auto utc() const noexcept -> Time {
        return Time{tp, 0, false};
    }

    [[nodiscard]] inline auto local() const noexcept -> Time {
        return Time{tp, cfire_time_local_offset_sec(unix_seconds()), true};
    }

    [[nodiscard]] inline auto to_utc_tm() const noexcept -> std::tm {
        std::time_t t = std::chrono::system_clock::to_time_t(tp);
        std::tm tm_buf{};
#if defined(_WIN32)
        gmtime_s(&tm_buf, &t);
#else
        gmtime_r(&t, &tm_buf);
#endif
        return tm_buf;
    }

    [[nodiscard]] inline auto to_display_tm() const noexcept -> std::tm {
        std::time_t base = std::chrono::system_clock::to_time_t(tp);
        std::time_t shifted = static_cast<std::time_t>(static_cast<std::int64_t>(base) + static_cast<std::int64_t>(offset_sec_));
        std::tm tm_buf{};
#if defined(_WIN32)
        gmtime_s(&tm_buf, &shifted);
#else
        gmtime_r(&shifted, &tm_buf);
#endif
        return tm_buf;
    }

    [[nodiscard]] inline auto year() const noexcept -> std::int32_t {
        return cfire_time_calendar_from_utc(unix_seconds(), offset_sec_).year;
    }
    [[nodiscard]] inline auto month() const noexcept -> std::int32_t {
        return cfire_time_calendar_from_utc(unix_seconds(), offset_sec_).month;
    }
    [[nodiscard]] inline auto day() const noexcept -> std::int32_t {
        return cfire_time_calendar_from_utc(unix_seconds(), offset_sec_).day;
    }
    [[nodiscard]] inline auto hour() const noexcept -> std::int32_t {
        return cfire_time_calendar_from_utc(unix_seconds(), offset_sec_).hour;
    }
    [[nodiscard]] inline auto minute() const noexcept -> std::int32_t {
        return cfire_time_calendar_from_utc(unix_seconds(), offset_sec_).minute;
    }
    [[nodiscard]] inline auto second() const noexcept -> std::int32_t {
        return cfire_time_calendar_from_utc(unix_seconds(), offset_sec_).second;
    }
    [[nodiscard]] inline auto weekday() const noexcept -> std::int32_t {
        return cfire_time_calendar_from_utc(unix_seconds(), offset_sec_).weekday;
    }
    [[nodiscard]] inline auto day_of_year() const noexcept -> std::int32_t {
        return cfire_time_calendar_from_utc(unix_seconds(), offset_sec_).day_of_year;
    }

    [[nodiscard]] inline auto format_rfc3339() const -> std::string {
        cfire_owned_str s = cfire_time_format_rfc3339(unix_nanos(), offset_sec_, is_local_ ? 1 : 0);
        return cfire::abi::take_str(s);
    }

    [[nodiscard]] inline auto format(std::string_view pattern) const -> std::string {
        cfire_owned_str s = cfire_time_format_pattern(
            unix_nanos(), offset_sec_, is_local_ ? 1 : 0, cfire::abi::view(pattern));
        return cfire::abi::take_str(s);
    }

    friend constexpr auto operator==(const Time& a, const Time& b) noexcept -> bool { return a.tp == b.tp; }
    friend constexpr auto operator<=>(const Time& a, const Time& b) noexcept { return a.tp <=> b.tp; }
};

[[nodiscard]] inline auto now() noexcept -> Time {
    auto dur = std::chrono::duration_cast<std::chrono::system_clock::duration>(
        std::chrono::nanoseconds(cfire_time_now_ns()));
    return Time{std::chrono::system_clock::time_point{dur}, 0, false};
}

[[nodiscard]] inline auto unix(std::int64_t sec, std::int64_t nsec = 0) noexcept -> Time {
    auto dur = std::chrono::duration_cast<std::chrono::system_clock::duration>(
        std::chrono::seconds(sec) + std::chrono::nanoseconds(nsec));
    return Time{std::chrono::system_clock::time_point{dur}, 0, false};
}

[[nodiscard]] inline auto from_unix_seconds(std::int64_t sec) noexcept -> Time {
    return unix(sec, 0);
}

[[nodiscard]] inline auto from_ymd(std::int32_t year, std::int32_t month, std::int32_t day)
    -> std::expected<Time, cfire::Error>
{
    int64_t ns = 0;
    cfire_error err{};
    if (cfire_time_from_ymd(year, month, day, &ns, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    auto dur = std::chrono::duration_cast<std::chrono::system_clock::duration>(std::chrono::nanoseconds(ns));
    return Time{std::chrono::system_clock::time_point{dur}, 0, false};
}

[[nodiscard]] inline auto parse_rfc3339(std::string_view s) -> std::expected<Time, cfire::Error> {
    int64_t ns = 0;
    int32_t off = 0;
    int32_t local = 0;
    cfire_error err{};
    if (cfire_time_parse_rfc3339(cfire::abi::view(s), &ns, &off, &local, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    auto dur = std::chrono::duration_cast<std::chrono::system_clock::duration>(std::chrono::nanoseconds(ns));
    return Time{std::chrono::system_clock::time_point{dur}, off, local != 0};
}

inline void sleep(const Duration& d) {
    cfire_time_sleep_ns(d.nanos);
}

[[nodiscard]] inline auto now_ms() noexcept -> std::int64_t {
    return cfire_time_monotonic_ms();
}

[[nodiscard]] inline auto now_us() noexcept -> std::int64_t {
    return cfire_time_monotonic_us();
}

[[nodiscard]] inline auto unix_seconds() noexcept -> std::int64_t {
    return cfire_time_unix_seconds();
}

inline void sleep_ms(std::int64_t ms) {
    if (ms > 0) cfire_time_sleep_ns(ms * 1'000'000LL);
}

inline auto sleep_ctx(const cfire::sync::context::Context& ctx, std::int64_t ms) -> bool {
    if (ctx.is_cancelled()) return false;
    if (ms <= 0) return true;
    bool cancelled = ctx.wait_for(ms);
    return !cancelled;
}

} // namespace cfire::time
