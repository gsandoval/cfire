#pragma once
// tests/unit/test_stdlib_docs_and_hover.hpp —: every stdlib type is real, documented in cfire terms, and shown by hover.

#include "../test_harness.hpp"
#include "../process_run.hpp"

namespace cfire_test_stdlib_hover {
inline auto frame(std::string_view body) -> std::string { return std::format("Content-Length: {}\r\n\r\n{}", body.size(), body); }

// The hover markdown the server returns for `line:character` (0-based) in `src`, or "" for none.
inline auto hover_at(const std::filesystem::path& dir, std::string_view src, int line, int character) -> std::string {
    const auto file = dir / "main.cf";
    { std::ofstream(file) << src; }
    const std::string uri = cfire::lsp::detail::path_to_uri(file);
    std::stringstream in, out;
    in << frame(std::format(R"({{"jsonrpc":"2.0","id":1,"method":"initialize","params":{{"rootUri":"{}","capabilities":{{}}}}}})",
                            cfire::lsp::detail::json_escape(cfire::lsp::detail::path_to_uri(dir))));
    in << frame(std::format(R"({{"jsonrpc":"2.0","method":"textDocument/didOpen","params":{{"textDocument":{{"uri":"{}","languageId":"cfire","version":1,"text":"{}"}}}}}})",
                            cfire::lsp::detail::json_escape(uri), cfire::lsp::detail::json_escape(src)));
    in << frame(std::format(R"({{"jsonrpc":"2.0","id":2,"method":"textDocument/hover","params":{{"textDocument":{{"uri":"{}"}},"position":{{"line":{},"character":{}}}}}}})",
                            cfire::lsp::detail::json_escape(uri), line, character));
    in << frame(R"({"jsonrpc":"2.0","id":3,"method":"shutdown","params":null})");
    in << frame(R"({"jsonrpc":"2.0","method":"exit","params":null})");
    cfire::lsp::Server srv(10);
    srv.handle_stream(in, out);
    const std::string resp = out.str();
    const auto at = resp.find(R"("id":2)");
    if (at == std::string::npos) return "";
    const auto value = resp.find(R"("value":")", at);
    if (value == std::string::npos) return "";
    const auto end = resp.find(R"("}})", value);
    return cfire::lsp::detail::json_unescape(std::string_view(resp).substr(value + 9, end == std::string::npos ? std::string::npos : end - value - 9));
}
} // namespace cfire_test_stdlib_hover

void test_stdlib_type_docs_and_hover(const std::filesystem::path& rt_dir) {
    std::println("--- Running stdlib type surface (catalog docs, hover, every type usable) ---");
    (void)rt_dir;

    // 1. The catalog passes the doc audit `cfire doc --check` applies: every type and function documented in cfire terms.
    for (const auto& problem : cfire::doc::catalog_doc_problems()) require(false, "catalog: " + problem);

    // 2. Every listed type works as a parameter type (it used to reach clang for half of them). `build.*` types exist
    //    only in build.cf and must say so instead.
    struct Probe {
        std::string import_path, spelled;
        bool manifest = false;
    };
    std::vector<Probe> probes;
    for (const auto& mod : cfire::doc::stdlib_catalog()) {
        for (const auto& td : mod.type_docs) {
            std::string spelled = std::format("{}.{}", mod.ns_alias, td.bare_name());
            const auto br = td.name.find('[');
            if (br != std::string::npos) {
                const auto params = std::count(td.name.begin() + static_cast<std::ptrdiff_t>(br), td.name.end(), ',') + 1;
                spelled += params == 1 ? "[i32]" : "[str, i32]";
            }
            probes.push_back({mod.import_path, spelled, td.kind == "manifest"});
        }
    }
    require(probes.size() > 60, std::format("expected the full stdlib type list, got {}", probes.size()));
    ScopedTempDir dir("cfire_stdlib_types");
    const std::string cfire = std::filesystem::absolute(cfire_exe()).string();
    std::vector<std::string> failures(probes.size());
    parallel_for_each_index(probes.size(), default_jobs(), [&](std::size_t i) {
        const auto& p = probes[i];
        auto sub = dir.subpath(std::format("t{}", i));
        (void)cfire::fs::write_text(sub / "main.cf", std::format("package main\nimport \"{}\"\nfn take(x: {}) {{\n}}\nfn main() {{\n}}\n", p.import_path, p.spelled));
        std::vector<std::string> argv{cfire, "check", "--verify-cpp"};
        if (p.import_path == "ext:net/ssh" || p.import_path == "ext:crypto/sodium") {
            argv.push_back("-DCFIRE_TEST_MODE=1");
        }
        argv.push_back("main.cf");
        auto r = run_process(argv, sub, 300);
        const std::string all = r.out + r.err;
        if (p.manifest) {
            if (r.exit_code == 0 || !all.contains("cfire/UNKNOWN-STDLIB-TYPE") || !all.contains("build.cf")) {
                auto vargv = argv;
                vargv.push_back("--verbose");
                auto vr = run_process(vargv, sub, 300);
                failures[i] = std::format("{} outside build.cf must be cfire/UNKNOWN-STDLIB-TYPE, got:\n{}", p.spelled, vr.out + vr.err);
            }
        } else if (r.exit_code != 0) {
            auto vargv = argv;
            vargv.push_back("--verbose");
            auto vr = run_process(vargv, sub, 300);
            failures[i] = std::format("`fn take(x: {})` does not check:\n{}", p.spelled, vr.out + vr.err);
        }
    });
    for (const auto& f : failures) {
        if (!f.empty()) require(false, "" + f);
    }

    // 3. Hover shows the type, a field, an associated function and an enum variant in cfire terms.
    {
        ScopedTempDir hdir("cfire_stdlib_hover");
        const std::string src =
            "package main\nimport \"core:net/http\"\nimport \"core:log\"\n"
            "fn handle(req: http.Request) -> http.Response {\n"
            "    log.set_level(log.Level::Debug)\n"
            "    return http.Response.json(200, req.body)\n"
            "}\nfn main() {\n}\n";
        using cfire_test_stdlib_hover::hover_at;
        auto type_h = hover_at(hdir.path, src, 3, 22);
        require(type_h.contains("Struct `http.Request`") && type_h.contains("`body: str`") && type_h.contains("`headers: collections.Map[str, str]`"),
                "hover on http.Request lists its fields in cfire terms, got: " + type_h);
        auto field_h = hover_at(hdir.path, src, 5, 41);
        require(field_h.contains("Field `http.Request.body`") && field_h.contains("body: str"), "hover on req.body, got: " + field_h);
        auto assoc_h = hover_at(hdir.path, src, 5, 27);
        require(assoc_h.contains("http.Response.json") && assoc_h.contains("-> Response"), "hover on http.Response.json, got: " + assoc_h);
        auto variant_h = hover_at(hdir.path, src, 4, 29);
        require(variant_h.contains("Enum Variant `log.Level::Debug`"), "hover on log.Level::Debug, got: " + variant_h);
        for (const auto& h : {type_h, field_h, assoc_h, variant_h}) {
            require(!h.contains("std::") && !h.contains("Router&"), "hover never shows C++ types, got: " + h);
        }
    }

    // 4. Sema knows stdlib struct fields (no cfire/UNKNOWN-TYPE for `b := req.body`).
    require_sema_ok("package main\nimport \"core:net/http\"\nfn f(req: http.Request) -> str {\n    b := req.body\n    return b\n}\nfn main() {\n}\n");

    // 5. Builtin doc catalog includes str.join (`where T: Formattable`) and `fs.with_ext`, and hover documents `to_string() -> str` + capabilities.
    {
        const auto bdoc = cfire::doc::builtin_types_doc();
        auto has_fn = [&](std::string_view name, std::string_view sig_frag) {
            for (const auto& f : bdoc.functions) {
                if (f.name == name && f.cf_sig.contains(sig_frag)) return true;
            }
            return false;
        };
        require(has_fn("str.join", "where T: Formattable"), "builtin catalog must document str.join with Formattable constraint");
        require(has_fn("[]T.sort", "where T: Ordered"), "builtin catalog must annotate []T.sort with where T: Ordered");
        require(has_fn("[]T.contains", "where T: Equatable"), "builtin catalog must annotate []T.contains with where T: Equatable");
        require(has_fn("[]T.sum", "where T: Numeric"), "builtin catalog must annotate []T.sum with where T: Numeric");

        ScopedTempDir hdir2("cfire_hover_fmt");
        const std::string src2 =
            "package main\nimport \"core:fs\"\n"
            "type Tag struct { name: str }\n"
            "fn (t: Tag) to_string() -> str { return t.name }\n"
            "type Ev enum { Empty, Data(i64) }\n"
            "fn main() {\n"
            "    s := str.join([Tag{name: \"x\"}], \",\")\n"
            "    out := fs.with_ext(\"a.cf\", \".o\")\n"
            "    println(\"{} {}\", s, format(\"{}\", out))\n"
            "}\n";
        using cfire_test_stdlib_hover::hover_at;
        auto h_join = hover_at(hdir2.path, src2, 6, 14);
        require(h_join.contains("str.join") && h_join.contains("Formattable") && h_join.contains("to_string() -> str"),
            "hover on str.join must explain Formattable & to_string(), got: " + h_join);
        auto h_println = hover_at(hdir2.path, src2, 8, 6);
        require(h_println.contains("Formattable") && h_println.contains("to_string() -> str"),
            "hover on println must explain Formattable & to_string(), got: " + h_println);
        auto h_format = hover_at(hdir2.path, src2, 8, 28);
        require(h_format.contains("Formattable") && h_format.contains("to_string() -> str"),
            "hover on format must explain Formattable & to_string(), got: " + h_format);
        auto h_struct = hover_at(hdir2.path, src2, 2, 6);
        require(h_struct.contains("Derived Capabilities") && h_struct.contains("custom `to_string() -> str`"),
            "struct hover must surface Derived Capabilities & custom to_string(), got: " + h_struct);
        auto h_enum = hover_at(hdir2.path, src2, 4, 6);
        require(h_enum.contains("Derived Capabilities") && h_enum.contains("Formattable"),
            "enum hover must surface Derived Capabilities, got: " + h_enum);
    }
}
