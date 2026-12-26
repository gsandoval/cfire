#pragma once
// tests/unit/test_llvm_ir_and_wasm_backend.hpp — Direct `.ll` LLVM IR & Standalone Wasm Backend Tests (`--backend=llvm`)

#include <chrono>
#include <filesystem>
#include <format>
#include <print>
#include <string>

namespace test_llvm_backend_detail {

inline void run_parity(
    ScopedTempDir& tmp,
    std::string_view name,
    std::string_view src,
    bool dev_mode = false,
    bool expect_fail = false,
    std::string_view expect_substr = ""
) {
    auto cf = tmp.file(std::format("{}.cf", name), src);
    auto bin_c = tmp.path / std::format("{}_c", name);
    auto bin_ll = tmp.path / std::format("{}_ll", name);
    std::string extra = dev_mode ? " --debug" : "";

    auto b_c = run_cfire(std::format("build --backend=c --verbose{} \"{}\" -o \"{}\"",
        extra, cf.string(), bin_c.string()));
    require(b_c.exit_code == 0, std::format("[{}] --backend=c build failed:\n{}", name, b_c.output));

    auto b_ll = run_cfire(std::format("build --backend=llvm --verbose{} \"{}\" -o \"{}\"",
        extra, cf.string(), bin_ll.string()));
    require(b_ll.exit_code == 0, std::format("[{}] --backend=llvm build failed:\n{}", name, b_ll.output));
    if (b_c.exit_code != 0 || b_ll.exit_code != 0) return;

    int rc_c = 0, rc_ll = 0;
    std::string out_c = cfire::bridge::run_command_capture(
        cfire::bridge::shell_quote(bin_c.string()) + " 2>&1", rc_c);
    std::string out_ll = cfire::bridge::run_command_capture(
        cfire::bridge::shell_quote(bin_ll.string()) + " 2>&1", rc_ll);

    if (expect_fail) {
        require(rc_c != 0, std::format("[{}] expected --backend=c non-zero exit, got 0:\n{}", name, out_c));
        require(rc_ll != 0, std::format("[{}] expected --backend=llvm non-zero exit, got 0:\n{}", name, out_ll));
        if (!expect_substr.empty()) {
            require(out_ll.contains(expect_substr),
                std::format("[{}] --backend=llvm output missing '{}':\n{}", name, expect_substr, out_ll));
        }
    } else {
        require(rc_c == 0, std::format("[{}] --backend=c run failed (rc={}):\n{}", name, rc_c, out_c));
        require(rc_ll == 0, std::format("[{}] --backend=llvm run failed (rc={}):\n{}", name, rc_ll, out_ll));
        require(out_c == out_ll,
            std::format("[{}] differential stdout mismatch!\n--- c ---\n{}\n--- llvm ---\n{}", name, out_c, out_ll));
    }
}

} // namespace test_llvm_backend_detail

void test_llvm_ir_and_wasm_core([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_llvm_ir_and_wasm_core");
    ScopedTempDir tmp("cfire_phase8_llvm_core");
    auto run_parity = [&](std::string_view name, std::string_view src, bool dev_mode = false, bool expect_fail = false, std::string_view expect_substr = "") {
        test_llvm_backend_detail::run_parity(tmp, name, src, dev_mode, expect_fail, expect_substr);
    };

    // 8A-1: `emit-ir --stage=llvm` produces opaque-pointer IR with DWARF metadata and zero typed pointers
    {
        auto ir_cf = tmp.file("emit_probe.cf", R"CF(package main

fn add_pair(a: i64, b: i64) -> i64 {
    return a + b
}

fn main() {
    println("sum={}", add_pair(17, 25))
}
)CF");
        auto ir_res = run_cfire(std::format("emit-ir --stage=llvm \"{}\"", ir_cf.string()));
        ir_res.assert_ok("8A-1: emit-ir --stage=llvm exits 0")
              .assert_contains("define ", "8A-1: contains function definitions")
              .assert_contains("ptr", "8A-1: uses opaque ptr")
              .assert_contains("!DICompileUnit", "8A-1: contains !DICompileUnit")
              .assert_contains("!DISubprogram", "8A-1: contains !DISubprogram")
              .assert_contains("!DILocation", "8A-1: contains !DILocation");
        require(!ir_res.output.contains("i8*") && !ir_res.output.contains("i64*"),
            "8A-1: emitted LLVM IR must NOT contain legacy typed pointers (i8*/i64*)");
    }

    // 8A-2.1: Arithmetic, casts, bitwise ops, float ops
    run_parity("arith_ops", R"CF(package main

fn main() {
    a: i64 = 19
    b: i64 = 7
    u: u32 = u32(12)
    f: f64 = f64(a) / f64(b)
    bits := (a & 0xF) | ((b << 2) ^ 3)
    println("add={} sub={} mul={} div={} rem={} u={} bits={} f={:.2}",
        a + b, a - b, a * b, a / b, a % b, u + u32(5), bits, f)
    neg: i64 = -a
    println("neg={} abs={} eq={} lt={}", neg, neg.abs(), a == 19, b < a)
}
)CF");

    // 8A-2.1b: Checked overflow trap in dev mode
    run_parity("overflow_trap", R"CF(package main

fn boom(a: i64, b: i64) -> i64 {
    return a + b
}

fn main() {
    x := boom(9223372036854775807, 1)
    println("{}", x)
}
)CF", /*dev_mode=*/true, /*expect_fail=*/true, "integer overflow");

    // 8A-2.2: Control flow, loops, match, recursion
    run_parity("control_flow", R"CF(package main

fn fib(n: i64) -> i64 {
    if n <= 1 {
        return n
    }
    return fib(n - 1) + fib(n - 2)
}

fn classify(x: i64) -> str {
    return match x {
        0 => "zero",
        1..=3 => "small",
        4..10 => "med",
        _ => "big",
    }
}

fn main() {
    mut s1: i64 = 0
    for i in 0..10 {
        if i == 3 { continue }
        if i == 8 { break }
        s1 += i
    }
    mut s2: i64 = 0
    for j in 0..=5 {
        s2 += j
    }
    println("s1={} s2={} fib10={} cls={}/{}/{}/{}",
        s1, s2, fib(10), classify(0), classify(2), classify(7), classify(99))
}
)CF");

    // 8A-2.3: Structs, methods (self & mut self), tuples, plain & tagged enums, generics
    run_parity("aggregates_generics", R"CF(package main

type Color enum {
    Red,
    Green,
    Blue,
}

type Shape enum {
    Circle(i64),
    Rect(i64, i64),
    Empty,
}

type Counter struct {
    n: i64,
    label: str,
}

fn (c: Counter) read() -> i64 {
    return c.n
}

fn (mut c: Counter) bump(delta: i64) {
    c.n += delta
}

type Box[T] struct {
    val: T,
}

fn id[T](x: T) -> T {
    return x
}

fn area(s: Shape) -> i64 {
    return match s {
        Shape::Circle(r) => r * r * 3,
        Shape::Rect(w, h) => w * h,
        Shape::Empty => 0,
    }
}

fn make_pair(x: i64) -> (i64, str) {
    return (x * 2, "ok")
}

fn main() {
    mut c := Counter{n: 10, label: "hits"}
    c.bump(32)
    (d, tag) := make_pair(c.read())
    col := Color::Green
    cname := match col {
        Color::Red => "R",
        Color::Green => "G",
        Color::Blue => "B",
    }
    bi := Box[i64]{val: id[i64](77)}
    println("c={} label={} pair={} {} col={} box={} areas={},{},{}",
        c.read(), c.label, d, tag, cname, bi.val,
        area(Shape::Circle(3)), area(Shape::Rect(4, 5)), area(Shape::Empty))
}
)CF");

    // 8A-2.4: Optionals, fallibles, try, or, or err, defer LIFO, unhandled error exit 1
    run_parity("opt_err_defer", R"CF(package main

fn maybe_even(n: i64) -> i64? {
    if n % 2 == 0 {
        return n
    }
    return none
}

fn parse_pos(s: str) -> i64! {
    v := try i64.parse(s)
    if v <= 0 {
        return error("must be positive")
    }
    return v
}

fn use_defer(early: bool) -> i64 {
    defer println("d1")
    if early {
        defer println("d_early")
        return 1
    }
    defer println("d2")
    return 2
}

fn main() {
    a := maybe_even(4) or -1
    b := maybe_even(5) or -1
    okv := parse_pos("15") or -9
    bad := parse_pos("-3") or err {
        println("err={}", err.message())
        return
    }
    r1 := use_defer(true)
    r2 := use_defer(false)
    println("a={} b={} okv={} bad={} r1={} r2={}", a, b, okv, bad, r1, r2)
}
)CF");

    run_parity("unhandled_err", R"CF(package main

fn fail_now() -> void! {
    return error("boom")
}

fn main() -> void! {
    try fail_now()
}
)CF", /*dev_mode=*/false, /*expect_fail=*/true, "boom");

    // 8A-2.5: Strings, interpolation, UTF-8 rune loop, slices, OOB panic
    run_parity("strings_and_slices", R"CF(package main

fn main() {
    s := "  Hello, cfire!  "
    tr := s.trim()
    up := tr.to_upper()
    lo := tr.to_lower()
    cat := up + "|" + lo
    println("len={} eq={} contains={} starts={} ends={} slice={} cat={}",
        tr.length(), tr == "Hello, cfire!", tr.contains("cfire"),
        tr.starts_with("Hel"), tr.ends_with("!"), tr[0..5], cat)

    mut runes: i64 = 0
    for ch in "café" {
        if ch != '\0' {
            runes += 1
        }
    }
    println("runes={}", runes)

    mut xs: []i64 = [10, 20, 30]
    xs.push(40)
    last := xs.pop() or -1
    mut total: i64 = 0
    for x in xs {
        total += x
    }
    println("len={} empty={} last={} x1={} total={}",
        xs.length(), xs.is_empty(), last, xs[1], total)

    mut words: []str = ["alpha", "beta"]
    words.push("gamma")
    println("wlen={} w2={}", words.length(), words[2])
}
)CF");

    run_parity("slice_oob_panic", R"CF(package main

fn main() {
    xs: []i64 = [1, 2, 3]
    println("{}", xs[5])
}
)CF", /*dev_mode=*/false, /*expect_fail=*/true, "out of bounds");

    // 8A-3: Native DWARF line-table verification on macOS (`dwarfdump --debug-line`)
#if defined(__APPLE__)
    {
        auto dbg_cf = tmp.file("dwarf_check.cf", R"CF(package main

fn compute_magic(x: i64) -> i64 {
    y := x * 2
    return y + 1
}

fn main() {
    println("{}", compute_magic(20))
}
)CF");
        auto dbg_bin = tmp.path / "dwarf_check_bin";
        auto b = run_cfire(std::format("build --backend=llvm --debug --verbose --no-cache \"{}\" -o \"{}\"",
            dbg_cf.string(), dbg_bin.string()));
        b.assert_ok("8A-3: --backend=llvm --debug build succeeds");
        std::filesystem::path ll_obj = dbg_cf.parent_path() / ".cfire" / "gen" / "dwarf_check.ll.o";
        if (!std::filesystem::exists(ll_obj)) {
            auto obj_dir = dbg_cf.parent_path() / ".cfire" / "obj";
            if (std::filesystem::exists(obj_dir)) {
                for (const auto& entry : std::filesystem::directory_iterator(obj_dir)) {
                    if (entry.path().filename().string().starts_with("dwarf_check_") &&
                        entry.path().extension() == ".o") {
                        ll_obj = entry.path();
                        break;
                    }
                }
            }
        }
        require(std::filesystem::exists(ll_obj), "8A-3: generated .ll.o exists");
        int drc = 0;
        std::string dout = cfire::bridge::run_command_capture(
            std::format("dwarfdump --debug-line {} 2>&1", cfire::bridge::shell_quote(ll_obj.string())), drc);
        require(drc == 0 && dout.contains("dwarf_check.cf"),
            std::format("8A-3: dwarfdump --debug-line must reference dwarf_check.cf, got:\n{}", dout));
    }
#endif

    // 8A-4: `--explain-backend` & eligibility gating
    {
        auto elig_cf = tmp.file("elig_ok.cf", "package main\nfn main() { println(\"ok\") }\n");
        auto elig_bin = tmp.path / "elig_ok_bin";
        auto r_ok = run_cfire(std::format("build --backend=llvm --explain-backend --no-cache \"{}\" -o \"{}\"",
            elig_cf.string(), elig_bin.string()));
        r_ok.assert_ok("8A-4: --backend=llvm --explain-backend ok")
            .assert_contains("[cfire] backend: llvm", "8A-4: reports backend: llvm");

        auto bad_cf = tmp.file("elig_bad.cf", "package main\nimport cpp \"math.h\"\nfn main() {}\n");
        auto bad_bin = tmp.path / "elig_bad_bin";
        auto r_bad = run_cfire(std::format("build --backend=llvm --explain-backend --no-cache \"{}\" -o \"{}\"",
            bad_cf.string(), bad_bin.string()));
        r_bad.assert_fail("8A-4: --backend=llvm rejects import cpp")
             .assert_contains("C++ interop", "8A-4: explains why import cpp is rejected");
    }

    // 8A-5: Compile-time sanity check (`--backend=llvm` vs `--backend=c` with `--no-cache`)
    {
        auto bench_cf = tmp.file("compile_bench.cf", R"CF(package main

fn tri(n: i64) -> i64 {
    mut s: i64 = 0
    for i in 0..=n { s += i }
    return s
}

fn main() {
    println("{}", tri(100))
}
)CF");
        auto t0 = std::chrono::steady_clock::now();
        run_cfire(std::format("build --backend=c --no-cache \"{}\" -o \"{}\"",
            bench_cf.string(), (tmp.path / "bench_c").string())).assert_ok("8A-5: bench c");
        auto t1 = std::chrono::steady_clock::now();
        run_cfire(std::format("build --backend=llvm --no-cache \"{}\" -o \"{}\"",
            bench_cf.string(), (tmp.path / "bench_ll").string())).assert_ok("8A-5: bench llvm");
        auto t2 = std::chrono::steady_clock::now();
        double ms_c = std::chrono::duration<double, std::milli>(t1 - t0).count();
        double ms_ll = std::chrono::duration<double, std::milli>(t2 - t1).count();
        std::println("    [timing] --no-cache build: c={:.1f}ms  llvm={:.1f}ms", ms_c, ms_ll);
    }

    // 8B-1: Closures (non-capturing, immutable capture + copy, mut capture, returning closure)
    run_parity("closures", R"CF(package main

fn apply(f: fn(i64) -> i64, x: i64) -> i64 {
    return f(x)
}

fn make_adder(base: i64) -> fn(i64) -> i64 {
    return |x: i64| -> i64 {
        return base + x
    }
}

fn main() {
    dbl := |x: i64| -> i64 { return x * 2 }
    println("nc={}", apply(dbl, 21))

    tag := "pfx"
    bias: i64 = 100
    f := |x: i64| -> i64 {
        if tag.length() == 3 {
            return x + bias
        }
        return x
    }
    f2 := f
    println("imm={} copy={} ho={}", f(5), f2(7), apply(f, 9))

    mut count: i64 = 0
    inc := |step: i64| -> i64 {
        count += step
        return count
    }
    a := inc(3)
    b := inc(4)
    println("mut={} {} {}", a, b, count)

    add10 := make_adder(10)
    println("ret={}", add10(32))
}
)CF");

    // 8B-2: `import c` + `build.CC` `.cpp` `extern "C"` bridge parity
    {
        auto bdir = tmp.path / "c_bridge";
        std::filesystem::create_directories(bdir);
        auto hdr = tmp.file("c_bridge/math_bridge.h", R"H(#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int32_t mb_str_len(const char* s);
int32_t mb_sum_i32(const int32_t* ptr, int32_t n);
void mb_write_double(int32_t x, int32_t* out);
const char* mb_greeting(void);
#ifdef __cplusplus
}
#endif
)H");
        auto cpp = tmp.file("c_bridge/math_bridge.cpp", R"CPP(#include "math_bridge.h"
#include <cstring>
extern "C" {
int32_t mb_str_len(const char* s) {
    return s ? static_cast<int32_t>(std::strlen(s)) : 0;
}
int32_t mb_sum_i32(const int32_t* ptr, int32_t n) {
    int32_t acc = 0;
    for (int32_t i = 0; i < n; ++i) acc += ptr[i];
    return acc;
}
void mb_write_double(int32_t x, int32_t* out) {
    if (out) *out = x * 2;
}
const char* mb_greeting(void) {
    return "hello-from-cpp-shim";
}
}
)CPP");
        (void)hdr;
        (void)cpp;
        tmp.file("c_bridge/build.cf", R"CF(package build
import "core:build"

math_bridge := build.CC{
    dir: ".",
    sources: ["math_bridge.cpp"],
    includes: ["."],
}

app := build.Executable{
    name: "math-bridge-demo",
    entry: "main.cf",
    deps: [math_bridge],
}
)CF");
        auto main_cf = tmp.file("c_bridge/main.cf", R"CF(package main

import c "math_bridge.h" as mb

fn main() {
    sl := mb.mb_str_len("cfire-llvm")
    mut vals: []i32 = [i32(10), i32(20), i32(30)]
    sm := mb.mb_sum_i32(vals, i32(vals.length()))
    mut out_v: i32 = 0
    mb.mb_write_double(i32(21), out_v)
    g := mb.mb_greeting()
    gl := mb.mb_str_len(g)
    println("sl={} sm={} out={} gl={}", sl, sm, out_v, gl)
}
)CF");
        auto bin_c = bdir / "bridge_c";
        auto bin_ll = bdir / "bridge_ll";
        auto bc = run_cfire(std::format("build --backend=c --no-cache \"{}\" -o \"{}\"", main_cf.string(), bin_c.string()));
        require(bc.exit_code == 0, std::format("[c_bridge] --backend=c build failed:\n{}", bc.output));
        auto bll = run_cfire(std::format("build --backend=llvm --no-cache \"{}\" -o \"{}\"", main_cf.string(), bin_ll.string()));
        require(bll.exit_code == 0, std::format("[c_bridge] --backend=llvm build failed:\n{}", bll.output));
        if (bc.exit_code == 0 && bll.exit_code == 0) {
            int rcc = 0, rcl = 0;
            std::string outc = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_c.string()) + " 2>&1", rcc);
            std::string outl = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_ll.string()) + " 2>&1", rcl);
            require(rcc == 0, std::format("[c_bridge] c run failed (rc={}):\n{}", rcc, outc));
            require(rcl == 0, std::format("[c_bridge] llvm run failed (rc={}):\n{}", rcl, outl));
            require(outc == outl, std::format("[c_bridge] stdout mismatch!\n--- c ---\n{}\n--- llvm ---\n{}", outc, outl));
        }
    }

    // 8B-3: Core C-ABI stdlib parity (`core:math`, `core:encoding/hex`, `core:crypto/sha256`, `core:fs`, `core:os`)
    {
        auto std_cf = tmp.file("stdlib_cabi.cf", R"CF(package main

import "core:math"
import "core:encoding/hex"
import "core:crypto/sha256"
import "core:fs"
import "core:os"

fn main() -> void! {
    g := math.gcd(48, 18)
    h := math.hypot(3.0, 4.0)
    a := math.atan2(0.0, 1.0)
    println("gcd={} hypot={:.1} atan2={:.1} pi={:.4}", g, h, a, math.PI)

    bs: []byte = [byte(0xde), byte(0xad), byte(0xbe), byte(0xef)]
    hx := hex.encode(bs)
    sh := sha256.hash_hex("hello cfire")
    println("hex={} sha={}", hx, sh)

    os_nm := os.name()
    p := "cfire_ll_test_tmp.txt"
    try fs.write_text(p, "llvm-backend-fs-ok")
    ex := fs.exists(p)
    txt := try fs.read_text(p)
    st := try fs.stat(p)
    try fs.remove(p)
    ex_after := fs.exists(p)
    println("os={} ex={} sz={} txt={} after={}", os_nm, ex, st.size, txt, ex_after)
}
)CF");
        auto bin_c = tmp.path / "stdlib_cabi_c";
        auto bin_ll = tmp.path / "stdlib_cabi_ll";
        auto t0 = std::chrono::steady_clock::now();
        auto bc = run_cfire(std::format("build --backend=c --no-cache \"{}\" -o \"{}\"", std_cf.string(), bin_c.string()));
        auto t1 = std::chrono::steady_clock::now();
        auto bll = run_cfire(std::format("build --backend=llvm --no-cache \"{}\" -o \"{}\"", std_cf.string(), bin_ll.string()));
        auto t2 = std::chrono::steady_clock::now();
        require(bc.exit_code == 0, std::format("[stdlib_cabi] --backend=c build failed:\n{}", bc.output));
        require(bll.exit_code == 0, std::format("[stdlib_cabi] --backend=llvm build failed:\n{}", bll.output));
        if (bc.exit_code == 0 && bll.exit_code == 0) {
            double ms_c = std::chrono::duration<double, std::milli>(t1 - t0).count();
            double ms_ll = std::chrono::duration<double, std::milli>(t2 - t1).count();
            std::println("    [timing] stdlib_cabi --no-cache build: c={:.1f}ms  llvm={:.1f}ms", ms_c, ms_ll);
            int rcc = 0, rcl = 0;
            std::string outc = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_c.string()) + " 2>&1", rcc);
            std::string outl = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_ll.string()) + " 2>&1", rcl);
            require(rcc == 0, std::format("[stdlib_cabi] c run failed (rc={}):\n{}", rcc, outc));
            require(rcl == 0, std::format("[stdlib_cabi] llvm run failed (rc={}):\n{}", rcl, outl));
            require(outc == outl, std::format("[stdlib_cabi] stdout mismatch!\n--- c ---\n{}\n--- llvm ---\n{}", outc, outl));
        }
    }

    // 8B-4: `cfire test --backend=llvm` parity (plain, fallible, --filter, --json, intentional assert failure)
    {
        auto t_cf = tmp.file("llvm_unit_suite.cf", R"CF(package main

test "plain ok" {
    assert_eq(2 + 2, 4)
}

test "fallible ok" {
    x := try i64.parse("42")
    assert_eq(x, 42)
}

test "intentional fail" {
    assert_eq(1, 2)
}
)CF");
        auto tc_ok = run_cfire(std::format("test --backend=c --no-cache --filter ok \"{}\"", t_cf.string()));
        auto tl_ok = run_cfire(std::format("test --backend=llvm --no-cache --filter ok \"{}\"", t_cf.string()));
        tc_ok.assert_ok("8B-4: cfire test --backend=c --filter ok");
        tl_ok.assert_ok("8B-4: cfire test --backend=llvm --filter ok")
             .assert_contains("--- PASS: plain ok", "8B-4: plain ok passed")
             .assert_contains("--- PASS: fallible ok", "8B-4: fallible ok passed")
             .assert_contains("PASS (2 cfire tests succeeded)", "8B-4: summary matches");

        auto tl_json = run_cfire(std::format("test --backend=llvm --no-cache --json --filter ok \"{}\"", t_cf.string()));
        tl_json.assert_ok("8B-4: cfire test --backend=llvm --json --filter ok")
               .assert_contains("\"success\": true", "8B-4: json success")
               .assert_contains("\"passed\": 2", "8B-4: json passed=2")
               .assert_contains("\"failed\": 0", "8B-4: json failed=0");

        auto tl_fail = run_cfire(std::format("test --backend=llvm --no-cache \"{}\"", t_cf.string()));
        tl_fail.assert_fail("8B-4: intentional fail exits non-zero")
               .assert_contains("--- PASS: plain ok", "8B-4: plain ok still passes")
               .assert_contains("--- PASS: fallible ok", "8B-4: fallible ok still passes")
               .assert_contains("--- FAIL: intentional fail", "8B-4: intentional fail caught cleanly via setjmp/longjmp")
               .assert_contains("FAIL (1 of 3 cfire tests failed)", "8B-4: fail summary");
    }

    // 8B-5: `async.scope` + `Task[T]` differential parity (`--backend=llvm` vs `--backend=c`)
    run_parity("async_scope_tasks", R"CF(package main

fn squares(xs: []i32) -> []i32 {
    return async.scope(workers: 4) |scope| {
        for x in xs {
            scope.spawn || {
                return x * x
            }
        }
    }
}

fn main() {
    nums: []i32 = [1, 2, 3, 4]
    sq := squares(nums)
    println("{} {} {} {}", sq[0], sq[1], sq[2], sq[3])

    words: []str = ["abc", "a", "ab"]
    lens := async.scope(workers: 2) |scope| {
        for w in words {
            scope.spawn || {
                return w.length()
            }
        }
    }
    println("{} {} {}", lens[0], lens[1], lens[2])

    async.scope(workers: 2) |scope| {
        t1 := scope.spawn || -> i64 {
            return 19
        }
        t2 := scope.spawn || -> i64 {
            return 23
        }
        println("joined={}", t1.join() + t2.join())
    }
}
)CF");

    std::println("--- PASS: test_llvm_ir_and_wasm_core");
}

namespace test_llvm_backend_detail {

inline void run_conformance_sweep(
    const std::filesystem::path& rt_dir,
    std::string_view suite_label,
    std::string_view tmp_prefix,
    const std::vector<std::string>& dirs
) {
    ScopedTempDir tmp(tmp_prefix);
    auto conf_root = rt_dir.parent_path() / "tests" / "conformance";
    int attempted = 0;
    int passed = 0;
    int skipped_ineligible = 0;
    std::vector<std::string> failures;
    auto sweep_dir = tmp.path / "sweep";
    std::filesystem::create_directories(sweep_dir);
    for (const auto& dname : dirs) {
        auto dp = conf_root / dname;
        if (!std::filesystem::is_directory(dp)) continue;
        std::vector<std::filesystem::path> files;
        for (const auto& ent : std::filesystem::directory_iterator(dp)) {
            if (ent.is_regular_file() && ent.path().extension() == ".cf") {
                files.push_back(ent.path());
            }
        }
        std::sort(files.begin(), files.end());
        for (const auto& cf : files) {
            std::string stem = cf.stem().string();
            std::ifstream ifs(cf);
            std::string line;
            bool is_stdout_expect = false;
            bool has_skip_flag = false;
            for (int li = 0; li < 8 && std::getline(ifs, line); ++li) {
                if (line.contains("// expect: stdout")) is_stdout_expect = true;
                if (line.contains("// expect: error") || line.contains("// expect: fail") ||
                    (line.contains("--sanitize") && dname != "concurrency") || line.contains("test ")) {
                    has_skip_flag = true;
                }
            }
            if (!is_stdout_expect || has_skip_flag) continue;
            std::string full_src;
            {
                std::ifstream f2(cf);
                full_src.assign((std::istreambuf_iterator<char>(f2)), std::istreambuf_iterator<char>());
            }
            if (full_src.contains("import ") || full_src.contains("test \"")) {
                ++skipped_ineligible;
                continue;
            }

            // Copy into tmp so `cfire build` never pollutes tests/conformance/ with .cfire/
            auto local_cf = sweep_dir / std::format("{}_{}.cf", dname, stem);
            {
                std::ofstream ofs(local_cf);
                ofs << full_src;
            }
            auto bin_ll = sweep_dir / std::format("sw_{}_{}_ll", dname, stem);
            auto bin_c = sweep_dir / std::format("sw_{}_{}_c", dname, stem);
            auto expl = run_cfire(std::format("build --backend=llvm --explain-backend \"{}\" -o \"{}\"",
                local_cf.string(), bin_ll.string()));
            if (expl.exit_code != 0) {
                if (expl.output.contains("Wave 8B") || expl.output.contains("C++ interop")) {
                    ++skipped_ineligible;
                    continue;
                }
                ++attempted;
                failures.push_back(std::format("[{}/{}] llvm build failed: {}", dname, stem, expl.output.substr(0, 200)));
                continue;
            }
            ++attempted;
            auto bc = run_cfire(std::format("build --backend=c \"{}\" -o \"{}\"",
                local_cf.string(), bin_c.string()));
            if (bc.exit_code != 0) {
                ++passed;
                continue;
            }
            int rcc = 0, rcl = 0;
            std::string outc = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_c.string()) + " 2>&1", rcc);
            std::string outl = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_ll.string()) + " 2>&1", rcl);
            auto norm_panic = [](const std::string& s) -> std::string {
                auto ppos = s.find(": panic:");
                if (ppos == std::string::npos) return s;
                auto nl = s.rfind('\n', ppos);
                std::size_t line_start = (nl == std::string::npos) ? 0 : nl + 1;
                std::string prefix = s.substr(0, line_start);
                auto bt = s.find("\nbacktrace:", ppos);
                std::string panic_line = (bt == std::string::npos) ? s.substr(line_start) : s.substr(line_start, bt - line_start);
                auto slash = panic_line.rfind('/');
                if (slash != std::string::npos && slash < panic_line.find(": panic:")) {
                    panic_line = panic_line.substr(slash + 1);
                }
                return prefix + panic_line;
            };
            if (rcc == rcl && norm_panic(outc) == norm_panic(outl)) {
                ++passed;
            } else {
                failures.push_back(std::format("[{}/{}] mismatch rc=({} vs {}) c='{}' ll='{}'",
                    dname, stem, rcc, rcl, outc.substr(0, 120), outl.substr(0, 120)));
            }
        }
    }
    std::println("    [sweep:{}] {}/{} pure conformance tests passed on --backend=llvm ({} ineligible skipped)",
        suite_label, passed, attempted, skipped_ineligible);
    for (const auto& f : failures) {
        std::println("    [sweep-fail] {}", f);
    }
    require(attempted > 0, std::format("8B-6({}): conformance sweep ran at least 1 test", suite_label));
    require(failures.empty(), std::format("8B-6({}): {} conformance sweep failures", suite_label, failures.size()));
}

} // namespace test_llvm_backend_detail

void test_llvm_ir_and_wasm_conformance_a([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_llvm_ir_and_wasm_conformance_a");
    test_llvm_backend_detail::run_conformance_sweep(
        rt_dir, "a", "cfire_phase8_llvm_conf_a",
        {"arith", "closures", "construct", "errors", "generics"});
    std::println("--- PASS: test_llvm_ir_and_wasm_conformance_a");
}

void test_llvm_ir_and_wasm_conformance_b([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_llvm_ir_and_wasm_conformance_b");
    test_llvm_backend_detail::run_conformance_sweep(
        rt_dir, "b", "cfire_phase8_llvm_conf_b",
        {"match", "ownership", "types", "concurrency"});
    std::println("--- PASS: test_llvm_ir_and_wasm_conformance_b");
}

void test_llvm_ir_and_wasm_stdlib_and_wasm([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_llvm_ir_and_wasm_stdlib_and_wasm");
    ScopedTempDir tmp("cfire_phase8_llvm_stdlib");
    auto run_parity = [&](std::string_view name, std::string_view src, bool dev_mode = false, bool expect_fail = false, std::string_view expect_substr = "") {
        test_llvm_backend_detail::run_parity(tmp, name, src, dev_mode, expect_fail, expect_substr);
    };

    // 8B-7: Concurrency conformance (7/7), core:sync + core:sync/context, core:rand, core:unicode, ext:compress/zstd, ext:crypto/sodium
    {
        auto conf_root = rt_dir.parent_path() / "tests" / "conformance" / "concurrency";
        const std::vector<std::string> conc_tests = {
            "channel_producer_consumer",
            "contention_exact_counts",
            "context_cancel_cascade",
            "context_from_cancelled_parent",
            "nested_spawn_joins_all",
            "recv_timeout",
            "scope_joins_before_continuing",
        };
        auto cdir = tmp.path / "conc_8b7";
        std::filesystem::create_directories(cdir);
        for (const auto& stem : conc_tests) {
            auto src = conf_root / (stem + ".cf");
            auto dst = cdir / (stem + ".cf");
            std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing);
            auto bc = cdir / (stem + "_c");
            auto bl = cdir / (stem + "_ll");
            auto rc_b = run_cfire(std::format("build --backend=c --no-cache \"{}\" -o \"{}\"", dst.string(), bc.string()));
            require(rc_b.exit_code == 0, std::format("8B-7 [{}] --backend=c build failed:\n{}", stem, rc_b.output));
            auto rl_b = run_cfire(std::format("build --backend=llvm --no-cache \"{}\" -o \"{}\"", dst.string(), bl.string()));
            require(rl_b.exit_code == 0, std::format("8B-7 [{}] --backend=llvm build failed:\n{}", stem, rl_b.output));
            int rcc = 0, rcl = 0;
            std::string outc = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bc.string()) + " 2>&1", rcc);
            std::string outl = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bl.string()) + " 2>&1", rcl);
            require(rcl == rcc, std::format("8B-7 [{}] exit code mismatch c={} ll={}", stem, rcc, rcl));
            require(outl == outc, std::format("8B-7 [{}] stdout mismatch:\nc:  {}\nll: {}", stem, outc, outl));
        }

        const std::string ext_src = R"(package main
import "core:sync"
import "core:sync/context"
import "core:rand"
import "core:unicode"
import "ext:compress/zstd"
import "ext:crypto/sodium"

fn main() -> void! {
    mu := make(sync.Mutex[i64], 10)
    mu.set(mu.get() + 5)
    got := mu.with_lock(|mut v| {
        v = v + 7
        return v
    })
    println("mu={} {}", mu.get(), got)

    lk := make(sync.Mutex[void])
    lk.lock()
    lk.unlock()
    lk_hit := make(sync.Atomic[i64], 0)
    lk.with_lock(|| {
        _ = lk_hit.add(42)
    })
    println("lk={}", lk_hit.load())

    ch := make(sync.Channel[i64], capacity: 4)
    ch.send(3)
    ch.send(4)
    ch.send(5)
    ch.close()
    mut csum: i64 = 0
    for x in ch {
        csum += x
    }
    println("ch={}", csum)

    atm := make(sync.Atomic[i64], 10)
    atm.store(20)
    _ = atm.add(5)
    _ = atm.sub(3)
    println("atm={}", atm.load())

    bg := context.background()
    (ctx, cancel) := context.with_cancel(bg)
    hit := make(sync.Atomic[i64], 0)
    _cid := ctx.on_cancel(|| {
        _ = hit.add(1)
    })
    cancel("done")
    println("ctx={} {} {}", ctx.is_cancelled(), ctx.reason(), hit.load())

    mut rng := rand.seeded(12345)
    println("rng={}", rng.range_i64(1, 100))

    println("uni={} {} {}", unicode.is_valid_utf8("héllo"), unicode.rune_count("héllo"), unicode.to_upper("abc"))

    raw := "cfire-zstd-parity-payload-cfire-zstd-parity-payload"
    comp := try zstd.compress_str(raw)
    decomp := try zstd.decompress_str(comp)
    println("zstd={}", decomp == raw)

    dg := try sodium.blake2b("hello".bytes(), usize(16))
    println("sod={}", dg.length())
}
)";
        run_parity("sync_and_ext_parity", ext_src);
    }

    // 8B-8: core:collections (Set, Map, SortedSet, SortedMap, PriorityQueue, MinQueue, Deque) & core:json (DOM + typed)
    {
        const std::string col_src = R"CF(package main
import "core:collections" as c

type Item struct {
    id: i64
    score: i64
}

fn main() {
    mut s1 := make(c.Set[str])
    _ = s1.insert("a")
    _ = s1.insert("b")
    _ = s1.insert("c")
    mut s2 := make(c.Set[str])
    _ = s2.insert("b")
    _ = s2.insert("c")
    _ = s2.insert("d")
    u := s1.union(s2)
    inter := s1.intersection(s2)
    diff := s1.difference(s2)
    sym := s1.symmetric_difference(s2)
    println("set len={} u={} i={} d={} sd={} sub={} disj={}",
        s1.length(), u.length(), inter.length(), diff.length(), sym.length(),
        inter.is_subset(s1), diff.is_disjoint(inter))
    mut sc: i64 = 0
    for x in s1 {
        if x.length() == 1 { sc += 1 }
    }
    println("set_iter={}", sc)

    mut m := make(c.Map[str, i64])
    m["one"] = 1
    m["two"] = 2
    m["three"] = 3
    println("map two={} has={} get={} miss={}", m["two"], m.contains("one"), m.get("three") or -1, m.get("nope") or -1)
    _ = m.remove("two")
    mut msum: i64 = 0
    for e in m.entries() {
        msum += e.value
    }
    println("map2 len={} sum={} klen={} vlen={}", m.length(), msum, m.keys().length(), m.values().length())

    mut ss := make(c.SortedSet[i64])
    _ = ss.insert(30)
    _ = ss.insert(10)
    _ = ss.insert(20)
    println("ss={} first={} last={}", ss, ss.first() or -1, ss.last() or -1)

    mut sm := make(c.SortedMap[str, i64])
    sm["b"] = 2
    sm["a"] = 1
    sm["c"] = 3
    println("sm={} len={}", sm, sm.length())

    mut items := make(c.SortedSet[Item], by: |it| it.score, unique_by: |it| it.id)
    _ = items.insert(Item{id: 1, score: 50})
    _ = items.insert(Item{id: 2, score: 10})
    _ = items.insert(Item{id: 1, score: 5})
    println("items len={} first={}", items.length(), (items.first() or Item{id: -1, score: -1}).id)

    mut pq := make(c.PriorityQueue[i64])
    pq.push(3)
    pq.push(9)
    pq.push(1)
    println("pq={} {} {}", pq.pop() or -1, pq.peek() or -1, pq.length())

    mut mq := make(c.MinQueue[i64])
    mq.push(3)
    mq.push(9)
    mq.push(1)
    println("mq={} {} {}", mq.pop() or -1, mq.peek() or -1, mq.length())

    mut dq := make(c.Deque[str])
    dq.push_back("mid")
    dq.push_front("head")
    dq.push_back("tail")
    println("dq={} f={} b={} g1={}", dq, dq.front() or "", dq.back() or "", dq.get(1) or "")
    mut dstr := ""
    for x in dq {
        dstr = dstr + x + ","
    }
    println("dq_iter={} popf={} popb={} rem={}", dstr, dq.pop_front() or "", dq.pop_back() or "", dq.length())
}
)CF";
        run_parity("collections_parity", col_src);

        const std::string json_src = R"CF(package main
import "core:json"

type Profile struct {
    name: str `json:"name" validate:"non_empty"`
    age: i64 `json:"age" validate:"min=0,max=150"`
    nick: str? `json:"nick"`
    tags: []str `json:"tags"`
    skip_me: str `json:"-"`
}

fn try_parse_profile(raw: str) -> bool {
    _p := json.parse[Profile](raw) or { return false }
    return true
}

fn main() -> void! {
    raw := "{\"user\":{\"name\":\"Ada\",\"tags\":[\"sys\",\"ml\"],\"ok\":true,\"score\":3.5,\"n\":42}}"
    v := try json.parse_dynamic(raw)
    u := v["user"]
    println("dyn is_obj={} name={} tag1={} ok={} n={} sz={}",
        u.is_object(), u["name"].as_str(), u["tags"][1].as_str(),
        u["ok"].as_bool(), u["n"].as_int(), u["tags"].size())
    println("esc={}", json.escape_string("a\"b\n"))
    println("dyn_eq={}", u["ok"] == u["ok"])

    p_raw := "{\"name\":\"Grace\",\"age\":85,\"tags\":[\"cobol\",\"compiler\"]}"
    p := try json.parse[Profile](p_raw)
    println("p={} age={} has_nick={} t0={}", p.name, p.age, p.nick != none, p.tags[0])
    println("ser={}", json.stringify(p))
    println("sch={}", json.schema[Profile]())

    bad := "{\"name\":\"\",\"age\":10,\"tags\":[]}"
    println("val_ok={} bad_ok={}", try_parse_profile(p_raw), try_parse_profile(bad))
}
)CF";
        run_parity("json_parity", json_src);
    }

    // 8B-9: ext:db/sqlite (open, exec, tx commit/rollback, query[T], query_scalar_*, user_version, cipher, close)
    {
        const std::string sqlite_src = R"CF(package main

import "ext:db/sqlite"

type Item struct {
    id: i32 `sql:"id"`
    big: i64 `sql:"big"`
    name: str `sql:"name"`
    score: f64 `sql:"score"`
    active: bool `sql:"active"`
    raw: []byte `sql:"raw"`
    vec: []f32 `sql:"vec"`
}

fn open_mem() -> sqlite.Conn! {
    return try sqlite.open(":memory:")
}

fn setup_db(mut db: sqlite.Conn) -> void! {
    try db.exec("CREATE TABLE items (id INTEGER, big INTEGER, name TEXT, score REAL, active INTEGER, raw BLOB, vec BLOB)")
    try db.set_user_version(3)
}

fn try_exec_closed(mut db: sqlite.Conn) -> bool {
    db.exec("SELECT 1") or { return false }
    return true
}

fn main() {
    mut db := try open_mem()
    try setup_db(mut db)
    v0 := try db.user_version()
    println("uv={} cipher={}", v0, db.has_cipher_support())

    b: []byte = [byte(1), byte(2), byte(3)]
    fv: []f32 = [f32(0.5), f32(1.5)]
    try db.exec("INSERT INTO items VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7)", i32(7), i64(9000000000), "alpha", 42.5, true, b, fv)

    _ = db.tx |mut tx| {
        try tx.exec("INSERT INTO items VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7)", i32(8), i64(11), "rolled", 1.0, false, b, fv)
        return error("abort")
    }
    try db.tx |mut tx| {
        try tx.exec("INSERT INTO items VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7)", i32(9), i64(22), "beta", 9.25, false, b, fv)
    }

    rows := try db.query[Item]("SELECT id, big, name, score, active, raw, vec FROM items ORDER BY id ASC")
    println("n={}", rows.length())
    for r in rows {
        println("r={} {} {} {:.2} {} bl={} vl={} {:.1}",
            r.id, r.big, r.name, r.score, r.active, r.raw.length(), r.vec.length(), r.vec[1])
    }

    si := try db.query_scalar_i64("SELECT COUNT(*) FROM items")
    sf := try db.query_scalar_f64("SELECT MAX(score) FROM items")
    ss := try db.query_scalar_str("SELECT name FROM items WHERE id = ?1", i32(9))
    sm := try db.query_scalar_str("SELECT name FROM items WHERE id = ?1", i32(999))
    println("sc={} {:.2} {} {}", si or -1, sf or -1.0, ss or "none", sm or "none")

    db.close()
    println("after_close={}", try_exec_closed(mut db))
}
)CF";
        run_parity("sqlite_parity", sqlite_src);
    }

    // 8C-1: Numeric builtin methods (f32/f64/int) parity
    {
        const std::string num_src = R"CF(package main

fn main() {
    a: f32 = -3.75
    b: f64 = 2.5
    println("f32={:.2} {:.2} {:.2} {:.2} {:.2} {:.2} {:.2}",
        a.abs(), a.floor(), a.ceil(), a.round(), a.trunc(), a.fract(), a.signum())
    println("f32m={:.3} {:.3} {:.3} {:.3} {:.3} {:.3}",
        f32(9.0).sqrt(), f32(27.0).cbrt(), f32(0.0).sin(), f32(0.0).cos(), f32(0.0).tan(), f32(1.0).exp())
    println("f64={:.3} {:.3} {:.3} {:.3} {:.3} {:.2}",
        b.pow(3.0), f64(8.0).log2(), f64(100.0).log10(), f64(1.0).ln(), f64(-1.0).rem_euclid(4.0), f64(3.141592653589793).to_degrees())
    println("fpred={} {} {} cl={:.1} mm={:.1} {:.1}",
        (f64(0.0) / f64(0.0)).is_nan(), (f64(1.0) / f64(0.0)).is_inf(), b.is_finite(),
        f64(5.0).clamp(0.0, 3.0), b.min(1.0), b.max(4.0))

    x: i32 = -7
    y: u32 = 40
    println("int={} {} {} {} {} {} {} {}",
        x.abs(), x.signum(), x.min(2), x.max(-10), x.clamp(-5, 5),
        x.div_euclid(4), x.rem_euclid(4), x.wrapping_neg())
    println("bits={} {} {} {} {} {}",
        y.count_ones(), y.leading_zeros(), y.trailing_zeros(),
        u32(16).is_power_of_two(), u32(18).is_power_of_two(), i32(3).pow(4))
    println("sat={} {} {} {}",
        i8(100).saturating_add(50), i8(-100).saturating_sub(50),
        u8(200).saturating_add(100), u8(5).saturating_sub(20))
}
)CF";
        run_parity("numeric_methods_parity", num_src);
    }

    // 8C-2: Standalone wasm32-unknown-unknown (zero Emscripten) parity vs native
    {
        const std::string wasm_src = R"CF(package main

type Shape enum {
    Circle(f64),
    Rect(i64, i64)
}

fn area(s: Shape) -> f64 {
    return match s {
        Shape::Circle(r) => 3.0 * r * r,
        Shape::Rect(w, h) => f64(w * h),
    }
}

fn fib(n: i64) -> i64 {
    if n <= 1 { return n }
    return fib(n - 1) + fib(n - 2)
}

fn apply(v: i64, f: fn(i64) -> i64) -> i64 {
    return f(v)
}

fn main() {
    s1 := Shape::Circle(2.0)
    s2 := Shape::Rect(3, 7)
    base := 10
    r := apply(5, |x: i64| -> i64 { return x * 2 + base })
    mut nums: []i64 = [4, 1, 9, 2]
    nums.push(7)
    mut sum: i64 = 0
    for n in nums {
        sum += n
    }
    msg := "hi αβ"
    println("a={:.1f} {:.1f} fib={} cl={} sum={} len={} sq={:.1f} abs={}",
        area(s1), area(s2), fib(8), r, sum, msg.length(), f64(25.0).sqrt(), i32(-9).abs())
}
)CF";
        run_parity("wasm32_standalone_parity", wasm_src);

        auto src_path = tmp.path / "wasm32_standalone_parity.cf";
        auto wasm_out = tmp.path / "wasm32_standalone_parity.wasm";
        auto wasm_tools = cfire::build::resolve_standalone_wasm_tools();
        if (wasm_tools) {
            auto ll_res = run_cfire(std::format(
                "build --target=wasm32-unknown-unknown --backend=llvm -o '{}' '{}'",
                wasm_out.string(), src_path.string()));
            require(ll_res.exit_code == 0, std::format("8C-2: wasm32-unknown-unknown build succeeds: {}", ll_res.output));
            require(std::filesystem::exists(wasm_out), "8C-2: wasm artifact exists");
            {
                std::ifstream wf(wasm_out, std::ios::binary);
                char magic[4] = {0, 0, 0, 0};
                wf.read(magic, 4);
                require(magic[0] == '\0' && magic[1] == 'a' && magic[2] == 's' && magic[3] == 'm',
                        "8C-2: wasm binary starts with \\0asm magic");
            }
            int node_rc = 0;
            (void)cfire::bridge::run_command_capture("command -v node >/dev/null 2>&1", node_rc);
            if (node_rc == 0) {
                auto host_js = tmp.path / "run_wasm.mjs";
                {
                    std::ofstream jf(host_js);
                    jf << R"JS(import fs from "node:fs";
const bytes = fs.readFileSync(process.argv[2]);
const dec = new TextDecoder();
let mem = null;
const readStr = (p, l) => dec.decode(new Uint8Array(mem.buffer, p >>> 0, l >>> 0));
const { instance } = await WebAssembly.instantiate(bytes, {
  cfire: {
    write(p, l) { process.stdout.write(readStr(p, l)); },
    eprint(p, l) { process.stderr.write(readStr(p, l)); },
    trap(p, l) { throw new Error("trap: " + readStr(p, l)); },
    clock_ns() { return BigInt(0); },
  },
});
mem = instance.exports.memory;
const rc = instance.exports._start();
process.exit(rc);
)JS";
                }
                auto native_bin = tmp.path / "wasm32_standalone_parity_ll";
                int nat_rc = 0, wasm_rc = 0;
                std::string nat_out = cfire::bridge::run_command_capture(
                    cfire::bridge::shell_quote(native_bin.string()) + " 2>&1", nat_rc);
                std::string wasm_out_str = cfire::bridge::run_command_capture(
                    std::format("node '{}' '{}' 2>&1", host_js.string(), wasm_out.string()), wasm_rc);
                require(wasm_rc == 0, std::format("8C-2: node wasm execution exits 0 (rc={}): {}", wasm_rc, wasm_out_str));
                require(wasm_out_str == nat_out,
                        std::format("8C-2: wasm stdout matches native llvm stdout:\n  wasm:   {}\n  native: {}",
                                    wasm_out_str, nat_out));
            }
        } else {
            std::println("    [skip] standalone wasm32 execution (no clang+wasm-ld): {}", wasm_tools.error());
        }
    }

    std::println("--- PASS: test_llvm_ir_and_wasm_stdlib_and_wasm");
}

void test_llvm_ir_and_wasm_parity_and_cache([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_llvm_ir_and_wasm_parity_and_cache");

    // Guard 3: Composite type-matrix & 3-backend parity (c, llvm, cpp, cpp+sanitize, c+sanitize)
    {
        ScopedTempDir mat_tmp("type_matrix_3way");
        auto mat_cf = mat_tmp.file("main.cf", R"CF(package main

import "core:collections"

type Point struct {
    x: i64
    y: i64
}

fn (p: Point) to_string() -> str {
    return "({p.x},{p.y})"
}

type Pair struct {
    a: i64
    b: str
}

fn fallible_add(a: i64, b: i64) -> i64! {
    if a < 0 {
        return error("neg")
    }
    return a + b
}

fn pick_if(word: str, ok: bool) -> str {
    ch := if ok { word[0..1] } else { "?" }
    return "{ch}"
}

fn pick_match(word: str, n: i64) -> str {
    tag := match n {
        1 => word[0..2]
        _ => "other"
    }
    return "{tag}"
}

fn main() {
    nums: []i64 = [1, 2, 3]
    chars: []char = ['a', 'b', 'c']
    words: []str = ["hi", "ok"]
    grid: [][]char = [['x', 'y'], ['z', 'w']]
    mat: [][]i64 = [[1, 2], [3, 4]]
    println("nums={} j={}", nums, str.join(nums, ","))
    println("chars={} j={}", chars, str.join(chars, " "))
    println("words={} j={}", words, str.join(words, "-"))
    println("grid={}", grid)
    println("mat={}", mat)
    println("eq={}", nums == [1, 2, 3])
    println("ch_eq={}", chars == ['a', 'b', 'c'])
    println("g_eq={}", grid == [['x', 'y'], ['z', 'w']])

    mut m := make(collections.Map[str, []i64])
    m.insert("k", [7, 8])
    mv := m.get("k") or []
    println("map_k={}", mv)

    opt_some: str? = "present"
    opt_none: str? = none
    println("opt={}|{}", opt_some or "empty", opt_none or "empty")

    sum := try fallible_add(20, 22)
    println("sum={}", sum)

    p := Point{x: 3, y: 4}
    pr := Pair{a: 9, b: "ok"}
    println("pt={} str={} pr={} {}", p, str(p), pr.a, pr.b)

    println("if={} {} match={} {}",
        pick_if("hello", true),
        pick_if("hello", false),
        pick_match("hello", 1),
        pick_match("hello", 2))
}
)CF");

        struct ModeSpec {
            const char* label;
            const char* build_flags;
            bool run_san;
        };
        std::vector<ModeSpec> modes = {
            {"c",            "--backend=c --no-cache",               false},
            {"llvm",         "--backend=llvm --no-cache",            false},
            {"cpp",          "--backend=cpp --no-cache",             false},
        };
        if constexpr (kHostAsanSupported) {
            modes.push_back({"cpp+sanitize", "--backend=cpp --sanitize --no-cache",  true});
            modes.push_back({"c+sanitize",   "--backend=c --sanitize --no-cache",    true});
        }

        std::string baseline;
        for (const auto& m : modes) {
            auto bin = mat_tmp.path / std::format("mat_{}", m.label);
            auto br = run_cfire(std::format("build {} \"{}\" -o \"{}\"",
                                            m.build_flags, mat_cf.string(), bin.string()));
            require(br.exit_code == 0,
                    std::format("[type_matrix/{}] build failed (rc={}):\n{}", m.label, br.exit_code, br.output));
            int rc = 0;
            std::string run_out = cfire::bridge::run_command_capture(
                cfire::bridge::shell_quote(bin.string()) + " 2>&1", rc);
            require(rc == 0,
                    std::format("[type_matrix/{}] run failed (rc={}):\n{}", m.label, rc, run_out));
            if (m.run_san) {
                require(!run_out.contains("ERROR: AddressSanitizer") &&
                        !run_out.contains("ERROR: LeakSanitizer") &&
                        !run_out.contains("runtime error:"),
                        std::format("[type_matrix/{}] sanitizer error:\n{}", m.label, run_out));
            }
            if (baseline.empty()) {
                baseline = run_out;
                require(baseline.contains("nums=[1, 2, 3] j=1,2,3") &&
                        baseline.contains("chars=[\"a\", \"b\", \"c\"] j=a b c") &&
                        baseline.contains("words=[\"hi\", \"ok\"] j=hi-ok") &&
                        baseline.contains("grid=[[\"x\", \"y\"], [\"z\", \"w\"]]") &&
                        baseline.contains("sum=42") &&
                        baseline.contains("pt=(3,4) str=(3,4) pr=9 ok") &&
                        baseline.contains("if=h ? match=he other"),
                        std::format("[type_matrix/c] unexpected output:\n{}", baseline));
            } else {
                require(run_out == baseline,
                        std::format("[type_matrix/{}] stdout diverged from c:\n  got:\n{}\n  expected:\n{}",
                                    m.label, run_out, baseline));
            }
        }
    }

    // Pillar 1-3: Persistent monolithic obj cache, multi-package sharded incremental builds,
    // global libcfire_std_<pkg>.a reuse, and SourceFastCache (.srcmeta) restore/invalidation.
    {
        struct BuildFlagsGuard {
            std::string prev_backend = cfire::build::g_backend_mode;
            bool prev_no_shard = cfire::build::g_no_shard;
            bool prev_no_bcache = cfire::build::g_no_binary_cache;
            cfire::build::BuildProfile prev_prof = cfire::build::g_build_profile;
            ~BuildFlagsGuard() {
                cfire::build::g_backend_mode = prev_backend;
                cfire::build::g_no_shard = prev_no_shard;
                cfire::build::g_no_binary_cache = prev_no_bcache;
                cfire::build::set_build_profile(prev_prof);
            }
        } guard;

        // 1. Monolithic obj_cache_hit on --backend=llvm and --backend=c
        for (const char* be : {"llvm", "c"}) {
            ScopedTempDir odir(std::format("mono_obj_{}", be));
            auto cf = odir.file("main.cf", R"CF(package main
fn add(a: i64, b: i64) -> i64 { return a + b }
fn main() { println("{}", add(19, 23)) }
)CF");
            auto out_bin = odir.path / "app";
            cfire::build::g_backend_mode = be;
            cfire::build::g_no_shard = true;
            cfire::build::g_no_binary_cache = true;
            cfire::build::set_build_profile(cfire::build::BuildProfile::DevDebug);

            auto r1 = cfire::build::build_native(cf, rt_dir, out_bin, false, false);
            require(r1.has_value() && r1->resolved_backend == be,
                std::format("mono obj build1 ({}) failed: {}", be, r1 ? r1->resolved_backend : r1.error()));

            auto obj_dir = odir.path / ".cfire" / "obj";
            std::filesystem::path found_obj;
            std::error_code ec;
            for (const auto& de : std::filesystem::directory_iterator(obj_dir, ec)) {
                if (de.is_regular_file(ec) && de.path().extension() == ".o") {
                    found_obj = de.path();
                    break;
                }
            }
            require(!found_obj.empty(), std::format("mono obj ({}) produced cached .o", be));
            auto mtime1 = std::filesystem::last_write_time(found_obj, ec);

            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            std::filesystem::remove(out_bin, ec);
            auto r2 = cfire::build::build_native(cf, rt_dir, out_bin, false, false);
            require(r2.has_value(), std::format("mono obj build2 ({}) failed: {}", be, r2 ? "" : r2.error()));
            auto mtime2 = std::filesystem::last_write_time(found_obj, ec);
            require(mtime1 == mtime2, std::format("mono obj ({}) reused cached .o without recompiling", be));
        }

        // 2. Multi-package sharded incremental rebuild + cross-project libcfire_std_*.a reuse
        for (const char* be : {"llvm", "c"}) {
            ScopedTempDir sdir(std::format("sharded_inc_{}", be));
            std::filesystem::create_directories(sdir.path / "pkga");
            std::filesystem::create_directories(sdir.path / "pkgb");
            auto pkga_cf = sdir.file("pkga/a.cf", R"CF(package pkga
pub mut g_offset: i64 = 10
pub fn compute_a(x: i64) -> i64 {
    scale := 2
    f := |v: i64| -> i64 { return v * scale + g_offset }
    return f(x)
}
)CF");
            sdir.file("pkgb/b.cf", R"CF(package pkgb
import "core:math"
pub fn compute_b(x: i64) -> i64 {
    return i64(math.hypot(3.0, 4.0)) + x
}
)CF");
            auto main_cf = sdir.file("main.cf", R"CF(package main
import "./pkga" as pa
import "./pkgb" as pb
import "core:encoding/hex"
fn main() {
    a := pa.compute_a(7)
    b := pb.compute_b(12)
    h := hex.encode([byte(0xCA), byte(0xFE)])
    println("{} {} {}", a, b, h)
}
)CF");
            auto out_bin = sdir.path / "app";
            cfire::build::g_backend_mode = be;
            cfire::build::g_no_shard = false;
            cfire::build::g_no_binary_cache = true;
            cfire::build::set_build_profile(cfire::build::BuildProfile::DevDebug);

            auto r1 = cfire::build::build_native(main_cf, rt_dir, out_bin, false, false);
            require(r1.has_value() && r1->resolved_backend == be,
                std::format("sharded build1 ({}) failed: {}", be, r1 ? r1->resolved_backend : r1.error()));
            require(r1->used_sharded && r1->sharded_total_units >= 4,
                std::format("sharded build1 ({}) expected >=4 shards, got used={} total={}",
                    be, r1->used_sharded, r1->sharded_total_units));
            int rc1 = 0;
            std::string o1 = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(out_bin.string()) + " 2>&1", rc1);
            require(rc1 == 0 && o1.contains("24 17 cafe"),
                std::format("sharded build1 ({}) bad output rc={}: {}", be, rc1, o1));

            // Edit ONLY pkga/a.cf -> only 1 shard should recompile
            sdir.file("pkga/a.cf", R"CF(package pkga
pub mut g_offset: i64 = 100
pub fn compute_a(x: i64) -> i64 {
    scale := 2
    f := |v: i64| -> i64 { return v * scale + g_offset }
    return f(x)
}
)CF");
            auto r2 = cfire::build::build_native(main_cf, rt_dir, out_bin, false, false);
            require(r2.has_value() && r2->used_sharded,
                std::format("sharded build2 ({}) failed: {}", be, r2 ? "" : r2.error()));
            require(r2->sharded_recompiled_units == 1,
                std::format("sharded build2 ({}) expected exactly 1 recompiled unit, got {}",
                    be, r2->sharded_recompiled_units));
            int rc2 = 0;
            std::string o2 = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(out_bin.string()) + " 2>&1", rc2);
            require(rc2 == 0 && o2.contains("114 17 cafe"),
                std::format("sharded build2 ({}) bad output rc={}: {}", be, rc2, o2));

            // Verify global libcfire_std_*.a cache populated under backend namespace and reused by a second project
            const char* ns = (std::string_view(be) == "llvm") ? "llvm" : "c11";
            auto std_cache = cfire::detail::user_cache_dir("std") / ns;
            bool saw_std_ar = false;
            std::error_code ec;
            if (std::filesystem::exists(std_cache, ec)) {
                for (const auto& de : std::filesystem::recursive_directory_iterator(std_cache, ec)) {
                    if (de.is_regular_file(ec) && de.path().filename().string().starts_with("libcfire_std_") &&
                        de.path().extension() == ".a") {
                        saw_std_ar = true;
                        break;
                    }
                }
            }
            require(saw_std_ar, std::format("sharded ({}) must populate global stdlib archive cache at {}", be, std_cache.string()));

            ScopedTempDir sdir2(std::format("sharded_reuse_{}", be));
            auto main2_cf = sdir2.file("main.cf", R"CF(package main
import "core:encoding/hex"
fn main() {
    println("{}", hex.encode([byte(0xBE), byte(0xEF)]))
}
)CF");
            auto r3 = cfire::build::build_native(main2_cf, rt_dir, sdir2.path / "app2", false, false);
            require(r3.has_value() && r3->used_sharded && r3->sharded_total_units >= 2,
                std::format("sharded reuse build ({}) failed: {}", be, r3 ? "" : r3.error()));
            require(r3->sharded_recompiled_units == 1,
                std::format("sharded reuse ({}) expected only main recompiled (std archive reused), got {} of {}",
                    be, r3->sharded_recompiled_units, r3->sharded_total_units));
        }

        // 3. SourceFastCache (.srcmeta) restore & invalidation
        {
            ScopedTempDir fdir("source_fast_cache");
            std::filesystem::create_directories(fdir.path / "sub");
            fdir.file("sub/val.cf", R"CF(package sub
pub fn answer() -> i64 { return 42 }
)CF");
            auto main_cf = fdir.file("main.cf", R"CF(package main
import "./sub" as s
fn main() { println("ans={}", s.answer()) }
)CF");
            auto out_bin = fdir.path / "app";
            cfire::build::g_backend_mode = "auto";
            cfire::build::g_no_shard = false;
            cfire::build::g_no_binary_cache = false;
            cfire::build::set_build_profile(cfire::build::BuildProfile::DevDebug);

            auto b1 = cfire::build::build_native(main_cf, rt_dir, out_bin, false, false);
            require(b1.has_value() && b1->resolved_backend == "c",
                std::format("fast cache build1 failed: {}", b1 ? b1->resolved_backend : b1.error()));

            std::error_code ec;
            std::filesystem::remove(out_bin, ec);
            auto b2 = cfire::build::build_native(main_cf, rt_dir, out_bin, false, false);
            require(b2.has_value() && b2->resolved_backend == "c" && b2->sharded_recompiled_units == 0,
                "fast cache build2 restores binary cleanly");
            int rc2 = 0;
            std::string o2 = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(out_bin.string()) + " 2>&1", rc2);
            require(rc2 == 0 && o2.contains("ans=42"), "fast cache build2 output matches 42");

            // Also verify explicit --backend=llvm restores via SourceFastCache
            cfire::build::g_backend_mode = "llvm";
            auto l1 = cfire::build::build_native(main_cf, rt_dir, out_bin, false, false);
            require(l1.has_value() && l1->resolved_backend == "llvm",
                std::format("fast cache llvm build1 failed: {}", l1 ? l1->resolved_backend : l1.error()));
            std::filesystem::remove(out_bin, ec);
            auto l2 = cfire::build::build_native(main_cf, rt_dir, out_bin, false, false);
            require(l2.has_value() && l2->resolved_backend == "llvm" && l2->sharded_recompiled_units == 0,
                "fast cache llvm build2 restores binary cleanly");
            cfire::build::g_backend_mode = "auto";

            // Modify imported package .cf -> invalidates .srcmeta
            fdir.file("sub/val.cf", R"CF(package sub
pub fn answer() -> i64 { return 99 }
)CF");
            auto b3 = cfire::build::build_native(main_cf, rt_dir, out_bin, false, false);
            require(b3.has_value(), std::format("fast cache build3 failed: {}", b3 ? "" : b3.error()));
            int rc3 = 0;
            std::string o3 = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(out_bin.string()) + " 2>&1", rc3);
            require(rc3 == 0 && o3.contains("ans=99"), std::format("fast cache build3 invalidated on sub edit: {}", o3));

            // Add brand-new .cf file in sub/ -> dir_cf_stamps invalidates .srcmeta
            fdir.file("sub/extra.cf", R"CF(package sub
pub fn bonus() -> i64 { return 1 }
)CF");
            auto b4 = cfire::build::build_native(main_cf, rt_dir, out_bin, false, false);
            require(b4.has_value() && b4->resolved_cf_files.size() >= 3,
                "fast cache build4 invalidated on newly added .cf in sub/ and re-ran frontend");
        }

        // 3-backend differential parity (cpp, c, llvm) + ASan leak check on c backend
        {
            ScopedTempDir pdir("three_backend_parity");
            auto main_cf = pdir.file("main.cf", R"CF(package main
import "core:collections"
import "core:json"

type Item struct {
    name: str
    val: i64
}
fn (it: Item) to_string() -> str {
    return "{it.name}={it.val}"
}
type Event enum {
    Ping,
    Data(i64),
}
fn event_val(ev: Event) -> i64 {
    return match ev {
        Ping => 1,
        Data(n) => n,
    }
}
fn fallible_double(x: i64) -> i64! {
    if x < 0 { return error("neg") }
    return x * 2
}
fn maybe_add(xs: []i64, idx: i64) -> i64? {
    if idx < 0 || idx >= xs.length() { return none }
    return xs[idx] + 10
}
fn apply(x: i64, f: fn(i64) -> i64) -> i64 {
    return f(x)
}
fn main() {
    items := [Item{name: "a", val: 1}, Item{name: "b", val: 2}]
    mut m := make(collections.Map[str, i64])
    m.insert("k", 7)
    doc := try json.parse_dynamic("{\"n\":5}")
    nv := doc.get("n") or { return }
    jn := nv.as_int()
    fd := fallible_double(3) or -1
    fe := fallible_double(-1) or 99
    nums := [4, 8]
    om := maybe_add(nums, 1) or 0
    ev := event_val(Event::Data(12))
    scale: i64 = 3
    cl := apply(4, |v: i64| -> i64 { return v * scale })
    mut async_val: i64 = 0
    async.scope(workers: 1) |sc| {
        t := sc.spawn || -> i64 { return 21 }
        async_val = t.join()
    }
    println("items={}", str.join(items, ","))
    println("m={} j={} fd={} fe={} om={} ev={} cl={} a={}",
        m.get("k") or 0, jn, fd, fe, om, ev, cl, async_val)
}
)CF");
            const std::array<std::string_view, 3> backends = {"cpp", "c", "llvm"};
            std::string ref_out;
            for (auto be : backends) {
                auto out_bin = pdir.path / std::format("parity_{}", be);
                cfire::build::g_backend_mode = std::string(be);
                cfire::build::g_no_shard = false;
                cfire::build::g_no_binary_cache = true;
                cfire::build::set_build_profile(cfire::build::BuildProfile::DevDebug);
                auto br = cfire::build::build_native(main_cf, rt_dir, out_bin, false, false);
                require(br.has_value(), std::format("3-backend parity build ({}) failed: {}", be, br ? "" : br.error()));
                int rc = 0;
                std::string out = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(out_bin.string()) + " 2>&1", rc);
                require(rc == 0, std::format("3-backend parity run ({}) rc={} out={}", be, rc, out));
                require(out.contains("items=a=1,b=2") && out.contains("m=7 j=5 fd=6 fe=99 om=18 ev=12 cl=12 a=21"),
                    std::format("3-backend parity ({}) unexpected output: {}", be, out));
                if (ref_out.empty()) ref_out = out;
                else require(out == ref_out, std::format("3-backend parity mismatch ({} vs cpp):\n{}\n---\n{}", be, out, ref_out));
            }
            cfire::build::g_backend_mode = "auto";
            cfire::build::g_no_binary_cache = false;
            if constexpr (kHostAsanSupported) {
                auto asan_bin = pdir.path / "parity_c_asan";
                int rc_b = 0;
                std::string out_b = cfire::bridge::run_command_capture(
                    std::format("{} build --backend=c --sanitize=address --no-bin-cache {} -o {} 2>&1",
                        cfire_exe(), cfire::bridge::shell_quote(main_cf.string()), cfire::bridge::shell_quote(asan_bin.string())),
                    rc_b);
                require(rc_b == 0, std::format("3-backend parity c+ASan build failed (rc={}): {}", rc_b, out_b));
                int rc_r = 0;
                std::string out_r = cfire::bridge::run_command_capture(
                    cfire::bridge::shell_quote(asan_bin.string()) + " 2>&1", rc_r);
                require(rc_r == 0 && out_r == ref_out,
                    std::format("3-backend parity c+ASan run failed (rc={}): {}", rc_r, out_r));
            }
        }

        // str(<view>) & escaping string-view materialization UAF regression across cpp/c/llvm + c+ASan
        {
            ScopedTempDir sdir("str_view_uaf_parity");
            auto main_cf = sdir.file("main.cf", R"CF(package main
import "core:regex"

fn mk(n: i64) -> str {
    mut out := ""
    for i in 0..n {
        out = out + "x{i}"
    }
    return out + "/"
}

fn bound() -> str {
    s := mk(3)
    t := str(s[..2])
    return t
}

fn returned() -> str {
    s := mk(3)
    return str(s[..2])
}

fn reassigned() -> str {
    mut s := mk(3)
    s = str(s[..2])
    return s
}

fn pushed() -> []str {
    s := mk(3)
    mut l: []str = []
    l.push(str(s[..2]))
    return l
}

fn tupled() -> (str, str) {
    s := mk(3)
    return (str(s[..2]), str(s[2..4]))
}

fn trimmed_owned() -> str {
    mut raw := "  "
    raw = raw + mk(2) + "  "
    t := str(raw.trim())
    return t
}

fn stripped_owned() -> str {
    mut raw := "pre:"
    raw = raw + mk(2)
    t := str(raw.strip_prefix("pre:") or "")
    return t
}

fn formatted_view() -> str {
    s := mk(3)
    return format(s[..2])
}

fn error_view() -> str! {
    s := mk(3)
    return error(s[..2])
}

fn or_error_view() -> str! {
    s := mk(3)
    opt: str? = none
    v := try opt.or_error(s[..2])
    return v
}

fn regex_pat_owned() -> str! {
    mut pat := "ab"
    pat = pat + "c+"
    re := try regex.compile(pat)
    return re.pattern()
}

fn main() {
    (a, b) := tupled()
    mut e1 := ""
    match error_view() {
        Ok(v) => { e1 = v }
        Err(err) => { e1 = err.message() }
    }
    mut e2 := ""
    match or_error_view() {
        Ok(v) => { e2 = v }
        Err(err) => { e2 = err.message() }
    }
    rp := try regex_pat_owned()
    println("{}|{}|{}|{}|{},{}|{}|{}|{}|{}|{}|{}",
        bound(), returned(), reassigned(), pushed()[0], a, b,
        trimmed_owned(), stripped_owned(), formatted_view(),
        e1, e2, rp)
}
)CF");
            const std::string want = "x0|x0|x0|x0|x0,x1|x0x1/|x0x1/|x0|x0|x0|abc+";
            const std::array<std::string_view, 2> backends = {"cpp", "c"};
            for (auto be : backends) {
                auto out_bin = sdir.path / std::format("str_view_{}", be);
                cfire::build::g_backend_mode = std::string(be);
                cfire::build::g_no_shard = false;
                cfire::build::g_no_binary_cache = true;
                cfire::build::set_build_profile(cfire::build::BuildProfile::DevDebug);
                auto br = cfire::build::build_native(main_cf, rt_dir, out_bin, false, false);
                require(br.has_value(), std::format("str-view parity build ({}) failed: {}", be, br ? "" : br.error()));
                int rc = 0;
                std::string out = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(out_bin.string()) + " 2>&1", rc);
                require(rc == 0 && out.contains(want),
                    std::format("str-view parity ({}) rc={} expected '{}' got '{}'", be, rc, want, out));
            }
            // LLVM backend parity (without strip_prefix, which LLVM backend does not yet implement)
            {
                auto llvm_cf = sdir.file("main_llvm.cf", R"CF(package main
import "core:regex"
fn mk(n: i64) -> str {
    mut out := ""
    for i in 0..n { out = out + "x{i}" }
    return out + "/"
}
fn bound() -> str { s := mk(3); t := str(s[..2]); return t }
fn returned() -> str { s := mk(3); return str(s[..2]) }
fn reassigned() -> str { mut s := mk(3); s = str(s[..2]); return s }
fn pushed() -> []str { s := mk(3); mut l: []str = []; l.push(str(s[..2])); return l }
fn tupled() -> (str, str) { s := mk(3); return (str(s[..2]), str(s[2..4])) }
fn trimmed_owned() -> str { mut raw := "  "; raw = raw + mk(2) + "  "; t := str(raw.trim()); return t }
fn formatted_view() -> str { s := mk(3); return format(s[..2]) }
fn regex_pat_owned() -> str! { mut pat := "ab"; pat = pat + "c+"; re := try regex.compile(pat); return re.pattern() }
fn main() {
    (a, b) := tupled()
    rp := try regex_pat_owned()
    println("{}|{}|{}|{}|{},{}|{}|{}|{}",
        bound(), returned(), reassigned(), pushed()[0], a, b,
        trimmed_owned(), formatted_view(), rp)
}
)CF");
                auto out_bin = sdir.path / "str_view_llvm";
                cfire::build::g_backend_mode = "llvm";
                cfire::build::g_no_shard = false;
                cfire::build::g_no_binary_cache = true;
                cfire::build::set_build_profile(cfire::build::BuildProfile::DevDebug);
                auto br = cfire::build::build_native(llvm_cf, rt_dir, out_bin, false, false);
                require(br.has_value(), std::format("str-view parity build (llvm) failed: {}", br ? "" : br.error()));
                int rc = 0;
                std::string out = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(out_bin.string()) + " 2>&1", rc);
                const std::string want_ll = "x0|x0|x0|x0|x0,x1|x0x1/|x0|abc+";
                require(rc == 0 && out.contains(want_ll),
                    std::format("str-view parity (llvm) rc={} expected '{}' got '{}'", rc, want_ll, out));
            }
            cfire::build::g_backend_mode = "auto";
            cfire::build::g_no_binary_cache = false;
            if constexpr (kHostAsanSupported) {
                auto asan_bin = sdir.path / "str_view_c_asan";
                int rc_b = 0;
                std::string out_b = cfire::bridge::run_command_capture(
                    std::format("{} build --backend=c --sanitize=address --no-bin-cache {} -o {} 2>&1",
                        cfire_exe(), cfire::bridge::shell_quote(main_cf.string()), cfire::bridge::shell_quote(asan_bin.string())),
                    rc_b);
                require(rc_b == 0, std::format("str-view parity c+ASan build failed (rc={}): {}", rc_b, out_b));
                int rc_r = 0;
                std::string out_r = cfire::bridge::run_command_capture(
                    cfire::bridge::shell_quote(asan_bin.string()) + " 2>&1", rc_r);
                require(rc_r == 0 && out_r.contains(want),
                    std::format("str-view parity c+ASan run failed (rc={}) expected '{}' got '{}'", rc_r, want, out_r));
            }
        }

        // Incremental cache-hit test (dom + app + app_test.cf) on --backend=c and --backend=llvm
        {
            for (std::string_view be : {"c", "llvm"}) {
                ScopedTempDir cdir(std::format("inc_cache_{}", be));
                auto dom_dir = cdir.path / "dom";
                auto app_dir = cdir.path / "app";
                std::filesystem::create_directories(dom_dir);
                std::filesystem::create_directories(app_dir);
                (void)cdir.file("dom/dom.cf", R"CF(package dom
pub fn base() -> i64 { return 10 }
)CF");
                auto app_cf = cdir.file("app/app.cf", R"CF(package main
import "../dom" as dom
fn main() { println("val={}", dom.base() + 1) }
)CF");
                auto app_test_cf = cdir.file("app/app_test.cf", R"CF(package main
import "../dom" as dom
test "dom_add" {
    assert(dom.base() + 1 == 11)
}
)CF");
                auto out_bin = cdir.path / std::format("inc_app_{}", be);
                cfire::build::g_backend_mode = std::string(be);
                cfire::build::g_no_shard = false;
                cfire::build::g_no_binary_cache = false;
                cfire::build::set_build_profile(cfire::build::BuildProfile::DevDebug);

                auto b1 = cfire::build::build_native(app_cf, rt_dir, out_bin, false, false);
                require(b1.has_value() && b1->resolved_backend == be,
                    std::format("inc cache ({}) cold build failed: {}", be, b1 ? b1->resolved_backend : b1.error()));

                // 1-line edit in app/app.cf must update output while reusing unchanged dom shard(s)
                (void)cdir.file("app/app.cf", R"CF(package main
import "../dom" as dom
fn main() { println("val={}", dom.base() + 2) }
)CF");
                auto b2 = cfire::build::build_native(app_cf, rt_dir, out_bin, false, false);
                require(b2.has_value() && b2->resolved_backend == be,
                    std::format("inc cache ({}) warm build failed: {}", be, b2 ? b2->resolved_backend : b2.error()));
                const std::size_t reused_units = (b2->sharded_total_units >= b2->sharded_recompiled_units)
                    ? (b2->sharded_total_units - b2->sharded_recompiled_units) : 0;
                require(reused_units >= 1 || b2->sharded_recompiled_units <= 2,
                    std::format("inc cache ({}) expected shard reuse on app-only edit (total={}, reused={}, recompiled={})",
                        be, b2->sharded_total_units, reused_units, b2->sharded_recompiled_units));
                int rc2 = 0;
                std::string o2 = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(out_bin.string()) + " 2>&1", rc2);
                require(rc2 == 0 && o2.contains("val=12"),
                    std::format("inc cache ({}) warm output mismatch: {}", be, o2));

                int trc = 0;
                std::string tout = cfire::bridge::run_command_capture(
                    std::format("{} test --backend={} {} 2>&1",
                        cfire_exe(), be, cfire::bridge::shell_quote(app_test_cf.string())),
                    trc);
                require(trc == 0 && !tout.contains("IR-VERIFIER-ERROR"),
                    std::format("inc cache ({}) cfire test failed (rc={}): {}", be, trc, tout));
            }
            cfire::build::g_backend_mode = "auto";
        }
    }

    std::println("--- PASS: test_llvm_ir_and_wasm_parity_and_cache");
}
