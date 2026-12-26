// src/cli/build_commands.cpp — Translation Unit for `clean`, `emit-cpp`, `build`, `run`, `test`, `bench`, `eject`

#include "../build/apple_bundle.hpp"
#include "../build/binary_cache.hpp"
#include "../build/clean.hpp"
#include "../build/package_loader.hpp"
#include "../build/probe_cache.hpp"
#include "../build/process_watchdog.hpp"
#include "../build/tasks.hpp"
#include "../build/test_cache.hpp"
#include "../buildsys.hpp"
#include "common_args.hpp"
#include "dispatch.hpp"
#include "usage.hpp"
#include "../codegen.hpp"
#include "../frontend/display_path.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#if __has_include(<print>)
#include <print>
#endif
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace cfire::cli {

namespace {

struct ScopedProcessEnvGuard {
    std::vector<std::pair<std::string, std::optional<std::string>>> saved{};

    explicit ScopedProcessEnvGuard(const std::vector<std::pair<std::string, std::string>>& overrides) {
        saved.reserve(overrides.size());
        for (const auto& [k, v] : overrides) {
            const char* cur = std::getenv(k.c_str());
            saved.emplace_back(k, cur ? std::optional<std::string>(cur) : std::nullopt);
            cfire::build::set_process_env(k.c_str(), v);
        }
    }
    ~ScopedProcessEnvGuard() {
        for (auto it = saved.rbegin(); it != saved.rend(); ++it) {
            if (it->second.has_value()) {
                cfire::build::set_process_env(it->first.c_str(), *it->second);
            } else {
                cfire::build::unset_process_env(it->first.c_str());
            }
        }
    }
    ScopedProcessEnvGuard(const ScopedProcessEnvGuard&) = delete;
    ScopedProcessEnvGuard& operator=(const ScopedProcessEnvGuard&) = delete;
};

struct ScopedDefaultEnvGuard {
    std::vector<std::string> set_keys{};

    explicit ScopedDefaultEnvGuard(const std::vector<std::pair<std::string, std::string>>& defaults) {
        set_keys.reserve(defaults.size());
        for (const auto& [k, v] : defaults) {
            if (k.empty()) continue;
            if (std::getenv(k.c_str()) != nullptr) continue; // Process env takes precedence over RunEnv defaults
            cfire::build::set_process_env(k.c_str(), v);
            set_keys.push_back(k);
        }
    }
    ~ScopedDefaultEnvGuard() {
        for (auto it = set_keys.rbegin(); it != set_keys.rend(); ++it) {
            cfire::build::unset_process_env(it->c_str());
        }
    }
    ScopedDefaultEnvGuard(const ScopedDefaultEnvGuard&) = delete;
    ScopedDefaultEnvGuard& operator=(const ScopedDefaultEnvGuard&) = delete;
};

struct ScopedCwdGuard {
    std::filesystem::path saved{};
    bool active{false};

    [[nodiscard]] auto enter(const std::string& raw_dir) -> std::expected<void, std::string> {
        if (raw_dir.empty()) return {};
        std::error_code ec;
        std::filesystem::path target(raw_dir);
        if (!std::filesystem::is_directory(target, ec) || ec) {
            return std::unexpected(std::format("error: RunWorkDir '{}' does not exist or is not a directory", raw_dir));
        }
        auto cur = std::filesystem::current_path(ec);
        if (ec) {
            return std::unexpected(std::format("error: could not query current working directory: {}", ec.message()));
        }
        std::filesystem::current_path(target, ec);
        if (ec) {
            return std::unexpected(std::format("error: could not switch to RunWorkDir '{}': {}", raw_dir, ec.message()));
        }
        saved = std::move(cur);
        active = true;
        return {};
    }
    ~ScopedCwdGuard() {
        if (active) {
            std::error_code ec;
            std::filesystem::current_path(saved, ec);
        }
    }
    ScopedCwdGuard() = default;
    ScopedCwdGuard(const ScopedCwdGuard&) = delete;
    ScopedCwdGuard& operator=(const ScopedCwdGuard&) = delete;
};

[[nodiscard]] inline auto maybe_codesign_cli_output(
    const cfire::build::BuildPlan& plan,
    const std::filesystem::path& bin_path,
    const CommonCliArgs& args,
    const std::filesystem::path& manifest_dir = {},
    const cfire::build::ExecutableSpec* exe_spec = nullptr
) -> std::expected<void, std::string> {
    if (plan.is_ios || !plan.macos_app_bundle.empty() || plan.target_triple.starts_with("wasm")) return {};
    if (bin_path.extension() == ".app" || bin_path.extension() == ".ipa" || bin_path.extension() == ".wasm" ||
        bin_path.extension() == ".html" || bin_path.extension() == ".exe") {
        return {};
    }
    const std::string eff_identity = !args.sign_identity.empty()
        ? args.sign_identity
        : (exe_spec && !exe_spec->sign_identity.empty() ? exe_spec->sign_identity : plan.sign_identity);
    if (eff_identity.empty()) return {};
    const std::string eff_identifier = !args.sign_identifier.empty()
        ? args.sign_identifier
        : (exe_spec && !exe_spec->sign_identifier.empty()
            ? exe_spec->sign_identifier
            : (!plan.sign_identifier.empty()
                ? plan.sign_identifier
                : (!plan.bundle_id.empty()
                    ? plan.bundle_id
                    : (exe_spec && !exe_spec->bundle_id.empty() ? exe_spec->bundle_id : bin_path.stem().string()))));
    const bool eff_has_req = (exe_spec && exe_spec->has_sign_required) || plan.has_sign_required;
    const bool eff_req_val = (exe_spec && exe_spec->has_sign_required) ? exe_spec->sign_required : plan.sign_required;
    const bool eff_required = eff_has_req
        ? eff_req_val
        : (args.explicit_release || !args.sign_identity.empty());
    std::string eff_entitlements = !args.entitlements.empty()
        ? args.entitlements
        : (exe_spec && !exe_spec->entitlements.empty() ? exe_spec->entitlements : plan.entitlements);
    if (!eff_entitlements.empty()) {
        std::error_code ec;
        std::filesystem::path ep(eff_entitlements);
        if (ep.is_relative() && !std::filesystem::exists(ep, ec) && !manifest_dir.empty()) {
            auto cand = manifest_dir / ep;
            if (std::filesystem::exists(cand, ec)) eff_entitlements = cand.string();
        }
    }
    return cfire::build::codesign_macos_cli_binary(bin_path, eff_identity, eff_identifier, eff_entitlements, eff_required);
}

struct MergedTestConfig {
    std::filesystem::path suite_file{};
    std::filesystem::path manifest_dir{};
    std::string spec_name{};
    std::string filter{};
    std::string backend{};
    std::string fuzz_runs{};
    std::string fuzz_seed{};
    std::string bench_time{};
    std::uint64_t timeout_sec{0};
    std::uint64_t mem_limit_mb{0};
    bool sanitize = false;
    bool use_release = false;
    bool use_debug = false;
    std::vector<std::string> user_args{};
    std::vector<std::pair<std::string, std::string>> named_args{};
    std::vector<std::pair<std::string, std::string>> env{};
    std::string work_dir{};
    std::vector<std::string> inputs{};
    std::vector<std::string> extra_link_libs{};
    std::vector<std::string> extra_includes{};
    std::vector<std::string> extra_pkg_configs{};
    std::vector<std::string> extra_defines{};

    [[nodiscard]] auto to_exec_args(const CommonCliArgs& args) const -> std::vector<std::string> {
        std::vector<std::string> out;
        if (args.json_mode) out.emplace_back("--cfire-test-json");
        if (args.bench_mode) out.emplace_back("--cfire-bench");
        if (!filter.empty()) out.emplace_back(std::format("--cfire-test-filter={}", filter));
        if (!fuzz_runs.empty()) out.emplace_back(std::format("--cfire-fuzz-runs={}", fuzz_runs));
        if (!fuzz_seed.empty()) out.emplace_back(std::format("--cfire-seed={}", fuzz_seed));
        if (!bench_time.empty()) out.emplace_back(std::format("--cfire-bench-time={}", bench_time));
        for (const auto& [k, v] : named_args) {
            out.emplace_back(std::format("--cfire-arg={}={}", k, v));
        }
        for (const auto& ua : user_args) {
            out.push_back(ua);
        }
        return out;
    }

    [[nodiscard]] auto to_cache_inputs(bool bench_mode) const -> cfire::build::TestCacheInputs {
        cfire::build::TestCacheInputs ci;
        ci.user_args = user_args;
        ci.named_args = named_args;
        ci.env = env;
        ci.inputs_patterns = inputs;
        ci.inputs_base_dir = manifest_dir;
        ci.fuzz_runs = fuzz_runs;
        ci.fuzz_seed = fuzz_seed;
        ci.bench_mode = bench_mode;
        ci.bench_time_ms = bench_time;
        return ci;
    }
};

[[nodiscard]] inline auto make_merged_test_config(
    const CommonCliArgs& args,
    std::filesystem::path suite_file,
    std::filesystem::path manifest_dir,
    const cfire::build::TestSpec* spec
) -> MergedTestConfig {
    MergedTestConfig cfg;
    cfg.suite_file = std::move(suite_file);
    cfg.manifest_dir = std::move(manifest_dir);
    cfg.extra_link_libs = args.extra_link_libs;
    cfg.extra_includes = args.extra_includes;
    cfg.extra_pkg_configs = args.extra_pkg_configs;
    cfg.extra_defines = args.extra_defines;
    cfg.filter = args.filter_pattern;
    cfg.fuzz_runs = args.fuzz_runs_arg;
    cfg.fuzz_seed = args.fuzz_seed_arg;
    cfg.bench_time = args.bench_time_arg;
    cfg.timeout_sec = args.bench_mode ? 0 : 30;
    cfg.mem_limit_mb = args.bench_mode ? 0 : 1024;
    cfg.sanitize = args.sanitize;
    cfg.use_release = args.explicit_release;
    cfg.use_debug = args.explicit_debug;
    cfg.user_args = args.run_args;

    std::unordered_set<std::string> cli_keys;
    for (const auto& [k, _] : args.test_named_args) {
        cli_keys.insert(k);
    }

    if (spec) {
        cfg.spec_name = spec->name;
        if (cfg.filter.empty()) cfg.filter = spec->filter;
        if (args.backend == "auto" && !spec->backend.empty()) cfg.backend = spec->backend;
        if (cfg.fuzz_runs.empty() && spec->fuzz_runs > 0) cfg.fuzz_runs = std::to_string(spec->fuzz_runs);
        if (cfg.fuzz_seed.empty() && spec->seed > 0) cfg.fuzz_seed = std::to_string(spec->seed);
        if (cfg.bench_time.empty() && spec->bench_time_ms > 0) cfg.bench_time = std::to_string(spec->bench_time_ms);
        if (spec->timeout_sec.has_value()) cfg.timeout_sec = *spec->timeout_sec;
        if (spec->mem_limit_mb.has_value()) cfg.mem_limit_mb = *spec->mem_limit_mb;
        if (!cfg.sanitize && spec->sanitize.value_or(false)) cfg.sanitize = true;
        if (!cfg.use_release && !cfg.use_debug && spec->release.value_or(false)) cfg.use_release = true;
        if (!args.has_explicit_user_args && !spec->args.empty()) cfg.user_args = spec->args;
        for (const auto& [k, vals] : spec->params) {
            if (cli_keys.contains(k)) continue;
            for (const auto& v : vals) cfg.named_args.emplace_back(k, v);
        }
        cfg.env = spec->env;
        if (!spec->work_dir.empty()) {
            std::filesystem::path wp(spec->work_dir);
            cfg.work_dir = (wp.is_relative() && !cfg.manifest_dir.empty()) ? (cfg.manifest_dir / wp).lexically_normal().string() : spec->work_dir;
        }
        cfg.inputs = spec->inputs;
        cfg.extra_link_libs.insert(cfg.extra_link_libs.end(), spec->libraries.begin(), spec->libraries.end());
        cfg.extra_link_libs.insert(cfg.extra_link_libs.end(), spec->link_libs.begin(), spec->link_libs.end());
        for (const auto& inc : spec->includes) {
            std::filesystem::path ip(inc);
            cfg.extra_includes.push_back((ip.is_relative() && !cfg.manifest_dir.empty()) ? (cfg.manifest_dir / ip).string() : inc);
        }
        cfg.extra_pkg_configs.insert(cfg.extra_pkg_configs.end(), spec->pkg_config.begin(), spec->pkg_config.end());
        cfg.extra_defines.insert(cfg.extra_defines.end(), spec->defines.begin(), spec->defines.end());
    }
    for (const auto& [k, v] : args.test_named_args) {
        cfg.named_args.emplace_back(k, v);
    }
    if (args.timeout_sec.has_value()) cfg.timeout_sec = *args.timeout_sec;
    if (args.mem_limit_mb.has_value()) cfg.mem_limit_mb = *args.mem_limit_mb;
    return cfg;
}

[[nodiscard]] inline auto find_matching_build_test_specs(
    const std::filesystem::path& suite_file
) -> std::pair<std::filesystem::path, std::vector<cfire::build::TestSpec>> {
    std::error_code ec;
    const auto canon_suite = cfire::build::canonical_or_abs_path(suite_file);
    auto cur = canon_suite.parent_path();
    for (int depth = 0; depth < 8 && !cur.empty(); ++depth) {
        auto bcf = cur / "build.cf";
        if (std::filesystem::is_regular_file(bcf, ec) && !ec) {
            auto parsed = cfire::build::parse_build_cf(bcf);
            if (!parsed || parsed->tests.empty()) return {};
            std::vector<cfire::build::TestSpec> matches;
            for (const auto& ts : parsed->tests) {
                if (ts.entry.empty() || ts.entry == ".") continue;
                std::filesystem::path ep(ts.entry);
                if (ep.is_relative()) ep = cur / ep;
                if (cfire::build::canonical_or_abs_path(ep) == canon_suite) {
                    matches.push_back(ts);
                }
            }
            if (!matches.empty()) return {cur, std::move(matches)};
            return {};
        }
        if (cur == cur.parent_path()) break;
        cur = cur.parent_path();
    }
    return {};
}

[[nodiscard]] inline auto resolve_test_entry_path(
    const std::filesystem::path& manifest_dir,
    const std::string& raw_entry
) -> std::expected<std::filesystem::path, std::string> {
    std::filesystem::path ep = raw_entry.empty() ? std::filesystem::path(".") : std::filesystem::path(raw_entry);
    if (ep.is_relative()) ep = manifest_dir / ep;
    std::error_code ec;
    if (std::filesystem::is_regular_file(ep, ec) && !ec) {
        return ep;
    }
    if (std::filesystem::is_directory(ep, ec) && !ec) {
        auto cand = ep / "main_test.cf";
        if (std::filesystem::is_regular_file(cand, ec) && !ec) return cand;
        std::vector<std::filesystem::path> test_cfs;
        for (const auto& de : std::filesystem::directory_iterator(ep, ec)) {
            if (!de.is_regular_file(ec) || de.path().extension() != ".cf") continue;
            if (de.path().filename().string().ends_with("_test.cf")) test_cfs.push_back(de.path());
        }
        std::sort(test_cfs.begin(), test_cfs.end());
        if (!test_cfs.empty()) return test_cfs.front();
        if (std::filesystem::is_regular_file(ep / "main.cf", ec)) return ep / "main.cf";
    }
    return std::unexpected(std::format("error: build.Test entry '{}' not found", ep.string()));
}

} // namespace

auto run_build_commands(std::string_view sub, int argc, char** argv, const std::filesystem::path& runtime_dir) -> int {
    if (sub == "clean") {
        bool clean_cache = false;
        bool clean_all = false;
        bool dry_run = false;
        bool json_mode = false;
        std::vector<std::string> clean_members;
        std::filesystem::path target_dir;
        bool saw_dir = false;
        for (int i = 2; i < argc; ++i) {
            std::string_view arg = argv[i];
            if (arg == "--cache") {
                clean_cache = true;
            } else if (arg == "--all") {
                clean_all = true;
            } else if (arg == "--dry-run") {
                dry_run = true;
            } else if (arg == "--json") {
                json_mode = true;
            } else if (arg == "--member" && i + 1 < argc) {
                clean_members.emplace_back(argv[++i]);
            } else if (arg.starts_with("--member=")) {
                clean_members.emplace_back(arg.substr(9));
            } else if (arg.starts_with("-")) {
                std::println(stderr, "error: unknown flag '{}' for 'cfire clean' (expected --cache, --all, --dry-run, --json, --member)", arg);
                return 2;
            } else if (!saw_dir) {
                target_dir = arg;
                saw_dir = true;
            } else {
                std::println(stderr, "error: unexpected argument '{}' for 'cfire clean'", arg);
                return 2;
            }
        }
        if (!clean_cache || clean_all || saw_dir || !clean_members.empty()) {
            if (auto ws_rc = cfire::build::try_run_workspace_fanout(
                    "clean", saw_dir ? target_dir : std::filesystem::path("."), clean_members, argc, argv, runtime_dir, false)) {
                return *ws_rc;
            }
        }
        cfire::build::CleanOptions opts;
        opts.clean_project = clean_all || !clean_cache || saw_dir;
        opts.clean_cache = clean_all || clean_cache;
        opts.dry_run = dry_run;
        opts.json = json_mode;
        opts.has_explicit_target = saw_dir;
        opts.target_path = saw_dir ? target_dir : std::filesystem::path{};
        opts.runtime_dir = runtime_dir;

        auto rep = cfire::build::run_clean(opts);
        if (json_mode) {
            std::println("{}", cfire::build::format_clean_report_json(rep));
        } else {
            const char* verb = dry_run ? "Would remove" : "Removed";
            for (const auto& item : rep.removed) {
                std::println("  {} {} ({} bytes)", verb, item.path, item.bytes);
            }
            for (const auto& sk : rep.skipped) {
                std::println(stderr, "error: skipped '{}': {}", sk.path, sk.reason);
            }
            if (rep.ok) {
                std::println("✓ Cleaned ({} {} entries, {} bytes{})",
                    rep.entries_removed,
                    dry_run ? "planned" : "removed",
                    rep.bytes_freed,
                    dry_run ? ", dry run" : "");
            } else {
                std::println(stderr, "✗ Clean aborted or partially skipped ({} entries processed)", rep.entries_removed);
            }
        }
        return rep.ok ? 0 : 1;
    }

    cfire::cli::CommonCliArgs args;
    if (auto err = cfire::cli::parse_common_cli_args(sub, argc, argv, args)) {
        return *err;
    }

    if (sub == "task") {
        return cfire::build::run_task_command(
            args.target,
            args.build_target_filter,
            args.run_args,
            runtime_dir,
            args.target_triple,
            args.list_only,
            args.dry_run,
            args.force
        );
    }

    if (sub == "emit-cpp" || sub == "emit-ir") {
        auto res = (sub == "emit-ir")
            ? cfire::build::analyze_and_emit_ir(
                args.target, runtime_dir, false, false, args.target_triple, args.sysroot,
                args.web_profile, args.subsystem, args.sanitize,
                args.extra_link_libs, args.extra_pkg_configs, args.extra_includes, args.extra_defines,
                args.ir_stage
              )
            : cfire::build::analyze_and_emit(
                args.target, runtime_dir, false, false, args.target_triple, args.sysroot,
                args.web_profile, args.subsystem, args.sanitize,
                args.extra_link_libs, args.extra_pkg_configs, args.extra_includes, args.extra_defines
              );
        if (!res) {
            std::println(stderr, "{}", res.error());
            return 1;
        }
        for (const auto& w : res->second.warnings) {
            std::println(stderr, "{}", w);
        }
        std::print("{}", res->first);
        return 0;
    }

    if (sub == "build") {
        if (auto ws_rc = cfire::build::try_run_workspace_fanout(
                sub, args.target, args.members, argc, argv, runtime_dir, true)) {
            return *ws_rc;
        }
        if (args.target.filename() == "build.cf") {
            auto parsed = cfire::build::parse_build_cf(args.target, args.target_triple);
            if (!parsed) {
                std::println(stderr, "error parsing build.cf: {}", parsed.error());
                return 1;
            }
            if (parsed->executables.empty()) {
                std::println(stderr, "error: no executables declared in {}", args.target.string());
                return 1;
            }

            bool build_all = args.build_target_filter.empty() || args.build_target_filter == "all";
            bool matched_any = false;
            bool has_var_name_match = false;
            if (!build_all) {
                for (const auto& exe : parsed->executables) {
                    if (exe.var_name == args.build_target_filter) {
                        has_var_name_match = true;
                        break;
                    }
                }
            }

            for (const auto& exe : parsed->executables) {
                if (!build_all) {
                    bool matches = has_var_name_match
                        ? (exe.var_name == args.build_target_filter)
                        : (exe.name == args.build_target_filter || exe.app_name == args.build_target_filter);
                    if (!matches) continue;
                }
                matched_any = true;

                std::vector<std::string> active_targets = exe.targets;
                if (!args.target_triple.empty()) {
                    active_targets = { args.target_triple };
                }

                std::filesystem::path entry_file = exe.entry;
                if (entry_file.is_relative()) {
                    entry_file = args.target.parent_path() / entry_file;
                }

                for (const auto& tgt : active_targets) {
                    bool is_wasm_standalone_tgt = cfire::build::is_wasm_standalone_triple(tgt);
                    bool is_wasm_target = is_wasm_standalone_tgt || (tgt == "wasm" || tgt == "web" || tgt.starts_with("wasm32"));
                    std::string effective_triple = is_wasm_standalone_tgt
                        ? "wasm32-unknown-unknown"
                        : (is_wasm_target ? "wasm32-unknown-emscripten" : (tgt == "native" ? "" : tgt));
                    std::string effective_profile = is_wasm_target ? (!args.web_profile.empty() && args.web_profile != "auto" ? args.web_profile : (exe.web_profile.empty() ? (exe.subsystem == "gui" ? "canvas" : "auto") : exe.web_profile)) : args.web_profile;
                    std::string effective_subsystem = !args.subsystem.empty() && args.subsystem != "auto" ? args.subsystem : (exe.subsystem.empty() ? "auto" : exe.subsystem);
                    std::string effective_app_name = !args.app_name_override.empty() ? args.app_name_override : exe.app_name;
                    std::string effective_bundle_id = !args.bundle_id_override.empty() ? args.bundle_id_override : exe.bundle_id;
                    std::string effective_icon = !args.icon_path_override.empty() ? args.icon_path_override : exe.icon;

                    std::filesystem::path out_bin_path;
                    if (!args.custom_output_path.empty()) {
                        out_bin_path = args.custom_output_path;
                    } else {
                        std::filesystem::path base_out_dir = exe.out_dir.empty() ? args.target.parent_path() : (args.target.parent_path() / exe.out_dir);
                        if (is_wasm_standalone_tgt) {
                            out_bin_path = base_out_dir / (exe.name + ".wasm");
                        } else if (is_wasm_target) {
                            out_bin_path = base_out_dir / (exe.name + ".html");
                        } else {
                            std::error_code ec;
                            auto candidate = base_out_dir / exe.name;
                            if (std::filesystem::is_directory(candidate, ec)) {
                                out_bin_path = candidate / exe.name;
                            } else {
                                out_bin_path = candidate;
                            }
                            if (cfire::build::is_windows_target(effective_triple) && out_bin_path.extension() != ".exe") {
                                out_bin_path += ".exe";
                            }
                        }
                    }

                    std::error_code ec;
                    std::filesystem::create_directories(out_bin_path.parent_path(), ec);

                    auto plan = [&]() {
                        const std::string saved_exe_ovr = cfire::build::g_build_exe_override;
                        cfire::build::g_build_exe_override = exe.var_name.empty() ? exe.name : exe.var_name;
                        auto p = cfire::build::build_native(
                            entry_file,
                            runtime_dir,
                            out_bin_path,
                            false,
                            args.sanitize,
                            effective_triple,
                            args.sysroot,
                            args.extra_link_libs,
                            args.extra_includes,
                            effective_profile,
                            effective_subsystem,
                            effective_app_name,
                            effective_bundle_id,
                            effective_icon,
                            args.extra_pkg_configs,
                            args.extra_defines
                        );
                        cfire::build::g_build_exe_override = saved_exe_ovr;
                        return p;
                    }();
                    if (!plan) {
                        std::println(stderr, "error building target '{}' for executable '{}':\n{}",
                            tgt, exe.name, plan.error());
                        return 1;
                    }
                    if (!is_wasm_target && !plan->is_ios) {
                        if (auto sr = maybe_codesign_cli_output(*plan, out_bin_path, args, args.target.parent_path(), &exe); !sr) {
                            std::println(stderr, "{}", sr.error());
                            return 1;
                        }
                    }
                    if (!exe.post_build.empty()) {
                        if (auto pbr = cfire::build::run_post_build_hooks(
                                *parsed, exe, args.target.parent_path(), out_bin_path, runtime_dir, effective_triple, args.dry_run); !pbr) {
                            std::println(stderr, "{}", pbr.error());
                            return 1;
                        }
                    }

                    if (is_wasm_target) {
                        std::println("✓ Built WebAssembly: {} (profile={})", out_bin_path.string(), plan->web_profile);
                    } else if (plan->is_ios) {
                        std::println("✓ Built iOS App Bundle: {} (target={})", plan->ios_app_bundle, plan->target_triple);
                        if (!plan->ios_ipa_path.empty()) {
                            std::println("✓ Created iOS IPA: {}", plan->ios_ipa_path);
                        }
                    } else {
                        std::string bundle_info = plan->macos_app_bundle.empty() ? "" : std::format(" -> {}", plan->macos_app_bundle);
                        std::println("✓ Built Native {}: {}{}",
                            plan->subsystem == "gui" ? "App" : "Binary",
                            out_bin_path.string(),
                            bundle_info);
                    }
                    for (const auto& note : plan->portable_notes) {
                        std::println(stderr, "note: {}", note);
                    }
                }
            }

            if (!matched_any) {
                std::println(stderr, "error: executable '{}' not found in {}", args.build_target_filter, args.target.string());
                return 1;
            }
            return 0;
        }

        std::string out_bin;
        if (!args.custom_output_path.empty()) {
            out_bin = args.custom_output_path;
        } else {
            out_bin = args.target.parent_path().filename().string();
            if (out_bin.empty() || out_bin == ".") out_bin = "cfire_app";
            std::error_code ec;
            if (std::filesystem::is_directory(out_bin, ec)) {
                out_bin = (std::filesystem::path(out_bin) / args.target.stem().string()).string();
            }
        }
        if (cfire::build::is_windows_target(args.target_triple)) {
            if (!out_bin.ends_with(".exe")) out_bin += ".exe";
        }
        if (args.target_triple.starts_with("wasm")) {
            if (!args.screenshot_path.empty() || args.print_data_dir || args.expect_alive_sec > 0.0) {
                std::println(stderr, "error: --expect-alive, --screenshot, and --print-data-dir are currently supported only with `cfire run --ios`");
                return 2;
            }
            if (cfire::build::is_wasm_standalone_triple(args.target_triple)) {
                if (!out_bin.ends_with(".wasm")) {
                    out_bin += ".wasm";
                }
            } else if (!out_bin.ends_with(".html") && !out_bin.ends_with(".js")) {
                out_bin += ".html";
            }
        }
        auto plan = cfire::build::build_native(
            args.target,
            runtime_dir,
            out_bin,
            false,
            args.sanitize,
            args.target_triple,
            args.sysroot,
            args.extra_link_libs,
            args.extra_includes,
            args.web_profile,
            args.subsystem,
            args.app_name_override,
            args.bundle_id_override,
            args.icon_path_override,
            args.extra_pkg_configs,
            args.extra_defines
        );
        if (!plan) {
            std::println(stderr, "{}", plan.error());
            return 1;
        }
        if (auto sr = maybe_codesign_cli_output(*plan, out_bin, args, plan->manifest_dir); !sr) {
            std::println(stderr, "{}", sr.error());
            return 1;
        }
        for (const auto& note : plan->portable_notes) {
            std::println(stderr, "note: {}", note);
        }
        std::string target_info = plan->target_triple.empty() ? "" : std::format(", target={}", plan->target_triple);
        std::println("✓ Built {} (generated {}, pch={}, sanitize={}{})",
            out_bin, plan->generated_cpp, plan->used_pch, plan->sanitized, target_info);
        if (!plan->macos_app_bundle.empty()) {
            std::println("✓ Created macOS App Bundle: {}", plan->macos_app_bundle);
        }
        if (!plan->ios_app_bundle.empty()) {
            std::println("✓ Created iOS App Bundle: {}", plan->ios_app_bundle);
        }
        if (!plan->ios_ipa_path.empty()) {
            std::println("✓ Created iOS IPA: {}", plan->ios_ipa_path);
        }
        return 0;
    }

    if (sub == "run" || sub == "test" || sub == "bench") {
        bool is_test = (sub == "test" || sub == "bench");
        auto accumulate_json_suite = [](std::string_view out, int& total_passed, int& total_failed, std::string& combined_tests_json) {
            if (auto p_pos = out.find("\"passed\": "); p_pos != std::string_view::npos) {
                p_pos += 10;
                auto p_end = out.find_first_of(",}", p_pos);
                if (auto v = cfire::detail::parse_int<int>(out.substr(p_pos, p_end - p_pos))) {
                    total_passed += *v;
                }
            }
            if (auto f_pos = out.find("\"failed\": "); f_pos != std::string_view::npos) {
                f_pos += 10;
                auto f_end = out.find_first_of(",}", f_pos);
                if (auto v = cfire::detail::parse_int<int>(out.substr(f_pos, f_end - f_pos))) {
                    total_failed += *v;
                }
            }
            if (auto t_pos = out.find("\"tests\": ["); t_pos != std::string_view::npos) {
                t_pos += 10;
                auto t_end = out.rfind("]}");
                if (t_end != std::string_view::npos && t_end > t_pos) {
                    std::string inner(out.substr(t_pos, t_end - t_pos));
                    if (!inner.empty()) {
                        if (!combined_tests_json.empty()) combined_tests_json += ", ";
                        combined_tests_json += inner;
                    }
                }
            }
        };
        if (is_test) {
            if (auto ws_rc = cfire::build::try_run_workspace_fanout(
                    sub, args.target, args.members, argc, argv, runtime_dir, true)) {
                return *ws_rc;
            }
            std::error_code test_ec;
            std::vector<MergedTestConfig> cfgs;
            std::filesystem::path hash_record_root;
            bool using_manifest_tests = false;

            if (args.target.filename() == "build.cf") {
                std::string parse_err;
                auto tres = cfire::build::resolve_test_targets(args.target, args.test_target_filter, &parse_err);
                if (!parse_err.empty()) {
                    std::println(stderr, "{}", parse_err);
                    return 1;
                }
                if (!tres || tres->tests.empty()) {
                    if (!args.test_target_filter.empty()) {
                        std::println(stderr, "error: unknown test target '{}' in {}", args.test_target_filter, args.target.string());
                    } else {
                        std::println(stderr, "error: no build.Test targets declared in {}", args.target.string());
                    }
                    return 1;
                }
                using_manifest_tests = true;
                hash_record_root = tres->manifest_dir;
                for (const auto& ts : tres->tests) {
                    auto ep = resolve_test_entry_path(tres->manifest_dir, ts.entry);
                    if (!ep) {
                        std::println(stderr, "{}", ep.error());
                        return 1;
                    }
                    cfgs.push_back(make_merged_test_config(args, *ep, tres->manifest_dir, &ts));
                }
            } else if (std::filesystem::is_directory(args.target, test_ec)) {
                hash_record_root = args.target;
                std::string parse_err;
                auto tres = cfire::build::resolve_test_targets(args.target, args.test_target_filter, &parse_err);
                if (!parse_err.empty()) {
                    std::println(stderr, "{}", parse_err);
                    return 1;
                }
                if (tres && !tres->tests.empty()) {
                    using_manifest_tests = true;
                    for (const auto& ts : tres->tests) {
                        auto ep = resolve_test_entry_path(tres->manifest_dir, ts.entry);
                        if (!ep) {
                            std::println(stderr, "{}", ep.error());
                            return 1;
                        }
                        cfgs.push_back(make_merged_test_config(args, *ep, tres->manifest_dir, &ts));
                    }
                }
            }

            if (using_manifest_tests || std::filesystem::is_directory(args.target, test_ec)) {
                struct DiscoveryError {
                    std::filesystem::path file;
                    std::string error;
                };
                std::vector<DiscoveryError> discovery_errors;
                if (!using_manifest_tests) {
                    // Discover all test suites in directory (ERG-01a), grouped by (directory, package_name)
                    std::vector<std::filesystem::path> all_cf;
                    for (const auto& entry : std::filesystem::recursive_directory_iterator(args.target, test_ec)) {
                        if (!entry.is_regular_file() || entry.path().extension() != ".cf") continue;
                        if (entry.path().filename() == "build.cf") continue;
                        if (cfire::cli::is_ignored_walk_dir(entry.path())) continue;
                        all_cf.push_back(entry.path());
                    }
                    std::sort(all_cf.begin(), all_cf.end());
                    std::stable_sort(all_cf.begin(), all_cf.end(), [](const auto& a, const auto& b) {
                        bool a_test = a.filename().string().ends_with("_test.cf");
                        bool b_test = b.filename().string().ends_with("_test.cf");
                        if (a.parent_path() == b.parent_path() && a_test != b_test) {
                            return a_test > b_test;
                        }
                        return false;
                    });
                    std::unordered_set<std::string> seen_pkg_suites;
                    for (const auto& fpath : all_cf) {
                        auto raw = cfire::build::read_file_text(fpath);
                        if (!raw) {
                            discovery_errors.push_back({fpath, raw.error()});
                            continue;
                        }
                        auto ast = cfire::frontend::parse_source(fpath.string(), *raw);
                        if (!ast) {
                            discovery_errors.push_back({fpath, ast.error()});
                            continue;
                        }
                        cfire::frontend::append_doctests(fpath.string(), *raw, *ast);
                        bool is_test_name = fpath.filename().string().ends_with("_test.cf");
                        if (!is_test_name && ast->tests.empty()) continue;

                        std::string pkg_key = std::filesystem::weakly_canonical(fpath.parent_path(), test_ec).string() + "::" + ast->package_name;
                        if (!ast->package_name.empty()) {
                            if (seen_pkg_suites.contains(pkg_key)) continue;
                            seen_pkg_suites.insert(pkg_key);
                        }
                        cfgs.push_back(make_merged_test_config(args, fpath, fpath.parent_path().empty() ? std::filesystem::path(".") : fpath.parent_path(), nullptr));
                    }
                }

                int total_passed = 0;
                int total_failed = 0;
                int suite_failures = 0;
                std::string combined_tests_json;

                auto json_esc = [](std::string_view sv) -> std::string {
                    std::string out;
                    out.reserve(sv.size() + 8);
                    for (char ch : sv) {
                        switch (ch) {
                            case '"': out += "\\\""; break;
                            case '\\': out += "\\\\"; break;
                            case '\n': out += "\\n"; break;
                            case '\r': out += "\\r"; break;
                            case '\t': out += "\\t"; break;
                            default: out.push_back(ch); break;
                        }
                    }
                    return out;
                };

                for (const auto& derr : discovery_errors) {
                    ++suite_failures;
                    ++total_failed;
                    if (args.json_mode) {
                        if (!combined_tests_json.empty()) combined_tests_json += ", ";
                        combined_tests_json += std::format(
                            "{{\"name\": \"{} (parse error)\", \"status\": \"fail\", \"error\": \"{}\"}}",
                            json_esc(derr.file.generic_string()),
                            json_esc(derr.error));
                    } else {
                        std::println(stderr, "{}", derr.error);
                    }
                }

                if (cfgs.empty()) {
                    if (discovery_errors.empty()) {
                        if (args.json_mode) {
                            std::println("{{\"success\": true, \"passed\": 0, \"failed\": 0, \"tests\": []}}");
                        } else {
                            std::println("✓ No test suites found in {}", args.target.string());
                        }
                        return 0;
                    }
                    if (args.json_mode) {
                        std::println("{{\"success\": false, \"passed\": 0, \"failed\": {}, \"tests\": [{}]}}",
                            total_failed, combined_tests_json);
                    } else {
                        std::println(stderr, "✗ {} file(s) failed to parse in {}", discovery_errors.size(), args.target.string());
                    }
                    return 1;
                }

                std::vector<std::expected<cfire::build::TestSuiteDeps, std::string>> suite_deps;
                suite_deps.reserve(cfgs.size());
                for (const auto& cfg : cfgs) {
                    suite_deps.push_back(cfire::build::collect_test_suite_deps(
                        cfg.suite_file, runtime_dir, args.target_triple, args.sysroot,
                        cfg.extra_includes, cfg.extra_pkg_configs, cfg.extra_defines));
                }

                if (args.changed_only) {
                    std::vector<std::filesystem::path> changed_files;
                    bool used_git = false;
                    (void)cfire::build::detect_changed_workspace_files(hash_record_root, changed_files, used_git);
                    std::unordered_set<std::string> changed_canon_set;
                    for (const auto& ch : changed_files) {
                        changed_canon_set.insert(cfire::build::canonical_or_abs_path(ch).generic_string());
                    }
                    std::vector<MergedTestConfig> filtered_cfgs;
                    std::vector<std::expected<cfire::build::TestSuiteDeps, std::string>> filtered_deps;
                    for (std::size_t i = 0; i < cfgs.size(); ++i) {
                        if (!suite_deps[i].has_value() ||
                            cfire::build::suite_affected_by_changes(*suite_deps[i], changed_canon_set)) {
                            filtered_cfgs.push_back(std::move(cfgs[i]));
                            filtered_deps.push_back(std::move(suite_deps[i]));
                        }
                    }
                    cfgs = std::move(filtered_cfgs);
                    suite_deps = std::move(filtered_deps);
                    if (cfgs.empty()) {
                        if (args.json_mode) {
                            std::println("{{\"success\": true, \"passed\": 0, \"failed\": 0, \"tests\": []}}");
                        } else {
                            std::println("✓ No test suites affected by current changes");
                        }
                        return 0;
                    }
                }

                std::unordered_map<std::string, std::string> passed_file_hashes;
                const auto saved_profile = cfire::build::g_build_profile;

                for (std::size_t idx = 0; idx < cfgs.size(); ++idx) {
                    const auto& cfg = cfgs[idx];
                    if (cfg.use_release) cfire::build::set_build_profile(cfire::build::BuildProfile::Release);
                    else if (cfg.use_debug) cfire::build::set_build_profile(cfire::build::BuildProfile::DevDebug);
                    else cfire::build::set_build_profile(saved_profile);

                    if (!args.json_mode && cfgs.size() > 1) {
                        std::string label = cfg.spec_name.empty() ? cfg.suite_file.string()
                            : std::format("{} ({})", cfg.spec_name, cfg.suite_file.string());
                        std::println("==> Suite {}/{}: {}", idx + 1, cfgs.size(), label);
                    }
                    const bool allow_cfg_cache = !args.no_test_cache &&
                        !cfire::build::g_no_binary_cache &&
                        !args.bench_mode &&
                        !args.force_fuzz &&
                        cfg.fuzz_runs.empty() &&
                        cfg.fuzz_seed.empty() &&
                        args.target_triple.empty();
                    std::string cache_key;
                    if (suite_deps[idx].has_value()) {
                        cache_key = cfire::build::compute_test_cache_key(
                            *suite_deps[idx], runtime_dir, cfg.sanitize, args.target_triple, args.sysroot,
                            cfg.extra_link_libs, cfg.extra_includes, cfg.extra_pkg_configs, cfg.extra_defines,
                            cfg.filter, args.json_mode, cfg.to_cache_inputs(args.bench_mode));
                    }
                    if (allow_cfg_cache && !cache_key.empty()) {
                        std::string cached_out;
                        if (cfire::build::TestResultCache::try_load(cache_key, cached_out)) {
                            for (const auto& [fp, fh] : suite_deps[idx]->file_hashes) {
                                passed_file_hashes[fp] = fh;
                            }
                            if (args.json_mode) {
                                accumulate_json_suite(cached_out, total_passed, total_failed, combined_tests_json);
                            } else {
                                std::string formatted = cfire::build::TestResultCache::format_cached_output(cached_out, false);
                                std::fwrite(formatted.data(), 1, formatted.size(), stdout);
                                std::fflush(stdout);
                            }
                            continue;
                        }
                    }
                    const bool is_ios_test = cfire::build::is_ios_target(args.target_triple);
                    if (is_ios_test && !cfire::build::is_ios_simulator_target(args.target_triple)) {
                        cfire::build::set_build_profile(saved_profile);
                        std::println(stderr,
                            "error: `cfire test` on iOS targets Simulator (`--target=ios-sim`); physical devices do not support direct test process spawning");
                        return 1;
                    }
                    const std::string eff_test_triple = is_ios_test
                        ? ((args.target_triple == "ios" || args.target_triple == "ios-sim") ? std::string("ios-sim") : args.target_triple)
                        : args.target_triple;
                    const char* bin_ext = cfire::build::is_windows_target(args.target_triple) ? ".exe" : "";
                    cfire::detail::SecureTempDir suite_dir("cfire-test");
                    auto tmp_bin = suite_dir.file(std::format("suite-{}{}", idx, bin_ext));
                    const std::string saved_cfg_backend = cfire::build::g_backend_mode;
                    const std::string saved_test_ovr = cfire::build::g_test_target_override;
                    if (saved_cfg_backend == "auto" && !cfg.backend.empty()) {
                        cfire::build::g_backend_mode = cfg.backend;
                    }
                    cfire::build::g_test_target_override = cfg.spec_name;
                    auto plan = cfire::build::build_native(
                        cfg.suite_file, runtime_dir, tmp_bin, true, cfg.sanitize, eff_test_triple,
                        args.sysroot, cfg.extra_link_libs, cfg.extra_includes, args.web_profile, args.subsystem,
                        args.app_name_override, args.bundle_id_override, args.icon_path_override, cfg.extra_pkg_configs, cfg.extra_defines
                    );
                    cfire::build::g_backend_mode = saved_cfg_backend;
                    cfire::build::g_test_target_override = saved_test_ovr;
                    if (!plan) {
                        ++suite_failures;
                        if (!args.json_mode) {
                            std::println(stderr, "{}", plan.error());
                        }
                        continue;
                    }
                    const auto exec_args = cfg.to_exec_args(args);
                    int rc = 0;
                    std::string out;
                    bool already_streamed = false;
                    {
                        ScopedProcessEnvGuard env_guard(cfg.env);
                        ScopedCwdGuard test_cwd_guard;
                        if (auto cwdr = test_cwd_guard.enter(cfg.work_dir); !cwdr) {
                            ++suite_failures;
                            if (!args.json_mode) std::println(stderr, "{}", cwdr.error());
                            continue;
                        }
                        if (is_ios_test) {
                            auto sim_res = cfire::build::run_ios_simulator_test(tmp_bin, exec_args, out, args.ios_device_override);
                            if (!sim_res) {
                                ++suite_failures;
                                if (!args.json_mode) {
                                    std::println(stderr, "{}", sim_res.error());
                                }
                                continue;
                            }
                            rc = *sim_res;
                        } else {
                            std::vector<std::string> anchor_extras;
                            if (suite_deps[idx].has_value()) {
                                for (const auto& [fp, _] : suite_deps[idx]->file_hashes) {
                                    anchor_extras.push_back(fp);
                                }
                            }
                            cfire::build::WatchdogSpec wspec;
        if (!is_test && (!args.screenshot_path.empty() || args.print_data_dir || args.expect_alive_sec > 0.0)) {
            std::println(stderr, "error: --expect-alive, --screenshot, and --print-data-dir are currently supported only with `cfire run --ios`");
            return 2;
        }
                            wspec.executable = tmp_bin;
                            wspec.args = exec_args;
                            wspec.timeout_sec = cfg.timeout_sec;
                            wspec.mem_limit_mb = cfg.mem_limit_mb;
                            wspec.stream_live = !args.json_mode;
                            wspec.json_mode = args.json_mode;
                            wspec.label = cfg.suite_file.filename().string();
                            wspec.display_anchors = cfire::frontend::build_display_path_anchors(
                                cfg.suite_file, anchor_extras, cfire::build::get_package_cache_root(), runtime_dir);
                            auto wres = cfire::build::run_supervised_process(wspec);
                            rc = wres.exit_code;
                            out = std::move(wres.output);
                            already_streamed = wspec.stream_live;
                        }
                    }
                    if (!args.json_mode && !already_streamed && !out.empty()) {
                        std::fwrite(out.data(), 1, out.size(), stdout);
                        std::fflush(stdout);
                    }
                    std::filesystem::remove(tmp_bin, test_ec);
                    if (rc != 0) {
                        ++suite_failures;
                    } else {
                        if (allow_cfg_cache && !cache_key.empty() && plan->warnings.empty()) {
                            cfire::build::TestResultCache::store_pass(cache_key, out);
                        }
                        if (suite_deps[idx].has_value()) {
                            for (const auto& [fp, fh] : suite_deps[idx]->file_hashes) {
                                passed_file_hashes[fp] = fh;
                            }
                        }
                    }
                    if (args.json_mode) {
                        accumulate_json_suite(out, total_passed, total_failed, combined_tests_json);
                    }
                }
                cfire::build::set_build_profile(saved_profile);

                if (!passed_file_hashes.empty()) {
                    cfire::build::record_workspace_file_hashes(hash_record_root, passed_file_hashes);
                }

                if (args.json_mode) {
                    bool ok = (suite_failures == 0 && total_failed == 0);
                    std::println("{{\"success\": {}, \"passed\": {}, \"failed\": {}, \"tests\": [{}]}}",
                        ok ? "true" : "false", total_passed, total_failed, combined_tests_json);
                } else if (cfgs.size() > 1) {
                    if (suite_failures == 0) {
                        std::println("✓ All {} test suite(s) passed", cfgs.size());
                    } else {
                        std::println(stderr, "✗ {} of {} test suite(s) failed", suite_failures, cfgs.size());
                    }
                }
                return suite_failures > 0 ? 1 : 0;
            }
        }

        if (!is_test && args.target.filename() == "build.cf") {
            bool is_wasm_run = args.target_triple.starts_with("wasm");
            bool is_ios_run = cfire::build::is_ios_target(args.target_triple);
            auto bcf_res = cfire::build::resolve_build_target(args.target, args.build_target_filter, is_wasm_run);
            if (!bcf_res) {
                std::println(stderr, "error: no matching executable found in {}", args.target.string());
                return 1;
            }

            if (is_ios_run) {
                if (args.ios_device) {
                    const std::string eff_sign = !args.sign_identity.empty() ? args.sign_identity : bcf_res->exe.sign_identity;
                    if (eff_sign.empty() || eff_sign == "-") {
                        std::println(stderr,
                            "error: running on a physical iOS device (`--ios-device`) requires a non-adhoc Apple signing identity "
                            "(`sign: build.Sign{{ identity: \"Apple Development: ...\" }}` in build.cf or `--sign <identity>`)");
                        return 1;
                    }
                }
                const std::string run_triple = args.ios_device
                    ? "ios"
                    : ((args.target_triple == "ios" || args.target_triple == "ios-sim") ? "ios-sim" : args.target_triple);
                const auto ios_bin = bcf_res->base_out_dir / (args.ios_device ? "ios" : "ios-sim") / bcf_res->exe.name;
                std::error_code ec;
                std::filesystem::create_directories(ios_bin.parent_path(), ec);
                std::println("==> Building {} ({} target from build.cf)...",
                    bcf_res->exe.name, args.ios_device ? "iOS Device" : "iOS Simulator");
                auto plan = cfire::build::build_native(
                    bcf_res->entry_file,
                    runtime_dir,
                    ios_bin,
                    false,
                    false,
                    run_triple,
                    args.sysroot,
                    args.extra_link_libs,
                    args.extra_includes,
                    bcf_res->exe.web_profile,
                    bcf_res->exe.subsystem,
                    !args.app_name_override.empty() ? args.app_name_override : bcf_res->exe.app_name,
                    !args.bundle_id_override.empty() ? args.bundle_id_override : bcf_res->exe.bundle_id,
                    !args.icon_path_override.empty() ? args.icon_path_override : bcf_res->exe.icon,
                    args.extra_pkg_configs,
                    args.extra_defines
                );
                if (!plan) {
                    std::println(stderr, "error building iOS target: {}", plan.error());
                    return 1;
                }
                std::string bid = !args.bundle_id_override.empty() ? args.bundle_id_override
                    : (!plan->bundle_id.empty() ? plan->bundle_id
                    : (!bcf_res->exe.bundle_id.empty() ? bcf_res->exe.bundle_id : ("com.cfire." + bcf_res->exe.name)));
                if (args.ios_device && (args.expect_alive_sec > 0.0 || !args.screenshot_path.empty() || args.print_data_dir)) {
                    std::println(stderr, "error: --expect-alive, --screenshot, and --print-data-dir are only supported with iOS Simulator (`cfire run --ios`), not `--ios-device`");
                    return 2;
                }
                cfire::build::IosSimLaunchOptions qa_opts{args.expect_alive_sec, args.screenshot_path, args.print_data_dir};
                auto launch_res = args.ios_device
                    ? cfire::build::launch_ios_device(plan->ios_app_bundle, bid, plan->sign_identity, args.ios_device_override, args.run_args)
                    : cfire::build::launch_ios_simulator(plan->ios_app_bundle, bid, args.ios_device_override, args.run_args, qa_opts);
                if (!launch_res) {
                    std::println(stderr, "{}", launch_res.error());
                    return 1;
                }
                return *launch_res;
            }

            if (is_wasm_run) {
                if (!args.screenshot_path.empty() || args.print_data_dir || args.expect_alive_sec > 0.0) {
                    std::println(stderr, "error: --expect-alive, --screenshot, and --print-data-dir are currently supported only with `cfire run --ios`");
                    return 2;
                }
                std::println("==> Building {} (WebAssembly target from build.cf)...", bcf_res->exe.name);
                std::error_code ec;
                std::filesystem::create_directories(bcf_res->wasm_html.parent_path(), ec);
                auto plan = cfire::build::build_native(
                    bcf_res->entry_file,
                    runtime_dir,
                    bcf_res->wasm_html,
                    false,
                    false,
                    "wasm32-unknown-emscripten",
                    "",
                    {},
                    {},
                    bcf_res->exe.web_profile.empty() ? (bcf_res->exe.subsystem == "gui" ? "canvas" : "auto") : bcf_res->exe.web_profile,
                    bcf_res->exe.subsystem.empty() ? "auto" : bcf_res->exe.subsystem,
                    bcf_res->exe.app_name,
                    bcf_res->exe.bundle_id,
                    bcf_res->exe.icon,
                    args.extra_pkg_configs,
                    args.extra_defines
                );
                if (!plan) {
                    std::println(stderr, "error auto-building wasm target: {}", plan.error());
                    return 1;
                }
                std::println("✓ Built WebAssembly: {} (profile={})", bcf_res->wasm_html.string(), plan->web_profile);
                return cfire::cli::run_dev_server_command(
                    bcf_res->wasm_html.parent_path(), args.web_port, args.open_browser,
                    bcf_res->wasm_html.filename().string()
                );
            }

            // Native run — always delegate to build_native() so BinaryCache hits cleanly and source/bundle/profile edits never run stale binaries
            if (!args.screenshot_path.empty() || args.print_data_dir || args.expect_alive_sec > 0.0) {
                std::println(stderr, "error: --expect-alive, --screenshot, and --print-data-dir are currently supported only with `cfire run --ios`");
                return 2;
            }
            [[maybe_unused]] bool is_gui = (bcf_res->exe.subsystem == "gui");
            {
                std::println("==> Building {} (Native target from build.cf)...", bcf_res->exe.name);
                std::error_code ec;
                std::filesystem::create_directories(bcf_res->native_bin.parent_path(), ec);
                auto plan = cfire::build::build_native(
                    bcf_res->entry_file,
                    runtime_dir,
                    bcf_res->native_bin,
                    false,
                    args.sanitize,
                    args.target_triple,
                    args.sysroot,
                    args.extra_link_libs,
                    args.extra_includes,
                    bcf_res->exe.web_profile,
                    bcf_res->exe.subsystem,
                    bcf_res->exe.app_name,
                    bcf_res->exe.bundle_id,
                    bcf_res->exe.icon,
                    args.extra_pkg_configs,
                    args.extra_defines
                );
                if (!plan) {
                    std::println(stderr, "error building native target: {}", plan.error());
                    return 1;
                }
                if (auto sr = maybe_codesign_cli_output(*plan, bcf_res->native_bin, args, args.target.parent_path(), &bcf_res->exe); !sr) {
                    std::println(stderr, "{}", sr.error());
                    return 1;
                }
                std::string bundle_info = plan->macos_app_bundle.empty() ? "" : std::format(" -> {}", plan->macos_app_bundle);
                std::println("✓ Built Native {}: {}{}",
                    plan->subsystem == "gui" ? "App" : "Binary",
                    bcf_res->native_bin.string(),
                    bundle_info);
            }

#if defined(__APPLE__)
            if (is_gui && !bcf_res->macos_app_bundle.empty() && std::filesystem::exists(bcf_res->macos_app_bundle)) {
                std::println("==> Launching macOS App: {}", bcf_res->macos_app_bundle.string());
                std::string open_cmd = "open " + cfire::bridge::shell_quote(bcf_res->macos_app_bundle.string());
                int rc = std::system(open_cmd.c_str());
                return rc == 0 ? 0 : 1;
            }
#endif
            if (!is_test && (!args.screenshot_path.empty() || args.print_data_dir || args.expect_alive_sec > 0.0)) {
                std::println(stderr, "error: --expect-alive, --screenshot, and --print-data-dir are currently supported only with `cfire run --ios`");
                return 2;
            }
            const auto& eff_run_env = bcf_res->exe.run_env;
            const auto& eff_run_args = (!args.has_explicit_user_args && args.run_args.empty())
                ? bcf_res->exe.run_args
                : args.run_args;
            ScopedDefaultEnvGuard run_env_guard(eff_run_env);
            ScopedCwdGuard run_cwd_guard;
            if (auto cwdr = run_cwd_guard.enter(bcf_res->exe.run_work_dir); !cwdr) {
                std::println(stderr, "{}", cwdr.error());
                return 1;
            }
            cfire::build::WatchdogSpec wspec;
            wspec.executable = bcf_res->native_bin;
            wspec.args = eff_run_args;
            wspec.timeout_sec = args.timeout_sec.value_or(0);
            wspec.mem_limit_mb = args.mem_limit_mb.value_or(0);
            wspec.stream_live = true;
            wspec.json_mode = args.json_mode;
            wspec.inherit_stdio = (wspec.timeout_sec == 0 && wspec.mem_limit_mb == 0);
            wspec.label = bcf_res->exe.name;
            wspec.display_anchors = cfire::frontend::build_display_path_anchors(
                bcf_res->entry_file, {}, cfire::build::get_package_cache_root(), runtime_dir);
            return cfire::build::run_supervised_process(wspec).exit_code;
        }

        if (args.target_triple.starts_with("wasm")) {
            if (!args.screenshot_path.empty() || args.print_data_dir || args.expect_alive_sec > 0.0) {
                std::println(stderr, "error: --expect-alive, --screenshot, and --print-data-dir are currently supported only with `cfire run --ios`");
                return 2;
            }
            cfire::detail::SecureTempDir wasm_dir("cfire-wasm");
            auto tmp_html = wasm_dir.file("index.html");
            auto js_file = tmp_html;
            js_file.replace_extension(".js");
            auto wasm_file = tmp_html;
            wasm_file.replace_extension(".wasm");
            auto cleanup_wasm = [&]() {
                std::error_code ec;
                std::filesystem::remove(tmp_html, ec);
                std::filesystem::remove(js_file, ec);
                std::filesystem::remove(wasm_file, ec);
            };
            auto plan = cfire::build::build_native(
                args.target, runtime_dir, tmp_html, is_test, args.sanitize, args.target_triple,
                args.sysroot, args.extra_link_libs, args.extra_includes, args.web_profile, args.subsystem,
                args.app_name_override, args.bundle_id_override, args.icon_path_override, args.extra_pkg_configs, args.extra_defines
            );
            if (!plan) {
                std::println(stderr, "{}", plan.error());
                return 1;
            }
            if (plan->web_profile == "cli") {
                int has_node = 0;
#if defined(_WIN32)
                (void)cfire::bridge::run_command_capture("where node 2>NUL", has_node);
#else
                (void)cfire::bridge::run_command_capture("which node 2>/dev/null", has_node);
#endif
                if (has_node == 0) {
                    std::string cmd = "node " + cfire::bridge::shell_quote(js_file.string());
                    for (const auto& arg : args.run_args) {
                        cmd += " " + cfire::bridge::shell_quote(arg);
                    }
                    std::string sys_cmd = cfire::bridge::win32_quote_cmd(cmd);
                    int rc = std::system(sys_cmd.c_str());
                    cleanup_wasm();
                    return cfire::cli::unwrap_system_exit_code(rc);
                }
            }
            int srv_rc = cfire::cli::run_dev_server_command(tmp_html, args.web_port, args.open_browser);
            cleanup_wasm();
            return srv_rc;
        }

        if (!is_test && cfire::build::is_ios_target(args.target_triple)) {
            if (args.ios_device && (args.sign_identity.empty() || args.sign_identity == "-")) {
                std::error_code bec;
                auto parent_dir = args.target.parent_path().empty() ? std::filesystem::path(".") : args.target.parent_path();
                if (!std::filesystem::exists(parent_dir / "build.cf", bec)) {
                    std::println(stderr,
                        "error: running on a physical iOS device (`--ios-device`) requires a non-adhoc Apple signing identity "
                        "(`SignIdentity: \"Apple Development: ...\"` in build.cf or `--sign <identity>`)");
                    return 1;
                }
            }
            const std::string run_triple = args.ios_device
                ? "ios"
                : ((args.target_triple == "ios" || args.target_triple == "ios-sim") ? "ios-sim" : args.target_triple);
            std::string app_stem = args.target.parent_path().filename().string();
            if (app_stem.empty() || app_stem == ".") app_stem = args.target.stem().string();
            if (app_stem == "main") app_stem = "cfire_ios_app";
            // Private 0700 dir; kept after return because the simulator install reads from it.
            cfire::detail::SecureTempDir ios_dir("cfire-ios");
            auto tmp_ios_dir = ios_dir.release();
            std::error_code ec;
            auto tmp_ios_bin = tmp_ios_dir / app_stem;
            auto plan = cfire::build::build_native(
                args.target,
                runtime_dir,
                tmp_ios_bin,
                is_test,
                false,
                run_triple,
                args.sysroot,
                args.extra_link_libs,
                args.extra_includes,
                args.web_profile,
                args.subsystem,
                args.app_name_override,
                args.bundle_id_override,
                args.icon_path_override,
                args.extra_pkg_configs,
                args.extra_defines
            );
            if (!plan) {
                std::println(stderr, "{}", plan.error());
                std::filesystem::remove_all(tmp_ios_dir, ec);
                return 1;
            }
            std::string bid = !args.bundle_id_override.empty() ? args.bundle_id_override
                : (!plan->bundle_id.empty() ? plan->bundle_id : ("com.cfire." + app_stem));
            if (args.ios_device && (args.expect_alive_sec > 0.0 || !args.screenshot_path.empty() || args.print_data_dir)) {
                std::println(stderr, "error: --expect-alive, --screenshot, and --print-data-dir are only supported with iOS Simulator (`cfire run --ios`), not `--ios-device`");
                return 2;
            }
            cfire::build::IosSimLaunchOptions qa_opts{args.expect_alive_sec, args.screenshot_path, args.print_data_dir};
            auto launch_res = args.ios_device
                ? cfire::build::launch_ios_device(plan->ios_app_bundle, bid, plan->sign_identity, args.ios_device_override, args.run_args)
                : cfire::build::launch_ios_simulator(plan->ios_app_bundle, bid, args.ios_device_override, args.run_args, qa_opts);
            std::filesystem::remove_all(tmp_ios_dir, ec);
            if (!launch_res) {
                std::println(stderr, "{}", launch_res.error());
                return 1;
            }
            return *launch_res;
        }

        auto single_ws_root = args.target.parent_path().empty() ? std::filesystem::path(".") : args.target.parent_path();
        auto [matched_manifest_dir, matched_specs] = is_test
            ? find_matching_build_test_specs(args.target)
            : std::pair<std::filesystem::path, std::vector<cfire::build::TestSpec>>{};
        const cfire::build::TestSpec* matched_spec = matched_specs.empty() ? nullptr : &matched_specs.front();
        const auto single_cfg = is_test
            ? make_merged_test_config(args, args.target, matched_specs.empty() ? single_ws_root : matched_manifest_dir, matched_spec)
            : MergedTestConfig{};
        const bool allow_single_test_cache = is_test &&
            !args.no_test_cache &&
            !cfire::build::g_no_binary_cache &&
            !args.bench_mode &&
            !args.force_fuzz &&
            single_cfg.fuzz_runs.empty() &&
            single_cfg.fuzz_seed.empty() &&
            args.target_triple.empty();
        std::optional<cfire::build::TestSuiteDeps> single_test_deps;
        std::string single_test_cache_key;
        if (is_test) {
            if (auto deps_res = cfire::build::collect_test_suite_deps(
                    args.target, runtime_dir, args.target_triple, args.sysroot,
                    single_cfg.extra_includes, single_cfg.extra_pkg_configs, single_cfg.extra_defines)) {
                single_test_deps = std::move(*deps_res);
                if (args.changed_only) {
                    std::vector<std::filesystem::path> changed_files;
                    bool used_git = false;
                    (void)cfire::build::detect_changed_workspace_files(single_ws_root, changed_files, used_git);
                    std::unordered_set<std::string> changed_canon_set;
                    for (const auto& ch : changed_files) {
                        changed_canon_set.insert(cfire::build::canonical_or_abs_path(ch).generic_string());
                    }
                    if (!cfire::build::suite_affected_by_changes(*single_test_deps, changed_canon_set)) {
                        if (args.json_mode) {
                            std::println("{{\"success\": true, \"passed\": 0, \"failed\": 0, \"tests\": []}}");
                        } else {
                            std::println("✓ {} is unaffected by current changes", args.target.string());
                        }
                        return 0;
                    }
                }
                single_test_cache_key = cfire::build::compute_test_cache_key(
                    *single_test_deps, runtime_dir, single_cfg.sanitize, args.target_triple, args.sysroot,
                    single_cfg.extra_link_libs, single_cfg.extra_includes, single_cfg.extra_pkg_configs, single_cfg.extra_defines,
                    single_cfg.filter, args.json_mode, single_cfg.to_cache_inputs(args.bench_mode));
                if (allow_single_test_cache && !single_test_cache_key.empty()) {
                    std::string cached_out;
                    if (cfire::build::TestResultCache::try_load(single_test_cache_key, cached_out)) {
                        cfire::build::record_workspace_file_hashes(single_ws_root, single_test_deps->file_hashes);
                        std::string formatted = cfire::build::TestResultCache::format_cached_output(cached_out, args.json_mode);
                        std::fwrite(formatted.data(), 1, formatted.size(), stdout);
                        std::fflush(stdout);
                        return 0;
                    }
                }
            }
        }

        const bool is_ios_single_test = is_test && cfire::build::is_ios_target(args.target_triple);
        if (is_ios_single_test && !cfire::build::is_ios_simulator_target(args.target_triple)) {
            std::println(stderr,
                "error: `cfire test` on iOS targets Simulator (`--target=ios-sim`); physical devices do not support direct test process spawning");
            return 1;
        }
        const std::string eff_single_triple = is_ios_single_test
            ? ((args.target_triple == "ios" || args.target_triple == "ios-sim") ? std::string("ios-sim") : args.target_triple)
            : args.target_triple;
        const char* bin_ext = cfire::build::is_windows_target(args.target_triple) ? ".exe" : "";
        const auto saved_single_profile = cfire::build::g_build_profile;
        if (is_test) {
            if (single_cfg.use_release) cfire::build::set_build_profile(cfire::build::BuildProfile::Release);
            else if (single_cfg.use_debug) cfire::build::set_build_profile(cfire::build::BuildProfile::DevDebug);
        }
        // Build and run from a private 0700 dir so no other user can swap the binary.
        cfire::detail::SecureTempDir run_dir(std::format("cfire-{}", sub));
        auto tmp_bin = run_dir.file(std::format("{}{}", sub, bin_ext));
        const std::string saved_single_backend = cfire::build::g_backend_mode;
        if (is_test && saved_single_backend == "auto" && !single_cfg.backend.empty()) {
            cfire::build::g_backend_mode = single_cfg.backend;
        }
        auto plan = cfire::build::build_native(
            args.target, runtime_dir, tmp_bin, is_test, is_test ? single_cfg.sanitize : args.sanitize, eff_single_triple,
            args.sysroot,
            is_test ? single_cfg.extra_link_libs : args.extra_link_libs,
            is_test ? single_cfg.extra_includes : args.extra_includes,
            args.web_profile, args.subsystem,
            args.app_name_override, args.bundle_id_override, args.icon_path_override,
            is_test ? single_cfg.extra_pkg_configs : args.extra_pkg_configs,
            is_test ? single_cfg.extra_defines : args.extra_defines
        );
        cfire::build::g_backend_mode = saved_single_backend;
        if (is_test) {
            cfire::build::set_build_profile(saved_single_profile);
        }
        if (!plan) {
            std::println(stderr, "{}", plan.error());
            return 1;
        }
        if (!is_test) {
            if (auto sr = maybe_codesign_cli_output(*plan, tmp_bin, args, plan->manifest_dir); !sr) {
                std::println(stderr, "{}", sr.error());
                return 1;
            }
        }
        const std::vector<std::string> exec_args = is_test
            ? single_cfg.to_exec_args(args)
            : ((!args.has_explicit_user_args && args.run_args.empty() && !plan->run_args.empty())
                ? plan->run_args
                : args.run_args);
        if (is_test) {
            int rc = 0;
            std::string out;
            bool already_streamed = false;
            {
                ScopedProcessEnvGuard env_guard(single_cfg.env);
                if (is_ios_single_test) {
                    auto sim_res = cfire::build::run_ios_simulator_test(tmp_bin, exec_args, out, args.ios_device_override);
                    if (!sim_res) {
                        std::println(stderr, "{}", sim_res.error());
                        return 1;
                    }
                    rc = *sim_res;
                } else {
                    std::vector<std::string> anchor_extras;
                    if (single_test_deps.has_value()) {
                        for (const auto& [fp, _] : single_test_deps->file_hashes) {
                            anchor_extras.push_back(fp);
                        }
                    }
                    cfire::build::WatchdogSpec wspec;
        if (!is_test && (!args.screenshot_path.empty() || args.print_data_dir || args.expect_alive_sec > 0.0)) {
            std::println(stderr, "error: --expect-alive, --screenshot, and --print-data-dir are currently supported only with `cfire run --ios`");
            return 2;
        }
                    wspec.executable = tmp_bin;
                    wspec.args = exec_args;
                    wspec.timeout_sec = single_cfg.timeout_sec;
                    wspec.mem_limit_mb = single_cfg.mem_limit_mb;
                    wspec.stream_live = !args.json_mode;
                    wspec.json_mode = args.json_mode;
                    wspec.label = args.target.filename().string();
                    wspec.display_anchors = cfire::frontend::build_display_path_anchors(
                        args.target, anchor_extras, cfire::build::get_package_cache_root(), runtime_dir);
                    auto wres = cfire::build::run_supervised_process(wspec);
                    rc = wres.exit_code;
                    out = std::move(wres.output);
                    already_streamed = wspec.stream_live;
                }
            }
            if (!already_streamed && !out.empty()) {
                std::fwrite(out.data(), 1, out.size(), stdout);
                std::fflush(stdout);
            }
            std::error_code rm_ec;
            std::filesystem::remove(tmp_bin, rm_ec);
            if (rc == 0) {
                if (allow_single_test_cache && !single_test_cache_key.empty() && plan->warnings.empty()) {
                    cfire::build::TestResultCache::store_pass(single_test_cache_key, out);
                }
                if (single_test_deps.has_value()) {
                    cfire::build::record_workspace_file_hashes(single_ws_root, single_test_deps->file_hashes);
                }
            }
            return rc;
        }
        cfire::build::WatchdogSpec wspec;
        if (!is_test && (!args.screenshot_path.empty() || args.print_data_dir || args.expect_alive_sec > 0.0)) {
            std::println(stderr, "error: --expect-alive, --screenshot, and --print-data-dir are currently supported only with `cfire run --ios`");
            return 2;
        }
        wspec.executable = tmp_bin;
        wspec.args = exec_args;
        wspec.timeout_sec = args.timeout_sec.value_or(0);
        wspec.mem_limit_mb = args.mem_limit_mb.value_or(0);
        wspec.stream_live = true;
        wspec.json_mode = args.json_mode;
        wspec.inherit_stdio = (wspec.timeout_sec == 0 && wspec.mem_limit_mb == 0);
        wspec.label = args.target.filename().string();
        wspec.display_anchors = cfire::frontend::build_display_path_anchors(
            args.target, {}, cfire::build::get_package_cache_root(), runtime_dir);
        ScopedDefaultEnvGuard single_run_env_guard(plan->run_env);
        ScopedCwdGuard single_run_cwd_guard;
        if (auto cwdr = single_run_cwd_guard.enter(plan->run_work_dir); !cwdr) {
            std::println(stderr, "{}", cwdr.error());
            return 1;
        }
        int rc = cfire::build::run_supervised_process(wspec).exit_code;
        // Windows can still hold the just-exited .exe open (loader, antivirus); a failed delete must not turn the
        // program's exit code into a crash. `run_dir` removes what is left.
        std::error_code rm_ec;
        std::filesystem::remove(tmp_bin, rm_ec);
        return rc;
    }

    if (sub == "eject") {
        std::filesystem::path out_dir = !args.run_args.empty() ? std::filesystem::path(args.run_args[0]) : std::filesystem::path("ejected_cpp");
        auto res = cfire::build::eject_cmake(args.target, runtime_dir, out_dir, args.extra_pkg_configs, args.extra_defines);
        if (!res) {
            std::println(stderr, "{}", res.error());
            return 1;
        }
        if (*res == "c") {
            std::println("✓ Ejected standalone C11 + CMakeLists.txt to {}", out_dir.string());
        } else {
            std::println("✓ Ejected standalone C++23 + CMakeLists.txt to {}", out_dir.string());
        }
        return 0;
    }

    cfire::cli::print_usage();
    return 1;
}

} // namespace cfire::cli
