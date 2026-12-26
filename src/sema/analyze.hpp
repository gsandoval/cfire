#pragma once
// src/sema/analyze.hpp — Top-Level AST Semantic Analysis Drivers

#include "types.hpp"
#include "json_support.hpp"
#include "type_capabilities.hpp"
#include "stdlib_index.hpp"
#include "../stdlib_registry.hpp"
#include "fn_checker.hpp"
#include "builtin_methods.hpp"
#include <algorithm>
#include <expected>
#include <format>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#ifdef CFIRE_SPLIT_TUS
#define CFIRE_SEMA_ANALYZE_INLINE
#else
#define CFIRE_SEMA_ANALYZE_INLINE inline
#endif

namespace cfire::frontend {

[[nodiscard]] CFIRE_SEMA_ANALYZE_INLINE auto analyze_resilient_ex(
    FileAST ast,
    std::unordered_map<std::string, std::vector<std::string>> pre_cpp_fn_params,
    std::unordered_map<std::string, std::string> pre_cpp_fn_returns,
    const AnalyzeOptions& opts
) -> CheckedFile;

[[nodiscard]] CFIRE_SEMA_ANALYZE_INLINE auto analyze_resilient(
    FileAST ast,
    std::unordered_map<std::string, std::vector<std::string>> pre_cpp_fn_params = {},
    std::unordered_map<std::string, std::string> pre_cpp_fn_returns = {}
) -> CheckedFile;

[[nodiscard]] CFIRE_SEMA_ANALYZE_INLINE auto analyze(
    FileAST ast,
    std::unordered_map<std::string, std::vector<std::string>> pre_cpp_fn_params = {},
    std::unordered_map<std::string, std::string> pre_cpp_fn_returns = {}
) -> std::expected<CheckedFile, std::string>;

#if !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_SEMA_STMT_IMPL)
[[nodiscard]] CFIRE_SEMA_ANALYZE_INLINE auto analyze_resilient_ex(
    FileAST ast,
    std::unordered_map<std::string, std::vector<std::string>> pre_cpp_fn_params,
    std::unordered_map<std::string, std::string> pre_cpp_fn_returns,
    const AnalyzeOptions& opts
) -> CheckedFile {
    CheckedFile cf;
    cf.ast = std::move(ast);
    cf.cpp_fn_params = std::move(pre_cpp_fn_params);
    cf.cpp_fn_returns = std::move(pre_cpp_fn_returns);
    cf.has_cpp_interop = false;

    // Populate import qualifiers, aliases, and shadowed default qualifiers
    std::unordered_set<std::string> unaliased_core_modules;
    bool has_unaliased_cpp = false;
    bool has_unaliased_c = false;
    for (const auto& imp : cf.ast.imports) {
        if (imp.is_cpp) {
            if (!imp.alias.empty() && imp.alias != "cpp") {
                cf.cpp_qualifiers.insert(imp.alias);
                cf.cpp_alias_to_header[imp.alias] = imp.path;
            } else {
                has_unaliased_cpp = true;
                cf.cpp_qualifiers.insert("cpp");
                cf.cpp_alias_to_header["cpp"] = imp.path;
            }
        } else if (imp.is_c) {
            if (!imp.alias.empty() && imp.alias != "c") {
                cf.c_qualifiers.insert(imp.alias);
                cf.c_alias_to_header[imp.alias] = imp.path;
            } else {
                has_unaliased_c = true;
                cf.c_qualifiers.insert("c");
                cf.c_alias_to_header["c"] = imp.path;
            }
        } else {
            auto [ns_alias, is_vendor] = cfire::modules::canonical_ns_for_import(imp.path);
            if (is_vendor) {
                std::string vendor_key = ns_alias;
                if (!imp.alias.empty() && imp.alias != vendor_key && imp.alias != ns_alias) {
                    cf.vendor_aliases[imp.alias] = vendor_key;
                    cf.shadowed_default_qualifiers[vendor_key] = imp.alias;
                    if (ns_alias != imp.alias) {
                        cf.shadowed_default_qualifiers[ns_alias] = imp.alias;
                    }
                } else {
                    std::string active = imp.alias.empty() ? vendor_key : imp.alias;
                    cf.vendor_aliases[active] = vendor_key;
                    cf.vendor_aliases[vendor_key] = vendor_key;
                    cf.vendor_aliases[ns_alias] = vendor_key;
                    unaliased_core_modules.insert(vendor_key);
                    unaliased_core_modules.insert(ns_alias);
                }
            } else {
                std::string canon_ns = ns_alias;
                if (canon_ns.empty()) {
                    auto slash = imp.path.rfind('/');
                    auto colon = imp.path.rfind(':');
                    std::size_t sep = (colon != std::string::npos && slash != std::string::npos) ? std::max(colon, slash) : (colon != std::string::npos ? colon : slash);
                    canon_ns = (sep == std::string::npos) ? imp.path : imp.path.substr(sep + 1);
                }
                if (!imp.alias.empty() && imp.alias != canon_ns) {
                    cf.core_aliases[imp.alias] = canon_ns;
                    cf.shadowed_default_qualifiers[canon_ns] = imp.alias;
                } else {
                    std::string active = imp.alias.empty() ? canon_ns : imp.alias;
                    cf.core_aliases[active] = canon_ns;
                    unaliased_core_modules.insert(canon_ns);
                }
            }
        }
    }
    for (const auto& fn : cf.ast.functions) if (!fn.package_name.empty()) cf.local_package_names.insert(fn.package_name);
    for (const auto& st : cf.ast.structs) if (!st.package_name.empty()) cf.local_package_names.insert(st.package_name);
    for (const auto& en : cf.ast.enums) if (!en.package_name.empty()) cf.local_package_names.insert(en.package_name);
    for (const auto& gv : cf.ast.global_vars) if (!gv.package_name.empty()) cf.local_package_names.insert(gv.package_name);
    for (const auto& ifc : cf.ast.interfaces) if (!ifc.package_name.empty()) cf.local_package_names.insert(ifc.package_name);
    for (const auto& ta : cf.ast.type_aliases) if (!ta.package_name.empty()) cf.local_package_names.insert(ta.package_name);
    if (!cf.ast.package_name.empty() && cf.ast.package_name != "main") cf.local_package_names.insert(cf.ast.package_name);

    for (const auto& st : cf.ast.structs) {
        if (!st.package_name.empty()) {
            auto& s = cf.pkg_nominal_types[st.package_name];
            s.insert(st.name);
            s.insert(std::string(CheckedFile::strip_pkg_mangle_sv(st.name)));
        }
    }
    for (const auto& en : cf.ast.enums) {
        if (!en.package_name.empty()) {
            auto& s = cf.pkg_nominal_types[en.package_name];
            s.insert(en.name);
            s.insert(std::string(CheckedFile::strip_pkg_mangle_sv(en.name)));
        }
    }
    for (const auto& gv : cf.ast.global_vars) {
        cf.all_global_var_names.insert(gv.name);
    }
    for (const auto& imp : cf.ast.file_imports) {
        if (imp.is_foreign() || imp.resolved_pkg_name.empty()) continue;
        std::string imp_file = cf.normalize_file_key(
            imp.source_path.empty() ? std::string_view(cf.ast.path) : std::string_view(imp.source_path));
        auto& qmap = cf.file_pkg_qualifiers[imp_file];
        if (!imp.alias.empty()) {
            qmap.try_emplace(imp.alias, imp.resolved_pkg_name);
        } else {
            auto [ns, _] = cfire::modules::canonical_ns_for_import(imp.path);
            if (!ns.empty()) qmap.try_emplace(ns, imp.resolved_pkg_name);
            auto slash = imp.path.rfind('/');
            std::string_view tail = (slash == std::string::npos) ? std::string_view(imp.path) : std::string_view(imp.path).substr(slash + 1);
            if (!tail.empty()) qmap.try_emplace(std::string(tail), imp.resolved_pkg_name);
        }
        cf.file_target_pkg_aliases[imp_file][imp.resolved_pkg_name].push_back(
            !imp.alias.empty() ? imp.alias : imp.resolved_pkg_name);
    }
    {
        const auto& ns_imps = !cf.ast.file_imports.empty() ? cf.ast.file_imports : cf.ast.imports;
        for (const auto& imp : ns_imps) {
            if (!imp.alias.empty()) cf.imported_ns_set.insert(imp.alias);
            if (!imp.path.empty()) cf.imported_ns_set.insert(imp.path);
            auto colon = imp.path.rfind(':');
            auto slash = imp.path.rfind('/');
            std::size_t sep = std::string::npos;
            if (colon != std::string::npos && slash != std::string::npos) sep = std::max(colon, slash);
            else if (colon != std::string::npos) sep = colon;
            else sep = slash;
            std::string_view tail = (sep == std::string::npos) ? std::string_view(imp.path) : std::string_view(imp.path).substr(sep + 1);
            if (!tail.empty()) cf.imported_ns_set.insert(std::string(tail));
        }
        for (const auto& imp : cf.ast.imports) {
            if (!imp.alias.empty()) cf.all_import_tails.insert(imp.alias);
            auto slash = imp.path.rfind('/');
            std::string_view tail = (slash == std::string::npos) ? std::string_view(imp.path) : std::string_view(imp.path).substr(slash + 1);
            if (!tail.empty()) cf.all_import_tails.insert(std::string(tail));
        }
    }

    for (const auto& un : unaliased_core_modules) {
        cf.shadowed_default_qualifiers.erase(un);
    }
    for (const auto& lp : cf.local_package_names) {
        cf.shadowed_default_qualifiers.erase(lp);
    }
    if (!cf.cpp_qualifiers.empty()) {
        cf.has_cpp_interop = true;
    }
    if (!cf.c_qualifiers.empty()) {
        cf.has_c_interop = true;
    }
    if (has_unaliased_cpp) {
        cf.shadowed_default_qualifiers.erase("cpp");
    } else if (!cf.cpp_qualifiers.empty() && !cf.cpp_qualifiers.contains("cpp")) {
        cf.shadowed_default_qualifiers["cpp"] = *cf.cpp_qualifiers.begin();
    }
    if (has_unaliased_c) {
        cf.shadowed_default_qualifiers.erase("c");
    } else if (!cf.c_qualifiers.empty() && !cf.c_qualifiers.contains("c")) {
        cf.shadowed_default_qualifiers["c"] = *cf.c_qualifiers.begin();
    }

    // 0a. Check Module Imports
    for (const auto& imp : cf.ast.imports) {
        if (!imp.is_foreign()) {
            if (auto canon = cfire::modules::canonical_import_for_wrong_prefix(imp.path); !canon.empty()) {
                if (imp.path.starts_with("ext:") == canon.starts_with("ext:")) {
                    cf.add_error(cfire::diag::diag(cf.ast.path, imp.line, 0, "cfire/INVALID-IMPORT", std::format("module '{}' is a non-canonical import path and must be imported as '{}'", imp.path, canon), {{"from", imp.path}, {"to", canon}}));
                } else if (canon == "ext:crypto/sodium") {
                    cf.add_error(cfire::diag::diag(cf.ast.path, imp.line, 0, "cfire/INVALID-IMPORT", std::format("module '{}' requires native libsodium and must be imported as 'ext:crypto/sodium'", imp.path), {{"from", imp.path}, {"to", "ext:crypto/sodium"}}));
                } else if (canon.starts_with("ext:")) {
                    cf.add_error(cfire::diag::diag(cf.ast.path, imp.line, 0, "cfire/INVALID-IMPORT", std::format("module '{}' requires a native extension engine and must be imported as '{}'", imp.path, canon), {{"from", imp.path}, {"to", canon}}));
                } else {
                    cf.add_error(cfire::diag::diag(cf.ast.path, imp.line, 0, "cfire/INVALID-IMPORT", std::format("module '{}' is part of the zero-setup core standard library and must be imported as '{}'", imp.path, canon), {{"from", imp.path}, {"to", canon}}));
                }
            } else if (std::find(kRetiredModules.begin(), kRetiredModules.end(), imp.path) != kRetiredModules.end()) {
                std::string_view what = imp.path == "core:str" ? "'str' methods (s.trim(), s.split(sep), str.join(parts, sep), i32.parse(s))"
                                                               : "slice methods (xs.sort(), xs.sort_by(f), xs.binary_search(v))";
                cf.add_error(cfire::diag::diag(cf.ast.path, imp.line, 0, "cfire/RETIRED-API", std::format("module '{}' has been retired; use {}", imp.path, what), {{"rewrite", "delete_line"}, {"from", imp.path}}));
            } else if (imp.path == "vendor:raylib" || imp.path == "vendor:raygui") {
                // raylib is no longer bundled. Native library linkage lives in build.cf or --pkg-config.
                cf.add_error(cfire::diag::diag(cf.ast.path, imp.line, 0, "cfire/RETIRED-API", std::format(
                    "module '{}' has been retired; cfire no longer bundles raylib. Use 'ext:webui' for GUIs, or import \"raylib.h\" via 'import cpp \"raylib.h\"' with 'PkgConfig: [\"raylib\"]' in 'build.cf' (or '--pkg-config raylib')", imp.path)));
            } else if (imp.path.starts_with("pkg:")) {
                cf.add_error(cfire::diag::diag(cf.ast.path, imp.line, 0, "cfire/RETIRED-API", std::format(
                    "import prefix 'pkg:' in '{}' has been retired; use built-in 'core:*' or 'ext:*' modules, or relative './...' paths for local packages", imp.path)));
            } else if (!imp.path.starts_with("./") && !imp.path.starts_with("../") && !imp.path.ends_with(".cf") && !cfire::modules::is_known_module(imp.path)) {
                std::string best_match;
                std::size_t best_dist = 5;
                for (std::string_view km : cfire::modules::known_module_paths()) {
                    std::size_t d = StdlibCatalogIndex::edit_distance(imp.path, km);
                    if (d < best_dist) {
                        best_dist = d;
                        best_match = std::string(km);
                    }
                }
                std::string hint = best_match.empty() ? "" : std::format("; did you mean '{}'?", best_match);
                cf.add_error(cfire::diag::diag(cf.ast.path, imp.line, 0, "cfire/UNKNOWN-MODULE", std::format("unknown module '{}'{}", imp.path, hint)));
            }
        }
        // Validate import attributes; retire legacy @pkg(...) and @define(...) onto build.cf / CLI flags.
        for (const auto& attr : imp.attrs) {
            if (attr.name == "pkg") {
                std::string pkg_hint = attr.args.empty() ? "\"libname\"" : std::format("\"{}\"", attr.args[0]);
                std::string cli_hint = attr.args.empty() ? "libname" : attr.args[0];
                cf.add_error(cfire::diag::diag(cf.ast.path, imp.line, 0, "cfire/RETIRED-API", std::format(
                    "attribute '@pkg(...)' on imports has been retired; move native linkage into 'build.cf' (PkgConfig: [{}] or Libraries: [...]) or pass '--pkg-config {}' for single-file builds",
                    pkg_hint, cli_hint)));
            } else if (attr.name == "define") {
                std::string bcf_hint;
                std::string cli_hint;
                if (attr.args.empty()) {
                    bcf_hint = "Defines: [\"MACRO\"] or build.Define(\"MACRO\")";
                    cli_hint = "--define MACRO' ('-DMACRO";
                } else if (attr.args.size() == 1) {
                    bcf_hint = std::format("Defines: [\"{}\"] or build.Define(\"{}\")", attr.args[0], attr.args[0]);
                    cli_hint = std::format("--define {}' ('-D{}", attr.args[0], attr.args[0]);
                } else {
                    bcf_hint = std::format("Defines: {{ {}: \"{}\" }} or build.Define(\"{}\", \"{}\")",
                        attr.args[0], attr.args[1], attr.args[0], attr.args[1]);
                    cli_hint = std::format("--define {}={}' ('-D{}={}", attr.args[0], attr.args[1], attr.args[0], attr.args[1]);
                }
                cf.add_error(cfire::diag::diag(cf.ast.path, imp.line, 0, "cfire/RETIRED-API", std::format(
                    "attribute '@define(...)' on imports has been retired; move preprocessor macro definitions into 'build.cf' ({}) or pass '{}' for single-file builds",
                    bcf_hint, cli_hint)));
            } else {
                cf.add_error(cfire::diag::diag(cf.ast.path, imp.line, 0, "cfire/INVALID-ATTRIBUTE",
                    std::format("unknown import attribute '@{}'; imports do not accept attributes (declare native linkage and preprocessor defines in 'build.cf')", attr.name)));
            }
        }
    }

    // 0b. Check Duplicate Symbol Declarations
    struct DeclLocation {
        std::string path;
        int line = 1;
        int col = 1;
    };
    std::unordered_map<std::string, DeclLocation> declared_types;
    std::unordered_map<std::string, DeclLocation> declared_functions;
    std::unordered_map<std::string, DeclLocation> declared_methods;
    std::unordered_map<std::string, DeclLocation> declared_globals;

    for (const auto& st : cf.ast.structs) {
        std::string st_path = st.source_path.empty() ? cf.ast.path : st.source_path;
        if (auto it = declared_types.find(st.name); it != declared_types.end()) {
            cf.add_error(cfire::diag::diag(st_path, st.line, 0, "cfire/DUPLICATE-DECLARATION", std::format("duplicate declaration of type '{}'; previously declared at {}:{}", st.name, it->second.path, it->second.line)));
        } else {
            declared_types[st.name] = DeclLocation{st_path, st.line, 1};
        }
    }

    for (const auto& en : cf.ast.enums) {
        std::string en_path = en.source_path.empty() ? cf.ast.path : en.source_path;
        if (auto it = declared_types.find(en.name); it != declared_types.end()) {
            cf.add_error(cfire::diag::diag(en_path, en.line, 0, "cfire/DUPLICATE-DECLARATION", std::format("duplicate declaration of type '{}'; previously declared at {}:{}", en.name, it->second.path, it->second.line)));
        } else {
            declared_types[en.name] = DeclLocation{en_path, en.line, 1};
        }

        std::unordered_map<std::string, DeclLocation> seen_variants;
        for (const auto& v : en.variants) {
            if (auto vit = seen_variants.find(v.name); vit != seen_variants.end()) {
                cf.add_error(cfire::diag::diag(en_path, v.line, 0, "cfire/DUPLICATE-DECLARATION", std::format("duplicate declaration of enum variant '{}.{}'; previously declared at {}:{}", en.name, v.name, vit->second.path, vit->second.line)));
            } else {
                seen_variants[v.name] = DeclLocation{en_path, v.line, 1};
            }
        }
    }

    for (const auto& ta : cf.ast.type_aliases) {
        std::string ta_path = ta.source_path.empty() ? cf.ast.path : ta.source_path;
        if (auto it = declared_types.find(ta.name); it != declared_types.end()) {
            cf.add_error(cfire::diag::diag(ta_path, ta.line, 0, "cfire/DUPLICATE-DECLARATION", std::format("duplicate declaration of type '{}'; previously declared at {}:{}", ta.name, it->second.path, it->second.line)));
        } else {
            declared_types[ta.name] = DeclLocation{ta_path, ta.line, 1};
        }
    }

    for (const auto& gv : cf.ast.global_vars) {
        std::string gv_path = gv.source_path.empty() ? cf.ast.path : gv.source_path;
        std::string pkg = gv.package_name.empty() ? cf.ast.package_name : gv.package_name;
        std::string gv_key = pkg + "::" + gv.name;
        if (auto it = declared_globals.find(gv_key); it != declared_globals.end()) {
            cf.add_error(cfire::diag::diag(gv_path, gv.line, 0, "cfire/DUPLICATE-DECLARATION", std::format("duplicate declaration of variable '{}'; previously declared at {}:{}", gv.name, it->second.path, it->second.line)));
        } else {
            declared_globals[gv_key] = DeclLocation{gv_path, gv.line, 1};
        }
    }

    // Lint clusters of 3+ identically prefixed integer constants (VIEW_*, MODE_*)
    struct PrefixConstInfo {
        std::string source_path;
        int line = 1;
        std::vector<std::string> const_names;
    };
    std::unordered_map<std::string, PrefixConstInfo> prefix_clusters;
    for (const auto& gv : cf.ast.global_vars) {
        if (gv.is_mut || !gv.value) continue;
        const auto* lit = std::get_if<LiteralExpr>(&gv.value->node);
        if (!lit || lit->kind != TokenKind::Int) continue;
        auto us = gv.name.find('_');
        if (us != std::string::npos && us > 0) {
            std::string pfx = gv.name.substr(0, us);
            auto& entry = prefix_clusters[pfx];
            if (entry.const_names.empty()) {
                entry.source_path = gv.source_path.empty() ? cf.ast.path : gv.source_path;
                entry.line = gv.line;
            }
            entry.const_names.push_back(gv.name);
        }
    }
    for (const auto& [pfx, info] : prefix_clusters) {
        std::string sp = std::filesystem::path(info.source_path).generic_string();
        if (sp.contains("/runtime/std/") || sp.contains("/vendor/")) continue;
        if (info.const_names.size() >= 3) {
            cf.add_warning(cfire::diag::diag(info.source_path, info.line, 0, "cfire/PREFER-ENUM", std::format("cluster of {} related integer constants with prefix '{}' detected; prefer an enum instead", info.const_names.size(), pfx), {{"prefix", pfx}}));
        }
    }

    for (const auto& fn : cf.ast.functions) {
        std::string fn_path = fn.source_path.empty() ? cf.ast.path : fn.source_path;
        if (fn.receiver) {
            std::string m_key = fn.receiver->type.name + "." + fn.name;
            if (auto it = declared_methods.find(m_key); it != declared_methods.end()) {
                cf.add_error(cfire::diag::diag(fn_path, fn.line, 0, "cfire/DUPLICATE-DECLARATION", std::format("duplicate declaration of method '{}.{}'; previously declared at {}:{}", fn.receiver->type.name, fn.name, it->second.path, it->second.line)));
            } else {
                declared_methods[m_key] = DeclLocation{fn_path, fn.line, 1};
            }
        } else {
            std::string pkg = fn.package_name.empty() ? cf.ast.package_name : fn.package_name;
            std::string fn_key = pkg + "::" + fn.name;
            if (auto it = declared_functions.find(fn_key); it != declared_functions.end()) {
                cf.add_error(cfire::diag::diag(fn_path, fn.line, 0, "cfire/DUPLICATE-DECLARATION", std::format("duplicate declaration of function '{}'; previously declared at {}:{}", fn.name, it->second.path, it->second.line)));
            } else {
                declared_functions[fn_key] = DeclLocation{fn_path, fn.line, 1};
            }
        }
    }

    const bool is_build_manifest_file =
        std::filesystem::path(cf.ast.path).filename() == "build.cf" || cf.ast.package_name == "build";

    auto report_private_top = [&](std::string_view cur_pkg, const DeclVisInfo& dv,
                                  std::string_view use_path, int use_line, int use_col) {
        if (dv.is_pub || dv.name.empty()) return;
        std::string ncur = cf.normalize_pkg(cur_pkg);
        std::string ndec = cf.normalize_pkg(dv.package_name);
        if (ncur == ndec) return;
        std::string dedup = std::format("{}:{}:{}:{}.{}",
            cf.normalize_file_key(use_path), use_line, dv.kind, ndec, dv.name);
        if (!cf.reported_private_uses.insert(std::move(dedup)).second) return;
        cf.add_error(cfire::diag::diag(
            use_path, use_line, use_col, "cfire/PRIVATE-SYMBOL",
            std::format("{} '{}.{}' is private to package '{}'; mark it 'pub' to export it",
                dv.kind, ndec, dv.name, ndec),
            {
                {"symbol", dv.name},
                {"kind", dv.kind},
                {"package", ndec},
                {"target_file", dv.source_path},
                {"target_line", std::to_string(dv.line > 0 ? dv.line : 1)},
            }));
    };

    // 1. Index Interfaces and Enums (plus visibility tables & REDUNDANT-PUB checks)
    auto index_type_vis = [&](std::string_view ast_name, std::string_view pkg, std::string_view src_path,
                              int line, std::string_view kind, bool is_pub) {
        std::string npkg = cf.normalize_pkg(pkg);
        std::string orig = CheckedFile::strip_pkg_mangle(ast_name);
        DeclVisInfo dv{std::string(kind), orig, npkg, std::string(src_path), line, is_pub};
        cf.type_visibility[std::string(ast_name)] = dv;
        cf.type_visibility[npkg + "." + orig] = dv;
        if (!is_build_manifest_file && is_pub && npkg == "main") {
            cf.add_warning(cfire::diag::diag(
                src_path, line, 1, "cfire/REDUNDANT-PUB",
                std::format("'pub' on {} '{}' has no effect in package 'main' because 'main' cannot be imported", kind, orig)));
        }
    };

    for (const auto& st : cf.ast.structs) {
        std::string st_path = st.source_path.empty() ? cf.ast.path : st.source_path;
        index_type_vis(st.name, st.package_name, st_path, st.line, "struct", st.is_pub);
    }
    for (const auto& iface : cf.ast.interfaces) {
        cf.interfaces.insert(iface.name);
        cf.interface_defs[iface.name] = iface;
        std::string orig_name = CheckedFile::strip_pkg_mangle(iface.name);
        if (!iface.package_name.empty()) {
            cf.interface_defs[iface.package_name + "." + orig_name] = iface;
        }
        std::string ifc_path = iface.source_path.empty() ? cf.ast.path : iface.source_path;
        index_type_vis(iface.name, iface.package_name, ifc_path, iface.line, "interface", iface.is_pub);
    }
    for (const auto& ta : cf.ast.type_aliases) {
        cf.type_aliases[ta.name] = ta;
        std::string orig_name = CheckedFile::strip_pkg_mangle(ta.name);
        if (!ta.package_name.empty()) {
            cf.type_aliases[ta.package_name + "." + orig_name] = ta;
        }
        std::string ta_path = ta.source_path.empty() ? cf.ast.path : ta.source_path;
        index_type_vis(ta.name, ta.package_name, ta_path, ta.line, "type", ta.is_pub);
    }
    for (const auto& en : cf.ast.enums) {
        cf.enums[en.name] = en;
        for (const auto& v : en.variants) {
            if (cf.variant_to_enum.contains(v.name)) {
                cf.ambiguous_variants.insert(v.name);
            }
            cf.variant_to_enum[v.name] = en.name;
        }
        std::string en_path = en.source_path.empty() ? cf.ast.path : en.source_path;
        index_type_vis(en.name, en.package_name, en_path, en.line, "enum", en.is_pub);
    }
    for (const auto& gv : cf.ast.global_vars) {
        std::string npkg = cf.normalize_pkg(gv.package_name);
        std::string gv_path = gv.source_path.empty() ? cf.ast.path : gv.source_path;
        if (!is_build_manifest_file && gv.is_pub && npkg == "main") {
            cf.add_warning(cfire::diag::diag(
                gv_path, gv.line, 1, "cfire/REDUNDANT-PUB",
                std::format("'pub' on global '{}' has no effect in package 'main' because 'main' cannot be imported", gv.name)));
        }
    }

    // Populate type table with user-defined structs and enums
    for (const auto& st : cf.ast.structs) {
        TypeDesc d;
        d.kind = TypeKind::NominalStruct;
        d.name = st.name;
        d.package_name = st.package_name;
        (void)cf.type_table.intern(std::move(d));
    }
    for (const auto& en : cf.ast.enums) {
        TypeDesc d;
        d.kind = TypeKind::NominalEnum;
        d.name = en.name;
        d.package_name = en.package_name;
        (void)cf.type_table.intern(std::move(d));
    }

    std::unordered_map<std::string, std::size_t> fn_counts_sema;
    for (const auto& fn : cf.ast.functions) {
        if (!fn.receiver && !fn.is_static_method) fn_counts_sema[fn.name]++;
    }
    for (const auto& [name, count] : fn_counts_sema) {
        if (count > 1) cf.colliding_fn_names.insert(name);
    }
    std::unordered_map<std::string, std::size_t> gv_counts_sema;
    for (const auto& gv : cf.ast.global_vars) {
        gv_counts_sema[gv.name]++;
    }
    for (const auto& [name, count] : gv_counts_sema) {
        if (count > 1) cf.colliding_gv_names.insert(name);
    }

    // A type two packages both declare is renamed `cfire_pkg_<pkg>__<Name>`; its spelling stays `Name`.
    auto declare_type_name = [&](const std::string& n) {
        cf.declared_type_names.insert(n);
        if (n.starts_with("cfire_pkg_") || n.starts_with("cfire_std_")) {
            if (auto sep = n.find("__"); sep != std::string::npos) cf.declared_type_names.insert(n.substr(sep + 2));
        }
    };
    for (const auto& st : cf.ast.structs) declare_type_name(st.name);
    for (const auto& en : cf.ast.enums) declare_type_name(en.name);
    for (const auto& in : cf.ast.interfaces) declare_type_name(in.name);
    for (const auto& ta : cf.ast.type_aliases) declare_type_name(ta.name);
    std::unordered_set<std::string> scope_type_params;  // type parameters of the declaration being checked
    std::string active_decl_pkg;
    auto check_type_params_bounds = [&](const std::vector<TypeParam>& tps, std::string_view decl_pkg, std::string_view decl_path, int decl_line) {
        for (const auto& tp : tps) {
            for (const auto& bound : tp.constraints) {
                if (bound.empty()) continue;
                if (cf.interface_defs.contains(bound)) {
                    if (auto dot = bound.find('.'); dot != std::string::npos) {
                        cf.mark_qualifier_used(decl_path, bound.substr(0, dot));
                    }
                    std::string mp = CheckedFile::extract_mangled_pkg(bound);
                    if (!mp.empty() && mp != cf.normalize_pkg(decl_pkg)) {
                        cf.mark_qualifier_used(decl_path, mp);
                    }
                    if (std::string leaf = CheckedFile::extract_mangled_stdlib_leaf(bound); !leaf.empty()) {
                        cf.mark_qualifier_used(decl_path, leaf);
                    }
                    if (!scope_type_params.contains(bound)) {
                        if (const DeclVisInfo* dv = cf.lookup_type_vis(bound, decl_pkg)) {
                            cf.mark_type_used(dv->package_name, dv->name);
                            cf.mark_package_import_used(decl_path, decl_pkg, dv->package_name);
                            report_private_top(decl_pkg, *dv, decl_path, decl_line, 1);
                        }
                    }
                    continue;
                }
                if (bound == "Comparable" || bound == "Equatable" || bound == "Ordered" ||
                    bound == "Numeric" || bound == "Integer" || bound == "Float" ||
                    bound == "Hashable" || bound == "Formattable" || bound == "Default" ||
                    bound == "Cloneable") {
                    continue;
                }
                cf.add_error(cfire::diag::diag(decl_path, decl_line, 1, "cfire/UNDECLARED-TYPE",
                    std::format("unknown interface constraint '{}' on type parameter '{}'", bound, tp.name),
                    {{"name", bound}}));
            }
        }
    };
    auto typeref_uses_abi = [&](auto& self, const TypeRef& tr) -> bool {
        if (tr.raw_name.starts_with("abi.") || tr.raw_name.starts_with("abi::") ||
            tr.name.starts_with("abi.") || tr.name.starts_with("abi::")) {
            return true;
        }
        if (tr.elem_type && self(self, *tr.elem_type)) return true;
        if (tr.key_type && self(self, *tr.key_type)) return true;
        for (const auto& ta : tr.type_args) if (self(self, ta)) return true;
        for (const auto& tt : tr.tuple_types) if (self(self, tt)) return true;
        for (const auto& fp : tr.fn_params) if (self(self, fp)) return true;
        if (tr.fn_ret && self(self, *tr.fn_ret)) return true;
        return false;
    };
    auto is_known_abi_type = [](std::string_view t) noexcept {
        return t == "abi.StrView" || t == "abi.OwnedStr" || t == "abi.BytesView" ||
               t == "abi.OwnedBytes" || t == "abi.Error" || t == "abi.Status" ||
               t == "abi.Handle" || t == "abi.Ptr" || t == "abi.MutPtr" ||
               t == "abi.OwnedStrPtr" || t == "abi.ByteMutPtr" ||
               t == "abi.F32Ptr" || t == "abi.F32MutPtr" ||
               t == "abi.StrViews" || t == "abi.StrViewsPtr";
    };
    // Validate no dynamic slices or arrays of structural interfaces, plus record import/type usage & visibility
    auto check_type_ref_separators_ast = [&](auto& self, const TypeRef& tr, std::string_view src_path, int line, int col, bool mark_root_used = true, bool allow_raw_ptr = false) -> void {
        if (tr.raw_name.starts_with("abi.") || tr.name.starts_with("abi.")) {
            if (!CheckedFile::is_stdlib_source_path(src_path)) {
                cf.add_error(cfire::diag::diag(src_path, line, col, "cfire/STDLIB-ABI-LEAK",
                    std::format("stdlib ABI type '{}' cannot be used outside 'runtime/std/'", tr.raw_name.empty() ? tr.name : tr.raw_name)));
                return;
            }
            const std::string& aname = tr.raw_name.empty() ? tr.name : tr.raw_name;
            if (!is_known_abi_type(aname)) {
                cf.add_error(cfire::diag::diag(src_path, line, col, "cfire/UNDECLARED-TYPE",
                    std::format("unknown stdlib ABI type '{}'", aname), {{"name", aname}}));
            }
            return;
        }
        if (!tr.raw_name.empty()) {
            auto dot = tr.raw_name.find('.');
            auto dcol = tr.raw_name.find("::");
            std::size_t sep = std::min(dot, dcol);
            if (sep != std::string::npos) {
                cf.mark_qualifier_used(src_path, tr.raw_name.substr(0, sep));
            }
        }
        if (!tr.name.empty()) {
            std::string mp = CheckedFile::extract_mangled_pkg(tr.name);
            if (!mp.empty() && mp != cf.normalize_pkg(active_decl_pkg)) {
                cf.mark_qualifier_used(src_path, mp);
            }
            if (std::string leaf = CheckedFile::extract_mangled_stdlib_leaf(tr.name); !leaf.empty()) {
                cf.mark_qualifier_used(src_path, leaf);
            }
            if (auto dot = tr.name.find('.'); dot != std::string::npos) {
                cf.mark_qualifier_used(src_path, tr.name.substr(0, dot));
            }
            if (!scope_type_params.contains(tr.name)) {
                if (const DeclVisInfo* dv = cf.lookup_type_vis(tr.name, active_decl_pkg)) {
                    if (mark_root_used) cf.mark_type_used(dv->package_name, dv->name);
                    cf.mark_package_import_used(src_path, active_decl_pkg, dv->package_name);
                    report_private_top(active_decl_pkg, *dv, src_path, line, col);
                }
            }
        }
        // no raw pointer types (C++ interop / stdlib extern "C" only) and no `&T` / `&mut T` reference types.
        if ((tr.is_ptr || tr.is_mut_ptr) && !allow_raw_ptr) {
            cf.add_error(cfire::diag::diag(src_path, line, col, "cfire/RAW-POINTER",
                "raw pointer types ('*T', '*mut T') exist only in C++ interop: hold the value itself, an index into a slice, or 'own[T]'/'shared[T]'"));
            return;
        }
        if (tr.is_borrow || tr.is_mut_borrow) {
            cf.add_error(cfire::diag::diag(src_path, line, col, "cfire/REFERENCE-TYPE",
                tr.is_mut_borrow ? "'&mut T' is not a cfire type: a parameter the callee changes is 'mut name: T'"
                                 : "'&T' is not a cfire type: write 'T'; read-only parameters are already views",
                {{"kind", tr.is_mut_borrow ? "mut" : "view"}}));
            return;
        }
        if (!tr.raw_name.empty()) {
            auto dcol = tr.raw_name.find("::");
            auto dot = tr.raw_name.find('.');
            if (dcol != std::string::npos && (dot == std::string::npos || dcol < dot)) {
                std::string qual = tr.raw_name.substr(0, dcol);
                if (!cf.enums.contains(qual) &&
                    (qual == "cpp" || qual == "c" || cf.is_foreign_qualifier(qual) || cf.vendor_aliases.contains(qual) ||
                     cf.core_aliases.contains(qual) || cf.shadowed_default_qualifiers.contains(qual))) {
                    std::string rest = tr.raw_name.substr(dcol + 2);
                    cf.add_error(cfire::diag::diag(src_path, line, col, "cfire/DEPRECATED-SEPARATOR", std::format("use '{}.{}' instead of '{}::{}'", qual, rest, qual, rest), {{"kind", "qualifier"}}));
                }
            }
            // a struct field of a stdlib type the module does not export.
            if (dot != std::string::npos && (dcol == std::string::npos || dot < dcol)) {
                std::string qual = tr.raw_name.substr(0, dot);
                std::string ns;
                if (!cf.shadowed_default_qualifiers.contains(qual) && !cf.is_foreign_qualifier(qual) && !cf.vendor_aliases.contains(qual)) {
                    auto is_local_alias = [&](std::string_view scope) -> bool {
                        if (auto it = cf.ast.pkg_import_aliases.find(std::string(scope)); it != cf.ast.pkg_import_aliases.end()) {
                            if (auto ait = it->second.find(qual); ait != it->second.end()) {
                                return !ait->second.starts_with("core:") && !ait->second.starts_with("ext:") &&
                                       !ait->second.starts_with("cfire_std_") &&
                                       cfire::StdlibRegistry::instance().find_by_pkg_tag(ait->second) == nullptr &&
                                       cf.local_package_names.contains(ait->second);
                            }
                        }
                        return false;
                    };
                    const std::string root_pkg = cf.ast.package_name.empty() ? std::string("main") : cf.ast.package_name;
                    const bool local_qual = is_local_alias(active_decl_pkg) || is_local_alias(root_pkg) || is_local_alias("");
                    if (!local_qual) {
                        if (auto it = cf.core_aliases.find(qual); it != cf.core_aliases.end()) {
                            ns = it->second;
                        } else if (const auto* se = cfire::StdlibRegistry::instance().find_by_pkg_tag(qual)) {
                            ns = se->ns_alias;
                        } else {
                            auto find_std_alias = [&](std::string_view scope) -> std::string {
                                if (auto it2 = cf.ast.pkg_import_aliases.find(std::string(scope)); it2 != cf.ast.pkg_import_aliases.end()) {
                                    if (auto ait = it2->second.find(qual); ait != it2->second.end()) {
                                        if (const auto* se2 = cfire::StdlibRegistry::instance().find_by_pkg_tag(ait->second)) {
                                            return se2->ns_alias;
                                        }
                                        if (ait->second.starts_with("core:") || ait->second.starts_with("ext:")) {
                                            return cfire::modules::canonical_ns_for_import(ait->second).first;
                                        }
                                        if (ait->second.starts_with("cfire_std_")) return qual;
                                    }
                                }
                                return "";
                            };
                            std::string sn = find_std_alias(active_decl_pkg);
                            if (sn.empty()) sn = find_std_alias(root_pkg);
                            if (sn.empty()) sn = find_std_alias("");
                            if (!sn.empty()) ns = sn;
                            else if (!cf.local_package_names.contains(qual) && StdlibCatalogIndex::instance().has_namespace(qual)) ns = qual;
                        }
                    }
                }
                if (!ns.empty()) {
                    const bool manifest = std::filesystem::path(src_path).filename() == "build.cf" || cf.ast.package_name == "build";
                    if (std::string why = stdlib_type_name_problem(ns, tr.raw_name.substr(dot + 1), manifest); !why.empty()) {
                        cf.add_error(cfire::diag::diag(src_path, line, col, "cfire/UNKNOWN-STDLIB-TYPE", why));
                    }
                }
            }
            if (tr.is_map) {
                cf.add_error(cfire::diag::diag(
                    src_path, line, col, "cfire/DEPRECATED-MAP-TYPE",
                    "raw 'map[K]V' type syntax is not valid in cfire; import \"core:collections\" and use 'collections.Map[K, V]' instead",
                    {{"rewrite", "map_to_collections"}}));
            }
        // a bare type name resolves (builtin, package type, type parameter), or it is a cfire error.
            if (dot == std::string::npos && dcol == std::string::npos && !tr.is_fn && !tr.is_tuple) {
                if (std::string why = bare_type_name_problem(tr.raw_name, cf.declared_type_names, scope_type_params); !why.empty()) {
                    cf.add_error(cfire::diag::diag(src_path, line, col, "cfire/UNDECLARED-TYPE", why, {{"name", tr.raw_name}}));
                    return;
                }
            }
        }
        if (tr.elem_type) {
            self(self, *tr.elem_type, src_path, line, col, mark_root_used, allow_raw_ptr);
        }
        if (tr.key_type) {
            self(self, *tr.key_type, src_path, line, col, mark_root_used, allow_raw_ptr);
        }
        for (const auto& ga : tr.type_args) {
            self(self, ga, src_path, line, col, mark_root_used, allow_raw_ptr);
        }
        for (const auto& tup : tr.tuple_types) {
            self(self, tup, src_path, line, col, mark_root_used, allow_raw_ptr);
        }
        for (const auto& fp : tr.fn_params) {
            self(self, fp, src_path, line, col, mark_root_used, allow_raw_ptr);
        }
        if (tr.fn_ret) {
            self(self, *tr.fn_ret, src_path, line, col, mark_root_used, allow_raw_ptr);
        }
    };
    // struct fields are snake_case; `cfire fix` renames the field and every use across the workspace.
    auto snake_case_of = [](std::string_view n) -> std::string {
        std::string out;
        for (std::size_t i = 0; i < n.size(); ++i) {
            const unsigned char c = static_cast<unsigned char>(n[i]);
            if (std::isupper(c)) {
                const bool prev_lower = i > 0 && (std::islower(static_cast<unsigned char>(n[i - 1])) || std::isdigit(static_cast<unsigned char>(n[i - 1])));
                const bool next_lower = i + 1 < n.size() && std::islower(static_cast<unsigned char>(n[i + 1]));
                const bool prev_upper = i > 0 && std::isupper(static_cast<unsigned char>(n[i - 1]));
                if (i > 0 && n[i - 1] != '_' && (prev_lower || (prev_upper && next_lower))) out.push_back('_');
                out.push_back(static_cast<char>(std::tolower(c)));
            } else {
                out.push_back(static_cast<char>(c));
            }
        }
        return out;
    };
    std::unordered_set<std::string> field_case_seen;  // merged package views list a struct under `./f.cf` and `f.cf`
    for (const auto& st : cf.ast.structs) {
        std::string_view st_path = st.source_path.empty() ? std::string_view(cf.ast.path) : std::string_view(st.source_path);
        active_decl_pkg = st.package_name;
        scope_type_params.clear();
        for (const auto& tp : st.type_params) scope_type_params.insert(tp.name);
        check_type_params_bounds(st.type_params, st.package_name, st_path, st.line);
        for (const auto& fld : st.fields) {
            if ((st.is_stdlib || CheckedFile::is_stdlib_source_path(st_path)) && st.is_pub &&
                !fld.name.starts_with('_') && typeref_uses_abi(typeref_uses_abi, fld.type)) {
                cf.add_error(cfire::diag::diag(st_path, fld.line, 1, "cfire/STDLIB-ABI-LEAK",
                    std::format("public struct '{}.{}' in stdlib cannot expose 'abi.*' type in its field '{}'", st.package_name, st.name, fld.name)));
            }
            std::string seen_key = std::format("{}:{}:{}.{}", std::filesystem::path(st_path).lexically_normal().string(), fld.line, st.name, fld.name);
            if (std::string snake = snake_case_of(fld.name); snake != fld.name && field_case_seen.insert(seen_key).second) {
                bool keyword_clash = cfire::frontend::find_keyword(snake).has_value();
                cf.add_warning(cfire::diag::diag(st_path, fld.line, 0, "cfire/FIELD-NAME-CASE",
                    std::format("field '{}.{}' should be snake_case ('{}'){}", st.name, fld.name, snake,
                        keyword_clash ? "; that name is a keyword, so rename it by hand" : "; untagged JSON/CLI keys follow the field name"),
                    {{"field", fld.name}, {"to", keyword_clash ? std::string() : snake}}));
            }
            check_type_ref_separators_ast(check_type_ref_separators_ast, fld.type, st_path, fld.line, 1);
            if (auto iface = find_interface_in_slice(fld.type, cf.interfaces)) {
                cf.add_error(cfire::diag::diag(st_path, fld.line, 0, "cfire/DYNAMIC-INTERFACE-UNSUPPORTED", std::format("dynamic slice or array of interface '{}' is unsupported; structural interfaces lower to C++ concepts and cannot be stored dynamically", *iface)));
            }
        }
    }

    // Reject direct or optional value-recursive struct cycles (`cfire/RECURSIVE-TYPE`)
    {
        std::unordered_map<std::string, const StructDecl*> struct_by_name;
        for (const auto& st : cf.ast.structs) struct_by_name.emplace(st.name, &st);

        auto type_mentions_tp = [&](auto& self, const TypeRef& tr, std::string_view tp_name) -> bool {
            if (tr.is_ptr || tr.is_mut_ptr || !tr.smart_wrap.empty() || tr.is_slice || tr.is_map || tr.is_fn) return false;
            if (tr.name == tp_name) return true;
            if (tr.elem_type && self(self, *tr.elem_type, tp_name)) return true;
            for (const auto& tt : tr.tuple_types) {
                if (self(self, tt, tp_name)) return true;
            }
            return false;
        };

        auto collect_value_deps = [&](auto& self, const TypeRef& tr, std::vector<std::string>& out) -> void {
            if (tr.is_ptr || tr.is_mut_ptr || !tr.smart_wrap.empty() || tr.is_slice || tr.is_map || tr.is_fn) return;
            if (tr.is_tuple) {
                for (const auto& tt : tr.tuple_types) self(self, tt, out);
                return;
            }
            if (tr.elem_type) {
                self(self, *tr.elem_type, out);
            } else if (!tr.name.empty() && struct_by_name.contains(tr.name)) {
                out.push_back(tr.name);
            }
            if (!tr.type_args.empty()) {
                if (auto sit = struct_by_name.find(tr.name); sit != struct_by_name.end()) {
                    const StructDecl* templ = sit->second;
                    for (std::size_t k = 0; k < templ->type_params.size() && k < tr.type_args.size(); ++k) {
                        bool embeds_k = std::any_of(templ->fields.begin(), templ->fields.end(), [&](const StructField& f) {
                            return type_mentions_tp(type_mentions_tp, f.type, templ->type_params[k].name);
                        });
                        if (embeds_k) self(self, tr.type_args[k], out);
                    }
                }
            }
        };

        std::unordered_map<std::string, int> color; // 0=unvisited, 1=visiting, 2=done
        std::vector<std::string> stack;
        std::unordered_set<std::string> reported_roots;
        auto dfs = [&](auto& self, const std::string& name) -> void {
            color[name] = 1;
            stack.push_back(name);
            if (auto sit = struct_by_name.find(name); sit != struct_by_name.end()) {
                const StructDecl* st = sit->second;
                std::string_view st_path = st->source_path.empty() ? std::string_view(cf.ast.path) : std::string_view(st->source_path);
                for (const auto& fld : st->fields) {
                    std::vector<std::string> deps;
                    collect_value_deps(collect_value_deps, fld.type, deps);
                    for (const auto& dep : deps) {
                        int c = color[dep];
                        if (c == 1) {
                            auto cyc_it = std::find(stack.begin(), stack.end(), dep);
                            if (cyc_it != stack.end() && reported_roots.insert(dep).second) {
                                std::string cyc;
                                for (auto it = cyc_it; it != stack.end(); ++it) cyc += *it + " -> ";
                                cyc += dep;
                                cf.add_error(cfire::diag::diag(
                                    st_path, fld.line > 0 ? fld.line : st->line, 0,
                                    "cfire/RECURSIVE-TYPE",
                                    std::format("recursive value type cycle '{}' has infinite size; break the cycle with indirection ('own[T]', 'shared[T]', '*T', or '[]T')", cyc)));
                            }
                        } else if (c == 0) {
                            self(self, dep);
                        }
                    }
                }
            }
            stack.pop_back();
            color[name] = 2;
        };
        for (const auto& st : cf.ast.structs) {
            if (color[st.name] == 0) dfs(dfs, st.name);
        }
    }

    // Mark stdlib-only RAII destructors (`fn (mut self: T) drop()`) and propagate move-only structs (`own[T]`, `abi.Handle`, `drop()`)
    {
        auto strip_std_pkg_prefix = [](std::string_view n) -> std::string_view {
            if (n.starts_with("cfire_std_") || n.starts_with("cfire_pkg_")) {
                if (auto pos = n.find("__"); pos != std::string_view::npos) return n.substr(pos + 2);
            }
            return n;
        };
        auto mark_struct_move_only = [&](StructDecl& st, bool with_drop) {
            if (with_drop) st.has_drop = true;
            st.is_move_only = true;
            cf.move_only_structs.insert(st.name);
            if (!st.package_name.empty()) {
                std::string_view orig = strip_std_pkg_prefix(st.name);
                cf.move_only_structs.insert(st.package_name + "." + std::string(orig));
                if (st.name == orig) {
                    cf.move_only_structs.insert("cfire_std_" + st.package_name + "__" + st.name);
                    cf.move_only_structs.insert("cfire_pkg_" + st.package_name + "__" + st.name);
                }
            }
        };
        for (const auto& fn : cf.ast.functions) {
            if (!fn.receiver) continue;
            if (fn.name != "drop" && fn.name != "_eq" && fn.name != "_cmp") continue;
            std::string_view fn_path = fn.source_path.empty() ? std::string_view(cf.ast.path) : std::string_view(fn.source_path);
            const bool in_stdlib = fn.is_stdlib || CheckedFile::is_stdlib_source_path(fn_path);
            if (!in_stdlib) continue; // Outside runtime/std/, `drop`/`_eq`/`_cmp` are ordinary methods.
            std::string_view rbase = strip_std_pkg_prefix(fn.receiver->type.name);
            auto find_target_struct = [&]() -> StructDecl* {
                for (auto& st : cf.ast.structs) {
                    if (st.name == fn.receiver->type.name ||
                        (cf.normalize_pkg(st.package_name) == cf.normalize_pkg(fn.package_name) &&
                         strip_std_pkg_prefix(st.name) == rbase)) {
                        return &st;
                    }
                }
                return nullptr;
            };
            if (fn.name == "_eq") {
                if (fn.params.size() == 1 && fn.return_type.name == "bool") {
                    if (auto* st = find_target_struct()) st->has_custom_eq = true;
                }
                continue;
            }
            if (fn.name == "_cmp") {
                if (fn.params.size() == 1 && fn.return_type.name == "i32") {
                    if (auto* st = find_target_struct()) st->has_custom_cmp = true;
                }
                continue;
            }
            const bool valid_ret = (fn.return_type.name.empty() || fn.return_type.name == "void") &&
                                   !fn.return_type.is_fallible && !fn.return_type.is_optional &&
                                   !fn.return_type.is_ptr && !fn.return_type.is_mut_ptr;
            if (fn.receiver->intent != "mut" || !fn.params.empty() || !valid_ret) {
                cf.add_error(cfire::diag::diag(fn_path, fn.line, 1, "cfire/STDLIB-ABI-LEAK",
                    std::format("stdlib destructor 'fn (mut self: {}) drop()' must take a 'mut' receiver, zero parameters, and return 'void'",
                        fn.receiver->type.name)));
                continue;
            }
            if (auto* st = find_target_struct()) {
                mark_struct_move_only(*st, /*with_drop=*/true);
            }
        }
        auto tr_is_move_only = [&](auto& self, const TypeRef& tr, std::string_view owner_pkg) -> bool {
            if (tr.is_ptr || tr.is_mut_ptr || tr.smart_wrap == "shared" || tr.is_borrow || tr.is_mut_borrow || tr.is_fn) {
                return false;
            }
            if (tr.smart_wrap == "own") return true;
            if (tr.name == "abi.Handle" || tr.name == "abi::Handle" ||
                tr.raw_name == "abi.Handle" || tr.raw_name == "abi::Handle") {
                return true;
            }
            if (tr.is_tuple) {
                return std::any_of(tr.tuple_types.begin(), tr.tuple_types.end(), [&](const TypeRef& tt) { return self(self, tt, owner_pkg); });
            }
            if (tr.elem_type && self(self, *tr.elem_type, owner_pkg)) return true;
            if (tr.key_type && self(self, *tr.key_type, owner_pkg)) return true;
            if (!tr.name.empty()) {
                if (cf.move_only_structs.contains(tr.name)) return true;
                if (!owner_pkg.empty() && cf.move_only_structs.contains(std::string(owner_pkg) + "." + tr.name)) return true;
                if (const StructDecl* dep_st = json_support::find_struct_decl(cf, tr.name, owner_pkg)) {
                    if (dep_st->has_drop || dep_st->is_move_only || cf.move_only_structs.contains(dep_st->name)) return true;
                }
            }
            return std::any_of(tr.type_args.begin(), tr.type_args.end(), [&](const TypeRef& ta) { return self(self, ta, owner_pkg); });
        };
        bool changed = true;
        while (changed) {
            changed = false;
            for (auto& st : cf.ast.structs) {
                if (st.is_move_only) continue;
                for (const auto& fld : st.fields) {
                    if (tr_is_move_only(tr_is_move_only, fld.type, st.package_name)) {
                        mark_struct_move_only(st, /*with_drop=*/false);
                        changed = true;
                        break;
                    }
                }
            }
        }
    }

    for (const auto& fn : cf.ast.functions) {
        std::string_view fn_path = fn.source_path.empty() ? std::string_view(cf.ast.path) : std::string_view(fn.source_path);
        const bool in_stdlib = fn.is_stdlib || CheckedFile::is_stdlib_source_path(fn_path);
        if (fn.is_extern_c) {
            if (!in_stdlib) {
                cf.add_error(cfire::diag::diag(fn_path, fn.line, 1, "cfire/STDLIB-ABI-LEAK",
                    std::format("extern \"C\" declaration '{}' is restricted to 'runtime/std/'", fn.name)));
            }
            if (fn.is_pub) {
                cf.add_error(cfire::diag::diag(fn_path, fn.line, 1, "cfire/STDLIB-ABI-LEAK",
                    std::format("extern \"C\" declaration '{}' cannot be marked 'pub'", fn.name)));
            }
        }
        if (in_stdlib && fn.is_pub) {
            for (const auto& p : fn.params) {
                if (typeref_uses_abi(typeref_uses_abi, p.type)) {
                    cf.add_error(cfire::diag::diag(fn_path, p.line, p.col, "cfire/STDLIB-ABI-LEAK",
                        std::format("pub stdlib function '{}' cannot expose 'abi.*' parameter '{}'", fn.name, p.name)));
                }
            }
            if (typeref_uses_abi(typeref_uses_abi, fn.return_type)) {
                cf.add_error(cfire::diag::diag(fn_path, fn.line, 1, "cfire/STDLIB-ABI-LEAK",
                    std::format("pub stdlib function '{}' cannot return 'abi.*' type", fn.name)));
            }
        }
        if (!is_build_manifest_file && fn.is_pub && !fn.receiver && fn.ctor_type.empty() && cf.normalize_pkg(fn.package_name) == "main") {
            cf.add_warning(cfire::diag::diag(
                fn_path, fn.line, 1, "cfire/REDUNDANT-PUB",
                std::format("'pub' on function '{}' has no effect in package 'main' because 'main' cannot be imported", fn.name)));
        }
        active_decl_pkg = fn.package_name;
        scope_type_params.clear();
        for (const auto& tp : fn.owner_type_params) scope_type_params.insert(tp.name);
        for (const auto& tp : fn.type_params) scope_type_params.insert(tp.name);
        if (!fn.owner_type_params.empty()) {
            check_type_params_bounds(fn.owner_type_params, fn.package_name, fn_path, fn.line);
        }
        check_type_params_bounds(fn.type_params, fn.package_name, fn_path, fn.line);
        if (fn.receiver) {
            for (const auto& ta : fn.receiver->type.type_args) scope_type_params.insert(ta.name);  // `fn (b: Box[T])`
            for (const auto& st : cf.ast.structs) {
                if (st.name == fn.receiver->type.name) for (const auto& tp : st.type_params) scope_type_params.insert(tp.name);
            }
            check_type_ref_separators_ast(check_type_ref_separators_ast, fn.receiver->type, fn_path, fn.line, 1, false);
        } else if (!fn.ctor_type.empty()) {
            for (const auto& st : cf.ast.structs) {
                if (st.name == fn.ctor_type) for (const auto& tp : st.type_params) scope_type_params.insert(tp.name);
            }
            for (const auto& en : cf.ast.enums) {
                if (en.name == fn.ctor_type) for (const auto& tp : en.type_params) scope_type_params.insert(tp.name);
            }
        }
        bool seen_default_param = false;
        for (std::size_t pi = 0; pi < fn.params.size(); ++pi) {
            const auto& p = fn.params[pi];
            if (p.is_variadic) {
                if (!in_stdlib) {
                    cf.add_error(cfire::diag::diag(fn_path, p.line, p.col, "cfire/STDLIB-ABI-LEAK",
                        std::format("variadic parameter '{}' ('...') is restricted to 'runtime/std/'", p.name)));
                }
                if (pi + 1 != fn.params.size()) {
                    cf.add_error(cfire::diag::diag(fn_path, p.line, p.col, "cfire/SYNTAX",
                        std::format("variadic parameter '{}' must be the final parameter of '{}'", p.name, fn.name)));
                }
                if (p.default_val) {
                    cf.add_error(cfire::diag::diag(fn_path, p.line, p.col, "cfire/SYNTAX",
                        std::format("variadic parameter '{}' cannot have a default value", p.name)));
                }
            } else if (p.default_val) {
                seen_default_param = true;
            } else if (seen_default_param) {
                cf.add_error(cfire::diag::diag(fn_path, p.line, p.col, "cfire/SYNTAX",
                    std::format("non-default parameter '{}' cannot follow parameter with a default value", p.name)));
            }
            if (!(p.is_variadic && (p.type.name == "Formattable" || p.type.name == "any"))) {
                check_type_ref_separators_ast(check_type_ref_separators_ast, p.type, fn_path, p.line, p.col, true, in_stdlib && fn.is_extern_c);
            }
            if (auto iface = find_interface_in_slice(p.type, cf.interfaces)) {
                cf.add_error(cfire::diag::diag(fn_path, p.line, p.col, "cfire/DYNAMIC-INTERFACE-UNSUPPORTED", std::format("dynamic slice or array of interface '{}' is unsupported; structural interfaces lower to C++ concepts and cannot be stored dynamically", *iface)));
            }
        }
        check_type_ref_separators_ast(check_type_ref_separators_ast, fn.return_type, fn_path, fn.line, 1, true, in_stdlib && fn.is_extern_c);
        if (auto iface = find_interface_in_slice(fn.return_type, cf.interfaces)) {
            cf.add_error(cfire::diag::diag(fn_path, fn.line, 0, "cfire/DYNAMIC-INTERFACE-UNSUPPORTED", std::format("dynamic slice or array of interface '{}' is unsupported; structural interfaces lower to C++ concepts and cannot be stored dynamically", *iface)));
        }
    }
    for (const auto& ta : cf.ast.type_aliases) {
        std::string_view ta_path = ta.source_path.empty() ? std::string_view(cf.ast.path) : std::string_view(ta.source_path);
        const bool in_stdlib = ta.is_stdlib || CheckedFile::is_stdlib_source_path(ta_path);
        if (in_stdlib && ta.is_pub && typeref_uses_abi(typeref_uses_abi, ta.target)) {
            cf.add_error(cfire::diag::diag(ta_path, ta.line, 1, "cfire/STDLIB-ABI-LEAK",
                std::format("pub stdlib type alias '{}' cannot expose 'abi.*' type", ta.name)));
        }
        active_decl_pkg = ta.package_name;
        scope_type_params.clear();
        for (const auto& tp : ta.type_params) scope_type_params.insert(tp.name);
        check_type_params_bounds(ta.type_params, ta.package_name, ta_path, ta.line);
        check_type_ref_separators_ast(check_type_ref_separators_ast, ta.target, ta_path, ta.line, 1);
    }
    for (const auto& en : cf.ast.enums) {
        std::string_view en_path = en.source_path.empty() ? std::string_view(cf.ast.path) : std::string_view(en.source_path);
        active_decl_pkg = en.package_name;
        scope_type_params.clear();
        for (const auto& tp : en.type_params) scope_type_params.insert(tp.name);
        check_type_params_bounds(en.type_params, en.package_name, en_path, en.line);
        for (const auto& v : en.variants) {
            for (const auto& pt : v.payload_types) check_type_ref_separators_ast(check_type_ref_separators_ast, pt, en_path, v.line, 1);
        }
    }
    for (const auto& iface : cf.ast.interfaces) {
        std::string_view ifc_path = iface.source_path.empty() ? std::string_view(cf.ast.path) : std::string_view(iface.source_path);
        active_decl_pkg = iface.package_name;
        scope_type_params.clear();
        for (const auto& m : iface.methods) {
            int mline = m.line > 0 ? m.line : iface.line;
            int mcol = m.col > 0 ? m.col : 1;
            for (const auto& pt : m.param_types) check_type_ref_separators_ast(check_type_ref_separators_ast, pt, ifc_path, mline, mcol);
            check_type_ref_separators_ast(check_type_ref_separators_ast, m.return_type, ifc_path, mline, mcol);
        }
    }
    scope_type_params.clear();
    for (const auto& gv : cf.ast.global_vars) {
        active_decl_pkg = gv.package_name;
        if (gv.type) {
            std::string_view gv_path = gv.source_path.empty() ? std::string_view(cf.ast.path) : std::string_view(gv.source_path);
            check_type_ref_separators_ast(check_type_ref_separators_ast, *gv.type, gv_path, gv.line, 1);
            if (auto iface = find_interface_in_slice(*gv.type, cf.interfaces)) {
                cf.add_error(cfire::diag::diag(gv_path, gv.line, 0, "cfire/DYNAMIC-INTERFACE-UNSUPPORTED", std::format("dynamic slice or array of interface '{}' is unsupported; structural interfaces lower to C++ concepts and cannot be stored dynamically", *iface)));
            }
        }
    }
    for (const auto& td : cf.ast.tests) {
        std::string_view td_path = td.source_path.empty() ? std::string_view(cf.ast.path) : std::string_view(td.source_path);
        active_decl_pkg = td.package_name;
        for (const auto& p : td.params) {
            check_type_ref_separators_ast(check_type_ref_separators_ast, p.type, td_path, p.line, p.col);
        }
        for (const auto& bv : td.bench_variations) {
            check_type_ref_separators_ast(check_type_ref_separators_ast, bv.inferred_type, td_path, bv.line, 1);
        }
    }

    // 2. Index Struct Field Tags & Validate Tag Invariants (TEST-03a)
    for (const auto& st : cf.ast.structs) {
        std::string_view st_path = st.source_path.empty() ? std::string_view(cf.ast.path) : std::string_view(st.source_path);
        std::vector<StructTagInfo> tags;
        std::unordered_map<std::string, std::string> seen_json_keys;
        std::unordered_map<std::string, std::string> seen_db_cols;
        std::unordered_map<std::string, std::string> seen_cli_longs;
        std::unordered_map<std::string, std::string> seen_cli_shorts;

        for (const auto& fld : st.fields) {
            StructTagInfo info;
            info.field_name = fld.name;
            info.field_type = fld.type;
            if (fld.raw_tag.empty()) {
                tags.push_back(std::move(info));
                continue;
            }

            for (const auto& [key, val] : parse_struct_tags(fld.raw_tag)) {
                if (key == "cli") {
                    auto comma = val.find(',');
                    if (comma != std::string::npos) {
                        info.cli_long = trim_str(std::string_view(val).substr(0, comma));
                        info.cli_short = trim_str(std::string_view(val).substr(comma + 1));
                    } else {
                        info.cli_long = trim_str(val);
                    }
                    if (!info.cli_long.empty() && info.cli_long != "-") {
                        if (auto prev = seen_cli_longs.find(info.cli_long); prev != seen_cli_longs.end()) {
                            cf.add_error(cfire::diag::diag(st_path, fld.line, 0, "cfire/INVALID-STRUCT-TAG", std::format("duplicate cli flag '--{}' on field '{}.{}' (already used by field '{}')", info.cli_long, st.name, fld.name, prev->second)));
                        } else {
                            seen_cli_longs[info.cli_long] = fld.name;
                        }
                    }
                    if (!info.cli_short.empty() && info.cli_short != "-") {
                        if (auto prev = seen_cli_shorts.find(info.cli_short); prev != seen_cli_shorts.end()) {
                            cf.add_error(cfire::diag::diag(st_path, fld.line, 0, "cfire/INVALID-STRUCT-TAG", std::format("duplicate cli short flag '-{}' on field '{}.{}' (already used by field '{}')", info.cli_short, st.name, fld.name, prev->second)));
                        } else {
                            seen_cli_shorts[info.cli_short] = fld.name;
                        }
                    }
                } else if (key == "help") {
                    info.cli_help = val;
                } else if (key == "json") {
                    auto comma = val.find(',');
                    info.json_key = trim_str(comma != std::string_view::npos ? std::string_view(val).substr(0, comma) : std::string_view(val));
                    if (!info.json_key.empty() && info.json_key != "-") {
                        if (auto prev = seen_json_keys.find(info.json_key); prev != seen_json_keys.end()) {
                            cf.add_error(cfire::diag::diag(st_path, fld.line, 0, "cfire/INVALID-STRUCT-TAG", std::format("duplicate json tag key '{}' on field '{}.{}' (already used by field '{}')", info.json_key, st.name, fld.name, prev->second)));
                        } else {
                            seen_json_keys[info.json_key] = fld.name;
                        }
                    }
                } else if (key == "db" || key == "sql") {
                    info.db_column = trim_str(val);
                    if (!info.db_column.empty() && info.db_column != "-") {
                        if (auto prev = seen_db_cols.find(info.db_column); prev != seen_db_cols.end()) {
                            cf.add_error(cfire::diag::diag(st_path, fld.line, 0, "cfire/INVALID-STRUCT-TAG", std::format("duplicate {} column tag '{}' on field '{}.{}' (already used by field '{}')", key, info.db_column, st.name, fld.name, prev->second)));
                        } else {
                            seen_db_cols[info.db_column] = fld.name;
                        }
                    }
                } else if (key == "default") {
                    std::string dval = trim_str(val);
                    const std::string& tname = fld.type.name;
                    if (tname == "i8" || tname == "i16" || tname == "i32" || tname == "i64" || tname == "isize") {
                        if (!parse_int_literal<std::int64_t>(dval)) {
                            cf.add_error(cfire::diag::diag(st_path, fld.line, 0, "cfire/INVALID-STRUCT-TAG", std::format("invalid default tag value '{}' for integer field '{}.{}' of type '{}'", dval, st.name, fld.name, tname)));
                        }
                    } else if (tname == "u8" || tname == "u16" || tname == "u32" || tname == "u64" || tname == "usize" || tname == "byte") {
                        if (dval.starts_with('-') || !parse_int_literal<std::uint64_t>(dval)) {
                            cf.add_error(cfire::diag::diag(st_path, fld.line, 0, "cfire/INVALID-STRUCT-TAG", std::format("invalid default tag value '{}' for unsigned field '{}.{}' of type '{}'", dval, st.name, fld.name, tname)));
                        }
                    } else if (tname == "bool") {
                        if (dval != "true" && dval != "false" && dval != "1" && dval != "0") {
                            cf.add_error(cfire::diag::diag(st_path, fld.line, 0, "cfire/INVALID-STRUCT-TAG", std::format("invalid default tag value '{}' for bool field '{}.{}' (expected 'true' or 'false')", dval, st.name, fld.name)));
                        }
                    } else if (tname == "f32" || tname == "f64") {
                        char* endp = nullptr;
                        (void)std::strtod(dval.c_str(), &endp);
                        if (dval.empty() || endp != dval.c_str() + dval.size()) {
                            cf.add_error(cfire::diag::diag(st_path, fld.line, 0, "cfire/INVALID-STRUCT-TAG", std::format("invalid default tag value '{}' for float field '{}.{}' of type '{}'", dval, st.name, fld.name, tname)));
                        }
                    }
                } else if (key == "validate") {
                    const std::string& tname = fld.type.name;
                    bool is_int_type = (tname == "i8" || tname == "i16" || tname == "i32" || tname == "i64" || tname == "isize");
                    bool is_uint_type = (tname == "u8" || tname == "u16" || tname == "u32" || tname == "u64" || tname == "usize" || tname == "byte");
                    bool is_float_type = (tname == "f32" || tname == "f64");
                    bool is_num_type = is_int_type || is_uint_type || is_float_type;
                    bool is_len_type = (tname == "str" || fld.type.is_slice);

                    std::size_t rpos = 0;
                    while (rpos <= val.size()) {
                        auto comma = val.find(',', rpos);
                        std::string r_tok = trim_str(comma == std::string::npos
                            ? std::string_view(val).substr(rpos)
                            : std::string_view(val).substr(rpos, comma - rpos));
                        rpos = (comma == std::string::npos) ? (val.size() + 1) : (comma + 1);
                        if (r_tok.empty()) continue;

                        if (r_tok == "non_empty") {
                            if (!is_len_type) {
                                cf.add_error(cfire::diag::diag(st_path, fld.line, 0, "cfire/INVALID-STRUCT-TAG", std::format("validate rule 'non_empty' on field '{}.{}' requires 'str' or slice type, got '{}'", st.name, fld.name, tname)));
                            } else {
                                info.validation.non_empty = true;
                                info.validation.has_rules = true;
                            }
                        } else if (r_tok.starts_with("min=") || r_tok.starts_with("max=")) {
                            bool is_min = r_tok.starts_with("min=");
                            std::string nstr = trim_str(std::string_view(r_tok).substr(4));
                            if (!is_num_type) {
                                cf.add_error(cfire::diag::diag(st_path, fld.line, 0, "cfire/INVALID-STRUCT-TAG", std::format("validate rule '{}' on field '{}.{}' requires a numeric field type, got '{}'", r_tok, st.name, fld.name, tname)));
                            } else {
                                char* endp = nullptr;
                                double num = std::strtod(nstr.c_str(), &endp);
                                bool valid_num = !nstr.empty() && endp == nstr.c_str() + nstr.size();
                                if (is_int_type && !parse_int_literal<std::int64_t>(nstr)) valid_num = false;
                                if (is_uint_type && (nstr.starts_with('-') || !parse_int_literal<std::uint64_t>(nstr))) valid_num = false;
                                if (!valid_num) {
                                    cf.add_error(cfire::diag::diag(st_path, fld.line, 0, "cfire/INVALID-STRUCT-TAG", std::format("invalid numeric bound '{}' in validate tag on field '{}.{}' of type '{}'", r_tok, st.name, fld.name, tname)));
                                } else {
                                    info.validation.has_rules = true;
                                    if (is_min) {
                                        info.validation.has_min = true;
                                        info.validation.min_raw = nstr;
                                        info.validation.min_num = num;
                                    } else {
                                        info.validation.has_max = true;
                                        info.validation.max_raw = nstr;
                                        info.validation.max_num = num;
                                    }
                                }
                            }
                        } else if (r_tok.starts_with("min_len=") || r_tok.starts_with("max_len=")) {
                            bool is_min_l = r_tok.starts_with("min_len=");
                            std::string lstr = trim_str(std::string_view(r_tok).substr(8));
                            if (!is_len_type) {
                                cf.add_error(cfire::diag::diag(st_path, fld.line, 0, "cfire/INVALID-STRUCT-TAG", std::format("validate rule '{}' on field '{}.{}' requires 'str' or slice type, got '{}'", r_tok, st.name, fld.name, tname)));
                            } else {
                                auto parsed_len = (!lstr.starts_with('-')) ? parse_int_literal<std::uint64_t>(lstr) : std::nullopt;
                                if (!parsed_len) {
                                    cf.add_error(cfire::diag::diag(st_path, fld.line, 0, "cfire/INVALID-STRUCT-TAG", std::format("invalid length bound '{}' in validate tag on field '{}.{}'", r_tok, st.name, fld.name)));
                                } else {
                                    info.validation.has_rules = true;
                                    if (is_min_l) {
                                        info.validation.has_min_len = true;
                                        info.validation.min_len = static_cast<std::size_t>(*parsed_len);
                                    } else {
                                        info.validation.has_max_len = true;
                                        info.validation.max_len = static_cast<std::size_t>(*parsed_len);
                                    }
                                }
                            }
                        } else if (r_tok.starts_with("oneof=")) {
                            std::string opts_str = trim_str(std::string_view(r_tok).substr(6));
                            if (tname != "str") {
                                cf.add_error(cfire::diag::diag(st_path, fld.line, 0, "cfire/INVALID-STRUCT-TAG", std::format("validate rule '{}' on field '{}.{}' requires 'str' field type, got '{}'", r_tok, st.name, fld.name, tname)));
                            } else {
                                std::vector<std::string> opts;
                                std::size_t opos = 0;
                                while (opos <= opts_str.size()) {
                                    auto bar = opts_str.find('|', opos);
                                    std::string item = trim_str(bar == std::string::npos
                                        ? std::string_view(opts_str).substr(opos)
                                        : std::string_view(opts_str).substr(opos, bar - opos));
                                    opos = (bar == std::string::npos) ? (opts_str.size() + 1) : (bar + 1);
                                    if (!item.empty()) opts.push_back(std::move(item));
                                }
                                if (opts.empty()) {
                                    cf.add_error(cfire::diag::diag(st_path, fld.line, 0, "cfire/INVALID-STRUCT-TAG", std::format("empty 'oneof=' option list in validate tag on field '{}.{}'", st.name, fld.name)));
                                } else {
                                    info.validation.has_rules = true;
                                    info.validation.oneof = std::move(opts);
                                }
                            }
                        } else {
                            cf.add_error(cfire::diag::diag(st_path, fld.line, 0, "cfire/INVALID-STRUCT-TAG", std::format("unknown validate tag rule '{}' on field '{}.{}' (expected min=, max=, min_len=, max_len=, non_empty, or oneof=)", r_tok, st.name, fld.name)));
                        }
                    }
                    if (info.validation.has_min && info.validation.has_max && info.validation.min_num > info.validation.max_num) {
                        cf.add_error(cfire::diag::diag(st_path, fld.line, 0, "cfire/INVALID-STRUCT-TAG", std::format("validate tag on field '{}.{}' has min ({}) > max ({})", st.name, fld.name, info.validation.min_raw, info.validation.max_raw)));
                    }
                    if (info.validation.has_min_len && info.validation.has_max_len && info.validation.min_len > info.validation.max_len) {
                        cf.add_error(cfire::diag::diag(st_path, fld.line, 0, "cfire/INVALID-STRUCT-TAG", std::format("validate tag on field '{}.{}' has min_len ({}) > max_len ({})", st.name, fld.name, info.validation.min_len, info.validation.max_len)));
                    }
                }
                info.custom_tags[key] = val;
            }
            tags.push_back(std::move(info));
        }
        cf.struct_tags[st.name] = std::move(tags);
        cf.struct_defs[st.name] = st;
        if (!st.package_name.empty()) {
            std::string orig_name = st.name;
            if (orig_name.starts_with("cfire_pkg_") || orig_name.starts_with("cfire_std_")) {
                if (auto sep = orig_name.find("__"); sep != std::string::npos) {
                    orig_name = orig_name.substr(sep + 2);
                }
            }
            cf.struct_tags[st.package_name + "." + orig_name] = cf.struct_tags[st.name];
            cf.struct_defs[st.package_name + "." + orig_name] = st;
        }
    }

    // 3. Index Functions, Methods & Static Associated Methods
    for (const auto& fn : cf.ast.functions) {
        if (fn.receiver) {
            std::string key = fn.receiver->type.name + "::" + fn.name;
            cf.methods[key] = fn;
            cf.method_owner[fn.name] = fn.receiver->type.name;
            cf.method_owners[fn.name].insert(fn.receiver->type.name);
        } else if (fn.is_static_method && !fn.ctor_type.empty()) {
            cf.static_methods[fn.ctor_type + "::" + fn.name] = fn;
            if (!fn.package_name.empty()) {
                std::string orig_ctor = CheckedFile::strip_pkg_mangle(fn.ctor_type);
                cf.static_methods[fn.package_name + "." + orig_ctor + "::" + fn.name] = fn;
                if (!cf.static_methods.contains(orig_ctor + "::" + fn.name)) {
                    cf.static_methods[orig_ctor + "::" + fn.name] = fn;
                }
            }
        } else {
            const bool is_std_fn = fn.source_path.contains("/runtime/std/") || fn.source_path.contains("\\runtime\\std\\");
            if (!fn.package_name.empty()) {
                cf.fn_sigs[fn.package_name + "." + fn.name] = fn;
            }
            if (fn.package_name.empty() || (!is_std_fn && !cf.fn_sigs.contains(fn.name))) {
                cf.fn_sigs[fn.name] = fn;
            }
        }
    }

    // 3b. Resolve Global Variables & Struct Default Value Expressions
    auto record_global_type = [&](const GlobalVarDecl& gv, TypeId gt) {
        if (!gt.is_valid() || gt.is_unknown()) return;
        std::string tstr = cf.type_table.to_string(gt);
        if (gv.package_name.empty()) {
            cf.global_var_type_ids[gv.name] = gt;
            cf.global_var_types[gv.name] = tstr;
        } else {
            cf.pkg_global_var_type_ids[gv.package_name][gv.name] = gt;
            cf.pkg_global_var_types[gv.package_name][gv.name] = tstr;
            std::string qk = gv.package_name + "." + gv.name;
            cf.global_var_type_ids[qk] = gt;
            cf.global_var_types[qk] = tstr;
        }
    };
    // Pass 1: seed explicitly typed globals so forward references resolve in O(1).
    for (const auto& gv : cf.ast.global_vars) {
        if (!gv.type) continue;
        std::string_view gv_path = gv.source_path.empty() ? std::string_view(cf.ast.path) : std::string_view(gv.source_path);
        FnDecl gv_dummy_fn;
        gv_dummy_fn.name = "__cfire_global_init";
        gv_dummy_fn.package_name = gv.package_name;
        SemaFnChecker gv_checker(gv_path, gv_dummy_fn, cf, cf.warnings, cf.errors, cf.diagnostics, true);
        TypeId gt = gv_checker.resolve_typeref_in_pkg(*gv.type, gv.package_name);
        if (gt.is_valid() && !gt.is_unknown()) {
            gv.resolved_type_id = gt.index;
            record_global_type(gv, gt);
        }
    }
    // Pass 2: check initializer expressions and record inferred types for untyped globals.
    for (const auto& gv : cf.ast.global_vars) {
        if (!gv.value) continue;
        std::string_view gv_path = gv.source_path.empty() ? std::string_view(cf.ast.path) : std::string_view(gv.source_path);
        FnDecl gv_dummy_fn;
        gv_dummy_fn.name = "__cfire_global_init";
        gv_dummy_fn.package_name = gv.package_name;
        SemaFnChecker gv_checker(gv_path, gv_dummy_fn, cf, cf.warnings, cf.errors, cf.diagnostics, true);
        (void)gv_checker.check_expr(gv.value);
        TypeId gt = gv.type
            ? gv_checker.resolve_typeref_in_pkg(*gv.type, gv.package_name)
            : ((gv.value->resolved_type_id != 0) ? TypeId{gv.value->resolved_type_id} : gv_checker.infer_expr_type_id_sema(gv.value));
        if (gt.is_valid() && !gt.is_unknown()) {
            gv.resolved_type_id = gt.index;
            record_global_type(gv, gt);
        }
    }
    for (const auto& st : cf.ast.structs) {
        bool any_default = !st.invariant_clauses.empty();
        for (const auto& fld : st.fields) {
            if (fld.default_val) { any_default = true; break; }
        }
        if (!any_default) continue;
        std::string_view st_path = st.source_path.empty() ? std::string_view(cf.ast.path) : std::string_view(st.source_path);
        FnDecl st_dummy_fn;
        st_dummy_fn.name = "__cfire_global_init";
        st_dummy_fn.package_name = st.package_name;
        SemaFnChecker st_checker(st_path, st_dummy_fn, cf, cf.warnings, cf.errors, cf.diagnostics, true);
        for (const auto& fld : st.fields) {
            if (fld.default_val) {
                (void)st_checker.check_expr(fld.default_val);
            }
        }
        if (!st.invariant_clauses.empty()) {
            (void)st_checker.check_struct_invariants(st);
        }
    }

    for (const auto& fn : cf.ast.functions) {
        std::string_view fn_path = fn.source_path.empty() ? std::string_view(cf.ast.path) : std::string_view(fn.source_path);
        for (const auto& p : fn.params) {
            if (!p.default_val) continue;
            SemaFnChecker def_checker(fn_path, fn, cf, cf.warnings, cf.errors, cf.diagnostics, true);
            TypeId want = def_checker.resolve_typeref_in_pkg(p.type, fn.package_name);
            (void)def_checker.check_expr(p.default_val, want);
            TypeId got = def_checker.infer_expr_type_id_sema(p.default_val);
            if (def_checker.is_concrete_checkable_type(want) && def_checker.is_concrete_checkable_type(got)) {
                (void)def_checker.check_type_compatible(want, got, p.default_val,
                    std::format("default value for parameter '{}'", p.name), p.line, p.col);
            }
        }
    }

    // 4. Validate Function & Method Bodies
    const bool root_is_stdlib = CheckedFile::is_stdlib_source_path(cf.ast.path);
    for (const auto& fn : cf.ast.functions) {
        if (fn.body_stripped) continue;
        if (fn.is_extern_c && fn.body.empty()) continue;
        if (opts.skip_stdlib_bodies && fn.is_stdlib && !root_is_stdlib) continue;
        if (opts.only_check_fn_keys != nullptr) {
            std::string fkey = sema_fn_body_key(fn, cf.ast.path);
            if (!opts.only_check_fn_keys->contains(fkey)) continue;
        }
        std::string_view fn_path = fn.source_path.empty() ? std::string_view(cf.ast.path) : std::string_view(fn.source_path);
        if (opts.skip_body_file_keys != nullptr && opts.skip_body_file_keys->contains(cf.normalize_file_key(fn_path))) {
            continue;
        }
        SemaFnChecker checker(fn_path, fn, cf, cf.warnings, cf.errors, cf.diagnostics, true);
        if (!fn.requires_clauses.empty() || !fn.ensures_clauses.empty() || !fn.decreases_clauses.empty()) {
            (void)checker.check_fn_contracts(fn);
        }
        for (const auto& st : fn.body) {
            (void)checker.check_stmt(st);
        }
        checker.finish_unused_checks();
        if (!fn.return_type.name.empty() && fn.return_type.name != "void" && fn.name != "main") {
            if (!SemaFnChecker::block_diverges(fn.body, &cf)) {
                cf.add_error(cfire::diag::diag(fn_path, fn.line, 0, "cfire/MISSING-RETURN", std::format("missing return statement on all execution paths in function '{}' returning '{}'", fn.name, fn.return_type.name)));
            }
        }
        std::string fn_key = fn.receiver ? (fn.receiver->type.name + "__" + fn.name) : fn.name;
        for (const auto& [p_name, eid] : checker.last_read_expr_id) {
            cf.last_use_move[fn_key + ":" + p_name] = eid;
            if (!fn.package_name.empty() && !fn.receiver) {
                cf.last_use_move[std::format("cfire_pkg_{}__{}:{}", fn.package_name, fn.name, p_name)] = eid;
            }
        }
    }

    // 5. Validate Test, Fuzz, and Bench Declarations
    for (std::size_t idx = 0; idx < cf.ast.tests.size(); ++idx) {
        if (opts.only_check_test_indices != nullptr && !opts.only_check_test_indices->contains(idx)) continue;
        auto& td = cf.ast.tests[idx];
        std::string_view td_path = td.source_path.empty() ? std::string_view(cf.ast.path) : std::string_view(td.source_path);
        {
            FnDecl header_fn;
            header_fn.name = std::format("__cfire_test_header_{}", idx);
            header_fn.package_name = td.package_name;
            header_fn.return_type.is_fallible = true;
            SemaFnChecker header_checker(td_path, header_fn, cf, cf.warnings, cf.errors, cf.diagnostics, true);
            (void)header_checker.check_test_header(td);
        }
        FnDecl dummy_fn;
        dummy_fn.name = std::format("__cfire_test_{}", idx);
        dummy_fn.package_name = td.package_name;
        dummy_fn.return_type.is_fallible = true;
        dummy_fn.params = td.params;
        for (const auto& bv : td.bench_variations) {
            dummy_fn.params.push_back(ParamDecl{"in", bv.name, bv.inferred_type, bv.line, 1});
        }
        SemaFnChecker checker(td_path, dummy_fn, cf, cf.warnings, cf.errors, cf.diagnostics, true);
        for (const auto& st : td.body) {
            (void)checker.check_stmt(st);
        }
        checker.finish_unused_checks();
    }

    // 6. Post-Pass Audits: Per-File Unused Imports & Unused Private Top-Level Symbols
    if (!opts.run_unused_audits) {
        return cf;
    }
    auto is_external_or_manifest = [](std::string_view sp) -> bool {
        if (sp.empty()) return false;
        std::string s = std::filesystem::path(sp).generic_string();
        return s.contains("/vendor/") || s.contains("/runtime/std/") || s.ends_with("/build.cf") || s == "build.cf";
    };

    const std::string root_audit_pkg = cf.normalize_pkg(cf.ast.package_name);
    std::unordered_set<std::string> stripped_audit_files;
    for (const auto& fn : cf.ast.functions) {
        if (fn.body_stripped) {
            stripped_audit_files.insert(cf.normalize_file_key(
                fn.source_path.empty() ? std::string_view(cf.ast.path) : std::string_view(fn.source_path)));
        }
    }
    auto is_stripped_audit_file = [&](const std::string& nf, std::string_view pkg) -> bool {
        if (opts.strip_external_pkg_bodies && cf.normalize_pkg(pkg) != root_audit_pkg) return true;
        return !stripped_audit_files.empty() && stripped_audit_files.contains(nf);
    };
    {
        std::unordered_set<std::string> error_import_lines;
        for (const auto& d : cf.diagnostics) {
            if (d.severity == "error" &&
                (d.code == "cfire/UNKNOWN-MODULE" || d.code == "cfire/INVALID-IMPORT" ||
                 d.code == "cfire/RETIRED-API" || d.code == "cfire/UNRESOLVED-PACKAGE")) {
                error_import_lines.insert(std::format("{}:{}", cf.normalize_file_key(d.file), d.line));
            }
        }
        const std::vector<ImportDecl>& imports_to_audit = !cf.ast.file_imports.empty() ? cf.ast.file_imports : cf.ast.imports;
        std::unordered_set<std::string> seen_file_quals;
        std::unordered_set<std::string> emitted_unused_imp;
        for (const auto& imp : imports_to_audit) {
            std::string imp_file = cf.normalize_file_key(imp.source_path.empty() ? std::string_view(cf.ast.path) : std::string_view(imp.source_path));
            if (is_stripped_audit_file(imp_file, imp.package_name)) continue;
            if (imp_file.contains("/vendor/") || imp_file.contains("\\vendor\\")) continue;
            std::string line_key = std::format("{}:{}", imp_file, imp.line);
            if (error_import_lines.contains(line_key)) continue;

            std::string qual;
            if (imp.is_foreign()) {
                qual = imp.alias.empty() ? std::string(imp.is_c ? "c" : "cpp") : imp.alias;
            } else if (imp.path.starts_with("./") || imp.path.starts_with("../")) {
                if (!imp.alias.empty()) {
                    qual = imp.alias;
                } else {
                    std::string importer_pkg = cf.normalize_pkg(imp.package_name);
                    if (!imp.resolved_pkg_name.empty() && imp.resolved_pkg_name == importer_pkg) {
                        // Same-package relative file import exposes bare symbols cleanly; skip qualifier check.
                        continue;
                    }
                    qual = imp.resolved_pkg_name;
                }
            } else {
                auto [ns_alias, is_vendor] = cfire::modules::canonical_ns_for_import(imp.path);
                if (is_vendor) {
                    qual = imp.alias.empty() ? ns_alias : imp.alias;
                } else {
                    std::string canon_ns = ns_alias;
                    if (canon_ns.empty()) {
                        auto slash = imp.path.rfind('/');
                        auto colon = imp.path.rfind(':');
                        std::size_t sep = (colon != std::string::npos && slash != std::string::npos)
                            ? std::max(colon, slash)
                            : (colon != std::string::npos ? colon : slash);
                        canon_ns = (sep == std::string::npos) ? imp.path : imp.path.substr(sep + 1);
                    }
                    qual = imp.alias.empty() ? canon_ns : imp.alias;
                }
            }
            if (qual.empty()) continue;

            const std::string dup_key = imp.is_cpp
                ? (imp_file + "::cpp::" + imp.path)
                : (imp.is_c ? (imp_file + "::c::" + imp.path) : (imp_file + "::" + qual));
            const bool is_dup = !seen_file_quals.insert(dup_key).second;
            auto qit = cf.usage.used_qualifiers_by_file.find(imp_file);
            const bool used = !is_dup && (qit != cf.usage.used_qualifiers_by_file.end() && qit->second.contains(qual));
            if (!used && emitted_unused_imp.insert(line_key).second) {
                std::string raw_src = imp.source_path.empty() ? cf.ast.path : imp.source_path;
                if (CheckedFile::is_stdlib_source_path(raw_src) && !CheckedFile::is_stdlib_source_path(cf.ast.path)) {
                    continue;
                }
                cf.add_warning(cfire::diag::diag(
                    raw_src, imp.line, 1, "cfire/UNUSED-IMPORT",
                    is_dup ? std::format("duplicate unused import '{}'", imp.path)
                           : std::format("unused import '{}'", imp.path),
                    {{"path", imp.path}, {"qualifier", qual}, {"rewrite", "delete_line"}}));
            }
        }
    }

    if (!is_build_manifest_file && !opts.strip_external_pkg_bodies) {
        std::unordered_set<std::string> iface_method_names;
        for (const auto& ifc : cf.ast.interfaces) {
            for (const auto& m : ifc.methods) iface_method_names.insert(m.name);
        }
        auto in_sibling_tests = [&](const std::string& pkg, std::string_view ident) -> bool {
            if (auto it = cf.ast.sibling_test_idents.find(pkg); it != cf.ast.sibling_test_idents.end()) {
                return it->second.contains(std::string(ident));
            }
            return false;
        };
        std::unordered_set<std::string> emitted_unused_syms;
        auto emit_unused_sym = [&](std::string_view raw_path, int line, std::string_view pkg,
                                   std::string_view kind, std::string_view name, std::string msg) {
            std::string k = std::format("{}:{}:{}:{}", cf.normalize_file_key(raw_path), line, kind, name);
            if (!emitted_unused_syms.insert(std::move(k)).second) return;
            (void)pkg;
            cf.add_warning(cfire::diag::diag(
                raw_path, line, 1, "cfire/UNUSED-SYMBOL", std::move(msg),
                {{"kind", std::string(kind)}, {"name", std::string(name)}}));
        };

        auto check_unused_type_decl = [&](const auto& decl) {
            if (decl.is_pub) return;
            std::string orig = CheckedFile::strip_pkg_mangle(decl.name);
            if (orig.empty() || orig.starts_with('_')) return;
            std::string raw_path = decl.source_path.empty() ? cf.ast.path : decl.source_path;
            if (is_external_or_manifest(raw_path)) return;
            std::string pkg = cf.normalize_pkg(decl.package_name);
            if (in_sibling_tests(pkg, orig)) return;
            if (!in_sibling_tests(pkg, orig) && !is_stripped_audit_file(cf.normalize_file_key(raw_path), pkg) &&
                !cf.usage.used_types.contains(pkg + "::" + orig)) {
                emit_unused_sym(raw_path, decl.line, pkg, "type", orig,
                    std::format("unused private type '{}'; prefix with '_' or remove it", orig));
            }
        };
        for (const auto& st : cf.ast.structs) check_unused_type_decl(st);
        for (const auto& en : cf.ast.enums) check_unused_type_decl(en);
        for (const auto& ifc : cf.ast.interfaces) check_unused_type_decl(ifc);

        for (const auto& gv : cf.ast.global_vars) {
            if (gv.is_pub || gv.name.empty() || gv.name.starts_with('_')) continue;
            std::string raw_path = gv.source_path.empty() ? cf.ast.path : gv.source_path;
            if (is_external_or_manifest(raw_path)) continue;
            std::string pkg = cf.normalize_pkg(gv.package_name);
            if (in_sibling_tests(pkg, gv.name)) continue;
            if (!cf.usage.used_globals.contains(pkg + "::" + gv.name) &&
                !is_stripped_audit_file(cf.normalize_file_key(raw_path), pkg)) {
                emit_unused_sym(raw_path, gv.line, pkg, "global", gv.name,
                    std::format("unused private global '{}'; prefix with '_' or remove it", gv.name));
            }
        }

        for (const auto& fn : cf.ast.functions) {
            if (fn.body_stripped) continue;
            std::string raw_path = fn.source_path.empty() ? cf.ast.path : fn.source_path;
            if (is_external_or_manifest(raw_path)) continue;
            std::string pkg = cf.normalize_pkg(fn.package_name);
            if (is_stripped_audit_file(cf.normalize_file_key(raw_path), pkg)) continue;
            if (!fn.receiver && fn.ctor_type.empty()) {
                if (fn.is_pub || fn.name == "main" || fn.name.empty() || fn.name.starts_with('_')) continue;
                if (in_sibling_tests(pkg, fn.name)) continue;
                if (!cf.usage.used_fns.contains(pkg + "::" + fn.name)) {
                    emit_unused_sym(raw_path, fn.line, pkg, "fn", fn.name,
                        std::format("unused private function '{}'; prefix with '_' or remove it", fn.name));
                }
            } else {
                std::string owner_raw = !fn.ctor_type.empty() ? fn.ctor_type : fn.receiver->type.name;
                const DeclVisInfo* dv = cf.lookup_type_vis(owner_raw, fn.package_name);
                if (dv && dv->is_pub) continue; // methods/constructors on pub types inherit pub visibility
                std::string orig_owner = dv ? dv->name : CheckedFile::strip_pkg_mangle(owner_raw);
                if (fn.name.empty() || fn.name.starts_with('_') || fn.name == "drop") continue;
                if (!fn.ctor_type.empty()) {
                    if (orig_owner.starts_with('_') || in_sibling_tests(pkg, orig_owner)) continue;
                    std::string disp_fn = fn.is_static_method ? (orig_owner + "." + fn.name) : (orig_owner + ".make");
                    if (!cf.usage.used_fns.contains(pkg + "::" + fn.name) &&
                        !cf.usage.used_methods.contains(orig_owner + "::" + fn.name) &&
                        !cf.usage.used_methods.contains(fn.ctor_type + "::" + fn.name) &&
                        !cf.usage.used_methods.contains(pkg + "." + orig_owner + "::" + fn.name)) {
                        emit_unused_sym(raw_path, fn.line, pkg, "method", disp_fn,
                            std::format("unused private {} '{}'; prefix type with '_' or remove it",
                                fn.is_static_method ? "static method" : "constructor", disp_fn));
                    }
                } else {
                    const bool is_valid_to_string_hook =
                        fn.name == "to_string" &&
                        fn.receiver && fn.receiver->intent != "mut" &&
                        fn.params.empty() &&
                        fn.return_type.name == "str" && !fn.return_type.is_optional &&
                        !fn.return_type.is_fallible && !fn.return_type.is_slice &&
                        !fn.return_type.is_array && !fn.return_type.is_tuple &&
                        !fn.return_type.is_ptr && !fn.return_type.is_mut_ptr &&
                        cf.usage.used_types.contains(pkg + "::" + orig_owner);
                    if (iface_method_names.contains(fn.name) || in_sibling_tests(pkg, fn.name) || is_valid_to_string_hook) continue;
                    if (!cf.usage.used_methods.contains(orig_owner + "::" + fn.name) &&
                        !cf.usage.used_methods.contains(pkg + "." + orig_owner + "::" + fn.name)) {
                        emit_unused_sym(raw_path, fn.line, pkg, "method", orig_owner + "." + fn.name,
                            std::format("unused private method '{}.{}'; prefix with '_' or remove it", orig_owner, fn.name));
                    }
                }
            }
        }
    }

    return cf;
}

[[nodiscard]] CFIRE_SEMA_ANALYZE_INLINE auto analyze_resilient(
    FileAST ast,
    std::unordered_map<std::string, std::vector<std::string>> pre_cpp_fn_params,
    std::unordered_map<std::string, std::string> pre_cpp_fn_returns
) -> CheckedFile {
    return analyze_resilient_ex(std::move(ast), std::move(pre_cpp_fn_params), std::move(pre_cpp_fn_returns), {});
}

[[nodiscard]] CFIRE_SEMA_ANALYZE_INLINE auto analyze(
    FileAST ast,
    std::unordered_map<std::string, std::vector<std::string>> pre_cpp_fn_params,
    std::unordered_map<std::string, std::string> pre_cpp_fn_returns
) -> std::expected<CheckedFile, std::string> {
    auto cf = analyze_resilient(std::move(ast), std::move(pre_cpp_fn_params), std::move(pre_cpp_fn_returns));
    if (!cf.errors.empty()) {
        return std::unexpected(cf.errors.front());
    }
    return cf;
}
#endif

} // namespace cfire::frontend
