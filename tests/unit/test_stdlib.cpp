#include "../test_harness.hpp"
#include "mcp.hpp"

void test_crypto_sha256_and_csprng([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_crypto_sha256_and_csprng");
    // Standard NIST FIPS 180-4 SHA-256 test vectors:
    auto h_empty = cfire::sha256::hash_hex("");
    require(h_empty == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
        "sha256 empty string test vector");

    auto h_abc = cfire::sha256::hash_hex("abc");
    require(h_abc == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
        "sha256 'abc' NIST test vector");

    auto b_abc = cfire::sha256::hash_bytes(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>("abc"), 3));
    require(b_abc.size() == 32 && static_cast<unsigned char>(b_abc[0]) == 0xba,
        "sha256 hash_bytes vector");

    // blake3 compatibility alias
    require(cfire::blake3::hash_hex("abc") == h_abc,
        "blake3 backward-compat alias matching sha256");

    // RFC 4231 HMAC-SHA256 test vector
    auto hmac_res = cfire::hmac::sha256_hex("key", "The quick brown fox jumps over the lazy dog");
    require(hmac_res == "f7bc83f430538424b13298e6aa6fb143ef4d59a14946175997479dbc2d1a3cd8",
        "RFC 4231 HMAC-SHA256 test vector");

    // CSPRNG bytes from OS entropy via core:rand
    auto rand_res = run_cfire_source(R"CF(package main
import "core:rand"
fn main() {
    b := rand.bytes(32)
    assert(b.length() == 32)
    mut nonzero := false
    for x in b {
        if x != byte(0) { nonzero = true }
    }
    assert(nonzero)
    println("csprng ok")
}
)CF", "rand_csprng");
    rand_res.assert_ok("core:rand bytes(32) runs").assert_contains("csprng ok", "rand.bytes entropy check");
    std::println("--- PASS: test_crypto_sha256_and_csprng");
}

void test_composable_expression_try([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_composable_expression_try");
    std::string_view src = R"(package main

fn fail_or_num(fail: bool) -> i32! {
if fail {
    return error("failure triggered")
}
return 25
}

fn compute(fail: bool) -> i32! {
val := 100 + try fail_or_num(fail)
return val
}

fn main() {
ok_val := try compute(false)
assert(ok_val == 125, "expression try success unwrapping")
}
)";
    auto ast = cfire::frontend::parse_source("test_expr_try.cf", src);
    require(ast.has_value(), ast.has_value() ? "parse test_expr_try.cf" : ast.error());
    if (!ast.has_value()) return;
    auto checked = cfire::frontend::analyze(std::move(*ast));
    require(checked.has_value(), checked.has_value() ? "analyze test_expr_try.cf" : checked.error());
    if (!checked.has_value()) return;
    std::string cpp = cfire::frontend::emit_cpp(*checked);
    require(cpp.contains("cfire::unwrap_val"), "codegen contains statement-expression cfire::unwrap_val");
    require(cpp.contains("std::unexpected"), "codegen contains early return std::unexpected");

    // Compile and execute the generated C++ to verify end-to-end correctness
    auto res = compile_and_run_cpp(cpp, rt_dir, "cfire_expr_try");
    res.assert_ok("expr-try C++ execution");
    std::println("--- PASS: test_composable_expression_try");
}

void test_buildsys_incremental_caching([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_buildsys_incremental_caching");
    ScopedTempDir test_dir("cfire_bs02");
    auto c_file = test_dir.subpath("src") / "fast_calc.c";
    std::ofstream(c_file) << "int fast_add(int a, int b) { return a + b; }\n";

    cfire::build::BuildPlan plan;
    cfire::build::ExternalDepSpec dep;
    dep.name = "fastcalc";
    dep.driver = "CC";
    dep.source = test_dir.path.string();

    auto res1 = cfire::build::build_local_dep(test_dir.path, dep, plan);
    require(res1.has_value(), "first build_local_dep");
    require(std::filesystem::exists(dep.built_archive), "built archive exists");

    // Verify object file stem was disambiguated with relative path hash
    auto obj_dir = test_dir.path / ".cfire" / "cache" / "objs" / "fastcalc";
    bool found_disambiguated_obj = false;
    for (const auto& entry : std::filesystem::directory_iterator(obj_dir)) {
        if (entry.path().extension() == ".o" && entry.path().stem().string().starts_with("fast_calc_")) {
            found_disambiguated_obj = true;
            break;
        }
    }
    require(found_disambiguated_obj, "object file disambiguated with relative path hash");

    // Record archive write time
    auto ar_time1 = std::filesystem::last_write_time(dep.built_archive);

    // Run second build immediately without modifying source
    cfire::build::BuildPlan plan2;
    auto res2 = cfire::build::build_local_dep(test_dir.path, dep, plan2);
    require(res2.has_value(), "second build_local_dep");
    auto ar_time2 = std::filesystem::last_write_time(dep.built_archive);
    require(ar_time1 == ar_time2, "unmodified build.CC dependency skips re-compilation and re-archiving");

    // Test parsing build.Executable in build.cf
    auto build_cf_path = test_dir.path / "build.cf";
    {
        std::ofstream bcf(build_cf_path);
        bcf << R"(package build

import "core:build"

DemoApp := build.Executable("demo-desktop", {
    Entry: "src/main.cf",
    Subsystem: "gui",
    Name: "Demo App",
    BundleId: "com.example.demo",
    Icon: "assets/icon.png",
    Targets: ["native", "wasm"],
})
)";
    }
    auto parsed_bcf = cfire::build::parse_build_cf(build_cf_path);
    require(parsed_bcf.has_value(), "parse_build_cf succeeded");
    require(parsed_bcf->executables.size() == 1, "found 1 executable");
    const auto& exe = parsed_bcf->executables[0];
    require(exe.name == "demo-desktop", "executable name matches");
    require(exe.entry == "src/main.cf", "executable entry matches");
    require(exe.subsystem == "gui", "executable subsystem matches");
    require(exe.app_name == "Demo App", "executable app_name matches");
    require(exe.bundle_id == "com.example.demo", "executable bundle_id matches");
    require(exe.icon == "assets/icon.png", "executable icon matches");
    require(exe.targets.size() == 2 && exe.targets[0] == "native" && exe.targets[1] == "wasm", "executable targets match");

    auto res_target = cfire::build::resolve_build_target(test_dir.path, "", true);
    require(res_target.has_value(), "resolve_build_target succeeded");
    require(res_target->has_wasm_target, "resolve_build_target identified wasm target");
    require(res_target->has_native_target, "resolve_build_target identified native target");
    require(res_target->wasm_html.filename() == "demo-desktop.html", "resolve_build_target wasm html filename matches");
    require(res_target->exe.name == "demo-desktop", "resolve_build_target exe matches");

    std::println("--- PASS: test_buildsys_incremental_caching");
}

void test_error_handling_divergence([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_error_handling_divergence");
    require_sema_error(R"(package main
fn fallible() -> i32! { return 42 }
fn main() {
val := fallible() or err {
    println("logging error: {}", err)
}
println("val is: {}", val)
}
)", "cfire/NON-DIVERGING-OR-BLOCK", "test_bad_or_diverge.cf");

    require_sema_ok(R"(package main
fn fallible() -> i32! { return 42 }
fn run() -> i32 {
val := fallible() or err { return -1 }
return val
}
fn main() {
res := run()
assert(res == 42, "diverging or block valid")
}
)", "test_good_or_diverge.cf");
    std::println("--- PASS: test_error_handling_divergence");
}

void test_subprocess_spawning_and_capture([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_subprocess_spawning_and_capture");
    // Arguments with spaces must be preserved without shell escaping issues
    auto res = cfire::os::command("echo", {"hello world", "arg with spaces"});
    require(res.has_value(), "cfire::os::command echo execution");
    if (res.has_value()) {
        require(res->exit_code == 0, "echo exit code 0");
        require(res->stdout_cf_.contains("hello world arg with spaces"),
            "stdout contains literal argument contents without shell splitting");
    }

    // Spawning nonexistent executable returns error
    auto bad_res = cfire::os::command("/bin/nonexistent_command_xyz", {"foo"});
    require(!bad_res.has_value(), "nonexistent command returns unexpected");
    std::println("--- PASS: test_subprocess_spawning_and_capture");
}

void test_cpp_ast_ingestion_and_overloads([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_cpp_ast_ingestion_and_overloads");
    std::string_view ast_json = R"json({
  "kind": "TranslationUnitDecl",
  "inner": [
{
  "kind": "NamespaceDecl",
  "name": "Math",
  "inner": [
    {
      "kind": "FunctionDecl",
      "name": "add",
      "type": { "qualType": "int (int, int)" }
    },
    {
      "kind": "FunctionDecl",
      "name": "add",
      "type": { "qualType": "double (double, double)" }
    }
  ]
}
  ]
})json";
    std::unordered_map<std::string, cfire::bridge::CppSymbol> syms;
    cfire::bridge::extract_clang_json_symbols(ast_json, syms);

    require(syms.contains("Math::add"), "ClangAstParser extracts namespaced symbol Math::add");
    if (syms.contains("Math::add")) {
        const auto& sym = syms["Math::add"];
        require(sym.name == "add", "symbol name is add");
        require(sym.return_type == "int", "primary overload return type is int");
        require(sym.param_types.size() == 2, "primary overload has 2 params");
        require(sym.overloads.size() == 1, "Math::add captured secondary overload");
        if (!sym.overloads.empty()) {
            require(sym.overloads[0].return_type == "double", "secondary overload return type is double");
        }
    }

    // Verify cache serialization and deserialization preserves overloads
    cfire::bridge::HeaderIndex idx;
    idx.header = "<test_math.h>";
    idx.symbols = syms;
    ScopedTempDir cache_tmp_scope("cfire_cache_tmp");  // hermetic, mkdtemp-backed
    auto cache_tmp = cache_tmp_scope.path / "cfire_bs03_test.idx";
    cfire::bridge::save_cached_index(cache_tmp, idx);

    auto loaded = cfire::bridge::load_cached_index(cache_tmp, "<test_math.h>");
    require(loaded.has_value(), "load_cached_index loaded saved index");
    if (loaded.has_value()) {
        require(loaded->symbols.contains("Math::add"), "loaded cache contains Math::add");
        if (loaded->symbols.contains("Math::add")) {
            const auto& loaded_sym = loaded->symbols.at("Math::add");
            require(loaded_sym.overloads.size() == 1, "loaded cache preserves overloads");
        }
    }
    std::filesystem::remove(cache_tmp);

    // CF-263: ClangAstParser terminates cleanly on spliced non-JSON inside `inner`, handles
    // 200+ nested `inner` arrays in single-pass O(N), and inspect_header isolates stderr warnings.
    {
        std::string_view spliced_ast =
            "{\"kind\":\"TranslationUnitDecl\",\"inner\":[\n1 warning generated.\n{\"kind\":\"VarDecl\",\"name\":\"x\"}]}";
        std::unordered_map<std::string, cfire::bridge::CppSymbol> bad_syms;
        cfire::bridge::ClangAstParser bad_parser(spliced_ast);
        bad_parser.parse(bad_syms);
        require(bad_parser.malformed(), "CF-263: spliced non-JSON inside inner sets malformed() without hanging");

        std::string deep_ast = "{\"kind\":\"TranslationUnitDecl\",\"inner\":[";
        for (int d = 0; d < 200; ++d) {
            deep_ast += "{\"kind\":\"CompoundStmt\",\"inner\":[";
        }
        deep_ast += "{\"kind\":\"NullStmt\"}";
        for (int d = 0; d < 200; ++d) {
            deep_ast += "]}";
        }
        deep_ast += ",{\"kind\":\"NamespaceDecl\",\"name\":\"DeepNS\",\"inner\":[{\"kind\":\"FunctionDecl\",\"name\":\"after_deep\",\"type\":{\"qualType\":\"int (int)\"}}]}]}";
        std::unordered_map<std::string, cfire::bridge::CppSymbol> deep_syms;
        cfire::bridge::ClangAstParser deep_parser(deep_ast);
        deep_parser.parse(deep_syms);
        require(!deep_parser.malformed(), "CF-263: 200-level deep nested inner parses cleanly");
        require(deep_syms.contains("DeepNS::after_deep"), "CF-263: symbol after deep nesting is extracted");
        require(!deep_syms.contains("after_deep"), "CF-264: namespaced C++ function is not registered unqualified");

        // Template FunctionDecl inside FunctionTemplateDecl must not pollute cpp_fn_params with _CharT.
        std::string_view tmpl_ast = R"json({
  "kind": "TranslationUnitDecl",
  "inner": [
    {
      "kind": "NamespaceDecl",
      "name": "std",
      "inner": [
        {
          "kind": "FunctionTemplateDecl",
          "name": "parse",
          "inner": [
            {
              "kind": "FunctionDecl",
              "name": "parse",
              "type": { "qualType": "void (const _CharT *)" }
            }
          ]
        }
      ]
    }
  ]
})json";
        std::unordered_map<std::string, cfire::bridge::CppSymbol> tmpl_syms;
        cfire::bridge::extract_clang_json_symbols(tmpl_ast, tmpl_syms);
        require(!tmpl_syms.contains("parse") && !tmpl_syms.contains("std::parse"),
                "CF-264: template FunctionDecl does not pollute cpp_fn_params");

        // Live inspect_header with a [[deprecated]] warning quoting braces `{ ... }` isolates stderr cleanly.
        ScopedTempDir hdr_scope("cfire_cf263_hdr");
        auto hdr_path = hdr_scope.path / "warn_braces.hpp";
        auto cache_dir = hdr_scope.path / "cache";
        {
            std::ofstream out(hdr_path);
            out << "#pragma once\n"
                << "[[deprecated]] inline int old_helper() { return 41; }\n"
                << "inline int use_old_helper() { return old_helper(); }\n"
                << "inline int clean_after_warn(int x) { return x + 1; }\n";
        }
        auto live_idx = cfire::bridge::inspect_header(
            "warn_braces.hpp",
            {"-I" + hdr_scope.path.string()},
            cache_dir,
            "");
        require(live_idx.has_value(), "CF-263: inspect_header succeeds when header emits brace warning");
        if (live_idx) {
            require(live_idx->symbols.contains("clean_after_warn"),
                    "CF-263: symbols extracted cleanly despite clang warning quoting braces");
        }
    }

    // CF-265 / CF-161: CStrViewHolder wipes its internal buffer on destruction.
    {
        std::string s = "top_secret_passphrase_value_for_wipe_check";
        {
            cfire::CStrViewHolder holder{std::string_view(s)};
            require(std::string_view(holder.get()) == s, "CStrViewHolder holds expected NUL-terminated text");
        }
        // Check zeroing via a placement-new buffer so reading after destruction has well-defined storage lifetime.
        alignas(cfire::CStrViewHolder) unsigned char storage[sizeof(cfire::CStrViewHolder)];
        auto* p = new (storage) cfire::CStrViewHolder(std::string_view("secret_123456"));
        const unsigned char* small_ptr = reinterpret_cast<const unsigned char*>(p->get());
        std::ptrdiff_t off = small_ptr - storage;
        require(off >= 0 && static_cast<std::size_t>(off) < sizeof(storage), "small buffer resides inside holder storage");
        p->~CStrViewHolder();
        bool all_zero = true;
        for (std::size_t i = 0; i < 13; ++i) {
            if (static_cast<const volatile unsigned char*>(storage)[off + i] != 0) {
                all_zero = false;
                break;
            }
        }
        require(all_zero, "CF-265 / CF-161: CStrViewHolder wipes small buffer on destruction");
    }

    std::println("--- PASS: test_cpp_ast_ingestion_and_overloads");
}

void test_parameter_intent_validation([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_parameter_intent_validation");
    std::string_view bad_src = R"(package main
fn compute(forward x: i32) -> i32 {
return x + 1
}
fn main() {}
)";
    auto bad_ast = cfire::frontend::parse_source("test_bad_forward.cf", bad_src);
    require(!bad_ast.has_value(), "expected parser to reject 'forward' parameter intent");
    std::println("--- PASS: test_parameter_intent_validation");
}

void test_cpp_escape_hatch_execution([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_cpp_escape_hatch_execution");
    std::string_view src = R"(package main
fn main() {
cpp {
    int val = 42;
    std::println("cpp escape hatch: {}", val);
}
}
)";
    auto ast = cfire::frontend::parse_source("test_cpp_escape.cf", src);
    require(!ast.has_value(), "inline cpp { ... } block must be rejected");
    if (!ast.has_value()) {
        std::string msg = ast.error();
        require(msg.contains("inline 'cpp { ... }' blocks have been removed from cfire") &&
                msg.contains("import c") && msg.contains("build.CC") && msg.contains("import cpp"),
            std::format("expected migration diagnostic for removed cpp block, got: {}", msg));
    }
    std::println("--- PASS: test_cpp_escape_hatch_execution");
}

void test_http_client_server_and_urls([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_http_client_server_and_urls");
    // A. URL parsing
    auto u_res = cfire::url::parse("http://127.0.0.1:8080/api/items?category=shoes&limit=10#details");
    require(u_res.has_value(), "url.parse valid RFC 3986 URL");
    if (u_res.has_value()) {
        require(u_res->scheme == "http", "url scheme is http");
        require(u_res->host == "127.0.0.1", "url host is 127.0.0.1");
        require(u_res->port == 8080, "url port is 8080");
        require(u_res->path == "/api/items", "url path is /api/items");
        require(u_res->query == "category=shoes&limit=10", "url query parsed");
        require(u_res->fragment == "details", "url fragment is details");
        require(u_res->query_params.size() == 2, "query_params has 2 entries");
        require(u_res->query_params["category"] == "shoes", "query_param category is shoes");
        require(u_res->query_params["limit"] == "10", "query_param limit is 10");
    }

    // B. URL encode / decode
    std::string original = "hello world & foo=bar/baz+100%";
    std::string enc = cfire::url::encode(original);
    require(!enc.contains(" "), "encoded URL does not contain spaces");
    std::string dec = cfire::url::decode(enc);
    require(dec == original, "url.decode roundtrip matches original");

    // C. HTTP Server and Client roundtrip over loopback
    auto srv_res = cfire::http::make_server(0);
    require(srv_res.has_value(), "cfire::http::make_server creation");
    if (srv_res.has_value()) {
        auto port = srv_res->port();
        std::thread srv_th([&]() {
            srv_res->serve_once([](const cfire::http::Request& req) -> cfire::http::Response {
                cfire::http::Response resp;
                resp.status_code = 200;
                resp.status_text = "OK";
                resp.headers["content-type"] = "application/json";
                resp.body = std::format("{{\"method\":\"{}\",\"path\":\"{}\"}}", req.method, req.path);
                return resp;
            });
        });

        std::string target_url = std::format("http://127.0.0.1:{}/api/test", port);
        auto resp_res = cfire::http::get(target_url);
        require(resp_res.has_value(), "cfire::http::get loopback request");
        if (resp_res.has_value()) {
            require(resp_res->status_code == 200, "http response status code 200");
            require(resp_res->is_ok(), "http response is_ok() true");
            require(resp_res->body.contains("\"method\":\"GET\""), "response body reflects GET method");
            require(resp_res->body.contains("\"path\":\"/api/test\""), "response body reflects path");
        }
        if (srv_th.joinable()) {
            srv_th.join();
        }
    }
    std::println("--- PASS: test_http_client_server_and_urls");
}

void test_monadic_type_orthogonality([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_monadic_type_orthogonality");
    std::string_view src = R"(package main

type Item struct {
Name: str?
Score: i32!
Tags: []str?
}

fn main() {
println("monadic types struct check")
}
)";
    auto ast = cfire::frontend::parse_source("test_monadic_types.cf", src);
    require(ast.has_value(), "parse test_monadic_types.cf");
    if (ast.has_value()) {
        auto checked = cfire::frontend::analyze(std::move(*ast));
        require(checked.has_value(), "analyze test_monadic_types.cf");
        if (checked.has_value()) {
            std::string cpp = cfire::frontend::emit_cpp(*checked);
            require(cpp.contains("std::optional<std::string> Name"),
                "struct field 'Name: str?' lowers to std::optional<std::string>");
            require(cpp.contains("std::expected<std::int32_t, cfire::Error> Score"),
                "struct field 'Score: i32!' lowers to std::expected<std::int32_t, cfire::Error>");
            require(cpp.contains("std::vector<std::optional<std::string>> Tags"),
                "struct field 'Tags: []str?' lowers to std::vector<std::optional<std::string>>");

            // End-to-end compile with clang++ to verify C++23 validity
            auto res = compile_and_run_cpp(cpp, rt_dir, "cfire_monadic");
            res.assert_ok("monadic C++ execution");
        }
    }
    std::println("--- PASS: test_monadic_type_orthogonality");
}

void test_structured_concurrency_lifecycle([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_structured_concurrency_lifecycle");
    std::string_view src = R"(package main

fn set_val(mut v: []i32, n: i32) {
v[0] = n
}

fn test_scope_defer() -> i32 {
mut vals: []i32 = [10]
async.scope(workers: 2) |scope| {
    defer set_val(mut vals, 99)
    for i, x in vals {
        scope.spawn |mut vals[i]| {
            vals[i] = 42
        }
    }
}
return vals[0]
}

fn main() {
v := test_scope_defer()
println("final val: {}", v)
}
)";
    auto ast = cfire::frontend::parse_source("test_scope_raii.cf", src);
    require(ast.has_value(), "parse test_scope_raii.cf");
    if (ast.has_value()) {
        auto checked = cfire::frontend::analyze(std::move(*ast));
        require(checked.has_value(), "analyze test_scope_raii.cf");
        if (checked.has_value()) {
            std::string cpp = cfire::frontend::emit_cpp(*checked);
            require(cpp.contains("cfire::async::Scope scope(2);"),
                "async.scope lowers to RAII Scope declaration");
            require(cpp.contains("scope.defer([&] {"),
                "defer inside async.scope routes to scope.defer(...)");
            require(cpp.contains("scope.join_all();"),
                "async.scope block explicitly joins on exit");

            auto res = compile_and_run_cpp(cpp, rt_dir, "cfire_scope");
            res.assert_ok("async.scope binary execution");
            res.assert_contains("final val: 99", "defer in async.scope executed strictly after worker thread task completed");
        }
    }
    std::println("--- PASS: test_structured_concurrency_lifecycle");
}

void test_explicit_borrow_references([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_explicit_borrow_references");
    std::string_view src = R"(package main

fn inspect_views(view_str: str, view_slice: []i32, flags: []bool, mut mut_slice: []i32, move owned: []i32) {
}

fn main() {
}
)";
    auto ast = cfire::frontend::parse_source("test_borrows.cf", src);
    require(ast.has_value(), "parse test_borrows.cf");
    if (ast.has_value()) {
        auto checked = cfire::frontend::analyze(std::move(*ast));
        require(checked.has_value(), "analyze test_borrows.cf");
        if (checked.has_value()) {
            // / read-only parameters are views; `mut` is a reference; `move` takes ownership.
            std::string cpp = cfire::frontend::emit_cpp(*checked);
            require(cpp.contains("cfire::str_ref view_str"), "read-only str parameter lowers to the cfire::str_ref view");
            require(cpp.contains("cfire::slice_ref<std::int32_t> view_slice"), "read-only []i32 parameter lowers to the cfire::slice_ref view");
            require(cpp.contains("const std::vector<bool>& flags"), "[]bool has no contiguous storage and stays a const reference");
            require(cpp.contains("std::vector<std::int32_t>& mut_slice"), "mut []i32 parameter lowers to std::vector<std::int32_t>&");
            require(cpp.contains("std::vector<std::int32_t>&& owned"), "move []i32 parameter lowers to std::vector<std::int32_t>&&");
        }
    }
    std::println("--- PASS: test_explicit_borrow_references");
}

void test_cfg_move_analysis([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_cfg_move_analysis");
    // 1. Re-assignment after move is allowed
    std::string_view src_reassign = R"(package main

fn consume(move s: str) {}

fn test_reassign() {
mut s := "hello"
consume(move s)
s = "world"
consume(move s)
}
)";
    auto ast1 = cfire::frontend::parse_source("test_reassign.cf", src_reassign);
    require(ast1.has_value(), "parse test_reassign.cf");
    if (ast1.has_value()) {
        auto checked = cfire::frontend::analyze(std::move(*ast1));
        require(checked.has_value(), "reassignment after move is permitted");
    }

    // 2. Move in loop body without reassignment is rejected
    std::string_view src_loop_move = R"(package main

fn consume(move s: str) {}

fn test_loop_move() {
s := "loop_item"
for i in [1, 2, 3] {
    consume(move s)
}
}
)";
    auto ast2 = cfire::frontend::parse_source("test_loop_move.cf", src_loop_move);
    require(ast2.has_value(), "parse test_loop_move.cf");
    if (ast2.has_value()) {
        auto checked = cfire::frontend::analyze(std::move(*ast2));
        require(!checked.has_value(), "move in loop body without reassignment must fail");
        if (!checked.has_value()) {
            require(checked.error().contains("cfire/USE-AFTER-MOVE"),
                "loop move error reports cfire/USE-AFTER-MOVE");
        }
    }

    // 3. Move in loop body WITH reassignment is permitted
    std::string_view src_loop_reassign = R"(package main

fn consume(move s: str) {}

fn test_loop_reassign() {
mut s := "initial"
for i in [1, 2, 3] {
    consume(move s)
    s = "reset"
}
}
)";
    auto ast3 = cfire::frontend::parse_source("test_loop_reassign.cf", src_loop_reassign);
    require(ast3.has_value(), "parse test_loop_reassign.cf");
    if (ast3.has_value()) {
        auto checked = cfire::frontend::analyze(std::move(*ast3));
        require(checked.has_value(), "move in loop body with reassignment is permitted");
    }

    // 4. Branch move: move in only one if branch does NOT mark variable moved after if
    std::string_view src_branch_single = R"(package main

fn consume(move s: str) {}

fn test_branch(cond: bool) {
s := "branch"
if cond {
    consume(move s)
}
// s is not definitely moved because else path was not taken
}
)";
    auto ast4 = cfire::frontend::parse_source("test_branch.cf", src_branch_single);
    require(ast4.has_value(), "parse test_branch.cf");
    if (ast4.has_value()) {
        auto checked = cfire::frontend::analyze(std::move(*ast4));
        require(checked.has_value(), "move in only one if branch does not mark variable moved after if");
    }

    // 5. Branch move: move in BOTH branches marks variable moved after if
    std::string_view src_branch_both = R"(package main

fn consume(move s: str) {}

fn test_branch_both(cond: bool) {
s := "branch"
if cond {
    consume(move s)
} else {
    consume(move s)
}
consume(move s) // Error: definitely moved along both branches
}
)";
    auto ast5 = cfire::frontend::parse_source("test_branch_both.cf", src_branch_both);
    require(ast5.has_value(), "parse test_branch_both.cf");
    if (ast5.has_value()) {
        auto checked = cfire::frontend::analyze(std::move(*ast5));
        require(!checked.has_value(), "use after move when moved along both branches must fail");
        if (!checked.has_value()) {
            require(checked.error().contains("cfire/USE-AFTER-MOVE"),
                "move along all divergent branches triggers cfire/USE-AFTER-MOVE");
        }
    }
    std::println("--- PASS: test_cfg_move_analysis");
}

void test_data_encodings_base64_hex_csv([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_data_encodings_base64_hex_csv");
    // 1. Base64
    std::string plain = "hello, cfire!";
    std::string b64 = cfire::base64::encode_str(plain);
    auto dec = cfire::base64::decode_str(b64);
    require(dec.has_value() && *dec == plain, "base64 encode/decode roundtrip");

    // Base64 URL-safe test
    std::string url_plain = "https://example.com/api?q=hello&id=123";
    std::string url_b64 = cfire::base64::encode_str(url_plain, true);
    require(!url_b64.contains('+') && !url_b64.contains('/'), "url_safe base64 contains no + or /");
    auto url_dec = cfire::base64::decode_str(url_b64);
    require(url_dec.has_value() && *url_dec == url_plain, "url_safe base64 decode roundtrip");

    // 2. Hex
    std::string hex_str = cfire::hex::encode_str("cfire");
    require(hex_str == "6366697265", "hex encoding of 'cfire'");
    auto hex_dec = cfire::hex::decode_str(hex_str);
    require(hex_dec.has_value() && *hex_dec == "cfire", "hex decoding roundtrip");

    // 3. CSV RFC 4180 parsing and stringification
    std::string raw_csv = "id,name,notes\n1,\"Alice, Smith\",\"Multi-line\nNote\"\n2,Bob,\"Special \"\"Quotes\"\"\"";
    auto table_res = cfire::csv::parse(raw_csv);
    require(table_res.has_value(), "csv::parse succeeds on valid RFC 4180 CSV");
    const auto& table = *table_res;
    require(table.size() == 3, "csv parsed 3 rows");
    require(table[1][1] == "Alice, Smith", "csv parsed comma within quotes");
    require(table[1][2] == "Multi-line\nNote", "csv parsed embedded newline");
    require(table[2][2] == "Special \"Quotes\"", "csv parsed escaped double quotes");

    std::string serialized = cfire::csv::stringify(table);
    auto table2_res = cfire::csv::parse(serialized);
    require(table2_res.has_value() && *table2_res == table, "csv stringify and re-parse roundtrip");

    // 4. Substring Search Primitives in builtin_methods
    std::string_view sample_path = "/usr/local/include/sqlite/sqlite.h";
    require(cfire::bm::index_of(sample_path, "/") == 0, "index_of first slash");
    require(cfire::bm::index_of(sample_path, "local") == 5, "index_of 'local'");
    require(!cfire::bm::index_of(sample_path, "nonexistent").has_value(), "index_of not found returns nullopt");
    require(cfire::bm::index_of(sample_path, "sqlite", 20) == 26, "index_of with start_pos offset");
    require(cfire::bm::last_index_of(sample_path, "/") == 25, "last_index_of slash");
    require(cfire::bm::last_index_of(sample_path, ".h") == 32, "last_index_of '.h'");
    require(!cfire::bm::last_index_of(sample_path, "missing").has_value(), "last_index_of not found returns nullopt");

    // 5. Numeric Prelude Conversion Constructors (LANG-P0-01)
    double pi_dbl = 3.141592653589793;
    float pi_flt = 3.14159f;
    require(cfire::i32(pi_dbl) == 3, "i32(double)");
    require(cfire::i64(pi_dbl) == 3, "i64(double)");
    require(cfire::u32(100.9) == 100, "u32(double)");
    require(cfire::u64(pi_flt) == 3, "u64(float)");
    require(cfire::f32(42) == 42.0f, "f32(int)");
    require(cfire::f64(42) == 42.0, "f64(int)");
    // T(x) panics when the value doesn't fit; wrapping is explicit.
    require(cfire::wrapping_as<std::int8_t>(300) == 44, "i8 overflow wrapping via wrapping_as");
    require(cfire::wrapping_as<std::uint8_t>(-1) == 255, "u8 underflow wrapping via wrapping_as");
    require(cfire::saturating_as<std::uint8_t>(-1) == 0, "u8 saturating_as clamps at 0");
    require(!cfire::try_as<std::uint8_t>(300).has_value(), "u8 try_as rejects out-of-range values");
    require(cfire::byte(0xFE) == 0xFE, "byte(int)");
    require(cfire::usize(12345) == 12345, "usize(int)");
    require(cfire::isize(-54321) == -54321, "isize(int)");

    // 6. Bitwise Operator Overloads on Imported C / Vendor Enums (LANG-P1-03)
    enum TestBitmask {
        MASK_NONE = 0,
        MASK_READ = 1,
        MASK_WRITE = 2,
        MASK_EXEC = 4
    };
    TestBitmask perms = MASK_READ | MASK_WRITE;
    require((perms & MASK_READ) == MASK_READ, "enum bitwise & check");
    require((perms & MASK_WRITE) == MASK_WRITE, "enum bitwise & check 2");
    require((perms & MASK_EXEC) == 0, "enum bitwise & check missing");
    perms |= MASK_EXEC;
    require((perms & MASK_EXEC) == MASK_EXEC, "enum bitwise |= check");
    perms &= ~MASK_WRITE;
    require((perms & MASK_WRITE) == 0, "enum bitwise &= with ~ check");
    require((perms ^ MASK_READ) == MASK_EXEC, "enum bitwise ^ check");
    // Test mixed enum & integral operations
    TestBitmask mixed = MASK_READ | 4;
    require((mixed & MASK_EXEC) == MASK_EXEC, "enum mixed bitwise | check");
    mixed &= ~1;
    require((mixed & MASK_READ) == 0, "enum mixed bitwise &= check");
    // Test cfire::rt_fmt for enums
    std::string fmt_str = cfire::rt_fmt::Buf{}.lit("perms=").val(perms).str();
    require(fmt_str == "perms=5", "enum rt_fmt formatting check");

    // 7. String & Slice Pointer Offsets and C FFI Interop (LANG-P1-02)
    std::string msg = "Hello, Cfire!";
    const char* p_start = cfire::bm::byte_ptr(msg);
    require(p_start != nullptr && *p_start == 'H', "byte_ptr on std::string");
    char* p_mut = cfire::bm::byte_ptr(msg);
    *p_mut = 'h';
    require(msg[0] == 'h', "byte_ptr mutable char* mutation");
    msg[0] = 'H'; // revert

    const char* p_off = cfire::bm::byte_ptr_at(msg, 7);
    require(std::string_view(p_off) == "Cfire!", "byte_ptr_at valid offset");
    const char* p_neg = cfire::bm::byte_ptr_at(msg, -5);
    require(p_neg == msg.data(), "byte_ptr_at negative offset clamps to 0");
    const char* p_past = cfire::bm::byte_ptr_at(msg, 100);
    require(p_past == msg.data() + msg.size(), "byte_ptr_at past end clamps to end");

    std::vector<int> nums = {10, 20, 30, 40};
    int* p_num = cfire::bm::byte_ptr(nums);
    require(p_num != nullptr && *p_num == 10, "byte_ptr on std::vector");
    int* p_num_off = cfire::bm::byte_ptr_at(nums, 2);
    require(p_num_off != nullptr && *p_num_off == 30, "byte_ptr_at on std::vector");

    // Slice / Vector .data() / .data_ptr() C FFI buffer pointer access (LANG-P1-06)
    int* p_vec_data = nums.data();
    require(p_vec_data != nullptr && *p_vec_data == 10, "nums.data() returns valid element pointer");
    std::span<int> nums_span = nums;
    int* p_span_data = nums_span.data();
    require(p_span_data != nullptr && *p_span_data == 10, "nums_span.data() returns valid element pointer");

    std::println("--- PASS: test_data_encodings_base64_hex_csv");
}

void test_relocatable_cmake_ejection([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_relocatable_cmake_ejection");
    ScopedTempDir tmp_eject_scope("cfire_tmp_eject");  // hermetic, mkdtemp-backed
    auto tmp_eject = tmp_eject_scope.path / "cfire_relocatable_eject";
    std::filesystem::remove_all(tmp_eject);
    auto ej = cfire::build::eject_cmake("examples/08-multi-pkg-cc-build/main.cf", rt_dir, tmp_eject);
    require(ej.has_value(), "eject_cmake for 08-multi-pkg-cc-build");
    require(std::filesystem::exists(tmp_eject / "vendor" / "FastCRC" / "fastcrc.c"),
        "vendor companion tree FastCRC mirrored into ejected folder");
    auto cmake_content = cfire::build::read_file_text(tmp_eject / "CMakeLists.txt");
    require(cmake_content.has_value() && cmake_content->contains("vendor/FastCRC/fastcrc.c"),
        "CMakeLists.txt references relocatable vendor relative path");

    // Test CMake configure if cmake binary exists on system
    int cmake_check = 0;
    auto _cmake_out = cfire::bridge::run_command_capture("which cmake", cmake_check);
    (void)_cmake_out;
    if (cmake_check == 0) {
        int build_rc = 0;
        std::string cmd = std::format("cmake -S \"{}\" -B \"{}/build\" && cmake --build \"{}/build\"",
            tmp_eject.string(), tmp_eject.string(), tmp_eject.string());
        std::string build_out = cfire::bridge::run_command_capture(cmd, build_rc);
        require(build_rc == 0, std::format("ejected CMake project builds standalone: {}", build_out));
    }
    // Pure C11 adaptive eject (default backend=auto)
    {
        auto c11_eject = tmp_eject_scope.path / "cfire_c11_eject";
        auto ej_c = cfire::build::eject_cmake("examples/07-types-match-map/main.cf", rt_dir, c11_eject);
        require(ej_c.has_value() && *ej_c == "c", "pure .cf eject_cmake selects C11 backend");
        require(std::filesystem::exists(c11_eject / "main.c"), "C11 eject writes main.c");
        require(!std::filesystem::exists(c11_eject / "main.cpp"), "C11 eject does not write main.cpp");
        require(std::filesystem::exists(c11_eject / "cfire_c11_rt.h"), "C11 eject copies cfire_c11_rt.h");
        auto cm_c = cfire::build::read_file_text(c11_eject / "CMakeLists.txt");
        require(cm_c.has_value() && cm_c->contains("CMAKE_C_STANDARD 11") && cm_c->contains("add_executable(app main.c)"),
            "C11 eject CMakeLists.txt sets CMAKE_C_STANDARD 11 and builds main.c");
        if (cmake_check == 0) {
            int build_rc = 0;
            std::string cmd = std::format("cmake -S \"{}\" -B \"{}/build\" && cmake --build \"{}/build\" && \"{}/build/app\"",
                c11_eject.string(), c11_eject.string(), c11_eject.string(), c11_eject.string());
            std::string build_out = cfire::bridge::run_command_capture(cmd, build_rc);
            require(build_rc == 0, std::format("ejected C11 CMake project builds & runs standalone: {}", build_out));
        }
        std::filesystem::remove_all(c11_eject);
    }

    // Forced C++23 eject (--backend=cpp)
    {
        struct BackendModeGuard {
            std::string saved = cfire::build::g_backend_mode;
            ~BackendModeGuard() { cfire::build::g_backend_mode = saved; }
        } guard;
        cfire::build::g_backend_mode = "cpp";
        auto cpp_eject = tmp_eject_scope.path / "cfire_cpp_eject";
        auto ej_cpp = cfire::build::eject_cmake("examples/07-types-match-map/main.cf", rt_dir, cpp_eject);
        require(ej_cpp.has_value() && *ej_cpp == "cpp", "forced --backend=cpp eject selects C++23");
        require(std::filesystem::exists(cpp_eject / "main.cpp"), "C++23 eject writes main.cpp");
        require(!std::filesystem::exists(cpp_eject / "main.c"), "C++23 eject does not write main.c");
        auto cm_cpp = cfire::build::read_file_text(cpp_eject / "CMakeLists.txt");
        require(cm_cpp.has_value() && cm_cpp->contains("add_executable(app main.cpp)"),
            "C++23 eject CMakeLists.txt builds main.cpp");
        std::filesystem::remove_all(cpp_eject);
    }

    std::filesystem::remove_all(tmp_eject);
    std::println("--- PASS: test_relocatable_cmake_ejection");
}

void test_variant_pattern_matching([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_variant_pattern_matching");
    std::string_view src = R"(package main

type Item enum {
Named(str)
Empty
}

fn consume_variant(move it: Item) -> str {
match move it {
    Named(val) => {
        return move val
    }
    Empty => {
        return "empty"
    }
}
}

fn main() {
}
)";
    auto ast = cfire::frontend::parse_source("test_match_move.cf", src);
    require(ast.has_value(), std::format("parse match move item: {}", ast ? "" : ast.error()));
    if (ast) {
        auto checked = cfire::frontend::analyze(std::move(*ast));
        require(checked.has_value(), std::format("analyze match move item: {}", checked ? "" : checked.error()));
        if (checked) {
            std::string cpp = cfire::frontend::emit_cpp(*checked);
            require(cpp.contains("std::get_if<Item::_Named>(&_target._v)"),
                "match move emits std::get_if for variant");
            require(cpp.contains("auto&& val = std::move(_p->_0);"),
                "match move binds payload as rvalue reference with std::move");
            require(cpp.contains("auto&& _target = std::move(it);"),
                "match receives std::move(it)");
        }
    }
    std::println("--- PASS: test_variant_pattern_matching");
}

void test_mutation_exclusivity_path_alias([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_mutation_exclusivity_path_alias");
    // 1. Conflicting projection path: mut pt.x, pt.x -> ERROR
    std::string_view src_conflict = R"(package main

type Point struct {
x: i32
y: i32
}

fn update(mut a: i32, b: i32) {}

fn run_test() {
mut pt := Point{x: 1, y: 2}
update(mut pt.x, pt.x)
}
)";
    auto ast1 = cfire::frontend::parse_source("test_alias_conflict.cf", src_conflict);
    require(ast1.has_value(), std::format("parse test_alias_conflict.cf: {}", ast1 ? "" : ast1.error()));
    if (ast1) {
        auto chk = cfire::frontend::analyze(std::move(*ast1));
        require(!chk.has_value(), "aliasing mut pt.x with pt.x must fail");
        if (!chk) {
            require(chk.error().contains("cfire/MUT-ALIAS"),
                "projection aliasing reports cfire/MUT-ALIAS");
        }
    }

    // 2. Conflicting root with child: mut pt, pt.x -> ERROR
    std::string_view src_root_conflict = R"(package main

type Point struct {
x: i32
y: i32
}

fn update_pt(mut p: Point, v: i32) {}

fn run_test() {
mut pt := Point{x: 1, y: 2}
update_pt(mut pt, pt.x)
}
)";
    auto ast2 = cfire::frontend::parse_source("test_root_conflict.cf", src_root_conflict);
    require(ast2.has_value(), std::format("parse test_root_conflict.cf: {}", ast2 ? "" : ast2.error()));
    if (ast2) {
        auto chk = cfire::frontend::analyze(std::move(*ast2));
        require(!chk.has_value(), "aliasing mut pt with pt.x must fail");
        if (!chk) {
            require(chk.error().contains("cfire/MUT-ALIAS"),
                "root with child projection reports cfire/MUT-ALIAS");
        }
    }

    // 3. Sibling non-overlapping paths: mut pt.x, pt.y -> OK
    std::string_view src_siblings = R"(package main

type Point struct {
x: i32
y: i32
}

fn swap_coords(mut a: i32, b: i32) {}

fn run_test() {
mut pt := Point{x: 1, y: 2}
swap_coords(mut pt.x, pt.y)
}
)";
    auto ast3 = cfire::frontend::parse_source("test_siblings.cf", src_siblings);
    require(ast3.has_value(), std::format("parse test_siblings.cf: {}", ast3 ? "" : ast3.error()));
    if (ast3) {
        auto chk = cfire::frontend::analyze(std::move(*ast3));
        require(chk.has_value(), "distinct non-overlapping sibling projections are permitted");
    }
    std::println("--- PASS: test_mutation_exclusivity_path_alias");
}

void test_preprocessor_macro_injection([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_preprocessor_macro_injection");
    // 1. Legacy @define(...) on import is retired with cfire/RETIRED-API.
    std::string_view retired_src = R"(package main

import cpp "stb_image.h" @define("STB_IMAGE_IMPLEMENTATION") @define("BUFFER_SIZE", "4096")

fn main() {}
)";
    auto diags = cfire::analysis::check_source("test_macro_def.cf", retired_src);
    bool has_retired_code = false;
    for (const auto& d : diags) {
        if (d.code == "cfire/RETIRED-API" && d.message.contains("build.cf")) {
            has_retired_code = true;
            break;
        }
    }
    require(has_retired_code, "retired @define emits cfire/RETIRED-API mentioning build.cf");

    // 2. BuildPlan defines & extra_defines emit deterministic -D flags and track impl defines.
    cfire::build::BuildPlan plan;
    plan.defines = {"STB_IMAGE_IMPLEMENTATION", "BUFFER_SIZE=4096"};
    plan.extra_defines = {"EXTRA_FLAG=1"};
    auto res = cfire::build::resolve_plan_defines(plan);
    require(res.has_value(), "valid BuildPlan defines resolve cleanly");
    require(plan.has_impl_define, "IMPLEMENTATION define disables C++ TU sharding safely");
    auto has_cflag = [&](std::string_view flag) {
        return std::find(plan.cflags.begin(), plan.cflags.end(), flag) != plan.cflags.end();
    };
    require(has_cflag("-DSTB_IMAGE_IMPLEMENTATION"), "flag-only define emits -DNAME");
    require(has_cflag("-DBUFFER_SIZE=4096"), "key=value define emits -DNAME=VALUE");
    require(has_cflag("-DEXTRA_FLAG=1"), "CLI extra define emits -DNAME=VALUE");

    // 3. Invalid C macro identifier in BuildPlan is rejected.
    cfire::build::BuildPlan bad_plan;
    bad_plan.defines = {"1BAD_MACRO=1"};
    auto bad_res = cfire::build::resolve_plan_defines(bad_plan);
    require(!bad_res.has_value(), "invalid C macro key in BuildPlan is rejected");
    std::println("--- PASS: test_preprocessor_macro_injection");
}

void test_regex_matching_and_captures([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_regex_matching_and_captures");
    auto sv = [](std::string_view s) { return cfire_str_view{s.data(), s.size()}; };
    cfire_regex_t re = nullptr;
    cfire_error err{};
    require(cfire_regex_compile(sv(R"(\d+)"), &re, &err) == CFIRE_OK && re != nullptr, "compile valid regex");
    if (re) {
        require(cfire_regex_is_match(re, sv("user 1234 active")), "regex is_match positive");
        require(!cfire_regex_is_match(re, sv("user inactive")), "regex is_match negative");
        cfire_owned_str first{};
        require(cfire_regex_find(re, sv("id: 42, count: 99"), &first) &&
                std::string_view(first.ptr, first.len) == "42", "regex find first match");
        cfire_owned_str_free(&first);
        cfire_owned_str* items = nullptr;
        size_t count = 0;
        require(cfire_regex_find_all(re, sv("10 items, 20 boxes, 30 pallets"), &items, &count) == CFIRE_OK &&
                count == 3 &&
                std::string_view(items[0].ptr, items[0].len) == "10" &&
                std::string_view(items[1].ptr, items[1].len) == "20" &&
                std::string_view(items[2].ptr, items[2].len) == "30",
            "regex find_all matches");
        cfire_regex_str_list_free(items, count);
        cfire_owned_str replaced = cfire_regex_replace_all(re, sv("width: 100, height: 200"), sv("0"));
        require(std::string_view(replaced.ptr, replaced.len) == "width: 0, height: 0", "regex replace_all");
        cfire_owned_str_free(&replaced);
        cfire_regex_free(re);
    }
    cfire_regex_t bad = nullptr;
    cfire_error bad_err{};
    require(cfire_regex_compile(sv("[unclosed-group"), &bad, &bad_err) != CFIRE_OK, "compile invalid regex returns error");
    cfire_error_free(&bad_err);

    cfire_regex_t re_alpha = nullptr;
    require(cfire_regex_compile(sv(R"(^[a-zA-Z]+$)"), &re_alpha, &err) == CFIRE_OK && re_alpha != nullptr, "compile alpha regex");
    if (re_alpha) {
        require(cfire_regex_is_match(re_alpha, sv("CfireLanguage")), "regex alpha is_match helper");
        cfire_regex_free(re_alpha);
    }
    cfire_regex_t re_ws = nullptr;
    require(cfire_regex_compile(sv(R"(\s+)"), &re_ws, &err) == CFIRE_OK && re_ws != nullptr, "compile ws regex");
    if (re_ws) {
        cfire_owned_str r_quick = cfire_regex_replace_all(re_ws, sv("apple   banana   orange"), sv(" "));
        require(std::string_view(r_quick.ptr, r_quick.len) == "apple banana orange", "regex replace_all helper");
        cfire_owned_str_free(&r_quick);
        cfire_regex_free(re_ws);
    }
    std::println("--- PASS: test_regex_matching_and_captures");
}

void test_collections_and_in_place_sort([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_collections_and_in_place_sort");
    // 1. Set[T]
    cfire::collections::Set<std::string> set;
    require(set.empty(), "set starts empty");
    require(set.insert("alpha"), "set insert new key");
    require(!set.insert("alpha"), "set insert duplicate returns false");
    require(set.size() == 1, "set size is 1");
    require(set.contains("alpha"), "set contains existing key");
    require(!set.contains("beta"), "set does not contain missing key");
    require(set.remove("alpha"), "set remove key returns true");
    require(!set.contains("alpha"), "set removed key no longer present");

    // 2. PriorityQueue[T] (Max-Heap)
    cfire::collections::PriorityQueue<int> pq;
    pq.push(20);
    pq.push(50);
    pq.push(10);
    pq.push(30);
    require(pq.size() == 4, "priority queue size is 4");
    require(pq.peek() == 50, "priority queue top is max element");
    require(pq.pop() == 50, "pop max element 50");
    require(pq.pop() == 30, "pop next element 30");
    require(pq.pop() == 20, "pop next element 20");
    require(pq.pop() == 10, "pop final element 10");
    require(pq.pop() == std::nullopt, "pop from empty queue returns nullopt");

    // 3. Deque[T] (Double-ended queue)
    cfire::collections::Deque<int> dq;
    dq.push_back(20);
    dq.push_front(10);
    dq.push_back(30);
    require(dq.length() == 3, "deque length is 3");
    require(dq.get(0) == 10 && dq.get(1) == 20 && dq.get(2) == 30, "deque indexing order");
    require(dq.get(-1) == std::nullopt && dq.get(99) == std::nullopt, "deque get out of bounds returns nullopt");
    require(dq.front() == 10 && dq.back() == 30, "deque front and back");
    require(dq.pop_front() == 10, "pop_front yields 10");
    require(dq.pop_back() == 30, "pop_back yields 30");
    require(dq.pop_back() == 20, "pop_back yields 20");
    require(dq.pop_front() == std::nullopt && dq.front() == std::nullopt && dq.back() == std::nullopt, "empty deque returns nullopt");
    require(dq.is_empty(), "deque is_empty after draining");

    // 4. In-Place Sorting & Binary Search
    std::vector<int> vals = {42, 12, 88, 3, 55, 19};
    cfire::sort::slice(vals);
    require(vals == std::vector<int>{3, 12, 19, 42, 55, 88}, "sort.slice sorts in ascending order");

    auto pos = cfire::sort::binary_search(std::span<const int>(vals), 42);
    require(pos.has_value() && *pos == 3, "sort.binary_search finds existing key");
    auto missing = cfire::sort::binary_search(std::span<const int>(vals), 50);
    require(!missing.has_value(), "sort.binary_search returns nullopt on missing element");
    std::println("--- PASS: test_collections_and_in_place_sort");
}

void test_generic_call_disambiguation([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_generic_call_disambiguation");
    std::string_view src = R"(package main

fn pair[T, U](a: T, b: U) -> T {
return a
}

fn test_generics() {
p := pair[i32, str](42, "hello")
s := pair[[]i32, bool]([1, 2], true)
}

fn main() {}
)";
    auto ast = cfire::frontend::parse_source("test_multi_generics.cf", src);
    require(ast.has_value(), std::format("parse multi-argument generic calls f[T, U](args): {}", ast ? "" : ast.error()));
    if (ast) {
        auto checked = cfire::frontend::analyze(std::move(*ast));
        require(checked.has_value(), "analyze multi-argument generic calls");
        if (checked) {
            std::string cpp = cfire::frontend::emit_cpp(*checked);
            require(cpp.contains("pair<std::int32_t, std::string>(42, \"hello\")"),
                "codegen lowers multi-type generic call f<T1, T2>(args)");
            require(cpp.contains("pair<std::vector<std::int32_t>, bool>("),
                "codegen lowers compound-type generic call with slice type arg");
        }
    }
    std::println("--- PASS: test_generic_call_disambiguation");
}

void test_time_durations_and_calendar([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_time_durations_and_calendar");
    auto d5 = cfire::time::Duration::from_secs(5);
    require(d5.millis() == 5000, "Duration millis");
    require(d5.micros() == 5000000, "Duration micros");
    require(d5.nanos == 5000000000LL, "Duration nanos");

    auto d_sum = cfire::time::Duration::from_millis(250) + cfire::time::Duration::from_millis(750);
    require(d_sum.millis() == 1000, "Duration operator+");
    require(d_sum == cfire::time::Duration::from_secs(1), "Duration equality");

    auto now = cfire::time::now();
    require(now.unix_seconds() > 1700000000LL, "time.now() unix_seconds");

    auto t1 = cfire::time::from_unix_seconds(1700000000LL);
    auto formatted = t1.format_rfc3339();
    require(formatted == "2023-11-14T22:13:20Z", "format_rfc3339 matches expected");

    auto parsed = cfire::time::parse_rfc3339("2023-11-14T22:13:20Z");
    require(parsed.has_value(), "parse_rfc3339 roundtrip succeeds");
    if (parsed) {
        require(parsed->unix_seconds() == 1700000000LL, "parsed timestamp matches original");
        require(parsed->year() == 2023, "calendar breakdown year");
        require(parsed->month() == 11, "calendar breakdown month");
        require(parsed->day() == 14, "calendar breakdown day");
        require(parsed->hour() == 22, "calendar breakdown hour");
        require(parsed->minute() == 13, "calendar breakdown minute");
        require(parsed->second() == 20, "calendar breakdown second");
    }

    auto bad_parse = cfire::time::parse_rfc3339("invalid-timestamp-string");
    require(!bad_parse.has_value(), "parse_rfc3339 returns error on malformed string");
    std::println("--- PASS: test_time_durations_and_calendar");
}

void test_structured_logging_json_and_text([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_structured_logging_json_and_text");
    auto res = run_cfire_source(R"CF(package main
import "core:log"
fn main() {
    log.set_level(log.Level::Debug)
    log.set_format(log.Format::Json)
    log.info("user logged in", "user_id", "42", "tenant", "prod")
    log.set_format(log.Format::Text)
    log.debug("debugging details", "status", "ok")
    log.warn("resource approaching limit", "usage_pct", "85")
    log.error("service unreachable", "host", "backend.local")
}
)CF", "log_json_text");
    res.assert_ok("core:log JSON and Text run cleanly");
    require(res.output.contains("user logged in") && res.output.contains("\"user_id\":\"42\""), "log JSON emitted");
    require(res.output.contains("debugging details") && res.output.contains("service unreachable"), "log Text emitted");
    std::println("--- PASS: test_structured_logging_json_and_text");
}

void test_shared_library_dynamic_linking([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_shared_library_dynamic_linking");
    ScopedTempDir tmp_shared_scope("cfire_tmp_shared_dir");  // hermetic, mkdtemp-backed
    auto tmp_shared_dir = tmp_shared_scope.path / "cfire_shared_test";
    std::filesystem::remove_all(tmp_shared_dir);
    std::filesystem::create_directories(tmp_shared_dir / "vendor" / "sharedlib");

    {
        std::ofstream c_out(tmp_shared_dir / "vendor" / "sharedlib" / "shared_math.c");
        c_out << "int add_numbers(int a, int b) { return a + b; }\n";
    }

    cfire::build::BuildPlan plan;
    cfire::build::ExternalDepSpec dep;
    dep.name = "shared_math";
    dep.driver = "CC";
    dep.source = "vendor/sharedlib";
    dep.is_shared = true;

    auto res = cfire::build::build_local_dep(tmp_shared_dir, dep, plan);
    require(res.has_value(), std::format("build_local_dep produces shared library: {}", res ? "" : res.error()));
    require(dep.is_shared, "dep.is_shared confirmed");
    require(!dep.built_archive.empty(), "built_archive path populated");
#if defined(__APPLE__)
    require(dep.built_archive.ends_with(".dylib"), "macOS produces .dylib");
#else
    require(dep.built_archive.ends_with(".so"), "Linux produces .so");
#endif
    bool has_rpath = false;
    for (const auto& f : plan.ldflags) {
        if (f.starts_with("-Wl,-rpath,")) {
            has_rpath = true;
            break;
        }
    }
    require(has_rpath, "automatic -Wl,-rpath added to plan.ldflags for shared library");
    std::println("--- PASS: test_shared_library_dynamic_linking");
}

void test_multi_return_tuples_and_destructuring([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_multi_return_tuples_and_destructuring");
    // 1. Parsing & Codegen of Multi-Return Tuple and Destructuring
    std::string_view src = R"(package main

fn coords() -> (f64, f64)! {
return (10.5, 20.5)
}

fn main() {
(x, y) := try coords()
mut a := 0.0
mut b := 0.0
(a, b) = (x, y)
}
)";
    auto ast = cfire::frontend::parse_source("test_tuples.cf", src);
    require(ast.has_value(), std::format("parse tuple syntax: {}", ast ? "" : ast.error()));
    if (ast) {
        auto checked = cfire::frontend::analyze(std::move(*ast));
        require(checked.has_value(), "analyze tuple syntax");
        if (checked) {
            std::string cpp = cfire::frontend::emit_cpp(*checked);
            require(cpp.contains("auto coords() -> std::expected<std::tuple<double, double>, cfire::Error>"),
                "codegen lowers multi-return tuple to std::expected<std::tuple<...>>");
            require(cpp.contains("return std::make_tuple(10.5, 20.5);"),
                "codegen lowers tuple literal to std::make_tuple");
            require(cpp.contains("auto [x, y] ="),
                "codegen lowers deconstructing var decl to C++23 structured binding");
            require(cpp.contains("std::tie(a, b) = std::make_tuple(x, y);"),
                "codegen lowers deconstructing assign to std::tie");
        }
    }

    // 2. Deprecation warning for 'out' parameters
    // `out` is not a parameter intent any more (multi-return tuples replace it).
    require(!cfire::frontend::parse_source("test_out_param.cf", "package main\nfn legacy_div(num: i32, denom: i32, out rem: i32) -> i32 {\n    return num / denom\n}\nfn main() {}\n").has_value(),
        "out parameter intent no longer parses");
    std::println("--- PASS: test_multi_return_tuples_and_destructuring");
}

void test_filesystem_streaming_and_paths([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_filesystem_streaming_and_paths");
    // 1. Path decomposition helpers
    require(cfire::fs::dirname("/usr/local/bin/cfire") == "/usr/local/bin", "fs.dirname");
    require(cfire::fs::basename("/usr/local/bin/cfire") == "cfire", "fs.basename");
    require(cfire::fs::extension("/usr/local/bin/cfire.tar.gz") == ".gz", "fs.extension");
    require(cfire::fs::extension("source.cf") == ".cf", "fs.extension .cf");

    // 2. Streaming File open, write, seek, tell, read, flush, close
    ScopedTempDir tmp_file_scope("cfire_tmp_file");  // hermetic, mkdtemp-backed
    auto tmp_file = tmp_file_scope.path / "cfire_stream_test.txt";
    std::filesystem::remove(tmp_file);

    auto file_res = cfire::fs::open(tmp_file, cfire::fs::OpenMode::Write);
    require(file_res.has_value(), "fs.open for write");
    if (file_res) {
        auto& f = *file_res;
        require(f.is_open(), "file is open");
        auto w1 = f.write_text("Hello Streaming World!\nLine 2.");
        require(w1.has_value() && *w1 > 0, "file.write_text");
        auto fl = f.flush();
        require(fl.has_value(), "file.flush");
        f.close();
        require(!f.is_open(), "file closed");
    }

    // Reopen for read and seek
    auto r_res = cfire::fs::open(tmp_file, cfire::fs::OpenMode::Read);
    require(r_res.has_value(), "fs.open for read");
    if (r_res) {
        auto& f = *r_res;
        auto t0 = f.tell();
        require(t0.has_value() && *t0 == 0, "file.tell at start");

        // Seek to offset 6 ("Streaming")
        auto s1 = f.seek(6, cfire::fs::SeekWhence::Start);
        require(s1.has_value() && *s1 == 6, "file.seek Start");

        std::vector<uint8_t> chunk(9);
        auto n_read = f.read_into(chunk);
        require(n_read.has_value() && *n_read == 9, "file.read_into 9 bytes");
        std::string word(reinterpret_cast<const char*>(chunk.data()), chunk.size());
        require(word == "Streaming", "file chunk content matches");

        // Seek back to start and read_bytes
        auto s0 = f.seek(0, cfire::fs::SeekWhence::Start);
        require(s0.has_value() && *s0 == 0, "file.seek to 0");
        auto all_bytes = f.read_bytes();
        require(all_bytes.has_value(), "file.read_bytes");
        std::string all_str(reinterpret_cast<const char*>(all_bytes->data()), all_bytes->size());
        require(all_str == "Hello Streaming World!\nLine 2.", "file.read_bytes content matches");

        // Seek to start and test read_exact, read_text_until, read_lines
        (void)f.seek(0, cfire::fs::SeekWhence::Start);
        auto exact5 = f.read_exact(5);
        require(exact5.has_value() && cfire::to_str(*exact5) == "Hello", "file.read_exact(5) == Hello");
        auto until_nl = f.read_text_until("\n");
        require(until_nl.has_value() && *until_nl == " Streaming World!\n", "file.read_text_until('\\n')");
        (void)f.seek(0, cfire::fs::SeekWhence::Start);
        auto lines = f.read_lines();
        require(lines.has_value() && lines->size() == 2 && (*lines)[0] == "Hello Streaming World!" && (*lines)[1] == "Line 2.",
            "file.read_lines() returns 2 lines");
        f.close();
    }

    // 3. Test one-shot fs helpers: is_file, is_dir, file_size, append_text, append_bytes, copy_file
    require(cfire::fs::is_file(tmp_file), "fs.is_file(tmp_file)");
    require(!cfire::fs::is_dir(tmp_file), "!fs.is_dir(tmp_file)");
    require(cfire::fs::is_dir(std::filesystem::temp_directory_path()), "fs.is_dir(temp_directory_path)");
    require(cfire::fs::append_text(tmp_file, "\nLine 3.").has_value(), "fs.append_text");
    ScopedTempDir copy_path_scope("cfire_copy_path");  // hermetic, mkdtemp-backed
    auto copy_path = copy_path_scope.path / "cfire_stream_copy.txt";
    require(cfire::fs::copy_file(tmp_file, copy_path).has_value(), "fs.copy_file");
    auto sz = cfire::fs::file_size(copy_path);
    require(sz.has_value() && *sz == 38, "fs.file_size matches appended length");
    std::filesystem::remove(copy_path);
    std::filesystem::remove(tmp_file);
    std::println("--- PASS: test_filesystem_streaming_and_paths");
}

void test_json_dynamic_dom_and_serializer([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_json_dynamic_dom_and_serializer");
    // 1. String escaping
    std::string raw_esc = "quote: \", backslash: \\, newline: \n, tab: \t";
    std::string escaped = cfire::json::escape_string(raw_esc);
    require(escaped.contains("\\\""), "escaped quote");
    require(escaped.contains("\\\\"), "escaped backslash");
    require(escaped.contains("\\n"), "escaped newline");
    require(escaped.contains("\\t"), "escaped tab");

    // 2. Dynamic JSON DOM parsing
    std::string json_input = R"({
        "service": "cfire-auth",
        "version": 2,
        "rate_limit": 1500.5,
        "active": true,
        "metadata": null,
        "tags": ["core", "security", "p2"],
        "config": {
            "timeout_ms": 5000,
            "domain": "auth.internal"
        }
    })";

    auto dom_res = cfire::json::parse_dynamic(json_input);
    require(dom_res.has_value(), std::format("parse_dynamic: {}", dom_res ? "" : dom_res.error().message()));
    if (dom_res) {
        const auto& root = *dom_res;
        require(root.is_object(), "root is object");
        require(root["service"].is_string() && root["service"].as_str() == "cfire-auth", "get string");
        require(root["version"].is_int() && root["version"].as_int() == 2, "get int");
        require(root["rate_limit"].is_float() && std::abs(root["rate_limit"].as_float() - 1500.5) < 0.001, "get float");
        require(root["active"].is_bool() && root["active"].as_bool() == true, "get bool");
        require(root["metadata"].is_null(), "get null");

        auto tags = root["tags"];
        require(tags.is_array() && tags.size() == 3, "tags is array of size 3");
        require(tags[0].as_str() == "core", "tags[0] == core");
        require(tags[2].as_str() == "p2", "tags[2] == p2");

        auto cfg = root["config"];
        require(cfg.is_object(), "nested config is object");
        require(cfg["timeout_ms"].as_int() == 5000, "nested config timeout_ms");
        require(cfg["domain"].as_str() == "auth.internal", "nested config domain");

        // Dynamic stringify roundtrip
        std::string serialized = cfire::json::stringify_dynamic(root);
        auto re_parsed = cfire::json::parse_dynamic(serialized);
        require(re_parsed.has_value(), "re-parse serialized dynamic json");
        if (re_parsed) {
            require((*re_parsed)["service"].as_str() == "cfire-auth", "roundtrip value match");
            require((*re_parsed)["tags"].size() == 3, "roundtrip array size match");
        }
    }
    std::println("--- PASS: test_json_dynamic_dom_and_serializer");
}

void test_variable_declarations_unification([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_variable_declarations_unification");
    // 1. Canonical package-level & local declarations
    std::string_view src_canonical = R"(package main

app_name := "SapphireServer"
mut port := 8080
max_conn: i32 = 1000
mut is_ready: bool = true

fn test_vars() -> i64 {
x := 10
mut y := 20
name: str = "cfire"
mut count: i64 = 99
if name == "" {
    return 0
}
if is_ready && max_conn > 0 {
    return i64(x) + i64(y) + count + port + app_name.length()
}
return 0
}
fn main() {
    println("{}", test_vars())
}
)";
    auto ast = cfire::frontend::parse_source("test_canonical_vars.cf", src_canonical);
    require(ast.has_value(), std::format("parse canonical package and local vars: {}", ast ? "" : ast.error()));
    if (ast) {
        auto checked = cfire::frontend::analyze(std::move(*ast));
        require(checked.has_value(), "analyze canonical vars");
        if (checked) {
            require(checked->warnings.empty(), "canonical declarations emit zero warnings");
            std::string cpp = cfire::frontend::emit_cpp(*checked);
            require(cpp.contains("inline const std::string app_name = \"SapphireServer\";"), "codegen package const inferred var");
            require(cpp.contains("inline std::int64_t port = 8080;"), "codegen package mut inferred var");
            require(cpp.contains("inline const std::int32_t max_conn = 1000;"), "codegen package const typed var");
            require(cpp.contains("inline bool is_ready = true;"), "codegen package mut typed var");
        }
    }

    // 2.: `var` is an identifier, not a declaration keyword.
    require(!cfire::frontend::parse_source("test_deprecated_var.cf", "package main\nvar global_legacy = 123\n").has_value(),
        "`var x = ...` is not a declaration form");
    std::println("--- PASS: test_variable_declarations_unification");
}

void test_recursive_package_resolution([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_recursive_package_resolution");
    ScopedTempDir tmp_ws("cfire_recursive_pkg");

    // pkg_b contains a C library dependency in its sibling build.cf
    tmp_ws.file("pkg_b/pkg_b.cf", R"(package pkg_b
pub fn helper_b() -> i32 { return 42 }
)");
    tmp_ws.file("pkg_b/build.cf", R"(package build
helper_lib := build.CC("helper_c", {
Sources: ["helper.c"]
})
)");
    tmp_ws.file("pkg_b/helper.c", "int helper_c_fn() { return 100; }\n");

    // pkg_a imports pkg_b
    tmp_ws.file("pkg_a/pkg_a.cf", R"(package pkg_a
import "../pkg_b"
pub fn helper_a() -> i32 { return pkg_b.helper_b() + 1 }
)");

    // root main.cf imports pkg_a
    auto main_cf = tmp_ws.file("main.cf", R"(package main
import "./pkg_a"
fn main() -> i32 { return pkg_a.helper_a() }
)");

    auto res = cfire::build::analyze_and_emit(main_cf, rt_dir, false);
    require(res.has_value(), std::format("analyze_and_emit recursive packages: {}", res ? "" : res.error()));
    if (res) {
        const auto& plan = res->second;
        bool found_b_dep = false;
        for (const auto& dep : plan.external_deps) {
            if (dep.name == "helper_lib") found_b_dep = true;
        }
        require(found_b_dep, "subpackage build.cf external dependency aggregated into root build plan");
    }
    std::println("--- PASS: test_recursive_package_resolution");
}

void test_pre_build_codegen_hooks([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_pre_build_codegen_hooks");
    ScopedTempDir tmp_hook_ws("cfire_prebuild_hook");

    // build.cf declaring pre-build Command
    tmp_hook_ws.file("build.cf", R"(package build
gen_hook := build.Command("/bin/sh", {
Args: ["-c", "echo 'package main' > generated.cf && echo 'fn gen_code() -> i32 { return 777 }' >> generated.cf"],
Outputs: ["generated.cf"]
})
)");

    auto main_cf = tmp_hook_ws.file("main.cf", R"(package main
import "./generated.cf"
fn main() -> i32 { return gen_code() }
)");

    auto res = cfire::build::analyze_and_emit(main_cf, rt_dir, false);
    require(res.has_value(), std::format("analyze_and_emit with pre-build command hook: {}", res ? "" : res.error()));
    require(std::filesystem::exists(tmp_hook_ws.path / "generated.cf"), "pre-build hook generated target file");
    std::println("--- PASS: test_pre_build_codegen_hooks");
}

void test_unicode_utf8_runes_and_case([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_unicode_utf8_runes_and_case");
    auto res = run_cfire_source(R"CF(package main
import "core:unicode"
fn main() {
    ascii := "Hello, world!"
    assert(unicode.rune_count(ascii) == 13)
    assert(unicode.is_valid_utf8(ascii))
    multi := "Hello, 世界! 🚀"
    assert(unicode.rune_count(multi) == 12)
    assert(unicode.is_valid_utf8(multi))
    cps := unicode.runes(multi)
    assert(cps.length() == 12)
    assert(cps[7] == u32(0x4E16))
    assert(cps[8] == u32(0x754C))
    assert(cps[11] == u32(0x1F680))
    assert(unicode.encode_rune(u32(0x1F680)) == "🚀")
    mixed := "Hello, МИР!"
    lower := unicode.to_lower(mixed)
    assert(lower == "hello, мир!")
    assert(unicode.to_upper(lower) == "HELLO, МИР!")
    println("unicode ok")
}
)CF", "unicode_utf8");
    res.assert_ok("core:unicode runs cleanly")
       .assert_contains("unicode ok", "core:unicode verified");
    std::println("--- PASS: test_unicode_utf8_runes_and_case");
}

void test_struct_tags_and_metadata([[maybe_unused]] const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_struct_tags_and_metadata");
    std::string_view src = R"(package main

type ServerConfig struct {
port: i32       `json:"port" env:"PORT" cli:"--port,-p" help:"Listening port"`
host: str       `json:"host" env:"HOST" yaml:"server_host"`
max_conn: i64   `json:"max_conn" db:"max_connections" min:"1" max:"10000"`
}

fn main() {}
)";
    auto ast = cfire::frontend::parse_source("test_tags.cf", src);
    require(ast.has_value(), std::format("parse generalized struct tags: {}", ast ? "" : ast.error()));
    if (ast) {
        require(!ast->structs.empty(), "parsed struct");
        const auto& st = ast->structs[0];
        require(st.fields.size() == 3, "struct has 3 fields");
        
        // Check field 0 tags
        const auto& f0 = st.fields[0];
        require(f0.tags.size() == 4, "field 0 has 4 parsed tags");
        require(f0.get_tag("json") == "port", "get_tag json");
        require(f0.get_tag("env") == "PORT", "get_tag env");
        require(f0.get_tag("cli") == "--port,-p", "get_tag cli");
        require(f0.get_tag("help") == "Listening port", "get_tag help");

        // Check field 1 custom yaml tag
        const auto& f1 = st.fields[1];
        require(f1.get_tag("yaml") == "server_host", "get_tag yaml custom tag");

        // Check field 2 custom min/max tags
        const auto& f2 = st.fields[2];
        require(f2.get_tag("min") == "1" && f2.get_tag("max") == "10000", "get_tag custom min/max");

        // Verify codegen emits reflection metadata
        auto chk = cfire::frontend::analyze(std::move(*ast));
        require(chk.has_value(), "analyze struct with custom tags");
        if (chk) {
            std::string cpp = cfire::frontend::emit_cpp(*chk);
            require(cpp.contains("template <>"), "emits template specialization");
            require(cpp.contains("struct cfire::reflect_struct<ServerConfig> {"), "emits reflect_struct specialization");
            require(cpp.contains("static constexpr std::string_view name = \"ServerConfig\";"), "reflect_struct name");
            require(cpp.contains("static constexpr std::size_t field_count = 3;"), "reflect_struct field_count 3");
            require(cpp.contains("\"port\","), "reflect_struct field_names port");
            require(cpp.contains("\"host\","), "reflect_struct field_names host");
        }
    }
    std::println("--- PASS: test_struct_tags_and_metadata");
}

#include "test_stdlib_tooling_fuzz_bench.hpp"
#include "test_stdlib_net_sync.hpp"
#include "test_stdlib_webui_ext.hpp"
#include "test_toolchain_pch_and_bincache.hpp"
#include "test_single_pass_check_and_lsp.hpp"
#include "test_sharded_cpp_codegen.hpp"
#include "test_vendored_libs_and_release.hpp"
#include "test_toolchain_upgrade.hpp"
#include "test_language_consistency_and_docs.hpp"
#include "test_ext_soundness_cache_and_clean.hpp"
#include "test_fs_http_time_ipc.hpp"
#include "test_webui_security_and_desktop.hpp"
#include "test_build_manifest_ios.hpp"
