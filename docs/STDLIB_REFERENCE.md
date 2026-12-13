# `cfire` Standard Library (`core:*`) & Diagnostics Reference

> Auto-generated from the compiler's single-source-of-truth catalog via `./cfire doc`.

## 1. Builtin Types & Built-In `core:*` Standard Library Modules

### `builtin` (`builtin`) — Builtin Types: Methods, Associated Items & make

- **Auto-Link Flags:** `(always available)`
- **Overview:** Operations on values of builtin types are methods on the value: `s.trim()`, `xs.sort()`, `m.keys()`, `x.abs()`, `f.sqrt()`. Searches return `T?`, never `-1`. Limits and parsing belong to the type: `i32.MAX`, `f64.NAN`, `i32.parse(s) -> i32!`. Bridge wrappers explicitly via `opt.or_error(msg[, code]) -> T!` and `res.ignore_error() -> T?`. `make` is the one construction builtin, and the type decides where memory lives: `make(T, args)` is a value, `make(own[T], args)` / `make(shared[T], args)` are heap-owned, and `make([]T, len[, cap])` is a slice. In the table, `Self` is the receiver type, `T` the element type and `K`/`V` the map key/value types.

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn (x: i64) abs() -> Self` | `cfire::bm::abs(x, ...)` | Absolute value. Integer `MIN.abs()` panics; use `checked_abs` or `wrapping_abs`. Guarantees: O(1). Panics on signed integer `MIN`; use `checked_abs()` or `wrapping_abs()` when `MIN` is possible. | `d := (a - b).abs()` |
| `fn (x: i64) min(other: Self) -> Self` | `cfire::bm::min(x, ...)` | Smaller of the two values (for floats, a NaN operand yields the other operand). Guarantees: O(1). Never panics; follows IEEE 754 `fmin` semantics for floats (returns the non-NaN operand if one is NaN). | `lo := a.min(b)` |
| `fn (x: i64) max(other: Self) -> Self` | `cfire::bm::max(x, ...)` | Larger of the two values (for floats, a NaN operand yields the other operand). Guarantees: O(1). Never panics; follows IEEE 754 `fmax` semantics for floats (returns the non-NaN operand if one is NaN). | `hi := a.max(b)` |
| `fn (x: i64) clamp(lo: Self, hi: Self) -> Self` | `cfire::bm::clamp(x, ...)` | Restricts the value to `lo..=hi`; panics when `lo > hi` (or either bound is NaN). Guarantees: O(1). Panics if `lo > hi` or either float bound is NaN; propagates NaN input on floats. | `v := x.clamp(0, 255)` |
| `fn (x: i64) signum() -> Self` | `cfire::bm::signum(x, ...)` | `-1`, `0` or `1` (floats: `-1.0`, `±0.0`, `1.0`, NaN for NaN). Guarantees: O(1). Never panics; returns `0` or `1` for unsigned integers and preserves NaN for floats. | `s := delta.signum()` |
| `fn (x: i64) pow(exp: Self) -> Self` | `cfire::bm::pow(x, ...)` | Integer power (a negative exponent or overflow panics) or float power. Guarantees: O(log exp) via binary exponentiation for integers. Panics on negative integer exponent or integer overflow; floats follow `std::pow`. | `kb := base.pow(10)` |
| `fn (x: i64) count_ones() -> u32` | `cfire::bm::count_ones(x, ...)` | Number of set bits. Guarantees: O(1) constant time; treats two's-complement bit pattern as unsigned and never panics. | `bits := mask.count_ones()` |
| `fn (x: i64) leading_zeros() -> u32` | `cfire::bm::leading_zeros(x, ...)` | Number of leading zero bits. Guarantees: O(1); returns bit width for `0` and never panics. | `lz := x.leading_zeros()` |
| `fn (x: i64) trailing_zeros() -> u32` | `cfire::bm::trailing_zeros(x, ...)` | Number of trailing zero bits. Guarantees: O(1); returns bit width for `0` and never panics. | `tz := x.trailing_zeros()` |
| `fn (x: i64) is_power_of_two() -> bool` | `cfire::bm::is_power_of_two(x, ...)` | `true` for 1, 2, 4, …; `false` for zero and negatives. Guarantees: O(1); returns `false` for `0` and all negative signed integers, never panics. | `ok := n.is_power_of_two()` |
| `fn (x: i64) div_euclid(rhs: Self) -> Self` | `cfire::bm::div_euclid(x, ...)` | Euclidean division (the remainder is never negative); panics on division by zero or overflow. Guarantees: O(1). Panics on division by zero or signed `MIN.div_euclid(-1)`; matches `a == q * b + r` with `0 <= r < |b|`. | `q := a.div_euclid(b)` |
| `fn (x: i64) rem_euclid(rhs: Self) -> Self` | `cfire::bm::rem_euclid(x, ...)` | Euclidean remainder, always `>= 0`; integer division by zero panics. Guarantees: O(1). Result is always in `0..|rhs|`; panics on integer division by zero or signed `MIN.rem_euclid(-1)`. | `i := idx.rem_euclid(len)` |
| `fn (x: i64) checked_add(rhs: Self) -> Self?` | `cfire::bm::checked_add(x, ...)` | `none` on overflow. Guarantees: O(1). Total: returns `none` instead of wrapping or panicking on overflow. | `s := a.checked_add(b) or 0` |
| `fn (x: i64) checked_sub(rhs: Self) -> Self?` | `cfire::bm::checked_sub(x, ...)` | `none` on overflow. Guarantees: O(1). Total: returns `none` on signed/unsigned underflow or overflow. | `s := a.checked_sub(b) or 0` |
| `fn (x: i64) checked_mul(rhs: Self) -> Self?` | `cfire::bm::checked_mul(x, ...)` | `none` on overflow. Guarantees: O(1). Total: returns `none` instead of wrapping or panicking on overflow. | `p := a.checked_mul(b) or 0` |
| `fn (x: i64) checked_div(rhs: Self) -> Self?` | `cfire::bm::checked_div(x, ...)` | `none` on division by zero or overflow (`MIN / -1`). Guarantees: O(1). Total: returns `none` on zero divisor or signed `MIN / -1`, never panics. | `q := a.checked_div(b) or 0` |
| `fn (x: i64) checked_neg() -> Self?` | `cfire::bm::checked_neg(x, ...)` | `none` on overflow (`MIN`, or any non-zero unsigned value). Guarantees: O(1). Total: returns `none` for signed `MIN` or non-zero unsigned values. | `n := a.checked_neg() or 0` |
| `fn (x: i64) checked_abs() -> Self?` | `cfire::bm::checked_abs(x, ...)` | `none` for `MIN`. Guarantees: O(1). Total: returns `none` for signed `MIN`; never panics. | `d := a.checked_abs() or 0` |
| `fn (x: i64) wrapping_add(rhs: Self) -> Self` | `cfire::bm::wrapping_add(x, ...)` | Two's-complement wrapping addition. Guarantees: O(1). Modular `2^BITS` arithmetic; well-defined for signed and unsigned without overflow traps. | `h := h.wrapping_add(c)` |
| `fn (x: i64) wrapping_sub(rhs: Self) -> Self` | `cfire::bm::wrapping_sub(x, ...)` | Two's-complement wrapping subtraction. Guarantees: O(1). Modular `2^BITS` arithmetic; well-defined without UB or traps. | `d := a.wrapping_sub(b)` |
| `fn (x: i64) wrapping_mul(rhs: Self) -> Self` | `cfire::bm::wrapping_mul(x, ...)` | Two's-complement wrapping multiplication. Guarantees: O(1). Modular `2^BITS` arithmetic; well-defined without UB or traps. | `h := h.wrapping_mul(16777619)` |
| `fn (x: i64) wrapping_div(rhs: Self) -> Self` | `cfire::bm::wrapping_div(x, ...)` | Wrapping division (`MIN / -1 == MIN`); division by zero panics. Guarantees: O(1). Wraps signed `MIN / -1` to `MIN`; still panics if `rhs == 0`. | `q := a.wrapping_div(b)` |
| `fn (x: i64) wrapping_neg() -> Self` | `cfire::bm::wrapping_neg(x, ...)` | Two's-complement wrapping negation. Guarantees: O(1). Modular `2^BITS` negation (`MIN` wraps to `MIN`); never panics. | `n := a.wrapping_neg()` |
| `fn (x: i64) wrapping_abs() -> Self` | `cfire::bm::wrapping_abs(x, ...)` | Absolute value, wrapping for `MIN`. Guarantees: O(1). Returns `MIN` unchanged on signed minimum; never panics. | `d := a.wrapping_abs()` |
| `fn (x: i64) saturating_add(rhs: Self) -> Self` | `cfire::bm::saturating_add(x, ...)` | Addition clamped to `MIN..=MAX`. Guarantees: O(1). Clamps to type bounds on overflow/underflow; never wraps or panics. | `s := a.saturating_add(b)` |
| `fn (x: i64) saturating_sub(rhs: Self) -> Self` | `cfire::bm::saturating_sub(x, ...)` | Subtraction clamped to `MIN..=MAX`. Guarantees: O(1). Clamps to type bounds on overflow/underflow; never wraps or panics. | `s := a.saturating_sub(b)` |
| `fn (x: i64) saturating_mul(rhs: Self) -> Self` | `cfire::bm::saturating_mul(x, ...)` | Multiplication clamped to `MIN..=MAX`. Guarantees: O(1). Clamps to `MIN` or `MAX` on overflow; never wraps or panics. | `p := a.saturating_mul(b)` |
| `fn (x: i64) saturating_div(rhs: Self) -> Self` | `cfire::bm::saturating_div(x, ...)` | Division clamped to `MIN..=MAX` (`MIN / -1 == MAX`); division by zero panics. Guarantees: O(1). Clamps `MIN / -1` to `MAX`; panics if `rhs == 0`. | `q := a.saturating_div(b)` |
| `fn (x: i64) saturating_neg() -> Self` | `cfire::bm::saturating_neg(x, ...)` | Negation clamped to `MIN..=MAX`. Guarantees: O(1). Clamps signed `MIN` negation to `MAX`; never panics. | `n := a.saturating_neg()` |
| `fn (x: i64) wrapping_shl(bits: u32) -> Self` | `(dedicated lowering)` | Left shift with the count taken modulo the bit width. Guarantees: O(1). Masks shift count modulo bit width; never triggers shift UB or panics. | `x := x.wrapping_shl(n)` |
| `fn (x: i64) wrapping_shr(bits: u32) -> Self` | `(dedicated lowering)` | Right shift with the count taken modulo the bit width. Guarantees: O(1). Masks shift count modulo bit width; arithmetic shift on signed types, logical on unsigned. | `x := x.wrapping_shr(n)` |
| `fn (x: i64) checked_shl(bits: u32) -> Self?` | `(dedicated lowering)` | `none` when the count is `>=` the bit width. Guarantees: O(1). Total: returns `none` if shift count `>= BITS`. | `x := v.checked_shl(n) or 0` |
| `fn (x: i64) checked_shr(bits: u32) -> Self?` | `(dedicated lowering)` | `none` when the count is `>=` the bit width. Guarantees: O(1). Total: returns `none` if shift count `>= BITS`. | `x := v.checked_shr(n) or 0` |
| `fn (x: i64) wrapping_as()` | `(dedicated lowering)` | Conversion to `T` that wraps on overflow: `x.wrapping_as[u8]()`. Guarantees: O(1). Explicit two's-complement truncation/extension to `T`; never panics. | `b := x.wrapping_as[u8]()` |
| `fn (x: i64) saturating_as()` | `(dedicated lowering)` | Conversion to `T` that clamps on overflow: `x.saturating_as[u8]()`. Guarantees: O(1). Clamps out-of-range values to `T.MIN..=T.MAX` (`0` for float NaN); never panics. | `b := x.saturating_as[u8]()` |
| `fn (x: i64) try_as()` | `(dedicated lowering)` | Conversion to `T?`, `none` when the value does not fit: `x.try_as[u8]()`. Guarantees: O(1). Lossless/range-checked conversion: returns `none` on sign/range overflow or non-finite floats. | `b := x.try_as[u8]() or 0` |
| `fn (f: f64) abs() -> Self` | `cfire::bm::abs(f, ...)` | Absolute value. Integer `MIN.abs()` panics; use `checked_abs` or `wrapping_abs`. Guarantees: O(1). Panics on signed integer `MIN`; use `checked_abs()` or `wrapping_abs()` when `MIN` is possible. | `d := (a - b).abs()` |
| `fn (f: f64) min(other: Self) -> Self` | `cfire::bm::min(f, ...)` | Smaller of the two values (for floats, a NaN operand yields the other operand). Guarantees: O(1). Never panics; follows IEEE 754 `fmin` semantics for floats (returns the non-NaN operand if one is NaN). | `lo := a.min(b)` |
| `fn (f: f64) max(other: Self) -> Self` | `cfire::bm::max(f, ...)` | Larger of the two values (for floats, a NaN operand yields the other operand). Guarantees: O(1). Never panics; follows IEEE 754 `fmax` semantics for floats (returns the non-NaN operand if one is NaN). | `hi := a.max(b)` |
| `fn (f: f64) clamp(lo: Self, hi: Self) -> Self` | `cfire::bm::clamp(f, ...)` | Restricts the value to `lo..=hi`; panics when `lo > hi` (or either bound is NaN). Guarantees: O(1). Panics if `lo > hi` or either float bound is NaN; propagates NaN input on floats. | `v := x.clamp(0, 255)` |
| `fn (f: f64) signum() -> Self` | `cfire::bm::signum(f, ...)` | `-1`, `0` or `1` (floats: `-1.0`, `±0.0`, `1.0`, NaN for NaN). Guarantees: O(1). Never panics; returns `0` or `1` for unsigned integers and preserves NaN for floats. | `s := delta.signum()` |
| `fn (f: f64) pow(exp: Self) -> Self` | `cfire::bm::pow(f, ...)` | Integer power (a negative exponent or overflow panics) or float power. Guarantees: O(log exp) via binary exponentiation for integers. Panics on negative integer exponent or integer overflow; floats follow `std::pow`. | `kb := base.pow(10)` |
| `fn (f: f64) rem_euclid(rhs: Self) -> Self` | `cfire::bm::rem_euclid(f, ...)` | Euclidean remainder, always `>= 0`; integer division by zero panics. Guarantees: O(1). Result is always in `0..|rhs|`; panics on integer division by zero or signed `MIN.rem_euclid(-1)`. | `i := idx.rem_euclid(len)` |
| `fn (f: f64) wrapping_as()` | `(dedicated lowering)` | Conversion to `T` that wraps on overflow: `x.wrapping_as[u8]()`. Guarantees: O(1). Explicit two's-complement truncation/extension to `T`; never panics. | `b := x.wrapping_as[u8]()` |
| `fn (f: f64) saturating_as()` | `(dedicated lowering)` | Conversion to `T` that clamps on overflow: `x.saturating_as[u8]()`. Guarantees: O(1). Clamps out-of-range values to `T.MIN..=T.MAX` (`0` for float NaN); never panics. | `b := x.saturating_as[u8]()` |
| `fn (f: f64) try_as()` | `(dedicated lowering)` | Conversion to `T?`, `none` when the value does not fit: `x.try_as[u8]()`. Guarantees: O(1). Lossless/range-checked conversion: returns `none` on sign/range overflow or non-finite floats. | `b := x.try_as[u8]() or 0` |
| `fn (f: f64) floor() -> Self` | `cfire::bm::floor(f, ...)` | Largest integer value `<=` x. Guarantees: O(1). Preserves NaN and infinities (`±inf`). | `f := x.floor()` |
| `fn (f: f64) ceil() -> Self` | `cfire::bm::ceil(f, ...)` | Smallest integer value `>=` x. Guarantees: O(1). Preserves NaN and infinities (`±inf`). | `c := x.ceil()` |
| `fn (f: f64) round() -> Self` | `cfire::bm::round(f, ...)` | Nearest integer value, halfway cases away from zero. Guarantees: O(1). Ties round away from zero (`0.5 -> 1.0`, `-0.5 -> -1.0`); preserves NaN/infinities. | `r := x.round()` |
| `fn (f: f64) trunc() -> Self` | `cfire::bm::trunc(f, ...)` | Integer part, rounding toward zero. Guarantees: O(1). Preserves sign of zero and NaN/infinities. | `t := x.trunc()` |
| `fn (f: f64) fract() -> Self` | `cfire::bm::fract(f, ...)` | Fractional part, `x - x.trunc()`. Guarantees: O(1). Preserves sign (`(-1.25).fract() == -0.25`); NaN for `±inf` or NaN. | `f := x.fract()` |
| `fn (f: f64) sqrt() -> Self` | `cfire::bm::sqrt(f, ...)` | Square root (NaN for negative input). Guarantees: O(1) hardware sqrt where supported; returns NaN for `x < 0.0` (never traps). | `d := (dx * dx + dy * dy).sqrt()` |
| `fn (f: f64) cbrt() -> Self` | `cfire::bm::cbrt(f, ...)` | Cube root. Guarantees: O(1). Exact sign-preserving real cube root for negative inputs. | `c := v.cbrt()` |
| `fn (f: f64) powi(exp: i32) -> Self` | `cfire::bm::powi(f, ...)` | Raises to an integer power. Guarantees: O(log |exp|). Accepts negative, zero, and positive `i32` exponents; never panics. | `a := r.powi(2)` |
| `fn (f: f64) exp() -> Self` | `cfire::bm::exp(f, ...)` | `e` raised to x. Guarantees: O(1). Overflows to `+inf` for large inputs; never panics. | `y := x.exp()` |
| `fn (f: f64) ln() -> Self` | `cfire::bm::ln(f, ...)` | Natural logarithm. Guarantees: O(1). Returns `-inf` for `0.0` and NaN for `x < 0.0`. | `y := x.ln()` |
| `fn (f: f64) log2() -> Self` | `cfire::bm::log2(f, ...)` | Base-2 logarithm. Guarantees: O(1). Returns `-inf` for `0.0` and NaN for `x < 0.0`. | `bits := n.log2()` |
| `fn (f: f64) log10() -> Self` | `cfire::bm::log10(f, ...)` | Base-10 logarithm. Guarantees: O(1). Returns `-inf` for `0.0` and NaN for `x < 0.0`. | `db := 20.0 * a.log10()` |
| `fn (f: f64) sin() -> Self` | `cfire::bm::sin(f, ...)` | Sine (radians). Guarantees: O(1). Input is in radians; returns NaN for NaN or `±inf`. | `y := t.sin()` |
| `fn (f: f64) cos() -> Self` | `cfire::bm::cos(f, ...)` | Cosine (radians). Guarantees: O(1). Input is in radians; returns NaN for NaN or `±inf`. | `x := t.cos()` |
| `fn (f: f64) tan() -> Self` | `cfire::bm::tan(f, ...)` | Tangent (radians). Guarantees: O(1). Input is in radians; returns NaN for NaN or `±inf`. | `m := t.tan()` |
| `fn (f: f64) asin() -> Self` | `cfire::bm::asin(f, ...)` | Arcsine, in radians. Guarantees: O(1). Returns result in `[-pi/2, pi/2]`, or NaN when `|x| > 1.0`. | `a := y.asin()` |
| `fn (f: f64) acos() -> Self` | `cfire::bm::acos(f, ...)` | Arccosine, in radians. Guarantees: O(1). Returns result in `[0, pi]`, or NaN when `|x| > 1.0`. | `a := x.acos()` |
| `fn (f: f64) atan() -> Self` | `cfire::bm::atan(f, ...)` | Arctangent, in radians (see `math.atan2` for two inputs). Guarantees: O(1). Returns result in `[-pi/2, pi/2]` for any non-NaN input. | `a := m.atan()` |
| `fn (f: f64) sinh() -> Self` | `cfire::bm::sinh(f, ...)` | Hyperbolic sine. Guarantees: O(1). May overflow to `±inf` for large `|x|`; preserves NaN. | `y := x.sinh()` |
| `fn (f: f64) cosh() -> Self` | `cfire::bm::cosh(f, ...)` | Hyperbolic cosine. Guarantees: O(1). Always `>= 1.0` for finite inputs; overflows to `+inf` for large `|x|`. | `y := x.cosh()` |
| `fn (f: f64) tanh() -> Self` | `cfire::bm::tanh(f, ...)` | Hyperbolic tangent. Guarantees: O(1). Bounded in `[-1.0, 1.0]` for all non-NaN inputs (`±inf` yields `±1.0`). | `y := x.tanh()` |
| `fn (f: f64) to_degrees() -> Self` | `cfire::bm::to_degrees(f, ...)` | Converts radians to degrees. Guarantees: O(1) multiplication by `180 / pi`; does not normalize range. | `deg := rad.to_degrees()` |
| `fn (f: f64) to_radians() -> Self` | `cfire::bm::to_radians(f, ...)` | Converts degrees to radians. Guarantees: O(1) multiplication by `pi / 180`; does not normalize range. | `rad := deg.to_radians()` |
| `fn (f: f64) is_nan() -> bool` | `cfire::bm::is_nan(f, ...)` | `true` for NaN. Guarantees: O(1). Safe IEEE 754 predicate; use instead of `x != x`. | `if x.is_nan() { return }` |
| `fn (f: f64) is_inf() -> bool` | `cfire::bm::is_inf(f, ...)` | `true` for `+inf` or `-inf`. Guarantees: O(1). Returns `false` for NaN and finite numbers. | `if x.is_inf() { return }` |
| `fn (f: f64) is_finite() -> bool` | `cfire::bm::is_finite(f, ...)` | `true` unless NaN or infinite. Guarantees: O(1). True iff neither NaN nor `±inf` (zero and subnormals are finite). | `ok := x.is_finite()` |
| `fn (ch: char) is_ascii() -> bool` | `cfire::bm::is_ascii(ch, ...)` | `true` when the code point is `<= 0x7F`. Guarantees: O(1); checks `u32 <= 0x7F` with no locale dependence. | `if ch.is_ascii() { ... }` |
| `fn (ch: char) is_whitespace() -> bool` | `cfire::bm::is_whitespace(ch, ...)` | `true` for ASCII or Unicode space whitespace. Guarantees: O(1); matches ASCII whitespace plus Unicode space separators (`U+0085`, `U+00A0`, `U+2000..=U+200A`, `U+2028`, `U+2029`, `U+202F`, `U+205F`, `U+3000`). | `if ch.is_whitespace() { continue }` |
| `fn (ch: char) is_alphabetic() -> bool` | `cfire::bm::is_alphabetic(ch, ...)` | `true` for ASCII alphabetic letters (`a-z`, `A-Z`). Guarantees: O(1); ASCII-only (`A-Z`, `a-z`), locale-independent. | `if ch.is_alphabetic() { ... }` |
| `fn (ch: char) is_digit() -> bool` | `cfire::bm::is_digit(ch, ...)` | `true` for ASCII decimal digits (`0-9`). Guarantees: O(1); ASCII decimal digits `'0'..='9'` only, locale-independent. | `if ch.is_digit() { ... }` |
| `fn (ch: char) is_alphanumeric() -> bool` | `cfire::bm::is_alphanumeric(ch, ...)` | `true` for ASCII letters or digits. Guarantees: O(1); equivalent to `ch.is_alphabetic() || ch.is_digit()` (ASCII-only). | `if ch.is_alphanumeric() { ... }` |
| `fn (ch: char) len_utf8() -> i64` | `cfire::bm::len_utf8(ch, ...)` | Number of bytes needed to encode this character in UTF-8 (1..=4). Guarantees: O(1); always returns `1..=4` (values above `U+10FFFF` yield `4`). | `n := ch.len_utf8()` |
| `fn (ch: char) to_lower() -> char` | `cfire::bm::to_lower(ch, ...)` | ASCII lower-case character. Guarantees: O(1); folds `'A'..='Z'` to `'a'..='z'` and leaves all other code points unchanged. | `lo := ch.to_lower()` |
| `fn (ch: char) to_upper() -> char` | `cfire::bm::to_upper(ch, ...)` | ASCII upper-case character. Guarantees: O(1); folds `'a'..='z'` to `'A'..='Z'` and leaves all other code points unchanged. | `hi := ch.to_upper()` |
| `fn (s: str) length() -> i64` | `(dedicated lowering)` | Number of elements (Unicode code points for `str`). Guarantees: O(n) UTF-8 scalar scan on `str` (use `.bytes().length()` for O(1) byte length); O(1) element count on slices, arrays, and maps. | `n := xs.length()` |
| `fn (s: str) is_empty() -> bool` | `(dedicated lowering)` | `true` when `length() == 0`. Guarantees: O(1) constant-time emptiness check with no allocation. | `if s.is_empty() { return }` |
| `fn (s: str) contains(sub: str|char) -> bool` | `cfire::bm::contains(s, ...)` | `true` if the substring or character occurs. Guarantees: O(n * m) worst-case byte search (`m = 1..4` for `char`). Empty substring `""` always returns `true`. | `if path.contains("..") { return }` |
| `fn (s: str) starts_with(prefix: str) -> bool` | `cfire::bm::starts_with(s, ...)` | `true` if `s` begins with `prefix`. Guarantees: O(prefix.bytes().length()). Empty prefix `""` always returns `true`. | `if line.starts_with("#") { continue }` |
| `fn (s: str) ends_with(suffix: str) -> bool` | `cfire::bm::ends_with(s, ...)` | `true` if `s` ends with `suffix`. Guarantees: O(suffix.bytes().length()). Empty suffix `""` always returns `true`. | `if name.ends_with(".cf") { ... }` |
| `fn (s: str) index_of(needle: str|char, start: i64 = default) -> i64?` | `cfire::bm::index_of(s, ...)` | Code-point position of the first occurrence at or after `start` (default 0; panics if negative), or `none`. Guarantees: O(n * m). Returns Unicode code-point index (NOT byte offset). Panics if optional `start < 0`; returns `none` if `start > s.length()` or not found. | `dot := path.index_of(".") or { return }` |
| `fn (s: str) last_index_of(needle: str|char) -> i64?` | `cfire::bm::last_index_of(s, ...)` | Code-point position of the last occurrence, or `none`. Guarantees: O(n * m). Returns Unicode code-point index (NOT byte offset); empty needle returns `s.length()`. | `slash := path.last_index_of("/") or 0` |
| `fn (s: str) split(sep: str) -> []str` | `cfire::bm::split(s, ...)` | Splits on every occurrence of `sep` (an empty `s` gives one empty part). Guarantees: O(n). Panics if `sep` is empty `""`. Preserves empty segments on consecutive or trailing separators; allocates a new `[]str`. | `parts := line.split(",")` |
| `fn (s: str) split_n(sep: str, n: i64) -> []str` | `cfire::bm::split_n(s, ...)` | Splits into at most `n` parts (panics if `n < 0`); the last part holds the rest. Guarantees: O(n). Panics if `sep` is empty or `n < 0`; returns `[]` when `n == 0`. All unsplit remainder stays intact in the last element. | `kv := line.split_n("=", 2)` |
| `fn (s: str) lines() -> []str` | `cfire::bm::lines(s, ...)` | Splits on `\n`, dropping a trailing `\r` from each line and a final empty line. Guarantees: O(n). Returns `[]` on empty string `""`, strips both `\r\n` and `\n` line endings, and omits a single trailing empty line. | `for line in text.lines() { ... }` |
| `fn (s: str) trim() -> str` | `cfire::bm::trim(s, ...)` | View without leading and trailing ASCII whitespace. Guarantees: O(k) where `k` is trimmed ASCII whitespace (`' '`, `\t`, `\n`, `\r`, `\v`, `\f`). Borrows the receiver (loan-tracked until owner mutates/moves). | `name := raw.trim()` |
| `fn (s: str) trim_start() -> str` | `cfire::bm::trim_start(s, ...)` | View without leading ASCII whitespace. Guarantees: O(k) ASCII-whitespace trim from the start; borrows the receiver (loan-tracked) with zero allocation. | `body := text.trim_start()` |
| `fn (s: str) trim_end() -> str` | `cfire::bm::trim_end(s, ...)` | View without trailing ASCII whitespace. Guarantees: O(k) ASCII-whitespace trim from the end; borrows the receiver (loan-tracked) with zero allocation. | `line := raw.trim_end()` |
| `fn (s: str) strip_prefix(prefix: str) -> str?` | `cfire::bm::strip_prefix(s, ...)` | View after `prefix`, or `none` if `s` does not start with it. Guarantees: O(prefix.bytes().length()) zero-copy view borrowing receiver (loan-tracked); returns `none` without allocating if prefix does not match. | `rest := arg.strip_prefix("--") or { continue }` |
| `fn (s: str) strip_suffix(suffix: str) -> str?` | `cfire::bm::strip_suffix(s, ...)` | View before `suffix`, or `none` if `s` does not end with it. Guarantees: O(suffix.bytes().length()) zero-copy view borrowing receiver (loan-tracked); returns `none` without allocating if suffix does not match. | `stem := file.strip_suffix(".cf") or file` |
| `fn (s: str) replace(from: str, to: str) -> str` | `cfire::bm::replace(s, ...)` | Copy with the first occurrence of `from` replaced. Guarantees: O(n). Allocates a new `str`. If `from` is `""` or absent, returns an unchanged copy. | `s2 := s.replace("a", "b")` |
| `fn (s: str) replace_all(from: str, to: str) -> str` | `cfire::bm::replace_all(s, ...)` | Copy with every occurrence of `from` replaced. Guarantees: O(n). Non-overlapping left-to-right scan; if `from` is `""` returns a copy unchanged (no infinite loop). | `s2 := s.replace_all("\t", "    ")` |
| `fn (s: str) replace_range(start: i64, end: i64, repl: str)` | `cfire::bm::replace_range(s, ...)` | Replaces code-point range `start..end` in place with `repl`. Guarantees: O(n) in-place mutation (`mut` receiver required, invalidates borrowed views). Indices are UTF-8 code points; panics if `start < 0 || start > end || end > s.length()`. | `s.replace_range(0, 1, "H")` |
| `fn (s: str) repeat(n: i64) -> str` | `cfire::bm::repeat(s, ...)` | `s` concatenated `n` times. Guarantees: O(n * len). Panics if `n < 0`; pre-reserves `s.bytes().length() * n` bytes in a single allocation. | `rule := "-".repeat(40)` |
| `fn (s: str) to_upper() -> str` | `cfire::bm::to_upper(s, ...)` | ASCII upper-case copy. Guarantees: O(n). Converts ASCII `a..=z` only and preserves all non-ASCII UTF-8 bytes verbatim; never mutates in place. | `tag := name.to_upper()` |
| `fn (s: str) to_lower() -> str` | `cfire::bm::to_lower(s, ...)` | ASCII lower-case copy. Guarantees: O(n). Converts ASCII `A..=Z` only and preserves all non-ASCII UTF-8 bytes verbatim; never mutates in place. | `key := header.to_lower()` |
| `fn (s: str) chars() -> []char` | `cfire::bm::chars(s, ...)` | Unicode scalar values (invalid UTF-8 bytes decode as U+FFFD). Guarantees: O(n) single pass allocating `[]char`. Invalid UTF-8 byte sequences are safely decoded as replacement `U+FFFD`. | `for ch in s.chars() { ... }` |
| `fn (s: str) bytes() -> []byte` | `(dedicated lowering)` | The raw UTF-8 bytes of `s` (O(1) zero-copy view). Guarantees: O(1) zero-copy byte view of UTF-8 storage (`raw.length()` is O(1) byte count). Does not allocate or decode UTF-8. | `raw := s.bytes()` |
| `fn (s: str) pop() -> T?` | `cfire::bm::pop(s, ...)` | Removes and returns the last element (last `char` for `str`), or `none` when empty. Guarantees: O(1) on `[]T` (pops last code point on `str`). Requires `mut` receiver, invalidates borrowed views, returns `none` when empty. | `last := stack.pop() or { break }` |
| `fn (s: str) get(idx: i64) -> T?` | `cfire::bm::get(s, ...)` | Element at `i` (code point for `str`), or `none` when `i < 0` or out of range. Guarantees: O(1) bounds-checked access on slices/arrays; O(n) UTF-8 scalar walk on `str`. Returns `none` for negative or out-of-range indices (never panics). | `x := xs.get(0) or 0` |
| `fn (s: str) push(val: T)` | `(dedicated lowering)` | Appends `v` (encodes and appends `char` for `str`). Guarantees: Amortized O(1). Requires `mut` receiver and invalidates all outstanding borrowed views (reallocation safety). | `xs.push(4)` |
| `fn (xs: []T) length() -> i64` | `(dedicated lowering)` | Number of elements (Unicode code points for `str`). Guarantees: O(n) UTF-8 scalar scan on `str` (use `.bytes().length()` for O(1) byte length); O(1) element count on slices, arrays, and maps. | `n := xs.length()` |
| `fn (xs: []T) is_empty() -> bool` | `(dedicated lowering)` | `true` when `length() == 0`. Guarantees: O(1) constant-time emptiness check with no allocation. | `if s.is_empty() { return }` |
| `fn (xs: []T) pop() -> T?` | `cfire::bm::pop(xs, ...)` | Removes and returns the last element (last `char` for `str`), or `none` when empty. Guarantees: O(1) on `[]T` (pops last code point on `str`). Requires `mut` receiver, invalidates borrowed views, returns `none` when empty. | `last := stack.pop() or { break }` |
| `fn (xs: []T) contains(val: T) -> bool where T: Equatable` | `cfire::bm::contains(xs, ...)` | `true` if an element equals `v`. Guarantees: O(n) linear scan using `==`; returns `false` on empty sequences. | `if xs.contains(3) { ... }` |
| `fn (xs: []T) index_of(val: T) -> i64? where T: Equatable` | `cfire::bm::index_of(xs, ...)` | Position of the first element equal to `v`, or `none`. Guarantees: O(n) linear scan from index `0`; returns `none` when absent (never `-1`). | `i := xs.index_of(v) or { return }` |
| `fn (xs: []T) get(idx: i64) -> T?` | `cfire::bm::get(xs, ...)` | Element at `i` (code point for `str`), or `none` when `i < 0` or out of range. Guarantees: O(1) bounds-checked access on slices/arrays; O(n) UTF-8 scalar walk on `str`. Returns `none` for negative or out-of-range indices (never panics). | `x := xs.get(0) or 0` |
| `fn (xs: []T) first() -> T?` | `cfire::bm::first(xs, ...)` | Copy of the first element, or `none` when empty. Guarantees: O(1) on sequences and lazy views (stops after first item); returns `none` when empty, never panics. | `head := xs.first() or 0` |
| `fn (xs: []T) last() -> T?` | `cfire::bm::last(xs, ...)` | Copy of the last element, or `none` when empty. Guarantees: O(1) on slices and fixed arrays; returns `none` when empty, never panics. | `tail := xs.last() or 0` |
| `fn (xs: []T) reverse()` | `cfire::bm::reverse(xs, ...)` | Reverses the elements in place. Guarantees: O(n) time, O(1) space. Requires `mut` receiver and invalidates existing borrowed views. | `xs.reverse()` |
| `fn (xs: []T) reversed() -> []T` | `cfire::bm::reversed(xs, ...)` | Returns a new slice with the elements in reverse order. Guarantees: O(n) time and allocation; leaves original sequence untouched. | `rev := xs.reversed()` |
| `fn (xs: []T) sort() where T: Ordered` | `cfire::bm::sort(xs, ...)` | Sorts in place, ascending. Guarantees: O(n log n) comparison sort (`std::sort`, not guaranteed stable; use `sort_by` if tie order matters). Requires `mut` receiver; invalidates views. | `xs.sort()` |
| `fn (xs: []T) sorted() -> []T where T: Ordered` | `cfire::bm::sorted(xs, ...)` | Returns a new slice sorted ascending. Guarantees: O(n log n) time, allocates new `[]T` (`std::sort`). Leaves receiver immutable. | `asc := xs.sorted()` |
| `fn (xs: []T) sort_by(cmp: fn(T, T) -> bool)` | `cfire::bm::sort_by(xs, ...)` | Sorts in place with a strict `less(a, b)` comparator. Guarantees: O(n log n) via `std::stable_sort`: `cmp(a, b)` MUST define a strict weak ordering (`cmp(x, x) == false`, transitive, asymmetric). Preserves relative order of equal keys. | `xs.sort_by(|a, b| a.score > b.score)` |
| `fn (xs: []T) sorted_by(cmp: fn(T, T) -> bool) -> []T` | `cfire::bm::sorted_by(xs, ...)` | Returns a new slice sorted with a strict `less(a, b)` comparator. Guarantees: O(n log n) stable sort on a fresh copy; `cmp(a, b)` MUST be a strict weak ordering (`cmp(x, x) == false`). | `top := xs.sorted_by(|a, b| a.score > b.score)` |
| `fn (xs: []T) sort_by_key(key: fn(T) -> K)` | `cfire::bm::sort_by_key(xs, ...)` | Sorts in place ascending by `key(item)`. Guarantees: O(n log n) stable sort (`std::stable_sort`); note `key(item)` is evaluated on each comparison. Requires `mut` receiver. | `xs.sort_by_key(|x| x.score)` |
| `fn (xs: []T) sorted_by_key(key: fn(T) -> K) -> []T` | `cfire::bm::sorted_by_key(xs, ...)` | Returns a new slice sorted ascending by `key(item)`. Guarantees: O(n log n) stable sort on a fresh copy; preserves tie order of items with equal `key(x)`. | `top := xs.sorted_by_key(|x| x.score)` |
| `fn (xs: []T) is_sorted() -> bool where T: Ordered` | `cfire::bm::is_sorted(xs, ...)` | `true` if the elements are in ascending order. Guarantees: O(n) single pass; always `true` for 0 or 1 element. | `assert(xs.is_sorted())` |
| `fn (xs: []T) binary_search(val: T) -> i64? where T: Ordered` | `cfire::bm::binary_search(xs, ...)` | Position of `v` in an ascending sequence, or `none`. Guarantees: O(log n) `std::lower_bound`. Requires receiver sorted ascending by `<`; unsorted inputs produce unspecified results (duplicates return first matching index). | `i := xs.binary_search(42) or { return }` |
| `fn (xs: []T) filter(pred: fn(T) -> bool) -> SeqView[T]` | `cfire::bm::filter(xs, ...)` | Lazy zero-alloc view of elements where `pred(x)` is `true`. Guarantees: O(1) construction, zero allocation. Evaluates `pred(x)` lazily during `.collect()`/`.fold()`/`.count()` and borrows the receiver (loan-tracked). | `evens := xs.filter(|x| x % 2 == 0)` |
| `fn (xs: []T) map(fn: fn(T) -> U) -> SeqView[T]` | `cfire::bm::map(xs, ...)` | Lazy zero-alloc view transforming each element via `f(x)`. Guarantees: O(1) construction, zero allocation. Evaluates `f(x)` lazily per element when consumed and borrows the receiver (loan-tracked). | `doubled := xs.map(|x| x * 2)` |
| `fn (xs: []T) collect() -> []T` | `cfire::bm::collect(xs, ...)` | Materializes a sequence or lazy view into an owned slice `[]T`. Guarantees: O(n) single pass; pre-reserves known source capacity and returns a freshly owned `[]T`. | `items := xs.filter(|x| x > 0).collect()` |
| `fn (xs: []T) any(pred: fn(T) -> bool) -> bool` | `cfire::bm::any(xs, ...)` | `true` if any element satisfies `pred(x)` (short-circuits). Guarantees: O(n) worst case; short-circuits on the first `true` element (returns `false` on empty sequence). | `if xs.any(|x| x > 10) { ... }` |
| `fn (xs: []T) all(pred: fn(T) -> bool) -> bool` | `cfire::bm::all(xs, ...)` | `true` if all elements satisfy `pred(x)` (short-circuits). Guarantees: O(n) worst case; short-circuits on the first `false` element (vacuously `true` on empty sequence). | `ok := xs.all(|x| x >= 0)` |
| `fn (xs: []T) fold(init: Acc, step: fn(Acc, T) -> Acc) -> Acc` | `cfire::bm::fold(xs, ...)` | Reduces the sequence left-to-right starting from `init`. Guarantees: O(n) strict left fold starting at `init`; consumes lazy `SeqView` in a single pass with zero intermediate slice. | `total := xs.fold(0, |acc, x| acc + x)` |
| `fn (xs: []T) sum() -> T where T: Numeric` | `cfire::bm::sum(xs, ...)` | Sum of all numeric elements (returns `0` when empty). Guarantees: O(n) summation starting from zero-initialized accumulator; obeys standard integer overflow/float arithmetic rules. | `total := xs.sum()` |
| `fn (xs: []T) min() -> T? where T: Ordered` | `cfire::bm::min(xs, ...)` | Smallest element in ascending order, or `none` when empty. Guarantees: O(n) single scan; returns `none` when empty (never panics). On ties returns the first minimum seen. | `lo := xs.min() or 0` |
| `fn (xs: []T) max() -> T? where T: Ordered` | `cfire::bm::max(xs, ...)` | Largest element in ascending order, or `none` when empty. Guarantees: O(n) single scan; returns `none` when empty (never panics). On ties returns the first maximum seen. | `hi := xs.max() or 0` |
| `fn (xs: []T) count() -> i64` | `cfire::bm::count(xs, ...)` | Number of elements yielded by the sequence or lazy view. Guarantees: O(1) on un-filtered slices/arrays; O(n) single pass when evaluating filtered `SeqView` without allocating. | `n := xs.filter(|x| x > 0).count()` |
| `fn (xs: []T) push(val: T)` | `(dedicated lowering)` | Appends `v` (encodes and appends `char` for `str`). Guarantees: Amortized O(1). Requires `mut` receiver and invalidates all outstanding borrowed views (reallocation safety). | `xs.push(4)` |
| `fn (xs: []T) insert(idx: i64, val: T)` | `cfire::bm::insert(xs, ...)` | Inserts `v` at `i`, shifting later elements; panics when `i < 0` or `i > length()`. Guarantees: O(n) element shift. `i == length()` appends at the end; panics if `i < 0 || i > length()`. Invalidates borrowed views. | `xs.insert(0, head)` |
| `fn (xs: []T) remove(idx: i64) -> T` | `cfire::bm::remove(xs, ...)` | Removes and returns the element at `i`, shifting later elements; panics when out of range. Guarantees: O(n) element shift, preserves relative order. Panics if `i < 0 || i >= length()`. Invalidates borrowed views. | `x := xs.remove(0)` |
| `fn (xs: []T) swap_remove(idx: i64) -> T` | `cfire::bm::swap_remove(xs, ...)` | Removes the element at `i` by moving the last one into its place (O(1)); panics when out of range. Guarantees: O(1) time without shifting (does NOT preserve order: moves last element into slot `i`). Panics if `i < 0 || i >= length()`. | `x := xs.swap_remove(i)` |
| `fn (xs: []T) truncate(n: i64)` | `cfire::bm::truncate(xs, ...)` | Keeps the first `n` elements (no effect when `n >= length()`; panics when `n < 0`). Guarantees: O(length - n) trailing destruction. Panics if `n < 0`; no-op if `n >= length()`. Invalidates borrowed views. | `xs.truncate(10)` |
| `fn (xs: []T) extend(other: []T)` | `cfire::bm::extend(xs, ...)` | Appends a copy of every element of `other`. Guarantees: Amortized O(other.length()) with pre-reserved growth; requires `mut` receiver and invalidates borrowed views. | `xs.extend(more)` |
| `fn (xs: []T) clear()` | `cfire::bm::clear(xs, ...)` | Removes every element. Guarantees: O(n) destruction, O(1) for trivially destructible elements; retains buffer capacity and invalidates borrowed views. | `xs.clear()` |
| `fn (xs: []T) bytes() -> []byte` | `(dedicated lowering)` | Byte view of the slice's storage. Guarantees: O(1) zero-copy raw byte view (`[]byte`) backed by the slice's contiguous buffer; intended for I/O and C interop. | `raw := xs.bytes()` |
| `fn (arr: [N]T) length() -> i64` | `(dedicated lowering)` | Number of elements (Unicode code points for `str`). Guarantees: O(n) UTF-8 scalar scan on `str` (use `.bytes().length()` for O(1) byte length); O(1) element count on slices, arrays, and maps. | `n := xs.length()` |
| `fn (arr: [N]T) is_empty() -> bool` | `(dedicated lowering)` | `true` when `length() == 0`. Guarantees: O(1) constant-time emptiness check with no allocation. | `if s.is_empty() { return }` |
| `fn (arr: [N]T) contains(val: T) -> bool where T: Equatable` | `cfire::bm::contains(arr, ...)` | `true` if an element equals `v`. Guarantees: O(n) linear scan using `==`; returns `false` on empty sequences. | `if xs.contains(3) { ... }` |
| `fn (arr: [N]T) index_of(val: T) -> i64? where T: Equatable` | `cfire::bm::index_of(arr, ...)` | Position of the first element equal to `v`, or `none`. Guarantees: O(n) linear scan from index `0`; returns `none` when absent (never `-1`). | `i := xs.index_of(v) or { return }` |
| `fn (arr: [N]T) get(idx: i64) -> T?` | `cfire::bm::get(arr, ...)` | Element at `i` (code point for `str`), or `none` when `i < 0` or out of range. Guarantees: O(1) bounds-checked access on slices/arrays; O(n) UTF-8 scalar walk on `str`. Returns `none` for negative or out-of-range indices (never panics). | `x := xs.get(0) or 0` |
| `fn (arr: [N]T) first() -> T?` | `cfire::bm::first(arr, ...)` | Copy of the first element, or `none` when empty. Guarantees: O(1) on sequences and lazy views (stops after first item); returns `none` when empty, never panics. | `head := xs.first() or 0` |
| `fn (arr: [N]T) last() -> T?` | `cfire::bm::last(arr, ...)` | Copy of the last element, or `none` when empty. Guarantees: O(1) on slices and fixed arrays; returns `none` when empty, never panics. | `tail := xs.last() or 0` |
| `fn (arr: [N]T) reverse()` | `cfire::bm::reverse(arr, ...)` | Reverses the elements in place. Guarantees: O(n) time, O(1) space. Requires `mut` receiver and invalidates existing borrowed views. | `xs.reverse()` |
| `fn (arr: [N]T) reversed() -> []T` | `cfire::bm::reversed(arr, ...)` | Returns a new slice with the elements in reverse order. Guarantees: O(n) time and allocation; leaves original sequence untouched. | `rev := xs.reversed()` |
| `fn (arr: [N]T) sort() where T: Ordered` | `cfire::bm::sort(arr, ...)` | Sorts in place, ascending. Guarantees: O(n log n) comparison sort (`std::sort`, not guaranteed stable; use `sort_by` if tie order matters). Requires `mut` receiver; invalidates views. | `xs.sort()` |
| `fn (arr: [N]T) sorted() -> []T where T: Ordered` | `cfire::bm::sorted(arr, ...)` | Returns a new slice sorted ascending. Guarantees: O(n log n) time, allocates new `[]T` (`std::sort`). Leaves receiver immutable. | `asc := xs.sorted()` |
| `fn (arr: [N]T) sort_by(cmp: fn(T, T) -> bool)` | `cfire::bm::sort_by(arr, ...)` | Sorts in place with a strict `less(a, b)` comparator. Guarantees: O(n log n) via `std::stable_sort`: `cmp(a, b)` MUST define a strict weak ordering (`cmp(x, x) == false`, transitive, asymmetric). Preserves relative order of equal keys. | `xs.sort_by(|a, b| a.score > b.score)` |
| `fn (arr: [N]T) sorted_by(cmp: fn(T, T) -> bool) -> []T` | `cfire::bm::sorted_by(arr, ...)` | Returns a new slice sorted with a strict `less(a, b)` comparator. Guarantees: O(n log n) stable sort on a fresh copy; `cmp(a, b)` MUST be a strict weak ordering (`cmp(x, x) == false`). | `top := xs.sorted_by(|a, b| a.score > b.score)` |
| `fn (arr: [N]T) sort_by_key(key: fn(T) -> K)` | `cfire::bm::sort_by_key(arr, ...)` | Sorts in place ascending by `key(item)`. Guarantees: O(n log n) stable sort (`std::stable_sort`); note `key(item)` is evaluated on each comparison. Requires `mut` receiver. | `xs.sort_by_key(|x| x.score)` |
| `fn (arr: [N]T) sorted_by_key(key: fn(T) -> K) -> []T` | `cfire::bm::sorted_by_key(arr, ...)` | Returns a new slice sorted ascending by `key(item)`. Guarantees: O(n log n) stable sort on a fresh copy; preserves tie order of items with equal `key(x)`. | `top := xs.sorted_by_key(|x| x.score)` |
| `fn (arr: [N]T) is_sorted() -> bool where T: Ordered` | `cfire::bm::is_sorted(arr, ...)` | `true` if the elements are in ascending order. Guarantees: O(n) single pass; always `true` for 0 or 1 element. | `assert(xs.is_sorted())` |
| `fn (arr: [N]T) binary_search(val: T) -> i64? where T: Ordered` | `cfire::bm::binary_search(arr, ...)` | Position of `v` in an ascending sequence, or `none`. Guarantees: O(log n) `std::lower_bound`. Requires receiver sorted ascending by `<`; unsorted inputs produce unspecified results (duplicates return first matching index). | `i := xs.binary_search(42) or { return }` |
| `fn (arr: [N]T) filter(pred: fn(T) -> bool) -> SeqView[T]` | `cfire::bm::filter(arr, ...)` | Lazy zero-alloc view of elements where `pred(x)` is `true`. Guarantees: O(1) construction, zero allocation. Evaluates `pred(x)` lazily during `.collect()`/`.fold()`/`.count()` and borrows the receiver (loan-tracked). | `evens := xs.filter(|x| x % 2 == 0)` |
| `fn (arr: [N]T) map(fn: fn(T) -> U) -> SeqView[T]` | `cfire::bm::map(arr, ...)` | Lazy zero-alloc view transforming each element via `f(x)`. Guarantees: O(1) construction, zero allocation. Evaluates `f(x)` lazily per element when consumed and borrows the receiver (loan-tracked). | `doubled := xs.map(|x| x * 2)` |
| `fn (arr: [N]T) collect() -> []T` | `cfire::bm::collect(arr, ...)` | Materializes a sequence or lazy view into an owned slice `[]T`. Guarantees: O(n) single pass; pre-reserves known source capacity and returns a freshly owned `[]T`. | `items := xs.filter(|x| x > 0).collect()` |
| `fn (arr: [N]T) any(pred: fn(T) -> bool) -> bool` | `cfire::bm::any(arr, ...)` | `true` if any element satisfies `pred(x)` (short-circuits). Guarantees: O(n) worst case; short-circuits on the first `true` element (returns `false` on empty sequence). | `if xs.any(|x| x > 10) { ... }` |
| `fn (arr: [N]T) all(pred: fn(T) -> bool) -> bool` | `cfire::bm::all(arr, ...)` | `true` if all elements satisfy `pred(x)` (short-circuits). Guarantees: O(n) worst case; short-circuits on the first `false` element (vacuously `true` on empty sequence). | `ok := xs.all(|x| x >= 0)` |
| `fn (arr: [N]T) fold(init: Acc, step: fn(Acc, T) -> Acc) -> Acc` | `cfire::bm::fold(arr, ...)` | Reduces the sequence left-to-right starting from `init`. Guarantees: O(n) strict left fold starting at `init`; consumes lazy `SeqView` in a single pass with zero intermediate slice. | `total := xs.fold(0, |acc, x| acc + x)` |
| `fn (arr: [N]T) sum() -> T where T: Numeric` | `cfire::bm::sum(arr, ...)` | Sum of all numeric elements (returns `0` when empty). Guarantees: O(n) summation starting from zero-initialized accumulator; obeys standard integer overflow/float arithmetic rules. | `total := xs.sum()` |
| `fn (arr: [N]T) min() -> T? where T: Ordered` | `cfire::bm::min(arr, ...)` | Smallest element in ascending order, or `none` when empty. Guarantees: O(n) single scan; returns `none` when empty (never panics). On ties returns the first minimum seen. | `lo := xs.min() or 0` |
| `fn (arr: [N]T) max() -> T? where T: Ordered` | `cfire::bm::max(arr, ...)` | Largest element in ascending order, or `none` when empty. Guarantees: O(n) single scan; returns `none` when empty (never panics). On ties returns the first maximum seen. | `hi := xs.max() or 0` |
| `fn (arr: [N]T) count() -> i64` | `cfire::bm::count(arr, ...)` | Number of elements yielded by the sequence or lazy view. Guarantees: O(1) on un-filtered slices/arrays; O(n) single pass when evaluating filtered `SeqView` without allocating. | `n := xs.filter(|x| x > 0).count()` |
| `fn (view: SeqView[T]) first() -> T?` | `cfire::bm::first(view, ...)` | Copy of the first element, or `none` when empty. Guarantees: O(1) on sequences and lazy views (stops after first item); returns `none` when empty, never panics. | `head := xs.first() or 0` |
| `fn (view: SeqView[T]) filter(pred: fn(T) -> bool) -> SeqView[T]` | `cfire::bm::filter(view, ...)` | Lazy zero-alloc view of elements where `pred(x)` is `true`. Guarantees: O(1) construction, zero allocation. Evaluates `pred(x)` lazily during `.collect()`/`.fold()`/`.count()` and borrows the receiver (loan-tracked). | `evens := xs.filter(|x| x % 2 == 0)` |
| `fn (view: SeqView[T]) map(fn: fn(T) -> U) -> SeqView[T]` | `cfire::bm::map(view, ...)` | Lazy zero-alloc view transforming each element via `f(x)`. Guarantees: O(1) construction, zero allocation. Evaluates `f(x)` lazily per element when consumed and borrows the receiver (loan-tracked). | `doubled := xs.map(|x| x * 2)` |
| `fn (view: SeqView[T]) collect() -> []T` | `cfire::bm::collect(view, ...)` | Materializes a sequence or lazy view into an owned slice `[]T`. Guarantees: O(n) single pass; pre-reserves known source capacity and returns a freshly owned `[]T`. | `items := xs.filter(|x| x > 0).collect()` |
| `fn (view: SeqView[T]) any(pred: fn(T) -> bool) -> bool` | `cfire::bm::any(view, ...)` | `true` if any element satisfies `pred(x)` (short-circuits). Guarantees: O(n) worst case; short-circuits on the first `true` element (returns `false` on empty sequence). | `if xs.any(|x| x > 10) { ... }` |
| `fn (view: SeqView[T]) all(pred: fn(T) -> bool) -> bool` | `cfire::bm::all(view, ...)` | `true` if all elements satisfy `pred(x)` (short-circuits). Guarantees: O(n) worst case; short-circuits on the first `false` element (vacuously `true` on empty sequence). | `ok := xs.all(|x| x >= 0)` |
| `fn (view: SeqView[T]) fold(init: Acc, step: fn(Acc, T) -> Acc) -> Acc` | `cfire::bm::fold(view, ...)` | Reduces the sequence left-to-right starting from `init`. Guarantees: O(n) strict left fold starting at `init`; consumes lazy `SeqView` in a single pass with zero intermediate slice. | `total := xs.fold(0, |acc, x| acc + x)` |
| `fn (view: SeqView[T]) sum() -> T where T: Numeric` | `cfire::bm::sum(view, ...)` | Sum of all numeric elements (returns `0` when empty). Guarantees: O(n) summation starting from zero-initialized accumulator; obeys standard integer overflow/float arithmetic rules. | `total := xs.sum()` |
| `fn (view: SeqView[T]) min() -> T? where T: Ordered` | `cfire::bm::min(view, ...)` | Smallest element in ascending order, or `none` when empty. Guarantees: O(n) single scan; returns `none` when empty (never panics). On ties returns the first minimum seen. | `lo := xs.min() or 0` |
| `fn (view: SeqView[T]) max() -> T? where T: Ordered` | `cfire::bm::max(view, ...)` | Largest element in ascending order, or `none` when empty. Guarantees: O(n) single scan; returns `none` when empty (never panics). On ties returns the first maximum seen. | `hi := xs.max() or 0` |
| `fn (view: SeqView[T]) count() -> i64` | `cfire::bm::count(view, ...)` | Number of elements yielded by the sequence or lazy view. Guarantees: O(1) on un-filtered slices/arrays; O(n) single pass when evaluating filtered `SeqView` without allocating. | `n := xs.filter(|x| x > 0).count()` |
| `fn (opt: T?) or_error(msg: str, code: i32 = default) -> T!` | `cfire::bm::or_error(opt, ...)` | Promote `none` into an error value lazily, unwrapping `some`. Guarantees: O(1). Lazily evaluates `msg` ONLY when `none` (wrapping into `cfire::Error` with optional code, default `1`); passes `some` through unchanged. | `user := find_user(id).or_error("not found")` |
| `fn (res: T!) ignore_error() -> T?` | `cfire::bm::ignore_error(res)` | Discard the error of a non-void fallible value, yielding `T?`. Guarantees: O(1). Discards error payload and turns `err` into `none` (`T -> T?`). Never available on `void!`. | `age := i32.parse(raw).ignore_error()` |
| `const <int>.MAX: Self` | `std::numeric_limits<std::int64_t>::max()` | Largest value of the type. | `v := i32.MAX` |
| `const <int>.MIN: Self` | `std::numeric_limits<std::int64_t>::min()` | Smallest value of the type. | `v := i32.MIN` |
| `const <int>.BITS: u32` | `static_cast<std::uint32_t>(std::numeric_limits<std::make_unsigned_t<std::int64_t>>::digits)` | Width in bits (`u32`). | `v := i32.BITS` |
| `const <float>.MAX: Self` | `std::numeric_limits<double>::max()` | Largest finite value. | `v := f64.MAX` |
| `const <float>.MIN: Self` | `std::numeric_limits<double>::lowest()` | Most negative finite value. | `v := f64.MIN` |
| `const <float>.MIN_POSITIVE: Self` | `std::numeric_limits<double>::min()` | Smallest positive normal value. | `v := f64.MIN_POSITIVE` |
| `const <float>.EPSILON: Self` | `std::numeric_limits<double>::epsilon()` | Difference between `1.0` and the next representable value. | `v := f64.EPSILON` |
| `const <float>.INF: Self` | `std::numeric_limits<double>::infinity()` | Positive infinity. | `v := f64.INF` |
| `const <float>.NEG_INF: Self` | `(-std::numeric_limits<double>::infinity())` | Negative infinity. | `v := f64.NEG_INF` |
| `const <float>.NAN: Self` | `std::numeric_limits<double>::quiet_NaN()` | Not a number. | `v := f64.NAN` |
| `fn str.join(items: Seq[T], sep: str = "") -> str where T: Formattable` | `cfire::bm::join(items, sep)` | Formats every element of a slice, fixed array, or lazy `SeqView[T]` into one `str` separated by `sep` (default `""`). Guarantees: O(total bytes). Accepts any `Formattable` element (`str`, primitives, enums, tuples, slices, and structs or payload enums with fields/custom `fn (x: T) to_string() -> str`). No trailing `sep` is added. | `csv := str.join(fields, ",")` |
| `fn str.from_utf8(bytes: []byte) -> str!` | `cfire::str_from_utf8(bytes)` | Validates a UTF-8 byte sequence and decodes it into an owned `str`. Guarantees: O(n) single-pass UTF-8 validation; returns an error if `bytes` contains invalid UTF-8. | `s := try str.from_utf8(raw)` |
| `fn str.from_utf8_lossy(bytes: []byte) -> str` | `cfire::str_from_utf8_lossy(bytes)` | Decodes `bytes` into an owned `str`, replacing invalid UTF-8 sequences with U+FFFD. Guarantees: O(n) allocation; never fails and preserves all valid UTF-8 runs verbatim. | `s := str.from_utf8_lossy(raw)` |
| `fn char.from_u32(code: u32) -> char?` | `cfire::char_from_u32(code)` | Converts a Unicode scalar value (`0..=0x10FFFF`, excluding UTF-16 surrogates) to `char`, or `none`. Guarantees: O(1). Rejects surrogates (`0xD800..=0xDFFF`) and values above `0x10FFFF` with `none`. | `ch := char.from_u32(65) or '?'` |
| `fn T.parse(s: str) -> T!` | `cfire::bm::parse<T>(s, "T")` | Parses a textual value into numeric `T` or `bool` (exact whole-string match, no leading/trailing whitespace). Guarantees: O(n) exact base-10 / boolean (`"true"`/`"false"`) parse; returns an error on empty, malformed, or out-of-range inputs. | `n := try i64.parse(tok)` |
| `fn own[T].from_raw(ptr: *T) -> own[T]` | `std::unique_ptr<T>(ptr)` | Takes ownership of a raw C pointer (`*T`) allocated outside Cfire (unsafe). Guarantees: O(1). Requires an `unsafe` block and valid C-heap ownership; freed automatically when the `own[T]` goes out of scope. | `p := unsafe { own[u8].from_raw(raw_ptr) }` |
| `make(T) / make(T, args...)` | `T{} / cfire_ctor_T(args...)` | A value of `T`: default field values, or the type's constructor `fn (T) make(...) -> T` (one per type). | `p := make(Point, 3, 4)` |
| `make(own[T], args...) / make(shared[T], args...)` | `cfire::make_own<T>(...) / cfire::make_shared_ptr<T>(...)` | A heap-owned `T` (`unique_ptr` / `shared_ptr`), built from one `T` value or the constructor's arguments. | `node := make(own[Node], Node{v: 1})` |
| `make([]T, len) / make([]T, len, cap)` | `cfire::make_slice<T>(len[, cap])` | `len` zero-filled elements, optionally with `cap` reserved; a negative size or `cap < len` panics. | `buf := make([]byte, 0, 4096)` |
| `make(collections.Map[K, V][, unique_by: ..., eq: ..., hash: ...])` | `cfire::collections::make_map<K, V>(...)` | Constructs a hash map (`core:collections`) with optional custom uniqueness hooks (iteration order is unspecified; use `collections.SortedMap[K, V]` for ordered keys). | `mut counts := make(collections.Map[str, i32])` |
| `fn (o: own[T]) release() -> *mut T` | `o.release()` | Gives up ownership for C interop: returns the raw pointer and moves `o`, so any later use is `cfire/USE-AFTER-MOVE`. Not available on `shared[T]`. | `c_api_take(buf.release())` |

### `core:build` (`build`) — Declarative Project & Cross-Platform Build System (`build.cf`)

- **Auto-Link Flags:** `(compiler-integrated)`
- **Overview:** Declarative build manifest module (`build.cf`) for configuring packages (`build.Package`), native/GUI/WebAssembly/iOS executables (`build.Executable`, `build.App`), static/shared libraries (`build.Library`), pre-build codegen steps (`build.Step`, `build.Command`), C/C++ source targets (`build.CC`), external CMake/Make/Ninja/Git/Archive dependencies (`build.CMake`, `build.Make`, `build.Ninja`, `build.Git`, `build.Archive`), native pkg-config/library/include/define/framework settings (`build.PkgConfig`, `build.Link`, `build.Libraries`, `build.Include`, `build.Includes`, `build.Define`, `build.Defines`, `build.Frameworks`), and compile-time host/target queries (`build.os()`, `build.arch()`).

**Practical Example:**
```cf
package main

import "core:build"

// Declarative desktop GUI & CLI build manifest (`build.cf`)
app := build.Executable("Flint", {
    Entry: "src/main.cf",
    Subsystem: "gui",
    OutDir: "build",
    BundleId: "dev.flint.app",
    Icon: "assets/icon.png",
    Targets: ["native"]
})

fn main() {
    println("Target OS: {}, Arch: {}", build.os(), build.arch())
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `build.Package` | manifest | In `build.cf`: declares package metadata and manifest-level `PkgConfig`, `Libraries`, `Frameworks`, `Includes`, and `Defines`. |
| `build.Executable` | manifest | In `build.cf`: declares an executable target (`build.Executable(name, { Entry: ... })`). |
| `build.App` | manifest | In `build.cf`: alias for `build.Executable(...)`. |
| `build.Library` | manifest | In `build.cf`: declares a static or shared library target. |
| `build.Test` | manifest | In `build.cf`: declares a parameterized test/benchmark suite (`Entry`, `Args`, `Params`, `Env`, `Inputs`, `Filter`, `FuzzRuns`, `Seed`, `BenchTime`, `Release`, `Sanitize`). |
| `build.Step` | manifest | In `build.cf`: a code-generation step run when its inputs are newer than its outputs. |
| `build.CC` | manifest | In `build.cf`: compiles C or C++ sources into the project (`build.CC({ Sources: [...] })`). |
| `build.CMake` | manifest | In `build.cf`: an external CMake project built as a dependency. |
| `build.Make` | manifest | In `build.cf`: an external Make project built as a dependency. |
| `build.Ninja` | manifest | In `build.cf`: an external Ninja project built as a dependency. |
| `build.Git` | manifest | In `build.cf`: a dependency fetched from a Git repository at a pinned revision. |
| `build.Archive` | manifest | In `build.cf`: a dependency fetched as a checksummed archive. |
| `build.Command` | manifest | In `build.cf`: a command run as part of the build. |
| `build.PkgConfig` | manifest | In `build.cf`: links one or more libraries found through pkg-config. |
| `build.Link` | manifest | In `build.cf`: links a library by name. |
| `build.Include` | manifest | In `build.cf`: adds a header search directory. |
| `build.Define` | manifest | In `build.cf`: adds a C/C++ preprocessor macro definition (`-DKEY` or `-DKEY=VAL`). |
| `build.Defines` | manifest | In `build.cf`: adds one or more C/C++ preprocessor macro definitions (`str`, `[]str`, or `{ KEY: VALUE }` map). |
| `build.Libraries` | manifest | In `build.cf`: links one or more libraries by name. |
| `build.Includes` | manifest | In `build.cf`: adds one or more header search directories. |
| `build.Frameworks` | manifest | In `build.cf`: adds one or more Apple frameworks. |
| `build.Target` | manifest | In `build.cf`: what `build.Executable` and `build.Library` return. |
| `build.TestTarget` | manifest | In `build.cf`: what `build.Test` returns. |
| `build.StepTarget` | manifest | In `build.cf`: what `build.Step` and `build.Command` return. |
| `build.DepTarget` | manifest | In `build.cf`: what `build.CC`, `build.CMake`, `build.Make`, `build.Ninja`, `build.Git`, and `build.Archive` return. |
| `build.PackageTarget` | manifest | In `build.cf`: what `build.Package` returns. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn Package(cfg: any, extra: any = {}) -> PackageTarget` | `(buildsys manifest)` | Declares package metadata and manifest-level native defaults (`Name`, `PkgConfig`, `Libraries`, `Frameworks`, `Includes`, `Defines`, `Entry`, `OutDir`). | `build.Package({ Name: "myapp", PkgConfig: ["libzstd"] })` |
| `fn Executable(name_or_cfg: any, cfg: any = {}) -> Target` | `(buildsys manifest)` | Declares an executable build target with `Entry`, `Subsystem` (`"cli"` or `"gui"`), `OutDir`, `Targets` (`["native", "wasm", "ios-sim"]`), `WebProfile`, `BundleId`, `AppName`, `Version`, `BuildNumber`, `Icon` (`.png`/`.svg`/`.icns`/`.ico`), `Resources`, `SceneDelegate`, `Sources`, `Includes`, `Defines`, `Flags`, `PkgConfig`, `Libraries`, `Frameworks`, `Portable`, `Static`, `Universal`, `UrlSchemes`, and `SignIdentity`. | `app := build.Executable("Flint", { Entry: "src/main.cf", Subsystem: "gui", BundleId: "dev.flint.app", Icon: "assets/icon.png" })` |
| `fn App(name_or_cfg: any, cfg: any = {}) -> Target` | `(buildsys manifest)` | Alias for `build.Executable` declaring an application executable target. | `app := build.App("Flint", { Entry: "src/main.cf", Subsystem: "gui" })` |
| `fn Library(name_or_cfg: any, cfg: any = {}) -> Target` | `(buildsys manifest)` | Declares a static or shared C/C++/cfire library target with `Sources`, `Includes`, `Defines`, `Flags`, `PkgConfig`, `Libraries`, and `Frameworks`. | `lib := build.Library("corelib", { Sources: ["native/bridge.cpp"], Includes: ["native"] })` |
| `fn Test(name_or_cfg: any, cfg: any = {}) -> TestTarget` | `(buildsys manifest)` | Declares a parameterized test/benchmark configuration in `build.cf` with `Entry`, `Args`, `Params`, `Env`, `Inputs` (globs/paths tracked by `cfire test` result cache), `Filter`, `FuzzRuns`, `Seed`, `BenchTime`, `Timeout`, `MemLimit`, `Release`, `Sanitize`, and native flags. | `day5 := build.Test("day5", { Entry: "day5.cf", Timeout: 10, MemLimit: 512, Params: { path: ["day5_sample.txt", "day5_input.txt"] }, Inputs: ["day5_*.txt"] })` |
| `fn Step(name_or_cfg: any, cfg: any = {}) -> StepTarget` | `(buildsys manifest)` | Declares a custom build step executing `Command` and `Args` in `WorkDir` whenever `Inputs` are newer than `Outputs`. | `gen := build.Step("assets", { Command: "python3", Args: ["scripts/bundle.py"], Inputs: ["ui/index.html"], Outputs: ["ui/bundle.js"] })` |
| `fn CC(name_or_cfg: any, cfg: any = {}) -> DepTarget` | `(buildsys manifest)` | Compiles C or C++ `Sources` with `Includes`, `Defines`, and `Flags` directly into the native build. | `native_c := build.CC({ Sources: ["csrc/helper.c"], Includes: ["csrc"] })` |
| `fn CMake(name_or_cfg: any, cfg: any = {}) -> DepTarget` | `(buildsys manifest)` | Declares an external CMake dependency (`Url`, `Commit`/`Branch`/`Tag`, `Sha256`, `Includes`, `Defines`, `Flags`, `Target`, `Static`, `Driver`). | `dep := build.CMake("zstd", { Url: "https://github.com/facebook/zstd.git", Branch: "v1.5.6" })` |
| `fn Make(name_or_cfg: any, cfg: any = {}) -> DepTarget` | `(buildsys manifest)` | Declares an external GNU Make dependency (`Url`, `Branch`/`Tag`/`Commit`, `Target`, `Includes`, `Flags`). | `dep := build.Make("lua", { Url: "https://github.com/lua/lua.git", Tag: "v5.4.6" })` |
| `fn Ninja(name_or_cfg: any, cfg: any = {}) -> DepTarget` | `(buildsys manifest)` | Declares an external Ninja dependency (`Url`, `Branch`/`Tag`/`Commit`, `Target`, `Includes`, `Flags`). | `dep := build.Ninja("mydep", { Target: "all" })` |
| `fn Git(name_or_cfg: any, cfg: any = {}) -> DepTarget` | `(buildsys manifest)` | Fetches a pinned Git dependency (`Url`, `Commit`/`Branch`/`Tag`, `Driver`, `Target`, `Includes`, `Flags`). | `dep := build.Git("stb", { Url: "https://github.com/nothings/stb.git", Commit: "..." })` |
| `fn Archive(name_or_cfg: any, cfg: any = {}) -> DepTarget` | `(buildsys manifest)` | Fetches and verifies a source archive dependency (`Url`, `Sha256`, `Driver`, `Includes`, `Flags`). | `dep := build.Archive("zlib", { Url: "https://zlib.net/zlib-1.3.1.tar.gz", Sha256: "..." })` |
| `fn Command(name_or_cfg: any, cfg: any = {}) -> StepTarget` | `(buildsys manifest)` | Alias for `build.Step` declaring a custom pre-build command step. | `gen := build.Command("codegen", { Command: "python3", Args: ["gen.py"] })` |
| `fn Link(lib: str)` | `(buildsys manifest)` | Adds a system library (`"sqlite3"`) or Apple framework (`"-framework Security"`) to the linker flags. | `build.Link("sqlite3")` |
| `fn Include(dir: str)` | `(buildsys manifest)` | Adds a relative or absolute header search directory (`-I<dir>`) for `import cpp` headers. | `build.Include("src/native/include")` |
| `fn Define(key: str, value: any = "")` | `(buildsys manifest)` | Adds a C/C++ preprocessor macro definition (`-DKEY` or `-DKEY=VAL`) for `import cpp` headers and native C/C++ sources. | `build.Define("STB_IMAGE_IMPLEMENTATION")` |
| `fn Defines(defs: any)` | `(buildsys manifest)` | Adds one or more C/C++ preprocessor macro definitions (`str`, `[]str`, or `{ KEY: VALUE }` map) for `import cpp` headers and native targets. | `build.Defines({ STB_IMAGE_IMPLEMENTATION: true, BUFFER_SIZE: "4096" })` |
| `fn PkgConfig(pkg: any)` | `(buildsys manifest)` | Queries `pkg-config --cflags --libs` for a package name or list of package names (`str` or `[]str`) and links the resolved flags into the build. | `build.PkgConfig(["libssh", "libzstd"])` |
| `fn Libraries(libs: any)` | `(buildsys manifest)` | Adds one or more native libraries (`str` or `[]str`) to the linker flags. | `build.Libraries(["sqlite3", "z"])` |
| `fn Includes(dirs: any)` | `(buildsys manifest)` | Adds one or more header search directories (`str` or `[]str`) for `import cpp` headers. | `build.Includes(["include", "third_party/inc"])` |
| `fn Frameworks(frameworks: any)` | `(buildsys manifest)` | Adds one or more Apple frameworks (`str` or `[]str`) on macOS/iOS builds. | `build.Frameworks(["Cocoa", "Metal"])` |
| `fn os() -> str` | `(compile-time constant)` | Returns the target operating system identifier (`"macos"`, `"linux"`, `"windows"`, `"ios"`, `"wasm"`). | `if build.os() == "macos" { ... }` |
| `fn arch() -> str` | `(compile-time constant)` | Returns the target CPU architecture identifier (`"arm64"`, `"x86_64"`, `"wasm32"`). | `if build.arch() == "arm64" { ... }` |

### `core:cli` (`cli`) — Struct-Tag Command-Line Parser & Interactive Prompts

- **Auto-Link Flags:** `(header-only)`
- **Overview:** Generates zero-boilerplate command-line flag parsers from struct field tags (`cli:"--flag,help"`), subcommand/positional argument helpers, and interactive terminal prompts.

**Practical Example:**
```cf
package main

import "core:cli"

type AppFlags struct {
    host:    str  `cli:"--host"    default:"127.0.0.1"`
    port:    u16  `cli:"--port,-p" default:"8080"`
    workers: i32  `cli:"--workers" default:"4"`
    verbose: bool `cli:"--verbose,-v"`
}

fn main() {
    // Automatically binds command-line arguments to typed struct
    flags := try cli.parse[AppFlags]()
    println("Server listening on {}:{} with {} workers (verbose={})",
        flags.host, flags.port, flags.workers, flags.verbose)
}
```

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn parse[T](args: []str = []) -> T!` | `cfire::cli::parse<T>(argc, argv)` | Parses and validates CLI flags (`str`, `i64`, `i32`, `u16`, `f64`, `bool`) into a tagged struct `T`, returning an `Error` if any numeric or boolean flag argument is invalid. Guarantees: Uses compile-time `cli:` / `help:` / `default:` struct tags; prints formatted usage on `--help` / `-h` and returns `Error` on unknown flags or invalid numeric/bool values. | `args := try cli.parse[Args]()` |
| `fn args() -> []str` | `cfire::cli::args()` | Returns the raw command-line arguments passed to the process (excluding `argv[0]`). | `raw := cli.args()` |
| `fn subcommand() -> str` | `cfire::cli::subcommand()` | Returns the first non-flag positional argument (subcommand name) or `""` if none. | `cmd := cli.subcommand()` |
| `fn positional() -> []str` | `cfire::cli::positional()` | Returns all non-flag positional arguments passed on the command line. | `files := cli.positional()` |
| `fn prompt(message: str = "") -> str?` | `cfire::cli::prompt(message)` | Prints `message` to stderr and reads a line from stdin without trailing newline, or `none` on EOF. | `user := cli.prompt("Username: ") or { return }` |
| `fn prompt_password(message: str = "") -> str?` | `cfire::cli::prompt_password(message)` | Prints `message` to stderr with terminal echo disabled (`termios` `~ECHO`) and reads a password line from stdin, or `none` on EOF. | `pw := cli.prompt_password("Password: ") or { return }` |

### `core:collections` (`collections`) — Generic Containers (Set, Map, SortedSet, SortedMap, PriorityQueue, MinQueue, Deque)

- **Auto-Link Flags:** `(header-only)`
- **Overview:** Standard generic containers supporting custom ordering (`less:`, `by:`) and custom uniqueness (`unique_by:`, `eq:`, `hash:`), constructed uniformly via `make(...)`.

**Practical Example:**
```cf
package main

import "core:collections"

fn main() {
    // 1. Generic Hash Set & Hash Map (constructed with make)
    mut set := make(collections.Set[str])
    set.insert("alpha")
    set.insert("beta")
    println("Set contains 'alpha': {}", set.contains("alpha"))

    mut counts := make(collections.Map[str, i64])
    counts["alpha"] = 2

    // 2. Sorted Set with Custom Ordering
    mut ranked := make(collections.SortedSet[i64], less: |a, b| a > b)
    ranked.insert(10)
    ranked.insert(95)
    println("Highest ranked: {}", ranked.first() or 0)

    // 3. Generic Max-Heap Priority Queue & Deque
    mut pq := make(collections.PriorityQueue[i64])
    pq.push(10)
    pq.push(95)
    pq.push(42)
    println("Highest priority element: {}", pq.top()) // 95

    mut dq := make(collections.Deque[str])
    dq.push_back("item_2")
    dq.push_front("item_1")
    println("Front: {}, Back: {}", dq.pop_front(), dq.pop_back())
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `collections.Set[T]` | handle | An unordered set of unique values (supports `unique_by:` or `eq:` + `hash:`). Guarantees: Expected O(1) insert/contains/remove. Elements stay in unspecified hash order; `unique_by:` computes equivalence/hash once per item, or supply matching `eq:` + `hash:` hooks. |
| `collections.Map[K, V]` | handle | An unordered hash map of key-value pairs (supports `unique_by:` or `eq:` + `hash:`). Guarantees: Expected O(1) insert/get/contains/remove. Indexing an immutable map `m[k]` panics if `k` is absent; use `m.get(k) -> V?` for safe lookup or `collections.SortedMap[K, V]` for ordered iteration. |
| `collections.SortedSet[T]` | handle | An ordered set of unique values (supports `less:` or `by:`, plus `unique_by:` or `eq:` + `hash:`). Guarantees: Maintains unique elements sorted ascending (`<`, `less:`, or `by:`) via a balanced tree (`std::set`); O(log n) `insert`/`contains`/`remove` and O(log n) `.first()` / `.last()`. Equality defaults to comparator equivalence unless `unique_by:`/`eq:`/`hash:` is provided (dual mode: O(1) uniqueness check + O(log n) order maintenance). |
| `collections.SortedMap[K, V]` | handle | An ordered key-value map (supports `less:` or `by:`, plus `unique_by:` or `eq:` + `hash:`). Guarantees: Maintains keys sorted ascending (`<`, `less:`, or `by:`) at all times; O(log n) `insert`/`get`/`contains`/`remove` and deterministic iteration order for `.keys()`, `.values()`, `.entries()`, `.first()`, `.last()`. |
| `collections.Deque[T]` | handle | A double-ended queue: push and pop at both ends in constant time. Guarantees: Amortized O(1) `push_front`/`push_back` and O(1) `pop_front`/`pop_back`/`front`/`back`/`get`. `pop_front()`, `pop_back()`, `front()`, `back()`, and `get(i)` return `T?` (`none` when empty or out of bounds) — never panicking. |
| `collections.PriorityQueue[T]` | handle | A max-heap: `pop()` returns the largest value first, or `none` when empty. Guarantees: O(log n) `push`/`pop`, O(1) `peek`/`top`. `.peek()` and `.pop()` return `T?` safely (`none` when empty); `.top()` panics if empty. |
| `collections.MinQueue[T]` | handle | A min-heap: `pop()` returns the smallest value first, or `none` when empty. Guarantees: O(log n) `push`/`pop`, O(1) `peek`/`top`. `.peek()` and `.pop()` return `T?` safely (`none` when empty); `.top()` panics if empty. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `type Set[T] struct` | `cfire::collections::Set<T>` | Generic hash set container (`make(collections.Set[T], unique_by: ..., eq: ..., hash: ...)`). Guarantees: Expected O(1) lookup and insertion; unordered iteration. Equivalent keys preserve the first inserted value (`upsert` replaces). Supports shared Set Algebra (`.union`, `.intersection`, `.difference`, `.symmetric_difference`, `.is_subset`, `.is_superset`, `.is_disjoint`, `.extend`). | `mut s := make(collections.Set[str])` |
| `fn make[T](unique_by: fn(T) -> U = ..., eq: fn(T, T) -> bool = ..., hash: fn(T) -> u64 = ...) -> Set[T]` | `cfire::collections::make_set<T>(...)` | Constructs an unordered hash `Set[T]` with optional `unique_by:` key extractor or `eq:` / `hash:` equality hooks. Guarantees: Supply at most one uniqueness policy (`unique_by:` OR matching pair `eq:` + `hash:`). Options: `unique_by: fn(T) -> U` (default `default equality + hash`): Projects each element to a hashable equality key used to determine set membership (mutually exclusive with `eq:`/`hash:`). `eq: fn(T, T) -> bool` (default `T == T`): Custom equality predicate defining equivalence; MUST be supplied alongside a consistent `hash:` function and MUST define an equivalence relation. `hash: fn(T) -> u64` (default `cfire::hash(T)`): Custom hash function matching `eq:`; equivalent values (`eq(a, b) == true`) MUST return identical `u64` hashes. | `mut s := make(collections.Set[User], unique_by: |u| u.email)` |
| `fn (mut s: Set[T]) insert(val: T) -> bool` | `s.insert(val)` | Inserts `val` into the set; returns `true` if `val` was newly inserted (no-op if equivalent entry already exists). Guarantees: Expected O(1). Leaves existing equivalent element untouched when returning `false`; use `upsert` to overwrite. | `added := s.insert("alpha")` |
| `fn (mut s: Set[T]) upsert(val: T) -> bool` | `s.upsert(val)` | Inserts `val` or replaces an existing equivalent element; returns `true` if newly inserted. Guarantees: Expected O(1). Replaces any equivalent entry in place and returns `false` when updating. | `created := s.upsert(item)` |
| `fn (s: Set[T]) contains(val: T) -> bool` | `s.contains(val)` | Returns `true` if `val` is present in the set. Guarantees: Expected O(1) lookup using the set's configured equality/uniqueness predicate. | `if s.contains("alpha") { ... }` |
| `fn (mut s: Set[T]) remove(val: T) -> bool` | `s.remove(val)` | Removes `val` from the set; returns `true` if it was present. Guarantees: Expected O(1). Safe no-op returning `false` if absent. | `removed := s.remove("alpha")` |
| `fn (s: Set[T]) length() -> i64` | `s.length()` | Returns the number of elements in the set. Guarantees: O(1) element count. | `n := s.length()` |
| `fn (s: Set[T]) is_empty() -> bool` | `s.is_empty()` | Returns `true` when the set has no elements. Guarantees: O(1) constant-time check. | `if s.is_empty() { return }` |
| `fn (mut s: Set[T]) clear()` | `s.clear()` | Removes every element from the set. Guarantees: O(n) element destruction. | `s.clear()` |
| `fn (mut s: Set[T]) extend(other: Self)` | `s.extend(other)` | Inserts all elements from `other` into `s` in place (skipping elements already present under `s`'s equality policy). Guarantees: Expected O(|other|). Mutates `s` in place using `s`'s `unique_by:` / `eq:` / `hash:` policy. Options: `other: Self` (required): Another `Set[T]` whose elements are inserted into `s`. | `s.extend(more)` |
| `fn (s: Set[T]) union(other: Self) -> Self` | `s.union_cf_(other)` | Returns a new `Set[T]` containing elements present in either `s` or `other`, preserving `s`'s equality policy. Guarantees: Expected O(|s| + |other|). Non-mutating; result inherits `s`'s `unique_by:` / `eq:` / `hash:` policy. Options: `other: Self` (required): Second set to combine with `s`. | `both := a.union(b)` |
| `fn (s: Set[T]) intersection(other: Self) -> Self` | `s.intersection(other)` | Returns a new `Set[T]` containing elements present in both `s` and `other`, preserving `s`'s equality policy. Guarantees: Expected O(|s|). Non-mutating; result inherits `s`'s `unique_by:` / `eq:` / `hash:` policy. Options: `other: Self` (required): Other set checked for shared elements. | `common := a.intersection(b)` |
| `fn (s: Set[T]) difference(other: Self) -> Self` | `s.difference(other)` | Returns a new `Set[T]` containing elements in `s` that are not in `other`, preserving `s`'s equality policy. Guarantees: Expected O(|s|). Non-mutating; result inherits `s`'s `unique_by:` / `eq:` / `hash:` policy. Options: `other: Self` (required): Elements to subtract from `s`. | `only_a := a.difference(b)` |
| `fn (s: Set[T]) symmetric_difference(other: Self) -> Self` | `s.symmetric_difference(other)` | Returns a new `Set[T]` containing elements present in exactly one of `s` or `other`, preserving `s`'s equality policy. Guarantees: Expected O(|s| + |other|). Non-mutating; result inherits `s`'s `unique_by:` / `eq:` / `hash:` policy. Options: `other: Self` (required): Second set for symmetric difference. | `xor := a.symmetric_difference(b)` |
| `fn (s: Set[T]) is_subset(other: Self) -> bool` | `s.is_subset(other)` | Returns `true` if every element of `s` is contained in `other`. Guarantees: Expected O(|s|) with early exit on first element absent from `other`. Options: `other: Self` (required): Candidate superset tested against all elements of `s`. | `if a.is_subset(b) { ... }` |
| `fn (s: Set[T]) is_superset(other: Self) -> bool` | `s.is_superset(other)` | Returns `true` if `s` contains every element of `other`. Guarantees: Expected O(|other|) with early exit on first missing element. Options: `other: Self` (required): Candidate subset tested against `s`. | `if a.is_superset(b) { ... }` |
| `fn (s: Set[T]) is_disjoint(other: Self) -> bool` | `s.is_disjoint(other)` | Returns `true` if `s` and `other` share no elements. Guarantees: Expected O(min(|s|, |other|)) with early exit on first shared element. Options: `other: Self` (required): Other set tested for overlap. | `if a.is_disjoint(b) { ... }` |
| `fn (s: Set[T]) to_slice() -> []T` | `s.to_slice()` | Returns a newly allocated slice containing a copy of every element in unspecified order. Guarantees: O(n) time and allocation; order is unspecified (chain `.sorted()` if determinism is required). | `items := s.to_slice()` |
| `type Map[K, V] struct` | `cfire::collections::Map<K, V>` | Generic hash map container (`make(collections.Map[K, V], unique_by: ..., eq: ..., hash: ...)`). Guarantees: Expected O(1) lookup and insertion; unordered iteration. Const `m[k]` panics on missing key (`m.get(k)` returns `V?`). | `mut m := make(collections.Map[str, i64])` |
| `fn make[K, V](unique_by: fn(K) -> U = ..., eq: fn(K, K) -> bool = ..., hash: fn(K) -> u64 = ...) -> Map[K, V]` | `cfire::collections::make_map<K, V>(...)` | Constructs a hash `Map[K, V]` with optional `unique_by:` key extractor or `eq:` / `hash:` equality hooks. Guarantees: Supply at most one uniqueness policy (`unique_by:` OR matching pair `eq:` + `hash:`). Options: `unique_by: fn(K) -> U` (default `default equality + hash`): Projects each key to a hashable normalized key for map lookup (mutually exclusive with `eq:`/`hash:`). `eq: fn(K, K) -> bool` (default `K == K`): Custom key equality predicate; MUST be paired with a consistent `hash:` function. `hash: fn(K) -> u64` (default `cfire::hash(K)`): Custom key hash function matching `eq:`; equal keys (`eq(a, b) == true`) MUST produce identical hashes. | `mut m := make(collections.Map[str, i64], unique_by: |k| k.to_lower())` |
| `fn (m: Map[K, V]) contains(k: K) -> bool` | `m.contains(k)` | Returns `true` if `k` is present in the map. Guarantees: Expected O(1) lookup; never inserts missing keys. | `if m.contains("id") { ... }` |
| `fn (m: Map[K, V]) get(k: K) -> V?` | `m.get(k)` | Returns a copy of the value for `k`, or `none` if absent. Guarantees: Expected O(1) safe lookup returning `none` when absent (unlike `m[k]` on an immutable map, which panics). | `v := m.get("port") or 8080` |
| `fn (mut m: Map[K, V]) insert(k: K, v: V) -> V?` | `m.insert(k, v)` | Sets `k` to `v`; returns the previous value or `none`. Guarantees: Expected amortized O(1). Replaces any existing value and returns the old one. | `old := m.insert("port", 9090)` |
| `fn (mut m: Map[K, V]) remove(k: K) -> V?` | `m.remove(k)` | Removes `k`; returns its previous value or `none`. Guarantees: Expected O(1). Returns `none` if `k` was absent. | `gone := m.remove("port")` |
| `fn (m: Map[K, V]) keys() -> []K` | `m.keys()` | Returns a copy of all keys. Guarantees: O(n) time and allocation; order is unspecified (chain `.sorted()` for sorted keys). | `for k in m.keys() { ... }` |
| `fn (m: Map[K, V]) values() -> []V` | `m.values()` | Returns a copy of all values. Guarantees: O(n) time and allocation in unspecified hash order matching `.keys()`. | `vs := m.values()` |
| `fn (m: Map[K, V]) entries() -> []MapEntry[K, V]` | `m.entries()` | Returns a copy of `{ key, value }` entries. Guarantees: O(n) time and allocation in unspecified hash order. | `for e in m.entries() { ... }` |
| `fn (m: Map[K, V]) length() -> i64` | `m.length()` | Returns the number of entries in the map. Guarantees: O(1) entry count. | `n := m.length()` |
| `fn (m: Map[K, V]) is_empty() -> bool` | `m.is_empty()` | Returns `true` when the map is empty. Guarantees: O(1) constant-time check. | `if m.is_empty() { return }` |
| `fn (mut m: Map[K, V]) clear()` | `m.clear()` | Removes every entry from the map. Guarantees: O(n) entry destruction. | `m.clear()` |
| `type SortedSet[T] struct` | `cfire::collections::SortedSet<T>` | Ordered set container (`make(collections.SortedSet[T], less: ..., by: ..., unique_by: ..., eq: ..., hash: ...)`). Guarantees: Maintains elements sorted ascending at all times; O(log n) `insert`/`contains`/`remove`. Supports independent sort key vs uniqueness key (`unique_by:`) and shared Set Algebra. | `mut s := make(collections.SortedSet[i64])` |
| `fn make[T](less: fn(T, T) -> bool = ..., by: fn(T) -> U = ..., unique_by: fn(T) -> V = ..., eq: fn(T, T) -> bool = ..., hash: fn(T) -> u64 = ...) -> SortedSet[T]` | `cfire::collections::make_sorted_set<T>(...)` | Constructs an ordered `SortedSet[T]` sorted by natural `<`, `less:`, or `by:`, with optional independent uniqueness via `unique_by:` or `eq:` / `hash:`. Guarantees: `less:` MUST define a strict weak ordering (`less(x, x) == false`). If neither `unique_by:` nor `eq:` is given, elements with `!less(a,b) && !less(b,a)` are considered equal. Options: `less: fn(T, T) -> bool` (default `natural <`): Strict weak ordering comparator returning `true` when the first element must appear before the second (mutually exclusive with `by:`). `by: fn(T) -> U` (default `identity`): Sort-key projection ordering elements by `by(a) < by(b)`; evaluated cleanly for each comparison (mutually exclusive with `less:`). `unique_by: fn(T) -> V` (default `comparator equivalence`): Independent uniqueness key enabling dual-index mode (O(1) membership deduplication separated from sort order; mutually exclusive with `eq:`/`hash:`). `eq: fn(T, T) -> bool` (default `comparator equivalence`): Custom uniqueness predicate paired with `hash:` for dual-index mode; separate from sort order. `hash: fn(T) -> u64` (default `cfire::hash`): Hash predicate paired with `eq:` for dual-index mode; equal elements MUST produce identical hashes. | `mut board := make(collections.SortedSet[Player], less: |a, b| a.score > b.score, unique_by: |p| p.id)` |
| `fn (mut s: SortedSet[T]) insert(val: T) -> bool` | `s.insert(val)` | Inserts `val` in sorted position if no equivalent entry exists; returns `true` if inserted. Guarantees: O(log n). Preserves existing equivalent item without reordering on duplicate; use `upsert` to update sort position. | `added := s.insert(item)` |
| `fn (mut s: SortedSet[T]) upsert(val: T) -> bool` | `s.upsert(val)` | Inserts `val` or updates an existing unique entry and repositions it in sorted order; returns `true` if newly inserted. Guarantees: O(log n). Removes and re-indexes any existing equivalent element so sort position reflects updated fields. | `created := s.upsert(item)` |
| `fn (s: SortedSet[T]) contains(val: T) -> bool` | `s.contains(val)` | Returns `true` if `val` is present in the sorted set. Guarantees: O(log n) without `unique_by:`; O(1) expected when `unique_by:` / `eq:`+`hash:` is active. | `if s.contains(item) { ... }` |
| `fn (mut s: SortedSet[T]) remove(val: T) -> bool` | `s.remove(val)` | Removes `val` from the sorted set; returns `true` if it was present. Guarantees: O(log n). Safe no-op returning `false` when absent. | `removed := s.remove(item)` |
| `fn (s: SortedSet[T]) first() -> T?` | `s.first()` | Returns the first element in sorted order, or `none` when empty. Guarantees: O(1) min/first element lookup; returns `none` cleanly when empty. | `head := s.first()` |
| `fn (s: SortedSet[T]) last() -> T?` | `s.last()` | Returns the last element in sorted order, or `none` when empty. Guarantees: O(1) max/last element lookup; returns `none` cleanly when empty. | `tail := s.last()` |
| `fn (s: SortedSet[T]) length() -> i64` | `s.length()` | Returns the number of elements in the sorted set. Guarantees: O(1) element count. | `n := s.length()` |
| `fn (s: SortedSet[T]) is_empty() -> bool` | `s.is_empty()` | Returns `true` when the sorted set is empty. Guarantees: O(1) constant-time check. | `if s.is_empty() { return }` |
| `fn (mut s: SortedSet[T]) clear()` | `s.clear()` | Removes every element from the sorted set. Guarantees: O(n) element destruction. | `s.clear()` |
| `fn (mut s: SortedSet[T]) extend(other: Self)` | `s.extend(other)` | Inserts all elements from `other` into `s` in sorted order (skipping elements already equivalent under `s`'s policy). Guarantees: O(|other| log(|s| + |other|)). Mutates `s` in place preserving `s`'s sort and uniqueness policies. Options: `other: Self` (required): Another `SortedSet[T]` whose elements are inserted into `s`. | `s.extend(more)` |
| `fn (s: SortedSet[T]) union(other: Self) -> Self` | `s.union_cf_(other)` | Returns a new `SortedSet[T]` containing elements in `s` or `other`, preserving `s`'s sort and uniqueness policies. Guarantees: O((|s| + |other|) log(|s| + |other|)). Non-mutating; inherits `s`'s `less:`/`by:` and `unique_by:`/`eq:`/`hash:` policies. Options: `other: Self` (required): Second sorted set to combine with `s`. | `both := a.union(b)` |
| `fn (s: SortedSet[T]) intersection(other: Self) -> Self` | `s.intersection(other)` | Returns a new `SortedSet[T]` containing elements present in both `s` and `other`, preserving `s`'s policies. Guarantees: O(|s| log |other| + |s| log |s|). Non-mutating; inherits `s`'s comparator and uniqueness policy. Options: `other: Self` (required): Other sorted set checked for shared elements. | `common := a.intersection(b)` |
| `fn (s: SortedSet[T]) difference(other: Self) -> Self` | `s.difference(other)` | Returns a new `SortedSet[T]` containing elements in `s` that are not in `other`, preserving `s`'s policies. Guarantees: O(|s| log |other| + |s| log |s|). Non-mutating; inherits `s`'s comparator and uniqueness policy. Options: `other: Self` (required): Elements to subtract from `s`. | `only_a := a.difference(b)` |
| `fn (s: SortedSet[T]) symmetric_difference(other: Self) -> Self` | `s.symmetric_difference(other)` | Returns a new `SortedSet[T]` containing elements in exactly one of `s` or `other`, preserving `s`'s policies. Guarantees: O((|s| + |other|) log(|s| + |other|)). Non-mutating; inherits `s`'s comparator and uniqueness policy. Options: `other: Self` (required): Second sorted set for symmetric difference. | `xor := a.symmetric_difference(b)` |
| `fn (s: SortedSet[T]) is_subset(other: Self) -> bool` | `s.is_subset(other)` | Returns `true` if every element of `s` is contained in `other`. Guarantees: O(|s| log |other|) (O(|s|) expected in dual mode) with early exit. Options: `other: Self` (required): Candidate superset tested against `s`. | `if a.is_subset(b) { ... }` |
| `fn (s: SortedSet[T]) is_superset(other: Self) -> bool` | `s.is_superset(other)` | Returns `true` if `s` contains every element of `other`. Guarantees: O(|other| log |s|) (O(|other|) expected in dual mode) with early exit. Options: `other: Self` (required): Candidate subset tested against `s`. | `if a.is_superset(b) { ... }` |
| `fn (s: SortedSet[T]) is_disjoint(other: Self) -> bool` | `s.is_disjoint(other)` | Returns `true` if `s` and `other` share no elements. Guarantees: O(min(|s|, |other|) log max(|s|, |other|)) with early exit. Options: `other: Self` (required): Other sorted set tested for overlap. | `if a.is_disjoint(b) { ... }` |
| `fn (s: SortedSet[T]) to_slice() -> []T` | `s.to_slice()` | Returns a newly allocated slice of elements in sorted order. Guarantees: O(n) time and allocation; elements are already ordered according to the set comparator. | `items := s.to_slice()` |
| `type SortedMap[K, V] struct` | `cfire::collections::SortedMap<K, V>` | Ordered map container (`make(collections.SortedMap[K, V], less: ..., by: ..., unique_by: ..., eq: ..., hash: ...)`). Guarantees: Maintains keys sorted ascending at all times; O(log n) `insert`/`get`/`contains`/`remove` and deterministic key order. | `mut m := make(collections.SortedMap[str, i64])` |
| `fn make[K, V](less: fn(K, K) -> bool = ..., by: fn(K) -> U = ..., unique_by: fn(K) -> W = ..., eq: fn(K, K) -> bool = ..., hash: fn(K) -> u64 = ...) -> SortedMap[K, V]` | `cfire::collections::make_sorted_map<K, V>(...)` | Constructs an ordered `SortedMap[K, V]` with keys sorted by natural `<`, `less:`, or `by:`, plus optional independent key uniqueness via `unique_by:` or `eq:` / `hash:`. Guarantees: `less:` MUST define a strict weak ordering on keys. Dual mode allows independent tie-breaking/ordering (`less:`) vs key equality (`unique_by:`). Options: `less: fn(K, K) -> bool` (default `natural <`): Strict weak ordering comparator ordering keys in the map (mutually exclusive with `by:`). `by: fn(K) -> U` (default `identity`): Sort-key projection ordering keys by `by(a) < by(b)` (mutually exclusive with `less:`). `unique_by: fn(K) -> W` (default `comparator equivalence`): Independent key uniqueness projection for dual-index lookup (O(1) lookup + O(log n) order; mutually exclusive with `eq:`/`hash:`). `eq: fn(K, K) -> bool` (default `comparator equivalence`): Custom key uniqueness predicate paired with `hash:` for dual-index mode. `hash: fn(K) -> u64` (default `cfire::hash`): Key hash function matching `eq:` in dual-index mode; equal keys MUST produce identical hashes. | `mut m := make(collections.SortedMap[str, i64], less: |a, b| a.length() < b.length(), unique_by: |k| k.to_lower())` |
| `fn (m: SortedMap[K, V]) contains(k: K) -> bool` | `m.contains(k)` | Returns `true` if `k` is present in the sorted map. Guarantees: O(log n) (expected O(1) when `unique_by:` / `eq:`+`hash:` is active). | `if m.contains("id") { ... }` |
| `fn (m: SortedMap[K, V]) get(k: K) -> V?` | `m.get(k)` | Returns a copy of the value for `k`, or `none` if absent. Guarantees: O(log n) safe lookup returning `none` when absent. | `v := m.get("port")` |
| `fn (mut m: SortedMap[K, V]) insert(k: K, v: V) -> V?` | `m.insert(k, v)` | Sets `k` to `v` preserving sorted order; returns previous value or `none`. Guarantees: O(log n). Overwrites existing value for equivalent key and returns previous value. | `old := m.insert("port", 9090)` |
| `fn (mut m: SortedMap[K, V]) remove(k: K) -> V?` | `m.remove(k)` | Removes `k`; returns its previous value or `none`. Guarantees: O(log n). Returns `none` when key is absent. | `gone := m.remove("port")` |
| `fn (m: SortedMap[K, V]) first() -> MapEntry[K, V]?` | `m.first()` | Returns the first `{ key, value }` entry in sorted key order, or `none` when empty. Guarantees: O(1) smallest-key entry lookup; returns `none` when empty. | `head := m.first()` |
| `fn (m: SortedMap[K, V]) last() -> MapEntry[K, V]?` | `m.last()` | Returns the last `{ key, value }` entry in sorted key order, or `none` when empty. Guarantees: O(1) largest-key entry lookup; returns `none` when empty. | `tail := m.last()` |
| `fn (m: SortedMap[K, V]) keys() -> []K` | `m.keys()` | Returns a copy of all keys in sorted order. Guarantees: O(n) time and allocation; deterministic sorted key order. | `for k in m.keys() { ... }` |
| `fn (m: SortedMap[K, V]) values() -> []V` | `m.values()` | Returns a copy of all values in sorted key order. Guarantees: O(n) time and allocation; ordered by sorted key order. | `vs := m.values()` |
| `fn (m: SortedMap[K, V]) entries() -> []MapEntry[K, V]` | `m.entries()` | Returns a copy of `{ key, value }` entries in sorted key order. Guarantees: O(n) time and allocation; deterministic sorted `{ key, value }` slice. | `for e in m.entries() { ... }` |
| `fn (m: SortedMap[K, V]) length() -> i64` | `m.length()` | Returns the number of entries in the sorted map. Guarantees: O(1) entry count. | `n := m.length()` |
| `fn (m: SortedMap[K, V]) is_empty() -> bool` | `m.is_empty()` | Returns `true` when the sorted map is empty. Guarantees: O(1) constant-time check. | `if m.is_empty() { return }` |
| `fn (mut m: SortedMap[K, V]) clear()` | `m.clear()` | Removes every entry from the sorted map. Guarantees: O(n) entry destruction. | `m.clear()` |
| `type PriorityQueue[T] struct` | `cfire::collections::PriorityQueue<T>` | Max-first priority queue (`make(collections.PriorityQueue[T])`). Guarantees: Binary max-heap: O(log n) `push`/`pop`, O(1) `peek`/`top`. Duplicate equal priorities retain unspecified tie order. | `mut pq := make(collections.PriorityQueue[i32])` |
| `fn make[T](less: fn(T, T) -> bool = ..., by: fn(T) -> U = ...) -> PriorityQueue[T]` | `cfire::collections::make_priority_queue<T>(...)` | Constructs a max-first `PriorityQueue[T]` ordered by natural `<`, `less:`, or `by:`. Guarantees: Supply at most one ordering policy (`less:` or `by:`). Struct elements require `less:` or `by:` explicitly. Options: `less: fn(T, T) -> bool` (default `natural <`): Strict weak ordering predicate returning `true` when the first element has lower priority than the second (mutually exclusive with `by:`). `by: fn(T) -> U` (default `identity`): Sort-key projection ordering items by `by(a) < by(b)` (mutually exclusive with `less:`). | `mut pq := make(collections.PriorityQueue[i32])` |
| `fn (mut pq: PriorityQueue[T]) push(val: T)` | `pq.push(val)` | Pushes `val` into the max-first priority queue. Guarantees: O(log n) worst-case (amortized binary heap push). | `pq.push(42)` |
| `fn (pq: PriorityQueue[T]) peek() -> T?` | `pq.peek()` | Returns a copy of the largest element without removing it, or `none` when empty. Guarantees: O(1). Never panics; returns `none` when empty. | `top := pq.peek() or 0` |
| `fn (pq: PriorityQueue[T]) top() -> T` | `pq.top()` | Returns the largest element (panics when empty). Guarantees: O(1). Panics if queue is empty; prefer `.peek()` when emptiness is possible. | `best := pq.top()` |
| `fn (mut pq: PriorityQueue[T]) pop() -> T?` | `pq.pop()` | Removes and returns the largest element, or `none` when empty. Guarantees: O(log n). Never panics; returns `none` when empty. | `next := pq.pop() or { break }` |
| `fn (pq: PriorityQueue[T]) length() -> i64` | `pq.length()` | Returns the number of queued elements. Guarantees: O(1) element count. | `n := pq.length()` |
| `fn (pq: PriorityQueue[T]) is_empty() -> bool` | `pq.is_empty()` | Returns `true` when the priority queue is empty. Guarantees: O(1) constant-time check. | `if pq.is_empty() { break }` |
| `fn (mut pq: PriorityQueue[T]) clear()` | `pq.clear()` | Removes every element from the priority queue. Guarantees: O(n) element destruction. | `pq.clear()` |
| `type MinQueue[T] struct` | `cfire::collections::MinQueue<T>` | Min-first priority queue (`make(collections.MinQueue[T])`), smallest pops first. Guarantees: Binary min-heap: O(log n) `push`/`pop`, O(1) `peek`/`top`. | `mut open := make(collections.MinQueue[i64])` |
| `fn make[T](less: fn(T, T) -> bool = ..., by: fn(T) -> U = ...) -> MinQueue[T]` | `cfire::collections::make_min_queue<T>(...)` | Constructs a min-first `MinQueue[T]` ordered by natural `<`, `less:`, or `by:`. Guarantees: Supply at most one ordering policy (`less:` or `by:`). Struct elements require `less:` or `by:` explicitly. Options: `less: fn(T, T) -> bool` (default `natural <`): Strict weak ordering comparator where `less(a, b) == true` pops `a` before `b` (mutually exclusive with `by:`). `by: fn(T) -> U` (default `identity`): Sort-key projection popping smaller `by(x)` values first (mutually exclusive with `less:`). | `mut open := make(collections.MinQueue[i64])` |
| `fn (mut q: MinQueue[T]) push(val: T)` | `q.push(val)` | Pushes `val` into the min-first priority queue. Guarantees: O(log n) worst-case (amortized binary min-heap push). | `q.push(10)` |
| `fn (q: MinQueue[T]) peek() -> T?` | `q.peek()` | Returns a copy of the smallest element without removing it, or `none` when empty. Guarantees: O(1). Never panics; returns `none` when empty. | `lo := q.peek() or 0` |
| `fn (q: MinQueue[T]) top() -> T` | `q.top()` | Returns the smallest element (panics when empty). Guarantees: O(1). Panics if queue is empty; prefer `.peek()` when emptiness is possible. | `best := q.top()` |
| `fn (mut q: MinQueue[T]) pop() -> T?` | `q.pop()` | Removes and returns the smallest element, or `none` when empty. Guarantees: O(log n). Never panics; returns `none` when empty. | `next := q.pop() or { break }` |
| `fn (q: MinQueue[T]) length() -> i64` | `q.length()` | Returns the number of queued elements. Guarantees: O(1) element count. | `n := q.length()` |
| `fn (q: MinQueue[T]) is_empty() -> bool` | `q.is_empty()` | Returns `true` when the min-queue is empty. Guarantees: O(1) constant-time check. | `if q.is_empty() { break }` |
| `fn (mut q: MinQueue[T]) clear()` | `q.clear()` | Removes every element from the min-queue. Guarantees: O(n) element destruction. | `q.clear()` |
| `type Deque[T] struct` | `cfire::collections::Deque<T>` | Generic double-ended queue (`make(collections.Deque[T])`). Guarantees: O(1) amortized end insertion/removal; `.pop_front()`, `.pop_back()`, `.front()`, `.back()`, and `.get(i)` return `T?` safely (`none` when empty or out of range). | `mut dq := make(collections.Deque[i32])` |
| `fn make[T]() -> Deque[T]` | `cfire::collections::make_deque<T>()` | Constructs an empty `Deque[T]`. Guarantees: Empty O(1) initialization. | `mut dq := make(collections.Deque[i32])` |
| `fn (mut d: Deque[T]) push_back(val: T)` | `d.push_back(val)` | Appends `val` to the back of the deque. Guarantees: Amortized O(1). | `dq.push_back(1)` |
| `fn (mut d: Deque[T]) push_front(val: T)` | `d.push_front(val)` | Prepends `val` to the front of the deque. Guarantees: Amortized O(1). | `dq.push_front(0)` |
| `fn (mut d: Deque[T]) pop_back() -> T?` | `d.pop_back()` | Removes and returns the back element, or `none` when empty. Guarantees: O(1). Never panics; returns `none` when empty. | `back := dq.pop_back() or { break }` |
| `fn (mut d: Deque[T]) pop_front() -> T?` | `d.pop_front()` | Removes and returns the front element, or `none` when empty. Guarantees: O(1). Never panics; returns `none` when empty. | `front := dq.pop_front() or { break }` |
| `fn (d: Deque[T]) front() -> T?` | `d.front()` | Returns a copy of the front element without removing it, or `none` when empty. Guarantees: O(1). Never panics; returns `none` when empty. | `head := dq.front() or 0` |
| `fn (d: Deque[T]) back() -> T?` | `d.back()` | Returns a copy of the back element without removing it, or `none` when empty. Guarantees: O(1). Never panics; returns `none` when empty. | `tail := dq.back() or 0` |
| `fn (d: Deque[T]) get(idx: i64) -> T?` | `d.get(idx)` | Returns a copy of the element at `idx`, or `none` when `idx < 0 || idx >= length()`. Guarantees: O(1) bounds-checked lookup; never panics on negative or out-of-range index. | `v := dq.get(0) or 0` |
| `fn (d: Deque[T]) length() -> i64` | `d.length()` | Returns the number of elements in the deque. Guarantees: O(1) element count. | `n := dq.length()` |
| `fn (d: Deque[T]) is_empty() -> bool` | `d.is_empty()` | Returns `true` when the deque is empty. Guarantees: O(1) constant-time check. | `if dq.is_empty() { return }` |
| `fn (mut d: Deque[T]) clear()` | `d.clear()` | Removes every element from the deque. Guarantees: O(n) element destruction. | `dq.clear()` |

### `core:crypto/aes` (`aes`) — NIST FIPS 197 AES-256 Symmetric Encryption & GCM AEAD

- **Auto-Link Flags:** `(Header-only pure C++23)`
- **Overview:** Constant-time AES-256 block cipher implementation with Counter Mode (CTR) and Galois/Counter Mode (GCM) Authenticated Encryption with Associated Data (AEAD).

**Practical Example:**
```cf
package main

import "core:crypto/aes"
import "core:rand"

fn main() {
    key := rand.bytes(32)   // 256-bit AES key
    nonce := rand.bytes(12) // 96-bit standard GCM nonce
    secret := "Confidential credentials and token payload"
    aad := "tenant_id:prod_42"

    // Authenticated Encryption with Associated Data (GCM AEAD)
    res := try aes.encrypt_gcm(key, nonce, secret, aad)
    println("Ciphertext length: {} bytes, Tag: {:02x}", res.ciphertext.length(), res.tag[0])

    // Decrypt and verify cryptographic authenticity tag
    plain := try aes.decrypt_gcm(key, nonce, res.ciphertext, res.tag, aad)
    println("Authenticated decrypted plaintext: {}", plain)
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `aes.GcmResult` | struct | The output of AES-256-GCM encryption. Fields: `ciphertext: []byte`, `tag: []byte`. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn generate_key() -> []byte` | `cfire::aes::generate_key()` | Generates a 32-byte (256-bit) cryptographically secure AES-256 key from OS entropy. | `key := aes.generate_key()` |
| `fn encrypt(key: []byte, plaintext: []byte, aad: []byte = []) -> []byte!` | `cfire::aes::encrypt(key, pt, aad)` | Encrypts `plaintext` with AES-256-GCM using a fresh 12-byte random nonce and returns `[12-byte nonce || ciphertext || 16-byte tag]`. | `blob := try aes.encrypt(key, secret, aad)` |
| `fn decrypt(key: []byte, combined: []byte, aad: []byte = []) -> []byte!` | `cfire::aes::decrypt(key, combined, aad)` | Authenticates and decrypts a combined `[12-byte nonce || ciphertext || 16-byte tag]` AES-256-GCM payload. | `pt := try aes.decrypt(key, blob, aad)` |
| `fn encrypt_gcm(key: []byte, nonce: []byte, plaintext: []byte, aad: []byte = []) -> GcmResult!` | `cfire::aes::encrypt_gcm(key, nonce, pt, aad)` | Encrypts plaintext with AES-256-GCM AEAD, producing ciphertext and a 16-byte authentication tag. | `res := try aes.encrypt_gcm(key, nonce, secret, aad)` |
| `fn decrypt_gcm(key: []byte, nonce: []byte, ciphertext: []byte, tag: []byte, aad: []byte = []) -> []byte!` | `cfire::aes::decrypt_gcm(key, nonce, ct, tag, aad)` | Authenticates and decrypts AES-256-GCM ciphertext, failing if tag verification fails or data was tampered. | `pt := try aes.decrypt_gcm(key, nonce, res.ciphertext, res.tag, aad)` |
| `fn encrypt_ctr(key: []byte, iv: []byte, plaintext: []byte) -> []byte!` | `cfire::aes::encrypt_ctr(key, iv, pt)` | Encrypts plaintext using AES-256-CTR mode. | `ct := try aes.encrypt_ctr(key, iv, pt)` |
| `fn decrypt_ctr(key: []byte, iv: []byte, ciphertext: []byte) -> []byte!` | `cfire::aes::decrypt_ctr(key, iv, ct)` | Decrypts ciphertext using AES-256-CTR mode. | `pt := try aes.decrypt_ctr(key, iv, ct)` |
| `fn decrypt_gcm_str(key: []byte, nonce: []byte, ct: []byte, tag: []byte, aad: []byte = []) -> str!` | `cfire::aes::decrypt_gcm_str(key, nonce, ct, tag, aad)` | Decrypts an authenticated AES-GCM ciphertext and validates the tag, returning a UTF-8 string. | `pt := try aes.decrypt_gcm_str(key, nonce, ct, tag)` |

### `core:crypto/blake3` (`blake3`) — Cryptographic 256-Bit Digest (Alias)

- **Auto-Link Flags:** `(CommonCrypto / built-in)`
- **Overview:** Computes fast 256-bit cryptographic hex digests over byte slices (convenience alias for `core:crypto/sha256`).

**Practical Example:**
```cf
package main

import "core:crypto/blake3"

fn main() {
    blob := []byte("immutable chunk storage block 0x8842")
    hash := blake3.hash_hex(blob)
    println("Blake3 256-bit digest: {}", hash)
}
```

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn hash_hex(data: []byte) -> str` | `cfire::blake3::hash_hex(data)` | Returns a 64-character lowercase hex digest of `data`. | `digest := blake3.hash_hex(raw)` |

### `core:crypto/hmac` (`hmac`) — RFC 2104 HMAC-SHA256, RFC 5869 HKDF & PBKDF2-SHA256

- **Auto-Link Flags:** `(CommonCrypto / built-in)`
- **Overview:** Computes RFC 2104 keyed HMAC-SHA256 authentication digests, RFC 5869 HKDF-SHA256 derived keys, and RFC 8018 PBKDF2-HMAC-SHA256 password-derived keys.

**Practical Example:**
```cf
package main

import "core:crypto/hmac"

fn main() {
    secret_key := "super-secure-signing-secret"
    data := "tenant_id:42;session:8849"

    signature := hmac.sha256_hex(secret_key, data)
    println("HMAC-SHA256 signature: {}", signature)

    // Constant-time validation check prevents timing side-channel attacks
    is_valid := hmac.equal(signature, signature)
    println("Signature verified: {}", is_valid)
}
```

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn sha256_hex(key: str, data: str) -> str` | `cfire::hmac::sha256_hex(key, data)` | Returns a 64-character lowercase hex HMAC-SHA256 digest. | `sig := hmac.sha256_hex(secret, payload)` |
| `fn sha256_bytes(key: []byte, data: []byte) -> []byte` | `cfire::crypto::hmac_sha256(key, data)` | Computes HMAC-SHA256 over raw byte slices. | `mac := hmac.sha256_bytes(key, data)` |
| `fn verify(key: str, data: str, mac: str) -> bool` | `cfire::hmac::verify(key, data, mac)` | Verifies in constant time whether `mac` matches the computed HMAC-SHA256 hex digest of `data` under `key`. Guarantees: Constant-time full-buffer comparison (`hmac.equal`); prevents timing side channels. | `valid := hmac.verify(secret, payload, mac)` |
| `fn equal(a: str, b: str) -> bool` | `cfire::hmac::equal(a, b)` | Performs a constant-time equality check on two MAC digests to prevent timing attacks. Guarantees: Compares every byte without early return when lengths match; safe for secrets and authentication tags. | `ok := hmac.equal(sig1, sig2)` |
| `fn hkdf_sha256(ikm: []byte, salt: []byte = [], info: []byte = [], length: usize = 32) -> []byte` | `cfire::hmac::hkdf_sha256(ikm, salt, info, length)` | Derives cryptographic key material of `length` bytes using RFC 5869 HKDF-SHA256 Extract-and-Expand. | `key := hmac.hkdf_sha256(ikm, salt, info, 32)` |
| `fn hkdf_sha256_hex(ikm: str, salt: str = "", info: str = "", length: usize = 32) -> str` | `cfire::hmac::hkdf_sha256_hex(ikm, salt, info, length)` | Derives a hex-encoded key string using RFC 5869 HKDF-SHA256. | `khex := hmac.hkdf_sha256_hex(secret, "salt", "ctx", 32)` |
| `fn pbkdf2_sha256(password: str, salt: []byte, iterations: u32 = 600000, length: usize = 32) -> []byte` | `cfire::hmac::pbkdf2_sha256(password, salt, iterations, length)` | Derives a cryptographic key of `length` bytes from `password` and `salt` using RFC 8018 PBKDF2-HMAC-SHA256. | `key := hmac.pbkdf2_sha256(password, salt, 600000, 32)` |

### `core:crypto/sha256` (`sha256`) — Standard FIPS 180-4 SHA-256 Digest & CSPRNG

- **Auto-Link Flags:** `(CommonCrypto / built-in)`
- **Overview:** Computes NIST FIPS 180-4 SHA-256 digests and generates OS-backed cryptographically secure random bytes (`arc4random_buf` / `/dev/urandom`).

**Practical Example:**
```cf
package main

import "core:crypto/sha256"

fn main() {
    payload := "system_audit_transaction_event_2026"
    digest := sha256.hash_hex(payload)
    println("FIPS 180-4 SHA-256 Digest: {}", digest)
}
```

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn hash_hex(data: []byte) -> str` | `cfire::sha256::hash_hex(data)` | Returns a 64-character lowercase hex digest of `data`. | `digest := sha256.hash_hex(raw)` |
| `fn hash_bytes(data: []byte) -> []byte` | `cfire::sha256::hash_bytes(data)` | Returns 32-byte binary SHA-256 digest of `data`. | `b := sha256.hash_bytes(raw)` |
| `fn random_bytes(n: usize) -> []byte` | `cfire::sha256::random_bytes(n)` | Generates `n` cryptographically secure random bytes from the OS CSPRNG. | `nonce := sha256.random_bytes(12)` |
| `fn random_hex(n: usize = 32) -> str` | `cfire::sha256::random_hex(n)` | Generates `n` cryptographically secure random bytes encoded as a `2*n`-character lowercase hex string. | `token := sha256.random_hex(16)` |
| `fn hash_file_hex(path: str) -> str!` | `cfire::sha256::hash_file_hex(path)` | Computes the hex-encoded SHA-256 digest of a file on disk. | `h := try sha256.hash_file_hex("file.bin")` |

### `core:encoding/base64` (`base64`) — RFC 4648 Base64 & URL-Safe Encoding/Decoding

- **Auto-Link Flags:** `(header-only)`
- **Overview:** High-performance, zero-allocation Base64 and URL-safe Base64 encoder and decoder.

**Practical Example:**
```cf
package main

import "core:encoding/base64"

fn main() {
    credentials := "service_account:token_xyz_9988"
    encoded := base64.encode_str(credentials)
    println("Base64 encoded: {}", encoded)

    decoded := try base64.decode_str(encoded)
    println("Decoded text: {}", decoded)
}
```

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn encode(data: []byte, url_safe: bool = false) -> str` | `cfire::base64::encode(data, url_safe)` | Encodes binary byte slice into standard or URL-safe Base64 string. | `s := base64.encode(raw)` |
| `fn encode_str(s: str, url_safe: bool = false) -> str` | `cfire::base64::encode_str(s, url_safe)` | Encodes a UTF-8 text string into standard or URL-safe Base64. | `token := base64.encode_str("user:pass")` |
| `fn decode(s: str) -> []byte!` | `cfire::base64::decode(s)` | Decodes a Base64 string into binary bytes. | `bytes := try base64.decode(token)` |
| `fn decode_str(s: str) -> str!` | `cfire::base64::decode_str(s)` | Decodes a Base64 string into a UTF-8 text string. | `plain := try base64.decode_str(token)` |

### `core:encoding/csv` (`csv`) — RFC 4180 CSV Parsing & Stringification

- **Auto-Link Flags:** `(header-only)`
- **Overview:** RFC 4180 compliant CSV parser and serializer supporting multi-line quoted fields and comma escaping.

**Practical Example:**
```cf
package main

import "core:encoding/csv"

fn main() {
    csv_data := "service,region,qps\nauth,us-west-2,1450\napi,eu-central-1,4200\n"
    table := try csv.parse(csv_data)
    for row in table {
        println("Service: {}, Region: {}, QPS: {}", row[0], row[1], row[2])
    }

    // Serialize 2D slice back into RFC 4180 CSV
    rendered := csv.stringify(table)
    println("Output:\n{}", rendered)
}
```

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn parse(s: str) -> [][]str!` | `cfire::csv::parse(s)` | Parses an RFC 4180 CSV string into a 2D table of rows and columns, returning an `Error` on malformed or unclosed quotes. | `rows := try csv.parse(content)` |
| `fn stringify(rows: [][]str) -> str` | `cfire::csv::stringify(rows)` | Serializes a 2D table of strings into an RFC 4180 formatted CSV string. | `out := csv.stringify(rows)` |
| `fn read_all(path: str) -> [][]str!` | `cfire::csv::read_all(path)` | Reads an entire CSV file from disk and parses it into rows. | `table := try csv.read_all("data.csv")` |
| `fn write_all(path: str, rows: [][]str) -> void!` | `cfire::csv::write_all(path, rows)` | Serializes rows to CSV and writes to disk. | `try csv.write_all("report.csv", table)` |

### `core:encoding/hex` (`hex`) — Hexadecimal Encoding & Decoding

- **Auto-Link Flags:** `(header-only)`
- **Overview:** Encodes binary bytes to lowercase hexadecimal strings and decodes hex strings to byte buffers.

**Practical Example:**
```cf
package main

import "core:encoding/hex"

fn main() {
    binary_bytes := []byte([0xCA, 0xFE, 0xBA, 0xBE])
    hex_str := hex.encode(binary_bytes)
    println("Hexadecimal string: 0x{}", hex_str)

    restored := try hex.decode(hex_str)
    println("Restored byte length: {}", restored.length())
}
```

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn encode(data: []byte) -> str` | `cfire::hex::encode(data)` | Encodes binary bytes to lowercase hexadecimal string. | `h := hex.encode(digest)` |
| `fn encode_str(s: str) -> str` | `cfire::hex::encode_str(s)` | Encodes text characters to hexadecimal string. | `h := hex.encode_str("abc")` |
| `fn decode(s: str) -> []byte!` | `cfire::hex::decode(s)` | Decodes a hexadecimal string to binary bytes. | `buf := try hex.decode(h)` |
| `fn decode_str(s: str) -> str!` | `cfire::hex::decode_str(s)` | Decodes a hexadecimal string to a UTF-8 string. | `txt := try hex.decode_str(h)` |

### `core:fs` (`fs`) — Filesystem & Zero-Copy Byte I/O

- **Auto-Link Flags:** `(header-only)`
- **Overview:** Provides RAII file and directory utilities backed by `std::filesystem` and `std::vector<std::uint8_t>` with strict `_bytes` / `_text` symmetry.

**Practical Example:**
```cf
package main

import "core:fs"

fn main() {
    // 1. High-level one-shot file read and write
    try fs.write_text("config.ini", "workers=8\nport=9000\n")
    content := try fs.read_text("config.ini")
    println("Read configuration: {}", content)

    // 2. Streaming file operations with deterministic RAII defer
    mut file := try fs.open("service.log", fs.OpenMode::Append)
    defer file.close() // Closed deterministically on return

    _ = try file.write_text("[INFO] Worker subsystem initialized\n")
    try file.flush()
    offset := try file.tell()
    println("Log stream offset: {} bytes", offset)
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `fs.OpenMode` | enum | How `fs.open` opens a file. Variants: `Read`, `Write`, `Append`, `ReadWrite`. |
| `fs.SeekWhence` | enum | The origin for `file.seek`. Variants: `Start`, `Current`, `End`. |
| `fs.File` | handle | An unbuffered OS file handle, closed automatically when it goes out of scope. Guarantees: RAII wrapper around a POSIX/Win32 OS file handle; automatically closed on scope exit unless wrapping `stdin`/`stdout`/`stderr`. All multi-byte reads/writes handle partial transfers and `EINTR`. |
| `fs.FileInfo` | struct | File, directory, or symbolic link metadata returned by `fs.stat`. Fields: `size: u64`, `mtime_ms: i64`, `mode: u32`, `is_dir: bool`, `is_symlink: bool`. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn read_bytes(path: str) -> []byte!` | `cfire::fs::read_bytes(path)` | Reads an entire binary file into a byte buffer. Guarantees: Opens and reads the entire file without newline or UTF-8 translation; returns `Error` (`ERR_NOT_FOUND`, `ERR_PERMISSION`) if unreadable. | `raw := try fs.read_bytes("input.bin")` |
| `fn write_bytes(path: str, data: []byte) -> void!` | `cfire::fs::write_bytes(path, data)` | Writes a byte slice to disk (truncating any existing file). Guarantees: Loops across partial OS writes and `EINTR` until all bytes are written or an OS error occurs. | `try fs.write_bytes("out.bin", raw)` |
| `fn write_atomic(path: str, data: []byte) -> void!` | `cfire::fs::write_atomic(path, data)` | Atomically writes a byte slice via a sibling temp file, durable `sync()`, and `rename()`. | `try fs.write_atomic("state.bin", raw)` |
| `fn write_text_atomic(path: str, text: str) -> void!` | `cfire::fs::write_text_atomic(path, text)` | Atomically writes a UTF-8 string via a sibling temp file, durable `sync()`, and `rename()`. | `try fs.write_text_atomic("state.json", body)` |
| `fn append_bytes(path: str, data: []byte) -> void!` | `cfire::fs::append_bytes(path, data)` | Appends a byte slice to a file on disk (creating the file if it does not exist). Guarantees: Creates file if missing and appends atomically per write call, handling partial writes and `EINTR`. | `try fs.append_bytes("out.bin", raw)` |
| `fn read_text(path: str) -> str!` | `cfire::fs::read_text(path)` | Reads an entire UTF-8 text file into a `str`. Guarantees: Reads full file contents into memory (`Error` on missing/permission failure). | `txt := try fs.read_text("config.json")` |
| `fn write_text(path: str, text: str) -> void!` | `cfire::fs::write_text(path, text)` | Writes a UTF-8 string to disk. Guarantees: Creates or truncates target file and writes all bytes, looping on `EINTR` / partial writes. | `try fs.write_text("hello.txt", "sapphire")` |
| `fn append_text(path: str, text: str) -> void!` | `cfire::fs::append_text(path, text)` | Appends a UTF-8 string to a file on disk. Guarantees: Creates file if absent and appends all bytes across partial writes/`EINTR`. | `try fs.append_text("app.log", "started\n")` |
| `fn rename(from: str, to: str) -> void!` | `cfire::fs::rename(from, to)` | Renames or moves a file or directory (uses `MoveFileExW` with `MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH` on Windows). Guarantees: Same-filesystem atomic rename/replace (uses `MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH` on Windows). | `try fs.rename("tmp.bin", "final.bin")` |
| `fn mkdtemp(prefix: str = "cfire-") -> str!` | `cfire::fs::mkdtemp(prefix)` | Creates a unique temporary directory with the given filename `prefix` under the OS temp directory and returns its path. | `tmp := try fs.mkdtemp("work-")` |
| `fn copy_file(from: str, to: str) -> void!` | `cfire::fs::copy_file(from, to)` | Copies a file from `from` to `to` (overwriting `to` if it exists). | `try fs.copy_file("a.bin", "b.bin")` |
| `fn file_size(path: str) -> u64!` | `cfire::fs::file_size(path)` | Returns the size of a file in bytes. | `sz := try fs.file_size("input.bin")` |
| `fn open(path: str, mode: OpenMode = OpenMode::Read) -> File!` | `cfire::fs::open(path, mode)` | Opens a regular file (never directories) with specified mode (Read, Write, Append, ReadWrite) returning an unbuffered OS descriptor `File` handle. Guarantees: Rejects directories cleanly; returned `File` closes automatically on scope exit. Options: `path: str` (required): Filesystem path of the regular file to open. `mode: OpenMode` (default `OpenMode::Read`): Access mode (`Read`, `Write`, `Append`, or `ReadWrite`). | `mut f := try fs.open("log.txt", OpenMode::Append)` |
| `fn create_new(path: str, mode: u32 = 0o600) -> File!` | `cfire::fs::create_new(path, mode)` | Atomically creates a new file with `O_CREAT | O_EXCL` (`CREATE_NEW`), failing with `ERR_EXISTS` if it already exists. | `mut lock := try fs.create_new("vault.lock", 0o600)` |
| `fn stat(path: str) -> FileInfo!` | `cfire::fs::stat(path)` | Inspects metadata (`size`, `mtime_ms`, `mode`, `is_dir`, `is_symlink`) for a file, directory, or symlink. | `info := try fs.stat("config.json")` |
| `fn realpath(path: str) -> str!` | `cfire::fs::realpath(path)` | Resolves `.` / `..` segments and symbolic links to an existing canonical path. | `abs := try fs.realpath("./keys/../keys/id")` |
| `const ERR_EXISTS: i32` | `cfire::fs::ERR_EXISTS` | `Error.code()` value when a path already exists (`EEXIST`). | `if err.code() == fs.ERR_EXISTS { return error("already exists") }` |
| `const ERR_NOT_FOUND: i32` | `cfire::fs::ERR_NOT_FOUND` | `Error.code()` value when a file or directory does not exist (`ENOENT`). | `if err.code() == fs.ERR_NOT_FOUND { return }` |
| `const ERR_PERMISSION: i32` | `cfire::fs::ERR_PERMISSION` | `Error.code()` value on permission denial (`EACCES` / `EPERM`). | `if err.code() == fs.ERR_PERMISSION { return error("permission denied") }` |
| `fn (f: File) fd() -> i32` | `f.fd()` | Returns the underlying OS file descriptor (`-1` if closed). | `fd := f.fd()` |
| `fn (f: File) is_open() -> bool` | `f.is_open()` | Returns `true` if the file handle holds a valid open file descriptor. | `if f.is_open() { ... }` |
| `fn (f: File) is_tty() -> bool` | `f.is_tty()` | Returns `true` if the file stream refers to an interactive terminal. | `if os.stdout().is_tty() { ... }` |
| `fn (f: File) poll(timeout_ms: i64 = 0) -> bool` | `f.poll(timeout_ms)` | Polls the file stream for readability up to `timeout_ms` milliseconds (`EINTR`-safe). | `if r.poll(50) { ... }` |
| `fn (mut f: File) read_into(mut buf: []byte) -> usize!` | `f.read_into(buf)` | Reads up to `buf.length()` bytes from the file stream into `buf`. | `n := try f.read_into(mut buf)` |
| `fn (mut f: File) read_exact(exact_bytes: usize) -> []byte!` | `f.read_exact(exact_bytes)` | Reads exactly `exact_bytes` from the file stream or returns an error on premature EOF. | `hdr := try f.read_exact(8)` |
| `fn (mut f: File) read_bytes(max_bytes: usize = 67108864) -> []byte!` | `f.read_bytes(max_bytes)` | Reads up to `max_bytes` from the file stream into a new byte slice. | `chunk := try f.read_bytes(4096)` |
| `fn (mut f: File) read_text(max_bytes: usize = 67108864) -> str!` | `f.read_text(max_bytes)` | Reads up to `max_bytes` from the file stream as a UTF-8 string. | `body := try f.read_text()` |
| `fn (mut f: File) read_bytes_until(delim: byte, max_bytes: usize = 65536) -> []byte!` | `f.read_bytes_until(delim, max_bytes)` | Reads bytes from the file stream up to and including `delim` (or `max_bytes`). | `frame := try f.read_bytes_until(byte(0))` |
| `fn (mut f: File) read_text_until(delim: str, max_bytes: usize = 65536) -> str!` | `f.read_text_until(delim, max_bytes)` | Reads text from the file stream up to and including the first byte of `delim` (or `max_bytes`). | `line := try f.read_text_until("\n")` |
| `fn (mut f: File) read_line(max_bytes: usize = 65536) -> str?` | `f.read_line(max_bytes)` | Reads the next line from the file stream (stripping `\r\n` / `\n`), or `none` on EOF. | `line := f.read_line() or { return }` |
| `fn (mut f: File) read_lines() -> []str!` | `f.read_lines()` | Reads all remaining lines from the file stream into a string slice. | `lines := try f.read_lines()` |
| `fn (mut f: File) write_bytes(data: []byte) -> usize!` | `f.write_bytes(data)` | Writes all bytes in `data` to the file stream, looping across partial writes and `EINTR`. | `n := try f.write_bytes(raw)` |
| `fn (mut f: File) write_text(text: str) -> usize!` | `f.write_text(text)` | Writes a UTF-8 string to the file stream, looping across partial writes and `EINTR`. | `n := try f.write_text("header\n")` |
| `fn (mut f: File) seek(offset: i64, whence: SeekWhence = SeekWhence::Start) -> i64!` | `f.seek(offset, whence)` | Seeks within file to offset from Start, Current, or End. | `pos := try f.seek(0, SeekWhence::Start)` |
| `fn (mut f: File) tell() -> i64!` | `f.tell()` | Returns current byte offset within file stream. | `pos := try f.tell()` |
| `fn (mut f: File) flush() -> void!` | `f.flush()` | Flushes C stdio buffers (`stdout`/`stderr`) when wrapping standard descriptors (`fs.File` is otherwise an unbuffered OS descriptor; use `sync()` to flush OS buffers to storage). | `try os.stdout().flush()` |
| `fn (mut f: File) sync() -> void!` | `f.sync()` | Flushes OS buffers for this file to durable storage (`F_FULLFSYNC`/`fsync`/`FlushFileBuffers`). | `try f.sync()` |
| `fn (mut f: File) close() -> void` | `f.close()` | Closes open file handle. | `f.close()` |
| `fn dirname(path: str) -> str` | `cfire::fs::dirname(path)` | Returns directory portion of a filesystem path. | `dir := fs.dirname("/a/b/c.txt")` |
| `fn basename(path: str) -> str` | `cfire::fs::basename(path)` | Returns file name portion of a filesystem path. | `name := fs.basename("/a/b/c.txt")` |
| `fn extension(path: str) -> str` | `cfire::fs::extension(path)` | Returns file extension including leading dot. | `ext := fs.extension("main.cf")` |
| `fn with_ext(path: str, ext: str) -> str` | `cfire::fs::with_ext(path, ext)` | Returns path with its filename extension replaced. | `out := fs.with_ext("main.cf", ".o")` |
| `fn exists(path: str) -> bool` | `cfire::fs::exists(path)` | Returns `true` if the path exists on disk. | `if fs.exists("build.cf") { ... }` |
| `fn is_dir(path: str) -> bool` | `cfire::fs::is_dir(path)` | Returns `true` if `path` exists and is a directory. | `if fs.is_dir("src") { ... }` |
| `fn is_file(path: str) -> bool` | `cfire::fs::is_file(path)` | Returns `true` if `path` exists and is a regular file. | `if fs.is_file("build.cf") { ... }` |
| `fn mkdir_all(path: str) -> void!` | `cfire::fs::mkdir_all(path)` | Recursively creates a directory and all parent directories. | `try fs.mkdir_all(".cfire/cache")` |
| `fn remove(path: str) -> void!` | `cfire::fs::remove(path)` | Removes a file or directory tree recursively. | `try fs.remove("tmp_dir")` |
| `fn remove_all(path: str) -> void!` | `cfire::fs::remove_all(path)` | Recursively removes a file or directory tree (alias of `fs.remove`). | `try fs.remove_all("tmp_dir")` |
| `fn list_dir(path: str) -> []str!` | `cfire::fs::list_dir(path)` | Lists sorted filenames inside a directory. | `entries := try fs.list_dir("examples")` |

### `core:json` (`json`) — Compile-Time SIMD JSON Reflection & Dynamic DOM

- **Auto-Link Flags:** `-lsimdjson (or header-only)`
- **Overview:** Uses `json:"..."` struct tags (with automatic field-name fallback and `T?` optional field support) to emit specialized `simdjson::ondemand` parsers and fast `std::format` serializers with zero runtime reflection overhead, along with a zero-dependency dynamic DOM `json.Value`.

**Practical Example:**
```cf
package main

import "core:json"

type ServiceMetric struct {
    service: str  `json:"service"`
    latency: f64  `json:"latency_ms"`
    healthy: bool `json:"healthy"`
}

fn main() {
    // 1. Zero-overhead SIMD deserialization using compile-time struct tags
    payload := `{"service":"auth","latency_ms":1.42,"healthy":true}`
    m := try json.parse[ServiceMetric](payload)
    println("Service={}, Latency={}ms, Healthy={}", m.service, m.latency, m.healthy)

    // 2. High-speed JSON serialization
    serialized := json.stringify(m)
    println("Serialized output: {}", serialized)

    // 3. Dynamic DOM for arbitrary or schemaless JSON
    mut doc := try json.parse_dynamic(`{"tags":["systems","c++23"],"cluster":{"nodes":3}}`)
    println("Cluster nodes: {}", doc.get("cluster").get("nodes").as_int())
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `json.Value` | handle | A parsed JSON value of any shape, from `json.parse_dynamic`; inspect it with its methods. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn parse[T](payload: []byte | str) -> T!` | `cfire::json::parse<T>(payload)` | Parses UTF-8 JSON into a struct `T` using `simdjson::ondemand`. Guarantees: Uses compile-time field reflection + `simdjson::ondemand`; validates `T?` vs required fields and `validate:"..."` constraints, returning `Error` on malformed JSON or constraint failure. | `cfg := try json.parse[Config](raw)` |
| `fn stringify[T](val: T) -> str` | `cfire::json::stringify<T>(val)` | Serializes a struct `T` (`str`, `u64`, `i64`, `i32`, `f64`, `bool`, `T?`, slices, nested structs) into a JSON string. Guarantees: Compile-time serializer; rejects unsupported field types (maps, closures, smart pointers) unless tagged `` `json:"-"` `` (`cfire/JSON-UNSUPPORTED-TYPE`). | `payload := json.stringify(metric)` |
| `fn schema[T]() -> str` | `cfire::json::schema<T>()` | Generates a Draft 2020-12 / OpenAI Strict Mode / MCP JSON Schema string for struct `T` using `json:"..."` and `desc:"..."` tags. Guarantees: Deterministic JSON Schema string generated directly from compile-time struct reflection and field tags; never fails. | `s := json.schema[SearchTool]()` |
| `fn escape_string(s: str) -> str` | `cfire::json::escape_string(s)` | Escapes quotes, backslashes, and control characters for JSON strings. | `esc := json.escape_string(raw_txt)` |
| `fn parse_dynamic(payload: str) -> Value!` | `cfire::json::parse_dynamic(payload)` | Parses arbitrary JSON into a recursive dynamic DOM `Value`. | `v := try json.parse_dynamic(raw)` |
| `fn stringify_dynamic(val: Value, indent: i32 = 0) -> str` | `cfire::json::stringify_dynamic(val, indent)` | Serializes a dynamic DOM `Value` into compact or indented JSON. | `s := json.stringify_dynamic(v, 2)` |

### `core:keychain` (`keychain`) — Native OS Credential Keychain & Apple Biometric Auth

- **Auto-Link Flags:** `-framework Security -lobjc (macOS/iOS) / libsecret (Linux) / Advapi32 (Windows)`
- **Overview:** Cross-platform OS credential storage backed by `Security.framework` (`SecItemAdd` / `SecItemCopyMatching` / `SecItemDelete`) on macOS & iOS, `libsecret` (`secret-tool`) on Linux, and Windows Credential Manager (`CredWriteW` / `CredReadW`) on Windows, plus Face ID / Touch ID and device passcode user-presence verification via Apple `LocalAuthentication`.

**Practical Example:**
```cf
package main

import "core:keychain"

fn main() {
    try keychain.set("dev.flint.ssh", "vault-key", "super-secret-token")
    secret := try keychain.get("dev.flint.ssh", "vault-key")
    println("Retrieved secret length: {}", secret.length())
    try keychain.delete_password("dev.flint.ssh", "vault-key")
}
```

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn set(service: str, account: str, secret: str) -> void!` | `cfire::keychain::set(service, account, secret)` | Stores or updates a generic password for `(service, account)` in the OS keychain. | `try keychain.set("dev.flint.vault", "master", token)` |
| `fn get(service: str, account: str) -> str!` | `cfire::keychain::get(service, account)` | Retrieves the secret stored for `(service, account)` from the OS keychain. | `sec := try keychain.get("dev.flint.vault", "master")` |
| `fn delete_password(service: str, account: str) -> void!` | `cfire::keychain::delete_password(service, account)` | Removes the credential entry for `(service, account)` from the OS keychain. | `try keychain.delete_password("dev.flint.vault", "master")` |
| `fn authenticate_biometric(reason: str, allow_passcode: bool = true) -> bool!` | `cfire::keychain::authenticate_biometric(reason, allow_passcode)` | Prompts for Face ID / Touch ID (with optional device passcode fallback when `allow_passcode` is `true`) via Apple `LocalAuthentication`; returns `Err` on unsupported platforms or when invoked on a GUI main thread. | `ok := try keychain.authenticate_biometric("Unlock vault", allow_passcode: true)` |

### `core:log` (`log`) — Structured Leveled Logging

- **Auto-Link Flags:** `(header-only)`
- **Overview:** Leveled logging (`debug`, `info`, `warn`, `error`) with `Level` (`Debug`, `Info`, `Warn`, `Error`), `Format` (`Text`, `Json`), and structured key-value attributes.

**Practical Example:**
```cf
package main

import "core:log"

fn main() {
    log.set_level(log.Level::Debug)
    log.set_format(log.Format::Json) // Output format: Text or Json

    // Leveled structured logging with key-value attributes
    log.info("service worker started", "port", "8080", "cluster", "prod-us-east")
    log.warn("memory threshold reached", "usage_pct", "84", "threshold", "80")
    log.error("database pool exhausted", "active_conns", "100", "pool_size", "100")
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `log.Level` | enum | Minimum severity for `log.set_level`. Variants: `Debug`, `Info`, `Warn`, `Error`. |
| `log.Format` | enum | Output format for `log.set_format`. Variants: `Text`, `Json`. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn set_level(l: Level)` | `cfire::log::set_level(l)` | Sets the minimum logging severity threshold (`log.Level::Debug`, `Info`, `Warn`, `Error`). | `log.set_level(log.Level::Debug)` |
| `fn get_level() -> Level` | `cfire::log::get_level()` | Returns the current minimum logging severity threshold. | `lvl := log.get_level()` |
| `fn set_format(f: Format)` | `cfire::log::set_format(f)` | Sets the log output format (`log.Format::Text` or `log.Format::Json`). | `log.set_format(log.Format::Json)` |
| `fn get_format() -> Format` | `cfire::log::get_format()` | Returns the current log output format. | `fmt := log.get_format()` |
| `fn debug(msg: str, ...attrs: any)` | `cfire::log::debug(msg, ...)` | Logs a debug message with optional key-value attribute pairs. | `log.debug("cache miss", "key", "user:1")` |
| `fn info(msg: str, ...attrs: any)` | `cfire::log::info(msg, ...)` | Logs an informational message with optional key-value attribute pairs. | `log.info("server listening", "port", 8080)` |
| `fn warn(msg: str, ...attrs: any)` | `cfire::log::warn(msg, ...)` | Logs a warning message with optional key-value attribute pairs. | `log.warn("rate limit reached", "client", ip)` |
| `fn error(msg: str, ...attrs: any)` | `cfire::log::error(msg, ...)` | Logs an error message with optional key-value attribute pairs. | `log.error("database connection failed", "db", name)` |

### `core:math` (`math`) — Math Constants & Multi-Input Functions

- **Auto-Link Flags:** `(header-only)`
- **Overview:** Mathematical constants (`math.PI`, `math.E`, `math.TAU`, `math.SQRT_2`, `math.LN_2`, `math.LN_10`) and functions with no natural receiver (`atan2`, `hypot`, `gcd`, `lcm`). Single-value operations are methods on the number itself (`x.abs()`, `f.sqrt()`, `x.clamp(lo, hi)`, `a.checked_add(b)`); type limits and parsing are associated with the type (`i32.MAX`, `f64.NAN`, `i32.parse(s)`). See the builtin method reference.

**Practical Example:**
```cf
package main

import "core:math"

fn main() {
    bounded := (3.14159).clamp(0.0, 1.0)
    hypot := (3.0 * 3.0 + 4.0 * 4.0).sqrt()
    println("Clamped: {}, Hypot: {}", bounded, hypot)
}
```

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `const PI: f64` | `cfire::math::PI` | Ratio of a circle's circumference to its diameter (π). | `area := math.PI * r * r` |
| `const E: f64` | `cfire::math::E` | Euler's number (e). | `y := math.E.powi(2)` |
| `const TAU: f64` | `cfire::math::TAU` | Full turn in radians (2π). | `step := math.TAU / f64(n)` |
| `const SQRT_2: f64` | `cfire::math::SQRT_2` | Square root of 2. | `d := side * math.SQRT_2` |
| `const LN_2: f64` | `cfire::math::LN_2` | Natural logarithm of 2. | `bits := x.ln() / math.LN_2` |
| `const LN_10: f64` | `cfire::math::LN_10` | Natural logarithm of 10. | `d := x.ln() / math.LN_10` |
| `fn atan2(y: f64, x: f64) -> f64` | `cfire::math::atan2(y, x)` | Angle of the point `(x, y)` from the positive x-axis, in radians (`-π..=π`). | `heading := math.atan2(dy, dx)` |
| `fn hypot(x: f64, y: f64) -> f64` | `cfire::math::hypot(x, y)` | `sqrt(x*x + y*y)` without intermediate overflow or underflow. | `dist := math.hypot(dx, dy)` |
| `fn gcd(a: i64, b: i64) -> i64` | `cfire::math::gcd(a, b)` | Greatest common divisor (non-negative); `gcd(0, 0) == 0`. Panics for the minimum `i64`. Guarantees: O(log min(|a|, |b|)). Result is always `>= 0`; panics if `a == i64.MIN` or `b == i64.MIN` (`|MIN|` unrepresentable). | `g := math.gcd(12, 18)` |
| `fn lcm(a: i64, b: i64) -> i64` | `cfire::math::lcm(a, b)` | Least common multiple (non-negative); panics on overflow. Guarantees: O(log min(|a|, |b|)). Result is always `>= 0` (`0` if either input is `0`); panics on `i64` overflow. | `l := math.lcm(4, 6)` |
| `fn lerp(a: f64, b: f64, t: f64) -> f64` | `cfire::math::lerp(a, b, t)` | Linearly interpolates `a + (b - a) * t` (`f32` or `f64`). | `v := math.lerp(0.0, 10.0, 0.25)` |
| `fn inv_lerp(a: f64, b: f64, v: f64) -> f64` | `cfire::math::inv_lerp(a, b, v)` | Inverse linear interpolation `(v - a) / (b - a)` (returns `0` when `a == b`). | `t := math.inv_lerp(0.0, 10.0, 2.5)` |
| `fn smoothstep(edge0: f64, edge1: f64, x: f64) -> f64` | `cfire::math::smoothstep(edge0, edge1, x)` | Hermite smoothstep interpolation in `[0, 1]` between `edge0` and `edge1`. | `s := math.smoothstep(0.0, 1.0, 0.5)` |
| `fn remap(v: f64, in_lo: f64, in_hi: f64, out_lo: f64, out_hi: f64) -> f64` | `cfire::math::remap(v, in_lo, in_hi, out_lo, out_hi)` | Maps `v` linearly from `[in_lo, in_hi]` to `[out_lo, out_hi]`. | `y := math.remap(0.5, 0.0, 1.0, 10.0, 20.0)` |

### `core:net` (`net`) — POSIX BSD TCP Sockets & Loopback Networking

- **Auto-Link Flags:** `(POSIX sockets)`
- **Overview:** RAII TCP client, listener, and connected socketpair handles backed by BSD `AF_INET` / `AF_UNIX` sockets with non-blocking `poll` timeouts and strict `_bytes` / `_text` I/O symmetry.

**Practical Example:**
```cf
package main

import "core:net"

fn main() {
    // 1. Bind loopback TCP listener on an ephemeral port (0)
    mut ln := try net.listen(port: 0)
    port := ln.port()
    println("Listening on 127.0.0.1:{}", port)

    // 2. Connect client TCP socket
    mut client := try net.connect("127.0.0.1", port)
    _ = try client.write_text("PING\n")

    // 3. Accept incoming connection and read data
    mut conn := try ln.accept()
    msg := try conn.read_text(max_bytes: 64)
    println("Server received payload: {}", msg)
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `net.TcpListener` | handle | A listening TCP socket; `accept()` returns a `TcpConn` per client. |
| `net.TcpConn` | handle | A connected TCP stream, closed when it goes out of scope. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn listen(port: u16 = 0, host: str = "0.0.0.0") -> TcpListener!` | `cfire::net::listen(port, host)` | Binds a TCP listener on `host:port` (`0` picks an ephemeral port; the default host is every interface). | `mut ln := try net.listen(0)` |
| `fn (ln: TcpListener) port() -> u16` | `ln.port()` | Returns the bound TCP port. | `p := ln.port()` |
| `fn (mut ln: TcpListener) accept() -> TcpConn!` | `ln.accept()` | Accepts an incoming TCP connection with a safe poll timeout. | `mut conn := try ln.accept()` |
| `fn connect(host: str, port: u16) -> TcpConn!` | `cfire::net::connect(host, port)` | Connects a `TcpConn` to `host:port`. | `mut c := try net.connect("127.0.0.1", p)` |
| `fn socketpair() -> (TcpConn, TcpConn)!` | `cfire::net::socketpair()` | Creates a connected pair of full-duplex `TcpConn` stream sockets. | `(mut a, mut b) := try net.socketpair()` |
| `fn (c: TcpConn) remote_addr() -> str` | `c.remote_addr()` | The peer address of an accepted connection (`203.0.113.7`, `2001:db8::1`; IPv4-mapped IPv6 peers are reported as IPv4), or the host a client connection dialed. | `println("client {}", conn.remote_addr())` |
| `fn (c: TcpConn) fd() -> i32` | `c.fd()` | Returns the underlying socket file descriptor (`-1` if closed). | `fd := conn.fd()` |
| `fn (c: TcpConn) is_open() -> bool` | `c.is_open()` | Returns `true` if the socket connection is open. | `if conn.is_open() { ... }` |
| `fn (c: TcpConn) poll(timeout_ms: i64 = 0) -> bool` | `c.poll(timeout_ms)` | Polls the socket for readability up to `timeout_ms` milliseconds (`EINTR`-safe). | `if conn.poll(50) { ... }` |
| `fn (mut c: TcpConn) write_bytes(payload: []byte) -> usize!` | `c.write_bytes(payload)` | Writes all bytes in `payload` to the TCP/TLS connection, looping across partial sends and `EINTR`. | `_ = try c.write_bytes(raw)` |
| `fn (mut c: TcpConn) write_text(text: str) -> usize!` | `c.write_text(text)` | Writes a UTF-8 string to the TCP/TLS connection, looping across partial sends and `EINTR`. | `_ = try c.write_text("PING\n")` |
| `fn (mut c: TcpConn) read_into(mut buf: []byte) -> usize!` | `c.read_into(buf)` | Reads up to `buf.length()` bytes from the socket into `buf` (`EINTR`-safe). | `n := try conn.read_into(mut buf)` |
| `fn (mut c: TcpConn) read_bytes(max_bytes: usize = 4096) -> []byte!` | `c.read_bytes(max_bytes)` | Reads up to `max_bytes` from the socket into a new byte slice. | `pkt := try conn.read_bytes(256)` |
| `fn (mut c: TcpConn) read_exact(exact_bytes: usize) -> []byte!` | `c.read_exact(exact_bytes)` | Reads exactly `exact_bytes` from the socket or returns an error on premature EOF. | `hdr := try conn.read_exact(8)` |
| `fn (mut c: TcpConn) read_text(max_bytes: usize = 4096) -> str!` | `c.read_text(max_bytes)` | Reads up to `max_bytes` from the socket as a UTF-8 string. | `msg := try conn.read_text(64)` |
| `fn (mut c: TcpConn) read_bytes_until(delim: byte, max_bytes: usize = 65536) -> []byte!` | `c.read_bytes_until(delim, max_bytes)` | Reads bytes from the socket up to and including `delim` (or `max_bytes`). | `frame := try conn.read_bytes_until(byte(0))` |
| `fn (mut c: TcpConn) read_text_until(delim: str, max_bytes: usize = 65536) -> str!` | `c.read_text_until(delim, max_bytes)` | Reads text from the socket up to and including the first byte of `delim` (or `max_bytes`). | `line := try conn.read_text_until("\n")` |
| `fn (mut c: TcpConn) read_line(max_bytes: usize = 65536) -> str?` | `c.read_line(max_bytes)` | Reads a newline-delimited line up to `max_bytes` from the socket, or `none` on EOF. | `line := conn.read_line() or { return }` |
| `fn (mut c: TcpConn) set_timeout_ms(ms: i32) -> void` | `c.set_timeout_ms(ms)` | Sets socket read/write timeout in milliseconds (`0` for blocking). | `conn.set_timeout_ms(5000)` |
| `fn (mut c: TcpConn) close() -> void` | `c.close()` | Closes the TCP socket connection. | `conn.close()` |

### `core:net/http` (`http`) — HTTP/1.1 & HTTPS Client, Server & Router

- **Auto-Link Flags:** `(POSIX sockets + TLS)`
- **Overview:** RFC 9112 HTTP/1.1 & HTTPS client (`get`, `post`, `request`), wire parser (`parse_request`), response serializer (`Response`), HTTP/HTTPS server (`make(http.Server, port)`, `make(http.Server, port, tls: http.TlsConfig{...})`, per-connection `http.ServerLimits`), and request router (`make_router`) with integrated WebSocket route upgrade (`Router.ws`).

**Practical Example:**
```cf
package main

import "core:net/http"
import "core:json"

type HealthStatus struct {
    status: str `json:"status"`
    uptime: i64 `json:"uptime_sec"`
}

fn main() {
    // 1. HTTP GET client request with custom headers
    headers := { "User-Agent": "cfire-service/1.0", "Accept": "application/json" }
    resp := try http.get("http://127.0.0.1:8080/health", headers: headers)
    if resp.status_code == 200 {
        h := try json.parse[HealthStatus](resp.body)
        println("Service status: {}, uptime: {}s", h.status, h.uptime)
    }

    // 2. Build independent HTTP router with path parameters
    mut router := make(http.Router)
    router.get("/health", |req| {
        return http.Response.json(200, "{\"status\":\"healthy\",\"uptime_sec\":120}")
    })
    router.get("/users/:id", |req| {
        return http.Response.text(200, "User: " + req.param("id"))
    })

    // 3. Serve requests using the router
    mut server := try make(http.Server, port: 8080)
    server.serve_in_background(router)
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `http.Request` | struct | An HTTP request, as a handler receives it or as you build one to send. Fields: `remote_addr: str`, `method: str`, `path: str`, `raw_query: str`, `query_params: map[str]str`, `headers: map[str]str`, `params: map[str]str`, `body: str`. |
| `http.Response` | struct | An HTTP response; build one with `http.Response.text`, `.json`, `.html` or `.redirect`. Fields: `status: i32`, `status_code: i32`, `status_text: str`, `headers: map[str]str`, `body: str`. |
| `http.Router` | handle | Maps method and path patterns to handlers; registering a route returns the router, so calls chain. Guarantees: Fluent builder registering HTTP routes and WebSocket upgrade endpoints; exact/parametric matching (`:id`, `*path`) without heap allocation per route dispatch. |
| `http.HttpServer` | handle | An HTTP server bound to a port (`make(http.Server, port)`); `serve_in_background` runs it and `stop` ends it. Guarantees: Event-loop accept/keep-alive scheduler + bounded worker pool (`ServerLimits`); worker handlers execute concurrently across connections, so shared mutable state must use `core:sync`. |
| `http.Server` | handle | The name `make(http.Server, port)` constructs; the same type as `http.HttpServer`. Guarantees: Event-loop accept/keep-alive scheduler + bounded worker pool (`ServerLimits`); call `stop()` before exit or let scope drop shut workers down cleanly. |
| `http.SseEvent` | struct | One server-sent event. Fields: `event: str`, `data: str`, `id: str`. |
| `http.ServerLimits` | struct | Per-connection limits for `http.Server` (with keep-alive and event-loop limits); pass to `server.set_limits(...)`. The server waits on idle and slow connections in an event loop, so `workers` is only how many handlers run at once; `workers = 0` keeps the default (twice the core count, at least 4). An idle keep-alive connection closes after `keepalive_timeout_ms` (0 turns keep-alive off) or after `max_requests_per_conn` requests. Each WebSocket session runs on its own thread, up to `max_websockets`. Over `max_connections` open connections or `max_pending` requests waiting for a worker, a client gets 503. Fields: `header_timeout_ms: i32`, `body_timeout_ms: i32`, `max_body_bytes: usize`, `workers: usize`, `max_pending: usize`, `keepalive_timeout_ms: i32`, `max_requests_per_conn: usize`, `max_websockets: usize`, `max_connections: usize`. |
| `http.TlsConfig` | struct | Server certificate for `make(http.Server, port, tls: ...)`: set `cert_file`/`key_file`, or `cert_pem`/`key_pem` for in-memory PEM. Fields: `cert_file: str`, `key_file: str`, `cert_pem: str`, `key_pem: str`. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn get(url: str, headers: map[str]str = {}, verify_peer: bool = true, timeout_ms: i64 = 30000, max_response_bytes: usize = 0) -> Response!` | `cfire::http::get(url, headers, verify_peer, timeout_ms, max_response_bytes)` | Executes an HTTP or HTTPS GET request against a target URL within the end-to-end `timeout_ms` deadline (`0` disables) and optional `max_response_bytes` cap (`0` disables). Guarantees: Uses OpenSSL on `https://`; validates certificates by default. Options: `url: str` (required): Target `http://` or `https://` URL (redirects resolved when supported by transport). `headers: map[str]str` (default `{}`): Optional extra HTTP request headers. `verify_peer: bool` (default `true`): Enforces TLS X.509 certificate + hostname validation on `https://` requests; disable only for local self-signed tests. `timeout_ms: i64` (default `30000`): End-to-end request deadline in milliseconds (`0` disables timeout). `max_response_bytes: usize` (default `0`): Maximum permitted response body size in bytes (`0` disables cap). | `resp := try http.get("https://127.0.0.1:8443/health", {}, false, timeout_ms: 5000)` |
| `fn post(url: str, body: str, content_type: str = "application/json", headers: map[str]str = {}, verify_peer: bool = true, timeout_ms: i64 = 30000, max_response_bytes: usize = 0) -> Response!` | `cfire::http::post(url, body, content_type, headers, verify_peer, timeout_ms, max_response_bytes)` | Executes an HTTP or HTTPS POST request with payload body within `timeout_ms` (`0` disables) and optional `max_response_bytes` cap (`0` disables). Guarantees: Sends `Content-Type: <content_type>` along with `headers` within `timeout_ms`. Options: `url: str` (required): Target `http://` or `https://` endpoint URL. `body: str` (required): Request payload bytes sent as the POST body. `content_type: str` (default `"application/json"`): Value of the `Content-Type` header. `headers: map[str]str` (default `{}`): Optional additional HTTP request headers. `verify_peer: bool` (default `true`): Enforces TLS certificate validation on `https://` connections. `timeout_ms: i64` (default `30000`): End-to-end request deadline in milliseconds (`0` disables timeout). `max_response_bytes: usize` (default `0`): Maximum response body size in bytes (`0` disables cap). | `resp := try http.post("http://127.0.0.1:8080/items", "{\"id\": 1}")` |
| `fn request(method: str, url: str, body: str = "", content_type: str = "", headers: map[str]str = {}, verify_peer: bool = true, ca_file: str = "", timeout_ms: i64 = 30000, max_response_bytes: usize = 0) -> Response!` | `cfire::http::request(method, url, body, content_type, headers, verify_peer, ca_file, timeout_ms, max_response_bytes)` | Executes an arbitrary HTTP or HTTPS request (PUT, DELETE, PATCH, etc.) within `timeout_ms` (`0` disables) and optional `max_response_bytes` cap (`0` disables). | `resp := try http.request("DELETE", "http://127.0.0.1:8080/items/1")` |
| `fn post_sse(url: str, body: str, headers: map[str]str = {}, on_event: fn(SseEvent) -> bool, verify_peer: bool = true, ca_file: str = "", timeout_ms: i64 = 30000) -> Response!` | `cfire::http::post_sse(url, body, headers, on_event, verify_peer, ca_file, timeout_ms)` | Streams an HTTP/HTTPS POST response using Server-Sent Events (`text/event-stream`) and chunked transfer encoding, invoking `on_event` for each event. Guarantees: Stops early and returns cleanly when `on_event` returns `false`. Options: `url: str` (required): Target SSE endpoint URL. `body: str` (required): POST payload sent when opening the stream. `headers: map[str]str` (default `{}`): Optional HTTP request headers. `on_event: fn(SseEvent) -> bool` (required): Callback invoked for each decoded `SseEvent`; return `false` to abort streaming early. `verify_peer: bool` (default `true`): Enforces TLS certificate validation on `https://` connections. `ca_file: str` (default `""`): Optional PEM CA bundle file used to verify the server certificate. `timeout_ms: i64` (default `30000`): Idle/request timeout in milliseconds (`0` disables timeout). | `try http.post_sse(url, payload, headers, |ev| { print("{}", ev.data); return true })` |
| `fn serve_in_background(port: u16, handler: fn(Request) -> Response | Router, tls: TlsConfig = {}, host: str = "0.0.0.0") -> HttpServer!` | `cfire::http::serve_in_background(port, handler, tls, host)` | Binds a server on `host:port`, starts its background event loop, and returns the live `HttpServer` handle. | `mut srv := try http.serve_in_background(0, router, host: "127.0.0.1")` |
| `fn make(port: u16 = 0, tls: TlsConfig = {}, host: str = "0.0.0.0") -> HttpServer!` | `cfire::http::make_server(port, tls, host)` | `make(http.Server, port)` creates an HTTP server listening on `host:port` (`0` picks an ephemeral port); `make(http.Server, port, tls: http.TlsConfig{cert_file: c, key_file: k})` serves HTTPS, and `host: "127.0.0.1"` restricts binding to loopback. Guarantees: Port `0` picks an OS-assigned ephemeral port queryable via `.port()`. Options: `port: u16` (default `0`): TCP port to bind (`0` lets the OS choose an available ephemeral port). `tls: TlsConfig` (default `{}`): Optional `http.TlsConfig` enabling HTTPS with disk files or in-memory PEM certs. `host: str` (default `"0.0.0.0"`): Local interface IP to bind (`"127.0.0.1"` restricts to loopback). | `mut srv := try make(http.Server, 8443, tls: http.TlsConfig{cert_file: "cert.pem", key_file: "key.pem"}, host: "127.0.0.1")` |
| `fn make() -> Router` | `cfire::http::make_router()` | `make(http.Router)` creates an independent HTTP & WebSocket request router supporting path parameters (`:id`) and wildcards (`*path`). | `mut router := make(http.Router)` |
| `fn parse_request(raw: str) -> Request!` | `cfire::http::parse_request(raw)` | Parses raw HTTP/1.1 wire text into a structured Request model. | `req := try http.parse_request(raw_text)` |
| `fn Response.text(code: i32, payload: str) -> Response` | `cfire::http::Response::text(code, payload)` | Creates an HTTP Response with text/plain content-type and standard status reason. | `return http.Response.text(200, "OK")` |
| `fn Response.json(code: i32, json_str: str) -> Response` | `cfire::http::Response::json(code, json_str)` | Creates an HTTP Response with application/json content-type. | `return http.Response.json(200, "{\"status\":\"ok\"}")` |
| `fn Response.html(code: i32, html: str) -> Response` | `cfire::http::Response::html(code, html)` | Creates an HTTP Response with text/html content-type. | `return http.Response.html(200, "<h1>Hello</h1>")` |
| `fn Response.redirect(location: str, code: i32 = 302) -> Response` | `cfire::http::Response::redirect(location, code)` | Creates an HTTP redirect Response setting Location header. | `return http.Response.redirect("/login", 302)` |
| `fn (mut r: Response) set_header(key: str, val: str) -> void` | `r.set_header(key, val)` | Sets or replaces an HTTP response header. | `res.set_header("Content-Type", "text/event-stream")` |
| `fn (mut r: Router) get(pattern: str, handler: fn(Request) -> Response) -> Router` | `r.get(pattern, handler)` | Registers an HTTP GET route with optional path parameters (`:id`) or wildcards (`*path`). | `r.get("/users/:id", |req| http.Response.text(200, req.param("id")))` |
| `fn (mut r: Router) post(pattern: str, handler: fn(Request) -> Response) -> Router` | `r.post(pattern, handler)` | Registers an HTTP POST route handler. | `r.post("/items", |req| http.Response.json(201, "{}"))` |
| `fn (mut r: Router) put(pattern: str, handler: fn(Request) -> Response) -> Router` | `r.put(pattern, handler)` | Registers an HTTP PUT route handler. | `r.put("/items/:id", |req| http.Response.json(200, req.body))` |
| `fn (mut r: Router) delete_(pattern: str, handler: fn(Request) -> Response) -> Router` | `r.delete_(pattern, handler)` | Registers an HTTP DELETE route handler. | `r.delete_("/items/:id", |req| http.Response.text(204, ""))` |
| `fn (mut r: Router) ws(pattern: str, handler: fn(Request, mut websocket.Conn) -> void) -> Router` | `r.ws(pattern, handler)` | Registers a WebSocket route that automatically upgrades matching HTTP requests and invokes `handler(req, mut ws)`. | `r.ws("/chat/:room", |req, mut ws| { ... })` |
| `fn (r: Router) dispatch(req: Request) -> Response` | `r.dispatch(req)` | Dispatches an HTTP request through the router in-memory without open network sockets. | `res := router.dispatch(test_req)` |
| `fn (mut r: Router) use(mw: fn(mut Request) -> Response?) -> Router` | `r.use(mw)` | Registers pre-routing middleware that can short-circuit or validate HTTP and WebSocket upgrade requests. | `r.use(|req| { return None })` |
| `type ServerLimits struct { header_timeout_ms: i32 = 10000, body_timeout_ms: i32 = 30000, max_body_bytes: usize = 10485760, workers: usize = 0, max_pending: usize = 128, keepalive_timeout_ms: i32 = 5000, max_requests_per_conn: usize = 1000, max_websockets: usize = 1024, max_connections: usize = 10000 }` | `cfire::http::ServerLimits` | Per-connection server limits. Idle and slow connections wait in the server's event loop, so `workers` is how many handlers run at once. Omitted fields keep their defaults; `workers = 0` keeps the default (twice the core count, at least 4). `keepalive_timeout_ms = 0` turns keep-alive off. | `srv.set_limits(http.ServerLimits{max_body_bytes: 1048576, header_timeout_ms: 5000, keepalive_timeout_ms: 2000})` |
| `type TlsConfig struct { cert_file: str, key_file: str, cert_pem: str, key_pem: str }` | `cfire::http::TlsConfig` | Server certificate for `make(http.Server, port, tls: ...)`: set `cert_file` / `key_file`, or `cert_pem` / `key_pem` for in-memory PEM. | `tls: http.TlsConfig{cert_pem: pair.cert_pem, key_pem: pair.key_pem}` |
| `fn (mut s: HttpServer) set_limits(limits: ServerLimits)` | `s.set_limits(limits)` | Replaces the per-connection limits: `http.ServerLimits{header_timeout_ms, body_timeout_ms, max_body_bytes, workers, max_pending, keepalive_timeout_ms, max_requests_per_conn, max_websockets, max_connections}`; omitted fields keep their defaults. | `srv.set_limits(http.ServerLimits{max_body_bytes: 1048576})` |
| `fn (mut s: HttpServer) enable_tls_files(cert_file: str, key_file: str) -> void!` | `s.enable_tls_files(cert_file, key_file)` | Enables TLS on the server using certificate and private key PEM files. | `try srv.enable_tls_files("cert.pem", "key.pem")` |
| `fn (mut s: HttpServer) enable_tls_pem(cert_pem: str, key_pem: str) -> void!` | `s.enable_tls_pem(cert_pem, key_pem)` | Enables TLS on the server using in-memory certificate and private key PEM strings. | `try srv.enable_tls_pem(pair.cert_pem, pair.key_pem)` |
| `fn (mut s: HttpServer) serve_in_background(handler: fn(Request) -> Response | Router) -> void` | `s.serve_in_background(handler)` | Starts a non-blocking background accept loop serving HTTP and WebSocket upgrade requests. | `server.serve_in_background(router)` |
| `fn (s: HttpServer) port() -> u16` | `s.port()` | Returns the port the server is listening on (useful after binding port 0). | `port := srv.port()` |
| `fn (mut s: HttpServer) stop() -> void` | `s.stop()` | Gracefully closes the listening socket and stops worker threads. | `server.stop()` |
| `fn (req: Request) param(key: str, fallback: str = "") -> str` | `req.param(key, fallback)` | Retrieves a named route path parameter extracted by the router. | `id := req.param("id")` |
| `fn (req: Request) query(key: str, fallback: str = "") -> str` | `req.query(key, fallback)` | Retrieves a decoded URL query parameter. | `page := req.query("page", "1")` |
| `fn (req: Request) header(key: str, fallback: str = "") -> str` | `req.header(key, fallback)` | Performs a case-insensitive header lookup. | `auth := req.header("Authorization")` |

### `core:net/ipc` (`ipc`) — Cross-Platform Local IPC & Peer Credentials

- **Auto-Link Flags:** `(AF_UNIX on POSIX / Named Pipes on Windows)`
- **Overview:** Same-machine local IPC backed by `0600` Unix domain sockets (`AF_UNIX`) on macOS & Linux and owner-restricted Named Pipes (`PIPE_REJECT_REMOTE_CLIENTS`) on Windows, with OS-verified peer process and user credentials (`peer_credentials`) and full `_bytes`/`_text` streaming.

**Practical Example:**
```cf
package main

import "core:net/ipc"

fn main() {
    ep := ipc.endpoint("app-agent")
    mut ln := try ipc.listen(ep)
    defer ln.close()

    mut conn := try ln.accept()
    defer conn.close()
    cred := try conn.peer_credentials()
    if !cred.same_user {
        return error("unauthorized local IPC peer")
    }
    line := conn.read_line() or { return }
    _ = try conn.write_text("ACK: " + line + "\n")
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `ipc.Listener` | handle | A local IPC server bound to a Unix domain socket (`0600`) or Windows named pipe (same-user ACL); `accept()` returns a `Conn` per client. |
| `ipc.Conn` | handle | A connected full-duplex local IPC stream, closed automatically when it goes out of scope. |
| `ipc.PeerCred` | struct | Verified OS credentials of a local IPC peer from `conn.peer_credentials()`. Fields: `pid: i64`, `same_user: bool`, `uid: i64`. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn endpoint(name: str) -> str` | `cfire::ipc::endpoint(name)` | Resolves a logical service name into a private per-user OS IPC endpoint (`AF_UNIX` path on POSIX, owner-scoped Named Pipe on Windows). | `ep := ipc.endpoint("app-agent")` |
| `fn listen(endpoint: str) -> Listener!` | `cfire::ipc::listen(endpoint)` | Creates a private local IPC server (`0600` socket on POSIX after stale-socket check; owner-only Named Pipe on Windows). | `mut ln := try ipc.listen(ep)` |
| `fn connect(endpoint: str, timeout_ms: i32 = 5000) -> Conn!` | `cfire::ipc::connect(endpoint, timeout_ms)` | Connects to a local IPC listener endpoint within `timeout_ms`. | `mut c := try ipc.connect(ep)` |
| `fn (mut l: Listener) accept() -> Conn!` | `l.accept()` | Waits for and accepts an incoming local IPC client connection. | `mut conn := try ln.accept()` |
| `fn (l: Listener) endpoint() -> str` | `l.endpoint()` | Returns the bound endpoint path or pipe name. | `ep := ln.endpoint()` |
| `fn (l: Listener) is_open() -> bool` | `l.is_open()` | Returns `true` if the IPC listener is still open. | `if ln.is_open() { ... }` |
| `fn (mut l: Listener) close() -> void` | `l.close()` | Closes the listener and removes its POSIX socket path (existing accepted `Conn` handles remain usable). | `ln.close()` |
| `fn (c: Conn) is_open() -> bool` | `c.is_open()` | Returns `true` if the IPC connection handle is open. | `if conn.is_open() { ... }` |
| `fn (c: Conn) poll(timeout_ms: i64 = 0) -> bool` | `c.poll(timeout_ms)` | Polls the IPC stream for readability up to `timeout_ms` milliseconds. | `ready := conn.poll(50)` |
| `fn (mut c: Conn) set_timeout_ms(ms: i32) -> void` | `c.set_timeout_ms(ms)` | Sets read/write I/O timeout in milliseconds (`0` for blocking). | `conn.set_timeout_ms(2000)` |
| `fn (mut c: Conn) write_bytes(payload: []byte) -> usize!` | `c.write_bytes(payload)` | Writes all bytes in `payload` to the IPC stream. | `_ = try conn.write_bytes(raw)` |
| `fn (mut c: Conn) write_text(text: str) -> usize!` | `c.write_text(text)` | Writes a UTF-8 string to the IPC stream. | `_ = try conn.write_text("PING\n")` |
| `fn (mut c: Conn) read_into(mut buf: []byte) -> usize!` | `c.read_into(buf)` | Reads up to `buf.length()` bytes from the IPC stream into `buf`. | `n := try conn.read_into(mut buf)` |
| `fn (mut c: Conn) read_bytes(max_bytes: usize = 4096) -> []byte!` | `c.read_bytes(max_bytes)` | Reads up to `max_bytes` bytes from the IPC stream. | `pkt := try conn.read_bytes(256)` |
| `fn (mut c: Conn) read_exact(exact_bytes: usize) -> []byte!` | `c.read_exact(exact_bytes)` | Reads exactly `exact_bytes` from the IPC stream or fails on premature EOF. | `hdr := try conn.read_exact(8)` |
| `fn (mut c: Conn) read_text(max_bytes: usize = 4096) -> str!` | `c.read_text(max_bytes)` | Reads up to `max_bytes` from the IPC stream as a UTF-8 string. | `msg := try conn.read_text(64)` |
| `fn (mut c: Conn) read_bytes_until(delim: byte, max_bytes: usize = 65536) -> []byte!` | `c.read_bytes_until(delim, max_bytes)` | Reads bytes up to and including `delim` (or `max_bytes`). | `frame := try conn.read_bytes_until(byte(0))` |
| `fn (mut c: Conn) read_text_until(delim: str, max_bytes: usize = 65536) -> str!` | `c.read_text_until(delim, max_bytes)` | Reads text up to and including `delim` (or `max_bytes`). | `msg := try conn.read_text_until("\n")` |
| `fn (mut c: Conn) read_line(max_bytes: usize = 65536) -> str?` | `c.read_line(max_bytes)` | Reads the next line from the IPC stream (stripping `\r\n` / `\n`), or `none` on EOF. | `line := conn.read_line() or { return }` |
| `fn (c: Conn) peer_credentials() -> PeerCred!` | `c.peer_credentials()` | Queries OS-authenticated peer credentials (`pid`, `same_user`, `uid`). | `cred := try conn.peer_credentials()` |
| `fn (mut c: Conn) close() -> void` | `c.close()` | Closes the IPC stream connection. | `conn.close()` |

### `core:net/tls` (`tls`) — TLS 1.2 / 1.3 & X.509 Certificate Engine

- **Auto-Link Flags:** `(OpenSSL dynamic bridge)`
- **Overview:** Zero-build-flag TLS 1.2/1.3 client/server encryption, SNI hostname negotiation, X.509 peer certificate verification, PEM certificate loading, and in-memory self-signed certificate generation.

**Practical Example:**
```cf
package main

import "core:net/tls"
import "core:net/http"

fn main() {
    // 1. Generate an in-memory RSA-2048 X.509 self-signed certificate pair
    pair := try tls.generate_self_signed_pem("localhost", 365)

    // 2. Start an HTTPS server backed by the in-memory certificate
    mut router := make(http.Router)
    router.get("/secure", |req| {
        return http.Response.text(200, "TLS 1.3 Secure OK")
    })
    mut srv := try make(http.Server, 0, tls: http.TlsConfig{cert_pem: pair.cert_pem, key_pem: pair.key_pem})
    srv.serve_in_background(router)
    defer srv.stop()
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `tls.ServerContext` | handle | A TLS server configuration (certificate and key) that wraps accepted connections. |
| `tls.CertKeyPair` | struct | A certificate and its private key, in PEM form. Fields: `cert_pem: str`, `key_pem: str`. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn available() -> bool` | `cfire::tls::available()` | Returns `true` if the OpenSSL (`libssl` / `libcrypto`) runtime bridge is available. | `if tls.available() { ... }` |
| `fn generate_self_signed_pem(common_name: str = "localhost", days: i32 = 365) -> CertKeyPair!` | `cfire::tls::generate_self_signed_pem(common_name, days)` | Generates an in-memory RSA-2048 X.509v3 self-signed certificate and private key in PEM format. | `pair := try tls.generate_self_signed_pem("localhost")` |
| `fn wrap_client(mut conn: TcpConn, server_name: str = "", verify_peer: bool = true, ca_file: str = "") -> void!` | `cfire::tls::wrap_client(conn, server_name, verify_peer, ca_file)` | Upgrades an open `TcpConn` to a client TLS session with SNI and optional X.509 certificate verification. | `try tls.wrap_client(mut conn, "example.com", true)` |
| `fn connect(host: str, port: u16 = 443, verify_peer: bool = true, ca_file: str = "") -> TcpConn!` | `cfire::tls::connect(host, port, verify_peer, ca_file)` | Connects a TCP socket to `host:port` and completes a TLS client handshake. Guarantees: Uses SNI matching `host`; validates certificate chain and SAN/CN unless `verify_peer: false`. Options: `host: str` (required): Remote hostname (used for TCP resolution, SNI, and hostname verification). `port: u16` (default `443`): Destination TLS TCP port. `verify_peer: bool` (default `true`): Enforces peer X.509 trust chain + hostname verification. `ca_file: str` (default `""`): Optional path to a PEM CA bundle overriding the OS trust store. | `mut c := try tls.connect("example.com", 443)` |
| `fn ServerContext.from_files(cert_file: str, key_file: str) -> ServerContext!` | `cfire::tls::ServerContext::from_files(cert_file, key_file)` | Creates a TLS server context from X.509 certificate chain and private key PEM files on disk. | `ctx := try tls.ServerContext.from_files("cert.pem", "key.pem")` |
| `fn ServerContext.from_pem(cert_pem: str, key_pem: str) -> ServerContext!` | `cfire::tls::ServerContext::from_pem(cert_pem, key_pem)` | Creates a TLS server context directly from in-memory certificate and private key PEM strings. | `ctx := try tls.ServerContext.from_pem(pair.cert_pem, pair.key_pem)` |
| `fn (ctx: ServerContext) wrap_server(mut conn: TcpConn) -> void!` | `ctx.wrap_server(conn)` | Performs a server-side TLS handshake (`SSL_accept`) on an accepted `TcpConn`. | `try ctx.wrap_server(mut conn)` |

### `core:net/url` (`url`) — RFC 3986 URL Parsing & URL Encoding

- **Auto-Link Flags:** `(header-only)`
- **Overview:** RFC 3986 URL parsing with component extraction (scheme, host, port, path, query, fragment), form-urlencoded query parameter maps, and percent encoding/decoding.

**Practical Example:**
```cf
package main

import "core:net/url"

fn main() {
    raw := "https://api.domain.com:8443/v1/search?q=systems+c%2B%2B&limit=25#results"
    u := try url.parse(raw)
    println("Scheme: {}, Host: {}, Port: {}, Path: {}", u.scheme, u.host, u.port, u.path)
    println("Query parameter 'q': {}", u.query["q"])

    encoded := url.encode("raw query with spaces & symbols!")
    println("Percent-encoded: {}", encoded)
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `url.Url` | struct | A parsed URL, from `url.parse`. Fields: `scheme: str`, `host: str`, `port: u16`, `path: str`, `query: str`, `fragment: str`, `query_params: map[str]str`. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn parse(raw: str) -> Url!` | `cfire::url::parse(raw)` | Parses an RFC 3986 URL string into component fields and query parameters (`https` and `wss` default to port 443). | `u := try url.parse("wss://stream.example.com/ws?q=1")` |
| `fn encode(s: str) -> str` | `cfire::url::encode(s)` | Percent-encodes a string for safe use in URL path or query strings. | `enc := url.encode("hello world!")` |
| `fn decode(s: str) -> str` | `cfire::url::decode(s)` | Decodes a percent-encoded URL string. | `dec := url.decode(enc)` |

### `core:net/websocket` (`websocket`) — RFC 6455 High-Level WebSockets & WSS Client & Server

- **Auto-Link Flags:** `(POSIX sockets + TLS)`
- **Overview:** RFC 6455 full-duplex `ws://` and `wss://` WebSocket client (`connect`, with `verify_peer: false` for self-signed certificates), standalone server (`make(websocket.Server, port)`, `tls: websocket.TlsConfig{...}` for `wss://`), and connection upgrade handler (`upgrade`) with automated framing, client masking, and Ping/Pong management.

**Practical Example:**
```cf
package main

import "core:net/websocket"

fn main() {
    // 1. Start a standalone WebSocket server on an ephemeral port
    mut srv := try make(websocket.Server, 0)
    srv.serve_in_background(|mut ws: websocket.Conn| {
        msg := ws.recv_text() or ""
        _ = ws.send_text("ECHO: " + msg)
    })
    defer srv.stop()

    // 2. Connect full-duplex RFC 6455 WebSocket client
    mut ws := try websocket.connect("ws://127.0.0.1:" + str(srv.port()) + "/stream")
    defer ws.close()

    try ws.send_text("SUBSCRIBE BTC-USD")
    frame := try ws.recv_text()
    println("Received WebSocket stream frame: {}", frame)
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `websocket.Conn` | handle | An open WebSocket connection; messages are `str` (`recv_text`) or `[]byte` (`recv_binary`). |
| `websocket.Server` | handle | A WebSocket server bound to a port (`make(websocket.Server, port)`); each connection runs on its own session thread, so handlers run concurrently. |
| `websocket.ServerLimits` | struct | Limits for `websocket.Server`; pass to `server.set_limits(...)`. Each connection runs on its own session thread, up to `max_websockets` (over it a client gets 503); `header_timeout_ms` bounds the TLS handshake and the upgrade request; `max_frame_size` is each session's largest accepted frame. A field set to 0 keeps its default. Fields: `max_websockets: usize`, `header_timeout_ms: i32`, `max_frame_size: usize`. |
| `websocket.TlsConfig` | struct | Server certificate for `make(websocket.Server, port, tls: ...)`; the same type as `http.TlsConfig`. Fields: `cert_file: str`, `key_file: str`, `cert_pem: str`, `key_pem: str`. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn connect(url: str, verify_peer: bool = true) -> Conn!` | `cfire::websocket::connect(url, verify_peer)` | Establishes a `ws://` or `wss://` WebSocket connection and completes the RFC 6455 handshake. | `mut ws := try websocket.connect("ws://127.0.0.1:8080/ws")` |
| `type TlsConfig struct { cert_file: str, key_file: str, cert_pem: str, key_pem: str }` | `cfire::http::TlsConfig` | Server certificate for `make(websocket.Server, port, tls: ...)`; the same type as `http.TlsConfig`. | `tls: websocket.TlsConfig{cert_file: "cert.pem", key_file: "key.pem"}` |
| `fn make(port: u16 = 0, tls: TlsConfig = {}, host: str = "0.0.0.0") -> Server!` | `cfire::websocket::make_server(port, tls, host)` | `make(websocket.Server, port)` creates a standalone WebSocket server listening on `host:port` (`0` picks an ephemeral port); add `tls: websocket.TlsConfig{...}` for `wss://`, and `host: "127.0.0.1"` for loopback-only. | `mut srv := try make(websocket.Server, 9001, host: "127.0.0.1")` |
| `fn upgrade(req: Request, mut conn: TcpConn) -> Conn!` | `cfire::websocket::upgrade(req, conn)` | Upgrades an incoming HTTP or HTTPS connection to a WebSocket connection. | `mut ws := try websocket.upgrade(req, mut conn)` |
| `fn pair() -> (Conn, Conn)!` | `cfire::websocket::pair()` | Creates an in-process full-duplex WebSocket client/server loopback pair. | `mut (client, server) := try websocket.pair()` |
| `fn (mut ws: Conn) send_text(msg: str) -> void!` | `ws.send_text(msg)` | Sends a UTF-8 text frame to the peer (masked if client). | `try ws.send_text("hello world")` |
| `fn (mut ws: Conn) send_binary(data: []byte) -> void!` | `ws.send_binary(data)` | Sends a binary data frame to the peer (masked if client). | `try ws.send_binary(payload)` |
| `fn (mut ws: Conn) recv_text() -> str!` | `ws.recv_text()` | Receives the next text frame from the peer, automatically responding to Ping frames with Pong. | `msg := try ws.recv_text()` |
| `fn (mut ws: Conn) recv_binary() -> []byte!` | `ws.recv_binary()` | Receives the next binary frame from the peer. | `bytes := try ws.recv_binary()` |
| `fn (mut ws: Conn) ping(payload: str = "") -> void!` | `ws.ping(payload)` | Sends a Ping control frame to check peer liveness. | `try ws.ping("heartbeat")` |
| `fn (mut ws: Conn) set_timeout_ms(ms: i32) -> void` | `ws.set_timeout_ms(ms)` | Sets read/write socket timeout in milliseconds (`0` for blocking). | `ws.set_timeout_ms(10000)` |
| `fn (mut ws: Conn) close(code: u16 = 1000, reason: str = "")` | `ws.close(code, reason)` | Initiates a clean RFC 6455 closure handshake and closes the socket. | `ws.close()` |
| `fn (ws: Conn) is_open() -> bool` | `ws.is_open()` | Returns true if the WebSocket connection is open. | `if ws.is_open() { ... }` |
| `fn (mut s: Server) accept() -> Conn!` | `s.accept()` | Accepts one incoming connection, completes the TLS and RFC 6455 upgrade handshake, and returns a `Conn`. | `mut ws := try srv.accept()` |
| `type ServerLimits struct { max_websockets: usize = 1024, header_timeout_ms: i32 = 10000, max_frame_size: usize = 16777216 }` | `cfire::websocket::ServerLimits` | Limits for `websocket.Server`: open sessions (over `max_websockets` a client gets 503), the deadline for the TLS handshake and upgrade request, and the largest accepted frame. Omitted or 0 fields keep their defaults. | `srv.set_limits(websocket.ServerLimits{max_websockets: 64})` |
| `fn (mut s: Server) set_limits(limits: ServerLimits)` | `s.set_limits(limits)` | Replaces the server's limits: `websocket.ServerLimits{max_websockets, header_timeout_ms, max_frame_size}`; call it before serving. | `srv.set_limits(websocket.ServerLimits{max_websockets: 64})` |
| `fn (s: Server) port() -> u16` | `s.port()` | Returns the bound TCP port (useful when binding ephemeral port `0`). | `port := srv.port()` |
| `fn (s: Server) is_tls() -> bool` | `s.is_tls()` | Returns `true` if TLS is active on the WebSocket server. | `if srv.is_tls() { ... }` |
| `fn (mut s: Server) enable_tls_files(cert_file: str, key_file: str) -> void!` | `s.enable_tls_files(cert_file, key_file)` | Configures TLS on the server from PEM certificate and private key files. | `try srv.enable_tls_files("cert.pem", "key.pem")` |
| `fn (mut s: Server) enable_tls_pem(cert_pem: str, key_pem: str) -> void!` | `s.enable_tls_pem(cert_pem, key_pem)` | Configures TLS on the server from in-memory PEM strings. | `try srv.enable_tls_pem(pair.cert_pem, pair.key_pem)` |
| `fn (s: Server) sessions() -> usize` | `s.sessions()` | Returns the count of currently open WebSocket sessions. | `n := srv.sessions()` |
| `fn (mut s: Server) serve_once(handler: fn(mut Conn) -> void) -> void` | `s.serve_once(handler)` | Accepts and serves a single WebSocket connection with `handler`, on the calling thread. | `srv.serve_once(|mut ws| { ... })` |
| `fn (mut s: Server) listen_and_serve(handler: fn(mut Conn) -> void) -> void` | `s.listen_and_serve(handler)` | Runs a blocking accept loop; each connection is upgraded and served on its own session thread, so `handler` runs concurrently for several clients and state it shares must be synchronized. Over `max_websockets` open sessions a client gets 503. | `srv.listen_and_serve(|mut ws| { ... })` |
| `fn (mut s: Server) serve_in_background(handler: fn(mut Conn) -> void) -> void` | `s.serve_in_background(handler)` | Starts the accept loop on a background thread; like `listen_and_serve`, each connection gets its own session thread and `handler` runs concurrently. | `srv.serve_in_background(|mut ws| { ... })` |
| `fn (mut s: Server) stop() -> void` | `s.stop()` | Stops the accept loop, shuts the open sessions down and waits for their handlers to return. | `srv.stop()` |

### `core:os` (`os`) — Environment, App Directories, Terminal, Pipes, URLs & Subprocesses

- **Auto-Link Flags:** `(header-only; -lshell32 -lole32 on Windows, -lobjc UIKit on iOS)`
- **Overview:** Process environment inspection, working directory and persistent OS app directory queries (`data_dir`, `cache_dir`, `documents_dir`), safe external URL launching (`open_url`), standard stream handles (`os.stdin()`, `os.stdout()`, `os.stderr()`), RAII pipes (`os.pipe()`), raw terminal control (`is_tty`, `term_size`, `make(os.RawTerminal)`, `on_signal`), and subprocess execution (`command`, `exec_output`).

**Practical Example:**
```cf
package main

import "core:os"

fn main() {
    home := os.getenv("HOME") or "/tmp"
    println("Environment $HOME: {}", home)

    // Execute external process without shell interpretation and capture stdout/exit code
    output := try os.command("git", ["rev-parse", "--short", "HEAD"])
    println("Current Git commit: {} (exit code {})", output.stdout, output.exit_code)
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `os.ExecResult` | struct | The outcome of a finished subprocess (`os.command`). Fields: `exit_code: i32`, `stdout: str`, `stderr: str`. |
| `os.TermSize` | struct | A terminal's size in character cells. Fields: `cols: i32`, `rows: i32`. |
| `os.RawTerminal` | handle | The terminal in raw mode (no echo, no line buffering); restored when it goes out of scope. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn args() -> []str` | `cfire::os::args()` | Returns the command-line arguments passed to the current process. | `argv := os.args()` |
| `fn exit(code: i32)` | `cfire::os::exit(code)` | Terminates the current process immediately with status `code`. | `os.exit(1)` |
| `fn getenv(key: str) -> str?` | `cfire::os::getenv(key)` | Reads environment variable `key`, returning `none` if unset. | `mode := os.getenv("ENV") or "dev"` |
| `fn setenv(key: str, value: str)` | `cfire::os::setenv(key, value)` | Sets environment variable `key` to `value` in the current process. | `os.setenv("MODE", "prod")` |
| `fn cwd() -> str` | `cfire::os::cwd()` | Returns the current working directory path. | `dir := os.cwd()` |
| `fn chdir(path: str) -> void!` | `cfire::os::chdir(path)` | Changes the process current working directory to `path`. | `try os.chdir("/tmp")` |
| `fn name() -> str` | `cfire::os::name()` | Returns the host operating system name (`"macos"`, `"linux"`, `"windows"`, `"ios"`, `"wasm"`). | `sys := os.name()` |
| `fn arch() -> str` | `cfire::os::arch()` | Returns the host CPU architecture (`"arm64"`, `"x86_64"`, `"wasm32"`, etc.). | `cpu := os.arch()` |
| `fn preferred_languages() -> []str` | `cfire::os::preferred_languages()` | Returns the user's ordered OS preferred UI locale/language tags (`"en-US"`, etc.). | `langs := os.preferred_languages()` |
| `fn data_dir(app: str = "") -> str!` | `cfire::os::data_dir(app)` | Returns (and creates with `0700` permissions if missing) the OS-standard persistent application data directory (`Application Support` on Apple, `XDG_DATA_HOME` on Linux, `FOLDERID_RoamingAppData` on Windows). | `dir := try os.data_dir("myapp")` |
| `fn cache_dir(app: str = "") -> str!` | `cfire::os::cache_dir(app)` | Returns (and creates with `0700` permissions if missing) the OS-standard cache directory (`Library/Caches` on Apple, `XDG_CACHE_HOME` on Linux, `FOLDERID_LocalAppData\\Cache` on Windows). | `dir := try os.cache_dir("myapp")` |
| `fn documents_dir() -> str!` | `cfire::os::documents_dir()` | Returns (and creates with `0700` permissions if missing) the user's OS-standard Documents directory (`~/Documents` on Apple, `XDG_DOCUMENTS_DIR` on Linux, `FOLDERID_Documents` on Windows). | `docs := try os.documents_dir()` |
| `fn resource_dir() -> str!` | `cfire::os::resource_dir()` | Returns the directory containing bundled read-only resources (iOS `.app/`, macOS `Contents/Resources`, exe dir on Linux/Windows, `/` on WASM, fallback `os.cwd()`). | `res := try os.resource_dir()` |
| `fn app_version() -> str` | `cfire::os::app_version()` | Returns the `Version` declared in `build.cf` (or `"0.0.0"` if unset). | `ver := os.app_version()` |
| `fn app_build() -> str` | `cfire::os::app_build()` | Returns the `BuildNumber` declared in `build.cf` (or `"0"` if unset). | `bld := os.app_build()` |
| `fn open_url(url: str) -> void!` | `cfire::os::open_url(url)` | Opens a validated external URL (`http://`, `https://`, `mailto:`, `tel:`, or custom schemes; rejects `file:` / `javascript:` schemes and control characters) via the OS handler without shell interpretation. | `try os.open_url("https://cfire.memo.engineer")` |
| `fn getpid() -> i64` | `cfire::os::getpid()` | Returns the process ID (PID) of the current process. | `pid := os.getpid()` |
| `fn stdin() -> File` | `cfire::os::stdin_file()` | Returns a non-owning `fs.File` stream handle wrapping standard input (FD 0). | `line := os.stdin().read_line() or { return }` |
| `fn stdout() -> File` | `cfire::os::stdout_file()` | Returns a non-owning `fs.File` stream handle wrapping standard output (FD 1). | `_ = try os.stdout().write_text("ok\n")` |
| `fn stderr() -> File` | `cfire::os::stderr_file()` | Returns a non-owning `fs.File` stream handle wrapping standard error (FD 2). | `_ = try os.stderr().write_text("warn\n")` |
| `fn pipe() -> (File, File)!` | `cfire::os::pipe()` | Creates an OS pipe returning an owning `(reader, writer)` tuple of `fs.File` handles with `FD_CLOEXEC` enabled. | `(mut r, mut w) := try os.pipe()` |
| `fn is_tty() -> bool` | `cfire::os::is_tty()` | Returns `true` if standard input refers to an interactive terminal (or call `.is_tty()` on any `fs.File`). | `if os.is_tty() { ... }` |
| `fn term_size() -> TermSize` | `cfire::os::term_size()` | Queries terminal dimensions (`cols`, `rows`) via `TIOCGWINSZ`, defaulting to 80x24 if not a TTY. | `sz := os.term_size()` |
| `fn make() -> RawTerminal!` | `cfire::os::make_raw()` | `make(os.RawTerminal)` puts standard input into raw terminal mode (`cfmakeraw`) and returns an RAII guard that restores `termios` when it goes out of scope. | `raw := try make(os.RawTerminal)` |
| `fn on_signal(sig: i32, handler: fn(i32))` | `cfire::os::on_signal(sig, handler)` | Registers a callback handler for signal `sig` (dispatched outside signal-handler context via an async-signal-safe pipe/event wakeup). | `os.on_signal(28, |sig| { println("resized: {}", sig) })` |
| `fn exec_output(cmd: str) -> str!` | `cfire::os::exec_output(cmd)` | Executes a shell command via `popen` and returns its captured stdout. | `out := try os.exec_output("uname -s")` |
| `fn exec(cmd: str) -> str!` | `cfire::os::exec_output(cmd)` | Executes a shell command via `popen` and returns its captured stdout. | `out := try os.exec("uname -s")` |
| `fn command(binary: str, args: []str = [], cwd: str = "", timeout_ms: i64 = 0) -> ExecResult!` | `cfire::os::command(binary, args, cwd, timeout_ms)` | Spawns a subprocess with explicit argument list, optional working directory `cwd`, and optional `timeout_ms` deadline (`0` disables) with zero shell injection risk, capturing stdout/stderr. Guarantees: Spawns `binary` directly without `/bin/sh` (`posix_spawnp`/`CreateProcessW`); kills child cleanly on `timeout_ms` expiry. Options: `binary: str` (required): Executable name (resolved via `PATH`) or path to spawn directly without a shell. `args: []str` (default `[]`): Argument list passed verbatim as `argv[1..]`. `cwd: str` (default `""`): Optional working directory for the child process (`""` inherits parent cwd). `timeout_ms: i64` (default `0`): Deadline in milliseconds before terminating the child (`0` disables timeout). | `res := try os.command("git", ["status"], timeout_ms: 5000)` |

### `core:rand` (`rand`) — Thread-Local MT19937_64 & CSPRNG Generator

- **Auto-Link Flags:** `(header-only)`
- **Overview:** Fast, thread-safe pseudo-random and OS-entropy CSPRNG random generation.

**Practical Example:**
```cf
package main

import "core:rand"

fn main() {
    uid := rand.u64()
    dice_roll := rand.range_i64(1, 6)
    token_bytes := rand.bytes(16)
    println("ID: {}, Roll: {}, Entropy bytes: {}", uid, dice_roll, token_bytes.length())
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `rand.Rng` | struct | Deterministic SplitMix64 pseudo-random generator created by `rand.seeded(seed)`. Fields: `state: u64`. Guarantees: Deterministic and reproducible across platforms; pass as `mut r: rand.Rng`. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn u64() -> u64` | `cfire::rand::u64()` | Generates a random 64-bit unsigned integer. Guarantees: Thread-local PRNG (`mt19937_64`); fast and lock-free, NOT cryptographically secure (use `rand.bytes` or `sha256.random_bytes` for keys/tokens). | `id := rand.u64()` |
| `fn range_i64(min_incl: i64, max_incl: i64) -> i64` | `cfire::rand::range_i64(min_incl, max_incl)` | Generates a uniform integer in `[min_incl, max_incl]`. Guarantees: Thread-local unbiased uniform distribution (`[min_incl, max_incl]` inclusive). | `n := rand.range_i64(1, 10)` |
| `fn f64_unit() -> f64` | `cfire::rand::f64_unit()` | Generates a uniform `f64` in `[0.0, 1.0)`. Guarantees: Thread-local PRNG; result always satisfies `0.0 <= p && p < 1.0`. | `p := rand.f64_unit()` |
| `fn bytes(n: usize) -> []byte` | `cfire::rand::bytes(n)` | Generates `n` cryptographically secure random bytes from OS entropy. Guarantees: Backed by OS CSPRNG (`arc4random_buf` / `getrandom` / `BCryptGenRandom`); safe for nonces, salts, and session keys. | `buf := rand.bytes(32)` |
| `fn seeded(seed: u64) -> Rng` | `cfire::rand::seeded(seed)` | Creates a deterministic SplitMix64 `Rng` seeded with `seed`. | `mut rng := rand.seeded(42)` |
| `fn (mut r: Rng) u64() -> u64` | `r.u64()` | Advances the SplitMix64 generator and returns the next 64-bit unsigned integer. | `x := rng.u64()` |
| `fn (mut r: Rng) range_i64(min_incl: i64, max_incl: i64) -> i64` | `r.range_i64(min_incl, max_incl)` | Returns an unbiased deterministic integer in `[min_incl, max_incl]`. | `n := rng.range_i64(0, 9)` |
| `fn (mut r: Rng) f64_unit() -> f64` | `r.f64_unit()` | Returns a deterministic uniform `f64` in `[0.0, 1.0)`. | `p := rng.f64_unit()` |
| `fn (mut r: Rng) f32_unit() -> f32` | `r.f32_unit()` | Returns a deterministic uniform `f32` in `[0.0, 1.0)`. | `p := rng.f32_unit()` |
| `fn (mut r: Rng) bool_with(p: f64) -> bool` | `r.bool_with(p)` | Returns `true` with probability `p` using the deterministic `Rng`. | `if rng.bool_with(0.5) { ... }` |

### `core:regex` (`regex`) — ECMAScript Regular Expressions

- **Auto-Link Flags:** `(header-only)`
- **Overview:** Pattern matching, group extraction, and text substitution backed by C++23 `<regex>`.

**Practical Example:**
```cf
package main

import "core:regex"

fn main() {
    email_pattern := `^[a-zA-Z0-9_\.-]+@[a-zA-Z0-9\.-]+\.[a-z]{2,6}$`
    re := try regex.compile(email_pattern)

    email := "architect@cfire.memo.engineer"
    if try re.is_match(email) {
        println("Validated email: {}", email)
    }

    // Global text replacement
    cleaned := try regex.replace_all(`\s+`, "multiple    whitespace     characters", " ")
    println("Cleaned text: {}", cleaned)
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `regex.Regex` | handle | A compiled regular expression, from `regex.compile`. Guarantees: Pre-compiled immutable ECMAScript regex value (`std::regex`); safe to reuse repeatedly without recompiling the pattern. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn compile(pattern: str) -> Regex!` | `cfire::regex::compile(pattern)` | Compiles an ECMAScript regex pattern into a reusable Regex object. | `re := try regex.compile("\\d+")` |
| `fn is_match(pattern: str, text: str) -> bool!` | `cfire::regex::is_match(pattern, text)` | Tests whether a regex pattern matches text. | `ok := try regex.is_match("^[a-z]+$", s)` |
| `fn find(pattern: str, text: str) -> str?!` | `cfire::regex::find(pattern, text)` | Returns the first match of `pattern` in `text`, or `none`; an invalid pattern is an error. | `word := try regex.find("[a-z]+", s) or { return }` |
| `fn find_all(pattern: str, text: str) -> []str!` | `cfire::regex::find_all(pattern, text)` | Returns every non-overlapping match of `pattern` in `text`. | `nums := try regex.find_all("[0-9]+", line)` |
| `fn replace_all(pattern: str, text: str, repl: str) -> str!` | `cfire::regex::replace_all(pattern, text, repl)` | Replaces all occurrences matching pattern with repl. | `res := try regex.replace_all("\s+", s, " ")` |
| `fn (r: Regex) is_match(text: str) -> bool` | `r.is_match(text)` | Tests whether the compiled pattern matches anywhere in `text`. | `if re.is_match(line) { ... }` |
| `fn (r: Regex) find(text: str) -> str?` | `r.find(text)` | Returns the first match in `text`, or `none`. | `m := re.find(line) or { continue }` |
| `fn (r: Regex) find_all(text: str) -> []str` | `r.find_all(text)` | Returns every non-overlapping match in `text`. | `nums := re.find_all(line)` |
| `fn (r: Regex) replace_all(text: str, repl: str) -> str` | `r.replace_all(text, repl)` | Replaces every match in `text` with `repl` (`$1` refers to a group). | `clean := re.replace_all(s, " ")` |
| `fn (r: Regex) pattern() -> str` | `r.pattern()` | Returns the source pattern. | `println(re.pattern())` |

### `core:sync` (`sync`) — Thread-Safe Typed Channels & Mutexes

- **Auto-Link Flags:** `(header-only)`
- **Overview:** Go-style typed MPSC/MPMC channels (`Channel[T]`) with non-blocking and timeout receives, plus movable mutual exclusion locks (`Mutex`).

**Practical Example:**
```cf
package main

import "core:sync"

fn main() {
    // Typed buffered message channel
    ch := make(sync.Channel[i32], capacity: 10)

    async.scope(workers: 2) |scope| {
        // Producer task
        scope.spawn || {
            for i in [10, 20, 30] {
                ch.send(i)
            }
            ch.close()
        }

        // Consumer task
        scope.spawn || {
            for {
                item := ch.recv() or break
                println("Channel consumer received: {}", item)
            }
        }
    }
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `sync.Mutex[T]` | handle | A value of type `T` behind a lock; `lock()` returns a guard, or use `with_lock`. Guarantees: Reference-shared handle (`std::shared_ptr`): copying passes a handle to the SAME mutex. Guards release automatically at scope exit (RAII), preventing leaked locks on early returns or `try`. |
| `sync.MutexGuard[T]` | handle | Holds a `Mutex[T]` locked and gives access to its value; the lock is released when the guard goes out of scope. Guarantees: Non-copyable RAII lock guard; unlocks deterministically when dropped. |
| `sync.Channel[T]` | handle | A thread-safe queue between tasks: `send`, `recv`, `try_recv`; `close()` wakes every waiting receiver. Guarantees: Thread-safe MPMC shared handle (`std::shared_ptr`). FIFO delivery; once `close()`d, buffered items drain first before `.recv()` returns `none`. |
| `sync.Atomic[T]` | handle | A value shared between threads and read or changed atomically: `load`, `store`, `add`, `sub`. Guarantees: Sequential-consistency (`std::memory_order_seq_cst`) lock-free atomic handle shared across copies. |
| `sync.Context` | handle | Carries cancellation and a deadline across tasks; see `core:sync/context`. Guarantees: Thread-safe cancellation token handle shared across child contexts; cancelling a parent propagates immediately to all descendants. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn make[T](capacity: usize = 0) -> Channel[T]` | `cfire::sync::make_channel<T>(capacity)` | `make(sync.Channel[T], capacity)` creates a shared, thread-safe channel of element type `T` (`0` = unbuffered). Guarantees: Reference-counted shared handle safe across threads and async tasks. Options: `capacity: usize` (default `0`): Bounded ring buffer size (`0` = unbuffered/unbounded MPMC rendezvous channel capacity semantics). | `ch := make(sync.Channel[i32], 8)` |
| `fn make[T](initial: T) -> Mutex[T]` | `cfire::sync::make_mutex<T>(initial)` | `make(sync.Mutex[T], initial)` creates a mutex protecting a value of type `T`; `make(sync.Mutex[void])` is a pure lock. | `mu := make(sync.Mutex[i64], 0)` |
| `fn make[T](initial: T) -> Atomic[T]` | `cfire::sync::make_atomic<T>(initial)` | `make(sync.Atomic[T], initial)` creates an atomic variable holding `initial`. | `hits := make(sync.Atomic[i64], 0)` |
| `fn (ch: Channel[T]) send(val: T)` | `ch.send(val)` | Sends a value into the channel and wakes one waiting receiver. Guarantees: Thread-safe FIFO send; blocks on unbuffered/full bounded channels until space opens or channel closes. | `ch.send(42)` |
| `fn (ch: Channel[T]) recv() -> T?` | `ch.recv()` | Blocks until a value is available or returns `none` if the channel is closed and empty. Guarantees: Thread-safe FIFO receive; drains all buffered items before returning `none` after `close()`. | `v := ch.recv() or 0` |
| `fn (ch: Channel[T]) try_recv() -> T?` | `ch.try_recv()` | Attempts a non-blocking receive from the channel, returning `none` immediately if the queue is empty. Guarantees: O(1) non-blocking lock acquisition; never suspends calling task. | `v := ch.try_recv() or { return }` |
| `fn (ch: Channel[T]) recv_timeout(timeout_ms: i64) -> T?` | `ch.recv_timeout(timeout_ms)` | Waits up to `timeout_ms` milliseconds for a value from the channel, returning `none` on timeout or closed empty channel. Guarantees: Bounded wait using condition variable; returns `none` immediately on closed empty channel. | `v := ch.recv_timeout(50) or { return }` |
| `fn (ch: Channel[T]) recv_ctx(ctx: context.Context) -> T!` | `ch.recv_ctx(ctx)` | Receives from the channel or aborts immediately with an error if `ctx` is cancelled. Guarantees: Wakes on either incoming message or context cancellation/deadline; returns `Error` when `ctx` cancels or channel closes empty. | `v := try ch.recv_ctx(ctx)` |
| `fn (ch: Channel[T]) length() -> i64` | `ch.length()` | Returns the number of buffered items currently queued in the channel. Guarantees: Synchronized O(1) snapshot count of queued items. | `n := ch.length()` |
| `fn (mut ch: Channel[T]) close()` | `ch.close()` | Closes the channel and wakes all waiting receivers. Guarantees: Idempotent; wakes all blocked receivers and causes subsequent empty reads to yield `none`. | `ch.close()` |
| `type Mutex[T] struct` | `cfire::sync::MutexT<T>` | Mutual exclusion: `Mutex[T]` protects a value of type `T`; `Mutex[void]` is a pure lock. Copies share the same lock. | `mu := make(sync.Mutex[i64], 0)` |
| `fn (m: Mutex[T]) lock() -> MutexGuard[T]` | `m.lock()` | `Mutex[T]`: blocks, then returns a guard that gives access to the value and unlocks when it goes out of scope. `Mutex[void]`: acquires the lock; pair it with `unlock()`. | `mut g := mu.lock()` |
| `fn (m: Mutex[void]) unlock()` | `m.unlock()` | Releases a `Mutex[void]` acquired with `lock()`. | `lk.unlock()` |
| `fn (m: Mutex[T]) try_lock() -> MutexGuard[T]?` | `m.try_lock()` | Non-blocking `lock()`: `none` (`false` for `Mutex[void]`) when another task holds the lock. | `if g := mu.try_lock() { ... }` |
| `fn (m: Mutex[T]) with_lock(f: fn(mut T) -> R) -> R` | `m.with_lock(f)` | Runs `f` with the protected value while holding the lock (`fn() -> R` for `Mutex[void]`) and unlocks when it returns. | `n := mu.with_lock(|mut v| { v += 1; return v })` |
| `fn (m: Mutex[T]) get() -> T` | `m.get()` | Copy of the protected value, read under the lock. | `total := mu.get()` |
| `fn (m: Mutex[T]) set(v: T)` | `m.set(v)` | Replaces the protected value under the lock. | `mu.set(0)` |
| `type Atomic[T] struct` | `cfire::sync::Atomic<T>` | Atomic variable. | `hits := make(sync.Atomic[i64], 0)` |
| `fn (a: Atomic[T]) load() -> T` | `a.load()` | Loads the atomic value. | `v := a.load()` |
| `fn (a: Atomic[T]) store(val: T)` | `a.store(val)` | Stores a value into the atomic. | `a.store(10)` |
| `fn (a: Atomic[T]) add(delta: T) -> T` | `a.add(delta)` | Adds delta to atomic value. | `a.add(1)` |
| `fn (a: Atomic[T]) sub(delta: T) -> T` | `a.sub(delta)` | Subtracts delta from atomic value. | `a.sub(1)` |

### `core:sync/context` (`context`) — Cancellation Tokens & Deadline Contexts

- **Auto-Link Flags:** `(header-only)`
- **Overview:** Structured concurrency cancellation token and deadline propagation hierarchy (`core:sync/context`).

**Practical Example:**
```cf
package main

import "core:sync/context"
import "core:time"

fn main() {
    bg := context.background()
    (ctx, cancel) := context.with_timeout(bg, 500) // 500ms deadline
    defer cancel("worker task complete")

    time.sleep_ms(40)
    if !ctx.is_done() {
        println("Operation succeeded within timeout deadline")
    }
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `context.Context` | handle | Carries cancellation and a deadline across tasks; cancelling a parent cancels its children. Guarantees: Thread-safe immutable handle; cancellation is monotonic (idempotent, cannot be un-cancelled) and propagates down the context tree. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn background() -> Context` | `cfire::context::background()` | Returns an empty, root non-cancellable Context. | `ctx := context.background()` |
| `fn with_cancel(parent: Context) -> (Context, fn(reason: str = ""))` | `cfire::context::with_cancel(parent)` | Derives a child Context and a cancellation handle function from a parent Context. | `(ctx, cancel) := context.with_cancel(parent)` |
| `fn with_timeout(parent: Context, ms: i64) -> (Context, fn(reason: str = ""))` | `cfire::context::with_timeout(parent, ms)` | Derives a child Context with an automatic millisecond deadline. | `(ctx, cancel) := context.with_timeout(parent, 250)` |
| `fn (ctx: Context) is_cancelled() -> bool` | `ctx.is_cancelled()` | Returns true if the Context has been cancelled or timed out. | `if ctx.is_cancelled() { return }` |
| `fn (ctx: Context) done() -> bool` | `ctx.done()` | Synonym for `is_cancelled()`. | `if ctx.done() { return }` |
| `fn (ctx: Context) reason() -> str` | `ctx.reason()` | Returns the cancellation reason string. | `msg := ctx.reason()` |
| `fn (ctx: Context) wait()` | `ctx.wait()` | Blocks until the Context is cancelled or its deadline expires. | `ctx.wait()` |
| `fn (ctx: Context) wait_for(ms: i64) -> bool` | `ctx.wait_for(ms)` | Blocks up to `ms` milliseconds or until the Context is cancelled; returns true if cancelled. | `cancelled := ctx.wait_for(100)` |

### `core:time` (`time`) — Time, Calendar Dates, Durations & RFC 3339 Formatting

- **Auto-Link Flags:** `(header-only)`
- **Overview:** High-resolution monotonic timing, duration arithmetic, and RFC 3339 / ISO 8601 formatting backed by `std::chrono`.

**Practical Example:**
```cf
package main

import "core:time"

fn main() {
    now := time.now()
    println("Current RFC 3339 timestamp: {}", now.format_rfc3339())

    // High-precision duration measurement
    time.sleep_ms(30)
    elapsed := time.since(now)
    println("Elapsed duration: {} ms ({} us)", elapsed.to_millis(), elapsed.to_micros())
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `time.Duration` | handle | A span of time with nanosecond precision, made with `time.duration_millis(ms)` and friends and passed to `time.sleep`. Guarantees: Signed 64-bit nanosecond span; cheap value type, never allocates. |
| `time.Time` | handle | A point in wall-clock time, from `time.now()`, `time.unix(sec)` or `time.from_unix_seconds(sec)`. Guarantees: Wall-clock instant (nanosecond epoch timestamp + UTC/local formatting tag); use `time.now_ms()` for monotonic intervals. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn now_ms() -> i64` | `cfire::time::now_ms()` | Returns monotonic milliseconds from `std::chrono::steady_clock`. Guarantees: Monotonic (never jumps backwards on NTP/wall-clock changes); suitable for timeouts and elapsed measurements. | `t0 := time.now_ms()` |
| `fn now_us() -> i64` | `cfire::time::now_us()` | Returns monotonic microseconds from `std::chrono::steady_clock`. | `us0 := time.now_us()` |
| `fn from_ymd(year: i32, month: i32, day: i32) -> Time!` | `cfire::time::from_ymd(year, month, day)` | Constructs a UTC midnight `Time` from a validated calendar date `(year, month, day)`. | `d := try time.from_ymd(2026, 12, 12)` |
| `fn unix_seconds() -> i64` | `cfire::time::unix_seconds()` | Returns current UTC Unix timestamp in seconds. | `ts := time.unix_seconds()` |
| `fn sleep_ms(ms: i64)` | `cfire::time::sleep_ms(ms)` | Sleeps the current thread for `ms` milliseconds. | `time.sleep_ms(10)` |
| `fn sleep_ctx(ctx: context.Context, ms: i64) -> bool` | `cfire::time::sleep_ctx(ctx, ms)` | Sleeps the current thread for `ms` or until `ctx` is cancelled; returns true if completed without cancellation. | `ok := time.sleep_ctx(ctx, 50)` |
| `fn now() -> Time` | `cfire::time::now()` | Returns current wall clock `Time` instant. | `t := time.now()` |
| `fn unix(sec: i64, nsec: i64 = 0) -> Time` | `cfire::time::unix(sec, nsec)` | Constructs a `Time` instant from Unix seconds and nanoseconds. | `t := time.unix(1700000000)` |
| `fn parse_rfc3339(s: str) -> Time!` | `cfire::time::parse_rfc3339(s)` | Parses an RFC 3339 / ISO 8601 timestamp string into a `Time` instant. | `t := try time.parse_rfc3339("2026-10-18T12:00:00Z")` |
| `fn duration_seconds(s: i64) -> Duration` | `cfire::time::duration_seconds(s)` | Constructs a typed `Duration` representing `s` seconds. | `d := time.duration_seconds(5)` |
| `fn duration_millis(ms: i64) -> Duration` | `cfire::time::duration_millis(ms)` | Constructs a typed `Duration` representing `ms` milliseconds. | `d := time.duration_millis(250)` |
| `fn duration_nanos(n: i64) -> Duration` | `cfire::time::duration_nanos(n)` | Constructs a Duration from nanoseconds. | `d := time.duration_nanos(1000)` |
| `fn duration_micros(us: i64) -> Duration` | `cfire::time::duration_micros(us)` | Constructs a Duration from microseconds. | `d := time.duration_micros(500)` |
| `fn duration_minutes(m: i64) -> Duration` | `cfire::time::duration_minutes(m)` | Constructs a Duration from minutes. | `d := time.duration_minutes(5)` |
| `fn duration_hours(h: i64) -> Duration` | `cfire::time::duration_hours(h)` | Constructs a Duration from hours. | `d := time.duration_hours(2)` |
| `fn from_unix_seconds(sec: i64) -> Time` | `cfire::time::from_unix_seconds(sec)` | Constructs a Time instant from Unix epoch seconds. | `t := time.from_unix_seconds(1700000000)` |
| `fn sleep(d: Duration)` | `cfire::time::sleep(d)` | Sleeps the current thread for duration `d`. | `time.sleep(time.duration_millis(50))` |
| `fn (t: Time) utc() -> Time` | `t.utc()` | Returns the same instant formatted with UTC (`+00:00` / `Z`). | `u := t.utc()` |
| `fn (t: Time) local() -> Time` | `t.local()` | Returns the same instant tagged with the host's local timezone offset for display. | `loc := t.local()` |
| `fn (t: Time) format_rfc3339() -> str` | `t.format_rfc3339()` | Formats `t` as RFC 3339 (`...Z` for UTC, `...+HH:MM`/`-HH:MM` when localized). | `s := t.local().format_rfc3339()` |
| `fn (t: Time) format(pattern: str) -> str` | `t.format(pattern)` | Formats `t` using `%Y`, `%m`, `%d`, `%H`, `%M`, `%S`, `%z`, `%:z`, `%Z`, `%a`/`%A`, `%b`/`%B`, `%%` (CRT-safe). | `s := t.local().format("%Y-%m-%d %H:%M:%S")` |
| `fn (t: Time) unix_seconds() -> i64` | `t.unix_seconds()` | Returns Unix seconds since epoch. | `sec := t.unix_seconds()` |
| `fn (t: Time) unix_millis() -> i64` | `t.unix_millis()` | Returns Unix milliseconds since epoch. | `ms := t.unix_millis()` |
| `fn (t: Time) unix_nanos() -> i64` | `t.unix_nanos()` | Returns Unix nanoseconds since epoch. | `ns := t.unix_nanos()` |
| `fn (t: Time) year() -> i32` | `t.year()` | Returns calendar year in `t`'s offset (UTC or local). | `y := t.year()` |
| `fn (t: Time) month() -> i32` | `t.month()` | Returns calendar month (`1..=12`) in `t`'s offset. | `m := t.month()` |
| `fn (t: Time) day() -> i32` | `t.day()` | Returns day of month (`1..=31`) in `t`'s offset. | `d := t.day()` |
| `fn (t: Time) weekday() -> i32` | `t.weekday()` | Returns day of week (`0 = Sunday .. 6 = Saturday`) in `t`'s offset. | `wd := t.weekday()` |
| `fn (t: Time) day_of_year() -> i32` | `t.day_of_year()` | Returns 1-based day of year (`1..=366`) in `t`'s offset. | `doy := t.day_of_year()` |
| `fn (t: Time) hour() -> i32` | `t.hour()` | Returns hour (`0..=23`) in `t`'s offset. | `h := t.hour()` |
| `fn (t: Time) minute() -> i32` | `t.minute()` | Returns minute (`0..=59`) in `t`'s offset. | `min := t.minute()` |
| `fn (t: Time) second() -> i32` | `t.second()` | Returns second (`0..=59`) in `t`'s offset. | `sec := t.second()` |
| `fn (t: Time) add(d: Duration) -> Time` | `t.add(d)` | Advances `t` by duration `d`, preserving its timezone offset. | `t2 := t.add(time.duration_seconds(5))` |
| `fn (t: Time) sub(other: Time) -> Duration` | `t.sub(other)` | Returns elapsed `Duration` between `t` and `other`. | `diff := t2.sub(t1)` |
| `fn (d: Duration) as_nanos() -> i64` | `d.as_nanos()` | Returns total nanoseconds. | `ns := d.as_nanos()` |
| `fn (d: Duration) as_micros() -> i64` | `d.as_micros()` | Returns whole microseconds. | `us := d.as_micros()` |
| `fn (d: Duration) as_millis() -> i64` | `d.as_millis()` | Returns whole milliseconds. | `ms := d.as_millis()` |
| `fn (d: Duration) as_seconds() -> f64` | `d.as_seconds()` | Returns duration in seconds as `f64`. | `sec := d.as_seconds()` |

### `core:unicode` (`unicode`) — UTF-8 Decoding, Rune Counting & Unicode Manipulation

- **Auto-Link Flags:** `(header-only)`
- **Overview:** RFC 3629 UTF-8 validation and Unicode case folding (`unicode.to_lower`/`to_upper`). For everyday code-point counts and iteration, prefer built-in `s.length()` and `for ch in s` / `s.chars()`.

**Practical Example:**
```cf
package main

import "core:unicode"

fn main() {
    text := "cfire 🔥 世界"
    // Validate RFC 3629 UTF-8 byte sequences
    if unicode.is_valid_utf8(text) {
        rune_count := unicode.rune_count(text)
        println("Unicode scalar value count: {}", rune_count) // 10 runes
    }

    // Decode into individual 32-bit scalar codepoints
    runes := unicode.runes(text)
    for r in runes {
        println("Rune: U+{:04X}", r)
    }
}
```

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn rune_count(s: str) -> usize` | `cfire::unicode::rune_count(s)` | Counts Unicode scalar values in `s` (prefer built-in `s.length()` returning `i64`). | `count := unicode.rune_count("Hello, 世界! 🚀")` |
| `fn runes(s: str) -> []u32` | `cfire::unicode::runes(s)` | Decodes UTF-8 codepoints in `s` into `[]u32` (prefer built-in `s.chars()` returning `[]char`). | `cps := unicode.runes("cfire 🔥")` |
| `fn is_valid_utf8(s: str) -> bool` | `cfire::unicode::is_valid_utf8(s)` | Validates whether a string consists of strictly valid RFC 3629 UTF-8 byte sequences. | `ok := unicode.is_valid_utf8(payload)` |
| `fn encode_rune(r: u32) -> str` | `cfire::unicode::encode_rune(r)` | Encodes a 32-bit Unicode codepoint into its UTF-8 string representation. | `encoded := unicode.encode_rune(0x1F525)` |
| `fn to_lower(s: str) -> str` | `cfire::unicode::to_lower(s)` | Converts Latin, Greek, and Cyrillic Unicode characters to lowercase. | `lower := unicode.to_lower("HELLO, СВЕТ!")` |
| `fn to_upper(s: str) -> str` | `cfire::unicode::to_upper(s)` | Converts Latin, Greek, and Cyrillic Unicode characters to uppercase. | `upper := unicode.to_upper("hello, свет!")` |

### `ext:ai` (`ai`) — On-Device & Cloud AI, Agent Orchestration, Document Ingestion & MCP

- **Auto-Link Flags:** `(POSIX sockets + TLS + AVX2/NEON SIMD + NaturalLanguage / PDFKit / Vision / Tesseract)`
- **Overview:** Unified AI SDK built around stateful `Client` and `Agent` objects supporting Cross-Platform On-Device Intelligence (`ai.local()` / `ai.apple()`: `NaturalLanguage`/`PDFKit`/`Vision` on Apple; dynamic `libtesseract`/`pdftotext` + pure C++23 decoders and AVX2/NEON SIMD on Linux/Windows/WASM), OpenAI (`ai.openai()`), Anthropic Claude (`ai.anthropic()`), Google Gemini (`ai.gemini()`), Ollama (`ai.ollama()`), vLLM/llama.cpp (`ai.openai_compatible()`), and deterministic offline mocks (`ai.mock()`, `ai.mock_sequence()`), with multi-turn tool-calling agents (`make(ai.Agent, client, model)`), self-correcting structured outputs (`Client.generate_struct[T]`, `Agent.run_struct[T]`, `Agent.run_struct_validated[T]`) backed by compile-time `validate:"..."` struct tags, stateful client embeddings/OCR/language recognition (`Client.embed`, `Client.embed_image`, `Client.ocr`, `Client.detect_language`), pure stateless document parsers (`load_document`, `chunk_document`), SIMD vector math (`cosine_similarity`, `l2_distance`, `dot_product`, `normalize`), and a Model Context Protocol server (`McpServer`) that shares tool definitions with `Agent` (`use_mcp`).

**Practical Example:**
```cf
package main

import "ext:ai"
import "ext:db/sqlite"
import "core:json"

type SearchArgs struct {
    query: str `json:"query" desc:"Semantic search query" validate:"non_empty"`
    limit: i32 `json:"limit" desc:"Maximum results to return" validate:"min=1,max=10"`
}

type DocHit struct {
    title: str `sql:"title" json:"title"`
    score: f64 `sql:"score" json:"score"`
}

fn main() {
    // 1. Compile-time JSON Schema reflection & validation constraints for LLM tools
    println("Tool schema: {}", json.schema[SearchArgs]())

    // 2. Parse & chunk structured documents (.pdf, .pptx, .docx, .odt, .epub, .md)
    doc := try ai.parse_document("# Systems Guide\nZero-overhead C++23 memory safety.\n# Vector SQLite\nEmbedded SIMD vector similarity search and RAG.", "guide.md")
    chunks := ai.chunk_document(doc, 256, 32)

    // 3. Stateful on-device AI client + SQLite SIMD vector similarity search
    client := ai.local()
    mut db := try sqlite.open(":memory:")
    defer db.close()
    try db.exec("CREATE TABLE docs (title TEXT, vec BLOB)")

    for ch in chunks {
        vec := try client.embed(ch.text)
        try db.exec("INSERT INTO docs VALUES (?1, ?2)", ch.title, vec)
    }

    qvec := try client.embed("vector search in sqlite")
    hits := try db.query[DocHit](
        "SELECT title, vec_cosine_similarity(vec, ?1) AS score FROM docs ORDER BY score DESC LIMIT 1",
        qvec
    )
    println("Top match: {} (score={})", hits[0].title, hits[0].score)
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `ai.Provider` | enum | Which model API a `Client` talks to. Variants: `OpenAI`, `Anthropic`, `Gemini`, `Ollama`, `OpenAICompatible`, `Local`, `Apple`, `Mock`. |
| `ai.Client` | handle | A connection to a model provider; send it messages, optionally with tools. |
| `ai.Agent` | handle | A client plus a tool registry that runs the tool-calling loop for you. |
| `ai.McpServer` | handle | A Model Context Protocol server exposing your tools over stdio. |
| `ai.Message` | struct | One chat message. Fields: `role: str`, `content: str`, `attachments: []Attachment`, `tool_calls: []ToolCall`, `tool_call_id: str`, `tool_name: str`, `is_error: bool`. |
| `ai.Tool` | struct | A tool the model may call; usually built with `ai.tool_def[T]`. Fields: `name: str`, `description: str`, `schema_json: str`, `parameters_schema: str`. |
| `ai.ToolCall` | struct | A model's request to run one tool. Fields: `id: str`, `name: str`, `arguments_json: str`. |
| `ai.ChatResponse` | struct | A model's reply. Fields: `text: str`, `model: str`, `tool_calls: []ToolCall`. |
| `ai.Attachment` | struct | A file attached to a message. Fields: `filename: str`, `mime_type: str`, `extracted_text: str`. |
| `ai.Document` | struct | A parsed document (`ai.parse_document`). Fields: `path: str`, `mime_type: str`, `format: str`, `text: str`, `sections: []DocumentSection`. |
| `ai.DocumentSection` | struct | One section of a document, as `ai.chunk_document` returns them. Fields: `index: i32`, `title: str`, `text: str`. |
| `ai.ZipEntry` | struct | One file from a zip archive. Fields: `name: str`, `content: str`. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn local() -> Client` | `cfire::ai::local()` | Creates a cross-platform on-device `Client` (`default_model: "local"`) backed by Apple `NaturalLanguage`/`Vision`/`PDFKit` on macOS/iOS and `libtesseract`/`pdftotext` + pure C++23 SIMD embeddings on Linux/Windows/WASM. | `client := ai.local()` |
| `fn apple() -> Client` | `cfire::ai::apple()` | Creates a native Apple Intelligence `Client` (`Provider::Apple`) backed by Apple `FoundationModels` on macOS/iOS 26+ (returns an explicit unavailable `Error` when unsupported). | `client := ai.apple()` |
| `fn apple_available() -> bool` | `cfire::ai::apple_available()` | Returns `true` when Apple Intelligence `FoundationModels` is available on the current macOS/iOS device. | `if ai.apple_available() { ... }` |
| `fn apple_prewarm(instructions: str = "")` | `cfire::ai::apple_prewarm(instructions)` | Prewarms an Apple Intelligence `FoundationModels` session asynchronously in the background with optional system instructions. | `ai.apple_prewarm(sys_prompt)` |
| `fn openai(api_key: str = "", model: str = "gpt-4o-mini") -> Client` | `cfire::ai::openai(api_key, model)` | Creates an OpenAI client (reads `OPENAI_API_KEY` if `api_key` is empty). | `client := ai.openai()` |
| `fn anthropic(api_key: str = "", model: str = "claude-3-5-sonnet-latest") -> Client` | `cfire::ai::anthropic(api_key, model)` | Creates an Anthropic Claude client (reads `ANTHROPIC_API_KEY` if `api_key` is empty). | `client := ai.anthropic()` |
| `fn gemini(api_key: str = "", model: str = "gemini-2.5-flash") -> Client` | `cfire::ai::gemini(api_key, model)` | Creates a Google Gemini client (reads `GEMINI_API_KEY` or `GOOGLE_API_KEY` if `api_key` is empty). | `client := ai.gemini()` |
| `fn ollama(host: str = "http://127.0.0.1:11434", model: str = "llama3.2") -> Client` | `cfire::ai::ollama(host, model)` | Creates a local Ollama client (uses `OLLAMA_HOST` if set). | `client := ai.ollama()` |
| `fn openai_compatible(base_url: str, api_key: str = "", model: str = "default") -> Client` | `cfire::ai::openai_compatible(base_url, api_key, model)` | Creates a client for any OpenAI-compatible server (`vLLM`, `llama-server`, `LM Studio`, `Groq`, `Together`, `DeepSeek`). | `client := ai.openai_compatible("http://127.0.0.1:8080/v1")` |
| `fn mock(handler: fn([]Message, []Tool) -> ChatResponse!) -> Client` | `cfire::ai::mock(handler)` | Creates a deterministic offline mock `Client` for unit-testing multi-turn `Agent` tool loops and structured output validation retries without network access. | `client := ai.mock(|msgs, tools| -> ai.ChatResponse! { ... })` |
| `fn mock_sequence(responses: []ChatResponse) -> Client` | `cfire::ai::mock_sequence(responses)` | Creates a deterministic offline `Client` that replays a scripted sequence of `ChatResponse` turns in order. | `client := ai.mock_sequence(turns)` |
| `fn user(content: str) -> Message` | `cfire::ai::user(content)` | Constructs a user role `Message`. | `m := ai.user("Summarize this file.")` |
| `fn user_with_file(content: str, file_path: str) -> Message!` | `cfire::ai::user_with_file(content, file_path)` | Constructs a multimodal user `Message` with an attached file (`.png`, `.jpg`, `.webp`, `.bmp`, `.pdf`, `.docx`, `.pptx`, `.xlsx`, `.odt`, `.odp`, `.ods`, `.epub`, `.html`, `.csv`, `.wav`). | `m := try ai.user_with_file("Describe this diagram", "arch.png")` |
| `fn load_attachment(path: str) -> Attachment!` | `cfire::ai::load_attachment(path)` | Loads a file from disk into a MIME-typed multimodal `Attachment` (populating extracted Markdown automatically for Office/OpenDocument/EPUB/text formats). | `att := try ai.load_attachment("slides.pptx")` |
| `fn detect_mime_type(path_or_name: str, data: []byte = []) -> str` | `cfire::ai::detect_mime_type(path_or_name, data)` | Detects the MIME type of a file from magic bytes (`%PDF-`, `PNG`, `BMP`, `JPEG`, `WEBP`, `ZIP`/OOXML/ODF/EPUB) and filename extension. | `mime := ai.detect_mime_type("report.pdf")` |
| `fn load_document(path: str) -> Document!` | `cfire::ai::load_document(path)` | Extracts structured Markdown and per-page/per-slide `sections` (`[]DocumentSection`) from `.pdf` (Apple `PDFKit`, Linux `pdftotext`, or portable C++23 `/FlateDecode` + `/ToUnicode` CMap), `.docx`, `.pptx`, `.xlsx`, `.odt`, `.odp`, `.ods`, `.epub`, `.html`, `.md`, `.csv`, or image files. | `doc := try ai.load_document("deck.pptx")` |
| `fn parse_document(data: []byte, filename: str = "document.txt") -> Document!` | `cfire::ai::parse_document(data, filename)` | Parses an in-memory byte slice or string into a structured `Document` with page/slide `sections`. | `doc := try ai.parse_document(raw_bytes, "spec.docx")` |
| `fn chunk_document(doc: Document, max_chars: i32 = 512, overlap: i32 = 64) -> []DocumentSection` | `cfire::ai::chunk_document(doc, max_chars, overlap)` | Splits a `Document` into RAG-ready chunks while preserving each chunk's 1-based page/slide `index` and section `title`. | `chunks := ai.chunk_document(doc, 512, 64)` |
| `fn system(content: str) -> Message` | `cfire::ai::system(content)` | Constructs a system instruction `Message`. | `m := ai.system("You are a concise coding assistant.")` |
| `fn assistant(content: str) -> Message` | `cfire::ai::assistant(content)` | Constructs an assistant role `Message`. | `m := ai.assistant("Here is the summary:")` |
| `fn tool_result(tool_call_id: str, tool_name: str, content: str, is_error: bool = false) -> Message` | `cfire::ai::tool_result(tool_call_id, tool_name, content, is_error)` | Constructs a tool-result `Message` correlated with a model `ToolCall` (`id` and `name`). | `m := ai.tool_result(tc.id, tc.name, output)` |
| `fn tool_def[T](name: str, description: str) -> Tool` | `cfire::ai::tool_def<T>(name, description)` | Constructs a typed LLM `Tool` definition whose JSON Schema is derived at compile time from struct `T`. | `t := ai.tool_def[WeatherArgs]("get_weather", "Look up current weather")` |
| `fn (mut c: Client) set_model(model: str)` | `c.set_model(model)` | Sets the client's stateful `default_model` used by 1-argument `ask`, `embed`, `embed_image`, and `generate_struct[T]` calls. | `client.set_model("gpt-4o")` |
| `fn (c: Client) model() -> str` | `c.model()` | Returns the client's active `default_model`. | `m := client.model()` |
| `fn (c: Client) ask(prompt: str) -> str!` | `c.ask(prompt)` | Executes a single-turn prompt using `c.model()` (or pass `(model, prompt, system_prompt)` to override) and returns the assistant text response. | `reply := try client.ask("Hello!")` |
| `fn (c: Client) ask_with_file(prompt: str, file_path: str) -> str!` | `c.ask_with_file(prompt, file_path)` | Executes a multimodal prompt with an attached image, PDF, slide deck, or document. | `ans := try client.ask_with_file("Summarize this PDF", "paper.pdf")` |
| `fn (c: Client) chat(messages: []Message) -> ChatResponse!` | `c.chat(messages)` | Executes a multi-turn chat completion returning text, tool calls, and token usage. | `res := try client.chat(msgs)` |
| `fn (c: Client) chat_with_tools(messages: []Message, tools: []Tool) -> ChatResponse!` | `c.chat_with_tools(messages, tools)` | Executes a chat completion with compile-time schema-typed `tools` and returns any requested `ToolCall` invocations. | `res := try client.chat_with_tools(msgs, [weather_tool])` |
| `fn (c: Client) stream(messages: []Message, on_delta: fn(str)) -> str!` | `c.stream(messages, on_delta)` | Streams tokens in real time via SSE across OpenAI, Anthropic, Gemini, or Ollama, invoking `on_delta` for each token chunk. | `full := try client.stream(msgs, |tok| { print("{}", tok) })` |
| `fn (c: Client) generate_struct[T](prompt: str) -> T!` | `c.generate_struct<T>(prompt)` | Enforces `json.schema[T]()` on the model response, parses and validates `T` (including `validate:"..."` constraints), and automatically feeds validation errors back to the model to self-correct. | `inv := try client.generate_struct[Invoice](raw_text)` |
| `fn (c: Client) generate_struct_once[T](prompt: str, system_prompt: str = "") -> T!` | `c.generate_struct_once<T>(prompt, system_prompt)` | Enforces `json.schema[T]()` with an optional `system_prompt` in a single pass (`max_retries = 0`) for low-latency on-device inference. | `inv := try client.generate_struct_once[Tune](prompt, sys_prompt)` |
| `fn (c: Client) generate_struct_from_file[T](prompt: str, file_path: str) -> T!` | `c.generate_struct_from_file<T>(prompt, file_path)` | Extracts a strongly-typed `cfire` struct `T` directly from an image, PDF, slide deck, or document using compile-time `json.schema[T]()` with self-correcting validation retries. | `inv := try client.generate_struct_from_file[Invoice]("Extract fields", "receipt.png")` |
| `fn (c: Client) embed(text: str) -> []f32!` | `c.embed(text)` | Generates a normalized `[]f32` embedding vector using `c`'s provider and `default_model` (or pass `(model, text)` to override). | `vec := try client.embed("compile-time memory safety")` |
| `fn (c: Client) embed_image(path: str) -> []f32!` | `c.embed_image(path)` | Computes a normalized `[]f32` visual/multimodal embedding vector for an image file using `c`'s provider (`ai.local()` decodes PNG/BMP/PPM pixels in pure C++23 with 4x4 RGB/Luma moments, Sobel HOG edge histograms, 8x8 dHash, and fused OCR semantics). | `ivec := try client.embed_image("chart.png")` |
| `fn (c: Client) ocr(path: str) -> str!` | `c.ocr(path)` | Extracts text from an image file using `c`'s provider (`Vision.framework` on macOS/iOS, `libtesseract.so.5` / `tesseract` CLI on Linux, PNG/JPEG metadata, or cloud multimodal vision). | `text := try client.ocr("receipt.png")` |
| `fn (c: Client) detect_language(text: str) -> str` | `c.detect_language(text)` | Detects the dominant BCP-47 language code (e.g. `"en"`, `"es"`, `"ja"`) using Apple `NLLanguageRecognizer` on macOS/iOS or portable UTF-8 script/stopword classification. | `lang := client.detect_language("Bonjour tout le monde")` |
| `fn cosine_similarity(a: []f32, b: []f32) -> f32` | `cfire::ai::cosine_similarity(a, b)` | Computes the cosine similarity in `[-1.0, 1.0]` between two `[]f32` embedding vectors. | `sim := ai.cosine_similarity(v1, v2)` |
| `fn l2_distance(a: []f32, b: []f32) -> f32` | `cfire::ai::l2_distance(a, b)` | Computes the Euclidean (L2) distance between two `[]f32` vectors. | `dist := ai.l2_distance(v1, v2)` |
| `fn dot_product(a: []f32, b: []f32) -> f32` | `cfire::ai::dot_product(a, b)` | Computes the inner product of two `[]f32` vectors. | `dot := ai.dot_product(v1, v2)` |
| `fn normalize(v: []f32) -> []f32` | `cfire::ai::normalize(v)` | Returns an L2-normalized unit vector copy of `v`. | `unit := ai.normalize(raw_vec)` |
| `fn chunk_text(text: str, max_chars: i32 = 512, overlap: i32 = 64) -> []str` | `cfire::ai::chunk_text(text, max_chars, overlap)` | Splits a document into overlapping paragraph/sentence-aware chunks for RAG indexing. | `chunks := ai.chunk_text(markdown, 512, 64)` |
| `fn make(client: Client, model: str = "", system_prompt: str = "") -> Agent` | `cfire::ai::make_agent(client, model, system_prompt)` | `make(ai.Agent, client, model, system_prompt)` creates a stateful multi-turn `Agent` that runs tool calls through `client`. Guarantees: Shares `client` configuration; runs bounded tool-calling turns up to `.set_max_steps()`. Options: `client: Client` (required): Configured `ai.Client` handle backing completions. `model: str` (default `""`): Optional model override (`""` uses `client`'s active model). `system_prompt: str` (default `""`): System instruction prepended to every agent turn. | `mut agent := make(ai.Agent, client, "gpt-4o")` |
| `fn (mut a: Agent) register_tool[Args](name: str, description: str, handler: fn(Args) -> R!)` | `a.register_tool<Args>(name, description, handler)` | Registers a schema-typed tool on the `Agent` (`handler` may return `str`, `str!`, or any JSON-serializable struct `R` / `R!`; errors are returned to the LLM to self-correct). | `agent.register_tool[LookupArgs]("lookup", "Lookup item", |args| { return item })` |
| `fn (mut a: Agent) register_tool_action(name: str, description: str, handler: fn() -> R!)` | `a.register_tool_action(name, description, handler)` | Registers a parameterless tool on the `Agent`. | `agent.register_tool_action("ping", "Health check", || { return "pong" })` |
| `fn (mut a: Agent) use_mcp(mcp: McpServer)` | `a.use_mcp(mcp)` | Mounts all tools registered on `mcp` directly into the `Agent`. | `agent.use_mcp(mcp)` |
| `fn (mut a: Agent) set_max_steps(steps: i32)` | `a.set_max_steps(steps)` | Configures the maximum number of tool-calling turns per `run` (default `8`). | `agent.set_max_steps(10)` |
| `fn (mut a: Agent) set_max_retries(retries: i32)` | `a.set_max_retries(retries)` | Configures the maximum number of self-correction retries for tool or output validation failures (default `2`). | `agent.set_max_retries(3)` |
| `fn (mut a: Agent) run(prompt: str) -> str!` | `a.run(prompt)` | Runs the multi-turn agent loop until the model produces a final text response. | `reply := try agent.run("Check the deployment status")` |
| `fn (mut a: Agent) run_messages(messages: []Message) -> ChatResponse!` | `a.run_messages(messages)` | Appends `messages` to the agent history and runs the multi-turn tool loop, returning the final `ChatResponse`. | `res := try agent.run_messages([ai.user("Hello")])` |
| `fn (mut a: Agent) run_struct[Out](prompt: str) -> Out!` | `a.run_struct<Out>(prompt)` | Runs the multi-turn agent loop and extracts a validated struct `Out` (automatically retrying on schema or `validate:"..."` failures). | `report := try agent.run_struct[Report]("Generate the status report")` |
| `fn (mut a: Agent) run_struct_validated[Out](prompt: str, validator: fn(Out) -> void!) -> Out!` | `a.run_struct_validated<Out>(prompt, validator)` | Runs the multi-turn agent loop, parses `Out`, and executes custom cross-field `validator` logic (feeding any `error(...)` back to the model to self-correct). | `report := try agent.run_struct_validated[Report]("Summarize", |r: Report| -> void! { ... })` |
| `fn (a: Agent) history() -> []Message` | `a.history()` | Returns the accumulated multi-turn conversation and tool-call `[]Message` history. | `msgs := agent.history()` |
| `fn (mut a: Agent) clear_history()` | `a.clear_history()` | Clears the agent's conversation history. | `agent.clear_history()` |
| `fn make(name: str, version: str = "1.0.0") -> McpServer` | `cfire::ai::make_mcp_server(name, version)` | `make(ai.McpServer, name, version)` creates a Model Context Protocol (MCP) server that serves registered tools over stdio. | `mut mcp := make(ai.McpServer, "docs", "1.0.0")` |
| `fn (mut s: McpServer) register_tool[T](name: str, description: str, handler: fn(T) -> R!)` | `s.register_tool<T>(name, description, handler)` | Registers an MCP tool whose input schema is derived from `T` (`json.schema[T]()`) and whose handler may return `str`, `str!`, or any JSON-serializable struct `R` / `R!`. | `mcp.register_tool[Query]("search", "Search docs", |q| { return "ok" })` |
| `fn (mut s: McpServer) register_tool_action(name: str, description: str, handler: fn() -> R!)` | `s.register_tool_action(name, description, handler)` | Registers a parameterless MCP tool. | `mcp.register_tool_action("status", "Server status", || { return "ready" })` |
| `fn (mut s: McpServer) handle_jsonrpc(req_json: str) -> str` | `s.handle_jsonrpc(req_json)` | Processes a single MCP JSON-RPC 2.0 request (`initialize`, `tools/list`, `tools/call`, `ping`) and returns the JSON-RPC response string. | `resp := mcp.handle_jsonrpc(line)` |
| `fn (mut s: McpServer) serve_stdio() -> i32` | `s.serve_stdio()` | Runs the MCP JSON-RPC 2.0 server loop over `stdin`/`stdout`. | `mcp.serve_stdio()` |
| `fn create_zip(entries: []ZipEntry) -> []byte` | `cfire::ai::create_zip(entries)` | Constructs an in-memory zip archive from `ZipEntry{name, content}` entries. | `z := ai.create_zip([ai.ZipEntry{name: "a.txt", content: "hello"}])` |

### `ext:audio` (`audio`) — Audio Engine, Polyphonic Mixer, Synth & WAV

- **Auto-Link Flags:** `(AudioToolbox / WinMM / WebAudio / ALSA)`
- **Overview:** Multi-target audio synthesis, RIFF/WAV encoding and decoding, polyphonic `Sound` playback with pitch/pan/looping, and real-time float32 `Stream` DSP across macOS, iOS, Windows, WebAssembly, and Linux.

**Practical Example:**
```cf
package main

import "ext:audio"

fn main() {
    try audio.init(48000, 2)
    defer audio.close()
    audio.set_master_volume(0.8)

    // 1. Zero-asset procedural sound effect playback
    coin_wave := audio.gen_sfx(audio.SfxPreset::Coin)
    coin_sfx := audio.load_sound_from_wave(coin_wave)
    coin_sfx.play()

    // 2. Synthesize tone, encode/save as 16-bit RIFF WAV, and stream live DSP
    tone := audio.gen_tone(audio.Waveform::Sine, 440.0, 0.25, 0.5)
    try audio.save_wav(tone, "a440.wav")

    stream := try audio.open_stream(48000, 2)
    if stream.needs_data(2048) {
        stream.push_samples(tone.samples)
    }
    println("Audio RMS: {}, Peak: {}", audio.rms_level(), audio.peak_level())
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `audio.SessionMode` | enum | Audio session behavior on mobile targets (`Ambient` mixes & obeys silent switch, `Playback` mixes & ignores silent switch, `Solo` pauses other background audio). Variants: `Ambient`, `Playback`, `Solo`. |
| `audio.Waveform` | enum | Oscillator shape for `audio.gen_tone` and `audio.gen_chirp`. Variants: `Sine`, `Square`, `Saw`, `Triangle`, `Noise`. |
| `audio.SfxPreset` | enum | A procedural sound effect for `audio.gen_sfx`. Variants: `Tap`, `Coin`, `Laser`, `Explosion`, `PowerUp`, `Jump`, `Alert`. |
| `audio.Wave` | struct | An in-memory waveform: interleaved `f32` samples in `-1.0`..`1.0`. Fields: `samples: []f32`, `sample_rate: i32`, `channels: i32`. |
| `audio.Sound` | handle | A wave registered with the mixer, playable many times at once (polyphonic). |
| `audio.Stream` | handle | A real-time output stream you push samples into, for custom synthesis. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn init(sample_rate: i32 = 48000, channels: i32 = 2) -> void!` | `cfire::audio::init(sample_rate, channels)` | Initializes the hardware audio output queue (or headless software mixer in CI). | `try audio.init(48000, 2)` |
| `fn close()` | `cfire::audio::close()` | Stops all active sounds and streams and releases audio hardware resources. | `defer audio.close()` |
| `fn is_ready() -> bool` | `cfire::audio::is_ready()` | Returns `true` if the audio subsystem is initialized. | `if audio.is_ready() { ... }` |
| `fn has_hardware_output() -> bool` | `cfire::audio::has_hardware_output()` | Returns `true` when audio is backed by a live OS hardware output device rather than the headless software mixer. | `if audio.has_hardware_output() { ... }` |
| `fn set_session_mode(mode: SessionMode)` | `cfire::audio::set_session_mode(mode)` | Configures the OS audio session category (`Ambient`, `Playback`, `Solo`) for mixing and silent-switch behavior on mobile platforms. | `audio.set_session_mode(audio.SessionMode::Ambient)` |
| `fn set_idle_suspend_ms(ms: i64)` | `cfire::audio::set_idle_suspend_ms(ms)` | Opts into automatic engine pause after `ms` milliseconds of silence (`0` disables idle suspend, default). | `audio.set_idle_suspend_ms(15000)` |
| `fn set_master_volume(vol: f32)` | `cfire::audio::set_master_volume(vol)` | Sets the master output volume multiplier (`0.0` to `1.0`). | `audio.set_master_volume(0.8)` |
| `fn master_volume() -> f32` | `cfire::audio::master_volume()` | Returns the current master output volume multiplier. | `v := audio.master_volume()` |
| `fn rms_level() -> f32` | `cfire::audio::rms_level()` | Returns the live master RMS amplitude (`0.0` to `1.0`) for UI audio meters. | `rms := audio.rms_level()` |
| `fn peak_level() -> f32` | `cfire::audio::peak_level()` | Returns the live master peak amplitude (`0.0` to `1.0`) for UI visualizers. | `pk := audio.peak_level()` |
| `fn create_wave(duration_sec: f32, sample_rate: i32 = 48000, channels: i32 = 2) -> Wave` | `cfire::audio::create_wave(duration_sec, sample_rate, channels)` | Creates a zero-initialized in-memory `Wave` buffer for layering procedural tone and noise bursts. | `mut w := audio.create_wave(0.25, 48000, 2)` |
| `fn gen_tone(kind: Waveform, freq_hz: f32, duration_sec: f32, volume: f32 = 0.5) -> Wave` | `cfire::audio::gen_tone(kind, freq_hz, duration_sec, volume)` | Synthesizes a stereo waveform (`Sine`, `Square`, `Saw`, `Triangle`, `Noise`) with smooth ADSR envelope. | `w := audio.gen_tone(audio.Waveform::Sine, 440.0, 0.25, 0.5)` |
| `fn gen_chirp(start_hz: f32, end_hz: f32, duration_sec: f32, kind: Waveform = Waveform::Sine, volume: f32 = 0.5) -> Wave` | `cfire::audio::gen_chirp(start_hz, end_hz, duration_sec, kind, volume)` | Synthesizes a frequency-swept tone from `start_hz` to `end_hz`. | `sweep := audio.gen_chirp(220.0, 880.0, 0.2, audio.Waveform::Saw, 0.4)` |
| `fn gen_sfx(preset: SfxPreset) -> Wave` | `cfire::audio::gen_sfx(preset)` | Generates a zero-asset procedural sound effect (`Tap`, `Coin`, `Laser`, `Explosion`, `PowerUp`, `Jump`, `Alert`). | `coin := audio.gen_sfx(audio.SfxPreset::Coin)` |
| `fn (w: Wave) frame_count() -> i32` | `w.frame_count()` | Returns the total number of audio frames in the waveform. | `frames := w.frame_count()` |
| `fn (w: Wave) duration_sec() -> f32` | `w.duration_sec()` | Returns the duration of the waveform in seconds. | `secs := w.duration_sec()` |
| `fn (mut w: Wave) mix_tone_burst(start_sec: f32, duration_sec: f32, start_hz: f32, end_hz: f32, amp: f32, decay_rate: f32 = 8.0, kind: Waveform = Waveform::Sine)` | `w.mix_tone_burst(start_sec, duration_sec, start_hz, end_hz, amp, decay_rate, kind)` | Mixes an exponentially decaying swept oscillator burst into an existing `Wave` buffer. | `w.mix_tone_burst(0.0, 0.12, 880.0, 440.0, 0.4, 12.0, audio.Waveform::Sine)` |
| `fn (mut w: Wave) mix_noise_burst(start_sec: f32, duration_sec: f32, amp: f32, decay_rate: f32 = 12.0, seed: u32 = 0x51A7F00D)` | `w.mix_noise_burst(start_sec, duration_sec, amp, decay_rate, seed)` | Mixes an exponentially decaying deterministic noise transient into an existing `Wave` buffer. | `w.mix_noise_burst(0.0, 0.08, 0.35, 18.0)` |
| `fn (mut w: Wave) clamp_samples(limit: f32 = 0.98)` | `w.clamp_samples(limit)` | Clamps all samples in the `Wave` buffer to `[-limit, limit]`. | `w.clamp_samples(0.95)` |
| `fn encode_wav(wave: Wave) -> []byte` | `cfire::audio::encode_wav(wave)` | Encodes an in-memory `Wave` into a 16-bit PCM RIFF/WAV byte slice. | `wav_bytes := audio.encode_wav(w)` |
| `fn decode_wav(data: []byte) -> Wave!` | `cfire::audio::decode_wav(data)` | Decodes a RIFF/WAV byte slice (8/16/24-bit PCM or 32-bit float) into a `Wave`. | `w := try audio.decode_wav(wav_bytes)` |
| `fn save_wav(wave: Wave, path: str) -> void!` | `cfire::audio::save_wav(wave, path)` | Writes a `Wave` to disk as a standard `.wav` file. | `try audio.save_wav(w, "tone.wav")` |
| `fn load_wav(path: str) -> Wave!` | `cfire::audio::load_wav(path)` | Loads and decodes a `.wav` file from disk or app bundle. | `w := try audio.load_wav("tone.wav")` |
| `fn load_sound_from_wave(wave: Wave) -> Sound` | `cfire::audio::load_sound_from_wave(wave)` | Registers an in-memory `Wave` with the polyphonic mixer and returns a playable `Sound` handle. | `sfx := audio.load_sound_from_wave(coin)` |
| `fn load_sound(path: str) -> Sound!` | `cfire::audio::load_sound(path)` | Loads a `.wav` file from disk into a playable polyphonic `Sound` handle. | `sfx := try audio.load_sound("click.wav")` |
| `fn (s: Sound) play()` | `s.play()` | Triggers polyphonic playback of the sound. | `sfx.play()` |
| `fn (s: Sound) stop()` | `s.stop()` | Stops active voices playing this sound. | `sfx.stop()` |
| `fn (s: Sound) pause()` | `s.pause()` | Pauses active voices for this sound. | `sfx.pause()` |
| `fn (s: Sound) resume()` | `s.resume()` | Resumes paused voices for this sound. | `sfx.resume()` |
| `fn (s: Sound) is_playing() -> bool` | `s.is_playing()` | Returns `true` while any voice for this sound is playing. | `if sfx.is_playing() { ... }` |
| `fn (s: Sound) set_volume(vol: f32)` | `s.set_volume(vol)` | Sets playback gain (`0.0` to `2.0`) for this sound. | `sfx.set_volume(0.75)` |
| `fn (s: Sound) set_pitch(pitch: f32)` | `s.set_pitch(pitch)` | Sets playback pitch/rate multiplier (`1.0` = original pitch). | `sfx.set_pitch(1.25)` |
| `fn (s: Sound) set_pan(pan: f32)` | `s.set_pan(pan)` | Sets constant-power stereo pan (`-1.0` left, `0.0` center, `+1.0` right). | `sfx.set_pan(-0.5)` |
| `fn (s: Sound) set_looping(loop: bool)` | `s.set_looping(loop)` | Enables or disables seamless loop playback. | `sfx.set_looping(true)` |
| `fn open_stream(sample_rate: i32 = 48000, channels: i32 = 2) -> Stream!` | `cfire::audio::open_stream(sample_rate, channels)` | Opens a real-time push `Stream` for custom DSP synthesis. | `stream := try audio.open_stream(48000, 2)` |
| `fn (st: Stream) push_samples(samples: []f32)` | `st.push_samples(samples)` | Pushes interleaved `f32` PCM samples into the stream's lock-free ring buffer. | `stream.push_samples(pcm_chunk)` |
| `fn (st: Stream) needs_data(target_frames: i32 = 2048) -> bool` | `st.needs_data(target_frames)` | Returns `true` when buffered frames fall below `target_frames`. | `if stream.needs_data(1024) { ... }` |
| `fn (st: Stream) queued_frames() -> i32` | `st.queued_frames()` | Returns the number of frames currently buffered in the stream. | `n := stream.queued_frames()` |
| `fn (st: Stream) rms_level() -> f32` | `st.rms_level()` | Returns the stream's live RMS output amplitude (`0.0` to `1.0`). | `rms := stream.rms_level()` |
| `fn (st: Stream) peak_level() -> f32` | `st.peak_level()` | Returns the stream's live peak output amplitude (`0.0` to `1.0`). | `pk := stream.peak_level()` |
| `fn (st: Stream) set_volume(vol: f32)` | `st.set_volume(vol)` | Sets stream playback gain (`0.0` to `2.0`). | `stream.set_volume(0.8)` |
| `fn (st: Stream) play()` | `st.play()` | Starts or resumes stream playback. | `stream.play()` |
| `fn (st: Stream) pause()` | `st.pause()` | Pauses stream playback. | `stream.pause()` |
| `fn (st: Stream) stop()` | `st.stop()` | Stops and flushes the audio stream. | `stream.stop()` |
| `fn (st: Stream) close()` | `st.close()` | Closes the audio stream and releases mixer resources. | `stream.close()` |

### `ext:compress/zstd` (`zstd`) — Native Zstandard Frame Compression

- **Auto-Link Flags:** `-lzstd`
- **Overview:** Hardware-accelerated Zstandard frame compression and decompression backed by native `libzstd`.

**Practical Example:**
```cf
package main

import "ext:compress/zstd"

fn main() {
    raw := []byte("high-throughput packet trace payload ... high-throughput packet trace payload ...")

    // Hardware-accelerated Zstandard frame compression
    compressed := try zstd.compress(raw, level: 3)
    println("Original size: {} bytes -> Compressed: {} bytes", raw.length(), compressed.length())

    // Decompression using the embedded frame content size
    decompressed := try zstd.decompress(compressed)
    println("Decompressed size: {} bytes", decompressed.length())
}
```

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn compress(input: []byte, level: i32 = 3) -> []byte!` | `cfire::zstd::compress(input, level)` | Compresses a byte slice into a Zstandard frame. | `blob := try zstd.compress(raw, level: 3)` |
| `fn compress_str(input: str, level: i32 = 3) -> []byte!` | `cfire::zstd::compress_str(input, level)` | Compresses a string into a Zstandard frame. | `blob := try zstd.compress_str(s, 3)` |
| `fn decompress(frame: []byte) -> []byte!` | `cfire::zstd::decompress(frame)` | Decompresses a Zstandard frame using the embedded frame content size. | `orig := try zstd.decompress(blob)` |
| `fn decompress_str(frame: []byte) -> str!` | `cfire::zstd::decompress_str(frame)` | Decompresses a Zstandard frame into a UTF-8 string. | `orig := try zstd.decompress_str(blob)` |

### `ext:crypto/sodium` (`sodium`) — Memory-Hard Argon2id KDF, BLAKE2b, Subkey Derivation & XChaCha20-Poly1305 AEAD

- **Auto-Link Flags:** `-lsodium`
- **Overview:** Modern cryptographic primitives backed by `libsodium` (`crypto_pwhash` Argon2id password hashing, `crypto_generichash` keyed/unkeyed BLAKE2b, `crypto_kdf_derive_from_key` subkey derivation, and `crypto_aead_xchacha20poly1305_ietf` 192-bit nonce AEAD).

**Practical Example:**
```cf
package main

import "ext:crypto/sodium"

fn main() {
    salt := sodium.random_bytes(16)
    mut key := try sodium.argon2id("correct horse battery staple", salt, 32)
    defer sodium.memzero(mut key)

    sealed := try sodium.xchacha20poly1305_encrypt(key, []byte("top-secret-vault-payload"))
    opened := try sodium.xchacha20poly1305_decrypt(key, sealed)
    println("Decrypted bytes: {}", opened.length())
}
```

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn argon2id(password: str, salt: []byte, out_len: usize = 32, opslimit: u64 = 2, memlimit: usize = 67108864) -> []byte!` | `cfire::sodium::argon2id(password, salt, out_len, opslimit, memlimit)` | Derives a cryptographic key of `out_len` bytes from `password` and a 16-byte `salt` using Argon2id. | `key := try sodium.argon2id(master_pw, salt, 32)` |
| `fn argon2id_str(password: str, opslimit: u64 = 2, memlimit: usize = 67108864) -> str!` | `cfire::sodium::argon2id_str(password, opslimit, memlimit)` | Hashes a password into a PHC-formatted `$argon2id$...` verification string. | `encoded := try sodium.argon2id_str(password)` |
| `fn argon2id_verify(encoded: str, password: str) -> bool` | `cfire::sodium::argon2id_verify(encoded, password)` | Verifies a password against an encoded Argon2id hash string in constant time. | `ok := sodium.argon2id_verify(encoded, password)` |
| `fn blake2b(input: []byte | str, out_len: usize = 32, key: []byte = []) -> []byte!` | `cfire::sodium::blake2b(input, out_len, key)` | Computes a keyed or unkeyed BLAKE2b hash (`crypto_generichash`) of `out_len` bytes (16..64). | `mac := try sodium.blake2b(payload, 32, key)` |
| `fn derive_subkey(master_key: []byte, subkey_id: u64, context: str, out_len: usize = 32) -> []byte!` | `cfire::sodium::derive_subkey(master_key, subkey_id, context, out_len)` | Derives a domain-separated subkey of `out_len` bytes (16..64) from a 32-byte `master_key`, `subkey_id`, and 8-byte `context` (`crypto_kdf_derive_from_key`). | `sub := try sodium.derive_subkey(master_key, 1, "flintkdf", 32)` |
| `fn xchacha20poly1305_encrypt(key: []byte, plaintext: []byte, aad: []byte = []) -> []byte!` | `cfire::sodium::xchacha20poly1305_encrypt(key, pt, aad)` | Encrypts `plaintext` with a 32-byte key using XChaCha20-Poly1305, returning `[24-byte random nonce || ciphertext || 16-byte Poly1305 tag]`. | `sealed := try sodium.xchacha20poly1305_encrypt(key, secret)` |
| `fn xchacha20poly1305_decrypt(key: []byte, combined: []byte, aad: []byte = []) -> []byte!` | `cfire::sodium::xchacha20poly1305_decrypt(key, combined, aad)` | Authenticates and decrypts a `[24-byte nonce || ciphertext || 16-byte tag]` XChaCha20-Poly1305 payload. | `pt := try sodium.xchacha20poly1305_decrypt(key, sealed)` |
| `fn random_bytes(n: usize) -> []byte` | `cfire::sodium::random_bytes(n)` | Generates `n` cryptographically secure random bytes (`randombytes_buf`). | `salt := sodium.random_bytes(16)` |
| `fn memzero(mut buf: []byte)` | `cfire::sodium::memzero(buf)` | Securely zeroes sensitive key material in memory (`sodium_memzero`). | `sodium.memzero(mut key)` |

### `ext:db/sqlite` (`sqlite`) — Embedded SQLite3 & SQLCipher with WAL, Vector Search & Row Mapping

- **Auto-Link Flags:** `-lsqlite3 / -lsqlcipher`
- **Overview:** RAII SQLite3 & SQLCipher wrapper enabling `PRAGMA journal_mode=WAL`, `open_encrypted` full-database encryption, parameterized queries, `[]f32` embedding BLOB binding, built-in SQL vector similarity functions (`vec_cosine_similarity`, `vec_l2_distance`, `vec_dot`), dynamic extension loading (`sqlite-vec`), atomic transactions, and compile-time `sql:"..."` struct row mapping.

**Practical Example:**
```cf
package main

import "ext:db/sqlite"

type UserRecord struct {
    id:    i64 `sql:"id"`
    name:  str `sql:"name"`
    email: str `sql:"email"`
}

fn main() {
    // Opens SQLite connection and enables WAL mode automatically
    mut db := try sqlite.open("app.db")
    defer db.close()

    try db.exec("CREATE TABLE IF NOT EXISTS users (id INTEGER PRIMARY KEY, name TEXT, email TEXT)")

    // Atomic transaction with auto-rollback on error
    try db.tx |mut tx| {
        try tx.exec("INSERT INTO users (name, email) VALUES (?1, ?2)", "alice", "alice@systems.dev")
        try tx.exec("INSERT INTO users (name, email) VALUES (?1, ?2)", "bob", "bob@systems.dev")
    }

    // Direct struct row mapping via sql:"..." tags
    users := try db.query[UserRecord]("SELECT id, name, email FROM users WHERE id >= ?1", 1)
    for u in users {
        println("User [{}]: {} <{}>", u.id, u.name, u.email)
    }
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `sqlite.Conn` | handle | An open SQLite database; `exec` runs statements and `query[T]` maps rows to structs. Guarantees: RAII connection with `WAL` mode enabled on `sqlite.open`; closed automatically when dropped and rolls back active `tx` closures on error. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn open(path: str) -> Conn!` | `cfire::sqlite::open(path)` | Opens an SQLite3 database connection, enables WAL mode, and registers vector SQL functions (`vec_cosine_similarity`, `vec_cosine_distance`, `vec_l2_distance`, `vec_dot`, `vec_dims`). Guarantees: Creates database file if missing; enables `PRAGMA journal_mode=WAL` automatically. Options: `path: str` (required): SQLite database path on disk, or `":memory:"` for an isolated in-memory database. | `mut db := try sqlite.open("app.db")` |
| `fn open_encrypted(path: str, key: str) -> Conn!` | `cfire::sqlite::open_encrypted(path, key)` | Opens an SQLite3 / SQLCipher database and applies `PRAGMA key` encryption immediately before schema access. | `mut db := try sqlite.open_encrypted("vault.db", master_key)` |
| `fn (mut db: Conn) apply_key(key: str) -> void!` | `db.apply_key(key)` | Applies an encryption key (`sqlite3_key` / `PRAGMA key`) to an open database connection. | `try db.apply_key(master_key)` |
| `fn (mut db: Conn) rekey(new_key: str) -> void!` | `db.rekey(new_key)` | Rotates the database encryption key (`sqlite3_rekey` / `PRAGMA rekey`). | `try db.rekey(next_key)` |
| `fn (mut db: Conn) exec(sql: str, ...args) -> void!` | `db.exec(sql, args...)` | Executes a parameterized SQL statement (`?1`, `?2`, ...), including `[]f32` vector and `[]byte` BLOB parameters. | `try db.exec("INSERT INTO docs VALUES (?1, ?2)", id, vec)` |
| `fn (mut db: Conn) query[T](sql: str, ...args) -> []T!` | `db.query<T>(sql, args...)` | Executes a `SELECT` query and maps rows directly into struct `T` via `sql:"..."` tags (supporting `str`, `i64`, `f64`, `[]f32`, `[]byte`). | `rows := try db.query[Doc]("SELECT id, text FROM docs ORDER BY vec_cosine_similarity(vec, ?1) DESC", qvec)` |
| `fn (mut db: Conn) query_scalar_i64(sql: str, ...args) -> i64?!` | `db.query_scalar_i64(sql, args...)` | Executes a parameterized query returning at most one integer column value (`none` if 0 rows or SQL `NULL`). | `n := (try db.query_scalar_i64("SELECT count(*) FROM items WHERE active = ?1", 1)) or 0` |
| `fn (mut db: Conn) query_scalar_f64(sql: str, ...args) -> f64?!` | `db.query_scalar_f64(sql, args...)` | Executes a parameterized query returning at most one float column value (`none` if 0 rows or SQL `NULL`). | `avg := try db.query_scalar_f64("SELECT avg(score) FROM runs")` |
| `fn (mut db: Conn) query_scalar_str(sql: str, ...args) -> str?!` | `db.query_scalar_str(sql, args...)` | Executes a parameterized query returning at most one string column value (`none` if 0 rows or SQL `NULL`). | `val := try db.query_scalar_str("SELECT val FROM kv WHERE key = ?1", k)` |
| `fn (mut db: Conn) user_version() -> i64!` | `db.user_version()` | Reads SQLite `PRAGMA user_version` for database schema migration tracking. | `ver := try db.user_version()` |
| `fn (mut db: Conn) set_user_version(version: i64) -> void!` | `db.set_user_version(version)` | Updates SQLite `PRAGMA user_version` after applying a schema migration. | `try db.set_user_version(1)` |
| `fn (mut db: Conn) load_extension(path: str, entry_point: str = "") -> void!` | `db.load_extension(path, entry_point)` | Dynamically loads a native SQLite extension shared library (e.g. `sqlite-vec` `vec0` or `sqlite-vss`). Guarantees: Temporarily enables extension loading for this `load_extension` call and checks SQLite error status. Options: `path: str` (required): Shared library path to load into this connection. `entry_point: str` (default `""`): Optional custom C init symbol (`""` lets SQLite derive the default entry point). | `try db.load_extension("./vec0")` |
| `fn (mut db: Conn) tx(block: fn(mut tx: Conn) -> void!) -> void!` | `db.tx([&](Conn& tx) { ... })` | Runs a closure inside an atomic `BEGIN IMMEDIATE ... COMMIT` transaction with automatic rollback on error. Guarantees: Commits if `block` succeeds and rolls back automatically (`ROLLBACK`) if `block` returns an `Error`. | `try db.tx |mut tx| { ... }` |
| `fn (db: Conn) has_cipher_support() -> bool` | `db.has_cipher_support()` | Returns `true` when linked against SQLCipher encryption support. | `if db.has_cipher_support() { ... }` |
| `fn (mut db: Conn) close()` | `db.close()` | Closes the database handle early (also closed automatically on scope exit). | `db.close()` |

### `ext:gfx/raster` (`raster`) — CPU 2D SDF Drawing, Typography & PNG/JPEG Image Codecs

- **Auto-Link Flags:** `(vendored stb_image / stb_truetype, zero external DLLs)`
- **Overview:** Portable RGBA8 offscreen raster images with cached `stb_image`/`stb_image_write` PNG/JPEG codecs, `stb_truetype` UTF-8 typography with semantic `FontRole` OS defaults + embedded fallback font, 25 crisp vector icons, CPU SDF shape primitives matching the GPU surface renderer, and automated pixel/luma QA helpers.

**Practical Example:**
```cf
package main

import "core:fs"
import "ext:gfx/raster"

fn main() {
    tmp := try fs.mkdtemp("cfire-card-")
    defer { _ = fs.remove_all(tmp) or {} }

    mut img := raster.create(320, 180, raster.from_hex(0x0B162B))
    img.draw_rounded_rect(16.0, 16.0, 288.0, 148.0, 12.0, 2.0, raster.from_hex(0x13223F), raster.from_hex(0x3B82F6))
    img.draw_icon(56.0, 64.0, 28.0, raster.Icon::Star, 2.2, raster.from_hex(0xFFB000))
    img.draw_text(160.0, 96.0, 20.0, raster.Align::Center, 0, raster.rgb(1.0, 1.0, 1.0), "DAILY SCORE — 100")

    try raster.save_png(img, "{tmp}/share_card.png")
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `raster.Color` | struct | Straight-alpha normalized RGBA color (`0.0..1.0` per channel, EDR/Display-P3 safe). Fields: `r: f32`, `g: f32`, `b: f32`, `a: f32`. |
| `raster.TextMetrics` | struct | Measured dimensions of a UTF-8 string at a given point size. Fields: `width: f32`, `height: f32`, `ascent: f32`, `descent: f32`. |
| `raster.Align` | enum | Horizontal text alignment anchor relative to `x`. Variants: `Left`, `Center`, `Right`. |
| `raster.FontRole` | enum | Semantic font role ID (`0=Sans`, `1=Mono`, `2=Bold`, `3=MonoBold`) with automatic OS defaults and override support. Variants: `Sans`, `Mono`, `Bold`, `MonoBold`. |
| `raster.Icon` | enum | Built-in vector UI icons rendered consistently across CPU and GPU backends. Variants: `ArrowRight`, `ArrowLeft`, `ArrowDown`, `ArrowUp`, `Check`, `Lock`, `Undo`, `Close`, `Star`, `Grid`, `Reset`, `Hint`, `Play`, `Calendar`, `Sliders`, `ChevronRight`, `ChevronLeft`, `Book`, `SoundOn`, `SoundOff`, `Layers`, `Split`, `Pinch`, `ChevronUp`, `ChevronDown`. |
| `raster.Image` | struct | Offscreen RGBA8 pixel image buffer with CPU SDF drawing and PNG/JPEG encoding. Fields: `width: i32`, `height: i32`, `pixels: []byte`. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn create(width: i32, height: i32, fill: Color = Color{r: 0.0, g: 0.0, b: 0.0, a: 0.0}) -> Image` | `cfire::raster::create(width, height, fill)` | Allocates an in-memory `width x height` RGBA8 image filled with `fill`. | `mut img := raster.create(320, 240, raster.from_hex(0x0B162B))` |
| `fn rgba(r: f32, g: f32, b: f32, a: f32 = 1.0) -> Color` | `cfire::raster::rgba(r, g, b, a)` | Constructs a straight-alpha normalized `Color` (`0.0..1.0` per channel). | `c := raster.rgba(1.0, 0.5, 0.1, 0.9)` |
| `fn rgb(r: f32, g: f32, b: f32) -> Color` | `cfire::raster::rgb(r, g, b)` | Constructs an opaque straight-alpha `Color` (`a = 1.0`). | `c := raster.rgb(0.2, 0.6, 1.0)` |
| `fn from_hex(hex: u32, a: f32 = 1.0) -> Color` | `cfire::raster::from_hex(hex, a)` | Converts a 24-bit `0xRRGGBB` hex literal and optional alpha into a `Color`. | `c := raster.from_hex(0xFFB000, 1.0)` |
| `fn encode_png(img: Image) -> []byte!` | `cfire::raster::encode_png(img)` | Encodes an `Image` into compressed PNG bytes in memory. | `png := try raster.encode_png(img)` |
| `fn encode_jpeg(img: Image, quality: i32 = 90) -> []byte!` | `cfire::raster::encode_jpeg(img, quality)` | Encodes an `Image` into baseline JPEG bytes at `quality` (`1..100`). | `jpg := try raster.encode_jpeg(img, 88)` |
| `fn decode_image(data: []byte) -> Image!` | `cfire::raster::decode_image(data)` | Decodes PNG, JPEG, BMP, GIF, or TGA bytes into an RGBA8 `Image`. | `decoded := try raster.decode_image(png)` |
| `fn save_png(img: Image, path: str) -> void!` | `cfire::raster::save_png(img, path)` | Encodes an `Image` as PNG and writes it to disk. | `try raster.save_png(img, "card.png")` |
| `fn save_jpeg(img: Image, path: str, quality: i32 = 90) -> void!` | `cfire::raster::save_jpeg(img, path, quality)` | Encodes an `Image` as JPEG and writes it to disk. | `try raster.save_jpeg(img, "preview.jpg", 85)` |
| `fn load_image(path: str) -> Image!` | `cfire::raster::load_image(path)` | Loads and decodes an image file from disk or app bundle into RGBA8. | `loaded := try raster.load_image("card.png")` |
| `fn font_id(role: FontRole) -> i32` | `cfire::raster::font_id(role)` | Returns the reserved `font_id` (`0..3`) corresponding to a semantic `FontRole`. | `fid := raster.font_id(raster.FontRole::Mono)` |
| `fn load_font(path: str) -> i32!` | `cfire::raster::load_font(path)` | Loads a `.ttf`/`.ttc`/`.otf` font file into a new slot (`>= 4`) and returns its `font_id` for `draw_text`/`measure_text`. | `fid := try raster.load_font("assets/font.ttf")` |
| `fn load_font_bytes(data: []byte) -> i32!` | `cfire::raster::load_font_bytes(data)` | Loads TrueType/OpenType font bytes into a new slot (`>= 4`) and returns its `font_id`. | `fid := try raster.load_font_bytes(ttf_bytes)` |
| `fn set_font(role: FontRole, path: str) -> void!` | `cfire::raster::set_font(role, path)` | Overrides a semantic `FontRole` (`Sans`, `Mono`, `Bold`, `MonoBold`) with a `.ttf`/`.ttc`/`.otf` file. | `try raster.set_font(raster.FontRole::Mono, "assets/fonts/JetBrainsMono-Regular.ttf")` |
| `fn set_font_bytes(role: FontRole, data: []byte) -> void!` | `cfire::raster::set_font_bytes(role, data)` | Overrides a semantic `FontRole` with in-memory TrueType/OpenType bytes and resets cached glyphs. | `try raster.set_font_bytes(raster.FontRole::Bold, bold_ttf)` |
| `fn measure_text(text: str, size_pt: f32, font_id: i32 = 0) -> TextMetrics` | `cfire::raster::measure_text(text, size_pt, font_id)` | Measures UTF-8 string width, line height, ascent, and descent in points. | `tm := raster.measure_text("KEYR — 4×4", 18.0, 0)` |
| `fn wrap_text(text: str, max_width: f32, size_pt: f32, font_id: i32 = 0) -> []str` | `cfire::raster::wrap_text(text, max_width, size_pt, font_id)` | Word-wraps UTF-8 text into lines fitting within `max_width` points. | `lines := raster.wrap_text("Clean cross-platform cards", 160.0, 14.0, 0)` |
| `fn (mut img: Image) clear(col: Color)` | `img.clear(col)` | Fills the entire image with `col`. | `img.clear(raster.from_hex(0x0B162B))` |
| `fn (mut img: Image) set_pixel(x: i32, y: i32, col: Color)` | `img.set_pixel(x, y, col)` | Sets the RGBA8 pixel at `(x, y)` (out-of-bounds writes are safely ignored). | `img.set_pixel(10, 10, raster.rgb(1.0, 1.0, 1.0))` |
| `fn (img: Image) get_pixel(x: i32, y: i32) -> Color` | `img.get_pixel(x, y)` | Reads the normalized straight-alpha `Color` at `(x, y)`. | `px := img.get_pixel(10, 10)` |
| `fn (mut img: Image) blit(src: Image, dst_x: i32, dst_y: i32)` | `img.blit(src, dst_x, dst_y)` | Alpha-composites `src` onto `img` at `(dst_x, dst_y)`. | `img.blit(badge, 16, 16)` |
| `fn (mut img: Image) draw_rect(x: f32, y: f32, w: f32, h: f32, fill: Color)` | `img.draw_rect(x, y, w, h, fill)` | Draws a filled axis-aligned rectangle using straight-alpha compositing. | `img.draw_rect(12.0, 12.0, 80.0, 32.0, raster.from_hex(0x1E293B))` |
| `fn (mut img: Image) draw_rounded_rect(x: f32, y: f32, w: f32, h: f32, radius: f32, border_w: f32, fill: Color, border: Color)` | `img.draw_rounded_rect(x, y, w, h, radius, border_w, fill, border)` | Draws an antialiased rounded rectangle with optional border stroke. | `img.draw_rounded_rect(16.0, 16.0, 120.0, 48.0, 10.0, 1.5, fill, border)` |
| `fn (mut img: Image) draw_dashed_rect(x: f32, y: f32, w: f32, h: f32, radius: f32, border_w: f32, dash_len: f32, fill: Color, border: Color)` | `img.draw_dashed_rect(x, y, w, h, radius, border_w, dash_len, fill, border)` | Draws an antialiased rounded rectangle with a dashed border. | `img.draw_dashed_rect(20.0, 20.0, 100.0, 40.0, 8.0, 1.5, 8.0, fill, border)` |
| `fn (mut img: Image) draw_circle(cx: f32, cy: f32, radius: f32, border_w: f32, fill: Color, border: Color)` | `img.draw_circle(cx, cy, radius, border_w, fill, border)` | Draws an antialiased filled/stroked circle centered at `(cx, cy)`. | `img.draw_circle(80.0, 80.0, 24.0, 2.0, fill, border)` |
| `fn (mut img: Image) draw_line(x1: f32, y1: f32, x2: f32, y2: f32, thickness: f32, col: Color, dashed: bool = false)` | `img.draw_line(x1, y1, x2, y2, thickness, col, dashed)` | Draws an antialiased solid or dashed capsule line segment. | `img.draw_line(10.0, 10.0, 90.0, 50.0, 2.5, accent, false)` |
| `fn (mut img: Image) draw_tri(x0: f32, y0: f32, x1: f32, y1: f32, x2: f32, y2: f32, col: Color)` | `img.draw_tri(x0, y0, x1, y1, x2, y2, col)` | Draws an antialiased filled triangle. | `img.draw_tri(40.0, 10.0, 70.0, 60.0, 10.0, 60.0, accent)` |
| `fn (mut img: Image) draw_arc(x0: f32, y0: f32, cx: f32, cy: f32, x1: f32, y1: f32, thickness: f32, col: Color, dashed: bool = false, arrowhead: bool = false)` | `img.draw_arc(x0, y0, cx, cy, x1, y1, thickness, col, dashed, arrowhead)` | Draws a quadratic Bezier curve with optional dashing and terminal arrowhead. | `img.draw_arc(20.0, 80.0, 60.0, 20.0, 100.0, 80.0, 2.0, accent, true, true)` |
| `fn (mut img: Image) draw_icon(cx: f32, cy: f32, size_pt: f32, icon: Icon, thickness: f32, col: Color)` | `img.draw_icon(cx, cy, size_pt, icon, thickness, col)` | Renders one of the 25 built-in vector UI icons using CPU SDF geometry. | `img.draw_icon(48.0, 48.0, 22.0, raster.Icon::Star, 2.0, accent)` |
| `fn (mut img: Image) draw_text(x: f32, y: f32, size_pt: f32, align: Align, font_id: i32, col: Color, text: str)` | `img.draw_text(x, y, size_pt, align, font_id, col, text)` | Renders antialiased UTF-8 text from the dynamic glyph atlas onto the image. | `img.draw_text(160.0, 24.0, 18.0, raster.Align::Center, 0, fg, "SCORE · 100")` |
| `fn (img: Image) count_pixels_in_rgb_range(min_r: i32, max_r: i32, min_g: i32, max_g: i32, min_b: i32, max_b: i32) -> i64` | `img.count_pixels_in_rgb_range(min_r, max_r, min_g, max_g, min_b, max_b)` | Counts pixels whose RGB channels fall within the inclusive byte bounds (useful for automated visual QA). | `gold := img.count_pixels_in_rgb_range(200, 255, 140, 220, 0, 60)` |
| `fn (img: Image) luma_spread() -> f32` | `img.luma_spread()` | Returns `max_luma - min_luma` (`0.0..1.0`) across the image to detect blank/flat renders. | `assert(img.luma_spread() > 0.1)` |
| `fn (img: Image) mean_abs_diff(other: Image) -> f32` | `img.mean_abs_diff(other)` | Computes average normalized RGBA channel difference against another same-sized image (GPU-vs-CPU parity gate). | `assert(img.mean_abs_diff(ref_img) < 0.01)` |

### `ext:gfx/surface` (`surface`) — Immediate-Mode Native GPU 2D SDF Surface & Adaptive Display Loop

- **Auto-Link Flags:** `(Metal / Win32 WGL GL 3.3 / X11 GLX GL 3.3 / WebGL2 / CPU Parity Fallback)`
- **Overview:** Battery-efficient 0/30/120 Hz adaptive GPU 2D SDF canvas backed by Metal on macOS and iOS (with embedded `.metallib` / `MTLBinaryArchive` cache, `CfireSurfaceSceneDelegate`, dirty sub-rect `stb_truetype` UTF-8 atlas uploads, 2-PSO Fast/Rich batching, isolated custom shader effects, and offscreen GPU-vs-CPU parity rendering via `ext:gfx/raster`).

**Practical Example:**
```cf
package main

import "ext:gfx/surface"

fn main() {
    surface.init_headless(320.0, 200.0, 2.0)
    defer surface.shutdown_headless()

    surface.begin_frame(surface.from_hex(0x0B162B))
    surface.push_rect(surface.rect(16.0, 16.0, 288.0, 168.0), 12.0, 1.5, surface.from_hex(0x13223F), surface.from_hex(0x3B82F6))
    surface.push_text(160.0, 32.0, 18.0, surface.Align::Center, 0, surface.rgb(1.0, 1.0, 1.0), "cfire surface")
    img := try surface.render_offscreen(true)
    assert(img.luma_spread() > 0.1)
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `surface.Color` | struct | Straight-alpha normalized RGBA color (`0.0..1.0` per channel, EDR/Display-P3 safe). Fields: `r: f32`, `g: f32`, `b: f32`, `a: f32`. |
| `surface.Align` | enum | Horizontal text alignment anchor relative to `x`. Variants: `Left`, `Center`, `Right`. |
| `surface.FontRole` | enum | Semantic font role ID (`0=Sans`, `1=Mono`, `2=Bold`, `3=MonoBold`) with automatic OS defaults and override support. Variants: `Sans`, `Mono`, `Bold`, `MonoBold`. |
| `surface.Icon` | enum | Built-in vector UI icons rendered consistently across CPU and GPU backends. Variants: `ArrowRight`, `ArrowLeft`, `ArrowDown`, `ArrowUp`, `Check`, `Lock`, `Undo`, `Close`, `Star`, `Grid`, `Reset`, `Hint`, `Play`, `Calendar`, `Sliders`, `ChevronRight`, `ChevronLeft`, `Book`, `SoundOn`, `SoundOff`, `Layers`, `Split`, `Pinch`, `ChevronUp`, `ChevronDown`. |
| `surface.CustomEvalCtx` | struct | Per-pixel evaluation context passed to CPU fallback callbacks registered via `surface.set_custom_cpu_fallback`. Fields: `local_x: f32`, `local_y: f32`, `size_w: f32`, `size_h: f32`, `fill: Color`, `border: Color`, `p0_x: f32`, `p0_y: f32`, `p0_z: f32`, `p0_w: f32`, `p1_x: f32`, `p1_y: f32`, `time_sec: f32`, `aa: f32`. |
| `surface.TextMetrics` | struct | Measured dimensions of a UTF-8 string at a given point size. Fields: `width: f32`, `height: f32`, `ascent: f32`, `descent: f32`. |
| `surface.Rect` | struct | Axis-aligned rectangle in logical points. Fields: `x: f32`, `y: f32`, `w: f32`, `h: f32`. |
| `surface.Spring` | struct | Damped spring animator that integrates smoothly with adaptive frame pacing. Fields: `val: f32`, `vel: f32`, `stiffness: f32`, `damping: f32`. |
| `surface.MomentumScroll` | struct | Vertical inertial scroll controller with drag tracking and bounds clamping. Fields: `offset_y: f32`, `vel_y: f32`, `max_scroll: f32`, `dragging: bool`. |
| `surface.FrameMode` | enum | Display refresh pacing mode. Variants: `Adaptive`, `OnDemand`, `Continuous`. |
| `surface.TouchKind` | enum | Pointer, touch, scroll, and keyboard input event kind. Variants: `None`, `Down`, `Move`, `Up`, `Cancel`, `KeyDown`, `KeyUp`, `Scroll`. |
| `surface.InputEvent` | struct | Queued input event returned by `surface.pop_input()`. Fields: `kind: TouchKind`, `x: f32`, `y: f32`, `dx: f32`, `dy: f32`, `key_code: i32`, `timestamp_us: i64`. |
| `surface.Metrics` | struct | Live viewport, DPI scale, safe-area, and power metrics. Fields: `width_pt: f32`, `height_pt: f32`, `scale: f32`, `safe_top: f32`, `safe_bottom: f32`, `safe_left: f32`, `safe_right: f32`, `dark_mode: bool`, `low_power_mode: bool`. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn is_windowed_supported() -> bool` | `cfire::surface::is_windowed_supported()` | Returns `true` if a live native GPU window can be opened in the current environment (`false` when `CFIRE_HEADLESS_TEST=1` or headless). | `if surface.is_windowed_supported() { ... }` |
| `fn is_low_power_mode() -> bool` | `cfire::surface::is_low_power_mode()` | Returns `true` when OS Low Power Mode is active so apps can simplify non-essential ambient motion. | `if surface.is_low_power_mode() { ... }` |
| `fn set_frame_mode(mode: FrameMode)` | `cfire::surface::set_frame_mode(mode)` | Selects frame pacing policy (`Adaptive` 0/30/120 Hz default, `OnDemand`, or `Continuous`). | `surface.set_frame_mode(surface.FrameMode::Adaptive)` |
| `fn request_redraw()` | `cfire::surface::request_redraw()` | Wakes an idle/on-demand surface to render the next frame immediately. | `surface.request_redraw()` |
| `fn request_active_frames(frames: i32 = 2)` | `cfire::surface::request_active_frames(frames)` | Requests `frames` consecutive active full-rate frames during UI transitions before returning to idle 0 Hz. | `surface.request_active_frames(10)` |
| `fn request_ambient_fps(fps: i32 = 30)` | `cfire::surface::request_ambient_fps(fps)` | Sets background/ambient animation cadence (`0..120`, clamped by Low Power and Thermal state). | `surface.request_ambient_fps(30)` |
| `fn metrics() -> Metrics` | `cfire::surface::metrics()` | Returns current logical viewport size, DPI scale, safe-area insets, dark mode, and low-power state. | `m := surface.metrics()` |
| `fn pop_input() -> InputEvent` | `cfire::surface::pop_input()` | Pops the next queued pointer, touch, scroll, or key event (`TouchKind::None` when empty). | `ev := surface.pop_input()` |
| `fn inject_touch(kind: TouchKind, x: f32, y: f32, dx: f32 = 0.0, dy: f32 = 0.0, key_code: i32 = 0)` | `cfire::surface::inject_touch(kind, x, y, dx, dy, key_code)` | Injects a synthetic input event into the surface queue for deterministic automated playtesting. | `surface.inject_touch(surface.TouchKind::Down, 120.0, 240.0)` |
| `fn rect(x: f32, y: f32, w: f32, h: f32) -> Rect` | `cfire::surface::rect(x, y, w, h)` | Constructs a `Rect` from origin `(x, y)` and size `(w, h)`. | `btn := surface.rect(16.0, 24.0, 120.0, 44.0)` |
| `fn hit_test(rc: Rect, px: f32, py: f32) -> bool` | `cfire::surface::hit_test(rc, px, py)` | Returns `true` if point `(px, py)` lies inside `rc`. | `if surface.hit_test(btn, ev.x, ev.y) { ... }` |
| `fn inset(rc: Rect, dx: f32, dy: f32) -> Rect` | `cfire::surface::inset(rc, dx, dy)` | Returns `rc` shrunk inward symmetrically by `(dx, dy)`. | `inner := surface.inset(card, 12.0, 12.0)` |
| `fn rgba(r: f32, g: f32, b: f32, a: f32 = 1.0) -> Color` | `cfire::surface::rgba(r, g, b, a)` | Constructs a straight-alpha normalized `Color` (`0.0..1.0` per channel). | `c := surface.rgba(1.0, 0.5, 0.0, 0.8)` |
| `fn rgb(r: f32, g: f32, b: f32) -> Color` | `cfire::surface::rgb(r, g, b)` | Constructs an opaque straight-alpha `Color`. | `c := surface.rgb(0.2, 0.6, 1.0)` |
| `fn from_hex(hex: u32, a: f32 = 1.0) -> Color` | `cfire::surface::from_hex(hex, a)` | Converts a 24-bit `0xRRGGBB` hex literal and optional alpha into a `Color`. | `c := surface.from_hex(0x0B162B, 1.0)` |
| `fn make_spring(initial: f32, stiffness: f32 = 240.0, damping: f32 = 22.0) -> Spring` | `cfire::surface::make_spring(initial, stiffness, damping)` | Creates a damped spring animator that automatically wakes adaptive frame pacing while moving. | `mut sp := surface.make_spring(0.0, 240.0, 22.0)` |
| `fn (mut s: Spring) step(dt: f32, target: f32) -> f32` | `s.step(dt, target)` | Advances the damped spring toward `target` by `dt` seconds and wakes adaptive pacing while unsettled. | `y := sp.step(dt, 100.0)` |
| `fn (s: Spring) is_settled(target: f32, eps: f32 = 0.01) -> bool` | `s.is_settled(target, eps)` | Returns `true` once position and velocity have settled within `eps` of `target`. | `done := sp.is_settled(100.0, 0.01)` |
| `fn make_scroll(max_scroll: f32) -> MomentumScroll` | `cfire::surface::make_scroll(max_scroll)` | Creates a vertical inertial scroll state bounded to `[0, max_scroll]`. | `mut sc := surface.make_scroll(400.0)` |
| `fn (mut m: MomentumScroll) begin_drag()` | `m.begin_drag()` | Starts a touch/mouse drag gesture on the scroll container. | `sc.begin_drag()` |
| `fn (mut m: MomentumScroll) drag(dy: f32, dt: f32)` | `m.drag(dy, dt)` | Applies pointer delta `dy` over `dt` seconds and estimates release velocity. | `sc.drag(ev.dy, 0.016)` |
| `fn (mut m: MomentumScroll) end_drag()` | `m.end_drag()` | Releases the drag gesture and transitions into inertial glide. | `sc.end_drag()` |
| `fn (mut m: MomentumScroll) step(dt: f32) -> f32` | `m.step(dt)` | Integrates inertial deceleration and wakes adaptive pacing while moving. | `off := sc.step(dt)` |
| `fn (m: MomentumScroll) is_moving() -> bool` | `m.is_moving()` | Returns `true` while dragging or coasting with non-zero velocity. | `if sc.is_moving() { ... }` |
| `fn begin_frame(clear_color: Color = Color{r: 0.0, g: 0.0, b: 0.0, a: 1.0})` | `cfire::surface::begin_frame(clear_color)` | Clears the frame command list and clip stack, and sets the clear color. | `surface.begin_frame(surface.from_hex(0x0B162B))` |
| `fn push_clip(rc: Rect)` | `cfire::surface::push_clip(rc)` | Pushes a clip rectangle intersected with the active clip onto the stack. | `surface.push_clip(viewport)` |
| `fn pop_clip()` | `cfire::surface::pop_clip()` | Pops the top clip rectangle from the clip stack. | `surface.pop_clip()` |
| `fn push_rect(rc: Rect, radius: f32, border_w: f32, fill: Color, border: Color)` | `cfire::surface::push_rect(rc, radius, border_w, fill, border)` | Queues an antialiased rounded rectangle with optional border stroke. | `surface.push_rect(card, 12.0, 1.5, fill, border)` |
| `fn push_rounded_rect(rc: Rect, r_tl: f32, r_tr: f32, r_br: f32, r_bl: f32, border_w: f32, fill: Color, border: Color)` | `cfire::surface::push_rounded_rect(rc, r_tl, r_tr, r_br, r_bl, border_w, fill, border)` | Queues a rectangle with independent per-corner radii. | `surface.push_rounded_rect(tab, 8.0, 8.0, 0.0, 0.0, 1.0, fill, border)` |
| `fn push_dashed_rect(rc: Rect, radius: f32, border_w: f32, dash_len: f32, fill: Color, border: Color)` | `cfire::surface::push_dashed_rect(rc, radius, border_w, dash_len, fill, border)` | Queues a rounded rectangle with a dashed perimeter border. | `surface.push_dashed_rect(slot, 6.0, 1.5, 8.0, bg, accent)` |
| `fn push_glow_rect(rc: Rect, radius: f32, spread: f32, col: Color)` | `cfire::surface::push_glow_rect(rc, radius, spread, col)` | Queues a soft optical bloom glow surrounding `rc`. | `surface.push_glow_rect(btn, 10.0, 6.0, accent)` |
| `fn push_circle(cx: f32, cy: f32, radius: f32, border_w: f32, fill: Color, border: Color)` | `cfire::surface::push_circle(cx, cy, radius, border_w, fill, border)` | Queues an antialiased filled/stroked circle centered at `(cx, cy)`. | `surface.push_circle(120.0, 120.0, 24.0, 2.0, fill, border)` |
| `fn push_dashed_circle(cx: f32, cy: f32, radius: f32, border_w: f32, dash_count: f32, rot_rad: f32, fill: Color, border: Color)` | `cfire::surface::push_dashed_circle(cx, cy, radius, border_w, dash_count, rot_rad, fill, border)` | Queues a dashed ring with configurable dash count and rotation angle. | `surface.push_dashed_circle(120.0, 120.0, 26.0, 2.0, 8.0, 0.0, clear, accent)` |
| `fn push_line(x1: f32, y1: f32, x2: f32, y2: f32, thickness: f32, col: Color, dashed: bool = false)` | `cfire::surface::push_line(x1, y1, x2, y2, thickness, col, dashed)` | Queues an antialiased solid or dashed capsule segment. | `surface.push_line(10.0, 20.0, 110.0, 20.0, 2.0, accent, false)` |
| `fn push_glow_line(x1: f32, y1: f32, x2: f32, y2: f32, core_w: f32, bloom_r: f32, cadence: i32, casing: bool, col: Color)` | `cfire::surface::push_glow_line(x1, y1, x2, y2, core_w, bloom_r, cadence, casing, col)` | Queues a glowing beam with 5 line cadences and optional crossing bridge casing. | `surface.push_glow_line(20.0, 80.0, 220.0, 80.0, 2.5, 8.0, 0, true, accent)` |
| `fn push_tri(x0: f32, y0: f32, x1: f32, y1: f32, x2: f32, y2: f32, col: Color)` | `cfire::surface::push_tri(x0, y0, x1, y1, x2, y2, col)` | Queues an antialiased filled triangle. | `surface.push_tri(20.0, 20.0, 60.0, 20.0, 40.0, 60.0, accent)` |
| `fn push_arc(x0: f32, y0: f32, cx: f32, cy: f32, x1: f32, y1: f32, thickness: f32, col: Color, dashed: bool = false, arrowhead: bool = false)` | `cfire::surface::push_arc(x0, y0, cx, cy, x1, y1, thickness, col, dashed, arrowhead)` | Queues a quadratic Bezier arc with optional dashing and terminal arrowhead. | `surface.push_arc(10.0, 80.0, 60.0, 20.0, 110.0, 80.0, 2.0, accent, true, true)` |
| `fn push_icon(cx: f32, cy: f32, size_pt: f32, icon: Icon, thickness: f32, col: Color)` | `cfire::surface::push_icon(cx, cy, size_pt, icon, thickness, col)` | Queues one of the 25 built-in vector UI icons. | `surface.push_icon(48.0, 48.0, 22.0, surface.Icon::Star, 2.0, accent)` |
| `fn push_grid(rc: Rect, step_pt: f32, thickness: f32, col: Color)` | `cfire::surface::push_grid(rc, step_pt, thickness, col)` | Queues uniform blueprint grid lines spaced by `step_pt` inside `rc`. | `surface.push_grid(board_rc, 32.0, 1.0, grid_col)` |
| `fn push_hatch_rect(rc: Rect, radius: f32, border_w: f32, spacing_pt: f32, fill: Color, hatch: Color, border: Color)` | `cfire::surface::push_hatch_rect(rc, radius, border_w, spacing_pt, fill, hatch, border)` | Queues a filled rectangle overlaid with clipped 45-degree diagonal hatching and border. | `surface.push_hatch_rect(wall, 4.0, 1.5, 8.0, fill, hatch, border)` |
| `fn push_scanlines(rc: Rect, spacing_pt: f32, col: Color)` | `cfire::surface::push_scanlines(rc, spacing_pt, col)` | Queues subtle horizontal CRT/instrument scanline strips over `rc`. | `surface.push_scanlines(screen_rc, 4.0, scan_col)` |
| `fn push_text(x: f32, y: f32, size_pt: f32, align: Align, font_id: i32, col: Color, text: str)` | `cfire::surface::push_text(x, y, size_pt, align, font_id, col, text)` | Queues antialiased UTF-8 text from the dynamic dirty-tracked glyph atlas. | `surface.push_text(215.0, 24.0, 20.0, surface.Align::Center, 0, fg, "KEYR — 4×4")` |
| `fn font_id(role: FontRole) -> i32` | `cfire::surface::font_id(role)` | Returns the reserved `font_id` (`0..3`) corresponding to a semantic `FontRole`. | `fid := surface.font_id(surface.FontRole::Bold)` |
| `fn load_font(path: str) -> i32!` | `cfire::surface::load_font(path)` | Loads a `.ttf`/`.ttc`/`.otf` font file into a new slot (`>= 4`) and returns its `font_id`. | `fid := try surface.load_font("assets/mono.ttf")` |
| `fn load_font_bytes(data: []byte) -> i32!` | `cfire::surface::load_font_bytes(data)` | Loads TrueType/OpenType font bytes into a new slot (`>= 4`) and returns its `font_id`. | `fid := try surface.load_font_bytes(ttf_bytes)` |
| `fn set_font(role: FontRole, path: str) -> void!` | `cfire::surface::set_font(role, path)` | Overrides a semantic `FontRole` (`Sans`, `Mono`, `Bold`, `MonoBold`) with a `.ttf`/`.ttc`/`.otf` file. | `try surface.set_font(surface.FontRole::Bold, "assets/fonts/Inter-Bold.ttf")` |
| `fn set_font_bytes(role: FontRole, data: []byte) -> void!` | `cfire::surface::set_font_bytes(role, data)` | Overrides a semantic `FontRole` with in-memory TrueType/OpenType bytes and invalidates cached atlas glyphs. | `try surface.set_font_bytes(surface.FontRole::MonoBold, mono_bold_ttf)` |
| `fn measure_text(text: str, size_pt: f32, font_id: i32 = 0) -> TextMetrics` | `cfire::surface::measure_text(text, size_pt, font_id)` | Measures UTF-8 string width, height, ascent, and descent in logical points. | `tm := surface.measure_text("SCORE", 16.0, 0)` |
| `fn wrap_text(text: str, max_width: f32, size_pt: f32, font_id: i32 = 0) -> []str` | `cfire::surface::wrap_text(text, max_width, size_pt, font_id)` | Word-wraps UTF-8 text into lines fitting within `max_width` points. | `lines := surface.wrap_text("Adaptive 120 Hz Metal", 140.0, 14.0, 0)` |
| `fn upload_texture(img: raster.Image) -> i32!` | `cfire::surface::upload_texture(img)` | Uploads an `ext:gfx/raster` `Image` to a texture slot (`> 0`) for GPU/CPU sampling. | `slot := try surface.upload_texture(sprite_img)` |
| `fn free_texture(slot: i32)` | `cfire::surface::free_texture(slot)` | Releases a previously uploaded texture slot. | `surface.free_texture(slot)` |
| `fn push_texture(slot: i32, dst: Rect, tint: Color = Color{r: 1.0, g: 1.0, b: 1.0, a: 1.0}, corner_radius: f32 = 0.0)` | `cfire::surface::push_texture(slot, dst, tint, corner_radius)` | Draws an uploaded texture slot into `dst` with optional tint and rounded corners. | `surface.push_texture(slot, surface.rect(20.0, 20.0, 64.0, 64.0))` |
| `fn register_custom_effect(name: str, metal_fn_src: str, glsl_fn_src: str = "") -> i32!` | `cfire::surface::register_custom_effect(name, metal_fn_src, glsl_fn_src)` | Compiles an isolated custom fragment shader effect (`cfire_custom_effect`) cached via `MTLBinaryArchive` and returns its `effect_id`. | `eff := try surface.register_custom_effect("tint", msl_code)` |
| `fn set_custom_cpu_fallback(effect_id: i32, cb: fn(CustomEvalCtx) -> Color)` | `cfire::surface::set_custom_cpu_fallback(effect_id, cb)` | Registers a CPU fallback evaluator used by `render_offscreen(false)` or targets without GPU offscreen shader execution. | `surface.set_custom_cpu_fallback(eff, eval_grad_cpu)` |
| `fn has_gpu_offscreen() -> bool` | `cfire::surface::has_gpu_offscreen()` | Returns `true` when GPU-accelerated offscreen custom shader execution is supported in the current environment. | `if surface.has_gpu_offscreen() { ... }` |
| `fn push_custom(effect_id: i32, rc: Rect, col: Color, border_col: Color, p0_x: f32 = 0.0, p0_y: f32 = 0.0, p0_z: f32 = 0.0, p0_w: f32 = 0.0, p1_x: f32 = 0.0, p1_y: f32 = 0.0)` | `cfire::surface::push_custom(effect_id, rc, col, border_col, p0_x, p0_y, p0_z, p0_w, p1_x, p1_y)` | Invokes a registered custom shader effect inside `rc` without polluting core UI shaders. | `surface.push_custom(eff, card, fill, border, 1.0, 0.0, 0.0, 0.0)` |
| `fn init_headless(width_pt: f32 = 430.0, height_pt: f32 = 932.0, scale: f32 = 2.0)` | `cfire::surface::init_headless(width_pt, height_pt, scale)` | Initializes an offscreen/headless surface session with synthetic viewport metrics for CI QA. | `surface.init_headless(320.0, 240.0, 2.0)` |
| `fn set_headless_metrics(width_pt: f32, height_pt: f32, scale: f32 = 2.0)` | `cfire::surface::set_headless_metrics(width_pt, height_pt, scale)` | Updates logical viewport dimensions and DPI scale during headless QA. | `surface.set_headless_metrics(390.0, 844.0, 3.0)` |
| `fn advance_headless_time(dt_sec: f32)` | `cfire::surface::advance_headless_time(dt_sec)` | Advances shader `time_sec` deterministically during headless QA tests. | `surface.advance_headless_time(0.016)` |
| `fn headless_cmd_count() -> i32` | `cfire::surface::headless_cmd_count()` | Returns the number of queued draw commands in the current frame after clip-culling. | `n := surface.headless_cmd_count()` |
| `fn render_offscreen(prefer_gpu: bool = true) -> raster.Image!` | `cfire::surface::render_offscreen(prefer_gpu)` | Renders the current frame offscreen (Metal GPU when `prefer_gpu` is true, or CPU reference renderer when false) into a `raster.Image`. | `img := try surface.render_offscreen(true)` |
| `fn shutdown_headless()` | `cfire::surface::shutdown_headless()` | Clears queued commands and resets headless surface state. | `surface.shutdown_headless()` |
| `fn run(title: str, width: i32, height: i32, on_frame: fn(f32) -> void, on_lifecycle: fn(bool) -> void) -> void!` | `cfire::surface::run(title, width, height, on_frame, on_lifecycle)` | Opens the native GPU window/scene loop and invokes `on_frame(dt)` and `on_lifecycle(active)` callbacks. | `try surface.run("MyApp", 430, 932, render_frame, on_lifecycle)` |

### `ext:haptics` (`haptics`) — Cross-Platform Tactile Haptics & Detent Engine

- **Auto-Link Flags:** `(CoreHaptics / NSHapticFeedbackManager / safe no-op)`
- **Overview:** Cross-platform tactile feedback API backed by `CoreHaptics` and UIKit feedback generators on iOS, `NSHapticFeedbackManager` on macOS trackpads, and honest capability reporting (`is_supported() == false`, documented safe no-op) on Linux, Windows, and WebAssembly.

**Practical Example:**
```cf
package main

import "ext:haptics"

fn main() {
    haptics.init()
    if haptics.is_supported() {
        haptics.selection()
        haptics.impact(1)
        haptics.transient(0.8, 0.6)
        haptics.notify(0)
    }
    haptics.on_lifecycle(false)
}
```

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn is_supported() -> bool` | `cfire::haptics::is_supported()` | Returns `true` when tactile haptic actuators are supported on the active OS target (iOS and macOS). | `if haptics.is_supported() { haptics.selection() }` |
| `fn init()` | `cfire::haptics::init()` | Pre-warms the native haptic engine if supported by the current OS. | `haptics.init()` |
| `fn on_lifecycle(active: bool)` | `cfire::haptics::on_lifecycle(active)` | Notifies the haptic engine of app foreground/background transitions so iOS `CHHapticEngine` stops cleanly when backgrounded. | `haptics.on_lifecycle(true)` |
| `fn impact(style: i32 = 1)` | `cfire::haptics::impact(style)` | Triggers a tactile impact pulse (`0=light`, `1=medium`, `2=heavy`, `3=rigid`, `4=soft`). | `haptics.impact(1)` |
| `fn selection()` | `cfire::haptics::selection()` | Triggers a crisp UI detent/picker selection click. | `haptics.selection()` |
| `fn notify(kind: i32 = 0)` | `cfire::haptics::notify(kind)` | Triggers a semantic feedback pattern (`0=success`, `1=warning`, `2=error`). | `haptics.notify(0)` |
| `fn transient(intensity: f32 = 0.7, sharpness: f32 = 0.5)` | `cfire::haptics::transient(intensity, sharpness)` | Fires a parameterized transient impulse (`0.0..1.0` intensity and sharpness). | `haptics.transient(0.85, 0.75)` |
| `fn set_continuous(active: bool, intensity: f32 = 0.4, sharpness: f32 = 0.4)` | `cfire::haptics::set_continuous(active, intensity, sharpness)` | Starts, updates, or stops continuous tactile modulation during dial scrubbing. | `haptics.set_continuous(true, 0.35, 0.5)` |

### `ext:net/ssh` (`ssh`) — First-Class SSH Client, PTY, SFTP & Port Forwarding

- **Auto-Link Flags:** `-lssh (libssh)`
- **Overview:** SSHv2 client, interactive PTY terminal sessions, one-shot command execution, SFTP file transfers, and TCP port forwarding backed by `libssh` (`CFIRE_HAS_LIBSSH=1`) with deterministic loopback/mock support (`ssh.enable_mock_server()`) for headless testing.

**Practical Example:**
```cf
package main

import "ext:net/ssh"
import "core:keychain"

fn main() {
    mut sess := try ssh.connect("10.0.0.12", 22, "deploy", 5000)
    defer sess.close()

    fp := sess.host_key_fingerprint()
    println("Host key: {fp}")

    priv_key := try keychain.get("com.example.ssh", "id_ed25519")
    try sess.auth_publickey_mem(priv_key, "")

    res := try sess.exec("uname -a")
    print(res.stdout)

    mut ch := try sess.open_pty("xterm-256color", 120, 36)
    defer ch.close()
    _ = try ch.write_text("ls -la\n")
    chunk := try ch.read_text(4096)
    print(chunk)
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `ssh.Session` | handle | An authenticated SSH connection; run commands or open channels on it. |
| `ssh.Channel` | handle | An SSH channel (a shell or a command) with its own input and output. |
| `ssh.ExecResult` | struct | The outcome of a remote command. Fields: `exit_code: i32`, `stdout: str`, `stderr: str`. |
| `ssh.SftpEntry` | struct | One entry of a remote directory listing. Fields: `name: str`, `is_dir: bool`. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn connect(host: str, port: u16 = 22, user: str = "", timeout_ms: i64 = 10000) -> Session!` | `cfire::ssh::connect(host, port, user, timeout_ms)` | Connects an SSH session to `host:port` as `user` (default: the local login name, like ssh(1)). | `mut sess := try ssh.connect("build-box", 22, "deploy")` |
| `fn enable_mock_server(enabled: bool = true)` | `cfire::ssh::enable_mock_server(enabled)` | Enables or disables the deterministic in-memory loopback SSH/PTY/SFTP mock server for unit tests. | `ssh.enable_mock_server(true)` |
| `fn (sess: Session) host_key_fingerprint() -> str` | `sess.host_key_fingerprint()` | Returns the connected server's public key fingerprint in `SHA256:<base64>` format. | `fp := sess.host_key_fingerprint()` |
| `fn (sess: Session) is_known_host() -> bool` | `sess.is_known_host()` | Checks whether the server's public key matches `~/.ssh/known_hosts`. | `if !sess.is_known_host() { ... }` |
| `fn (mut sess: Session) write_known_host() -> void!` | `sess.write_known_host()` | Appends the server's public key to `~/.ssh/known_hosts` (TOFU). | `try sess.write_known_host()` |
| `fn (mut sess: Session) auth_publickey_mem(private_key_pem: str, passphrase: str = "") -> void!` | `sess.auth_publickey_mem(private_key_pem, passphrase)` | Authenticates using an in-memory private key (PEM/OpenSSH) without writing temporary files to disk. | `try sess.auth_publickey_mem(pem_key, "")` |
| `fn (mut sess: Session) auth_publickey_file(private_key_path: str, passphrase: str = "") -> void!` | `sess.auth_publickey_file(private_key_path, passphrase)` | Authenticates using a private key file on disk. | `try sess.auth_publickey_file("/Users/me/.ssh/id_ed25519", "")` |
| `fn (mut sess: Session) auth_password(password: str) -> void!` | `sess.auth_password(password)` | Authenticates using password authentication. | `try sess.auth_password(secret_pw)` |
| `fn (mut sess: Session) auth_agent() -> void!` | `sess.auth_agent()` | Authenticates via the local `ssh-agent` (`SSH_AUTH_SOCK`). | `try sess.auth_agent()` |
| `fn (mut sess: Session) exec(command: str) -> ExecResult!` | `sess.exec(command)` | Executes a one-shot remote command and returns `ExecResult{exit_code, stdout, stderr}`. | `res := try sess.exec("uname -a")` |
| `fn (mut sess: Session) open_pty(term: str = "xterm-256color", cols: i32 = 80, rows: i32 = 24) -> Channel!` | `sess.open_pty(term, cols, rows)` | Opens an interactive PTY shell channel with initial terminal type and dimensions. | `mut ch := try sess.open_pty("xterm-256color", 120, 36)` |
| `fn (mut sess: Session) open_forward(remote_host: str, remote_port: u16, source_host: str = "127.0.0.1", local_port: u16 = 0) -> Channel!` | `sess.open_forward(remote_host, remote_port, source_host, local_port)` | Opens a direct TCP/IP port-forwarding channel (`ssh_channel_open_forward`). | `mut fwd := try sess.open_forward("127.0.0.1", 5432)` |
| `fn (mut sess: Session) sftp_write_text(remote_path: str, text: str, mode: u32 = 0644) -> void!` | `sess.sftp_write_text(remote_path, text, mode)` | Uploads UTF-8 `text` to `remote_path` over SFTP. | `try sess.sftp_write_text("/remote/app.conf", cfg_text)` |
| `fn (mut sess: Session) sftp_write_bytes(remote_path: str, data: []byte, mode: u32 = 0644) -> void!` | `sess.sftp_write_bytes(remote_path, data, mode)` | Uploads binary `data` to `remote_path` over SFTP. | `try sess.sftp_write_bytes("/remote/app.bin", raw_bytes)` |
| `fn (mut sess: Session) sftp_read_text(remote_path: str) -> str!` | `sess.sftp_read_text(remote_path)` | Downloads the UTF-8 text contents of `remote_path` over SFTP. | `body := try sess.sftp_read_text("/remote/app.conf")` |
| `fn (mut sess: Session) sftp_read_bytes(remote_path: str) -> []byte!` | `sess.sftp_read_bytes(remote_path)` | Downloads the raw binary bytes of `remote_path` over SFTP. | `raw := try sess.sftp_read_bytes("/remote/app.bin")` |
| `fn (mut sess: Session) sftp_list_dir(remote_path: str) -> []SftpEntry!` | `sess.sftp_list_dir(remote_path)` | Lists directory entries in `remote_path` over SFTP. | `entries := try sess.sftp_list_dir("/remote")` |
| `fn (mut sess: Session) sftp_mkdir(remote_path: str, mode: u32 = 0755) -> void!` | `sess.sftp_mkdir(remote_path, mode)` | Creates a remote directory over SFTP. | `try sess.sftp_mkdir("/remote/releases")` |
| `fn (mut sess: Session) sftp_remove(remote_path: str) -> void!` | `sess.sftp_remove(remote_path)` | Removes a remote file over SFTP. | `try sess.sftp_remove("/remote/old.tmp")` |
| `fn (mut sess: Session) close()` | `sess.close()` | Disconnects and frees the SSH session. | `defer sess.close()` |
| `fn (mut ch: Channel) read_text(max_bytes: usize = 4096) -> str!` | `ch.read_text(max_bytes)` | Non-blockingly reads up to `max_bytes` of UTF-8 text from the SSH channel (`""` when no data is currently ready). | `chunk := try ch.read_text(4096)` |
| `fn (mut ch: Channel) read_bytes(max_bytes: usize = 4096) -> []byte!` | `ch.read_bytes(max_bytes)` | Non-blockingly reads up to `max_bytes` of raw bytes from the SSH channel. | `raw := try ch.read_bytes(4096)` |
| `fn (mut ch: Channel) write_text(text: str) -> usize!` | `ch.write_text(text)` | Writes UTF-8 `text` into the SSH channel (e.g. PTY stdin). | `_ = try ch.write_text("ls -la\n")` |
| `fn (mut ch: Channel) write_bytes(data: []byte) -> usize!` | `ch.write_bytes(data)` | Writes binary `data` into the SSH channel. | `_ = try ch.write_bytes(raw)` |
| `fn (mut ch: Channel) resize_pty(cols: i32, rows: i32) -> void!` | `ch.resize_pty(cols, rows)` | Dynamically resizes an open interactive PTY (`ssh_channel_change_pty_size`). | `try ch.resize_pty(140, 42)` |
| `fn (ch: Channel) is_eof() -> bool` | `ch.is_eof()` | Returns `true` if the remote channel has reached EOF. | `if ch.is_eof() { break }` |
| `fn (mut ch: Channel) close()` | `ch.close()` | Sends EOF and closes the SSH channel. | `defer ch.close()` |

### `ext:platform` (`platform`) — OS Share Sheets & File Reveal Integration

- **Auto-Link Flags:** `(UIKit / AppKit / Win32 / XDG / WebShare)`
- **Overview:** Thin, graceful cross-platform bridge for native OS share sheets (`UIActivityViewController` on iOS, `NSSharingServicePicker` on macOS, Web Share/Download on WebAssembly) and file explorer reveal (`Finder`, `Explorer`, `xdg-open`), returning clean typed errors on headless or unsupported targets.

**Practical Example:**
```cf
package main

import "core:fs"
import "ext:platform"

fn main() {
    tmp := try fs.mkdtemp("cfire-plat-")
    defer { fs.remove_all(tmp) or {} }
    f := "{tmp}/share.txt"
    try fs.write_text(f, "hello from cfire")
    if platform.is_share_supported() {
        platform.share_file(f, "Greeting") or |e| {
            println("share unavailable: {}", e.message())
        }
    }
}
```

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn is_share_supported() -> bool` | `cfire::platform::is_share_supported()` | Returns `true` if native share sheet UI is supported in the current environment (`false` when headless or on Linux/Windows desktop). | `if platform.is_share_supported() { ... }` |
| `fn share_file(path: str, title: str = "") -> void!` | `cfire::platform::share_file(path, title)` | Opens the OS share sheet (or triggers browser file download on WebAssembly) for the file at `path`. | `try platform.share_file(card_png, "Daily Result")` |
| `fn share_text(text: str, title: str = "") -> void!` | `cfire::platform::share_text(text, title)` | Opens the OS share sheet (or Web Share / clipboard on WebAssembly) for plain text. | `try platform.share_text(summary, "Score")` |
| `fn reveal_file(path: str) -> void!` | `cfire::platform::reveal_file(path)` | Reveals a file in Finder (macOS), Windows Explorer (`explorer /select`), or the desktop file manager (`xdg-open`). | `try platform.reveal_file(export_path)` |

### `ext:tako` (`tako`) — Tako Cloud SDK Primitives (S3, SQS, Runtime Bridge)

- **Auto-Link Flags:** `(header-only / libtako)`
- **Overview:** Tako Cloud runtime primitives, multi-domain/SSR/webhook/OAuth bridge, and S3/SQS storage services (`ext:tako`).

**Practical Example:**
```cf
package main

import "ext:tako" as tk

fn main() -> void! {
    mut s3 := tk.NewS3Service()
    try s3.CreateBucket("data")
    _ = try s3.PutObject("data", "item.json", "{\"status\":\"ok\"}", "application/json")
    obj := try s3.GetObject("data", "item.json")
    println("Stored payload: {}", obj.Body)
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `tako.Empty` | struct | Empty request or response payload. |
| `tako.User` | struct | Authenticated user identity. Fields: `id: str`, `email: str`, `name: str`, `provider: str`, `roles: []str`. |
| `tako.HttpReq` | struct | Incoming HTTP request envelope. Fields: `method: str`, `path: str`, `raw_query: str`, `body: str`, `ctx_id: u64`. |
| `tako.HttpRes` | struct | Outgoing HTTP response envelope. Fields: `status: i32`, `body: str`, `content_type: str`. |
| `tako.Blob` | struct | Binary or text blob response payload. Fields: `data: str`, `content_type: str`, `filename: str`. |
| `tako.WebhookReq` | struct | Raw inbound webhook request envelope. Fields: `body: str`, `raw_query: str`, `ctx_id: u64`. |
| `tako.Ctx` | struct | Request or background execution context. Fields: `id: u64`, `request_host: str`. |
| `tako.ServiceOpts` | struct | Options for `tako.service(...)`. Fields: `profile: str`, `domain: str`, `domains: any`. |
| `tako.RouteOpts` | struct | Options for `tako.api`, `tako.page`, and `tako.webhook`. Fields: `sign_in: bool`, `allow: str`, `private_route: bool`, `max_age: i32`, `idempotent: bool`, `tool: str`. |
| `tako.AuthOpts` | struct | Provider flags for `tako.auth(...)`. Fields: `google: bool`, `password: bool`, `oauth: bool`. |
| `tako.CronOpts` | struct | Options for `tako.cron(...)`. Fields: `timezone: str`, `singleflight: bool`. |
| `tako.QueueOpts` | struct | Options for `tako.queue(...)`. Fields: `rate_limit: i32`. |
| `tako.SiteOpts` | struct | Options for `tako.site(...)`. Fields: `fallback: str`. |
| `tako.DiskOpts` | struct | Options for `tako.disk(...)`. Fields: `mount_path: str`. |
| `tako.MountOpts` | struct | Low-level runtime mount options. Fields: `require_auth: bool`, `policy: str`, `cache_sec: i32`. |
| `tako.ServeOpts` | struct | Low-level runtime serve options. Fields: `has_auth: bool`, `auth_providers: str`, `has_bucket: bool`, `has_cron: bool`, `site_dir: str`, `site_opts_json: str`. |
| `tako.Site` | handle | Declared static/template site handle. |
| `tako.Entity[T]` | handle | Typed Datastore entity handle. |
| `tako.Tx[T]` | handle | Entity transaction handle. |
| `tako.Query[T]` | handle | Composable entity query builder. |
| `tako.Bucket` | handle | Cloud Storage bucket handle. |
| `tako.Disk` | handle | Mounted persistent disk handle. |
| `tako.Queue[T]` | handle | Async task queue handle. |
| `tako.Topic[T]` | handle | Pub/Sub topic handle. |
| `tako.Job[T]` | handle | Batch job handle. |
| `tako.Cache[T]` | handle | In-memory cache handle. |
| `tako.Lock` | handle | Distributed lease lock handle. |
| `tako.Secret` | handle | Secret Manager value handle. |
| `tako.Counter` | handle | Monotonic metric counter handle. |
| `tako.Histogram` | handle | Distribution metric histogram handle. |
| `tako.TestApp` | handle | In-process Tako integration test harness. |
| `tako.S3Object` | struct | Downloaded S3 object. Fields: `key: str`, `data: str`, `etag: str`. |
| `tako.S3Service` | handle | S3-compatible storage client. |
| `tako.SQSMessage` | struct | Received SQS queue message. Fields: `id: str`, `body: str`, `receipt_handle: str`. |
| `tako.SQSService` | handle | SQS-compatible queue client. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn NewS3Service() -> S3Service` | `cfire::tako::NewS3Service()` | Creates an S3 compatible storage service client. | `s3 := tako.NewS3Service()` |
| `fn NewSQSService() -> SQSService` | `cfire::tako::NewSQSService()` | Creates an SQS compatible message queue service client. | `sqs := tako.NewSQSService()` |
| `fn (mut s: S3Service) CreateBucket(name: str) -> void!` | `s.CreateBucket(name)` | Creates a storage bucket. | `try s3.CreateBucket("b")` |
| `fn (mut s: S3Service) PutObject(bucket: str, key: str, data: str, content_type: str) -> str!` | `s.PutObject(bucket, key, data, content_type)` | Uploads an object and returns its ETag. | `etag := try s3.PutObject("b", "k", "d", "text/plain")` |
| `fn (mut s: S3Service) GetObject(bucket: str, key: str) -> S3Object!` | `s.GetObject(bucket, key)` | Downloads an object from storage. | `obj := try s3.GetObject("b", "k")` |
| `fn (mut s: SQSService) CreateQueue(name: str, fifo: bool = false) -> str!` | `s.CreateQueue(name, fifo)` | Creates a message queue and returns its URL. | `q := try sqs.CreateQueue("q", true)` |
| `fn (mut s: SQSService) SendMessage(queue_url: str, body: str, group: str = "", dedup: str = "") -> str!` | `s.SendMessage(queue_url, body, group, dedup)` | Publishes a message to the queue. | `id := try sqs.SendMessage(q, "body")` |
| `fn (mut s: SQSService) ReceiveMessages(queue_url: str, max_messages: i32 = 1) -> []SQSMessage!` | `s.ReceiveMessages(queue_url, max_messages)` | Receives available messages from the queue. | `msgs := try sqs.ReceiveMessages(q, 1)` |
| `fn entity[T](name: str) -> Entity[T]` | `cfire::tako::entity<T>(name)` | Declares a Datastore entity kind. | `users := tako.entity[User]("User")` |
| `fn bucket(name: str) -> Bucket` | `cfire::tako::bucket(name)` | Declares a GCS bucket. | `uploads := tako.bucket("uploads")` |
| `fn disk(name: str, opts: DiskOpts = DiskOpts{}) -> Disk` | `cfire::tako::disk(name, opts)` | Declares a disk. | `d := tako.disk("scratch")` |
| `fn queue[T](name: str, opts: QueueOpts = QueueOpts{}) -> Queue[T]` | `cfire::tako::queue<T>(name, opts)` | Declares a queue. | `q := tako.queue[Job]("jobs")` |
| `fn topic[T](name: str) -> Topic[T]` | `cfire::tako::topic<T>(name)` | Declares a topic. | `t := tako.topic[Event]("events")` |
| `fn job[T](name: str) -> Job[T]` | `cfire::tako::job<T>(name)` | Declares a job. | `j := tako.job[Task]("batch")` |
| `fn cache[T](name: str, ttl_sec: i32 = 300) -> Cache[T]` | `cfire::tako::cache<T>(name, ttl_sec)` | Declares a cache. | `c := tako.cache[str]("c", 60)` |
| `fn lock(name: str) -> Lock` | `cfire::tako::lock(name)` | Declares a lease lock. | `lk := tako.lock("sync")` |
| `fn secret(name: str) -> Secret` | `cfire::tako::secret(name)` | Declares a secret. | `s := tako.secret("API_KEY")` |
| `fn counter(name: str) -> Counter` | `cfire::tako::counter(name)` | Declares a counter. | `c := tako.counter("reqs")` |
| `fn histogram(name: str) -> Histogram` | `cfire::tako::histogram(name)` | Declares a histogram. | `h := tako.histogram("dur")` |
| `fn site(dir: str, opts: SiteOpts = SiteOpts{}) -> Site` | `cfire::tako::site(dir, opts)` | Declares a static/SSR site. | `s := tako.site("./web")` |
| `fn service(name_or_opts: any, opts: ServiceOpts = ServiceOpts{}) -> ServiceOpts` | `cfire::tako::service(name_or_opts, opts)` | Declares service configuration. | `_ = tako.service("app", tako.ServiceOpts{})` |
| `fn auth(...providers: any) -> str` | `cfire::tako::auth(providers)` | Declares authentication. | `_ = tako.auth(tako.AuthOpts{oauth: true})` |
| `fn role(name: str) -> str` | `cfire::tako::role(name)` | Declares a role. | `_ = tako.role("admin")` |
| `fn require_role(name: str) -> str` | `cfire::tako::require_role(name)` | Requires a role. | `r := tako.require_role("admin")` |
| `fn alert_email(addr: str) -> str` | `cfire::tako::alert_email(addr)` | Declares an email alert channel. | `ch := tako.alert_email("ops@example.com")` |
| `fn alert_webhook(url: str) -> str` | `cfire::tako::alert_webhook(url)` | Declares a webhook alert channel. | `ch := tako.alert_webhook("https://hooks.example.com")` |
| `fn alert_topic(topic: any) -> str` | `cfire::tako::alert_topic(topic)` | Declares a topic alert channel. | `ch := tako.alert_topic(alerts)` |
| `fn alert(cond: any, ...channels: any) -> str` | `cfire::tako::alert(cond, channels)` | Declares a Cloud Monitoring alert. | `_ = tako.alert("5xx_rate > 0.01", ch)` |
| `fn api(route: str, handler: any, opts: RouteOpts = RouteOpts{}) -> any` | `cfire::tako::api(route, handler, opts)` | Declares an API endpoint. | `_ = tako.api("GET /health", handler)` |
| `fn page(route: str, handler: any, opts: RouteOpts = RouteOpts{}) -> any` | `cfire::tako::page(route, handler, opts)` | Declares a Page endpoint. | `_ = tako.page("GET /", home_page)` |
| `fn webhook(route: str, handler: any, opts: RouteOpts = RouteOpts{}) -> any` | `cfire::tako::webhook(route, handler, opts)` | Declares a signed webhook endpoint. | `_ = tako.webhook("POST /hooks", hook_fn)` |
| `fn worker(q: any, handler: any) -> any` | `cfire::tako::worker(q, handler)` | Declares a queue worker. | `_ = tako.worker(jobs, run_job)` |
| `fn subscribe(t: any, handler: any) -> any` | `cfire::tako::subscribe(t, handler)` | Declares a topic subscriber. | `_ = tako.subscribe(events, on_ev)` |
| `fn subscribe_bucket(b: Bucket, handler: any) -> any` | `cfire::tako::subscribe_bucket(b, handler)` | Declares a bucket event subscriber. | `_ = tako.subscribe_bucket(uploads, on_put)` |
| `fn cron(schedule: str, handler: any, opts: CronOpts = CronOpts{}) -> any` | `cfire::tako::cron(schedule, handler, opts)` | Declares a scheduled cron handler. | `_ = tako.cron("every 1h", cleanup)` |
| `fn runner(j: any, handler: any) -> any` | `cfire::tako::runner(j, handler)` | Declares a job runner. | `_ = tako.runner(batch, run_batch)` |
| `fn singleton(handler: any) -> any` | `cfire::tako::singleton(handler)` | Declares a singleton loop. | `_ = tako.singleton(loop_fn)` |
| `fn new_test_app() -> TestApp` | `cfire::tako::new_test_app()` | Creates a TestApp. | `mut app := tako.new_test_app()` |
| `fn ctx_from_req(req: HttpReq) -> Ctx` | `cfire::tako::ctx_from_req(req)` | Extracts Ctx from HttpReq. | `ctx := tako.ctx_from_req(req)` |
| `fn json_res(status: i32, body: str) -> HttpRes` | `cfire::tako::json_res(status, body)` | Constructs a JSON HTTP response. | `res := tako.json_res(200, "{}")` |
| `fn page_res(status: i32, val: any) -> HttpRes` | `cfire::tako::page_res(status, val)` | Constructs an HTML/redirect HTTP response. | `res := tako.page_res(200, "<h1>Hi</h1>")` |
| `fn blob_res(b: Blob) -> HttpRes` | `cfire::tako::blob_res(b)` | Constructs a Blob HTTP response. | `res := tako.blob_res(blob)` |
| `fn redirect(status: i32, location: str) -> str` | `cfire::tako::redirect(status, location)` | Constructs a redirect payload. | `loc := tako.redirect(302, "/")` |
| `fn bad_request(msg: str) -> str` | `cfire::tako::bad_request(msg)` | 400 error helper. | `return error(tako.bad_request("invalid"))` |
| `fn unauthorized(msg: str) -> str` | `cfire::tako::unauthorized(msg)` | 401 error helper. | `return error(tako.unauthorized("denied"))` |
| `fn forbidden(msg: str) -> str` | `cfire::tako::forbidden(msg)` | 403 error helper. | `return error(tako.forbidden("forbidden"))` |
| `fn not_found(msg: str) -> str` | `cfire::tako::not_found(msg)` | 404 error helper. | `return error(tako.not_found("missing"))` |
| `fn conflict(msg: str) -> str` | `cfire::tako::conflict(msg)` | 409 error helper. | `return error(tako.conflict("exists"))` |
| `fn boot()` | `cfire::tako::boot()` | Boots libtako runtime. | `tako.boot()` |
| `fn register_entity(name: str, id_field: str, indexes: str, composites: str)` | `cfire::tako::register_entity(name, id_field, indexes, composites)` | Registers an entity schema. | `tako.register_entity("User", "id", "", "[]")` |
| `fn register_roles(roles_csv: str)` | `cfire::tako::register_roles(roles_csv)` | Registers roles. | `tako.register_roles("admin")` |
| `fn mount_json(pattern: str, handler: any, opts: MountOpts = MountOpts{})` | `cfire::tako::mount_json(pattern, handler, opts)` | Mounts JSON route. | `tako.mount_json("GET /hi", handler)` |
| `fn mount_json_opts(pattern: str, handler: any, opts_json: str)` | `cfire::tako::mount_json_opts(pattern, handler, opts_json)` | Mounts JSON route with JSON opts. | `tako.mount_json_opts("GET /hi", handler, "{}")` |
| `fn mount_webhook(pattern: str, handler: any, opts_json: str)` | `cfire::tako::mount_webhook(pattern, handler, opts_json)` | Mounts webhook route. | `tako.mount_webhook("POST /wh", handler, "{}")` |
| `fn mount_page(pattern: str, handler: any, opts_json: str)` | `cfire::tako::mount_page(pattern, handler, opts_json)` | Mounts page route. | `tako.mount_page("GET /", handler, "{}")` |
| `fn mount_blob(pattern: str, handler: any, opts_json: str)` | `cfire::tako::mount_blob(pattern, handler, opts_json)` | Mounts blob route. | `tako.mount_blob("GET /file", handler, "{}")` |
| `fn mount_site(dir: str, opts_json: str = "{}")` | `cfire::tako::mount_site(dir, opts_json)` | Mounts static/SSR site. | `tako.mount_site("./web")` |
| `fn mount_oauth(providers_csv: str)` | `cfire::tako::mount_oauth(providers_csv)` | Mounts OAuth 2.1 endpoints. | `tako.mount_oauth("google")` |
| `fn register_worker(var_name: str, queue_name: str, handler: any)` | `cfire::tako::register_worker(var_name, queue_name, handler)` | Registers worker. | `tako.register_worker("w", "jobs", fn_w)` |
| `fn register_cron(var_name: str, schedule: str, singleflight: bool, handler: any)` | `cfire::tako::register_cron(var_name, schedule, singleflight, handler)` | Registers cron. | `tako.register_cron("c", "every 1h", true, fn_c)` |
| `fn serve(opts: ServeOpts = ServeOpts{}) -> i32` | `cfire::tako::serve(opts)` | Starts server. | `_ = tako.serve()` |
| `fn prepare_site_set(set_key: str, base_dir: str, overlay_json: str) -> void!` | `cfire::tako::prepare_site_set(set_key, base_dir, overlay_json)` | Prepares immutable template set. | `try tako.prepare_site_set("s1", "./web", "{}")` |
| `fn render_site_set(ctx: Ctx, set_key: str, tmpl_name: str, with_layout: bool, view_model_json: str) -> str!` | `cfire::tako::render_site_set(ctx, set_key, tmpl_name, with_layout, view_model_json)` | Renders template set with CSRF. | `html := try tako.render_site_set(ctx, "s1", "home.html", true, "{}")` |
| `fn (c: Ctx) host() -> str` | `c.host()` | Returns normalized request hostname. | `h := ctx.host()` |
| `fn (c: Ctx) header(name: str) -> str` | `c.header(name)` | Returns request header. | `v := ctx.header("X-Custom")` |
| `fn (c: Ctx) req_header(name: str) -> str` | `c.req_header(name)` | Returns request header. | `v := ctx.req_header("X-Custom")` |
| `fn (c: Ctx) user() -> User?` | `c.user()` | Returns authenticated user if present. | `u := ctx.user()` |
| `fn (c: Ctx) now_unix() -> i64` | `c.now_unix()` | Current unix timestamp. | `ts := ctx.now_unix()` |
| `fn (c: Ctx) log_info(msg: str, ...kvs: any)` | `c.log_info(msg)` | Logs structured info. | `ctx.log_info("started")` |
| `fn (r: HttpReq) path_string(name: str) -> str` | `r.path_string(name)` | Path parameter. | `id := req.path_string("id")` |
| `fn (r: HttpReq) query_string(name: str) -> str` | `r.query_string(name)` | Query parameter. | `q := req.query_string("q")` |
| `fn (r: HttpReq) query_bool(name: str) -> bool` | `r.query_bool(name)` | Query bool. | `b := req.query_bool("ok")` |
| `fn (r: HttpReq) query_i64(name: str) -> i64` | `r.query_i64(name)` | Query i64. | `n := req.query_i64("page")` |
| `fn (r: HttpReq) query_f64(name: str) -> f64` | `r.query_f64(name)` | Query f64. | `x := req.query_f64("min")` |
| `fn (r: HttpReq) form_string(name: str) -> str` | `r.form_string(name)` | Form string. | `v := req.form_string("name")` |
| `fn (r: HttpReq) header_string(name: str) -> str` | `r.header_string(name)` | Header string. | `v := req.header_string("Accept")` |
| `fn (r: WebhookReq) header_string(name: str) -> str` | `r.header_string(name)` | Webhook header string. | `sig := req.header_string("X-Sig")` |
| `fn (r: WebhookReq) path_string(name: str) -> str` | `r.path_string(name)` | Webhook path param. | `id := req.path_string("id")` |
| `fn (r: WebhookReq) query_string(name: str) -> str` | `r.query_string(name)` | Webhook query param. | `q := req.query_string("v")` |
| `fn (e: Entity[T]) get(ctx: Ctx, id: str) -> T!` | `e.get(ctx, id)` | Gets entity by id. | `u := try users.get(ctx, "1")` |
| `fn (e: Entity[T]) put(ctx: Ctx, val: T) -> void!` | `e.put(ctx, val)` | Puts entity. | `try users.put(ctx, u)` |
| `fn (e: Entity[T]) remove(ctx: Ctx, id: str) -> void!` | `e.remove(ctx, id)` | Deletes entity by id. | `try users.remove(ctx, "1")` |
| `fn (e: Entity[T]) query() -> Query[T]` | `e.query()` | Starts query. | `q := users.query()` |
| `fn (e: Entity[T]) tx(ctx: Ctx, cb: any) -> void!` | `e.tx(ctx, cb)` | Runs transaction. | `try users.tx(ctx) |tx| { _ = tx }` |
| `fn (tx: Tx[T]) get(id: str) -> T!` | `tx.get(id)` | Tx get. | `u := try tx.get("1")` |
| `fn (tx: Tx[T]) put(val: T) -> void!` | `tx.put(val)` | Tx put. | `try tx.put(u)` |
| `fn (tx: Tx[T]) remove(id: str) -> void!` | `tx.remove(id)` | Tx remove. | `try tx.remove("1")` |
| `fn (mut q: Query[T]) where(field: str, op: str, val: any) -> Query[T]` | `q.where(field, op, val)` | Adds filter. | `q2 := q.where("active", "=", true)` |
| `fn (mut q: Query[T]) order_by(field: str) -> Query[T]` | `q.order_by(field)` | Adds order_by. | `q2 := q.order_by("created_at")` |
| `fn (mut q: Query[T]) limit(n: i32) -> Query[T]` | `q.limit(n)` | Adds limit. | `q2 := q.limit(20)` |
| `fn (q: Query[T]) all(ctx: Ctx) -> []T!` | `q.all(ctx)` | Executes query. | `rows := try q.all(ctx)` |
| `fn (b: Bucket) put(ctx: Ctx, key: str, data: str, content_type: str = "application/octet-stream") -> void!` | `b.put(ctx, key, data, content_type)` | Writes object. | `try uploads.put(ctx, "a.txt", "hi", "text/plain")` |
| `fn (b: Bucket) get(ctx: Ctx, key: str) -> Blob!` | `b.get(ctx, key)` | Reads object. | `obj := try uploads.get(ctx, "a.txt")` |
| `fn (b: Bucket) remove(ctx: Ctx, key: str) -> void!` | `b.remove(ctx, key)` | Deletes object. | `try uploads.remove(ctx, "a.txt")` |
| `fn (b: Bucket) signed_url(ctx: Ctx, key: str, method: str, ttl_sec: i32 = 900, content_type: str = "") -> str!` | `b.signed_url(ctx, key, method, ttl_sec, content_type)` | Generates signed URL. | `url := try uploads.signed_url(ctx, "a.txt", "GET", 600)` |
| `fn (d: Disk) path(ctx: Ctx, rel: str) -> str` | `d.path(ctx, rel)` | Resolves path. | `p := scratch.path(ctx, "out.bin")` |
| `fn (d: Disk) read_file(ctx: Ctx, rel: str) -> str!` | `d.read_file(ctx, rel)` | Reads file. | `s := try scratch.read_file(ctx, "a.txt")` |
| `fn (d: Disk) write_file(ctx: Ctx, rel: str, data: str) -> void!` | `d.write_file(ctx, rel, data)` | Writes file. | `try scratch.write_file(ctx, "a.txt", "hi")` |
| `fn (d: Disk) remove(ctx: Ctx, rel: str) -> void!` | `d.remove(ctx, rel)` | Removes file. | `try scratch.remove(ctx, "a.txt")` |
| `fn (q: Queue[T]) publish(ctx: Ctx, msg: T, delay_sec: i32 = 0) -> void!` | `q.publish(ctx, msg, delay_sec)` | Publishes message. | `try jobs.publish(ctx, j, 0)` |
| `fn (t: Topic[T]) publish(ctx: Ctx, msg: T) -> void!` | `t.publish(ctx, msg)` | Publishes event. | `try events.publish(ctx, ev)` |
| `fn (c: Cache[T]) get(ctx: Ctx, key: str) -> T?` | `c.get(ctx, key)` | Reads cache. | `v := cache.get(ctx, "k")` |
| `fn (c: Cache[T]) set(ctx: Ctx, key: str, val: T, ttl_sec: i32 = 300) -> void!` | `c.set(ctx, key, val, ttl_sec)` | Writes cache. | `try cache.set(ctx, "k", "v", 60)` |
| `fn (c: Cache[T]) remove(ctx: Ctx, key: str) -> void!` | `c.remove(ctx, key)` | Deletes cache key. | `try cache.remove(ctx, "k")` |
| `fn (l: Lock) with_lease(ctx: Ctx, ttl_sec: i32, cb: any) -> void!` | `l.with_lease(ctx, ttl_sec, cb)` | Runs with lease. | `try lk.with_lease(ctx, 10) || {}` |
| `fn (s: Secret) get(ctx: Ctx) -> str!` | `s.get(ctx)` | Reads secret. | `k := try sec.get(ctx)` |
| `fn (s: Secret) value() -> str!` | `s.value()` | Reads secret without ctx. | `k := sec.value()` |
| `fn (c: Counter) inc(ctx: Ctx, delta: i64 = 1)` | `c.inc(ctx, delta)` | Increments counter. | `hits.inc(ctx, 1)` |
| `fn (h: Histogram) observe(ctx: Ctx, val: f64)` | `h.observe(ctx, val)` | Records histogram observation. | `lat.observe(ctx, 12.5)` |
| `fn (a: TestApp) ctx() -> Ctx` | `a.ctx()` | Test context. | `ctx := app.ctx()` |
| `fn (a: TestApp) sign_in(name: str) -> User` | `a.sign_in(name)` | Synthetic test user. | `u := app.sign_in("alice")` |
| `fn (a: TestApp) set_secret(name: str, val: str)` | `a.set_secret(name, val)` | Sets test secret. | `app.set_secret("KEY", "val")` |
| `fn (a: TestApp) drain() -> void!` | `a.drain()` | Drains queues. | `try app.drain()` |
| `fn (a: TestApp) drain_queues() -> void!` | `a.drain_queues()` | Drains queues. | `try app.drain_queues()` |
| `fn (a: TestApp) set_host(host: str)` | `a.set_host(host)` | Sets request host. | `app.set_host("shop.test")` |
| `fn (a: TestApp) advance(ms: i64)` | `a.advance(ms)` | Advances virtual clock. | `app.advance(1000)` |
| `fn (a: TestApp) advance_cron(name: str) -> void!` | `a.advance_cron(name)` | Advances named cron. | `try app.advance_cron("tick")` |
| `fn (a: TestApp) fail_next(backend: str, n: i32 = 1)` | `a.fail_next(backend, n)` | Injects backend faults. | `app.fail_next("datastore", 1)` |
| `fn (a: TestApp) clear_faults()` | `a.clear_faults()` | Clears injected faults. | `app.clear_faults()` |
| `fn (mut a: TestApp) close()` | `a.close()` | Closes TestApp. | `defer app.close()` |

### `ext:webui` (`webui`) — Hybrid Native WebView & Two-Way Typed RPC Application Framework

- **Auto-Link Flags:** `(WKWebView / WebKitGTK / WebView2 + JSON-RPC 2.0)`
- **Overview:** Wails/Tauri-style hybrid desktop and mobile application runtime hosting an OS-native WebView (`WKWebView` on macOS & iOS, `WebKitGTK` on Linux, `WebView2` on Windows) over a custom `app://localhost/` URI scheme with two-way typed struct RPC (`app.bind[T]`), live event streaming (`app.on`, `app.emit`), reactive key-value state (`app.set_state`), and an injected `window.backend.*` ES6 Proxy + `window.invoke` + `window.runtime.*` JavaScript bridge.

**Practical Example:**
```cf
package main

import "ext:webui"

type TrackMixReq struct {
    channel: i32  `json:"channel"`
    gain_db: f64  `json:"gain_db"`
    muted:   bool `json:"muted"`
}

type TrackStatusRes struct {
    channel:      i32 `json:"channel"`
    effective_db: f64 `json:"effective_db"`
    status:       str `json:"status"`
}

fn main() {
    mut app := make(webui.App, "Pocket Mastering Studio", 960, 640)
    defer app.close()

    app.serve_dir("./ui")
    app.set_dark_mode(true)

    // Bind a typed cfire struct handler callable from JS via `await window.backend.set_track({...})`
    app.bind[TrackMixReq]("set_track") |req| {
        mut eff := req.gain_db
        mut label := "active"
        if req.muted {
            eff = -96.0
            label = "muted"
        }
        res := TrackStatusRes{
            channel:      req.channel,
            effective_db: eff,
            status:       label,
        }
        app.emit("meter:peak", res)
        return res
    }

    // Listen for live frontend events (`window.runtime.EventsEmit("fader:input", ...)`)
    app.on("fader:input") |payload| {
        app.set_state("last_fader", payload)
    }

    app.run()
}
```

**Types:**

| Type | Kind | Description |
|---|---|---|
| `webui.App` | handle | A native desktop window running a web UI, with RPC between the page and cfire. |

| `.cf` Signature | Lowered C++23 | Description | Example |
|---|---|---|---|
| `fn make(title: str = "cfire WebUI", width: i32 = 960, height: i32 = 640) -> App` | `cfire::webui::new_app(title, width, height)` | `make(webui.App, title, width, height)` creates a native WebView application window. Guarantees: Creates the native window controller (`WKWebView`/`WebKitGTK`/`WebView2`); call `app.run()` on the main thread. Options: `title: str` (default `"cfire WebUI"`): Initial OS window title. `width: i32` (default `960`): Initial window width in logical pixels. `height: i32` (default `640`): Initial window height in logical pixels. | `mut app := make(webui.App, "Studio", 1280, 800)` |
| `fn (mut app: App) bind[T](name: str, handler: fn(T) -> any!)` | `app.bind<T>(name, handler)` | Binds a typed `cfire` closure to `window.backend.<name>(params)` and `window.invoke(name, params)`, automatically deserializing incoming JSON into struct `T` and serializing the return value. | `app.bind[TrackMix]("set_track") |req| { return compute_mix(req) }` |
| `fn (mut app: App) bind_async[T](name: str, handler: fn(T) -> any!)` | `app.bind_async<T>(name, handler)` | Binds a typed RPC handler that executes asynchronously on a background worker thread without blocking the main UI/WebView thread. | `app.bind_async[ConnectReq]("connect_ssh") |req| { return dial(req) }` |
| `fn (mut app: App) bind_action(name: str, handler: fn() -> any!)` | `app.bind_action(name, handler)` | Binds a zero-argument action closure to `window.backend.<name>()`. | `app.bind_action("reset_desk") || { return "ok" }` |
| `fn (mut app: App) bind_action_async(name: str, handler: fn() -> any!)` | `app.bind_action_async(name, handler)` | Binds a zero-argument RPC action that executes asynchronously on a background worker thread. | `app.bind_action_async("sync_now") || { return run_sync() }` |
| `fn (mut app: App) bind_raw(name: str, handler: fn(str) -> str!)` | `app.bind_raw(name, handler)` | Binds a raw JSON string RPC handler to `window.backend.<name>(params)`. | `app.bind_raw("raw_op") |raw_json| { return raw_json }` |
| `fn (mut app: App) on(event: str, handler: fn(str))` | `app.on(event, handler)` | Subscribes a backend callback to frontend events (`window.runtime.EventsEmit`) and native desktop/mobile lifecycle events (`"app:active"`, `"app:inactive"`, `"app:foreground"`, `"app:background"`, `"app:open_url"`, `"app:notification_opened"`, `"app:external_navigation"`, `"app:webview_reloaded"`, `"keyboard:change"`, `"window:close_requested"`, `"window:fullscreen"`, `"window:file_drop"`, and `"window:reopen"`). | `app.on("app:open_url") |payload| { println("{}", payload) }` |
| `fn (mut app: App) emit(event: str, payload: any)` | `app.emit(event, payload)` | Serializes `payload` as JSON and dispatches it to all frontend `window.runtime.EventsOn(event, fn)` listeners. | `app.emit("meter:peak", status)` |
| `fn (mut app: App) emit_bytes(event: str, data: []byte)` | `app.emit_bytes(event, data)` | Emits a binary `[]byte` payload to frontend `window.runtime.EventsOn(event, fn)` listeners as a Base64-decoded `Uint8Array`. | `app.emit_bytes("pty:data", chunk)` |
| `fn (mut app: App) clear_history()` | `app.clear_history()` | Clears the bounded in-memory ring buffer of recorded emitted events. | `app.clear_history()` |
| `fn (mut app: App) set_max_history(max_events: usize)` | `app.set_max_history(max_events)` | Sets the maximum number of emitted events retained per event name for testing inspection (`0` disables history retention). | `app.set_max_history(128)` |
| `fn (app: App) clipboard_set(text: str, concealed: bool = false, clear_after_ms: i64 = 0)` | `app.clipboard_set(text, concealed, clear_after_ms)` | Copies `text` to the native OS system clipboard (`NSPasteboard` on macOS, `GtkClipboard` on Linux, `Win32` on Windows), optionally marking it concealed (`org.nspasteboard.ConcealedType` / `ExcludeClipboardContentFromMonitorProcessing`) and auto-clearing after `clear_after_ms` if unchanged. | `app.clipboard_set(token, true, 15000)` |
| `fn (app: App) clipboard_set_secret(text: str, clear_after_ms: i64 = 30000)` | `app.clipboard_set_secret(text, clear_after_ms)` | Copies a sensitive secret to the OS clipboard marked as concealed/transient and automatically clears it after `clear_after_ms` if the clipboard has not been overwritten. | `app.clipboard_set_secret(password, 30000)` |
| `fn (app: App) is_clipboard_concealed() -> bool` | `app.is_clipboard_concealed()` | Returns `true` if the most recent clipboard write was marked as concealed/secret. | `concealed := app.is_clipboard_concealed()` |
| `fn (app: App) clipboard_get() -> str` | `app.clipboard_get()` | Reads current plain text from the native OS system clipboard (triggers iOS 16+ OS paste permission prompt when reading external apps' pasteboard contents). | `clip := app.clipboard_get()` |
| `fn (app: App) monospace_fonts() -> []str` | `app.monospace_fonts()` | Enumerates installed system monospace font families (`NSFontManager` on macOS, `fc-list :spacing=mono` on Linux, `EnumFontFamiliesExW` on Windows); returns an empty slice when none can be enumerated. | `fonts := app.monospace_fonts()` |
| `fn (mut app: App) set_icon(icon_path: str)` | `app.set_icon(icon_path)` | Sets the application window and dock/taskbar icon from a `.png`, `.icns`, or `.ico` file. | `app.set_icon("assets/icon.png")` |
| `fn (mut app: App) set_tray(icon_path: str, tooltip: str = "")` | `app.set_tray(icon_path, tooltip)` | Configures a system tray / menu-bar status item (`NSStatusItem` on macOS, `GtkStatusIcon` on Linux, `Shell_NotifyIconW` on Windows). | `app.set_tray("assets/tray.png", "Flint")` |
| `fn (mut app: App) add_tray_item(title: str, event: str)` | `app.add_tray_item(title, event)` | Appends a menu item to the system tray context menu that emits `event` to `app.on(event)` when clicked (or `"-"` for a separator). | `app.add_tray_item("Quick Connect", "tray:connect")` |
| `fn (app: App) tray_shown() -> bool` | `app.tray_shown()` | Returns `true` when the OS system tray / status item was successfully displayed/embedded. | `shown := app.tray_shown()` |
| `fn (mut app: App) set_tray_item_title(event: str, title: str)` | `app.set_tray_item_title(event, title)` | Updates the displayed label of the tray menu item registered for `event` cleanly on the UI thread. | `app.set_tray_item_title("tray:connect", "Connected")` |
| `fn (mut app: App) hide_window()` | `app.hide_window()` | Hides the native application window without terminating the process or system tray. | `app.hide_window()` |
| `fn (mut app: App) show_window()` | `app.show_window()` | Restores and focuses a hidden or minimized native application window. | `app.show_window()` |
| `fn (mut app: App) set_hide_on_close(enabled: bool)` | `app.set_hide_on_close(enabled)` | Intercepts the window close button (`windowShouldClose:` / `delete-event` / `WM_CLOSE`) to hide the window to the system tray instead of exiting. | `app.set_hide_on_close(true)` |
| `fn (mut app: App) add_menu_item(menu: str, title: str, shortcut: str, event: str)` | `app.add_menu_item(menu, title, shortcut, event)` | Adds a custom menu item with keyboard shortcut to the application menu bar that emits `event` to `app.on(event)` when triggered. | `app.add_menu_item("Shell", "New Tab", "t", "menu:new_tab")` |
| `fn (mut app: App) set_state(key: str, val: str)` | `app.set_state(key, val)` | Updates a reactive key-value state entry and broadcasts a `state:change` event (`{key, value}`) to the frontend. | `app.set_state("preset", "Warm Tape")` |
| `fn (app: App) get_state(key: str) -> str` | `app.get_state(key)` | Reads the current string value for `key` from the application's state store. | `p := app.get_state("preset")` |
| `fn (mut app: App) set_html(html: str)` | `app.set_html(html)` | Registers inline HTML content as `/index.html` on the `app://localhost/` virtual filesystem. | `app.set_html("<!doctype html><html><body><h1>Hello</h1></body></html>")` |
| `fn (mut app: App) embed_asset(path: str, content: str, mime: str = "")` | `app.embed_asset(path, content, mime)` | Embeds an in-memory asset (`.html`, `.css`, `.js`, `.svg`, etc.) into the `app://localhost/` virtual filesystem. | `app.embed_asset("/app.css", "body { background: #111; }", "text/css")` |
| `fn (mut app: App) serve_dir(dir_path: str)` | `app.serve_dir(dir_path)` | Mounts a local or bundled asset directory (e.g. `"./ui"`) under `app://localhost/`. | `app.serve_dir("./ui")` |
| `fn (mut app: App) eval(js: str)` | `app.eval(js)` | Asynchronously evaluates arbitrary JavaScript inside the active WebView on the main UI thread. | `app.eval("document.body.classList.add('ready')")` |
| `fn (mut app: App) set_title(title: str)` | `app.set_title(title)` | Updates the native window title. | `app.set_title("Mastering Studio — Active")` |
| `fn (mut app: App) set_size(width: i32, height: i32)` | `app.set_size(width, height)` | Resizes the native application window. | `app.set_size(1280, 800)` |
| `fn (mut app: App) set_min_size(min_w: i32, min_h: i32)` | `app.set_min_size(min_w, min_h)` | Sets the minimum resizable dimensions for the native window. | `app.set_min_size(640, 420)` |
| `fn (mut app: App) set_max_size(max_w: i32, max_h: i32)` | `app.set_max_size(max_w, max_h)` | Sets the maximum resizable dimensions for the native window. | `app.set_max_size(1920, 1080)` |
| `fn (mut app: App) set_frameless(frameless: bool)` | `app.set_frameless(frameless)` | Configures a frameless full-size content view window with CSS `--wails-draggable: drag` support. | `app.set_frameless(true)` |
| `fn (mut app: App) set_transparent(transparent: bool)` | `app.set_transparent(transparent)` | Enables or disables transparent window and WebView background rendering. | `app.set_transparent(true)` |
| `fn (mut app: App) set_dark_mode(dark: bool)` | `app.set_dark_mode(dark)` | Configures dark or light native window appearance. | `app.set_dark_mode(true)` |
| `fn (mut app: App) set_always_on_top(on_top: bool)` | `app.set_always_on_top(on_top)` | Floats the application window above standard desktop windows. | `app.set_always_on_top(true)` |
| `fn (mut app: App) set_devtools(enabled: bool)` | `app.set_devtools(enabled)` | Explicitly enables or disables the native Web Inspector / DevTools (`WKWebView`, `WebKitGTK`, `WebView2`). Defaults to `true` in debug builds (`cfire run`/`cfire test`) and `false` in release builds (`cfire build`). | `app.set_devtools(false)` |
| `fn (app: App) devtools_enabled() -> bool` | `app.devtools_enabled()` | Returns whether native Web Inspector / DevTools are currently enabled for this application. | `dev := app.devtools_enabled()` |
| `fn (mut app: App) set_context_menu(enabled: bool)` | `app.set_context_menu(enabled)` | Explicitly enables or disables the default browser right-click context menu (`WKWebView`, `WebKitGTK`, `WebView2`). Defaults to `true` in debug builds (`cfire run`/`cfire test`) and `false` in release builds (`cfire build`). | `app.set_context_menu(false)` |
| `fn (app: App) context_menu_enabled() -> bool` | `app.context_menu_enabled()` | Returns whether the default browser context menu is currently enabled for this application. | `ctx := app.context_menu_enabled()` |
| `fn (mut app: App) set_browser_keys(enabled: bool)` | `app.set_browser_keys(enabled)` | Explicitly enables or disables built-in browser accelerator keys (`F5`, `Ctrl+R`, `Ctrl+W`, zoom shortcuts on Windows WebView2). Defaults to `true` in debug builds (`cfire run`/`cfire test`) and `false` in release builds (`cfire build`). | `app.set_browser_keys(false)` |
| `fn (app: App) browser_keys_enabled() -> bool` | `app.browser_keys_enabled()` | Returns whether browser accelerator keys are currently enabled for this application. | `bk := app.browser_keys_enabled()` |
| `fn (mut app: App) set_autofill(enabled: bool)` | `app.set_autofill(enabled)` | Enables or disables browser form autofill and password autosave (WebView2 `ICoreWebView2Settings4` plus WebKit DOM `autocomplete="off"` enforcement for secret fields). | `app.set_autofill(false)` |
| `fn (app: App) autofill_enabled() -> bool` | `app.autofill_enabled()` | Returns whether browser form autofill / password autosave is currently enabled. | `af := app.autofill_enabled()` |
| `fn (mut app: App) fullscreen()` | `app.fullscreen()` | Toggles native fullscreen window mode. | `app.fullscreen()` |
| `fn (mut app: App) set_fullscreen(on: bool)` | `app.set_fullscreen(on)` | Sets native fullscreen window mode explicitly to `on`. | `app.set_fullscreen(true)` |
| `fn (app: App) is_fullscreen() -> bool` | `app.is_fullscreen()` | Returns `true` if the application window is currently in fullscreen mode. | `fs := app.is_fullscreen()` |
| `fn (mut app: App) minimize()` | `app.minimize()` | Minimizes the native window to the dock or taskbar. | `app.minimize()` |
| `fn (mut app: App) maximize()` | `app.maximize()` | Zooms or maximizes the native window. | `app.maximize()` |
| `fn (mut app: App) center()` | `app.center()` | Centers the native window on the active screen. | `app.center()` |
| `fn (app: App) open_file_dialog(title: str = "Open File") -> str` | `app.open_file_dialog(title)` | Opens a native OS file picker dialog and returns the selected path (or `""` if cancelled). | `path := app.open_file_dialog("Select Audio Track")` |
| `fn (app: App) save_file_dialog(title: str = "Save File", default_name: str = "") -> str` | `app.save_file_dialog(title, default_name)` | Opens a native OS save-file dialog and returns the chosen destination path. | `dest := app.save_file_dialog("Export Preset", "studio.json")` |
| `fn (mut app: App) allow_navigation_origin(origin: str)` | `app.allow_navigation_origin(origin)` | Permits in-WebView navigation to an additional exact `scheme://host[:port]` origin (for embedded OAuth/dev flows). All other external links open safely in the OS browser (`SFSafariViewController` on iOS, default browser on desktop) and emit `"app:external_navigation"`. | `app.allow_navigation_origin("https://auth.example.com")` |
| `fn (app: App) initial_url() -> str?` | `app.initial_url()` | Returns the cold-start Universal Link or deep-link URL that launched the app, if any (`none` on normal launch). | `if u := app.initial_url() { route(u) }` |
| `fn (mut app: App) call_rpc(method: str, params_json: str = "{}") -> str!` | `app.call_rpc(method, params_json)` | Directly invokes a bound RPC handler in-memory without opening a window (ideal for `cfire test` and `fuzz` blocks). | `res := try app.call_rpc("set_track", "{\"channel\":1}")` |
| `fn (mut app: App) dispatch_event(event: str, data_json: str = "{}")` | `app.dispatch_event(event, data_json)` | Dispatches a synthetic frontend event to `app.on(event)` listeners during headless testing. | `app.dispatch_event("fader:input", "{\"channel\":1}")` |
| `fn (app: App) resolve_asset_mime(path: str) -> str` | `app.resolve_asset_mime(path)` | Returns the MIME type the embedded asset server reports for `path` (useful in headless contract tests). | `mime := app.resolve_asset_mime("/index.html")` |
| `fn (app: App) emitted_events_count(event: str = "") -> i64` | `app.emitted_events_count(event)` | Returns the number of times `app.emit(event, ...)` has been triggered. | `n := app.emitted_events_count("meter:peak")` |
| `fn (app: App) last_emitted_payload(event: str) -> str` | `app.last_emitted_payload(event)` | Returns the most recent JSON payload emitted for `event`. | `last := app.last_emitted_payload("meter:peak")` |
| `fn (app: App) last_emitted_topic() -> str` | `app.last_emitted_topic()` | Returns the topic name of the most recently emitted event (or `""` if none). | `topic := app.last_emitted_topic()` |
| `fn (mut app: App) run_webview_test(timeout_ms: i32 = 3000) -> bool!` | `app.run_webview_test(timeout_ms)` | Boots an offscreen native `WKWebView`, executes the loaded page's JavaScript and RPC calls until `window.runtime.Quit()` or `timeout_ms`, and returns `true` if `Quit()` was reached. | `ok := try app.run_webview_test(3000)` |
| `fn (mut app: App) run()` | `app.run()` | Launches the native OS window and WebView event loop (`NSWindow`+`WKWebView` with Dock reopen and file drop on macOS, `UIWindow`+`WKWebView` on iOS, `GtkWindow`+`WebKitGTK` on Linux, and PerMonitorV2 DPI `HWND`+`WebView2` on Windows). | `app.run()` |
| `fn (mut app: App) quit()` | `app.quit()` | Requests termination of the native WebView event loop. | `app.quit()` |
| `fn (mut app: App) close()` | `app.close()` | Deterministic RAII cleanup handle for `defer app.close()`. | `defer app.close()` |
| `fn clipboard_get() -> str` | `cfire::webui::clipboard_get()` | Reads plaintext from the system clipboard. | `t := webui.clipboard_get()` |
| `fn clipboard_set(text: str, concealed: bool = false, clear_after_ms: i64 = 0)` | `cfire::webui::clipboard_set(text, concealed, clear_after_ms)` | Writes plaintext to the system clipboard with optional auto-clear timeout. | `webui.clipboard_set("secret", true, 10000)` |
| `fn clipboard_set_secret(text: str, clear_after_ms: i64 = 30000)` | `cfire::webui::clipboard_set_secret(text, clear_after_ms)` | Writes sensitive secret to the clipboard and schedules automatic clearing. | `webui.clipboard_set_secret("pass")` |
| `fn monospace_fonts() -> []str` | `cfire::webui::monospace_fonts()` | Returns a list of platform-installed monospaced font family names (or empty slice when none can be enumerated). | `fonts := webui.monospace_fonts()` |
| `fn runtime_version() -> str?` | `cfire::webui::runtime_version()` | Returns the version of the host WebView runtime (`WKWebView`, `WebKitGTK`, or `WebView2`), or `none` when unavailable. | `ver := webui.runtime_version() or "unknown"` |

## 2. Semantic Diagnostic Codes

### `[cfire/RETIRED-API]` — API Retired in Uniform-API Migrations

The unified builtin surface replaced free functions, sentinels and duplicate spellings with one form each: methods on values (`s.trim()`, `xs.sort()`, `x.abs()`), type-associated items (`i32.parse(s)`, `i32.MAX`, `math.PI`), `.length()`, `.is_empty()`, `make(T, ...)` construction, `connect` / `listen` verbs and `verify_peer: false`. Every retired form is a hard error with a fix-it; `cfire fix --only cfire/RETIRED-API` applies exactly these rewrites.

**Rejected (`.cf`):**
```cf
import "core:str" // ERROR [cfire/RETIRED-API]
fn main() {
    t := str.trim(" x ") // ERROR [cfire/RETIRED-API]
    n := t.len // ERROR [cfire/RETIRED-API]
}
```

**Accepted (`.cf`):**
```cf
fn main() {
    t := " x ".trim() // OK
    n := t.length() // OK
}
```

### `[cfire/INVALID-MAKE]` — Invalid `make(T, ...)` Arguments

`make` takes the type first. Slices take `len` and optional `cap` integers, maps and arrays take nothing, and a struct takes either nothing (default fields) or the arguments of its declared constructor `fn (T) make(...) -> T`.

**Rejected (`.cf`):**
```cf
type Q struct { a: i32 }
fn main() {
    v := make([]i32, 1, 2, 3) // ERROR [cfire/INVALID-MAKE]
    q := make(Q, 1) // ERROR [cfire/INVALID-MAKE]
}
```

**Accepted (`.cf`):**
```cf
type Q struct { a: i32 }
fn (Q) make(a: i32) -> Q { return Q{a: a} }
fn main() {
    v := make([]i32, 1, 2) // OK
    q := make(Q, 1) // OK
}
```

### `[cfire/INVALID-CONSTRUCTOR]` — Associated Function Other Than `make`

A receiver type with no binding (`fn (T) ...`) declares the type's constructor, and the only name it may have is `make`. Methods need a receiver binding.

**Rejected (`.cf`):**
```cf
type P struct { x: i32 }
fn (P) origin() -> P { return P{x: 0} } // ERROR [cfire/INVALID-CONSTRUCTOR]
```

**Accepted (`.cf`):**
```cf
type P struct { x: i32 }
fn (P) make(x: i32) -> P { return P{x: x} } // OK
fn (p: P) shifted() -> P { return P{x: p.x + 1} } // OK
```

### `[cfire/INVALID-RELEASE]` — `release` on a Shared Pointer

`o.release() -> *mut T` hands ownership to C and exists only on `own[T]`: a `shared[T]` may have other owners.

**Rejected (`.cf`):**
```cf
type B struct { v: i32 }
fn main() {
    s := make(shared[B], B{v: 1})
    p := s.release() // ERROR [cfire/INVALID-RELEASE]
}
```

**Accepted (`.cf`):**
```cf
type B struct { v: i32 }
fn main() {
    o := make(own[B], B{v: 1})
    p := o.release() // OK; adopt it back with own[B].from_raw(p)
}
```

### `[cfire/UNKNOWN-ARG-LABEL]` — Unknown Labeled Argument

A labeled argument (`verify_peer: false`) must name a parameter of the called function; labels place arguments by name and skipped parameters keep their defaults.

**Rejected (`.cf`):**
```cf
import "core:net/http"
fn main() -> void! {
    r := try http.get("https://x", verify: false) // ERROR [cfire/UNKNOWN-ARG-LABEL]
}
```

**Accepted (`.cf`):**
```cf
import "core:net/http"
fn main() -> void! {
    r := try http.get("https://x", verify_peer: false) // OK
}
```

### `[cfire/FIELD-NAME-CASE]` — Struct Field Is Not snake_case

Struct fields are snake_case like functions and locals; capitalization carries no meaning. This is a warning; `cfire fix` renames the field and every use across the workspace. Untagged JSON/CLI keys follow the field name, so add a `json:"..."` tag to keep an existing wire name.

**Rejected (`.cf`):**
```cf
type Doc struct {
    TopK: i32 // WARNING [cfire/FIELD-NAME-CASE]
}
```

**Accepted (`.cf`):**
```cf
type Doc struct {
    top_k: i32 `json:"TopK"` // OK
}
```

### `[cfire/MUT-CALLSITE]` — Missing Call-Site `mut` Marker

Functions declaring `mut param: T` mutate the caller's variable in-place (`T&`). Callers must write `mut arg` at the call site so mutation is visible when reading code.

**Rejected (`.cf`):**
```cf
fn bump(mut x: i32) { x += 1 }
fn main() {
    mut a := 10
    bump(a) // ERROR [cfire/MUT-CALLSITE]
}
```

**Accepted (`.cf`):**
```cf
fn bump(mut x: i32) { x += 1 }
fn main() {
    mut a := 10
    bump(mut a) // OK
}
```

### `[cfire/IMMUTABLE-MUT-ARG]` — Passing Immutable Binding as `mut` Argument

Bindings declared with `:=` or `x: T = ...` without `mut` are `const` by default and cannot be passed to `mut` parameters.

**Rejected (`.cf`):**
```cf
fn reset(mut v: i32) { v = 0 }
fn main() {
    val := 5
    reset(mut val) // ERROR [cfire/IMMUTABLE-MUT-ARG]
}
```

**Accepted (`.cf`):**
```cf
fn reset(mut v: i32) { v = 0 }
fn main() {
    mut val := 5
    reset(mut val) // OK
}
```

### `[cfire/MUT-RECEIVER]` — Calling `mut` Method on Immutable Receiver

Methods with a mutable receiver `fn (mut self: Counter) inc()` cannot be invoked on an immutable binding.

**Rejected (`.cf`):**
```cf
c := Counter{Value: 0}
c.inc() // ERROR [cfire/MUT-RECEIVER]
```

**Accepted (`.cf`):**
```cf
mut c := Counter{Value: 0}
c.inc() // OK
```

### `[cfire/MUT-ALIAS]` — Mutable Aliasing Across Call-Site Arguments (Law of Exclusivity)

A variable passed as a `mut` argument (or used as a `mut` method receiver) cannot also be passed as another argument in the same call.

**Rejected (`.cf`):**
```cf
fn transfer(mut from: i32, mut to: i32) { ... }
fn main() {
    mut acc := 100
    transfer(mut acc, mut acc) // ERROR [cfire/MUT-ALIAS]
}
```

**Accepted (`.cf`):**
```cf
fn transfer(mut from: i32, mut to: i32) { ... }
fn main() {
    mut a := 100
    mut b := 50
    transfer(mut a, mut b) // OK: distinct bindings
}
```

### `[cfire/USE-AFTER-MOVE]` — Use of Value After Explicit `move`

Once a variable is passed with `move x` (which lowers to `std::move(x)`), reading or passing `x` again in the same scope is rejected at compile time.

**Rejected (`.cf`):**
```cf
consume(move buf)
println("{}", buf.length()) // ERROR [cfire/USE-AFTER-MOVE]
```

**Accepted (`.cf`):**
```cf
println("{}", buf.length())
consume(move buf) // OK: moved on last use
```

### `[cfire/NON-EXHAUSTIVE-MATCH]` — Non-Exhaustive `match` Statement Over Algebraic `enum`

Every `match` over a `type ... enum` must either cover all declared variants or include a wildcard `_ => { ... }` arm.

**Rejected (`.cf`):**
```cf
match shape {
    Circle(r) => { ... }
    // ERROR [cfire/NON-EXHAUSTIVE-MATCH]: missing Rect
}
```

**Accepted (`.cf`):**
```cf
match shape {
    Circle(r) => { ... }
    Rect(w, h) => { ... }
}
```

### `[cfire/NON-DIVERGING-OR-BLOCK]` — Non-Diverging Error Recovery Block on Value Binding

When initializing or assigning a variable with `val := fallible() or err { ... }`, the error recovery block must definitely diverge with `return`, `panic(...)`, or `os.exit(...)` to avoid unwrapping an uninitialized value.

**Rejected (`.cf`):**
```cf
fn compute() -> i32 {
    // ERROR [cfire/NON-DIVERGING-OR-BLOCK]: handler does not diverge
    x := parse_num() or err {
        println("error: {}", err.message())
    }
    return x
}
```

**Accepted (`.cf`):**
```cf
fn compute() -> i32 {
    x := parse_num() or err {
        println("error: {}", err.message())
        return 0
    }
    return x
}
```

### `[cfire/UNREACHABLE-MATCH-ARM]` — Unreachable `match` Arm Shadowed by Earlier Pattern

Every arm in a `match` statement or expression must be reachable. Arms appearing after a wildcard `_`, duplicate enum/literal patterns, or slice patterns already subsumed by a broader prefix/suffix pattern (e.g., `[first, ..mid, last]` after `[head, ..tail]`) are rejected at compile time.

**Rejected (`.cf`):**
```cf
match items {
    [head, ..tail] => { return head }
    [first, ..mid, last] => { return last } // ERROR [cfire/UNREACHABLE-MATCH-ARM]
    _ => { return "" }
}
```

**Accepted (`.cf`):**
```cf
match items {
    [] => { return "empty" }
    [only] => { return only }
    [first, ..mid, last] => { return first + last } // OK: size >= 2 is reachable
}
```

### `[cfire/MOVE-CALLSITE]` — Missing Call-Site `move` Marker

Functions declaring `move param: T` take ownership of the caller's argument (`std::move(arg)`). Callers must write `move arg` at the call site so ownership transfer is explicit.

**Rejected (`.cf`):**
```cf
fn consume(move buf: []byte) { ... }
fn main() {
    data := []byte("payload")
    consume(data) // ERROR [cfire/MOVE-CALLSITE]
}
```

**Accepted (`.cf`):**
```cf
fn consume(move buf: []byte) { ... }
fn main() {
    data := []byte("payload")
    consume(move data) // OK
}
```

### `[cfire/OPTIONAL-OR-ERR]` — Binding Error Variable `or err` on Optional `T?`

Optional values (`T?`, lowered to `std::optional<T>`) represent absence (`none`), not an error (`cfire::Error`). Use `or fallback` or a parameterless `or { ... }` block on `T?`, and reserve `or err { ... }` for fallible `T!` (`std::expected<T, cfire::Error>`) results.

**Rejected (`.cf`):**
```cf
opt := xs.get(0) or err {
    return 0 // ERROR [cfire/OPTIONAL-OR-ERR]
}
```

**Accepted (`.cf`):**
```cf
opt := xs.get(0) or {
    return 0 // OK
}
```

### `[cfire/USE-AFTER-FREE]` — Use of a Slice View After Owner Invalidation

Slice views (`s[a..b]`, `xs[a..b]`) track their root owner variable. If the owner is moved (`move x`), reassigned (`x = ...`), or structurally mutated by a reallocating container method (`.push()`, `.pop()`, `.insert()`, `.remove()`, `.clear()`), every view taken before is invalidated, and reading it is rejected.

**Rejected (`.cf`):**
```cf
mut nums: []i32 = [10, 20, 30]
view := nums[0..2]
nums.push(40) // may reallocate 'nums'
println("{}", view[0]) // ERROR [cfire/USE-AFTER-FREE]
```

**Accepted (`.cf`):**
```cf
mut nums: []i32 = [10, 20, 30]
nums.push(40)
view := nums[0..2] // view taken after the mutation
println("{}", view[0]) // OK
```

### `[cfire/DANGLING-POINTER]` — Inner-Scope Address Escaping to an Outer Pointer (retired with raw pointers)

Raw pointers are not cfire syntax any more, so no pointer can outlive its target; the check remains for code that still reaches it. Keep an index, the value itself, or `own[T]` instead.

**Rejected (`.cf`):**
```cf
mut p := &x // ERROR [cfire/RAW-POINTER]: raw pointers exist only in C++ interop
```

**Accepted (`.cf`):**
```cf
mut values: []i32 = [1, 2]
mut at := 0 // an index instead of a pointer
values[at] = 42 // OK
```

### `[cfire/DANGLING-RETURN]` — Returning a Pointer to Function-Local Storage (retired with raw pointers)

Functions return values (`T`, `str`, `[]T`) or `own[T]`; a returned `str` or `[]T` is a copy of any view, so nothing returned can borrow a local.

**Rejected (`.cf`):**
```cf
fn bad() -> *i32 { // ERROR [cfire/RAW-POINTER]
    local := 99
    return &local
}
```

**Accepted (`.cf`):**
```cf
fn good() -> i32 {
    local := 99
    return local // OK: returned by value
}
```

### `[cfire/ITERATOR-INVALIDATION]` — Structural Mutation or Move of Collection During `for` Iteration

While iterating over a collection in `for x in col` or `for i, x in col`, structurally mutating (`col.push(...)`, `col.clear()`), reassigning (`col = ...`), or moving (`move col`) the collection is rejected at compile time.

**Rejected (`.cf`):**
```cf
mut items := [1, 2, 3]
for x in items {
    items.push(x * 2) // ERROR [cfire/ITERATOR-INVALIDATION]
}
```

**Accepted (`.cf`):**
```cf
items := [1, 2, 3]
mut doubled: []i32 = []
for x in items {
    doubled.push(x * 2) // OK: mutating separate collection
}
```

### `[cfire/NULL-DEREF]` — Member Access on an Optional Variable That May Be `none`

A variable of type `T?` (`own[T]?`, `Session?`) is tracked across branches. Reading a field or calling a method on it is rejected until the code proves it holds a value: `if s != none { ... }`, an early `return` when it is `none`, `assert(s != none)`, or `if v := s { ... }`. (cfire values are otherwise never null: there are no raw pointers,.)

**Rejected (`.cf`):**
```cf
type Session struct { id: i32 }
fn find(id: i32) -> Session? {
    return none
}
s := find(1)
println("{}", s.id) // ERROR [cfire/NULL-DEREF]
```

**Accepted (`.cf`):**
```cf
type Session struct { id: i32 }
fn find(id: i32) -> Session? {
    return none
}
s := find(1)
if s != none {
    println("{}", s.id) // OK: narrowed to present
}
```

### `[cfire/INDEX-OUT-OF-BOUNDS]` — Compile-Time Out-of-Bounds or Negative Constant Sequence Index

Negative integer literal indices (`arr[-1]`) on sequences and non-negative constant indices `>= N` on fixed-size arrays (`[N]T`) or array literals are rejected at compile time. Dynamic indices are verified at runtime via `cfire::index_at`.

**Rejected (`.cf`):**
```cf
arr: [3]i32 = [10, 20, 30]
println("{}", arr[3]) // ERROR [cfire/INDEX-OUT-OF-BOUNDS]
```

**Accepted (`.cf`):**
```cf
arr: [3]i32 = [10, 20, 30]
println("{}", arr[2]) // OK
```

### `[cfire/DIVIDE-BY-ZERO]` — Compile-Time Division or Modulo by Constant Zero

Dividing or taking modulo by a constant zero literal (`x / 0`, `x % 0`, `x /= 0`, `x %= 0`) is rejected at compile time.

**Rejected (`.cf`):**
```cf
x := 100 / 0 // ERROR [cfire/DIVIDE-BY-ZERO]
```

**Accepted (`.cf`):**
```cf
denom := 4
x := 100 / denom // OK
```

### `[cfire/SQL-INJECTION-RISK]` — Dynamic String Concatenation or Interpolation in SQL Query

Passing a dynamically concatenated or interpolated string (`"SELECT ... " + input`) to `db.exec` or `db.query` risks SQL injection. Pass a static SQL string with `?1`, `?2` parameter placeholders instead.

**Rejected (`.cf`):**
```cf
try db.exec("DELETE FROM users WHERE name = '" + user_name + "'") // WARNING [cfire/SQL-INJECTION-RISK]
```

**Accepted (`.cf`):**
```cf
try db.exec("DELETE FROM users WHERE name = ?1", user_name) // OK: parameterized binding
```

### `[cfire/SHELL-INJECTION-RISK]` — Dynamic String Concatenation or Interpolation in Shell Command

Passing a dynamically concatenated or interpolated string (`"ls " + user_arg`) to `os.exec` or `os.exec_output` invokes `/bin/sh -c` and risks command injection. Use `os.command(binary, args)` to spawn subprocesses without shell interpretation.

**Rejected (`.cf`):**
```cf
out := try os.exec("cat " + untrusted_path) // WARNING [cfire/SHELL-INJECTION-RISK]
```

**Accepted (`.cf`):**
```cf
res := try os.command("cat", [untrusted_path]) // OK: direct posix_spawnp argv
```

### `[cfire/RETURN-IN-DEFER]` — `return` Statement Inside `defer { ... }` Block

`defer { ... }` blocks lower to a C++ RAII scope-exit destructor (`struct _CfireDefer { ~_CfireDefer() { ... } }`) and cannot return a value to the enclosing function.

**Rejected (`.cf`):**
```cf
fn process() -> i32 {
    defer {
        return 0 // ERROR [cfire/RETURN-IN-DEFER]
    }
    return 1
}
```

**Accepted (`.cf`):**
```cf
fn process() -> i32 {
    defer {
        cleanup()
    }
    return 1 // OK: return from enclosing function
}
```

### `[cfire/INVALID-STRUCT-TAG]` — Duplicate or Malformed Struct Reflection Tag

Struct reflection tags (`json:"..."`, `sql:"..."`, `db:"..."`, `cli:"..."`, `default:"..."`) are validated at compile time. Duplicate `json`, `sql`/`db`, or `cli` flag names across fields of the same struct, or `default:"..."` literals that cannot parse into the field's numeric or boolean type, are rejected at compile time.

**Rejected (`.cf`):**
```cf
type Config struct {
    Port: i64 `json:"port" default:"not_a_number"`
    Alt:  i64 `json:"port"` // ERROR [cfire/INVALID-STRUCT-TAG]
}
```

**Accepted (`.cf`):**
```cf
type Config struct {
    Port: i64 `json:"port" default:"8080"`
    Alt:  i64 `json:"alt_port"` // OK
}
```

### `[cfire/JSON-UNSUPPORTED-TYPE]` — Unsupported Type in Typed `core:json` Call

`json.stringify`, `json.parse[T]`, and `json.schema[T]` require every serialized field of `T` (including nested and cross-package structs/enums) to be a JSON-supported type (primitives, strings, booleans, slices, optionals, unit enums, non-generic structs, or `json.Value`). Pointers, closures, maps, smart pointers, fixed arrays, generic structs, OS/network handles, and payload enums are rejected at compile time unless skipped with `` `json:"-"` ``.

**Rejected (`.cf`):**
```cf
import "core:collections"
type Record struct {
    name: str `json:"name"`
    meta: collections.Map[str, i64] `json:"meta"`
}
fn dump(r: Record) -> str { return json.stringify(r) } // ERROR [cfire/JSON-UNSUPPORTED-TYPE]
```

**Accepted (`.cf`):**
```cf
import "core:collections"
type Record struct {
    name: str `json:"name"`
    meta: collections.Map[str, i64] `json:"-"`
}
fn dump(r: Record) -> str { return json.stringify(r) } // OK
```

### `[cfire/REDUNDANT-TRY]` — Redundant `try` on Non-Fallible Expression

`try` propagates errors from fallible `T!` (`std::expected<T, cfire::Error>`) expressions. Applying `try` to a plain value, literal, or non-fallible function call has no effect and is rejected at compile time.

**Rejected (`.cf`):**
```cf
fn add(a: i32, b: i32) -> i32 { return a + b }
fn main() {
    x := try add(1, 2) // ERROR [cfire/REDUNDANT-TRY]
}
```

**Accepted (`.cf`):**
```cf
fn add(a: i32, b: i32) -> i32 { return a + b }
fn main() {
    x := add(1, 2) // OK
}
```

### `[cfire/TRY-ON-OPTIONAL]` — Using `try` on Optional `T?` Instead of `or`

`try` only propagates fallible `T!` errors. Optional `T?` values represent absence (`none`) without an error payload and must be unwrapped using `or fallback` or `or { ... }`.

**Rejected (`.cf`):**
```cf
fn main() {
    n := try xs.get(0) // ERROR [cfire/TRY-ON-OPTIONAL]
}
```

**Accepted (`.cf`):**
```cf
fn main() {
    n := xs.get(0) or 0 // OK
}
```

### `[cfire/TRY-IN-NON-FALLIBLE-FN]` — `try` Inside Non-Fallible Function

Functions that use `try` (other than `main` and `test`/`fuzz`/`bench` blocks) must declare a fallible `T!` or `void!` return type so propagated errors can be returned to the caller.

**Rejected (`.cf`):**
```cf
fn load() -> str {
    return try fs.read_text("config.json") // ERROR [cfire/TRY-IN-NON-FALLIBLE-FN]
}
```

**Accepted (`.cf`):**
```cf
fn load() -> str! {
    return try fs.read_text("config.json") // OK
}
```

### `[cfire/TRY-IN-DEFER]` — `try` Inside `defer` Block

`defer` blocks run inside an RAII scope-exit destructor and cannot propagate errors out of the enclosing function with `try`. Handle errors explicitly with `or` inside `defer`.

**Rejected (`.cf`):**
```cf
fn write_log(mut f: fs.File) -> void! {
    defer {
        try f.flush() // ERROR [cfire/TRY-IN-DEFER]
    }
}
```

**Accepted (`.cf`):**
```cf
fn write_log(mut f: fs.File) -> void! {
    defer {
        f.flush() or err { eprintln("flush failed: {}", err.message()) } // OK
    }
}
```

### `[cfire/INVALID-TRY-CONTEXT]` — `try` Inside Short-Circuit Operand or `for` Condition

Hoisting `try` before a statement would eagerly evaluate the right-hand side of `&&` / `||` or evaluate a `for <cond> { ... }` loop condition only once before the loop. Hoist the `try` into a separate statement or use `or fallback`.

**Rejected (`.cf`):**
```cf
if ready && (try check_remote()) { // ERROR [cfire/INVALID-TRY-CONTEXT]
}
```

**Accepted (`.cf`):**
```cf
if ready {
    if try check_remote() { ... } // OK
}
```

### `[cfire/REDUNDANT-OR]` — Redundant `or` on Non-Fallible, Non-Optional Expression

`or` provides fallback values or diverging recovery blocks for fallible `T!` and optional `T?` expressions. Using `or` on a plain value or non-fallible call has no effect and is rejected at compile time.

**Rejected (`.cf`):**
```cf
x := (1 + 2) or 0 // ERROR [cfire/REDUNDANT-OR]
```

**Accepted (`.cf`):**
```cf
x := 1 + 2 // OK
```

### `[cfire/INVALID-OR-BLOCK-CONTEXT]` — Block `or { ... }` Inside Short-Circuit Operand or `for` Condition

Block-form `or { ... }` cannot be hoisted out of the right-hand side of `&&` / `||` or a `for <cond> { ... }` condition without breaking short-circuit or per-iteration evaluation. Use value fallback `or fallback` or hoist into a statement.

**Rejected (`.cf`):**
```cf
if ok && (parse_flag() or { return }) { // ERROR [cfire/INVALID-OR-BLOCK-CONTEXT]
}
```

**Accepted (`.cf`):**
```cf
if ok && (parse_flag() or false) { // OK
}
```

### `[cfire/REDUNDANT-CALLSITE-INTENT]` — Redundant `mut` Annotation on a Read-Only Parameter

Call-site `mut` annotations are only valid when the target parameter is declared `mut`. Writing `mut` on a read-only parameter misleads readers into thinking the call mutates the argument.

**Rejected (`.cf`):**
```cf
fn show(x: i32) { println("{}", x) }
fn main() {
    mut a := 10
    show(mut a) // ERROR [cfire/REDUNDANT-CALLSITE-INTENT]
}
```

**Accepted (`.cf`):**
```cf
fn show(x: i32) { println("{}", x) }
fn main() {
    mut a := 10
    show(a) // OK
}
```

### `[cfire/INVALID-MOVE]` — No-Op `move` on Rvalue or Scalar `Copy` Variable

`move` transfers ownership of an owned variable (`str`, `[]T`, `collections.Map[K, V]`, `own[T]`, structs/enums). Applying `move` to a temporary rvalue/literal (`move 42`, `move foo()`) or to a scalar `Copy` primitive (`i32`, `f64`, `bool`) when not required by a `move` parameter has no effect and is rejected.

**Rejected (`.cf`):**
```cf
mut count := 10
y := move count // ERROR [cfire/INVALID-MOVE]
```

**Accepted (`.cf`):**
```cf
mut buf := "hello"
y := move buf // OK: transfers ownership of non-Copy 'str'
```

### `[cfire/BREAK-OUTSIDE-LOOP]` — `break` or `continue` Outside of a `for` Loop

`break` and `continue` are only valid inside the body of a `for` loop (and cannot cross closure or `defer` boundaries).

**Rejected (`.cf`):**
```cf
fn helper() {
    break // ERROR [cfire/BREAK-OUTSIDE-LOOP]
}
```

**Accepted (`.cf`):**
```cf
fn helper() {
    for i in 0..10 {
        if i == 5 { break } // OK
    }
}
```

### `[cfire/NO-EFFECT-STMT]` — Pure Expression Statement With No Side Effects

Standalone expression statements must perform an effect (such as a function/method call, `try`, `or { ... }`, `match`, `break`, or `continue`). Pure expressions like `x == 1` or `a + b` as statements discard their result and are rejected.

**Rejected (`.cf`):**
```cf
mut x := 0
x == 1 // ERROR [cfire/NO-EFFECT-STMT]: did you mean '=' assignment?
```

**Accepted (`.cf`):**
```cf
mut x := 0
x = 1 // OK
```

### `[cfire/NOT-FORMATTABLE]` — Type Is Not Formattable in Output or Interpolation

`println`, `print`, `eprintln`, `format`, and `{...}` interpolation require values that implement text formatting (primitives, strings, chars, enums, user structs, tuples, slices, and `core:collections` containers). Closures, function values, raw pointers, and smart pointers cannot be formatted directly.

**Rejected (`.cf`):**
```cf
f := |x: i64| x + 1
println("{}", f) // ERROR [cfire/NOT-FORMATTABLE]
```

**Accepted (`.cf`):**
```cf
f := |x: i64| x + 1
println("{}", f(1)) // OK
```

### `[cfire/TYPE-CAPABILITY]` — Missing Equality, Ordering, or Hashing Capability for Type

User structs auto-derive value `==` and hashing when all of their fields are pure value types, but never derive an implicit field-order `<`. Ordering a struct (`<`, `SortedSet[S]`, `SortedMap[S, V]`, `PriorityQueue[S]`, `MinQueue[S]`), or keying a `Set`/`Map` on a struct with pointers or containers, requires an explicit `by:`, `less:`, `unique_by:`, or `hash:`/`eq:` policy.

**Rejected (`.cf`):**
```cf
type Point struct { x: i64, y: i64 }
mut ss := make(collections.SortedSet[Point]) // ERROR [cfire/TYPE-CAPABILITY]
```

**Accepted (`.cf`):**
```cf
type Point struct { x: i64, y: i64 }
mut ss := make(collections.SortedSet[Point], by: |p| (p.x, p.y)) // OK
```

### `[cfire/IR-VERIFIER-ERROR]` — Lowered Typed HIR Verification Failure

An internal compiler invariant failed while validating the lowered typed HIR prior to C++23 code generation (for example, an unclassified expression or `Unknown` type leaking out of Sema on a pure `.cf` file). Please report with a minimal reproducer.

**Rejected (`.cf`):**
```cf
// Triggered only by a compiler bug in Sema -> HIR lowering
```

**Accepted (`.cf`):**
```cf
// Fixed in the compiler's Sema or HIR lowerer
```

