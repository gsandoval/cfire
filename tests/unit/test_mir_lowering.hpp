#pragma once
// tests/unit/test_mir_lowering.hpp — Phase 3 MIR Stage 3A & Stage 3B Lowering,
// Verifier, Decision-Tree, Closure Conversion, Async Scope, & Codegen Regression Tests

#include "../test_harness.hpp"
#include "../../src/ir/lower.hpp"
#include "../../src/ir/verify.hpp"
#include "../../src/ir/mir_lower.hpp"
#include "../../src/ir/mir_verify.hpp"
#include "../../src/ir/mir_dump.hpp"

void test_mir_stage_3a_and_3b(const std::filesystem::path& /*rt_dir*/) {
    std::println("=== RUN   test_mir_stage_3a_and_3b");

    struct MirLowerBundle {
        std::unique_ptr<cfire::frontend::CheckedFile> chk{};
        cfire::ir::MirProgram m3a{};
        cfire::ir::MirProgram m3b{};
        bool ok = false;
    };

    auto lower_to_3a_and_3b = [&](std::string_view src, std::string_view name, bool test_mode = false)
        -> MirLowerBundle {
        MirLowerBundle out;
        auto parsed = cfire::frontend::parse_source(std::string(name), src);
        require(parsed.has_value(), std::format("{}: parse succeeds", name));
        if (!parsed) return out;
        auto chk_res = cfire::frontend::analyze(std::move(*parsed));
        require(chk_res.has_value(), std::format("{}: sema succeeds", name));
        if (!chk_res) return out;
        out.chk = std::make_unique<cfire::frontend::CheckedFile>(std::move(*chk_res));
        auto hir = cfire::ir::lower_to_ir(*out.chk, test_mode);
        auto h_diags = cfire::ir::verify_ir(hir);
        require(h_diags.empty(), std::format("{}: verify_ir returns 0 violations", name));

        out.m3a = cfire::ir::lower_mir_3a(hir);
        auto d3a = cfire::ir::verify_mir_3a(out.m3a);
        if (!d3a.empty()) {
            for (const auto& d : d3a) {
                std::println(stderr, "  MIR 3A verifier error in {}: {} ({}:{})", name, d.message, d.line, d.col);
            }
        }
        require(d3a.empty(), std::format("{}: verify_mir_3a returns 0 violations", name));
        require(out.m3a.stage == cfire::ir::MirStage::Stage3A, std::format("{}: stage is Stage3A", name));

        out.m3b = out.m3a;
        cfire::ir::lower_mir_3b(out.m3b, hir);
        auto d3b = cfire::ir::verify_mir_3b(out.m3b);
        if (!d3b.empty()) {
            for (const auto& d : d3b) {
                std::println(stderr, "  MIR 3B verifier error in {}: {} ({}:{})", name, d.message, d.line, d.col);
            }
        }
        require(d3b.empty(), std::format("{}: verify_mir_3b returns 0 violations", name));
        require(out.m3b.stage == cfire::ir::MirStage::Stage3B, std::format("{}: stage is Stage3B", name));
        out.ok = true;
        return out;
    };

    // 1. Positive Stage 3A & 3B lowering:
    //    - Borrow vs MaterializeOwned for persistent view locals
    //    - CFG try/or & short-circuit && / ||
    //    - LIFO defer unwinding on normal exit, break, continue, return, and try error exit
    //    - Format string lowering -> FmtBufInit / FmtAppendLit / FmtAppendVal / FmtBufFinish
    //    - Closure conversion -> MirClosureEnvDef + lifted MirFn + escaping view materialization
    //    - Async scope lowering -> PendingAsyncScope -> AsyncScopeOp::{Create,Post,Defer,Finish,Release}
    //    - Decision-tree match -> MirTermSwitchInt for unguarded enum match + branches for optional/slice/range
    {
        constexpr std::string_view src = R"CF(package main

import "core:collections" as c

type Item struct {
    id: i64 `json:"id"`
    tag: str
}

type Packet enum {
    Ping,
    Text(str),
    Pair(i64, i64)
}

fn may_fail(flag: bool) -> i64! {
    if !flag {
        return error("boom")
    }
    return 42
}

fn pick_str(word: str, ok: bool) -> str {
    // Escaping temporary str from if-expression bound to persistent view local must MaterializeOwned.
    picked := if ok { word[0..1] } else { "?" }
    return "picked={picked}"
}

fn test_control_and_defer(items: []i64, cond_a: bool, cond_b: bool) -> i64! {
    mut acc := 0
    defer { acc = acc + 1 }
    if (try may_fail(cond_b)) > 0 && cond_a {
        acc = acc + 10
    }
    for i, v in items {
        defer { acc = acc + 1 }
        if i == 0 {
            continue
        }
        if v < 0 {
            break
        }
        acc = acc + v
    }
    x := may_fail(false) or 99
    return acc + x
}

fn make_adder(base: str) -> fn(i64) -> str {
    // Escaping closure capturing Borrow(Str) must materialize/store safe owned capture in env.
    return |n: i64| "{base}:{n}"
}

fn match_suite(pkt: Packet, opt: i64?, nums: []i64, score: i64) -> i64 {
    a := match pkt {
        Packet::Ping => 1,
        Packet::Text(_) => 2,
        Packet::Pair(x, y) => x + y,
    }
    b := match opt {
        Some(v) => v,
        none => 0,
    }
    c1 := match nums {
        [] => 0,
        [head, ..tail] => head + i64(tail.length()),
    }
    d := match score {
        0..=10 => 10,
        11..20 => 15,
        _ => 20,
    }
    return a + b + c1 + d
}

fn run_async(items: []i64) -> i64 {
    mut count := 0
    async.scope(workers: 2) |s| {
        defer { count = items.length() }
        s.spawn(|| { _ = items.length() })
    }
    return count
}

fn main() {
    _ = pick_str("abc", true)
    _ = test_control_and_defer([1, 2, -1], true, true) or 0
    f := make_adder("k")
    _ = f(7)
    opt5: i64? = 5
    _ = match_suite(Packet::Pair(3, 4), opt5, [8, 9], 12)
    _ = run_async([1, 2])
    mut mp := make(c.Map[str, Item])
    _ = mp.upsert("a", Item{id: 1, tag: "x"})
    println("mir-positive-ok")
}
)CF";

        auto pos_bundle = lower_to_3a_and_3b(src, "mir_positive.cf", false);
        require(pos_bundle.ok, "mir_positive.cf lowered cleanly");
        if (pos_bundle.ok) {
            const auto& m3a = pos_bundle.m3a;
            const auto& m3b = pos_bundle.m3b;
            std::string dump3a = cfire::ir::dump_mir(m3a);
            std::string dump3b = cfire::ir::dump_mir(m3b);
            require(dump3a.contains("MirProgram(stage=3A") && dump3a.contains("PendingMatch(") &&
                    dump3a.contains("PendingAsyncScope(") && dump3a.contains("make_pending_closure("),
                    "Stage 3A dump contains PendingMatch, PendingAsyncScope, and make_pending_closure");
            require(dump3b.contains("MirProgram(stage=3B") && !dump3b.contains("PendingMatch(") &&
                    !dump3b.contains("PendingAsyncScope(") && !dump3b.contains("make_pending_closure("),
                    "Stage 3B dump eliminated all Pending* placeholders");
            require(dump3b.contains("switchInt"), "Stage 3B unguarded enum match lowered to SwitchInt");
            require(dump3b.contains("materialize_owned("), "Stage 3B contains explicit MaterializeOwned");
            require(dump3b.contains("cfire_fmt_buf_init()") && dump3b.contains("cfire_fmt_buf_finish("),
                    "MIR lowered format strings to FmtBuf* operations");
            require(dump3b.contains("closure_env #") && !m3b.closure_envs.empty(),
                    "Stage 3B closure conversion populated closure_envs");
            require(dump3b.contains("cfire_async_scope_Create(") && dump3b.contains("cfire_async_scope_Finish("),
                    "Stage 3B async.scope lowered to AsyncScopeOp operations");
            require(!m3b.structs.empty() && !m3b.enums.empty(),
                    "Stage 3B populated MirStructMeta and MirEnumMeta");

            // Verify metadata tags carried through MirStructMeta
            bool found_item_meta = false;
            for (const auto& sm : m3b.structs) {
                if (m3b.sym_name(sm.struct_sym) == "Item") {
                    found_item_meta = true;
                    require(sm.caps.emit_json, "MirStructMeta captures @json tag -> emit_json");
                    require(sm.fields.size() == 2, "MirStructMeta records both fields of Item");
                }
            }
            require(found_item_meta, "MirStructMeta found for Item");
        }
    }

    // 2. All 11 IrForKind cursor kinds + destructuring + test descriptor metadata
    {
        constexpr std::string_view for_src = R"CF(package main

import "core:collections" as c

fn exercise_fors() {
    // 1. SliceIter
    for x in [1, 2, 3] { _ = x }
    // 2. SliceEnum
    for i, x in [1, 2, 3] { _ = i; _ = x }
    // 3. StrRunes & 4. StrBytes & 5. StrEnum
    for ch in "hi" { _ = ch }
    for b in "hi".bytes() { _ = b }
    for idx, ch2 in "hi" { _ = idx; _ = ch2 }
    // 6. MapEntries
    mut mp := make(c.Map[str, i64])
    _ = mp.upsert("k", 1)
    for k, v in mp { _ = k; _ = v }
    // 7. SetIter
    mut st := make(c.Set[i64])
    _ = st.insert(5)
    for sv in st { _ = sv }
    // 8. RangeExclusive & 9. RangeInclusive
    for r1 in 0..3 { _ = r1 }
    for r2 in 0..=3 { _ = r2 }
    // 10. CondWhile
    mut n := 2
    for n > 0 { n = n - 1 }
    // 11. InfiniteLoop
    mut k := 0
    for {
        k = k + 1
        if k > 1 { break }
    }
}

test "fd canary mir descriptor" {
    assert(true)
}

fn main() {
    exercise_fors()
}
)CF";
        auto for_bundle = lower_to_3a_and_3b(for_src, "mir_for_cursors.cf", true);
        require(for_bundle.ok, "mir_for_cursors.cf lowered cleanly");
        if (for_bundle.ok) {
            std::string dump3b = cfire::ir::dump_mir(for_bundle.m3b);
            require(dump3b.contains("cursor_init(") && dump3b.contains("cursor_next("),
                    "For-loops lowered to cursor_init / cursor_next in MIR");
            require(!for_bundle.m3b.tests.empty() && for_bundle.m3b.tests[0].check_fd_leak,
                    "Stage 3B populated MirTestDescriptor with check_fd_leak");
        }
    }

    // 3. Negative Verifier Tests (Stage 3A & Stage 3B must catch malformed MIR)
    {
        auto neg_bundle = lower_to_3a_and_3b(R"CF(package main
type E enum { A, B(i64) }
fn main() {
    _ = E::A
}
)CF", "mir_neg_seed.cf", false);
        require(neg_bundle.ok && !neg_bundle.m3a.functions.empty() && !neg_bundle.m3b.functions.empty(),
                "mir_neg_seed.cf lowered cleanly");
        if (neg_bundle.ok && !neg_bundle.m3a.functions.empty() && !neg_bundle.m3b.functions.empty()) {
            const auto& m3a = neg_bundle.m3a;
            const auto& m3b = neg_bundle.m3b;

        // 3a. Invalid BlockId
        {
            auto bad = m3a;
            bad.functions[0].blocks[0].terminator = cfire::ir::MirTermGoto{99999u};
            require(!cfire::ir::verify_mir_3a(bad).empty(), "verify_mir_3a rejects invalid BlockId");
        }
        // 3b. Invalid LocalId
        {
            auto bad = m3a;
            bad.functions[0].blocks[0].stmts.push_back(cfire::ir::MirStmtStorageLive{99999u, {}});
            require(!cfire::ir::verify_mir_3a(bad).empty(), "verify_mir_3a rejects invalid LocalId");
        }
        // 3c. Invalid SymId
        {
            auto bad = m3a;
            bad.functions[0].sym = 99999u;
            require(!cfire::ir::verify_mir_3a(bad).empty(), "verify_mir_3a rejects invalid SymId");
        }
        // 3d. MirTermNone
        {
            auto bad = m3a;
            bad.functions[0].blocks[0].terminator = cfire::ir::MirTermNone{};
            require(!cfire::ir::verify_mir_3a(bad).empty(), "verify_mir_3a rejects MirTermNone");
        }
        // 3e. Surviving MirStmtDeferPush
        {
            auto bad = m3a;
            bad.functions[0].blocks[0].stmts.push_back(cfire::ir::MirStmtDeferPush{0, {}});
            require(!cfire::ir::verify_mir_3a(bad).empty(), "verify_mir_3a rejects unlowered MirStmtDeferPush");
        }
        // 3f. Persistent Borrow local assigned from non-persistent MakeEnum without MaterializeOwned
        {
            auto bad = m3a;
            cfire::ir::LocalId lid = static_cast<cfire::ir::LocalId>(bad.functions[0].locals.size());
            cfire::ir::MirLocalDecl decl;
            decl.id = lid;
            decl.debug_name = "dangling_view";
            decl.ownership = cfire::ir::MirOwnershipKind::Borrow;
            decl.is_persistent_view = true;
            bad.functions[0].locals.push_back(decl);
            cfire::ir::SymId esym = bad.intern_sym("E");
            bad.functions[0].blocks[0].stmts.push_back(cfire::ir::MirStmtAssign{
                cfire::ir::MirPlace{lid, {}},
                cfire::ir::MirRvMakeEnum{esym, 0, "A", {}},
                {}
            });
            require(!cfire::ir::verify_mir_3a(bad).empty(), "verify_mir_3a rejects persistent Borrow assigned from MakeEnum");
        }
        // 3g. MirRvOpaqueForeign in pure-.cf MIR (has_cpp_interop == false)
        {
            auto bad = m3a;
            bad.has_cpp_interop = false;
            bad.functions[0].blocks[0].stmts.push_back(cfire::ir::MirStmtAssign{
                cfire::ir::MirPlace{0, {}},
                cfire::ir::MirRvOpaqueForeign{"foo()"},
                {}
            });
            require(!cfire::ir::verify_mir_3a(bad).empty(), "verify_mir_3a rejects MirRvOpaqueForeign in pure .cf");
        }
        // 3h. Surviving PendingMatch in Stage 3B
        {
            auto bad = m3b;
            bad.functions[0].blocks[0].stmts.push_back(cfire::ir::MirStmtPendingMatch{0, {}});
            require(!cfire::ir::verify_mir_3b(bad).empty(), "verify_mir_3b rejects surviving PendingMatch");
        }
        // 3i. Surviving MakePendingClosure in Stage 3B
        {
            auto bad = m3b;
            bad.functions[0].blocks[0].stmts.push_back(cfire::ir::MirStmtAssign{
                cfire::ir::MirPlace{0, {}},
                cfire::ir::MirRvMakePendingClosure{0},
                {}
            });
            require(!cfire::ir::verify_mir_3b(bad).empty(), "verify_mir_3b rejects surviving MakePendingClosure");
        }
        // 3j. Surviving PendingAsyncScope in Stage 3B
        {
            auto bad = m3b;
            bad.functions[0].blocks[0].stmts.push_back(cfire::ir::MirStmtPendingAsyncScope{0, {}});
            require(!cfire::ir::verify_mir_3b(bad).empty(), "verify_mir_3b rejects surviving PendingAsyncScope");
        }
        // 3k. Mismatched MirRvMakeClosure capture count in Stage 3B
        {
            auto bad = m3b;
            cfire::ir::SymId esym = bad.intern_sym("__env0");
            cfire::ir::SymId fsym = bad.intern_sym("__fn0");
            cfire::ir::MirClosureEnvDef env;
            env.id = 0;
            env.env_struct_sym = esym;
            env.fn_sym = fsym;
            cfire::ir::MirClosureEnvDef::Field cap;
            cap.name = "x";
            env.fields.push_back(cap);
            bad.closure_envs.push_back(env);
            bad.functions[0].blocks[0].stmts.push_back(cfire::ir::MirStmtAssign{
                cfire::ir::MirPlace{0, {}},
                cfire::ir::MirRvMakeClosure{0, esym, fsym, cfire::ir::kInvalidId, {}},
                {}
            });
            require(!cfire::ir::verify_mir_3b(bad).empty(), "verify_mir_3b rejects mismatched MirRvMakeClosure captures");
        }
        }
    }

    // 4. CLI `cfire emit-ir --stage=3a` & `--stage=3b` & `--stage=mir`
    {
        ScopedTempDir tmp("cfire_emit_mir_cli");
        auto cf = tmp.file("sample.cf", R"(package main
fn greet(name: str, ok: bool) -> str {
    picked := if ok { name[0..1] } else { "?" }
    return "hi {picked}"
}
fn main() {
    println(greet("cfire", true))
}
)");
        auto r3a = run_cfire(std::format("emit-ir --stage=3a \"{}\"", cf.string()));
        require(r3a.ok() && r3a.output.contains("MirProgram(stage=3A") &&
                r3a.output.contains("cfire_fmt_buf_init()"),
                std::format("emit-ir --stage=3a outputs Stage 3A MIR, got:\n{}", r3a.output));

        auto r3b = run_cfire(std::format("emit-ir --stage=3b \"{}\"", cf.string()));
        require(r3b.ok() && r3b.output.contains("MirProgram(stage=3B") &&
                r3b.output.contains("materialize_owned("),
                std::format("emit-ir --stage=3b outputs Stage 3B MIR, got:\n{}", r3b.output));

        auto rmir = run_cfire(std::format("emit-ir --stage=mir \"{}\"", cf.string()));
        require(rmir.ok() && rmir.output.contains("MirProgram(stage=3C"),
                std::format("emit-ir --stage=mir outputs Stage 3C MIR, got:\n{}", rmir.output));

        auto r3c = run_cfire(std::format("emit-ir --stage=3c \"{}\"", cf.string()));
        require(r3c.ok() && r3c.output == rmir.output,
                std::format("emit-ir --stage=3c matches --stage=mir, got:\n{}", r3c.output));

        auto rmono = run_cfire(std::format("emit-ir --stage=mono \"{}\"", cf.string()));
        require(rmono.ok() && rmono.output == rmir.output,
                std::format("emit-ir --stage=mono matches --stage=mir, got:\n{}", rmono.output));
    }

    // 5. End-to-end compile+run regression tests for all hoist_subexpr_tries + match codegen fixes
    run_cfire_source(R"CF(package main

type NumPair enum {
    Empty,
    One(i64),
    Both(i64, i64)
}

fn ok_gt(v: i64, threshold: i64) -> bool! {
    if v < 0 {
        return error("negative")
    }
    return v > threshold
}

fn might_num(ok: bool, v: i64) -> i64! {
    if !ok {
        return error("bad num")
    }
    return v
}

fn panic_if_evaluated() -> bool {
    panic("short-circuit RHS should not be evaluated")
    return true
}

fn match_in_generic[T](x: T, p: NumPair) -> i64 {
    _ = x
    return match p {
        NumPair::Empty => 0,
        NumPair::One(_) => 1,
        NumPair::Both(_, _) => 2,
    }
}

fn test_hoist_regressions(arg_flag: bool) -> i64! {
    // Fix #1: Short-circuit && / || with LHS `try` and non-evaluated RHS
    if false && panic_if_evaluated() {
        return error("short-circuit && failed")
    }
    if !(try ok_gt(5, 0)) || false {
        return error("lhs try || failed")
    }
    if true || panic_if_evaluated() {
        _ = 1
    }

    // Fix #2: `for cond` containing `or fallback`
    mut step := 0
    for ok_gt(2 - step, 0) or false {
        step = step + 1
    }

    // Fix #3: `expr or fallback` where `fallback` contains `try`
    recovered := might_num(false, 0) or (try might_num(true, 10))

    // Fix #4: `if x := opt; inner_try_cond`
    opt_val: i64? = 5
    mut opt_acc := 0
    if x := opt_val; (try ok_gt(x, 3)) {
        opt_acc = x
    }

    // Fix #5: `match` arm guard containing `try`
    m1 := match NumPair::One(7) {
        NumPair::One(n) if (try ok_gt(n, 4)) => n * 2,
        NumPair::One(_) => 0,
        NumPair::Both(a, b) => a + b,
        NumPair::Empty => -1,
    }

    // Fix #6 & #7: `match` expression containing `try` in arm + nested match shadowing
    nested := match NumPair::Both(3, 4) {
        NumPair::Both(a, b) => (match NumPair::One(a + b) {
            NumPair::One(z) => try might_num(true, z),
            _ => 0,
        }),
        _ => 99,
    }

    if_expr := if arg_flag { 7 } else { 0 }

    // Fix #8: match inside generic function
    gen_val := match_in_generic(42, NumPair::Both(10, 20))

    return step + recovered + opt_acc + m1 + nested + if_expr + gen_val
}

fn main() {
    res := try test_hoist_regressions(true)
    // 2 + 10 + 5 + 14 + 7 + 7 + 2 = 47
    println("hoist-match-ok={}", res)
}
)CF", "cfire_hoist_match_reg")
        .assert_ok("hoist + match regression binary exited cleanly")
        .assert_contains("hoist-match-ok=47", "all hoist + match regressions evaluated to 47");

    // Regression: IrDiscardRef / unresolved fallthrough in MIR 3A lower_expr_to_op <-> lower_expr_rvalue must not recurse infinitely
    {
        constexpr std::string_view discard_src = R"CF(package main
type Box enum { Empty, Val(i64) }
fn main() {
    x := 1
    _ = x
    _ = Box::Empty
}
)CF";
        auto parsed = cfire::frontend::parse_source("discard_reg.cf", discard_src);
        require(parsed.has_value(), "discard_reg parse");
        auto chk = cfire::frontend::analyze(std::move(*parsed));
        require(chk.has_value(), "discard_reg sema");
        auto hir = cfire::ir::lower_to_ir(*chk, false);
        // Inject a synthetic IrDiscardRef expression in value position to prove lower_expr_to_op never ping-pongs.
        if (!hir.functions.empty()) {
            auto d_expr = std::make_unique<cfire::ir::IrExpr>();
            d_expr->node = cfire::ir::IrDiscardRef{};
            d_expr->type = cfire::frontend::TypeId::Unknown();
            cfire::ir::IrExprStmt es;
            es.expr = std::move(d_expr);
            auto st = std::make_unique<cfire::ir::IrStmt>();
            st->node = std::move(es);
            hir.functions[0].body.push_back(std::move(st));
        }
        auto m3a = cfire::ir::lower_mir_3a(hir);
        cfire::ir::lower_mir_3b(m3a, hir);
        cfire::ir::lower_mir_3c(m3a, hir);
        require(m3a.stage == cfire::ir::MirStage::Stage3C, "discard_reg reached Stage 3C without stack overflow");
    }

    std::println("--- PASS: test_mir_stage_3a_and_3b");
}
