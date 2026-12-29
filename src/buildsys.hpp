#pragma once
// src/buildsys.hpp — C++23 Unified Build System, Live CC/CMake Builder & Multi-Package Resolver

#include "version.hpp"
#include "build/toolchain_layout.hpp"
#include "build/manifest.hpp"
#include "build/pch.hpp"
#include "build/binary_cache.hpp"
#if !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_BUILDSYS_IMPL)
#include "sema.hpp"
#include "ir/lower.hpp"
#include "ir/verify.hpp"
#include "ir/dump.hpp"
#include "ir/mir_lower.hpp"
#include "ir/mir_verify.hpp"
#include "ir/mir_dump.hpp"
#include "codegen.hpp"
#include "codegen/c11_emitter.hpp"
#include "codegen/llvm_emitter.hpp"
#include "build/deps.hpp"
#include "build/tasks.hpp"
#include "build/lib_cache.hpp"
#include "build/package_loader.hpp"
#include "build/wasm_shell.hpp"
#include "build/apple_bundle.hpp"
#include "build/windows_resources.hpp"
#include "build/syntax_check.hpp"
#include <atomic>
#include <chrono>
#include <filesystem>
#include <mutex>
#if __has_include(<print>)
#include <print>
#endif
#include <thread>
#endif
#if !defined(_WIN32)
#include <sys/stat.h>
#endif

#ifdef CFIRE_SPLIT_TUS
#define CFIRE_BUILDSYS_INLINE
#else
#define CFIRE_BUILDSYS_INLINE inline
#endif

namespace cfire::frontend {
struct CheckedFile;
} // namespace cfire::frontend

namespace cfire::build {

[[nodiscard]] CFIRE_BUILDSYS_INLINE auto init_build_plan_flags(
    const std::filesystem::path& cf_file,
    const std::filesystem::path& runtime_dir,
    bool test_mode,
    const std::string& target_triple,
    const std::string& sysroot,
    const std::string& web_profile,
    const std::string& subsystem,
    bool sanitize = false,
    const std::vector<std::string>& extra_pkg_configs = {},
    const std::vector<std::string>& extra_defines = {}
) -> std::expected<BuildPlan, std::string>;

[[nodiscard]] CFIRE_BUILDSYS_INLINE auto discover_and_apply_build_cf(
    BuildPlan& plan,
    const std::filesystem::path& cf_file,
    const std::filesystem::path& dir,
    bool test_mode,
    bool run_pre_build = true
) -> std::expected<void, std::string>;

[[nodiscard]] CFIRE_BUILDSYS_INLINE auto build_external_deps_for_plan(
    const std::filesystem::path& default_dir,
    BuildPlan& plan
) -> std::expected<void, std::string>;

[[nodiscard]] CFIRE_BUILDSYS_INLINE auto populate_checked_build_plan(
    frontend::CheckedFile& checked,
    BuildPlan& plan,
    const std::filesystem::path& runtime_dir,
    bool inspect_clang_ast,
    const std::vector<std::string>& extra_link_libs = {}
) -> std::expected<void, std::string>;

[[nodiscard]] CFIRE_BUILDSYS_INLINE auto analyze_and_emit(
    const std::filesystem::path& cf_file,
    const std::filesystem::path& runtime_dir,
    bool inspect_clang_ast,
    bool test_mode = false,
    const std::string& target_triple = "",
    const std::string& sysroot = "",
    const std::string& web_profile = "auto",
    const std::string& subsystem = "auto",
    bool sanitize = false,
    const std::vector<std::string>& extra_link_libs = {},
    const std::vector<std::string>& extra_pkg_configs = {},
    const std::vector<std::string>& extra_includes = {},
    const std::vector<std::string>& extra_defines = {}
) -> std::expected<std::pair<std::string, BuildPlan>, std::string>;

[[nodiscard]] CFIRE_BUILDSYS_INLINE auto analyze_and_emit_ir(
    const std::filesystem::path& cf_file,
    const std::filesystem::path& runtime_dir,
    bool inspect_clang_ast,
    bool test_mode = false,
    const std::string& target_triple = "",
    const std::string& sysroot = "",
    const std::string& web_profile = "auto",
    const std::string& subsystem = "auto",
    bool sanitize = false,
    const std::vector<std::string>& extra_link_libs = {},
    const std::vector<std::string>& extra_pkg_configs = {},
    const std::vector<std::string>& extra_includes = {},
    const std::vector<std::string>& extra_defines = {},
    std::string_view ir_stage = "hir"
) -> std::expected<std::pair<std::string, BuildPlan>, std::string>;

[[nodiscard]] CFIRE_BUILDSYS_INLINE auto build_native(
    const std::filesystem::path& cf_file,
    const std::filesystem::path& runtime_dir,
    const std::filesystem::path& out_bin,
    bool test_mode = false,
    bool sanitize = false,
    const std::string& target_triple = "",
    const std::string& sysroot = "",
    const std::vector<std::string>& extra_link_libs = {},
    const std::vector<std::string>& extra_includes = {},
    const std::string& web_profile = "auto",
    const std::string& subsystem = "auto",
    const std::string& app_name = "",
    const std::string& bundle_id = "",
    const std::string& icon_path = "",
    const std::vector<std::string>& extra_pkg_configs = {},
    const std::vector<std::string>& extra_defines = {}
) -> std::expected<BuildPlan, std::string>;

[[nodiscard]] CFIRE_BUILDSYS_INLINE auto apply_portability_and_static_rules(
    BuildPlan& plan,
    const std::string& compiler
) -> std::expected<void, std::string>;

[[nodiscard]] CFIRE_BUILDSYS_INLINE auto generate_cmake_content(const BuildPlan& plan) -> std::string;

[[nodiscard]] CFIRE_BUILDSYS_INLINE auto eject_cmake(
    const std::filesystem::path& cf_file,
    const std::filesystem::path& runtime_dir,
    const std::filesystem::path& out_dir,
    const std::vector<std::string>& extra_pkg_configs = {},
    const std::vector<std::string>& extra_defines = {}
) -> std::expected<std::string, std::string>;

#if !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_BUILDSYS_IMPL)

inline void sync_macos_min_flags(BuildPlan& plan) {
    auto erase_min = [](std::vector<std::string>& flags) {
        std::erase_if(flags, [](const std::string& f) {
            return f.starts_with("-mmacosx-version-min=");
        });
    };
    erase_min(plan.cflags);
    erase_min(plan.ldflags);
    if (!plan.macos_min.empty() &&
        is_macos_target(plan.target_triple, plan.is_ios, is_wasm_triple(plan.target_triple))) {
        const std::string flag = "-mmacosx-version-min=" + plan.macos_min;
        plan.cflags.push_back(flag);
        plan.ldflags.push_back(flag);
    }
}

inline void sync_ios_min_flags(BuildPlan& plan) {
    if (!plan.is_ios) return;
    plan.target_triple = normalize_ios_triple(plan.target_triple, plan.ios_min);
    const std::string resolved_cc = resolve_cxx_compiler(plan.target_triple);
    const bool use_target_flag = !compiler_is_gcc_driver(resolved_cc);
    auto replace_target = [&](std::vector<std::string>& flags) {
        std::erase_if(flags, [](const std::string& f) {
            return f.starts_with("--target=");
        });
        if (use_target_flag) {
            flags.push_back("--target=" + plan.target_triple);
        }
    };
    replace_target(plan.cflags);
    replace_target(plan.ldflags);
}

namespace detail {
inline thread_local const AppleExtensionSpec* g_active_apple_ext = nullptr;
inline thread_local std::filesystem::path g_active_apple_ext_root{};
} // namespace detail

[[nodiscard]] inline auto compute_packaging_cache_fingerprint(const BuildPlan& plan) -> std::string {
    detail::Sha256State st;
    auto feed = [&](std::string_view tag, std::string_view val) {
        st.update(reinterpret_cast<const uint8_t*>(tag.data()), tag.size());
        const char sep1 = ':';
        st.update(reinterpret_cast<const uint8_t*>(&sep1), 1);
        st.update(reinterpret_cast<const uint8_t*>(val.data()), val.size());
        const char sep2 = '\0';
        st.update(reinterpret_cast<const uint8_t*>(&sep2), 1);
    };
    feed("ios_min", plan.ios_min);
    feed("macos_min", plan.macos_min);
    feed("version", plan.version);
    feed("build_number", plan.build_number);
    feed("app_name", plan.app_name);
    feed("bundle_id", plan.bundle_id);
    feed("team_id", plan.team_id);
    feed("sign_identity", plan.sign_identity);
    feed("provisioning_profile", plan.provisioning_profile);
    feed("entitlements", plan.entitlements);
    feed("privacy_manifest", plan.privacy_manifest);
    feed("icon_path", plan.icon_path);
    feed("emit_ipa", plan.emit_ipa ? "1" : "0");
    feed("has_res", plan.has_explicit_resources ? "1" : "0");
    feed("scene_del", plan.scene_delegate);
    feed("uses_webui", plan.uses_webui ? "1" : "0");
    feed("uses_surf", plan.uses_surface ? "1" : "0");
    feed("mac_app", plan.macos_app_bundle);
    feed("ios_app", plan.ios_app_bundle);
    feed("manifest_dir", plan.manifest_dir);
    for (const auto& s : plan.resources) feed("res", s);
    for (const auto& s : plan.url_schemes) feed("scheme", s);
    for (const auto& s : plan.ios_orientations) feed("orient", s);
    for (int fam : plan.ios_device_family) feed("family", std::to_string(fam));
    std::vector<std::pair<std::string, std::string>> sorted_plist = plan.info_plist_extras;
    std::sort(sorted_plist.begin(), sorted_plist.end(),
        [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [k, v] : sorted_plist) {
        feed("plist_k", k);
        feed("plist_v", v);
        feed("plist_b", plan.info_plist_bool_keys.contains(k) ? "1" : "0");
    }
    std::vector<std::pair<std::string, std::vector<std::string>>> sorted_plist_lists = plan.info_plist_list_entries;
    std::sort(sorted_plist_lists.begin(), sorted_plist_lists.end(),
        [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [k, items] : sorted_plist_lists) {
        feed("plist_lk", k);
        for (const auto& item : items) feed("plist_lv", item);
    }
    feed("is_appex", plan.is_app_extension ? "1" : "0");
    auto feed_file = [&](std::string_view tag, const std::string& p_str) {
        if (p_str.empty()) return;
        std::filesystem::path p(p_str);
        if (p.is_relative() && !plan.manifest_dir.empty()) {
            std::error_code ec;
            auto cand = std::filesystem::path(plan.manifest_dir) / p;
            if (std::filesystem::exists(cand, ec)) p = cand;
        }
        std::error_code ec;
        if (std::filesystem::is_regular_file(p, ec) && !ec) {
            feed(tag, file_fingerprint_string(p));
        }
    };
    for (const auto& ext : plan.apple_extensions) {
        feed("ext_name", ext.name);
        feed("ext_bid", ext.bundle_id);
        feed("ext_dname", ext.display_name);
        feed("ext_pt", ext.extension_point);
        feed("ext_pc", ext.principal_class);
        feed("ext_ep", ext.entry_point);
        feed("ext_entry", ext.entry);
        feed_file("ext_entry_fp", ext.entry);
        feed("ext_bh", ext.swift_bridging_header);
        feed_file("ext_bh_fp", ext.swift_bridging_header);
        feed("ext_sid", ext.sign_identity);
        feed("ext_sident", ext.sign_identifier);
        feed("ext_team", ext.team_id);
        feed("ext_ent", ext.entitlements);
        feed_file("ext_ent_fp", ext.entitlements);
        feed("ext_prof", ext.provisioning_profile);
        feed_file("ext_prof_fp", ext.provisioning_profile);
        for (const auto& s : ext.sources) { feed("ext_src", s); feed_file("ext_src_fp", s); }
        for (const auto& s : ext.includes) feed("ext_inc", s);
        for (const auto& s : ext.defines) feed("ext_def", s);
        for (const auto& s : ext.cflags) feed("ext_cf", s);
        for (const auto& s : ext.ldflags) feed("ext_lf", s);
        for (const auto& s : ext.frameworks) feed("ext_fw", s);
        for (const auto& s : ext.resources) { feed("ext_res", s); feed_file("ext_res_fp", s); }
        for (const auto& [k, v] : ext.info_plist_extras) {
            feed("ext_pk", k);
            feed("ext_pv", v);
            feed("ext_pb", ext.info_plist_bool_keys.contains(k) ? "1" : "0");
        }
        for (const auto& [k, items] : ext.info_plist_list_entries) {
            feed("ext_plk", k);
            for (const auto& item : items) feed("ext_plv", item);
        }
    }
    feed_file("icon_fp", plan.icon_path);
    feed_file("prof_fp", plan.provisioning_profile);
    feed_file("ent_fp", plan.entitlements);
    feed_file("priv_fp", plan.privacy_manifest);
    return st.final_hex().substr(0, 16);
}

[[nodiscard]] CFIRE_BUILDSYS_INLINE auto init_build_plan_flags(
    const std::filesystem::path& cf_file,
    const std::filesystem::path& runtime_dir,
    bool test_mode,
    const std::string& target_triple,
    const std::string& sysroot,
    const std::string& web_profile,
    const std::string& subsystem,
    bool sanitize,
    const std::vector<std::string>& extra_pkg_configs,
    const std::vector<std::string>& extra_defines
) -> std::expected<BuildPlan, std::string> {
    BuildPlan plan;
    plan.entry_file = cf_file.string();
    plan.extra_pkg_configs = extra_pkg_configs;
    plan.extra_defines = extra_defines;
    plan.is_ios = is_ios_target(target_triple);
    plan.is_ios_sim = is_ios_simulator_target(target_triple);
    plan.ios_min = resolve_effective_ios_min(target_triple);
    plan.target_triple = plan.is_ios ? normalize_ios_triple(target_triple, plan.ios_min) : target_triple;
    if (!g_sign_identity_override.empty()) plan.sign_identity = g_sign_identity_override;
    if (!g_sign_identifier_override.empty()) plan.sign_identifier = g_sign_identifier_override;
    if (!g_provisioning_profile_override.empty()) {
        std::error_code aec;
        std::filesystem::path p(g_provisioning_profile_override);
        plan.provisioning_profile = p.is_relative() ? std::filesystem::absolute(p, aec).string() : p.string();
    }
    if (!g_entitlements_override.empty()) {
        std::error_code aec;
        std::filesystem::path p(g_entitlements_override);
        plan.entitlements = p.is_relative() ? std::filesystem::absolute(p, aec).string() : p.string();
    }
    if (g_emit_ipa_mode) plan.emit_ipa = true;
    plan.sysroot = sysroot;
    if (plan.is_ios && plan.sysroot.empty()) {
        auto sdk_res = resolve_ios_sdk_path(plan.is_ios_sim);
        if (!sdk_res) return std::unexpected(sdk_res.error());
        plan.sysroot = *sdk_res;
    }
    plan.web_profile = web_profile;
    plan.subsystem = subsystem;
    auto install_root = derive_install_root(runtime_dir);
    plan.cflags = {"-std=c++2b", "-Wno-c++11-narrowing", "-DSIMDJSON_DEVELOPMENT_CHECKS=0", "-I" + runtime_dir.string()};
    if (!install_root.empty() && install_root != "/usr") {
        std::error_code root_ec;
        if (std::filesystem::is_directory(install_root / "include", root_ec)) {
            plan.cflags.push_back("-I" + (install_root / "include").string());
        }
        if (std::filesystem::is_directory(install_root / "lib", root_ec)) {
            plan.ldflags.push_back("-L" + (install_root / "lib").string());
        }
    }
    bool is_wasm = is_wasm_triple(plan.target_triple);
    plan.portable = g_portable_mode;
    plan.static_link = g_static_mode;
    plan.universal = g_universal_mode;
    plan.macos_min = resolve_effective_macos_min(plan.target_triple, plan.is_ios, is_wasm);
    append_host_cxx_compat_flags(plan.cflags, plan.target_triple, is_wasm);
#if defined(__linux__)
    if (!is_wasm && !is_windows_target(plan.target_triple)) {
        plan.cflags.push_back("-pthread");
        plan.ldflags.push_back("-pthread");
    }
#endif
    if (!plan.target_triple.empty()) {
        if (!is_wasm) {
            const std::string resolved_cc = resolve_cxx_compiler(plan.target_triple);
            if (!compiler_is_gcc_driver(resolved_cc)) {
                plan.cflags.push_back("--target=" + plan.target_triple);
                plan.ldflags.push_back("--target=" + plan.target_triple);
            }
        }
    }
    if (!plan.sysroot.empty()) {
        plan.cflags.push_back("-isysroot");
        plan.cflags.push_back("\"" + plan.sysroot + "\"");
        plan.ldflags.push_back("-isysroot");
        plan.ldflags.push_back("\"" + plan.sysroot + "\"");
    }
    sync_macos_min_flags(plan);
    if (is_wasm) {
        plan.cflags.push_back("-DPLATFORM_WEB");
    }
    if (plan.is_ios) {
        plan.cflags.push_back("-DPLATFORM_IOS=1");
    }
    if (detail::g_active_apple_ext != nullptr) {
        plan.is_app_extension = true;
        const bool is_apple_ext_tgt = plan.is_ios || is_apple_triple(plan.target_triple)
#if defined(__APPLE__)
            || (!is_wasm && !is_windows_target(plan.target_triple) && plan.target_triple.empty())
#endif
            ;
        if (is_apple_ext_tgt) {
            plan.cflags.push_back("-fapplication-extension");
        }
    }
    bool is_dev_debug = is_dev_debug_profile();
    if (test_mode) {
        plan.cflags.push_back("-DCFIRE_TEST_MODE=1");
        if (!is_wasm && !g_no_trap) {
            plan.cflags.push_back("-fsanitize=signed-integer-overflow,shift,integer-divide-by-zero");
            plan.cflags.push_back("-fsanitize-trap=all");
        } else {
            plan.cflags.push_back("-fwrapv");
        }
    } else if (is_dev_debug && !is_wasm && !g_no_trap && !sanitize) {
        plan.cflags.push_back("-fsanitize=signed-integer-overflow,shift,integer-divide-by-zero");
        plan.cflags.push_back("-fsanitize-trap=all");
    } else {
        plan.cflags.push_back("-fwrapv");
    }
    if (!test_mode && !is_dev_debug) {
        plan.cflags.push_back("-DCFIRE_RELEASE_BUILD=1");
    }
#if defined(__linux__)
    if (!is_wasm && !is_windows_target(plan.target_triple) && !plan.static_link &&
        (test_mode || is_dev_debug || g_profile_mode)) {
        plan.ldflags.push_back("-rdynamic");
    }
#endif
    bool is_win_target = is_windows_target(plan.target_triple);
    if (is_win_target) {
        plan.ldflags.push_back("-lws2_32");
        plan.ldflags.push_back("-ladvapi32");
        plan.ldflags.push_back("-lshell32");
        plan.ldflags.push_back("-static");
    }
    return plan;
}

[[nodiscard]] CFIRE_BUILDSYS_INLINE auto discover_and_apply_build_cf(
    BuildPlan& plan,
    const std::filesystem::path& cf_file,
    const std::filesystem::path& dir,
    bool test_mode,
    bool run_pre_build
) -> std::expected<void, std::string> {
    if (cf_file.filename() == "build.cf") return {};
    bool is_wasm = plan.target_triple.starts_with("wasm");

    std::filesystem::path found_bcf;
    std::error_code bcf_ec;
    auto effective_dir = dir.empty() ? std::filesystem::path(".") : dir;
    auto search_d = std::filesystem::weakly_canonical(effective_dir, bcf_ec);
    if (bcf_ec || search_d.empty()) search_d = std::filesystem::absolute(effective_dir, bcf_ec);
    for (int depth = 0; depth < 8 && !search_d.empty(); ++depth) {
        auto cand_bcf = search_d / "build.cf";
        if (std::filesystem::exists(cand_bcf, bcf_ec)) {
            found_bcf = cand_bcf;
            break;
        }
        if (search_d == search_d.parent_path()) break;
        search_d = search_d.parent_path();
    }
    if (found_bcf.empty()) return {};

    auto parsed = parse_build_cf(found_bcf, plan.target_triple);
    if (!parsed) return std::unexpected(parsed.error());
    const bool is_workspace_only =
        !parsed->workspace_members.empty() &&
        parsed->executables.empty() && parsed->tests.empty() &&
        parsed->deps.empty() && parsed->pre_build.empty() &&
        parsed->pkg_config.empty() && parsed->libraries.empty() && parsed->link_libs.empty() &&
        parsed->frameworks.empty() && parsed->includes.empty() && parsed->defines.empty() &&
        parsed->cflags.empty() && parsed->ldflags.empty() && parsed->sources.empty() &&
        parsed->external_deps.empty() && parsed->backend.empty();
    if (is_workspace_only) return {};
    auto bcf_parent = found_bcf.parent_path();
    plan.manifest_dir = bcf_parent.empty() ? std::string(".") : bcf_parent.string();
    auto add_bcf_sources_dep = [&](const std::string& dep_name,
                                   const std::vector<std::string>& srcs,
                                   const std::vector<std::string>& incs,
                                   const std::vector<std::string>& defs,
                                   const std::vector<std::string>& cfs,
                                   const std::string& swift_bh = "") {
        if (srcs.empty()) return;
        for (const auto& ed : plan.external_deps) {
            if (ed.name == dep_name) return;
        }
        ExternalDepSpec dep;
        dep.name = dep_name;
        dep.driver = "CC";
        dep.source = ".";
        dep.base_dir = bcf_parent;
        dep.sources = srcs;
        dep.includes = incs;
        dep.swift_bridging_header = swift_bh;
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
    if (detail::g_active_apple_ext != nullptr) {
        const auto& ext = *detail::g_active_apple_ext;
        const std::filesystem::path ext_root = !detail::g_active_apple_ext_root.empty()
            ? detail::g_active_apple_ext_root
            : bcf_parent;
        plan.is_app_extension = true;
        plan.app_name = ext.name;
        plan.bundle_id = ext.bundle_id;
        plan.apple_extensions.clear();
        plan.ios_app_bundle.clear();
        plan.macos_app_bundle.clear();
        apply_manifest_pkg_fields(
            plan, ext_root, {}, {}, ext.frameworks, ext.includes, ext.defines, ext.cflags, ext.ldflags);
        if (!ext.entry_point.empty()) {
            plan.ldflags.push_back("-Wl,-e," + ext.entry_point);
        }
        if (!ext.sources.empty()) {
            ExternalDepSpec ext_dep;
            ext_dep.name = "__bcf_appex_" + ext.name + "_sources";
            ext_dep.driver = "CC";
            ext_dep.source = ".";
            ext_dep.base_dir = ext_root;
            ext_dep.sources = ext.sources;
            ext_dep.includes = ext.includes;
            ext_dep.swift_bridging_header = ext.swift_bridging_header;
            for (const auto& d : ext.defines) {
                auto eq = d.find('=');
                if (eq == std::string::npos) ext_dep.defines[d] = "1";
                else ext_dep.defines[d.substr(0, eq)] = d.substr(eq + 1);
            }
            for (const auto& c : ext.cflags) {
                for (auto& tok : split_ws(c)) ext_dep.extra_cflags.push_back(std::move(tok));
            }
            plan.external_deps.push_back(std::move(ext_dep));
        }
        if (plan.swift_bridging_header.empty() && !ext.swift_bridging_header.empty()) {
            plan.swift_bridging_header = ext.swift_bridging_header;
        }
        return {};
    }
    apply_manifest_pkg_fields(
        plan,
        bcf_parent,
        parsed->pkg_config,
        parsed->libraries,
        parsed->frameworks,
        parsed->includes,
        parsed->defines,
        parsed->cflags,
        parsed->ldflags
    );
    add_bcf_sources_dep("__bcf_pkg_sources", parsed->sources, parsed->includes, {}, {}, parsed->swift_bridging_header);
    if (plan.swift_bridging_header.empty() && !parsed->swift_bridging_header.empty()) {
        plan.swift_bridging_header = parsed->swift_bridging_header;
    }
    if (g_backend_mode == "auto" && !parsed->backend.empty()) {
        plan.backend_mode = parsed->backend;
    }
    if (g_contracts_mode == "auto" && !parsed->contracts.empty()) {
        plan.contracts_mode = parsed->contracts;
    }
    auto add_unique_link_lib = [&](const std::string& lib) {
        if (!lib.empty() && std::ranges::find(plan.extra_link_libs, lib) == plan.extra_link_libs.end()) {
            plan.extra_link_libs.push_back(lib);
        }
    };
    for (const auto& lib : parsed->link_libs) add_unique_link_lib(lib);
    std::vector<std::string> selected_dep_refs;
    std::vector<std::string> selected_pre_build = parsed->pre_build;
    auto add_unique_ref = [](std::vector<std::string>& vec, const std::string& r) {
        if (!r.empty() && std::ranges::find(vec, r) == vec.end()) vec.push_back(r);
    };
    if (test_mode && !parsed->tests.empty()) {
        const TestSpec* matched_test = nullptr;
        auto cf_canon = std::filesystem::weakly_canonical(cf_file, bcf_ec);
        if (!g_test_target_override.empty()) {
            for (const auto& ts : parsed->tests) {
                if (ts.var_name == g_test_target_override || ts.name == g_test_target_override) {
                    matched_test = &ts;
                    break;
                }
            }
        }
        if (!matched_test) {
            for (const auto& ts : parsed->tests) {
                if (!ts.entry.empty() && ts.entry != ".") {
                    auto ts_canon = std::filesystem::weakly_canonical(bcf_parent / ts.entry, bcf_ec);
                    if (!bcf_ec && ts_canon == cf_canon) {
                        matched_test = &ts;
                        break;
                    }
                }
            }
        }
        if (matched_test) {
            for (const auto& dr : matched_test->deps) add_unique_ref(selected_dep_refs, dr);
            for (const auto& pr : matched_test->pre_build) add_unique_ref(selected_pre_build, pr);
            if (g_contracts_mode == "auto" && !matched_test->contracts.empty()) {
                plan.contracts_mode = matched_test->contracts;
            }
            apply_manifest_pkg_fields(
                plan, bcf_parent, matched_test->pkg_config, matched_test->libraries, matched_test->frameworks,
                matched_test->includes, matched_test->defines, matched_test->cflags, matched_test->ldflags);
            add_bcf_sources_dep("__bcf_test_" + matched_test->name + "_sources",
                matched_test->sources, matched_test->includes, matched_test->defines, matched_test->cflags, matched_test->swift_bridging_header);
        }
    }
    if (!parsed->executables.empty()) {
        const ExecutableSpec* matched_exe = &parsed->executables[0];
        bool exact_entry_match = false;
        auto cf_canon = std::filesystem::weakly_canonical(cf_file, bcf_ec);
        if (!g_build_exe_override.empty()) {
            for (const auto& ex : parsed->executables) {
                if (ex.var_name == g_build_exe_override || ex.name == g_build_exe_override) {
                    matched_exe = &ex;
                    exact_entry_match = true;
                    break;
                }
            }
        }
        if (!exact_entry_match) {
            for (const auto& ex : parsed->executables) {
                if (!ex.entry.empty()) {
                    auto ex_canon = std::filesystem::weakly_canonical(bcf_parent / ex.entry, bcf_ec);
                    if (!bcf_ec && ex_canon == cf_canon) {
                        matched_exe = &ex;
                        exact_entry_match = true;
                        break;
                    }
                }
            }
        }
        if (!test_mode) {
            for (const auto& dr : matched_exe->deps) add_unique_ref(selected_dep_refs, dr);
            for (const auto& pr : matched_exe->pre_build) add_unique_ref(selected_pre_build, pr);
        }
        if (plan.app_name.empty()) plan.app_name = matched_exe->app_name;
        if (g_backend_mode == "auto" && !matched_exe->backend.empty()) {
            plan.backend_mode = matched_exe->backend;
        }
        if (!test_mode && g_contracts_mode == "auto" && !matched_exe->contracts.empty()) {
            plan.contracts_mode = matched_exe->contracts;
        }
        for (const auto& lib : matched_exe->link_libs) add_unique_link_lib(lib);
        if (plan.bundle_id.empty()) plan.bundle_id = matched_exe->bundle_id;
        if (plan.version.empty()) plan.version = matched_exe->version;
        if (plan.build_number.empty()) plan.build_number = matched_exe->build_number;
        if (!plan.has_explicit_resources && matched_exe->has_explicit_resources) {
            plan.has_explicit_resources = true;
            plan.resources = matched_exe->resources;
        }
        if (plan.url_schemes.empty()) plan.url_schemes = matched_exe->url_schemes;
        if (plan.sign_identity.empty()) plan.sign_identity = matched_exe->sign_identity;
        if (plan.sign_identifier.empty()) plan.sign_identifier = matched_exe->sign_identifier;
        if (!plan.has_sign_required && matched_exe->has_sign_required) {
            plan.sign_required = matched_exe->sign_required;
            plan.has_sign_required = true;
        }
        if (plan.run_env.empty()) plan.run_env = matched_exe->run_env;
        if (plan.run_args.empty()) plan.run_args = matched_exe->run_args;
        if (plan.run_work_dir.empty()) plan.run_work_dir = matched_exe->run_work_dir;
        if (plan.post_build.empty()) plan.post_build = matched_exe->post_build;
        if (plan.team_id.empty()) plan.team_id = matched_exe->team_id;
        if (plan.provisioning_profile.empty()) plan.provisioning_profile = matched_exe->provisioning_profile;
        if (plan.entitlements.empty()) plan.entitlements = matched_exe->entitlements;
        if (plan.privacy_manifest.empty()) plan.privacy_manifest = matched_exe->privacy_manifest;
        if (plan.scene_delegate.empty()) plan.scene_delegate = matched_exe->scene_delegate;
        if (plan.swift_bridging_header.empty() && !matched_exe->swift_bridging_header.empty()) {
            plan.swift_bridging_header = matched_exe->swift_bridging_header;
        }
        if (plan.ios_orientations.empty()) plan.ios_orientations = matched_exe->ios_orientations;
        if (plan.ios_device_family.empty()) plan.ios_device_family = matched_exe->ios_device_family;
        auto plan_has_plist = [&](std::string_view key) {
            return std::any_of(plan.info_plist_extras.begin(), plan.info_plist_extras.end(),
                [key](const auto& kv) { return kv.first == key; });
        };
        for (const auto& [k, v] : matched_exe->info_plist_extras) {
            if (!plan_has_plist(k)) {
                plan.info_plist_extras.emplace_back(k, v);
                if (matched_exe->info_plist_bool_keys.contains(k)) {
                    plan.info_plist_bool_keys.insert(k);
                }
            }
        }
        auto plan_has_plist_list = [&](std::string_view key) {
            return std::any_of(plan.info_plist_list_entries.begin(), plan.info_plist_list_entries.end(),
                [key](const auto& kv) { return kv.first == key; });
        };
        for (const auto& [k, items] : matched_exe->info_plist_list_entries) {
            if (!plan_has_plist(k) && !plan_has_plist_list(k)) {
                plan.info_plist_list_entries.emplace_back(k, items);
            }
        }
        if (plan.apple_extensions.empty() && !matched_exe->apple_extensions.empty()) {
            plan.apple_extensions = matched_exe->apple_extensions;
        }
        if (!matched_exe->macos_min.empty() && !is_macos_min_supported(matched_exe->macos_min)) {
            return std::unexpected(std::format(
                "unsupported macos_min '{}' in build.cf: cfire C++23 runtime (<format>/<print>) requires macOS >= {}",
                matched_exe->macos_min, kDefaultMacosMinVersion));
        }
        if (!matched_exe->ios_min.empty() && !is_ios_min_supported(matched_exe->ios_min)) {
            return std::unexpected(std::format(
                "unsupported ios_min '{}' in build.cf: cfire iOS runtime requires iOS >= {}",
                matched_exe->ios_min, kMinSupportedIosVersion));
        }
        if (plan.is_ios) {
            plan.ios_min = resolve_effective_ios_min(plan.target_triple, matched_exe->ios_min);
            sync_ios_min_flags(plan);
        }
        if (matched_exe->portable) plan.portable = true;
        if (matched_exe->static_link) plan.static_link = true;
        if (matched_exe->universal) plan.universal = true;
        plan.macos_min = resolve_effective_macos_min(
            plan.target_triple,
            plan.is_ios,
            is_wasm,
            matched_exe->macos_min
        );
        if (plan.macos_min.empty() &&
            (plan.portable || plan.universal) &&
            is_macos_target(plan.target_triple, plan.is_ios, is_wasm)) {
            plan.macos_min = std::string(kDefaultMacosMinVersion);
        }
        sync_macos_min_flags(plan);
        if (plan.icon_path.empty() && !matched_exe->icon.empty()) {
            auto icon_cand = bcf_parent / matched_exe->icon;
            if (std::filesystem::exists(icon_cand, bcf_ec)) {
                plan.icon_path = icon_cand.string();
            } else {
                plan.icon_path = matched_exe->icon;
            }
        }
        if (test_mode || !exact_entry_match) {
            for (const auto& ex : parsed->executables) {
                apply_manifest_pkg_fields(plan, bcf_parent, ex.pkg_config, ex.libraries, ex.frameworks, ex.includes, ex.defines, ex.cflags, ex.ldflags);
                add_bcf_sources_dep("__bcf_exe_" + ex.name + "_sources", ex.sources, ex.includes, ex.defines, ex.cflags, ex.swift_bridging_header);
            }
        } else {
            apply_manifest_pkg_fields(
                plan, bcf_parent, matched_exe->pkg_config, matched_exe->libraries, matched_exe->frameworks, matched_exe->includes, matched_exe->defines, matched_exe->cflags, matched_exe->ldflags);
            add_bcf_sources_dep("__bcf_exe_" + matched_exe->name + "_sources", matched_exe->sources, matched_exe->includes, matched_exe->defines, matched_exe->cflags, matched_exe->swift_bridging_header);
        }
    }
    for (auto& dep : collect_selected_external_deps(*parsed, parsed->deps, selected_dep_refs)) {
        bool exists_already = false;
        for (const auto& ed : plan.external_deps) {
            if (ed.name == dep.name) { exists_already = true; break; }
        }
        if (!exists_already) {
            plan.external_deps.push_back(std::move(dep));
        }
    }
    if (!selected_pre_build.empty()) {
        if (run_pre_build) {
            if (auto r = run_pre_build_tasks(*parsed, selected_pre_build, bcf_parent, {}, plan.target_triple, &plan.pre_build_tasks); !r) {
                return std::unexpected(r.error());
            }
        } else {
            for (const auto& ref : selected_pre_build) {
                for (const auto& t : parsed->tasks) {
                    if (t.name == ref || t.var_name == ref) {
                        plan.pre_build_tasks.push_back(t);
                        break;
                    }
                }
            }
        }
    }
    return {};
}

[[nodiscard]] CFIRE_BUILDSYS_INLINE auto build_external_deps_for_plan(
    const std::filesystem::path& default_dir,
    BuildPlan& plan
) -> std::expected<void, std::string> {
    for (auto& dep : plan.external_deps) {
        auto dep_base = dep.base_dir.empty() ? default_dir : dep.base_dir;
        if (auto r = build_local_dep(dep_base, dep, plan); !r) {
            return std::unexpected(r.error());
        }
    }
    return {};
}

[[nodiscard]] CFIRE_BUILDSYS_INLINE auto populate_checked_build_plan(
    frontend::CheckedFile& checked,
    BuildPlan& plan,
    const std::filesystem::path& runtime_dir,
    bool inspect_clang_ast,
    const std::vector<std::string>& extra_link_libs
) -> std::expected<void, std::string> {
    for (const auto& lib : extra_link_libs) {
        if (!lib.empty() && std::ranges::find(plan.extra_link_libs, lib) == plan.extra_link_libs.end()) {
            plan.extra_link_libs.push_back(lib);
        }
    }
    if (plan.backend_mode.empty() || plan.backend_mode == "auto") {
        plan.backend_mode = g_backend_mode;
    }
    if (g_contracts_mode != "auto" && !g_contracts_mode.empty()) {
        plan.contracts_mode = g_contracts_mode;
    } else if (plan.contracts_mode.empty() && is_dev_debug_profile()) {
        plan.contracts_mode = "enforce";
    }
    for (const auto& ef : checked.embedded_files) {
        if (std::ranges::find(plan.embedded_files, ef) == plan.embedded_files.end()) {
            plan.embedded_files.push_back(ef);
        }
    }
    plan.has_cpp_interop = plan.has_cpp_interop || checked.has_cpp_interop ||
                           !checked.cpp_qualifiers.empty() || !checked.vendor_aliases.empty() ||
                           std::any_of(checked.ast.imports.begin(), checked.ast.imports.end(),
                               [](const auto& imp) { return imp.is_cpp || imp.path.starts_with("vendor:"); });
    if (!plan.has_cpp_interop && !compiler_is_gcc_driver(resolve_cxx_compiler(plan.target_triple))) {
        if (std::ranges::find(plan.cflags, "-Werror=dangling") == plan.cflags.end()) {
            plan.cflags.push_back("-Werror=dangling");
        }
    }
    const auto& effective_extra_links = plan.extra_link_libs;

    auto install_root = derive_install_root(runtime_dir);
    bool is_wasm = is_wasm_triple(plan.target_triple);
    bool is_win_target = is_windows_target(plan.target_triple);
    std::filesystem::path entry_p = plan.entry_file.empty()
        ? std::filesystem::path(checked.ast.path)
        : std::filesystem::path(plan.entry_file);
    auto dir = entry_p.parent_path();
    if (dir.empty()) dir = ".";
    auto cache_dir = dir / ".cfire" / "cache";

    static const std::unordered_map<std::string, std::string> core_to_pc = {
        {"ext:compress/zstd", "libzstd"},
        {"core:json", "simdjson"},
        {"ext:ai", "simdjson"},
        {"ext:tako", "simdjson"},
        {"ext:webui", "simdjson"},
    };

    const bool has_explicit_pc_env =
        (std::getenv("PKG_CONFIG_LIBDIR") != nullptr && std::getenv("PKG_CONFIG_LIBDIR")[0] != '\0') ||
        (std::getenv("PKG_CONFIG_PATH") != nullptr && std::getenv("PKG_CONFIG_PATH")[0] != '\0');

    auto has_explicit_pkg_override = [&](std::string_view pkg_name) -> bool {
        for (const auto& pc : plan.pkg_config_deps) {
            if (pc == pkg_name) return true;
        }
        for (const auto& pc : plan.extra_pkg_configs) {
            if (pc == pkg_name) return true;
        }
        return false;
    };

    auto has_dep_or_link_override = [&](std::string_view token) -> bool {
        for (const auto& dep : plan.external_deps) {
            if (dep.name.find(token) != std::string::npos ||
                dep.target.find(token) != std::string::npos ||
                dep.built_archive.find(token) != std::string::npos) {
                return true;
            }
        }
        for (const auto& lf : plan.ldflags) {
            if (lf.find(token) != std::string::npos) return true;
        }
        for (const auto& lf : effective_extra_links) {
            if (lf.find(token) != std::string::npos) return true;
        }
        return false;
    };

    auto has_local_prefix_lib = [&](std::initializer_list<const char*> headers,
                                    std::initializer_list<const char*> libs) -> bool {
        auto home_dir = user_home_dir();
        if (home_dir.empty()) return false;
        std::error_code ec;
        auto loc = home_dir / ".local";
        bool hdr_ok = false;
        for (const char* h : headers) {
            if (std::filesystem::exists(loc / "include" / h, ec)) {
                hdr_ok = true;
                break;
            }
        }
        if (!hdr_ok) return false;
        for (const char* dir_name : {"lib", "lib64"}) {
            for (const char* lib_name : libs) {
                if (std::filesystem::exists(loc / dir_name / lib_name, ec)) {
                    return true;
                }
            }
        }
        return false;
    };

    auto append_unique_cflag = [&](const std::string& flag) {
        if (std::find(plan.cflags.begin(), plan.cflags.end(), flag) == plan.cflags.end()) {
            plan.cflags.push_back(flag);
        }
    };

    auto has_sqlcipher = [&]() -> bool {
        if (is_wasm || plan.is_ios) return false;
        if (has_explicit_pkg_override("sqlcipher") || has_dep_or_link_override("sqlcipher")) {
            return true;
        }
        if (has_local_prefix_lib({"sqlcipher/sqlite3.h", "sqlite3.h"},
                                 {"libsqlcipher.a", "libsqlcipher.so", "libsqlcipher.dylib",
                                  "libsqlcipher.dll.a", "sqlcipher.lib"})) {
            return true;
        }
        if (!ignore_system_libs() || has_explicit_pc_env) {
            if (ProbeCache::instance().probe_pkg_config("sqlcipher").found) return true;
        }
        if (!ignore_system_libs()) {
            std::error_code ec;
            for (const char* inc_p : {
                "/opt/homebrew/opt/sqlcipher/include/sqlcipher/sqlite3.h",
                "/usr/local/opt/sqlcipher/include/sqlcipher/sqlite3.h",
                "/opt/homebrew/include/sqlcipher/sqlite3.h",
                "/usr/local/include/sqlcipher/sqlite3.h",
                "/usr/include/sqlcipher/sqlite3.h"
            }) {
                if (std::filesystem::exists(inc_p, ec)) return true;
            }
        }
        return false;
    };

    std::unordered_set<std::string> seen_pc(plan.pkg_config_deps.begin(), plan.pkg_config_deps.end());
    auto add_pc = [&](const std::string& pc) {
        if (seen_pc.contains(pc) &&
            std::find(plan.queried_pkg_configs.begin(), plan.queried_pkg_configs.end(), pc) != plan.queried_pkg_configs.end()) {
            return;
        }
        seen_pc.insert(pc);
        (void)resolve_plan_pkg_configs(plan, runtime_dir, pc, false);
    };

    const bool force_vendor_libs = []() {
        const char* v = std::getenv("CFIRE_FORCE_VENDOR_LIBS");
        return v && std::string_view(v) == "1";
    }();
    auto request_sqlite3_dep = [&]() {
        if (has_sqlcipher()) {
            add_pc("sqlcipher");
            plan.cflags.push_back("-DSQLITE_HAS_CODEC=1");
            return;
        }
        bool overridden =
            !force_vendor_libs &&
            (has_explicit_pkg_override("sqlite3") ||
             has_dep_or_link_override("sqlite") ||
             has_local_prefix_lib({"sqlite3.h"},
                                  {"libsqlite3.a", "libsqlite3.so", "libsqlite3.dylib",
                                   "libsqlite3.dll.a", "sqlite3.lib"}));
        if (!overridden && !plan.use_vendored_sqlite3) {
            std::error_code vec;
            auto v_sqlite_dir = runtime_dir / "vendor" / "sqlite3";
            if (std::filesystem::is_regular_file(v_sqlite_dir / "sqlite3.c", vec) &&
                std::filesystem::is_regular_file(v_sqlite_dir / "sqlite3.h", vec)) {
                plan.use_vendored_sqlite3 = true;
                append_unique_cflag("-I" + v_sqlite_dir.string());
                return;
            }
        }
        add_pc("sqlite3");
    };

    auto request_simdjson_dep = [&]() {
        if (plan.use_vendored_simdjson) return;
        bool explicit_override =
            !force_vendor_libs &&
            (has_explicit_pkg_override("simdjson") ||
             has_dep_or_link_override("simdjson") ||
             has_local_prefix_lib({"simdjson.h"},
                                  {"libsimdjson.a", "libsimdjson_static.a", "libsimdjson.so",
                                   "libsimdjson.dylib", "libsimdjson.dll.a", "simdjson.lib"}));
        if (!explicit_override) {
            std::error_code vec;
            auto v_simd_dir = runtime_dir / "vendor" / "simdjson";
            if (std::filesystem::is_regular_file(v_simd_dir / "simdjson.cpp", vec) &&
                std::filesystem::is_regular_file(v_simd_dir / "simdjson.h", vec)) {
                plan.use_vendored_simdjson = true;
                append_unique_cflag("-I" + v_simd_dir.string());
                return;
            }
        }
        add_pc("simdjson");
    };

    for (const auto& [sname, tags] : checked.struct_tags) {
        bool has_j = false;
        for (const auto& t : tags) {
            if (!t.json_key.empty()) { has_j = true; break; }
        }
        if (has_j) {
            request_simdjson_dep();
            break;
        }
    }
    const bool is_apple_runtime_tgt = !is_wasm && !is_win_target &&
        (plan.is_ios || is_apple_triple(plan.target_triple)
#if defined(__APPLE__)
         || plan.target_triple.empty()
#endif
        );
    std::vector<frontend::ImportDecl> non_cpp_imports;
    {
        std::unordered_set<std::string> seen_non_cpp_paths;
        auto push_non_cpp = [&](const frontend::ImportDecl& imp) {
            if (!imp.is_foreign() && seen_non_cpp_paths.insert(imp.path).second) {
                non_cpp_imports.push_back(imp);
            }
        };
        for (const auto& imp : checked.ast.imports) push_non_cpp(imp);
        for (const auto& imp : checked.ast.file_imports) push_non_cpp(imp);
    }
    for (const auto& imp : non_cpp_imports) {
            plan.auto_linked.push_back(imp.path);
            if (auto it = core_to_pc.find(imp.path); it != core_to_pc.end()) {
                if (it->second == "simdjson") {
                    request_simdjson_dep();
                } else {
                    add_pc(it->second);
                }
            }
            if (imp.path == "ext:db/sqlite") {
                request_sqlite3_dep();
            }
            if (imp.path == "ext:tako") {
                if (const char* env_tako = std::getenv("TAKO_SDK_DIR")) {
                    std::error_code tec;
                    if (std::filesystem::is_directory(env_tako, tec)) {
                        plan.cflags.insert(plan.cflags.begin() + 2, "-I" + std::string(env_tako));
                    }
                }
            }
            if (imp.path == "ext:ai") {
                if (!is_wasm && plan.is_ios) {
                    plan.ldflags.insert(plan.ldflags.end(), {
                        "-framework", "Foundation",
                        "-framework", "NaturalLanguage",
                        "-framework", "Vision",
                        "-framework", "PDFKit",
                        "-framework", "CFNetwork",
                        "-lobjc"
                    });
                }
                if (is_apple_runtime_tgt) {
                    auto ai_swift = runtime_dir / "apple" / "cfire_apple_ai.swift";
                    std::error_code aec;
                    if (std::filesystem::is_regular_file(ai_swift, aec)) {
                        plan.ldflags.push_back("-weak_framework");
                        plan.ldflags.push_back("FoundationModels");
                    }
                }
            }
            if (imp.path == "ext:audio" || imp.path == "ext:audio/synth") {
                if (!is_wasm) {
                    if (plan.is_ios) {
                        plan.ldflags.insert(plan.ldflags.end(), {
                            "-framework", "AudioToolbox",
                            "-framework", "AVFAudio",
                            "-framework", "Foundation",
                            "-framework", "UIKit",
                            "-lobjc"
                        });
                    } else if (is_win_target) {
                        plan.ldflags.push_back("-lwinmm");
                    } else {
#if defined(__APPLE__)
                        plan.ldflags.insert(plan.ldflags.end(), {
                            "-framework", "AudioToolbox",
                            "-framework", "CoreFoundation"
                        });
#elif defined(__linux__)
                        plan.ldflags.insert(plan.ldflags.end(), {"-ldl", "-lpthread"});
#endif
                    }
                }
            }
            if (imp.path == "ext:haptics") {
                if (!is_wasm && !is_win_target && is_apple_runtime_tgt) {
                    if (plan.is_ios) {
                        plan.ldflags.insert(plan.ldflags.end(), {
                            "-framework", "CoreHaptics",
                            "-framework", "UIKit",
                            "-framework", "Foundation",
                            "-lobjc"
                        });
                    } else {
                        plan.ldflags.insert(plan.ldflags.end(), {
                            "-framework", "AppKit",
                            "-framework", "Foundation",
                            "-lobjc"
                        });
                    }
                }
            }
            if (imp.path == "ext:gfx/raster") {
                std::error_code sec;
                auto v_stb_dir = runtime_dir / "vendor" / "stb";
                if (std::filesystem::is_regular_file(v_stb_dir / "stb_cfire.cpp", sec) &&
                    std::filesystem::is_regular_file(v_stb_dir / "stb_cfire.h", sec)) {
                    plan.use_vendored_stb = true;
                    append_unique_cflag("-I" + v_stb_dir.string());
                }
            }
            if (imp.path == "ext:gfx/surface") {
                plan.is_gui = true;
                plan.uses_surface = true;
                {
                    std::error_code sec;
                    auto v_stb_dir = runtime_dir / "vendor" / "stb";
                    if (std::filesystem::is_regular_file(v_stb_dir / "stb_cfire.cpp", sec) &&
                        std::filesystem::is_regular_file(v_stb_dir / "stb_cfire.h", sec)) {
                        plan.use_vendored_stb = true;
                        append_unique_cflag("-I" + v_stb_dir.string());
                    }
                }
                if (!is_wasm && !is_win_target && is_apple_runtime_tgt) {
                    if (plan.is_ios) {
                        plan.ldflags.insert(plan.ldflags.end(), {
                            "-framework", "Metal",
                            "-framework", "MetalKit",
                            "-framework", "QuartzCore",
                            "-framework", "UIKit",
                            "-framework", "Foundation",
                            "-lobjc"
                        });
                    } else {
                        plan.ldflags.insert(plan.ldflags.end(), {
                            "-framework", "Metal",
                            "-framework", "MetalKit",
                            "-framework", "QuartzCore",
                            "-framework", "AppKit",
                            "-framework", "Foundation",
                            "-lobjc"
                        });
                    }
                } else if (is_wasm) {
                    plan.ldflags.insert(plan.ldflags.end(), {
                        "-sUSE_WEBGL2=1", "-sFULL_ES3=1"
                    });
                } else if (is_win_target) {
                    plan.ldflags.insert(plan.ldflags.end(), {
                        "-lopengl32", "-lgdi32", "-luser32"
                    });
                } else {
                    plan.ldflags.push_back("-ldl");
                }
            }
            if (imp.path == "ext:platform") {
                if (!is_wasm) {
                    if (is_win_target) {
                        plan.ldflags.push_back("-lshell32");
                    } else if (is_apple_runtime_tgt) {
                        if (plan.is_ios) {
                            plan.ldflags.insert(plan.ldflags.end(), {
                                "-framework", "UIKit",
                                "-framework", "Foundation",
                                "-lobjc"
                            });
                        } else {
                            plan.ldflags.insert(plan.ldflags.end(), {
                                "-framework", "AppKit",
                                "-framework", "Foundation",
                                "-lobjc"
                            });
                        }
                    }
                }
            }
            if (imp.path == "ext:webui") {
                plan.is_gui = true;
                plan.uses_webui = true;
                if (!is_wasm) {
                    if (plan.is_ios) {
                        plan.ldflags.insert(plan.ldflags.end(), {
                            "-framework", "UIKit",
                            "-framework", "WebKit",
                            "-framework", "Foundation",
                            "-framework", "CoreGraphics",
                            "-framework", "SafariServices",
                            "-framework", "PhotosUI",
                            "-framework", "UniformTypeIdentifiers",
                            "-framework", "UserNotifications",
                            "-lobjc"
                        });
                    } else if (is_win_target) {
                        plan.ldflags.insert(plan.ldflags.end(), {
                            "-luser32", "-lgdi32", "-lshell32", "-lole32", "-luuid", "-ldwmapi", "-ladvapi32", "-lcomdlg32", "-lshlwapi"
                        });
                    } else {
#if defined(__APPLE__)
                        plan.ldflags.insert(plan.ldflags.end(), {
                            "-framework", "Cocoa",
                            "-framework", "WebKit",
                            "-lobjc"
                        });
#elif defined(__linux__)
                        if (ProbeCache::instance().probe_pkg_config("webkit2gtk-4.1").found) {
                            add_pc("webkit2gtk-4.1");
                            add_pc("gtk+-3.0");
                            append_unique_cflag("-DCFIRE_USE_WEBKITGTK=1");
                        } else if (ProbeCache::instance().probe_pkg_config("webkit2gtk-4.0").found) {
                            add_pc("webkit2gtk-4.0");
                            add_pc("gtk+-3.0");
                            append_unique_cflag("-DCFIRE_USE_WEBKITGTK=1");
                        }
#endif
                    }
                }
            }
            if (imp.path == "ext:crypto/sodium") {
                if (!is_wasm && !plan.is_ios) {
                    bool found_sodium = ProbeCache::instance().probe_pkg_config("libsodium").found;
                    if (!found_sodium && std::getenv("HOME")) {
                        auto loc_inc = std::filesystem::path(std::getenv("HOME")) / ".local" / "include" / "sodium.h";
                        if (std::filesystem::exists(loc_inc)) found_sodium = true;
                    }
                    if (!found_sodium && std::getenv("MINGW_PREFIX")) {
                        auto mp_inc = std::filesystem::path(std::getenv("MINGW_PREFIX")) / "include" / "sodium.h";
                        if (std::filesystem::exists(mp_inc)) found_sodium = true;
                    }
                    if (!found_sodium) {
                        for (const auto& inc_dir : {"/opt/homebrew/include", "/usr/local/include", "/usr/include", "/clang64/include", "C:/msys64/clang64/include"}) {
                            if (std::filesystem::exists(std::filesystem::path(inc_dir) / "sodium.h")) {
                                found_sodium = true;
                                break;
                            }
                        }
                    }
                    if (found_sodium) {
                        add_pc("libsodium");
                        plan.cflags.push_back("-DCFIRE_HAS_LIBSODIUM=1");
                        if (is_win_target) {
                            plan.cflags.push_back("-DSODIUM_STATIC=1");
                        }
                    } else if (inspect_clang_ast) {
                        return std::unexpected(
                            "ext:crypto/sodium requires libsodium (install via 'brew install libsodium' or 'apt install libsodium-dev')");
                    }
                }
            }
            if (imp.path == "core:os") {
                if (!is_wasm) {
                    if (is_win_target) {
                        plan.ldflags.insert(plan.ldflags.end(), {
                            "-lshell32", "-lole32", "-luuid"
                        });
                    } else if (plan.is_ios) {
                        plan.ldflags.insert(plan.ldflags.end(), {
                            "-lobjc", "-framework", "Foundation", "-framework", "UIKit"
                        });
                    }
                }
            }
            if (imp.path == "core:keychain") {
                if (!is_wasm) {
                    if (is_win_target) {
                        plan.ldflags.push_back("-ladvapi32");
                    } else if (plan.is_ios) {
                        plan.ldflags.insert(plan.ldflags.end(), {
                            "-framework", "Security",
                            "-framework", "CoreFoundation",
                            "-lobjc"
                        });
                        const bool has_face_id_desc = std::any_of(
                            plan.info_plist_extras.begin(), plan.info_plist_extras.end(),
                            [](const auto& kv) { return kv.first == "NSFaceIDUsageDescription"; });
                        if (!has_face_id_desc) {
                            const std::string kc_warn =
                                "warning: core:keychain on iOS uses LocalAuthentication/Face ID; set InfoPlist = {\"NSFaceIDUsageDescription\": \"...\"} in build.cf before App Store submission";
                            if (std::find(plan.warnings.begin(), plan.warnings.end(), kc_warn) == plan.warnings.end()) {
                                plan.warnings.push_back(kc_warn);
                            }
                        }
                    } else {
#if defined(__APPLE__)
                        plan.ldflags.insert(plan.ldflags.end(), {
                            "-framework", "Security",
                            "-framework", "CoreFoundation",
                            "-lobjc"
                        });
#endif
                    }
                }
            }
            if (imp.path == "ext:net/ssh") {
                if (!is_wasm && !plan.is_ios) {
                    bool found_libssh = ProbeCache::instance().probe_pkg_config("libssh").found;
                    if (!found_libssh && std::getenv("HOME")) {
                        auto loc_inc = std::filesystem::path(std::getenv("HOME")) / ".local" / "include" / "libssh" / "libssh.h";
                        if (std::filesystem::exists(loc_inc)) found_libssh = true;
                    }
                    if (!found_libssh && std::getenv("MINGW_PREFIX")) {
                        auto mp_inc = std::filesystem::path(std::getenv("MINGW_PREFIX")) / "include" / "libssh" / "libssh.h";
                        if (std::filesystem::exists(mp_inc)) found_libssh = true;
                    }
                    if (!found_libssh) {
                        for (const auto& inc_dir : {"/opt/homebrew/include", "/usr/local/include", "/usr/include", "/clang64/include", "C:/msys64/clang64/include"}) {
                            if (std::filesystem::exists(std::filesystem::path(inc_dir) / "libssh" / "libssh.h")) {
                                found_libssh = true;
                                break;
                            }
                        }
                    }
                    if (found_libssh) {
                        add_pc("libssh");
                        plan.cflags.push_back("-DCFIRE_HAS_LIBSSH=1");
                        if (is_win_target || plan.static_link || plan.portable) {
                            if (ProbeCache::instance().probe_pkg_config("libcrypto").found) {
                                add_pc("libcrypto");
                            }
                            if (ProbeCache::instance().probe_pkg_config("zlib").found) {
                                add_pc("zlib");
                            }
                        }
                        if (is_win_target) {
                            plan.cflags.push_back("-DLIBSSH_STATIC=1");
                            plan.ldflags.insert(plan.ldflags.end(), {
                                "-liphlpapi", "-lcrypt32", "-lsecur32", "-lbcrypt",
                                "-luserenv", "-lpthread", "-luser32", "-lgdi32",
                                "-lws2_32", "-ladvapi32", "-lshell32"
                            });
                        }
                    } else if (inspect_clang_ast) {
                        const bool is_test_plan =
                            std::find(plan.cflags.begin(), plan.cflags.end(), "-DCFIRE_TEST_MODE=1") != plan.cflags.end();
                        if (!is_test_plan) {
                            return std::unexpected(
                                "ext:net/ssh requires libssh (install via 'brew install libssh', 'apt install libssh-dev', or 'pacman -S mingw-w64-clang-x86_64-libssh')");
                        }
                    }
                }
            }
            continue;
    }
    for (const auto& imp : checked.ast.imports) {
        if (!imp.is_foreign()) continue;
        if (inspect_clang_ast && !plan.cpp_headers.contains(imp.path)) {
            std::vector<std::string> hdr_cflags = plan.cflags;
            if (!dir.empty()) {
                std::string dir_inc = "-I" + dir.string();
                if (std::find(hdr_cflags.begin(), hdr_cflags.end(), dir_inc) == hdr_cflags.end()) {
                    hdr_cflags.push_back(std::move(dir_inc));
                }
            }
            if (!imp.source_path.empty()) {
                auto src_dir = std::filesystem::path(imp.source_path).parent_path();
                if (!src_dir.empty()) {
                    std::string s_inc = "-I" + src_dir.string();
                    if (std::find(hdr_cflags.begin(), hdr_cflags.end(), s_inc) == hdr_cflags.end()) {
                        hdr_cflags.push_back(std::move(s_inc));
                    }
                }
            }
            auto idx = bridge::inspect_header(
                imp.path, hdr_cflags, cache_dir,
                imp.is_c ? resolve_c_compiler(plan.target_triple) : resolve_cxx_compiler(plan.target_triple),
                imp.is_c);
            if (!idx) return std::unexpected(idx.error());
            for (const auto& [sym_name, sym] : idx->symbols) {
                if (sym.kind == "FunctionDecl") {
                    std::string qual = imp.alias.empty() ? (imp.is_c ? "c" : "cpp") : imp.alias;
                    checked.cpp_fn_params[sym_name] = sym.param_types;
                    checked.cpp_fn_params[qual + "." + sym_name] = sym.param_types;
                    if (!sym.return_type.empty()) {
                        checked.cpp_fn_returns[sym_name] = sym.return_type;
                        checked.cpp_fn_returns[qual + "." + sym_name] = sym.return_type;
                    }
                }
            }
            plan.cpp_headers[imp.path] = std::move(*idx);
        }
    }

    if (inspect_clang_ast && !is_wasm && !plan.use_vendored_simdjson && seen_pc.contains("simdjson")) {
        bool has_local_simdjson = false;
        if (auto home = user_home_dir(); !home.empty()) {
            auto loc = home / ".local";
            std::error_code ec;
            if (std::filesystem::exists(loc / "include" / "simdjson.h", ec)) {
                has_local_simdjson = true;
            }
        }
        if (!has_local_simdjson) {
            auto sj_probe = ProbeCache::instance().probe_pkg_config("simdjson");
            auto sj_ver = trim_whitespace(sj_probe.modversion);
            if (sj_probe.found && !sj_ver.empty() && (sj_ver.starts_with("1.") || sj_ver.starts_with("2.") || sj_ver.starts_with("3."))) {
                auto cc_probe = ProbeCache::instance().probe_compiler(resolve_cxx_compiler(plan.target_triple));
                int cl_maj = cc_probe.major_version;
                if (cl_maj >= 19) {
                    return std::unexpected(std::format(
                        "system simdjson {} is incompatible with Clang {} (requires simdjson >= 4.0; install simdjson >= 4.0 to ~/.local or upgrade libsimdjson-dev)",
                        sj_ver, cl_maj));
                }
            }
        }
    }
    return {};
}

[[nodiscard]] inline auto write_file_if_changed(
    const std::filesystem::path& path,
    std::string_view content
) -> std::expected<bool, std::string> {
    std::error_code ec;
    if (std::filesystem::is_regular_file(path, ec) && !ec) {
        auto sz = std::filesystem::file_size(path, ec);
        if (!ec && sz == content.size()) {
            std::ifstream in(path, std::ios::binary);
            if (in) {
                std::string existing(static_cast<std::size_t>(sz), '\0');
                if (sz == 0 || in.read(existing.data(), static_cast<std::streamsize>(sz))) {
                    if (existing == content) {
                        return false;
                    }
                }
            }
        }
    }
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) {
            return std::unexpected("failed to create directory for " + path.string() + ": " + ec.message());
        }
    }
    static std::atomic<uint64_t> seq{0};
    uint64_t id = seq.fetch_add(1, std::memory_order_relaxed);
    auto tmp = std::filesystem::path(path.string() + std::format(".tmp.{}", id));
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            return std::unexpected("failed to open temp file for writing: " + tmp.string());
        }
        if (!content.empty()) {
            out.write(content.data(), static_cast<std::streamsize>(content.size()));
        }
        out.flush();
        if (!out.good()) {
            std::filesystem::remove(tmp, ec);
            return std::unexpected("failed to write temp file: " + tmp.string());
        }
    }
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        std::filesystem::remove(path, ec);
        ec.clear();
        std::filesystem::rename(tmp, path, ec);
        if (ec) {
            std::filesystem::remove(tmp, ec);
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            if (!out) {
                return std::unexpected("failed to open generated file for writing: " + path.string());
            }
            if (!content.empty()) {
                out.write(content.data(), static_cast<std::streamsize>(content.size()));
            }
            out.flush();
            if (!out.good()) {
                return std::unexpected("failed to write generated file: " + path.string());
            }
        }
    }
    return true;
}

[[nodiscard]] inline auto prepare_checked_build(
    const std::filesystem::path& cf_file,
    const std::filesystem::path& runtime_dir,
    bool inspect_clang_ast,
    bool test_mode,
    const std::string& target_triple,
    const std::string& sysroot,
    const std::string& web_profile,
    const std::string& subsystem,
    bool sanitize,
    const std::vector<std::string>& extra_link_libs = {},
    const std::vector<std::string>& extra_pkg_configs = {},
    const std::vector<std::string>& extra_includes = {},
    const std::vector<std::string>& extra_defines = {}
) -> std::expected<std::pair<frontend::CheckedFile, BuildPlan>, std::string> {
    auto dir = cf_file.parent_path();
    if (dir.empty()) dir = ".";
    auto plan_res = init_build_plan_flags(
        cf_file, runtime_dir, test_mode, target_triple, sysroot, web_profile, subsystem, sanitize, extra_pkg_configs, extra_defines);
    if (!plan_res) return std::unexpected(plan_res.error());
    BuildPlan plan = std::move(*plan_res);
    for (const auto& lib : extra_link_libs) {
        if (!lib.empty() && std::ranges::find(plan.extra_link_libs, lib) == plan.extra_link_libs.end()) {
            plan.extra_link_libs.push_back(lib);
        }
    }
    for (const auto& inc : extra_includes) {
        if (inc.empty()) continue;
        if (std::find(plan.extra_includes.begin(), plan.extra_includes.end(), inc) == plan.extra_includes.end()) {
            plan.extra_includes.push_back(inc);
        }
        std::string iflag = "-I" + inc;
        if (std::find(plan.cflags.begin(), plan.cflags.end(), iflag) == plan.cflags.end()) {
            plan.cflags.push_back(std::move(iflag));
        }
    }

    if (auto bcf_res = discover_and_apply_build_cf(plan, cf_file, dir, test_mode); !bcf_res) {
        return std::unexpected(bcf_res.error());
    }

    // 2. Read and parse root .cf source
    auto raw = read_file_text(cf_file);
    if (!raw) return std::unexpected(raw.error());
    auto ast = frontend::parse_source(cf_file.string(), *raw);
    if (!ast) return std::unexpected(ast.error());
    if (test_mode) {
        frontend::append_doctests(cf_file.string(), *raw, *ast);
    }

    // 3. Resolve local `.cf` package imports (`import "./..."` and same-directory package siblings) recursively
    if (auto r = resolve_local_cf_imports(dir, *ast, plan, runtime_dir, test_mode); !r) {
        return std::unexpected(r.error());
    }

    // 4. Build all external dependencies (anchored to each dependency's declaring build.cf directory)
    if (auto r = build_external_deps_for_plan(dir, plan); !r) {
        return std::unexpected(r.error());
    }

    // Resolve build.cf + subpackage + --pkg-config / --define settings BEFORE Sema & header inspection
    if (auto pcr = resolve_plan_pkg_configs(plan, runtime_dir, "", true); !pcr) {
        return std::unexpected(pcr.error());
    }
    if (auto dr = resolve_plan_defines(plan); !dr) {
        return std::unexpected(dr.error());
    }

    // Inspect C++ headers before Sema so Sema knows declared C/C++ symbols
    auto cache_dir = dir / ".cfire" / "cache";
    std::unordered_map<std::string, std::vector<std::string>> pre_cpp_fn_params;
    std::unordered_map<std::string, std::string> pre_cpp_fn_returns;
    if (inspect_clang_ast) {
        for (const auto& imp : ast->imports) {
            if (imp.is_foreign()) {
                std::vector<std::string> hdr_cflags = plan.cflags;
                if (!dir.empty()) {
                    std::string dir_inc = "-I" + dir.string();
                    if (std::find(hdr_cflags.begin(), hdr_cflags.end(), dir_inc) == hdr_cflags.end()) {
                        hdr_cflags.push_back(std::move(dir_inc));
                    }
                }
                if (auto src_dir = std::filesystem::path(imp.source_path).parent_path(); !src_dir.empty()) {
                    std::string s_inc = "-I" + src_dir.string();
                    if (std::find(hdr_cflags.begin(), hdr_cflags.end(), s_inc) == hdr_cflags.end()) {
                        hdr_cflags.push_back(s_inc);
                    }
                    if (imp.is_c && std::find(plan.cflags.begin(), plan.cflags.end(), s_inc) == plan.cflags.end()) {
                        plan.cflags.push_back(std::move(s_inc));
                    }
                }
                auto idx = bridge::inspect_header(
                    imp.path, hdr_cflags, cache_dir,
                    imp.is_c ? resolve_c_compiler(plan.target_triple) : resolve_cxx_compiler(plan.target_triple),
                    imp.is_c);
                if (idx) {
                    std::string qual = imp.alias.empty() ? (imp.is_c ? "c" : "cpp") : imp.alias;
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
                    plan.cpp_headers[imp.path] = std::move(*idx);
                }
            }
        }
    }

    // 3. Semantic Analysis
    auto checked = frontend::analyze(std::move(*ast), std::move(pre_cpp_fn_params), std::move(pre_cpp_fn_returns));
    if (!checked) return std::unexpected(checked.error());
    plan.warnings = checked->warnings;

    if (auto r = populate_checked_build_plan(*checked, plan, runtime_dir, inspect_clang_ast, extra_link_libs); !r) {
        return std::unexpected(r.error());
    }

    return std::make_pair(std::move(*checked), std::move(plan));
}

[[nodiscard]] inline auto analyze_and_emit_impl(
    const std::filesystem::path& cf_file,
    const std::filesystem::path& runtime_dir,
    bool inspect_clang_ast,
    bool test_mode,
    const std::string& target_triple,
    const std::string& sysroot,
    const std::string& web_profile,
    const std::string& subsystem,
    bool sanitize,
    frontend::ShardedEmission* sharded_out = nullptr,
    const std::vector<std::string>& extra_link_libs = {},
    const std::vector<std::string>& extra_pkg_configs = {},
    const std::vector<std::string>& extra_includes = {},
    const std::vector<std::string>& extra_defines = {},
    bool allow_c11 = false,
    bool allow_llvm_auto = false
) -> std::expected<std::pair<std::string, BuildPlan>, std::string> {
    auto prep = prepare_checked_build(
        cf_file, runtime_dir, inspect_clang_ast, test_mode,
        target_triple, sysroot, web_profile, subsystem, sanitize,
        extra_link_libs, extra_pkg_configs, extra_includes, extra_defines
    );
    if (!prep) return std::unexpected(prep.error());
    auto& [checked, plan] = *prep;

    // 4. Typed HIR Lowering + Verification + Lowered MIR (3A/3B) + C++23 Code Generation
    const std::string eff_contracts = !plan.contracts_mode.empty()
        ? plan.contracts_mode
        : ((test_mode || is_dev_debug_profile()) ? "enforce" : "off");
    auto ir_prog = cfire::ir::lower_to_ir(
        checked, test_mode, eff_contracts,
        test_mode && !cfire::build::g_no_contract_fuzz);
    if (auto verrs = cfire::ir::verify_ir(ir_prog); !verrs.empty()) {
        std::string msg = "IR verifier failure:";
        for (const auto& d : verrs) {
            msg += std::format("\n{}:{}: {}: {}", d.file, d.line, d.code, d.message);
        }
        return std::unexpected(std::move(msg));
    }
    auto mir_prog = cfire::ir::lower_mir_3a(ir_prog);
    if (auto m3a_errs = cfire::ir::verify_mir_3a(mir_prog); !m3a_errs.empty()) {
        std::string msg = "MIR Stage 3A verifier failure:";
        for (const auto& d : m3a_errs) {
            msg += std::format("\n{}:{}: {}: {}", d.file, d.line, d.code, d.message);
        }
        return std::unexpected(std::move(msg));
    }
    cfire::ir::lower_mir_3b(mir_prog, ir_prog);
    if (auto m3b_errs = cfire::ir::verify_mir_3b(mir_prog); !m3b_errs.empty()) {
        std::string msg = "MIR Stage 3B verifier failure:";
        for (const auto& d : m3b_errs) {
            msg += std::format("\n{}:{}: {}: {}", d.file, d.line, d.code, d.message);
        }
        return std::unexpected(std::move(msg));
    }
    cfire::ir::lower_mir_3c(mir_prog, ir_prog, cfire::ir::mir_target_abi_from_triple(plan.target_triple));
    if (auto m3c_errs = cfire::ir::verify_mir_3c(mir_prog); !m3c_errs.empty()) {
        std::string msg = "MIR Stage 3C verifier failure:";
        for (const auto& d : m3c_errs) {
            msg += std::format("\n{}:{}: {}: {}", d.file, d.line, d.code, d.message);
        }
        return std::unexpected(std::move(msg));
    }
    ir_prog.mir = std::make_shared<cfire::ir::MirProgram>(std::move(mir_prog));

    std::string cpp_code;
    const bool allow_c11_routing = (sharded_out != nullptr) || allow_c11;
    const bool explain_backend = g_explain_backend || g_verbose_mode;
    const bool is_wasm_standalone_mode = is_wasm_standalone_triple(plan.target_triple);
    auto make_shard_digest = [](std::string_view tag, const frontend::ShardedEmission& se) -> std::string {
        std::string out = std::format("; sharded-{}\n", tag);
        for (const auto& u : se.units) {
            out += u.id;
            out.push_back(':');
            out += sha256_hex(u.cpp);
            out.push_back('\n');
        }
        return out;
    };
    auto emit_selected_c11 = [&]() -> std::expected<void, std::string> {
        if (sharded_out != nullptr && !g_no_shard && !is_wasm_standalone_mode &&
            !target_triple.starts_with("wasm") && !plan.uses_objc && !(plan.is_ios && plan.is_gui) &&
            !plan.has_impl_define) {
            auto sc11 = cfire::codegen::emit_sharded_c11(ir_prog, *ir_prog.mir, plan);
            if (!sc11) return std::unexpected(sc11.error());
            if (sc11->units.size() >= 2) {
                *sharded_out = std::move(*sc11);
                cpp_code = make_shard_digest("c11", *sharded_out);
                plan.resolved_backend = "c";
                plan.uses_async = false;
                return {};
            }
            if (sc11->units.size() == 1) {
                cpp_code = std::move(sc11->units[0].cpp);
                plan.resolved_backend = "c";
                plan.uses_async = false;
                return {};
            }
        }
        auto c11 = cfire::codegen::emit_c11(ir_prog, *ir_prog.mir, plan);
        if (!c11) return std::unexpected(c11.error());
        cpp_code = std::move(*c11);
        plan.resolved_backend = "c";
        plan.uses_async = false;
        return {};
    };
    auto emit_selected_llvm = [&]() -> std::expected<void, std::string> {
        if (sharded_out != nullptr && !g_no_shard && !is_wasm_standalone_mode &&
            !target_triple.starts_with("wasm") && !plan.uses_objc && !(plan.is_ios && plan.is_gui) &&
            !plan.has_impl_define) {
            auto sll = cfire::codegen::emit_sharded_llvm_ir(ir_prog, *ir_prog.mir, plan);
            if (!sll) return std::unexpected(sll.error());
            if (sll->units.size() >= 2) {
                *sharded_out = std::move(*sll);
                cpp_code = make_shard_digest("llvm", *sharded_out);
                plan.resolved_backend = "llvm";
                plan.uses_async = false;
                return {};
            }
            if (sll->units.size() == 1) {
                cpp_code = std::move(sll->units[0].cpp);
                plan.resolved_backend = "llvm";
                plan.uses_async = false;
                return {};
            }
        }
        auto ll = cfire::codegen::emit_llvm_ir(ir_prog, *ir_prog.mir, plan);
        if (!ll) return std::unexpected(ll.error());
        cpp_code = std::move(*ll);
        plan.resolved_backend = "llvm";
        plan.uses_async = false;
        return {};
    };
    if (allow_c11_routing && plan.backend_mode == "c") {
        auto elig = cfire::codegen::check_c11_eligibility(ir_prog, *ir_prog.mir, plan, /*collect_all=*/g_explain_backend);
        if (!elig.eligible) {
            std::string err = std::format("error: '--backend=c' cannot compile '{}': {}", cf_file.string(), elig.reason);
            if (g_explain_backend && elig.reasons.size() > 1) {
                err = std::format("error: '--backend=c' cannot compile '{}' ({} reasons):", cf_file.string(), elig.reasons.size());
                for (const auto& r : elig.reasons) err += std::format("\n  - {}", r);
            }
            return std::unexpected(std::move(err));
        }
        if (auto er = emit_selected_c11(); !er) return std::unexpected(er.error());
        if (explain_backend) {
            std::println(stderr, "[cfire] backend: c (Flat-C11 PureBackend) for {}", cf_file.string());
        }
    } else if (allow_c11_routing && (plan.backend_mode == "llvm" || (plan.backend_mode == "auto" && is_wasm_standalone_mode))) {
        auto elig = cfire::codegen::check_llvm_eligibility(ir_prog, *ir_prog.mir, plan, /*collect_all=*/g_explain_backend);
        if (!elig.eligible) {
            std::string err = std::format("error: '--backend=llvm' cannot compile '{}': {}", cf_file.string(), elig.reason);
            if (g_explain_backend && elig.reasons.size() > 1) {
                err = std::format("error: '--backend=llvm' cannot compile '{}' ({} reasons):", cf_file.string(), elig.reasons.size());
                for (const auto& r : elig.reasons) err += std::format("\n  - {}", r);
            }
            return std::unexpected(std::move(err));
        }
        if (auto er = emit_selected_llvm(); !er) return std::unexpected(er.error());
        if (explain_backend) {
            std::println(stderr, "[cfire] backend: llvm (Direct LLVM IR PureBackend) for {}", cf_file.string());
        }
    } else if (allow_c11_routing && plan.backend_mode == "auto") {
        bool picked_llvm = false;
        std::string llvm_skip_reason;
        if (allow_llvm_auto && !sanitize) {
            auto ll_elig = cfire::codegen::check_llvm_eligibility(ir_prog, *ir_prog.mir, plan, /*collect_all=*/g_explain_backend);
            if (ll_elig.eligible) {
                if (auto er = emit_selected_llvm(); !er) return std::unexpected(er.error());
                picked_llvm = true;
                if (explain_backend) {
                    std::println(stderr, "[cfire] backend: llvm (Direct LLVM IR PureBackend) for {}", cf_file.string());
                }
            } else {
                llvm_skip_reason = ll_elig.reason;
            }
        }
        if (!picked_llvm) {
            auto elig = cfire::codegen::check_c11_eligibility(ir_prog, *ir_prog.mir, plan, /*collect_all=*/g_explain_backend);
            if (elig.eligible) {
                if (auto er = emit_selected_c11(); !er) return std::unexpected(er.error());
                if (explain_backend) {
                    if (sanitize) {
                        std::println(stderr, "[cfire] backend: c (Flat-C11 PureBackend; sanitizers active) for {}", cf_file.string());
                    } else if (!llvm_skip_reason.empty()) {
                        std::println(stderr, "[cfire] backend: c (Flat-C11 PureBackend; LLVM skipped: {}) for {}", llvm_skip_reason, cf_file.string());
                    } else {
                        std::println(stderr, "[cfire] backend: c (Flat-C11 PureBackend) for {}", cf_file.string());
                    }
                }
            } else {
                plan.resolved_backend = "cpp";
                if (explain_backend) {
                    if (g_explain_backend && elig.reasons.size() > 1) {
                        std::println(stderr, "[cfire] backend: cpp (fallback from Flat-C11; {} reasons) for {}",
                                     elig.reasons.size(), cf_file.string());
                        for (const auto& r : elig.reasons) {
                            std::println(stderr, "  - {}", r);
                        }
                    } else {
                        std::println(stderr, "[cfire] backend: cpp (fallback from Flat-C11: {}) for {}",
                                     elig.reason, cf_file.string());
                    }
                }
            }
        }
    } else {
        plan.resolved_backend = "cpp";
        if (explain_backend) {
            if (!allow_c11_routing) {
                std::println(stderr, "[cfire] backend: cpp (command requires C++ emitter) for {}", cf_file.string());
            } else {
                std::println(stderr, "[cfire] backend: cpp (explicit --backend=cpp) for {}", cf_file.string());
            }
        }
    }

    if (plan.resolved_backend != "c" && plan.resolved_backend != "llvm") {
        cpp_code = frontend::emit_cpp(ir_prog);
        plan.uses_async = cpp_code.contains("detail/cfire_async.hpp") || cpp_code.contains("cfire::async::");
        if (sharded_out != nullptr && !g_no_shard) {
            *sharded_out = frontend::emit_sharded_cpp(ir_prog);
            if (!plan.uses_async) {
                for (const auto& u : sharded_out->units) {
                    if (u.cpp.contains("detail/cfire_async.hpp") || u.cpp.contains("cfire::async::")) {
                        plan.uses_async = true;
                        break;
                    }
                }
            }
        }
    }
    {
        std::vector<std::string> req_archives;
        auto add_req = [&](std::string_view ar_id) {
            std::string k(ar_id);
            if (std::find(req_archives.begin(), req_archives.end(), k) == req_archives.end()) {
                req_archives.push_back(std::move(k));
            }
        };
        auto emitted_contains = [&](std::string_view needle) -> bool {
            if (cpp_code.contains(needle)) return true;
            if (sharded_out != nullptr) {
                for (const auto& u : sharded_out->units) {
                    if (u.cpp.contains(needle)) return true;
                }
            }
            return false;
        };
        if (plan.resolved_backend == "llvm") {
            if (!is_wasm_standalone_triple(plan.target_triple)) {
                add_req("rt_core");
            }
            if (emitted_contains("@cfire_async_")) {
                plan.uses_async = true;
            }
            if (emitted_contains("@cfire_sync_") || emitted_contains("@cfire_mutex_") ||
                emitted_contains("@cfire_chan_") || emitted_contains("@cfire_wg_") ||
                emitted_contains("@cfire_ctx_") || emitted_contains("@cfire_atomic_") ||
                emitted_contains("@cfire_ll_ctx_")) {
                add_req("sync");
            }
            if (emitted_contains("@cfire_col_") || emitted_contains("@cfire_ll_col_")) {
                add_req("collections");
            }
            if (emitted_contains("@cfire_json_") || emitted_contains("@cfire_ll_json_")) {
                add_req("json");
            }
            if (emitted_contains("@cfire_sqlite_") || emitted_contains("@cfire_ll_sqlite_")) {
                add_req("sqlite");
            }
        } else if (plan.resolved_backend == "c") {
            add_req("rt_core");
            if (emitted_contains("abi/cfire_async_abi.h")) {
                plan.uses_async = true;
            }
            if (emitted_contains("abi/cfire_sync_abi.h")) {
                add_req("sync");
            }
            if (emitted_contains("abi/cfire_collections_abi.h")) {
                add_req("collections");
            }
            if (emitted_contains("abi/cfire_net_http_abi.h")) {
                add_req("net_http");
                add_req("collections");
            }
            if (emitted_contains("abi/cfire_webui_abi.h")) {
                add_req("webui");
                add_req("json");
            }
            if (emitted_contains("abi/cfire_ai_abi.h")) {
                add_req("ai");
                add_req("json");
                add_req("net_ipc");
                add_req("crypto");
            }
        }
        for (const auto& ar : plan.runtime_archives) add_req(ar);
        if (plan.uses_async) add_req("async");
        const bool has_external_tako =
            std::any_of(plan.cflags.begin(), plan.cflags.end(), [](const std::string& f) {
                return f == "-DCFIRE_HAS_LIBTAKO" || f.starts_with("-DCFIRE_HAS_LIBTAKO=");
            }) ||
            std::any_of(plan.external_deps.begin(), plan.external_deps.end(), [](const auto& dep) {
                return dep.name.contains("libtako") || dep.target.contains("libtako") || dep.built_archive.contains("libtako");
            }) ||
            std::any_of(plan.ldflags.begin(), plan.ldflags.end(), [](const std::string& f) {
                return f.contains("libtako");
            }) ||
            std::any_of(plan.extra_link_libs.begin(), plan.extra_link_libs.end(), [](const std::string& f) {
                return f.contains("libtako");
            });
        for (const auto& imp : plan.auto_linked) {
            if (imp == "ext:haptics") add_req("haptics");
            else if (imp == "ext:compress/zstd" || imp == "core:compress/zstd" || imp == "core:compress") add_req("compress");
            else if (imp == "core:crypto" || imp.starts_with("core:crypto/")) add_req("crypto");
            else if (imp == "ext:crypto/sodium") add_req("sodium");
            else if (imp == "core:fs") add_req("fs");
            else if (imp == "ext:platform") add_req("platform");
            else if (imp == "core:time") add_req("time");
            else if (imp == "core:sync" || imp.starts_with("core:sync/")) add_req("sync");
            else if (imp == "core:os") add_req("os");
            else if (imp == "core:keychain") add_req("keychain");
            else if (imp == "core:json" || imp == "core:encoding/json") add_req("json");
            else if (imp == "ext:db/sqlite") add_req("sqlite");
            else if (imp == "ext:net/ssh") add_req("ssh");
            else if (imp == "ext:audio" || imp == "ext:audio/synth") add_req("audio");
            else if (imp == "core:net/url") add_req("net_url");
            else if (imp == "core:net/tcp") add_req("net_tcp");
            else if (imp == "core:net/tls") add_req("net_tls");
            else if (imp == "core:net/ipc") add_req("net_ipc");
            else if (imp == "core:net/http" || imp == "core:net/websocket") add_req("net_http");
            else if (imp == "core:net") {
                add_req("net_http");
                add_req("net_ipc");
                add_req("net_tls");
                add_req("net_tcp");
                add_req("net_url");
            }
            else if (imp == "core:log") {
                add_req("time");
                add_req("sync");
            } else if (imp == "core:encoding" || imp.starts_with("core:encoding/")) {
                if (imp != "core:encoding/json") add_req("fs");
            } else if (imp == "ext:gfx/raster") {
                add_req("gfx_raster");
            } else if (imp == "ext:gfx/surface") {
                add_req("gfx_surface");
                add_req("sync");
            } else if (imp == "ext:webui") {
                add_req("webui");
                add_req("json");
            } else if (imp == "ext:ai" || imp.starts_with("ext:ai/")) {
                add_req("ai");
                add_req("json");
                add_req("net_ipc");
                add_req("crypto");
            } else if (imp == "ext:tako") {
                add_req("json");
                if (!has_external_tako) add_req("tako_local");
            }
        }
        if (plan.resolved_backend == "c" && plan.use_vendored_simdjson) {
            add_req("json");
        }
        if (plan.resolved_backend != "c" && plan.resolved_backend != "llvm" && sharded_out) {
            for (const auto& u : sharded_out->units) {
                if (u.cpp.contains("detail/cfire_async.hpp")) add_req("async");
                if (u.cpp.contains("core/crypto.hpp")) add_req("crypto");
                if (u.cpp.contains("core/fs.hpp") || u.cpp.contains("core/encoding.hpp")) add_req("fs");
                if (u.cpp.contains("core/time.hpp")) add_req("time");
                if (u.cpp.contains("core/sync.hpp")) add_req("sync");
                if (u.cpp.contains("core/os.hpp")) add_req("os");
                if (u.cpp.contains("core/sqlite.hpp")) add_req("sqlite");
                if (u.cpp.contains("core/net/url.hpp")) add_req("net_url");
                if (u.cpp.contains("core/net/tcp.hpp") || u.cpp.contains("core/net/poller.hpp")) add_req("net_tcp");
                if (u.cpp.contains("core/net/tls.hpp")) add_req("net_tls");
                if (u.cpp.contains("core/net/ipc.hpp")) add_req("net_ipc");
                if (u.cpp.contains("core/net/http.hpp") || u.cpp.contains("core/net/websocket.hpp")) add_req("net_http");
                if (u.cpp.contains("core/net.hpp")) {
                    add_req("net_http");
                    add_req("net_ipc");
                    add_req("net_tls");
                    add_req("net_tcp");
                    add_req("net_url");
                }
                if (u.cpp.contains("core/webui.hpp")) {
                    add_req("webui");
                }
                if (u.cpp.contains("core/ai.hpp")) {
                    add_req("ai");
                    add_req("net_ipc");
                    add_req("crypto");
                }
                if ((u.cpp.contains("tako.hpp") || u.cpp.contains("core/tako.hpp")) && !has_external_tako) {
                    add_req("tako_local");
                }
            }
        }
        plan.runtime_archives = resolve_runtime_archive_order(req_archives, plan);
        for (const auto& ar_id : plan.runtime_archives) {
            if (ar_id == "gfx_raster" || ar_id == "gfx_surface") {
                std::error_code sec;
                auto v_stb_dir = runtime_dir / "vendor" / "stb";
                if (!plan.use_vendored_stb &&
                    std::filesystem::is_regular_file(v_stb_dir / "stb_cfire.cpp", sec) &&
                    std::filesystem::is_regular_file(v_stb_dir / "stb_cfire.h", sec)) {
                    plan.use_vendored_stb = true;
                    std::string inc_flag = "-I" + v_stb_dir.string();
                    if (std::find(plan.cflags.begin(), plan.cflags.end(), inc_flag) == plan.cflags.end()) {
                        plan.cflags.push_back(std::move(inc_flag));
                    }
                }
            }
        }
    }
    if (plan.resolved_backend != "c" && plan.resolved_backend != "llvm" && (!plan.version.empty() || !plan.build_number.empty())) {
        auto esc_cpp = [](std::string_view sv) {
            std::string out;
            out.reserve(sv.size() + 4);
            for (char c : sv) {
                if (c == '\\' || c == '"') out.push_back('\\');
                else if (c == '\n') { out += "\\n"; continue; }
                else if (c == '\r') { out += "\\r"; continue; }
                out.push_back(c);
            }
            return out;
        };
        std::string meta_init = std::format(
            "\nnamespace {{ struct _CfireAppMetaInit {{ _CfireAppMetaInit() {{ cfire::detail::set_app_metadata(\"{}\", \"{}\"); }} }} _cfire_app_meta_init; }}\n",
            esc_cpp(plan.version), esc_cpp(plan.build_number));
        cpp_code += meta_init;
        if (sharded_out != nullptr && !sharded_out->units.empty()) {
            sharded_out->units.back().cpp += meta_init;
        }
    }

    return std::make_pair(std::move(cpp_code), std::move(plan));
}

[[nodiscard]] CFIRE_BUILDSYS_INLINE auto analyze_and_emit_ir(
    const std::filesystem::path& cf_file,
    const std::filesystem::path& runtime_dir,
    bool inspect_clang_ast,
    bool test_mode,
    const std::string& target_triple,
    const std::string& sysroot,
    const std::string& web_profile,
    const std::string& subsystem,
    bool sanitize,
    const std::vector<std::string>& extra_link_libs,
    const std::vector<std::string>& extra_pkg_configs,
    const std::vector<std::string>& extra_includes,
    const std::vector<std::string>& extra_defines,
    std::string_view ir_stage
) -> std::expected<std::pair<std::string, BuildPlan>, std::string> {
    auto prep = prepare_checked_build(
        cf_file, runtime_dir, inspect_clang_ast, test_mode,
        target_triple, sysroot, web_profile, subsystem, sanitize,
        extra_link_libs, extra_pkg_configs, extra_includes, extra_defines
    );
    if (!prep) return std::unexpected(prep.error());
    auto& [checked, plan] = *prep;

    const std::string eff_contracts = !plan.contracts_mode.empty()
        ? plan.contracts_mode
        : ((test_mode || is_dev_debug_profile()) ? "enforce" : "off");
    auto ir_prog = cfire::ir::lower_to_ir(
        checked, test_mode, eff_contracts,
        test_mode && !cfire::build::g_no_contract_fuzz);
    auto format_diags = [&](const std::vector<cfire::diag::StructuredDiagnostic>& diags) {
        std::string err_msg;
        for (const auto& d : diags) {
            if (!err_msg.empty()) err_msg += "\n";
            err_msg += std::format("{}:{}:{}: error: {} ({})",
                d.file.empty() ? cf_file.string() : d.file,
                d.line, d.col, d.message, d.code);
        }
        return err_msg;
    };
    if (auto ir_diags = cfire::ir::verify_ir(ir_prog); !ir_diags.empty()) {
        return std::unexpected(format_diags(ir_diags));
    }
    if (ir_stage == "3a") {
        auto mir3a = cfire::ir::lower_mir_3a(ir_prog);
        if (auto m3a_diags = cfire::ir::verify_mir_3a(mir3a); !m3a_diags.empty()) {
            return std::unexpected(format_diags(m3a_diags));
        }
        return std::make_pair(cfire::ir::dump_mir(mir3a), std::move(plan));
    }
    if (ir_stage == "3b") {
        auto mir = cfire::ir::lower_mir_3a(ir_prog);
        if (auto m3a_diags = cfire::ir::verify_mir_3a(mir); !m3a_diags.empty()) {
            return std::unexpected(format_diags(m3a_diags));
        }
        cfire::ir::lower_mir_3b(mir, ir_prog);
        if (auto m3b_diags = cfire::ir::verify_mir_3b(mir); !m3b_diags.empty()) {
            return std::unexpected(format_diags(m3b_diags));
        }
        if (ir_stage == "llvm") {
            auto elig = cfire::codegen::check_llvm_eligibility(ir_prog, mir, plan, true);
            if (!elig.eligible) {
                std::string msg = std::format("error: '--stage=llvm' cannot emit '{}': {}", cf_file.string(), elig.reason);
                if (elig.reasons.size() > 1) {
                    msg = std::format("error: '--stage=llvm' cannot emit '{}' ({} reasons):", cf_file.string(), elig.reasons.size());
                    for (const auto& r : elig.reasons) msg += std::format("\n  - {}", r);
                }
                return std::unexpected(std::move(msg));
            }
            auto ll = cfire::codegen::emit_llvm_ir(ir_prog, mir, plan);
            if (!ll) return std::unexpected(ll.error());
            return std::make_pair(std::move(*ll), std::move(plan));
        }
        return std::make_pair(cfire::ir::dump_mir(mir), std::move(plan));
    }
    if (ir_stage == "3c" || ir_stage == "mono" || ir_stage == "mir" || ir_stage == "llvm" || ir_stage == "c") {
        auto mir = cfire::ir::lower_mir_3a(ir_prog);
        if (auto m3a_diags = cfire::ir::verify_mir_3a(mir); !m3a_diags.empty()) {
            return std::unexpected(format_diags(m3a_diags));
        }
        cfire::ir::lower_mir_3b(mir, ir_prog);
        if (auto m3b_diags = cfire::ir::verify_mir_3b(mir); !m3b_diags.empty()) {
            return std::unexpected(format_diags(m3b_diags));
        }
        cfire::ir::lower_mir_3c(mir, ir_prog, cfire::ir::mir_target_abi_from_triple(plan.target_triple));
        if (auto m3c_diags = cfire::ir::verify_mir_3c(mir); !m3c_diags.empty()) {
            return std::unexpected(format_diags(m3c_diags));
        }
        if (ir_stage == "c") {
            auto elig = cfire::codegen::check_c11_eligibility(ir_prog, mir, plan, true);
            if (!elig.eligible) {
                std::string msg = std::format("error: '--stage=c' cannot emit '{}': {}", cf_file.string(), elig.reason);
                if (elig.reasons.size() > 1) {
                    msg = std::format("error: '--stage=c' cannot emit '{}' ({} reasons):", cf_file.string(), elig.reasons.size());
                    for (const auto& r : elig.reasons) msg += std::format("\n  - {}", r);
                }
                return std::unexpected(std::move(msg));
            }
            auto c_code = cfire::codegen::emit_c11(ir_prog, mir, plan);
            if (!c_code) return std::unexpected(c_code.error());
            return std::make_pair(std::move(*c_code), std::move(plan));
        }
        if (ir_stage == "llvm") {
            auto elig = cfire::codegen::check_llvm_eligibility(ir_prog, mir, plan, true);
            if (!elig.eligible) {
                std::string msg = std::format("error: '--stage=llvm' cannot emit '{}': {}", cf_file.string(), elig.reason);
                if (elig.reasons.size() > 1) {
                    msg = std::format("error: '--stage=llvm' cannot emit '{}' ({} reasons):", cf_file.string(), elig.reasons.size());
                    for (const auto& r : elig.reasons) msg += std::format("\n  - {}", r);
                }
                return std::unexpected(std::move(msg));
            }
            auto ll = cfire::codegen::emit_llvm_ir(ir_prog, mir, plan);
            if (!ll) return std::unexpected(ll.error());
            return std::make_pair(std::move(*ll), std::move(plan));
        }
        return std::make_pair(cfire::ir::dump_mir(mir), std::move(plan));
    }
    return std::make_pair(cfire::ir::dump_ir(ir_prog), std::move(plan));
}

[[nodiscard]] CFIRE_BUILDSYS_INLINE auto analyze_and_emit(
    const std::filesystem::path& cf_file,
    const std::filesystem::path& runtime_dir,
    bool inspect_clang_ast,
    bool test_mode,
    const std::string& target_triple,
    const std::string& sysroot,
    const std::string& web_profile,
    const std::string& subsystem,
    bool sanitize,
    const std::vector<std::string>& extra_link_libs,
    const std::vector<std::string>& extra_pkg_configs,
    const std::vector<std::string>& extra_includes,
    const std::vector<std::string>& extra_defines
) -> std::expected<std::pair<std::string, BuildPlan>, std::string> {
    return analyze_and_emit_impl(
        cf_file, runtime_dir, inspect_clang_ast, test_mode,
        target_triple, sysroot, web_profile, subsystem, sanitize, nullptr,
        extra_link_libs, extra_pkg_configs, extra_includes, extra_defines
    );
}

[[nodiscard]] CFIRE_BUILDSYS_INLINE auto apply_portability_and_static_rules(
    BuildPlan& plan,
    const std::string& compiler
) -> std::expected<void, std::string> {
    const bool is_wasm = is_wasm_triple(plan.target_triple);
    if (is_wasm) return {};
    if (!plan.portable && !plan.static_link) return {};

    const bool is_win = is_windows_target(plan.target_triple);
    const bool is_macos = is_macos_target(plan.target_triple, plan.is_ios, is_wasm);
    const bool is_apple = plan.is_ios || is_apple_triple(plan.target_triple);

    if (plan.static_link && is_apple) {
        return std::unexpected(
            "--static full binary static linking is not supported on macOS/iOS (Apple does not ship a static libSystem); use --portable to statically link third-party libraries where available");
    }

    auto add_note = [&](std::string msg) {
        if (std::find(plan.portable_notes.begin(), plan.portable_notes.end(), msg) == plan.portable_notes.end()) {
            plan.portable_notes.push_back(std::move(msg));
        }
    };

    if (plan.static_link) {
        for (const auto& dep : plan.external_deps) {
            if (dep_is_shared_build(dep) ||
                dep.built_archive.ends_with(".so") ||
                dep.built_archive.ends_with(".dylib") ||
                dep.built_archive.ends_with(".dll")) {
                return std::unexpected(std::format(
                    "--static cannot link shared-only external dependency '{}'; switch it to static or use --portable",
                    dep.name));
            }
        }
    } else if (plan.portable) {
        for (const auto& dep : plan.external_deps) {
            if (dep_is_shared_build(dep) ||
                dep.built_archive.ends_with(".so") ||
                dep.built_archive.ends_with(".dylib")) {
                add_note(std::format("external dependency '{}' is built as shared library ({})", dep.name, dep.built_archive));
            }
        }
    }

    static const std::unordered_set<std::string_view> kSystemLibs = {
        "pthread", "dl", "m", "rt", "util", "c", "mvec", "atomic",
        "stdc++", "stdc++exp", "c++", "c++abi", "gcc", "gcc_s",
        "System", "resolv", "objc", "compression",
        // Windows MinGW system DLL import libraries:
        "ws2_32", "advapi32", "shell32", "user32", "gdi32",
        "ole32", "oleaut32", "uuid", "comdlg32", "shlwapi", "dwmapi",
        "bcrypt", "crypt32", "iphlpapi", "winmm", "kernel32",
        "secur32", "ncrypt", "userenv", "netapi32",
        "mingw32", "mingwex", "msvcrt", "ucrt", "psapi", "version"
    };

    std::vector<std::filesystem::path> search_dirs;
    auto push_search_dir = [&](const std::filesystem::path& p) {
        if (p.empty()) return;
        std::error_code ec;
        if (!std::filesystem::is_directory(p, ec)) return;
        for (const auto& existing : search_dirs) {
            if (existing == p) return;
        }
        search_dirs.push_back(p);
    };
    for (std::size_t i = 0; i < plan.ldflags.size(); ++i) {
        const auto& lf = plan.ldflags[i];
        if (lf == "-L" && i + 1 < plan.ldflags.size()) {
            push_search_dir(dep_strip_quotes(plan.ldflags[++i]));
        } else if (lf.size() > 2 && lf.starts_with("-L")) {
            push_search_dir(dep_strip_quotes(lf.substr(2)));
        }
    }
    if (auto home = user_home_dir(); !home.empty()) {
        push_search_dir(home / ".local" / "lib");
        push_search_dir(home / ".local" / "lib64");
    }

    std::string expected_macos_arch;
    if (is_macos) {
        if (plan.target_triple.starts_with("arm64") || plan.target_triple.starts_with("aarch64")) {
            expected_macos_arch = "arm64";
        } else if (plan.target_triple.starts_with("x86_64")) {
            expected_macos_arch = "x86_64";
        } else {
#if defined(__aarch64__) || defined(__arm64__)
            expected_macos_arch = "arm64";
#else
            expected_macos_arch = "x86_64";
#endif
        }
    }

    auto archive_matches_target = [&](const std::filesystem::path& cand) -> bool {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(cand, ec)) return false;
#if defined(__APPLE__)
        if (is_macos && !expected_macos_arch.empty()) {
            int lrc = 0;
            std::string archs = trim_whitespace(bridge::run_command_capture(
                std::format("/usr/bin/lipo -archs {} 2>/dev/null", bridge::shell_quote(cand.string())), lrc));
            if (lrc == 0 && !archs.empty()) {
                std::string padded = " " + archs + " ";
                if (padded.find(" " + expected_macos_arch + " ") == std::string::npos) {
                    return false;
                }
            }
        }
#endif
        return true;
    };

    auto find_static_archive = [&](std::string_view lib_name) -> std::string {
        const std::string a_name = "lib" + std::string(lib_name) + ".a";
        const std::string win_lib_name = std::string(lib_name) + ".lib";
        for (const auto& dir : search_dirs) {
            auto cand = dir / a_name;
            if (archive_matches_target(cand)) return cand.string();
            if (is_win) {
                auto wcand = dir / win_lib_name;
                if (archive_matches_target(wcand)) return wcand.string();
            }
        }
        if (!ignore_system_libs() && !compiler.empty()) {
            std::string probe_cmd = compiler;
            if (!plan.target_triple.empty() && !compiler_is_gcc_driver(compiler)) {
                probe_cmd += " --target=" + plan.target_triple;
            }
            if (!plan.sysroot.empty()) {
                if (is_apple) probe_cmd += " -isysroot \"" + plan.sysroot + "\"";
                else probe_cmd += " --sysroot=\"" + plan.sysroot + "\"";
            }
            for (const auto& dir : search_dirs) {
                probe_cmd += " -L" + bridge::shell_quote(dir.string());
            }
            probe_cmd += " --print-file-name=" + bridge::shell_quote(a_name) + " 2>/dev/null";
            int prc = 0;
            std::string found = trim_whitespace(bridge::run_command_capture(probe_cmd, prc));
            if (prc == 0 && !found.empty() && found != a_name &&
                (found.find('/') != std::string::npos || found.find('\\') != std::string::npos)) {
                std::filesystem::path fp(found);
                if (archive_matches_target(fp)) return fp.string();
            }
        }
        return {};
    };

    for (std::size_t i = 0; i < plan.ldflags.size(); ++i) {
        if (i > 0 && plan.ldflags[i - 1] == "-framework") continue;
        std::string& tok = plan.ldflags[i];
        std::string unq = dep_strip_quotes(tok);
        if (unq.size() > 2 && unq.starts_with("-l")) {
            std::string lib_name = unq.substr(2);
            if (kSystemLibs.contains(lib_name)) continue;
            std::string static_path = find_static_archive(lib_name);
            if (!static_path.empty()) {
                tok = static_path;
            } else if (plan.static_link) {
                return std::unexpected(std::format(
                    "--static: could not find static archive 'lib{}.a' for '-l{}'", lib_name, lib_name));
            } else if (plan.portable) {
                add_note(std::format(
                    "library '{}' has no static archive for this target; falling back to dynamic linking", lib_name));
            }
        } else if (!unq.empty() && unq.front() != '-' &&
                   (unq.ends_with(".so") || unq.ends_with(".dylib") || unq.find(".so.") != std::string::npos)) {
            if (plan.static_link) {
                return std::unexpected(std::format(
                    "--static cannot link shared library '{}'", unq));
            } else if (plan.portable) {
                add_note(std::format("shared library '{}' linked dynamically under --portable", unq));
            }
        }
    }

    auto has_flag = [&](std::string_view needle) {
        for (const auto& lf : plan.ldflags) {
            if (lf.find(needle) != std::string::npos) return true;
        }
        return false;
    };

    if (plan.static_link && !is_apple && !is_wasm) {
        if (!has_flag("-static")) {
            plan.ldflags.push_back("-static");
        }
    } else if (plan.portable && !plan.static_link) {
        if (is_macos) {
            if (!has_flag("@executable_path")) {
                plan.ldflags.push_back("-Wl,-rpath,@executable_path");
            }
        } else if (!is_win && !is_apple) {
            if (!has_flag("$ORIGIN")) {
                plan.ldflags.push_back("-Wl,-rpath,'$ORIGIN'");
            }
        }
    }

    return {};
}

namespace detail {
[[nodiscard]] inline auto resolve_shared_obj_dir(const std::filesystem::path& cf_parent) -> std::filesystem::path {
    std::error_code ec;
    auto base = cf_parent.empty() ? std::filesystem::path(".") : cf_parent;
    auto cur = std::filesystem::weakly_canonical(base, ec);
    if (ec || cur.empty()) {
        ec.clear();
        cur = std::filesystem::absolute(base, ec);
    }
    if (!cur.empty()) {
        auto probe = cur;
        for (int depth = 0; depth < 8 && !probe.empty(); ++depth) {
            if (std::filesystem::exists(probe / "build.cf", ec) ||
                std::filesystem::exists(probe / ".git", ec)) {
                return probe / ".cfire" / "obj";
            }
            ec.clear();
            auto parent = probe.parent_path();
            if (parent.empty() || parent == probe) break;
            probe = std::move(parent);
        }
    }
    return base / ".cfire" / "obj";
}

[[nodiscard]] inline auto filter_unit_cflags(
    const std::vector<std::string>& base_cflags,
    const std::filesystem::path& runtime_dir,
    const std::filesystem::path& cf_parent,
    const frontend::CppUnit& unit
) -> std::vector<std::string> {
    std::unordered_set<std::string_view> mods(unit.core_modules.begin(), unit.core_modules.end());
    const bool need_json = mods.contains("json") || mods.contains("tako") || mods.contains("ai") || mods.contains("webui");
    const bool need_sqlite = mods.contains("sqlite");
    const bool need_sodium = mods.contains("sodium");
    const bool need_ssh = mods.contains("ssh");

    auto norm_dir = [](const std::filesystem::path& p) -> std::string {
        if (p.empty()) return {};
        std::error_code ec;
        auto can = std::filesystem::weakly_canonical(p, ec);
        std::string s = (!ec && !can.empty()) ? can.lexically_normal().generic_string()
                                             : p.lexically_normal().generic_string();
        while (s.size() > 1 && s.back() == '/') s.pop_back();
        return s;
    };
    const std::string simd_inc = norm_dir(runtime_dir / "vendor" / "simdjson");
    const std::string sqlite_inc = norm_dir(runtime_dir / "vendor" / "sqlite3");
    const std::string cf_parent_inc = norm_dir(cf_parent);

    auto should_skip_inc_dir = [&](std::string_view raw_dir) -> bool {
        while (raw_dir.size() >= 2 && raw_dir.front() == '"' && raw_dir.back() == '"') {
            raw_dir = raw_dir.substr(1, raw_dir.size() - 2);
        }
        if (raw_dir.empty()) return false;
        std::string nd = norm_dir(std::filesystem::path(raw_dir));
        if (!need_json && !simd_inc.empty() && nd == simd_inc) return true;
        if (!need_sqlite && !sqlite_inc.empty() && nd == sqlite_inc) return true;
        if (!unit.uses_cpp_headers && !cf_parent_inc.empty() && nd == cf_parent_inc) return true;
        return false;
    };

    std::vector<std::string> out;
    out.reserve(base_cflags.size());
    for (std::size_t i = 0; i < base_cflags.size(); ++i) {
        const auto& f = base_cflags[i];
        if (f == "-I" && i + 1 < base_cflags.size()) {
            if (should_skip_inc_dir(base_cflags[i + 1])) {
                ++i;
                continue;
            }
            out.push_back(f);
            out.push_back(base_cflags[++i]);
            continue;
        }
        if (f.starts_with("-I") && f.size() > 2 && should_skip_inc_dir(std::string_view(f).substr(2))) {
            continue;
        }
        if (!need_sqlite && f == "-DSQLITE_HAS_CODEC=1") continue;
        if (!need_sodium && (f == "-DCFIRE_HAS_LIBSODIUM=1" || f == "-DSODIUM_STATIC=1")) continue;
        if (!need_ssh && (f == "-DCFIRE_HAS_LIBSSH=1" || f == "-DLIBSSH_STATIC=1")) continue;
        out.push_back(f);
    }
    return out;
}

[[nodiscard]] inline auto build_unit_pch_umbrella(const frontend::CppUnit& unit) -> std::string {
    std::string out = "#pragma once\n";
    for (const auto& def : unit.defines) {
        std::string_view line = def;
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) line.remove_prefix(1);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.remove_suffix(1);
        if (!line.starts_with("#define ")) continue;
        std::string_view rest = line.substr(8);
        while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t')) rest.remove_prefix(1);
        std::size_t id_len = 0;
        while (id_len < rest.size()) {
            char c = rest[id_len];
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_') {
                ++id_len;
            } else {
                break;
            }
        }
        if (id_len > 0) {
            std::string_view macro = rest.substr(0, id_len);
            out += std::format("#ifndef {}\n{}\n#endif\n", macro, line);
        }
    }
    out += "#include \"cfire_prelude.hpp\"\n";
    out += "#include \"core/builtin_methods.hpp\"\n";
    std::set<std::string> extra_hdrs;
    for (const auto& mod : unit.core_modules) {
        if (std::string hdr = cfire::modules::core_module_header(mod);
            !hdr.empty() && hdr != "core/builtin_methods.hpp") {
            extra_hdrs.insert(std::move(hdr));
        }
    }
    for (const auto& hdr : extra_hdrs) {
        out += std::format("#include \"{}\"\n", hdr);
    }
    return out;
}

[[nodiscard]] inline auto shard_target_manifest_name(
    const std::filesystem::path& entry_cf,
    bool test_mode,
    bool dev_debug,
    bool sanitize,
    std::string_view target_triple
) -> std::string {
    std::error_code ec;
    auto can = std::filesystem::weakly_canonical(entry_cf, ec);
    std::string entry_str = (!ec && !can.empty())
        ? can.lexically_normal().generic_string()
        : std::filesystem::absolute(entry_cf, ec).lexically_normal().generic_string();
    std::string key = std::format("m-v1|{}|{}|{}|{}|{}|{}",
        entry_str,
        test_mode ? 1 : 0,
        dev_debug ? 1 : 0,
        sanitize ? 1 : 0,
        sanitize ? g_sanitizer_set : std::string{},
        target_triple);
    return std::format("m_{}.txt", sha256_hex(key).substr(0, 16));
}

inline void record_shard_manifest(
    const std::filesystem::path& obj_dir,
    std::string_view manifest_name,
    const std::vector<std::filesystem::path>& unit_obj_paths,
    bool create_if_missing
) {
    if (obj_dir.empty() || manifest_name.empty() || unit_obj_paths.empty()) return;
    std::error_code ec;
    if (!create_if_missing && !std::filesystem::is_directory(obj_dir, ec)) {
        return;
    }
    const auto mdir = obj_dir / ".manifests";
    std::filesystem::create_directories(mdir, ec);
    if (ec) return;

    std::vector<std::string> names;
    names.reserve(unit_obj_paths.size());
    for (const auto& p : unit_obj_paths) {
        std::string fn = p.filename().string();
        if (!fn.empty()) names.push_back(std::move(fn));
    }
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());

    std::string content;
    for (const auto& n : names) {
        content += n;
        content.push_back('\n');
    }

    const auto mpath = mdir / std::string(manifest_name);
    std::string existing;
    if (std::filesystem::is_regular_file(mpath, ec) && !ec &&
        read_text_file(mpath, existing) && existing == content) {
        std::filesystem::last_write_time(mpath, std::filesystem::file_time_type::clock::now(), ec);
        return;
    }
    (void)atomic_write_text_file(mpath, content);
}

inline void prune_unpinned_shard_objects(
    const std::filesystem::path& obj_dir,
    std::string_view current_manifest_name,
    const std::vector<std::filesystem::path>& active_obj_paths,
    std::size_t max_manifests = 256,
    std::size_t max_unpinned_count = 128,
    uint64_t max_unpinned_bytes = 512ULL * 1024ULL * 1024ULL,
    int64_t grace_seconds = 60
) {
    std::error_code ec;
    const auto mdir = obj_dir / ".manifests";
    std::unordered_set<std::string> pinned;
    for (const auto& p : active_obj_paths) {
        std::string fn = p.filename().string();
        if (!fn.empty()) pinned.insert(std::move(fn));
    }

    // Step A: Keep at most `max_manifests` newest target manifests by mtime.
    if (std::filesystem::is_directory(mdir, ec) && !ec) {
        struct ManifestEntry {
            std::filesystem::path path;
            std::string name;
            std::filesystem::file_time_type mtime{};
        };
        std::vector<ManifestEntry> manifests;
        for (const auto& de : std::filesystem::directory_iterator(mdir, ec)) {
            if (ec) break;
            if (!de.is_regular_file(ec)) { ec.clear(); continue; }
            std::string name = de.path().filename().string();
            if (!name.starts_with("m_") || !name.ends_with(".txt")) continue;
            auto mt = de.last_write_time(ec);
            if (!ec) manifests.push_back(ManifestEntry{de.path(), std::move(name), mt});
            ec.clear();
        }
        if (manifests.size() > max_manifests) {
            std::sort(manifests.begin(), manifests.end(), [](const ManifestEntry& a, const ManifestEntry& b) {
                return a.mtime > b.mtime;
            });
            std::vector<ManifestEntry> kept;
            kept.reserve(max_manifests);
            for (std::size_t i = 0; i < manifests.size(); ++i) {
                if (i < max_manifests || manifests[i].name == current_manifest_name) {
                    kept.push_back(std::move(manifests[i]));
                } else {
                    std::filesystem::remove(manifests[i].path, ec);
                    ec.clear();
                }
            }
            manifests = std::move(kept);
        }

        // Step B: Union all object filenames referenced by live manifests.
        for (const auto& m : manifests) {
            std::string body;
            if (!read_text_file(m.path, body)) continue;
            std::size_t pos = 0;
            while (pos < body.size()) {
                std::size_t nl = body.find('\n', pos);
                if (nl == std::string::npos) nl = body.size();
                std::string_view line(body.data() + pos, nl - pos);
                while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
                    line.remove_suffix(1);
                }
                if (!line.empty()) pinned.emplace(line);
                pos = nl + 1;
            }
        }
    }
    ec.clear();

    // Step C: Global unpinned `.o` budget with a concurrent-build mtime grace window.
    struct UnpinnedEntry {
        std::filesystem::path path;
        uint64_t size = 0;
        std::filesystem::file_time_type mtime{};
    };
    std::vector<UnpinnedEntry> eligible;
    uint64_t total_bytes = 0;
    const auto now = std::filesystem::file_time_type::clock::now();
    const auto grace_dur = std::chrono::seconds(grace_seconds);

    for (const auto& de : std::filesystem::directory_iterator(obj_dir, ec)) {
        if (ec) break;
        if (!de.is_regular_file(ec)) { ec.clear(); continue; }
        std::string fname = de.path().filename().string();
        if (!fname.ends_with(".o") || fname.contains(".tmp.") || pinned.contains(fname)) continue;
        auto mt = de.last_write_time(ec);
        if (ec) { ec.clear(); continue; }
        if (mt > now || (now - mt) < grace_dur) continue;
        uint64_t sz = de.file_size(ec);
        if (ec) { ec.clear(); sz = 0; }
        total_bytes += sz;
        eligible.push_back(UnpinnedEntry{de.path(), sz, mt});
    }

    if (eligible.size() <= max_unpinned_count && total_bytes <= max_unpinned_bytes) {
        return;
    }
    std::sort(eligible.begin(), eligible.end(), [](const UnpinnedEntry& a, const UnpinnedEntry& b) {
        return a.mtime < b.mtime;
    });
    std::size_t remaining = eligible.size();
    for (const auto& entry : eligible) {
        if (remaining <= max_unpinned_count && total_bytes <= max_unpinned_bytes) break;
        std::filesystem::remove(entry.path, ec);
        ec.clear();
        total_bytes = (total_bytes >= entry.size) ? (total_bytes - entry.size) : 0;
        if (remaining > 0) --remaining;
    }
}
} // namespace detail

[[nodiscard]] CFIRE_BUILDSYS_INLINE auto build_native(
    const std::filesystem::path& cf_file,
    const std::filesystem::path& runtime_dir,
    const std::filesystem::path& out_bin,
    bool test_mode,
    bool sanitize,
    const std::string& target_triple,
    const std::string& sysroot,
    const std::vector<std::string>& extra_link_libs,
    const std::vector<std::string>& extra_includes,
    const std::string& web_profile,
    const std::string& subsystem,
    const std::string& app_name,
    const std::string& bundle_id,
    const std::string& icon_path,
    const std::vector<std::string>& extra_pkg_configs,
    const std::vector<std::string>& extra_defines
) -> std::expected<BuildPlan, std::string> {
    static thread_local bool in_universal_slice = false;
    if (!in_universal_slice && g_universal_mode) {
        if (is_ios_target(target_triple)) {
            return std::unexpected("--universal is only supported for macOS desktop targets, not iOS");
        }
#if !defined(__APPLE__)
        return std::unexpected("--universal (macOS fat binary) requires a macOS host");
#else
        if (!target_triple.empty()) {
            return std::unexpected(
                "--universal builds both arm64 and x86_64 macOS slices automatically and cannot be combined with --target");
        }
#endif
    }

    const BuildExtensionCfFn build_ext_cf_cb = [&](
        const AppleExtensionSpec& ext,
        const BuildPlan& parent_plan,
        const std::filesystem::path& project_root,
        const std::filesystem::path& appex_bin
    ) -> std::expected<void, std::string> {
        std::filesystem::path entry_p = bundle_detail::resolve_relative_project_path(ext.entry, project_root);
        std::error_code eec;
        if (!std::filesystem::is_regular_file(entry_p, eec)) {
            return std::unexpected(std::format("AppleExtension '{}' entry file not found: '{}'", ext.name, entry_p.string()));
        }
        struct ExtGuard {
            const AppleExtensionSpec* prev_ext;
            std::filesystem::path prev_root;
            ExtGuard(const AppleExtensionSpec* e, std::filesystem::path r)
                : prev_ext(detail::g_active_apple_ext), prev_root(std::move(detail::g_active_apple_ext_root)) {
                detail::g_active_apple_ext = e;
                detail::g_active_apple_ext_root = std::move(r);
            }
            ~ExtGuard() {
                detail::g_active_apple_ext = prev_ext;
                detail::g_active_apple_ext_root = std::move(prev_root);
            }
        } guard(&ext, project_root);
        std::string ext_triple = parent_plan.target_triple;
        auto res = build_native(
            entry_p, runtime_dir, appex_bin, /*test_mode=*/false, parent_plan.sanitized,
            ext_triple, parent_plan.sysroot, {}, {}, "auto", "cli",
            ext.name, ext.bundle_id, "", {}, {});
        if (!res) return std::unexpected(res.error());
        return {};
    };

    auto run_universal_build = [&](const std::string& raw_eff_min) -> std::expected<BuildPlan, std::string> {
#if !defined(__APPLE__)
        (void)raw_eff_min;
        return std::unexpected("universal = true / --universal (macOS fat binary) requires a macOS host");
#else
        std::string eff_min = !g_macos_min_version.empty()
            ? g_macos_min_version
            : (!raw_eff_min.empty() ? raw_eff_min : std::string(kDefaultMacosMinVersion));
        if (!is_macos_min_supported(eff_min)) {
            return std::unexpected(std::format(
                "unsupported macOS deployment target '{}': requires macOS >= {}",
                eff_min, kDefaultMacosMinVersion));
        }

        auto cf_parent = cf_file.parent_path().empty() ? std::filesystem::path(".") : cf_file.parent_path();
        auto uni_dir = cf_parent / ".cfire" / "gen" / "universal";
        std::error_code uec;
        std::filesystem::create_directories(uni_dir, uec);
        auto stem = test_mode ? (cf_file.stem().string() + "_test") : cf_file.stem().string();
        auto slice_arm64 = uni_dir / (stem + "_arm64");
        auto slice_x86_64 = uni_dir / (stem + "_x86_64");

        struct UniversalSliceGuard {
            bool& flag;
            bool prev;
            explicit UniversalSliceGuard(bool& f) : flag(f), prev(f) { flag = true; }
            ~UniversalSliceGuard() { flag = prev; }
        } guard(in_universal_slice);

        auto arm_res = build_native(
            cf_file, runtime_dir, slice_arm64, test_mode, sanitize,
            "arm64-apple-macos" + eff_min, sysroot, extra_link_libs, extra_includes,
            web_profile, "console", app_name, bundle_id, icon_path, extra_pkg_configs, extra_defines
        );
        if (!arm_res) return std::unexpected(arm_res.error());

        auto x86_res = build_native(
            cf_file, runtime_dir, slice_x86_64, test_mode, sanitize,
            "x86_64-apple-macos" + eff_min, sysroot, extra_link_libs, extra_includes,
            web_profile, "console", app_name, bundle_id, icon_path, extra_pkg_configs, extra_defines
        );
        if (!x86_res) return std::unexpected(x86_res.error());

        const bool uni_gui = (subsystem == "gui") || (subsystem == "auto" && arm_res->is_gui);
        std::filesystem::path lipo_out = out_bin;
        if (uni_gui && !test_mode && out_bin.extension() == ".app") {
            lipo_out = out_bin / "Contents" / "MacOS" / out_bin.stem().string();
        }
        if (lipo_out.has_parent_path()) {
            std::filesystem::create_directories(lipo_out.parent_path(), uec);
        }
        std::string lipo_cmd = std::format(
            "/usr/bin/lipo -create {} {} -output {} 2>&1",
            bridge::shell_quote(slice_arm64.string()),
            bridge::shell_quote(slice_x86_64.string()),
            bridge::shell_quote(lipo_out.string())
        );
        int lipo_rc = 0;
        std::string lipo_out_str = bridge::run_command_capture(lipo_cmd, lipo_rc);
        if (lipo_rc != 0) {
            return std::unexpected(std::format("failed to create universal binary via lipo:\n{}", lipo_out_str));
        }

        if (g_emit_dsym) {
            int dsym_rc = 0;
            (void)bridge::run_command_capture(
                std::format("dsymutil {} 2>&1", bridge::shell_quote(lipo_out.string())),
                dsym_rc
            );
        }

        BuildPlan combined = std::move(*arm_res);
        combined.target_triple = "";
        combined.universal = true;
        combined.macos_min = eff_min;
        combined.portable = combined.portable || x86_res->portable;
        combined.static_link = combined.static_link || x86_res->static_link;
        for (const auto& n : x86_res->portable_notes) {
            if (std::find(combined.portable_notes.begin(), combined.portable_notes.end(), n) == combined.portable_notes.end()) {
                combined.portable_notes.push_back(n);
            }
        }
        combined.subsystem = subsystem;
        bool gui_subsystem = (subsystem == "gui") || (subsystem == "auto" && combined.is_gui);
        if (gui_subsystem && !test_mode) {
            std::string bin_stem = out_bin.extension() == ".app" ? out_bin.stem().string() : out_bin.filename().string();
            auto app_bundle = out_bin.extension() == ".app" ? out_bin : (out_bin.parent_path() / (bin_stem + ".app"));
            combined.macos_app_bundle = app_bundle.string();
        }
        if (auto pk = package_apple_app_bundles(cf_file, out_bin, combined, build_ext_cf_cb); !pk) {
            return std::unexpected(pk.error());
        }
        return combined;
#endif
    };

#if defined(__APPLE__)
    if (!in_universal_slice && g_universal_mode) {
        std::string quick_min = !g_macos_min_version.empty()
            ? g_macos_min_version
            : resolve_effective_macos_min("", false, false);
        if (g_macos_min_version.empty() && cf_file.filename() != "build.cf") {
            std::error_code bec;
            auto bcf_dir = cf_file.parent_path().empty() ? std::filesystem::path(".") : cf_file.parent_path();
            auto sd = std::filesystem::weakly_canonical(bcf_dir, bec);
            if (bec || sd.empty()) sd = std::filesystem::absolute(bcf_dir, bec);
            auto cf_canon = std::filesystem::weakly_canonical(cf_file, bec);
            for (int depth = 0; depth < 8 && !sd.empty(); ++depth) {
                auto cand_bcf = sd / "build.cf";
                if (std::filesystem::exists(cand_bcf, bec)) {
                    if (auto parsed = parse_build_cf(cand_bcf); parsed && !parsed->executables.empty()) {
                        const ExecutableSpec* matched = &parsed->executables[0];
                        for (const auto& ex : parsed->executables) {
                            if (!ex.entry.empty()) {
                                auto ex_c = std::filesystem::weakly_canonical(sd / ex.entry, bec);
                                if (!bec && ex_c == cf_canon) { matched = &ex; break; }
                            }
                        }
                        if (!matched->macos_min.empty()) quick_min = matched->macos_min;
                    }
                    break;
                }
                if (sd == sd.parent_path()) break;
                sd = sd.parent_path();
            }
        }
        return run_universal_build(quick_min);
    }
#endif

    const bool fast_check_eligible = !g_no_binary_cache &&
                                     !g_explain_backend &&
                                     !g_verbose_mode &&
                                     !is_wasm_triple(target_triple) &&
                                     !is_ios_target(target_triple) &&
                                     !g_universal_mode &&
                                     !in_universal_slice &&
                                     detail::g_active_apple_ext == nullptr &&
                                     out_bin.extension() != ".app" &&
                                     out_bin.extension() != ".ipa";
    std::string fast_key;
    if (fast_check_eligible) {
        std::error_code fec;
        auto cf_can = std::filesystem::weakly_canonical(cf_file, fec);
        std::string cf_key_s = (!fec && !cf_can.empty()) ? cf_can.generic_string() : cf_file.lexically_normal().generic_string();
        fec.clear();
        auto rt_can = std::filesystem::weakly_canonical(runtime_dir, fec);
        std::string rt_key_s = (!fec && !rt_can.empty()) ? rt_can.generic_string() : runtime_dir.lexically_normal().generic_string();
        detail::Sha256State fst;
        auto ffeed = [&](std::string_view tag, std::string_view val) {
            fst.update(reinterpret_cast<const uint8_t*>(tag.data()), tag.size());
            const char s1 = ':';
            fst.update(reinterpret_cast<const uint8_t*>(&s1), 1);
            fst.update(reinterpret_cast<const uint8_t*>(val.data()), val.size());
            const char s2 = '\0';
            fst.update(reinterpret_cast<const uint8_t*>(&s2), 1);
        };
        ffeed("schema", "src-fast-v1");
        ffeed("entry", cf_key_s);
        ffeed("self", compiler_self_fingerprint());
        ffeed("rt_dir", rt_key_s);
        ffeed("rt_hdr", runtime_headers_fingerprint(runtime_dir));
        ffeed("rt_std_cf", runtime_std_cf_fingerprint(runtime_dir));
        ffeed("cxx_fp", compiler_binary_fingerprint(resolve_cxx_compiler(target_triple)));
        ffeed("cc_fp", compiler_binary_fingerprint(resolve_c_compiler(target_triple)));
        ffeed("test", test_mode ? "1" : "0");
        ffeed("san", sanitize ? "1" : "0");
        ffeed("san_set", g_sanitizer_set);
        ffeed("profile", g_build_profile == BuildProfile::DevDebug ? "dev" : "rel");
        ffeed("dbg", g_debug_mode ? "1" : "0");
        ffeed("prof", g_profile_mode ? "1" : "0");
        ffeed("notrap", g_no_trap ? "1" : "0");
        ffeed("dsym", g_emit_dsym ? "1" : "0");
        ffeed("noshard", g_no_shard ? "1" : "0");
        ffeed("portable", g_portable_mode ? "1" : "0");
        ffeed("static", g_static_mode ? "1" : "0");
        ffeed("mmin", g_macos_min_version);
        ffeed("bmode", g_backend_mode);
        ffeed("cmode", g_contracts_mode);
        ffeed("nocfuzz", g_no_contract_fuzz ? "1" : "0");
        ffeed("target", target_triple);
        ffeed("sysroot", sysroot);
        ffeed("webprof", web_profile);
        ffeed("subsys", subsystem);
        ffeed("app", app_name);
        ffeed("bid", bundle_id);
        ffeed("icon", icon_path);
        for (const auto& s : extra_link_libs) ffeed("elib", s);
        for (const auto& s : extra_includes) ffeed("einc", s);
        for (const auto& s : extra_pkg_configs) ffeed("epkg", s);
        for (const auto& s : extra_defines) ffeed("edef", s);
        fast_key = fst.final_hex();

        SourceFastEntry fentry;
        if (SourceFastCache::try_read(fast_key, fentry) &&
            SourceFastCache::verify(fentry, is_dev_debug_profile())) {
            BinaryCacheMeta cached_meta;
            if (BinaryCache::try_restore(fentry.bin_key, normalize_target_executable_path(out_bin, target_triple), &cached_meta)) {
                BuildPlan fast_plan;
                fast_plan.entry_file = cf_file.string();
                fast_plan.resolved_backend = fentry.resolved_backend;
                fast_plan.used_pch = cached_meta.used_pch || fentry.used_pch;
                fast_plan.used_sharded = fentry.used_sharded;
                fast_plan.sharded_total_units = fentry.sharded_total_units;
                fast_plan.sharded_recompiled_units = 0;
                fast_plan.sanitized = sanitize;
                return fast_plan;
            }
        }
    }

    frontend::ShardedEmission sharded;
    auto res = analyze_and_emit_impl(
        cf_file, runtime_dir, true, test_mode, target_triple, sysroot, web_profile, subsystem, sanitize,
        &sharded, extra_link_libs, extra_pkg_configs, extra_includes, extra_defines,
        /*allow_c11=*/false, /*allow_llvm_auto=*/false
    );
    if (!res) return std::unexpected(res.error());
    auto [cpp_code, plan] = std::move(*res);

    const bool want_universal = !in_universal_slice && (g_universal_mode || (plan.universal && target_triple.empty()));
    if (want_universal) {
        if (plan.is_ios || is_wasm_triple(plan.target_triple)) {
            return std::unexpected("--universal is only supported for macOS desktop targets, not iOS or WebAssembly");
        }
        return run_universal_build(plan.macos_min);
    }
    if (!g_ios_min_version.empty() && !plan.is_ios) {
        return std::unexpected("--ios-min is only supported for iOS targets (--target=ios or --target=ios-sim)");
    }
    if ((plan.emit_ipa || out_bin.extension() == ".ipa") && !plan.is_ios) {
        return std::unexpected("--ipa is only supported for iOS targets (--target=ios or --target=ios-sim)");
    }
    for (const auto& w : plan.warnings) {
        std::println(stderr, "{}", w);
    }
    plan.sanitized = sanitize;
    for (const auto& lib : extra_link_libs) {
        if (!lib.empty() && std::ranges::find(plan.extra_link_libs, lib) == plan.extra_link_libs.end()) {
            plan.extra_link_libs.push_back(lib);
        }
    }
    for (const auto& inc : extra_includes) {
        if (!inc.empty() && std::find(plan.extra_includes.begin(), plan.extra_includes.end(), inc) == plan.extra_includes.end()) {
            plan.extra_includes.push_back(inc);
        }
    }
    plan.web_profile = web_profile;
    plan.subsystem = subsystem;
    if (!app_name.empty()) plan.app_name = app_name;
    if (!bundle_id.empty()) plan.bundle_id = bundle_id;
    if (!icon_path.empty()) plan.icon_path = icon_path;
    auto resolve_icon_candidate = [&](const std::string& p_str) -> std::filesystem::path {
        std::filesystem::path icon_resolved = p_str;
        std::error_code ec;
        if (icon_resolved.is_relative() && !std::filesystem::exists(icon_resolved, ec)) {
            if (std::filesystem::exists(cf_file.parent_path() / icon_resolved, ec)) {
                icon_resolved = std::filesystem::absolute(cf_file.parent_path() / icon_resolved, ec);
            } else if (std::filesystem::exists(cf_file.parent_path().parent_path() / icon_resolved, ec)) {
                icon_resolved = std::filesystem::absolute(cf_file.parent_path().parent_path() / icon_resolved, ec);
            }
        }
        return icon_resolved;
    };
    if (!plan.icon_path.empty()) {
        std::filesystem::path icon_resolved = resolve_icon_candidate(plan.icon_path);
        plan.icon_path = icon_resolved.string();
        std::string c_lit;
        c_lit.reserve(plan.icon_path.size() + 4);
        for (char c : plan.icon_path) {
            if (c == '\\' || c == '"') c_lit.push_back('\\');
            c_lit.push_back(c);
        }
        plan.cflags.push_back(std::format("-DCFIRE_APP_ICON_PATH=\"{}\"", c_lit));
    }

    if (g_profile_mode) {
        plan.cflags.push_back("-g");
        plan.cflags.push_back("-fno-omit-frame-pointer");
    }

    bool is_wasm = target_triple.starts_with("wasm");
    const bool is_wasm_standalone = is_wasm_standalone_triple(target_triple);
    StandaloneWasmTools wasm_tools{};
    if (is_wasm_standalone) {
        auto wt = resolve_standalone_wasm_tools();
        if (!wt) {
            return std::unexpected(wt.error());
        }
        wasm_tools = std::move(*wt);
        is_wasm = true;
    } else if (is_wasm) {
        auto empp_res = resolve_emscripten_compiler();
        if (!empp_res) {
            return std::unexpected(empp_res.error());
        }
        plan.emscripten_compiler = *empp_res;
        std::string effective_profile = (plan.web_profile == "auto") ? (plan.is_gui ? "canvas" : "cli") : plan.web_profile;
        plan.web_profile = effective_profile;

        auto cf_parent = cf_file.parent_path().empty() ? std::filesystem::path(".") : cf_file.parent_path();
        auto gen_dir = cf_parent / ".cfire" / "gen";
        std::filesystem::create_directories(gen_dir);
        auto shell_path = gen_dir / (effective_profile == "canvas" ? "cfire_canvas_shell.html" : "cfire_console_shell.html");
        std::string shell_content = std::string(effective_profile == "canvas" ? kCanvasShellHtml : kConsoleShellHtml);
        if (!plan.app_name.empty()) {
            auto title_pos = shell_content.find("<title>cfire Web Application</title>");
            if (title_pos != std::string::npos) {
                shell_content.replace(title_pos, 36, std::format("<title>{}</title>", plan.app_name));
            }
        }
        if (!plan.icon_path.empty()) {
            std::filesystem::path icon_src = plan.icon_path;
            if (icon_src.is_relative() && !std::filesystem::exists(icon_src)) {
                if (std::filesystem::exists(cf_file.parent_path() / icon_src)) {
                    icon_src = cf_file.parent_path() / icon_src;
                }
            }
            std::error_code ec;
            if (std::filesystem::exists(icon_src, ec)) {
                auto out_dir = out_bin.parent_path();
                auto favicon_dest = out_dir / "favicon.png";
                std::filesystem::copy_file(icon_src, favicon_dest, std::filesystem::copy_options::overwrite_existing, ec);
                auto head_pos = shell_content.find("</head>");
                if (head_pos != std::string::npos) {
                    shell_content.insert(head_pos, "    <link rel=\"icon\" type=\"image/png\" href=\"favicon.png\">\n  ");
                }
            }
        }
        {
            std::ofstream sf(shell_path);
            sf << shell_content;
        }

        plan.cflags.push_back("-sWASM=1");
        plan.cflags.push_back("-msimd128");
        plan.cflags.push_back("-sALLOW_MEMORY_GROWTH=1");
        plan.ldflags.push_back(std::format("--shell-file \"{}\"", shell_path.string()));
        if (effective_profile == "canvas") {
            plan.cflags.push_back("-sUSE_GLFW=3");
            plan.cflags.push_back("-sASYNCIFY=1");
        }
        if (plan.has_explicit_resources && !plan.resources.empty()) {
            std::error_code rec;
            std::filesystem::path base_dir = !plan.manifest_dir.empty()
                ? std::filesystem::path(plan.manifest_dir)
                : cf_file.parent_path();
            for (const auto& item : plan.resources) {
                if (item.empty()) continue;
                std::filesystem::path src = bundle_detail::resolve_relative_project_path(item, base_dir);
                if (!std::filesystem::exists(src, rec)) {
                    return std::unexpected(std::format("declared build.cf resource path not found: '{}'", src.string()));
                }
                auto target_name = src.filename();
                if (target_name.empty() || target_name == "." || target_name == "..") target_name = "resource";
                plan.ldflags.push_back(std::format("--preload-file \"{}@/{}\"", src.generic_string(), target_name.generic_string()));
            }
        }
    } else if (plan.is_ios) {
        if (!test_mode && !plan.is_app_extension) {
            std::string bin_stem = (out_bin.extension() == ".app" || out_bin.extension() == ".ipa")
                ? out_bin.stem().string()
                : out_bin.filename().string();
            auto app_bundle = out_bin.extension() == ".app" ? out_bin : (out_bin.parent_path() / (bin_stem + ".app"));
            plan.ios_app_bundle = app_bundle.string();
        }
    } else {
        bool gui_subsystem = !plan.is_app_extension && ((plan.subsystem == "gui") || (plan.subsystem == "auto" && plan.is_gui));
        bool is_windows = is_windows_target(target_triple);
        if (is_windows && !test_mode &&
            (!plan.icon_path.empty() || !plan.version.empty() || !plan.build_number.empty() || !plan.app_name.empty())) {
            std::string rc_app_name = !plan.app_name.empty() ? plan.app_name : out_bin.stem().string();
            auto res_obj = compile_windows_icon(
                plan.icon_path, out_bin, target_triple,
                plan.version, plan.build_number, rc_app_name);
            if (!res_obj.empty()) {
                plan.ldflags.push_back("\"" + res_obj + "\"");
            }
        }
        if (gui_subsystem) {
            if (is_windows) {
                plan.ldflags.push_back("-mwindows");
            } else {
#if defined(__APPLE__)
                if ((target_triple.empty() || target_triple.find("apple") != std::string::npos) && !test_mode) {
                    std::string bin_stem = out_bin.extension() == ".app" ? out_bin.stem().string() : out_bin.filename().string();
                    auto app_bundle = out_bin.extension() == ".app" ? out_bin : (out_bin.parent_path() / (bin_stem + ".app"));
                    plan.macos_app_bundle = app_bundle.string();
                    if (plan.macos_min.empty()) {
                        plan.macos_min = resolve_effective_macos_min(plan.target_triple, plan.is_ios, is_wasm, "", true);
                        sync_macos_min_flags(plan);
                    }
                }
#endif
            }
        }
    }

    std::filesystem::path compile_out_bin = out_bin;
    if (!test_mode) {
        if (out_bin.extension() == ".ipa" && !plan.ios_app_bundle.empty()) {
            std::filesystem::path ab(plan.ios_app_bundle);
            compile_out_bin = ab / ab.stem().string();
        } else if (out_bin.extension() == ".app") {
            if (!plan.ios_app_bundle.empty()) {
                std::filesystem::path ab(plan.ios_app_bundle);
                compile_out_bin = ab / ab.stem().string();
            } else if (!plan.macos_app_bundle.empty()) {
                std::filesystem::path ab(plan.macos_app_bundle);
                compile_out_bin = ab / "Contents" / "MacOS" / ab.stem().string();
            }
        }
    }
    if (compile_out_bin.has_parent_path()) {
        std::error_code out_ec;
        std::filesystem::create_directories(compile_out_bin.parent_path(), out_ec);
    }

    std::vector<std::string> eff_link_libs = extra_link_libs;
    for (const auto& pl : plan.extra_link_libs) {
        if (!pl.empty() && std::ranges::find(eff_link_libs, pl) == eff_link_libs.end()) {
            eff_link_libs.push_back(pl);
        }
    }
    for (const auto& lib : eff_link_libs) {
        const bool is_tako_lib = (lib.find("libtako") != std::string::npos);
        if (is_tako_lib) {
            plan.cflags.push_back("-DCFIRE_HAS_LIBTAKO=1");
        }
        plan.ldflags.push_back(lib);
        plan.ldflags.push_back("-lpthread");
        plan.ldflags.push_back("-ldl");
        plan.ldflags.push_back("-lm");
#if defined(__APPLE__)
        if (is_tako_lib && is_macos_target(plan.target_triple, plan.is_ios, is_wasm)) {
            plan.ldflags.insert(plan.ldflags.end(), {
                "-framework", "CoreFoundation",
                "-framework", "Security",
                "-framework", "SystemConfiguration",
                "-lresolv"
            });
        }
#endif
    }

    auto cf_parent = cf_file.parent_path().empty() ? std::filesystem::path(".") : cf_file.parent_path();
    auto gen_dir = cf_parent / ".cfire" / "gen";
    std::filesystem::create_directories(gen_dir);
    if (out_bin.has_parent_path()) {
        std::error_code out_ec;
        std::filesystem::create_directories(out_bin.parent_path(), out_ec);
    }
    const bool is_c_backend = (plan.resolved_backend == "c");
    const bool is_llvm_backend = (plan.resolved_backend == "llvm");
    auto stem = test_mode ? (cf_file.stem().string() + "_test") : cf_file.stem().string();
    auto cpp_path = gen_dir / (stem + (is_llvm_backend ? ".ll" : (is_c_backend ? ".c" : ((plan.uses_objc || (plan.is_ios && plan.is_gui)) ? ".mm" : ".cpp"))));
    plan.generated_cpp = cpp_path.string();

    if (auto wr = write_file_if_changed(cpp_path, cpp_code); !wr) {
        return std::unexpected(wr.error());
    }

    std::string compiler = is_wasm ? plan.emscripten_compiler : resolve_cxx_compiler(plan.target_triple);

    if (!plan.runtime_archives.empty()) {
        const bool is_apple_tgt = !is_wasm && !is_windows_target(plan.target_triple) &&
            (plan.is_ios || is_apple_triple(plan.target_triple)
#if defined(__APPLE__)
             || plan.target_triple.empty()
#endif
            );
        std::vector<std::string> rt_link_args;
        rt_link_args.reserve(plan.runtime_archives.size());
        for (const auto& ar_id : plan.runtime_archives) {
            const auto* spec = find_runtime_archive_spec(ar_id);
            if (!spec) continue;
            auto rt_ar = ensure_runtime_archive(ar_id, runtime_dir, plan);
            if (!rt_ar) return std::unexpected(rt_ar.error());
            if (is_apple_tgt && spec->apple_force_load) {
                std::string p = rt_ar->string();
                if (p.find(' ') != std::string::npos) {
                    rt_link_args.push_back("-Wl,-force_load,\"" + p + "\"");
                } else {
                    rt_link_args.push_back("-Wl,-force_load," + p);
                }
            } else {
                rt_link_args.push_back(rt_ar->string());
            }
        }
        // Place runtime archives before -l / -framework / vendored archives so single-pass
        // GNU/MinGW static linkers resolve all symbols referenced by runtime archives.
        auto insert_pos = std::find_if(plan.ldflags.begin(), plan.ldflags.end(), [](const std::string& f) {
            return f.starts_with("-l") || f == "-framework" || f == "-weak_framework";
        });
        plan.ldflags.insert(insert_pos, rt_link_args.begin(), rt_link_args.end());
        if (is_windows_target(plan.target_triple)) {
            auto ensure_win_syslib = [&](std::string_view lib) {
                std::string s(lib);
                if (std::find(plan.ldflags.begin(), plan.ldflags.end(), s) == plan.ldflags.end()) {
                    plan.ldflags.push_back(std::move(s));
                }
            };
            for (const auto& ar_id : plan.runtime_archives) {
                if (ar_id == "os") {
                    ensure_win_syslib("-lshell32");
                    ensure_win_syslib("-lole32");
                    ensure_win_syslib("-luuid");
                } else if (ar_id == "audio") {
                    ensure_win_syslib("-lwinmm");
                } else if (ar_id == "net_ipc" || ar_id == "keychain") {
                    ensure_win_syslib("-ladvapi32");
                } else if (ar_id == "net_tcp") {
                    ensure_win_syslib("-lws2_32");
                } else if (ar_id == "gfx_surface") {
                    ensure_win_syslib("-lopengl32");
                    ensure_win_syslib("-lgdi32");
                    ensure_win_syslib("-luser32");
                } else if (ar_id == "webui") {
                    ensure_win_syslib("-luser32");
                    ensure_win_syslib("-lgdi32");
                    ensure_win_syslib("-lshell32");
                    ensure_win_syslib("-lole32");
                    ensure_win_syslib("-luuid");
                    ensure_win_syslib("-ldwmapi");
                    ensure_win_syslib("-ladvapi32");
                    ensure_win_syslib("-lcomdlg32");
                    ensure_win_syslib("-lshlwapi");
                }
            }
        }
    }

    if (plan.use_vendored_sqlite3) {
        std::erase_if(plan.ldflags, [](const std::string& f) { return f == "-lsqlite3"; });
        auto sq_ar = ensure_vendored_sqlite3_archive(runtime_dir, plan);
        if (!sq_ar) return std::unexpected(sq_ar.error());
        plan.ldflags.push_back(sq_ar->string());
        if (!is_wasm && !plan.is_ios && !is_windows_target(plan.target_triple) && !is_apple_triple(plan.target_triple)) {
            plan.ldflags.push_back("-lpthread");
            plan.ldflags.push_back("-ldl");
            plan.ldflags.push_back("-lm");
        }
    }
    if (plan.use_vendored_simdjson) {
        std::erase_if(plan.ldflags, [](const std::string& f) { return f == "-lsimdjson"; });
        auto sj_ar = ensure_vendored_simdjson_archive(runtime_dir, plan);
        if (!sj_ar) return std::unexpected(sj_ar.error());
        plan.ldflags.push_back(sj_ar->string());
    }
    if (plan.use_vendored_stb) {
        auto stb_ar = ensure_vendored_stb_archive(runtime_dir, plan);
        if (!stb_ar) return std::unexpected(stb_ar.error());
        plan.ldflags.push_back(stb_ar->string());
    }

    for (auto& l : plan.ldflags) {
        if (l == "-lsimdjson") {
            std::error_code simd_ec;
            for (const auto& d : plan.ldflags) {
                if (d.starts_with("-L")) {
                    auto p = std::filesystem::path(dep_strip_quotes(d.substr(2))) / "libsimdjson_static.a";
                    if (std::filesystem::exists(p, simd_ec)) {
                        l = p.string();
                        break;
                    }
                }
            }
        }
    }

    if (auto pr = apply_portability_and_static_rules(plan, compiler); !pr) {
        return std::unexpected(pr.error());
    }

    const bool dev_debug = is_dev_debug_profile();
    std::string opt_flags = sanitize
        ? sanitizer_opt_flags()
        : (dev_debug ? "-O0 -g" : (test_mode ? "-O2 -g" : "-O2"));

    std::string linker_flag;
    if (!is_wasm && !plan.is_ios && plan.target_triple.empty()) {
        linker_flag = resolve_effective_linker_flag(compiler);
    }

    const std::string compiler_fp = compiler_binary_fingerprint(compiler);
    const std::string rt_fp = runtime_headers_fingerprint(runtime_dir);
    std::string local_cpp_hdr_fp;
    if (!plan.cpp_headers.empty()) {
        std::vector<std::string> hdr_entries;
        std::error_code hec;
        auto resolve_local_hdr = [&](const std::string& hdr_key) -> std::filesystem::path {
            std::filesystem::path hp = hdr_key;
            if (std::filesystem::is_regular_file(hp, hec) && !hec) return hp;
            hec.clear();
            hp = cf_parent / hdr_key;
            if (std::filesystem::is_regular_file(hp, hec) && !hec) return hp;
            hec.clear();
            for (const auto& inc_dir : plan.extra_includes) {
                if (inc_dir.empty()) continue;
                hp = std::filesystem::path(inc_dir) / hdr_key;
                if (std::filesystem::is_regular_file(hp, hec) && !hec) return hp;
                hec.clear();
            }
            for (const auto& cf_flag : plan.cflags) {
                if (!cf_flag.starts_with("-I") || cf_flag.size() <= 2) continue;
                std::string inc_dir = dep_strip_quotes(cf_flag.substr(2));
                if (inc_dir.empty()) continue;
                hp = std::filesystem::path(inc_dir) / hdr_key;
                if (std::filesystem::is_regular_file(hp, hec) && !hec) return hp;
                hec.clear();
            }
            return {};
        };
        for (const auto& [hdr_key, _] : plan.cpp_headers) {
            std::filesystem::path hp = resolve_local_hdr(hdr_key);
            if (!hp.empty()) {
                bool hok = false;
                std::string hhex = sha256_file_hex(hp, &hok);
                hdr_entries.push_back(hdr_key + "=" + (hok ? hhex : file_fingerprint_string(hp)));
            }
        }
        std::sort(hdr_entries.begin(), hdr_entries.end());
        for (std::size_t i = 0; i < hdr_entries.size(); ++i) {
            if (i > 0) local_cpp_hdr_fp.push_back(';');
            local_cpp_hdr_fp += hdr_entries[i];
        }
    }

    const bool will_shard = !g_no_shard &&
                            !is_wasm &&
                            !plan.uses_objc &&
                            !(plan.is_ios && plan.is_gui) &&
                            !plan.has_impl_define &&
                            !sharded.has_cpp_impl_define &&
                            sharded.units.size() >= 2;

    const bool use_persistent_obj = (!will_shard && dev_debug && !is_wasm);
    std::filesystem::path obj_path;
    auto obj_dir = will_shard ? detail::resolve_shared_obj_dir(cf_parent) : (cf_parent / ".cfire" / "obj");
    const std::string shard_manifest_name = will_shard
        ? detail::shard_target_manifest_name(cf_file, test_mode, dev_debug, sanitize, plan.target_triple)
        : std::string{};
    std::filesystem::path shard_dir;
    std::vector<std::filesystem::path> unit_cpp_paths;
    std::vector<std::filesystem::path> unit_obj_paths;
    std::vector<bool> unit_is_std_archive;
    std::vector<std::vector<std::string>> unit_cflags_list;

    if (will_shard) {
        shard_dir = gen_dir / "shards" / stem;
        std::error_code dir_ec;
        std::filesystem::create_directories(shard_dir, dir_ec);
        std::filesystem::create_directories(obj_dir, dir_ec);
        std::unordered_map<std::string, std::string> header_hashes;
        for (const auto& hdr : sharded.headers) {
            auto h_path = shard_dir / hdr.filename;
            if (auto wr = write_file_if_changed(h_path, hdr.hpp); !wr) {
                return std::unexpected(wr.error());
            }
            header_hashes[hdr.filename] = sha256_hex(hdr.hpp);
        }
        if (!sharded.decls_hpp.empty()) {
            auto decls_path = shard_dir / "decls.hpp";
            if (auto wr = write_file_if_changed(decls_path, sharded.decls_hpp); !wr) {
                return std::unexpected(wr.error());
            }
        }
        unit_cpp_paths.reserve(sharded.units.size());
        unit_obj_paths.reserve(sharded.units.size());
        unit_is_std_archive.reserve(sharded.units.size());
        unit_cflags_list.reserve(sharded.units.size());
        const std::string_view std_backend_dir = is_llvm_backend ? "llvm" : (is_c_backend ? "c11" : "cpp23");
        const std::filesystem::path std_cache_base =
            cfire::detail::user_cache_dir("std") / std_backend_dir / detail::canonical_runtime_target_triple(plan);
        const std::string std_ar_cmd = resolve_archiver(
            is_wasm ? std::string_view("wasm32-unknown-emscripten") : std::string_view(plan.target_triple));
        std::string shard_cc;
        if (is_llvm_backend || is_c_backend) {
            shard_cc = resolve_c_compiler(plan.target_triple);
        }
        auto build_llvm_unit_flags = [&]() -> std::vector<std::string> {
            std::vector<std::string> lf;
            if (!plan.target_triple.empty() && !is_wasm) {
                lf.push_back("--target=" + plan.target_triple);
            }
            if (!plan.sysroot.empty() && !is_wasm) {
                lf.push_back("-isysroot");
                lf.push_back(plan.sysroot);
            }
            for (const auto& f : plan.cflags) {
                if (f.starts_with("-mmacosx-version-min=") || f.starts_with("-mios-version-min=") ||
                    f.starts_with("-miphoneos-version-min=") || f.starts_with("-mios-simulator-version-min=") ||
                    f.starts_with("-mtargetos=") || f.starts_with("-march=") || f.starts_with("-mcpu=")) {
                    lf.push_back(f);
                }
            }
            return lf;
        };
        auto build_c11_unit_flags = [&](const frontend::CppUnit& unit) -> std::vector<std::string> {
            std::vector<std::string> cf;
            std::string rt_norm = runtime_dir.lexically_normal().generic_string();
            for (std::size_t fi = 0; fi < plan.cflags.size(); ++fi) {
                const auto& f = plan.cflags[fi];
                if (f.starts_with("-std=") || f.starts_with("-stdlib=") || f == "-fobjc-arc" ||
                    f == "-Werror=dangling" || f == "-Winvalid-pch" || f.starts_with("-Wno-c++")) {
                    continue;
                }
                if (f == "-include-pch") {
                    if (fi + 1 < plan.cflags.size()) ++fi;
                    continue;
                }
                if (is_wasm && (f.starts_with("-s") || f == "--preload-file")) continue;
                if (unit.is_stdlib) {
                    if (f.starts_with("-DCFIRE_APP_ICON_PATH=")) continue;
                    if (f.starts_with("-I") && f.size() > 2) {
                        std::string inc_p = std::filesystem::path(dep_strip_quotes(f.substr(2))).lexically_normal().generic_string();
                        if (!inc_p.starts_with(rt_norm)) continue;
                    }
                    if (f.starts_with("-D") && !f.starts_with("-DCFIRE_TRAP_OVERFLOW=")) continue;
                }
                cf.push_back(f);
            }
            return cf;
        };
        const std::vector<std::string> llvm_unit_flags = is_llvm_backend ? build_llvm_unit_flags() : std::vector<std::string>{};
        for (const auto& unit : sharded.units) {
            auto u_cpp = shard_dir / unit.filename;
            if (auto wr = write_file_if_changed(u_cpp, unit.cpp); !wr) {
                return std::unexpected(wr.error());
            }
            std::vector<std::string> u_cflags;
            if (is_llvm_backend) {
                u_cflags = llvm_unit_flags;
            } else if (is_c_backend) {
                u_cflags = build_c11_unit_flags(unit);
            } else {
                u_cflags = detail::filter_unit_cflags(plan.cflags, runtime_dir, cf_parent, unit);
            }
            detail::Sha256State st;
            auto feed = [&](std::string_view tag, std::string_view val) {
                st.update(reinterpret_cast<const uint8_t*>(tag.data()), tag.size());
                const char sep1 = ':';
                st.update(reinterpret_cast<const uint8_t*>(&sep1), 1);
                st.update(reinterpret_cast<const uint8_t*>(val.data()), val.size());
                const char sep2 = '\0';
                st.update(reinterpret_cast<const uint8_t*>(&sep2), 1);
            };
            feed("schema", unit.is_stdlib ? "std-archive-v2" : "shard-obj-v4");
            feed("backend", plan.resolved_backend);
            feed("trap", (dev_debug && !g_no_trap) ? "1" : "0");
            if (is_llvm_backend || is_c_backend) {
                feed("cc", shard_cc);
            }
            feed("compiler", compiler_fp);
            if (unit.is_stdlib) feed("ar", std_ar_cmd);
            feed("opt", opt_flags);
            feed("target", plan.target_triple);
            for (const auto& cf_flag : u_cflags) {
                feed("cf", cf_flag);
            }
            if (!is_llvm_backend) {
                feed("rt", rt_fp);
            }
            if (unit.uses_cpp_headers && !is_llvm_backend) {
                feed("cpp_hdr", local_cpp_hdr_fp);
            }
            for (const auto& dh : unit.dep_headers) {
                feed("hdr_name", dh);
                if (auto hit = header_hashes.find(dh); hit != header_hashes.end()) {
                    feed("hdr_hash", hit->second);
                }
            }
            feed("unit_id", unit.id);
            feed("unit_cpp", unit.cpp);
            std::string h16 = st.final_hex().substr(0, 16);
            std::filesystem::path u_out;
            if (unit.is_stdlib) {
                std::string clean_pkg;
                for (unsigned char c : unit.pkg_name) {
                    clean_pkg.push_back((std::isalnum(c) || c == '_') ? static_cast<char>(c) : '_');
                }
                if (clean_pkg.empty()) clean_pkg = "std";
                u_out = std_cache_base / h16 / std::format("libcfire_std_{}.a", clean_pkg);
            } else {
                u_out = obj_dir / std::format("u_{}_{}.o", unit.id, h16);
            }
            unit_cpp_paths.push_back(std::move(u_cpp));
            unit_obj_paths.push_back(std::move(u_out));
            unit_is_std_archive.push_back(unit.is_stdlib);
            unit_cflags_list.push_back(std::move(u_cflags));
        }
        plan.used_sharded = true;
        plan.sharded_total_units = sharded.units.size();
        for (const auto& u_obj : unit_obj_paths) {
            plan.sharded_object_files.push_back(u_obj.string());
        }
    } else if (use_persistent_obj) {
        std::error_code obj_ec;
        std::filesystem::create_directories(obj_dir, obj_ec);
        detail::Sha256State st;
        auto feed = [&](std::string_view tag, std::string_view val) {
            st.update(reinterpret_cast<const uint8_t*>(tag.data()), tag.size());
            const char sep1 = ':';
            st.update(reinterpret_cast<const uint8_t*>(&sep1), 1);
            st.update(reinterpret_cast<const uint8_t*>(val.data()), val.size());
            const char sep2 = '\0';
            st.update(reinterpret_cast<const uint8_t*>(&sep2), 1);
        };
        feed("schema", "pch-flags-v2");
        feed("backend", plan.resolved_backend);
        feed("trap", (dev_debug && !g_no_trap) ? "1" : "0");
        feed("compiler", compiler_fp);
        feed("opt", opt_flags);
        feed("target", plan.target_triple);
        for (const auto& cf_flag : plan.cflags) {
            feed("cf", cf_flag);
        }
        feed("rt", rt_fp);
        feed("cpp_hdr", local_cpp_hdr_fp);
        feed("cpp_name", cpp_path.filename().string());
        feed("cpp_code", cpp_code);
        std::string h16 = st.final_hex().substr(0, 16);
        obj_path = obj_dir / std::format("{}_{}.o", stem, h16);
    }

    auto compute_active_obj_fp = [&]() -> std::string {
        std::error_code oec;
        if (will_shard && dev_debug) {
            std::string joined;
            for (std::size_t i = 0; i < unit_obj_paths.size(); ++i) {
                const auto& p = unit_obj_paths[i];
                if (!std::filesystem::exists(p, oec) || oec) {
                    return {};
                }
                if (i > 0) joined.push_back(';');
                joined += p.filename().string() + "=" + file_fingerprint_string(p);
            }
            return joined;
        }
        if (!will_shard && use_persistent_obj) {
            if (!std::filesystem::exists(obj_path, oec) || oec) {
                return {};
            }
            return file_fingerprint_string(obj_path);
        }
        return {};
    };

    const bool allow_bin_cache = !g_no_binary_cache && !is_wasm && !(plan.is_ios && plan.is_gui) && (compile_out_bin == out_bin);
    std::string bin_cache_key;
    if (allow_bin_cache) {
        std::string extra_fp = std::format(
            "backend={}|trap={}|objc={}|ios={}|sanitize={}|test={}|dsym={}|dev={}|sharded={}|portable={}|static={}|universal={}|mmin={}|vsq={}|vsj={}|pkg={}",
            plan.resolved_backend,
            (dev_debug && !g_no_trap) ? 1 : 0,
            plan.uses_objc ? 1 : 0,
            plan.is_ios ? 1 : 0,
            sanitize ? 1 : 0,
            test_mode ? 1 : 0,
            g_emit_dsym ? 1 : 0,
            dev_debug ? 1 : 0,
            will_shard ? 1 : 0,
            plan.portable ? 1 : 0,
            plan.static_link ? 1 : 0,
            plan.universal ? 1 : 0,
            plan.macos_min,
            plan.use_vendored_sqlite3 ? 1 : 0,
            plan.use_vendored_simdjson ? 1 : 0,
            compute_packaging_cache_fingerprint(plan)
        ) + std::format("|stb={}", plan.use_vendored_stb ? 1 : 0);
        if (will_shard && dev_debug) {
            for (const auto& uo : unit_obj_paths) {
                extra_fp += "|sobj=" + uo.string();
            }
        } else if (use_persistent_obj) {
            extra_fp += "|obj=" + obj_path.string();
        }
        if (!local_cpp_hdr_fp.empty()) {
            extra_fp += "|cpp_hdr=" + local_cpp_hdr_fp;
        }
        std::error_code lfec;
        for (const auto& l : plan.ldflags) {
            std::string stripped = l;
            bool is_forced = false;
            if (stripped.starts_with("-Wl,-force_load,")) {
                stripped = stripped.substr(std::string_view("-Wl,-force_load,").size());
                is_forced = true;
            }
            if (stripped.size() >= 2 && stripped.front() == '"' && stripped.back() == '"') {
                stripped = stripped.substr(1, stripped.size() - 2);
            }
            if ((is_forced || (!stripped.empty() && stripped.front() != '-')) &&
                (stripped.ends_with(".a") || stripped.ends_with(".o") || stripped.ends_with(".so") ||
                 stripped.ends_with(".dylib") || stripped.ends_with(".lib"))) {
                if (std::filesystem::is_regular_file(stripped, lfec)) {
                    bool lok = false;
                    std::string lhex = sha256_file_hex(stripped, &lok);
                    extra_fp += "|lf:" + stripped + "=" + (lok ? lhex : file_fingerprint_string(stripped));
                }
            }
        }
        bin_cache_key = BinaryCache::compute_key(
            cpp_code,
            compiler_fp,
            opt_flags,
            plan.cflags,
            plan.ldflags,
            linker_flag,
            plan.target_triple,
            rt_fp,
            extra_fp
        );

        bool can_restore = true;
#if defined(__APPLE__)
        if ((will_shard && dev_debug) || (!will_shard && use_persistent_obj)) {
            std::string cur_fp = compute_active_obj_fp();
            BinaryCacheMeta pre_meta;
            if (cur_fp.empty() ||
                !BinaryCache::read_meta(bin_cache_key, pre_meta) ||
                pre_meta.obj_fp.empty() ||
                cur_fp != pre_meta.obj_fp) {
                can_restore = false;
            }
        }
#endif
        if (can_restore) {
            BinaryCacheMeta cached_meta;
            if (BinaryCache::try_restore(bin_cache_key, normalize_target_executable_path(compile_out_bin, plan.target_triple), &cached_meta)) {
                plan.used_pch = cached_meta.used_pch;
                if (will_shard) {
                    plan.sharded_recompiled_units = 0;
                    detail::record_shard_manifest(obj_dir, shard_manifest_name, unit_obj_paths, false);
                }
#if defined(__APPLE__)
                if (g_emit_dsym && ((will_shard && dev_debug) || (!will_shard && use_persistent_obj)) && !plan.is_ios) {
                    auto dsym_path = std::filesystem::path(compile_out_bin.string() + ".dSYM");
                    std::error_code dec;
                    if (!std::filesystem::exists(dsym_path, dec)) {
                        int dsym_rc = 0;
                        (void)bridge::run_command_capture(
                            std::format("dsymutil {} 2>&1", bridge::shell_quote(compile_out_bin.string())),
                            dsym_rc
                        );
                    }
                }
#endif
                if (!plan.is_app_extension) {
                    if (auto pk = package_apple_app_bundles(cf_file, out_bin, plan, build_ext_cf_cb); !pk) {
                        return std::unexpected(pk.error());
                    }
                }
                if (!is_wasm && !test_mode && plan.ios_app_bundle.empty() && plan.macos_app_bundle.empty() &&
                    plan.has_explicit_resources && !plan.resources.empty() && compile_out_bin.has_parent_path()) {
                    if (auto r_res = copy_bundle_resources(plan, cf_file, compile_out_bin.parent_path()); !r_res) {
                        return std::unexpected(r_res.error());
                    }
                }
                return plan;
            }
        }
    }

    // Only use host PCH if compiling natively for the host (empty target_triple) and not in Objective-C++ mode.
    // For sharded builds, per-umbrella composite PCHs are built lazily for dirty units below.
    std::string pch_path;
    const bool allow_host_pch = !is_c_backend && !is_llvm_backend && plan.target_triple.empty() && !plan.uses_objc && !(plan.is_ios && plan.is_gui);
    if (!will_shard && allow_host_pch) {
        std::string umbrella = extract_pch_umbrella_header(cpp_code);
        pch_path = ensure_composite_pch(runtime_dir, umbrella, opt_flags, plan.cflags);
    }

    auto build_compile_cflags_with = [&](std::string& out_cmd, const std::vector<std::string>& flags, bool allow_cf_parent_inc) {
        if ((plan.is_ios && plan.is_gui) && !plan.uses_objc) {
            out_cmd += " -fobjc-arc";
        }
        bool has_cf_parent_inc = false;
        const std::string cf_parent_inc = "-I" + cf_parent.string();
        for (const auto& f : flags) {
            if (f == cf_parent_inc) has_cf_parent_inc = true;
            if (f.starts_with("-I") && f.size() > 2 && f[2] != '"' && f[2] != ' ') {
                out_cmd += " -I" + bridge::shell_quote(f.substr(2));
            } else if (f.starts_with("-DCFIRE_APP_ICON_PATH=")) {
                out_cmd += " " + bridge::shell_quote(f);
            } else {
                out_cmd += " " + f;
            }
        }
        if (allow_cf_parent_inc && !plan.cpp_headers.empty() && !cf_parent.empty() && !has_cf_parent_inc) {
            out_cmd += " -I" + bridge::shell_quote(cf_parent.string());
        }
    };

    auto build_compile_cflags = [&](std::string& out_cmd) {
        build_compile_cflags_with(out_cmd, plan.cflags, true);
    };

    auto build_link_ldflags = [&](std::string& out_cmd) {
        if (!linker_flag.empty()) {
            out_cmd += " " + linker_flag;
        }
        for (const auto& l : plan.ldflags) {
            if (is_wasm && (l.find(".dylib") != std::string::npos || l.find(".so") != std::string::npos || l == "-lsimdjson" || l == "-lsqlite3" || l == "-lzstd")) {
                continue;
            }
            if (!l.empty() && l.front() != '-' && l.front() != '"' && l.front() != '\'' &&
                l.find(' ') != std::string::npos) {
                out_cmd += " \"" + l + "\"";
            } else {
                out_cmd += " " + l;
            }
        }
    };

    auto append_link_relevant_cflags = [&](std::string& out_cmd) {
        for (std::size_t i = 0; i < plan.cflags.size(); ++i) {
            const auto& f = plan.cflags[i];
            if (f == "-isysroot" || f == "-arch" || f == "--target" || f == "--sysroot") {
                out_cmd += " " + f;
                if (i + 1 < plan.cflags.size()) {
                    out_cmd += " " + plan.cflags[++i];
                }
            } else if (f.starts_with("--target=") || f.starts_with("--sysroot=") ||
                       f.starts_with("-isysroot") || f == "-pthread" ||
                       f.starts_with("-stdlib=") || f.starts_with("-m") ||
                       f == "-static" || f.starts_with("-fuse-ld=")) {
                out_cmd += " " + f;
            }
        }
    };

    int exit_code = 0;
    std::string output;
    std::string cmd;

    auto stage_compiled_obj = [](
        const std::filesystem::path& tmp_obj,
        const std::filesystem::path& target_obj,
        std::string& err_msg
    ) -> bool {
        std::error_code fec;
        std::filesystem::rename(tmp_obj, target_obj, fec);
        if (!fec) return true;
        fec.clear();
        std::filesystem::copy_file(tmp_obj, target_obj, std::filesystem::copy_options::overwrite_existing, fec);
        std::error_code rm_ec;
        std::filesystem::remove(tmp_obj, rm_ec);
        if (!fec) return true;
        err_msg = "failed to stage compiled object file: " + target_obj.string() + " (" + fec.message() + ")";
        return false;
    };

    if (will_shard) {
        std::vector<std::size_t> dirty_indices;
        std::error_code oec;
        for (std::size_t u = 0; u < unit_obj_paths.size(); ++u) {
            auto sz = std::filesystem::exists(unit_obj_paths[u], oec) && !oec
                ? std::filesystem::file_size(unit_obj_paths[u], oec)
                : 0;
            if (oec || sz == 0 || !std::filesystem::exists(unit_obj_paths[u], oec)) {
                dirty_indices.push_back(u);
                oec.clear();
            }
        }

        if (is_verbose_build()) {
            std::println(stderr, "sharded: recompiled {} of {} unit(s) (obj_dir={})",
                dirty_indices.size(), unit_obj_paths.size(), obj_dir.string());
        }

        plan.sharded_recompiled_units = dirty_indices.size();

        std::vector<std::string> unit_pch_paths(sharded.units.size());
        bool any_pch_used = false;
        if (!dirty_indices.empty() && allow_host_pch) {
            std::unordered_map<std::string, std::string> pch_memo;
            for (std::size_t u : dirty_indices) {
                std::string umb = detail::build_unit_pch_umbrella(sharded.units[u]);
                std::string memo_key = umb + "\n---\n";
                for (const auto& f : unit_cflags_list[u]) {
                    memo_key += f;
                    memo_key.push_back('\n');
                }
                auto [it, inserted] = pch_memo.emplace(std::move(memo_key), std::string{});
                if (inserted) {
                    it->second = ensure_composite_pch(runtime_dir, umb, opt_flags, unit_cflags_list[u]);
                }
                unit_pch_paths[u] = it->second;
                if (!it->second.empty()) {
                    any_pch_used = true;
                }
            }
        } else if (dirty_indices.empty() && allow_host_pch) {
            // Warm cache hits count as PCH-enabled if a composite PCH matches the entry environment.
            any_pch_used = true;
        }
        plan.used_pch = any_pch_used;

        auto make_unit_compile_cmd = [&](std::size_t u, const std::filesystem::path& out_obj, bool with_pch) {
            if (is_llvm_backend) {
                std::string c = resolve_c_compiler(plan.target_triple) + " -x ir -Wno-override-module";
                for (std::size_t fi = 0; fi < unit_cflags_list[u].size(); ++fi) {
                    const auto& f = unit_cflags_list[u][fi];
                    if (f == "-isysroot" && fi + 1 < unit_cflags_list[u].size()) {
                        c += " -isysroot " + bridge::shell_quote(unit_cflags_list[u][++fi]);
                    } else {
                        c += " " + f;
                    }
                }
                c += std::format(" {} -c \"{}\" -o \"{}\"", opt_flags, unit_cpp_paths[u].string(), out_obj.string());
                return c;
            }
            if (is_c_backend) {
                std::string c = resolve_c_compiler(plan.target_triple) +
                    " -x c -std=c11 -Wall -Wextra -Wno-unused-label -Wno-unused-variable -Wno-unused-but-set-variable -Wno-unused-function -Wno-unused-parameter" +
                    std::format(" -DCFIRE_TRAP_OVERFLOW={}", (dev_debug && !g_no_trap) ? 1 : 0);
                for (const auto& f : unit_cflags_list[u]) {
                    if (f.starts_with("-I") && f.size() > 2 && f[2] != '"' && f[2] != ' ') {
                        c += " -I" + bridge::shell_quote(f.substr(2));
                    } else if (f.starts_with("-DCFIRE_APP_ICON_PATH=")) {
                        c += " " + bridge::shell_quote(f);
                    } else {
                        c += " " + f;
                    }
                }
                c += std::format(" {} -c \"{}\" -o \"{}\"", opt_flags, unit_cpp_paths[u].string(), out_obj.string());
                return c;
            }
            std::string c = compiler;
            build_compile_cflags_with(c, unit_cflags_list[u], sharded.units[u].uses_cpp_headers);
            c += std::format(" -iquote \"{}\"", shard_dir.string());
            if (with_pch && !unit_pch_paths[u].empty()) {
                c += std::format(" -include-pch \"{}\"{}", unit_pch_paths[u], pch_static_flag());
            }
            c += std::format(" {} -c \"{}\" -o \"{}\"", opt_flags, unit_cpp_paths[u].string(), out_obj.string());
            return c;
        };

        auto compile_shard_indices = [&](const std::vector<std::size_t>& indices, bool allow_pch, bool allow_per_unit_fallback) {
            if (indices.empty()) return;
            const std::size_t worker_count = std::min<std::size_t>(
                indices.size(),
                std::max<std::size_t>(1, static_cast<std::size_t>(std::thread::hardware_concurrency()))
            );
            std::atomic<std::size_t> next_job{0};
            std::atomic<bool> failed{false};
            std::atomic<bool> pch_fell_back{false};
            std::atomic<uint64_t> obj_tmp_seq{0};
            std::mutex err_mu;

            auto worker = [&]() {
                while (!failed.load(std::memory_order_acquire)) {
                    std::size_t j = next_job.fetch_add(1, std::memory_order_relaxed);
                    if (j >= indices.size()) break;
                    const std::size_t u = indices[j];
                    const auto& target_obj = unit_obj_paths[u];
                    const bool is_std_ar = unit_is_std_archive[u];
                    std::unique_ptr<detail::LibDirLockGuard> std_lock;
                    if (is_std_ar) {
                        std::error_code dir_ec;
                        std::filesystem::create_directories(target_obj.parent_path(), dir_ec);
                        std_lock = std::make_unique<detail::LibDirLockGuard>(target_obj);
                        std::error_code ar_ec;
                        if (std::filesystem::is_regular_file(target_obj, ar_ec) && !ar_ec &&
                            std::filesystem::file_size(target_obj, ar_ec) > 0 && !ar_ec) {
                            continue;
                        }
                    }
                    const uint64_t tmp_id = obj_tmp_seq.fetch_add(1, std::memory_order_relaxed);
                    const auto tmp_obj = std::filesystem::path(std::format("{}.tmp.{}.{}.o", target_obj.string(), current_pid(), tmp_id));

                    std::string unit_cmd = make_unit_compile_cmd(u, tmp_obj, allow_pch);
                    int rc = 0;
                    std::string out_txt = bridge::run_command_capture(unit_cmd, rc);
                    if (rc != 0 && allow_pch && allow_per_unit_fallback && !unit_pch_paths[u].empty()) {
                        if (is_verbose_build()) {
                            std::lock_guard<std::mutex> lk(err_mu);
                            std::println(stderr, "note: precompiled header compilation failed for {}; retrying without PCH", sharded.units[u].filename);
                        }
                        std::string fb_cmd = make_unit_compile_cmd(u, tmp_obj, false);
                        int fb_rc = 0;
                        std::string fb_out = bridge::run_command_capture(fb_cmd, fb_rc);
                        if (fb_rc == 0) {
                            rc = 0;
                            out_txt = std::move(fb_out);
                            unit_cmd = std::move(fb_cmd);
                            pch_fell_back.store(true, std::memory_order_relaxed);
                        }
                    }

                    if (rc == 0) {
                        std::string stage_err;
                        if (is_std_ar) {
                            const auto tmp_ar = std::filesystem::path(std::format("{}.tmp.{}.{}.a", target_obj.string(), current_pid(), tmp_id));
                            std::string ar_cmd = resolve_archiver(
                                is_wasm ? std::string_view("wasm32-unknown-emscripten") : std::string_view(plan.target_triple));
                            std::string ar_full = std::format("{} rcs {} {} 2>&1",
                                ar_cmd, bridge::shell_quote(tmp_ar.string()), bridge::shell_quote(tmp_obj.string()));
                            int ar_rc = 0;
                            std::string ar_out = bridge::run_command_capture(ar_full, ar_rc);
                            std::error_code rm_ec;
                            std::filesystem::remove(tmp_obj, rm_ec);
                            if (ar_rc != 0 || !stage_compiled_obj(tmp_ar, target_obj, stage_err)) {
                                rc = ar_rc != 0 ? ar_rc : 1;
                                out_txt = ar_rc != 0 ? std::move(ar_out) : std::move(stage_err);
                                std::filesystem::remove(tmp_ar, rm_ec);
                            }
                        } else if (!stage_compiled_obj(tmp_obj, target_obj, stage_err)) {
                            rc = 1;
                            out_txt = std::move(stage_err);
                        }
                    } else {
                        std::error_code rm_ec;
                        std::filesystem::remove(tmp_obj, rm_ec);
                    }

                    if (rc != 0) {
                        std::lock_guard<std::mutex> lk(err_mu);
                        if (!failed.exchange(true, std::memory_order_acq_rel)) {
                            exit_code = rc;
                            output = std::move(out_txt);
                            cmd = std::move(unit_cmd);
                        }
                        break;
                    }
                }
            };

            std::vector<std::thread> threads;
            threads.reserve(worker_count > 1 ? worker_count - 1 : 0);
            for (std::size_t t = 1; t < worker_count; ++t) {
                threads.emplace_back(worker);
            }
            worker();
            for (auto& th : threads) {
                th.join();
            }

            if (pch_fell_back.load(std::memory_order_relaxed) || !allow_pch) {
                plan.used_pch = false;
            }
        };

        if (!dirty_indices.empty()) {
            compile_shard_indices(dirty_indices, true, true);
        }

        if (exit_code == 0) {
            std::string rsp_content;
            auto append_rsp = [&](const std::filesystem::path& obj_p) {
                std::string p_str = obj_p.generic_string();
                rsp_content.push_back('"');
                for (char ch : p_str) {
                    if (ch == '\\' || ch == '"') rsp_content.push_back('\\');
                    rsp_content.push_back(ch);
                }
                rsp_content += "\"\n";
            };
            std::vector<std::filesystem::path> std_archives;
            for (std::size_t u = 0; u < unit_obj_paths.size(); ++u) {
                if (!unit_is_std_archive[u]) {
                    append_rsp(unit_obj_paths[u]);
                } else {
                    std_archives.push_back(unit_obj_paths[u]);
                }
            }
            if (!std_archives.empty()) {
                const bool use_gnu_group =
                    std_archives.size() >= 2 &&
                    !plan.is_ios &&
                    !is_apple_triple(plan.target_triple);
                if (use_gnu_group) {
                    rsp_content += "-Wl,--start-group\n";
                }
                for (auto it = std_archives.rbegin(); it != std_archives.rend(); ++it) {
                    append_rsp(*it);
                }
                if (use_gnu_group) {
                    rsp_content += "-Wl,--end-group\n";
                }
            }
            const auto rsp_path = shard_dir / "link.rsp";
            if (auto wr = write_file_if_changed(rsp_path, rsp_content); !wr) {
                return std::unexpected(wr.error());
            }

            std::string link_cmd = compiler;
            append_link_relevant_cflags(link_cmd);
            if (sanitize) {
                link_cmd += " " + sanitizer_opt_flags();
            }
            link_cmd += std::format(" \"@{}\"", rsp_path.generic_string());
            link_cmd += std::format(" -o \"{}\"", compile_out_bin.string());
            build_link_ldflags(link_cmd);
            int link_rc = 0;
            std::string link_out = bridge::run_command_capture(link_cmd, link_rc);
            if (link_rc != 0 && any_pch_used) {
                if (is_verbose_build()) {
                    std::println(stderr, "note: link failed after PCH compilation; recompiling shards without PCH");
                }
                std::vector<std::size_t> all_indices(sharded.units.size());
                for (std::size_t u = 0; u < sharded.units.size(); ++u) {
                    all_indices[u] = u;
                }
                compile_shard_indices(all_indices, false, false);
                if (exit_code == 0) {
                    int retry_rc = 0;
                    std::string retry_out = bridge::run_command_capture(link_cmd, retry_rc);
                    if (retry_rc == 0) {
                        exit_code = 0;
                        output.clear();
                        plan.used_pch = false;
                        cmd = std::move(link_cmd);
                    } else {
                        exit_code = retry_rc;
                        output = std::move(retry_out);
                        cmd = std::move(link_cmd);
                    }
                }
            } else if (link_rc != 0) {
                exit_code = link_rc;
                output = std::move(link_out);
                cmd = std::move(link_cmd);
            }
        }
        if (exit_code == 0) {
            detail::record_shard_manifest(obj_dir, shard_manifest_name, unit_obj_paths, true);
            if (!dirty_indices.empty()) {
                detail::prune_unpinned_shard_objects(obj_dir, shard_manifest_name, unit_obj_paths);
            }
        }
    } else if (is_llvm_backend && is_wasm_standalone) {
        std::filesystem::path ll_obj_path = use_persistent_obj
            ? obj_path
            : (gen_dir / (stem + ".ll.o"));
        if (ll_obj_path.has_parent_path()) {
            std::error_code oec;
            std::filesystem::create_directories(ll_obj_path.parent_path(), oec);
        }
        std::filesystem::path rt_src = runtime_dir / "src" / "wasm_standalone_rt.c";
        std::filesystem::path rt_obj = gen_dir / "wasm_standalone_rt.o";
        bool need_rt_build = true;
        {
            std::error_code rec;
            if (std::filesystem::exists(rt_obj, rec) && !rec && std::filesystem::exists(rt_src, rec) && !rec) {
                if (std::filesystem::last_write_time(rt_obj, rec) >= std::filesystem::last_write_time(rt_src, rec)) {
                    need_rt_build = false;
                }
            }
        }
        if (need_rt_build) {
            std::string rt_cmd = std::format(
                "{} --target=wasm32-unknown-unknown -O2 -nostdlib -ffreestanding -c {} -o {}",
                bridge::shell_quote(wasm_tools.clang),
                bridge::shell_quote(rt_src.string()),
                bridge::shell_quote(rt_obj.string()));
            cmd = rt_cmd;
            output = bridge::run_command_capture(rt_cmd, exit_code);
        }
        if (exit_code == 0) {
            std::string ll_compile_cmd = std::format(
                "{} --target=wasm32-unknown-unknown -x ir -Wno-override-module {} -c {} -o {}",
                bridge::shell_quote(wasm_tools.clang),
                opt_flags,
                bridge::shell_quote(cpp_path.string()),
                bridge::shell_quote(ll_obj_path.string()));
            cmd = ll_compile_cmd;
            output = bridge::run_command_capture(ll_compile_cmd, exit_code);
        }
        if (exit_code == 0) {
            std::filesystem::path wasm_out = compile_out_bin;
            if (out_bin.extension() == ".wasm") wasm_out = out_bin;
            std::string link_cmd = std::format(
                "{} --no-entry --export=_start --export=cfire_wasm_alloc --export=cfire_wasm_free --export=memory --export=__heap_base --allow-undefined {} {} -o {}",
                bridge::shell_quote(wasm_tools.wasm_ld),
                bridge::shell_quote(ll_obj_path.string()),
                bridge::shell_quote(rt_obj.string()),
                bridge::shell_quote(wasm_out.string()));
            int link_rc = 0;
            std::string link_out = bridge::run_command_capture(link_cmd, link_rc);
            if (link_rc != 0) {
                exit_code = link_rc;
                output = std::move(link_out);
                cmd = std::move(link_cmd);
            }
        }
        plan.used_pch = false;
    } else if (is_llvm_backend) {
        std::string ll_comp;
        if (is_wasm) {
            std::string emcc_bin = resolve_emscripten_c_compiler_cfg();
            ll_comp = emcc_bin.empty() ? std::string("emcc") : emcc_bin;
        } else {
            ll_comp = resolve_c_compiler(plan.target_triple);
        }
        std::filesystem::path ll_obj_path = use_persistent_obj
            ? obj_path
            : (gen_dir / (stem + ".ll.o"));
        if (ll_obj_path.has_parent_path()) {
            std::error_code oec;
            std::filesystem::create_directories(ll_obj_path.parent_path(), oec);
        }
        std::error_code oec;
        const bool obj_cache_hit = use_persistent_obj &&
            std::filesystem::is_regular_file(ll_obj_path, oec) && !oec &&
            std::filesystem::file_size(ll_obj_path, oec) > 0 && !oec;
        if (obj_cache_hit) {
            exit_code = 0;
        } else {
            static std::atomic<uint64_t> s_ll_obj_seq{0};
            std::filesystem::path target_obj = ll_obj_path;
            std::filesystem::path tmp_obj;
            if (use_persistent_obj) {
                tmp_obj = std::filesystem::path(std::format(
                    "{}.tmp.{}.{}.o", ll_obj_path.string(), current_pid(),
                    s_ll_obj_seq.fetch_add(1, std::memory_order_relaxed)));
                target_obj = tmp_obj;
            }
            std::string ll_compile_cmd = ll_comp + " -x ir -Wno-override-module";
            if (!plan.target_triple.empty() && !is_wasm) {
                ll_compile_cmd += " --target=" + plan.target_triple;
            }
            if (!plan.sysroot.empty() && !is_wasm) {
                ll_compile_cmd += " -isysroot " + bridge::shell_quote(plan.sysroot);
            }
            for (const auto& f : plan.cflags) {
                if (f.starts_with("-mmacosx-version-min=") || f.starts_with("-mios-version-min=") ||
                    f.starts_with("-miphoneos-version-min=") || f.starts_with("-mios-simulator-version-min=") ||
                    f.starts_with("-mtargetos=") || f.starts_with("-march=") || f.starts_with("-mcpu=")) {
                    ll_compile_cmd += " " + f;
                }
            }
            ll_compile_cmd += std::format(" {} -c \"{}\" -o \"{}\"", opt_flags, cpp_path.string(), target_obj.string());
            cmd = ll_compile_cmd;
            output = bridge::run_command_capture(ll_compile_cmd, exit_code);
            if (use_persistent_obj) {
                if (exit_code == 0) {
                    std::string stage_err;
                    if (!stage_compiled_obj(tmp_obj, ll_obj_path, stage_err)) {
                        exit_code = 1;
                        output = std::move(stage_err);
                    }
                } else {
                    std::error_code rm_ec;
                    std::filesystem::remove(tmp_obj, rm_ec);
                }
            }
        }
        if (exit_code == 0) {
            std::string link_cmd = compiler;
            append_link_relevant_cflags(link_cmd);
            if (is_wasm) {
                for (const auto& wf : plan.cflags) {
                    if (wf.starts_with("-s") || wf.starts_with("-DPLATFORM_WEB")) link_cmd += " " + wf;
                }
            }
            if (sanitize) {
                link_cmd += " " + sanitizer_opt_flags();
            }
            link_cmd += std::format(" \"{}\" -o \"{}\"", ll_obj_path.string(), compile_out_bin.string());
            build_link_ldflags(link_cmd);
            int link_rc = 0;
            std::string link_out = bridge::run_command_capture(link_cmd, link_rc);
            if (link_rc != 0) {
                exit_code = link_rc;
                output = std::move(link_out);
                cmd = std::move(link_cmd);
            }
        }
        plan.used_pch = false;
    } else if (is_c_backend) {
        std::string c_comp;
        if (is_wasm) {
            std::string emcc_bin = resolve_emscripten_c_compiler_cfg();
            c_comp = emcc_bin.empty() ? std::string("emcc") : emcc_bin;
        } else {
            c_comp = resolve_c_compiler(plan.target_triple);
        }
        std::filesystem::path c_obj_path = use_persistent_obj
            ? obj_path
            : (gen_dir / (stem + ".c.o"));
        if (c_obj_path.has_parent_path()) {
            std::error_code oec;
            std::filesystem::create_directories(c_obj_path.parent_path(), oec);
        }
        auto build_c11_cflags = [&](std::string& out_cmd) {
            out_cmd += " -x c -std=c11 -Wall -Wextra -Wno-unused-label -Wno-unused-variable -Wno-unused-but-set-variable -Wno-unused-function -Wno-unused-parameter";
            out_cmd += std::format(" -DCFIRE_TRAP_OVERFLOW={}", (dev_debug && !g_no_trap) ? 1 : 0);
            for (std::size_t fi = 0; fi < plan.cflags.size(); ++fi) {
                const auto& f = plan.cflags[fi];
                if (f.starts_with("-std=") || f.starts_with("-stdlib=") || f == "-fobjc-arc" ||
                    f == "-Werror=dangling" || f == "-Winvalid-pch" || f.starts_with("-Wno-c++")) {
                    continue;
                }
                if (f == "-include-pch") {
                    if (fi + 1 < plan.cflags.size()) ++fi;
                    continue;
                }
                if (is_wasm && (f.starts_with("-s") || f == "--preload-file")) continue;
                if (f.starts_with("-I") && f.size() > 2 && f[2] != '"' && f[2] != ' ') {
                    out_cmd += " -I" + bridge::shell_quote(f.substr(2));
                } else if (f.starts_with("-DCFIRE_APP_ICON_PATH=")) {
                    out_cmd += " " + bridge::shell_quote(f);
                } else {
                    out_cmd += " " + f;
                }
            }
        };

        std::error_code oec;
        const bool obj_cache_hit = use_persistent_obj &&
            std::filesystem::is_regular_file(c_obj_path, oec) && !oec &&
            std::filesystem::file_size(c_obj_path, oec) > 0 && !oec;
        if (obj_cache_hit) {
            exit_code = 0;
        } else {
            static std::atomic<uint64_t> s_c_obj_seq{0};
            std::filesystem::path target_obj = c_obj_path;
            std::filesystem::path tmp_obj;
            if (use_persistent_obj) {
                tmp_obj = std::filesystem::path(std::format(
                    "{}.tmp.{}.{}.o", c_obj_path.string(), current_pid(),
                    s_c_obj_seq.fetch_add(1, std::memory_order_relaxed)));
                target_obj = tmp_obj;
            }
            std::string c_compile_cmd = c_comp;
            build_c11_cflags(c_compile_cmd);
            c_compile_cmd += std::format(" {} -c \"{}\" -o \"{}\"", opt_flags, cpp_path.string(), target_obj.string());
            cmd = c_compile_cmd;
            output = bridge::run_command_capture(c_compile_cmd, exit_code);
            if (use_persistent_obj) {
                if (exit_code == 0) {
                    std::string stage_err;
                    if (!stage_compiled_obj(tmp_obj, c_obj_path, stage_err)) {
                        exit_code = 1;
                        output = std::move(stage_err);
                    }
                } else {
                    std::error_code rm_ec;
                    std::filesystem::remove(tmp_obj, rm_ec);
                }
            }
        }
        if (exit_code == 0) {
            std::string link_cmd = compiler;
            append_link_relevant_cflags(link_cmd);
            if (is_wasm) {
                for (const auto& wf : plan.cflags) {
                    if (wf.starts_with("-s") || wf.starts_with("-DPLATFORM_WEB")) link_cmd += " " + wf;
                }
            }
            if (sanitize) {
                link_cmd += " " + sanitizer_opt_flags();
            }
            link_cmd += std::format(" \"{}\" -o \"{}\"", c_obj_path.string(), compile_out_bin.string());
            build_link_ldflags(link_cmd);
            int link_rc = 0;
            std::string link_out = bridge::run_command_capture(link_cmd, link_rc);
            if (link_rc != 0) {
                exit_code = link_rc;
                output = std::move(link_out);
                cmd = std::move(link_cmd);
            }
        }
        plan.used_pch = false;
    } else {
        auto compile_single_obj = [&](bool with_pch) {
            static std::atomic<uint64_t> s_single_obj_seq{0};
            std::filesystem::path single_compile_target = compile_out_bin;
            std::filesystem::path tmp_single_obj;
            if (use_persistent_obj) {
                tmp_single_obj = std::filesystem::path(std::format(
                    "{}.tmp.{}.{}.o", obj_path.string(), current_pid(),
                    s_single_obj_seq.fetch_add(1, std::memory_order_relaxed)));
                single_compile_target = tmp_single_obj;
            }
            auto make_compile_cmd = [&](bool use_pch) {
                std::string c = compiler;
                build_compile_cflags(c);
                if (use_pch && !pch_path.empty()) {
                    c += std::format(" -include-pch \"{}\"{}", pch_path, pch_static_flag());
                }
                if (use_persistent_obj) {
                    c += std::format(" {} -c \"{}\" -o \"{}\"", opt_flags, cpp_path.string(), single_compile_target.string());
                } else {
                    c += std::format(" {} \"{}\" -o \"{}\"", opt_flags, cpp_path.string(), compile_out_bin.string());
                    build_link_ldflags(c);
                }
                return c;
            };

            cmd = make_compile_cmd(with_pch);
            output = bridge::run_command_capture(cmd, exit_code);
            if (exit_code != 0 && with_pch && !pch_path.empty()) {
                if (is_verbose_build()) {
                    std::println(stderr, "note: precompiled header compilation failed; retrying without PCH");
                }
                // Fallback: retry compilation without -include-pch in case of toolchain or thread-model divergence
                std::string fallback_cmd = make_compile_cmd(false);
                int fb_code = 0;
                std::string fb_out = bridge::run_command_capture(fallback_cmd, fb_code);
                if (fb_code == 0) {
                    exit_code = 0;
                    output = std::move(fb_out);
                    cmd = std::move(fallback_cmd);
                    plan.used_pch = false;
                }
            }
            if (use_persistent_obj) {
                if (exit_code == 0) {
                    std::string stage_err;
                    if (!stage_compiled_obj(tmp_single_obj, obj_path, stage_err)) {
                        exit_code = 1;
                        output = std::move(stage_err);
                    }
                } else {
                    std::error_code fec;
                    std::filesystem::remove(tmp_single_obj, fec);
                }
            }
        };

        std::error_code oec;
        const bool obj_cache_hit = use_persistent_obj &&
            std::filesystem::is_regular_file(obj_path, oec) && !oec &&
            std::filesystem::file_size(obj_path, oec) > 0 && !oec;
        if (obj_cache_hit) {
            exit_code = 0;
        } else {
            plan.used_pch = !pch_path.empty();
            compile_single_obj(true);
        }

        if (exit_code == 0 && use_persistent_obj) {
            std::string link_cmd = compiler;
            append_link_relevant_cflags(link_cmd);
            if (sanitize) {
                link_cmd += " " + sanitizer_opt_flags();
            }
            link_cmd += std::format(" \"{}\" -o \"{}\"", obj_path.string(), compile_out_bin.string());
            build_link_ldflags(link_cmd);
            int link_rc = 0;
            std::string link_out = bridge::run_command_capture(link_cmd, link_rc);
            if (link_rc != 0 && !pch_path.empty()) {
                if (is_verbose_build()) {
                    std::println(stderr, "note: link failed after PCH compilation; recompiling object without PCH");
                }
                compile_single_obj(false);
                if (exit_code == 0) {
                    int retry_rc = 0;
                    std::string retry_out = bridge::run_command_capture(link_cmd, retry_rc);
                    if (retry_rc == 0) {
                        exit_code = 0;
                        output.clear();
                        plan.used_pch = false;
                        cmd = std::move(link_cmd);
                    } else {
                        exit_code = retry_rc;
                        output = output.empty() ? retry_out : (output + "\n" + retry_out);
                        cmd = std::move(link_cmd);
                    }
                }
            } else if (link_rc != 0) {
                exit_code = link_rc;
                output = output.empty() ? link_out : (output + "\n" + link_out);
                cmd = std::move(link_cmd);
            }
        }
    }

    if (exit_code != 0) {
        std::string clean_out = cfire::diag::format_backend_failure(output, plan.has_cpp_interop, is_verbose_build());
        if (is_verbose_build()) {
            return std::unexpected(std::format("{} compilation failed:\n{}\nCommand: {}", compiler, clean_out, cmd));
        }
        return std::unexpected(std::format("compilation failed:\n{}", clean_out));
    }

#if defined(__APPLE__)
    if (g_emit_dsym && ((will_shard && dev_debug) || (!will_shard && use_persistent_obj)) && !plan.is_ios) {
        int dsym_rc = 0;
        (void)bridge::run_command_capture(
            std::format("dsymutil {} 2>&1", bridge::shell_quote(compile_out_bin.string())),
            dsym_rc
        );
    }
#endif

    if (allow_bin_cache && !bin_cache_key.empty()) {
        BinaryCacheMeta store_meta;
        store_meta.used_pch = plan.used_pch;
        if ((will_shard && dev_debug) || (!will_shard && use_persistent_obj)) {
            store_meta.obj_fp = compute_active_obj_fp();
        }
        BinaryCache::store(bin_cache_key, normalize_target_executable_path(compile_out_bin, plan.target_triple), store_meta);
        if (fast_check_eligible && !fast_key.empty() && plan.warnings.empty() &&
            plan.ios_app_bundle.empty() && plan.macos_app_bundle.empty() &&
            !plan.has_explicit_resources && plan.compiled_metallib.empty() &&
            plan.pre_build_tasks.empty() && !plan.universal &&
            !is_wasm && !plan.is_ios && compile_out_bin == out_bin) {
            SourceFastEntry fentry;
            fentry.bin_key = bin_cache_key;
            fentry.resolved_backend = plan.resolved_backend;
            fentry.used_pch = store_meta.used_pch;
            fentry.used_sharded = will_shard;
            fentry.sharded_total_units = will_shard ? sharded.units.size() : 0;
            fentry.obj_fp = store_meta.obj_fp;
            if (will_shard) {
                for (const auto& uo : unit_obj_paths) fentry.obj_paths.push_back(uo.string());
            } else if (use_persistent_obj && !obj_path.empty()) {
                fentry.obj_paths.push_back(obj_path.string());
            }
            std::unordered_set<std::string> seen_inputs;
            auto add_input = [&](const std::filesystem::path& p) {
                if (p.empty()) return;
                std::error_code iec;
                if (!std::filesystem::is_regular_file(p, iec) || iec) return;
                std::string ps = p.lexically_normal().generic_string();
                if (!seen_inputs.insert(ps).second) return;
                int64_t mtime_ns = 0;
                uint64_t sz = 0;
                if (!file_stat_fingerprint(p, mtime_ns, sz)) return;
                bool hok = false;
                std::string sha = sha256_file_hex(p, &hok);
                if (!hok || sha.empty()) return;
                fentry.inputs.push_back(SourceFastEntry::FileEntry{std::move(ps), mtime_ns, sz, std::move(sha)});
            };
            add_input(cf_file);
            for (const auto& rf : plan.resolved_cf_files) add_input(rf);
            for (const auto& bc : plan.resolved_build_cfs) add_input(bc);
            for (const auto& ef : plan.embedded_files) add_input(ef);
            for (const auto& ll : plan.extra_link_libs) add_input(ll);
            if (!plan.cpp_headers.empty()) {
                std::error_code hec;
                for (const auto& [hdr_key, _] : plan.cpp_headers) {
                    std::filesystem::path hp = hdr_key;
                    if (std::filesystem::is_regular_file(hp, hec) && !hec) { add_input(hp); continue; }
                    hec.clear();
                    hp = cf_parent / hdr_key;
                    if (std::filesystem::is_regular_file(hp, hec) && !hec) { add_input(hp); continue; }
                    hec.clear();
                    bool found = false;
                    for (const auto& inc_dir : plan.extra_includes) {
                        if (inc_dir.empty()) continue;
                        hp = std::filesystem::path(inc_dir) / hdr_key;
                        if (std::filesystem::is_regular_file(hp, hec) && !hec) { add_input(hp); found = true; break; }
                        hec.clear();
                    }
                    if (found) continue;
                    for (const auto& cf_flag : plan.cflags) {
                        if (!cf_flag.starts_with("-I") || cf_flag.size() <= 2) continue;
                        std::string inc_dir = dep_strip_quotes(cf_flag.substr(2));
                        if (inc_dir.empty()) continue;
                        hp = std::filesystem::path(inc_dir) / hdr_key;
                        if (std::filesystem::is_regular_file(hp, hec) && !hec) { add_input(hp); break; }
                        hec.clear();
                    }
                }
            }
            for (const auto& l : plan.ldflags) {
                std::string stripped = l;
                bool is_forced = false;
                if (stripped.starts_with("-Wl,-force_load,")) {
                    stripped = stripped.substr(std::string_view("-Wl,-force_load,").size());
                    is_forced = true;
                }
                if (stripped.size() >= 2 && stripped.front() == '"' && stripped.back() == '"') {
                    stripped = stripped.substr(1, stripped.size() - 2);
                }
                if ((is_forced || (!stripped.empty() && stripped.front() != '-')) &&
                    (stripped.ends_with(".a") || stripped.ends_with(".o") || stripped.ends_with(".so") ||
                     stripped.ends_with(".dylib") || stripped.ends_with(".lib"))) {
                    add_input(stripped);
                }
            }
            std::unordered_set<std::string> seen_dirs;
            auto add_dir_stamp = [&](const std::filesystem::path& dp) {
                if (dp.empty()) return;
                std::string ds = dp.lexically_normal().generic_string();
                if (!seen_dirs.insert(ds).second) return;
                fentry.dir_cf_stamps.emplace_back(ds, SourceFastCache::compute_dir_cf_stamp(dp));
            };
            add_dir_stamp(cf_parent);
            std::string rt_norm_dir = runtime_dir.lexically_normal().generic_string();
            for (const auto& rf : plan.resolved_cf_files) {
                std::filesystem::path rp(rf);
                std::filesystem::path rparent = rp.parent_path();
                if (rparent.empty()) continue;
                std::string rps = rparent.lexically_normal().generic_string();
                if (!rt_norm_dir.empty() && rps.starts_with(rt_norm_dir)) continue;
                add_dir_stamp(rparent);
            }
            if (plan.resolved_build_cfs.empty()) {
                std::error_code bec;
                auto sd = std::filesystem::weakly_canonical(cf_parent, bec);
                if (bec || sd.empty()) sd = std::filesystem::absolute(cf_parent, bec);
                for (int depth = 0; depth < 8 && !sd.empty(); ++depth) {
                    auto cand_bcf = sd / "build.cf";
                    if (!std::filesystem::exists(cand_bcf, bec)) {
                        fentry.absent_paths.push_back(cand_bcf.generic_string());
                    }
                    if (sd == sd.parent_path()) break;
                    sd = sd.parent_path();
                }
            }
            SourceFastCache::write(fast_key, fentry);
        }
    }

    if (!plan.is_app_extension) {
        if (auto pk = package_apple_app_bundles(cf_file, out_bin, plan, build_ext_cf_cb); !pk) {
            return std::unexpected(pk.error());
        }
    }
    if (!is_wasm && !test_mode && plan.ios_app_bundle.empty() && plan.macos_app_bundle.empty() &&
        plan.has_explicit_resources && !plan.resources.empty() && compile_out_bin.has_parent_path()) {
        if (auto r_res = copy_bundle_resources(plan, cf_file, compile_out_bin.parent_path()); !r_res) {
            return std::unexpected(r_res.error());
        }
    }
    if (!plan.compiled_metallib.empty() && plan.ios_app_bundle.empty() && plan.macos_app_bundle.empty()) {
        std::error_code mec;
        if (std::filesystem::is_regular_file(plan.compiled_metallib, mec) && compile_out_bin.has_parent_path()) {
            std::filesystem::copy_file(plan.compiled_metallib, compile_out_bin.parent_path() / "default.metallib",
                std::filesystem::copy_options::overwrite_existing, mec);
        }
    }

    return plan;
}

[[nodiscard]] CFIRE_BUILDSYS_INLINE auto generate_cmake_content(const BuildPlan& plan) -> std::string {
    std::ostringstream cmake;
    const bool is_c11 = (plan.resolved_backend == "c") && !plan.uses_objc;
    const char* langs = plan.uses_objc ? "C CXX OBJCXX" : "C CXX";
    const char* main_src = plan.uses_objc ? "main.mm" : (is_c11 ? "main.c" : "main.cpp");
    cmake << "cmake_minimum_required(VERSION 3.25)\n";
    cmake << std::format("project(cfire_ejected_app LANGUAGES {})\n", langs);
    if (is_c11) {
        cmake << "set(CMAKE_C_STANDARD 11)\n";
        cmake << "set(CMAKE_C_STANDARD_REQUIRED ON)\n";
    }
    cmake << "set(CMAKE_CXX_STANDARD 23)\n";
    cmake << "set(CMAKE_CXX_STANDARD_REQUIRED OFF)\n\n";
    cmake << "include_directories(\"${CMAKE_CURRENT_SOURCE_DIR}\")\n\n";
    cmake << "find_package(Threads REQUIRED)\n\n";
    if (!plan.pkg_config_deps.empty()) {
        cmake << "find_package(PkgConfig REQUIRED)\n";
        for (std::size_t i = 0; i < plan.pkg_config_deps.size(); ++i) {
            cmake << std::format("pkg_check_modules(DEP_{} REQUIRED IMPORTED_TARGET {})\n", i, plan.pkg_config_deps[i]);
        }
        cmake << "\n";
    }
    for (const auto& dep : plan.external_deps) {
        std::string vendor_prefix = std::format("vendor/{}", dep.name);
        if (!dep.sources.empty()) {
            std::string srcs;
            std::vector<std::string> mm_srcs;
            for (const auto& s : dep.sources) {
                if (!srcs.empty()) srcs += " ";
                srcs += std::format("\"{}/{}\"", vendor_prefix, s);
                if (s.ends_with(".mm")) {
                    mm_srcs.push_back(std::format("\"${{CMAKE_CURRENT_SOURCE_DIR}}/{}/{}\"", vendor_prefix, s));
                }
            }
            cmake << std::format("add_library({} STATIC {})\n", dep.name, srcs);
            if (!mm_srcs.empty()) {
                cmake << "if (APPLE)\n    enable_language(OBJCXX)\n";
                for (const auto& ms : mm_srcs) {
                    cmake << std::format("    set_source_files_properties({} PROPERTIES LANGUAGE OBJCXX COMPILE_OPTIONS \"-fobjc-arc\")\n", ms);
                }
                cmake << "endif()\n";
            }
            cmake << std::format("target_include_directories({} PUBLIC \"${{CMAKE_CURRENT_SOURCE_DIR}}/{}\")\n", dep.name, vendor_prefix);
            for (const auto& [k, v] : dep.defines) {
                cmake << std::format("target_compile_definitions({} PRIVATE {}={})\n", dep.name, k, v);
            }
            cmake << "\n";
        } else if (dep.driver == "CMake" || dep.driver == "cmake") {
            cmake << std::format("if (EXISTS \"${{CMAKE_CURRENT_SOURCE_DIR}}/{}/CMakeLists.txt\")\n", vendor_prefix);
            cmake << std::format("    add_subdirectory({})\n", vendor_prefix);
            cmake << "endif()\n\n";
        }
    }
    if (plan.use_vendored_sqlite3) {
        cmake << "add_library(cfire_sqlite3 STATIC \"${CMAKE_CURRENT_SOURCE_DIR}/vendor/sqlite3/sqlite3.c\")\n";
        cmake << "target_include_directories(cfire_sqlite3 PUBLIC \"${CMAKE_CURRENT_SOURCE_DIR}/vendor/sqlite3\")\n";
        cmake << "target_compile_definitions(cfire_sqlite3 PRIVATE SQLITE_DQS=0 SQLITE_ENABLE_FTS5=1 SQLITE_ENABLE_JSON1=1 SQLITE_ENABLE_RTREE=1 SQLITE_ENABLE_MATH_FUNCTIONS=1)\n\n";
    }
    if (plan.use_vendored_simdjson) {
        cmake << "add_library(cfire_simdjson STATIC \"${CMAKE_CURRENT_SOURCE_DIR}/vendor/simdjson/simdjson.cpp\")\n";
        cmake << "target_include_directories(cfire_simdjson PUBLIC \"${CMAKE_CURRENT_SOURCE_DIR}/vendor/simdjson\")\n";
        cmake << "target_compile_definitions(cfire_simdjson PUBLIC SIMDJSON_DEVELOPMENT_CHECKS=0)\n\n";
    }
    if (plan.use_vendored_stb) {
        cmake << "add_library(cfire_stb STATIC \"${CMAKE_CURRENT_SOURCE_DIR}/vendor/stb/stb_cfire.cpp\")\n";
        cmake << "target_include_directories(cfire_stb PUBLIC \"${CMAKE_CURRENT_SOURCE_DIR}/vendor/stb\")\n\n";
    }
    std::vector<std::string> emitted_rt_targets;
    for (const auto& ar_id : plan.runtime_archives) {
        const auto* spec = find_runtime_archive_spec(ar_id);
        if (!spec || spec->wasm_only) continue;
        std::string srcs;
        std::vector<std::string> objc_srcs;
        for (const auto& u : spec->units) {
            if (u.wasm_only || u.lang == RuntimeArchiveLang::Swift || u.lang == RuntimeArchiveLang::Metal) continue;
            if (!u.apple_only && !u.ios_only && !u.macos_only) {
                if (!srcs.empty()) srcs += " ";
                srcs += std::format("\"${{CMAKE_CURRENT_SOURCE_DIR}}/{}\"", u.rel_path);
            } else if (u.apple_only && u.lang == RuntimeArchiveLang::ObjCxx) {
                objc_srcs.push_back(std::string(u.rel_path));
            }
        }
        if (srcs.empty() && objc_srcs.empty()) continue;
        std::string tgt = "cfire_rt_" + std::string(spec->id);
        emitted_rt_targets.push_back(tgt);
        cmake << std::format("add_library({} STATIC {})\n", tgt, srcs);
        if (!objc_srcs.empty()) {
            cmake << "if (APPLE)\n";
            cmake << "    enable_language(OBJCXX)\n";
            for (const auto& osrc : objc_srcs) {
                cmake << std::format("    target_sources({} PRIVATE \"${{CMAKE_CURRENT_SOURCE_DIR}}/{}\")\n", tgt, osrc);
                cmake << std::format("    set_source_files_properties(\"${{CMAKE_CURRENT_SOURCE_DIR}}/{}\" PROPERTIES LANGUAGE OBJCXX COMPILE_OPTIONS \"-fobjc-arc\")\n", osrc);
            }
            cmake << "endif()\n";
        }
        cmake << std::format("target_include_directories({} PUBLIC \"${{CMAKE_CURRENT_SOURCE_DIR}}\"", tgt);
        for (std::string_view sub : spec->extra_include_subdirs) {
            cmake << std::format(" \"${{CMAKE_CURRENT_SOURCE_DIR}}/{}\"", sub);
        }
        cmake << ")\n";
        for (std::string_view def : spec->always_defines) {
            std::string d = def.starts_with("-D") ? std::string(def.substr(2)) : std::string(def);
            cmake << std::format("target_compile_definitions({} PRIVATE \"{}\")\n", tgt, d);
        }
        for (std::string_view fdef : spec->forwarded_defines) {
            if (std::find(plan.cflags.begin(), plan.cflags.end(), fdef) != plan.cflags.end()) {
                std::string d = fdef.starts_with("-D") ? std::string(fdef.substr(2)) : std::string(fdef);
                cmake << std::format("target_compile_definitions({} PRIVATE \"{}\")\n", tgt, d);
            }
        }
        if (spec->id == "sqlite" && plan.use_vendored_sqlite3) {
            cmake << std::format("target_link_libraries({} PRIVATE cfire_sqlite3)\n", tgt);
        }
        if (spec->id == "json" && plan.use_vendored_simdjson) {
            cmake << std::format("target_link_libraries({} PRIVATE cfire_simdjson)\n", tgt);
        }
        cmake << "if (CMAKE_CXX_COMPILER_ID MATCHES \"Clang|AppleClang\")\n";
        cmake << std::format("    target_compile_options({} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=c++2b>)\n", tgt);
        cmake << "endif()\n\n";
    }
    cmake << std::format("add_executable(app {})\n", main_src);
    if (is_c11) {
        cmake << "if (CMAKE_C_COMPILER_ID MATCHES \"Clang|AppleClang|GNU\")\n";
        cmake << "    target_compile_options(app PRIVATE $<$<COMPILE_LANGUAGE:C>:-std=c11 -fwrapv>)\n";
        cmake << "endif()\n";
    } else {
        cmake << "if (CMAKE_CXX_COMPILER_ID MATCHES \"Clang|AppleClang\")\n";
        cmake << "    target_compile_options(app PRIVATE -std=c++2b";
        if (plan.uses_objc) cmake << " -fobjc-arc";
        cmake << ")\n";
        cmake << "endif()\n";
    }
    cmake << "target_include_directories(app PRIVATE \"${CMAKE_CURRENT_SOURCE_DIR}\")\n";
    cmake << "target_compile_definitions(app PRIVATE SIMDJSON_DEVELOPMENT_CHECKS=0)\n";
    for (const auto& cf_flag : plan.cflags) {
        if (cf_flag == "-DSIMDJSON_DEVELOPMENT_CHECKS=0" ||
            cf_flag.starts_with("-DCFIRE_APP_ICON_PATH")) {
            continue;
        }
        if (cf_flag == "-DCFIRE_RELEASE_BUILD=1") {
            cmake << "target_compile_definitions(app PRIVATE \"$<$<NOT:$<CONFIG:Debug>>:CFIRE_RELEASE_BUILD=1>\")\n";
            continue;
        }
        if (cf_flag.starts_with("-D") && cf_flag.size() > 2) {
            std::string def = dep_strip_quotes(cf_flag.substr(2));
            if (def.find('"') == std::string::npos && def.find('\\') == std::string::npos) {
                cmake << std::format("target_compile_definitions(app PRIVATE \"{}\")\n", def);
            }
        }
    }
    cmake << "target_link_libraries(app PRIVATE Threads::Threads)\n";
    cmake << "if (UNIX AND NOT APPLE)\n";
    cmake << "    target_link_libraries(app PRIVATE ${CMAKE_DL_LIBS} m)\n";
    cmake << "endif()\n";
    for (const auto& tgt : emitted_rt_targets) {
        cmake << std::format("target_link_libraries(app PRIVATE {})\n", tgt);
    }
    for (std::size_t i = 0; i < plan.pkg_config_deps.size(); ++i) {
        cmake << std::format("target_link_libraries(app PRIVATE PkgConfig::DEP_{})\n", i);
    }
    if (plan.use_vendored_sqlite3) {
        cmake << "target_link_libraries(app PRIVATE cfire_sqlite3)\n";
    }
    if (plan.use_vendored_simdjson) {
        cmake << "target_link_libraries(app PRIVATE cfire_simdjson)\n";
    }
    if (plan.use_vendored_stb) {
        cmake << "target_link_libraries(app PRIVATE cfire_stb)\n";
    }
    for (const auto& dep : plan.external_deps) {
        cmake << std::format("target_link_libraries(app PRIVATE {})\n", dep.name);
    }
    for (std::size_t i = 0; i < plan.ldflags.size(); ++i) {
        std::string flag = dep_strip_quotes(plan.ldflags[i]);
        if (flag.find("libcfire_sqlite3.a") != std::string::npos ||
            flag.find("libcfire_simdjson.a") != std::string::npos ||
            flag.find("libcfire_stb.a") != std::string::npos ||
            flag.find("libcfire_") != std::string::npos ||
            flag == "-pthread" || flag == "-lpthread" || flag == "-ldl" || flag == "-lm") {
            continue;
        }
        if (flag == "-isysroot") {
            if (i + 1 < plan.ldflags.size()) ++i;
            continue;
        }
        if (flag == "-framework") {
            if (i + 1 < plan.ldflags.size()) {
                cmake << std::format("target_link_libraries(app PRIVATE \"-Wl,-framework,{}\")\n",
                                     dep_strip_quotes(plan.ldflags[++i]));
            }
            continue;
        }
        cmake << std::format("target_link_libraries(app PRIVATE \"{}\")\n", flag);
    }
    return cmake.str();
}

[[nodiscard]] CFIRE_BUILDSYS_INLINE auto eject_cmake(
    const std::filesystem::path& cf_file,
    const std::filesystem::path& runtime_dir,
    const std::filesystem::path& out_dir,
    const std::vector<std::string>& extra_pkg_configs,
    const std::vector<std::string>& extra_defines
) -> std::expected<std::string, std::string> {
    auto res = analyze_and_emit_impl(
        cf_file, runtime_dir, true, false, "", "", "auto", "auto", false, nullptr, {}, extra_pkg_configs, {}, extra_defines, /*allow_c11=*/true);
    if (!res) return std::unexpected(res.error());
    auto [emitted_code, plan] = std::move(*res);
    const bool is_c11 = (plan.resolved_backend == "c") && !plan.uses_objc;

    std::filesystem::create_directories(out_dir);
    {
        const char* main_src = plan.uses_objc ? "main.mm" : (is_c11 ? "main.c" : "main.cpp");
        std::ofstream out(out_dir / main_src, std::ios::binary | std::ios::trunc);
        out << emitted_code;
    }
    for (const char* hdr : {"cfire_abi.h", "cfire_c11_rt.h", "cfire_web_host.h", "cfire_prelude.hpp", "cfire_test_runtime.hpp", "cfire_core_stdlib.hpp"}) {
        std::error_code ec;
        std::filesystem::copy_file(runtime_dir / hdr, out_dir / hdr,
            std::filesystem::copy_options::overwrite_existing, ec);
    }
    for (const char* sub : {"core", "abi", "src", "vendor", "detail", "apple"}) {
        std::error_code ec;
        if (std::filesystem::exists(runtime_dir / sub, ec)) {
            std::filesystem::copy(runtime_dir / sub, out_dir / sub,
                std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing, ec);
        }
    }

    std::filesystem::path cf_dir = std::filesystem::absolute(cf_file).parent_path();
    for (const auto& dep : plan.external_deps) {
        if (!dep.source.empty()) {
            std::filesystem::path src_dir = dep.source.starts_with("/") ? std::filesystem::path(dep.source) : (cf_dir / dep.source);
            if (std::filesystem::exists(src_dir)) {
                std::filesystem::path dest_vendor = out_dir / "vendor" / dep.name;
                std::error_code ec;
                std::filesystem::create_directories(dest_vendor, ec);
                std::filesystem::copy(src_dir, dest_vendor,
                    std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing, ec);
            }
        }
    }

    std::string cmake_text = generate_cmake_content(plan);
    std::ofstream cm_out(out_dir / "CMakeLists.txt", std::ios::binary | std::ios::trunc);
    cm_out << cmake_text;
    return is_c11 ? std::string("c") : std::string("cpp");
}

#endif // !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_BUILDSYS_IMPL)
#undef CFIRE_BUILDSYS_INLINE

} // namespace cfire::build
