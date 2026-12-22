#include "../test_harness.hpp"


// fix-its are produced by the real pipeline (structured facts), not by re-parsing strings.
inline auto first_diag_with_code(std::string_view file, std::string_view src, std::string_view code)
    -> cfire::diag::StructuredDiagnostic {
    cfire::analysis::CheckOptions opts;
    opts.verify_cpp_backend = false;
    opts.resolve_sibling_packages = false;
    for (auto& d : cfire::analysis::check_source(file, src, opts)) {
        if (d.code == code) return d;
    }
    return {};
}

void test_sema_intent_and_move_diagnostics() {
    std::println("=== RUN   test_sema_intent_and_move_diagnostics");

    require_sema_error(R"(package main
fn bump(mut x: i32) { x += 1 }
fn main() { mut val: i32 = 10; bump(val) }
)", "cfire/MUT-CALLSITE", "bad_mut.cf");

    require_sema_error(R"(package main
fn consume(move s: str) { println("{}", s) }
fn main() { msg := "secret"; consume(move msg); println("{}", msg) }
)", "cfire/USE-AFTER-MOVE", "use_after_move.cf");

    require_sema_error(R"(package main
type Shape enum { Circle(f64), Rect(f64, f64), Empty }
fn main() {
    s := Shape::Circle(1.0)
    match s {
        Circle(r) => { println("{}", r) }
        Rect(w, h) => { println("{}", w) }
    }
}
)", "cfire/NON-EXHAUSTIVE-MATCH", "non_exhaustive.cf");

    require_sema_error(R"(package main
type Counter struct { Val: i32 }
fn (mut c: Counter) inc() { c.Val += 1 }
fn main() { imm_c := Counter{Val: 0}; imm_c.inc() }
)", "cfire/MUT-RECEIVER", "mut_receiver.cf");


    require_sema_error(R"(package main
fn mutate_val(mut target: i32) { target += 1 }
fn main() { imm_v: i32 = 10; mutate_val(mut imm_v) }
)", "cfire/IMMUTABLE-MUT-ARG", "imm_mut_arg.cf");

    require_sema_error(R"(package main
fn transfer(mut from: i32, mut to: i32) { from -= 10; to += 10 }
fn main() { mut acc: i32 = 100; transfer(mut acc, mut acc) }
)", "cfire/MUT-ALIAS", "mut_alias.cf");

    // Unreachable match arm diagnostics (cfire/UNREACHABLE-MATCH-ARM)
    require_sema_error(R"(package main
fn classify(s: []str) -> str {
    match s {
        []                   => { return "empty" }
        [head, ..tail]       => { return "head=" + head }
        [first, ..mid, last] => { return first + ".." + last }
    }
    return "other"
}
fn main() {}
)", "cfire/UNREACHABLE-MATCH-ARM", "unreachable_slice.cf");

    require_sema_error(R"(package main
type Token enum { Ident(str), Eof }
fn main() {
    t := Token::Eof
    match t {
        Ident(s) => { println("{}", s) }
        Ident(s2) => { println("{}", s2) }
        Eof => {}
    }
}
)", "cfire/UNREACHABLE-MATCH-ARM", "duplicate_enum_arm.cf");

    require_sema_error(R"(package main
fn main() {
    x := 10
    match x {
        1 => { println("one") }
        _ => { println("wild") }
        2 => { println("two") }
    }
}
)", "cfire/UNREACHABLE-MATCH-ARM", "after_wildcard_arm.cf");

    // SAFE-P0-01: Origin & Loan Invalidation (cfire/USE-AFTER-FREE)
    require_sema_error(R"(package main
fn consume(move s: str) { println("{}", s) }
fn main() {
    mut msg := "hello"
    view := msg[0..2]
    consume(move msg)
    println("{}", view)
}
)", "cfire/USE-AFTER-FREE", "uaf_after_move.cf");

    require_sema_error(R"(package main
fn main() {
    mut nums: []i32 = [1, 2, 3]
    view := nums[0..2]
    nums.push(4)
    println("{}", view[0])
}
)", "cfire/USE-AFTER-FREE", "uaf_after_push_realloc.cf");

    require_sema_error(R"(package main
fn main() {
    mut nums: []i32 = [1, 2, 3]
    view := nums[0..2]
    nums = [10, 20]
    println("{}", view[0])
}
)", "cfire/USE-AFTER-FREE", "uaf_after_reassign.cf");

    // the scope-escape checks (DANGLING-POINTER, DANGLING-RETURN) guarded raw pointers and `&T` returns,
    // which are not cfire syntax any more; each old form is now a migration error.
    require_sema_error(R"(package main
fn main() {
    mut inner := 42
    p := &mut inner
}
)", "cfire/RAW-POINTER", "dangling_inner_scope.cf");

    require_sema_error(R"(package main
fn leak_ptr() -> *mut i32 {
    return none
}
fn main() {}
)", "cfire/RAW-POINTER", "dangling_return_ptr.cf");

    require_sema_error(R"(package main
fn leak_slice() -> &[]i32 {
    nums: []i32 = [1, 2, 3]
    return nums[0..2]
}
fn main() {}
)", "cfire/REFERENCE-TYPE", "dangling_return_slice.cf");

    // SAFE-P0-01: Iterator Invalidation (cfire/ITERATOR-INVALIDATION)
    require_sema_error(R"(package main
fn main() {
    mut items: []i32 = [1, 2, 3]
    for x in items {
        items.push(x * 2)
    }
}
)", "cfire/ITERATOR-INVALIDATION", "iter_invalidation.cf");

    // values are never null (no raw pointers); absence is `T?` and must be unwrapped.
    require_sema_error(R"(package main
fn main() {
    mut p: *mut i32 = none
}
)", "cfire/RAW-POINTER", "null_deref_none.cf");

    require_sema_error(R"(package main
type Session struct {
    id: i32
}
fn find(id: i32) -> Session? {
    return none
}
fn main() {
    s := find(1)
    println("{}", s.id)
}
)", "cfire/NULL-DEREF", "optional_not_unwrapped.cf");

    require_sema_ok(R"(package main
type Session struct {
    id: i32
}
fn find(id: i32) -> Session? {
    return none
}
fn main() {
    if s := find(1) {
        println("{}", s.id)
    }
}
)", "optional_unwrapped_ok.cf");

    // SAFE-P0-03: Compile-Time & Runtime Bounds Verification (cfire/INDEX-OUT-OF-BOUNDS & cfire::index_at)
    require_sema_error(R"(package main
fn main() {
    nums: []i32 = [10, 20, 30]
    println("{}", nums[-1])
}
)", "cfire/INDEX-OUT-OF-BOUNDS", "oob_negative_index.cf");

    require_sema_error(R"(package main
fn main() {
    arr: [4]i32 = [1, 2, 3, 4]
    println("{}", arr[4])
}
)", "cfire/INDEX-OUT-OF-BOUNDS", "oob_fixed_array_index.cf");

    {
        auto bounds_ast = cfire::frontend::parse_source("bounds_codegen.cf", R"(package main
import "core:collections"
fn check_codegen(idx: i32) -> i32 {
    arr: [4]i32 = [10, 20, 30, 40]
    nums: []i32 = [1, 2, 3]
    mut m := make(collections.Map[str, i32])
    m["k"] = 5
    mut sum := arr[2] + nums[idx] + m["k"]
    for i, v in nums {
        sum += nums[i] + v
    }
    return sum
}
fn main() {}
)");
        require(bounds_ast.has_value(), "parse bounds_codegen.cf (SAFE-P0-03)");
        if (bounds_ast) {
            auto checked = cfire::frontend::analyze(std::move(*bounds_ast));
            require(checked.has_value(), "analyze bounds_codegen.cf (SAFE-P0-03)");
            if (checked) {
                std::string cpp = cfire::frontend::emit_cpp(*checked);
                require(cpp.contains("cfire::index_at(nums, idx,"),
                    "dynamic slice indexing lowers to cfire::index_at (SAFE-P0-03)");
                require(cpp.contains("arr[2]"),
                    "proven in-bounds fixed-array constant index emits zero-overhead operator[] (SAFE-P0-03)");
                require(cpp.contains("nums[i]"),
                    "proven in-bounds loop index variable emits zero-overhead operator[] (SAFE-P0-03)");
                require(cpp.contains("m[\"k\"]"),
                    "map indexing emits direct operator[] (SAFE-P0-03)");
            }
        }
    }

    run_cfire_source(R"(package main
fn get_elem(nums: []i32, idx: i32) -> i32 {
    return nums[idx]
}
fn main() {
    nums: []i32 = [10, 20, 30]
    println("{}", get_elem(nums, 99))
}
)", "cfire_oob_panic")
        .assert_fail("dynamic out-of-bounds slice index exits non-zero (SAFE-P0-03)")
        .assert_contains("index 99 out of bounds for length 3", "dynamic OOB panic message (SAFE-P0-03)");

    // SAFE-02a: Compile-Time Divide-By-Zero Verification (cfire/DIVIDE-BY-ZERO)
    require_sema_error(R"(package main
fn main() {
    x := 100 / 0
    println("{}", x)
}
)", "cfire/DIVIDE-BY-ZERO", "div_by_zero.cf");

    require_sema_error(R"(package main
fn main() {
    mut x := 50
    x %= 0
}
)", "cfire/DIVIDE-BY-ZERO", "mod_assign_by_zero.cf");

    // SAFE-02b: Smart Pointer & Pointer Member-Access Null Verification (cfire/NULL-DEREF)
    require_sema_error(R"(package main
type Node struct { Val: i32 }
fn main() {
    mut box: own[Node] = none
    println("{}", box.Val)
}
)", "cfire/NULL-DEREF", "null_smart_ptr_member.cf");

    {
        auto valid_smart_ast = cfire::frontend::parse_source("valid_smart_ptr.cf", R"(package main
type Node struct { val: i32 }
fn main() {
    box := make(own[Node], Node{val: 7})
    println("{}", box.val)
}
)");
        require(valid_smart_ast.has_value(), "parse valid make(own[Node], v) (SAFE-02b)");
        if (valid_smart_ast) {
            auto checked = cfire::frontend::analyze(std::move(*valid_smart_ast));
            require(checked.has_value(), "sema accepts make(own[Node], v) non-null member access (SAFE-02b)");
        }
    }

    // SAFE-02c: Missing 'move' Call-Site Intent (cfire/MOVE-CALLSITE)
    require_sema_error(R"(package main
fn consume(move s: str) { println("{}", s) }
fn main() {
    msg := "token"
    consume(msg)
}
)", "cfire/MOVE-CALLSITE", "missing_move_callsite.cf");

    // SAFE-02d, tightened by: SQL & shell injection risks are errors, and the rule follows data
    // through locals and parameters (only provably constant strings may reach os.exec / db.exec).
    {
        auto inj_ast = cfire::frontend::parse_source("injection_err.cf", R"(package main
import "ext:db/sqlite"
import "core:os"
fn check_errs(db: sqlite.Database, user_input: str) {
    _ = db.exec("DELETE FROM users WHERE name = '" + user_input + "'")
    _ = os.exec("rm -rf " + user_input)
    cmd := "ls " + user_input
    _ = os.exec(cmd)
    _ = os.exec("ls -la")
}
fn main() {}
)");
        require(inj_ast.has_value(), "parse injection_err.cf (SAFE-02d/)");
        if (inj_ast) {
            auto res = cfire::frontend::analyze_resilient(std::move(*inj_ast));
            int sql = 0;
            int shell = 0;
            for (const auto& e : res.errors) {
                if (e.contains("cfire/SQL-INJECTION-RISK")) ++sql;
                if (e.contains("cfire/SHELL-INJECTION-RISK")) ++shell;
            }
            require(sql == 1, std::format("concatenated SQL is an error (got {})", sql));
            require(shell == 2, std::format("concatenated and local-propagated shell commands are errors, the constant one is not (got {})", shell));
        }
    }

    // Fix-it synthesis for cfire/MOVE-CALLSITE and cfire/NULL-DEREF + CLI inspect diagnostic code
    {
        // `n: &mut T` -> `mut n: T`, and `s: &T` drops the `&`.
        std::string ref_src = "package main\nfn bump(n: &mut i32) {\n}\nfn main() {}\n";
        auto sd = first_diag_with_code("ref.cf", ref_src, "cfire/REFERENCE-TYPE");
        require(!sd.fixits.empty() && sd.fixits[0].replacement == "mut n: ", "synthesizes the cfire/REFERENCE-TYPE fix-it for '&mut T'");
        std::string view_src = "package main\nfn show(s: &str) {\n}\nfn main() {}\n";
        auto vd = first_diag_with_code("view.cf", view_src, "cfire/REFERENCE-TYPE");
        require(!vd.fixits.empty() && vd.fixits[0].replacement.empty() && vd.fixits[0].start_col == 12,
                "the cfire/REFERENCE-TYPE fix-it for '&T' removes the '&'");

        run_cfire("inspect cfire/USE-AFTER-FREE")
            .assert_ok("cfire inspect cfire/USE-AFTER-FREE exit 0")
            .assert_contains("Use of a Slice View After Owner Invalidation", "cfire inspect shows diagnostic rule title");

        run_cfire("inspect cfire/INVALID-STRUCT-TAG")
            .assert_ok("cfire inspect cfire/INVALID-STRUCT-TAG exit 0 (TEST-03a/06)")
            .assert_contains("Duplicate or Malformed Struct Reflection Tag", "cfire inspect shows INVALID-STRUCT-TAG rule title (TEST-03a/06)");
    }

    // TEST-03a: Compile-Time Struct Tag & Default Value Validation (cfire/INVALID-STRUCT-TAG)
    require_sema_error(R"(package main
type BadJson struct {
    A: str `json:"id"`
    B: i64 `json:"id"`
}
fn main() {}
)", "cfire/INVALID-STRUCT-TAG", "dup_json_tag.cf");

    require_sema_error(R"(package main
type BadCli struct {
    Host: str `cli:"--host,-h"`
    Help: str `cli:"--help,-h"`
}
fn main() {}
)", "cfire/INVALID-STRUCT-TAG", "dup_cli_flag.cf");

    require_sema_error(R"(package main
type BadDefault struct {
    Port: i64 `default:"eighty"`
}
fn main() {}
)", "cfire/INVALID-STRUCT-TAG", "bad_default_int.cf");

    require_sema_error(R"(package main
type BadBoolDefault struct {
    Debug: bool `default:"maybe"`
}
fn main() {}
)", "cfire/INVALID-STRUCT-TAG", "bad_default_bool.cf");

    // Lexical scope shadowing restoration & lexer/formatter brace-counting regressions
    require_sema_error(R"(package main
fn main() {
    x := 1
    if true {
        mut x := 2
        x = 3
    }
    x = 4
}
)", "cfire/ASSIGN-IMMUTABLE", "shadow_restore_immutable.cf");

    {
        auto shadow_ok_ast = cfire::frontend::parse_source("shadow_restore_mutable.cf", R"(package main
fn main() {
    mut x := 10
    for x in 0..3 {
        println("{}", x)
    }
    x = 20
}
)");
        require(shadow_ok_ast.has_value(), "parse shadow_restore_mutable.cf");
        if (shadow_ok_ast) {
            auto checked = cfire::frontend::analyze(std::move(*shadow_ok_ast));
            require(checked.has_value(), "outer mutable variable remains mutable after inner loop variable shadow exits");
        }
    }

    {
        auto cpp_brace_res = cfire::frontend::parse_source_resilient("cpp_brace_comments.cf", R"(package main
fn main() {
    cpp {
        // unmatched opening brace in line comment: {
        /* unmatched closing brace in block comment: } */
        const char* s = "braces in string: { }";
        char c = '{';
        (void)s;
        (void)c;
    }
    x := 1
    println("{}", x)
}
)");
        require(!cpp_brace_res.ok() && cpp_brace_res.errors.size() == 1 &&
                cpp_brace_res.errors[0].contains("inline 'cpp { ... }' blocks have been removed from cfire"),
            std::format("removed cpp {{}} block with tricky braces emits exactly 1 migration error (got {})", cpp_brace_res.errors.size()));
        require(cpp_brace_res.ast.functions.size() == 1 && cpp_brace_res.ast.functions[0].body.size() == 2,
            "resilient parse preserves statements immediately following removed cpp {} block");
    }

    {
        std::string unformatted = R"(package main

fn main() {
    s := "escaped quote \"{\" inside string" // inline comment with unmatched {
    ch := '{'
    _ = ch
    if s != "" { // another { in comment
        println("ok")
    }
}
)";
        auto formatted = cfire::fmt::format_source(unformatted, "fmt_comment_brace.cf");
        require(formatted.has_value(), "format_source succeeds with braces in strings, char literals, and inline comments");
        if (formatted) {
            require(formatted->contains("\n    if s != \"\" {"), "formatter preserves 4-space indent after inline comment and char literal '{'");
            require(formatted->contains("\n        println(\"ok\")\n    }\n}"), "formatter does not over-indent closing braces after comment braces");
        }
    }

    // SEC-02: CSPRNG (sha256::random_bytes / random_hex) & RFC 5869 HKDF-SHA256
    {
        auto r1 = cfire::sha256::random_bytes(32);
        auto r2 = cfire::sha256::random_bytes(32);
        require(r1.size() == 32, "sha256::random_bytes(32) returns 32 bytes (SEC-02)");
        require(r1 != r2, "sha256::random_bytes produces distinct CSPRNG output (SEC-02)");
        auto rhex = cfire::sha256::random_hex(16);
        require(rhex.size() == 32, "sha256::random_hex(16) returns 32 hex chars (SEC-02)");

        // RFC 5869 Test Case 1 (Basic test case with SHA-256)
        std::vector<std::uint8_t> ikm(22, std::uint8_t{0x0b});
        std::vector<std::uint8_t> salt(13);
        for (std::size_t i = 0; i < 13; ++i) salt[i] = static_cast<std::uint8_t>(i);
        std::vector<std::uint8_t> info(10);
        for (std::size_t i = 0; i < 10; ++i) info[i] = static_cast<std::uint8_t>(0xf0 + i);
        auto okm = cfire::hmac::hkdf_sha256(ikm, salt, info, 42);
        require(okm.size() == 42, "hkdf_sha256 derives 42-byte OKM (SEC-02)");
        std::string okm_hex;
        for (std::uint8_t b : okm) {
            okm_hex += std::format("{:02x}", static_cast<unsigned char>(b));
        }
        require(okm_hex == "3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf34007208d5b887185865",
            "hkdf_sha256 matches RFC 5869 Test Case 1 exact vector (SEC-02)");
    }

    // Frontend Sema & Diagnostics for Fallible Results, Stdlib Catalog, String Interpolation & Humanized C++ Fallback
    {
        // 1. os.stdin().read_lines() returns []str! and works with try, .len, [i], and string interpolation
        auto aoc_ast = cfire::frontend::parse_source("day1_01.cf", R"(package main
import "core:os"
fn main() -> void! {
    lines := try os.stdin().read_lines()
    for i in 0..lines.length() {
        println("message {lines[i]}")
    }
}
)");
        require(aoc_ast.has_value(), "parse day1_01.cf with os.stdin().read_lines()");
        if (aoc_ast) {
            auto checked = cfire::frontend::analyze(std::move(*aoc_ast));
            require(checked.has_value(), "sema accepts os.stdin().read_lines() with try, .length, and [i]");
        }

        // 1b.: Sema rejects deprecated I/O APIs with cfire/DEPRECATED-API and synthesizes fix-its
        require_sema_error(R"(package main
fn main() {
    ln := readln("> ") or ""
    println("{}", ln)
}
)", "cfire/DEPRECATED-API", "dep_readln.cf");

        require_sema_error(R"(package main
import "core:fs"
fn main() -> void! {
    _ = try fs.read_all("a.bin")
}
)", "cfire/DEPRECATED-API", "dep_fs_read_all.cf");

        require_sema_error(R"(package main
import "core:fs"
fn main() -> void! {
    try fs.write_all("a.bin", []byte("x"))
}
)", "cfire/DEPRECATED-API", "dep_fs_write_all.cf");

        require_sema_error(R"(package main
import "core:os"
fn main() {
    lines := os.read_stdin_lines()
    println("{}", lines.length())
}
)", "cfire/DEPRECATED-API", "dep_os_read_stdin_lines.cf");

        require_sema_error(R"(package main
import "core:os"
fn main() -> void! {
    _ = try os.socketpair()
}
)", "cfire/DEPRECATED-API", "dep_os_socketpair.cf");

        require_sema_error(R"(package main
import "core:fs"
fn main() -> void! {
    mut f := try fs.open("a.txt", fs.OpenMode::Write)
    _ = try f.write_str("hello")
}
)", "cfire/DEPRECATED-API", "dep_file_write_str.cf");

        require_sema_error(R"(package main
import "core:net"
fn main() -> void! {
    (mut a, mut b) := try net.socketpair()
    _ = try a.write("hi")
    _ = try b.read_str(16)
}
)", "cfire/DEPRECATED-API", "dep_tcp_write_read_str.cf");

        {
            std::string dep_src = "package main\nimport \"core:fs\"\nfn main() -> void! {\n    _ = try fs.read_all(\"a.bin\")\n}\n";
            auto lines = cfire::diag::split_lines(dep_src);
            auto sd = first_diag_with_code("dep.cf", dep_src, "cfire/DEPRECATED-API");
            require(!sd.fixits.empty() && sd.fixits[0].replacement == "fs.read_bytes",
                "synthesizes 'fs.read_bytes' replacement fix-it for cfire/DEPRECATED-API on fs.read_all");
        }

        // 2. cfire/UNHANDLED-RESULT on un-unwrapped fallible user & stdlib calls + 'try ' fix-it synthesis
        require_sema_error(R"(package main
import "core:fs"
fn main() {
    content := fs.read_text("input.txt")
    println("{}", content)
}
)", "cfire/UNHANDLED-RESULT", "unhandled_stdlib_result.cf");

        require_sema_error(R"(package main
fn compute() -> []str! {
    return ["a", "b"]
}
fn main() {
    lines := compute()
    println("{}", lines.length())
}
)", "cfire/UNHANDLED-RESULT", "unhandled_user_result.cf");

        {
            std::string unhandled_src = "package main\nimport \"core:fs\"\nfn main() -> void! {\n    s := fs.read_text(\"a.txt\")\n}\n";
            auto lines = cfire::diag::split_lines(unhandled_src);
            auto sd = first_diag_with_code("unhandled.cf", unhandled_src, "cfire/UNHANDLED-RESULT");
            require(!sd.fixits.empty() && sd.fixits[0].replacement == "try ",
                "synthesizes 'try ' insertion fix-it for cfire/UNHANDLED-RESULT");
        }

        // 3. cfire/MISSING-IMPORT when calling stdlib module without import
        require_sema_error(R"(package main
fn main() {
    args := os.args()
    println("{}", args.length())
}
)", "cfire/MISSING-IMPORT", "missing_os_import.cf");

        // 4. cfire/UNKNOWN-STDLIB-FN with edit-distance suggestion
        {
            auto typo_ast = cfire::frontend::parse_source("typo_stdlib.cf", R"(package main
import "core:os"
fn main() {
    val := os.geten("PATH")
    println("{}", val)
}
)");
            require(typo_ast.has_value(), "parse typo_stdlib.cf");
            if (typo_ast) {
                auto checked = cfire::frontend::analyze(std::move(*typo_ast));
                require(!checked.has_value() && checked.error().contains("cfire/UNKNOWN-STDLIB-FN") &&
                        checked.error().contains("did you mean 'os.getenv'"),
                        "cfire/UNKNOWN-STDLIB-FN suggests closest stdlib function 'os.getenv'");
            }
        }

        // 5. cfire/ARITY-MISMATCH on stdlib calls
        require_sema_error(R"(package main
import "core:os"
fn main() {
    args := os.args("unexpected_arg")
    println("{}", args.length())
}
)", "cfire/ARITY-MISMATCH", "stdlib_arity_mismatch.cf");

        // 6. cfire/UNWRAPPED-OPTIONAL on .len and [i] access on optional T?
        require_sema_error(R"(package main
fn maybe_lines() -> []str? {
    return none
}
fn main() {
    lines := maybe_lines()
    println("{}", lines.length())
}
)", "cfire/UNWRAPPED-OPTIONAL", "opt_len_unwrapped.cf");

        require_sema_error(R"(package main
fn maybe_lines() -> []str? {
    return none
}
fn main() {
    lines := maybe_lines()
    println("{}", lines[0])
}
)", "cfire/UNWRAPPED-OPTIONAL", "opt_index_unwrapped.cf");

        // 7. cfire/INVALID-MEMBER and cfire/INVALID-INDEX on scalar primitives
        require_sema_error(R"(package main
fn main() {
    count := 42
    println("{}", count.len)
}
)", "cfire/INVALID-MEMBER", "scalar_invalid_member.cf");

        require_sema_error(R"(package main
fn main() {
    mut xs: []i32 = [3, 1, 2]
   .xs.push(9)
}
)", "cfire/INVALID-MEMBER", "slice_dot_field_chaining.cf");

        require_sema_error(R"(package main
fn main() {
    xs := [1, 2, 3]
    println("{}", xs.bogus)
}
)", "cfire/INVALID-MEMBER", "slice_invalid_member.cf");

        require_sema_error(R"(package main
fn main() {
    s := "abc"
    println("{}", s.bogus)
}
)", "cfire/INVALID-MEMBER", "str_invalid_member.cf");

        require_sema_error(R"(package main
fn main() {
    t := (1, "a")
    println("{}", t.bogus)
}
)", "cfire/INVALID-MEMBER", "tuple_invalid_member.cf");

        require_sema_error(R"(package main
type Color enum { Red, Green }
fn main() {
    c := Color::Red
    println("{}", c.bogus)
}
)", "cfire/INVALID-MEMBER", "enum_invalid_member.cf");

        require_sema_error(R"(package main
fn main() {
    count := 42
    println("{}", count[0])
}
)", "cfire/INVALID-INDEX", "scalar_invalid_index.cf");

        // 8. cfire/INVALID-INTERPOLATION and cfire/UNDECLARED-IDENT inside string interpolation
        require_sema_error(R"(package main
fn main() {
    println("bad {1 + }")
}
)", "cfire/INVALID-INTERPOLATION", "bad_interp_syntax.cf");

        require_sema_error(R"(package main
fn main() {
    println("val={undeclared_var}")
}
)", "cfire/UNDECLARED-IDENT", "bad_interp_ident.cf");

        // 9. Fallback C++ compiler output humanization (std::expected -> T!, std::vector<std::string> -> []str, .size -> .len)
        {
            std::string raw_clang_err =
                "day1_01.cf:7:23: error: no member named 'size' in 'std::expected<std::vector<std::string>, cfire::Error>'\n"
                "day1_01.cf:8:28: error: type 'std::expected<std::vector<std::string>, cfire::Error>' does not provide a subscript operator\n";
            std::string humanized = cfire::diag::humanize_cpp_compiler_output(raw_clang_err);
            require(humanized.contains("no member '.length' in '[]str!'"),
                "humanize_cpp_compiler_output rewrites std::expected<std::vector<std::string>, cfire::Error> and .size to []str! and .length");
            require(humanized.contains("type '[]str!' does not support indexing '[i]'"),
                "humanize_cpp_compiler_output rewrites subscript operator diagnostic to cfire syntax");
            require(!humanized.contains("std::expected") && !humanized.contains("std::vector"),
                "humanize_cpp_compiler_output strips lowered C++ std:: types");

            std::string raw_gen_err =
                "/tmp/proj/.cfire/gen/day1_01.cpp:39:12: error: no matching function for call to 'cfire::slice' on 'cfire::fs::File'\n";
            std::string humanized_gen = cfire::diag::humanize_cpp_compiler_output(raw_gen_err);
            require(humanized_gen.contains("day1_01.cf:39:12:") &&
                    humanized_gen.contains("slice '[a..b]'") &&
                    humanized_gen.contains("fs.File"),
                "humanize_cpp_compiler_output rewrites .cfire/gen/<stem>.cpp path and cfire:: internals");
        }

        // 10. Misplaced / No-op Token Enforcement (try, or, mut/out, move, break/continue, no-effect stmt)
        // 10a. cfire/REDUNDANT-TRY on non-fallible expression & call + auto-fixer
        require_sema_error(R"(package main
fn main() -> void! {
    x := try (1 + 2)
    println("{}", x)
}
)", "cfire/REDUNDANT-TRY", "redundant_try_expr.cf");

        require_sema_error(R"(package main
fn plain() -> i32 { return 7 }
fn main() -> void! {
    x := try plain()
    println("{}", x)
}
)", "cfire/REDUNDANT-TRY", "redundant_try_call.cf");

        {
            std::string red_try_src = "package main\nfn main() -> void! {\n    x := try (1 + 2)\n}\n";
            auto lines = cfire::diag::split_lines(red_try_src);
            auto sd = first_diag_with_code("red_try.cf", red_try_src, "cfire/REDUNDANT-TRY");
            require(!sd.fixits.empty() && sd.fixits[0].replacement.empty() && sd.fixits[0].end_col - sd.fixits[0].start_col == 4,
                "synthesizes 'try ' removal fix-it for cfire/REDUNDANT-TRY");
        }

        // 10b. cfire/TRY-ON-OPTIONAL on T? expression
        require_sema_error(R"(package main
fn maybe_num() -> i32? { return none }
fn main() -> void! {
    x := try maybe_num()
    println("{}", x)
}
)", "cfire/TRY-ON-OPTIONAL", "try_on_optional.cf");

        // 10c. cfire/TRY-IN-NON-FALLIBLE-FN
        require_sema_error(R"(package main
fn fallible() -> i32! { return 1 }
fn helper() -> i32 {
    return try fallible()
}
fn main() {
    println("{}", helper())
}
)", "cfire/TRY-IN-NON-FALLIBLE-FN", "try_in_non_fallible_fn.cf");

        // 10d. cfire/TRY-IN-DEFER
        require_sema_error(R"(package main
fn fallible() -> i32! { return 1 }
fn main() -> void! {
    defer {
        _ = try fallible()
    }
}
)", "cfire/TRY-IN-DEFER", "try_in_defer.cf");

        // 10e. cfire/INVALID-TRY-CONTEXT on short-circuit RHS and while-loop header
        require_sema_error(R"(package main
fn check() -> bool! { return true }
fn main() -> void! {
    ok := true
    if ok && (try check()) {
        println("yes")
    }
}
)", "cfire/INVALID-TRY-CONTEXT", "try_in_short_circuit_rhs.cf");

        require_sema_error(R"(package main
fn check() -> bool! { return false }
fn main() -> void! {
    for (try check()) {
        break
    }
}
)", "cfire/INVALID-TRY-CONTEXT", "try_in_while_cond.cf");

        // 10f. cfire/REDUNDANT-OR on neither-fallible-nor-optional LHS
        require_sema_error(R"(package main
fn main() {
    x := (1 + 2) or 0
    println("{}", x)
}
)", "cfire/REDUNDANT-OR", "redundant_or_value.cf");

        require_sema_error(R"(package main
fn plain() -> i32 { return 5 }
fn main() {
    x := plain() or { return }
    println("{}", x)
}
)", "cfire/REDUNDANT-OR", "redundant_or_block.cf");

        // 10g. cfire/INVALID-OR-BLOCK-CONTEXT on short-circuit RHS and while-loop header
        require_sema_error(R"(package main
fn check() -> bool! { return true }
fn main() {
    ok := true
    if ok && (check() or { return }) {
        println("yes")
    }
}
)", "cfire/INVALID-OR-BLOCK-CONTEXT", "or_block_in_short_circuit_rhs.cf");

        require_sema_error(R"(package main
fn check() -> bool! { return false }
fn main() {
    for (check() or { break }) {
        break
    }
}
)", "cfire/INVALID-OR-BLOCK-CONTEXT", "or_block_in_while_cond.cf");

        // 10h. cfire/REDUNDANT-CALLSITE-INTENT on 'mut'/'out' passed to 'in' parameter + auto-fixer
        require_sema_error(R"(package main
fn read_only(x: i32) -> i32 { return x + 1 }
fn main() {
    mut v: i32 = 10
    println("{}", read_only(mut v))
}
)", "cfire/REDUNDANT-CALLSITE-INTENT", "redundant_callsite_mut.cf");

        require_sema_error(R"(package main
fn main() {
    mut v := 10
    println("{}", mut v)
}
)", "cfire/REDUNDANT-CALLSITE-INTENT", "redundant_builtin_mut.cf");

        {
            std::string red_mut_src = "package main\nfn read_only(x: i32) -> i32 { return x }\nfn main() {\n    mut v := 10\n    _ = read_only(mut v)\n}\n";
            auto lines = cfire::diag::split_lines(red_mut_src);
            auto sd = first_diag_with_code("red_mut.cf", red_mut_src, "cfire/REDUNDANT-CALLSITE-INTENT");
            require(!sd.fixits.empty() && sd.fixits[0].replacement.empty() && sd.fixits[0].end_col - sd.fixits[0].start_col == 4,
                "synthesizes 'mut ' removal fix-it for cfire/REDUNDANT-CALLSITE-INTENT");
        }

        // 10i. cfire/INVALID-MOVE on rvalue literals, temporary expressions, and scalar Copy variables
        require_sema_error(R"(package main
fn main() {
    x := move 42
    println("{}", x)
}
)", "cfire/INVALID-MOVE", "move_on_literal.cf");

        require_sema_error(R"(package main
fn main() {
    mut a := 1
    mut b := 2
    x := move (a + b)
    println("{}", x)
}
)", "cfire/INVALID-MOVE", "move_on_rvalue_expr.cf");

        require_sema_error(R"(package main
fn main() {
    mut n := 42
    y := move n
    println("{}", y)
}
)", "cfire/INVALID-MOVE", "move_on_copy_scalar.cf");

        // 10j. cfire/BREAK-OUTSIDE-LOOP at function scope, inside defer, and inside closure inside loop
        require_sema_error(R"(package main
fn main() {
    break
}
)", "cfire/BREAK-OUTSIDE-LOOP", "break_at_fn_scope.cf");

        require_sema_error(R"(package main
fn main() {
    for i in 0..3 {
        defer {
            continue
        }
        println("{}", i)
    }
}
)", "cfire/BREAK-OUTSIDE-LOOP", "continue_inside_defer_in_loop.cf");

        // 10k. cfire/NO-EFFECT-STMT on pure expression statements (including == typo for =)
        {
            auto eq_ast = cfire::frontend::parse_source("eq_stmt.cf", R"(package main
fn main() {
    mut x := 1
    x == 2
    println("{}", x)
}
)");
            require(eq_ast.has_value(), "parse eq_stmt.cf");
            if (eq_ast) {
                auto checked = cfire::frontend::analyze(std::move(*eq_ast));
                require(!checked.has_value() &&
                        checked.error().contains("cfire/NO-EFFECT-STMT") &&
                        checked.error().contains("did you mean '=' assignment?"),
                        "cfire/NO-EFFECT-STMT flags 'x == 2' with assignment hint");
            }
        }

        require_sema_error(R"(package main
fn main() {
    a := 10
    b := 20
    a + b
}
)", "cfire/NO-EFFECT-STMT", "arith_no_effect_stmt.cf");

        // 10l. E2E verification of generalized sub-expression hoisting for 'try' and block-form 'or { ... }'
        run_cfire_source(R"(package main

fn get_num(x: i32) -> i32! {
    if x < 0 {
        return error("neg")
    }
    return x * 10
}

fn check_flag(b: bool) -> bool! {
    return b
}

fn get_items() -> []i32! {
    return [1, 2, 3]
}

fn compute_sum() -> i32! {
    mut total := (try get_num(2)) + (try get_num(3))
    if (try check_flag(true)) {
        for item in (try get_items()) {
            total += item
        }
    }
    return total + (try get_num(1))
}

fn main() -> void! {
    val := try compute_sum()
    mut fallback_acc := 0
    for i in -1..3 {
        v := (get_num(i32(i)) or { continue }) + 5
        fallback_acc += v
    }
    println("val={} acc={}", val, fallback_acc)
}
)", "cfire_subexpr_try_or_hoist")
            .assert_ok("sub-expression try and block-form or hoisting compiles and exits 0")
            .assert_contains("val=66 acc=45", "sub-expression try and block-form or produces expected runtime values");
    }

    // Missing-return divergence check
    require_sema_error(R"(package main
fn incomplete_ret(x: i32) -> i32 {
    if x > 0 {
        return 1
    }
}
fn main() {}
)", "cfire/MISSING-RETURN", "missing_return_if.cf");

    require_sema_error(R"(package main
fn loop_with_break() -> i32 {
    for {
        break
    }
}
fn main() {}
)", "cfire/MISSING-RETURN", "missing_return_break.cf");

    // Escaping closure capture semantics and mutation diagnostic
    require_sema_error(R"(package main
fn test_esc() {
    mut total := 0
    async.scope |scope| {
        scope.spawn || {
            total += 5
        }
    }
}
fn main() {}
)", "cfire/ESCAPING-CAPTURE-MUT", "esc_capture_mut.cf");

    // / tasks sharing one element is a data race and is rejected; a slot named by the spawning
    // loop's own index stays legal.
    require_sema_error(R"(package main
fn test_esc_ptr() {
    mut totals: []i32 = [0, 0]
    async.scope |scope| {
        for i in 0..2 {
            scope.spawn |mut totals[0]| {
                totals[0] += 5
            }
        }
    }
}
fn main() {}
)", "cfire/SPAWN-SHARED-MUT", "esc_capture_ptr.cf");

    require_sema_ok(R"(package main
fn test_esc_ok() {
    mut totals: []i32 = [0, 0]
    async.scope |scope| {
        for i in 0..2 {
            scope.spawn |mut totals[i]| {
                totals[i] += 5
            }
        }
    }
}
fn make_adder(base: i32) -> fn(i32) -> i32 {
    return |x: i32| -> i32 { return base + x }
}
fn main() {}
)", "esc_capture_ok.cf");

    require_sema_ok(R"(package main
fn infinite_loop() -> i32 {
    for {
        // diverges
    }
}
fn full_if(x: i32) -> i32 {
    if x > 0 { return 1 } else { return 0 }
}
fn main() {}
)", "valid_return_divergence.cf");

    // Expr-node-keyed move tracking and CFG loop move suppression
    run_cfire_source(R"(package main

fn pair_str(a: str, b: str) -> str {
    return a + ":" + b
}

fn test_same_line(move s: str) -> str {
    return pair_str(s, s)
}

fn test_loop_no_move(move s: str) -> str {
    mut res := ""
    for i in 0..3 {
        res += s + "-"
    }
    return res
}

fn main() {
    mut s1 := "hello"
    val1 := test_same_line(move s1)
    println("same_line={}", val1)
    mut s2 := "item"
    val2 := test_loop_no_move(move s2)
    println("loop={}", val2)
}
)", "test_move_diag")
        .assert_ok("expr-node move compiles and exits 0")
        .assert_contains("same_line=hello:hello", "first argument on same line preserved")
        .assert_contains("loop=item-item-item-", "loop iterations never moved automatically");

    // Defined Integer Overflow, Wrapping & Saturation Semantics
    run_cfire_source(R"(package main

import "core:math"

fn main() {
    max_i64 := 9223372036854775807
    sat := max_i64.saturating_add(100)
    wrap := max_i64.wrapping_add(1)
    chk1 := max_i64.checked_add(1)
    chk2 := (10).checked_add(20)

    has_chk1 := chk1 != none
    println("sat={}", sat)
    println("wrap={}", wrap)
    println("has_chk1={}", has_chk1)
    println("chk2={}", chk2 or 0)
}
)", "test_math_diag")
        .assert_ok("math overflow compiles and exits 0")
        .assert_contains("sat=9223372036854775807", "saturating add clamps to max i64")
        .assert_contains("wrap=-9223372036854775808", "wrapping add wraps to min i64")
        .assert_contains("has_chk1=false", "checked add returns none on overflow")
        .assert_contains("chk2=30", "checked add succeeds within bounds");

    // Escaping closure retains captured state by value
    run_cfire_source(R"(package main

fn make_adder(base: i32) -> fn(i32) -> i32 {
    return |x: i32| -> i32 {
        return base + x
    }
}

fn main() {
    add5 := make_adder(5)
    res := add5(10)
    println("add5_res={}", res)
}
)", "test_closure_diag")
        .assert_ok("escaping closure compiles and exits 0")
        .assert_contains("add5_res=15", "returned closure retains captured state by value");

    std::println("--- PASS: test_sema_intent_and_move_diagnostics");
}

void test_slice_pattern_matching(const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_slice_pattern_matching");
    (void)rt_dir;
    // 1. In-process AST and Codegen verification
    std::string_view cf_src = R"(package main

fn sum_slice(s: []i32) -> i32 {
    match s {
        [] => {
            return 0
        }
        [head, ..tail] => {
            return head + sum_slice(tail)
        }
    }
    return 0
}

fn inspect(s: []str) -> str {
    match s {
        [] => {
            return "empty"
        }
        [single] => {
            return "single"
        }
        [a, b] => {
            return "pair"
        }
        [first, ..middle, last] => {
            return "sandwich"
        }
    }
    return "unknown"
}

fn main() {
}
)";

    auto ast = cfire::frontend::parse_source("test_slice.cf", cf_src);
    require(ast.has_value(), "parse_source with slice patterns (LD-EXT-01)");
    if (ast) {
        auto checked = cfire::frontend::analyze(std::move(*ast));
        require(checked.has_value(), "analyze slice patterns (LD-EXT-01)");
        if (checked) {
            std::string cpp = cfire::frontend::emit_cpp(*checked);
            require(cpp.contains("cfire::slice(_target, 1, _target.size())"),
                "codegen lowers tail destructuring with cfire::slice (LD-EXT-01)");
            require(cpp.contains("_target.size() == 0"),
                "codegen lowers empty slice pattern condition (LD-EXT-01)");
            require(cpp.contains("_target.size() == 2"),
                "codegen lowers exact length slice pattern condition (LD-EXT-01)");
            require(!cpp.contains("auto middle = cfire::slice"),
                "codegen elides unused slice rest binding 'middle'");
        }
    }

    // 2. End-to-end cfire run invocation
    run_cfire_source(R"(package main

fn sum_slice(s: []i32) -> i32 {
    match s {
        [] => {
            return 0
        }
        [head, ..tail] => {
            return head + sum_slice(tail)
        }
    }
    return 0
}

fn classify(s: []str) -> str {
    match s {
        [] => {
            return "empty"
        }
        [single] => {
            return "single:" + single
        }
        [a, b] => {
            return "pair:" + a + "+" + b
        }
        [first, ..mid, last] => {
            return "sandwich:" + first + ".." + last
        }
    }
    return "other"
}

fn main() {
    nums: []i32 = [10, 20, 30, 40]
    println("sum={}", sum_slice(nums))

    e: []str = []
    o: []str = ["solo"]
    p: []str = ["cat", "dog"]
    m: []str = ["alpha", "beta", "gamma", "omega"]

    println("c0={}", classify(e))
    println("c1={}", classify(o))
    println("c2={}", classify(p))
    println("c3={}", classify(m))
}
)", "cfire_slice")
        .assert_ok("cfire run slice destructuring exit 0 (LD-EXT-01)")
        .assert_contains("sum=100", "slice recursive sum output (LD-EXT-01)")
        .assert_contains("c0=empty", "empty slice pattern output (LD-EXT-01)")
        .assert_contains("c1=single:solo", "single slice pattern output (LD-EXT-01)")
        .assert_contains("c2=pair:cat+dog", "pair slice pattern output (LD-EXT-01)")
        .assert_contains("c3=sandwich:alpha..omega", "sandwich slice pattern output (LD-EXT-01)");

    std::println("--- PASS: test_slice_pattern_matching");
}

void test_hard_deprecation_enforcement([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_hard_deprecation_enforcement");

    // 1-3.: `var` and `out` are ordinary identifiers; their retired keyword forms no longer parse.
    {
        auto ident_ast = cfire::frontend::parse_source("var_out_idents.cf", R"(package main
fn compute(out: i32, var: i32) -> i32 {
    return out + var
}
fn main() {
    var: i32 = 1
    out := compute(var, 2)
    println("{}", out)
}
)");
        require(ident_ast.has_value() && cfire::frontend::analyze(std::move(*ident_ast)).has_value(),
            "var and out are usable as identifiers");
        auto var_kw = cfire::frontend::parse_source("var_kw.cf", "package main\nfn main() {\n    var x = 10\n}\n");
        require(!var_kw.has_value() || !cfire::frontend::analyze(std::move(*var_kw)).has_value(),
            "`var x = 10` is not a declaration form");
        require(!cfire::frontend::parse_source("out_kw.cf", "package main\nfn f(out total: i32) {}\nfn main() {}\n").has_value(),
            "`out` is not a parameter intent");
    }

    // 4. x: mut T produces hard error cfire/DEPRECATED-INTENT-POS
    require_sema_error(R"(package main
fn update(x: mut i32) {
    x = x + 1
}
fn main() {}
)", "cfire/DEPRECATED-INTENT-POS", "dep_mut_pos.cf");

    // 5. explicit in intent produces hard error cfire/DEPRECATED-IN-PARAM
    require_sema_error(R"(package main
fn inspect(in x: i32) {}
fn main() {}
)", "cfire/DEPRECATED-IN-PARAM", "dep_in_param.cf");

    // 6. reverses: `make(own[T], v)` is the construction form; the bracket form is retired.
    {
        auto ast_res = cfire::frontend::parse_source("make_smart.cf", R"(package main
type Box struct {
    val: i32
}
fn main() {
    b := make(own[Box], Box{val: 42})
}
)");
        require(ast_res.has_value() && cfire::frontend::analyze(std::move(*ast_res)).has_value(),
            "make(own[T], v) parses and checks");
        require_sema_error(R"(package main
type Box struct {
    val: i32
}
fn main() {
    b := make[own[Box]](Box{val: 42})
}
)", "cfire/RETIRED-API", "retired_make_bracket.cf");
    }

    // 7. _ := discard produces hard error cfire/DEPRECATED-DISCARD
    {
        auto ast_res = cfire::frontend::parse_source("dep_discard.cf", R"(package main
fn main() {
    _ := 42
}
)");
        require(!ast_res.has_value(), "_ := rejected at parse time");
        if (!ast_res) {
            require(ast_res.error().contains("cfire/DEPRECATED-DISCARD"),
                "expected cfire/DEPRECATED-DISCARD, got: " + ast_res.error());
        }
    }

    // 8. Type.Variant produces hard error cfire/DEPRECATED-SEPARATOR
    require_sema_error(R"(package main
type Color enum {
    Red,
    Green,
    Blue
}
fn main() {
    c := Color.Red
}
)", "cfire/DEPRECATED-SEPARATOR", "dep_enum_dot.cf");

    // 9. (*p).Field on smart pointers produces hard error cfire/REDUNDANT-DEREF
    require_sema_error(R"(package main
type Box struct {
    val: i32
}
fn main() {
    b := make(own[Box], Box{val: 42})
    _ = (*b).val
}
)", "cfire/REDUNDANT-DEREF", "dep_smart_deref.cf");

    // 10. Test cfire fix automated repair of deprecations
    {
        ScopedTempDir tmp_fix("cfire_dep_fix");
        auto f = tmp_fix.file("repair.cf", R"(package main

type Box struct {
    val: i32
}

type Status enum {
    Active,
    Idle
}

fn worker(in x: i32) {
    _ = x
}

fn main() {
    _ := 10
    b := make(own[Box], Box{val: 42})
    v := (*b).val
    st := Status.Active
}
)");
        auto fix_res = run_cfire(std::format("fix {}", cfire::bridge::shell_quote(f.string())));
        fix_res.assert_ok("cfire fix applies deprecation repairs");
        auto chk_res = run_cfire(std::format("check {}", cfire::bridge::shell_quote(f.string())));
        chk_res.assert_ok("repaired file passes cfire check cleanly");
    }

    std::println("--- PASS: test_hard_deprecation_enforcement");
}

void test_duplicate_declaration_pass([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_duplicate_declaration_pass");

    // 1. Duplicate free functions in package
    require_sema_error(R"(package main
fn calculate(x: i32) -> i32 { return x * 2; }
fn calculate(y: i32) -> i32 { return y + 1; }
fn main() {}
)", "cfire/DUPLICATE-DECLARATION", "dup_fn.cf");

    // 2. Duplicate methods on the same type
    require_sema_error(R"(package main
type Point struct { x: i32 }
fn (p: Point) length() -> i32 { return p.x; }
fn (p: Point) length() -> i32 { return p.x; }
fn main() {}
)", "cfire/DUPLICATE-DECLARATION", "dup_method.cf");

    // 3. Duplicate structs
    require_sema_error(R"(package main
type Config struct { timeout: i32 }
type Config struct { port: i32 }
fn main() {}
)", "cfire/DUPLICATE-DECLARATION", "dup_struct.cf");

    // 4. Duplicate enums or struct/enum collision
    require_sema_error(R"(package main
type Mode enum { Fast, Slow }
type Mode struct { rate: i32 }
fn main() {}
)", "cfire/DUPLICATE-DECLARATION", "dup_type_collision.cf");

    // 5. Duplicate enum variants in same enum
    require_sema_error(R"(package main
type Level enum { Low, Medium, Low }
fn main() {}
)", "cfire/DUPLICATE-DECLARATION", "dup_variant.cf");

    // 6. Duplicate global variables
    require_sema_error(R"(package main
TIMEOUT := 5000
TIMEOUT := 10000
fn main() {}
)", "cfire/DUPLICATE-DECLARATION", "dup_global.cf");

    // 6b. Duplicate local variable in the same function scope
    require_sema_error(R"(package main
fn main() {
    x := 1
    x := 2
    _ = x
}
)", "cfire/DUPLICATE-DECLARATION", "dup_local.cf");

    // 6c. Duplicate local variable in the same test block scope
    require_sema_error(R"(package main
fn main() {}
test "dup local in test" {
    sample := 1
    sample := 2
    _ = sample
}
)", "cfire/DUPLICATE-DECLARATION", "dup_test_local.cf");

    // 6d. Local variable conflicting with function parameter & duplicate parameter names
    require_sema_error(R"(package main
fn f(x: i64) {
    x := 2
    _ = x
}
fn main() { f(1) }
)", "cfire/DUPLICATE-DECLARATION", "dup_local_param_conflict.cf");

    require_sema_error(R"(package main
fn f(x: i64, x: i64) {
    _ = x
}
fn main() { f(1, 2) }
)", "cfire/DUPLICATE-DECLARATION", "dup_param.cf");

    // 6e. Duplicate destructuring binding & closure parameter / body redeclaration
    require_sema_error(R"(package main
fn pair() -> (i64, i64) { return (1, 2) }
fn main() {
    (a, a) := pair()
    _ = a
}
)", "cfire/DUPLICATE-DECLARATION", "dup_destructure.cf");

    require_sema_error(R"(package main
fn apply(xs: []i64, f: fn(i64, i64) -> i64) -> i64 { return f(xs[0], xs[1]) }
fn main() {
    nums := [1, 2]
    _ = apply(nums, |a, a| a)
}
)", "cfire/DUPLICATE-DECLARATION", "dup_closure_param.cf");

    require_sema_error(R"(package main
fn main() {
    nums := [1, 2]
    _ = nums.filter(|a| {
        a := 2
        return a > 0
    })
}
)", "cfire/DUPLICATE-DECLARATION", "dup_closure_body.cf");

    // 6f. Valid inner-scope shadowing (including shadowing a parameter inside `if`) and `_` wildcards still work
    run_cfire_source(R"(package main
fn pair() -> (i64, i64) { return (10, 20) }
fn shadow_param(x: i64) -> i64 {
    if true {
        x := 99
        return x
    }
    return x
}
fn main() {
    x := 1
    mut inner := 0
    if true {
        x := 2
        inner = x
    }
    for x in [3, 4] {
        inner += x
    }
    (a, _) := pair()
    (b, _) := pair()
    println("{}:{}:{}:{}", x, inner, shadow_param(5), a + b)
}
)", "valid_inner_shadow_test")
        .assert_ok("inner-scope shadowing and repeated wildcards compile cleanly")
        .assert_contains("1:9:99:20", "evaluates shadowed scopes correctly");

    // 7. Enum variant collisions across different enums scoped properly without false positives
    run_cfire_source(R"(package main

type TaskState enum {
    Pending,
    Done
}

type JobState enum {
    Pending,
    Running,
    Done
}

fn check_task(t: TaskState) -> str {
    return match t {
        Pending => "task_pending",
        Done => "task_done",
    }
}

fn main() {
    println(check_task(TaskState::Pending))
}
)", "enum_scope_test")
        .assert_ok("cross-enum variant matching succeeds when scoped to target enum")
        .assert_contains("task_pending", "evaluates correct arm");

    // 8. Unknown enum variant diagnostic
    require_sema_error(R"(package main
type Direction enum { North, South }
fn get_heading(d: Direction) -> i32 {
    return match d {
        North => 1,
        South => 2,
        East => 3,
    }
}
fn main() {}
)", "cfire/UNKNOWN-ENUM-VARIANT", "unknown_variant.cf");

    std::println("--- PASS: test_duplicate_declaration_pass");
}

void test_catalog_gated_import_validation([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_catalog_gated_import_validation");

    // 1. Unknown standard library import with typo suggests closest module
    require_sema_error(R"(package main
import "core:tyme"
fn main() {}
)", "cfire/UNKNOWN-MODULE", "unknown_mod_tyme.cf");

    // Verify the error text contains the suggestion
    {
        auto ast = cfire::frontend::parse_source("tyme.cf", "package main\nimport \"core:tyme\"\nfn main() {}\n");
        require(ast.has_value(), "parse tyme.cf");
        if (ast) {
            auto chk = cfire::frontend::analyze_resilient(std::move(*ast));
            require(!chk.errors.empty(), "emits error for unknown module core:tyme");
            if (!chk.errors.empty()) {
                require(chk.errors[0].contains("unknown module 'core:tyme'"), "contains 'unknown module 'core:tyme''");
                require(chk.errors[0].contains("did you mean 'core:time'?"), "contains suggestion 'did you mean 'core:time'?'");
                require(chk.errors[0].contains("(cfire/UNKNOWN-MODULE)"), "contains error code cfire/UNKNOWN-MODULE");
            }
        }
    }

    // 2. Unknown ext import with typo suggests closest module
    {
        auto ast = cfire::frontend::parse_source("sqllite.cf", "package main\nimport \"ext:sqllite\"\nfn main() {}\n");
        require(ast.has_value(), "parse sqllite.cf");
        if (ast) {
            auto chk = cfire::frontend::analyze_resilient(std::move(*ast));
            require(!chk.errors.empty(), "emits error for unknown module ext:sqllite");
            if (!chk.errors.empty()) {
                require(chk.errors[0].contains("unknown module 'ext:sqllite'"), "contains 'unknown module 'ext:sqllite''");
                require(chk.errors[0].contains("(cfire/UNKNOWN-MODULE)"), "contains error code cfire/UNKNOWN-MODULE");
            }
        }
    }

    // 3. Valid canonical core and ext imports pass validation without error
    {
        auto ast = cfire::frontend::parse_source("valid.cf", "package main\nimport \"core:time\"\nimport \"core:fs\"\nimport \"ext:db/sqlite\"\nfn main() {}\n");
        require(ast.has_value(), "parse valid.cf");
        if (ast) {
            auto chk = cfire::frontend::analyze(std::move(*ast));
            require(chk.has_value(), "valid imports pass catalog validation");
        }
    }

    std::println("--- PASS: test_catalog_gated_import_validation");
}

void test_plain_enum_usability_cluster([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_plain_enum_usability_cluster");

    run_cfire_source(R"CF(package main

import "core:json"

type Color enum {
    Red
    Green
    Blue
}

type Item struct {
    name: str
    color: Color
}

fn main() {
    c1 := Color::Red
    c2 := Color::Green
    c3 := Color::Red

    // 1. Equality and inequality
    assert(c1 == c3, "c1 == c3")
    assert(c1 != c2, "c1 != c2")
    assert(c1 == Color::Red, "c1 == Color::Red")
    assert(c2 == Color::Green, "c2 == Color::Green")

    // 2. String conversion & interpolation
    s := str(c1)
    assert_eq(s, "Red")
    assert_eq(c2.to_string(), "Green")
    println("{c1}")
    println("Color is {c2}")

    // 3. Integer casting & static factories
    i := i32(c2)
    assert_eq(i, 1)
    i_blue := i32(Color::Blue)
    assert_eq(i_blue, 2)

    c_opt := Color.from_i32(0)
    assert(c_opt != none, "c_opt is some")
    assert((c_opt or Color::Blue) == Color::Red, "c_opt is Red")

    c_from_str := Color.from_string("Blue")
    assert(c_from_str != none, "c_from_str is some")
    assert((c_from_str or Color::Red) == Color::Blue, "c_from_str is Blue")

    c_invalid := Color.from_i32(99)
    assert(c_invalid == none, "invalid idx is none")
    c_invalid_str := Color.from_string("Purple")
    assert(c_invalid_str == none, "invalid string is none")

    // 4. JSON serialization & parsing
    raw_json := json.stringify(c2)
    assert_eq(raw_json, "\"Green\"")

    parsed_color := try json.parse[Color]("\"Blue\"")
    assert(parsed_color == Color::Blue, "parsed Blue")

    // 5. In struct reflection
    item := Item{name: "Widget", color: Color::Green}
    item_json := json.stringify(item)
    assert(item_json.contains("\"color\":\"Green\""), "struct json contains color")

    parsed_item := try json.parse[Item](item_json)
    assert_eq(parsed_item.name, "Widget")
    assert(parsed_item.color == Color::Green, "parsed item color is Green")
}
)CF", "enum_cluster_test")
        .assert_ok("plain enum usability cluster runs and passes all assertions")
        .assert_contains("Red", "prints interpolated enum")
        .assert_contains("Color is Green", "prints formatted enum string");

    std::println("--- PASS: test_plain_enum_usability_cluster");
}

void test_uniform_generic_type_application([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_uniform_generic_type_application");

    run_cfire_source(R"CF(package main

import "core:collections"

fn make_pair(a: i32, b: str) -> cpp.std::pair[i32, str] {
    return make(cpp.std::pair[i32, str], a, b)
}

fn inspect_set(s: collections.Set[str]) -> i64 {
    return s.length()
}

fn main() {
    // 1. Generic Set
    mut s := collections.Set[str]{}
    s.insert("apple")
    s.insert("banana")
    assert(s.contains("apple"), "set contains apple")
    assert(!s.contains("cherry"), "set does not contain cherry")
    assert(s.length() == 2, "set length is 2")
    assert(inspect_set(s) == 2, "function takes Set[str] parameter")

    // 2. Generic Deque
    mut dq := collections.Deque[i64]{}
    dq.push_back(100)
    dq.push_front(50)
    assert(dq.length() == 2, "deque length is 2")
    v1 := dq.pop_front() or -1
    assert(v1 == 50, "deque pop_front is 50")
    v2 := dq.pop_back() or -1
    assert(v2 == 100, "deque pop_back is 100")
    assert(dq.is_empty(), "deque is empty")

    // 3. Generic PriorityQueue
    mut pq := collections.PriorityQueue[i32]{}
    pq.push(10)
    pq.push(30)
    pq.push(20)
    assert(pq.length() == 3, "pq length is 3")
    assert(pq.top() == 30, "pq top is 30")

    // 4. Multi-argument generic C++ type application
    p := make_pair(42, "galaxy")
    assert(p.first == 42, "pair.first is 42")
    assert(p.second == "galaxy", "pair.second is galaxy")

    p2 := cpp.std::pair[i32, str](100, "stars")
    assert(p2.first == 100, "p2.first is 100")
    assert(p2.second == "stars", "p2.second is stars")

    println("uniform generic application passed")
}
)CF", "generic_type_app_test")
        .assert_ok("uniform generic type application passes all assertions")
        .assert_contains("uniform generic application passed", "prints confirmation output");

    std::println("--- PASS: test_uniform_generic_type_application");
}

void test_cpp_backend_error_leak_prevention([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_cpp_backend_error_leak_prevention");

    // 1. Verify 2-argument error("msg", code) compiles, runs, and exposes .message() and .code()
    run_cfire_source(R"CF(package main

fn fail_with_code(code: i32) -> i32! {
    if code != 0 {
        return error("entity not found", 404)
    }
    return 100
}

fn main() {
    res := fail_with_code(1) or err {
        assert(err.message() == "entity not found", "error message matches")
        assert(err.code() == 404, "error code matches")
        println("error with code handled: {} (code {})", err.message(), err.code())
        return
    }
    assert(false, "expected error branch")
}
)CF", "error_code_test")
        .assert_ok("2-argument error(msg, code) compiles and executes correctly")
        .assert_contains("error with code handled: entity not found (code 404)", "prints error details");

    // 2. Sema negative test: error() with 0 arguments or >2 arguments
    require_sema_error(R"(package main
fn bad_err() -> i32! {
    return error()
}
fn main() {}
)", "cfire/WRONG-ARG-COUNT", "error_zero_args.cf");

    require_sema_error(R"(package main
fn bad_err() -> i32! {
    return error("msg", 1, 2)
}
fn main() {}
)", "cfire/WRONG-ARG-COUNT", "error_three_args.cf");

    // 3. Sema negative test: dynamic slice or array of interface ([]Interface)
    require_sema_error(R"(package main
type Shape interface {
    area() -> f64
}
fn main() {
    mut shapes: []Shape = []
}
)", "cfire/DYNAMIC-INTERFACE-UNSUPPORTED", "slice_of_interface_var.cf");

    require_sema_error(R"(package main
type Shape interface {
    area() -> f64
}
type Canvas struct {
    shapes: []Shape
}
fn main() {}
)", "cfire/DYNAMIC-INTERFACE-UNSUPPORTED", "slice_of_interface_struct.cf");

    require_sema_error(R"(package main
type Shape interface {
    area() -> f64
}
fn render(shapes: []Shape) {}
fn main() {}
)", "cfire/DYNAMIC-INTERFACE-UNSUPPORTED", "slice_of_interface_fn_param.cf");

    require_sema_error(R"(package main
type Shape interface {
    area() -> f64
}
fn get_shapes() -> []Shape {
    return []
}
fn main() {}
)", "cfire/DYNAMIC-INTERFACE-UNSUPPORTED", "slice_of_interface_fn_ret.cf");

    // 4. Runtime string passed as format string to println, print, format
    run_cfire_source(R"CF(package main

fn main() {
    fmt_str := "value is {} and label is {}"
    println(fmt_str, 42, "star")
    print(fmt_str, 99, "planet")
    println()
    formatted := format(fmt_str, 123, "moon")
    assert(formatted == "value is 123 and label is moon", "runtime format string matches")
    println("runtime formatting passed")
}
)CF", "runtime_fmt_test")
        .assert_ok("runtime string format in println and format executes cleanly")
        .assert_contains("value is 42 and label is star", "runtime println works")
        .assert_contains("runtime formatting passed", "assert passed");

    // 5. Channel range-for iteration
    run_cfire_source(R"CF(package main
import "core:sync"

fn main() {
    ch := make(sync.Channel[i64], 5)
    ch.send(10)
    ch.send(20)
    ch.send(30)
    ch.close()

    mut sum := 0
    for val in ch {
        sum += val
    }
    assert(sum == 60, "channel range-for accumulated values")
    println("channel range iteration passed")
}
)CF", "channel_range_test")
        .assert_ok("channel range-for iteration executes cleanly")
        .assert_contains("channel range iteration passed", "channel test output");

    std::println("--- PASS: test_cpp_backend_error_leak_prevention");
}
