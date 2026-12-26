#pragma once
// src/build/package_loader.hpp — Multi-Package `.cf` Import Resolution & iOS Target Triples

#include "deps.hpp"
#include "tasks.hpp"
#include "../stdlib_registry.hpp"
#include <deque>
#include <unordered_map>

#ifndef CFIRE_INFRA_INLINE
#ifdef CFIRE_SPLIT_TUS
#define CFIRE_INFRA_INLINE
#else
#define CFIRE_INFRA_INLINE inline
#endif
#endif

namespace cfire::build {

[[nodiscard]] CFIRE_INFRA_INLINE auto ast_has_top_level_main(const frontend::FileAST& ast) -> bool;

[[nodiscard]] CFIRE_INFRA_INLINE auto is_wasm_target(std::string_view target) noexcept -> bool;

[[nodiscard]] CFIRE_INFRA_INLINE auto is_windows_target(std::string_view target) noexcept -> bool;

[[nodiscard]] inline auto normalize_target_executable_path(
    const std::filesystem::path& p,
    std::string_view target_triple
) -> std::filesystem::path {
    if (is_windows_target(target_triple) && !is_wasm_target(target_triple) && !p.empty()) {
        const auto ext = p.extension();
        if (ext != ".exe" && ext != ".dll" && ext != ".app" && ext != ".ipa" && ext != ".wasm" && ext != ".html") {
            return std::filesystem::path(p.string() + ".exe");
        }
    }
    return p;
}

[[nodiscard]] CFIRE_INFRA_INLINE auto is_platform_file_enabled(
    const std::filesystem::path& p,
    const BuildPlan& plan
) -> bool;

[[nodiscard]] CFIRE_INFRA_INLINE auto resolve_local_cf_imports(
    const std::filesystem::path& root_base_dir,
    frontend::FileAST& root_ast,
    BuildPlan& plan,
    const std::filesystem::path& runtime_dir = {},
    bool test_mode = false,
    const std::unordered_map<std::string, std::string>* source_overlays = nullptr,
    bool strip_external_pkg_bodies = false,
    const std::unordered_set<std::string>* strip_pkg_dirs = nullptr,
    std::unordered_set<std::string>* out_external_pkg_dirs = nullptr
) -> std::expected<void, std::string>;

[[nodiscard]] CFIRE_INFRA_INLINE auto is_ios_target(std::string_view target) noexcept -> bool;

[[nodiscard]] CFIRE_INFRA_INLINE auto is_ios_simulator_target(std::string_view target) noexcept -> bool;

[[nodiscard]] CFIRE_INFRA_INLINE auto normalize_ios_triple(std::string_view target, std::string_view ios_min = "") -> std::string;

[[nodiscard]] CFIRE_INFRA_INLINE auto resolve_ios_sdk_path(bool simulator) -> std::expected<std::string, std::string>;

#if !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_INFRA_IMPL)

[[nodiscard]] CFIRE_INFRA_INLINE auto ast_has_top_level_main(const frontend::FileAST& ast) -> bool {
    for (const auto& fn : ast.functions) {
        if (!fn.receiver && fn.name == "main") return true;
    }
    return false;
}

[[nodiscard]] CFIRE_INFRA_INLINE auto is_wasm_target(std::string_view target) noexcept -> bool {
    return target == "wasm" || target == "web" || target.find("wasm") != std::string_view::npos;
}

[[nodiscard]] CFIRE_INFRA_INLINE auto is_windows_target(std::string_view target) noexcept -> bool {
    if (target.find("windows") != std::string_view::npos ||
        target.find("win32") != std::string_view::npos ||
        target.find("mingw") != std::string_view::npos) {
        return true;
    }
#if defined(_WIN32)
    return target.empty();
#else
    return false;
#endif
}

[[nodiscard]] CFIRE_INFRA_INLINE auto is_platform_file_enabled(
    const std::filesystem::path& p,
    const BuildPlan& plan
) -> bool {
    std::string stem = p.stem().string();
    if (stem.ends_with("_test")) {
        stem.resize(stem.size() - 5);
    }
    bool is_apple = false;
    bool is_linux = false;
    bool is_windows = is_windows_target(plan.target_triple);
    bool is_wasm = is_wasm_target(plan.target_triple);
    if (!plan.target_triple.empty()) {
        is_apple = plan.target_triple.find("apple") != std::string::npos ||
                   plan.target_triple.find("darwin") != std::string::npos ||
                   plan.target_triple.find("macos") != std::string::npos;
        is_linux = plan.target_triple.find("linux") != std::string::npos;
    } else {
#if defined(__APPLE__)
        is_apple = true;
#elif defined(__linux__)
        is_linux = true;
#endif
    }
    if (stem.ends_with("_darwin") || stem.ends_with("_macos")) return is_apple && !plan.is_ios;
    if (stem.ends_with("_ios")) return plan.is_ios;
    if (stem.ends_with("_linux")) return is_linux;
    if (stem.ends_with("_windows")) return is_windows;
    if (stem.ends_with("_wasm")) return is_wasm;
    if (stem.ends_with("_unix")) return !is_windows && !is_wasm;
    return true;
}

[[nodiscard]] inline auto read_file_or_overlay(
    const std::filesystem::path& p,
    const std::unordered_map<std::string, std::string>* overlays
) -> std::expected<std::string, std::string> {
    if (overlays && !overlays->empty()) {
        if (auto it = overlays->find(p.string()); it != overlays->end()) {
            return it->second;
        }
        if (auto it = overlays->find(p.lexically_normal().string()); it != overlays->end()) {
            return it->second;
        }
        std::error_code ec;
        auto canon = std::filesystem::weakly_canonical(p, ec);
        if (!ec && !canon.empty()) {
            if (auto it = overlays->find(canon.string()); it != overlays->end()) {
                return it->second;
            }
        }
    }
    return read_file_text(p);
}

struct BodyStrippedAstEntry {
    std::uint64_t content_hash = 0;
    std::int64_t mtime_ns = 0;
    std::uint64_t file_size = 0;
    bool from_overlay = false;
    frontend::FileAST stripped_ast{};
};

inline auto body_stripped_ast_cache_mutex() -> std::mutex& {
    static std::mutex m;
    return m;
}

inline auto body_stripped_ast_cache() -> std::unordered_map<std::string, BodyStrippedAstEntry>& {
    static std::unordered_map<std::string, BodyStrippedAstEntry> c;
    return c;
}

[[nodiscard]] inline auto parse_or_get_stripped_ast(
    const std::filesystem::path& fpath,
    const std::string& canon,
    const std::unordered_map<std::string, std::string>* overlays,
    bool strip_bodies
) -> std::expected<frontend::FileAST, std::string> {
    if (!strip_bodies) {
        auto raw = read_file_or_overlay(fpath, overlays);
        if (!raw) return std::unexpected(raw.error());
        return frontend::parse_source(fpath.string(), *raw);
    }

    const std::string* ov = nullptr;
    if (overlays && !overlays->empty()) {
        if (auto it = overlays->find(fpath.string()); it != overlays->end()) ov = &it->second;
        else if (auto it2 = overlays->find(fpath.lexically_normal().string()); it2 != overlays->end()) ov = &it2->second;
        else if (auto it3 = overlays->find(canon); it3 != overlays->end()) ov = &it3->second;
    }

    if (ov != nullptr) {
        const std::uint64_t h = static_cast<std::uint64_t>(std::hash<std::string_view>{}(*ov));
        {
            std::lock_guard<std::mutex> lk(body_stripped_ast_cache_mutex());
            auto& cache = body_stripped_ast_cache();
            if (auto it = cache.find(canon); it != cache.end() && it->second.from_overlay && it->second.content_hash == h) {
                return it->second.stripped_ast;
            }
        }
        auto parsed = frontend::parse_source(fpath.string(), *ov);
        if (!parsed) return std::unexpected(parsed.error());
        for (auto& fn : parsed->functions) { fn.body.clear(); fn.body_stripped = true; }
        parsed->tests.clear();
        for (auto& gv : parsed->global_vars) {
            if (gv.type.has_value()) gv.value = nullptr;
        }
        frontend::FileAST copy = *parsed;
        {
            std::lock_guard<std::mutex> lk(body_stripped_ast_cache_mutex());
            auto& cache = body_stripped_ast_cache();
            if (cache.size() > 512) cache.erase(cache.begin());
            cache[canon] = BodyStrippedAstEntry{h, 0, ov->size(), true, std::move(*parsed)};
        }
        return copy;
    }

    std::error_code ec;
    const auto fsize = std::filesystem::file_size(fpath, ec);
    const auto mtime = std::filesystem::last_write_time(fpath, ec);
    const std::int64_t mtime_ns = ec ? 0 : static_cast<std::int64_t>(mtime.time_since_epoch().count());
    if (!ec) {
        std::lock_guard<std::mutex> lk(body_stripped_ast_cache_mutex());
        auto& cache = body_stripped_ast_cache();
        if (auto it = cache.find(canon); it != cache.end() && !it->second.from_overlay &&
            it->second.mtime_ns == mtime_ns && it->second.file_size == fsize) {
            return it->second.stripped_ast;
        }
    }
    auto raw = read_file_text(fpath);
    if (!raw) return std::unexpected(raw.error());
    auto parsed = frontend::parse_source(fpath.string(), *raw);
    if (!parsed) return std::unexpected(parsed.error());
    for (auto& fn : parsed->functions) { fn.body.clear(); fn.body_stripped = true; }
    parsed->tests.clear();
    for (auto& gv : parsed->global_vars) {
        if (gv.type.has_value()) gv.value = nullptr;
    }
    frontend::FileAST copy = *parsed;
    {
        std::lock_guard<std::mutex> lk(body_stripped_ast_cache_mutex());
        auto& cache = body_stripped_ast_cache();
        if (cache.size() > 512) cache.erase(cache.begin());
        cache[canon] = BodyStrippedAstEntry{0, mtime_ns, fsize, false, std::move(*parsed)};
    }
    return copy;
}

[[nodiscard]] CFIRE_INFRA_INLINE auto resolve_local_cf_imports(
    const std::filesystem::path& root_base_dir,
    frontend::FileAST& root_ast,
    BuildPlan& plan,
    const std::filesystem::path& runtime_dir,
    bool test_mode,
    const std::unordered_map<std::string, std::string>* source_overlays,
    bool strip_external_pkg_bodies,
    const std::unordered_set<std::string>* strip_pkg_dirs,
    std::unordered_set<std::string>* out_external_pkg_dirs) -> std::expected<void, std::string> {
    if (!runtime_dir.empty()) {
        cfire::StdlibRegistry::instance().init(runtime_dir);
    } else {
        cfire::StdlibRegistry::instance().ensure_initialized();
    }
    std::vector<frontend::ImportDecl> kept_imports;
    std::unordered_set<std::string> visited_files;
    std::unordered_set<std::string> visited_build_cfs;
    std::unordered_set<std::string> seen_non_local_imports;

    bool is_test_entry = test_mode || (!root_ast.path.empty() && root_ast.path.ends_with("_test.cf"));
    bool root_has_main = ast_has_top_level_main(root_ast);
    const std::string default_pkg = root_ast.package_name.empty() ? std::string("main") : root_ast.package_name;
    std::unordered_map<std::string, std::string> file_canon_to_pkg_tag;
    auto record_pkg_import = [&](const std::string& from_pkg, const std::string& to_pkg) {
        if (from_pkg.empty() || to_pkg.empty() || from_pkg == to_pkg) return;
        auto& deps = root_ast.pkg_imports[from_pkg];
        if (std::find(deps.begin(), deps.end(), to_pkg) == deps.end()) {
            deps.push_back(to_pkg);
        }
    };
    auto record_pkg_nonlocal = [&](const std::string& importer_pkg, const frontend::ImportDecl& imp) {
        const std::string pkg = importer_pkg.empty() ? default_pkg : importer_pkg;
        auto& dst = imp.is_foreign() ? root_ast.pkg_cpp_imports[pkg] : root_ast.pkg_nonlocal_imports[pkg];
        if (std::find(dst.begin(), dst.end(), imp.path) == dst.end()) {
            dst.push_back(imp.path);
        }
    };
    auto record_source_file = [&](const std::string& canon) {
        if (canon.empty()) return;
        if (std::find(root_ast.resolved_source_files.begin(), root_ast.resolved_source_files.end(), canon) == root_ast.resolved_source_files.end()) {
            root_ast.resolved_source_files.push_back(canon);
        }
        if (std::find(plan.resolved_cf_files.begin(), plan.resolved_cf_files.end(), canon) == plan.resolved_cf_files.end()) {
            plan.resolved_cf_files.push_back(canon);
        }
    };
    auto record_build_cf = [&](const std::string& canon) {
        if (canon.empty()) return;
        if (std::find(root_ast.resolved_build_cfs.begin(), root_ast.resolved_build_cfs.end(), canon) == root_ast.resolved_build_cfs.end()) {
            root_ast.resolved_build_cfs.push_back(canon);
        }
        if (std::find(plan.resolved_build_cfs.begin(), plan.resolved_build_cfs.end(), canon) == plan.resolved_build_cfs.end()) {
            plan.resolved_build_cfs.push_back(canon);
        }
    };

    if (!root_ast.path.empty()) {
        std::error_code ec;
        auto root_canon = std::filesystem::weakly_canonical(root_ast.path, ec);
        std::string root_canon_str = (!ec && !root_canon.empty()) ? root_canon.string() : root_ast.path;
        visited_files.insert(root_canon_str);
        file_canon_to_pkg_tag[root_canon_str] = default_pkg;
        record_source_file(root_canon_str);
    }
    {
        std::error_code ec;
        auto root_bcf = root_base_dir / "build.cf";
        if (std::filesystem::exists(root_bcf, ec)) {
            std::string bcf_canon = std::filesystem::weakly_canonical(root_bcf, ec).string();
            visited_build_cfs.insert(bcf_canon);
            record_build_cf(bcf_canon);
        }
    }

    struct WorkItem {
        std::filesystem::path base_dir;
        frontend::ImportDecl imp;
        bool is_auto_sibling = false;
        std::string importer_pkg{};
        std::optional<std::size_t> file_import_idx{};
    };
    std::deque<WorkItem> queue;
    std::unordered_set<std::string> scanned_test_files;
    auto scan_test_idents = [&](const std::filesystem::path& test_path, const std::string& expected_pkg) {
        std::error_code tec;
        std::string tcanon = std::filesystem::weakly_canonical(test_path, tec).string();
        if (tcanon.empty()) tcanon = test_path.string();
        if (!scanned_test_files.insert(tcanon).second) return;
        auto traw = read_file_or_overlay(test_path, source_overlays);
        if (!traw) return;
        auto toks = frontend::tokenize(test_path.string(), *traw);
        if (!toks || toks->size() < 2) return;
        if ((*toks)[0].kind != frontend::TokenKind::KwPackage || (*toks)[1].kind != frontend::TokenKind::Ident) return;
        const std::string& pkg = expected_pkg.empty() ? (*toks)[1].lexeme : expected_pkg;
        if ((*toks)[1].lexeme != pkg) return;
        auto& idents = root_ast.sibling_test_idents[pkg];
        for (const auto& tk : *toks) {
            if (tk.kind == frontend::TokenKind::Ident) {
                idents.insert(tk.lexeme);
            }
        }
    };

    // 0. Automatically discover same-directory sibling `.cf` files with matching `package_name` (ERG-02a / ERG-02b)
    const bool entry_file_only = explicit_entry_file_only() && !is_test_entry && root_ast.package_name == "main" && root_has_main;
    if (!root_ast.package_name.empty() && !entry_file_only) {
        std::error_code ec;
        std::vector<std::filesystem::path> sibling_candidates;
        for (const auto& entry : std::filesystem::directory_iterator(root_base_dir, ec)) {
            if (!entry.is_regular_file()) continue;
            auto fname = entry.path().filename().string();
            if (entry.path().extension() != ".cf" || fname == "build.cf") continue;
            if (!is_test_entry && fname.ends_with("_test.cf")) {
                scan_test_idents(entry.path(), default_pkg);
                continue;
            }
            if (!is_platform_file_enabled(entry.path(), plan)) continue;
            sibling_candidates.push_back(entry.path());
        }
        std::sort(sibling_candidates.begin(), sibling_candidates.end());
        for (const auto& sib_path : sibling_candidates) {
            std::string canon = std::filesystem::weakly_canonical(sib_path, ec).string();
            if (visited_files.contains(canon)) continue;
            frontend::ImportDecl sib_imp;
            sib_imp.is_cpp = false;
            sib_imp.path = "./" + sib_path.filename().string();
            queue.push_back({root_base_dir, std::move(sib_imp), true, default_pkg, std::nullopt});
        }
    }

    for (auto imp_copy : root_ast.imports) {
        if (imp_copy.source_path.empty()) imp_copy.source_path = root_ast.path;
        if (imp_copy.package_name.empty()) imp_copy.package_name = default_pkg;
        const std::size_t idx = root_ast.file_imports.size();
        root_ast.file_imports.push_back(imp_copy);
        queue.push_back({root_base_dir, std::move(imp_copy), false, default_pkg, idx});
    }

    while (!queue.empty()) {
        auto item = std::move(queue.front());
        queue.pop_front();

        const auto& imp = item.imp;
        const auto& base_dir = item.base_dir;

        if (!imp.is_foreign() && (imp.path.starts_with("./") || imp.path.starts_with("../"))) {
            std::filesystem::path target = base_dir / imp.path;
            std::vector<std::filesystem::path> cf_files;
            std::filesystem::path pkg_dir;

            // Subpackage build.cf check (subpackage manifest checks)
            std::filesystem::path candidate_dir = std::filesystem::is_directory(target) ? target : target.parent_path();
            if (!candidate_dir.empty()) {
                auto sub_build_cf = candidate_dir / "build.cf";
                std::string sub_bcf_canon = std::filesystem::weakly_canonical(sub_build_cf).string();
                if (std::filesystem::exists(sub_build_cf) && !visited_build_cfs.contains(sub_bcf_canon)) {
                    visited_build_cfs.insert(sub_bcf_canon);
                    record_build_cf(sub_bcf_canon);
                    auto parsed = parse_build_cf(sub_build_cf, plan.target_triple);
                    if (!parsed) return std::unexpected(parsed.error());
                    auto add_sub_sources_dep = [&](const std::string& dep_name,
                                                   const std::vector<std::string>& srcs,
                                                   const std::vector<std::string>& incs,
                                                   const std::vector<std::string>& defs,
                                                   const std::vector<std::string>& cfs) {
                        if (srcs.empty()) return;
                        for (const auto& ed : plan.external_deps) {
                            if (ed.name == dep_name) return;
                        }
                        ExternalDepSpec dep;
                        dep.name = dep_name;
                        dep.driver = "CC";
                        dep.source = ".";
                        dep.base_dir = candidate_dir;
                        dep.sources = srcs;
                        dep.includes = incs;
                        for (const auto& d : parsed->defines) {
                            auto eq = d.find('=');
                            if (eq == std::string::npos) dep.defines[d] = "1";
                            else dep.defines[d.substr(0, eq)] = d.substr(eq + 1);
                        }
                        for (const auto& d : defs) {
                            auto eq = d.find('=');
                            if (eq == std::string::npos) dep.defines[d] = "1";
                            else dep.defines[d.substr(0, eq)] = d.substr(eq + 1);
                        }
                        for (const auto& c : parsed->cflags) {
                            for (auto& tok : split_ws(c)) dep.extra_cflags.push_back(std::move(tok));
                        }
                        for (const auto& c : cfs) {
                            for (auto& tok : split_ws(c)) dep.extra_cflags.push_back(std::move(tok));
                        }
                        plan.external_deps.push_back(std::move(dep));
                    };
                    apply_manifest_pkg_fields(
                        plan,
                        candidate_dir,
                        parsed->pkg_config,
                        parsed->libraries,
                        parsed->frameworks,
                        parsed->includes,
                        parsed->defines,
                        parsed->cflags,
                        parsed->ldflags
                    );
                    add_sub_sources_dep("__bcf_sub_pkg_sources_" + candidate_dir.filename().string(), parsed->sources, parsed->includes, {}, {});
                    if (plan.swift_bridging_header.empty() && !parsed->swift_bridging_header.empty()) {
                        plan.swift_bridging_header = parsed->swift_bridging_header;
                    }
                    for (const auto& lib : parsed->link_libs) {
                        if (!lib.empty() && std::ranges::find(plan.extra_link_libs, lib) == plan.extra_link_libs.end()) {
                            plan.extra_link_libs.push_back(lib);
                        }
                    }
                    for (const auto& ex : parsed->executables) {
                        apply_manifest_pkg_fields(
                            plan,
                            candidate_dir,
                            ex.pkg_config,
                            ex.libraries,
                            ex.frameworks,
                            ex.includes,
                            ex.defines,
                            ex.cflags,
                            ex.ldflags
                        );
                        add_sub_sources_dep("__bcf_sub_exe_" + ex.name + "_sources", ex.sources, ex.includes, ex.defines, ex.cflags);
                    }
                    std::vector<std::string> sub_dep_refs = parsed->deps;
                    if (!parsed->executables.empty() && parsed->deps.empty()) {
                        // Subpackages imported as libraries inherit package-level deps only; executable-only deps stay scoped.
                    }
                    for (auto& dep : collect_selected_external_deps(*parsed, sub_dep_refs, {})) {
                        bool exists_already = false;
                        for (const auto& ed : plan.external_deps) {
                            if (ed.name == dep.name) { exists_already = true; break; }
                        }
                        if (!exists_already) {
                            plan.external_deps.push_back(std::move(dep));
                        }
                    }
                    if (!source_overlays && !parsed->pre_build.empty()) {
                        if (auto r = run_pre_build_tasks(*parsed, parsed->pre_build, candidate_dir, runtime_dir, plan.target_triple, &plan.pre_build_tasks); !r) {
                            return std::unexpected(r.error());
                        }
                    } else if (!parsed->pre_build.empty()) {
                        for (const auto& ref : parsed->pre_build) {
                            for (const auto& t : parsed->tasks) {
                                if (t.name == ref || t.var_name == ref) {
                                    plan.pre_build_tasks.push_back(t);
                                    break;
                                }
                            }
                        }
                    }
                }
            }

            if (std::filesystem::is_directory(target)) {
                pkg_dir = target;
                for (const auto& entry : std::filesystem::directory_iterator(target)) {
                    auto fname = entry.path().filename().string();
                    if (!entry.is_regular_file() || entry.path().extension() != ".cf" || fname == "build.cf") continue;
                    if (fname.ends_with("_test.cf")) {
                        if (!is_test_entry) {
                            scan_test_idents(entry.path(), "");
                        }
                        continue;
                    }
                    if (is_platform_file_enabled(entry.path(), plan)) {
                        cf_files.push_back(entry.path());
                    }
                }
                std::sort(cf_files.begin(), cf_files.end());
            } else if (std::filesystem::exists(target.string() + ".cf")) {
                cf_files.push_back(target.string() + ".cf");
                pkg_dir = target.parent_path();
            } else if (std::filesystem::exists(target)) {
                cf_files.push_back(target);
                pkg_dir = target.parent_path();
            } else {
                return std::unexpected(std::format("local package import not found: {}", imp.path));
            }

            plan.local_cf_packages.push_back(imp.path);
            std::string pkg_dir_canon;
            if (!pkg_dir.empty()) {
                std::error_code pdec;
                auto pcp = std::filesystem::weakly_canonical(pkg_dir, pdec);
                pkg_dir_canon = (!pdec && !pcp.empty()) ? pcp.string() : pkg_dir.lexically_normal().string();
                if (!item.is_auto_sibling && out_external_pkg_dirs != nullptr) {
                    out_external_pkg_dirs->insert(pkg_dir_canon);
                }
            }
            const bool dir_is_stripped =
                strip_pkg_dirs != nullptr && !pkg_dir_canon.empty() && strip_pkg_dirs->contains(pkg_dir_canon);

            for (const auto& fpath : cf_files) {
                std::string canon = std::filesystem::weakly_canonical(fpath).string();
                if (visited_files.contains(canon)) {
                    if (auto it = file_canon_to_pkg_tag.find(canon); it != file_canon_to_pkg_tag.end()) {
                        record_pkg_import(item.importer_pkg, it->second);
                        if (!item.is_auto_sibling && item.file_import_idx.has_value() &&
                            *item.file_import_idx < root_ast.file_imports.size()) {
                            auto& fi = root_ast.file_imports[*item.file_import_idx];
                            if (fi.resolved_pkg_name.empty()) {
                                fi.resolved_pkg_name = it->second;
                            }
                        }
                    }
                    continue;
                }

                const bool try_strip_local =
                    !item.is_auto_sibling &&
                    ((strip_external_pkg_bodies && !is_test_entry) || dir_is_stripped);
                std::expected<frontend::FileAST, std::string> sub_ast = try_strip_local
                    ? parse_or_get_stripped_ast(fpath, canon, source_overlays, true)
                    : parse_or_get_stripped_ast(fpath, canon, source_overlays, false);
                if (!sub_ast) {
                    if (item.is_auto_sibling) {
                        auto raw = read_file_or_overlay(fpath, source_overlays);
                        // Only skip if the sibling belongs to a different package; if it shares
                        // package_name or is a *_test.cf file, surface the syntax error!
                        std::string pkg_prefix = "package " + root_ast.package_name;
                        if (raw && !fpath.string().ends_with("_test.cf") &&
                            raw->find(pkg_prefix) == std::string::npos) {
                            continue;
                        }
                    }
                    return std::unexpected(sub_ast.error());
                }
                if (is_test_entry) {
                    if (auto raw = read_file_or_overlay(fpath, source_overlays)) {
                        frontend::append_doctests(fpath.string(), *raw, *sub_ast);
                    }
                }

                if (item.is_auto_sibling) {
                    if (sub_ast->package_name != root_ast.package_name) {
                        continue;
                    }
                    // Exclude sibling standalone examples/executables that also define `fn main()`
                    if (ast_has_top_level_main(*sub_ast)) {
                        if (root_has_main) {
                            continue;
                        }
                        root_has_main = true;
                    }
                }
                visited_files.insert(canon);

                std::string sub_pkg_tag;
                if (!sub_ast->package_name.empty() && sub_ast->package_name != root_ast.package_name) {
                    sub_pkg_tag = !imp.alias.empty() ? imp.alias : sub_ast->package_name;
                }
                const std::string target_pkg = sub_pkg_tag.empty() ? default_pkg : sub_pkg_tag;
                file_canon_to_pkg_tag[canon] = target_pkg;
                record_source_file(canon);
                record_pkg_import(item.importer_pkg, target_pkg);
                if (!item.is_auto_sibling && item.file_import_idx.has_value() &&
                    *item.file_import_idx < root_ast.file_imports.size()) {
                    auto& fi = root_ast.file_imports[*item.file_import_idx];
                    if (fi.resolved_pkg_name.empty()) {
                        fi.resolved_pkg_name = target_pkg;
                    }
                }

                // Recursively enqueue subpackage imports (subpackage imports)
                for (auto simp : sub_ast->imports) {
                    if (simp.source_path.empty()) simp.source_path = fpath.string();
                    simp.package_name = target_pkg;
                    const std::size_t idx = root_ast.file_imports.size();
                    root_ast.file_imports.push_back(simp);
                    queue.push_back({fpath.parent_path(), std::move(simp), false, target_pkg, idx});
                }

                // Preserve subpackage AST arena lifetime in root_ast
                if (sub_ast->arena) root_ast.child_arenas.push_back(sub_ast->arena);
                root_ast.child_arenas.insert(root_ast.child_arenas.end(),
                    sub_ast->child_arenas.begin(), sub_ast->child_arenas.end());

                // Merge AST declarations
                const std::string fpath_str = fpath.string();
                for (auto& st : sub_ast->structs) {
                    if (st.package_name.empty() && !sub_pkg_tag.empty()) {
                        st.package_name = sub_pkg_tag;
                    }
                    if (st.source_path.empty()) st.source_path = fpath_str;
                    root_ast.structs.push_back(std::move(st));
                }
                for (auto& en : sub_ast->enums) {
                    if (en.package_name.empty() && !sub_pkg_tag.empty()) {
                        en.package_name = sub_pkg_tag;
                    }
                    if (en.source_path.empty()) en.source_path = fpath_str;
                    root_ast.enums.push_back(std::move(en));
                }
                for (auto& ifc : sub_ast->interfaces) {
                    if (ifc.package_name.empty() && !sub_pkg_tag.empty()) {
                        ifc.package_name = sub_pkg_tag;
                    }
                    if (ifc.source_path.empty()) ifc.source_path = fpath_str;
                    root_ast.interfaces.push_back(std::move(ifc));
                }
                for (auto& ta : sub_ast->type_aliases) {
                    if (ta.package_name.empty() && !sub_pkg_tag.empty()) {
                        ta.package_name = sub_pkg_tag;
                    }
                    if (ta.source_path.empty()) ta.source_path = fpath_str;
                    root_ast.type_aliases.push_back(std::move(ta));
                }
                for (auto& gv : sub_ast->global_vars) {
                    if (gv.package_name.empty() && !sub_pkg_tag.empty()) {
                        gv.package_name = sub_pkg_tag;
                    }
                    if (gv.source_path.empty()) gv.source_path = fpath_str;
                }
                root_ast.global_vars.insert(root_ast.global_vars.begin(),
                    std::make_move_iterator(sub_ast->global_vars.begin()),
                    std::make_move_iterator(sub_ast->global_vars.end()));
                for (auto& fn : sub_ast->functions) {
                    if (fn.package_name.empty() && !sub_pkg_tag.empty()) {
                        fn.package_name = sub_pkg_tag;
                    }
                    if (fn.source_path.empty()) fn.source_path = fpath_str;
                }
                root_ast.functions.insert(root_ast.functions.begin(),
                    std::make_move_iterator(sub_ast->functions.begin()),
                    std::make_move_iterator(sub_ast->functions.end()));
                for (auto& td : sub_ast->tests) {
                    if (td.package_name.empty() && !sub_pkg_tag.empty()) {
                        td.package_name = sub_pkg_tag;
                    }
                    if (td.source_path.empty()) td.source_path = fpath_str;
                    root_ast.tests.push_back(std::move(td));
                }
            }
        } else if (!imp.is_foreign() && (imp.path.starts_with("core:") || imp.path.starts_with("ext:")) &&
                   cfire::StdlibRegistry::instance().is_cf_implemented(imp.path)) {
            const auto* std_entry = cfire::StdlibRegistry::instance().find(imp.path);
            if (!std_entry) {
                kept_imports.push_back(imp);
                continue;
            }
            const std::string target_pkg = std_entry->pkg_tag;
            const std::string alias_key = imp.alias.empty() ? std_entry->ns_alias : imp.alias;
            root_ast.pkg_import_aliases[item.importer_pkg][alias_key] = target_pkg;
            record_pkg_import(item.importer_pkg, target_pkg);
            if (item.file_import_idx.has_value() && *item.file_import_idx < root_ast.file_imports.size()) {
                auto& fi = root_ast.file_imports[*item.file_import_idx];
                if (fi.resolved_pkg_name.empty()) {
                    fi.resolved_pkg_name = target_pkg;
                }
            }
            for (const auto& ar : std_entry->runtime_archives) {
                if (std::find(plan.runtime_archives.begin(), plan.runtime_archives.end(), ar) == plan.runtime_archives.end()) {
                    plan.runtime_archives.push_back(ar);
                }
            }
            for (const auto& fpath : std_entry->cf_files) {
                std::error_code fec;
                auto canon_p = std::filesystem::weakly_canonical(fpath, fec);
                std::string canon = (!fec && !canon_p.empty()) ? canon_p.string() : fpath.string();
                if (visited_files.contains(canon)) continue;
                auto sub_ast = parse_or_get_stripped_ast(fpath, canon, source_overlays, strip_external_pkg_bodies);
                if (!sub_ast) return std::unexpected(sub_ast.error());
                visited_files.insert(canon);
                file_canon_to_pkg_tag[canon] = target_pkg;
                record_source_file(canon);

                for (auto simp : sub_ast->imports) {
                    if (simp.source_path.empty()) simp.source_path = fpath.string();
                    simp.package_name = target_pkg;
                    const std::size_t idx = root_ast.file_imports.size();
                    root_ast.file_imports.push_back(simp);
                    queue.push_back({fpath.parent_path(), std::move(simp), false, target_pkg, idx});
                }

                if (sub_ast->arena) root_ast.child_arenas.push_back(sub_ast->arena);
                root_ast.child_arenas.insert(root_ast.child_arenas.end(),
                    sub_ast->child_arenas.begin(), sub_ast->child_arenas.end());

                const std::string fpath_str = fpath.string();
                for (auto& st : sub_ast->structs) {
                    st.is_stdlib = true;
                    st.package_name = target_pkg;
                    if (st.source_path.empty()) st.source_path = fpath_str;
                    root_ast.structs.push_back(std::move(st));
                }
                for (auto& en : sub_ast->enums) {
                    en.is_stdlib = true;
                    en.package_name = target_pkg;
                    if (en.source_path.empty()) en.source_path = fpath_str;
                    root_ast.enums.push_back(std::move(en));
                }
                for (auto& ifc : sub_ast->interfaces) {
                    ifc.is_stdlib = true;
                    ifc.package_name = target_pkg;
                    if (ifc.source_path.empty()) ifc.source_path = fpath_str;
                    root_ast.interfaces.push_back(std::move(ifc));
                }
                for (auto& ta : sub_ast->type_aliases) {
                    ta.is_stdlib = true;
                    ta.package_name = target_pkg;
                    if (ta.source_path.empty()) ta.source_path = fpath_str;
                    root_ast.type_aliases.push_back(std::move(ta));
                }
                for (auto& gv : sub_ast->global_vars) {
                    gv.is_stdlib = true;
                    gv.package_name = target_pkg;
                    if (gv.source_path.empty()) gv.source_path = fpath_str;
                }
                root_ast.global_vars.insert(root_ast.global_vars.begin(),
                    std::make_move_iterator(sub_ast->global_vars.begin()),
                    std::make_move_iterator(sub_ast->global_vars.end()));
                for (auto& fn : sub_ast->functions) {
                    fn.is_stdlib = true;
                    fn.package_name = target_pkg;
                    if (fn.source_path.empty()) fn.source_path = fpath_str;
                }
                root_ast.functions.insert(root_ast.functions.begin(),
                    std::make_move_iterator(sub_ast->functions.begin()),
                    std::make_move_iterator(sub_ast->functions.end()));
            }
        } else {
            record_pkg_nonlocal(item.importer_pkg, imp);
            // Deduplicate non-local imports (C++ or core imports), preserving & merging attributes
            std::string imp_key = (imp.is_cpp ? "cpp:" : (imp.is_c ? "c:" : "cf:")) + imp.path + (imp.alias.empty() ? "" : ":" + imp.alias);
            if (!seen_non_local_imports.contains(imp_key)) {
                seen_non_local_imports.insert(imp_key);
                kept_imports.push_back(imp);
            } else {
                for (auto& existing : kept_imports) {
                    if (existing.is_cpp == imp.is_cpp && existing.is_c == imp.is_c && existing.path == imp.path && existing.alias == imp.alias) {
                        for (const auto& attr : imp.attrs) {
                            bool dup_attr = false;
                            for (const auto& ea : existing.attrs) {
                                if (ea.name == attr.name && ea.args == attr.args) {
                                    dup_attr = true;
                                    break;
                                }
                            }
                            if (!dup_attr) {
                                existing.attrs.push_back(attr);
                            }
                        }
                        break;
                    }
                }
            }
        }
    }

    // Disambiguate colliding struct/enum/interface names across packages
    std::unordered_map<std::string, std::size_t> type_counts;
    for (const auto& st : root_ast.structs) type_counts[st.name]++;
    for (const auto& en : root_ast.enums) type_counts[en.name]++;
    for (const auto& ifc : root_ast.interfaces) type_counts[ifc.name]++;
    for (const auto& ta : root_ast.type_aliases) type_counts[ta.name]++;

    std::unordered_map<std::string, std::string> pkg_type_renames;
    for (auto& st : root_ast.structs) {
        if (st.is_stdlib && !st.package_name.empty()) {
            std::string mangled = std::format("cfire_std_{}__{}", st.package_name, st.name);
            pkg_type_renames[st.package_name + "." + st.name] = mangled;
            pkg_type_renames[st.package_name + "::" + st.name] = mangled;
            st.name = mangled;
        } else if (!st.package_name.empty() && type_counts[st.name] > 1) {
            std::string mangled = std::format("cfire_pkg_{}__{}", st.package_name, st.name);
            pkg_type_renames[st.package_name + "." + st.name] = mangled;
            pkg_type_renames[st.package_name + "::" + st.name] = mangled;
            st.name = mangled;
        }
    }
    for (auto& en : root_ast.enums) {
        if (en.is_stdlib && !en.package_name.empty()) {
            std::string mangled = std::format("cfire_std_{}__{}", en.package_name, en.name);
            pkg_type_renames[en.package_name + "." + en.name] = mangled;
            pkg_type_renames[en.package_name + "::" + en.name] = mangled;
            en.name = mangled;
        } else if (!en.package_name.empty() && type_counts[en.name] > 1) {
            std::string mangled = std::format("cfire_pkg_{}__{}", en.package_name, en.name);
            pkg_type_renames[en.package_name + "." + en.name] = mangled;
            pkg_type_renames[en.package_name + "::" + en.name] = mangled;
            en.name = mangled;
        }
    }
    for (auto& ifc : root_ast.interfaces) {
        if (ifc.is_stdlib && !ifc.package_name.empty()) {
            std::string mangled = std::format("cfire_std_{}__{}", ifc.package_name, ifc.name);
            pkg_type_renames[ifc.package_name + "." + ifc.name] = mangled;
            pkg_type_renames[ifc.package_name + "::" + ifc.name] = mangled;
            ifc.name = mangled;
        } else if (!ifc.package_name.empty() && type_counts[ifc.name] > 1) {
            std::string mangled = std::format("cfire_pkg_{}__{}", ifc.package_name, ifc.name);
            pkg_type_renames[ifc.package_name + "." + ifc.name] = mangled;
            pkg_type_renames[ifc.package_name + "::" + ifc.name] = mangled;
            ifc.name = mangled;
        }
    }
    for (auto& ta : root_ast.type_aliases) {
        if (ta.is_stdlib && !ta.package_name.empty()) {
            std::string mangled = std::format("cfire_std_{}__{}", ta.package_name, ta.name);
            pkg_type_renames[ta.package_name + "." + ta.name] = mangled;
            pkg_type_renames[ta.package_name + "::" + ta.name] = mangled;
            ta.name = mangled;
        } else if (!ta.package_name.empty() && type_counts[ta.name] > 1) {
            std::string mangled = std::format("cfire_pkg_{}__{}", ta.package_name, ta.name);
            pkg_type_renames[ta.package_name + "." + ta.name] = mangled;
            pkg_type_renames[ta.package_name + "::" + ta.name] = mangled;
            ta.name = mangled;
        }
    }

    if (!pkg_type_renames.empty()) {
        auto resolve_type_name = [&](const std::string& tname, const std::string& cur_pkg) -> std::string {
            if (auto it = pkg_type_renames.find(tname); it != pkg_type_renames.end()) {
                return it->second;
            }
            if (!cur_pkg.empty()) {
                if (auto it = pkg_type_renames.find(cur_pkg + "." + tname); it != pkg_type_renames.end()) {
                    return it->second;
                }
            }
            if (auto sp = tname.find_first_of(".:"); sp != std::string::npos) {
                const bool is_dc = (tname[sp] == ':' && sp + 1 < tname.size() && tname[sp + 1] == ':');
                std::string mod = tname.substr(0, sp);
                std::string rest = tname.substr(sp + (is_dc ? 2 : 1));
                auto check_alias = [&](const std::string& scope_pkg) -> std::string {
                    if (auto ait = root_ast.pkg_import_aliases.find(scope_pkg); ait != root_ast.pkg_import_aliases.end()) {
                        if (auto pit = ait->second.find(mod); pit != ait->second.end()) {
                            if (auto rit = pkg_type_renames.find(pit->second + "." + rest); rit != pkg_type_renames.end()) {
                                return rit->second;
                            }
                        }
                    }
                    return {};
                };
                if (!cur_pkg.empty()) {
                    if (auto r = check_alias(cur_pkg); !r.empty()) return r;
                }
                if (auto r = check_alias(default_pkg); !r.empty()) return r;
                if (auto r = check_alias(""); !r.empty()) return r;
            }
            return tname;
        };

        auto rewrite_tref = [&](const auto& self, frontend::TypeRef& tr, const std::string& cur_pkg) -> void {
            tr.name = resolve_type_name(tr.name, cur_pkg);
            if (!tr.raw_name.empty()) tr.raw_name = resolve_type_name(tr.raw_name, cur_pkg);
            if (tr.elem_type) self(self, *tr.elem_type, cur_pkg);
            if (tr.key_type) self(self, *tr.key_type, cur_pkg);
            for (auto& ta : tr.type_args) self(self, ta, cur_pkg);
            for (auto& tt : tr.tuple_types) self(self, tt, cur_pkg);
            for (auto& fp : tr.fn_params) self(self, fp, cur_pkg);
            if (tr.fn_ret) self(self, *tr.fn_ret, cur_pkg);
        };

        auto rewrite_expr = [&](const auto& self, const auto& rewrite_stmts, frontend::ExprPtr& e, const std::string& cur_pkg) -> void {
            if (!e) return;
            std::visit([&](auto& ex) {
                using T = std::decay_t<decltype(ex)>;
                if constexpr (std::is_same_v<T, frontend::IdentExpr>) {
                    if (auto col = ex.name.find("::"); col != std::string::npos) {
                        std::string prefix = ex.name.substr(0, col);
                        std::string rest = ex.name.substr(col + 2);
                        std::string resolved = resolve_type_name(prefix, cur_pkg);
                        if (resolved != prefix) {
                            ex.name = resolved + "::" + rest;
                        }
                    } else {
                        ex.name = resolve_type_name(ex.name, cur_pkg);
                    }
                } else if constexpr (std::is_same_v<T, frontend::UnaryExpr>) {
                    self(self, rewrite_stmts, ex.operand, cur_pkg);
                } else if constexpr (std::is_same_v<T, frontend::BinaryExpr>) {
                    self(self, rewrite_stmts, ex.left, cur_pkg);
                    self(self, rewrite_stmts, ex.right, cur_pkg);
                } else if constexpr (std::is_same_v<T, frontend::MemberExpr>) {
                    if (const auto* id = ex.object ? std::get_if<frontend::IdentExpr>(&ex.object->node) : nullptr) {
                        std::string joined = id->name + "." + ex.field;
                        std::string resolved = resolve_type_name(joined, cur_pkg);
                        if (resolved != joined) {
                            e->node = frontend::IdentExpr{std::move(resolved)};
                            return;
                        }
                    }
                    self(self, rewrite_stmts, ex.object, cur_pkg);
                } else if constexpr (std::is_same_v<T, frontend::IndexExpr>) {
                    self(self, rewrite_stmts, ex.object, cur_pkg);
                    self(self, rewrite_stmts, ex.index, cur_pkg);
                } else if constexpr (std::is_same_v<T, frontend::SliceExpr>) {
                    self(self, rewrite_stmts, ex.object, cur_pkg);
                    self(self, rewrite_stmts, ex.start, cur_pkg);
                    self(self, rewrite_stmts, ex.end, cur_pkg);
                } else if constexpr (std::is_same_v<T, frontend::StructLitExpr>) {
                    ex.type_name = resolve_type_name(ex.type_name, cur_pkg);
                    for (auto& ta : ex.type_args) rewrite_tref(rewrite_tref, ta, cur_pkg);
                    for (auto& f : ex.fields) self(self, rewrite_stmts, f.value, cur_pkg);
                } else if constexpr (std::is_same_v<T, frontend::ArrayLitExpr> || std::is_same_v<T, frontend::TupleExpr>) {
                    for (auto& el : ex.elements) self(self, rewrite_stmts, el, cur_pkg);
                } else if constexpr (std::is_same_v<T, frontend::ClosureExpr>) {
                    for (auto& pt : ex.param_types) {
                        if (pt) rewrite_tref(rewrite_tref, *pt, cur_pkg);
                    }
                    if (ex.return_type) rewrite_tref(rewrite_tref, *ex.return_type, cur_pkg);
                    rewrite_stmts(rewrite_stmts, self, ex.body, cur_pkg);
                } else if constexpr (std::is_same_v<T, frontend::OrExpr>) {
                    self(self, rewrite_stmts, ex.inner, cur_pkg);
                    self(self, rewrite_stmts, ex.fallback_val, cur_pkg);
                    rewrite_stmts(rewrite_stmts, self, ex.handler_body, cur_pkg);
                } else if constexpr (std::is_same_v<T, frontend::TryExpr>) {
                    self(self, rewrite_stmts, ex.inner, cur_pkg);
                } else if constexpr (std::is_same_v<T, frontend::CallExpr>) {
                    self(self, rewrite_stmts, ex.callee, cur_pkg);
                    for (auto& ta : ex.type_args) rewrite_tref(rewrite_tref, ta, cur_pkg);
                    for (auto& a : ex.args) self(self, rewrite_stmts, a.value, cur_pkg);
                    if (ex.block_arg) {
                        for (auto& pt : ex.block_arg->param_types) {
                            if (pt) rewrite_tref(rewrite_tref, *pt, cur_pkg);
                        }
                        if (ex.block_arg->return_type) rewrite_tref(rewrite_tref, *ex.block_arg->return_type, cur_pkg);
                        rewrite_stmts(rewrite_stmts, self, ex.block_arg->body, cur_pkg);
                    }
                } else if constexpr (std::is_same_v<T, frontend::MatchExpr>) {
                    self(self, rewrite_stmts, ex.target, cur_pkg);
                    for (auto& arm : ex.arms) {
                        if (!arm.enum_prefix.empty()) arm.enum_prefix = resolve_type_name(arm.enum_prefix, cur_pkg);
                        for (auto& pat : arm.patterns) {
                            if (!pat.enum_prefix.empty()) pat.enum_prefix = resolve_type_name(pat.enum_prefix, cur_pkg);
                        }
                        if (arm.guard) self(self, rewrite_stmts, arm.guard, cur_pkg);
                        rewrite_stmts(rewrite_stmts, self, arm.body, cur_pkg);
                    }
                } else if constexpr (std::is_same_v<T, frontend::OldExpr>) {
                    self(self, rewrite_stmts, ex.inner, cur_pkg);
                } else if constexpr (std::is_same_v<T, frontend::QuantifierExpr>) {
                    self(self, rewrite_stmts, ex.start, cur_pkg);
                    self(self, rewrite_stmts, ex.end, cur_pkg);
                    self(self, rewrite_stmts, ex.body, cur_pkg);
                }
            }, e->node);
        };

        auto rewrite_stmts = [&](const auto& self, const auto& rexpr, std::vector<frontend::StmtPtr>& stmts, const std::string& cur_pkg) -> void {
            for (auto& s : stmts) {
                if (!s) continue;
                std::visit([&](auto& st) {
                    using T = std::decay_t<decltype(st)>;
                    if constexpr (std::is_same_v<T, frontend::VarDeclStmt>) {
                        if (st.type) rewrite_tref(rewrite_tref, *st.type, cur_pkg);
                        rexpr(rexpr, self, st.init, cur_pkg);
                    } else if constexpr (std::is_same_v<T, frontend::DestructureVarDeclStmt>) {
                        rexpr(rexpr, self, st.init, cur_pkg);
                    } else if constexpr (std::is_same_v<T, frontend::AssignStmt>) {
                        rexpr(rexpr, self, st.target, cur_pkg);
                        rexpr(rexpr, self, st.value, cur_pkg);
                    } else if constexpr (std::is_same_v<T, frontend::DestructureAssignStmt>) {
                        for (auto& t : st.targets) rexpr(rexpr, self, t, cur_pkg);
                        rexpr(rexpr, self, st.value, cur_pkg);
                    } else if constexpr (std::is_same_v<T, frontend::DeferStmt>) {
                        rexpr(rexpr, self, st.call, cur_pkg);
                        self(self, rexpr, st.body, cur_pkg);
                    } else if constexpr (std::is_same_v<T, frontend::ReturnStmt>) {
                        rexpr(rexpr, self, st.value, cur_pkg);
                    } else if constexpr (std::is_same_v<T, frontend::IfStmt>) {
                        rexpr(rexpr, self, st.cond, cur_pkg);
                        self(self, rexpr, st.then_body, cur_pkg);
                        self(self, rexpr, st.else_body, cur_pkg);
                    } else if constexpr (std::is_same_v<T, frontend::ForStmt>) {
                        rexpr(rexpr, self, st.iter_expr, cur_pkg);
                        rexpr(rexpr, self, st.range_end, cur_pkg);
                        self(self, rexpr, st.body, cur_pkg);
                    } else if constexpr (std::is_same_v<T, frontend::MatchStmt>) {
                        rexpr(rexpr, self, st.target, cur_pkg);
                        for (auto& arm : st.arms) {
                            if (!arm.enum_prefix.empty()) arm.enum_prefix = resolve_type_name(arm.enum_prefix, cur_pkg);
                            for (auto& pat : arm.patterns) {
                                if (!pat.enum_prefix.empty()) pat.enum_prefix = resolve_type_name(pat.enum_prefix, cur_pkg);
                            }
                            if (arm.guard) rexpr(rexpr, self, arm.guard, cur_pkg);
                            self(self, rexpr, arm.body, cur_pkg);
                        }
                    } else if constexpr (std::is_same_v<T, frontend::AsyncScopeStmt>) {
                        rexpr(rexpr, self, st.workers, cur_pkg);
                        self(self, rexpr, st.body, cur_pkg);
                    } else if constexpr (std::is_same_v<T, frontend::ExprStmt>) {
                        rexpr(rexpr, self, st.expr, cur_pkg);
                    }
                }, s->node);
            }
        };

        for (auto& st : root_ast.structs) {
            for (auto& tp : st.type_params) {
                for (auto& c : tp.constraints) c = resolve_type_name(c, st.package_name);
            }
            for (auto& fld : st.fields) {
                rewrite_tref(rewrite_tref, fld.type, st.package_name);
                rewrite_expr(rewrite_expr, rewrite_stmts, fld.default_val, st.package_name);
            }
        }
        for (auto& en : root_ast.enums) {
            for (auto& tp : en.type_params) {
                for (auto& c : tp.constraints) c = resolve_type_name(c, en.package_name);
            }
            for (auto& v : en.variants) {
                for (auto& pt : v.payload_types) rewrite_tref(rewrite_tref, pt, en.package_name);
            }
        }
        for (auto& ifc : root_ast.interfaces) {
            for (auto& m : ifc.methods) {
                for (auto& pt : m.param_types) rewrite_tref(rewrite_tref, pt, ifc.package_name);
                rewrite_tref(rewrite_tref, m.return_type, ifc.package_name);
            }
        }
        for (auto& ta : root_ast.type_aliases) {
            for (auto& tp : ta.type_params) {
                for (auto& c : tp.constraints) c = resolve_type_name(c, ta.package_name);
            }
            rewrite_tref(rewrite_tref, ta.target, ta.package_name);
        }
        for (auto& gv : root_ast.global_vars) {
            if (gv.type) rewrite_tref(rewrite_tref, *gv.type, gv.package_name);
            rewrite_expr(rewrite_expr, rewrite_stmts, gv.value, gv.package_name);
        }
        for (auto& fn : root_ast.functions) {
            for (auto& tp : fn.owner_type_params) {
                for (auto& c : tp.constraints) c = resolve_type_name(c, fn.package_name);
            }
            for (auto& tp : fn.type_params) {
                for (auto& c : tp.constraints) c = resolve_type_name(c, fn.package_name);
            }
            if (!fn.ctor_type.empty()) {
                std::string resolved_ctor = resolve_type_name(fn.ctor_type, fn.package_name);
                if (!fn.is_static_method && fn.name == "cfire_ctor_" + fn.ctor_type) {
                    fn.name = "cfire_ctor_" + resolved_ctor;
                }
                fn.ctor_type = std::move(resolved_ctor);
            }
            if (fn.receiver) rewrite_tref(rewrite_tref, fn.receiver->type, fn.package_name);
            for (auto& p : fn.params) {
                rewrite_tref(rewrite_tref, p.type, fn.package_name);
                if (p.default_val) rewrite_expr(rewrite_expr, rewrite_stmts, p.default_val, fn.package_name);
            }
            rewrite_tref(rewrite_tref, fn.return_type, fn.package_name);
            rewrite_stmts(rewrite_stmts, rewrite_expr, fn.body, fn.package_name);
        }
        for (auto& td : root_ast.tests) {
            for (auto& p : td.params) {
                rewrite_tref(rewrite_tref, p.type, td.package_name);
                if (p.default_val) rewrite_expr(rewrite_expr, rewrite_stmts, p.default_val, td.package_name);
            }
            for (auto& bv : td.bench_variations) {
                rewrite_tref(rewrite_tref, bv.inferred_type, td.package_name);
                for (auto& vx : bv.values) rewrite_expr(rewrite_expr, rewrite_stmts, vx, td.package_name);
                if (bv.source_expr) rewrite_expr(rewrite_expr, rewrite_stmts, bv.source_expr, td.package_name);
                if (bv.range_start) rewrite_expr(rewrite_expr, rewrite_stmts, bv.range_start, td.package_name);
                if (bv.range_end) rewrite_expr(rewrite_expr, rewrite_stmts, bv.range_end, td.package_name);
            }
            rewrite_stmts(rewrite_stmts, rewrite_expr, td.body, td.package_name);
        }
    }

    for (auto& st : root_ast.structs) {
        if (st.source_path.empty()) st.source_path = root_ast.path;
    }
    for (auto& en : root_ast.enums) {
        if (en.source_path.empty()) en.source_path = root_ast.path;
    }
    for (auto& ifc : root_ast.interfaces) {
        if (ifc.source_path.empty()) ifc.source_path = root_ast.path;
    }
    for (auto& gv : root_ast.global_vars) {
        if (gv.source_path.empty()) gv.source_path = root_ast.path;
    }
    for (auto& fn : root_ast.functions) {
        if (fn.source_path.empty()) fn.source_path = root_ast.path;
    }
    for (auto& td : root_ast.tests) {
        if (td.source_path.empty()) td.source_path = root_ast.path;
    }

    root_ast.imports = std::move(kept_imports);
    return {};
}

[[nodiscard]] CFIRE_INFRA_INLINE auto is_ios_target(std::string_view target) noexcept -> bool {
    return target == "ios" || target == "ios-sim" || target == "ios-simulator" ||
           target.find("-apple-ios") != std::string_view::npos;
}

[[nodiscard]] CFIRE_INFRA_INLINE auto is_ios_simulator_target(std::string_view target) noexcept -> bool {
    return target == "ios-sim" || target == "ios-simulator" ||
           (target.find("-apple-ios") != std::string_view::npos && target.find("simulator") != std::string_view::npos);
}

[[nodiscard]] CFIRE_INFRA_INLINE auto normalize_ios_triple(std::string_view target, std::string_view ios_min) -> std::string {
    std::string ver = ios_min.empty() ? std::string(kDefaultIosMinVersion) : std::string(ios_min);
    if (target == "ios-sim" || target == "ios-simulator") {
        return "arm64-apple-ios" + ver + "-simulator";
    }
    if (target == "ios") {
        return "arm64-apple-ios" + ver;
    }
    if (!ios_min.empty()) {
        if (auto pos = target.find("-apple-ios"); pos != std::string_view::npos) {
            std::string arch(target.substr(0, pos));
            bool sim = target.find("simulator") != std::string_view::npos;
            return arch + "-apple-ios" + ver + (sim ? "-simulator" : "");
        }
    }
    return std::string(target);
}

[[nodiscard]] CFIRE_INFRA_INLINE auto resolve_ios_sdk_path(bool simulator) -> std::expected<std::string, std::string> {
#if defined(__APPLE__)
    std::string sdk_name = simulator ? "iphonesimulator" : "iphoneos";
    std::string out = ProbeCache::instance().probe_ios_sdk_path(sdk_name);
    if (!out.empty() && std::filesystem::exists(out)) {
        return out;
    }
    return std::unexpected(std::format(
        "Xcode iOS SDK '{}' not found via xcrun.\n"
        "Ensure Xcode and the iOS platform SDK are installed (`xcode-select --install` or Xcode -> Settings -> Components).",
        sdk_name));
#else
    (void)simulator;
    return std::unexpected("iOS targets (--target ios-sim / ios) require macOS with Xcode installed.");
#endif
}

#endif // !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_INFRA_IMPL)

} // namespace cfire::build

#undef CFIRE_INFRA_INLINE
