// src/docgen/stdlib_catalog_entries.hpp — Out-of-line stdlib & diagnostics catalogs
#include "../stdlib_registry.hpp"
#if defined(__clang__)
#pragma clang optimize off
#endif
namespace cfire::doc {

#ifdef CFIRE_SPLIT_TUS
#define CFIRE_CATALOG_IMPL_INLINE
#else
#define CFIRE_CATALOG_IMPL_INLINE inline
#endif

[[nodiscard]] CFIRE_CATALOG_IMPL_INLINE auto stdlib_catalog() -> const std::vector<StdModuleDoc>& {
    static const std::vector<StdModuleDoc> catalog = []() {
        std::vector<StdModuleDoc> cat;
        for (auto& cf_doc : cfire::StdlibRegistry::instance().all_cf_docs()) {
            cat.push_back(std::move(cf_doc));
        }
        std::sort(cat.begin(), cat.end(), [](const StdModuleDoc& a, const StdModuleDoc& b) {
            return a.import_path < b.import_path;
        });
        return cat;
    }();
    return catalog;
}

[[nodiscard]] CFIRE_CATALOG_IMPL_INLINE auto diagnostic_code_registry() -> const std::vector<DiagnosticCodeDoc>& {
    static const std::vector<DiagnosticCodeDoc> all = [] {
        std::vector<DiagnosticCodeDoc> v = {
            {"cfire/AMBIGUOUS-INTERPOLATION", "Syntax", "An interpolation `{...}` that starts with a number literal must be parenthesized."},
            {"cfire/ARITY-MISMATCH", "Types", "A call passes the wrong number of arguments."},
            {"cfire/ASSIGN-IMMUTABLE", "Mutability", "Assignment to a binding declared without `mut`."},
            {"cfire/CONTRACT-ERROR", "Contracts", "An invalid contract clause, `old(...)` used outside `ensures` or on a move-only type, `ensures |r|` on a `void` function, or non-integer `decreases`/quantifier bounds."},
            {"cfire/DANGLING-TEMPORARY", "Memory safety", "A view or pointer borrows from a temporary that is destroyed at the end of the statement."},
            {"cfire/DEPRECATED-API", "Migration", "A stdlib function that was renamed or replaced before 0.16 (`fs.read_all`, `os.read_stdin`, ...)."},
            {"cfire/DEPRECATED-DISCARD", "Migration", "`_ := expr` is not a discard form; write `_ = expr`."},
            {"cfire/DEPRECATED-IN-PARAM", "Migration", "Explicit `in` intent; parameters are read-only by default."},
            {"cfire/DEPRECATED-INTENT-POS", "Migration", "`x: mut T` intent placement; write `mut x: T`."},
            {"cfire/DEPRECATED-MAP-TYPE", "Migration", "Raw `map[K]V` type syntax is rejected; use `make(collections.Map[K, V])` (`cfire fix` migrates automatically)."},
            {"cfire/DEPRECATED-SEPARATOR", "Syntax", "`::` used where `.` is required (only enum variants use `::`)."},
            {"cfire/DUPLICATE-DECLARATION", "Declarations", "Two declarations of the same type, function, method, parameter, or local variable in the same scope."},
            {"cfire/DYNAMIC-INTERFACE-UNSUPPORTED", "Types", "A slice or array of interface values; interfaces lower to C++ concepts."},
            {"cfire/EMBED-FILE-NOT-FOUND", "Compile-time embedding", "A file path passed to `embed_bytes(...)` or `embed_str(...)` does not exist relative to the source file."},
            {"cfire/EMBED-FILE-TOO-LARGE", "Compile-time embedding", "A file passed to `embed_bytes(...)` or `embed_str(...)` exceeds the 64 MiB compile-time embed limit."},
            {"cfire/EMBED-NON-CONSTANT-PATH", "Compile-time embedding", "`embed_bytes(...)` or `embed_str(...)` requires a string literal file path known at compile time."},
            {"cfire/ERROR", "Tooling", "An internal error with no more specific code."},
            {"cfire/ESCAPING-CAPTURE-MUT", "Concurrency", "An escaping closure mutates a captured outer variable."},
            {"cfire/EXPENSIVE-OLD-CAPTURE", "Contracts", "`old(...)` captures a heap-allocated cloneable value (`[]T`, `str`, `Map`, or struct with heap fields) and clones it on function entry (warning)."},
            {"cfire/FILE-NOT-FOUND", "Tooling", "A file named on the command line or imported does not exist."},
            {"cfire/IMPURE-CONTRACT", "Contracts", "A mutating, I/O, extern C, or otherwise impure operation is used inside a `requires`, `ensures`, `invariant`, or `decreases` clause."},
            {"cfire/INTERNAL-BACKEND-ERROR", "Tooling", "Internal compiler error: the C++ backend rejected generated code for a pure .cf program that Sema accepted (please report)."},
            {"cfire/INVALID-ASSIGN-TARGET", "Types", "An assignment or destructuring assignment target is not an assignable variable, field, or index expression."},
            {"cfire/INVALID-ATTRIBUTE", "Attributes", "An attribute on a declaration is unknown, misplaced, or has invalid arguments."},
            {"cfire/INVALID-BUILD-VALUE", "Build manifest", "A field or argument in `build.cf` cannot be evaluated as a compile-time constant manifest value."},
            {"cfire/INVALID-DEFER", "Control flow", "A `defer` statement must defer a function/method call or a `{ ... }` block."},
            {"cfire/INVALID-EXPR", "Types", "A non-value identifier (builtin callable, type name, or module namespace) was used where a value expression is required."},
            {"cfire/INVALID-IMPORT", "Imports", "A module imported under a non-canonical path or wrong tier prefix (`core:` vs `ext:`)."},
            {"cfire/INVALID-INDEX", "Types", "Indexing a value that is not a string, slice, array or map."},
            {"cfire/INVALID-INTERPOLATION", "Syntax", "An interpolation `{...}` that is not a valid expression."},
            {"cfire/INVALID-MEMBER", "Types", "A field access on a non-struct value (primitive, slice, array, str, container, tuple, enum, interface, or function) that has no fields."},
            {"cfire/INVALID-SMART-PTR-CTOR", "Construction", "`own(v)` / `shared(v)` called as functions; write `make(own[T], v)`."},
            {"cfire/IR-VERIFIER-ERROR", "Compiler", "Internal compiler error: the lowered Typed HIR failed a structural or semantic invariant before C++ emission."},
            {"cfire/LITERAL-OUT-OF-RANGE", "Numbers", "An integer literal that does not fit its target type."},
            {"cfire/MIXED-SIGN-ARITH", "Numbers", "Binary or compound arithmetic mixing signed and unsigned integers that do not safely widen."},
            {"cfire/MISSING-IMPORT", "Imports", "A stdlib module is used without being imported."},
            {"cfire/MISSING-RETURN", "Control flow", "A function with a return type can fall off its end."},
            {"cfire/MOVE-REQUIRED", "Ownership", "Copying a move-only `own[T]` value or struct containing `own[T]` without `move`."},
            {"cfire/NON-BOOL-CONDITION", "Types", "A condition (`if`, `for`, `&&`, `||`, `!`) that is not `bool`."},
            {"cfire/NOT-FORMATTABLE", "Formatting", "Passing a non-formattable value (closure, raw pointer, function, or opaque handle) to `println`, `print`, `format`, or `{...}` string interpolation."},
            {"cfire/PREFER-ENUM", "Style", "A cluster of related integer constants that should be an enum (warning)."},
            {"cfire/PREFER-MAKE", "Migration", "Empty-brace construction of a stdlib container (`collections.Set[T]{}`); write `make(collections.Set[T])` (warning; fixed by `cfire fix`)."},
            {"cfire/PRIVATE-SYMBOL", "Visibility", "Cross-package reference to a non-`pub` symbol; mark the declaration `pub` in its owning package."},
            {"cfire/RAW-POINTER", "Ownership", "Raw pointer syntax (`*T`, `&x`, `*p`, `.data()`) outside C++ interop."},
            {"cfire/RECURSIVE-TYPE", "Types", "A struct contains itself directly or through an optional without heap indirection."},
            {"cfire/REFERENCE-TYPE", "Ownership", "A `&T` / `&mut T` type; parameters are views by default and `mut` by intent."},
            {"cfire/REDUNDANT-DEREF", "Style", "`(*p).field` on a smart pointer; write `p.field`."},
            {"cfire/REDUNDANT-PUB", "Visibility", "`pub` on a declaration in `package main`, which cannot be imported (warning)."},
            {"cfire/SEMA-ERROR", "Tooling", "A semantic error with no more specific code."},
            {"cfire/SCOPE-RESULT", "Concurrency", "A value-producing `async.scope` whose spawned tasks return no value or different types."},
            {"cfire/SHIFT-OUT-OF-RANGE", "Numbers", "A constant shift count outside the operand's bit width."},
            {"cfire/SLOT-CAPTURE", "Concurrency", "A slot capture `|mut xs[i]|` used outside `scope.spawn`, or a task that uses its slice other than `xs[i]`, or a slice resized while tasks write it."},
            {"cfire/SPAWN-SHARED-MUT", "Concurrency", "A spawned task writes through a pointer other tasks can reach."},
            {"cfire/STDLIB-ABI-LEAK", "Stdlib ABI", "`extern \"C\"`, `abi.*` types, and variadic `...` parameters are restricted to `runtime/std/` internals and cannot appear in user code or exposed `pub` stdlib APIs."},
            {"cfire/SYNTAX", "Syntax", "The source does not parse."},
            {"cfire/TYPE-CAPABILITY", "Types", "A type lacks an equality, ordering, hashing, or formatting capability required by an operator, sequence method (`sort`, `contains`, `sum`, `min`, `max`), `str.join`, or collection constructor (`SortedSet`, `SortedMap`, `PriorityQueue`, `MinQueue`, `Set`, `Map`)."},
            {"cfire/TYPE-ERROR", "Tooling", "The C++ backend rejected generated code; Sema should have caught it (please report)."},
            {"cfire/TYPE-MISMATCH", "Types", "A value of one type is used where another is required."},
            {"cfire/UNDECLARED-IDENT", "Names", "A name that is not declared, or a module used under the wrong alias."},
            {"cfire/UNHANDLED-RESULT", "Errors", "A fallible `T!` value used without `try` or `or`."},
            {"cfire/UNKNOWN-ENUM-VARIANT", "Names", "A variant that the enum does not declare."},
            {"cfire/UNKNOWN-FIELD", "Names", "A field or associated item that the type does not have."},
            {"cfire/UNKNOWN-METHOD", "Names", "A method that the receiver type does not have (closed builtin surface)."},
            {"cfire/UNKNOWN-MODULE", "Imports", "An import path that names no known module."},
            {"cfire/UNKNOWN-STDLIB-FN", "Names", "A function that the stdlib module does not export."},
            {"cfire/UNDECLARED-TYPE", "Names", "A type name that is not a builtin, a type declared in the package, or a type parameter in scope."},
            {"cfire/UNKNOWN-STDLIB-TYPE", "Names", "A type that the stdlib module does not export, or a `build.*` type outside `build.cf`."},
            {"cfire/UNKNOWN-TYPE", "Types", "An expression whose type cannot be inferred (error in pure .cf, warning in C++ interop)."},
            {"cfire/UNSIGNED-COMPARE", "Numbers", "A relational comparison against an unsigned value that is always true or always false (such as `u < 0` or `u >= 0`)."},
            {"cfire/UNRESOLVED-PACKAGE", "Imports", "A local package import that cannot be found."},
            {"cfire/UNSATISFIED-CONSTRAINT", "Generics", "A type argument that does not satisfy the interface constraint."},
            {"cfire/UNUSED-IMPORT", "Hygiene", "An import that is never referenced in its file (warning; removable with `cfire fix`)."},
            {"cfire/UNUSED-PARAM", "Hygiene", "A parameter that is never read in its function or closure body; prefix with `_` to silence (warning)."},
            {"cfire/UNUSED-SYMBOL", "Hygiene", "A private top-level type, function, global, or method that is never referenced; prefix with `_` or remove (warning)."},
            {"cfire/UNUSED-VAR", "Hygiene", "A local variable binding that is never read; prefix with `_` or remove (warning)."},
            {"cfire/UNWRAPPED-OPTIONAL", "Errors", "An optional `T?` value used where its non-optional `T` value is required without unwrapping (`or` / `if x := ...`)."},
            {"cfire/WRONG-ARG-COUNT", "Types", "A builtin called with the wrong number of arguments."},
        };
        for (const auto& d : diagnostics_catalog()) {
            if (std::none_of(v.begin(), v.end(), [&](const DiagnosticCodeDoc& r) { return r.code == d.code; })) {
                v.push_back({d.code, "Detailed rule", d.title});
            }
        }
        std::sort(v.begin(), v.end(), [](const DiagnosticCodeDoc& a, const DiagnosticCodeDoc& b) { return a.code < b.code; });
        return v;
    }();
    return all;
}

[[nodiscard]] CFIRE_CATALOG_IMPL_INLINE auto diagnostics_catalog() -> const std::vector<DiagnosticDoc>& {
    static const std::vector<DiagnosticDoc> diags = {
        {
            "cfire/RETIRED-API",
            "API Retired in Uniform-API Migrations",
            "The unified builtin surface replaced free functions, sentinels and duplicate spellings with one form each: methods on values (`s.trim()`, `xs.sort()`, `x.abs()`), type-associated items (`i32.parse(s)`, `i32.MAX`, `math.PI`), `.length()`, `.is_empty()`, `make(T, ...)` construction, `connect` / `listen` verbs and `verify_peer: false`. Every retired form is a hard error with a fix-it; `cfire fix --only cfire/RETIRED-API` applies exactly these rewrites.",
            "import \"core:str\" // ERROR [cfire/RETIRED-API]\nfn main() {\n    t := str.trim(\" x \") // ERROR [cfire/RETIRED-API]\n    n := t.len // ERROR [cfire/RETIRED-API]\n}",
            "fn main() {\n    t := \" x \".trim() // OK\n    n := t.length() // OK\n}"
        },
        {
            "cfire/INVALID-MAKE",
            "Invalid `make(T, ...)` Arguments",
            "`make` takes the type first. Slices take `len` and optional `cap` integers, maps and arrays take nothing, and a struct takes either nothing (default fields) or the arguments of its declared constructor `fn (T) make(...) -> T`.",
            "type Q struct { a: i32 }\nfn main() {\n    v := make([]i32, 1, 2, 3) // ERROR [cfire/INVALID-MAKE]\n    q := make(Q, 1) // ERROR [cfire/INVALID-MAKE]\n}",
            "type Q struct { a: i32 }\nfn (Q) make(a: i32) -> Q { return Q{a: a} }\nfn main() {\n    v := make([]i32, 1, 2) // OK\n    q := make(Q, 1) // OK\n}"
        },
        {
            "cfire/INVALID-RELEASE",
            "`release` on a Shared Pointer",
            "`o.release() -> *mut T` hands ownership to C and exists only on `own[T]`: a `shared[T]` may have other owners.",
            "type B struct { v: i32 }\nfn main() {\n    s := make(shared[B], B{v: 1})\n    p := s.release() // ERROR [cfire/INVALID-RELEASE]\n}",
            "type B struct { v: i32 }\nfn main() {\n    o := make(own[B], B{v: 1})\n    p := o.release() // OK; adopt it back with own[B].from_raw(p)\n}"
        },
        {
            "cfire/UNKNOWN-ARG-LABEL",
            "Unknown Labeled Argument",
            "A labeled argument (`verify_peer: false`) must name a parameter of the called function; labels place arguments by name and skipped parameters keep their defaults.",
            "import \"core:net/http\"\nfn main() -> void! {\n    r := try http.get(\"https://x\", verify: false) // ERROR [cfire/UNKNOWN-ARG-LABEL]\n}",
            "import \"core:net/http\"\nfn main() -> void! {\n    r := try http.get(\"https://x\", verify_peer: false) // OK\n}"
        },
        {
            "cfire/FIELD-NAME-CASE",
            "Struct Field Is Not snake_case",
            "Struct fields are snake_case like functions and locals; capitalization carries no meaning. This is a warning; `cfire fix` renames the field and every use across the workspace. Untagged JSON/CLI keys follow the field name, so add a `json:\"...\"` tag to keep an existing wire name.",
            "type Doc struct {\n    TopK: i32 // WARNING [cfire/FIELD-NAME-CASE]\n}",
            "type Doc struct {\n    top_k: i32 `json:\"TopK\"` // OK\n}"
        },
        {
            "cfire/MUT-CALLSITE",
            "Missing Call-Site `mut` Marker",
            "Functions declaring `mut param: T` mutate the caller's variable in-place (`T&`). Callers must write `mut arg` at the call site so mutation is visible when reading code.",
            "fn bump(mut x: i32) { x += 1 }\nfn main() {\n    mut a := 10\n    bump(a) // ERROR [cfire/MUT-CALLSITE]\n}",
            "fn bump(mut x: i32) { x += 1 }\nfn main() {\n    mut a := 10\n    bump(mut a) // OK\n}"
        },
        {
            "cfire/IMMUTABLE-MUT-ARG",
            "Passing Immutable Binding as `mut` Argument",
            "Bindings declared with `:=` or `x: T = ...` without `mut` are `const` by default and cannot be passed to `mut` parameters.",
            "fn reset(mut v: i32) { v = 0 }\nfn main() {\n    val := 5\n    reset(mut val) // ERROR [cfire/IMMUTABLE-MUT-ARG]\n}",
            "fn reset(mut v: i32) { v = 0 }\nfn main() {\n    mut val := 5\n    reset(mut val) // OK\n}"
        },
        {
            "cfire/MUT-RECEIVER",
            "Calling `mut` Method on Immutable Receiver",
            "Methods with a mutable receiver `fn (mut self: Counter) inc()` cannot be invoked on an immutable binding.",
            "c := Counter{Value: 0}\nc.inc() // ERROR [cfire/MUT-RECEIVER]",
            "mut c := Counter{Value: 0}\nc.inc() // OK"
        },
        {
            "cfire/MUT-ALIAS",
            "Mutable Aliasing Across Call-Site Arguments (Law of Exclusivity)",
            "A variable passed as a `mut` argument (or used as a `mut` method receiver) cannot also be passed as another argument in the same call.",
            "fn transfer(mut from: i32, mut to: i32) { ... }\nfn main() {\n    mut acc := 100\n    transfer(mut acc, mut acc) // ERROR [cfire/MUT-ALIAS]\n}",
            "fn transfer(mut from: i32, mut to: i32) { ... }\nfn main() {\n    mut a := 100\n    mut b := 50\n    transfer(mut a, mut b) // OK: distinct bindings\n}"
        },
        {
            "cfire/USE-AFTER-MOVE",
            "Use of Value After Explicit `move`",
            "Once a variable is passed with `move x` (which lowers to `std::move(x)`), reading or passing `x` again in the same scope is rejected at compile time.",
            "consume(move buf)\nprintln(\"{}\", buf.length()) // ERROR [cfire/USE-AFTER-MOVE]",
            "println(\"{}\", buf.length())\nconsume(move buf) // OK: moved on last use"
        },
        {
            "cfire/NON-EXHAUSTIVE-MATCH",
            "Non-Exhaustive `match` Statement Over Algebraic `enum`",
            "Every `match` over a `type ... enum` must either cover all declared variants or include a wildcard `_ => { ... }` arm.",
            "match shape {\n    Circle(r) => { ... }\n    // ERROR [cfire/NON-EXHAUSTIVE-MATCH]: missing Rect\n}",
            "match shape {\n    Circle(r) => { ... }\n    Rect(w, h) => { ... }\n}"
        },
        {
            "cfire/NON-DIVERGING-OR-BLOCK",
            "Non-Diverging Error Recovery Block on Value Binding",
            "When initializing or assigning a variable with `val := fallible() or err { ... }`, the error recovery block must definitely diverge with `return`, `panic(...)`, or `os.exit(...)` to avoid unwrapping an uninitialized value.",
            "fn compute() -> i32 {\n    // ERROR [cfire/NON-DIVERGING-OR-BLOCK]: handler does not diverge\n    x := parse_num() or err {\n        println(\"error: {}\", err.message())\n    }\n    return x\n}",
            "fn compute() -> i32 {\n    x := parse_num() or err {\n        println(\"error: {}\", err.message())\n        return 0\n    }\n    return x\n}"
        },
        {
            "cfire/UNREACHABLE-MATCH-ARM",
            "Unreachable `match` Arm Shadowed by Earlier Pattern",
            "Every arm in a `match` statement or expression must be reachable. Arms appearing after a wildcard `_`, duplicate enum/literal patterns, or slice patterns already subsumed by a broader prefix/suffix pattern (e.g., `[first, ..mid, last]` after `[head, ..tail]`) are rejected at compile time.",
            "match items {\n    [head, ..tail] => { return head }\n    [first, ..mid, last] => { return last } // ERROR [cfire/UNREACHABLE-MATCH-ARM]\n    _ => { return \"\" }\n}",
            "match items {\n    [] => { return \"empty\" }\n    [only] => { return only }\n    [first, ..mid, last] => { return first + last } // OK: size >= 2 is reachable\n}"
        },
        {
            "cfire/MOVE-CALLSITE",
            "Missing Call-Site `move` Marker",
            "Functions declaring `move param: T` take ownership of the caller's argument (`std::move(arg)`). Callers must write `move arg` at the call site so ownership transfer is explicit.",
            "fn consume(move buf: []byte) { ... }\nfn main() {\n    data := []byte(\"payload\")\n    consume(data) // ERROR [cfire/MOVE-CALLSITE]\n}",
            "fn consume(move buf: []byte) { ... }\nfn main() {\n    data := []byte(\"payload\")\n    consume(move data) // OK\n}"
        },
        {
            "cfire/OPTIONAL-OR-ERR",
            "Binding Error Variable `or err` on Optional `T?`",
            "Optional values (`T?`, lowered to `std::optional<T>`) represent absence (`none`), not an error (`cfire::Error`). Use `or fallback` or a parameterless `or { ... }` block on `T?`, and reserve `or err { ... }` for fallible `T!` (`std::expected<T, cfire::Error>`) results.",
            "opt := xs.get(0) or err {\n    return 0 // ERROR [cfire/OPTIONAL-OR-ERR]\n}",
            "opt := xs.get(0) or {\n    return 0 // OK\n}"
        },
        {
            "cfire/USE-AFTER-FREE",
            "Use of a Slice View After Owner Invalidation",
            "Slice views (`s[a..b]`, `xs[a..b]`) track their root owner variable. If the owner is moved (`move x`), reassigned (`x = ...`), or structurally mutated by a reallocating container method (`.push()`, `.pop()`, `.insert()`, `.remove()`, `.clear()`), every view taken before is invalidated, and reading it is rejected.",
            "mut nums: []i32 = [10, 20, 30]\nview := nums[0..2]\nnums.push(40) // may reallocate 'nums'\nprintln(\"{}\", view[0]) // ERROR [cfire/USE-AFTER-FREE]",
            "mut nums: []i32 = [10, 20, 30]\nnums.push(40)\nview := nums[0..2] // view taken after the mutation\nprintln(\"{}\", view[0]) // OK"
        },
        {
            "cfire/DANGLING-POINTER",
            "Inner-Scope Address Escaping to an Outer Pointer (retired with raw pointers)",
            "Raw pointers are not cfire syntax any more, so no pointer can outlive its target; the check remains for code that still reaches it. Keep an index, the value itself, or `own[T]` instead.",
            "mut p := &x // ERROR [cfire/RAW-POINTER]: raw pointers exist only in C++ interop",
            "mut values: []i32 = [1, 2]\nmut at := 0 // an index instead of a pointer\nvalues[at] = 42 // OK"
        },
        {
            "cfire/DANGLING-RETURN",
            "Returning a Pointer to Function-Local Storage (retired with raw pointers)",
            "Functions return values (`T`, `str`, `[]T`) or `own[T]`; a returned `str` or `[]T` is a copy of any view, so nothing returned can borrow a local.",
            "fn bad() -> *i32 { // ERROR [cfire/RAW-POINTER]\n    local := 99\n    return &local\n}",
            "fn good() -> i32 {\n    local := 99\n    return local // OK: returned by value\n}"
        },
        {
            "cfire/ITERATOR-INVALIDATION",
            "Structural Mutation or Move of Collection During `for` Iteration",
            "While iterating over a collection in `for x in col` or `for i, x in col`, structurally mutating (`col.push(...)`, `col.clear()`), reassigning (`col = ...`), or moving (`move col`) the collection is rejected at compile time.",
            "mut items := [1, 2, 3]\nfor x in items {\n    items.push(x * 2) // ERROR [cfire/ITERATOR-INVALIDATION]\n}",
            "items := [1, 2, 3]\nmut doubled: []i32 = []\nfor x in items {\n    doubled.push(x * 2) // OK: mutating separate collection\n}"
        },
        {
            "cfire/NULL-DEREF",
            "Member Access on an Optional Variable That May Be `none`",
            "A variable of type `T?` (`own[T]?`, `Session?`) is tracked across branches. Reading a field or calling a method on it is rejected until the code proves it holds a value: `if s != none { ... }`, an early `return` when it is `none`, `assert(s != none)`, or `if v := s { ... }`. (cfire values are otherwise never null: there are no raw pointers,.)",
            "type Session struct { id: i32 }\nfn find(id: i32) -> Session? {\n    return none\n}\ns := find(1)\nprintln(\"{}\", s.id) // ERROR [cfire/NULL-DEREF]",
            "type Session struct { id: i32 }\nfn find(id: i32) -> Session? {\n    return none\n}\ns := find(1)\nif s != none {\n    println(\"{}\", s.id) // OK: narrowed to present\n}"
        },
        {
            "cfire/INDEX-OUT-OF-BOUNDS",
            "Compile-Time Out-of-Bounds or Negative Constant Sequence Index",
            "Negative integer literal indices (`arr[-1]`) on sequences and non-negative constant indices `>= N` on fixed-size arrays (`[N]T`) or array literals are rejected at compile time. Dynamic indices are verified at runtime via `cfire::index_at`.",
            "arr: [3]i32 = [10, 20, 30]\nprintln(\"{}\", arr[3]) // ERROR [cfire/INDEX-OUT-OF-BOUNDS]",
            "arr: [3]i32 = [10, 20, 30]\nprintln(\"{}\", arr[2]) // OK"
        },
        {
            "cfire/DIVIDE-BY-ZERO",
            "Compile-Time Division or Modulo by Constant Zero",
            "Dividing or taking modulo by a constant zero literal (`x / 0`, `x % 0`, `x /= 0`, `x %= 0`) is rejected at compile time.",
            "x := 100 / 0 // ERROR [cfire/DIVIDE-BY-ZERO]",
            "denom := 4\nx := 100 / denom // OK"
        },
        {
            "cfire/SQL-INJECTION-RISK",
            "Dynamic String Concatenation or Interpolation in SQL Query",
            "Passing a dynamically concatenated or interpolated string (`\"SELECT ... \" + input`) to `db.exec` or `db.query` risks SQL injection. Pass a static SQL string with `?1`, `?2` parameter placeholders instead.",
            "try db.exec(\"DELETE FROM users WHERE name = '\" + user_name + \"'\") // WARNING [cfire/SQL-INJECTION-RISK]",
            "try db.exec(\"DELETE FROM users WHERE name = ?1\", user_name) // OK: parameterized binding"
        },
        {
            "cfire/SHELL-INJECTION-RISK",
            "Dynamic String Concatenation or Interpolation in Shell Command",
            "Passing a dynamically concatenated or interpolated string (`\"ls \" + user_arg`) to `os.exec` or `os.exec_output` invokes `/bin/sh -c` and risks command injection. Use `os.command(binary, args)` to spawn subprocesses without shell interpretation.",
            "out := try os.exec(\"cat \" + untrusted_path) // WARNING [cfire/SHELL-INJECTION-RISK]",
            "res := try os.command(\"cat\", [untrusted_path]) // OK: direct posix_spawnp argv"
        },
        {
            "cfire/RETURN-IN-DEFER",
            "`return` Statement Inside `defer { ... }` Block",
            "`defer { ... }` blocks lower to a C++ RAII scope-exit destructor (`struct _CfireDefer { ~_CfireDefer() { ... } }`) and cannot return a value to the enclosing function.",
            "fn process() -> i32 {\n    defer {\n        return 0 // ERROR [cfire/RETURN-IN-DEFER]\n    }\n    return 1\n}",
            "fn process() -> i32 {\n    defer {\n        cleanup()\n    }\n    return 1 // OK: return from enclosing function\n}"
        },
        {
            "cfire/INVALID-STRUCT-TAG",
            "Duplicate or Malformed Struct Reflection Tag",
            "Struct reflection tags (`json:\"...\"`, `sql:\"...\"`, `db:\"...\"`, `cli:\"...\"`, `default:\"...\"`) are validated at compile time. Duplicate `json`, `sql`/`db`, or `cli` flag names across fields of the same struct, or `default:\"...\"` literals that cannot parse into the field's numeric or boolean type, are rejected at compile time.",
            "type Config struct {\n    Port: i64 `json:\"port\" default:\"not_a_number\"`\n    Alt:  i64 `json:\"port\"` // ERROR [cfire/INVALID-STRUCT-TAG]\n}",
            "type Config struct {\n    Port: i64 `json:\"port\" default:\"8080\"`\n    Alt:  i64 `json:\"alt_port\"` // OK\n}"
        },
        {
            "cfire/JSON-UNSUPPORTED-TYPE",
            "Unsupported Type in Typed `core:json` Call",
            "`json.stringify`, `json.parse[T]`, and `json.schema[T]` require every serialized field of `T` (including nested and cross-package structs/enums) to be a JSON-supported type (primitives, strings, booleans, slices, optionals, unit enums, non-generic structs, or `json.Value`). Pointers, closures, maps, smart pointers, fixed arrays, generic structs, OS/network handles, and payload enums are rejected at compile time unless skipped with `` `json:\"-\"` ``.",
            "import \"core:collections\"\ntype Record struct {\n    name: str `json:\"name\"`\n    meta: collections.Map[str, i64] `json:\"meta\"`\n}\nfn dump(r: Record) -> str { return json.stringify(r) } // ERROR [cfire/JSON-UNSUPPORTED-TYPE]",
            "import \"core:collections\"\ntype Record struct {\n    name: str `json:\"name\"`\n    meta: collections.Map[str, i64] `json:\"-\"`\n}\nfn dump(r: Record) -> str { return json.stringify(r) } // OK"
        },
        {
            "cfire/REDUNDANT-TRY",
            "Redundant `try` on Non-Fallible Expression",
            "`try` propagates errors from fallible `T!` (`std::expected<T, cfire::Error>`) expressions. Applying `try` to a plain value, literal, or non-fallible function call has no effect and is rejected at compile time.",
            "fn add(a: i32, b: i32) -> i32 { return a + b }\nfn main() {\n    x := try add(1, 2) // ERROR [cfire/REDUNDANT-TRY]\n}",
            "fn add(a: i32, b: i32) -> i32 { return a + b }\nfn main() {\n    x := add(1, 2) // OK\n}"
        },
        {
            "cfire/TRY-ON-OPTIONAL",
            "Using `try` on Optional `T?` Instead of `or`",
            "`try` only propagates fallible `T!` errors. Optional `T?` values represent absence (`none`) without an error payload and must be unwrapped using `or fallback` or `or { ... }`.",
            "fn main() {\n    n := try xs.get(0) // ERROR [cfire/TRY-ON-OPTIONAL]\n}",
            "fn main() {\n    n := xs.get(0) or 0 // OK\n}"
        },
        {
            "cfire/TRY-IN-NON-FALLIBLE-FN",
            "`try` Inside Non-Fallible Function",
            "Functions that use `try` (other than `main` and `test`/`fuzz`/`bench` blocks) must declare a fallible `T!` or `void!` return type so propagated errors can be returned to the caller.",
            "fn load() -> str {\n    return try fs.read_text(\"config.json\") // ERROR [cfire/TRY-IN-NON-FALLIBLE-FN]\n}",
            "fn load() -> str! {\n    return try fs.read_text(\"config.json\") // OK\n}"
        },
        {
            "cfire/TRY-IN-DEFER",
            "`try` Inside `defer` Block",
            "`defer` blocks run inside an RAII scope-exit destructor and cannot propagate errors out of the enclosing function with `try`. Handle errors explicitly with `or` inside `defer`.",
            "fn write_log(mut f: fs.File) -> void! {\n    defer {\n        try f.flush() // ERROR [cfire/TRY-IN-DEFER]\n    }\n}",
            "fn write_log(mut f: fs.File) -> void! {\n    defer {\n        f.flush() or err { eprintln(\"flush failed: {}\", err.message()) } // OK\n    }\n}"
        },
        {
            "cfire/INVALID-TRY-CONTEXT",
            "`try` Inside Short-Circuit Operand or `for` Condition",
            "Hoisting `try` before a statement would eagerly evaluate the right-hand side of `&&` / `||` or evaluate a `for <cond> { ... }` loop condition only once before the loop. Hoist the `try` into a separate statement or use `or fallback`.",
            "if ready && (try check_remote()) { // ERROR [cfire/INVALID-TRY-CONTEXT]\n}",
            "if ready {\n    if try check_remote() { ... } // OK\n}"
        },
        {
            "cfire/REDUNDANT-OR",
            "Redundant `or` on Non-Fallible, Non-Optional Expression",
            "`or` provides fallback values or diverging recovery blocks for fallible `T!` and optional `T?` expressions. Using `or` on a plain value or non-fallible call has no effect and is rejected at compile time.",
            "x := (1 + 2) or 0 // ERROR [cfire/REDUNDANT-OR]",
            "x := 1 + 2 // OK"
        },
        {
            "cfire/INVALID-OR-BLOCK-CONTEXT",
            "Block `or { ... }` Inside Short-Circuit Operand or `for` Condition",
            "Block-form `or { ... }` cannot be hoisted out of the right-hand side of `&&` / `||` or a `for <cond> { ... }` condition without breaking short-circuit or per-iteration evaluation. Use value fallback `or fallback` or hoist into a statement.",
            "if ok && (parse_flag() or { return }) { // ERROR [cfire/INVALID-OR-BLOCK-CONTEXT]\n}",
            "if ok && (parse_flag() or false) { // OK\n}"
        },
        {
            "cfire/REDUNDANT-CALLSITE-INTENT",
            "Redundant `mut` Annotation on a Read-Only Parameter",
            "Call-site `mut` annotations are only valid when the target parameter is declared `mut`. Writing `mut` on a read-only parameter misleads readers into thinking the call mutates the argument.",
            "fn show(x: i32) { println(\"{}\", x) }\nfn main() {\n    mut a := 10\n    show(mut a) // ERROR [cfire/REDUNDANT-CALLSITE-INTENT]\n}",
            "fn show(x: i32) { println(\"{}\", x) }\nfn main() {\n    mut a := 10\n    show(a) // OK\n}"
        },
        {
            "cfire/INVALID-MOVE",
            "No-Op `move` on Rvalue or Scalar `Copy` Variable",
            "`move` transfers ownership of an owned variable (`str`, `[]T`, `collections.Map[K, V]`, `own[T]`, structs/enums). Applying `move` to a temporary rvalue/literal (`move 42`, `move foo()`) or to a scalar `Copy` primitive (`i32`, `f64`, `bool`) when not required by a `move` parameter has no effect and is rejected.",
            "mut count := 10\ny := move count // ERROR [cfire/INVALID-MOVE]",
            "mut buf := \"hello\"\ny := move buf // OK: transfers ownership of non-Copy 'str'"
        },
        {
            "cfire/BREAK-OUTSIDE-LOOP",
            "`break` or `continue` Outside of a `for` Loop",
            "`break` and `continue` are only valid inside the body of a `for` loop (and cannot cross closure or `defer` boundaries).",
            "fn helper() {\n    break // ERROR [cfire/BREAK-OUTSIDE-LOOP]\n}",
            "fn helper() {\n    for i in 0..10 {\n        if i == 5 { break } // OK\n    }\n}"
        },
            {"cfire/NO-EFFECT-STMT",
            "Pure Expression Statement With No Side Effects",
            "Standalone expression statements must perform an effect (such as a function/method call, `try`, `or { ... }`, `match`, `break`, or `continue`). Pure expressions like `x == 1` or `a + b` as statements discard their result and are rejected.",
            "mut x := 0\nx == 1 // ERROR [cfire/NO-EFFECT-STMT]: did you mean '=' assignment?",
            "mut x := 0\nx = 1 // OK"
        },
        {
            "cfire/NOT-FORMATTABLE",
            "Type Is Not Formattable in Output or Interpolation",
            "`println`, `print`, `eprintln`, `format`, and `{...}` interpolation require values that implement text formatting (primitives, strings, chars, enums, user structs, tuples, slices, and `core:collections` containers). Closures, function values, raw pointers, and smart pointers cannot be formatted directly.",
            "f := |x: i64| x + 1\nprintln(\"{}\", f) // ERROR [cfire/NOT-FORMATTABLE]",
            "f := |x: i64| x + 1\nprintln(\"{}\", f(1)) // OK"
        },
        {
            "cfire/TYPE-CAPABILITY",
            "Missing Equality, Ordering, or Hashing Capability for Type",
            "User structs auto-derive value `==` and hashing when all of their fields are pure value types, but never derive an implicit field-order `<`. Ordering a struct (`<`, `SortedSet[S]`, `SortedMap[S, V]`, `PriorityQueue[S]`, `MinQueue[S]`), or keying a `Set`/`Map` on a struct with pointers or containers, requires an explicit `by:`, `less:`, `unique_by:`, or `hash:`/`eq:` policy.",
            "type Point struct { x: i64, y: i64 }\nmut ss := make(collections.SortedSet[Point]) // ERROR [cfire/TYPE-CAPABILITY]",
            "type Point struct { x: i64, y: i64 }\nmut ss := make(collections.SortedSet[Point], by: |p| (p.x, p.y)) // OK"
        },
        {
            "cfire/IR-VERIFIER-ERROR",
            "Lowered Typed HIR Verification Failure",
            "An internal compiler invariant failed while validating the lowered typed HIR prior to C++23 code generation (for example, an unclassified expression or `Unknown` type leaking out of Sema on a pure `.cf` file). Please report with a minimal reproducer.",
            "// Triggered only by a compiler bug in Sema -> HIR lowering",
            "// Fixed in the compiler's Sema or HIR lowerer"
        }
    };
    return diags;
}

#undef CFIRE_CATALOG_IMPL_INLINE

} // namespace cfire::doc
#if defined(__clang__)
#pragma clang optimize on
#endif
