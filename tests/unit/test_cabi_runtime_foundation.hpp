#pragma once
// tests/unit/test_cabi_runtime_foundation.hpp — C-ABI Runtime, Language & Stdlib Foundation Tests

#include "../test_harness.hpp"
#include "../../src/codegen.hpp"

void test_cabi_runtime_foundation(const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_cabi_runtime_foundation");
    cfire::StdlibRegistry::instance().init(rt_dir);

    // 1. Variadic `...` parameters restricted to `runtime/std/`
    require_sema_error(R"CF(package main
fn bad_var(a: i64, ...rest: i64) -> i64 {
    return a + i64(rest.length())
}
fn main() {}
)CF", "cfire/STDLIB-ABI-LEAK", "user_variadic.cf");

    require_sema_ok(R"CF(package testvar
pub fn sum_var(base: i64, ...xs: i64) -> i64 {
    mut acc := base
    for x in xs {
        acc += x
    }
    return acc
}
)CF", (rt_dir / "std" / "core" / "testvar" / "testvar.cf").string());

    // 2. Package-private `_`-prefixed struct fields & `abi.*` handle opacity
    {
        ScopedTempDir dir("p4_priv_fields");
        (void)dir.file("vault/vault.cf", R"CF(package vault

pub type SecretBox struct {
    pub_id: i64,
    _pin: i64,
}

fn (SecretBox) create(id: i64, pin: i64) -> SecretBox {
    return SecretBox{pub_id: id, _pin: pin}
}

fn (self: SecretBox) verify(guess: i64) -> bool {
    return self._pin == guess
}
)CF");
        auto main_ok = dir.file("main_ok.cf", R"CF(package main
import "./vault"

fn main() {
    b := vault.SecretBox.create(7, 4242)
    assert_eq(b.pub_id, 7)
    assert(b.verify(4242))
    assert(!b.verify(1111))
    println("priv-field-ok")
}
)CF");
        run_cfire(std::format("run --no-cache \"{}\"", main_ok.string()))
            .assert_ok("package-private _field allowed via public constructor & method")
            .assert_contains("priv-field-ok");

        auto main_bad_read = dir.file("main_bad_read.cf", R"CF(package main
import "./vault"

fn main() {
    b := vault.SecretBox.create(7, 4242)
    _ = b._pin
}
)CF");
        run_cfire(std::format("build --no-cache \"{}\"", main_bad_read.string()))
            .assert_fail("cross-package read of _field fails")
            .assert_contains("cfire/PRIVATE-SYMBOL");

        auto main_bad_lit = dir.file("main_bad_lit.cf", R"CF(package main
import "./vault"

fn main() {
    b := vault.SecretBox{pub_id: 1, _pin: 2}
    _ = b
}
)CF");
        run_cfire(std::format("build --no-cache \"{}\"", main_bad_lit.string()))
            .assert_fail("cross-package struct literal with _field fails")
            .assert_contains("cfire/PRIVATE-SYMBOL");
    }

    // Stdlib struct can hold private `_h: abi.Handle` while exposing public struct,
    // and cannot be struct-literal constructed or accessed from outside `runtime/std/`.
    require_sema_ok(R"CF(package testabi
pub type HandleBox struct {
    _h: abi.Handle,
}
fn (HandleBox) empty() -> HandleBox {
    return HandleBox{_h: abi.null_handle()}
}
fn (self: HandleBox) valid() -> bool {
    return !abi.is_null(self._h)
}
)CF", (rt_dir / "std" / "core" / "testabi" / "testabi.cf").string());

    require_sema_error(R"CF(package testabi
pub type LeakedHandle struct {
    h: abi.Handle,
}
)CF", "cfire/STDLIB-ABI-LEAK", (rt_dir / "std" / "core" / "testabi" / "leaked_handle.cf").string());

    // 3. Static methods `fn (Type) name(...)` & generic `fn (Box[T]) make(...)` (local + cross-package)
    {
        ScopedTempDir dir("p4_static_methods");
        (void)dir.file("shapes/shapes.cf", R"CF(package shapes

pub type Point struct {
    x: i64,
    y: i64,
}

fn (Point) origin() -> Point {
    return Point{x: 0, y: 0}
}

fn (Point) pair[T: Formattable](a: T, b: T) -> str {
    return "{a}:{b}"
}

pub type PairBox[A, B] struct {
    first: A,
    second: B,
}

fn (PairBox[A, B]) make(a: A, b: B) -> PairBox[A, B] {
    return PairBox[A, B]{first: a, second: b}
}

fn (PairBox[A, B]) describe(p: PairBox[A, B]) -> str {
    return "pair"
}
)CF");
        auto main_static = dir.file("main.cf", R"CF(package main
import "./shapes"

type Box[T] struct {
    val: T,
}

fn (Box[T]) make(v: T) -> Box[T] {
    return Box[T]{val: v}
}

fn (Box[T]) singleton(v: T) -> Box[T] {
    return Box[T]{val: v}
}

fn main() {
    o := shapes.Point.origin()
    assert_eq(o.x, 0)
    assert_eq(o.y, 0)
    pstr := shapes.Point.pair[i64](3, 4)
    assert_eq(pstr, "3:4")

    pb := make(shapes.PairBox[i64, str], 9, "ok")
    assert_eq(pb.first, 9)
    assert_eq(pb.second, "ok")
    assert_eq(shapes.PairBox.describe[i64, str](pb), "pair")

    b := make(Box[i64], 55)
    b2 := Box.singleton[str]("hi")
    assert_eq(b.val, 55)
    assert_eq(b2.val, "hi")
    println("static-methods-ok")
}
)CF");
        run_cfire(std::format("run --no-cache \"{}\"", main_static.string()))
            .assert_ok("static methods and generic constructors execute cleanly")
            .assert_contains("static-methods-ok");
    }

    // 4. Extended capability bounds (`Equatable`, `Hashable`, `Formattable`, `Default`)
    run_cfire_source(R"CF(package main

type Tag struct {
    label: str,
}

fn is_equal[T: Equatable](a: T, b: T) -> bool {
    return a == b
}

fn render[T: Formattable](x: T) -> str {
    return "{x}"
}

fn same_key[T: Hashable](a: T, b: T) -> bool {
    _ = a
    _ = b
    return true
}

fn zero_like[T: Default](_x: T) -> bool {
    return true
}

fn main() {
    assert(is_equal(Tag{label: "a"}, Tag{label: "a"}))
    assert(render(42) == "42")
    k1 := "k1"
    assert(same_key(k1, k1))
    assert(same_key(Tag{label: "a"}, Tag{label: "b"}))
    assert(zero_like(0))
    println("cap-bounds-ok")
}
)CF", "p4_cap_bounds_ok")
        .assert_ok("Equatable/Hashable/Formattable/Default bounds work")
        .assert_contains("cap-bounds-ok");

    require_sema_error(R"CF(package main
fn bad_eq[T: Equatable](a: T, b: T) -> bool { return a == b }
fn main() {
    f := || -> void {}
    _ = bad_eq(f, f)
}
)CF", "cfire/UNSATISFIED-CONSTRAINT", "bad_equatable.cf");

    require_sema_error(R"CF(package main
fn bad_hash[T: Hashable](x: T) -> bool { _ = x; return true }
fn main() {
    mut p := make(own[i64], 42)
    _ = bad_hash(move p)
}
)CF", "cfire/UNSATISFIED-CONSTRAINT", "bad_hashable.cf");

    require_sema_error(R"CF(package main
fn bad_fmt[T: Formattable](x: T) -> str { return "{x}" }
fn main() {
    f := || -> void {}
    _ = bad_fmt(f)
}
)CF", "cfire/UNSATISFIED-CONSTRAINT", "bad_formattable.cf");

    require_sema_error(R"CF(package main
type Show interface {
    fn show() -> str
}
fn need_def[T: Default](x: T) -> bool { _ = x; return true }
fn check_ifc(s: Show) -> bool { return need_def(s) }
fn main() {}
)CF", "cfire/UNSATISFIED-CONSTRAINT", "bad_default.cf");

    // 5. Stdlib-only `drop()` RAII + move-zeroing vs user-code ordinary `drop()`
    // Outside runtime/std/, `drop()` is an ordinary method (no move-only, no RAII error on copy)
    run_cfire_source(R"CF(package main

type UserCounter struct {
    n: i64,
}

fn (mut self: UserCounter) drop() {
    self.n += 1
}

fn main() {
    mut a := UserCounter{n: 10}
    b := a
    a.drop()
    assert_eq(a.n, 11)
    assert_eq(b.n, 10)
    println("user-drop-ordinary-ok")
}
)CF", "p4_user_drop_ordinary")
        .assert_ok("user drop() outside runtime/std/ stays an ordinary method")
        .assert_contains("user-drop-ordinary-ok");

    // Invalid stdlib drop() signature inside runtime/std/ is rejected
    require_sema_error(R"CF(package testdrop
pub type BadDrop struct {
    _h: abi.Handle,
}
fn (self: BadDrop) drop() {}
)CF", "cfire/STDLIB-ABI-LEAK", (rt_dir / "std" / "core" / "testdrop" / "bad_drop.cf").string());

    // Valid stdlib drop() marks struct move-only (copy rejected with cfire/MOVE-REQUIRED)
    require_sema_error(R"CF(package testdrop
pub type GoodDrop struct {
    _h: abi.Handle,
}
fn (mut self: GoodDrop) drop() {
    self._h = abi.null_handle()
}
fn copy_it(x: GoodDrop) {
    y := x
    _ = y
}
)CF", "cfire/MOVE-REQUIRED", (rt_dir / "std" / "core" / "testdrop" / "good_drop_copy.cf").string());

    // Compiled & executed RAII + move-zeroing test:
    // Use analyze -> lower_to_ir -> Emitter on a stdlib-pathed source + main() to verify drop runs once (not double-dropped across moves).
    {
        const std::string raii_src = R"CF(package main

extern "C" fn cfire_test_make_handle() -> abi.Handle
extern "C" fn cfire_test_drop_bump() -> void
extern "C" fn cfire_test_drop_count() -> i64

type Guarded struct {
    _h: abi.Handle,
}

fn (mut self: Guarded) drop() {
    if !abi.is_null(self._h) {
        cfire_test_drop_bump()
        self._h = abi.null_handle()
    }
}

fn make_guarded() -> Guarded {
    g := Guarded{_h: cfire_test_make_handle()}
    return g
}

fn main() {
    if true {
        mut a := make_guarded()
        b := move a
        _ = &b
    }
    assert_eq(cfire_test_drop_count(), 1)
    println("stdlib-raii-drop-ok")
}
)CF";
        const std::string virtual_std_path = (rt_dir / "std" / "core" / "testraii" / "raii.cf").string();
        auto ast = cfire::frontend::parse_source(virtual_std_path, raii_src);
        require(ast.has_value(), "parse stdlib RAII drop test");
        if (ast) {
            auto chk = cfire::frontend::analyze(std::move(*ast));
            require(chk.has_value(), std::format("sema stdlib RAII test: {}", chk.has_value() ? "" : chk.error()));
            if (chk) {
                auto hir = cfire::ir::lower_to_ir(*chk, false);
                auto hdiags = cfire::ir::verify_ir(hir);
                require(hdiags.empty(), "IR verify for stdlib RAII test");
                std::string emitted = cfire::frontend::Emitter(hir).emit_cpp();
                std::string full_cpp = emitted +
                    "\n#include <cstdint>\n"
                    "static int64_t g_test_drop_hits = 0;\n"
                    "static int g_dummy_handle = 1;\n"
                    "extern \"C\" void* cfire_test_make_handle() { return &g_dummy_handle; }\n"
                    "extern \"C\" void cfire_test_drop_bump() { ++g_test_drop_hits; }\n"
                    "extern \"C\" int64_t cfire_test_drop_count() { return g_test_drop_hits; }\n";
                auto res = compile_and_run_cpp(full_cpp, rt_dir, "p4_stdlib_raii_drop");
                res.assert_ok("stdlib RAII drop() compiled and ran cleanly")
                   .assert_contains("stdlib-raii-drop-ok", "stdout confirms drop ran exactly once without double-drop");
            }
        }
    }

    std::println("--- PASS: test_cabi_runtime_foundation");
}
