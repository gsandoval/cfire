#pragma once
// src/analysis.hpp — Unified Diagnostic Pipeline & Semantic Check for CLI, LSP, and MCP

#if defined(CFIRE_SPLIT_TUS) && !defined(CFIRE_ANALYSIS_IMPL)
#include "diagnostics.hpp"
#else
#include "buildsys.hpp"
#include "build/package_loader.hpp"
#include "build/syntax_check.hpp"
#include "diagnostics.hpp"
#include "ir/lower.hpp"
#include "ir/verify.hpp"
#include "ir/mir_lower.hpp"
#include "ir/mir_verify.hpp"
#include "codegen.hpp"
#include "parser.hpp"
#include "sema.hpp"
#endif

#ifdef CFIRE_SPLIT_TUS
#define CFIRE_ANALYSIS_INLINE
#else
#define CFIRE_ANALYSIS_INLINE inline
#endif
#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>

namespace cfire::frontend {
struct FileAST;
} // namespace cfire::frontend

namespace cfire::analysis {

using Diagnostic = cfire::diag::StructuredDiagnostic;
using FixIt = cfire::diag::FixItEdit;

struct CheckOptions {
    std::filesystem::path runtime_dir{};
    bool verify_cpp_backend = true;
    bool verify_ir = true;
    bool force_cpp_verify = false;
    bool prefer_dev_debug = true;
    bool resolve_sibling_packages = true;
    bool skip_stdlib_bodies = false;
    bool strip_external_pkg_bodies = false;
    bool run_unused_audits = true;
    const std::unordered_set<std::string>* only_check_fn_keys = nullptr;
    const std::unordered_set<std::size_t>* only_check_test_indices = nullptr;
    const std::unordered_set<std::string>* strip_pkg_dirs = nullptr;
    const std::unordered_set<std::string>* skip_body_file_keys = nullptr;
    std::unordered_set<std::string>* out_external_pkg_dirs = nullptr;
    std::string target_triple{};
    std::string sysroot{};
    std::vector<std::string> extra_includes{};
    std::vector<std::string> extra_pkg_configs{};
    std::vector<std::string> extra_defines{};
    std::string web_profile{"auto"};
    std::string subsystem{"auto"};
    std::unordered_map<std::string, std::string> source_overlays{};
};

[[nodiscard]] inline auto is_ignored_walk_path(const std::filesystem::path& p) -> bool {
    std::string s = p.generic_string();
    return s.contains("/.cfire") || s.contains("/.tako") || s.contains("/.git") || s.contains("/dist") ||
           s.contains("/vendor") || s.contains("/node_modules") || s.contains("/ejected_cpp");
}

[[nodiscard]] CFIRE_ANALYSIS_INLINE auto needs_cpp_syntax_check(
    const cfire::frontend::FileAST& ast
) -> bool;

[[nodiscard]] CFIRE_ANALYSIS_INLINE auto check_source(
    std::string_view file_path,
    std::string_view content,
    const CheckOptions& opts = {}
) -> std::vector<Diagnostic>;

[[nodiscard]] CFIRE_ANALYSIS_INLINE auto check_path(
    const std::filesystem::path& target,
    const CheckOptions& opts = {}
) -> std::vector<Diagnostic>;

[[nodiscard]] CFIRE_ANALYSIS_INLINE auto check(
    std::string_view target_or_content,
    bool is_content = false,
    const CheckOptions& opts = {}
) -> std::vector<Diagnostic>;

#if !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_ANALYSIS_IMPL)

namespace detail {

struct ScopedDevDebugGuard {
    bool active = false;

    explicit ScopedDevDebugGuard(bool enable) {
        if (!enable) return;
        std::lock_guard<std::mutex> lk(profile_mutex());
        if (depth() == 0) {
            saved_profile() = cfire::build::g_build_profile;
            saved_debug_mode() = cfire::build::g_debug_mode;
            cfire::build::set_build_profile(cfire::build::BuildProfile::DevDebug);
        }
        ++depth();
        active = true;
    }

    ~ScopedDevDebugGuard() {
        if (!active) return;
        std::lock_guard<std::mutex> lk(profile_mutex());
        if (--depth() == 0) {
            cfire::build::g_build_profile = saved_profile();
            cfire::build::g_debug_mode = saved_debug_mode();
        }
    }

    static auto profile_mutex() -> std::mutex& {
        static std::mutex m;
        return m;
    }
    static auto depth() -> int& {
        static int d = 0;
        return d;
    }
    static auto saved_profile() -> cfire::build::BuildProfile& {
        static cfire::build::BuildProfile p = cfire::build::BuildProfile::Release;
        return p;
    }
    static auto saved_debug_mode() -> bool& {
        static bool d = false;
        return d;
    }
};

} // namespace detail

[[nodiscard]] CFIRE_ANALYSIS_INLINE auto needs_cpp_syntax_check(
    const cfire::frontend::FileAST& ast
) -> bool {
    for (const auto& imp : ast.imports) {
        if (imp.is_cpp) return true;
    }
    for (const auto& imp : ast.file_imports) {
        if (imp.is_cpp) return true;
    }
    return false;
}

[[nodiscard]] CFIRE_ANALYSIS_INLINE auto check_source(
    std::string_view file_path,
    std::string_view content,
    const CheckOptions& opts
) -> std::vector<Diagnostic> {
    detail::ScopedDevDebugGuard profile_guard(opts.prefer_dev_debug);
    std::vector<Diagnostic> diags;
    auto lines = cfire::diag::split_lines(content);

    // 1. Resilient in-memory parsing (never re-read `file_path` from disk)
    auto pres = cfire::frontend::parse_source_resilient(std::string(file_path), content);
    for (const auto& err : pres.source_errors) {
        auto d = cfire::diag::from_source_error(err);
        if (d.file.empty()) d.file = std::string(file_path);
        cfire::diag::resolve_diagnostic_range(d, lines);
        cfire::diag::synthesize_fixits_for_diagnostic(d, &pres.ast, lines);
        diags.push_back(std::move(d));
    }

    if (!pres.ok() && pres.ast.functions.empty() && pres.ast.structs.empty() && pres.ast.enums.empty()) {
        return diags;
    }

    cfire::frontend::FileAST merged_ast = std::move(pres.ast);
    std::filesystem::path fpath(file_path);
    const bool is_test_f = fpath.filename().string().ends_with("_test.cf");
    auto rt_dir = opts.runtime_dir;
    if (rt_dir.empty()) {
        rt_dir = cfire::build::locate_toolchain_layout(nullptr).runtime_dir;
    }

    std::unordered_map<std::string, std::string> overlays = opts.source_overlays;
    if (!file_path.empty()) {
        std::string content_str(content);
        overlays[std::string(file_path)] = content_str;
        std::error_code cec;
        auto canon = std::filesystem::weakly_canonical(fpath, cec);
        if (!cec && !canon.empty()) {
            overlays[canon.string()] = content_str;
        }
    }

    cfire::build::BuildPlan local_plan;
    if (!rt_dir.empty()) {
        if (auto plan_res = cfire::build::init_build_plan_flags(
                fpath, rt_dir, is_test_f, opts.target_triple, opts.sysroot, opts.web_profile, opts.subsystem,
                false, opts.extra_pkg_configs, opts.extra_defines);
            plan_res) {
            local_plan = std::move(*plan_res);
        } else {
            local_plan.entry_file = fpath.string();
            local_plan.extra_pkg_configs = opts.extra_pkg_configs;
            local_plan.extra_defines = opts.extra_defines;
        }
    } else {
        local_plan.entry_file = fpath.string();
        local_plan.extra_pkg_configs = opts.extra_pkg_configs;
        local_plan.extra_defines = opts.extra_defines;
    }

    auto parent_dir = fpath.parent_path().empty() ? std::filesystem::path(".") : fpath.parent_path();
    std::error_code dir_ec;
    const bool has_real_dir = !file_path.empty() &&
        (!fpath.parent_path().empty() || std::filesystem::exists(fpath, dir_ec)) &&
        std::filesystem::is_directory(parent_dir, dir_ec);

    // 2. Local package / sibling & build.cf resolution (strictly using in-memory overlays)
    bool unresolved_local_package = false;
    if (opts.resolve_sibling_packages && has_real_dir) {
        // Read-only static analysis (`cfire check`, `cfire fix`, LSP, MCP) must never execute side-effectful pre_build tasks.
        if (auto bcr = cfire::build::discover_and_apply_build_cf(
                local_plan, fpath, parent_dir, is_test_f, /*run_pre_build=*/false);
            !bcr && bcr.error().contains("invalid C macro identifier")) {
            Diagnostic d;
            d.file = std::string(file_path);
            d.line = 1;
            d.col = 1;
            d.end_line = 1;
            d.end_col = 1;
            d.severity = "error";
            d.code = "cfire/INVALID-ATTRIBUTE";
            d.message = bcr.error();
            d.source = "cfire";
            diags.push_back(std::move(d));
        }
        auto resolved = cfire::build::resolve_local_cf_imports(
            parent_dir, merged_ast, local_plan, rt_dir, is_test_f, &overlays,
            opts.strip_external_pkg_bodies, opts.strip_pkg_dirs, opts.out_external_pkg_dirs);
        // Surface missing local packages as a cfire diagnostic instead of letting clang report
        // "no member named '<pkg>' in namespace 'cfire'".
        constexpr std::string_view kNotFound = "local package import not found: ";
        if (!resolved && resolved.error().starts_with(kNotFound)) {
            std::string missing = resolved.error().substr(kNotFound.size());
            int imp_line = 1;
            for (const auto& imp : merged_ast.imports) {
                if (imp.path == missing) { imp_line = imp.line; break; }
            }
            Diagnostic d;
            d.file = file_path.empty() ? std::string("<input>") : std::string(file_path);
            d.line = imp_line;
            d.col = 1;
            d.end_line = imp_line;
            d.end_col = 1;
            d.severity = "error";
            d.code = "cfire/UNRESOLVED-PACKAGE";
            d.message = std::format("local package '{}' not found relative to '{}'",
                missing, parent_dir.string());
            d.source = "cfire";
            diags.push_back(std::move(d));
            unresolved_local_package = true;
        }
    }

    // 3. Gate C++ interop & Clang verification cleanly so pure-.cf checks stay fast & subprocess-free
    const bool is_build_manifest = (fpath.filename() == "build.cf" || merged_ast.package_name == "build");
    const bool has_cpp_interop = !is_build_manifest && needs_cpp_syntax_check(merged_ast);
    const bool want_clang = !is_build_manifest && opts.verify_cpp_backend && (has_cpp_interop || opts.force_cpp_verify);

    std::unordered_map<std::string, std::vector<std::string>> pre_cpp_fn_params;
    std::unordered_map<std::string, std::string> pre_cpp_fn_returns;
    if (has_cpp_interop || want_clang) {
        if (has_real_dir) {
            (void)cfire::build::build_external_deps_for_plan(parent_dir, local_plan);
        }
        for (const auto& inc : opts.extra_includes) {
            if (inc.empty()) continue;
            if (std::find(local_plan.extra_includes.begin(), local_plan.extra_includes.end(), inc) == local_plan.extra_includes.end()) {
                local_plan.extra_includes.push_back(inc);
            }
            std::string iflag = "-I" + inc;
            if (std::find(local_plan.cflags.begin(), local_plan.cflags.end(), iflag) == local_plan.cflags.end()) {
                local_plan.cflags.push_back(std::move(iflag));
            }
        }
        (void)cfire::build::resolve_plan_pkg_configs(local_plan, rt_dir);
        if (auto dr = cfire::build::resolve_plan_defines(local_plan); !dr) {
            cfire::diag::Diagnostic d;
            d.file = std::string(file_path);
            d.line = 1;
            d.col = 1;
            d.end_line = 1;
            d.end_col = 1;
            d.severity = "error";
            d.code = "cfire/INVALID-ATTRIBUTE";
            d.message = dr.error();
            d.source = "cfire";
            diags.push_back(std::move(d));
        }

        if (has_cpp_interop) {
            std::vector<std::string> base_header_cflags = local_plan.cflags;
            if (has_real_dir) {
                std::string pflag = "-I" + parent_dir.string();
                if (std::find(base_header_cflags.begin(), base_header_cflags.end(), pflag) == base_header_cflags.end()) {
                    base_header_cflags.push_back(std::move(pflag));
                }
            }
            auto hdr_cache_dir = cfire::build::cache_subdir("headers");
            std::string cxx_bin = cfire::build::resolve_cxx_compiler(local_plan.target_triple);
            for (const auto& imp : merged_ast.imports) {
                if (!imp.is_cpp) continue;
                auto idx = bridge::inspect_header(imp.path, base_header_cflags, hdr_cache_dir, cxx_bin);
                if (idx) {
                    std::string qual = imp.alias.empty() ? "cpp" : imp.alias;
                    for (const auto& [sym_name, sym] : idx->symbols) {
                        if (sym.kind == "FunctionDecl") {
                            pre_cpp_fn_params[sym_name] = sym.param_types;
                            pre_cpp_fn_params[qual + "." + sym_name] = sym.param_types;
                            if (!sym.return_type.empty()) {
                                pre_cpp_fn_returns[sym_name] = sym.return_type;
                                pre_cpp_fn_returns[qual + "." + sym_name] = sym.return_type;
                            }
                        }
                    }
                    local_plan.cpp_headers[imp.path] = std::move(*idx);
                }
            }
        }
    }

    // 4. Single-pass resilient semantic analysis
    cfire::frontend::AnalyzeOptions sema_opts;
    sema_opts.skip_stdlib_bodies = opts.skip_stdlib_bodies;
    sema_opts.strip_external_pkg_bodies = opts.strip_external_pkg_bodies;
    sema_opts.only_check_fn_keys = opts.only_check_fn_keys;
    sema_opts.only_check_test_indices = opts.only_check_test_indices;
    sema_opts.skip_body_file_keys = opts.skip_body_file_keys;
    sema_opts.run_unused_audits = opts.run_unused_audits;
    auto chk = cfire::frontend::analyze_resilient_ex(
        std::move(merged_ast), std::move(pre_cpp_fn_params), std::move(pre_cpp_fn_returns), sema_opts);
    // Sema diagnostics are structured at detection; resolve exact ranges and fix-its against each diagnostic's own file.
    std::unordered_map<std::string, std::vector<std::string>> file_lines_cache;
    const std::string root_file_norm = file_path.empty()
        ? std::string{}
        : std::filesystem::path(file_path).lexically_normal().string();
    auto get_lines_for_file = [&](const std::string& df) -> const std::vector<std::string>& {
        if (df.empty() || df == file_path) return lines;
        std::string norm = std::filesystem::path(df).lexically_normal().string();
        if (norm == root_file_norm) return lines;
        if (auto it = file_lines_cache.find(norm); it != file_lines_cache.end()) {
            return it->second;
        }
        std::vector<std::string> flines;
        if (auto oit = overlays.find(df); oit != overlays.end()) {
            flines = cfire::diag::split_lines(oit->second);
        } else if (auto oit2 = overlays.find(norm); oit2 != overlays.end()) {
            flines = cfire::diag::split_lines(oit2->second);
        } else {
            std::error_code dcec;
            auto dcanon = std::filesystem::weakly_canonical(std::filesystem::path(df), dcec);
            if (!dcec && !dcanon.empty()) {
                if (auto oit3 = overlays.find(dcanon.string()); oit3 != overlays.end()) {
                    flines = cfire::diag::split_lines(oit3->second);
                }
            }
            if (flines.empty()) {
                if (auto raw = cfire::build::read_file_text(df)) {
                    flines = cfire::diag::split_lines(*raw);
                }
            }
        }
        auto [ins, _] = file_lines_cache.emplace(std::move(norm), std::move(flines));
        return ins->second;
    };
    for (auto d : chk.diagnostics) {
        if (d.file.empty()) d.file = std::string(file_path);
        const auto& d_lines = get_lines_for_file(d.file);
        if (!d_lines.empty()) {
            cfire::diag::resolve_diagnostic_range(d, d_lines);
            cfire::diag::synthesize_fixits_for_diagnostic(d, &chk.ast, d_lines);
        } else if (d.col < 1) {
            d.col = 1;
            d.end_col = 1;
        }
        diags.push_back(std::move(d));
    }

    // 5. Always verify HIR + MIR invariants (unless skipped on interactive LSP keystrokes); conditionally run single-pass C++23 backend syntax check over stdin
    if (opts.verify_ir && chk.errors.empty() && !unresolved_local_package) {
        auto ir_prog = cfire::ir::lower_to_ir(chk, is_test_f);
        auto verrs = cfire::ir::verify_ir(ir_prog);
        if (verrs.empty()) {
            auto mir_prog = cfire::ir::lower_mir_3a(ir_prog);
            verrs = cfire::ir::verify_mir_3a(mir_prog);
            if (verrs.empty()) {
                cfire::ir::lower_mir_3b(mir_prog, ir_prog);
                verrs = cfire::ir::verify_mir_3b(mir_prog);
            }
            if (verrs.empty()) {
                cfire::ir::lower_mir_3c(mir_prog, ir_prog);
                verrs = cfire::ir::verify_mir_3c(mir_prog);
            }
            if (verrs.empty()) {
                ir_prog.mir = std::make_shared<cfire::ir::MirProgram>(std::move(mir_prog));
            }
        }
        if (!verrs.empty()) {
            for (auto& d : verrs) {
                if (d.file.empty()) d.file = std::string(file_path);
                if (d.file == file_path) {
                    cfire::diag::resolve_diagnostic_range(d, lines);
                }
                diags.push_back(std::move(d));
            }
        } else if (want_clang && !file_path.empty() && !rt_dir.empty()) {
            (void)cfire::build::populate_checked_build_plan(chk, local_plan, rt_dir, /*inspect_clang_ast=*/false);
            const std::string backend_code = local_plan.has_cpp_interop ? "cfire/TYPE-ERROR" : "cfire/INTERNAL-BACKEND-ERROR";
            std::string cpp_code = cfire::frontend::emit_cpp(ir_prog);
            auto syntax_check = cfire::build::verify_cpp_syntax_only(fpath, cpp_code, local_plan, rt_dir, opts.extra_includes);
            if (!syntax_check) {
                auto clang_lines = cfire::diag::split_lines(syntax_check.error());
                bool found_diag = false;
                for (const auto& cl : clang_lines) {
                    const bool is_err = cl.contains(": error:") || cl.contains(": fatal error:") || cl.starts_with("error: ");
                    const bool is_warn = cl.contains(": warning:");
                    if (is_err || is_warn) {
                        auto d = cfire::diag::parse_clang_diagnostic_line(
                            cl, file_path, is_err ? "error" : "warning", backend_code);
                        if (d.file == file_path && d.line == 1) {
                            for (const auto& imp : chk.ast.imports) {
                                if (imp.is_cpp && !imp.path.empty() && d.message.contains(imp.path)) {
                                    d.line = imp.line;
                                    d.end_line = imp.line;
                                    break;
                                }
                            }
                            cfire::diag::resolve_diagnostic_range(d, lines);
                        }
                        diags.push_back(std::move(d));
                        found_diag = true;
                    }
                }
                if (!found_diag && !syntax_check.error().empty()) {
                    auto d = cfire::diag::parse_clang_diagnostic_line(
                        syntax_check.error(), file_path, "error", backend_code);
                    diags.push_back(std::move(d));
                }
            }
        }
    }

    return diags;
}

[[nodiscard]] CFIRE_ANALYSIS_INLINE auto check_path(
    const std::filesystem::path& target,
    const CheckOptions& opts
) -> std::vector<Diagnostic> {
    std::vector<Diagnostic> diags;
    std::error_code ec;

    if (!std::filesystem::exists(target, ec)) {
        Diagnostic d;
        d.file = target.string();
        d.line = 1;
        d.col = 1;
        d.end_line = 1;
        d.end_col = 1;
        d.severity = "error";
        d.code = "cfire/FILE-NOT-FOUND";
        d.message = std::format("path '{}' not found", target.string());
        d.source = "cfire";
        diags.push_back(std::move(d));
        return diags;
    }

    if (!std::filesystem::is_directory(target, ec)) {
        auto content = cfire::build::read_file_text(target);
        if (!content) {
            Diagnostic d;
            d.file = target.string();
            d.line = 1;
            d.col = 1;
            d.end_line = 1;
            d.end_col = 1;
            d.severity = "error";
            d.code = "cfire/FILE-NOT-FOUND";
            d.message = content.error();
            d.source = "cfire";
            diags.push_back(std::move(d));
            return diags;
        }
        return check_source(target.string(), *content, opts);
    }

    // Directory mode: find all .cf targets in directory
    std::vector<std::filesystem::path> check_files;
    auto bcf = target / "build.cf";
    if (std::filesystem::exists(bcf, ec)) {
        if (auto parsed = cfire::build::parse_build_cf(bcf)) {
            for (const auto& exe : parsed->executables) {
                std::filesystem::path ep = exe.entry;
                if (ep.is_relative()) ep = target / ep;
                if (std::filesystem::exists(ep, ec)) {
                    check_files.push_back(ep);
                }
            }
        }
    }

    for (const auto& entry : std::filesystem::recursive_directory_iterator(target, ec)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".cf") continue;
        if (is_ignored_walk_path(entry.path())) continue;
        if (std::find(check_files.begin(), check_files.end(), entry.path()) == check_files.end()) {
            check_files.push_back(entry.path());
        }
    }
    std::sort(check_files.begin(), check_files.end());

    std::unordered_set<std::string> seen_diags;
    auto append_diags = [&](std::vector<Diagnostic>& file_diags) {
        for (auto& fd : file_diags) {
            std::string norm_file = fd.file.empty()
                ? std::string{}
                : std::filesystem::path(fd.file).lexically_normal().string();
            std::string dedup_key = std::format("{}:{}:{}:{}:{}",
                norm_file, fd.line, fd.col, fd.code, fd.message);
            if (!seen_diags.insert(std::move(dedup_key)).second) continue;
            if (!norm_file.empty()) fd.file = std::move(norm_file);
            diags.push_back(std::move(fd));
        }
    };

    // Group clean Go-style non-main packages so each package and each imported dependency is analyzed once.
    struct DirFileInfo {
        std::filesystem::path path;
        std::string content;
        std::string pkg_name;
        std::string norm_dir;
        std::string canon_dir;
        bool is_test = false;
        bool has_syntax_errors = false;
        bool platform_enabled = true;
        bool groupable = false;
    };
    cfire::build::BuildPlan plat_plan;
    plat_plan.target_triple = opts.target_triple;
    plat_plan.is_ios = cfire::build::is_ios_target(opts.target_triple);
    std::vector<DirFileInfo> file_infos;
    file_infos.reserve(check_files.size());
    std::unordered_map<std::string, std::vector<std::size_t>> pkg_groups;
    std::unordered_map<std::string, bool> pkg_group_has_syntax_err;

    for (const auto& f : check_files) {
        auto content = cfire::build::read_file_text(f);
        if (!content) {
            Diagnostic d;
            d.file = f.string();
            d.line = 1;
            d.col = 1;
            d.end_line = 1;
            d.end_col = 1;
            d.severity = "error";
            d.code = "cfire/FILE-NOT-FOUND";
            d.message = content.error();
            d.source = "cfire";
            diags.push_back(std::move(d));
            continue;
        }
        DirFileInfo info;
        info.path = f;
        info.content = std::move(*content);
        std::filesystem::path pdir = f.parent_path().empty() ? std::filesystem::path(".") : f.parent_path();
        info.norm_dir = pdir.lexically_normal().string();
        std::error_code cec;
        auto pcp = std::filesystem::weakly_canonical(pdir, cec);
        info.canon_dir = (!cec && !pcp.empty()) ? pcp.string() : info.norm_dir;
        info.is_test = f.filename().string().ends_with("_test.cf");
        info.platform_enabled = cfire::build::is_platform_file_enabled(f, plat_plan);
        auto pres = cfire::frontend::parse_source_resilient(f.string(), info.content);
        info.pkg_name = pres.ast.package_name;
        info.has_syntax_errors = !pres.source_errors.empty();
        info.groupable = opts.resolve_sibling_packages &&
                         f.filename() != "build.cf" &&
                         !info.pkg_name.empty() &&
                         info.pkg_name != "main" &&
                         info.pkg_name != "build" &&
                         info.platform_enabled;
        const std::size_t idx = file_infos.size();
        file_infos.push_back(std::move(info));
        if (file_infos[idx].groupable) {
            std::string gkey = file_infos[idx].canon_dir + "::" + file_infos[idx].pkg_name;
            pkg_groups[gkey].push_back(idx);
            if (file_infos[idx].has_syntax_errors) {
                pkg_group_has_syntax_err[gkey] = true;
            }
        }
    }

    std::unordered_set<std::string> checked_external_dirs;
    std::unordered_set<std::string> handled_groups;
    auto run_one = [&](const DirFileInfo& fi, const std::unordered_set<std::string>* skip_bodies = nullptr) -> bool {
        CheckOptions run_opts = opts;
        std::unordered_set<std::string> resolved_ext;
        run_opts.strip_pkg_dirs = &checked_external_dirs;
        run_opts.out_external_pkg_dirs = &resolved_ext;
        run_opts.skip_body_file_keys = skip_bodies;
        auto file_diags = check_source(fi.path.string(), fi.content, run_opts);
        bool had_err = false;
        for (const auto& d : file_diags) {
            if (d.severity == "error") { had_err = true; break; }
        }
        append_diags(file_diags);
        for (const auto& ext_dir : resolved_ext) {
            checked_external_dirs.insert(ext_dir);
        }
        return !had_err;
    };

    for (const auto& fi : file_infos) {
        if (!fi.groupable) {
            (void)run_one(fi);
            continue;
        }
        std::string gkey = fi.canon_dir + "::" + fi.pkg_name;
        if (pkg_group_has_syntax_err[gkey]) {
            (void)run_one(fi);
            continue;
        }
        if (!handled_groups.insert(gkey).second) {
            continue;
        }
        std::optional<std::size_t> prod_rep;
        std::optional<std::size_t> test_rep;
        std::unordered_set<std::string> prod_file_keys;
        for (std::size_t idx : pkg_groups[gkey]) {
            const auto& member = file_infos[idx];
            if (member.is_test) {
                if (!test_rep) test_rep = idx;
            } else {
                if (!prod_rep) prod_rep = idx;
                prod_file_keys.insert(member.path.lexically_normal().string());
            }
        }
        bool prod_checked_clean = false;
        if (prod_rep) {
            prod_checked_clean = run_one(file_infos[*prod_rep]);
            if (prod_checked_clean) {
                checked_external_dirs.insert(fi.canon_dir);
            }
        }
        if (test_rep) {
            // Check test files in a single pass with full Sema + HIR/MIR verification (avoiding
            // un-typed AST nodes in HIR lowering). External dependencies remain body-stripped.
            (void)run_one(file_infos[*test_rep]);
        }
    }

    return diags;
}

// Unified entry point: check file or directory, or inline content
[[nodiscard]] CFIRE_ANALYSIS_INLINE auto check(
    std::string_view target_or_content,
    bool is_content,
    const CheckOptions& opts
) -> std::vector<Diagnostic> {
    if (is_content) {
        return check_source("snippet.cf", target_or_content, opts);
    }
    return check_path(std::filesystem::path(target_or_content), opts);
}

#endif // !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_ANALYSIS_IMPL)
#undef CFIRE_ANALYSIS_INLINE

} // namespace cfire::analysis
