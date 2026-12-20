#pragma once
// tests/unit/test_single_pass_check_and_lsp.hpp — Tests for single-pass in-memory check, pure-.cf short-circuit, and stdin Clang gating

#include "../test_harness.hpp"
#include "../../src/build/cache_paths.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#if __has_include(<print>)
#include <print>
#endif
#include <sstream>
#include <string>
#include <vector>

namespace test_single_pass_detail {

struct ScopedEnvVar {
    std::string key;
    bool had_old = false;
    std::string old_val;

    ScopedEnvVar(std::string k, const std::string& val) : key(std::move(k)) {
        if (const char* cur = std::getenv(key.c_str())) {
            had_old = true;
            old_val = cur;
        }
        cfire::build::set_process_env(key.c_str(), val);
    }

    ~ScopedEnvVar() {
        if (had_old) {
            cfire::build::set_process_env(key.c_str(), old_val);
        } else {
            cfire::build::unset_process_env(key.c_str());
        }
    }
};

inline auto lsp_frame(std::string_view body) -> std::string {
    return std::format("Content-Length: {}\r\n\r\n{}", body.size(), body);
}

inline auto is_sanitizer_build() -> bool {
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
    return true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
    return true;
#else
    return false;
#endif
#else
    return false;
#endif
}

} // namespace test_single_pass_detail

void test_single_pass_in_memory_check(const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_single_pass_in_memory_check");

    // 1. needs_cpp_syntax_check classification (pure .cf and import c vs import cpp; inline cpp {} removed)
    {
        auto pure_ast = cfire::frontend::parse_source("pure.cf",
            "package main\n"
            "import \"core:fs\"\n"
            "fn main() {\n"
            "    nums := [1, 2, 3]\n"
            "    println(\"{}\", nums.length())\n"
            "}\n");
        require(pure_ast.has_value(), "parse pure .cf");
        require(!cfire::analysis::needs_cpp_syntax_check(*pure_ast),
            "pure .cf must NOT require C++ syntax check");

        auto imp_c_ast = cfire::frontend::parse_source("c_imp.cf",
            "package main\n"
            "import c \"math.h\"\n"
            "fn main() {}\n");
        require(imp_c_ast.has_value(), "parse import c");
        require(!cfire::analysis::needs_cpp_syntax_check(*imp_c_ast),
            "import c must NOT require C++ syntax check");

        auto imp_cpp_ast = cfire::frontend::parse_source("cimp.cf",
            "package main\n"
            "import cpp \"math.h\"\n"
            "fn main() {}\n");
        require(imp_cpp_ast.has_value(), "parse import cpp");
        require(cfire::analysis::needs_cpp_syntax_check(*imp_cpp_ast),
            "import cpp must require C++ syntax check");

        auto removed_cpp_ast = cfire::frontend::parse_source("nested.cf",
            "package main\n"
            "fn run_cb(cb: fn()) { cb() }\n"
            "fn main() {\n"
            "    if true {\n"
            "        run_cb(|| {\n"
            "            cpp { int v = 42; (void)v; }\n"
            "        })\n"
            "    }\n"
            "}\n");
        require(!removed_cpp_ast.has_value() &&
                removed_cpp_ast.error().contains("inline 'cpp { ... }' blocks have been removed"),
            "inline cpp {} inside if/closure must be rejected with migration diagnostic");
    }

    // 2. Stale-disk vs in-memory content & multi-file source_overlays regression
    {
        ScopedTempDir dir("cfire_single_pass_mem");
        auto trace_file = dir.path / "clang_trace.log";
        test_single_pass_detail::ScopedEnvVar trace_env("CFIRE_TRACE_CLANG_CHECK", trace_file.string());

        auto main_cf = dir.path / "main.cf";
        auto pkg_dir = dir.path / "pkg" / "mathutil";
        std::error_code ec;
        std::filesystem::create_directories(pkg_dir, ec);
        auto mod_cf = pkg_dir / "mathutil.cf";

        // 2a. Disk has broken import cpp header, in-memory buffer is valid pure .cf -> 0 diagnostics, 0 Clang spawns
        require(cfire::fs::write_text(main_cf,
            "package main\nimport cpp \"missing_disk_hdr.h\"\nfn main() {}\n").has_value(),
            "write broken disk file");
        cfire::analysis::CheckOptions opts;
        opts.runtime_dir = rt_dir;
        auto d_valid_mem = cfire::analysis::check_source(
            main_cf.string(),
            "package main\nfn main() {\n    x := 10 + 20\n    println(\"{}\", x)\n}\n",
            opts);
        require(d_valid_mem.empty(),
            std::format("valid in-memory buffer must ignore broken disk file, got {} diag(s)", d_valid_mem.size()));
        require(!std::filesystem::exists(trace_file, ec),
            "pure .cf in-memory check must spawn 0 Clang processes even when disk has import cpp");
        require(!std::filesystem::exists(dir.path / ".cfire", ec),
            "check_source must not create <proj>/.cfire");

        // 2b. Disk is valid pure .cf, in-memory buffer has missing import cpp header -> cfire/TYPE-ERROR on main.cf (never <stdin>)
        require(cfire::fs::write_text(main_cf,
            "package main\nfn main() {\n    println(\"ok\")\n}\n").has_value(),
            "write clean disk file");
        std::filesystem::remove(trace_file, ec);
        auto d_bad_mem = cfire::analysis::check_source(
            main_cf.string(),
            "package main\nimport cpp \"missing_in_memory_hdr.hpp\"\nfn main() {}\n",
            opts);
        bool saw_type_err = false;
        bool saw_stdin_leak = false;
        for (const auto& d : d_bad_mem) {
            if (d.code == "cfire/TYPE-ERROR") saw_type_err = true;
            if (d.file.contains("<stdin>") || d.file.contains("_check.cpp")) saw_stdin_leak = true;
        }
        require(saw_type_err, "broken in-memory import cpp must report cfire/TYPE-ERROR even when disk is valid");
        require(!saw_stdin_leak, "stdin Clang diagnostics must never leak <stdin> filename");
        require(!std::filesystem::exists(dir.path / ".cfire", ec),
            "stdin Clang check must create 0 <proj>/.cfire artifacts");

        // 2c. Multi-file source_overlays: disk sibling takes str, in-memory sibling overlay takes i64 -> clean check
        require(cfire::fs::write_text(mod_cf,
            "package mathutil\npub fn double_it(s: str) -> str { return s }\n").has_value(),
            "write stale disk sibling");
        const std::string caller_src =
            "package main\nimport \"./pkg/mathutil\"\nfn main() {\n    v := mathutil.double_it(21)\n    println(\"{}\", v)\n}\n";
        require(cfire::fs::write_text(main_cf, caller_src).has_value(),
            "write caller main.cf");
        cfire::analysis::CheckOptions ov_opts;
        ov_opts.runtime_dir = rt_dir;
        ov_opts.source_overlays[mod_cf.string()] =
            "package mathutil\npub fn double_it(n: i64) -> i64 { return n * 2 }\n";
        auto d_ov = cfire::analysis::check_source(main_cf.string(), caller_src, ov_opts);
        require(d_ov.empty(),
            std::format("in-memory source_overlays must override stale disk sibling, got {} diag(s)", d_ov.size()));
    }

    // 3. Pure-.cf short-circuit, zero subprocess / zero .cfire/gen, and warm latency <= 30ms
    {
        ScopedTempDir dir("cfire_single_pass_perf");
        auto trace_file = dir.path / "clang_trace.log";
        test_single_pass_detail::ScopedEnvVar trace_env("CFIRE_TRACE_CLANG_CHECK", trace_file.string());

        auto main_cf = dir.path / "main.cf";
        const std::string src =
            "package main\n"
            "type Point struct { x: i64, y: i64 }\n"
            "fn sum_points(xs: []Point) -> i64 {\n"
            "    mut acc: i64 = 0\n"
            "    for p in xs {\n"
            "        acc += p.x + p.y\n"
            "    }\n"
            "    return acc\n"
            "}\n"
            "fn main() {\n"
            "    pts := [Point{x: 1, y: 2}, Point{x: 3, y: 4}]\n"
            "    println(\"{}\", sum_points(pts))\n"
            "}\n";
        require(cfire::fs::write_text(main_cf, src).has_value(), "write pure perf file");

        auto cli_res = run_cfire(std::format("check \"{}\"", main_cf.string()));
        cli_res.assert_ok("CLI cfire check on pure .cf exits 0");
        std::error_code ec;
        require(!std::filesystem::exists(trace_file, ec),
            "CLI cfire check on pure .cf must spawn 0 Clang processes");
        require(!std::filesystem::exists(dir.path / ".cfire", ec),
            "CLI cfire check must not create <proj>/.cfire");

        cfire::analysis::CheckOptions opts;
        opts.runtime_dir = rt_dir;
        // Warm call (caches toolchain layout lookup, etc.)
        auto warm = cfire::analysis::check_source(main_cf.string(), src, opts);
        require(warm.empty(), "warm pure check clean");

        std::vector<double> ms_runs;
        for (int i = 0; i < 5; ++i) {
            auto t0 = std::chrono::steady_clock::now();
            auto d = cfire::analysis::check_source(main_cf.string(), src, opts);
            auto t1 = std::chrono::steady_clock::now();
            require(d.empty(), "timed pure check clean");
            ms_runs.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
        }
        std::sort(ms_runs.begin(), ms_runs.end());
        double median_ms = ms_runs[2];
#if defined(_WIN32)
        double budget_ms = test_single_pass_detail::is_sanitizer_build() ? 150.0 : 120.0;
#else
        double budget_ms = test_single_pass_detail::is_sanitizer_build() ? 150.0 : 30.0;
#endif
        require(median_ms <= budget_ms,
            std::format("warm pure-.cf check_source median {:.2f}ms exceeded {:.1f}ms", median_ms, budget_ms));

        // 4. --verify-cpp / --full forces Clang verification on pure .cf over stdin with 0 .cfire/gen files
        std::filesystem::remove(trace_file, ec);
        auto full_cli = run_cfire(std::format("check --verify-cpp \"{}\"", main_cf.string()));
        full_cli.assert_ok("CLI cfire check --verify-cpp exits 0 on valid pure .cf");
        auto tr_txt = cfire::fs::read_text(trace_file).value_or("");
        require(!tr_txt.empty(), "--verify-cpp must invoke Clang syntax verify");
        require(!std::filesystem::exists(dir.path / ".cfire", ec),
            "--verify-cpp must still create 0 <proj>/.cfire files");

        std::filesystem::remove(trace_file, ec);
        auto alias_cli = run_cfire(std::format("check --full \"{}\"", main_cf.string()));
        alias_cli.assert_ok("CLI cfire check --full exits 0");
        require(!cfire::fs::read_text(trace_file).value_or("").empty(),
            "--full alias must invoke Clang syntax verify");
    }

    // 4b. Automatic stdin Clang check on missing import cpp header + broken cpp {} without --verify-cpp
    {
        ScopedTempDir dir("cfire_single_pass_cpp_auto");
        auto trace_file = dir.path / "clang_trace.log";
        test_single_pass_detail::ScopedEnvVar trace_env("CFIRE_TRACE_CLANG_CHECK", trace_file.string());

        auto missing_hdr_cf = dir.path / "missing_hdr.cf";
        require(cfire::fs::write_text(missing_hdr_cf,
            "package main\n"
            "import cpp \"missing_nonexistent_header.h\"\n"
            "fn main() {}\n").has_value(),
            "write missing import cpp test file");

        auto r = run_cfire(std::format("check --json \"{}\"", missing_hdr_cf.string()));
        r.assert_fail("cfire check on missing import cpp header must fail automatically");
        require(r.output.contains("cfire/TYPE-ERROR"),
            std::format("expected cfire/TYPE-ERROR on missing header, got: {}", r.output));
        require(!r.output.contains("<stdin>"),
            std::format("JSON diagnostics must normalize <stdin> to file path, got: {}", r.output));
        require(!cfire::fs::read_text(trace_file).value_or("").empty(),
            "import cpp must automatically trigger Clang syntax check");
        std::error_code ec;
        require(!std::filesystem::exists(dir.path / ".cfire", ec),
            "automatic import cpp check must not create <proj>/.cfire");
    }

    // 5. LSP didChange (in-memory Sema only, < 50ms, 0 Clang spawns) vs didSave (stdin Clang enabled)
    {
        ScopedTempDir ws("cfire_single_pass_lsp");
        std::error_code ec;
        std::filesystem::create_directory(ws.path / ".git", ec);
        auto trace_file = ws.path / "clang_trace.log";
        test_single_pass_detail::ScopedEnvVar trace_env("CFIRE_TRACE_CLANG_CHECK", trace_file.string());

        auto main_cf = ws.path / "main.cf";
        const std::string init_src = "package main\nfn main() {}\n";
        require(cfire::fs::write_text(main_cf, init_src).has_value(), "write LSP main.cf");
        std::string uri = cfire::lsp::detail::path_to_uri(main_cf);
        std::string ws_uri = cfire::lsp::detail::path_to_uri(ws.path);

        // Warm once outside timed didChange so toolchain layout discovery is warm
        {
            cfire::analysis::CheckOptions warm_opts;
            warm_opts.runtime_dir = rt_dir;
            (void)cfire::analysis::check_source(main_cf.string(), init_src, warm_opts);
        }
        std::filesystem::remove(trace_file, ec);

        // 5a. didChange with sema error -> reports sema error quickly, 0 Clang spawns
        {
            const std::string changed_src =
                "package main\n"
                "fn main() {\n"
                "    missing_in_memory_fn()\n"
                "}\n";
            std::stringstream in, out;
            in << test_single_pass_detail::lsp_frame(std::format(
                R"({{"jsonrpc":"2.0","id":1,"method":"initialize","params":{{"rootUri":"{}","capabilities":{{}}}}}})",
                cfire::lsp::detail::json_escape(ws_uri)));
            in << test_single_pass_detail::lsp_frame(std::format(
                R"({{"jsonrpc":"2.0","method":"textDocument/didOpen","params":{{"textDocument":{{"uri":"{}","languageId":"cfire","version":1,"text":"{}"}}}}}})",
                cfire::lsp::detail::json_escape(uri), cfire::lsp::detail::json_escape(init_src)));
            in << test_single_pass_detail::lsp_frame(std::format(
                R"({{"jsonrpc":"2.0","method":"textDocument/didChange","params":{{"textDocument":{{"uri":"{}","version":2}},"contentChanges":[{{"text":"{}"}}]}}}})",
                cfire::lsp::detail::json_escape(uri), cfire::lsp::detail::json_escape(changed_src)));
            in << test_single_pass_detail::lsp_frame(R"({"jsonrpc":"2.0","id":2,"method":"shutdown","params":null})");
            in << test_single_pass_detail::lsp_frame(R"({"jsonrpc":"2.0","method":"exit","params":null})");

            cfire::lsp::Server srv(15);
            auto t0 = std::chrono::steady_clock::now();
            srv.handle_stream(in, out);
            auto t1 = std::chrono::steady_clock::now();
            double elapsed_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();

            std::string resp = out.str();
            require(resp.contains("textDocument/publishDiagnostics") && resp.contains("missing_in_memory_fn"),
                std::format("LSP didChange must publish Sema diagnostics, got: {}", resp));
            require(!std::filesystem::exists(trace_file, ec),
                "LSP didChange must spawn 0 Clang processes");
#if defined(_WIN32)
            double lsp_budget = test_single_pass_detail::is_sanitizer_build() ? 200.0 : 150.0;
#else
            double lsp_budget = test_single_pass_detail::is_sanitizer_build() ? 200.0 : 50.0;
#endif
            require(elapsed_ms <= lsp_budget,
                std::format("LSP didChange stream took {:.2f}ms (budget {:.1f}ms)", elapsed_ms, lsp_budget));
        }

        // 5b. didSave with valid Sema + missing import cpp header -> runs stdin Clang check & publishes cfire/TYPE-ERROR
        {
            std::filesystem::remove(trace_file, ec);
            const std::string saved_src =
                "package main\n"
                "import cpp \"missing_lsp_hdr.hpp\"\n"
                "fn main() {}\n";
            require(cfire::fs::write_text(main_cf, saved_src).has_value(), "write saved main.cf");

            std::stringstream in, out;
            in << test_single_pass_detail::lsp_frame(std::format(
                R"({{"jsonrpc":"2.0","id":1,"method":"initialize","params":{{"rootUri":"{}","capabilities":{{}}}}}})",
                cfire::lsp::detail::json_escape(ws_uri)));
            in << test_single_pass_detail::lsp_frame(std::format(
                R"({{"jsonrpc":"2.0","method":"textDocument/didSave","params":{{"textDocument":{{"uri":"{}"}},"text":"{}"}}}})",
                cfire::lsp::detail::json_escape(uri), cfire::lsp::detail::json_escape(saved_src)));
            in << test_single_pass_detail::lsp_frame(R"({"jsonrpc":"2.0","id":2,"method":"shutdown","params":null})");
            in << test_single_pass_detail::lsp_frame(R"({"jsonrpc":"2.0","method":"exit","params":null})");

            cfire::lsp::Server srv(15);
            srv.handle_stream(in, out);

            std::string resp = out.str();
            require(!cfire::fs::read_text(trace_file).value_or("").empty(),
                "LSP didSave with import cpp must trigger stdin Clang check");
            require(resp.contains("textDocument/publishDiagnostics") && resp.contains("cfire/TYPE-ERROR"),
                std::format("LSP didSave must publish cfire/TYPE-ERROR from stdin Clang, got: {}", resp));
            require(!std::filesystem::exists(ws.path / ".cfire", ec),
                "LSP didSave must not create <proj>/.cfire");
        }
    }

    // 6. Phase 9B: Incremental LSP body-level diagnostic caching, line shifting, interface/dep invalidation & focused hover
    {
        ScopedTempDir ws("cfire_lsp_incremental_p9");
        std::error_code ec;
        std::filesystem::create_directory(ws.path / ".git", ec);
        std::filesystem::create_directories(ws.path / "pkg" / "dep", ec);
        auto dep_cf = ws.path / "pkg" / "dep" / "dep.cf";
        require(cfire::fs::write_text(dep_cf, "package dep\npub fn value() -> i64 { return 42 }\n").has_value(), "write dep.cf");

        auto main_cf = ws.path / "main.cf";
        const std::string v1 =
            "package main\n"
            "import \"./pkg/dep\"\n"
            "fn a() -> i64 {\n"
            "    return missing_in_a()\n"
            "}\n"
            "fn b() -> i64 {\n"
            "    local_num := dep.value()\n"
            "    return local_num\n"
            "}\n"
            "fn c() -> i64 {\n"
            "    return missing_in_c()\n"
            "}\n"
            "fn main() {}\n";
        require(cfire::fs::write_text(main_cf, v1).has_value(), "write main.cf v1");
        std::string uri = cfire::lsp::detail::path_to_uri(main_cf);
        cfire::lsp::Server srv(10);
        srv.set_workspace_root(ws.path.string());

        // 6a. Initial interactive check populates IncrementalDiagCache
        auto d1 = srv.compute_diagnostics_for_doc(uri, v1, false);
        bool has_a = false, has_b = false;
        int c_line_v1 = -1;
        for (const auto& d : d1) {
            if (d.message.contains("missing_in_a")) has_a = true;
            if (d.message.contains("missing_in_b")) has_b = true;
            if (d.message.contains("missing_in_c")) c_line_v1 = d.line;
        }
        require(has_a && !has_b && c_line_v1 == 10,
            std::format("Phase 9B 6a: expected missing_in_a and missing_in_c@10, got a={} b={} c={}", has_a, has_b, c_line_v1));

        // 6b. Edit ONLY fn b() (insert 2 extra lines + introduce missing_in_b)
        const std::string v2 =
            "package main\n"
            "import \"./pkg/dep\"\n"
            "fn a() -> i64 {\n"
            "    return missing_in_a()\n"
            "}\n"
            "fn b() -> i64 {\n"
            "    local_num := dep.value()\n"
            "    _ = 1\n"
            "    _ = 2\n"
            "    return missing_in_b() + local_num\n"
            "}\n"
            "fn c() -> i64 {\n"
            "    return missing_in_c()\n"
            "}\n"
            "fn main() {}\n";
        auto d2 = srv.compute_diagnostics_for_doc(uri, v2, false);
        bool v2_a = false, v2_b = false;
        int c_line_v2 = -1;
        for (const auto& d : d2) {
            if (d.message.contains("missing_in_a")) v2_a = true;
            if (d.message.contains("missing_in_b")) v2_b = true;
            if (d.message.contains("missing_in_c")) c_line_v2 = d.line;
        }
        require(v2_a && v2_b && c_line_v2 == 12,
            std::format("Phase 9B 6b: incremental body edit must preserve a, add b, shift c->12 (got a={} b={} c={})",
                v2_a, v2_b, c_line_v2));

        // 6c. Interface change invalidation (fn b return type i64 -> str breaks caller in c)
        const std::string v3 =
            "package main\n"
            "import \"./pkg/dep\"\n"
            "fn a() -> i64 {\n"
            "    return 1\n"
            "}\n"
            "fn b() -> str {\n"
            "    return \"hi\"\n"
            "}\n"
            "fn c() -> i64 {\n"
            "    return b()\n"
            "}\n"
            "fn main() { _ = a() + dep.value() }\n";
        auto d3 = srv.compute_diagnostics_for_doc(uri, v3, false);
        bool saw_mismatch = false;
        for (const auto& d : d3) {
            if (d.severity == 1 && (d.message.contains("str") || d.message.contains("i64") || d.code == "cfire/TYPE-MISMATCH" || d.code == "cfire/TYPE-ERROR")) {
                saw_mismatch = true;
            }
        }
        require(saw_mismatch, "Phase 9B 6c: interface change in fn b() must invalidate cache and flag return mismatch in fn c()");

        // 6d. Dependency invalidation (changing dep.value() return type i64 -> str invalidates main.cf cache)
        const std::string v4 =
            "package main\n"
            "import \"./pkg/dep\"\n"
            "fn a() -> i64 { return 1 }\n"
            "fn b() -> i64 {\n"
            "    local_num := dep.value()\n"
            "    return local_num\n"
            "}\n"
            "fn main() { _ = a() + b() }\n";
        auto d4_ok = srv.compute_diagnostics_for_doc(uri, v4, false);
        bool d4_err_before = false;
        for (const auto& d : d4_ok) if (d.severity == 1) d4_err_before = true;
        require(!d4_err_before, "Phase 9B 6d: v4 cleanly checks before dep edit");

        // Feed dep change via overlay in docs_ via didOpen so we don't depend on coarse filesystem mtime granularity
        std::string dep_uri = cfire::lsp::detail::path_to_uri(dep_cf);
        const std::string dep_v2 = "package dep\npub fn value() -> str { return \"oops\" }\n";
        require(cfire::fs::write_text(dep_cf, dep_v2).has_value(), "write dep.cf v2");
        {
            std::stringstream dep_in, dep_out;
            dep_in << test_single_pass_detail::lsp_frame(std::format(
                R"({{"jsonrpc":"2.0","method":"textDocument/didOpen","params":{{"textDocument":{{"uri":"{}","languageId":"cfire","version":1,"text":"{}"}}}}}})",
                cfire::lsp::detail::json_escape(dep_uri), cfire::lsp::detail::json_escape(dep_v2)));
            dep_in << test_single_pass_detail::lsp_frame(R"({"jsonrpc":"2.0","id":1,"method":"shutdown","params":null})");
            dep_in << test_single_pass_detail::lsp_frame(R"({"jsonrpc":"2.0","method":"exit","params":null})");
            srv.handle_stream(dep_in, dep_out);
        }
        auto d4_after = srv.compute_diagnostics_for_doc(uri, v4, false);
        bool d4_err_after = false;
        for (const auto& d : d4_after) if (d.severity == 1) d4_err_after = true;
        require(d4_err_after, "Phase 9B 6d: editing imported local package file must invalidate cache and surface type error");

        // 6e. Focused hover inside fn b() works cleanly
        {
            std::stringstream hov_in, hov_out;
            hov_in << test_single_pass_detail::lsp_frame(std::format(
                R"({{"jsonrpc":"2.0","method":"textDocument/didOpen","params":{{"textDocument":{{"uri":"{}","languageId":"cfire","version":1,"text":"{}"}}}}}})",
                cfire::lsp::detail::json_escape(uri), cfire::lsp::detail::json_escape(v1)));
            hov_in << test_single_pass_detail::lsp_frame(std::format(
                R"({{"jsonrpc":"2.0","id":2,"method":"textDocument/hover","params":{{"textDocument":{{"uri":"{}"}},"position":{{"line":6,"character":6}}}}}})",
                cfire::lsp::detail::json_escape(uri)));
            hov_in << test_single_pass_detail::lsp_frame(R"({"jsonrpc":"2.0","id":3,"method":"shutdown","params":null})");
            hov_in << test_single_pass_detail::lsp_frame(R"({"jsonrpc":"2.0","method":"exit","params":null})");
            srv.handle_stream(hov_in, hov_out);
            std::string hresp = hov_out.str();
            require(hresp.contains("local_num") && hresp.contains("i64"),
                std::format("Phase 9B 6e: focused hover inside fn b() should resolve local_num: i64, got: {}", hresp));
        }
    }

    std::println("--- PASS: test_single_pass_in_memory_check");
}
