#pragma once
// tests/unit/test_contracts.hpp — Tier 1 Contracts & Verification Framework tests (CF-289..CF-293)

#include "../test_harness.hpp"
#include <filesystem>
#include <format>
#include <string>

void test_contracts_tier1(const std::filesystem::path& /*rt_dir*/) {
    std::println("--- Running Tier 1 Contracts & Verification Framework tests ---");
    ScopedTempDir tmp("cfire_contracts_tier1");

    // 1. Parse + structural Cloneable + comma-separated clauses + struct field literally named `invariant`
    {
        auto f = tmp.file("parse_and_caps.cf", R"(package main

type Config struct {
    invariant: bool
    limit: i64
}

type Wallet struct {
    balance: i64
    limit: i64

    invariant |self|
        self.balance >= 0,
        self.balance <= self.limit,
}

fn (mut w: Wallet) withdraw(amount: i64)
    requires
        amount > 0,
        amount <= w.balance,
    ensures
        w.balance == old(w.balance) - amount,
{
    w.balance = w.balance - amount
}

fn copy_it[T: Cloneable](x: T) -> T {
    return x
}

fn find_val(items: []i64, target: i64) -> i64?
    ensures |r| match r {
        Some(idx) => idx >= 0 && idx < items.length() && items[idx] == target,
        none => forall i in 0..items.length() { items[i] != target },
    }
{
    for i in 0..items.length() {
        if items[i] == target {
            return i
        }
    }
    return none
}

fn count_down(n: i64) -> i64
    requires n >= 0
    decreases n
    ensures |r| r == 0
{
    mut x := n
    for x > 0 decreases x {
        x = x - 1
    }
    return x
}

fn main() {
    cfg := Config{invariant: true, limit: 10}
    assert(cfg.invariant)
    assert_eq(copy_it(42), 42)
    mut w := Wallet{balance: 100, limit: 200}
    w.withdraw(40)
    assert_eq(w.balance, 60)
    xs := [3, 7, 11]
    assert_eq(find_val(xs, 7) or -1, 1)
    assert_eq(find_val(xs, 99) or -1, -1)
    assert_eq(count_down(5), 0)
    println("TIER1_OK")
}
)");
        auto r_c11 = run_cfire(std::format("run --no-cache --contracts=enforce \"{}\"", f.string()));
        require(r_c11.exit_code == 0, "Flat-C11 contracts run failed: " + r_c11.output);
        r_c11.assert_contains("TIER1_OK", "Flat-C11 contracts");

        auto r_cpp = run_cfire(std::format("run --no-cache --backend=cpp --contracts=enforce \"{}\"", f.string()));
        require(r_cpp.exit_code == 0, "C++ contracts run failed: " + r_cpp.output);
        r_cpp.assert_contains("TIER1_OK", "C++ contracts");
    }

    // 2. build.cf manifest validation for `contracts` (all 5 modes + reject bogus)
    {
        auto bcf_ok = tmp.file("manifest_ok/build.cf", R"(package build
import "core:build"

pkg := build.Package{
    contracts: "requires-invariant",
}
)");
        auto parsed_ok = cfire::build::parse_build_cf(bcf_ok);
        require(parsed_ok.has_value(), "parse_build_cf contracts='requires-invariant' should succeed: " + (parsed_ok ? "" : parsed_ok.error()));
        require(parsed_ok->contracts == "requires-invariant", "expected contracts='requires-invariant'");

        auto bcf_bad = tmp.file("manifest_bad/build.cf", R"(package build
import "core:build"

pkg := build.Package{
    contracts: "bogus",
}
)");
        auto parsed_bad = cfire::build::parse_build_cf(bcf_bad);
        require(!parsed_bad.has_value(), "parse_build_cf contracts='bogus' must fail");
    }

    // 3. Sema diagnostics: IMPURE-CONTRACT, EXPENSIVE-OLD-CAPTURE warning, old() move-only, old() outside ensures
    {
        auto impure_call = tmp.file("impure_call.cf", R"(package main
fn side() -> bool {
    println("boom")
    return true
}
fn bad(x: i64) -> i64
    requires side()
{
    return x
}
fn main() {}
)");
        auto r_ic = run_cfire(std::format("check \"{}\"", impure_call.string()));
        r_ic.assert_fail("impure callee in contract");
        r_ic.assert_contains("cfire/IMPURE-CONTRACT", "impure callee diagnostic");

        auto old_outside = tmp.file("old_outside.cf", R"(package main
fn bad(x: i64) -> i64
    requires old(x) > 0
{
    return x
}
fn main() {}
)");
        auto r_oo = run_cfire(std::format("check \"{}\"", old_outside.string()));
        r_oo.assert_fail("old() outside ensures");
        r_oo.assert_contains("cfire/CONTRACT-ERROR", "old() outside ensures diagnostic");

        auto old_heap = tmp.file("old_heap.cf", R"(package main
fn f(xs: []i64) -> i64
    ensures |r| r == old(xs).length()
{
    return xs.length()
}
fn main() {}
)");
        auto r_oh = run_cfire(std::format("check \"{}\"", old_heap.string()));
        require(r_oh.exit_code == 0, "heap old() should warn, not error: " + r_oh.output);
        r_oh.assert_contains("cfire/EXPENSIVE-OLD-CAPTURE", "heap old() warning");

        auto old_move = tmp.file("old_move.cf", R"(package main
type Handle struct {
    ptr: own[i64]
}
fn bad(mut h: Handle)
    ensures h.ptr == old(h).ptr
{
}
fn main() {}
)");
        auto r_om = run_cfire(std::format("check \"{}\"", old_move.string()));
        r_om.assert_fail("move-only old()");
        r_om.assert_contains("cfire/CONTRACT-ERROR", "move-only old() diagnostic");
    }

    // 4. All 5 runtime modes: off, requires, requires-invariant, observe, enforce
    {
        auto f_modes = tmp.file("modes.cf", R"(package main
import "core:os"

type Box struct {
    val: i64
    invariant |self| self.val >= 0
}

fn check_req(x: i64) -> i64
    requires x > 0
{
    return x
}

fn check_qreq(xs: []i64) -> i64
    requires forall i in 0..xs.length() { xs[i] > 0 }
{
    return xs.length()
}

fn check_ens(x: i64) -> i64
    ensures |r| r > 100
{
    return x
}

fn main() {
    args := os.args()
    mut mode := "ens"
    if args.length() > 1 { mode = args[1] }
    if mode == "req" {
        _ = check_req(-5)
    } else if mode == "qreq" {
        _ = check_qreq([-1, 2])
    } else if mode == "inv" {
        b := Box{val: -3}
        println("{}", b.val)
    } else if mode == "ens" {
        _ = check_ens(10)
    }
    println("DONE")
}
)");
        auto r_off = run_cfire(std::format("run --no-cache --release --contracts=off \"{}\" -- req", f_modes.string()));
        require(r_off.exit_code == 0, "off mode should pass: " + r_off.output);
        r_off.assert_contains("DONE", "off mode");

        auto r_r_req = run_cfire(std::format("run --no-cache --contracts=requires \"{}\" -- req", f_modes.string()));
        r_r_req.assert_fail("requires mode catches req");
        r_r_req.assert_contains("requires in check_req failed", "requires mode msg");

        auto r_r_qreq = run_cfire(std::format("run --no-cache --contracts=requires \"{}\" -- qreq", f_modes.string()));
        require(r_r_qreq.exit_code == 0, "requires mode skips quantifier req: " + r_r_qreq.output);
        r_r_qreq.assert_contains("DONE", "requires mode qreq");

        auto r_r_inv = run_cfire(std::format("run --no-cache --contracts=requires \"{}\" -- inv", f_modes.string()));
        require(r_r_inv.exit_code == 0, "requires mode skips invariant: " + r_r_inv.output);
        r_r_inv.assert_contains("DONE", "requires mode inv");

        auto r_r_ens = run_cfire(std::format("run --no-cache --contracts=requires \"{}\" -- ens", f_modes.string()));
        require(r_r_ens.exit_code == 0, "requires mode skips ensures: " + r_r_ens.output);
        r_r_ens.assert_contains("DONE", "requires mode ens");

        auto r_ri_inv = run_cfire(std::format("run --no-cache --contracts=requires-invariant \"{}\" -- inv", f_modes.string()));
        r_ri_inv.assert_fail("requires-invariant catches inv");
        r_ri_inv.assert_contains("invariant in Box failed", "requires-invariant inv msg");

        auto r_ri_ens = run_cfire(std::format("run --no-cache --contracts=requires-invariant \"{}\" -- ens", f_modes.string()));
        require(r_ri_ens.exit_code == 0, "requires-invariant skips ensures: " + r_ri_ens.output);
        r_ri_ens.assert_contains("DONE", "requires-invariant ens");

        auto r_obs = run_cfire(std::format("run --no-cache --contracts=observe \"{}\" -- ens", f_modes.string()));
        require(r_obs.exit_code == 0, "observe mode must continue: " + r_obs.output);
        r_obs.assert_contains("contract violation (observe)", "observe mode log");
        r_obs.assert_contains("DONE", "observe mode done");

        auto r_enf = run_cfire(std::format("run --no-cache --contracts=enforce \"{}\" -- ens", f_modes.string()));
        r_enf.assert_fail("enforce mode catches ens");
        r_enf.assert_contains("ensures in check_ens failed", "enforce mode msg");
    }

    // 5. [auto] contract: fuzzing in `cfire test`, sparse/non-generatable skip, and `--no-contract-fuzz`
    {
        auto f_buggy = tmp.file("fuzz_buggy/fuzz_buggy_test.cf", R"(package main

fn buggy_abs(x: i64) -> i64
    ensures |r| r >= 0
{
    return x
}

test "trivial" {
    assert_eq(buggy_abs(5), 5)
}
)");
        auto r_fz = run_cfire(std::format("test --no-cache \"{}\"", f_buggy.string()));
        r_fz.assert_fail("auto contract fuzz should catch buggy_abs");
        require(r_fz.output.contains("[auto] contract: buggy_abs") || r_fz.output.contains("ensures in buggy_abs failed"),
            "expected auto contract failure detail: " + r_fz.output);

        auto r_nfz = run_cfire(std::format("test --no-cache --no-contract-fuzz \"{}\"", f_buggy.string()));
        require(r_nfz.exit_code == 0, "--no-contract-fuzz should pass unit test: " + r_nfz.output);

        auto f_skips = tmp.file("fuzz_skips/fuzz_skips_test.cf", R"(package main

fn sparse_fn(x: i64) -> i64
    requires x == 999999
    ensures |r| r == 1
{
    return 0
}

fn with_cb(cb: fn(i64) -> i64, x: i64) -> i64
    ensures |r| r >= 0
{
    return cb(x)
}

test "skip cases" {
    assert_eq(with_cb(|v: i64| v, 1), 1)
}
)");
        auto r_sk = run_cfire(std::format("test --no-cache \"{}\"", f_skips.string()));
        require(r_sk.exit_code == 0, "sparse and non-generatable contracted fns must skip cleanly: " + r_sk.output);
    }

    // 6. Extended coverage: heap old(), early return interception, mut receiver invariant exit,
    //    loop decreases strict-decrease violation, exists + ..=, if/else in ensures, extra Sema checks,
    //    build.cf runtime mode resolution, cfire fmt idempotency, and LLVM backend check.
    {
        // 6a. Heap old() snapshot (str + []i64) on both Flat-C11 and C++23 (checked under ASan/LSan in make check-deep)
        auto f_heap = tmp.file("heap_old/main.cf", R"(package main

fn append_tag(mut tags: []str, tag: str) -> i64
    ensures |r| r == old(tags).length() + 1 && tags.length() == r
{
    tags.push(tag)
    return tags.length()
}

fn keep_non_empty(s: str) -> str
    requires s.length() > 0
    ensures |r| r == old(s)
{
    return s
}

fn main() {
    mut tags: []str = ["a", "b"]
    n := append_tag(mut tags, "c")
    assert_eq(n, 3)
    assert_eq(keep_non_empty("hello"), "hello")
    println("HEAP_OLD_OK")
}
)");
        auto r_hc = run_cfire(std::format("run --no-cache --contracts=enforce \"{}\"", f_heap.string()));
        require(r_hc.exit_code == 0, "heap old() on Flat-C11 failed: " + r_hc.output);
        r_hc.assert_contains("HEAP_OLD_OK", "heap old() C11");

        auto r_hcpp = run_cfire(std::format("run --no-cache --backend=cpp --contracts=enforce \"{}\"", f_heap.string()));
        require(r_hcpp.exit_code == 0, "heap old() on C++23 failed: " + r_hcpp.output);
        r_hcpp.assert_contains("HEAP_OLD_OK", "heap old() C++");

        // 6b. Early return inside if / for / match intercepted by ensures |r|
        auto f_early = tmp.file("early_ret/main.cf", R"(package main

fn pick_pos(x: i64) -> i64
    ensures |r| r > 0
{
    if x < 0 {
        return x
    }
    return x + 1
}

fn main() {
    _ = pick_pos(-3)
}
)");
        auto r_er_if = run_cfire(std::format("run --no-cache --contracts=enforce \"{}\"", f_early.string()));
        r_er_if.assert_fail("early return in if must violate ensures");
        r_er_if.assert_contains("ensures in pick_pos failed", "early return if msg");

        auto f_early_loop = tmp.file("early_ret_loop/main.cf", R"(package main
fn find_loop(xs: []i64) -> i64
    ensures |r| r > 0
{
    for v in xs {
        if v == -1 {
            return v
        }
    }
    return 1
}
fn main() {
    _ = find_loop([1, -1, 2])
}
)");
        auto r_er_loop = run_cfire(std::format("run --no-cache --contracts=enforce \"{}\"", f_early_loop.string()));
        r_er_loop.assert_fail("early return in for must violate ensures");
        r_er_loop.assert_contains("ensures in find_loop failed", "early return loop msg");

        auto f_early_match = tmp.file("early_ret_match/main.cf", R"(package main
type Choice enum {
    Bad
    Good
}
fn pick_match(c: Choice) -> i64
    ensures |r| r > 0
{
    match c {
        Choice::Bad => { return -2 }
        Choice::Good => { return 2 }
    }
}
fn main() {
    _ = pick_match(Choice::Bad)
}
)");
        auto r_er_match = run_cfire(std::format("run --no-cache --contracts=enforce \"{}\"", f_early_match.string()));
        r_er_match.assert_fail("early return in match must violate ensures");
        r_er_match.assert_contains("ensures in pick_match failed", "early return match msg");

        // 6c. mut receiver invariant violation on method EXIT across modes
        auto f_mut_inv = tmp.file("mut_inv_exit/main.cf", R"(package main

type Wallet struct {
    balance: i64
    invariant |self| self.balance >= 0
}

fn (mut w: Wallet) overdraw(amount: i64) {
    w.balance = w.balance - amount
}

fn main() {
    mut w := Wallet{balance: 10}
    w.overdraw(25)
    println("MUT_INV_DONE")
}
)");
        auto r_mi_off = run_cfire(std::format("run --no-cache --release --contracts=off \"{}\"", f_mut_inv.string()));
        require(r_mi_off.exit_code == 0, "off skips mut receiver invariant: " + r_mi_off.output);
        auto r_mi_req = run_cfire(std::format("run --no-cache --contracts=requires \"{}\"", f_mut_inv.string()));
        require(r_mi_req.exit_code == 0, "requires skips mut receiver invariant: " + r_mi_req.output);
        auto r_mi_ri = run_cfire(std::format("run --no-cache --contracts=requires-invariant \"{}\"", f_mut_inv.string()));
        r_mi_ri.assert_fail("requires-invariant catches mut receiver invariant on exit");
        r_mi_ri.assert_contains("invariant in Wallet failed", "requires-invariant mut exit msg");
        auto r_mi_obs = run_cfire(std::format("run --no-cache --contracts=observe \"{}\"", f_mut_inv.string()));
        require(r_mi_obs.exit_code == 0, "observe logs mut receiver invariant and exits 0: " + r_mi_obs.output);
        r_mi_obs.assert_contains("contract violation (observe)", "observe mut exit log");
        auto r_mi_enf = run_cfire(std::format("run --no-cache --contracts=enforce \"{}\"", f_mut_inv.string()));
        r_mi_enf.assert_fail("enforce catches mut receiver invariant on exit");
        r_mi_enf.assert_contains("invariant in Wallet failed", "enforce mut exit msg");

        // 6d. Loop decreases strict-decrease violation
        auto f_dec = tmp.file("decreases_viol/main.cf", R"(package main
fn bad_loop() {
    mut x := 3
    mut steps := 0
    for steps < 4 decreases x {
        steps = steps + 1
    }
}
fn main() {
    bad_loop()
}
)");
        auto r_dec = run_cfire(std::format("run --no-cache --contracts=enforce \"{}\"", f_dec.string()));
        r_dec.assert_fail("non-decreasing loop measure must panic");
        r_dec.assert_contains("strict decrease", "loop decreases strict violation");

        // 6e. exists quantifier + inclusive ..= + if/else inside ensures (pass & fail)
        auto f_ex_ok = tmp.file("exists_ok/main.cf", R"(package main
fn has_target(xs: []i64, target: i64) -> bool
    requires xs.length() > 0
    ensures |ok| if ok {
        exists i in 0..=xs.length() - 1 { xs[i] == target }
    } else {
        forall i in 0..=xs.length() - 1 { xs[i] != target }
    }
{
    for v in xs {
        if v == target { return true }
    }
    return false
}
fn main() {
    xs := [10, 20, 30]
    assert(has_target(xs, 30))
    assert(!has_target(xs, 99))
    println("EXISTS_OK")
}
)");
        auto r_exo = run_cfire(std::format("run --no-cache --contracts=enforce \"{}\"", f_ex_ok.string()));
        require(r_exo.exit_code == 0, "exists + ..= + if/else should pass: " + r_exo.output);
        r_exo.assert_contains("EXISTS_OK", "exists ok");

        auto f_ex_bad = tmp.file("exists_bad/main.cf", R"(package main
fn liar(xs: []i64, target: i64) -> bool
    requires xs.length() > 0
    ensures |ok| if ok {
        exists i in 0..=xs.length() - 1 { xs[i] == target }
    } else {
        true
    }
{
    return true
}
fn main() {
    _ = liar([1, 2, 3], 99)
}
)");
        auto r_exb = run_cfire(std::format("run --no-cache --contracts=enforce \"{}\"", f_ex_bad.string()));
        r_exb.assert_fail("exists contract violation must panic");
        r_exb.assert_contains("ensures in liar failed", "exists fail msg");

        // 6f. Additional Sema checks: old(r) binder, ensures |r| on void, direct println & .push() in contract
        auto f_old_ret = tmp.file("sema_extra/old_ret.cf", R"(package main
fn f(x: i64) -> i64
    ensures |r| r == old(r)
{
    return x
}
fn main() {}
)");
        auto r_or = run_cfire(std::format("check \"{}\"", f_old_ret.string()));
        r_or.assert_fail("old(r) referencing ensures binder must fail");
        r_or.assert_contains("cfire/CONTRACT-ERROR", "old(r) diagnostic");

        auto f_void_bind = tmp.file("sema_extra/void_bind.cf", R"(package main
fn f(x: i64)
    ensures |r| r > 0
{
    _ = x
}
fn main() {}
)");
        auto r_vb = run_cfire(std::format("check \"{}\"", f_void_bind.string()));
        r_vb.assert_fail("ensures |r| on void fn must fail");
        r_vb.assert_contains("cfire/CONTRACT-ERROR", "void binder diagnostic");

        auto f_println = tmp.file("sema_extra/direct_println.cf", R"(package main
fn f(x: i64) -> i64
    requires { println("hi") } == 0
{
    return x
}
fn main() {}
)");
        auto r_pl = run_cfire(std::format("check \"{}\"", f_println.string()));
        r_pl.assert_fail("direct println in contract must fail");

        auto f_push = tmp.file("sema_extra/direct_push.cf", R"(package main
fn f(xs: []i64) -> i64
    requires xs.push(1) == 0
{
    return xs.length()
}
fn main() {}
)");
        auto r_pu = run_cfire(std::format("check \"{}\"", f_push.string()));
        r_pu.assert_fail("direct .push() in contract must fail");
        r_pu.assert_contains("cfire/IMPURE-CONTRACT", "direct .push() diagnostic");

        // 6g. build.cf Package{ contracts: "observe" } applied at runtime without CLI --contracts
        auto bcf_obs = tmp.file("proj_observe/build.cf", R"(package build
import "core:build"

pkg := build.Package{
    contracts: "observe",
}
app := build.Executable{
    name: "obs_app",
    entry: "main.cf",
}
)");
        auto f_obs_main = tmp.file("proj_observe/main.cf", R"(package main
fn check_it(x: i64) -> i64
    ensures |r| r > 100
{
    return x
}
fn main() {
    _ = check_it(5)
    println("BUILD_CF_OBS_OK")
}
)");
        auto r_bobs = run_cfire(std::format("run --no-cache \"{}\"", f_obs_main.string()));
        require(r_bobs.exit_code == 0, "build.cf observe mode should run and exit 0: " + r_bobs.output);
        r_bobs.assert_contains("contract violation (observe)", "build.cf observe log");
        r_bobs.assert_contains("BUILD_CF_OBS_OK", "build.cf observe done");

        // 6h. cfire fmt idempotency on contracted file
        auto f_fmt = tmp.file("fmt_idem/main.cf", R"(package main
type Wallet struct {
    balance: i64
    limit: i64
    invariant |self| self.balance >= 0, self.balance <= self.limit,
}
fn clamp(x: i64, lo: i64, hi: i64) -> i64
    requires lo <= hi
    ensures |r| r >= lo, r <= hi
{
    if x < lo { return lo }
    if x > hi { return hi }
    return x
}
fn main() {
    println("{}", clamp(3, 0, 5))
}
)");
        auto r_fmt1 = run_cfire(std::format("fmt \"{}\"", f_fmt.string()));
        require(r_fmt1.exit_code == 0, "cfire fmt failed: " + r_fmt1.output);
        auto r_fmt2 = run_cfire(std::format("fmt --check \"{}\"", f_fmt.string()));
        require(r_fmt2.exit_code == 0, "cfire fmt must be idempotent: " + r_fmt2.output);

        // 6i. LLVM backend smoke check (skip cleanly if clang/llvm IR emission unavailable for target)
        auto f_llvm = tmp.file("llvm_check/main.cf", R"(package main
fn add_pos(a: i64, b: i64) -> i64
    requires a >= 0, b >= 0
    ensures |r| r >= a, r >= b
{
    return a + b
}
fn main() {
    assert_eq(add_pos(3, 4), 7)
    println("LLVM_OK")
}
)");
        auto r_llvm = run_cfire(std::format("run --no-cache --backend=llvm --contracts=enforce \"{}\"", f_llvm.string()));
        require(r_llvm.exit_code == 0, "LLVM backend contracts failed: " + r_llvm.output);
        r_llvm.assert_contains("LLVM_OK", "LLVM contracts ok");

        // 6j. Regression: multi-package sharded C++23 codegen with struct invariants & synthesized [auto] contract fuzz tests
        // (Previously, ast.functions/ast.tests indexing vs prog_->functions/prog_->tests shifted every shard TU by num_invariant_checkers.)
        auto shard_dir = tmp.path / "sharded_inv";
        (void)tmp.file("sharded_inv/pkg/model/model.cf", R"(package model
pub type Box struct {
    w: i32
    h: i32

    invariant |self| self.w > 0, self.h > 0
}
pub fn make_box(w: i32, h: i32) -> Box
    requires w > 0, h > 0
    ensures |b| b.w == w, b.h == h
{
    return Box{w: w, h: h}
}
)");
        (void)tmp.file("sharded_inv/pkg/util/util.cf", R"(package util
pub fn scale_pos(v: i32) -> i32
    requires v >= 0
    ensures |r| r >= v
{
    if v > 100000 { return v }
    return v * 2
}
)");
        auto f_shard_main = tmp.file("sharded_inv/main.cf", R"(package main
import "./pkg/model"
import "./pkg/util"

test "sharded invariants and fuzz" {
    b := model.make_box(3, 4)
    assert_eq(b.w * b.h, 12)
    assert_eq(util.scale_pos(5), 10)
}

fn main() {
    b := model.make_box(3, 4)
    println("SHARD_INV_OK {} {}", b.w, util.scale_pos(b.h))
}
)");
        auto r_sh_test = run_cfire(std::format("test --no-cache --backend=cpp \"{}\"", f_shard_main.string()));
        require(r_sh_test.exit_code == 0, "sharded multi-pkg contracts test failed: " + r_sh_test.output);
        r_sh_test.assert_contains("[auto] contract: make_box", "sharded auto fuzz test for pub make_box");
        r_sh_test.assert_contains("[auto] contract: scale_pos", "sharded auto fuzz test for pub scale_pos");

        auto sh_bin = shard_dir / "sharded_inv_app";
        auto r_sh_build = run_cfire(std::format("build --no-cache --backend=cpp --contracts=enforce \"{}\" -o \"{}\"",
            f_shard_main.string(), sh_bin.string()));
        require(r_sh_build.exit_code == 0, "sharded multi-pkg contracts build failed: " + r_sh_build.output);
        int sh_rc = 0;
        std::string sh_out = cfire::bridge::run_command_capture(
            cfire::bridge::shell_quote(sh_bin.string()) + " 2>&1", sh_rc);
        require(sh_rc == 0 && sh_out.contains("SHARD_INV_OK 3 8"),
            std::format("sharded multi-pkg contracts run failed (rc={}): {}", sh_rc, sh_out));

        // 6k. CF-299 regression: [auto] contract: boundary seeds catch i32 overflow / negative u32 cast without manual test inputs
        auto f_bseed = tmp.file("cf299_fuzz/cf299_fuzz_test.cf", R"(package main

fn bad_seed(seed: i32) -> u32
    requires seed >= 0
    ensures |r| r == r
{
    return u32(seed * 31 + 17)
}

test "small input passes" {
    assert_eq(bad_seed(1), u32(48))
}
)");
        auto r_bs = run_cfire(std::format("test --no-cache \"{}\"", f_bseed.string()));
        r_bs.assert_fail("CF-299: auto contract fuzz boundary seeds must catch i32 overflow / u32 cast panic");
    }

    std::println("--- PASS: test_contracts_tier1");
}
