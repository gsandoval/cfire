#pragma once
// tests/unit/test_diagnostics_and_build_audit.hpp — Frontend, crash-barrier, and temp-storage audit regression tests.

#include "../test_harness.hpp"
#include "../../src/mcp.hpp"
#include <fstream>
#include <future>
#include <regex>

namespace cfire_test_diag_audit {

inline auto find_repo_dir(const std::filesystem::path& rt_dir, std::string_view rel) -> std::filesystem::path {
    std::filesystem::path p(rel);
    if (std::filesystem::exists(p)) return p;
    return rt_dir.parent_path() / p;
}

inline auto lsp_frame(std::string_view body) -> std::string {
    return std::format("Content-Length: {}\r\n\r\n{}", body.size(), body);
}

} // namespace cfire_test_diag_audit

// Sema checked lookups and LSP/MCP exception barriers.
void test_crash_proof_frontend_and_tools(const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_crash_proof_frontend_and_tools");
    const std::string repro =
        "package main\n"
        "import \"./pkg/nothere\"\n"
        "fn main() {\n"
        "    x := nothere.f()\n"
        "}\n";

    // 1. A missing local package is a cfire diagnostic, not an abort or a leaked clang error.
    {
        ScopedTempDir tmp("cfire_crash_repro");
        auto main_cf = tmp.path / "main.cf";
        { std::ofstream(main_cf) << repro; }
        cfire::analysis::CheckOptions opts;
        opts.runtime_dir = rt_dir;
        bool threw = false;
        std::vector<cfire::analysis::Diagnostic> diags;
        try {
            diags = cfire::analysis::check_path(main_cf, opts);
        } catch (...) {
            threw = true;
        }
        require(!threw, "check_path on a missing local package must not throw");
        bool has_unresolved = false;
        bool has_clang_leak = false;
        for (const auto& d : diags) {
            if (d.code == "cfire/UNRESOLVED-PACKAGE" && d.line == 2) has_unresolved = true;
            if (d.code == "cfire/TYPE-ERROR" || d.code == "cfire/INTERNAL-BACKEND-ERROR") has_clang_leak = true;
        }
        require(has_unresolved, "expected cfire/UNRESOLVED-PACKAGE on line 2");
        require(!has_clang_leak, "missing package must not fall through to a clang TYPE-ERROR");
    }

    // 2. Every mutation-fuzz crash seed from the audit produces diagnostics without throwing.
    {
        auto corpus = cfire_test_diag_audit::find_repo_dir(rt_dir, "tests/fuzz/corpus/sema_crashes");
        require(std::filesystem::exists(corpus), "tests/fuzz/corpus/sema_crashes exists");
        int seeds = 0;
        int threw = 0;
        cfire::analysis::CheckOptions opts;
        opts.runtime_dir = rt_dir;
        opts.verify_cpp_backend = false;
        for (const auto& entry : std::filesystem::directory_iterator(corpus)) {
            if (entry.path().extension() != ".cf") continue;
            ++seeds;
            ScopedTempDir tmp("cfire_crash_seed");
            auto main_cf = tmp.path / "main.cf";
            std::filesystem::copy_file(entry.path(), main_cf);
            auto content = cfire::fs::read_text(main_cf);
            try {
                (void)cfire::analysis::check_source(main_cf.string(), content ? *content : "", opts);
            } catch (...) {
                ++threw;
                std::println(stderr, "  seed threw: {}", entry.path().filename().string());
            }
        }
        require(seeds >= 34, std::format("expected >= 34 crash seeds, found {}", seeds));
        require(threw == 0, std::format("{} crash seed(s) still throw from Sema", threw));
    }

    // 3. The LSP server survives the repro and keeps answering requests.
    {
        ScopedTempDir tmp("cfire_crash_lsp");
        auto main_cf = tmp.path / "main.cf";
        { std::ofstream(main_cf) << repro; }
        std::string uri = cfire::lsp::detail::path_to_uri(main_cf);
        std::stringstream in, out;
        in << cfire_test_diag_audit::lsp_frame(std::format(
            R"({{"jsonrpc":"2.0","id":1,"method":"initialize","params":{{"rootUri":"file://{}","capabilities":{{}}}}}})",
            cfire::lsp::detail::json_escape(tmp.path.string())));
        in << cfire_test_diag_audit::lsp_frame(std::format(
            R"({{"jsonrpc":"2.0","method":"textDocument/didOpen","params":{{"textDocument":{{"uri":"{}","languageId":"cfire","version":1,"text":"{}"}}}}}})",
            cfire::lsp::detail::json_escape(uri), cfire::lsp::detail::json_escape(repro)));
        in << cfire_test_diag_audit::lsp_frame(std::format(
            R"({{"jsonrpc":"2.0","id":2,"method":"textDocument/hover","params":{{"textDocument":{{"uri":"{}"}},"position":{{"line":3,"character":10}}}}}})",
            cfire::lsp::detail::json_escape(uri)));
        in << cfire_test_diag_audit::lsp_frame(std::format(
            R"({{"jsonrpc":"2.0","id":3,"method":"textDocument/documentSymbol","params":{{"textDocument":{{"uri":"{}"}}}}}})",
            cfire::lsp::detail::json_escape(uri)));
        in << cfire_test_diag_audit::lsp_frame(R"({"jsonrpc":"2.0","id":4,"method":"shutdown","params":null})");
        in << cfire_test_diag_audit::lsp_frame(R"({"jsonrpc":"2.0","method":"exit","params":null})");
        cfire::lsp::Server srv(10);
        bool threw = false;
        try {
            srv.handle_stream(in, out);
        } catch (...) {
            threw = true;
        }
        std::string resp = out.str();
        require(!threw, "LSP handle_stream must not propagate exceptions");
        require(resp.contains(R"("id":3)") && resp.contains(R"("id":4)"),
            std::format("LSP must keep answering after the missing-package file is opened, got: {}", resp.substr(0, 400)));
    }

    // 4. A throwing MCP tool reports isError instead of terminating the server.
    {
        auto srv = cfire::ai::make_mcp_server("crash_probe");
        srv.add_tool("boom", "always throws", R"({"type":"object"})",
            [](std::string_view) -> std::expected<std::string, cfire::Error> {
                throw std::runtime_error("kaboom");
            });
        std::string resp;
        bool threw = false;
        try {
            resp = srv.handle_jsonrpc(R"({"jsonrpc":"2.0","id":9,"method":"tools/call","params":{"name":"boom","arguments":{}}})");
        } catch (...) {
            threw = true;
        }
        require(!threw, "MCP tools/call must not propagate tool exceptions");
        require(resp.contains(R"("isError":true)") && resp.contains("kaboom"),
            std::format("expected isError result naming the exception, got: {}", resp));

        auto compiler_srv = cfire::mcp::build_compiler_mcp_server(rt_dir);
        std::string check_resp = compiler_srv.handle_jsonrpc(std::format(
            R"({{"jsonrpc":"2.0","id":10,"method":"tools/call","params":{{"name":"cfire_check","arguments":{{"code":"{}"}}}}}})",
            cfire::lsp::detail::json_escape(repro)));
        require(check_resp.contains(R"("id":10)"), "cfire_check on the repro returns a response");
    }

    // 5. Source gate: Sema must not use throwing map lookups.
    {
        auto sema_dir = cfire_test_diag_audit::find_repo_dir(rt_dir, "src/sema");
        int hits = 0;
        for (const auto& entry : std::filesystem::directory_iterator(sema_dir)) {
            auto text = cfire::fs::read_text(entry.path());
            if (!text) continue;
            std::size_t pos = 0;
            while ((pos = text->find(".at(", pos)) != std::string::npos) {
                ++hits;
                std::println(stderr, "  throwing lookup in {}", entry.path().filename().string());
                pos += 4;
            }
        }
        require(hits == 0, std::format("found {} '.at(' call(s) in src/sema; use find()/lookup_or_empty()", hits));
    }
}

// sync::context children must not leak through their parent, and deriving from an
// already-cancelled parent must not deadlock. Found by the ThreadSanitizer job.
void test_sync_context_parent_lifetime([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_sync_context_parent_lifetime");
    namespace ctx = cfire::sync::context;
    auto bg = ctx::background();

    // 1. A cancelled, out-of-scope child is freed (previously kept alive by the parent's callback).
    ctx::detail::WeakContext weak_child;
    {
        auto [c, cancel] = ctx::with_cancel(bg);
        weak_child = c.weak_for_test();
        cancel("done");
    }
    require(weak_child.expired(), "cancelled child context is freed once out of scope");

    // 1b. A dropped uncancelled with_timeout child must not stay pinned by its timer scheduler.
    ctx::detail::WeakContext weak_timeout;
    {
        auto [t, tcancel] = ctx::with_timeout(bg, 60000);
        weak_timeout = t.weak_for_test();
        (void)tcancel;
    }
    require(weak_timeout.expired(), "dropped uncancelled timeout context is freed immediately");

    // 2. Request-scoped children never cancelled explicitly don't accumulate on a long-lived parent.
    for (int i = 0; i < 1000; ++i) {
        auto [c, cancel] = ctx::with_cancel(bg);
        auto [t, tcancel] = ctx::with_timeout(c, 60000);
        (void)t;
        (void)tcancel;
    }
    std::size_t pending = bg.pending_callbacks_for_test();
    require(pending == 0, std::format("background() holds {} stale child callbacks after 1000 dropped children", pending));

    // 3. Deriving from an already-cancelled parent completes (previously self-deadlocked on the parent mutex).
    auto [p, pcancel] = ctx::with_cancel(bg);
    pcancel("stop");
    auto fut = std::async(std::launch::async, [p = p] {
        auto [c, cancel] = ctx::with_cancel(p);
        (void)cancel;
        return std::pair<bool, std::string>{c.is_cancelled(), c.reason()};
    });
    if (fut.wait_for(std::chrono::seconds(5)) != std::future_status::ready) {
        std::println("  [FAIL] with_cancel on a cancelled parent deadlocked");
        std::fflush(stdout);
        std::_Exit(1);
    }
    auto [cancelled, reason] = fut.get();
    require(cancelled && reason == "stop", std::format("child of cancelled parent inherits cancellation (got {} '{}')", cancelled, reason));
}

// secure temporary storage. Private dirs are unique, 0700 and removed on scope exit, and no
// source file creates a predictable name under the shared temp directory.
void test_secure_temp_storage(const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_secure_temp_storage");
    std::filesystem::path kept;
    {
        cfire::detail::SecureTempDir a("cfire_secure_tmp");
        cfire::detail::SecureTempDir b("cfire_secure_tmp");
        require(a.ok() && b.ok(), "SecureTempDir creates directories");
        require(a.path() != b.path(), "SecureTempDir paths are unique");
        require(std::filesystem::is_directory(a.path()), "SecureTempDir path is a directory");
#if !defined(_WIN32)
        auto perms = std::filesystem::status(a.path()).permissions();
        require((perms & (std::filesystem::perms::group_all | std::filesystem::perms::others_all)) == std::filesystem::perms::none,
            "SecureTempDir is private (mode 0700)");
#endif
        { std::ofstream(a.file("x.txt")) << "secret"; }
        kept = a.path();
    }
    require(!std::filesystem::exists(kept), "SecureTempDir is removed with its contents on scope exit");

    auto cache = cfire::detail::user_cache_dir("secure-temp-test");
    if (!cache.empty()) {
        require(std::filesystem::is_directory(cache), "user_cache_dir creates the directory");
        auto tmp = std::filesystem::temp_directory_path();
        require(!std::filesystem::weakly_canonical(cache).string().starts_with(std::filesystem::weakly_canonical(tmp).string()),
            "user_cache_dir is not under the shared temp directory");
        std::error_code ec;
        std::filesystem::remove(cache, ec);
    }

    // Source gate: no predictable names under the shared temp dir, no hard-coded /tmp locations,
    // and no toolchain-directory .cfire cache writes.
    int hits = 0;
    const std::regex temp_join_re(R"(temp_directory_path\([^)]*\)\s*/)");
    for (std::string_view sub : {"src", "runtime", "tests"}) {
        auto dir = cfire_test_diag_audit::find_repo_dir(rt_dir, sub);
        for (const auto& entry : std::filesystem::recursive_directory_iterator(dir)) {
            if (!entry.is_regular_file()) continue;
            auto ext = entry.path().extension().string();
            if (ext != ".hpp" && ext != ".cpp" && ext != ".h") continue;
            if (entry.path().string().find("/.cfire/") != std::string::npos) continue;
            if (entry.path().filename() == "test_diagnostics_and_build_audit.hpp") continue;  // contains the patterns below
            auto text = cfire::fs::read_text(entry.path());
            if (!text) continue;
            if (std::regex_search(*text, temp_join_re)) {
                ++hits;
                std::println(stderr, "  predictable temp path (temp_directory_path() / ...) in {}", entry.path().string());
            }
            for (std::string_view pat : {"std::filesystem::path(\"/tmp", "format(\"/tmp/",
                                         "runtime_dir.parent_path() / \".cfire\"", "runtime_dir / \".cfire\""}) {
                if (text->find(pat) != std::string::npos) {
                    ++hits;
                    std::println(stderr, "  predictable temp/toolchain cache path ({}) in {}", pat, entry.path().string());
                }
            }
        }
    }
    require(hits == 0, std::format("{} source file(s) create predictable temp paths; use cfire::detail::SecureTempDir", hits));

    // Regression gate: every cfire runtime type & container specialization must satisfy cfire::rt_fmt::is_formattable_v<T>
    static_assert(cfire::rt_fmt::is_formattable_v<cfire::Char>);
    static_assert(cfire::rt_fmt::is_formattable_v<cfire::str_ref>);
    static_assert(cfire::rt_fmt::is_formattable_v<cfire::slice_ref<int>>);
    static_assert(cfire::rt_fmt::is_formattable_v<cfire::slice_ref<cfire::Char>>);
    static_assert(cfire::rt_fmt::is_formattable_v<cfire::Error>);
    static_assert(cfire::rt_fmt::is_formattable_v<cfire::json::Value>);
    static_assert(cfire::rt_fmt::is_formattable_v<std::vector<cfire::Char>>);
    static_assert(cfire::rt_fmt::is_formattable_v<std::vector<std::vector<cfire::Char>>>);
    static_assert(cfire::rt_fmt::is_formattable_v<std::vector<cfire::json::Value>>);
    static_assert(cfire::rt_fmt::is_formattable_v<std::tuple<cfire::Char, cfire::str_ref>>);
    static_assert(cfire::rt_fmt::is_formattable_v<cfire::MapEntry<std::string, cfire::Char>>);
    static_assert(cfire::rt_fmt::is_formattable_v<cfire::collections::Deque<cfire::Char>>);
    static_assert(cfire::rt_fmt::is_formattable_v<cfire::collections::Set<cfire::Char>>);
    static_assert(cfire::rt_fmt::is_formattable_v<cfire::collections::Map<std::string, cfire::Char>>);
    static_assert(cfire::rt_fmt::is_formattable_v<cfire::collections::SortedSet<cfire::Char>>);
    static_assert(cfire::rt_fmt::is_formattable_v<cfire::collections::SortedMap<std::string, cfire::Char>>);
    static_assert(cfire::rt_fmt::is_formattable_v<cfire::collections::PriorityQueue<cfire::Char>>);

    int hardcoded_fmt_ctx = 0;
    const std::regex hardcoded_fmt_ctx_re(R"(auto\s+format\s*\([^)]*std::format_context|struct\s+std::formatter<)");
    for (std::string_view sub : {"runtime", "src/codegen"}) {
        auto dir = cfire_test_diag_audit::find_repo_dir(rt_dir, sub);
        if (!std::filesystem::exists(dir)) continue;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(dir)) {
            if (!entry.is_regular_file()) continue;
            auto pstr = entry.path().string();
            if (pstr.find("/vendor/") != std::string::npos || pstr.find("\\vendor\\") != std::string::npos) continue;
            auto ext = entry.path().extension().string();
            if (ext != ".hpp" && ext != ".cpp" && ext != ".h") continue;
            auto text = cfire::fs::read_text(entry.path());
            if (!text) continue;
            if (std::regex_search(*text, hardcoded_fmt_ctx_re)) {
                ++hardcoded_fmt_ctx;
                std::println(stderr, "  unexpected std::formatter / std::format_context in {}", pstr);
            }
        }
    }
    require(hardcoded_fmt_ctx == 0,
        std::format("{} file(s) still reference std::formatter / std::format_context; use cfire::rt_fmt::Writer instead",
            hardcoded_fmt_ctx));
}
