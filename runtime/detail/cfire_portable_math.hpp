#pragma once
// runtime/detail/cfire_portable_math.hpp
// Bit-identical IEEE-754 float/double math across x64/arm64 Linux, macOS, and Windows:
// uses only +, -, *, / on doubles (no libm, no fused multiply-add) with precomputed
// reciprocal constants and unrolled Horner evaluation for fast, deterministic audio DSP.

#include <cstdint>
#include <cstring>

#pragma STDC FP_CONTRACT OFF

namespace cfire::pmath {

inline constexpr double kPi = 3.1415926535897932384626433832795;
inline constexpr double kLn2 = 0.6931471805599453094172321214582;
inline constexpr double kInvLn2 = 1.4426950408889634073599246810019;
inline constexpr double kLn2Hi = 0.693147180369123816490;
inline constexpr double kLn2Lo = 1.90821492927058770002e-10;
inline constexpr double kInvPiOver2 = 0.6366197723675813430755350534901;
inline constexpr double kPiOver2Hi = 1.57079632673412561417;
inline constexpr double kPiOver2Lo = 6.07710050650619224932e-11;
inline constexpr double kLog10E = 0.4342944819032518276511289189166;
inline constexpr double kSqrt2 = 1.4142135623730950488016887242097;

inline double floor_d(double x) noexcept {
    if (!(x == x)) return x;
    if (x >= 4503599627370496.0 || x <= -4503599627370496.0) return x;
    double t = static_cast<double>(static_cast<std::int64_t>(x));
    return (t > x) ? (t - 1.0) : t;
}

inline double ceil_d(double x) noexcept {
    if (!(x == x)) return x;
    if (x >= 4503599627370496.0 || x <= -4503599627370496.0) return x;
    double t = static_cast<double>(static_cast<std::int64_t>(x));
    return (t < x) ? (t + 1.0) : t;
}

inline double round_d(double x) noexcept {
    if (!(x == x)) return x;
    return (x >= 0.0) ? floor_d(x + 0.5) : ceil_d(x - 0.5);
}

inline float floor(float x) noexcept { return static_cast<float>(floor_d(static_cast<double>(x))); }
inline float ceil(float x) noexcept { return static_cast<float>(ceil_d(static_cast<double>(x))); }
inline float round(float x) noexcept { return static_cast<float>(round_d(static_cast<double>(x))); }

/// Exact 2^k for normal IEEE-754 double range (-1022..1023).
inline double exp2i(std::int64_t k) noexcept {
    std::uint64_t bits = static_cast<std::uint64_t>(k + 1023) << 52;
    double d = 0.0;
    std::memcpy(&d, &bits, sizeof(d));
    return d;
}

inline double exp_d(double x) noexcept {
    if (x != x) return x;
    if (x < -700.0) return 0.0;
    if (x > 700.0) x = 700.0;
    double k = floor_d(x * kInvLn2 + 0.5);
    double r = (x - k * kLn2Hi) - k * kLn2Lo;
    // Unrolled degree-13 Horner polynomial with precomputed reciprocals (no runtime divs).
    double s = 1.0 + r * (1.0 / 13.0);
    s = 1.0 + s * r * (1.0 / 12.0);
    s = 1.0 + s * r * (1.0 / 11.0);
    s = 1.0 + s * r * (1.0 / 10.0);
    s = 1.0 + s * r * (1.0 / 9.0);
    s = 1.0 + s * r * (1.0 / 8.0);
    s = 1.0 + s * r * (1.0 / 7.0);
    s = 1.0 + s * r * (1.0 / 6.0);
    s = 1.0 + s * r * (1.0 / 5.0);
    s = 1.0 + s * r * (1.0 / 4.0);
    s = 1.0 + s * r * (1.0 / 3.0);
    s = 1.0 + s * r * (1.0 / 2.0);
    s = 1.0 + s * r;
    return s * exp2i(static_cast<std::int64_t>(k));
}

/// Natural logarithm for positive normal doubles.
inline double log_d(double x) noexcept {
    if (!(x > 0.0)) return (x == 0.0) ? -1e308 : x;
    std::uint64_t bits = 0;
    std::memcpy(&bits, &x, sizeof(bits));
    std::int64_t e = static_cast<std::int64_t>((bits >> 52) & 0x7FFu) - 1023;
    bits = (bits & 0x000FFFFFFFFFFFFFull) | 0x3FF0000000000000ull;
    double m = 0.0;
    std::memcpy(&m, &bits, sizeof(m));
    if (m > kSqrt2) {
        m = m * 0.5;
        e = e + 1;
    }
    double s = (m - 1.0) / (m + 1.0);
    double s2 = s * s;
    double p = 1.0 / 23.0;
    p = p * s2 + (1.0 / 21.0);
    p = p * s2 + (1.0 / 19.0);
    p = p * s2 + (1.0 / 17.0);
    p = p * s2 + (1.0 / 15.0);
    p = p * s2 + (1.0 / 13.0);
    p = p * s2 + (1.0 / 11.0);
    p = p * s2 + (1.0 / 9.0);
    p = p * s2 + (1.0 / 7.0);
    p = p * s2 + (1.0 / 5.0);
    p = p * s2 + (1.0 / 3.0);
    p = p * s2 + 1.0;
    return 2.0 * s * p + static_cast<double>(e) * kLn2;
}

/// sin(x) for quarter == 0, cos(x) for quarter == 1.
inline double sin_cos_d(double x, std::int64_t quarter) noexcept {
    if (!(x > -1e9 && x < 1e9)) return 0.0;
    double k = floor_d(x * kInvPiOver2 + 0.5);
    double r = (x - k * kPiOver2Hi) - k * kPiOver2Lo;
    double r2 = r * r;
    std::int64_t q = (static_cast<std::int64_t>(k) + quarter) & 3;
    double sum = 1.0;
    if (q & 1) {
        sum = 1.0 - r2 * (1.0 / 240.0);  // 16*15
        sum = 1.0 - sum * r2 * (1.0 / 182.0); // 14*13
        sum = 1.0 - sum * r2 * (1.0 / 132.0); // 12*11
        sum = 1.0 - sum * r2 * (1.0 / 90.0);  // 10*9
        sum = 1.0 - sum * r2 * (1.0 / 56.0);  // 8*7
        sum = 1.0 - sum * r2 * (1.0 / 30.0);  // 6*5
        sum = 1.0 - sum * r2 * (1.0 / 12.0);  // 4*3
        sum = 1.0 - sum * r2 * 0.5;           // 2*1
    } else {
        sum = 1.0 - r2 * (1.0 / 272.0);       // 17*16
        sum = 1.0 - sum * r2 * (1.0 / 210.0); // 15*14
        sum = 1.0 - sum * r2 * (1.0 / 156.0); // 13*12
        sum = 1.0 - sum * r2 * (1.0 / 110.0); // 11*10
        sum = 1.0 - sum * r2 * (1.0 / 72.0);  // 9*8
        sum = 1.0 - sum * r2 * (1.0 / 42.0);  // 7*6
        sum = 1.0 - sum * r2 * (1.0 / 20.0);  // 5*4
        sum = 1.0 - sum * r2 * (1.0 / 6.0);   // 3*2
        sum = sum * r;
    }
    return (q & 2) ? -sum : sum;
}

inline double pow_d(double base, double y) noexcept {
    if (y == 0.0) return 1.0;
    if (!(base > 0.0)) return 0.0;
    return exp_d(y * log_d(base));
}

inline float sin(float x) noexcept { return static_cast<float>(sin_cos_d(static_cast<double>(x), 0)); }
inline float cos(float x) noexcept { return static_cast<float>(sin_cos_d(static_cast<double>(x), 1)); }
inline float tan(float x) noexcept {
    double dx = static_cast<double>(x);
    return static_cast<float>(sin_cos_d(dx, 0) / sin_cos_d(dx, 1));
}
inline float exp(float x) noexcept { return static_cast<float>(exp_d(static_cast<double>(x))); }

inline float tanh(float x) noexcept {
    double d = static_cast<double>(x);
    if (d != d) return x;
    if (d > -1e-4 && d < 1e-4) return x;
    if (d > 20.0) return 1.0f;
    if (d < -20.0) return -1.0f;
    double e = exp_d(2.0 * d);
    return static_cast<float>((e - 1.0) / (e + 1.0));
}

inline float pow(float base, float y) noexcept {
    if (y == 0.0f) return 1.0f;
    if (!(base > 0.0f)) return 0.0f;
    return static_cast<float>(exp_d(static_cast<double>(y) * log_d(static_cast<double>(base))));
}

inline float log10(float x) noexcept {
    if (!(x > 0.0f)) return -1e30f;
    return static_cast<float>(log_d(static_cast<double>(x)) * kLog10E);
}

inline double fmod_d(double x, double y) noexcept {
    if (y == 0.0 || !(x == x) || !(y == y)) return x;
    double q = x / y;
    double t = static_cast<double>(static_cast<std::int64_t>(q));
    return x - t * y;
}

inline float fmod(float x, float y) noexcept {
    return static_cast<float>(fmod_d(static_cast<double>(x), static_cast<double>(y)));
}

} // namespace cfire::pmath
