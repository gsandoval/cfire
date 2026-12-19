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

void test_scoped_name_resolution_cpp_ffi([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_scoped_name_resolution_cpp_ffi");

    // 1. Sema Negative: File with import cpp still checks pure cfire variables and catches typos
    require_sema_error(R"(package main
import cpp "<cstdio>"

fn test_typo() {
    val := 42
    result := val + typo_variable
}
fn main() {}
)", "cfire/UNDECLARED-IDENT", "cpp_ffi_typo.cf");

    // 2. Sema Negative: File with import cpp catches redundant try on non-fallible expression
    require_sema_error(R"(package main
import cpp "<cstdio>"

fn compute() -> i32 { return 10 }

fn test_redundant() -> void! {
    x := try compute()
}
fn main() {}
)", "cfire/REDUNDANT-TRY", "cpp_ffi_redundant_try.cf");

    // 3. Sema Negative: File with import cpp catches redundant or on non-fallible expression
    require_sema_error(R"(package main
import cpp "<cstdio>"

fn compute() -> i32 { return 10 }

fn test_redundant_or() {
    x := compute() or 0
}
fn main() {}
)", "cfire/REDUNDANT-OR", "cpp_ffi_redundant_or.cf");

    // 4. Conformance Positive: File with import cpp resolves cpp. symbols and pure cfire variables
    run_cfire_source(R"CF(package main
import cpp "<cstdio>"

fn add_pure(a: i32, b: i32) -> i32 {
    return a + b
}

fn main() {
    pure_res := add_pure(15, 25)
    assert(pure_res == 40, "pure cfire function call succeeds")

    cpp.printf("printf from import cpp: %d\n", pure_res)
    println("scoped resolution with cpp ffi passed")
}
)CF", "cpp_ffi_resolution_test")
        .assert_ok("import cpp file with pure cfire and cpp. calls compiles and runs")
        .assert_contains("printf from import cpp: 40", "cpp.printf output verified")
        .assert_contains("scoped resolution with cpp ffi passed", "completion output verified");

    // 5. Hard Error on cpp:: separator (cfire/DEPRECATED-SEPARATOR)
    require_sema_error(R"(package main
import cpp "<cstdio>"
fn main() {
    cpp::printf("hi\n")
}
)", "cfire/DEPRECATED-SEPARATOR", "cpp_colon_call.cf");

    // 6. Hard Error on :: in type references (var decl, struct field, fn sig)
    require_sema_error(R"(package main
import cpp "<cstdio>"
fn main() {
    mut f: cpp::size_t = 0
}
)", "cfire/DEPRECATED-SEPARATOR", "cpp_colon_var.cf");

    require_sema_error(R"(package main
import cpp "<cstdio>"
type FileHandle struct {
    f: cpp::size_t
}
fn main() {}
)", "cfire/DEPRECATED-SEPARATOR", "cpp_colon_field.cf");

    require_sema_error(R"(package main
import cpp "<cstdio>"
fn get_file(f: cpp::size_t) -> cpp::size_t {
    return f
}
fn main() {}
)", "cfire/DEPRECATED-SEPARATOR", "cpp_colon_fn.cf");

    // 7. Auto-repair fix-it: cfire fix replaces cpp:: with cpp.
    {
        ScopedTempDir tmp_fix("cfire_cpp_sep_fix");
        auto f = tmp_fix.file("cpp_sep.cf", R"(package main
import cpp "<cstdio>"
fn main() {
    cpp::printf("hello world\n")
}
)");
        auto fix_res = run_cfire(std::format("fix {}", cfire::bridge::shell_quote(f.string())));
        fix_res.assert_ok("cfire fix applies cpp:: -> cpp. replacement");
        auto fixed_content = cfire::fs::read_text(f).value_or("");
        require(fixed_content.contains("cpp.printf"), "fixed content contains cpp.printf");
        require(!fixed_content.contains("cpp::printf"), "fixed content does not contain cpp::printf");
        auto chk_res = run_cfire(std::format("check {}", cfire::bridge::shell_quote(f.string())));
        chk_res.assert_ok("fixed file passes check cleanly");
    }

    // 8. Aliased C++ import execution and syntax validation
    run_cfire_source(R"CF(package main
import cpp "<cstdio>" as my_io

fn main() {
    my_io.printf("aliased cpp printf works: %d\n", 42)
    println("aliased cpp test passed")
}
)CF", "cpp_alias_exec_test")
        .assert_ok("import cpp as alias executes cleanly")
        .assert_contains("aliased cpp printf works: 42")
        .assert_contains("aliased cpp test passed");

    require_sema_error(R"(package main
import cpp "<cstdio>" as my_io
fn main() {
    my_io::printf("hi\n")
}
)", "cfire/DEPRECATED-SEPARATOR", "cpp_alias_colon.cf");

    // 9. Exclusive Aliasing: Shadowed default qualifiers rejected with fix-it
    require_sema_error(R"(package main
import cpp "<cstdio>" as my_io
fn main() {
    cpp.printf("hi\n")
}
)", "module 'cpp' is imported as 'my_io'; use 'my_io.printf'", "shadowed_cpp.cf");

    require_sema_error(R"(package main
import "core:time" as t
fn main() {
    now := time.now_ms()
}
)", "module 'time' is imported as 't'; use 't.now_ms'", "shadowed_core.cf");

    // 10. Bare unqualified C calls rejected with targeted hint
    require_sema_error(R"(package main
import cpp "<cstdio>"
fn main() {
    printf("hi\n")
}
)", "did you mean 'cpp.printf'?", "bare_c_call.cf");

    require_sema_error(R"(package main
import cpp "<cstdio>" as my_io
fn main() {
    printf("hi\n")
}
)", "did you mean 'my_io.printf'?", "bare_c_call_alias.cf");

    // 11. Strict type checks in files with import cpp
    require_sema_error(R"(package main
import cpp "<cstdio>"
fn main() {
    x: i32 = "hello"
}
)", "cfire/TYPE-MISMATCH", "cpp_type_mismatch_var.cf");

    require_sema_error(R"(package main
import cpp "<cstdio>"
fn main() {
    x := 10 + "hello"
}
)", "cfire/TYPE-MISMATCH", "cpp_type_mismatch_bin.cf");

    require_sema_error(R"(package main
import cpp "<cstdio>"
fn get_num() -> i32 {
    return "hello"
}
fn main() {}
)", "cfire/TYPE-MISMATCH", "cpp_type_mismatch_ret.cf");

    require_sema_error(R"(package main
import cpp "<cstdio>"
fn main() {
    mut x: i32 = 0
    x = "hello"
}
)", "cfire/TYPE-MISMATCH", "cpp_type_mismatch_assign.cf");

    std::println("--- PASS: test_scoped_name_resolution_cpp_ffi");
}

void test_match_exhaustiveness_and_reachability([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_match_exhaustiveness_and_reachability");

    // 1. Sema Negative: Statement match on string without wildcard fallback triggers cfire/NON-EXHAUSTIVE-MATCH
    require_sema_error(R"(package main
fn classify(s: str) {
    match s {
        "apple" => { println("fruit") }
        "carrot" => { println("vegetable") }
    }
}
fn main() {}
)", "cfire/NON-EXHAUSTIVE-MATCH", "match_stmt_str_no_wildcard.cf");

    // 2. Sema Negative: Statement match on integer without wildcard fallback triggers cfire/NON-EXHAUSTIVE-MATCH
    require_sema_error(R"(package main
fn classify_int(n: i32) {
    match n {
        1 => { println("one") }
        2 => { println("two") }
    }
}
fn main() {}
)", "cfire/NON-EXHAUSTIVE-MATCH", "match_stmt_int_no_wildcard.cf");

    // 3. Sema Negative: Duplicate enum variant triggers cfire/UNREACHABLE-MATCH-ARM
    require_sema_error(R"(package main
type Color enum { Red, Green, Blue }
fn test_dup(c: Color) {
    match c {
        Color::Red => { println("red") }
        Color::Red => { println("duplicate red") }
        _ => {}
    }
}
fn main() {}
)", "cfire/UNREACHABLE-MATCH-ARM", "match_duplicate_variant.cf");

    // 4. Sema Negative: Unknown/misspelled enum variant even with wildcard triggers cfire/UNKNOWN-ENUM-VARIANT
    require_sema_error(R"(package main
type Color enum { Red, Green, Blue }
fn test_typo(c: Color) {
    match c {
        Redd => { println("typo") }
        _ => {}
    }
}
fn main() {}
)", "cfire/UNKNOWN-ENUM-VARIANT", "match_typo_variant_with_wildcard.cf");

    // 5. Conformance Positive: Match statement on string with wildcard executes cleanly
    run_cfire_source(R"CF(package main

fn classify(s: str) -> str {
    mut res := ""
    match s {
        "apple" => { res = "fruit" }
        "carrot" => { res = "vegetable" }
        _ => { res = "unknown" }
    }
    return res
}

fn main() {
    assert(classify("apple") == "fruit", "matches apple")
    assert(classify("carrot") == "vegetable", "matches carrot")
    assert(classify("rock") == "unknown", "matches wildcard")
    println("match statement exhaustiveness passed")
}
)CF", "match_stmt_str_test")
        .assert_ok("statement match on string with wildcard executes cleanly")
        .assert_contains("match statement exhaustiveness passed", "test completion confirmed");

    std::println("--- PASS: test_match_exhaustiveness_and_reachability");
}

void test_or_chaining_and_block_disambiguation([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_or_chaining_and_block_disambiguation");

    // 1. Sema Negative: Redundant 'or' on non-fallible expression triggers cfire/REDUNDANT-OR
    require_sema_error(R"(package main
fn main() {
    x := 42
    y := x or 10
}
)", "cfire/REDUNDANT-OR", "redundant_or_non_fallible.cf");

    // 2. Parser Negative: Naked anonymous struct literal in 'if' condition is rejected
    {
        std::string naked_src = "package main\nfn main() {\n    if true && { x: 1 } {\n        println(\"naked struct literal in if head\")\n    }\n}\n";
        auto ast = cfire::frontend::parse_source("naked_struct_lit_in_if.cf", naked_src);
        require(!ast.has_value() && ast.error().contains("unexpected '{' in expression"),
            "naked struct literal in if head rejected with unexpected '{' error");
    }

    // 3. Conformance Positive: Left-associative chained 'or' and struct literal fallback
    run_cfire_source(R"CF(package main

type Point struct {
    x: i64
    y: i64
}

fn try_parse(s: str) -> i64! {
    if s == "bad" {
        return error("parse error")
    }
    if s == "42" {
        return 42
    }
    if s == "100" {
        return 100
    }
    return error("unknown number")
}

fn test_chained_fallback() -> i64 {
    // Left-associative: (try_parse("bad") or try_parse("bad2")) or 77
    val := try_parse("bad") or try_parse("bad2") or 77
    return val
}

fn test_chained_first_hit() -> i64 {
    val := try_parse("42") or try_parse("100") or 999
    return val
}

fn test_chained_second_hit() -> i64 {
    val := try_parse("bad") or try_parse("100") or 999
    return val
}

fn test_chained_block_handler() -> i64 {
    val := try_parse("bad") or try_parse("bad2") or err {
        return -1
    }
    return val
}

fn get_point(fail: bool) -> Point! {
    if fail {
        return error("no point")
    }
    return Point{ x: 10, y: 20 }
}

fn test_struct_lit_fallback() -> Point {
    // Disambiguates struct literal fallback outside if head
    p := get_point(true) or Point{ x: 99, y: 88 }
    return p
}

fn test_if_or_err_handler(fail: bool) -> i64 {
    mut result := 0
    mut arg := "42"
    if fail {
        arg = "bad"
    }
    if (try_parse(arg) or err { result = -10; return result }) == 42 {
        result = 1
    }
    return result
}

fn main() {
    assert(test_chained_fallback() == 77, "chains to final non-fallible fallback")
    assert(test_chained_first_hit() == 42, "short-circuits on first hit")
    assert(test_chained_second_hit() == 100, "chains through to second hit")
    assert(test_chained_block_handler() == -1, "executes chained block error handler")

    p := test_struct_lit_fallback()
    assert(p.x == 99 && p.y == 88, "parses struct literal fallback cleanly")

    assert(test_if_or_err_handler(false) == 1, "handles non-error in if condition")
    assert(test_if_or_err_handler(true) == -10, "handles error in if condition")

    println("or chaining and block disambiguation passed")
}
)CF", "or_chaining_disambiguation_test")
        .assert_ok("chained or and struct literal disambiguation execute cleanly")
        .assert_contains("or chaining and block disambiguation passed", "test completion confirmed");

    std::println("--- PASS: test_or_chaining_and_block_disambiguation");
}

void test_lexer_exponents_keywords_and_interpolation([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_lexer_exponents_keywords_and_interpolation");

    // 1. Parser Negative: 'break' and 'continue' are reserved keywords and cannot be variable names
    {
        std::string break_var_src = "package main\nfn main() {\n    break := 1\n}\n";
        auto ast = cfire::frontend::parse_source("break_var.cf", break_var_src);
        require(!ast.has_value(), "declaring variable named 'break' is rejected as a syntax error");
    }
    {
        std::string cont_var_src = "package main\nfn main() {\n    continue := 2\n}\n";
        auto ast = cfire::frontend::parse_source("cont_var.cf", cont_var_src);
        require(!ast.has_value(), "declaring variable named 'continue' is rejected as a syntax error");
    }

    // 2. Sema Negative: 'break' outside for loop triggers cfire/BREAK-OUTSIDE-LOOP
    require_sema_error(R"(package main
fn main() {
    break
}
)", "cfire/BREAK-OUTSIDE-LOOP", "break_outside_loop.cf");

    // 3. Sema Negative: 'continue' outside for loop triggers cfire/BREAK-OUTSIDE-LOOP
    require_sema_error(R"(package main
fn main() {
    continue
}
)", "cfire/BREAK-OUTSIDE-LOOP", "continue_outside_loop.cf");

    // 4. Sema Negative: Ambiguous string interpolation starting with a number literal triggers cfire/AMBIGUOUS-INTERPOLATION
    require_sema_error(R"(package main
fn main() {
    msg := "{1+2}"
}
)", "cfire/AMBIGUOUS-INTERPOLATION", "ambiguous_interp.cf");

    // 5. Conformance Positive: Scientific floats, break/continue in loop, parenthesized interpolation, positional formats
    run_cfire_source(R"CF(package main

fn test_scientific_floats() -> bool {
    a := 1e9
    b := 2.5e-3
    c := 1E+6
    assert(a == 1000000000.0, "1e9 == 1e9")
    assert(b > 0.0024 && b < 0.0026, "2.5e-3 in range")
    assert(c == 1000000.0, "1E+6 == 1000000")
    return true
}

fn test_break_and_continue() -> i64 {
    mut sum := 0
    for i in 0..10 {
        if i == 2 {
            continue
        }
        if i == 6 {
            break
        }
        sum += i
    }
    // Expected sum: 0 + 1 + 3 + 4 + 5 = 13
    return sum
}

fn test_interpolation_and_positional() -> bool {
    // Parenthesized expression interpolation
    calc := "result is {(1 + 2)}"
    assert(calc == "result is 3", "parenthesized interpolation works")

    // Named variable interpolation
    x := 42
    named := "x is {x}"
    assert(named == "x is 42", "named variable interpolation works")

    return true
}

fn main() {
    assert(test_scientific_floats(), "scientific floats pass")
    assert(test_break_and_continue() == 13, "break and continue in loop execute correctly")
    assert(test_interpolation_and_positional(), "interpolations pass")

    println("lexer exponents keywords and interpolation passed")
}
)CF", "lexer_interpolation_test")
        .assert_ok("features execute cleanly")
        .assert_contains("lexer exponents keywords and interpolation passed", "test completion confirmed");

    std::println("--- PASS: test_lexer_exponents_keywords_and_interpolation");
}

void test_content_hashed_pch_and_cli_flag_validation([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_content_hashed_pch_and_cli_flag_validation");

    // 1. Verify argv command execution directly without shell interpretation
    {
        int exit_code = 0;
        auto out = cfire::bridge::run_argv_capture({"echo", "cfire_argv_test_ok"}, exit_code);
        require(exit_code == 0, "run_argv_capture succeeds on valid command");
        require(out.find("cfire_argv_test_ok") != std::string::npos, "run_argv_capture captures output correctly");
    }

    // 2. Verify unknown CLI flags produce actionable typo suggestions via Levenshtein distance
    {
        int ec = 0;
        auto out = cfire::bridge::run_command_capture(cfire_exe() + " build --relase main.cf 2>&1", ec);
        require(ec != 0, "mistyped flag --relase fails with non-zero exit code");
        require(out.find("did you mean '--release'?") != std::string::npos,
            "mistyped flag suggests '--release'");
    }
    {
        int ec = 0;
        auto out = cfire::bridge::run_command_capture(cfire_exe() + " build --targt wasm main.cf 2>&1", ec);
        require(ec != 0, "mistyped flag --targt fails with non-zero exit code");
        require(out.find("did you mean '--target'?") != std::string::npos,
            "mistyped flag suggests '--target'");
    }
    {
        int ec = 0;
        auto out = cfire::bridge::run_command_capture(cfire_exe() + " build --totally-unrecognized-xyz main.cf 2>&1", ec);
        require(ec != 0, "unrecognized flag fails with non-zero exit code");
        require(out.find("unrecognized flag '--totally-unrecognized-xyz'") != std::string::npos,
            "unrecognized flag produces clean error without crash");
    }

    // 3. Verify user-private PCH cache exists and contains composite .pch artifact
    {
        std::error_code ec;
        auto pch_dir = cfire::build::pch_cache_dir();
        require(std::filesystem::exists(pch_dir, ec), "user-private PCH cache directory exists");
        bool has_pch = false;
        for (const auto& entry : std::filesystem::directory_iterator(pch_dir, ec)) {
            if (entry.is_regular_file(ec) && entry.path().extension() == ".pch") {
                has_pch = true;
                break;
            }
        }
        require(has_pch, "composite PCH cache contains at least one .pch file");
    }

    std::println("--- PASS: test_content_hashed_pch_and_cli_flag_validation");
}

void test_multiline_lambda_source_mapping([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_multiline_lambda_source_mapping");

    // 1. Verify #line directive re-emission following a multi-line closure
    {
        std::string src = 
            "package main\n"                         // 1
            "\n"                                     // 2
            "fn test_multiline_lambda() -> i32 {\n"  // 3
            "    cl := |x: i32| -> i32 {\n"          // 4
            "        y := x * 2\n"                   // 5
            "        z := y + 3\n"                   // 6
            "        return z\n"                     // 7
            "    }\n"                                // 8
            "    res := cl(10)\n"                    // 9
            "    return res\n"                       // 10
            "}\n";                                   // 11

        auto parse_res = cfire::frontend::parse_source("test_cl.cf", src);
        require(parse_res.has_value(), "parse test_cl.cf succeeds");
        auto check_res = cfire::frontend::analyze(std::move(*parse_res));
        require(check_res.has_value(), "analyze test_cl.cf succeeds");

        std::string cpp = cfire::frontend::emit_cpp(*check_res, false);
        // Verify #line directives inside closure
        require(cpp.find("#line 4 \"test_cl.cf\"") != std::string::npos, "emits #line 4 for closure assignment");
        require(cpp.find("#line 5 \"test_cl.cf\"") != std::string::npos, "emits #line 5 inside closure");
        require(cpp.find("#line 6 \"test_cl.cf\"") != std::string::npos, "emits #line 6 inside closure");
        require(cpp.find("#line 7 \"test_cl.cf\"") != std::string::npos, "emits #line 7 inside closure");
        // Crucial check: ensure #line 9 is emitted for the statement following the multi-line closure
        require(cpp.find("#line 9 \"test_cl.cf\"") != std::string::npos, "emits #line 9 following multi-line closure");
        require(cpp.find("#line 10 \"test_cl.cf\"") != std::string::npos, "emits #line 10 for return statement");
    }

    // 2. Verify #line directive re-emission following hoisted try unwrap checks
    {
        std::string src =
            "package main\n"                         // 1
            "\n"                                     // 2
            "fn try_op() -> i32! { return 5 }\n"     // 3
            "\n"                                     // 4
            "fn test_subexpr_try() -> i32! {\n"      // 5
            "    val := (try try_op()) + 10\n"       // 6
            "    final_res := val * 2\n"             // 7
            "    return final_res\n"                 // 8
            "}\n";                                   // 9

        auto parse_res = cfire::frontend::parse_source("test_try.cf", src);
        require(parse_res.has_value(), "parse test_try.cf succeeds");
        auto check_res = cfire::frontend::analyze(std::move(*parse_res));
        require(check_res.has_value(), "analyze test_try.cf succeeds");

        std::string cpp = cfire::frontend::emit_cpp(*check_res, false);
        // The hoisted try check should be followed by re-emitting #line 6 before the assignment
        require(cpp.find("#line 6 \"test_try.cf\"") != std::string::npos, "emits #line 6 for hoisted subexpr try");
        require(cpp.find("#line 7 \"test_try.cf\"") != std::string::npos, "emits #line 7 for statement following hoisted try");
    }

    // 3. Verify synthetic line directive resets attribution to <cfire-synthetic>
    {
        cfire::frontend::CheckedFile dummy_cf;
        auto dummy_ir = cfire::ir::lower_to_ir(dummy_cf, false);
        cfire::frontend::Emitter emitter(dummy_ir);
        emitter.set_source_path("some_file.cf");
        emitter.emit_synthetic_line_directive();
        std::string out = emitter.emit_cpp();
        require(out.find("#line 1 \"<cfire-synthetic>\"") != std::string::npos,
            "emit_synthetic_line_directive produces synthetic line marker");
    }

    // 4. Conformance Positive: Multiline closures and hoisted tries run accurately
    run_cfire_source(R"CF(package main

fn fallible_square(n: i32) -> i32! {
    return n * n
}

fn compute() -> i32! {
    cl := |a: i32| -> i32 {
        step1 := a + 1
        step2 := step1 * 2
        return step2
    }
    val := cl(3)
    res := (try fallible_square(val)) + 10
    return res
}

fn main() {
    ans := compute() or 0
    assert(ans == 74, "multiline lambda and try unwrap line mappings executed accurately")
    println("lambda line mapping test completed")
}
)CF", "lambda_line_mapping_test")
        .assert_ok("features execute cleanly")
        .assert_contains("lambda line mapping test completed", "test completion confirmed");

    std::println("--- PASS: test_multiline_lambda_source_mapping");
}

void test_interned_typeid_lattice_and_diagnostics([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_interned_typeid_lattice_and_diagnostics");

    // 1. Interned TypeId Lattice canonicalization and assignability
    {
        cfire::frontend::TypeTable tt;
        auto id_i32 = cfire::frontend::TypeId::Int32();
        auto id_i64 = cfire::frontend::TypeId::Int64();
        auto id_str = cfire::frontend::TypeId::Str();

        require(id_i32.is_valid() && !id_i32.is_unknown(), "i32 is valid non-unknown TypeId");
        require(tt.to_string(id_i32) == "i32", "i32 string representation matches");
        require(tt.to_string(id_str) == "str", "str string representation matches");

        auto slice_1 = tt.make_slice(id_i32);
        auto slice_2 = tt.make_slice(id_i32);
        require(slice_1 == slice_2, "make_slice canonicalizes TypeId");
        require(tt.from_name("[]i32") == slice_1, "from_name('[]i32') resolves to interned slice TypeId");

        auto opt_1 = tt.make_optional(id_i32);
        auto opt_2 = tt.make_optional(id_i32);
        require(opt_1 == opt_2, "make_optional canonicalizes TypeId");
        require(tt.unwrap_optional(opt_1) == id_i32, "unwrap_optional recovers base element TypeId");

        auto fal_1 = tt.make_fallible(id_i32);
        require(tt.unwrap_fallible(fal_1) == id_i32, "unwrap_fallible recovers base element TypeId");

        require(tt.is_assignable(id_i64, id_i32), "integer types are assignable");
        require(!tt.is_assignable(id_str, id_i32), "str and i32 are not assignable");
        require(tt.is_assignable(opt_1, id_i32), "optional is assignable from base element");
    }

    // 2. Negative Verification: Type mismatch on variable assignment triggers cfire/TYPE-MISMATCH
    require_sema_error(R"(package main
fn main() {
    mut x: i32 = 10
    x = "invalid string"
}
)", "cfire/TYPE-MISMATCH", "type_mismatch_assign.cf");

    // 3. Negative Verification: Type mismatch on variable declaration triggers cfire/TYPE-MISMATCH
    require_sema_error(R"(package main
fn main() {
    x: i32 = "invalid string"
}
)", "cfire/TYPE-MISMATCH", "type_mismatch_init.cf");

    // 4. Negative Verification: Type mismatch on return statement triggers cfire/TYPE-MISMATCH
    require_sema_error(R"(package main
fn bad_return() -> i32 {
    return "invalid return"
}
fn main() {}
)", "cfire/TYPE-MISMATCH", "type_mismatch_return.cf");

    // 5. Negative Verification: Binary operator operand mismatch triggers cfire/TYPE-MISMATCH
    require_sema_error(R"(package main
fn main() {
    x := 10 + true
}
)", "cfire/TYPE-MISMATCH", "type_mismatch_binary.cf");

    // 5b. canonical type identity: one package-qualified type, three internal spellings
    // (annotation joined with '::', stdlib catalog bare return, inferred variable) are the same type.
    require_sema_ok(R"(package main
import "ext:webui"

fn make_app() -> webui.App {
    mut app := make(webui.App, "Studio", 640, 480)
    return app
}

fn direct_app() -> webui.App {
    return make(webui.App, "Direct", 320, 240)
}

fn main() {
    a: webui.App = make_app()
    mut b := direct_app()
    b = make_app()
}
)", "q3_qualified_type_identity.cf");

    // 5c. enum variant paths ('::') are untouched by package canonicalization.
    require_sema_ok(R"(package main
import "core:log"

fn pick() -> log.Level {
    return log.Level::Debug
}

fn main() {
    lvl: log.Level = pick()
    _ = lvl
}
)", "q3_enum_variant_path.cf");

    // 5d. Negative: a local type and a package type sharing a leaf name are distinct (no leaf matching),
    // and the diagnostic explains the difference.
    require_sema_error(R"(package main
import "ext:webui"

type App struct {
    title: str
}

fn wrong() -> webui.App {
    return App{title: "local"}
}

fn main() {}
)", "'App' is a local type, distinct from 'webui.App' (did you mean 'webui.App'?)", "q3_local_vs_package_type.cf");

    // 5e. Diagnostics print the source spelling ('webui.App'), not the parser's internal 'webui::App'.
    require_sema_error(R"(package main
import "ext:webui"

fn wrong() -> webui.App {
    return 42
}

fn main() {}
)", "expects 'webui.App', got 'i64'", "q3_diag_spelling.cf");

    // 6. Conformance Positive: Type-safe execution across complex types and fallible returns
    run_cfire_source(R"CF(package main

type Item struct {
    id: i32
    label: str
}

fn fetch_item(n: i32) -> Item! {
    return Item{id: n, label: "widget"}
}

fn process_slice(items: []Item) -> i32 {
    mut sum: i32 = 0
    for it in items {
        sum += it.id
    }
    return sum
}

fn main() {
    it1 := try fetch_item(40)
    it2 := try fetch_item(2)
    mut list: []Item = [it1, it2]
    total := process_slice(list)
    assert(total == 42, "type-checked struct slice operations executed accurately")
    println("interned type system test completed")
}
)CF", "interned_typeid_test")
        .assert_ok("features execute cleanly")
        .assert_contains("interned type system test completed", "test completion confirmed");

    std::println("--- PASS: test_interned_typeid_lattice_and_diagnostics");
}

void test_unified_stdlib_metadata_table(const std::filesystem::path& rt_dir) {
    (void)rt_dir;
    std::println("=== RUN   test_unified_stdlib_metadata_table");

    const auto& catalog = cfire::doc::stdlib_catalog();
    require(catalog.size() >= 36, "stdlib_catalog contains at least 36 modules");

    // Verify all module paths are unique and sorted
    for (size_t i = 1; i < catalog.size(); ++i) {
        require(catalog[i - 1].import_path < catalog[i].import_path,
                std::format("catalog modules strictly sorted: {} < {}", catalog[i - 1].import_path, catalog[i].import_path));
    }

    // Verify module_registry queries match catalog exactly
    const auto known_paths = cfire::modules::known_module_paths();
    require(known_paths.size() >= catalog.size(), "known_module_paths contains all catalog modules and aliases");
    for (size_t i = 0; i < catalog.size(); ++i) {
        require(cfire::modules::is_known_module(catalog[i].import_path), "is_known_module matches catalog");
    }

    // Check core and vendor namespaces
    require(cfire::modules::is_known_core_namespace("os"), "os is known core namespace");
    require(cfire::modules::is_known_core_namespace("build"), "build is known core namespace in the core namespace table");
    require(cfire::modules::is_known_core_namespace("time"), "time is known core namespace");
    require(cfire::modules::is_known_core_namespace("ipc"), "ipc is known core namespace");
    require(cfire::modules::is_known_core_namespace("aes"), "aes is known core namespace");
    require(cfire::modules::is_known_core_namespace("webui"), "webui is known core namespace");

    // Check resolve_import
    auto resolved_aes = cfire::modules::resolve_import("core:crypto/aes");
    require(resolved_aes.is_core, "core:crypto/aes is core");
    require(!resolved_aes.core_keys.empty() && resolved_aes.core_keys[0] == "crypto", "core:crypto/aes core key is crypto");

    auto resolved_build = cfire::modules::resolve_import("core:build");
    require(resolved_build.is_core, "core:build is core");
    require(!resolved_build.core_keys.empty() && resolved_build.core_keys[0] == "buildsys", "core:build core key is buildsys");

    // Check StdlibCatalogIndex
    cfire::frontend::StdlibCatalogIndex cat_idx;
    require(cat_idx.has_namespace("os"), "cat_idx knows os");
    require(cat_idx.has_namespace("aes"), "cat_idx knows aes");
    require(cat_idx.has_namespace("build"), "cat_idx knows build");

    require(cat_idx.ns_to_import.at("aes") == "core:crypto/aes", "cat_idx resolves aes to core:crypto/aes");
    require(cat_idx.ns_to_import.at("build") == "core:build", "cat_idx resolves build to core:build");

    require(cat_idx.is_known_ns_member("http", "Response"), "cat_idx knows http.Response");
    require(cat_idx.is_known_ns_member("time", "Duration"), "cat_idx knows time.Duration");
    require(cat_idx.is_known_ns_member("json", "Value"), "cat_idx knows json.Value");
    require(!cat_idx.is_known_ns_member("json", "JsonValue"), "json.JsonValue is not a stdlib type (it never had a runtime type)");
    require(cat_idx.is_known_ns_member("sync", "Mutex"), "cat_idx knows sync.Mutex");

    auto fn_resp_text = cat_idx.find_ns_fn("http", "Response.text");
    require(fn_resp_text != nullptr, "cat_idx has http.Response.text");
    if (fn_resp_text) {
        require(fn_resp_text->return_type == "Response", "http.Response.text returns Response");
    }

    auto fn_getenv = cat_idx.find_ns_fn("os", "getenv");
    require(fn_getenv != nullptr, "cat_idx has os.getenv");
    if (fn_getenv) {
        require(fn_getenv->return_type == "str?", "os.getenv returns str?");
    }

    // Verify single-source type_methods / has_closed_methods / classify_std_container / StdParamDoc
    require(cat_idx.has_closed_methods("fs.File"), "cat_idx closes fs.File methods");
    require(cat_idx.has_closed_methods("collections.Set"), "cat_idx closes collections.Set methods");
    require(cat_idx.has_closed_methods("collections.SortedSet"), "cat_idx closes collections.SortedSet methods");
    require(cat_idx.find_type_method("collections.SortedSet", "union") != nullptr, "SortedSet has union in type_methods");
    require(cat_idx.find_type_method("collections.Deque", "pop_front") != nullptr, "Deque has pop_front in type_methods");
    require(cat_idx.find_type_method("collections.Deque", "pop_front")->return_type == "T?", "Deque.pop_front returns T?");
    require(cat_idx.find_type_method("collections.Deque", "at") == nullptr, "retired Deque.at is absent from type_methods");
    require(cat_idx.find_type_method("collections.Set", "empty") == nullptr, "retired Set.empty is absent from type_methods");
    require(cat_idx.find_type_method("collections.PriorityQueue", "clear") != nullptr, "PriorityQueue has clear in type_methods");
    require(cat_idx.find_ns_fn("tls", "ServerContext.from_files") != nullptr, "static tls.ServerContext.from_files stays in ns_fns");
    require(cfire::frontend::classify_std_container("collections.SortedSet[i64]") == cfire::frontend::StdContainerKind::SortedSet,
        "classify_std_container handles generic collections.SortedSet");
    require(cfire::frontend::classify_std_container("sync.Channel[str]") == cfire::frontend::StdContainerKind::Channel,
        "classify_std_container handles sync.Channel");

    {
        bool checked_sorted_set_params = false;
        for (const auto& mod : cfire::doc::stdlib_catalog()) {
            if (mod.ns_alias != "collections") continue;
            for (const auto& fn : mod.functions) {
                if (fn.name == "SortedSet.make") {
                    checked_sorted_set_params = true;
                    require(fn.params.size() == 5, "SortedSet.make documents all 5 option parameters");
                    require(fn.params[0].name == "less" && !fn.params[0].summary.empty() && fn.params[0].conflict_group == "order:less",
                        "SortedSet.make less param has summary and order:less conflict group");
                }
            }
        }
        require(checked_sorted_set_params, "found SortedSet.make in stdlib_catalog");
    }

    // Verify end-to-end execution with multiple stdlib modules derived from catalog
    run_cfire_source(R"CF(package main

import "core:os"
import "core:time"
import "core:math"

fn main() {
    start := time.now()
    _ = start
    sq := (16.0).sqrt()
    assert(sq == 4.0, "math.sqrt returned 4.0")
    rep := "banana".replace_all("a", "o")
    assert(rep == "bonono", "str.replace_all executed correctly")
    home := os.getenv("NONEXISTENT_VAR_12345") or "fallback_val"
    assert(home == "fallback_val", "os.getenv fallback")
    println("stdlib metadata catalog test verified")
}
)CF", "stdlib_catalog_test")
        .assert_ok("test executes cleanly")
        .assert_contains("stdlib metadata catalog test verified", "verified output");

    std::println("--- PASS: test_unified_stdlib_metadata_table");
}

void test_unified_diagnostics_pipeline(const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_unified_diagnostics_pipeline");

    cfire::analysis::CheckOptions opts;
    opts.runtime_dir = rt_dir;

    // 1. Resilient syntax error checking via check_source
    const std::string bad_syntax = "package main\nfn main() { x := ;\n}\n";
    auto diags1 = cfire::analysis::check_source("bad_syntax.cf", bad_syntax, opts);
    require(!diags1.empty(), "check_source detects syntax error");
    if (!diags1.empty()) {
        require(diags1[0].code == "cfire/SYNTAX", "syntax error code is cfire/SYNTAX");
        require(diags1[0].line >= 1, "syntax error line >= 1");
    }

    // 2. Resilient sema error checking with structured diagnostics and fixits
    const std::string bad_sema = "package main\nfn bump(mut x: i32) { x += 1 }\nfn main() { mut val: i32 = 10; bump(val) }\n";
    auto diags2 = cfire::analysis::check_source("bad_sema.cf", bad_sema, opts);
    require(!diags2.empty(), "check_source detects sema error");
    bool found_mut_callsite = false;
    for (const auto& d : diags2) {
        if (d.code == "cfire/MUT-CALLSITE") {
            found_mut_callsite = true;
            require(d.line == 3, "MUT-CALLSITE at line 3");
            require(!d.fixits.empty(), "MUT-CALLSITE has attached fixit");
            if (!d.fixits.empty()) {
                require(d.fixits[0].replacement == "mut ", "fixit suggests 'mut '");
            }
        }
    }
    require(found_mut_callsite, "found MUT-CALLSITE diagnostic");

    // 3. Serialization to JSON
    std::string json_out = cfire::diag::serialize_diagnostics_json(diags2);
    require(json_out.find("\"code\": \"cfire/MUT-CALLSITE\"") != std::string::npos, "JSON contains diagnostic code");
    require(json_out.find("\"fixits\"") != std::string::npos, "JSON contains fixits");

    // 4. Clean source check returns 0 diagnostics
    const std::string clean_src = "package main\nfn main() { println(\"clean\") }\n";
    auto diags_clean = cfire::analysis::check_source("clean.cf", clean_src, opts);
    require(diags_clean.empty(), "clean source yields zero diagnostics");

    // 5. check_path on files and directory
    ScopedTempDir tmp("unified_diag_test");
    auto clean_file = tmp.path / "clean_mod.cf";
    {
        std::ofstream out(clean_file);
        out << "package main\nfn main() { println(\"ok\") }\n";
    }
    auto diags_p_clean = cfire::analysis::check_path(clean_file, opts);
    require(diags_p_clean.empty(), "check_path on clean file returns zero diagnostics");

    auto bad_file = tmp.path / "bad_mod.cf";
    {
        std::ofstream out(bad_file);
        out << "package main\nfn main() { unknown_ident_call() }\n";
    }
    auto diags_p_bad = cfire::analysis::check_path(bad_file, opts);
    require(!diags_p_bad.empty(), "check_path on bad file returns diagnostics");

    // 6. Directory check (checks all .cf files)
    auto diags_dir = cfire::analysis::check_path(tmp.path, opts);
    require(!diags_dir.empty(), "check_path on directory detects errors in directory files");

    std::println("--- PASS: test_unified_diagnostics_pipeline");
}

void test_advanced_language_and_safety([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_advanced_language_and_safety ");

    // 1.: Generic struct and enum declaration AST parsing and codegen
    {
        const std::string gen_src = R"CF(package main
type Box[T] struct {
    Val: T
}
type Outcome[T, E] enum {
    Success(T),
    Failure(E),
}
fn main() {}
)CF";
        auto ast = cfire::frontend::parse_source("generic_decl.cf", gen_src);
        require(ast.has_value(), "parse generic struct and enum succeeds");
        require(!ast->structs.empty() && ast->structs[0].type_params.size() == 1, "struct Box has 1 type param T");
        require(ast->structs[0].type_params[0].name == "T", "type param name is T");
        require(!ast->enums.empty() && ast->enums[0].type_params.size() == 2, "enum Outcome has 2 type params T, E");
        require(ast->enums[0].type_params[0].name == "T" && ast->enums[0].type_params[1].name == "E", "type params are T and E");
    }

    // 2.: Or-patterns in match execution and exhaustiveness
    run_cfire_source(R"CF(package main

fn check_code(code: i64) -> str {
    return match code {
        200 | 201 | 204 => "ok",
        400 | 401 | 404 => "client_err",
        500 | 502 | 503 => "server_err",
        _ => "other",
    }
}

fn check_cmd(cmd: str) -> str {
    return match cmd {
        "start" | "run" | "launch" => "exec",
        "stop" | "halt" | "kill" => "term",
        _ => "unknown",
    }
}

fn main() {
    assert(check_code(200) == "ok", "status 200 matches or-pattern")
    assert(check_code(201) == "ok", "status 201 matches or-pattern")
    assert(check_code(404) == "client_err", "status 404 matches or-pattern")
    assert(check_code(502) == "server_err", "status 502 matches or-pattern")
    assert(check_code(999) == "other", "wildcard arm matches")

    assert(check_cmd("run") == "exec", "run matches exec")
    assert(check_cmd("halt") == "term", "halt matches term")
    assert(check_cmd("help") == "unknown", "help matches wildcard")

    println("or-pattern match verified")
}
)CF", "match_or_pattern_test")
        .assert_ok("or-patterns in match execute cleanly")
        .assert_contains("or-pattern match verified", "confirmation received");

    // Sema Negative: Duplicate literal in or-arm triggers cfire/UNREACHABLE-MATCH-ARM
    require_sema_error(R"(package main
fn main() {
    x := 10
    match x {
        1 | 1 => { println("dup") }
        _ => {}
    }
}
)", "cfire/UNREACHABLE-MATCH-ARM");

    // 3.: Lint clusters of 3+ integer constants with identical prefix (cfire/PREFER-ENUM) + FixIt
    {
        const std::string const_src = R"CF(package main
STATE_INIT := 0
STATE_RUNNING := 1
STATE_STOPPED := 2

fn main() {}
)CF";
        cfire::analysis::CheckOptions opts;
        opts.runtime_dir = rt_dir;
        auto diags = cfire::analysis::check_source("state_consts.cf", const_src, opts);
        bool found_prefer_enum = false;
        for (const auto& d : diags) {
            if (d.code == "cfire/PREFER-ENUM") {
                found_prefer_enum = true;
                require(!d.fixits.empty(), "cfire/PREFER-ENUM has attached fixit");
                if (!d.fixits.empty()) {
                    require(d.fixits[0].replacement.find("type State enum") != std::string::npos, "fixit suggests type State enum");
                }
            }
        }
        require(found_prefer_enum, "emitted cfire/PREFER-ENUM for STATE_* cluster");
    }

    // 4.: foreign C++ calls invalidate active loans (F9)
    // 4a. foreign call invalidates active loan on passed slice
    require_sema_error(R"(package main
import cpp "mem.h"
fn main() {
    mut xs: []i32 = [10, 20]
    v := xs[0..1]
    cpp.touch(xs)
    y := v[0]
}
)", "cfire/USE-AFTER-FREE");

    // 4b/4c (null facts of raw pointers after foreign calls) retired with raw pointers.


    std::println("--- PASS: test_advanced_language_and_safety ");
}

void test_concurrency_match_and_flow_control([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_concurrency_match_and_flow_control");

    // 1. Escaping Capture Mutation Diagnostics (cfire/ESCAPING-CAPTURE-MUT)
    // 1a. Struct field mutation
    require_sema_error(R"(package main
type S struct { count: i32 }
fn main() {
    mut s := S{count: 0}
    async.scope |s_ctx| {
        s_ctx.spawn || {
            s.count += 1
        }
    }
}
)", "cfire/ESCAPING-CAPTURE-MUT");

    // 1b. Slice / array index element mutation
    require_sema_error(R"(package main
fn main() {
    mut arr: []i32 = [1, 2, 3]
    async.scope |s_ctx| {
        s_ctx.spawn || {
            arr[0] = 99
        }
    }
}
)", "cfire/ESCAPING-CAPTURE-MUT");

    // 1c. Container mutating method call (.push)
    require_sema_error(R"(package main
fn main() {
    mut arr: []i32 = [1, 2]
    async.scope |s_ctx| {
        s_ctx.spawn || {
            arr.push(3)
        }
    }
}
)", "cfire/ESCAPING-CAPTURE-MUT");

    // 2. Data-bearing sync.Mutex[T] with with_lock and lock() RAII guard
    run_cfire_source(R"(package main
import "core:sync"
fn main() {
    mu := make(sync.Mutex[i64], 0)
    async.scope |s| {
        for i in 0..10 {
            s.spawn || {
                mu.with_lock(|mut v| {
                    v += 1
                })
            }
        }
    }
    g := mu.lock()
    println("TOTAL: {}", g.value)
}
)", "sync_mutex_guard_test")
        .assert_ok("concurrency mutex with_lock and lock() succeeds")
        .assert_contains("TOTAL: 10", "mutex protected 10 concurrent increments");

    // 3. sync.Atomic[T] and async.Task[T] join
    run_cfire_source(R"(package main
import "core:sync"
fn main() {
    atm := make(sync.Atomic[i64], 100)
    async.scope |s| {
        t := s.spawn || -> i32 {
            atm.add(23)
            return 77
        }
        res := t.join()
        println("TASK: {}, ATOM: {}", res, atm.load())
    }
}
)", "sync_atomic_task_test")
        .assert_ok("atomic and task join succeed")
        .assert_contains("TASK: 77, ATOM: 123", "task result and atomic updated correctly");

    // 4. Pattern guards and Range patterns in match
    run_cfire_source(R"(package main
fn test_guards(x: i32) -> str {
    match x {
        _ if x < 0 => { return "negative" }
        0 => { return "zero" }
        1..=5 => { return "small" }
        6..10 => { return "mid" }
        _ => { return "large" }
    }
}
fn main() {
    println("{},{},{},{},{}", test_guards(-5), test_guards(0), test_guards(3), test_guards(7), test_guards(100))
}
)", "loop_guards_ranges_test")
        .assert_ok("pattern guards and range patterns compile and run")
        .assert_contains("negative,zero,small,mid,large", "guards and ranges matched expected arms");

    // 5. Enum match with return, break, continue control flow
    run_cfire_source(R"(package main
type Step enum { Skip, Stop, Done(i32) }
fn run_steps() -> i32 {
    mut sum: i32 = 0
    steps: []Step = [Step::Skip, Step::Done(10), Step::Skip, Step::Done(20), Step::Stop, Step::Done(30)]
    for s in steps {
        match s {
            Skip => { continue }
            Stop => { break }
            Done(v) => { sum += v }
        }
    }
    return sum
}
fn main() {
    println("SUM: {}", run_steps())
}
)", "enum_control_flow_test")
        .assert_ok("enum match with continue and break succeeds")
        .assert_contains("SUM: 30", "correctly skipped and broke out of loop in match arms");

    // 6. Optional match (Some/none) and Result match (Ok/Err)
    run_cfire_source(R"(package main
fn check_opt(o: i32?) -> str {
    match o {
        Some(val) => { return "val={val}" }
        none => { return "empty" }
    }
}
fn check_res(r: i32!) -> str {
    match r {
        Ok(v) => { return "ok={v}" }
        Err(e) => { return "err={e}" }
    }
}
fn main() {
    o1: i32? = 42
    o2: i32? = none
    r1: i32! = 100
    r2: i32! = error("failed")
    println("{}, {}, {}, {}", check_opt(o1), check_opt(o2), check_res(r1), check_res(r2))
}
)", "opt_res_match_test")
        .assert_ok("optional and result match blocks compile and run")
        .assert_contains("val=42, empty, ok=100, err=failed", "Some/none and Ok/Err unpacked accurately");

    // 7. Conditional unwrapping (if val := expr [; guard] and for val := expr)
    run_cfire_source(R"(package main
type Iterator struct {
    curr: i32
    max: i32
}
fn (mut it: Iterator) next() -> i32? {
    if it.curr < it.max {
        val := it.curr
        it.curr += 1
        return val
    }
    return none
}
fn main() {
    opt: i32? = 50
    if v := opt; v > 20 {
        println("UNWRAPPED: {}", v)
    } else {
        println("NOPE")
    }
    mut it := Iterator{curr: 0, max: 3}
    mut total := 0
    for v := it.next() {
        total += v
    }
    println("TOTAL_IT: {}", total)
}
)", "optional_unwrapping_test")
        .assert_ok("if and for unwrapping compile and run")
        .assert_contains("UNWRAPPED: 50", "conditional if-unwrap evaluated correctly")
        .assert_contains("TOTAL_IT: 3", "for-unwrap loop terminated cleanly at none");

    // 8. Two-variable map iteration & collection .len()
    run_cfire_source(R"(package main
import "core:collections"
fn main() {
    mut m := make(collections.Map[str, i32])
    m["apple"] = 10
    mut sum := 0
    for k, v in m {
        if k == "apple" {
            sum += v
        }
    }
    mut set := collections.Set[i32]{}
    set.insert(1)
    set.insert(2)
    println("MAP: {}, SET_LEN: {}", sum, set.length())
}
)", "map_and_len_test")
        .assert_ok("two-variable map iteration and Set .length() compile and run")
        .assert_contains("MAP: 10, SET_LEN: 2", "map iteration and set.length() produced expected results");

    std::println("--- PASS: test_concurrency_match_and_flow_control");
}









// / golden LSP ranges per diagnostic code (1-based line/col, end_col exclusive).
void test_diagnostic_golden_ranges() {
    std::println("=== RUN   test_diagnostic_golden_ranges");
    struct Golden {
        std::string_view code;
        std::string_view src;
        int line, col, end_line, end_col;
    };
    const Golden cases[] = {
        {"cfire/MUT-CALLSITE",
         "package main\nfn bump(mut x: i32) { x = x + 1 }\nfn main() {\n    a := 1\n    bump(a)\n}\n", 5, 10, 5, 11},
        {"cfire/NON-BOOL-CONDITION",
         "package main\nfn main() {\n    n := 3\n    if n {\n        println(\"x\")\n    }\n}\n", 4, 8, 4, 9},
        {"cfire/TYPE-MISMATCH",
         "package main\nfn take(s: str) {}\nfn main() {\n    take(42)\n}\n", 4, 10, 4, 12},
        {"cfire/UNKNOWN-FIELD",
         "package main\ntype P struct { X: i32 }\nfn main() {\n    p := P{X: 1}\n    println(\"{}\", p.Y)\n}\n", 5, 21, 5, 22},
        {"cfire/UNREACHABLE-MATCH-ARM",
         "package main\nfn f(n: i32) -> str {\n    return match n {\n        _ => \"any\",\n        1 => \"one\",\n    }\n}\n", 5, 9, 5, 20},
        {"cfire/NON-EXHAUSTIVE-MATCH",
         "package main\ntype S enum {\n    A,\n    B,\n}\nfn f(s: S) {\n    match s {\n        A => {}\n    }\n}\n", 7, 5, 7, 10},
    };
    for (const auto& g : cases) {
        auto d = first_diag_with_code("golden_range.cf", g.src, g.code);
        require(d.code == g.code && d.line == g.line && d.col == g.col && d.end_line == g.end_line && d.end_col == g.end_col,
            std::format("{} golden range {}:{}-{}:{} (got '{}' {}:{}-{}:{})", g.code, g.line, g.col, g.end_line, g.end_col,
                        d.code, d.line, d.col, d.end_line, d.end_col));
    }
    std::println("--- PASS: test_diagnostic_golden_ranges");
}

void test_error_binding_and_named_arg_validation() {
    std::println("=== RUN   test_error_binding_and_named_arg_validation");

    require_sema_ok(R"CF(package main

import "core:fs"

fn probe_missing(p: str) -> void! {
    _ = fs.open(p, fs.OpenMode::Read) or err {
        if err.code() == fs.ERR_NOT_FOUND {
            _ = err.message()
        }
        return err
    }
}

fn main() {
    _ = probe_missing("__nonexistent_sema_probe__.txt") or err {
        _ = err.code()
        return
    }
}
)CF", "error_binding_forward_ok.cf");

    require_sema_error(R"CF(package main

import "core:fs"

fn non_fallible(p: str) -> i32 {
    _ = fs.open(p, fs.OpenMode::Read) or err {
        return err
    }
    return 1
}

fn main() {}
)CF", "cfire/TYPE-MISMATCH", "error_return_nonfallible.cf");

    require_sema_error(R"CF(package main

import "core:fs"

fn bad_param(x: fs.ERR_EXISTS) {}

fn main() {}
)CF", "cfire/UNKNOWN-STDLIB-TYPE", "module_const_as_type.cf");

    require_sema_error(R"CF(package main

import "core:net/http"

fn main() {
    _ = try http.make_server(0)
}
)CF", "cfire/RETIRED-API", "retired_make_server_ref.cf");

    require_sema_error(R"CF(package main

import "core:net/http"

fn main() {
    _ = try make(http.Server, 0, bogus_label: "x")
}
)CF", "cfire/UNKNOWN-ARG-LABEL", "make_server_unknown_label.cf");

    std::println("--- PASS: test_error_binding_and_named_arg_validation");
}

void test_closure_callbacks_mut_places_and_void_guards() {
    std::println("=== RUN   test_closure_callbacks_mut_places_and_void_guards");

    // 1. Builtin sort_by / sorted_by callback type inference and checking.
    require_sema_error(R"CF(package main
type Pair struct { a i64, b i64 }
fn main() {
    mut xs: []Pair = [Pair{a: 1, b: 2}]
    xs.sort_by(|a, b| a.missing > b.b)
}
)CF", "cfire/UNKNOWN-FIELD", "sort_by_unknown_field.cf");

    require_sema_error(R"CF(package main
type Pair struct { a i64, b i64 }
fn main() {
    mut xs: []Pair = [Pair{a: 1, b: 2}]
    xs.sort_by(|a, b| a.b + b.b)
}
)CF", "cfire/TYPE-MISMATCH", "sort_by_non_bool_return.cf");

    require_sema_error(R"CF(package main
fn main() {
    xs: []i64 = [3, 1, 2]
    _ = xs.sorted_by(|a| a > 0)
}
)CF", "cfire/TYPE-MISMATCH", "sorted_by_wrong_arity.cf");

    require_sema_error(R"CF(package main
fn bad_cmp(a: i64, b: i64) -> i64 { return a - b }
fn main() {
    mut xs: []i64 = [3, 1, 2]
    xs.sort_by(bad_cmp)
}
)CF", "cfire/TYPE-MISMATCH", "sort_by_bad_fn_ref.cf");

    // 2. call.block_arg signature checking on user functions.
    require_sema_error(R"CF(package main
fn apply_pred(f: fn(i32) -> bool) -> bool { return f(1) }
fn main() {
    _ = apply_pred(|a, b| true)
}
)CF", "cfire/TYPE-MISMATCH", "block_arg_arity_mismatch.cf");

    require_sema_error(R"CF(package main
fn apply_pred(f: fn(i32) -> bool) -> bool { return f(1) }
fn main() {
    _ = apply_pred(|x| "not_bool")
}
)CF", "cfire/TYPE-MISMATCH", "block_arg_ret_mismatch.cf");

    // 3. Mutating methods & mut arguments on temporaries and immutable-rooted paths.
    require_sema_error(R"CF(package main
import "core:collections"
fn main() {
    mut m := make(collections.Map[i64, i64])
    m[1] = 10
    m.values().sort_by(|a, b| a > b)
}
)CF", "cfire/MUT-RECEIVER", "sort_by_temp_rvalue.cf");

    require_sema_error(R"CF(package main
type Box struct { items: []i64 }
fn main() {
    b := Box{items: [3, 1, 2]}
    b.items.sort()
}
)CF", "cfire/MUT-RECEIVER", "sort_immut_struct_field.cf");

    require_sema_error(R"CF(package main
import "core:collections"
fn take_mut(mut xs: []i64) { xs.sort() }
fn main() {
    mut m := make(collections.Map[i64, i64])
    m[1] = 10
    take_mut(mut m.values())
}
)CF", "cfire/IMMUTABLE-MUT-ARG", "mut_arg_temp.cf");

    // 4. void expression rejection in value positions.
    require_sema_error(R"CF(package main
fn main() {
    mut xs: []i64 = [3, 1]
    res := xs.sort()
    _ = res
}
)CF", "cfire/TYPE-MISMATCH", "void_var_decl.cf");

    require_sema_error(R"CF(package main
fn noop() {}
fn main() {
    x: void = noop()
}
)CF", "cfire/TYPE-MISMATCH", "explicit_void_var.cf");

    require_sema_error(R"CF(package main
fn noop() {}
fn main() {
    mut x := 1
    x = noop()
}
)CF", "cfire/TYPE-MISMATCH", "void_assign.cf");

    require_sema_error(R"CF(package main
fn noop() {}
fn main() {
    println("{}", noop())
}
)CF", "cfire/TYPE-MISMATCH", "void_println.cf");

    require_sema_error(R"CF(package main
fn noop() {}
fn main() {
    if noop() { println("x") }
}
)CF", "cfire/TYPE-MISMATCH", "void_if_cond.cf");

    require_sema_error(R"CF(package main
fn noop() {}
fn main() {
    arr := [noop()]
}
)CF", "cfire/TYPE-MISMATCH", "void_array_elem.cf");

    // 5. Valid expression-bodied closures (defer, generic, escaping, void).
    require_sema_ok(R"CF(package main
type Pair struct { a i64, b i64 }
fn apply[T, U](x: T, f: fn(T) -> U) -> U { return f(x) }
fn make_tagger(prefix: str) -> fn(str) -> str {
    return |s| prefix + s
}
fn main() {
    mut xs: []Pair = [Pair{a: 1, b: 10}, Pair{a: 2, b: 20}]
    defer { xs.sort_by(|a, b| a.b > b.b) }
    top := xs.sorted_by(|a, b| a.b > b.b)
    _ = top
    v := apply(Pair{a: 1, b: 2}, |p| p.b)
    _ = v
    tag := make_tagger("ok:")
    println("{}", tag("go"))
}
)CF", "expr_closures_valid.cf");

    // 6. Signed length, MIXED-SIGN-ARITH, and UNSIGNED-COMPARE guards.
    require_sema_ok(R"CF(package main
fn main() {
    xs := [10, 20, 30]
    n: i64 = xs.length()
    p: i64 = xs.index_of(20) or -1
    s := "hé"
    rc: i64 = s.length()
    ch: char = s[1]
    _ = ch
    mut sum: i64 = n + p + rc
    for i, _ in xs {
        sum += i - 1
    }
    _ = sum
}
)CF", "signed_length_and_index_ok.cf");

    require_sema_error(R"CF(package main
fn main() {
    u: usize = 3
    s: i64 = 1
    _ = u - s
}
)CF", "cfire/MIXED-SIGN-ARITH", "mixed_sign_sub.cf");

    require_sema_error(R"CF(package main
fn main() {
    mut u: usize = 3
    s: i64 = 1
    u += s
}
)CF", "cfire/MIXED-SIGN-ARITH", "mixed_sign_assign.cf");

    require_sema_error(R"CF(package main
fn main() {
    u: usize = 1
    _ = u < 0
}
)CF", "cfire/UNSIGNED-COMPARE", "unsigned_lt_zero.cf");

    require_sema_error(R"CF(package main
fn main() {
    u: usize = 1
    _ = 0 <= u
}
)CF", "cfire/UNSIGNED-COMPARE", "zero_le_unsigned.cf");

    std::println("--- PASS: test_closure_callbacks_mut_places_and_void_guards");
}

void test_wave_b1_stdlib_foundation_and_gaps(const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_wave_b1_stdlib_foundation_and_gaps");
    cfire::StdlibRegistry::instance().init(rt_dir);

    // G1: extern "C" and abi.* allowed inside runtime/std/, rejected outside, and leaked public abi.* rejected
    require_sema_ok(R"CF(package testmod
extern "C" fn cfire_test_sym(s: abi.StrView) -> abi.Status
fn helper() -> abi.Error {
    return abi.error()
}
)CF", (rt_dir / "std" / "core" / "testmod" / "testmod.cf").string());

    require_sema_error(R"CF(package main
extern "C" fn cfire_test_sym(s: abi.StrView) -> abi.Status
fn main() {}
)CF", "cfire/STDLIB-ABI-LEAK", "user_extern_c.cf");

    require_sema_error(R"CF(package main
fn leak(s: abi.StrView) -> abi.Status {
    _ = s
    return 0
}
fn main() {}
)CF", "cfire/STDLIB-ABI-LEAK", "user_abi_type.cf");

    require_sema_error(R"CF(package testmod
pub fn leaked(s: abi.StrView) -> i32 {
    _ = s
    return 0
}
)CF", "cfire/STDLIB-ABI-LEAK", (rt_dir / "std" / "core" / "testmod" / "pub_leak.cf").string());

    require_sema_error(R"CF(package testmod
pub type LeakedStruct struct {
    sv: abi.StrView
}
)CF", "cfire/STDLIB-ABI-LEAK", (rt_dir / "std" / "core" / "testmod" / "pub_struct_leak.cf").string());

    // G4: //! module doc and /// declaration doc comments
    {
        const std::string doc_src = R"CF(//! # Demo Module
//! Overview line.
package demo

/// Doc on point struct.
pub type Point struct {
    /// X coordinate.
    x: i64
}

/// Doc on add helper.
pub fn add(a: i64, b: i64 = 2) -> i64 {
    return a + b
}
)CF";
        auto pres = cfire::frontend::parse_source_resilient("doc_test.cf", doc_src);
        require(pres.ast.module_doc.find("Demo Module") != std::string::npos, "module_doc captures //!");
        require(!pres.ast.structs.empty() && pres.ast.structs[0].doc.find("Doc on point struct") != std::string::npos, "struct doc captures ///");
        require(!pres.ast.structs[0].fields.empty() && pres.ast.structs[0].fields[0].doc.find("X coordinate") != std::string::npos, "field doc captures ///");
        require(!pres.ast.functions.empty() && pres.ast.functions[0].doc.find("Doc on add helper") != std::string::npos, "fn doc captures ///");
    }

    // G6: Float generic constraint negative check
    require_sema_error(R"CF(package main
fn sq[T: Float](x: T) -> T { return x * x }
fn main() {
    _ = sq(4)
}
)CF", "cfire/UNSATISFIED-CONSTRAINT", "float_constraint_bad.cf");

    // G7: variadic `...` parameters restricted to runtime/std/
    require_sema_error(R"CF(package main
fn sum_all(head: i64, ...rest: i64) -> i64 {
    return head + i64(rest.length())
}
fn main() {}
)CF", "cfire/STDLIB-ABI-LEAK", "user_variadic_bad.cf");

    // G2 + G3 + G6 + G7 (core:log variadic) + all 5 pure .cf stdlib modules end-to-end execution
    run_cfire_source(R"CF(package main

import "core:log"
import "core:unicode"
import "core:encoding/hex"
import "core:encoding/base64"
import "core:encoding/csv"
import "core:net/url"

pub type Score = i64

fn calc(base: Score, mult: Score = 2, offset: Score = 5) -> Score {
    return base * mult + offset
}

fn sq[T: Float](x: T) -> T {
    return x * x
}

fn main() {
    // G2 + G3: defaults, named args (reordered), and type aliases
    assert_eq(calc(10), 25)
    assert_eq(calc(10, offset: 1, mult: 3), 31)
    assert_eq(calc(base: 4, offset: 0), 8)

    // G6: Float generic constraint
    h64 := sq(3.0)
    h32 := sq(f32(3.0))
    assert(h64 > 8.9 && h64 < 9.1)
    assert(h32 > f32(8.9) && h32 < f32(9.1))

    // G7: stdlib variadic ...Formattable still works from core:log
    log.set_level(log.Level::Error)
    log.info("variadic ok", "count", 3, "flag", true)

    // 5 migrated pure .cf stdlib modules + str -> []byte coercion + Url collections.Map
    assert_eq(hex.encode("ab"), "6162")
    assert_eq(try hex.decode_str("6366"), "cf")
    assert_eq(base64.encode("hello"), "aGVsbG8=")
    assert_eq(try base64.decode_str("aGVsbG8="), "hello")
    rows := try csv.parse("k,v\n\"a,b\",1\n")
    assert_eq(rows[1][0], "a,b")
    assert_eq(csv.stringify([["x", "y"]]), "x,y\r\n")
    assert(unicode.is_valid_utf8("Привет"))
    assert_eq(unicode.to_upper("abc"), "ABC")
    assert_eq(unicode.to_lower("ABC"), "abc")
    u: url.Url = try url.parse("https://example.com/api?k=hello+world&n=1#top")
    assert_eq(u.scheme, "https")
    assert_eq(u.host, "example.com")
    assert_eq(u.port, u16(443))
    assert_eq(u.path, "/api")
    assert_eq(u.fragment, "top")
    assert_eq(u.query_params["k"], "hello world")
    assert_eq(u.query_params["n"], "1")
    println("wave-b1-ok")
}
)CF", "wave_b1_all_gaps_test")
        .assert_ok("Wave B1 G2/G3/G6/G7 and pure .cf stdlib e2e passed")
        .assert_contains("wave-b1-ok", "stdout confirms Wave B1 checks ran");

    std::println("--- PASS: test_wave_b1_stdlib_foundation_and_gaps");
}

void test_wave_b2_tier1_cf_stdlib(const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_wave_b2_tier1_cf_stdlib");
    auto& reg = cfire::StdlibRegistry::instance();
    reg.init(rt_dir);

    const std::vector<std::string_view> tier1_mods = {
        "core:unicode",
        "core:encoding/hex",
        "core:encoding/base64",
        "core:encoding/csv",
        "core:net/url",
        "core:crypto/sha256",
        "core:crypto/blake3",
        "core:crypto/hmac",
        "core:crypto/aes",
        "core:rand",
        "core:math",
        "core:log",
        "core:cli",
    };
    const auto manual = cfire::doc::manual_stdlib_import_paths();
    for (std::string_view m : tier1_mods) {
        require(reg.is_cf_implemented(m), std::format("{} is implemented in .cf", m));
        require(std::find(manual.begin(), manual.end(), m) == manual.end(),
            std::format("{} removed from manual catalog entries (zero dual-catalog conflict)", m));
    }

    run_cfire_source(R"CF(package main

import "core:unicode"
import "core:encoding/hex"
import "core:encoding/base64"
import "core:encoding/csv"
import "core:net/url"
import "core:crypto/sha256"
import "core:crypto/blake3"
import "core:crypto/hmac"
import "core:crypto/aes"
import "core:rand"
import "core:math"
import "core:log"
import "core:cli"

type WaveFlags struct {
    name:  str `cli:"--name" default:"ok"`
    count: i64 `cli:"--count" default:"1"`
}

fn main() {
    // 1. Wave B1 modules sanity
    assert_eq(hex.encode("cf"), "6366")
    assert_eq(try base64.decode_str(base64.encode("ok")), "ok")
    assert(unicode.is_valid_utf8("cfire"))
    rows := try csv.parse("a,b\n1,2\n")
    assert_eq(rows[1][1], "2")
    u := try url.parse("https://cfire.dev/docs?q=1")
    assert_eq(u.host, "cfire.dev")

    // 2. sha256 & blake3
    h1 := sha256.hash_hex("abc")
    assert_eq(h1, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")
    assert_eq(blake3.hash_hex("abc"), h1)
    assert_eq(sha256.hash_bytes("abc").length(), usize(32))
    assert_eq(sha256.random_bytes(usize(12)).length(), usize(12))

    // 3. hmac
    mac := hmac.sha256_hex("secret", "msg")
    assert(hmac.verify("secret", "msg", mac))
    assert(!hmac.verify("secret", "tampered", mac))
    dk := hmac.pbkdf2_sha256("pw", "salt", u32(10), usize(16))
    assert_eq(dk.length(), usize(16))

    // 4. aes
    k := aes.generate_key()
    assert_eq(k.length(), usize(32))
    pkt := try aes.encrypt(k, "wave-b2-secret", "aad")
    dec_pkt := try aes.decrypt(k, pkt, "aad")
    assert_eq(try str.from_utf8(dec_pkt), "wave-b2-secret")
    nonce := "012345678901"
    gcm := try aes.encrypt_gcm(k, nonce, "hello-gcm", "hdr")
    assert_eq(try aes.decrypt_gcm_str(k, nonce, gcm.ciphertext, gcm.tag, "hdr"), "hello-gcm")

    // 5. rand
    mut r1 := rand.seeded(12345)
    mut r2 := rand.seeded(12345)
    assert_eq(r1.u64(), r2.u64())
    rb := rand.bytes(usize(16))
    assert_eq(rb.length(), usize(16))
    rv := rand.range_i64(5, 10)
    assert(rv >= 5 && rv <= 10)

    // 6. math
    assert(math.PI > 3.14 && math.PI < 3.15)
    assert((math.hypot(3.0, 4.0) - 5.0).abs() < 1e-9)
    assert_eq(math.gcd(42, 30), 6)
    assert_eq(math.lcm(4, 6), 12)
    assert((math.lerp(0.0, 10.0, 0.25) - 2.5).abs() < 1e-9)
    assert((math.lerp(f32(0.0), f32(4.0), f32(0.5)) - f32(2.0)).abs() < f32(1e-5))
    assert((math.smoothstep(0.0, 1.0, 0.5) - 0.5).abs() < 1e-9)
    assert((math.smoothstep(f32(0.0), f32(1.0), f32(0.5)) - f32(0.5)).abs() < f32(1e-5))
    assert((math.remap(0.5, 0.0, 1.0, 10.0, 20.0) - 15.0).abs() < 1e-9)

    // 7. log
    log.set_level(log.Level::Debug)
    log.set_format(log.Format::Json)
    assert(log.get_level() == log.Level::Debug)
    assert(log.get_format() == log.Format::Json)
    log.info("wave-b2-log", "port", 8080, "ok", true)

    // 8. cli
    raw_args := cli.args()
    assert(raw_args.length() >= usize(0))
    flags := try cli.parse[WaveFlags](["--name", "wave", "--count", "3"])
    assert_eq(flags.name, "wave")
    assert_eq(flags.count, 3)

    println("wave-b2-ok")
}
)CF", "wave_b2_tier1_test")
        .assert_ok("Wave B2 Tier 1 .cf stdlib suite passed")
        .assert_contains("wave-b2-ok", "stdout confirms Wave B2 checks ran");

    std::println("--- PASS: test_wave_b2_tier1_cf_stdlib");
}

#include "test_closed_type_checker.hpp"
#include "test_pub_and_unused_diagnostics.hpp"
#include "test_typed_hir.hpp"
#include "test_mir_lowering.hpp"
#include "test_phase4_foundation.hpp"
#include "test_phase5_mir_c11.hpp"
#include "test_phase8_llvm.hpp"
#include "test_self_hosted_stdlib.hpp"
