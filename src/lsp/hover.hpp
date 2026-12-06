#pragma once
// src/lsp/hover.hpp — LSP `textDocument/hover` & `textDocument/signatureHelp` Providers

#include "server.hpp"

namespace cfire::lsp {

#ifndef CFIRE_LSP_FEAT_INLINE
#ifdef CFIRE_SPLIT_TUS
#define CFIRE_LSP_FEAT_INLINE
#else
#define CFIRE_LSP_FEAT_INLINE inline
#endif
#endif

namespace detail {
[[nodiscard]] inline auto render_stdlib_type_doc(const cfire::doc::StdModuleDoc& mod, const cfire::doc::StdTypeDoc& td) -> std::string {
    std::string out = std::format("### {} `{}.{}` (`{}`)\n{}\n", td.kind == "enum" ? "Enum" : td.kind == "struct" ? "Struct" : "Type",
                                  mod.ns_alias, td.name, mod.import_path, td.summary);
    if (td.kind == "manifest") out += "\nAvailable only in a `build.cf` manifest.\n";
    if (!td.fields.empty()) {
        out += "\n**Fields:**\n";
        for (const auto& f : td.fields) out += std::format("- `{}: {}`{}\n", f.name, f.type, f.summary.empty() ? "" : " — " + f.summary);
    }
    if (!td.variants.empty()) {
        out += "\n**Variants:** ";
        for (std::size_t i = 0; i < td.variants.size(); ++i) out += std::format("{}`{}.{}::{}`", i ? ", " : "", mod.ns_alias, td.bare_name(), td.variants[i]);
        out += "\n";
    }
    std::string methods;
    const std::string prefix = std::string(td.bare_name()) + ".";
    for (const auto& fn : mod.functions) {
        if (fn.name.starts_with(prefix)) methods += std::format("- `{}` — {}\n", fn.cf_sig, fn.summary);
    }
    if (!methods.empty()) out += "\n**Methods:**\n" + methods;
    return out;
}
} // namespace detail

CFIRE_LSP_FEAT_INLINE auto Server::compute_hover(const std::string& uri, int line, int character) -> std::string {
    std::string text = get_doc_text(uri);
    auto lines = detail::split_lines(text);
    auto sym = detail::symbol_at_position(lines, line, character);

    // 0A. Check if cursor is on or inside a struct tag (`` `json:"..."` ``, `` `cli:"..."` ``, `` `db:"..."` ``)
    if (line >= 0 && static_cast<std::size_t>(line) < lines.size()) {
        const std::string& ln = lines[static_cast<std::size_t>(line)];
        auto b1 = ln.find('`');
        if (b1 != std::string::npos && character >= static_cast<int>(b1)) {
            auto b2 = ln.find('`', b1 + 1);
            if (b2 != std::string::npos && character <= static_cast<int>(b2) + 1) {
                std::string tag_content = ln.substr(b1, b2 - b1 + 1);
                std::string desc;
                if (tag_content.contains("json:")) {
                    desc += "### Struct Tag `` `json:\"<key>\"` ``\n"
                            "Specifies the JSON object property key for compile-time reflection in `core:json` (`json.parse_struct[T]` / `json.stringify_struct`).\n\n"
                            "**Example:**\n```cf\nService: str `json:\"service\"`\n```\n";
                }
                if (tag_content.contains("cli:") || tag_content.contains("help:")) {
                    if (!desc.empty()) desc += "\n---\n\n";
                    desc += "### Struct Tag `` `cli:\"--flag, -f\" help:\"...\"` ``\n"
                            "Declares command-line argument mapping for `core:cli` (`cli.parse[Options]()`).\n"
                            "Binds long/short flags and auto-generates `--help` documentation.\n\n"
                            "**Example:**\n```cf\nInput: str `cli:\"--input, -i\" help:\"Path to input log file\"`\n```\n";
                }
                if (tag_content.contains("db:")) {
                    if (!desc.empty()) desc += "\n---\n\n";
                    desc += "### Struct Tag `` `db:\"<column>\"` ``\n"
                            "Maps this struct field to an SQLite database column for `ext:db/sqlite` (`sqlite.map_row[T]`).\n\n"
                            "**Example:**\n```cf\nId: i64 `db:\"id\"`\n```\n";
                }
                if (!desc.empty()) return desc;
            }
        }
    }

    // 0B. Check if cursor is on retired `@pkg` or `@define` attribute
    if (sym.name == "@pkg" || sym.name == "pkg") {
        if (line >= 0 && static_cast<std::size_t>(line) < lines.size() && lines[static_cast<std::size_t>(line)].contains("@pkg")) {
            return "### Retired Attribute `@pkg(\"<name>\")`\n"
                   "`@pkg(...)` on `import` has been retired (`cfire/RETIRED-API`).\n\n"
                   "Declare native `pkg-config` and library dependencies declaratively in `build.cf` (`PkgConfig: [\"<name>\"]`, `Libraries: [...]`, `Frameworks: [...]`) or pass `--pkg-config <name>` for single-file builds.\n\n"
                   "**Example (`build.cf`):**\n```cf\nPkgConfig: [\"libzstd\"]\n```";
        }
    }
    if (sym.name == "@define" || sym.name == "define") {
        if (line >= 0 && static_cast<std::size_t>(line) < lines.size() && lines[static_cast<std::size_t>(line)].contains("@define")) {
            return "### Retired Attribute `@define(\"<KEY>\"[, \"<VAL>\"])`\n"
                   "`@define(...)` on `import` has been retired (`cfire/RETIRED-API`).\n\n"
                   "Declare C/C++ preprocessor macro definitions declaratively in `build.cf` (`Defines: { KEY: \"VAL\" }`, `Defines: [\"KEY\"]`, or `build.Define(\"KEY\", \"VAL\")`) or pass `--define KEY=VAL` (`-DKEY=VAL`) for single-file builds.\n\n"
                   "**Example (`build.cf`):**\n```cf\nDefines: { STB_IMAGE_IMPLEMENTATION: true }\n```";
        }
    }

    // 0C. Check built-in functions & keywords
    if (sym.qualifier.empty()) {
        if (sym.name == "println") {
            return "### Built-in Function `println(format, ...args)`\n```cf\nprintln(format: str, ...args: Any) -> void\n```\n"
                   "Formats and writes text to `stdout` with a trailing newline. Powered by ISO C++23 `std::println`.\n\n"
                   "**Example:**\n```cf\nprintln(\"Hello {}, count: {}\", name, 42)\n```";
        }
        if (sym.name == "print") {
            return "### Built-in Function `print(format, ...args)`\n```cf\nprint(format: str, ...args: Any) -> void\n```\n"
                   "Formats and writes text to `stdout` without a trailing newline. Powered by ISO C++23 `std::print`.\n\n"
                   "**Example:**\n```cf\nprint(\"Processing... \")\n```";
        }
        if (sym.name == "eprintln") {
            return "### Built-in Function `eprintln(format, ...args)`\n```cf\neprintln(format: str, ...args: Any) -> void\n```\n"
                   "Formats and writes text to `stderr` with a trailing newline. Powered by ISO C++23 `std::println(stderr, ...)`.\n\n"
                   "**Example:**\n```cf\neprintln(\"Error: failed to open {}\", path)\n```";
        }
        if (sym.name == "eprint") {
            return "### Built-in Function `eprint(format, ...args)`\n```cf\neprint(format: str, ...args: Any) -> void\n```\n"
                   "Formats and writes text to `stderr` without a trailing newline. Powered by ISO C++23 `std::print(stderr, ...)`.\n\n"
                   "**Example:**\n```cf\neprint(\"Warning: \")\n```";
        }
        if (sym.name == "panic") {
            return "### Built-in Function `panic(msg)`\n```cf\npanic(msg: str) -> void\n```\n"
                   "Aborts the current process immediately with a formatted error message to `stderr`.\n\n"
                   "**Example:**\n```cf\npanic(\"unreachable state reached\")\n```";
        }
        if (sym.name == "assert") {
            return "### Built-in Power-Assertion `assert(condition, message)`\n```cf\nassert(cond: bool, msg: str = \"\") -> void\n```\n"
                   "Evaluates `cond` once and aborts execution if false. For binary comparisons (`==`, `!=`, `<`, `<=`, `>`, `>=`), automatically formats `[left: <val>, right: <val>]` value diffs.\n\n"
                   "**Example:**\n```cf\nassert(capacity >= 1, \"capacity must be positive\")\n```";
        }
        if (sym.name == "assert_eq") {
            return "### Built-in Power-Assertion `assert_eq(left, right, message)`\n```cf\nassert_eq(left: T, right: T, msg: str = \"\") -> void\n```\n"
                   "Evaluates `left` and `right` once, verifies `left == right`, and formats `[left: <val>, right: <val>]` value diffs on failure.\n\n"
                   "**Example:**\n```cf\nassert_eq(actual_count, 42, \"count mismatch\")\n```";
        }
        if (sym.name == "assert_ne") {
            return "### Built-in Power-Assertion `assert_ne(left, right, message)`\n```cf\nassert_ne(left: T, right: T, msg: str = \"\") -> void\n```\n"
                   "Evaluates `left` and `right` once, verifies `left != right`, and formats `[left: <val>, right: <val>]` value diffs on failure.\n\n"
                   "**Example:**\n```cf\nassert_ne(status, 0, \"expected non-zero status\")\n```";
        }
        if (sym.name == "black_box") {
            return "### Built-in Optimization Barrier `black_box(value)`\n```cf\nblack_box[T](val: T) -> T\n```\n"
                   "Prevents the C++23 optimizer (`-O2`/`-O3`) from constant-folding or dead-code-eliminating benchmark expressions inside `bench \"...\"` blocks.\n\n"
                   "**Example:**\n```cf\nbench \"hash throughput\" |n in [64, 1024]| {\n    black_box(compute_hash(n))\n}\n```";
        }
        if (sym.name == "fuzz") {
            return "### Property-Based Fuzz Test `fuzz \"name\" |params...| { ... }`\n"
                   "Automatically generates deterministic adversarial edge-case inputs (`0`, `-1`, `MIN`, `MAX`, empty/UTF-8/NUL/SQL/JSON strings, reflected structs) and shrinks any failing counterexample to its minimal input.\n\n"
                   "**CLI Flags:** `cfire test --fuzz-runs 500 --seed 12345`\n\n"
                   "**Example:**\n```cf\nfuzz \"addition is commutative\" |a: i64, b: i64| {\n    assert_eq(a + b, b + a)\n}\n```";
        }
        if (sym.name == "bench") {
            return "### Statistical Micro-Benchmark `bench \"name\" |param in [...]| { ... }`\n"
                   "Runs warmup, dynamic batch calibration, and multi-sample statistical timing (`iters`, `min`, `p50`, `mean`, `p99`, `±stddev%`, `ops/s`) across parameter variations (`cfire bench`). Also runs 1 smoke iteration during `cfire test`.\n\n"
                   "**Example:**\n```cf\nbench \"payload encode\" |size in [64, 1024, 16384]| {\n    black_box(encode_payload(size))\n}\n```";
        }
        if (sym.name == "make") {
            return "### Built-in Constructor `make(T, args...)`\n```cf\nmake(T) / make(T, args...) -> T\nmake(own[T], args...) -> own[T]\nmake(shared[T], args...) -> shared[T]\nmake([]T, len[, cap]) -> []T\nmake(map[K]V) -> map[K]V\nmake(sync.Channel[T], capacity) -> sync.Channel[T]\n```\n"
                   "The one construction builtin; the type decides where memory lives. `make(T, args)` calls the type's constructor `fn (T) make(...) -> T` "
                   "(no arguments: default field values); `own[T]` / `shared[T]` place the value on the heap (`std::unique_ptr` / `std::shared_ptr`); "
                   "slices get `len` zero-filled elements and optional reserved `cap`.\n\n"
                   "**Example:**\n```cf\nnode := make(own[Node], Node{id: 1})\nbuf := make([]byte, 0, 4096)\n```";
        }
        if (sym.name == "defer") {
            return "### Keyword `defer`\n"
                   "Schedules a single statement (`defer expr`) or a multi-statement block (`defer { ... }`) to execute when the enclosing function or block exits (LIFO order).\n\n"
                   "Lowers 1-to-1 to `cfire::scope_exit` in C++23 (`return` inside `defer { ... }` is rejected via `cfire/RETURN-IN-DEFER`).\n\n"
                   "**Example:**\n```cf\ndefer println(\"Cleaned up session\")\ndefer {\n    file.flush()\n    file.close()\n}\n```";
        }
        if (sym.name == "cpp") {
            return "### Block `cpp { ... }`\n"
                   "Directly embeds raw ISO C++23 code into the generated output without syntax translation, providing zero-overhead interoperability.\n\n"
                   "**Example:**\n```cf\ncpp {\n    std::println(\"Direct native C++23 call\");\n}\n```";
        }
    }

    // 1. Check `core:*` stdlib catalog (either `mod.fn` or `mod`)
    if (!sym.name.empty() || !sym.qualifier.empty()) {
        for (const auto& mod : cfire::doc::stdlib_catalog()) {
            if (sym.qualifier == mod.ns_alias) {
                for (const auto& fn : mod.functions) {
                    if (fn.name == sym.name) {
                        return std::format("### `{}.{}` (`{}`)\n```cf\n{}\n```\n**Lowered C++23:** `{}`\n\n{}\n\n**Example:**\n```cf\n{}\n```",
                            mod.ns_alias, fn.name, mod.import_path, fn.cf_sig, fn.cpp_lowering, fn.summary, fn.example);
                    }
                }
            }
            // `http.Request` (a type), `http.Response.json` (an associated function), `log.Level.Debug` (a variant).
            if (sym.qualifier == mod.ns_alias) {
                if (auto [m, td] = detail::find_stdlib_type_doc(mod.ns_alias, sym.name); td != nullptr) return detail::render_stdlib_type_doc(*m, *td);
            }
            std::string qual = sym.qualifier;  // `log.Level::Debug` arrives as `log.Level::` or `log::Level`
            while (qual.ends_with(':')) qual.pop_back();
            for (std::size_t c; (c = qual.find("::")) != std::string::npos;) qual.replace(c, 2, ".");
            if (qual.starts_with(mod.ns_alias + ".")) {
                const std::string tname = qual.substr(mod.ns_alias.size() + 1);
                for (const auto& fn : mod.functions) {
                    if (fn.name == tname + "." + sym.name) {
                        return std::format("### `{}.{}` (`{}`)\n```cf\n{}\n```\n{}\n\n**Example:**\n```cf\n{}\n```", qual, sym.name, mod.import_path,
                                           fn.cf_sig, fn.summary, fn.example);
                    }
                }
                if (auto [m, td] = detail::find_stdlib_type_doc(mod.ns_alias, tname); td != nullptr && std::ranges::find(td->variants, sym.name) != td->variants.end()) {
                    return std::format("### Enum Variant `{}::{}` (`{}`)\n{}\n\n**Lowered C++23:** `cfire::{}::{}::{}`", qual, sym.name, mod.import_path, td->summary,
                                       mod.ns_alias, tname, sym.name);
                }
            }
            if (sym.qualifier.empty() && sym.name == mod.ns_alias) {
                std::string fns_list;
                for (const auto& fn : mod.functions) {
                    fns_list += std::format("- `{}` — {}\n", fn.cf_sig, fn.summary);
                }
                return std::format("### `import \"{}\"` (`{}`)\n{}\n\n**Auto-link flags:** `{}`\n\n**Functions:**\n{}",
                    mod.import_path, mod.ns_alias, mod.overview, mod.link_flags, fns_list);
            }
        }
        // Check `core:log` enum types (`log.Level`, `log.Format`) and their variants
        if ((sym.qualifier == "log" && sym.name == "Level") || (sym.qualifier.empty() && sym.name == "Level")) {
            return "### Enum `log.Level` (`core:log`)\n```cf\ntype Level enum {\n    Debug = 0\n    Info = 1\n    Warn = 2\n    Error = 3\n}\n```\n"
                   "**Lowered C++23:** `cfire::log::Level` (`uint8_t`)\n\n"
                   "Minimum severity threshold for structured logging (`log.set_level(log.Level.Debug)` or `log.set_level(log.Level::Debug)`).";
        }
        if ((sym.qualifier == "log" && sym.name == "Format") || (sym.qualifier.empty() && sym.name == "Format")) {
            return "### Enum `log.Format` (`core:log`)\n```cf\ntype Format enum {\n    Text = 0\n    Json = 1\n}\n```\n"
                   "**Lowered C++23:** `cfire::log::Format` (`uint8_t`)\n\n"
                   "Output sink format for structured logging (`log.set_format(log.Format.Json)` or `log.set_format(log.Format::Text)`).";
        }
        if (sym.qualifier == "log.Level" || sym.qualifier == "log::Level" || sym.qualifier == "Level") {
            if (sym.name == "Debug" || sym.name == "Info" || sym.name == "Warn" || sym.name == "Error") {
                return std::format(
                    "### Enum Variant `log.Level.{}` (`core:log`)\n```cf\nlog.Level.{}\n```\n"
                    "**Lowered C++23:** `cfire::log::Level::{}`\n\n"
                    "Pass to `log.set_level(log.Level.{})` to filter structured log output.",
                    sym.name, sym.name, sym.name, sym.name);
            }
        }
        if (sym.qualifier == "log.Format" || sym.qualifier == "log::Format" || sym.qualifier == "Format") {
            if (sym.name == "Text" || sym.name == "Json") {
                return std::format(
                    "### Enum Variant `log.Format.{}` (`core:log`)\n```cf\nlog.Format.{}\n```\n"
                    "**Lowered C++23:** `cfire::log::Format::{}`\n\n"
                    "Pass to `log.set_format(log.Format.{})` to configure structured log emission.",
                    sym.name, sym.name, sym.name, sym.name);
            }
        }
    }

    auto doc_opt = get_or_check_doc(uri, text, line, character);
    if (!doc_opt || !doc_opt->checked) return "";
    const auto& doc = *doc_opt;
    const auto& ast = doc.checked->ast;
    const auto& ws = doc.ws;
    const auto* sema_types = &doc.checked->type_table;
    auto env = detail::build_scope_bindings(ast, ws, lines, line, sema_types);

    // 2. Check imported local `.cf` packages (`checksum` or `checksum.compute_tag`) and `cpp::` Clang AST Bridge!
    for (const auto& pkg : ws.local_packages) {
        auto pkg_lines = detail::split_lines(get_doc_text(pkg.uri));
        if (sym.qualifier.empty() && sym.name == pkg.alias) {
            std::string exports;
            for (const auto& fn : pkg.ast.functions) {
                exports += std::format("- `{}` (`{}`)\n", cfire::fmt::format_fn_signature(fn), detail::lower_fn_preview(fn));
            }
            for (const auto& st : pkg.ast.structs) {
                exports += std::format("- `type {} struct` ({} fields)\n", st.name, st.fields.size());
            }
            for (const auto& en : pkg.ast.enums) {
                exports += std::format("- `type {} enum` ({} variants)\n", en.name, en.variants.size());
            }
            for (const auto& ifc : pkg.ast.interfaces) {
                exports += std::format("- `type {} interface` ({} methods)\n", ifc.name, ifc.methods.size());
            }
            return std::format("### Package `{}` (`import \"{}\"`)\n**Source:** `{}`\n\n**Exported Symbols:**\n{}",
                pkg.alias, pkg.import_path, pkg.file_path, exports);
        }
        if (sym.qualifier == pkg.alias) {
            for (const auto& fn : pkg.ast.functions) {
                if (fn.name == sym.name) {
                    std::string doc = detail::extract_leading_doc_comments(pkg_lines, fn.line);
                    std::string doc_sec = doc.empty() ? "" : ("\n\n**Documentation:**\n" + doc);
                    return std::format("### `{}.{}` (from `{}`)\n```cf\n{}\n```\n**Lowered ISO C++23:**\n```cpp\n{}\n```\nDefined at `{}:{}`{}",
                        pkg.alias, fn.name, pkg.import_path, cfire::fmt::format_fn_signature(fn), detail::lower_fn_preview(fn), pkg.file_path, fn.line, doc_sec);
                }
            }
            for (const auto& st : pkg.ast.structs) {
                if (st.name == sym.name) {
                    std::string doc = detail::extract_leading_doc_comments(pkg_lines, st.line);
                    std::unordered_set<std::string> vis;
                    auto layout = detail::compute_struct_layout(st, pkg.ast, ws, vis);
                    std::string layout_hdr = std::format("\n\n**Memory Layout (64-bit ABI):** `Size: {} bytes | Align: {} bytes`\n", layout.total_size, layout.align);
                    std::string fields_table = "\n| Field | Offset | `.cf` Type | Lowered C++23 | Tags |\n|---|---|---|---|---|\n";
                    for (std::size_t i = 0; i < st.fields.size(); ++i) {
                        const auto& f = st.fields[i];
                        int off = (i < layout.fields.size()) ? layout.fields[i].offset : 0;
                        int fsize = (i < layout.fields.size()) ? layout.fields[i].size : 0;
                        fields_table += std::format("| `{}` | `+{} ({}B)` | `{}` | `{}` | `{}` |\n",
                            f.name, off, fsize, cfire::fmt::format_type_ref(f.type), detail::lower_type_preview(f.type),
                            f.raw_tag.empty() ? "-" : f.raw_tag);
                    }
                    std::string doc_sec = doc.empty() ? "" : ("\n\n**Documentation:**\n" + doc);
                    return std::format("### Struct `{}.{}` (from `{}`)\n```cf\n{}\n```{}{}{}",
                        pkg.alias, st.name, pkg.import_path, cfire::fmt::format_struct_signature(st), layout_hdr, doc_sec, fields_table);
                }
            }
            for (const auto& en : pkg.ast.enums) {
                if (en.name == sym.name) {
                    std::string doc = detail::extract_leading_doc_comments(pkg_lines, en.line);
                    std::string doc_sec = doc.empty() ? "" : ("\n\n**Documentation:**\n" + doc);
                    return std::format("### Enum `{}.{}` (from `{}`)\n```cf\n{}\n```\nDefined at `{}:{}`{}",
                        pkg.alias, en.name, pkg.import_path, cfire::fmt::format_enum_signature(en), pkg.file_path, en.line, doc_sec);
                }
            }
            for (const auto& ifc : pkg.ast.interfaces) {
                if (ifc.name == sym.name) {
                    std::string doc = detail::extract_leading_doc_comments(pkg_lines, ifc.line);
                    std::string doc_sec = doc.empty() ? "" : ("\n\n**Documentation:**\n" + doc);
                    return std::format("### Interface `{}.{}` (from `{}`)\n```cf\n{}\n```\nDefined at `{}:{}`{}",
                        pkg.alias, ifc.name, pkg.import_path, cfire::fmt::format_interface_signature(ifc), pkg.file_path, ifc.line, doc_sec);
                }
            }
        }
        for (const auto& en : pkg.ast.enums) {
            if (sym.qualifier == pkg.alias + "." + en.name) {
                for (const auto& v : en.variants) {
                    if (v.name == sym.name) {
                        return std::format("### Enum Variant `{}.{}::{}` (from `{}`)\n```cf\n{}\n```\nDefined at `{}:{}`.",
                            pkg.alias, en.name, v.name, pkg.import_path, cfire::fmt::format_enum_signature(en), pkg.file_path, v.line);
                    }
                }
            }
        }
    }

    if (sym.qualifier == "cpp" || ws.cpp_symbols.contains(sym.name)) {
        if (auto cit = ws.cpp_symbols.find(sym.name); cit != ws.cpp_symbols.end()) {
            const auto& csym = cit->second;
            std::string params_str;
            for (std::size_t i = 0; i < csym.param_types.size(); ++i) {
                if (i > 0) params_str += ", ";
                params_str += csym.param_types[i];
            }
            std::string hdr;
            if (auto hit = ws.cpp_symbol_header.find(sym.name); hit != ws.cpp_symbol_header.end()) {
                hdr = hit->second;
            }
            return std::format("### Native C/C++ Function `cpp::{}` (`<{}>`)\n```cpp\n{} {}({})\n```\n**cfire Return Type:** `{}`\n\nIngested via the **Clang AST Header Bridge** (`clang++ -Xclang -ast-dump=json`) with automatic `cfire::c_str` boundary coercion.",
                csym.name, hdr, csym.return_type, csym.name, params_str, detail::cpp_return_to_cf(csym.return_type));
        }
    }

    // 3. If `qualifier.member` where `qualifier` is a local variable, chained field, or struct/enum:
    if (!sym.qualifier.empty()) {
        if (sym.name == "length") {
            return "### Method `.length()`\n```cf\nfn length() -> i64\n```\n**Lowered C++23:** `static_cast<std::int64_t>(.size())` (`std::int64_t`)";
        }
        if (sym.name == "data" || sym.name == "data_ptr") {
            return "### Method `." + sym.name + "()`\n```cf\nfn (s: []T | str) " + sym.name + "() -> *T\n```\n**Lowered C++23:** `({}).data()`\n\nReturns a raw pointer to the underlying contiguous element buffer (`*const c_char` for `str`, `*const T` for immutable slices) for C FFI interop.";
        }
        if (sym.name == "bytes") {
            return "### Method `.bytes()`\n```cf\nfn (s: str) bytes() -> []byte\n```\n**Lowered C++23:** `cfire::to_bytes({})`\n\nReturns an O(1) zero-copy raw byte slice view (`std::span<const std::uint8_t>`) over the string's UTF-8 bytes.";
        }
        std::string raw_recv = detail::resolve_qualifier_type(sym.qualifier, ast, ws, env, /*preserve_wrappers=*/true);
        while (!raw_recv.empty() && raw_recv.back() == ' ') raw_recv.pop_back();
        if (std::uint16_t raw_bits = cfire::frontend::builtin_recv_bits_for_type_name(raw_recv);
            (raw_bits & (cfire::frontend::BmOptional | cfire::frontend::BmFallible)) != 0) {
            if (const auto* bm = cfire::frontend::find_builtin_method(raw_bits, sym.name)) {
                return std::format("### `{}.{}` (builtin method)\n```cf\n{}\n```\n{}\n\n**Example:**\n```cf\n{}\n```",
                    raw_recv, bm->name, cfire::frontend::builtin_method_signature(*bm), bm->summary, bm->example);
            }
        }
        std::string recv_type = detail::strip_wrappers(raw_recv);
        if (recv_type == "Error") {
            if (sym.name == "code") {
                return "### `Error.code` (builtin method)\n```cf\nfn (e: Error) code() -> i32\n```\n**Lowered C++23:** `e.code()`\n\nReturns the machine-readable error code (e.g., `fs.ERR_EXISTS`, `fs.ERR_NOT_FOUND`, `fs.ERR_PERMISSION`, or `0` if unspecified).";
            }
            if (sym.name == "message") {
                return "### `Error.message` (builtin method)\n```cf\nfn (e: Error) message() -> str\n```\n**Lowered C++23:** `e.message()`\n\nReturns the human-readable diagnostic message carried by this `Error`.";
            }
        }
        // a field of a stdlib struct (`req.body`, `res.exit_code`).
        if (auto dot = recv_type.find('.'); dot != std::string::npos) {
            if (auto [m, td] = detail::find_stdlib_type_doc(recv_type.substr(0, dot), recv_type.substr(dot + 1)); td != nullptr) {
                for (const auto& f : td->fields) {
                    if (f.name == sym.name)
                        return std::format("### Field `{}.{}` (`{}`)\n```cf\n{}: {}\n```\n{}", recv_type, f.name, m->import_path, f.name, f.type, f.summary);
                }
            }
        }
        // Check stdlib handle methods (`TcpListener.accept`, `TcpConn.read_str`, `Conn.query`, `Channel.send`)
        for (const auto& mod : cfire::doc::stdlib_catalog()) {
            for (const auto& fn : mod.functions) {
                if (auto dot = fn.name.find('.'); dot != std::string::npos) {
                    std::string htype = fn.name.substr(0, dot);
                    std::string mname = fn.name.substr(dot + 1);
                    if (detail::match_stdlib_handle_type(recv_type, mod, htype) && mname == sym.name) {
                        return std::format("### `{}` (`{}`)\n```cf\n{}\n```\n**Lowered C++23:** `{}`\n\n{}\n\n**Example:**\n```cf\n{}\n```",
                            fn.name, mod.import_path, fn.cf_sig, fn.cpp_lowering, fn.summary, fn.example);
                    }
                }
            }
        }
        // methods on builtin types (`s.trim`, `xs.sort`, `x.abs`, `opt.or_error`, `res.ignore_error`) from the single table.
        if (std::uint16_t bits = cfire::frontend::builtin_recv_bits_for_type_name(recv_type); bits != 0) {
            if (const auto* bm = cfire::frontend::find_builtin_method(bits, sym.name)) {
                return std::format("### `{}.{}` (builtin method)\n```cf\n{}\n```\n{}\n\n**Example:**\n```cf\n{}\n```",
                    recv_type, bm->name, cfire::frontend::builtin_method_signature(*bm), bm->summary, bm->example);
            }
        }
        // Check user struct fields & methods on `recv_type` (both local and imported packages)
        auto check_structs = [&](const std::vector<cfire::frontend::StructDecl>& structs, const std::vector<std::string>& doc_lines, std::size_t max_count) -> std::string {
            for (std::size_t si = 0; si < max_count && si < structs.size(); ++si) {
                const auto& st = structs[si];
                if (st.name == recv_type) {
                    for (const auto& f : st.fields) {
                        if (f.name == sym.name) {
                            std::string f_doc = detail::extract_leading_doc_comments(doc_lines, f.line);
                            if (f.line >= 1 && static_cast<std::size_t>(f.line) <= doc_lines.size()) {
                                const std::string& fln = doc_lines[static_cast<std::size_t>(f.line - 1)];
                                if (auto cpos = fln.find("//"); cpos != std::string::npos) {
                                    std::string ic = fln.substr(cpos + 2);
                                    if (!ic.empty() && ic.front() == ' ') ic = ic.substr(1);
                                    if (!ic.empty()) {
                                        if (!f_doc.empty()) f_doc += "\n";
                                        f_doc += ic;
                                    }
                                }
                            }
                            std::string f_cf = cfire::fmt::format_type_ref(f.type);
                            std::string f_cpp = detail::lower_type_preview(f.type);
                            std::unordered_set<std::string> vis;
                            auto layout = detail::compute_struct_layout(st, ast, ws, vis);
                            std::string layout_info;
                            for (const auto& fl : layout.fields) {
                                if (fl.name == f.name) {
                                    layout_info = std::format("\n**Field Layout:** `Offset: +{} bytes | Size: {} bytes`", fl.offset, fl.size);
                                    break;
                                }
                            }
                            std::string tag_info = f.raw_tag.empty() ? "" : std::format("\n\n**Struct Tag:** `` `{}` ``", f.raw_tag);
                            std::string doc_sec = f_doc.empty() ? "" : ("\n\n**Documentation:**\n" + f_doc);
                            return std::format("### Field `{}.{}`\n```cf\n{}: {}\n```\n**Lowered C++23:** `{} {}{{}};`{}{}{}",
                                st.name, f.name, f.name, f_cf, f_cpp, f.name, layout_info, tag_info, doc_sec);
                        }
                    }
                }
            }
            return "";
        };
        if (std::string s = check_structs(ast.structs, lines, doc.local_struct_count); !s.empty()) return s;
        for (const auto& pkg : ws.local_packages) {
            auto pkg_lines = detail::split_lines(get_doc_text(pkg.uri));
            if (std::string s = check_structs(pkg.ast.structs, pkg_lines, pkg.ast.structs.size()); !s.empty()) return s;
        }

        for (std::size_t fi = 0; fi < doc.local_fn_count && fi < ast.functions.size(); ++fi) {
            const auto& fn = ast.functions[fi];
            if (fn.receiver && fn.receiver->type.name == recv_type && fn.name == sym.name) {
                std::string doc_str = detail::extract_leading_doc_comments(lines, fn.line);
                std::string doc_sec = doc_str.empty() ? "" : ("\n\n**Documentation:**\n" + doc_str);
                return std::format("### Method `{}.{}`\n```cf\n{}\n```\n**Lowered C++23:**\n```cpp\n{}\n```{}",
                    recv_type, fn.name, cfire::fmt::format_fn_signature(fn), detail::lower_fn_preview(fn), doc_sec);
            }
        }
        for (const auto& pkg : ws.local_packages) {
            for (const auto& fn : pkg.ast.functions) {
                if (fn.receiver && fn.receiver->type.name == recv_type && fn.name == sym.name) {
                    auto pkg_lines = detail::split_lines(get_doc_text(pkg.uri));
                    std::string doc_str = detail::extract_leading_doc_comments(pkg_lines, fn.line);
                    std::string doc_sec = doc_str.empty() ? "" : ("\n\n**Documentation:**\n" + doc_str);
                    return std::format("### Method `{}.{}`\n```cf\n{}\n```\n**Lowered C++23:**\n```cpp\n{}\n```{}",
                        recv_type, fn.name, cfire::fmt::format_fn_signature(fn), detail::lower_fn_preview(fn), doc_sec);
                }
            }
        }
        // Check enum variants (`Shape.Circle`)
        for (std::size_t ei = 0; ei < doc.local_enum_count && ei < ast.enums.size(); ++ei) {
            const auto& en = ast.enums[ei];
            if (en.name == recv_type) {
                for (const auto& v : en.variants) {
                    if (v.name == sym.name) {
                        return std::format("### Enum Variant `{}.{}`\n```cf\n{}\n```\nLowers to `{}::{}` inside `std::variant` (line {}).",
                            en.name, v.name, cfire::fmt::format_enum_signature(en), en.name, v.name, v.line);
                    }
                }
            }
        }
    }

    // 4. Check if hovering over a local variable or function parameter!
    if (sym.qualifier.empty()) {
        if (auto it = env.find(sym.name); it != env.end()) {
            const auto& b = it->second;
            std::string kind_label = b.is_param
                ? std::format("Parameter (`{}` intent)", b.intent)
                : (b.is_mut ? "Local Variable (`mut`)" : "Local Binding (`const` by default)");
            std::string extra;
            std::string unwrapped = detail::strip_wrappers(b.cf_type);
            for (const auto& st : ast.structs) {
                if (st.name == unwrapped) {
                    extra = "\n\n**Struct Fields & Properties:**\n```cf\n" + cfire::fmt::format_struct_signature(st) + "\n```";
                    break;
                }
            }
            return std::format("### {} `{}`\n```cf\n{}{}: {}\n```\n**Lowered C++23 Type:** `{}`\n\nDeclared at line {}{}",
                kind_label, b.name, b.is_mut ? "mut " : "", b.name, b.cf_type, b.cpp_type, b.decl_line, extra);
        }
    }

    // 5. Check top-level functions, structs, enums, and enum variants
    for (std::size_t fi = 0; fi < doc.local_fn_count && fi < ast.functions.size(); ++fi) {
        const auto& fn = ast.functions[fi];
        if (fn.name == sym.name) {
            std::string doc_str = detail::extract_leading_doc_comments(lines, fn.line);
            std::string cf_sig = cfire::fmt::format_fn_signature(fn);
            std::string cpp_sig = detail::lower_fn_preview(fn);
            std::string param_docs;
            if (!fn.params.empty()) {
                param_docs = "\n\n**Parameters:**\n";
                for (const auto& p : fn.params) {
                    param_docs += std::format("- `{}` (`{}` intent): `{}` $\\rightarrow$ `{}`\n",
                        p.name, p.intent, cfire::fmt::format_type_ref(p.type), detail::lower_type_preview(p.type, true, p.intent));
                }
            }
            std::string doc_sec = doc_str.empty() ? "" : ("\n\n**Documentation:**\n" + doc_str);
            return std::format("### Function `{}`\n```cf\n{}\n```\n**Lowered ISO C++23:**\n```cpp\n{}\n```{}{}",
                fn.name, cf_sig, cpp_sig, doc_sec, param_docs);
        }
    }
    for (std::size_t si = 0; si < doc.local_struct_count && si < ast.structs.size(); ++si) {
        const auto& st = ast.structs[si];
        if (st.name == sym.name) {
            std::string doc_str = detail::extract_leading_doc_comments(lines, st.line);
            std::unordered_set<std::string> vis;
            auto layout = detail::compute_struct_layout(st, ast, ws, vis);
            std::string layout_hdr = std::format("\n\n**Memory Layout (64-bit ABI):** `Size: {} bytes | Align: {} bytes`\n", layout.total_size, layout.align);
            std::string fields_table = "\n| Field | Offset | `.cf` Type | Lowered C++23 | Tags |\n|---|---|---|---|---|\n";
            for (std::size_t i = 0; i < st.fields.size(); ++i) {
                const auto& f = st.fields[i];
                int off = (i < layout.fields.size()) ? layout.fields[i].offset : 0;
                int fsize = (i < layout.fields.size()) ? layout.fields[i].size : 0;
                fields_table += std::format("| `{}` | `+{} ({}B)` | `{}` | `{}` | `{}` |\n",
                    f.name, off, fsize, cfire::fmt::format_type_ref(f.type), detail::lower_type_preview(f.type),
                    f.raw_tag.empty() ? "-" : f.raw_tag);
            }
            std::string doc_sec = doc_str.empty() ? "" : ("\n\n**Documentation:**\n" + doc_str);
            return std::format("### Struct `{}`\n```cf\n{}\n```\nLowers 1-to-1 to C++23 aggregate `struct {}` (line {}).{}{}{}",
                st.name, cfire::fmt::format_struct_signature(st), st.name, st.line, layout_hdr, doc_sec, fields_table);
        }
    }
    // Check unqualified functions/structs/enums from sibling/local packages sharing the package
    for (const auto& pkg : ws.local_packages) {
        auto pkg_lines = detail::split_lines(get_doc_text(pkg.uri));
        for (const auto& fn : pkg.ast.functions) {
            if (fn.name == sym.name) {
                std::string doc_str = detail::extract_leading_doc_comments(pkg_lines, fn.line);
                std::string doc_sec = doc_str.empty() ? "" : ("\n\n**Documentation:**\n" + doc_str);
                return std::format("### Function `{}` (from `{}`)\n```cf\n{}\n```\n**Lowered ISO C++23:**\n```cpp\n{}\n```\nDefined at `{}:{}`{}",
                    fn.name, pkg.file_path, cfire::fmt::format_fn_signature(fn), detail::lower_fn_preview(fn), pkg.file_path, fn.line, doc_sec);
            }
        }
        for (const auto& st : pkg.ast.structs) {
            if (st.name == sym.name) {
                std::string doc_str = detail::extract_leading_doc_comments(pkg_lines, st.line);
                std::string doc_sec = doc_str.empty() ? "" : ("\n\n**Documentation:**\n" + doc_str);
                return std::format("### Struct `{}` (from `{}`)\n```cf\n{}\n```\nDefined at `{}:{}`{}",
                    st.name, pkg.file_path, cfire::fmt::format_struct_signature(st), pkg.file_path, st.line, doc_sec);
            }
        }
        for (const auto& en : pkg.ast.enums) {
            if (en.name == sym.name) {
                std::string doc_str = detail::extract_leading_doc_comments(pkg_lines, en.line);
                std::string doc_sec = doc_str.empty() ? "" : ("\n\n**Documentation:**\n" + doc_str);
                return std::format("### Enum `{}` (from `{}`)\n```cf\n{}\n```\nDefined at `{}:{}`{}",
                    en.name, pkg.file_path, cfire::fmt::format_enum_signature(en), pkg.file_path, en.line, doc_sec);
            }
        }
        for (const auto& ifc : pkg.ast.interfaces) {
            if (ifc.name == sym.name) {
                std::string doc_str = detail::extract_leading_doc_comments(pkg_lines, ifc.line);
                std::string doc_sec = doc_str.empty() ? "" : ("\n\n**Documentation:**\n" + doc_str);
                return std::format("### Interface `{}` (from `{}`)\n```cf\n{}\n```\nDefined at `{}:{}`{}",
                    ifc.name, pkg.file_path, cfire::fmt::format_interface_signature(ifc), pkg.file_path, ifc.line, doc_sec);
            }
        }
    }
    for (std::size_t ii = 0; ii < doc.local_iface_count && ii < ast.interfaces.size(); ++ii) {
        const auto& ifc = ast.interfaces[ii];
        if (ifc.name == sym.name) {
            std::string doc_str = detail::extract_leading_doc_comments(lines, ifc.line);
            std::string doc_sec = doc_str.empty() ? "" : ("\n\n**Documentation:**\n" + doc_str);
            return std::format("### Interface `{}`\n```cf\n{}\n```\nCompile-time C++23 `concept {}` contract (line {}).{}",
                ifc.name, cfire::fmt::format_interface_signature(ifc), ifc.name, ifc.line, doc_sec);
        }
    }
    for (std::size_t ei = 0; ei < doc.local_enum_count && ei < ast.enums.size(); ++ei) {
        const auto& en = ast.enums[ei];
        if (en.name == sym.name) {
            std::string doc_str = detail::extract_leading_doc_comments(lines, en.line);
            std::string doc_sec = doc_str.empty() ? "" : ("\n\n**Documentation:**\n" + doc_str);
            return std::format("### Algebraic Enum `{}`\n```cf\n{}\n```\nLowers to `std::variant` with exhaustive `match` verification (line {}).{}",
                en.name, cfire::fmt::format_enum_signature(en), en.line, doc_sec);
        }
        for (const auto& v : en.variants) {
            if (v.name == sym.name) {
                return std::format("### Enum Variant `{}.{}`\n```cf\n{}\n```\nLowers to `{}::{}` inside `std::variant` (line {}).",
                    en.name, v.name, cfire::fmt::format_enum_signature(en), en.name, v.name, v.line);
            }
        }
    }

    // 6. Sub-expression type hover (operators, binary expressions, call expressions, literals)
    int target_line_1 = line + 1;
    int target_col_1 = character + 1;

    std::vector<cfire::frontend::ExprPtr> all_exprs;
    for (std::size_t fi = 0; fi < doc.local_fn_count && fi < ast.functions.size(); ++fi) {
        detail::collect_stmt_exprs(ast.functions[fi].body, all_exprs);
    }
    for (std::size_t ti = 0; ti < doc.local_test_count && ti < ast.tests.size(); ++ti) {
        detail::collect_stmt_exprs(ast.tests[ti].body, all_exprs);
    }
    for (std::size_t gi = 0; gi < doc.local_global_count && gi < ast.global_vars.size(); ++gi) {
        if (ast.global_vars[gi].value) detail::collect_all_exprs(ast.global_vars[gi].value, all_exprs);
    }

    cfire::frontend::ExprPtr best_expr = nullptr;
    int best_span = 999999;

    for (const auto& expr : all_exprs) {
        if (!expr || expr->line != target_line_1) continue;
        std::string text_rep = detail::expr_to_string(expr);
        int est_len = static_cast<int>(text_rep.size());
        if (est_len <= 0) est_len = 1;
        int col_start = expr->col;
        if (const auto* bin = std::get_if<cfire::frontend::BinaryExpr>(&expr->node)) {
            if (bin->left) col_start = std::min(col_start, bin->left->col);
        }
        int col_end = col_start + est_len - 1;
        if (target_col_1 >= col_start && target_col_1 <= col_end) {
            if (est_len < best_span) {
                best_span = est_len;
                best_expr = expr;
            }
        }
    }

    if (best_expr) {
        std::string exp_str = detail::expr_to_string(best_expr);
        std::string cf_type = detail::infer_expr_cf_type(best_expr, ast, ws, env, sema_types);
        if (!exp_str.empty() && cf_type != "auto") {
            std::string cpp_type = detail::sema_type_id_to_cpp_preview(best_expr->resolved_type_id, sema_types);
            if (cpp_type.empty()) cpp_type = detail::cf_type_string_to_cpp(cf_type);
            return std::format("### Expression `{}`\n```cf\n{}: {}\n```\n**Lowered ISO C++23:** `{}`",
                exp_str, exp_str, cf_type, cpp_type);
        }
    }

    // 7. Diagnostic hover: if a diagnostic exists on `line`, explain the diagnostic rule from `diagnostics_catalog()`
    {
        std::vector<detail::DiagnosticEntry> diags;
        {
            std::lock_guard<std::mutex> lock(diag_store_mutex_);
            if (auto it = last_diagnostics_.find(uri); it != last_diagnostics_.end()) {
                diags = it->second;
            }
        }
        for (const auto& d : diags) {
            if (d.line == line) {
                for (const auto& doc : cfire::doc::diagnostics_catalog()) {
                    if (doc.code == d.code) {
                        return std::format(
                            "### Diagnostic `{}` — {}\n{}\n\n**Rejected Example:**\n```cf\n{}\n```\n**Accepted Fix:**\n```cf\n{}\n```",
                            doc.code, doc.title, doc.rule, doc.bad_example, doc.good_example);
                    }
                }
            }
        }
    }

    return "";
}

CFIRE_LSP_FEAT_INLINE auto Server::compute_signature_help(const std::string& uri, int line, int character) -> std::string {
    std::string text = get_doc_text(uri);
    auto lines = detail::split_lines(text);
    int u8_char = (line >= 0 && static_cast<std::size_t>(line) < lines.size())
        ? detail::utf16_col_to_utf8_col(lines[static_cast<std::size_t>(line)], character)
        : character;
    auto ctx_opt = detail::find_call_context(lines, line, u8_char);
    if (!ctx_opt) return "null";
    const auto& ctx = *ctx_opt;

    auto format_sig_resp = [&](std::string_view label, std::string_view doc_str, const std::vector<std::string>& param_labels) -> std::string {
        std::string params_json = "[";
        for (std::size_t i = 0; i < param_labels.size(); ++i) {
            if (i > 0) params_json += ",";
            params_json += std::format(R"({{"label":"{}"}})", detail::json_escape(param_labels[i]));
        }
        params_json += "]";
        int active_p = param_labels.empty() ? 0 : std::clamp(ctx.active_param, 0, static_cast<int>(param_labels.size()) - 1);
        return std::format(
            R"({{"signatures":[{{"label":"{}","documentation":{{"kind":"markdown","value":"{}"}},"parameters":{}}}],"activeSignature":0,"activeParameter":{}}})",
            detail::json_escape(label), detail::json_escape(doc_str), params_json, active_p);
    };

    auto extract_params_from_sig = [](std::string_view sig) -> std::vector<std::string> {
        std::vector<std::string> plabels;
        std::string_view s = sig;
        while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
        if (s.starts_with("fn ")) {
            s.remove_prefix(3);
            while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
        }
        if (!s.empty() && s.front() == '(') {
            int depth = 1;
            s.remove_prefix(1);
            while (!s.empty() && depth > 0) {
                if (s.front() == '(') ++depth;
                else if (s.front() == ')') --depth;
                s.remove_prefix(1);
            }
        }
        auto lp = s.find('(');
        if (lp == std::string_view::npos) return plabels;
        std::size_t rp = lp + 1;
        int depth = 1;
        while (rp < s.size() && depth > 0) {
            if (s[rp] == '(') ++depth;
            else if (s[rp] == ')') --depth;
            if (depth > 0) ++rp;
        }
        if (rp > lp + 1) {
            std::string_view plist = s.substr(lp + 1, rp - lp - 1);
            std::size_t pstart = 0;
            int pd = 0;
            for (std::size_t i = 0; i < plist.size(); ++i) {
                char c = plist[i];
                if (c == '(' || c == '[') ++pd;
                else if (c == ')' || c == ']') --pd;
                else if (c == ',' && pd == 0) {
                    std::string item = cfire::fmt::detail::trim_ws(plist.substr(pstart, i - pstart));
                    if (!item.empty()) plabels.push_back(std::move(item));
                    pstart = i + 1;
                }
            }
            if (pstart < plist.size()) {
                std::string tail = cfire::fmt::detail::trim_ws(plist.substr(pstart));
                if (!tail.empty()) plabels.push_back(std::move(tail));
            }
        }
        return plabels;
    };

    auto [ast_res, ws] = get_or_parse_ast(uri, text, line, u8_char);

    // 1. Check `core:*` / `ext:*` stdlib catalog (supports custom import aliases)
    if (!ctx.qualifier.empty()) {
        if (const auto* mod = detail::resolve_stdlib_module_by_alias(ctx.qualifier, ast_res ? &(*ast_res) : nullptr)) {
            for (const auto& fn : mod->functions) {
                if (fn.name == ctx.callee && fn.cf_sig.starts_with("fn ")) {
                    return format_sig_resp(
                        fn.cf_sig,
                        std::format("{} (C++23: `{}`)", fn.summary, fn.cpp_lowering),
                        extract_params_from_sig(fn.cf_sig));
                }
            }
        }
    }

    // 2. Check user functions, methods, imported `.cf` packages, builtin methods, stdlib handles, and `cpp::` functions
    if (ast_res) {
        auto env = detail::build_scope_bindings(*ast_res, ws, lines, line);

        auto format_fn_decl = [&](const cfire::frontend::FnDecl& fn) -> std::string {
            std::vector<std::string> plabels;
            for (const auto& p : fn.params) {
                std::string pl = (p.intent != "in" && !p.intent.empty()) ? (p.intent + " ") : "";
                pl += std::format("{}: {}", p.name, cfire::fmt::format_type_ref(p.type));
                plabels.push_back(std::move(pl));
            }
            return format_sig_resp(
                cfire::fmt::format_fn_signature(fn),
                std::format("Lowered C++23: `{}`", detail::lower_fn_preview(fn)),
                plabels);
        };

        if (ctx.qualifier.empty()) {
            for (const auto& fn : ast_res->functions) {
                if (!fn.receiver && fn.name == ctx.callee) return format_fn_decl(fn);
            }
            for (const auto& pkg : ws.local_packages) {
                if (pkg.ast.package_name == ast_res->package_name && !ast_res->package_name.empty()) {
                    for (const auto& fn : pkg.ast.functions) {
                        if (!fn.receiver && fn.name == ctx.callee) return format_fn_decl(fn);
                    }
                }
            }
        }
        for (const auto& pkg : ws.local_packages) {
            if (ctx.qualifier == pkg.alias) {
                for (const auto& fn : pkg.ast.functions) {
                    if (!fn.receiver && fn.name == ctx.callee) return format_fn_decl(fn);
                }
            }
        }
        if (ctx.qualifier == "cpp" || ws.cpp_symbols.contains(ctx.callee)) {
            if (auto cit = ws.cpp_symbols.find(ctx.callee); cit != ws.cpp_symbols.end()) {
                const auto& csym = cit->second;
                std::string params_str;
                for (std::size_t i = 0; i < csym.param_types.size(); ++i) {
                    if (i > 0) params_str += ", ";
                    params_str += csym.param_types[i];
                }
                std::string sig = std::format("cpp::{}({}) -> {}", csym.name, params_str, detail::cpp_return_to_cf(csym.return_type));
                return format_sig_resp(sig, std::format("C/C++ Header `<{}>`", ws.cpp_symbol_header[csym.name]), csym.param_types);
            }
        }
        if (!ctx.qualifier.empty()) {
            std::string raw_recv = detail::resolve_qualifier_type(ctx.qualifier, *ast_res, ws, env, /*preserve_wrappers=*/true);
            while (!raw_recv.empty() && raw_recv.back() == ' ') raw_recv.pop_back();
            if (std::uint16_t raw_bits = cfire::frontend::builtin_recv_bits_for_type_name(raw_recv);
                (raw_bits & (cfire::frontend::BmOptional | cfire::frontend::BmFallible)) != 0) {
                if (const auto* bm = cfire::frontend::find_builtin_method(raw_bits, ctx.callee)) {
                    std::string sig = cfire::frontend::builtin_method_signature(*bm);
                    return format_sig_resp(sig, bm->summary, extract_params_from_sig(sig));
                }
            }
            std::string recv_type = detail::strip_wrappers(raw_recv);
            std::string base_recv = recv_type;
            if (auto br = base_recv.find('['); br != std::string::npos) base_recv.erase(br);

            // Builtin methods (`s.split`, `xs.insert`, `x.clamp`, `m.insert`)
            if (std::uint16_t bits = cfire::frontend::builtin_recv_bits_for_type_name(recv_type); bits != 0) {
                if (const auto* bm = cfire::frontend::find_builtin_method(bits, ctx.callee)) {
                    std::string sig = cfire::frontend::builtin_method_signature(*bm);
                    return format_sig_resp(sig, bm->summary, extract_params_from_sig(sig));
                }
            }
            if (ctx.callee == "parse" &&
                (recv_type == "bool" ||
                 (cfire::frontend::builtin_recv_bits_for_type_name(recv_type) & cfire::frontend::BmNum) != 0)) {
                std::string sig = std::format("fn {}.parse(s: str) -> {}!", recv_type, recv_type);
                return format_sig_resp(sig, "Parses a string literal into this type, returning an `Error` if invalid.", {"s: str"});
            }
            if (recv_type == "Error") {
                if (ctx.callee == "code") return format_sig_resp("fn (e: Error) code() -> i32", "Machine-readable error code.", {});
                if (ctx.callee == "message") return format_sig_resp("fn (e: Error) message() -> str", "Human-readable error message.", {});
            }
            // User receiver methods
            for (const auto& fn : ast_res->functions) {
                if (fn.receiver && fn.receiver->type.name == base_recv && fn.name == ctx.callee) {
                    return format_fn_decl(fn);
                }
            }
            for (const auto& pkg : ws.local_packages) {
                for (const auto& fn : pkg.ast.functions) {
                    if (fn.receiver && fn.receiver->type.name == base_recv && fn.name == ctx.callee) {
                        return format_fn_decl(fn);
                    }
                }
            }
            // Stdlib handle & static type methods
            for (const auto& mod : cfire::doc::stdlib_catalog()) {
                for (const auto& fn : mod.functions) {
                    if (auto dot = fn.name.find('.'); dot != std::string::npos) {
                        std::string htype = fn.name.substr(0, dot);
                        std::string mname = fn.name.substr(dot + 1);
                        if (detail::match_stdlib_handle_type(recv_type, mod, htype) && mname == ctx.callee) {
                            return format_sig_resp(fn.cf_sig, fn.summary, extract_params_from_sig(fn.cf_sig));
                        }
                    }
                }
            }
        }
    }
    return "null";
}

#undef CFIRE_LSP_FEAT_INLINE

} // namespace cfire::lsp
