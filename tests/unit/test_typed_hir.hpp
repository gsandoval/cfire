#pragma once
// tests/unit/test_typed_hir.hpp — Milestone 1 Structured Typed HIR Lowering & Verifier Gate Tests

#include "../test_harness.hpp"
#include "../../src/ir/lower.hpp"
#include "../../src/ir/verify.hpp"
#include "../../src/ir/dump.hpp"
#include "../../src/ir/layout.hpp"
#include "../../src/docgen/catalog.hpp"
#include <cctype>
#include <unordered_set>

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

            // Nightly fuzz strict-IR TypeKind::Unknown regression guards
            {
                auto p_arr = cfire::frontend::parse_source("arr_no_comma.cf", "package main\nfn main() {\n    xs := [1, 2 3]\n    _ = xs\n}\n");
                require(!p_arr.has_value(), "array literal missing comma fails at parse time");
                auto p_call = cfire::frontend::parse_source("call_no_comma.cf", "package main\nfn f(a: i32, b: i32) {}\nfn main() {\n    f(1 2)\n}\n");
                require(!p_call.has_value(), "call missing comma fails at parse time");
            }

            {
                auto ast = cfire::frontend::parse_source("null_pure_cf.cf", R"(package main
fn main() {
    x := null
    _ = x
}
)");
                require(ast.has_value(), "parse null_pure_cf.cf succeeds");
                auto chk = cfire::frontend::analyze_resilient(std::move(*ast));
                bool found = false, has_none_hint = false, has_ir_err = false;
                for (const auto& d : chk.errors) {
                    if (d.contains("cfire/UNDECLARED-IDENT")) found = true;
                    if (d.contains("none")) has_none_hint = true;
                    if (d.contains("cfire/IR-VERIFIER-ERROR")) has_ir_err = true;
                }
                require(found && has_none_hint && !has_ir_err, "null in pure .cf emits cfire/UNDECLARED-IDENT suggesting 'none'");
            }

            {
                auto ast = cfire::frontend::parse_source("nullptr_pure_cf.cf", R"(package main
fn main() {
    x := nullptr
    _ = x
}
)");
                require(ast.has_value(), "parse nullptr_pure_cf.cf succeeds");
                auto chk = cfire::frontend::analyze_resilient(std::move(*ast));
                bool found = false, has_none_hint = false, has_ir_err = false;
                for (const auto& d : chk.errors) {
                    if (d.contains("cfire/UNDECLARED-IDENT")) found = true;
                    if (d.contains("none")) has_none_hint = true;
                    if (d.contains("cfire/IR-VERIFIER-ERROR")) has_ir_err = true;
                }
                require(found && has_none_hint && !has_ir_err, "nullptr in pure .cf emits cfire/UNDECLARED-IDENT suggesting 'none'");
            }

            check_diag("build_unknown_qual_struct.cf", R"(package build
fn build(mut b: build.Project) {
    fast_crc := bexistsuild.CC{
        dir: "./c_deps/fastcrc",
    }
    _ = fast_crc
}
)", "cfire/UNDECLARED-TYPE", "undeclared qualifier in struct literal emits cfire/UNDECLARED-TYPE");

            check_diag("stdlib_method_without_parens.cf", R"(package main
import "core:sync/context"
fn main() {
    parent := context.background()
    _ = parent.is_cancelled.reason()
}
)", "cfire/INVALID-EXPR", "stdlib method accessed without () emits cfire/INVALID-EXPR");

            check_diag("user_method_without_parens.cf", R"(package main
type Box struct {
    v: i32
}
fn (self: Box) get_v() -> i32 {
    return self.v
}
fn main() {
    b := Box{v: 1}
    _ = b.get_v.other()
}
)", "cfire/INVALID-EXPR", "user struct method accessed without () emits cfire/INVALID-EXPR");

            check_diag("bad_namespace_sep_main.cf", R"(package main
fn main() {
    _ = main::ignore_twopha.contains("i32")
}
)", "cfire/INVALID-EXPR", "non-enum '::' separator in pure .cf emits cfire/INVALID-EXPR");

            check_diag("assert_eq_one_arg.cf", R"(package main
fn main() {
    assert_eq(true)
}
)", "cfire/WRONG-ARG-COUNT", "assert_eq with 1 arg emits cfire/WRONG-ARG-COUNT");

            check_diag("assert_ne_one_arg.cf", R"(package main
fn main() {
    assert_ne(1)
}
)", "cfire/WRONG-ARG-COUNT", "assert_ne with 1 arg emits cfire/WRONG-ARG-COUNT");

            check_diag("assert_zero_args.cf", R"(package main
fn main() {
    assert()
}
)", "cfire/WRONG-ARG-COUNT", "assert with 0 args emits cfire/WRONG-ARG-COUNT");

            check_diag("black_box_zero_args.cf", R"(package main
fn main() {
    _ = black_box()
}
)", "cfire/WRONG-ARG-COUNT", "black_box with 0 args emits cfire/WRONG-ARG-COUNT");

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

    // 2. C-ABI layout static invariants matching runtime/cfire_abi.h and src/ir/layout.hpp
    {
        static_assert(sizeof(cfire_str_view) == 2u * sizeof(std::size_t), "cfire_str_view size");
        static_assert(sizeof(cfire_owned_str) == 3u * sizeof(std::size_t), "cfire_owned_str size");
        static_assert(sizeof(cfire_owned_vec) == 3u * sizeof(std::size_t), "cfire_owned_vec size");
        static_assert(sizeof(cfire_error) == 8u + 3u * sizeof(std::size_t) + sizeof(void*), "cfire_error size");
        static_assert(sizeof(cfire_fmt_spec) == 16u, "cfire_fmt_spec size");
        static_assert(sizeof(cfire_handle_t) == sizeof(void*), "cfire_handle_t size");
        static_assert(sizeof(void*) != 8u || sizeof(cfire_error) == 40u, "64-bit cfire_error == 40");
        static_assert(sizeof(void*) != 8u || sizeof(cfire_owned_str) == 24u, "64-bit cfire_owned_str == 24");
        static_assert(sizeof(void*) != 8u || sizeof(cfire_owned_vec) == 24u, "64-bit cfire_owned_vec == 24");
        static_assert(sizeof(void*) != 8u || sizeof(cfire_str_view) == 16u, "64-bit cfire_str_view == 16");
    }

    // 3. Nightly Fuzz & undeclared-type rejection tests (make, StructLitExpr, own[T].from_raw, generic calls)
    {
        auto expect_undeclared_type = [&](std::string_view src, std::string_view label) {
            auto parsed = cfire::frontend::parse_source(std::string(label), src);
            require(parsed.has_value(), std::format("{}: parse succeeds", label));
            if (!parsed) return;
            auto chk = cfire::frontend::analyze(std::move(*parsed));
            bool has_diag = !chk.has_value() && (chk.error().contains("cfire/UNDECLARED-TYPE") || chk.error().contains("cfire/UNKNOWN-STDLIB-TYPE"));
            if (chk.has_value()) {
                for (const auto& e : chk->errors) {
                    if (e.contains("cfire/UNDECLARED-TYPE") || e.contains("cfire/UNKNOWN-STDLIB-TYPE")) {
                        has_diag = true;
                        break;
                    }
                }
            }
            if (!has_diag) {
                std::println(stderr, "  expected UNDECLARED-TYPE for {}: got {}", label,
                    chk.has_value() ? std::string("<ok>") : chk.error());
            }
            require(has_diag, std::format("{}: reports UNDECLARED-TYPE / UNKNOWN-STDLIB-TYPE", label));
        };

        // Reproducer from Nightly Fuzz run 51033214475 (v0.15.2)
        expect_undeclared_type(R"CF(package main
type BIox struct {
    v: i32
}
fn main() {
    b := make(own[Box], Box{v: 3})
    p := b.release()
    b2 := own[Box].from_raw(p)
    println("{}", b2.v)
}
)CF", "nightly_fuzz_51033214475.cf");

        expect_undeclared_type(R"CF(package main
fn main() {
    x := UnknownStruct{x: 1}
    println("{}", x.x)
}
)CF", "bare_unknown_struct_lit.cf");

        expect_undeclared_type(R"CF(package main
fn main() {
    b := make(own[UnknownStruct])
    println("{}", b)
}
)CF", "unknown_type_in_make_own.cf");

        expect_undeclared_type(R"CF(package main
type RealBox struct {
    v: i32
}
fn main() {
    b := make(own[RealBox], RealBox{v: 3})
    p := b.release()
    b2 := own[UnknownStruct].from_raw(p)
    println("{}", b2.v)
}
)CF", "unknown_type_in_own_from_raw.cf");

        expect_undeclared_type(R"CF(package main
fn id[T](x: T) -> T {
    return x
}
fn main() {
    v := id[UnknownStruct](1)
    _ = v
}
)CF", "unknown_type_in_generic_call.cf");
    }

    // 4. Stdlib Catalog Parity: every non-build type has closed methods, and every C11-eligible
    //    non-retired method matches StdlibCatalogIndex::find_type_method.
    {
        const auto& idx = cfire::frontend::StdlibCatalogIndex::instance();
        for (const auto& mod : cfire::doc::stdlib_catalog()) {
            if (mod.ns_alias == "build") continue;
            for (const auto& t : mod.types) {
                std::string base_t = t;
                if (auto br = base_t.find('['); br != std::string::npos) base_t.erase(br);
                if (base_t.empty()) continue;
                require(idx.has_closed_methods(mod.ns_alias + "." + base_t),
                    std::format("stdlib type {}.{} has closed method surface", mod.ns_alias, base_t));
            }
        }
        struct ExpectedMethods {
            std::string_view type_name;
            std::vector<std::string_view> methods;
        };
        const std::vector<ExpectedMethods> expected = {
            {"sqlite.Conn", {"close", "exec", "query", "query_scalar_i64", "query_scalar_f64", "query_scalar_str", "user_version", "set_user_version", "load_extension", "has_cipher_support", "apply_key", "rekey"}},
            {"json.Value", {"is_null", "is_bool", "is_int", "is_float", "is_number", "is_string", "is_array", "is_object", "as_bool", "as_int", "as_float", "as_str", "as_array", "get", "at", "size", "length", "keys"}},
            {"sync.Channel", {"send", "recv", "try_recv", "recv_timeout", "recv_ctx", "length", "close"}},
            {"sync.Mutex", {"lock", "try_lock", "unlock", "get", "set", "with_lock"}},
            {"sync.MutexGuard", {"get", "set", "unlock"}},
            {"sync.Atomic", {"load", "store", "add", "sub", "fetch_add", "fetch_sub", "cas"}},
            {"collections.Set", {"insert", "upsert", "contains", "remove", "length", "is_empty", "clear", "extend", "union", "intersection", "difference", "symmetric_difference", "is_subset", "is_superset", "is_disjoint", "to_slice"}},
            {"collections.SortedSet", {"insert", "upsert", "contains", "remove", "length", "is_empty", "clear", "extend", "union", "intersection", "difference", "symmetric_difference", "is_subset", "is_superset", "is_disjoint", "to_slice", "first", "last"}},
            {"collections.Map", {"contains", "get", "insert", "upsert", "remove", "keys", "values", "entries", "length", "is_empty", "clear"}},
            {"collections.SortedMap", {"contains", "get", "insert", "upsert", "remove", "keys", "values", "entries", "length", "is_empty", "clear", "first", "last"}},
            {"collections.PriorityQueue", {"push", "peek", "top", "pop", "length", "is_empty", "clear"}},
            {"collections.MinQueue", {"push", "peek", "top", "pop", "length", "is_empty", "clear"}},
            {"collections.Deque", {"push_back", "push_front", "pop_back", "pop_front", "front", "back", "get", "length", "is_empty", "clear"}},
            {"http.Request", {"param", "query", "header"}},
            {"http.Response", {"set_header", "text", "json", "html", "redirect", "not_found"}},
            {"http.Router", {"make", "get", "post", "put", "delete_", "patch", "all", "ws", "dispatch", "use"}},
            {"http.HttpServer", {"make", "set_limits", "enable_tls_files", "enable_tls_pem", "serve_once", "listen_and_serve", "serve_in_background", "port", "is_tls", "websocket_sessions", "stop"}},
            {"websocket.Conn", {"send_text", "send_binary", "recv_text", "recv_binary", "ping", "pong", "set_timeout_ms", "set_max_frame_size", "close", "is_open", "is_tls"}},
            {"websocket.Server", {"make", "accept", "set_limits", "port", "is_tls", "enable_tls_files", "enable_tls_pem", "sessions", "serve_once", "listen_and_serve", "serve_in_background", "stop"}},
        };
        std::vector<std::string> missing;
        for (const auto& em : expected) {
            auto dot = em.type_name.find('.');
            std::string_view ns = dot == std::string_view::npos ? std::string_view{} : em.type_name.substr(0, dot);
            std::string_view base_t = dot == std::string_view::npos ? em.type_name : em.type_name.substr(dot + 1);
            for (const auto m : em.methods) {
                bool found = idx.find_type_method(em.type_name, m) != nullptr ||
                             idx.find_ns_fn(ns, std::format("{}.{}", base_t, m)) != nullptr ||
                             (em.type_name == "http.HttpServer" && idx.find_ns_fn("http", std::format("Server.{}", m)) != nullptr);
                if (!found) {
                    missing.push_back(std::format("{}.{}", em.type_name, m));
                }
            }
        }
        if (!missing.empty()) {
            std::string joined;
            for (const auto& s : missing) joined += (joined.empty() ? "" : ", ") + s;
            std::println(stderr, "  stdlib catalog parity missing methods: {}", joined);
        }
        require(missing.empty(), "all C11-eligible non-retired stdlib methods exist in StdlibCatalogIndex");
    }

    // 5. Deterministic identifier typo-mutation harness: Sema acceptance must guarantee verify_ir() passes.
    {
        static const std::unordered_set<std::string_view> kKeywords = {
            "package", "import", "as", "fn", "mut", "type", "struct", "enum", "interface", "pub",
            "if", "else", "for", "in", "while", "match", "return", "break", "continue", "defer",
            "try", "or", "none", "true", "false", "and", "not", "own", "shared", "make", "main",
            "bool", "str", "byte", "char", "i8", "i16", "i32", "i64", "u8", "u16", "u32", "u64",
            "isize", "usize", "f32", "f64", "void", "println", "print", "eprintln", "assert"
        };
        const std::vector<std::pair<std::string_view, std::string_view>> seeds = {
            {"own_box.cf", R"CF(package main
type Box struct {
    v: i32
}
fn main() {
    b := make(own[Box], Box{v: 3})
    p := b.release()
    b2 := own[Box].from_raw(p)
    println("{}", b2.v)
}
)CF"},
            {"struct_method.cf", R"CF(package main
type Point struct {
    x: i64
    y: i64
}
fn (p: Point) sum() -> i64 {
    return p.x + p.y
}
fn main() {
    pt := Point{x: 1, y: 2}
    println("{}", pt.sum())
}
)CF"},
            {"enum_match.cf", R"CF(package main
type Shape enum {
    Dot,
    Rect(i64, i64),
}
fn area(s: Shape) -> i64 {
    return match s {
        Dot => 0,
        Rect(w, h) => w * h,
    }
}
fn main() {
    println("{}", area(Shape.Rect(3, 4)))
}
)CF"},
            {"collections_map.cf", R"CF(package main
import "core:collections"
fn main() {
    mut counts := make(collections.Map[str, i64])
    counts.insert("a", 1)
    println("{}", counts.get("a") or 0)
}
)CF"},
            {"json_methods.cf", R"CF(package main
import "core:json"
fn main() {
    doc := json.parse("{\"k\":42}") or { return }
    v := doc.get("k")
    println("{}", v.as_int() or 0)
}
)CF"},
            {"closures.cf", R"CF(package main
fn apply(x: i64, f: fn(i64) -> i64) -> i64 {
    return f(x)
}
fn main() {
    scale: i64 = 3
    res := apply(5, |n: i64| -> i64 { return n * scale })
    println("{}", res)
}
)CF"},
            {"fallible_try.cf", R"CF(package main
fn parse_pos(x: i64) -> i64! {
    if x < 0 { return error("neg") }
    return x
}
fn run(v: i64) -> i64! {
    a := try parse_pos(v)
    return a + 1
}
fn main() {
    println("{}", run(4) or -1)
}
)CF"},
            {"optionals.cf", R"CF(package main
fn find_gt(xs: []i64, lim: i64) -> i64? {
    for x in xs {
        if x > lim { return x }
    }
    return none
}
fn main() {
    nums := [1, 5, 9]
    println("{}", find_gt(nums, 4) or 0)
}
)CF"},
            {"generics.cf", R"CF(package main
fn pick_first[T](a: T, _b: T) -> T {
    return a
}
fn main() {
    println("{}", pick_first[i64](10, 20))
}
)CF"},
            {"interface_impl.cf", R"CF(package main
type Named interface {
    fn label() -> str
}
type Item struct {
    name: str
}
fn (it: Item) label() -> str {
    return it.name
}
fn show[T: Named](v: T) -> str {
    return v.label()
}
fn main() {
    it := Item{name: "ok"}
    println("{}", show(it))
}
)CF"},
            {"sync_chan.cf", R"CF(package main
import "core:sync"
fn main() {
    mut ch := make(sync.Channel[i32], 4)
    ch.send(7)
    println("{}", ch.recv() or 0)
    ch.close()
}
)CF"},
            {"slice_ops.cf", R"CF(package main
fn main() {
    mut items := make([]str, 0)
    items.push("a")
    items.push("b")
    println("{}", str.join(items, ","))
}
)CF"},
        };

        auto is_ident_char = [](char c) {
            return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
        };
        std::size_t mutants_tested = 0;
        std::size_t ir_failures = 0;
        for (const auto& [name, src] : seeds) {
            std::vector<std::pair<std::size_t, std::size_t>> idents;
            std::unordered_set<std::string> seen;
            bool in_str = false;
            for (std::size_t i = 0; i < src.size();) {
                if (src[i] == '"' && (i == 0 || src[i - 1] != '\\')) {
                    in_str = !in_str;
                    ++i;
                    continue;
                }
                if (in_str) { ++i; continue; }
                if (std::isalpha(static_cast<unsigned char>(src[i])) || src[i] == '_') {
                    std::size_t j = i + 1;
                    while (j < src.size() && is_ident_char(src[j])) ++j;
                    std::string_view tok = src.substr(i, j - i);
                    if (tok.size() >= 2 && !kKeywords.contains(tok) && seen.insert(std::string(tok)).second) {
                        idents.emplace_back(i, j - i);
                    }
                    i = j;
                } else {
                    ++i;
                }
            }
            std::size_t per_seed = 0;
            for (const auto& [pos, len] : idents) {
                if (per_seed >= 18) break;
                for (int kind = 0; kind < 2 && per_seed < 18; ++kind) {
                    std::string mut_src(src);
                    if (kind == 0) {
                        mut_src.insert(pos + 1, "I");
                    } else if (len >= 2) {
                        std::swap(mut_src[pos], mut_src[pos + 1]);
                    } else {
                        mut_src.push_back('x');
                    }
                    ++per_seed;
                    ++mutants_tested;
                    std::string mname = std::format("typo_{}_{}", per_seed, name);
                    auto parsed = cfire::frontend::parse_source(mname, mut_src);
                    if (!parsed) continue;
                    auto chk = cfire::frontend::analyze(std::move(*parsed));
                    if (!chk || !chk->errors.empty()) continue;
                    auto prog = cfire::ir::lower_to_ir(*chk, false);
                    auto verrs = cfire::ir::verify_ir(prog);
                    if (!verrs.empty()) {
                        ++ir_failures;
                        std::println(stderr, "  typo mutant {} passed Sema but failed verify_ir: {}", mname, verrs[0].message);
                    }
                }
            }
        }
        require(mutants_tested >= 80, std::format("typo harness ran >= 80 mutants (ran {})", mutants_tested));
        require(ir_failures == 0, std::format("typo harness: 0 Sema->HIR verifier holes (found {})", ir_failures));
    }

    // 5b. Real-corpus typo-mutation sweep across tests/conformance/ and examples/ + http.Response field guard
    {
        auto parsed_resp = cfire::frontend::parse_source("http_resp_bad_field.cf", R"CF(package main
import "core:net/http"
fn main() {
    r := http.Response.text(200, "ok")
    println("{}", r.statqs_code)
}
)CF");
        require(parsed_resp.has_value(), "http_resp_bad_field parses");
        if (parsed_resp) {
            auto chk_resp = cfire::frontend::analyze(std::move(*parsed_resp));
            bool got_unk_field = !chk_resp.has_value() && chk_resp.error().contains("cfire/UNKNOWN-FIELD");
            if (chk_resp.has_value()) {
                for (const auto& e : chk_resp->errors) {
                    if (e.contains("cfire/UNKNOWN-FIELD")) { got_unk_field = true; break; }
                }
            }
            require(got_unk_field,
                std::format("http.Response.statqs_code must emit cfire/UNKNOWN-FIELD (got: {})",
                    chk_resp.has_value() ? std::string("<ok>") : chk_resp.error()));
        }

        static const std::unordered_set<std::string_view> kCorpusKeywords = {
            "package", "import", "as", "fn", "mut", "type", "struct", "enum", "interface", "pub",
            "if", "else", "for", "in", "while", "match", "return", "break", "continue", "defer",
            "try", "or", "none", "true", "false", "and", "not", "own", "shared", "make", "main",
            "bool", "str", "byte", "char", "i8", "i16", "i32", "i64", "u8", "u16", "u32", "u64",
            "isize", "usize", "f32", "f64", "void", "println", "print", "eprintln", "assert",
            "assert_eq", "assert_ne", "test", "Ok", "Err", "Some", "None", "move", "error"
        };
        auto is_id_ch = [](char c) {
            return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
        };
        std::vector<std::filesystem::path> corpus_files;
        std::error_code ec;
        for (const char* root : {"tests/conformance", "examples"}) {
            if (!std::filesystem::is_directory(root, ec)) continue;
            for (const auto& ent : std::filesystem::recursive_directory_iterator(root, ec)) {
                if (!ent.is_regular_file(ec) || ent.path().extension() != ".cf") continue;
                const std::string pstr = ent.path().generic_string();
                if (pstr.contains("parse_fail") || pstr.contains("_fail") ||
                    pstr.contains("_rejected") || pstr.contains("_error") ||
                    pstr.contains("ext_smoke") || pstr.contains(".cfire/")) continue;
                corpus_files.push_back(ent.path());
            }
        }
        std::ranges::sort(corpus_files);
        std::size_t files_used = 0;
        std::size_t corpus_mutants = 0;
        std::size_t corpus_ir_failures = 0;
        for (const auto& fp : corpus_files) {
            if (files_used >= 80) break;
            std::ifstream ifs(fp);
            if (!ifs) continue;
            std::ostringstream ss;
            ss << ifs.rdbuf();
            const std::string src = ss.str();
            if (src.empty() || src.size() > 16384) continue;
            if (src.contains("import cpp") || src.contains("import c ") || src.contains("import \"./") || src.contains("import \"../")) continue;
            if (src.contains("build.cf")) continue;
            if (fp.filename() == "build.cf") continue;

            std::vector<std::pair<std::size_t, std::size_t>> idents;
            std::unordered_set<std::string> seen;
            bool in_str = false;
            bool in_line_cmt = false;
            for (std::size_t i = 0; i < src.size();) {
                if (in_line_cmt) {
                    if (src[i] == '\n') in_line_cmt = false;
                    ++i;
                    continue;
                }
                if (!in_str && src[i] == '/' && i + 1 < src.size() && src[i + 1] == '/') {
                    in_line_cmt = true;
                    i += 2;
                    continue;
                }
                if (src[i] == '"' && (i == 0 || src[i - 1] != '\\')) {
                    in_str = !in_str;
                    ++i;
                    continue;
                }
                if (in_str) { ++i; continue; }
                if (std::isalpha(static_cast<unsigned char>(src[i])) || src[i] == '_') {
                    std::size_t j = i + 1;
                    while (j < src.size() && is_id_ch(src[j])) ++j;
                    std::string_view tok = std::string_view(src).substr(i, j - i);
                    if (tok.size() >= 3 && !kCorpusKeywords.contains(tok) && seen.insert(std::string(tok)).second) {
                        idents.emplace_back(i, j - i);
                    }
                    i = j;
                } else {
                    ++i;
                }
            }
            if (idents.size() < 2) continue;
            ++files_used;
            std::size_t per_file = 0;
            const std::size_t step = std::max<std::size_t>(1, idents.size() / 5);
            for (std::size_t idx = 0; idx < idents.size() && per_file < 5; idx += step) {
                const auto [pos, len] = idents[idx];
                std::string mut_src = src;
                if (per_file % 2 == 0) mut_src.insert(pos + 1, "q");
                else std::swap(mut_src[pos], mut_src[pos + 1]);
                ++per_file;
                ++corpus_mutants;
                std::string mname = std::format("cmut_{}_{}", per_file, fp.filename().string());
                auto parsed = cfire::frontend::parse_source(mname, mut_src);
                if (!parsed) continue;
                auto chk = cfire::frontend::analyze(std::move(*parsed));
                if (!chk || !chk->errors.empty()) continue;
                auto prog = cfire::ir::lower_to_ir(*chk, false);
                auto verrs = cfire::ir::verify_ir(prog);
                if (!verrs.empty()) {
                    ++corpus_ir_failures;
                    if (corpus_ir_failures <= 10) {
                        std::println(stderr, "  corpus mutant {} ({}) passed Sema but failed verify_ir: {}",
                            mname, fp.string(), verrs[0].message);
                    }
                }
            }
        }
        require(corpus_mutants >= 150, std::format("real-corpus typo sweep ran >= 150 mutants (ran {} across {} files)", corpus_mutants, files_used));
        require(corpus_ir_failures == 0, std::format("real-corpus typo sweep: 0 Sema->HIR verifier holes (found {})", corpus_ir_failures));
    }

    // 6. C11 string-view naming/ownership hygiene invariant
    {
        auto read_all = [](const std::filesystem::path& p) -> std::string {
            std::ifstream ifs(p);
            if (!ifs) return {};
            std::ostringstream ss;
            ss << ifs.rdbuf();
            return ss.str();
        };
        const std::string c11_rt = read_all("runtime/cfire_c11_rt.h");
        const std::string c11_body = read_all("src/codegen/c11/c11_emit_body.hpp");
        require(!c11_rt.empty() && !c11_body.empty(), "C11 runtime & emitter headers readable for hygiene check");
        require(!c11_rt.contains("cfire_c11_str_from_view"),
            "runtime/cfire_c11_rt.h must not define or call ambiguous cfire_c11_str_from_view");
        require(!c11_body.contains("cfire_c11_str_from_view"),
            "src/codegen/c11/c11_emit_body.hpp must not call ambiguous cfire_c11_str_from_view");
        require(!c11_body.contains("cfire_c11_str_copy_if_owned(cfire_c11_str_borrow_view("),
            "src/codegen/c11/c11_emit_body.hpp must never wrap cfire_c11_str_borrow_view in cfire_c11_str_copy_if_owned");
    }

    std::println("--- PASS: test_typed_hir_lowering_and_verifier");
}
