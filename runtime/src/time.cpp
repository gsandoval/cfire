// runtime/src/time.cpp — core:time C-ABI Implementation (libcfire_time.a)

#include "../abi/cfire_time_abi.h"
#include "../abi/cfire_abi_cpp.hpp"

#include <charconv>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <format>
#include <string>
#include <string_view>
#include <thread>

namespace {

[[nodiscard]] auto to_display_tm_impl(int64_t unix_sec, int32_t offset_sec) noexcept -> std::tm {
    std::time_t shifted = static_cast<std::time_t>(unix_sec + static_cast<int64_t>(offset_sec));
    std::tm tm_buf{};
#if defined(_WIN32)
    gmtime_s(&tm_buf, &shifted);
#else
    gmtime_r(&shifted, &tm_buf);
#endif
    return tm_buf;
}

[[nodiscard]] auto split_sec_and_sub_ns(int64_t ns) noexcept -> std::pair<int64_t, int64_t> {
    int64_t sec = ns / 1'000'000'000LL;
    int64_t sub = ns % 1'000'000'000LL;
    if (sub < 0) {
        sub += 1'000'000'000LL;
        sec -= 1;
    }
    return {sec, sub};
}

} // namespace

extern "C" {

int64_t cfire_time_now_ns(void) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

int64_t cfire_time_monotonic_ms(void) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

int64_t cfire_time_monotonic_us(void) {
    return std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

int64_t cfire_time_unix_seconds(void) {
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

void cfire_time_sleep_ns(int64_t ns) {
    if (ns > 0) {
        std::this_thread::sleep_for(std::chrono::nanoseconds(ns));
    }
}

int32_t cfire_time_local_offset_sec(int64_t unix_sec) {
    std::time_t t = static_cast<std::time_t>(unix_sec);
    std::tm lt{};
#if defined(_WIN32)
    if (::localtime_s(&lt, &t) != 0) return 0;
    std::tm as_utc = lt;
    as_utc.tm_isdst = 0;
    std::time_t local_epoch = ::_mkgmtime(&as_utc);
    return (local_epoch != static_cast<std::time_t>(-1))
        ? static_cast<int32_t>(local_epoch - t)
        : 0;
#else
    if (!::localtime_r(&t, &lt)) return 0;
    if constexpr (requires(const std::tm& m) { m.tm_gmtoff; }) {
        return static_cast<int32_t>(lt.tm_gmtoff);
    } else {
        std::tm as_utc = lt;
        as_utc.tm_isdst = 0;
        std::time_t local_epoch = ::timegm(&as_utc);
        return (local_epoch != static_cast<std::time_t>(-1))
            ? static_cast<int32_t>(local_epoch - t)
            : 0;
    }
#endif
}

cfire_time_calendar cfire_time_calendar_from_utc(int64_t unix_sec, int32_t offset_sec) {
    std::tm tm_buf = to_display_tm_impl(unix_sec, offset_sec);
    cfire_time_calendar out{};
    out.year = tm_buf.tm_year + 1900;
    out.month = tm_buf.tm_mon + 1;
    out.day = tm_buf.tm_mday;
    out.hour = tm_buf.tm_hour;
    out.minute = tm_buf.tm_min;
    out.second = tm_buf.tm_sec;
    out.weekday = tm_buf.tm_wday;
    out.day_of_year = tm_buf.tm_yday + 1;
    return out;
}

cfire_status_t cfire_time_from_ymd(int32_t year, int32_t month, int32_t day, int64_t* out_ns, cfire_error* out_err) {
    if (!out_ns) return 1;
    *out_ns = 0;
    if (month < 1 || month > 12 || day < 1 || day > 31) {
        if (out_err) {
            std::string msg = std::format("invalid calendar date {:04d}-{:02d}-{:02d}", year, month, day);
            *out_err = cfire_error_make(1, cfire::abi::view(msg));
        }
        return 1;
    }
    const bool is_leap = (year % 4 == 0) && ((year % 100 != 0) || (year % 400 == 0));
    static constexpr int kDaysInMonth[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const int max_day = kDaysInMonth[month - 1] + ((month == 2 && is_leap) ? 1 : 0);
    if (day > max_day) {
        if (out_err) {
            std::string msg = std::format("calendar day out of range for {:04d}-{:02d}-{:02d}", year, month, day);
            *out_err = cfire_error_make(1, cfire::abi::view(msg));
        }
        return 1;
    }
    std::tm tm_buf{};
    tm_buf.tm_year = year - 1900;
    tm_buf.tm_mon = month - 1;
    tm_buf.tm_mday = day;
    tm_buf.tm_isdst = 0;
#if defined(_WIN32)
    std::time_t tt = ::_mkgmtime(&tm_buf);
#else
    std::time_t tt = ::timegm(&tm_buf);
#endif
    if (tt == static_cast<std::time_t>(-1)) {
        if (out_err) {
            std::string msg = std::format("calendar date out of range for timegm: {:04d}-{:02d}-{:02d}", year, month, day);
            *out_err = cfire_error_make(1, cfire::abi::view(msg));
        }
        return 1;
    }
    *out_ns = static_cast<int64_t>(tt) * 1'000'000'000LL;
    return CFIRE_OK;
}

cfire_status_t cfire_time_parse_rfc3339(
    cfire_str_view sv_in,
    int64_t* out_ns,
    int32_t* out_offset_sec,
    int32_t* out_is_local,
    cfire_error* out_err
) {
    if (!out_ns || !out_offset_sec || !out_is_local) return 1;
    *out_ns = 0;
    *out_offset_sec = 0;
    *out_is_local = 0;

    std::string_view s = cfire::abi::to_sv(sv_in);
    if (s.size() < 20) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"invalid RFC 3339 timestamp length", 33});
        return 1;
    }
    if (s[4] != '-' || s[7] != '-' || (s[10] != 'T' && s[10] != 't') || s[13] != ':' || s[16] != ':') {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"invalid RFC 3339 timestamp delimiter", 36});
        return 1;
    }
    auto parse_int = [](std::string_view sv, int& out) -> bool {
        if (sv.empty()) return false;
        for (char c : sv) {
            if (c < '0' || c > '9') return false;
        }
        auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), out);
        return ec == std::errc{} && ptr == sv.data() + sv.size();
    };
    int year = 0, mon = 0, mday = 0, hour = 0, min = 0, sec = 0;
    if (!parse_int(s.substr(0, 4), year) ||
        !parse_int(s.substr(5, 2), mon) ||
        !parse_int(s.substr(8, 2), mday) ||
        !parse_int(s.substr(11, 2), hour) ||
        !parse_int(s.substr(14, 2), min) ||
        !parse_int(s.substr(17, 2), sec)) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"failed to parse RFC 3339 numeric components", 43});
        return 1;
    }
    if (mon < 1 || mon > 12 || mday < 1 || mday > 31 || hour < 0 || hour > 23 || min < 0 || min > 59 || sec < 0 || sec > 60) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"RFC 3339 calendar component out of range", 40});
        return 1;
    }
    std::size_t pos = 19;
    std::int64_t nsec = 0;
    if (pos < s.size() && s[pos] == '.') {
        ++pos;
        std::size_t frac_digits = 0;
        std::int64_t scale = 100'000'000LL;
        while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') {
            if (scale >= 1) {
                nsec += static_cast<std::int64_t>(s[pos] - '0') * scale;
                scale /= 10;
            }
            ++frac_digits;
            ++pos;
        }
        if (frac_digits == 0) {
            if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"invalid fractional seconds in RFC 3339 timestamp", 48});
            return 1;
        }
    }
    if (pos >= s.size()) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"missing timezone offset in RFC 3339 timestamp", 45});
        return 1;
    }
    std::int32_t offset_sec = 0;
    bool is_local = false;
    if (s[pos] == 'Z' || s[pos] == 'z') {
        if (pos + 1 != s.size()) {
            if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"unexpected trailing characters in RFC 3339 timestamp", 52});
            return 1;
        }
    } else if (s[pos] == '+' || s[pos] == '-') {
        int sign = (s[pos] == '-') ? -1 : 1;
        ++pos;
        std::string_view off_sv = s.substr(pos);
        int oh = 0, om = 0;
        if (off_sv.size() == 5 && off_sv[2] == ':') {
            if (!parse_int(off_sv.substr(0, 2), oh) || !parse_int(off_sv.substr(3, 2), om)) {
                if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"invalid RFC 3339 timezone offset", 32});
                return 1;
            }
        } else if (off_sv.size() == 4) {
            if (!parse_int(off_sv.substr(0, 2), oh) || !parse_int(off_sv.substr(2, 2), om)) {
                if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"invalid RFC 3339 timezone offset", 32});
                return 1;
            }
        } else {
            if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"invalid RFC 3339 timezone offset", 32});
            return 1;
        }
        if (oh < 0 || oh > 23 || om < 0 || om > 59) {
            if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"RFC 3339 timezone offset out of range", 37});
            return 1;
        }
        offset_sec = sign * (oh * 3600 + om * 60);
        is_local = true;
    } else {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"invalid timezone designator in RFC 3339 timestamp", 49});
        return 1;
    }

    std::tm tm_buf{};
    tm_buf.tm_year = year - 1900;
    tm_buf.tm_mon = mon - 1;
    tm_buf.tm_mday = mday;
    tm_buf.tm_hour = hour;
    tm_buf.tm_min = min;
    tm_buf.tm_sec = sec;
    tm_buf.tm_isdst = 0;

#if defined(_WIN32)
    std::time_t tt = ::_mkgmtime(&tm_buf);
#else
    std::time_t tt = ::timegm(&tm_buf);
#endif
    if (tt == static_cast<std::time_t>(-1)) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"invalid calendar date in RFC 3339 timestamp", 43});
        return 1;
    }
    const int64_t adj_sec = static_cast<int64_t>(tt) - static_cast<int64_t>(offset_sec);
    *out_ns = adj_sec * 1'000'000'000LL + nsec;
    *out_offset_sec = offset_sec;
    *out_is_local = is_local ? 1 : 0;
    return CFIRE_OK;
}

cfire_owned_str cfire_time_format_rfc3339(int64_t ns, int32_t offset_sec, int32_t is_local) {
    auto [unix_sec, sub_ns] = split_sec_and_sub_ns(ns);
    (void)sub_ns;
    std::tm tm_buf = to_display_tm_impl(unix_sec, offset_sec);
    std::string s;
    if (!is_local && offset_sec == 0) {
        s = std::format("{:04d}-{:02d}-{:02d}T{:02d}:{:02d}:{:02d}Z",
            tm_buf.tm_year + 1900, tm_buf.tm_mon + 1, tm_buf.tm_mday,
            tm_buf.tm_hour, tm_buf.tm_min, tm_buf.tm_sec);
    } else {
        char sign = offset_sec < 0 ? '-' : '+';
        int32_t abs_off = offset_sec < 0 ? -offset_sec : offset_sec;
        int oh = abs_off / 3600;
        int om = (abs_off % 3600) / 60;
        s = std::format("{:04d}-{:02d}-{:02d}T{:02d}:{:02d}:{:02d}{}{:02d}:{:02d}",
            tm_buf.tm_year + 1900, tm_buf.tm_mon + 1, tm_buf.tm_mday,
            tm_buf.tm_hour, tm_buf.tm_min, tm_buf.tm_sec, sign, oh, om);
    }
    return cfire_owned_str_copy(s.data(), s.size());
}

cfire_owned_str cfire_time_format_pattern(int64_t ns, int32_t offset_sec, int32_t is_local, cfire_str_view pattern_sv) {
    static constexpr const char* kWdayShort[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static constexpr const char* kWdayFull[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    static constexpr const char* kMonShort[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    static constexpr const char* kMonFull[12] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};

    auto [unix_sec, sub_ns] = split_sec_and_sub_ns(ns);
    const std::tm tm_buf = to_display_tm_impl(unix_sec, offset_sec);
    const int yr = tm_buf.tm_year + 1900;
    const int mon = tm_buf.tm_mon + 1;
    const int mday = tm_buf.tm_mday;
    const int hr = tm_buf.tm_hour;
    const int min = tm_buf.tm_min;
    const int sec = tm_buf.tm_sec;
    const int wday = (tm_buf.tm_wday >= 0 && tm_buf.tm_wday < 7) ? tm_buf.tm_wday : 0;
    const int mon_idx = (tm_buf.tm_mon >= 0 && tm_buf.tm_mon < 12) ? tm_buf.tm_mon : 0;
    const char sign = offset_sec < 0 ? '-' : '+';
    const int32_t abs_off = offset_sec < 0 ? -offset_sec : offset_sec;
    const int oh = abs_off / 3600;
    const int om = (abs_off % 3600) / 60;

    std::string_view pattern = cfire::abi::to_sv(pattern_sv);
    std::string out;
    out.reserve(pattern.size() + 16);
    for (std::size_t i = 0; i < pattern.size(); ++i) {
        if (pattern[i] != '%') {
            out.push_back(pattern[i]);
            continue;
        }
        if (i + 1 >= pattern.size()) {
            out.push_back('%');
            break;
        }
        char spec = pattern[++i];
        if (spec == ':' && i + 1 < pattern.size() && pattern[i + 1] == 'z') {
            ++i;
            out += std::format("{}{:02d}:{:02d}", sign, oh, om);
            continue;
        }
        switch (spec) {
            case '%': out.push_back('%'); break;
            case 'Y': out += std::format("{:04d}", yr); break;
            case 'y': out += std::format("{:02d}", ((yr % 100) + 100) % 100); break;
            case 'm': out += std::format("{:02d}", mon); break;
            case 'd': out += std::format("{:02d}", mday); break;
            case 'e': out += std::format("{:2d}", mday); break;
            case 'H': out += std::format("{:02d}", hr); break;
            case 'I': out += std::format("{:02d}", (hr % 12 == 0) ? 12 : (hr % 12)); break;
            case 'p': out += (hr >= 12 ? "PM" : "AM"); break;
            case 'M': out += std::format("{:02d}", min); break;
            case 'S': out += std::format("{:02d}", sec); break;
            case 'f': out += std::format("{:06d}", static_cast<int>(sub_ns / 1000)); break;
            case 'L': out += std::format("{:03d}", static_cast<int>(sub_ns / 1'000'000)); break;
            case 'z': out += std::format("{}{:02d}{:02d}", sign, oh, om); break;
            case 'Z':
                if (!is_local && offset_sec == 0) out += "UTC";
                else out += std::format("{}{:02d}:{:02d}", sign, oh, om);
                break;
            case 'F': out += std::format("{:04d}-{:02d}-{:02d}", yr, mon, mday); break;
            case 'T': out += std::format("{:02d}:{:02d}:{:02d}", hr, min, sec); break;
            case 'R': out += std::format("{:02d}:{:02d}", hr, min); break;
            case 'a': out += kWdayShort[wday]; break;
            case 'A': out += kWdayFull[wday]; break;
            case 'b':
            case 'h': out += kMonShort[mon_idx]; break;
            case 'B': out += kMonFull[mon_idx]; break;
            default:
                out.push_back('%');
                out.push_back(spec);
                break;
        }
    }
    return cfire_owned_str_copy(out.data(), out.size());
}

} // extern "C"
