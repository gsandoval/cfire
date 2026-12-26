#pragma once
// tests/test_harness.hpp — Shared Conformance Test Harness & Declarations
#ifndef CFIRE_TEST_MODE
#define CFIRE_TEST_MODE 1
#endif

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX 1
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN 1
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

#include "../src/analysis.hpp"
#include "../src/sema.hpp"
#include "../src/codegen.hpp"
#include "../src/codegen/c11_emitter.hpp"
#include "../src/codegen/llvm_emitter.hpp"
#include "../src/ir/lower.hpp"
#include "../src/ir/verify.hpp"
#include "../src/ir/dump.hpp"
#include "../src/ir/mir_lower.hpp"
#include "../src/ir/mir_verify.hpp"
#include "../src/ir/mir_dump.hpp"
#include "abi/cfire_keychain_abi.h"
#include "abi/cfire_regex_abi.h"
#include "abi/cfire_ssh_abi.h"
#include <algorithm>
#include <cmath>
#include <numeric>
#include "../src/buildsys.hpp"
#include "../src/build/deps.hpp"
#include "../src/build/lib_cache.hpp"
#include "../src/build/package_loader.hpp"
#include "../src/build/apple_bundle.hpp"
#include "../src/build/windows_resources.hpp"
#include "../src/build/wasm_shell.hpp"
#include "../src/build/syntax_check.hpp"
#include "../src/docgen.hpp"
#include "../src/formatter.hpp"
#include "../src/lsp.hpp"
#include "../src/lsp/ide_setup.hpp"
#include "../src/lsp/type_query.hpp"
#include "../src/refactor.hpp"
#include "../runtime/cfire_core_stdlib.hpp"
#include "../runtime/detail/cfire_cache_paths.hpp"
#include <atomic>
#include <cstdlib>
#include <filesystem>
#if __has_include(<print>)
#include <print>
#else
#include <cstdio>
#include <format>
#endif
#include <sstream>
#include <string>
#include <vector>
#include <csignal>

inline std::atomic<int> g_failures{0};

// the few POSIX calls the suites make, with their Windows equivalents, so the runner builds everywhere.
inline void test_set_env(const char* name, const char* value) {
#if defined(_WIN32)
    (void)::_putenv_s(name, value);
#else
    (void)::setenv(name, value, 1);
#endif
}
// The cfire binary built in the repo root, as a command the platform shell runs (cmd.exe has no `./`).
[[nodiscard]] inline auto cfire_exe() -> std::string {
#if defined(_WIN32)
    return ".\\cfire.exe";
#else
    return "./cfire";
#endif
}
// MSYS2 clang64 + Win11 ucrtbase ASan interceptor aborts in HeapAlloc during CRT startup.
// Centralize host ASan availability so every sanitizer parity test degrades cleanly on Windows.
#if defined(_WIN32)
inline constexpr bool kHostAsanSupported = false;
#else
inline constexpr bool kHostAsanSupported = true;
#endif
inline void test_ignore_sigpipe() {
#if !defined(_WIN32)
    ::signal(SIGPIPE, SIG_IGN);
#endif
}

[[nodiscard]] inline auto shared_test_archive_cache_dir() -> std::filesystem::path {
    if (const char* env = std::getenv("CFIRE_TEST_SHARED_ARCHIVE_CACHE"); env && *env) {
        std::filesystem::path p(env);
        if (cfire::detail::ensure_initialized_cache_root(p)) return p;
    }
    auto base = cfire::detail::user_cache_dir("test");
    if (!base.empty()) {
        auto p = base / "shared-archives";
        if (cfire::detail::ensure_initialized_cache_root(p)) return p;
    }
    return {};
}
namespace test_sock {
// A connected stream-socket pair (AF_UNIX on POSIX, loopback TCP on Windows), as plain descriptors.
[[nodiscard]] inline auto pair(int sv[2]) -> bool { return cfire::net::detail::create_loopback_pair(sv); }
inline void send_bytes(int fd, const void* data, std::size_t len) {
#if defined(_WIN32)
    (void)::send(static_cast<SOCKET>(fd), static_cast<const char*>(data), static_cast<int>(len), 0);
#else
    (void)::send(fd, data, len, MSG_NOSIGNAL);
#endif
}
// Reads and discards whatever is already buffered, without blocking.
inline void drain(int fd) {
    char buf[64];
#if defined(_WIN32)
    u_long nonblocking = 1;
    ::ioctlsocket(static_cast<SOCKET>(fd), FIONBIO, &nonblocking);
    while (::recv(static_cast<SOCKET>(fd), buf, sizeof(buf), 0) > 0) {}
    nonblocking = 0;
    ::ioctlsocket(static_cast<SOCKET>(fd), FIONBIO, &nonblocking);
#else
    while (::recv(fd, buf, sizeof(buf), MSG_DONTWAIT) > 0) {}
#endif
}
inline void close(int fd) { cfire::net::detail::close_sock(fd); }
} // namespace test_sock

inline void require(bool cond, std::string_view msg) {
    if (!cond) {
        std::println(stderr, "  [FAIL] {}", msg);
        ++g_failures;
    }
}

// Structured parse errors used as a failure message.
template <typename E>
    requires std::is_same_v<std::remove_cvref_t<E>, cfire::frontend::SourceError>
inline void require(bool cond, const E& msg) {
    require(cond, std::string_view(msg.text()));
}

// RAII Hermetic Test Directory (thread-safe, mkdtemp-backed, and PID-isolated)
struct ScopedTempDir {
    std::filesystem::path path;

    explicit ScopedTempDir(std::string_view prefix = "cfire_test") {
        cfire::detail::SecureTempDir sec(prefix);
        if (sec.ok()) {
            path = sec.release();
        } else {
            path = ".";
        }
    }

    ~ScopedTempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }

    ScopedTempDir(const ScopedTempDir&) = delete;
    ScopedTempDir& operator=(const ScopedTempDir&) = delete;
    ScopedTempDir(ScopedTempDir&&) = default;
    ScopedTempDir& operator=(ScopedTempDir&&) = default;

    auto file(std::string_view filename, std::string_view content) const -> std::filesystem::path {
        auto p = path / filename;
        std::error_code ec;
        if (p.has_parent_path()) {
            std::filesystem::create_directories(p.parent_path(), ec);
        }
        (void)cfire::fs::write_text(p, content);
        return p;
    }

    auto subpath(std::string_view sub) const -> std::filesystem::path {
        auto p = path / sub;
        std::error_code ec;
        std::filesystem::create_directories(p, ec);
        return p;
    }
};

// Fluent Subprocess Result Assertion Wrapper
struct RunResult {
    int exit_code = 0;
    std::string output{};

    [[nodiscard]] auto ok() const noexcept -> bool { return exit_code == 0; }

    auto assert_ok(std::string_view label = "") const -> const RunResult& {
        require(exit_code == 0, label.empty() ? std::format("command exit 0, got {}: {}", exit_code, output)
                                              : std::format("{}: exit 0, got {}: {}", label, exit_code, output));
        return *this;
    }

    auto assert_fail(std::string_view label = "") const -> const RunResult& {
        require(exit_code != 0, label.empty() ? "expected command failure (non-zero exit code)"
                                              : std::format("{}: expected failure (non-zero exit code)", label));
        return *this;
    }

    auto assert_contains(std::string_view needle, std::string_view label = "") const -> const RunResult& {
        require(output.contains(needle),
            label.empty() ? std::format("output contains '{}', got: {}", needle, output)
                          : std::format("{}: output contains '{}', got: {}", label, needle, output));
        return *this;
    }
};

struct ExampleCase {
    std::string name;
    std::string cf_path;
    std::string args;
    std::vector<std::string> expected_stdout;
    std::vector<std::string> expected_cpp;
};

inline auto run_cfire(std::string_view args) -> RunResult {
    RunResult r;
    r.output = cfire::bridge::run_command_capture(std::format("{} {}", cfire_exe(), args), r.exit_code);
    return r;
}

inline auto run_cfire_source(std::string_view source, std::string_view prefix = "cfire_run") -> RunResult {
    ScopedTempDir dir(prefix);
    auto file = dir.file("main.cf", source);
    return run_cfire(std::format("run --no-cache \"{}\"", file.string()));
}

inline auto compile_and_run_cpp(std::string_view cpp_source, const std::filesystem::path& rt_dir, std::string_view test_name = "test") -> RunResult {
    ScopedTempDir dir(test_name);
    auto cpp_file = dir.file("test.cpp", cpp_source);
    auto bin_file = dir.path / "test_bin";
    std::string linux_flags = cfire::build::host_cxx_compat_flags_str();
    std::vector<std::string> pch_cflags = {"-std=c++2b", "-I" + rt_dir.string()};
    cfire::build::append_host_cxx_compat_flags(pch_cflags);
    const std::string cxx_bin = cfire::build::resolve_cxx_compiler();
    const std::string umb = cfire::build::extract_pch_umbrella_header(cpp_source);
    std::string pch_path;
    if (!umb.empty()) {
        pch_path = cfire::build::ensure_composite_pch(rt_dir, umb, "-O2", pch_cflags);
    }

    cfire::build::BuildPlan rt_plan;
    std::vector<std::string> req_ars;
    auto add_ar_if = [&](bool cond, std::string_view id) {
        if (cond) req_ars.emplace_back(id);
    };
    add_ar_if(cpp_source.contains("detail/cfire_async.hpp") || cpp_source.contains("cfire::async::"), "async");
    add_ar_if(cpp_source.contains("core/crypto.hpp"), "crypto");
    add_ar_if(cpp_source.contains("core/sodium.hpp"), "sodium");
    add_ar_if(cpp_source.contains("core/fs.hpp") || cpp_source.contains("cfire::fs::"), "fs");
    add_ar_if(cpp_source.contains("core/time.hpp") || cpp_source.contains("cfire::time::"), "time");
    add_ar_if(cpp_source.contains("core/regex.hpp") || cpp_source.contains("cfire_regex_"), "regex");
    add_ar_if(cpp_source.contains("core/sync.hpp") || cpp_source.contains("cfire::sync::"), "sync");
    add_ar_if(cpp_source.contains("core/os.hpp") || cpp_source.contains("cfire::os::"), "os");
    add_ar_if(cpp_source.contains("core/keychain.hpp"), "keychain");
    add_ar_if(cpp_source.contains("core/sqlite.hpp"), "sqlite");
    add_ar_if(cpp_source.contains("core/ssh.hpp"), "ssh");
    add_ar_if(cpp_source.contains("core/json.hpp") || cpp_source.contains("cfire_json_"), "json");
    add_ar_if(cpp_source.contains("core/collections.hpp") || cpp_source.contains("cfire_col_"), "collections");
    if (cpp_source.contains("core/webui.hpp")) {
        const bool inline_webui =
            cpp_source.contains("CFIRE_TEST_LINUX_WEBKITGTK_BACKEND") ||
            cpp_source.contains("CFIRE_TEST_WIN32_BACKEND") ||
            cpp_source.contains("CFIRE_WEBUI_INLINE_BACKEND");
        add_ar_if(inline_webui, "fs");
        add_ar_if(inline_webui, "os");
        add_ar_if(!inline_webui, "webui");
    }
    add_ar_if(cpp_source.contains("core/ai.hpp") || cpp_source.contains("core/ai/"), "ai");
    add_ar_if((cpp_source.contains("tako.hpp") || cpp_source.contains("core/tako.hpp")) &&
              !cpp_source.contains("CFIRE_HAS_LIBTAKO"), "tako_local");
    add_ar_if(cpp_source.contains("core/net/url.hpp"), "net_url");
    add_ar_if(cpp_source.contains("core/net/tcp.hpp") || cpp_source.contains("core/net/poller.hpp"), "net_tcp");
    add_ar_if(cpp_source.contains("core/net/tls.hpp"), "net_tls");
    add_ar_if(cpp_source.contains("core/net/ipc.hpp"), "net_ipc");
    add_ar_if(cpp_source.contains("core/net/http.hpp") || cpp_source.contains("core/net/websocket.hpp"), "net_http");
    add_ar_if(cpp_source.contains("core/net/websocket.hpp") || cpp_source.contains("cfire_ws_"), "net_websocket");
    if (cpp_source.contains("core/net.hpp")) {
        add_ar_if(true, "net_url");
        add_ar_if(true, "net_tcp");
        add_ar_if(true, "net_tls");
        add_ar_if(true, "net_ipc");
        add_ar_if(true, "net_http");
    }
    std::string extra_rt_links;
    for (const auto& ar_id : cfire::build::resolve_runtime_archive_order(req_ars, rt_plan)) {
        if (auto ar_res = cfire::build::ensure_runtime_archive(ar_id, rt_dir, rt_plan)) {
            const auto* spec = cfire::build::find_runtime_archive_spec(ar_id);
#if defined(__APPLE__)
            if (spec && spec->apple_force_load) {
                extra_rt_links += " -Wl,-force_load," + cfire::bridge::shell_quote(ar_res->string());
                continue;
            }
#else
            (void)spec;
#endif
            extra_rt_links += " " + cfire::bridge::shell_quote(ar_res->string());
        }
    }

    int rc = -1;
    std::string comp_out;
    if (!pch_path.empty()) {
        std::string pch_cmd = std::format("{} -std=c++2b{}{} -O2 -I\"{}\" -include-pch \"{}\" \"{}\"{} -o \"{}\"",
            cxx_bin, linux_flags, cfire::build::pch_static_flag(), rt_dir.string(), pch_path, cpp_file.string(), extra_rt_links, bin_file.string());
        comp_out = cfire::bridge::run_command_capture(pch_cmd, rc);
    }
    if (rc != 0) {
        std::string cmd = std::format("{} -std=c++2b{}{} -O2 -I\"{}\" \"{}\"{} -o \"{}\"",
            cxx_bin, linux_flags, cfire::build::pch_static_flag(), rt_dir.string(), cpp_file.string(), extra_rt_links, bin_file.string());
        comp_out = cfire::bridge::run_command_capture(cmd, rc);
    }
    if (rc != 0) {
        return RunResult{.exit_code = rc, .output = std::format("compile error: {}", comp_out)};
    }
    int run_rc = 0;
    std::string run_out = cfire::bridge::run_command_capture(bin_file.string(), run_rc);
    return RunResult{.exit_code = run_rc, .output = std::move(run_out)};
}

inline void require_sema_error(
    std::string_view src,
    std::string_view expected_diag,
    std::string_view filename = "test.cf",
    int expected_line = -1,
    int expected_col = -1,
    int expected_diag_count = -1
) {
    auto ast = cfire::frontend::parse_source(filename, src);
    require(ast.has_value(), std::format("parse {}", filename));
    if (!ast) return;
    std::unordered_map<std::string, std::vector<std::string>> pre_cpp_fn_params;
    for (const auto& imp : ast->imports) {
        if (imp.is_cpp) {
            auto cache_dir = cfire::detail::user_cache_dir("test-header-cache");  // not /tmp/.cfire
            std::vector<std::string> cflags;
            auto idx = cfire::bridge::inspect_header(imp.path, cflags, cache_dir, "clang++");
            if (idx) {
                for (const auto& [sym_name, sym] : idx->symbols) {
                    if (sym.kind == "FunctionDecl") {
                        pre_cpp_fn_params[sym_name] = sym.param_types;
                    }
                }
            }
        }
    }
    auto checked = cfire::frontend::analyze(std::move(*ast), std::move(pre_cpp_fn_params));
    require(!checked.has_value(), std::format("expected diagnostic {}", expected_diag));
    if (!checked) {
        require(checked.error().contains(expected_diag),
            std::format("expected diagnostic {}, got: {}", expected_diag, checked.error()));
        if (expected_line > 0) {
            std::string line_tag = std::format(":{}:", expected_line);
            require(checked.error().contains(line_tag),
                std::format("expected line {} in diagnostic, got: {}", expected_line, checked.error()));
        }
        if (expected_col > 0) {
            std::string col_tag = std::format(":{}:", expected_col);
            require(checked.error().contains(col_tag),
                std::format("expected col {} in diagnostic, got: {}", expected_col, checked.error()));
        }
        if (expected_diag_count > 0) {
            std::size_t count = 0;
            std::size_t pos = 0;
            while ((pos = checked.error().find(filename, pos)) != std::string::npos) {
                ++count;
                pos += filename.size();
            }
            if (count > 0) {
                require(static_cast<int>(count) >= expected_diag_count,
                    std::format("expected at least {} diagnostics, got {}", expected_diag_count, count));
            }
        }
    }
}

inline void require_sema_ok(std::string_view src, std::string_view filename = "test.cf") {
    auto ast = cfire::frontend::parse_source(filename, src);
    require(ast.has_value(), std::format("parse {}", filename));
    if (!ast) return;
    std::unordered_map<std::string, std::vector<std::string>> pre_cpp_fn_params;
    for (const auto& imp : ast->imports) {
        if (imp.is_cpp) {
            auto cache_dir = cfire::detail::user_cache_dir("test-header-cache");  // not /tmp/.cfire
            std::vector<std::string> cflags;
            auto idx = cfire::bridge::inspect_header(imp.path, cflags, cache_dir, "clang++");
            if (idx) {
                for (const auto& [sym_name, sym] : idx->symbols) {
                    if (sym.kind == "FunctionDecl") {
                        pre_cpp_fn_params[sym_name] = sym.param_types;
                    }
                }
            }
        }
    }
    auto checked = cfire::frontend::analyze(std::move(*ast), std::move(pre_cpp_fn_params));
    require(checked.has_value(), std::format("sema ok for {}{}", filename, checked.has_value() ? "" : ": " + checked.error()));
}

// Frontend Suites
void test_formatter_lsp_and_docgen(const std::filesystem::path& rt_dir);
void test_lsp_completion_and_sync(const std::filesystem::path& rt_dir);
void test_golden_codegen_snapshots(const std::filesystem::path& repo_root);
void test_cfire_refactor_rename(const std::filesystem::path& rt_dir);
void test_lsp_refactor_and_docgen_depth(const std::filesystem::path& rt_dir);
void test_google_cpp_and_language_design(const std::filesystem::path& rt_dir);
void test_language_ergonomics_core(const std::filesystem::path& rt_dir);
void test_language_ergonomics_ai_mcp(const std::filesystem::path& rt_dir);
void test_ergonomics_and_upstream_suite_entry(const std::filesystem::path& rt_dir);

// Sema Suites
void test_sema_intent_and_move_diagnostics();
void test_diagnostic_golden_ranges();
void test_slice_pattern_matching(const std::filesystem::path& rt_dir);
void test_hard_deprecation_enforcement(const std::filesystem::path& rt_dir);
void test_duplicate_declaration_pass(const std::filesystem::path& rt_dir);
void test_catalog_gated_import_validation(const std::filesystem::path& rt_dir);
void test_plain_enum_usability_cluster(const std::filesystem::path& rt_dir);
void test_uniform_generic_type_application(const std::filesystem::path& rt_dir);
void test_cpp_backend_error_leak_prevention(const std::filesystem::path& rt_dir);
void test_scoped_name_resolution_cpp_ffi(const std::filesystem::path& rt_dir);
void test_match_exhaustiveness_and_reachability(const std::filesystem::path& rt_dir);
void test_or_chaining_and_block_disambiguation(const std::filesystem::path& rt_dir);
void test_lexer_exponents_keywords_and_interpolation(const std::filesystem::path& rt_dir);
void test_content_hashed_pch_and_cli_flag_validation(const std::filesystem::path& rt_dir);
void test_multiline_lambda_source_mapping(const std::filesystem::path& rt_dir);
void test_interned_typeid_lattice_and_diagnostics(const std::filesystem::path& rt_dir);
void test_unified_stdlib_metadata_table(const std::filesystem::path& rt_dir);
void test_unified_diagnostics_pipeline(const std::filesystem::path& rt_dir);
void test_concurrency_match_and_flow_control(const std::filesystem::path& rt_dir);
void test_advanced_language_and_safety(const std::filesystem::path& rt_dir);
void test_negative_parser_corpus_and_fuzz_runtime(const std::filesystem::path& rt_dir);
void test_crash_proof_frontend_and_tools(const std::filesystem::path& rt_dir);
void test_sync_context_parent_lifetime(const std::filesystem::path& rt_dir);
void test_secure_temp_storage(const std::filesystem::path& rt_dir);
void test_no_inband_tls_controls(const std::filesystem::path& rt_dir);
void test_retired_api_migration_rewrites(const std::filesystem::path& rt_dir);
void test_builtin_runtime_semantics(const std::filesystem::path& rt_dir);
void test_expr_closures_and_sequence_guards(const std::filesystem::path& rt_dir);
void test_dual_stack_tcp_listener(const std::filesystem::path& rt_dir);
void test_formatter_roundtrip_corpus(const std::filesystem::path& rt_dir);
void test_rename_scopes_and_diff(const std::filesystem::path& rt_dir);
void test_generated_doc_integrity(const std::filesystem::path& rt_dir);
void test_standalone_scripts_and_fmt_flags(const std::filesystem::path& rt_dir);
void test_stdlib_type_docs_and_hover(const std::filesystem::path& rt_dir);
void test_http_keepalive_and_websocket_sessions(const std::filesystem::path& rt_dir);
void test_http_server_event_loop(const std::filesystem::path& rt_dir);
void test_websocket_server_sessions(const std::filesystem::path& rt_dir);
void test_websocket_handshake_read_ahead(const std::filesystem::path& rt_dir);
void test_deflate_stops_at_end_of_input(const std::filesystem::path& rt_dir);
void test_http_server_hardening(const std::filesystem::path& rt_dir);
void test_verified_dependency_cache(const std::filesystem::path& rt_dir);
void test_mcp_workspace_confinement(const std::filesystem::path& rt_dir);
void test_secure_runtime_defaults(const std::filesystem::path& rt_dir);

// Granular Stdlib Intent Suites
void test_crypto_sha256_and_csprng(const std::filesystem::path& rt_dir);
void test_composable_expression_try(const std::filesystem::path& rt_dir);
void test_buildsys_incremental_caching(const std::filesystem::path& rt_dir);
void test_error_handling_divergence(const std::filesystem::path& rt_dir);
void test_subprocess_spawning_and_capture(const std::filesystem::path& rt_dir);
void test_cpp_ast_ingestion_and_overloads(const std::filesystem::path& rt_dir);
void test_parameter_intent_validation(const std::filesystem::path& rt_dir);
void test_cpp_escape_hatch_execution(const std::filesystem::path& rt_dir);
void test_http_client_server_and_urls(const std::filesystem::path& rt_dir);
void test_monadic_type_orthogonality(const std::filesystem::path& rt_dir);
void test_structured_concurrency_lifecycle(const std::filesystem::path& rt_dir);
void test_explicit_borrow_references(const std::filesystem::path& rt_dir);
void test_cfg_move_analysis(const std::filesystem::path& rt_dir);
void test_data_encodings_base64_hex_csv(const std::filesystem::path& rt_dir);
void test_relocatable_cmake_ejection(const std::filesystem::path& rt_dir);
void test_variant_pattern_matching(const std::filesystem::path& rt_dir);
void test_mutation_exclusivity_path_alias(const std::filesystem::path& rt_dir);
void test_preprocessor_macro_injection(const std::filesystem::path& rt_dir);
void test_regex_matching_and_captures(const std::filesystem::path& rt_dir);
void test_collections_and_in_place_sort(const std::filesystem::path& rt_dir);
void test_generic_call_disambiguation(const std::filesystem::path& rt_dir);
void test_time_durations_and_calendar(const std::filesystem::path& rt_dir);
void test_structured_logging_json_and_text(const std::filesystem::path& rt_dir);
void test_shared_library_dynamic_linking(const std::filesystem::path& rt_dir);
void test_multi_return_tuples_and_destructuring(const std::filesystem::path& rt_dir);
void test_filesystem_streaming_and_paths(const std::filesystem::path& rt_dir);
void test_json_dynamic_dom_and_serializer(const std::filesystem::path& rt_dir);
void test_variable_declarations_unification(const std::filesystem::path& rt_dir);
void test_recursive_package_resolution(const std::filesystem::path& rt_dir);
void test_pre_build_codegen_hooks(const std::filesystem::path& rt_dir);
void test_unicode_utf8_runes_and_case(const std::filesystem::path& rt_dir);
void test_struct_tags_and_metadata(const std::filesystem::path& rt_dir);
void test_agent_tooling_outline_and_json(const std::filesystem::path& rt_dir);
void test_ide_configuration_setup(const std::filesystem::path& rt_dir);
void test_cfire_eval(const std::filesystem::path& rt_dir);
void test_cfire_remote_vendor(const std::filesystem::path& rt_dir);
void test_in_process_sha256_file_hashing();
void test_crypto_hmac_and_aes(const std::filesystem::path& rt_dir);
void test_sync_context(const std::filesystem::path& rt_dir);
void test_net_websocket(const std::filesystem::path& rt_dir);
void test_net_http_and_router(const std::filesystem::path& rt_dir);
void test_cli_agent_and_workspace_tooling(const std::filesystem::path& rt_dir);
void test_webui_rpc_events_and_linux_backend(const std::filesystem::path& rt_dir);
void test_security_and_fuzzing(const std::filesystem::path& rt_dir);
void test_performance_benchmarks(const std::filesystem::path& rt_dir);
void test_toolchain_pch_and_binary_caching(const std::filesystem::path& rt_dir);
void test_single_pass_in_memory_check(const std::filesystem::path& rt_dir);
void test_sharded_cpp_codegen_core(const std::filesystem::path& rt_dir);
void test_sharded_cpp_codegen_test_and_flint(const std::filesystem::path& rt_dir);
void test_sharded_cpp_codegen_obj_and_headers(const std::filesystem::path& rt_dir);
void test_cross_package_json_sharded_and_noshard(const std::filesystem::path& rt_dir);
void test_vendored_archives_cleanroom(const std::filesystem::path& rt_dir);
void test_vendored_archives_cross_and_guardrails(const std::filesystem::path& rt_dir);
void test_vendored_archives_portable_release(const std::filesystem::path& rt_dir);
void test_toolchain_upgrade(const std::filesystem::path& rt_dir);
void test_language_consistency_and_docs(const std::filesystem::path& rt_dir);
void test_ext_soundness_cache_and_clean(const std::filesystem::path& rt_dir);
void test_build_tasks_and_signing(const std::filesystem::path& rt_dir);
void test_contracts_tier1(const std::filesystem::path& rt_dir);
void test_verify_tier2(const std::filesystem::path& rt_dir);
void test_package_fixes_and_generics(const std::filesystem::path& rt_dir);
void test_error_binding_and_named_arg_validation();
void test_fs_exclusive_create_stat_and_sync(const std::filesystem::path& rt_dir);
void test_http_host_bind_and_client_timeout(const std::filesystem::path& rt_dir);
void test_time_local_offset_and_format(const std::filesystem::path& rt_dir);
void test_ipc_stream_security_and_concurrency(const std::filesystem::path& rt_dir);
void test_webui_security_and_desktop(const std::filesystem::path& rt_dir);
void test_build_manifest_ios_core(const std::filesystem::path& rt_dir);
void test_build_manifest_ios_smoke_and_f8(const std::filesystem::path& rt_dir);
void test_build_manifest_ios_apple_bundle(const std::filesystem::path& rt_dir);
void test_build_manifest_ios_swift_and_phase1(const std::filesystem::path& rt_dir);
void test_closed_type_checker();
void test_closure_callbacks_mut_places_and_void_guards();
void test_pub_and_unused_diagnostics(const std::filesystem::path& rt_dir);
void test_typed_hir_lowering_and_verifier();
void test_mir_stage_3a_and_3b(const std::filesystem::path& rt_dir);
void test_stdlib_foundation_and_gaps(const std::filesystem::path& rt_dir);
void test_self_hosted_core_stdlib(const std::filesystem::path& rt_dir);
void test_cabi_runtime_foundation(const std::filesystem::path& rt_dir);
void test_mir_c11_backend_core(const std::filesystem::path& rt_dir);
void test_mir_c11_backend_wave6a12(const std::filesystem::path& rt_dir);
void test_mir_c11_backend_wave6a3(const std::filesystem::path& rt_dir);
void test_mir_c11_backend_wave6b_sync_col(const std::filesystem::path& rt_dir);
void test_mir_c11_backend_wave6b_ext(const std::filesystem::path& rt_dir);
void test_mir_c11_backend_wave7_tako_ffi(const std::filesystem::path& rt_dir);
void test_llvm_ir_and_wasm_core(const std::filesystem::path& rt_dir);
void test_llvm_ir_and_wasm_conformance_a(const std::filesystem::path& rt_dir);
void test_llvm_ir_and_wasm_conformance_b(const std::filesystem::path& rt_dir);
void test_llvm_ir_and_wasm_stdlib_and_wasm(const std::filesystem::path& rt_dir);
void test_llvm_ir_and_wasm_parity_and_cache(const std::filesystem::path& rt_dir);
void test_self_hosted_stdlib(const std::filesystem::path& rt_dir);

// E2E Suites
void test_end_to_end_canonical_examples(const std::filesystem::path& rt_dir);
void test_cinterop_codegen_and_eject(const std::filesystem::path& rt_dir);
void test_cfire_cross_compile(const std::filesystem::path& rt_dir);
void test_wasm_and_gui_subsystem(const std::filesystem::path& rt_dir);
