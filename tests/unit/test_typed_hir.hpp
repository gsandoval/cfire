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
        {
            auto check_diag = [&](std::string_view file, std::string_view src, std::string_view expected_code, std::string_view msg) {
                auto ast = cfire::frontend::parse_source(file, src);
                require(ast.has_value(), std::format("parse {} succeeds", file));
                auto chk = cfire::frontend::analyze_resilient(std::move(*ast));
                bool found = false;
                bool has_ir_err = false;
                for (const auto& d : chk.errors) {
                    if (d.contains(expected_code)) found = true;
                    if (d.contains("cfire/IR-VERIFIER-ERROR")) has_ir_err = true;
                }
                require(found && !has_ir_err, msg);
            };

            check_diag("undecl_assign.cf", R"(package main
fn main() {
    x = 1
}
)", "cfire/UNDECLARED-IDENT", "undeclared assignment target emits cfire/UNDECLARED-IDENT without IR verifier error");

            check_diag("undecl_assign_closure.cf", R"(package main
fn main() {
    async.scope(workers: 1) |scope| {
        scope.spawn || {
            s_mvsrg = "hi"
        }
    }
}
)", "cfire/UNDECLARED-IDENT", "undeclared assignment target inside async.scope closure emits cfire/UNDECLARED-IDENT without IR verifier error");

            check_diag("imm_global_assign.cf", R"(package main
G := 1
fn main() {
    G = 2
}
)", "cfire/ASSIGN-IMMUTABLE", "assigning to immutable global emits cfire/ASSIGN-IMMUTABLE");

            {
                auto ast = cfire::frontend::parse_source("mut_global_assign.cf", R"(package main
mut G := 1
fn main() {
    G = 2
    println("{}", G)
}
)");
                require(ast.has_value(), "parse mut_global_assign.cf succeeds");
                auto chk = cfire::frontend::analyze_resilient(std::move(*ast));
                require(chk.errors.empty(), "assigning to mutable global succeeds cleanly");
            }

            check_diag("assign_fn.cf", R"(package main
fn foo() {}
fn bar() {}
fn main() {
    foo = bar
}
)", "cfire/INVALID-ASSIGN-TARGET", "assigning to function symbol emits cfire/INVALID-ASSIGN-TARGET");

            check_diag("assign_ns.cf", R"(package main
import "core:os"
fn main() {
    os = 1
}
)", "cfire/INVALID-ASSIGN-TARGET", "assigning to imported namespace emits cfire/INVALID-ASSIGN-TARGET");

            check_diag("discard_compound.cf", R"(package main
fn main() {
    _ += 1
}
)", "cfire/INVALID-ASSIGN-TARGET", "compound assignment to discard '_' emits cfire/INVALID-ASSIGN-TARGET");

            check_diag("destr_imm_global.cf", R"(package main
G := 1
fn main() {
    mut b := 0
    (G, b) = (2, 3)
    _ = b
}
)", "cfire/ASSIGN-IMMUTABLE", "destructuring assignment to immutable global emits cfire/ASSIGN-IMMUTABLE");

            // Closed unknown-method surface checks (prevent IrMethodCall with TypeKind::Unknown)
            {
                auto ast = cfire::frontend::parse_source("json_typo.cf", R"(package main
import "core:json"
fn main() {
    doc := try json.parse_dynamic("{\"b\":[2,3]}")
    _ = doc["b"].as_rraay()
}
)");
                require(ast.has_value(), "parse json_typo.cf succeeds");
                auto chk = cfire::frontend::analyze_resilient(std::move(*ast));
                bool found = false;
                bool has_hint = false;
                bool has_ir_err = false;
                for (const auto& d : chk.errors) {
                    if (d.contains("cfire/UNKNOWN-METHOD")) found = true;
                    if (d.contains("as_array")) has_hint = true;
                    if (d.contains("cfire/IR-VERIFIER-ERROR")) has_ir_err = true;
                }
                require(found && has_hint && !has_ir_err, "json.Value typo method emits cfire/UNKNOWN-METHOD with .as_array() hint and no IR verifier error");
            }

            check_diag("http_tls_bogus.cf", R"(package main
import "core:net/http"
fn main() {
    c := http.TlsConfig{}
    _ = c.bogus()
}
)", "cfire/UNKNOWN-METHOD", "zero-method HeaderBacked http.TlsConfig rejects bogus method");

            check_diag("ai_msg_bogus.cf", R"(package main
import "ext:ai"
fn main() {
    m := ai.Message{}
    _ = m.bogus()
}
)", "cfire/UNKNOWN-METHOD", "zero-method HeaderBacked ai.Message rejects bogus method");

            check_diag("enum_bogus.cf", R"(package main
type Color enum { Red, Blue }
fn main() {
    c := Color::Red
    _ = c.bogus()
}
)", "cfire/UNKNOWN-METHOD", "enum value rejects unknown method");

            check_diag("tuple_bogus.cf", R"(package main
fn main() {
    t := (1, 2)
    _ = t.bogus()
}
)", "cfire/UNKNOWN-METHOD", "tuple value rejects unknown method");

            check_diag("closure_bogus.cf", R"(package main
fn main() {
    f := || {}
    _ = f.bogus()
}
)", "cfire/UNKNOWN-METHOD", "closure value rejects unknown method");

            check_diag("own_i32_bogus.cf", R"(package main
fn main() {
    p := make(own[i32], 1)
    _ = p.bogus()
}
)", "cfire/UNKNOWN-METHOD", "own[i32] rejects unknown method");

            check_diag("scope_bogus.cf", R"(package main
fn main() {
    async.scope(workers: 1) |s| {
        _ = s.bogus()
    }
}
)", "cfire/UNKNOWN-METHOD", "async.Scope rejects unknown method");

            check_diag("task_bogus.cf", R"(package main
fn main() {
    async.scope(workers: 1) |s| {
        t := s.spawn || -> i32 { return 1 }
        _ = t.bogus()
        _ = t.join()
    }
}
)", "cfire/UNKNOWN-METHOD", "async.Task rejects unknown method");

            // Stdlib namespace members, static type calls, user struct static calls, and builtin receivers
            check_diag("haptics_unknown_member.cf", R"(package main
import "ext:haptics"
fn main() {
    haptics.set_ccs.on_lifecycle(false)
}
)", "cfire/UNKNOWN-FIELD", "unknown stdlib namespace member chained into method emits cfire/UNKNOWN-FIELD without IR verifier error");

            check_diag("math_nope.cf", R"(package main
import "core:math"
fn main() {
    _ = math.PI
    _ = math.PI.abs()
    _ = math.NOPE
}
)", "cfire/UNKNOWN-FIELD", "unknown math namespace member emits cfire/UNKNOWN-FIELD");

            check_diag("haptics_fn_chain.cf", R"(package main
import "ext:haptics"
fn main() {
    haptics.init.on_lifecycle(false)
}
)", "cfire/UNKNOWN-METHOD", "chaining method onto stdlib function emits cfire/UNKNOWN-METHOD");

            check_diag("http_resp_static_bogus.cf", R"(package main
import "core:net/http"
fn main() {
    _ = http.Response.bogus()
}
)", "cfire/UNKNOWN-METHOD", "unknown static method on http.Response emits cfire/UNKNOWN-METHOD");

            check_diag("fs_file_static_bogus.cf", R"(package main
import "core:fs"
fn main() {
    _ = fs.File.bogus()
}
)", "cfire/UNKNOWN-METHOD", "unknown static method on fs.File emits cfire/UNKNOWN-METHOD");

            check_diag("os_execres_static_bogus.cf", R"(package main
import "core:os"
fn main() {
    _ = os.ExecResult.bogus()
}
)", "cfire/UNKNOWN-METHOD", "unknown static method on os.ExecResult emits cfire/UNKNOWN-METHOD");

            check_diag("struct_static_bogus.cf", R"(package main
type Point struct { x: i32 }
fn main() {
    _ = Point.bogus()
}
)", "cfire/UNKNOWN-METHOD", "unknown static method on user struct emits cfire/UNKNOWN-METHOD");

            check_diag("str_static_bogus.cf", R"(package main
fn main() {
    _ = str.bogus()
}
)", "cfire/UNKNOWN-FIELD", "unknown associated function on str emits cfire/UNKNOWN-FIELD");

            check_diag("println_bogus.cf", R"(package main
fn main() {
    _ = println.bogus()
}
)", "cfire/UNKNOWN-METHOD", "method call on builtin println emits cfire/UNKNOWN-METHOD");
        }

        // (g) cfire::rt_fmt helper & ABI layout coverage (always compiled on every platform)
        {
            static_assert(sizeof(cfire_fmt_spec) == 16u, "cfire_fmt_spec must be 16B");
            static_assert(sizeof(cfire_handle_t) == sizeof(void*), "cfire_handle_t must be pointer-sized");

            auto fmt_range = [](const auto& v) -> std::string {
                cfire::rt_fmt::Buf b;
                cfire::rt_fmt::write_range_elem(b, v);
                return b.str();
            };

            require(fmt_range("z") == "\"z\"", "write_range_elem quotes string literals");
            require(fmt_range('a') == "'a'", "write_range_elem quotes char values");
            require(fmt_range(std::int64_t{42}) == "42", "write_range_elem formats integers cleanly");
            require(fmt_range(cfire::Char{'a'}) == "\"a\"", "write_range_elem quotes cfire::Char values");
            require(fmt_range(std::vector<cfire::Char>{cfire::Char{'a'}, cfire::Char{'b'}}) == "[\"a\", \"b\"]",
                "write_range_elem recurses into vector elements");
            require(fmt_range(std::vector<std::vector<cfire::Char>>{{cfire::Char{'a'}}}) == "[[\"a\"]]",
                "write_range_elem recurses into nested vectors");
            require(fmt_range(std::tuple<cfire::Char, std::int64_t>{cfire::Char{'a'}, 7}) == "(\"a\", 7)",
                "write_range_elem recurses into tuple elements");

            require(cfire::rt_fmt::vformat_str("{:08x}", 0x1a2bu) == "00001a2b", "rt_fmt zero-padded hex");
            require(cfire::rt_fmt::vformat_str("{:.2f}", 3.14159) == "3.14", "rt_fmt fixed float precision");
            require(cfire::rt_fmt::vformat_str("{:>6}", "ok") == "    ok", "rt_fmt right alignment");
            require(cfire::rt_fmt::vformat_str("{:^5}", "x") == "  x  ", "rt_fmt center alignment");
            require(cfire::rt_fmt::vformat_str("{:+#x}", 15) == "+0xf", "rt_fmt alt+sign hex");
            require(cfire::rt_fmt::vformat_str("{}", -0.0) == "-0", "rt_fmt signed zero");
            require(cfire::rt_fmt::vformat_str("{}", std::numeric_limits<double>::infinity()) == "inf", "rt_fmt inf");
            require(cfire::rt_fmt::vformat_str("{}", std::numeric_limits<double>::quiet_NaN()) == "nan", "rt_fmt nan");

            cfire::rt_fmt::Buf nul_b;
            nul_b.lit(std::string_view("a\0b", 3)).val(7);
            require(nul_b.str() == std::string("a\0b7", 4), "rt_fmt preserves embedded NUL bytes");
        }

        // (h) Persistent-view vs owning-materialization lowering and verify_ir() enforcement
        {
            const std::string src = R"(package main
fn pick(word: str, ok: bool) -> str {
    ch := if ok { word[0..1] } else { "?" }
    sub := word[0..1]
    return "{ch}:{sub}"
}
fn main() {
    println("{}", pick("hello", true))
}
)";
            auto ast = cfire::frontend::parse_source("view_vs_owned.cf", src);
            require(ast.has_value(), "parse view_vs_owned succeeds");
            auto vchk = cfire::frontend::analyze(std::move(*ast));
            require(vchk.has_value() && vchk->errors.empty(), "sema view_vs_owned succeeds");
            auto prog = cfire::ir::lower_to_ir(*vchk, false);
            auto diags = cfire::ir::verify_ir(prog);
            require(diags.empty(), "verify_ir view_vs_owned passes cleanly");
            std::string cpp = cfire::frontend::emit_cpp(prog);
            require(cpp.contains("std::string ch = "),
                "if-expression Borrow(Str) local materializes as std::string");
            require(!cpp.contains("cfire::str_ref ch = "),
                "if-expression Borrow(Str) local must never emit dangling cfire::str_ref");
            require(cpp.contains("cfire::str_ref sub = "),
                "persistent slice Borrow(Str) local preserves zero-copy cfire::str_ref");
        }
        {
            cfire::ir::IrProgram bad_str;
            bad_str.cf = &*chk;
            cfire::ir::IrFnDecl fn;
            fn.ast.name = "main";
            auto init = std::make_unique<cfire::ir::IrExpr>();
            init->type = chk->type_table.make_borrow(cfire::frontend::TypeId::Str());
            init->node = cfire::ir::IrMatchExpr{};
            auto st = std::make_unique<cfire::ir::IrStmt>();
            cfire::ir::IrVarDecl vd;
            vd.name = "ch";
            vd.cpp_name = "ch";
            vd.type = chk->type_table.make_borrow(cfire::frontend::TypeId::Str());
            vd.force_str_view = true;
            vd.init = std::move(init);
            st->node = std::move(vd);
            fn.body.push_back(std::move(st));
            bad_str.functions.push_back(std::move(fn));
            auto diags = cfire::ir::verify_ir(bad_str);
            require(!diags.empty() && diags[0].message.contains("str view binding"),
                "verify_ir rejects force_str_view on IrMatchExpr initializer");
        }
        {
            cfire::ir::IrProgram bad_sl;
            bad_sl.cf = &*chk;
            cfire::ir::IrFnDecl fn;
            fn.ast.name = "main";
            auto init = std::make_unique<cfire::ir::IrExpr>();
            init->type = chk->type_table.make_slice(cfire::frontend::TypeId::Int64());
            cfire::ir::IrFnCall bad_call;
            bad_call.callee_name = "mk";
            bad_call.cpp_symbol = "mk";
            init->node = std::move(bad_call);
            auto st = std::make_unique<cfire::ir::IrStmt>();
            cfire::ir::IrVarDecl vd;
            vd.name = "sv";
            vd.cpp_name = "sv";
            vd.type = init->type;
            vd.force_slice_view = true;
            vd.init = std::move(init);
            st->node = std::move(vd);
            fn.body.push_back(std::move(st));
            bad_sl.functions.push_back(std::move(fn));
            auto diags = cfire::ir::verify_ir(bad_sl);
            require(!diags.empty() && diags[0].message.contains("slice view binding"),
                "verify_ir rejects force_slice_view on IrFnCall initializer");
        }
    }

    std::println("--- PASS: test_typed_hir_lowering_and_verifier");
}
