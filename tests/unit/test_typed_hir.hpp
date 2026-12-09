#pragma once
// tests/unit/test_typed_hir.hpp — Milestone 1 Structured Typed HIR Lowering & Verifier Gate Tests

#include "../test_harness.hpp"
#include "../../src/ir/lower.hpp"
#include "../../src/ir/verify.hpp"
#include "../../src/ir/dump.hpp"

void test_typed_hir_lowering_and_verifier() {
    std::println("=== RUN   test_typed_hir_lowering_and_verifier");

    auto lower_and_check = [&](std::string_view src, std::string_view name) {
        auto parsed = cfire::frontend::parse_source(std::string(name), src);
        require(parsed.has_value(), std::format("{}: parse succeeds", name));
        if (!parsed) return cfire::ir::IrProgram{};
        auto chk = cfire::frontend::analyze(std::move(*parsed));
        require(chk.has_value(), std::format("{}: sema succeeds", name));
        if (!chk) return cfire::ir::IrProgram{};
        auto prog = cfire::ir::lower_to_ir(*chk, false);
        auto diags = cfire::ir::verify_ir(prog);
        if (!diags.empty()) {
            for (const auto& d : diags) {
                std::println(stderr, "  verifier error in {}: {} ({}:{})", name, d.message, d.line, d.col);
            }
        }
        require(diags.empty(), std::format("{}: verify_ir returns 0 violations", name));
        std::string dump = cfire::ir::dump_ir(prog);
        require(!dump.empty() && dump.contains("IrProgram"), std::format("{}: dump_ir produces HIR text", name));
        return prog;
    };

    // 1. Struct Option B capabilities, payload enums, multiple '_' discards, containers, none, str/char statics.
    (void)lower_and_check(R"CF(package main

import "core:collections" as c

type Pt struct {
    x: i64
    y: i64
}

type Box struct {
    tag: Pt?
    nums: []i64
}

type Msg enum {
    Text(str),
    Coords(i64, i64),
    Ping
}

fn sum_pair(x: i64, _: i64, y: i64) -> (i64, i64, i64) {
    return (x, y, x + y)
}

fn decode_utf8(raw: []byte) -> str! {
    return try str.from_utf8(raw)
}

fn main() {
    p := Pt{x: 1, y: 2}
    b := Box{tag: none, nums: [3, 4]}
    b2 := Box{tag: p, nums: [3, 4]}
    assert(b != b2)
    assert(b.tag == none)

    mut s := make(c.Set[Pt])
    s.insert(p)
    mut m := make(c.Map[Pt, str])
    _ = m.upsert(p, "origin")
    mut pq := make(c.PriorityQueue[Pt], by: |v| v.x + v.y)
    pq.push(p)

    (_, a, c1) := sum_pair(10, 99, 20)
    mut d := 0
    (_, d, _) = (1, 2, 3)

    msg := Msg::Coords(a, c1 + d)
    val := match msg {
        Msg::Text(_) => 0
        Msg::Coords(_, y) => y
        Msg::Ping => -1
    }

    for _, _ in b.nums {
        _ = val
    }

    cb := |_: i64, k: i64| k + 1
    assert_eq(cb(1, 2), 3)

    ch := char.from_u32(65) or '?'
    assert_eq(ch, 'A')
    _ = decode_utf8([b'h', b'i']) or "err"
    println("hir ok {}", msg)
}
)CF", "hir_matrix_positive.cf");

    // 2. Synthesized invariant violation tests for verify_ir().
    {
        auto parsed = cfire::frontend::parse_source("bad_ir_base.cf", R"CF(package main
type Unhashable struct { ptr_like: fn(i64) -> i64 }
fn main() { x := 1; _ = x }
)CF");
        require(parsed.has_value(), "base program parses for negative HIR tests");
        auto chk = cfire::frontend::analyze(std::move(*parsed));
        require(chk.has_value(), "base program passes sema for negative HIR tests");

        // (a) Unknown expression type in pure .cf HIR
        {
            cfire::ir::IrProgram bad;
            bad.cf = &*chk;
            cfire::ir::IrFnDecl fn;
            fn.ast.name = "main";
            auto st = std::make_unique<cfire::ir::IrStmt>();
            auto ex = std::make_unique<cfire::ir::IrExpr>();
            ex->type = cfire::frontend::TypeId::Unknown();
            ex->node = cfire::ir::IrLiteral{cfire::frontend::TokenKind::Int, "1"};
            st->node = cfire::ir::IrExprStmt{std::move(ex)};
            fn.body.push_back(std::move(st));
            bad.functions.push_back(std::move(fn));
            auto diags = cfire::ir::verify_ir(bad);
            require(!diags.empty() && diags[0].code == "cfire/IR-VERIFIER-ERROR",
                "verify_ir catches TypeKind::Unknown expression");
        }

        // (b) Unlowered '_' wildcard binding in IrVarDecl
        {
            cfire::ir::IrProgram bad;
            bad.cf = &*chk;
            cfire::ir::IrFnDecl fn;
            fn.ast.name = "main";
            auto st = std::make_unique<cfire::ir::IrStmt>();
            cfire::ir::IrVarDecl vd;
            vd.name = "_";
            vd.cpp_name = "_";
            vd.type = cfire::frontend::TypeId::Int64();
            st->node = std::move(vd);
            fn.body.push_back(std::move(st));
            bad.functions.push_back(std::move(fn));
            auto diags = cfire::ir::verify_ir(bad);
            require(!diags.empty() && diags[0].message.contains("unlowered '_'"),
                "verify_ir catches unlowered '_' binding");
        }

        // (c) Duplicate local binding in same HIR scope
        {
            cfire::ir::IrProgram bad;
            bad.cf = &*chk;
            cfire::ir::IrFnDecl fn;
            fn.ast.name = "main";
            for (int k = 0; k < 2; ++k) {
                auto st = std::make_unique<cfire::ir::IrStmt>();
                cfire::ir::IrVarDecl vd;
                vd.name = "dup";
                vd.cpp_name = "dup";
                vd.type = cfire::frontend::TypeId::Int64();
                st->node = std::move(vd);
                fn.body.push_back(std::move(st));
            }
            bad.functions.push_back(std::move(fn));
            auto diags = cfire::ir::verify_ir(bad);
            require(!diags.empty() && diags[0].message.contains("duplicate local binding"),
                "verify_ir catches duplicate local in same scope");
        }

        // (d) IrOwnCopy wrapping IrArrayLit
        {
            cfire::ir::IrProgram bad;
            bad.cf = &*chk;
            cfire::ir::IrFnDecl fn;
            fn.ast.name = "main";
            auto arr = std::make_unique<cfire::ir::IrExpr>();
            arr->type = chk->type_table.make_slice(cfire::frontend::TypeId::Int64());
            arr->node = cfire::ir::IrArrayLit{};
            auto oc = std::make_unique<cfire::ir::IrExpr>();
            oc->type = arr->type;
            oc->node = cfire::ir::IrOwnCopy{std::move(arr), false};
            auto st = std::make_unique<cfire::ir::IrStmt>();
            st->node = cfire::ir::IrExprStmt{std::move(oc)};
            fn.body.push_back(std::move(st));
            bad.functions.push_back(std::move(fn));
            auto diags = cfire::ir::verify_ir(bad);
            require(!diags.empty() && diags[0].message.contains("IrArrayLit"),
                "verify_ir catches IrOwnCopy wrapping IrArrayLit");
        }

        // (e) IrMake Set/SortedSet with unhashable/unordered struct key and no hook
        {
            cfire::ir::IrProgram bad;
            bad.cf = &*chk;
            cfire::ir::IrFnDecl fn;
            fn.ast.name = "main";
            auto mk = std::make_unique<cfire::ir::IrExpr>();
            cfire::frontend::TypeId key_tid = chk->type_table.from_name("Unhashable");
            mk->type = chk->type_table.make_generic_inst("collections.Set", {key_tid});
            cfire::ir::IrMake mnode;
            mnode.kind = cfire::ir::IrMakeKind::Set;
            mnode.key_type = key_tid;
            mk->node = std::move(mnode);
            auto st = std::make_unique<cfire::ir::IrStmt>();
            st->node = cfire::ir::IrExprStmt{std::move(mk)};
            fn.body.push_back(std::move(st));
            bad.functions.push_back(std::move(fn));
            auto diags = cfire::ir::verify_ir(bad);
            require(!diags.empty() && diags[0].message.contains("unhashable key"),
                "verify_ir catches Set with unhashable key");
        }

        // (f) Regression guards for fuzz_lower crash (destructure lookahead, bare idents, defer, assign target)
        {
            auto parsed = cfire::frontend::parse_source("repro_defer.cf",
                "package main\nfn main() {\n    defer println(\"first\")\n    defer println(\"second\")\n  =  println(\"body\")\n}\n");
            require(!parsed.has_value(),
                "defer println(...) followed by '\\n = ...' fails at parse time cleanly");
        }
        {
            const std::string src = R"(package main
fn main() {
    defer println
}
)";
            auto ast = cfire::frontend::parse_source("bad_defer.cf", src);
            require(ast.has_value(), "parse bad_defer succeeds");
            auto bchk = cfire::frontend::analyze_resilient(std::move(*ast));
            require(!bchk.errors.empty(), "defer println rejected by Sema");
            bool has_invalid_defer = false;
            bool has_ir_err = false;
            for (const auto& d : bchk.errors) {
                if (d.contains("cfire/INVALID-DEFER")) has_invalid_defer = true;
                if (d.contains("cfire/IR-VERIFIER-ERROR")) has_ir_err = true;
            }
            require(has_invalid_defer && !has_ir_err, "defer println emits cfire/INVALID-DEFER without IR verifier error");
        }
        {
            const std::string src = R"(package main
fn main() {
    a := println
    b := i32
    _ = a
    _ = b
}
)";
            auto ast = cfire::frontend::parse_source("bare_non_value.cf", src);
            require(ast.has_value(), "parse bare_non_value succeeds");
            auto bchk = cfire::frontend::analyze_resilient(std::move(*ast));
            require(bchk.errors.size() >= 2, "bare println and i32 rejected by Sema");
            bool has_invalid_expr = false;
            bool has_ir_err = false;
            for (const auto& d : bchk.errors) {
                if (d.contains("cfire/INVALID-EXPR")) has_invalid_expr = true;
                if (d.contains("cfire/IR-VERIFIER-ERROR")) has_ir_err = true;
            }
            require(has_invalid_expr && !has_ir_err, "bare non-value idents emit cfire/INVALID-EXPR without IR verifier error");
        }
        {
            const std::string src = R"(package main
fn main() {
    mut b := 0
    ("a", b) = (1, 2)
    _ = b
}
)";
            auto ast = cfire::frontend::parse_source("bad_destr.cf", src);
            require(ast.has_value(), "parse bad_destr succeeds");
            auto bchk = cfire::frontend::analyze_resilient(std::move(*ast));
            require(!bchk.errors.empty(), "non-lvalue destructure target rejected by Sema");
            bool has_bad_target = false;
            for (const auto& d : bchk.errors) {
                if (d.contains("cfire/INVALID-ASSIGN-TARGET")) has_bad_target = true;
            }
            require(has_bad_target, "non-lvalue destructure target emits cfire/INVALID-ASSIGN-TARGET");
        }

        // (g) C++23 format_range_elem_to helper coverage (always compiled on every platform)
        {
            std::string s_out;
            cfire::detail::format_range_elem_to(std::back_inserter(s_out), "z");
            require(s_out == "\"z\"", "format_range_elem_to quotes string literals");

            std::string c_out;
            cfire::detail::format_range_elem_to(std::back_inserter(c_out), 'a');
            require(c_out == "'a'", "format_range_elem_to quotes char values");

            std::string i_out;
            cfire::detail::format_range_elem_to(std::back_inserter(i_out), std::int64_t{42});
            require(i_out == "42", "format_range_elem_to formats integers cleanly");
        }
    }

    std::println("--- PASS: test_typed_hir_lowering_and_verifier");
}
