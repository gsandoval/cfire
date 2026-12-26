#pragma once
// tests/unit/test_ergonomics_upstream.hpp — Developer Ergonomics, Native Fuzz/Bench & Upstream Language Conformance Tests

#include "../test_harness.hpp"

inline void test_ergonomics_and_upstream_suite(const std::filesystem::path& rt_dir) {
    // =========================================================================
    // Developer Ergonomics Test Suite
    // =========================================================================
    {
        // ERG-03a: Numeric range loop immutability check (negative sema test)
        require_sema_error(R"(package main
fn main() {
    for i in 0..5 {
        i += 1
    }
}
)", "cfire/ASSIGN-IMMUTABLE", "imm_range.cf");

        // ERG-03b: Return inside defer block (negative sema test)
        require_sema_error(R"(package main
fn work() -> i64 {
    defer {
        return 1
    }
    return 0
}
)", "cfire/RETURN-IN-DEFER", "ret_defer.cf");

        // ERG-05a: Use-after-move inside arbitrary expression interpolation (negative sema test)
        require_sema_error(R"(package main
fn consume(move b: []u8) {}
fn main() {
    mut buf: []u8 = []
    consume(move buf)
    s := "len={buf.length() + 1}"
    println(s)
}
)", "cfire/USE-AFTER-MOVE", "bad_interp_move.cf");

        // End-to-end multi-file package merging, range loops,
        // block defer LIFO order, expression interpolation, and single-eval power assertions
        ScopedTempDir tmp("cfire_erg_suite");
        tmp.file("helpers.cf", R"CF(package main

fn compute_range_sum(limit: i64) -> i64 {
    mut sum: i64 = 0
    for i in 0..limit {
        sum += i
    }
    for j in 1..=3 {
        sum += j * 10
    }
    return sum
}

fn format_summary(a: i64, b: i64) -> str {
    mut items: []str = ["alpha", "beta"]
    return "sum={a + b} first={items[0]} literal=\{ok\}"
}
)CF");

        auto main_cf = tmp.file("main.cf", R"CF(package main

fn run_defer_demo() {
    println("step:start")
    defer {
        println("step:defer1a")
        println("step:defer1b")
    }
    defer {
        println("step:defer2")
    }
    println("step:body")
}

fn main() {
    total := compute_range_sum(5)
    assert(total == 70)
    assert_eq(total, 70)
    msg := format_summary(12, 30)
    println("{} hex={:02x}", msg, 255)
    run_defer_demo()
}
)CF");

        tmp.file("main_test.cf", R"CF(package main

mut eval_counter: i64 = 0

fn bumped() -> i64 {
    eval_counter += 1
    return eval_counter
}

test "ergonomics suite and single-eval assertions" {
    assert(compute_range_sum(5) == 70)
    assert_eq(bumped(), 1)
    assert(bumped() == 2)
    assert_eq(eval_counter, 2)
}
)CF");

        auto erg_bin = tmp.path / "erg_bin";
        auto plan = cfire::build::build_native(main_cf, rt_dir, erg_bin);
        require(plan.has_value(), std::format("build_native(main.cf): {}", plan ? "" : plan.error()));
        if (plan) {
            int rc = 0;
            std::string out = cfire::bridge::run_command_capture(erg_bin.string(), rc);
            require(rc == 0, std::format("erg_bin exited with code {}:\n{}", rc, out));
            require(out.contains("sum=42 first=alpha literal={ok} hex=ff"),
                    std::format("ERG-05a: unexpected interpolation output: {}", out));
            require(out.contains("step:start\nstep:body\nstep:defer2\nstep:defer1a\nstep:defer1b"),
                    std::format("ERG-03b: unexpected block defer output: {}", out));
        }

        // Verify ERG-01a/b & ERG-02c via CLI commands (`cfire check`, `cfire test`, `cfire new`)
        run_cfire(std::format("check \"{}\"", tmp.path.string()))
            .assert_ok("ERG-01b: cfire check <dir> ok");

        run_cfire(std::format("test \"{}\"", tmp.path.string()))
            .assert_ok("ERG-01a/02b: cfire test <dir> ok")
            .assert_contains("PASS (1 cfire tests succeeded)", "ERG-01a: test suite summary");

        // Verify power-assertion failure formatting (`[left: ..., right: ...]`)
        ScopedTempDir fail_tmp("cfire_erg_fail_assert");
        auto fail_test_cf = fail_tmp.file("fail_test.cf", R"CF(package main
test "power assert diff" {
    lhs := 41
    rhs := 42
    assert(lhs == rhs)
}
)CF");
        run_cfire(std::format("test \"{}\"", fail_test_cf.string()))
            .assert_fail("ERG-04b: failing power assert exits non-zero")
            .assert_contains("[left: 41, right: 42]", "ERG-04b: power assert shows evaluated lhs and rhs");

        // Verify ERG-05b (`cfire new <dir>`)
        ScopedTempDir new_tmp("cfire_erg_new_proj");
        auto proj_dir = new_tmp.path / "demo_app";
        run_cfire(std::format("new \"{}\"", proj_dir.string()))
            .assert_ok("ERG-05b: cfire new <dir> ok");
        require(std::filesystem::exists(proj_dir / "build.cf") &&
                std::filesystem::exists(proj_dir / "main.cf") &&
                std::filesystem::exists(proj_dir / "main_test.cf"),
                "ERG-05b: scaffolded files created");

        run_cfire(std::format("test \"{}\"", proj_dir.string()))
            .assert_ok("ERG-05b: cfire test on scaffolded project ok")
            .assert_contains("PASS (1 cfire tests succeeded)", "ERG-05b: scaffolded project test passed");

        // TEST-01 through TEST-06: Fuzzing, Shrinking, Auto-JSON Round-Trip, FD Leak Canary, Doc-Tests, Benchmarks & LSP
        ScopedTempDir test_suite_tmp("cfire_native_test_fuzz_bench");
        auto suite_cf = test_suite_tmp.file("suite.cf", R"CF(package main

import "core:json"

type Packet struct {
    Id:   i64  `json:"id"`
    Tag:  str  `json:"tag"`
    Flag: bool `json:"flag"`
}

/// Doubles an integer and verifies via executable doc-test.
/// ```cf
/// assert_eq(double_val(21), 42)
/// assert(double_val(0) == 0)
/// ```
fn double_val(x: i64) -> i64 {
    return x * 2
}

fuzz "double_val algebraic property" |x: i64| {
    if x > -1000000 && x < 1000000 {
        assert_eq(double_val(x), x + x)
    }
}

fuzz "struct arbitrary generation" |p: Packet| {
    s := json.stringify(p)
    assert(s.length() > 0)
}

bench "double_val throughput" |size in [16, 64]| {
    mut acc: i64 = 0
    for i in 0..size {
        acc += double_val(i)
    }
    black_box(acc)
}

fn main() {}
)CF");

        // 1. Run `cfire test` (verifies fuzzing, doc-test extraction, [auto] json round-trip synthesis, and 1-iter bench smoke pass)
        run_cfire(std::format("test \"{}\" --fuzz-runs 32 --seed 42", suite_cf.string()))
            .assert_ok("TEST-01/03b/05a: cfire test with fuzz, doctest, auto json round-trip, and bench smoke")
            .assert_contains("[doctest] double_val", "TEST-05a: executable /// doctest discovered and passed")
            .assert_contains("[auto] json round-trip: Packet", "TEST-03b: automatic JSON round-trip test synthesized and passed")
            .assert_contains("--- PASS: double_val algebraic property", "TEST-01: fuzz block passed");

        // 2. Run `cfire bench` (verifies multi-iteration statistical harness and parameter variations)
        run_cfire(std::format("bench \"{}\" --bench-time 25", suite_cf.string()))
            .assert_ok("TEST-05b/c/d: cfire bench multi-iteration parameterized benchmark")
            .assert_contains("double_val throughput/size=16", "TEST-05c: benchmark variation size=16")
            .assert_contains("double_val throughput/size=64", "TEST-05c: benchmark variation size=64")
            .assert_contains("ops/s", "TEST-05b: benchmark statistical output columns");

        // 3. Verify TEST-02: Automatic Counterexample Shrinking on failing fuzz test
        ScopedTempDir shrink_tmp("cfire_native_fuzz_shrink");
        auto shrink_cf = shrink_tmp.file("shrink_fail.cf", R"CF(package main
fuzz "shrink integer above 100" |x: i64| {
    assert(x < 100)
}
)CF");
        run_cfire(std::format("test \"{}\" --fuzz-runs 64 --seed 12345", shrink_cf.string()))
            .assert_fail("TEST-02: failing fuzz block exits non-zero")
            .assert_contains("(x=100)", "TEST-02: shrinks failing i64 down to exact minimal boundary 100")
            .assert_contains("reproduce: --seed 12345", "TEST-02: prints deterministic reproduction command");

        // 4. Verify TEST-04: Automatic Resource-Leak Canary on unclosed file descriptor
        ScopedTempDir leak_tmp("cfire_native_fd_leak");
        auto seed_file = leak_tmp.file("leak_seed.txt", "x");
        std::string seed_escaped = seed_file.string();
        for (std::size_t pos = 0; (pos = seed_escaped.find('\\', pos)) != std::string::npos; pos += 2) {
            seed_escaped.replace(pos, 1, "\\\\");
        }
        auto leak_cf = leak_tmp.file("leak_fail.cf", std::format(R"CF(package main
import "core:fs"

mut leaked_files: []fs.File = []

test "deliberate fd leak" {{
    f := try fs.open("{}", fs.OpenMode::Read)
    leaked_files.push(move f)
}}
)CF", seed_escaped));
        run_cfire(std::format("test \"{}\"", leak_cf.string()))
            .assert_fail("TEST-04: leaked file descriptor fails test")
            .assert_contains("resource leak canary", "TEST-04: reports open file descriptor leak canary");

        // 5. Verify TEST-06: LSP hover/symbols and `cfire outline --json` for `fuzz`, `bench`, `black_box`
        run_cfire(std::format("outline --json \"{}\"", suite_cf.string()))
            .assert_ok("TEST-06: cfire outline --json ok")
            .assert_contains("\"kind\": \"fuzz\"", "TEST-06: outline --json includes fuzz kind")
            .assert_contains("\"kind\": \"bench\"", "TEST-06: outline --json includes bench kind");

        {
            cfire::lsp::Server lsp_srv;
            std::string uri = cfire::lsp::detail::path_to_uri(suite_cf);
            std::string syms = lsp_srv.compute_document_symbols(uri);
            require(syms.contains("fuzz: double_val algebraic property") &&
                    syms.contains("bench: double_val throughput"),
                    std::format("TEST-06a: LSP documentSymbol includes fuzz and bench blocks: {}", syms));
        }

        // 5b. Verify TEST-07: Uniform test/bench/fuzz parameters, clean os.args(), build.Test, and cache-v2
        {
            ScopedTempDir utemp("cfire_uniform_test_params");
            utemp.file("alpha.txt", "10\n20\n");
            utemp.file("beta.txt", "30\n");
            auto bcf = utemp.file("build.cf", R"CF(package build

import "core:build"

alpha_only := build.Test{
    name: "alpha",
    entry: "suite.cf",
    params: {
        path: ["alpha.txt", "beta.txt"],
    },
    args: ["pos-one", "pos-two"],
    env: {
        AOC_MODE: "manifest",
    },
    inputs: ["*.txt"],
    bench_time: 10,
}
)CF");
            auto suite_path = utemp.file("suite.cf", R"CF(package main

import "core:fs"
import "core:os"

fn load_inputs() -> []str! {
    return (try fs.list_dir(".")).filter(|f| f.ends_with(".txt")).collect()
}

fn sum_file(path: str) -> i64! {
    mut total: i64 = 0
    for l in (try fs.read_text(path)).lines() {
        if l.length() > 0 {
            total += try i64.parse(l)
        }
    }
    return total
}

test "from runtime helper" |path in try load_inputs()| {
    total := try sum_file(path)
    assert(total > 0)
    println("helper:{}:{}", path, total)
}

test "typed param and clean args" |path: str = "./alpha.txt"| {
    for a in os.args() {
        assert(!a.starts_with("--cfire-"), "internal harness flag leaked into os.args()")
    }
    mode := os.getenv("AOC_MODE") or "unset"
    total := try sum_file(path)
    println("typed:{}:{}:argc={}:total={}", path, mode, os.args().length(), total)
}

fuzz "combo invariant" |tag in ["a", "b"], n: i64| {
    assert(tag == "a" || tag == "b")
    assert((n - n) == 0)
}

bench "helper bench" |path in try load_inputs()| {
    total := try sum_file(path)
    black_box(total)
}

fn main() {}
)CF");

            // Check build.cf & suite.cf pass `cfire check` cleanly (helper marked used)
            run_cfire(std::format("check \"{}\"", bcf.string()))
                .assert_ok("TEST-07a: cfire check build.cf with build.Test succeeds");
            {
                auto chk = run_cfire(std::format("check \"{}\"", suite_path.string()))
                    .assert_ok("TEST-07b: cfire check on test using runtime helper succeeds cleanly");
                require(!chk.output.contains("unused private function 'load_inputs'"),
                    "TEST-07b: helper referenced only in test header is not flagged unused");
            }

            // Run manifest target via `build.Test` (`cfire test alpha` from temp dir)
            {
                const auto cfire_abs = std::filesystem::absolute(cfire_exe()).string();
                struct CwdRestore {
                    std::filesystem::path prev;
                    explicit CwdRestore(const std::filesystem::path& next) : prev(std::filesystem::current_path()) {
                        std::filesystem::current_path(next);
                    }
                    ~CwdRestore() { std::error_code ec; std::filesystem::current_path(prev, ec); }
                } cwd_guard(utemp.path);
                auto run_here = [&](std::string_view args) -> RunResult {
                    RunResult rr;
                    rr.output = cfire::bridge::run_command_capture(std::format("\"{}\" {}", cfire_abs, args), rr.exit_code);
                    return rr;
                };

                run_here("test alpha --fuzz-runs 16 --seed 7")
                    .assert_ok("TEST-07c: cfire test <manifest-target> succeeds")
                    .assert_contains("PASS: from runtime helper/path=\"alpha.txt\"", "TEST-07c: subcase alpha")
                    .assert_contains("PASS: from runtime helper/path=\"beta.txt\"", "TEST-07c: subcase beta")
                    .assert_contains("typed:alpha.txt:manifest:argc=3:total=30", "TEST-07c: Params + Args + Env bound")
                    .assert_contains("typed:beta.txt:manifest:argc=3:total=30", "TEST-07c: multi-value Params fanout")
                    .assert_contains("PASS: combo invariant/tag=\"a\"", "TEST-07c: fuzz variation tag=a")
                    .assert_contains("PASS: combo invariant/tag=\"b\"", "TEST-07c: fuzz variation tag=b");

                run_here("bench alpha")
                    .assert_ok("TEST-07d: cfire bench <manifest-target> succeeds")
                    .assert_contains("helper bench/path=\"alpha.txt\"", "TEST-07d: bench runtime variation alpha")
                    .assert_contains("helper bench/path=\"beta.txt\"", "TEST-07d: bench runtime variation beta");

                // Verify CLI `--arg` overrides `Params` & `--` overrides `Args` while preserving manifest `Env`
                {
                    auto r_ov = run_here("test alpha --arg path=alpha.txt -- user1")
                        .assert_ok("TEST-07e: --arg overrides variation and -- overrides Args")
                        .assert_contains("typed:alpha.txt:manifest:argc=2:total=30", "TEST-07e: clean os.args() with -- user1");
                    require(!r_ov.output.contains("path=\"beta.txt\""),
                        std::format("TEST-07e: --arg path=alpha.txt isolates variation, got: {}", r_ov.output));
                }

                // Cache hit + invalidation on file edit & deletion (test-cache-v2)
                auto cache_suite = utemp.file("cache_only.cf", R"CF(package main
import "core:fs"
test "open passed file" |path: str| {
    txt := try fs.read_text(path)
    println("read:{}", txt.length())
}
fn main() {}
)CF");
                utemp.file("sample_cache.txt", "abc");
                {
                    auto r1 = run_here("test cache_only.cf -- sample_cache.txt")
                        .assert_ok("TEST-07f: initial run with sample_cache.txt succeeds");
                    require(!r1.output.contains("(cached) PASS"),
                        "TEST-07f: first run is not cached");
                }

                run_here("test cache_only.cf -- sample_cache.txt")
                    .assert_ok("TEST-07g: unchanged input hits cache")
                    .assert_contains("(cached) PASS", "TEST-07g: replays cached PASS");

                // Modify file -> cache miss
                utemp.file("sample_cache.txt", "abcdef");
                {
                    auto r3 = run_here("test cache_only.cf -- sample_cache.txt")
                        .assert_ok("TEST-07h: modified input invalidates cache")
                        .assert_contains("read:6", "TEST-07h: reads updated file contents");
                    require(!r3.output.contains("(cached) PASS"),
                        "TEST-07h: modified file does not return cached PASS");
                }

                // Delete file -> cache miss and fs.open/read fails!
                std::filesystem::remove(utemp.path / "sample_cache.txt");
                run_here("test cache_only.cf -- sample_cache.txt")
                    .assert_fail("TEST-07i: deleted input invalidates cache and fails test instead of replaying cached PASS");

                // Required param missing and invalid integer errors
                (void)utemp.file("req_param.cf", "package main\ntest \"needs n\" |n: i64| { assert(n > 0) }\nfn main() {}\n");
                run_here("test req_param.cf --no-cache")
                    .assert_fail("TEST-07j: missing required param fails cleanly")
                    .assert_contains("missing required test parameter 'n'", "TEST-07j: reports missing param name");
                run_here("test req_param.cf --no-cache --arg n=not_an_int")
                    .assert_fail("TEST-07k: invalid integer arg fails cleanly")
                    .assert_contains("invalid integer 'not_an_int'", "TEST-07k: reports parse error");
            }

            // Invalid build.Test field rejected cleanly
            auto bad_bcf = utemp.file("bad_build.cf", "package build\nimport \"core:build\"\nt := build.Test{ name: \"t\", bogus_field: \"x\" }\n");
            auto bad_res = cfire::build::parse_build_cf(bad_bcf);
            require(!bad_res.has_value() && bad_res.error().contains("cfire/INVALID-BUILD-VALUE"),
                "TEST-07l: unknown field in build.Test rejected with cfire/INVALID-BUILD-VALUE");
        }

        // 6. Verify Upstream Feedback Language & Codegen Fixes & Language Design Invariants (UPSTREAM-02)
        {
            // Multiline raw string closing line with braces does not drift formatter indentation
            std::string raw_src = "package main\n\nfn build_html() -> str {\n    if true {\n        s := `line1\nline2`}\n    return \"ok\"\n}\n";
            std::string formatted = cfire::fmt::format_source(raw_src).value_or("");
            require(formatted.contains("    return \"ok\""),
                std::format("formatter keeps 4-space indent after multiline raw string close:\n{}", formatted));

            // UPSTREAM-02 Item 1: `as` cast syntax is rejected with actionable diagnostic pointing to `T(x)` / `[]byte(x)`
            {
                auto as_res = cfire::frontend::parse_source("bad_as.cf", "package main\nfn main() {\n    x := 42 as i64\n}\n");
                require(!as_res.has_value() && as_res.error().text().contains("'as' cast syntax is not supported in cfire") &&
                        as_res.error().text().contains("i64(...)"),
                        std::format("UPSTREAM-02: expected actionable 'as' diagnostic, got: {}", as_res ? std::string("ok") : as_res.error().text()));

                auto as_bytes = cfire::frontend::parse_source("bad_as_bytes.cf", "package main\nfn main() {\n    b := \"hello\" as []byte\n}\n");
                require(!as_bytes.has_value() && as_bytes.error().text().contains("use constructor conversion '[]byte(...)' instead"),
                        std::format("UPSTREAM-02: expected actionable '[]byte(...)' diagnostic, got: {}", as_bytes ? std::string("ok") : as_bytes.error().text()));
            }

            // UPSTREAM-02 Item 2: Inline `cpp { ... }` is hard-removed with actionable migration diagnostic
            {
                auto top_cpp = cfire::frontend::parse_source("bad_top_cpp.cf", "package main\ncpp { int x = 1; }\nfn main() {}\n");
                require(!top_cpp.has_value() && top_cpp.error().contains("inline 'cpp { ... }' blocks have been removed from cfire"),
                        std::format("UPSTREAM-02: expected top-level cpp removal diagnostic, got: {}", top_cpp ? "ok" : top_cpp.error()));
                auto fn_cpp = cfire::frontend::parse_source("bad_fn_cpp.cf", "package main\nfn main() {\n    cpp { int x = 1; }\n}\n");
                require(!fn_cpp.has_value() && fn_cpp.error().contains("inline 'cpp { ... }' blocks have been removed from cfire"),
                        std::format("UPSTREAM-02: expected fn-body cpp removal diagnostic, got: {}", fn_cpp ? "ok" : fn_cpp.error()));
            }

            // UPSTREAM-02 Item 3: `const` declaration is rejected with actionable diagnostic pointing to `:=`
            {
                auto c_res = cfire::frontend::parse_source("bad_const.cf", "package main\nconst LIMIT = 42\nfn main() {}\n");
                require(!c_res.has_value() && c_res.error().contains("bindings are immutable by default"),
                        std::format("UPSTREAM-02: expected actionable 'const' diagnostic, got: {}", c_res ? "ok" : c_res.error()));
            }

            // UPSTREAM-02 Item 4: `.{ ... }` anonymous struct literal is rejected
            {
                auto dot_res = cfire::frontend::parse_source("bad_dot.cf", "package main\nfn main() {\n    x := .{ a: 1 }\n}\n");
                require(!dot_res.has_value(), "UPSTREAM-02: anonymous '.{...}' struct literal must be rejected");
            }

            // UPSTREAM-02 Item 5: `or err { ... }` on optional `T?` is rejected by `cfire/OPTIONAL-OR-ERR`
            require_sema_error(R"(package main
fn maybe_num() -> i64? {
    return none
}
fn main() {
    x := maybe_num() or err {
        return
    }
    println("{}", x)
}
)", "cfire/OPTIONAL-OR-ERR", "bad_opt_or_err.cf");

            // UPSTREAM-02 Item 6: Unguarded `opt.field` on optional `T?` is rejected by `cfire/NULL-DEREF`
            require_sema_error(R"(package main
type Item struct {
    id: i64
}
fn get_item() -> Item? {
    return none
}
fn main() {
    it := get_item()
    println("{}", it.id)
}
)", "cfire/NULL-DEREF", "bad_opt_deref.cf");

            ScopedTempDir cf_tmp("cfire_upstream_lang_fixes");
            auto sub_dir = cf_tmp.subpath("subpkg");
            std::filesystem::create_directories(sub_dir);
            (void)cfire::fs::write_text(sub_dir / "helper.cf", R"CF(package subpkg

LIMIT := 100

pub fn helper() -> i64 {
    return LIMIT + 7
}
)CF");

            auto upstream_cf = cf_tmp.file("upstream_suite.cf", R"CF(package main

import "core:json"
import "ext:db/sqlite"
import "core:fs"
import "./subpkg" as sp

GLOBAL_LIMIT := 42
TYPED_LIMIT: i64 = 100
LIMIT := 5

// UPSTREAM-02 Item 7: Same-named helper() in main and imported package `sp`
fn helper() -> i64 {
    return LIMIT
}

// User struct with .open() and .read() methods to verify no UFCS collision with `fs.open` / `f.read`
type CustomHandle struct {
    tag: str
}

fn (h: CustomHandle) open() -> str {
    return "custom-open:" + h.tag
}

fn (h: CustomHandle) read() -> str {
    return "custom-read:" + h.tag
}

// Out-of-order struct declarations (Parent references Child before Child is declared)
// Comma-separated struct fields
// Untagged struct fields + optional T? field in JSON
type ParentConfig struct {
    title: str,
    child: ChildItem,
    note: str?
}

type ChildItem struct {
    export: i32,
    stdout: str
}

type PtrNode struct {
    val: i32
    next_id: i32? = none
}

fn find_node(flag: bool) -> PtrNode? {
    if !flag {
        return none
    }
    return none
}

fn make_rows(ok: bool) -> [][]str! {
    if !ok {
        return error("rows failed")
    }
    return [["a", "b"], ["c"]]
}

fn greet(name: str) -> str {
    return "hi-" + name
}

fn classify_code(code: i32) -> str {
    return match code {
        200 => "ok"
        404 => "missing"
        _ => "other"
    }
}

fn maybe_child(ok: bool) -> ChildItem? {
    if !ok {
        return none
    }
    return ChildItem{export: 55, stdout: "narrowed"}
}

test "upstream language and codegen fixes " {
    // Canonical constructor conversions `i64(x)` and `bool(x)`
    x: i32 = 15
    y := i64(x) + GLOBAL_LIMIT + TYPED_LIMIT
    assert(y == 157)
    assert(bool(1) == true)
    assert(bool(0) == false)

    // local immutable binding (including `input` identifier without prelude collision)
    LOCAL_K := 9
    input := "user_input_var"
    assert(LOCAL_K == 9)
    assert(input == "user_input_var")

    // UPSTREAM-02 Item 2: Canonical `[]byte(...)` and `[]u8(...)` slice type constructors
    mut b1: []byte = []byte("abc")
    b1.push(byte(100))
    assert(b1.length() == 4)
    assert(str(b1) == "abcd")
    u1 := []u8("xyz")
    assert(u1.length() == 3)
    assert(str(u1) == "xyz")

    // UPSTREAM-02 Item 7: Multi-package symbol hygiene & UFCS non-collision
    assert(helper() == 5)
    assert(sp.helper() == 107)
    ch := CustomHandle{tag: "h1"}
    assert(ch.open() == "custom-open:h1")
    assert(ch.read() == "custom-read:h1")

    // (an optional instead of a raw pointer): default none and return none
    n := PtrNode{val: 5}
    assert(n.next_id == none)
    assert(find_node(false) == none)

    // C++ keywords (`export`, `delete`, `class`) and `stdout` macro as identifiers
    delete := 12
    class := "ssh"
    assert(delete == 12)
    assert(class == "ssh")

    // Out-of-order structs + untagged JSON + optional T? field
    p := ParentConfig{
        title: "flint",
        child: ChildItem{export: 7, stdout: "ready"},
        note: none
    }
    raw_json := json.stringify(p)
    parsed := try json.parse[ParentConfig](raw_json)
    assert(parsed.title == "flint")
    assert(parsed.child.export == 7)
    assert(parsed.child.stdout == "ready")
    assert(parsed.note == none)

    // `[][]str!` and `or` fallback values
    rows := make_rows(true) or []
    assert(rows.length() == 2)
    empty_rows := make_rows(false) or []
    assert(empty_rows.length() == 0)

    num := i64.parse("not_a_number") or -1
    assert(num == -1)

    // Nested string literals inside string interpolation
    msg := "result={greet("world")}"
    assert(msg == "result=hi-world")

    // `match` expression returning string literals
    label := classify_code(200)
    assert(label == "ok")

    // Optional `T?` field access after `!= none` and early-return `== none` guard
    mut opt_child: ChildItem? = ChildItem{export: 99, stdout: "opt"}
    if opt_child != none {
        assert(opt_child.export == 99)
        assert(opt_child.stdout == "opt")
    }
    guarded := maybe_child(true)
    if guarded == none {
        return
    }
    assert(guarded.export == 55)

    // `assert(slice == [a, b])`
    items := ["alpha", "beta"]
    assert(items == ["alpha", "beta"])

    // `or` handler block inside reassignment (`=`) and parameterless `or { ... }`
    mut parsed_val: i64 = 0
    parsed_val = i64.parse("1234") or {
        return
    }
    assert(parsed_val == 1234)

    mut r2: [][]str = []
    r2 = make_rows(true) or err {
        return
    }
    assert(r2.length() == 2)

    unwrapped_opt := maybe_child(true) or {
        return
    }
    assert(unwrapped_opt.export == 55)

    // sqlite.open + []byte BLOB parameter binding (and fail-closed open_encrypted check)
    mut db := try sqlite.open(":memory:")
    defer db.close()
    try db.exec("CREATE TABLE secrets (id TEXT, cipher BLOB)")
    blob := []byte("encrypted-payload")
    try db.exec("INSERT INTO secrets VALUES (?1, ?2)", "k1", blob)

    mut enc_db := sqlite.open_encrypted(":memory:", "vault-secret-key") or err {
        assert(err.message().contains("SQLCipher"))
        return
    }
    defer enc_db.close()
}
)CF");
            run_cfire(std::format("test \"{}\"", upstream_cf.string()))
                .assert_ok("upstream language & codegen suite passes")
                .assert_contains("PASS: upstream language and codegen fixes", "upstream language & codegen test block passed");

            // UPSTREAM-03: Comprehensive Orthogonality, build.cf Frameworks/Libraries, Type Inference & Docs/LSP/MCP Parity
            {
                // 1. Reject `: bytes` type annotation with actionable diagnostic suggesting `[]byte`
                auto bad_bytes_type = cfire::frontend::parse_source("bad_bytes_type.cf", "package main\nfn main() {\n    b: bytes = []byte(\"hi\")\n}\n");
                require(!bad_bytes_type.has_value() && bad_bytes_type.error().contains("'bytes' is not a type in cfire; use '[]byte' instead"),
                        std::format("UPSTREAM-03: expected ': bytes' rejection diagnostic, got: {}", bad_bytes_type ? "ok" : bad_bytes_type.error()));

                // 2. Reject top-level `cpp { ... }`
                auto bad_top_cpp = cfire::frontend::parse_source("bad_top_cpp.cf", "package main\ncpp {\n    int x = 1;\n}\nfn main() {}\n");
                require(!bad_top_cpp.has_value(), "UPSTREAM-03: top-level cpp { ... } must be rejected");

                // 3. Declarative `Frameworks` and `Libraries` on `build.Executable` in `build.cf`
                auto bcf_dir = cf_tmp.subpath("bcf_frameworks");
                std::filesystem::create_directories(bcf_dir);
                (void)cfire::fs::write_text(bcf_dir / "build.cf", R"CF(package build
import "core:build"

app := build.Executable{
    name: "vault_app",
    entry: "main.cf",
    frameworks: ["Security", "CoreFoundation"],
    libraries: ["z", "sqlite3"],
    apple: build.Apple{
        url_schemes: ["ssh", "sftp"],
    },
    sign: build.Sign{
        identity: "Developer ID Application: Flint",
    },
}
)CF");
                (void)cfire::fs::write_text(bcf_dir / "main.cf", "package main\nfn main() {}\n");
                auto parsed_bcf = cfire::build::parse_build_cf(bcf_dir / "build.cf");
                require(parsed_bcf.has_value() && parsed_bcf->executables.size() == 1, "UPSTREAM-03: parse_build_cf with Frameworks & Libraries");
                require(parsed_bcf->executables[0].frameworks == std::vector<std::string>{"Security", "CoreFoundation"},
                        "UPSTREAM-03: Executable.Frameworks parsed");
                require(parsed_bcf->executables[0].libraries == std::vector<std::string>{"z", "sqlite3"},
                        "UPSTREAM-03: Executable.Libraries parsed");
                require(parsed_bcf->executables[0].url_schemes == std::vector<std::string>{"ssh", "sftp"},
                        "Executable.UrlSchemes parsed");
                require(parsed_bcf->executables[0].sign_identity == "Developer ID Application: Flint",
                        "Executable.SignIdentity parsed");

                // End-to-end.cf compilation and execution with `import "ext:net/ssh"`
                auto ssh_cf = cf_tmp.file("ssh_e2e/ssh_suite.cf", R"CF(package main

import "ext:net/ssh"

test "ssh e2e session and pty" {
    ssh.enable_mock_server(true)
    mut sess := try ssh.connect("10.0.0.42", 22, "root", 2000)
    defer sess.close()

    fp := sess.host_key_fingerprint()
    assert(fp.starts_with("SHA256:"))
    try sess.auth_publickey_mem("-----BEGIN OPENSSH PRIVATE KEY-----\ntest\n-----END OPENSSH PRIVATE KEY-----", "")

    res := try sess.exec("whoami")
    assert_eq(res.exit_code, 0)

    mut ch := try sess.open_pty("xterm-256color", 120, 36)
    defer ch.close()
    _ = try ch.write_text("echo pty-ok\n")
    try ch.resize_pty(132, 42)
    chunk := try ch.read_text(1024)
    assert(chunk.contains("pty-ok"))

    try sess.sftp_write_text("/tmp/hello.txt", "sftp-data")
    got := try sess.sftp_read_text("/tmp/hello.txt")
    assert_eq(got, "sftp-data")
}
)CF");
                run_cfire(std::format("test \"{}\"", ssh_cf.string()))
                    .assert_ok("ext:net/ssh .cf compilation and execution passes")
                    .assert_contains("PASS: ssh e2e session and pty", "test block passed");

                // 4. LSP & Sema type inference for `[]byte(x)`, `[]u8(x)`, `str(x)`, `cli.prompt()`, and `OrExpr` on `T?`
                auto inf_ast = cfire::frontend::parse_source("infer_test.cf", R"CF(package main
import "core:cli"
fn main() {
    b := []byte("abc")
    u := []u8("abc")
    s := str(b)
    ln := cli.prompt("> ") or "fallback"
}
)CF");
                require(inf_ast.has_value(), "UPSTREAM-03: parse infer_test.cf");
                cfire::lsp::detail::WorkspaceContext ws_ctx;
                std::unordered_map<std::string, cfire::lsp::detail::LocalBindingInfo> env_map;
                const auto& body = inf_ast->functions[0].body;
                require(body.size() == 4, "UPSTREAM-03: 4 var decls in infer_test.cf");
                const auto* vd_b = std::get_if<cfire::frontend::VarDeclStmt>(&body[0]->node);
                const auto* vd_u = std::get_if<cfire::frontend::VarDeclStmt>(&body[1]->node);
                const auto* vd_s = std::get_if<cfire::frontend::VarDeclStmt>(&body[2]->node);
                const auto* vd_ln = std::get_if<cfire::frontend::VarDeclStmt>(&body[3]->node);
                require(vd_b && cfire::lsp::detail::infer_expr_cf_type(vd_b->init, *inf_ast, ws_ctx, env_map) == "[]byte",
                        "UPSTREAM-03: infer_expr_cf_type([]byte(\"abc\")) == []byte");
                require(vd_u && cfire::lsp::detail::infer_expr_cf_type(vd_u->init, *inf_ast, ws_ctx, env_map) == "[]u8",
                        "UPSTREAM-03: infer_expr_cf_type([]u8(\"abc\")) == []u8");
                require(vd_s && cfire::lsp::detail::infer_expr_cf_type(vd_s->init, *inf_ast, ws_ctx, env_map) == "str",
                        "UPSTREAM-03: infer_expr_cf_type(str(b)) == str");
                require(vd_ln && cfire::lsp::detail::infer_expr_cf_type(vd_ln->init, *inf_ast, ws_ctx, env_map) == "str",
                        "UPSTREAM-03: infer_expr_cf_type(cli.prompt() or \"fallback\") unwraps str? to str");

                // 5. Catalog, MCP, and LLM Reference Completeness Invariant Check
                auto has_cat_fn = [](std::string_view mod_path, std::string_view fn_name) -> bool {
                    for (const auto& mod : cfire::doc::stdlib_catalog()) {
                        if (mod.import_path == mod_path) {
                            for (const auto& fn : mod.functions) {
                                if (fn.name == fn_name) return true;
                            }
                        }
                    }
                    return false;
                };
                require(has_cat_fn("core:cli", "prompt_password") && has_cat_fn("core:cli", "subcommand") && has_cat_fn("core:cli", "positional"),
                        "UPSTREAM-03: core:cli functions in stdlib_catalog");
                require(has_cat_fn("core:crypto/aes", "generate_key") && has_cat_fn("core:crypto/aes", "encrypt") && has_cat_fn("core:crypto/aes", "decrypt"),
                        "UPSTREAM-03: core:crypto/aes functions in stdlib_catalog");
                require(has_cat_fn("core:crypto/hmac", "pbkdf2_sha256"),
                        "UPSTREAM-03: core:crypto/hmac pbkdf2_sha256 in stdlib_catalog");
                require(has_cat_fn("core:os", "args") && has_cat_fn("core:os", "exit") && has_cat_fn("core:os", "getenv") &&
                        has_cat_fn("core:os", "term_size") && has_cat_fn("core:os", "RawTerminal.make") && has_cat_fn("core:os", "on_signal") &&
                        has_cat_fn("core:os", "stdin") && has_cat_fn("core:os", "pipe") &&
                        !has_cat_fn("core:os", "getenv_opt") && !has_cat_fn("core:os", "read_line"),
                        "UPSTREAM-03: core:os functions in stdlib_catalog (and removed getenv_opt/read_line absent)");
                // `core:str` is retired; string operations are builtin methods and parsing is `T.parse(s)`.
                require(!has_cat_fn("core:str", "trim") &&
                        cfire::frontend::find_builtin_method(cfire::frontend::BmStr, "trim") != nullptr &&
                        cfire::frontend::find_builtin_method(cfire::frontend::BmStr, "find") == nullptr,
                        "UPSTREAM-03: str operations are builtin methods (core:str retired, find stays rejected)");
                require(has_cat_fn("core:sync", "Channel.try_recv") && has_cat_fn("core:sync", "Channel.recv_timeout") &&
                        has_cat_fn("core:sync", "Mutex.make") && has_cat_fn("core:sync", "Mutex.with_lock"),
                        "UPSTREAM-03: core:sync try_recv, recv_timeout, and Mutex in stdlib_catalog");
                require(has_cat_fn("ext:webui", "App.bind_async") && has_cat_fn("ext:webui", "App.emit_bytes") &&
                        has_cat_fn("ext:webui", "App.clipboard_set") && has_cat_fn("ext:webui", "App.clipboard_set_secret") &&
                        has_cat_fn("ext:webui", "App.set_icon") && has_cat_fn("ext:webui", "App.add_menu_item") &&
                        has_cat_fn("ext:webui", "App.monospace_fonts"),
                        "UPSTREAM-03: ext:webui async/binary/clipboard/secret/icon/menu/fonts in stdlib_catalog");
                require(has_cat_fn("ext:net/ssh", "connect") && has_cat_fn("ext:net/ssh", "Session.auth_publickey_mem") &&
                        has_cat_fn("ext:net/ssh", "Session.open_pty") && has_cat_fn("ext:net/ssh", "Channel.resize_pty") &&
                        has_cat_fn("ext:net/ssh", "Session.sftp_write_text") && has_cat_fn("ext:net/ssh", "Session.open_forward"),
                        "ext:net/ssh functions in stdlib_catalog");

                std::string llm_ref = cfire::doc::generate_llm_reference();
                require(llm_ref.contains("[]byte(s_or_slice)") && llm_ref.contains("fn stdin() -> fs.File") &&
                        llm_ref.contains("cfire/OPTIONAL-OR-ERR") && !llm_ref.contains("`bytes`, `[]byte`"),
                        "UPSTREAM-03: generate_llm_reference includes canonical []byte(x), os.stdin(), and OPTIONAL-OR-ERR");

                // 6. Follow-up Upstream Review Fixes (& E1..E7)
                // E3: Reserved parameter-intent keywords `move` and `mut` as variable names emit actionable diagnostic;
                // `out` is an ordinary identifier since.
                {
                    auto ok_out = cfire::frontend::parse_source("ok_out.cf", "package main\nfn main() {\n    out := 1\n}\n");
                    require(ok_out.has_value(), "'out := 1' declares a variable");

                    auto bad_move = cfire::frontend::parse_source("bad_move.cf", "package main\nfn main() {\n    move := 1\n}\n");
                    require(!bad_move.has_value() && bad_move.error().contains("'move' is a reserved parameter-intent keyword"),
                            std::format("E3: expected reserved keyword diagnostic for 'move := 1', got: {}", bad_move ? "ok" : bad_move.error()));
                }

                // E4 & E5: `core:build` v2 types/helpers in stdlib_catalog and `Channel.close` mutable receiver signature
                {
                    auto has_cat_type = [](std::string_view mod_path, std::string_view tname) {
                        for (const auto& mod : cfire::doc::stdlib_catalog()) {
                            if (mod.import_path == mod_path) {
                                for (const auto& ty : mod.types) {
                                    if (ty == tname || ty.starts_with(std::string(tname) + " ")) return true;
                                }
                            }
                        }
                        return false;
                    };
                    require(has_cat_type("core:build", "Executable") && has_cat_type("core:build", "Package") &&
                            has_cat_type("core:build", "Task") && has_cat_type("core:build", "Step") &&
                            has_cat_type("core:build", "CMake") && has_cat_fn("core:build", "os") &&
                            has_cat_fn("core:build", "arch") && has_cat_fn("core:build", "out"),
                            "E4: core:build v2 structs and helpers documented in stdlib_catalog");
                }
                {
                    bool found_mut_close = false;
                    for (const auto& mod : cfire::doc::stdlib_catalog()) {
                        if (mod.import_path == "core:sync") {
                            for (const auto& fn : mod.functions) {
                                if (fn.name == "Channel.close" && fn.cf_sig.contains("mut self: Channel[T]")) {
                                    found_mut_close = true;
                                }
                            }
                        }
                    }
                    require(found_mut_close, "E5: core:sync Channel.close documented with mut receiver");
                }

                // E6: `os.exit(code)` recognized as diverging inside `or err { ... }` handler block
                require_sema_ok(R"(package main
import "core:os"
fn fallible() -> i32! { return 42 }
fn main() {
    val := fallible() or err {
        os.exit(1)
    }
    assert(val == 42)
}
)", "test_os_exit_diverges.cf");

                // Closure returning both `return error(...)` inside `or err` handler and `return v` value
                auto closure_err_file = cf_tmp.file("closure_error_return.cf", R"CF(package main

fn check(s: str) -> str! {
    if s == "" {
        return error("empty")
    }
    return s
}

fn apply(cb: fn(str) -> str!) -> str! {
    return try cb("hello")
}

test "closure mixed error and value return inside or err block" {
    res := try apply(|params: str| {
        v := check(params) or err {
            return error("wrapped: " + err.message())
        }
        return v + "!"
    })
    assert_eq(res, "hello!")
}
)CF");
                run_cfire(std::format("test \"{}\"", closure_err_file.string()))
                    .assert_ok("closure with or err { return error(...) } and value return compiles and passes");

                // E2: `cfire run` preserves non-zero process exit code (not truncated to 0 via & 0xFF on wait status)
                auto exit3_cf = cf_tmp.file("exit3.cf", R"CF(package main
import "core:os"
fn main() {
    os.exit(3)
}
)CF");
                auto exit3_res = run_cfire(std::format("run \"{}\"", exit3_cf.string()));
                require(exit3_res.exit_code == 3,
                        std::format("E2: expected cfire run os.exit(3) to return exit code 3, got {}", exit3_res.exit_code));

                // 7. Upstream Round 3 Audit & Orthogonality Suite
                // Reject non-canonical core:* / ext:* prefixes in Sema and auto-fix via `cfire fix`
                require_sema_error(R"(package main
import "core:crypto/sodium"
fn main() {}
)", "cfire/INVALID-IMPORT", "bad_core_sodium.cf");

                require_sema_error(R"(package main
import "ext:json"
fn main() {}
)", "cfire/INVALID-IMPORT", "bad_ext_json.cf");

                require_sema_error(R"(package main
import "ext:net/http"
fn main() {}
)", "cfire/INVALID-IMPORT", "bad_ext_net_http.cf");

                require_sema_error(R"(package main
import "core:audio"
fn main() {}
)", "cfire/INVALID-IMPORT", "bad_core_audio.cf");

                require_sema_error(R"(package main
import "core:db/sqlite"
fn main() {}
)", "cfire/INVALID-IMPORT", "bad_core_sqlite.cf");

                require_sema_error(R"(package main
import "core:compress/zstd"
fn main() {}
)", "cfire/INVALID-IMPORT", "bad_core_zstd.cf");

                {
                    auto fix_imp_cf = cf_tmp.file("fix_invalid_imports.cf", R"CF(package main

import "ext:json"
import "core:db/sqlite"

fn main() {}
)CF");
                    run_cfire(std::format("fix \"{}\"", fix_imp_cf.string()))
                        .assert_ok("cfire fix rewrites non-canonical core:/ext: imports");
                    auto fixed_src = cfire::fs::read_text(fix_imp_cf).value_or("");
                    require(fixed_src.contains("import \"core:json\"") && fixed_src.contains("import \"ext:db/sqlite\"") &&
                            !fixed_src.contains("import \"ext:json\"") && !fixed_src.contains("import \"core:db/sqlite\""),
                            std::format("expected canonicalized imports after cfire fix, got:\n{}", fixed_src));
                }

                // Reject `.find` and `.rfind` on `str` receivers with fix-it pointing to `index_of` / `last_index_of`
                require_sema_error(R"(package main
fn main() {
    s := "hello:world"
    pos := s.find(":")
    println("{}", pos)
}
)", "cfire/UNKNOWN-METHOD", "bad_str_find.cf");

                // Accept 0..=255 hex/octal literals in `[]byte` and reject wider integer literals with `cfire/TYPE-MISMATCH`
                require_sema_ok(R"(package main
fn main() {
    b: []byte = [0x61, 0o142]
    println("{}", b.length())
}
)", "ok_byte_slice_lit.cf");
                require_sema_error(R"(package main
fn main() {
    b: []byte = [0x100, 0x101]
    println("{}", b.length())
}
)", "cfire/TYPE-MISMATCH", "bad_byte_slice_lit.cf");

                // supersedes: a `s[a..b]` view passes to a read-only `str` parameter with no copy.
                {
                    auto ast = cfire::frontend::parse_source("slice_view_to_str.cf", R"(package main
fn consume(s: str) -> i64 { return s.length() }
fn main() {
    full := "hello world"
    println("{}", consume(full[0..5]))
}
)");
                    require(ast.has_value(), "parse slice_view_to_str.cf");
                    if (ast.has_value()) {
                        auto checked = cfire::frontend::analyze(std::move(*ast));
                        require(checked.has_value(), "a slice view is accepted by a read-only str parameter");
                    }
                }

                // Reject `shared(v)` constructor syntax in Sema with fix-it pointing to `make(shared[T], v)`
                require_sema_error(R"(package main
type Box struct {
    v: i64
}
fn main() {
    b := shared(Box{v: 1})
    println("{}", b.v)
}
)", "cfire/INVALID-SMART-PTR-CTOR", "bad_shared_ctor.cf");

                // Multi-package type & function mangling, interpolation,
                // JSON default tags, JSON non-serializable struct guard,
                // [][]str push, #line directives, negative struct defaults,
                // nested scope.spawn, and smart-pointer auto-deref
                auto r3_dir = cf_tmp.subpath("round3");
                auto pkg_a_dir = r3_dir / "pkga";
                auto pkg_b_dir = r3_dir / "pkgb";
                std::filesystem::create_directories(pkg_a_dir);
                std::filesystem::create_directories(pkg_b_dir);
                (void)cfire::fs::write_text(pkg_a_dir / "a.cf", R"CF(package pkga
pub type Record struct {
    id: i64
}
pub fn make_rec() -> Record {
    return Record{id: 10}
}
)CF");
                (void)cfire::fs::write_text(pkg_b_dir / "b.cf", R"CF(package pkgb
pub type Record struct {
    id: i64
}
pub fn make_rec() -> Record {
    return Record{id: 20}
}
)CF");

                auto round3_cf = cf_tmp.file("round3/round3_suite.cf", R"CF(package main

import "core:json"
import "core:os"
import "core:sync"
import "./pkga" as pa
import "./pkgb" as pb

// Negative default values in struct fields
// `default:"..."` tags honored by json.parse when key is absent or null
type EndpointConfig struct {
    host: str `json:"host" default:"127.0.0.1"`
    port: i32 = -1 `json:"port" default:"2222"`
    bias: f64 = -0.5 `json:"bias"`
    enabled: bool `json:"enabled" default:"true"`
}

// Struct holding non-serializable handle (`sync.Mutex`) alongside `ext:json` import
type RuntimeHolder struct {
    name: str
    mu: sync.Mutex
}

type SharedCounter struct {
    count: i64
}

fn (c: SharedCounter) doubled() -> i64 {
    return c.count * 2
}

fn borrow_slice(v: str) -> i64 {
    return v.length()
}

test "upstream round 3 language, json, concurrency, and smart-ptr suite" {
    // Colliding struct and function names across two imported packages
    ra := pa.make_rec()
    rb := pb.make_rec()
    assert_eq(ra.id + rb.id, 30)

    // os.getenv returns optional str? directly
    env_val := os.getenv("CFIRE_NONEXISTENT_VAR_999") or "fallback_val"
    assert_eq(env_val, "fallback_val")
    assert(os.getpid() > 0)

    // s.index_of / s.last_index_of and zero-copy &str slice view + explicit str(...) copy
    addr := "10.0.0.1:8022"
    colon := addr.index_of(":") or 0
    last_dot := addr.last_index_of(".")
    assert_eq(colon, 8)
    assert_eq(last_dot, 6)
    host_view := addr[0..usize(colon)]
    assert_eq(borrow_slice(host_view), 8)
    owned_host := str(addr[0..usize(colon)])
    assert_eq(owned_host, "10.0.0.1")

    // String interpolation with package call and slice expression
    interp := "host={addr[0..usize(colon)]} a={pa.make_rec().id}"
    assert_eq(interp, "host=10.0.0.1 a=10")

    // Negative struct field defaults and JSON `default:"..."` tags on missing/null keys
    def_ep := EndpointConfig{}
    assert_eq(def_ep.port, -1)
    assert(def_ep.bias == -0.5)

    parsed_ep := try json.parse[EndpointConfig](`{"port": null}`)
    assert_eq(parsed_ep.host, "127.0.0.1")
    assert_eq(parsed_ep.port, 2222)
    assert_eq(parsed_ep.enabled, true)

    // Pushing slice literal into [][]str
    mut rows: [][]str = []
    rows.push(["col1", "col2"])
    rows.push(["col3"])
    assert_eq(rows.length(), 2)
    assert_eq(rows[0][1], "col2")

    // make(shared[T], v) and make(own[T], v) with auto-deref on.field and.method
    sc := make(shared[SharedCounter], SharedCounter{count: 21})
    assert_eq(sc.count, 21)
    assert_eq(sc.doubled(), 42)
    oc := make(own[SharedCounter], SharedCounter{count: 9})
    assert_eq(oc.count, 9)
    assert_eq(oc.doubled(), 18)

    // Nested scope.spawn inside async.scope
    ch := make(sync.Channel[i64], 4)
    async.scope(2) |scope| {
        scope.spawn(|| {
            scope.spawn(|| {
                ch.send(100)
            })
            ch.send(23)
        })
    }
    assert_eq(ch.length(), 2)
    v1 := ch.try_recv() or 0
    v2 := ch.try_recv() or 0
    assert_eq(v1 + v2, 123)
}
)CF");
                run_cfire(std::format("test \"{}\"", round3_cf.string()))
                    .assert_ok("round 3 upstream suite passes");

                // Test file using `import cpp` is automatically exempted from FD leak canary
                (void)cf_tmp.file("cpp_fd_exempt/leak_helper.hpp", R"HPP(#pragma once
#include <cstdio>
inline void leak_one_fd() {
#if defined(_WIN32)
    std::FILE* fp = std::fopen("NUL", "r");
#else
    std::FILE* fp = std::fopen("/dev/null", "r");
#endif
    (void)fp;
}
)HPP");
                auto cpp_fd_cf = cf_tmp.file("cpp_fd_exempt/cpp_fd_exempt_test.cf", R"CF(package main
import cpp "leak_helper.hpp"
test "cpp import exempts fd leak canary" {
    cpp.leak_one_fd()
}
)CF");
                run_cfire(std::format("test \"{}\"", cpp_fd_cf.string()))
                    .assert_ok("test suite with `import cpp` is automatically exempted from FD leak canary");

                require(has_cat_fn("core:fs", "rename") && has_cat_fn("core:os", "getpid") &&
                        has_cat_fn("ext:crypto/sodium", "blake2b") && has_cat_fn("ext:crypto/sodium", "derive_subkey") &&
                        has_cat_fn("ext:webui", "App.set_tray") && has_cat_fn("ext:webui", "App.add_tray_item") &&
                        has_cat_fn("ext:webui", "App.hide_window") && has_cat_fn("ext:webui", "App.show_window") &&
                        has_cat_fn("ext:webui", "App.set_hide_on_close"),
                        "Round 3 catalog entries present in stdlib_catalog");

                // ──: Pydantic AI Capabilities (`validate:"..."`, `ai.Agent`, `ai.mock`, MCP tool sharing) ──
                {
                    // 1. Sema compile-time validation of `validate:"..."` struct tags
                    require_sema_error(R"CF(package main
type BadRange struct {
    score: i64 `validate:"min=10,max=2"`
}
fn main() {}
)CF", "cfire/INVALID-STRUCT-TAG", "bad_validate_range.cf");

                    require_sema_error(R"CF(package main
type BadType struct {
    name: str `validate:"min=1"`
}
fn main() {}
)CF", "cfire/INVALID-STRUCT-TAG", "bad_validate_type.cf");

                    require_sema_error(R"CF(package main
type BadEnum struct {
    code: i64 `validate:"oneof=a|b"`
}
fn main() {}
)CF", "cfire/INVALID-STRUCT-TAG", "bad_validate_enum.cf");

                    // 2. End-to-end test of validate:"...", ai.Agent, ai.mock, MCP tool sharing, and self-correction loops
                    auto agent_val_test = cf_tmp.file("agent_validation/agent_test.cf", R"CF(package main

import "core:json"
import "ext:ai"

type TicketSpec struct {
    title:    str   `json:"title"    validate:"non_empty,max_len=40"`
    severity: i64   `json:"severity" validate:"min=1,max=5"`
    env:      str   `json:"env"      validate:"oneof=dev|staging|prod"`
    tags:     []str `json:"tags"     validate:"min_len=1,max_len=3"`
}

type LookupArgs struct {
    service: str `json:"service" validate:"non_empty"`
}

type ServiceInfo struct {
    owner:   str `json:"owner"`
    healthy: bool `json:"healthy"`
}

test "validate struct tags and Agent self-correction" {
    // 1. JSON Schema includes validation keywords
    schema := json.schema[TicketSpec]()
    assert(schema.contains("\"minimum\":1"))
    assert(schema.contains("\"maximum\":5"))
    assert(schema.contains("\"minLength\":1"))
    assert(schema.contains("\"maxLength\":40"))
    assert(schema.contains("\"enum\":[\"dev\",\"staging\",\"prod\"]"))

    // 2. json.parse[T] enforces validate:"..." rules at runtime
    valid_t := try json.parse[TicketSpec]("{\"title\":\"DB spike\",\"severity\":2,\"env\":\"prod\",\"tags\":[\"db\"]}")
    assert_eq(valid_t.title, "DB spike")
    assert_eq(valid_t.severity, 2)

    bad_max := json.parse[TicketSpec]("{\"title\":\"DB spike\",\"severity\":9,\"env\":\"prod\",\"tags\":[\"db\"]}") or TicketSpec{severity: -1}
    assert_eq(bad_max.severity, -1)

    bad_enum := json.parse[TicketSpec]("{\"title\":\"DB spike\",\"severity\":2,\"env\":\"qa\",\"tags\":[\"db\"]}") or TicketSpec{severity: -1}
    assert_eq(bad_enum.severity, -1)

    // 3. Multi-turn Agent + MCP tool sharing + struct tool returns + self-correction
    mut mcp := make(ai.McpServer, "ops-mcp", "1.0.0")
    mcp.register_tool[LookupArgs]("lookup_service", "Lookup service metadata", |args: LookupArgs| -> ServiceInfo! {
        return ServiceInfo{owner: "team-" + args.service, healthy: false}
    })

    mut step := 0
    client := ai.mock(|msgs: []ai.Message, tools: []ai.Tool| -> ai.ChatResponse! {
        step += 1
        assert_eq(tools.length(), 2)
        if step == 1 {
            // First try calling lookup_service with empty service (triggers tool validation retry!)
            mut r1 := ai.ChatResponse{}
            r1.tool_calls.push(ai.ToolCall{id: "c1", name: "lookup_service", arguments_json: "{\"service\":\"\"}"})
            return r1
        }
        if step == 2 {
            // Verify agent recorded error tool_result and now call with valid argument + action tool
            assert(msgs[msgs.length() - 1].is_error)
            mut r2 := ai.ChatResponse{}
            r2.tool_calls.push(ai.ToolCall{id: "c2", name: "lookup_service", arguments_json: "{\"service\":\"payments\"}"})
            r2.tool_calls.push(ai.ToolCall{id: "c3", name: "cluster_region", arguments_json: "{}"})
            return r2
        }
        if step == 3 {
            // Return JSON that violates custom validator (severity=4 when prod requires <= 2)
            return ai.ChatResponse{text: "{\"title\":\"payments outage\",\"severity\":4,\"env\":\"prod\",\"tags\":[\"ops\"]}"}
        }
        // Self-corrected final JSON
        return ai.ChatResponse{text: "{\"title\":\"payments outage\",\"severity\":1,\"env\":\"prod\",\"tags\":[\"ops\"]}"}
    })

    mut agent := make(ai.Agent, client, "mock-llm", "You are an incident responder.")
    agent.use_mcp(mcp)
    agent.register_tool_action("cluster_region", "Returns active region", || -> str! {
        return "us-east-1"
    })

    ticket := try agent.run_struct_validated[TicketSpec]("Triage payments", |t: TicketSpec| -> void! {
        if t.env == "prod" && t.severity > 2 {
            return error("prod incidents must have severity <= 2")
        }
    })
    assert_eq(ticket.title, "payments outage")
    assert_eq(ticket.severity, 1)
    assert_eq(ticket.env, "prod")
    assert_eq(step, 4)
    assert(agent.history().length() >= 6)

    // 4.: Stateful ai.local default_model, embed(text), and detect_language(text)
    mut local_ai := ai.local()
    assert_eq(local_ai.model(), "local")
    vec := try local_ai.embed("stateful client embedding")
    assert(vec.length() >= 128)
    assert_eq(local_ai.detect_language("Bonjour tout le monde"), "fr")
}
)CF");
                    run_cfire(std::format("test \"{}\"", agent_val_test.string()))
                        .assert_ok("validate tags, Agent multi-turn tool loop, MCP tool sharing, and self-correction pass");

                    require(has_cat_fn("ext:ai", "local") && has_cat_fn("ext:ai", "mock") &&
                            has_cat_fn("ext:ai", "mock_sequence") && has_cat_fn("ext:ai", "Agent.make") &&
                            has_cat_fn("ext:ai", "Client.ocr") && has_cat_fn("ext:ai", "Client.detect_language") &&
                            has_cat_fn("ext:ai", "Client.set_model") && has_cat_fn("ext:ai", "Client.model") &&
                            !has_cat_fn("ext:ai", "embed") && !has_cat_fn("ext:ai", "ocr") &&
                            has_cat_fn("ext:ai", "Agent.run") && has_cat_fn("ext:ai", "Agent.run_struct") &&
                            has_cat_fn("ext:ai", "Agent.run_struct_validated") && has_cat_fn("ext:ai", "Agent.use_mcp"),
                            "Agent, mock, and stateful Client catalog entries present in stdlib_catalog");

                    // Sema rejects top-level ai.embed, ai.embed_image, ai.ocr, ai.detect_language
                    require_sema_error(R"CF(package main
import "ext:ai"
fn main() -> void! {
    _ = try ai.embed("local", "hello")
}
)CF", "cfire/DEPRECATED-API", "deprecated_ai_embed.cf");

                    require_sema_error(R"CF(package main
import "ext:ai"
fn main() -> void! {
    _ = try ai.ocr("receipt.png")
}
)CF", "cfire/DEPRECATED-API", "deprecated_ai_ocr.cf");

                    // ──: Unified I/O Architecture (fs, os, net, cli, ssh) & Auto-Fix Verification ──
                    {
                        auto io_suite_test = cf_tmp.file("io_suite/io_suite_test.cf", R"CF(package main

import "core:fs"
import "core:net"
import "core:os"

fn can_connect_unlistening() -> bool {
    _ = net.connect("127.0.0.1", 59997) or err {
        return false
    }
    return true
}

test "unified fs, os.pipe, net.socketpair, and fail-closed tcp" {
    // 1. One-shot core:fs text & bytes symmetry + metadata helpers
    try fs.write_text("io_t.txt", "alpha")
    try fs.append_text("io_t.txt", "-beta")
    assert(fs.is_file("io_t.txt"))
    assert(!fs.is_dir("io_t.txt"))
    assert_eq(try fs.file_size("io_t.txt"), u64(10))
    assert_eq(try fs.read_text("io_t.txt"), "alpha-beta")

    try fs.copy_file("io_t.txt", "io_t_copy.txt")
    try fs.append_bytes("io_t_copy.txt", []byte("!"))
    raw_b := try fs.read_bytes("io_t_copy.txt")
    assert_eq(str(raw_b), "alpha-beta!")
    try fs.remove("io_t.txt")
    try fs.remove("io_t_copy.txt")

    // 2. Streaming fs.File symmetry
    mut f := try fs.open("stream_io.txt", fs.OpenMode::Write)
    assert(!f.is_tty())
    _ = try f.write_text("hdr:hello\nline2\n")
    _ = try f.write_bytes([]byte("line3"))
    try f.flush()
    f.close()

    mut rf := try fs.open("stream_io.txt", fs.OpenMode::Read)
    hdr := try rf.read_text_until(":", 32)
    assert_eq(hdr, "hdr:")
    ex := try rf.read_exact(5)
    assert_eq(str(ex), "hello")
    _ = rf.read_line()
    l2 := rf.read_line() or ""
    assert_eq(l2, "line2")
    l3 := rf.read_line() or ""
    assert_eq(l3, "line3")
    assert(rf.read_line() == none)
    rf.close()
    try fs.remove("stream_io.txt")

    // 3. RAII os.pipe() returning (fs.File, fs.File)! and os.stdout()/stderr()
    assert_eq(os.stdout().fd(), 1)
    assert_eq(os.stderr().fd(), 2)
    (mut pr, mut pw) := try os.pipe()
    _ = try pw.write_text("pipe-line-1\npipe-line-2\n")
    pw.close()
    assert(pr.poll(20))
    plines := try pr.read_lines()
    pr.close()
    assert_eq(plines.length(), 2)
    assert_eq(plines[0], "pipe-line-1")
    assert_eq(plines[1], "pipe-line-2")

    // 4. RAII net.socketpair() returning (net.TcpConn, net.TcpConn)! & fail-closed connect_tcp
    (mut sa, mut sb) := try net.socketpair()
    _ = try sa.write_text("PING:42\n")
    assert(sb.poll(20))
    prefix := try sb.read_bytes_until(byte(58), 16)
    assert_eq(str(prefix), "PING:")
    rest := sb.read_line() or ""
    assert_eq(rest, "42")
    sa.close()
    sb.close()
    assert(!sa.is_open())

    assert(!can_connect_unlistening())
}
)CF");
                        run_cfire(std::format("test \"{}\"", io_suite_test.string()))
                            .assert_ok("unified fs, os.pipe, net.socketpair, and fail-closed tcp pass");

                        auto fix_io_cf = cf_tmp.file("io_suite/fix_io.cf", R"CF(package main

import "core:fs"
import "core:net"

fn demo(mut f: fs.File, mut c: net.TcpConn) -> void! {
    _ = try fs.read_all("a.bin")
    try fs.write_all("a.bin", []byte("x"))
    _ = try f.write_str("hi")
    _ = try c.read_str(64)
}

fn main() {}
)CF");
                        run_cfire(std::format("fix \"{}\"", fix_io_cf.string()))
                            .assert_ok("cfire fix rewrites deprecated I/O calls");
                        auto fixed_io_src = cfire::fs::read_text(fix_io_cf).value_or("");
                        require(fixed_io_src.contains("fs.read_bytes(\"a.bin\")") &&
                                fixed_io_src.contains("fs.write_bytes(\"a.bin\"") &&
                                fixed_io_src.contains("f.write_text(\"hi\")") &&
                                fixed_io_src.contains("c.read_text(64)"),
                                std::format("expected auto-fixed I/O methods, got:\n{}", fixed_io_src));

                        // COLL-01: `cfire fix` migrates `map[K]V` -> `collections.Map[K, V]` (+ auto import)
                        // and `collections.Set[str]{}` -> `make(collections.Set[str])`.
                        {
                            auto coll_fix_cf = cf_tmp.file("coll_fix/main.cf", R"CF(package main

fn main() {
    mut m: map[str]i64 = make(map[str]i64)
    m["a"] = 1
    mut s := collections.Set[str]{}
    s.insert("x")
    assert_eq(m["a"] + s.length(), 2)
}
)CF");
                            run_cfire(std::format("fix \"{}\"", coll_fix_cf.string()))
                                .assert_ok("COLL-01: cfire fix rewrites deprecated map and brace container syntax");
                            auto fixed_coll = cfire::fs::read_text(coll_fix_cf).value_or("");
                            require(fixed_coll.contains("import \"core:collections\"") &&
                                    fixed_coll.contains("collections.Map[str, i64]") &&
                                    fixed_coll.contains("make(collections.Map[str, i64])") &&
                                    fixed_coll.contains("make(collections.Set[str])") &&
                                    !fixed_coll.contains("map["),
                                    std::format("COLL-01: expected migrated collections source, got:\n{}", fixed_coll));
                            run_cfire(std::format("check \"{}\"", coll_fix_cf.string()))
                                .assert_ok("COLL-01: fixed source checks cleanly");
                        }

                        // GUARD-01: Unbounded recursion caught cleanly by stack-overflow / crash guard (default `cfire run` + `cfire test`, unmangled + relative .cf file:line)
                        {
                            auto stack_cf = cf_tmp.file("guard_stack/main.cf", R"CF(package main

fn blow_stack(n: i64) -> i64 {
    if n < 0 { return 0 }
    mut buf: [512]i64
    buf[0] = n
    black_box(buf[0])
    return n + blow_stack(n + 1)
}

test "stack overflow" {
    v := blow_stack(1)
    assert(v > 0)
}

fn main() {
    v := blow_stack(1)
    println("{}", v)
}
)CF");
                            auto r_run = run_cfire(std::format("run \"{}\"", stack_cf.string()));
                            require(r_run.exit_code != 0 &&
                                    r_run.output.contains("blow_stack") &&
                                    r_run.output.contains("backtrace:") &&
                                    !r_run.output.contains("_Z10blow_stack") &&
                                    !r_run.output.contains("_sigtramp"),
                                    std::format("GUARD-01 run: expected unmangled blow_stack backtrace (rc={}), got:\n{}", r_run.exit_code, r_run.output));
                            require(!r_run.output.contains(cf_tmp.path.string()),
                                    std::format("GUARD-01 run: full temp path leaked in output:\n{}", r_run.output));

                            auto r_test = run_cfire(std::format("test --no-cache \"{}\"", stack_cf.string()));
                            require(r_test.exit_code != 0 &&
                                    r_test.output.contains("blow_stack") &&
                                    r_test.output.contains("backtrace:") &&
                                    !r_test.output.contains("_Z10blow_stack") &&
                                    !r_test.output.contains("_sigtramp"),
                                    std::format("GUARD-01 test: expected unmangled blow_stack backtrace (rc={}), got:\n{}", r_test.exit_code, r_test.output));
                            require(!r_test.output.contains(cf_tmp.path.string()),
                                    std::format("GUARD-01 test: full temp path leaked in output:\n{}", r_test.output));
                        }

                        // Shared watchdog timeout budget across GUARD-02 and GUARD-05 (parallel Windows VM startup).
#if defined(_WIN32)
                        constexpr int kGuardTimeoutSec = 3;
#else
                        constexpr int kGuardTimeoutSec = 1;
#endif

                        // GUARD-02: Watchdog enforces `--timeout` on infinite loops for both `cfire test` and `cfire run`, capturing live backtrace
                        {
                            auto hang_cf = cf_tmp.file("guard_timeout/main.cf", R"CF(package main

fn spin_forever() -> i64 {
    mut x: i64 = 0
    for {
        x += 1
        black_box(x)
    }
    return x
}

test "hang" {
    assert(spin_forever() > 0)
}

fn main() {
    println("{}", spin_forever())
}
)CF");
                            auto r_test = run_cfire(std::format("test --no-cache --timeout {} \"{}\"", kGuardTimeoutSec, hang_cf.string()));
                            require(r_test.exit_code == 124 &&
                                    r_test.output.contains("timed out") &&
                                    r_test.output.contains("hang"),
                                    std::format("GUARD-02 test: expected timeout exit 124 + active test 'hang' (rc={}), got:\n{}", r_test.exit_code, r_test.output));
#if !defined(__SANITIZE_THREAD__)
                            require(!r_test.output.contains("_Z12spin_forever") && !r_test.output.contains("_sigtramp"),
                                    std::format("GUARD-02 test: expected unmangled backtrace without raw _Z/_sigtramp:\n{}", r_test.output));
#endif

                            auto r_run = run_cfire(std::format("run --timeout {} \"{}\"", kGuardTimeoutSec, hang_cf.string()));
                            require(r_run.exit_code == 124 &&
                                    r_run.output.contains("timed out"),
                                    std::format("GUARD-02 run: expected timeout exit 124 (rc={}), got:\n{}", r_run.exit_code, r_run.output));
                        }

                        // GUARD-03: Watchdog enforces `--mem-limit` on runaway physical allocations and emits clean trace
                        {
                            auto oom_cf = cf_tmp.file("guard_oom/main.cf", R"CF(package main

fn eat_mem() {
    mut chunks := make([][]byte)
    for i in 0..2048 {
        mut b := make([]byte, 1024 * 1024)
        mut j := 0
        for j < b.length() {
            b[j] = byte(1)
            j += 4096
        }
        chunks.push(b)
        black_box(i + chunks.length())
    }
}

test "oom" {
    eat_mem()
}

fn main() {}
)CF");
                            auto r_oom = run_cfire(std::format("test --no-cache --mem-limit 48 --timeout 15 \"{}\"", oom_cf.string()));
                            require(r_oom.exit_code != 0 &&
                                    (r_oom.exit_code == 137 || r_oom.output.contains("memory limit") || r_oom.output.contains("out of memory") || r_oom.output.contains("oom")),
                                    std::format("GUARD-03: expected OOM / mem-limit failure (rc={}), got:\n{}", r_oom.exit_code, r_oom.output));
                            require(!r_oom.output.contains("_Z7eat_mem") && !r_oom.output.contains("_sigtramp"),
                                    std::format("GUARD-03: expected unmangled backtrace without raw _Z/_sigtramp:\n{}", r_oom.output));
                        }

                        // GUARD-04: Zero-alloc cfire symbol demangler covers functions, packages, methods, ctors, closures, and test fns
                        {
                            using cfire::detail::demangle::demangle_cfire_symbol_str;
                            require(demangle_cfire_symbol_str("_Z25generate_all_sequences_p2RKNSt3__16vectorIxNS_9allocatorIxEEEE") == "generate_all_sequences_p2",
                                    "GUARD-04: basic top-level Itanium symbol");
                            require(demangle_cfire_symbol_str("__Z20cfire_pkg_math__stepx") == "math.step",
                                    "GUARD-04: Mach-O prefixed package fn");
                            require(demangle_cfire_symbol_str("_Z31cfire_pkg_math__cfire_ctor_Gridi") == "math.Grid.make",
                                    "GUARD-04: package ctor");
                            require(demangle_cfire_symbol_str("_Z17cfire_method_stepR4Gridi") == "Grid.step",
                                    "GUARD-04: method with receiver type");
                            require(demangle_cfire_symbol_str("_Z14cfire_ctor_Fooi") == "Foo.make",
                                    "GUARD-04: top-level ctor");
                            require(demangle_cfire_symbol_str("_ZZ5part2ENK3$_0clEv") == "part2 (closure)",
                                    "GUARD-04: closure inside cfire fn");
                            require(demangle_cfire_symbol_str("_Z14__cfire_test_0v", "part 2") == "test \"part 2\"",
                                    "GUARD-04: test runner block symbol");
                            require(cfire::detail::demangle::is_internal_bt_frame("_sigtramp") &&
                                    cfire::detail::demangle::is_internal_bt_frame("main (closure)"),
                                    "GUARD-04: internal frame filter");
                        }

                        // GUARD-05: Unbuffered stdout flushes short partial output immediately in `cfire test` and supervised `cfire run` even on timeout
                        {
                            auto live_cf = cf_tmp.file("guard_live_flush/main.cf", R"CF(package main

fn spin() -> i64 {
    mut x: i64 = 0
    for {
        x += 1
        black_box(x)
    }
    return x
}

test "live_flush" {
    print("LIVE_FLUSH_TEST_PING")
    assert(spin() > 0)
}

fn main() {
    print("LIVE_FLUSH_RUN_PING")
    _ = spin()
}
)CF");
                            auto r_test = run_cfire(std::format("test --no-cache --timeout {} \"{}\"", kGuardTimeoutSec, live_cf.string()));
                            require(r_test.exit_code == 124 && r_test.output.contains("LIVE_FLUSH_TEST_PING"),
                                    std::format("GUARD-05 test: expected unbuffered partial stdout before timeout (rc={}), got:\n{}", r_test.exit_code, r_test.output));
                            auto r_run = run_cfire(std::format("run --timeout {} \"{}\"", kGuardTimeoutSec, live_cf.string()));
                            require(r_run.exit_code == 124 && r_run.output.contains("LIVE_FLUSH_RUN_PING"),
                                    std::format("GUARD-05 run: expected unbuffered partial stdout before timeout (rc={}), got:\n{}", r_run.exit_code, r_run.output));
                        }

                        // ERRTRACE-01: Error propagation prints collapsed relative `.cf` origin + `try` stack trace without full temp prefix
                        {
                            auto trace_cf = cf_tmp.file("err_trace/main.cf", R"CF(package main

fn leaf() -> i64! {
    return error("trace boom")
}

fn middle() -> i64! {
    v := try leaf()
    return v + 1
}

test "trace test" {
    v := try middle()
    assert(v > 0)
}

fn main() {
    v := try middle()
    println("{}", v)
}
)CF");
                            auto r_run = run_cfire(std::format("run \"{}\"", trace_cf.string()));
                            require(r_run.exit_code != 0 &&
                                    r_run.output.contains("trace boom") &&
                                    r_run.output.contains("in leaf") &&
                                    r_run.output.contains("in middle") &&
                                    r_run.output.contains("in main") &&
                                    r_run.output.contains("at main.cf:") &&
                                    !r_run.output.contains(cf_tmp.path.string()),
                                    std::format("ERRTRACE-01 run: expected collapsed relative trace (rc={}), got:\n{}", r_run.exit_code, r_run.output));

                            auto r_test = run_cfire(std::format("test --no-cache \"{}\"", trace_cf.string()));
                            require(r_test.exit_code != 0 &&
                                    r_test.output.contains("trace boom") &&
                                    r_test.output.contains("in leaf") &&
                                    r_test.output.contains("in middle") &&
                                    r_test.output.contains("main.cf:") &&
                                    !r_test.output.contains(cf_tmp.path.string()),
                                    std::format("ERRTRACE-01 test: expected collapsed relative trace (rc={}), got:\n{}", r_test.exit_code, r_test.output));
                        }

                        // ERRTRACE-02: Multi-file project (build.cf + subdirs + vendor/ + external sibling lib + std::source_location slice panic) collapses paths
                        {
                            cf_tmp.file("err_proj/extlib/build.cf", R"CF(package build
)CF");
                            cf_tmp.file("err_proj/extlib/util.cf", R"CF(package extlib

pub fn ext_fail() -> i64! {
    return error("extlib failure")
}
)CF");
                            cf_tmp.file("err_proj/app/build.cf", R"CF(package build

import "core:build"

app := build.Executable{
    name: "app",
    entry: "main.cf",
}
)CF");
                            cf_tmp.file("err_proj/app/src/helper/helper.cf", R"CF(package helper

import "../../../extlib" as extlib
import "../../vendor/myvend" as myvend

pub fn run_helper(mode: i64) -> i64! {
    if mode == 1 {
        return try extlib.ext_fail()
    }
    return try myvend.vend_fail()
}
)CF");
                            cf_tmp.file("err_proj/app/vendor/myvend/v.cf", R"CF(package myvend

pub fn vend_fail() -> i64! {
    return error("vendored failure")
}
)CF");
                            auto app_main = cf_tmp.file("err_proj/app/main.cf", R"CF(package main

import "core:os"
import "./src/helper" as helper

fn main() {
    args := os.args()
    if args.length() > 1 && args[1] == "vend" {
        _ = try helper.run_helper(2)
    } else if args.length() > 1 && args[1] == "slice" {
        xs := [10, 20]
        _ = xs[1..5]
    } else {
        _ = try helper.run_helper(1)
    }
}
)CF");
                            auto r_ext = run_cfire(std::format("run \"{}\"", app_main.string()));
                            require(r_ext.exit_code != 0 &&
                                    r_ext.output.contains("extlib/util.cf:") &&
                                    r_ext.output.contains("src/helper/helper.cf:") &&
                                    r_ext.output.contains("main.cf:") &&
                                    !r_ext.output.contains(cf_tmp.path.string()) &&
                                    !r_ext.output.contains("../"),
                                    std::format("ERRTRACE-02 ext: expected extlib/util.cf + src/helper/helper.cf + main.cf (rc={}), got:\n{}", r_ext.exit_code, r_ext.output));

                            auto r_vend = run_cfire(std::format("run \"{}\" -- vend", app_main.string()));
                            require(r_vend.exit_code != 0 &&
                                    r_vend.output.contains("vendor/myvend/v.cf:") &&
                                    r_vend.output.contains("src/helper/helper.cf:") &&
                                    !r_vend.output.contains(cf_tmp.path.string()),
                                    std::format("ERRTRACE-02 vend: expected vendor/myvend/v.cf (rc={}), got:\n{}", r_vend.exit_code, r_vend.output));

                            auto r_slice = run_cfire(std::format("run \"{}\" -- slice", app_main.string()));
                            require(r_slice.exit_code != 0 &&
                                    r_slice.output.contains("main.cf:") &&
                                    !r_slice.output.contains(cf_tmp.path.string()),
                                    std::format("ERRTRACE-02 slice source_location: expected collapsed main.cf (rc={}), got:\n{}", r_slice.exit_code, r_slice.output));
                        }

                        // DEMANGLE-01: Post-hoc `cfire demangle` decodes mangled symbols, pasted logs, and `--bin <exe>` offsets
                        {
                            run_cfire("demangle \"_Z25generate_all_sequences_p2RKNSt3__16vectorIxNS_9allocatorIxEEEE\"")
                                .assert_ok("DEMANGLE-01 single symbol")
                                .assert_contains("generate_all_sequences_p2", "DEMANGLE-01 demangles symbol arg");

                            auto log_file = cf_tmp.file("demangle_test/crash.log",
                                "0   app  0x0000000102a418bc __Z20cfire_pkg_math__stepx + 44\n"
                                "1   app  0x0000000102a41900 _Z17cfire_method_stepR4Gridi + 12\n");
                            run_cfire(std::format("demangle \"{}\"", log_file.string()))
                                .assert_ok("DEMANGLE-01 log file")
                                .assert_contains("math.step", "DEMANGLE-01 demangles package fn inside crash log")
                                .assert_contains("Grid.step", "DEMANGLE-01 demangles method inside crash log");

                            auto dm_cf = cf_tmp.file("demangle_test/crash.cf", R"CF(package main

fn inner_boom(x: i64) -> i64 {
    if x < 0 { return 0 }
    return 1 + inner_boom(x + 1)
}

fn main() {
    println("{}", inner_boom(1))
}
)CF");
                            const char* bin_ext =
#if defined(_WIN32)
                                ".exe";
#else
                                "";
#endif
                            auto built_exe = cf_tmp.path / std::format("demangle_test/crash_app{}", bin_ext);
                            run_cfire(std::format("build --debug -o \"{}\" \"{}\"", built_exe.string(), dm_cf.string()))
                                .assert_ok("DEMANGLE-01 build debug exe");

                            int app_rc = -1;
                            std::string app_out = cfire::bridge::run_argv_capture({built_exe.string()}, app_rc);
                            require(app_rc != 0 && app_out.contains("backtrace:"),
                                    std::format("DEMANGLE-01 standalone binary should print backtrace (rc={}), got:\n{}", app_rc, app_out));
#if !defined(_WIN32)
                            require(app_out.contains("inner_boom"),
                                    std::format("DEMANGLE-01 standalone binary should print clean cfire name (rc={}), got:\n{}", app_rc, app_out));
#endif
                            require(app_out.contains("[+0x"),
                                    std::format("DEMANGLE-01 standalone binary should include [+0x...] main-exe offset, got:\n{}", app_out));
                            auto standalone_log = cf_tmp.file("demangle_test/standalone.log", app_out);
                            auto r_dm = run_cfire(std::format("demangle --bin \"{}\" --project-root \"{}\" \"{}\"",
                                built_exe.string(), dm_cf.parent_path().string(), standalone_log.string()));
                            r_dm.assert_ok("DEMANGLE-01 --bin resolution");
                            require(r_dm.output.contains("crash.cf:") && r_dm.output.contains("inner_boom"),
                                    std::format("DEMANGLE-01 --bin should resolve inner_boom (crash.cf:line) from [+0x...] offset, got:\n{}", r_dm.output));
                        }

                        // COLLECTIONS-FIX-01: `cfire fix --only cfire/RETIRED-API` rewrites legacy collections methods cleanly
                        {
                            auto col_legacy = cf_tmp.file("col_legacy_fix.cf", R"CF(package main

import "core:collections"

fn main() {
    mut s := make(collections.Set[i64])
    _ = s.len()
    _ = s.size()
    _ = s.empty()

    mut dq := make(collections.Deque[i64])
    dq.push_back(7)
    _ = dq.at(0)
    _ = dq.size()
    _ = dq.empty()
}
)CF");
                            run_cfire(std::format("fix --only cfire/RETIRED-API \"{}\"", col_legacy.string()))
                                .assert_ok("COLLECTIONS-FIX-01: cfire fix --only cfire/RETIRED-API succeeds");
                            run_cfire(std::format("check \"{}\"", col_legacy.string()))
                                .assert_ok("COLLECTIONS-FIX-01: fixed file passes cfire check cleanly");
                        }
                    }
                }
            }
        }
    }
}
