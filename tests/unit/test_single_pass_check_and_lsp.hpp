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

    // 7. Regression guard: check_path & cfire fix batch clean packages and reuse imported package analysis
    {
        ScopedTempDir ws("cfire_check_scaling_guard");
        std::error_code ec;
        auto dom_dir = ws.path / "dom";
        auto app_dir = ws.path / "app";
        auto mains_dir = ws.path / "mains";
        std::filesystem::create_directories(dom_dir, ec);
        std::filesystem::create_directories(app_dir, ec);
        std::filesystem::create_directories(mains_dir, ec);

        // Large imported package: 15 files, 150 structs, 300 typed globals, 150 functions.
        for (int fi = 0; fi < 15; ++fi) {
            std::string src = "package dom\n";
            for (int i = 0; i < 10; ++i) {
                int idx = fi * 10 + i;
                src += std::format("pub type Rec{} struct {{ id: i64, name: str }}\n", idx);
            }
            for (int i = 0; i < 20; ++i) {
                int idx = fi * 20 + i;
                src += std::format("pub CONST_{}: str = \"v{}\"\n", idx, idx);
            }
            for (int i = 0; i < 10; ++i) {
                int idx = fi * 10 + i;
                src += std::format("pub fn dom_fn_{}(a: str, b: i64) -> Rec{} {{ return Rec{}{{ id: b, name: a }} }}\n",
                    idx, fi * 10, fi * 10);
            }
            require(cfire::fs::write_text(dom_dir / std::format("d{:02d}.cf", fi), src).has_value(), "write dom file");
        }

        // Package app: 25 files importing ../dom and core:collections.
        for (int fi = 0; fi < 25; ++fi) {
            std::string src = "package app\nimport \"../dom\"\nimport \"core:collections\"\n";
            for (int i = 0; i < 10; ++i) {
                int idx = fi * 10 + i;
                int di = idx % 150;
                int ri = (di / 10) * 10;
                src += std::format(
                    "pub fn app_fn_{}(x: str, n: i64) -> dom.Rec{} {{\n"
                    "    mut m := make(collections.Map[str, i64])\n"
                    "    m.insert(dom.CONST_{}, n)\n"
                    "    return dom.dom_fn_{}(x, i64(m.length()))\n"
                    "}}\n",
                    idx, ri, idx % 300, di);
            }
            require(cfire::fs::write_text(app_dir / std::format("a{:02d}.cf", fi), src).has_value(), "write app file");
        }

        // Separate package main files: 15 independent files all importing ../dom.
        for (int fi = 0; fi < 15; ++fi) {
            std::string src = std::format(
                "package main\nimport \"../dom\"\n"
                "fn main() {{\n"
                "    r := dom.dom_fn_{}(dom.CONST_{}, {})\n"
                "    _ = r.id\n"
                "}}\n",
                fi % 150, fi % 300, fi);
            require(cfire::fs::write_text(mains_dir / std::format("m{:02d}.cf", fi), src).has_value(), "write mains file");
        }

        cfire::analysis::CheckOptions copts;
        copts.verify_cpp_backend = false;

        // 7a. Measure single-file check vs 25-file package directory check.
        auto t0 = std::chrono::steady_clock::now();
        auto single_content = cfire::fs::read_text(app_dir / "a00.cf").value_or("");
        auto single_diags = cfire::analysis::check_source((app_dir / "a00.cf").string(), single_content, copts);
        auto t1 = std::chrono::steady_clock::now();
        auto app_diags = cfire::analysis::check_path(app_dir, copts);
        auto t2 = std::chrono::steady_clock::now();
        auto mains_diags = cfire::analysis::check_path(mains_dir, copts);
        auto t3 = std::chrono::steady_clock::now();

        auto single_ms = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();
        auto app_ms = std::chrono::duration_cast<std::chrono::milliseconds>(t2 - t1).count();
        auto mains_ms = std::chrono::duration_cast<std::chrono::milliseconds>(t3 - t2).count();

        require(app_diags.empty(), std::format("7a: expected 0 diags in app/, got {}", app_diags.size()));
        require(mains_diags.empty(), std::format("7a: expected 0 diags in mains/, got {}", mains_diags.size()));
        require(single_diags.empty(), std::format("7a: expected 0 diags in app/a00.cf, got {}", single_diags.size()));
        // Package batching must stay near O(1) of a single file (never 25x).
        long long app_cap = std::max<long long>(2000, single_ms * 4 + 500);
        require(app_ms <= app_cap,
            std::format("7a scaling regression: check_path(25-file app) took {} ms vs single file {} ms (cap {} ms)",
                app_ms, single_ms, app_cap));
        long long mains_cap = std::max<long long>(4000, single_ms * 8 + 1000);
        require(mains_ms <= mains_cap,
            std::format("7a scaling regression: check_path(15 mains) took {} ms vs single file {} ms (cap {} ms)",
                mains_ms, single_ms, mains_cap));

        // 7b. Sibling diagnostic parity (exact file, line, col, and fix-it) under package batching.
        auto a12_path = app_dir / "a12.cf";
        auto a12_orig = cfire::fs::read_text(a12_path).value_or("");
        std::string a12_bad = a12_orig +
            "\npub fn bad_join(items: []str) -> str {\n"
            "    return items.join(\",\")\n"
            "}\n";
        require(cfire::fs::write_text(a12_path, a12_bad).has_value(), "write a12 bad_join");
        auto bad_diags = cfire::analysis::check_path(app_dir, copts);
        bool saw_a12_retired = false;
        for (const auto& d : bad_diags) {
            if (d.code == "cfire/RETIRED-API" && d.file.contains("a12.cf") && d.col > 1 && !d.fixits.empty()) {
                saw_a12_retired = true;
            }
        }
        require(saw_a12_retired, "7b: check_path must report sibling a12.cf RETIRED-API with exact col and fix-it");

        // 7c. cfire fix --only cfire/RETIRED-API on batched package rewrites sibling file quickly.
        auto f0 = std::chrono::steady_clock::now();
        auto fix_res = run_cfire(std::format("fix --only cfire/RETIRED-API \"{}\"", app_dir.string()));
        auto f1 = std::chrono::steady_clock::now();
        auto fix_ms = std::chrono::duration_cast<std::chrono::milliseconds>(f1 - f0).count();
        fix_res.assert_ok("7c: cfire fix --only cfire/RETIRED-API app/");
        auto a12_fixed = cfire::fs::read_text(a12_path).value_or("");
        require(a12_fixed.contains("str.join(items, \",\")"),
            std::format("7c: expected str.join rewrite in a12.cf, got: {}", a12_fixed));
        require(fix_ms <= 5000, std::format("7c scaling regression: cfire fix on 25-file app took {} ms", fix_ms));

        // 7c2. Multiple same-line retired API calls fixed via relative `.` overlay (regression for `.length(th()` corruption).
        auto a11_path = app_dir / "a11.cf";
        require(cfire::fs::write_text(a11_path,
            "package app\n"
            "pub fn multi_len_slice(p: str, prefix: str) -> str {\n"
            "    return p[prefix.len()..p.len()]\n"
            "}\n"
            "pub fn multi_len_cond(a: str, b: str) -> str {\n"
            "    if a.len() == 0 || b.len() == 0 { return \"\" }\n"
            "    return a\n"
            "}\n"
            "pub fn multi_join(xs: []str, ys: []str) -> str {\n"
            "    return xs.join(\",\") + ys.join(\";\")\n"
            "}\n").has_value(), "write a11.cf");
        const std::string cfire_abs = std::filesystem::absolute(cfire_exe()).string();
        int rel_fix_rc = 0;
        std::string rel_fix_out = cfire::bridge::run_command_capture(
            std::format("cd \"{}\" && \"{}\" fix --only cfire/RETIRED-API .", app_dir.string(), cfire_abs), rel_fix_rc);
        require(rel_fix_rc == 0, std::format("7c2: relative cfire fix failed: {}", rel_fix_out));
        auto a11_fixed = cfire::fs::read_text(a11_path).value_or("");
        require(!a11_fixed.contains(".length(th("),
            std::format("7c2: corrupted same-line replacement in a11.cf:\n{}", a11_fixed));
        require(a11_fixed.contains("p[prefix.length()..p.length()]"),
            std::format("7c2: expected both .len() in slice rewritten:\n{}", a11_fixed));
        require(a11_fixed.contains("a.length() == 0 || b.length() == 0"),
            std::format("7c2: expected both .len() in condition rewritten:\n{}", a11_fixed));
        require(a11_fixed.contains("str.join(xs, \",\") + str.join(ys, \";\")"),
            std::format("7c2: expected both .join() rewritten:\n{}", a11_fixed));
        int a11_chk_rc = 0;
        std::string a11_chk_out = cfire::bridge::run_command_capture(
            std::format("cd \"{}\" && \"{}\" check a11.cf", app_dir.string(), cfire_abs), a11_chk_rc);
        require(a11_chk_rc == 0,
            std::format("7c2: a11.cf must check cleanly after fix:\n{}", a11_chk_out));
        std::filesystem::remove(a11_path);

        // 7d. Syntax error fallback: broken file in app/ must still report both syntax error and valid sibling errors.
        auto a13_path = app_dir / "a13.cf";
        auto a13_orig = cfire::fs::read_text(a13_path).value_or("");
        require(cfire::fs::write_text(a13_path, "package app\npub fn broken( {\n").has_value(), "write syntax error");
        require(cfire::fs::write_text(a12_path, a12_bad).has_value(), "restore bad_join in a12.cf");
        auto syn_diags = cfire::analysis::check_path(app_dir, copts);
        bool saw_syn = false, saw_sib = false;
        for (const auto& d : syn_diags) {
            if (d.code == "cfire/SYNTAX" && d.file.contains("a13.cf")) saw_syn = true;
            if (d.code == "cfire/RETIRED-API" && d.file.contains("a12.cf")) saw_sib = true;
        }
        require(saw_syn && saw_sib,
            std::format("7d: syntax fallback must report both a13 syntax error ({}) and a12 retired api ({})", saw_syn, saw_sib));
        (void)a13_orig;
    }

    // 8. import cpp C++ function template interop (top-level, namespaced, mut str, stdlib-colliding alias)
    {
        ScopedTempDir ws("cfire_cpp_template_interop");
        auto hdr = ws.path / "tmpl_helpers.hpp";
        require(cfire::fs::write_text(hdr,
            "#pragma once\n"
            "#include <string>\n"
            "#define TEST_EXPORT\n"
            "template <class C, class S>\n"
            "void fill_from_cfg(const C& cfg, S& state) { state.y = cfg.x + 1; }\n"
            "template <class C, class S>\n"
            "void append_msg(const C& cfg, S& state) { state += cfg; }\n"
            "inline int pick_ov(int a) noexcept { return a; }\n"
            "inline int pick_ov(int a, int b) noexcept { return a + b; }\n"
            "inline int with_default(int a, int b = 5) noexcept { return a + b; }\n"
            "constexpr int cx_double(int x) noexcept { return x * 2; }\n"
            "TEST_EXPORT inline int decorated_add(int a, int b) noexcept { return a + b; }\n"
            "namespace tns {\n"
            "template <class C, class S>\n"
            "void bump_state(const C& cfg, S& state) { state.y += cfg.x; }\n"
            "}\n").has_value(), "write tmpl_helpers.hpp");

        auto c_hdr = ws.path / "c_edge.h";
        require(cfire::fs::write_text(c_hdr,
            "#pragma once\n"
            "typedef int (*c_bin_op)(int, int);\n"
            "typedef struct { int base; } c_cfg;\n"
            "static inline int c_add_op(int a, int b) { return a + b; }\n"
            "static inline int c_apply_cfg(const c_cfg* cfg, c_bin_op op, int x) { return op(cfg->base, x); }\n").has_value(),
            "write c_edge.h");

        auto main_cf = ws.path / "main.cf";
        require(cfire::fs::write_text(main_cf,
            "package main\n"
            "import cpp \"tmpl_helpers.hpp\" as time\n"
            "import c \"c_edge.h\" as cedge\n"
            "type Cfg struct { x: i32 }\n"
            "type State struct { y: i32 }\n"
            "fn main() {\n"
            "    cfg := Cfg{ x: 40 }\n"
            "    mut st := State{ y: 0 }\n"
            "    time.fill_from_cfg(cfg, mut st)\n"
            "    time.tns::bump_state(cfg, mut st)\n"
            "    mut msg := \"hi:\"\n"
            "    time.append_msg(\"ok\", mut msg)\n"
            "    ov := time.pick_ov(2) + time.pick_ov(1, 2)\n"
            "    df := time.with_default(3) + time.cx_double(4) + time.decorated_add(1, 2)\n"
            "    println(\"{}:{}:{}:{}\", st.y, msg, ov, df)\n"
            "    _ = cedge.c_add_op(1, 2)\n"
            "}\n").has_value(), "write main.cf");

        auto chk = run_cfire(std::format("check \"{}\" --include \"{}\"", main_cf.string(), ws.path.string()));
        chk.assert_ok("8: cfire check on import cpp template + C edge header");

        auto out_bin = ws.path / "tmpl_bin";
        auto bld = run_cfire(std::format("build \"{}\" --include \"{}\" -o \"{}\"",
            main_cf.string(), ws.path.string(), out_bin.string()));
        bld.assert_ok("8: cfire build on import cpp template + C edge header");
        int run_rc = 0;
        auto run = cfire::bridge::run_command_capture(out_bin.string(), run_rc);
        require(run_rc == 0 && run.contains("81:hi:ok:5:19"), std::format("8: rc={} unexpected output: {}", run_rc, run));
    }

    std::println("--- PASS: test_single_pass_in_memory_check");
}
