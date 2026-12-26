#pragma once
// tests/unit/test_verify.hpp — Tier 2 Static SMT Verification tests (CF-294..CF-298)

#include "../test_harness.hpp"
#include "verify/verify_driver.hpp"
#include "verify/solver_runner.hpp"
#include <filesystem>
#include <format>
#include <string>

void test_verify_tier2(const std::filesystem::path& rt_dir) {
    std::println("--- Running Tier 2 Static SMT Verification tests ---");
    ScopedTempDir tmp("cfire_verify_tier2");

    // 1. Deterministic mock-solver tests (zero external solver dependency)
    {
        auto src_hybrid = tmp.file("hybrid.cf", R"(package main

fn add_pos(a: i64, b: i64) -> i64
    requires a >= 0, b >= 0, a <= 1000, b <= 1000
    ensures |r| r >= a
{
    return a + b
}

fn align_up_16(n: i64) -> i64
    requires n >= 0, n <= 1000000
    ensures |r| r >= n && (r & 15) == 0
{
    return (n + 15) & ~15
}

fn main() {}
)");
        cfire::verify::VerifyOptions mock_opts;
        mock_opts.cache_dir = tmp.path / "cache_hybrid";
        int solver_calls = 0;
        mock_opts.mock_solver = [&](std::string_view /*smt2*/, int /*t*/) {
            ++solver_calls;
            return cfire::verify::SolverRunResult{"unsat", "unsat\n", "", 1.5};
        };
        mock_opts.mock_solver_version = "mock-z3-1.0";

        auto r1 = cfire::verify::verify_path(src_hybrid, rt_dir, mock_opts);
        require(r1.error.empty(), "mock verify failed: " + r1.error);
        require(r1.proven >= 2, "expected at least 2 proven VCs");
        require(r1.cached == 0, "first run should not hit cache");
        int first_calls = solver_calls;
        require(first_calls >= 2, "expected solver to be called on first run");

        bool saw_int = false;
        bool saw_bv = false;
        for (const auto& cr : r1.results) {
            if (cr.fn_name == "add_pos") {
                require(cr.model == cfire::verify::IntModel::Algebra, "add_pos must select Int model");
                saw_int = true;
            } else if (cr.fn_name == "align_up_16") {
                require(cr.model == cfire::verify::IntModel::BitVec64, "align_up_16 must auto-select BV64 model");
                saw_bv = true;
            }
        }
        require(saw_int && saw_bv, "expected both Int and auto-BV64 results");

        // Second run must hit content-addressed cache
        auto r2 = cfire::verify::verify_path(src_hybrid, rt_dir, mock_opts);
        require(r2.cached == r2.proven && r2.cached >= 2, "second run must hit proof cache");
        require(solver_calls == first_calls, "cached run must not re-invoke solver");

        // --bv forces BV64 on arithmetic fn too
        mock_opts.force_bv = true;
        mock_opts.no_cache = true;
        auto r3 = cfire::verify::verify_path(src_hybrid, rt_dir, mock_opts);
        for (const auto& cr : r3.results) {
            require(cr.model == cfire::verify::IntModel::BitVec64, "--bv must force BV64 on every fn");
        }
    }

    // 2. Counterexample model decoder unit test (positive, negative, bool, signed hex BV64)
    {
        std::string fake_model = R"(sat
(model
  (define-fun p_x () Int
    (- 7))
  (define-fun p_y () Int
    42)
  (define-fun p_flag () Bool
    true)
  (define-fun p_mask () (_ BitVec 64)
    #xfffffffffffffffb)
)
)";
        std::vector<std::pair<std::string, std::string>> smap = {
            {"p_x", "x"}, {"p_y", "y"}, {"p_flag", "flag"}, {"p_mask", "mask"}
        };
        auto ce = cfire::verify::decode_smt_model(fake_model, smap, cfire::verify::IntModel::Algebra);
        require(ce.size() == 4, "expected 4 decoded counterexample bindings");
        require(ce[0].name == "x" && ce[0].value == "-7", "negative int decode failed: " + ce[0].value);
        require(ce[1].name == "y" && ce[1].value == "42", "positive int decode failed: " + ce[1].value);
        require(ce[2].name == "flag" && ce[2].value == "true", "bool decode failed: " + ce[2].value);
        require(ce[3].name == "mask" && ce[3].value == "-5", "signed BV64 hex decode failed: " + ce[3].value);
    }

    // 3. VC generation checks: old(), match/ite, quantifiers, div-zero & bounds safety VCs
    {
        auto src_vc = tmp.file("vc_check.cf", R"(package main

type Wallet struct {
    balance: i64
    limit: i64
    invariant |self| self.balance >= 0, self.balance <= self.limit
}

fn (mut w: Wallet) withdraw(amount: i64)
    requires amount > 0, amount <= w.balance
    ensures w.balance == old(w.balance) - amount
{
    w.balance = w.balance - amount
}

fn safe_div(a: i64, b: i64) -> i64
    ensures |r| r == r
{
    return a / b
}

fn main() {}
)");
        cfire::verify::VerifyOptions opts;
        opts.no_cache = true;
        opts.mock_solver = [](std::string_view /*s*/, int) {
            return cfire::verify::SolverRunResult{"unsat", "unsat\n", "", 0.5};
        };
        auto r = cfire::verify::verify_path(src_vc, rt_dir, opts);
        require(r.error.empty(), "vc_check failed: " + r.error);
        bool saw_div_vc = false;
        bool saw_inv_vc = false;
        bool saw_ens_vc = false;
        for (const auto& cr : r.results) {
            if (cr.fn_name == "safe_div" && cr.kind == "div-zero") saw_div_vc = true;
            if (cr.fn_name == "Wallet.withdraw" && cr.kind == "invariant") saw_inv_vc = true;
            if (cr.fn_name == "Wallet.withdraw" && cr.kind == "ensures") saw_ens_vc = true;
        }
        require(saw_div_vc, "expected div-zero safety VC for safe_div");
        require(saw_inv_vc, "expected exit invariant VC for Wallet.withdraw");
        require(saw_ens_vc, "expected ensures VC for Wallet.withdraw");
    }

    // 4. Live Z3 end-to-end verification tests (auto-run when z3 is installed)
    if (auto z3 = cfire::verify::find_smt_solver("z3")) {
        std::println("  (live Z3 detected: {})", z3->version);
        auto src_proven = tmp.file("proven.cf", R"(package main

type Wallet struct {
    balance: i64
    limit: i64
    invariant |self| self.balance >= 0, self.balance <= self.limit
}

fn (mut w: Wallet) withdraw(amount: i64)
    requires amount > 0, amount <= w.balance
    ensures w.balance == old(w.balance) - amount
{
    w.balance = w.balance - amount
}

fn apply_discount(cents: i64, pct: i64) -> i64
    requires cents >= 0, cents <= 1000000, pct >= 0, pct <= 100
    ensures |r| r >= 0, r <= cents
{
    return cents - (cents * pct) / 100
}

fn clamp(x: i64, lo: i64, hi: i64) -> i64
    requires lo <= hi
    ensures |r| r >= lo, r <= hi
{
    if x < lo { return lo }
    if x > hi { return hi }
    return x
}

fn align_up_16(n: i64) -> i64
    requires n >= 0, n <= 1000000
    ensures |r| r >= n && (r & 15) == 0
{
    return (n + 15) & ~15
}

fn main() {}
)");
        auto r_ok = run_cfire(std::format("verify --no-cache \"{}\"", src_proven.string()));
        require(r_ok.exit_code == 0, "live z3 verify should prove all valid contracts: " + r_ok.output);
        r_ok.assert_contains("PROVEN", "live z3 PROVEN output");
        r_ok.assert_contains("[Int]", "live z3 Int model");
        r_ok.assert_contains("[BV64]", "live z3 auto BV64 model");

        auto r_json = run_cfire(std::format("verify --no-cache --json \"{}\"", src_proven.string()));
        require(r_json.exit_code == 0, "verify --json failed: " + r_json.output);
        r_json.assert_contains("\"counterexamples\":0", "verify --json zero counterexamples");

        auto src_buggy = tmp.file("buggy.cf", R"(package main

fn buggy_abs(x: i64) -> i64
    ensures |r| r >= 0
{
    return x
}

fn unsafe_div(a: i64, b: i64) -> i64
    ensures |r| r == r
{
    return a / b
}

fn main() {}
)");
        auto r_bad = run_cfire(std::format("verify --no-cache \"{}\"", src_buggy.string()));
        r_bad.assert_fail("live z3 verify must fail on buggy contracts");
        r_bad.assert_contains("COUNTEREXAMPLE", "live z3 COUNTEREXAMPLE verdict");
        r_bad.assert_contains("div-zero", "live z3 div-zero safety VC");
    } else {
        std::println("  (skipping live Z3 tests: z3 not installed)");
    }

    std::println("--- PASS: test_verify_tier2");
}
