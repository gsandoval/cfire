#pragma once
// src/build/manifest.hpp — `build.cf` v2 & `CMakeLists.txt` Manifest Parsing & Target Resolution

#include "schema.hpp"
#include "toolchain_layout.hpp"
#include <functional>
#include <unordered_set>

#ifndef CFIRE_INFRA_INLINE
#ifdef CFIRE_SPLIT_TUS
#define CFIRE_INFRA_INLINE
#else
#define CFIRE_INFRA_INLINE inline
#endif
#endif

namespace cfire::build {

inline constexpr std::string_view kBuildCfireBinMarker = "\x1f" "CFIRE_BIN" "\x1f";
inline constexpr std::string_view kBuildOutMarkerPrefix = "\x1f" "CFIRE_OUT:";
inline constexpr std::string_view kBuildOutMarkerSuffix = "\x1f";

struct ExternalDepSpec {
    std::string name{};
    std::string driver{}; // "CC", "CMake", "Make", "Ninja", "Autotools"
    std::string source{};
    std::string target{};
    std::filesystem::path base_dir{}; // Directory of the build.cf that declared this dependency
    std::vector<std::string> sources{};
    std::vector<std::string> includes{};
    std::unordered_map<std::string, std::string> defines{};
    std::vector<std::string> extra_cflags{};
    std::string swift_bridging_header{};
    std::string built_archive{}; // Path to compiled .a or shared (.so / .dylib) library
    bool is_shared{false};
    bool static_link{false};

    // Remote fetching & pinning fields
    std::string fetch_kind{}; // "git" | "archive"
    std::string url{};
    std::string ref{};       // branch, tag, or commit
    std::string sha256{};    // integrity hash for archives
    std::string policy{};    // "fetch" | "system" | "vendor" | "if-missing"
    bool is_remote{false};
};

struct LockedPackage {
    std::string name;
    std::string url;
    std::string ref;
    std::string commit;
    std::string sha256;
    std::string driver;
};

struct TaskStepSpec {
    std::string command{};
    std::vector<std::string> args{};
    std::string work_dir{};
    std::vector<std::pair<std::string, std::string>> env{};
};

struct TaskSpec {
    std::string var_name{};
    std::string name{};
    std::string description{};
    std::vector<std::string> depends_on{};
    std::string command{};
    std::vector<std::string> args{};
    std::vector<TaskStepSpec> steps{};
    std::string work_dir{};
    std::vector<std::pair<std::string, std::string>> env{};
    std::vector<std::string> inputs{};
    std::vector<std::string> outputs{};
};

struct RunSpec {
    std::vector<std::string> args{};
    std::vector<std::pair<std::string, std::string>> env{};
    std::string work_dir{};
};

struct SignSpec {
    std::string identity{};
    std::string identifier{};
    bool required{false};
    bool has_required{false};
    std::string team_id{};
    std::string entitlements{};
    std::string provisioning_profile{};
};

struct AppleExtensionSpec {
    std::string name{};
    std::string bundle_id{};
    std::string display_name{};
    std::string extension_point{};
    std::string principal_class{};
    std::string entry_point{};
    std::string entry{};
    std::vector<std::string> sources{};
    std::vector<std::string> includes{};
    std::vector<std::string> defines{};
    std::vector<std::string> cflags{};
    std::vector<std::string> ldflags{};
    std::vector<std::string> frameworks{};
    std::vector<std::string> resources{};
    bool has_explicit_resources{false};
    std::string swift_bridging_header{};
    std::string sign_identity{};
    std::string sign_identifier{};
    bool sign_required{false};
    bool has_sign_required{false};
    std::string team_id{};
    std::string entitlements{};
    std::string provisioning_profile{};
    std::vector<std::pair<std::string, std::string>> info_plist_extras{};
    std::unordered_set<std::string> info_plist_bool_keys{};
    std::vector<std::pair<std::string, std::vector<std::string>>> info_plist_list_entries{};
};

struct AppleSpec {
    std::string bundle_id{};
    std::string app_name{};
    std::string build_number{};
    std::string macos_min{};
    std::string ios_min{};
    std::vector<int> device_family{};
    std::vector<std::string> orientations{};
    std::vector<std::string> url_schemes{};
    std::string privacy_manifest{};
    std::string scene_delegate{};
    std::vector<std::pair<std::string, std::string>> info_plist_extras{};
    std::unordered_set<std::string> info_plist_bool_keys{};
    std::vector<std::pair<std::string, std::vector<std::string>>> info_plist_list_entries{};
    std::vector<AppleExtensionSpec> extensions{};
};

struct WebSpec {
    std::string profile{"auto"};
};

struct ExecutableSpec {
    std::string var_name{};
    std::string name{};
    std::string entry{};
    std::string subsystem{"auto"};
    std::string app_name{};
    std::string bundle_id{};
    std::string icon{};
    std::vector<std::string> targets{"native"};
    std::string out_dir{};
    std::string web_profile{"auto"};
    std::string backend{};
    std::string contracts{};
    std::vector<std::string> deps{};
    std::vector<std::string> pre_build{};
    std::vector<std::string> post_build{};
    std::vector<std::string> frameworks{};
    std::vector<std::string> libraries{};
    std::vector<std::string> link_libs{};
    std::vector<std::string> pkg_config{};
    std::vector<std::string> includes{};
    std::vector<std::string> defines{};
    std::vector<std::string> cflags{};
    std::vector<std::string> ldflags{};
    std::vector<std::string> sources{};
    std::vector<std::string> url_schemes{};
    std::string sign_identity{};
    std::string sign_identifier{};
    bool sign_required{false};
    bool has_sign_required{false};
    std::vector<std::pair<std::string, std::string>> run_env{};
    std::vector<std::string> run_args{};
    std::string run_work_dir{};
    bool portable{false};
    bool static_link{false};
    bool universal{false};
    std::string macos_min{};
    std::string version{};
    std::string build_number{};
    std::vector<std::string> resources{};
    bool has_explicit_resources{false};
    std::string ios_min{};
    std::vector<std::string> ios_orientations{};
    std::vector<int> ios_device_family{};
    std::string team_id{};
    std::string provisioning_profile{};
    std::string entitlements{};
    std::string privacy_manifest{};
    std::string scene_delegate{};
    std::string swift_bridging_header{};
    std::string compiled_metallib{};
    std::vector<std::pair<std::string, std::string>> info_plist_extras{};
    std::unordered_set<std::string> info_plist_bool_keys{};
    std::vector<std::pair<std::string, std::vector<std::string>>> info_plist_list_entries{};
    std::vector<AppleExtensionSpec> apple_extensions{};
};

struct TestSpec {
    std::string var_name{};
    std::string name{};
    std::string entry{};
    std::vector<std::string> args{};
    std::vector<std::pair<std::string, std::vector<std::string>>> params{};
    std::vector<std::pair<std::string, std::string>> env{};
    std::string work_dir{};
    std::vector<std::string> inputs{};
    std::string filter{};
    std::string backend{};
    std::string contracts{};
    std::vector<std::string> deps{};
    std::vector<std::string> pre_build{};
    std::uint64_t fuzz_runs{0};
    std::uint64_t seed{0};
    std::uint64_t bench_time_ms{0};
    std::optional<bool> release{};
    std::optional<bool> sanitize{};
    std::optional<std::uint64_t> timeout_sec{};
    std::optional<std::uint64_t> mem_limit_mb{};
    std::vector<std::string> pkg_config{};
    std::vector<std::string> libraries{};
    std::vector<std::string> link_libs{};
    std::vector<std::string> frameworks{};
    std::vector<std::string> includes{};
    std::vector<std::string> defines{};
    std::vector<std::string> cflags{};
    std::vector<std::string> ldflags{};
    std::vector<std::string> sources{};
    std::string swift_bridging_header{};
};

struct TestTargetResolution {
    std::filesystem::path build_cf_path{};
    std::filesystem::path manifest_dir{};
    std::vector<TestSpec> tests{};
};

struct ParsedBuildCf {
    std::vector<ExternalDepSpec> external_deps{};
    std::vector<ExecutableSpec> executables{};
    std::vector<TestSpec> tests{};
    std::vector<TaskSpec> tasks{};
    std::vector<std::string> workspace_members{};
    std::vector<std::string> deps{};
    std::vector<std::string> pre_build{};
    std::vector<std::string> pkg_config{};
    std::vector<std::string> libraries{};
    std::vector<std::string> link_libs{};
    std::vector<std::string> frameworks{};
    std::vector<std::string> includes{};
    std::vector<std::string> defines{};
    std::vector<std::string> cflags{};
    std::vector<std::string> ldflags{};
    std::vector<std::string> sources{};
    std::string swift_bridging_header{};
    std::string backend{};
    std::string contracts{};
};

struct BuildPlan {
    std::string entry_file{};
    std::string generated_cpp{};
    std::vector<std::string> warnings{};
    std::vector<std::string> local_cf_packages{};
    std::vector<std::string> resolved_cf_files{};
    std::vector<std::string> resolved_build_cfs{};
    std::vector<std::string> embedded_files{};
    std::vector<std::string> auto_linked{};
    std::vector<std::string> pkg_config_deps{};
    std::vector<std::string> queried_pkg_configs{};
    std::vector<std::string> extra_pkg_configs{};
    std::vector<std::string> defines{};
    std::vector<std::string> extra_defines{};
    bool has_impl_define{false};
    std::vector<std::string> cflags{};
    std::vector<std::string> ldflags{};
    std::unordered_map<std::string, bridge::HeaderIndex> cpp_headers{};
    std::vector<ExternalDepSpec> external_deps{};
    std::vector<TaskSpec> pre_build_tasks{};
    bool used_pch = false;
    bool sanitized = false;
    std::string target_triple{};
    std::string sysroot{};
    std::vector<std::string> extra_link_libs{};
    std::vector<std::string> extra_includes{};
    bool is_gui{false};
    std::string web_profile{"auto"};
    std::string subsystem{"auto"};
    std::string app_name{};
    std::string bundle_id{};
    std::string icon_path{};
    std::vector<std::string> url_schemes{};
    std::string sign_identity{};
    std::string sign_identifier{};
    bool sign_required{false};
    bool has_sign_required{false};
    std::vector<std::pair<std::string, std::string>> run_env{};
    std::vector<std::string> run_args{};
    std::string run_work_dir{};
    std::vector<std::string> post_build{};
    std::string macos_app_bundle{};
    std::string ios_app_bundle{};
    bool is_ios{false};
    bool is_ios_sim{false};
    bool uses_objc{false};
    std::string emscripten_compiler{};
    bool used_sharded = false;
    std::size_t sharded_total_units = 0;
    std::size_t sharded_recompiled_units = 0;
    std::vector<std::string> sharded_object_files{};
    bool portable{false};
    bool static_link{false};
    bool universal{false};
    std::string macos_min{};
    std::string version{};
    std::string build_number{};
    std::vector<std::string> resources{};
    bool has_explicit_resources{false};
    bool has_cpp_interop{false};
    bool uses_webui{false};
    bool uses_surface{false};
    std::string scene_delegate{};
    std::string ios_min{};
    std::vector<std::string> ios_orientations{};
    std::vector<int> ios_device_family{};
    std::string team_id{};
    std::string provisioning_profile{};
    std::string entitlements{};
    std::string privacy_manifest{};
    std::string swift_bridging_header{};
    std::string compiled_metallib{};
    std::vector<std::pair<std::string, std::string>> info_plist_extras{};
    std::unordered_set<std::string> info_plist_bool_keys{};
    std::vector<std::pair<std::string, std::vector<std::string>>> info_plist_list_entries{};
    std::vector<AppleExtensionSpec> apple_extensions{};
    bool is_app_extension{false};
    std::string manifest_dir{};
    bool emit_ipa{false};
    std::string ios_ipa_path{};
    bool use_vendored_sqlite3{false};
    bool use_vendored_simdjson{false};
    bool use_vendored_stb{false};
    bool uses_async{false};
    std::string backend_mode{"auto"};
    std::string contracts_mode{};
    std::string resolved_backend{"cpp"};
    std::vector<std::string> runtime_archives{};
    std::vector<std::string> portable_notes{};
};

struct TargetResolution {
    bool found = false;
    ExecutableSpec exe{};
    std::filesystem::path build_cf_path{};
    std::filesystem::path entry_file{};
    std::filesystem::path base_out_dir{};
    std::filesystem::path native_bin{};
    std::filesystem::path macos_app_bundle{};
    std::filesystem::path wasm_html{};
    std::filesystem::path wasm_js{};
    std::filesystem::path wasm_wasm{};
    bool has_native_target = false;
    bool has_wasm_target = false;
};

[[nodiscard]] inline auto replace_build_markers(
    std::string_view input,
    std::string_view cfire_bin,
    const std::unordered_map<std::string, std::string>& target_outputs
) -> std::string {
    if (input.find('\x1f') == std::string_view::npos) return std::string(input);
    std::string out;
    out.reserve(input.size() + 16);
    std::size_t i = 0;
    while (i < input.size()) {
        if (input.substr(i).starts_with(kBuildCfireBinMarker)) {
            out += cfire_bin;
            i += kBuildCfireBinMarker.size();
            continue;
        }
        if (input.substr(i).starts_with(kBuildOutMarkerPrefix)) {
            std::size_t name_start = i + kBuildOutMarkerPrefix.size();
            std::size_t end = input.find(kBuildOutMarkerSuffix, name_start);
            if (end != std::string_view::npos) {
                std::string tname(input.substr(name_start, end - name_start));
                if (auto it = target_outputs.find(tname); it != target_outputs.end()) {
                    out += it->second;
                    i = end + kBuildOutMarkerSuffix.size();
                    continue;
                }
            }
        }
        out.push_back(input[i++]);
    }
    return out;
}

[[nodiscard]] inline auto resolve_exe_output_path(
    const std::filesystem::path& manifest_dir,
    const ExecutableSpec& exe,
    std::string_view target_triple
) -> std::filesystem::path {
    std::string tgt = !target_triple.empty()
        ? std::string(target_triple)
        : (!exe.targets.empty() ? exe.targets.front() : std::string("native"));
    bool is_wasm_standalone = (tgt == "wasm32-unknown-unknown" || tgt == "wasm-standalone");
    bool is_wasm = is_wasm_standalone || (tgt == "wasm" || tgt == "web" || tgt.starts_with("wasm32"));
    std::filesystem::path base_out = exe.out_dir.empty() ? manifest_dir : (manifest_dir / exe.out_dir);
    if (is_wasm_standalone) return base_out / (exe.name + ".wasm");
    if (is_wasm) return base_out / (exe.name + ".html");
    std::error_code ec;
    auto cand = base_out / exe.name;
    std::filesystem::path out_p = std::filesystem::is_directory(cand, ec) ? (cand / exe.name) : cand;
    bool is_win = (tgt.find("windows") != std::string::npos || tgt.find("win32") != std::string::npos || tgt.find("mingw") != std::string::npos);
#if defined(_WIN32)
    if (tgt.empty() || tgt == "native") is_win = true;
#endif
    if (is_win && out_p.extension() != ".exe") out_p += ".exe";
    return out_p;
}

[[nodiscard]] inline auto resolve_self_cfire_binary_for_manifest(const std::filesystem::path& runtime_dir) -> std::filesystem::path {
    std::error_code ec;
#if defined(__APPLE__)
    char ep[4096];
    std::uint32_t sz = sizeof(ep);
    if (_NSGetExecutablePath(ep, &sz) == 0) {
        std::filesystem::path p(ep);
        auto canon = std::filesystem::weakly_canonical(p, ec);
        if (!ec && !canon.empty() && std::filesystem::is_regular_file(canon, ec)) return canon;
        if (std::filesystem::is_regular_file(p, ec)) return p;
    }
#elif defined(__linux__)
    char ep[4096];
    ssize_t len = ::readlink("/proc/self/exe", ep, sizeof(ep) - 1);
    if (len > 0) {
        ep[len] = '\0';
        std::filesystem::path p(ep);
        if (std::filesystem::is_regular_file(p, ec)) return p;
    }
#elif defined(_WIN32)
    wchar_t wep[4096];
    DWORD wlen = ::GetModuleFileNameW(nullptr, wep, 4096);
    if (wlen > 0 && wlen < 4096) {
        std::filesystem::path p(std::wstring_view(wep, wlen));
        if (std::filesystem::is_regular_file(p, ec)) return p;
    }
#endif
    if (!runtime_dir.empty()) {
        auto cand = runtime_dir.parent_path() /
#if defined(_WIN32)
            "cfire.exe";
#else
            "cfire";
#endif
        if (std::filesystem::is_regular_file(cand, ec)) return cand;
    }
    return std::filesystem::path("cfire");
}

[[nodiscard]] inline auto collect_selected_external_deps(
    const ParsedBuildCf& parsed,
    const std::vector<std::string>& pkg_deps,
    const std::vector<std::string>& target_deps
) -> std::vector<ExternalDepSpec> {
    std::vector<ExternalDepSpec> out;
    std::unordered_set<std::string> seen;
    auto add_ref = [&](std::string_view ref) {
        for (const auto& dep : parsed.external_deps) {
            if (dep.name == ref && seen.insert(dep.name).second) {
                out.push_back(dep);
                return;
            }
        }
    };
    for (const auto& r : pkg_deps) add_ref(r);
    for (const auto& r : target_deps) add_ref(r);
    return out;
}

[[nodiscard]] CFIRE_INFRA_INLINE auto parse_build_cf(
    const std::filesystem::path& build_cf_path,
    std::string_view target_triple = ""
) -> std::expected<ParsedBuildCf, std::string>;

[[nodiscard]] CFIRE_INFRA_INLINE auto resolve_build_target(
    const std::filesystem::path& base_dir_or_build_cf,
    std::string_view target_name = "",
    bool prefer_wasm = false
) -> std::optional<TargetResolution>;

[[nodiscard]] CFIRE_INFRA_INLINE auto resolve_test_targets(
    const std::filesystem::path& base_dir_or_build_cf,
    std::string_view target_name = "",
    std::string* out_err = nullptr
) -> std::optional<TestTargetResolution>;

CFIRE_INFRA_INLINE void parse_cmake_manifest(
    const std::filesystem::path& cmake_lists,
    ExternalDepSpec& dep
);

[[nodiscard]] inline auto is_valid_c_macro_ident(std::string_view s) -> bool {
    if (s.empty()) return false;
    auto is_alpha = [](unsigned char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_'; };
    if (!is_alpha(static_cast<unsigned char>(s[0]))) return false;
    for (std::size_t i = 1; i < s.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (!is_alpha(c) && !(c >= '0' && c <= '9')) return false;
    }
    return true;
}

[[nodiscard]] inline auto normalize_define_spec(std::string_view raw) -> std::expected<std::string, std::string> {
    while (!raw.empty() && std::isspace(static_cast<unsigned char>(raw.front()))) raw.remove_prefix(1);
    while (!raw.empty() && std::isspace(static_cast<unsigned char>(raw.back()))) raw.remove_suffix(1);
    if (raw.starts_with("-D")) raw.remove_prefix(2);
    if (raw.empty()) {
        return std::unexpected("empty C/C++ preprocessor define; expected MACRO or MACRO=VAL");
    }
    auto eq = raw.find('=');
    std::string_view key = (eq == std::string_view::npos) ? raw : raw.substr(0, eq);
    if (!is_valid_c_macro_ident(key)) {
        return std::unexpected(std::format(
            "invalid C macro identifier '{}' in define '{}' (expected [A-Za-z_][A-Za-z0-9_]*)", key, raw));
    }
    return std::string(raw);
}

CFIRE_INFRA_INLINE void apply_manifest_pkg_fields(
    BuildPlan& plan,
    const std::filesystem::path& bcf_dir,
    const std::vector<std::string>& pkg_configs,
    const std::vector<std::string>& libraries,
    const std::vector<std::string>& frameworks,
    const std::vector<std::string>& includes,
    const std::vector<std::string>& defines = {},
    const std::vector<std::string>& cflags = {},
    const std::vector<std::string>& ldflags = {}
);

CFIRE_INFRA_INLINE auto resolve_plan_pkg_configs(
    BuildPlan& plan,
    const std::filesystem::path& runtime_dir,
    const std::string& pc_override = "",
    bool strict_missing = false
) -> std::expected<void, std::string>;

[[nodiscard]] CFIRE_INFRA_INLINE auto resolve_plan_defines(
    BuildPlan& plan
) -> std::expected<void, std::string>;

#if !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_INFRA_IMPL)

[[nodiscard]] CFIRE_INFRA_INLINE auto parse_build_cf(
    const std::filesystem::path& build_cf_path,
    std::string_view target_triple)
    -> std::expected<ParsedBuildCf, std::string> {
    auto raw = read_file_text(build_cf_path);
    if (!raw) return std::unexpected(raw.error());
    auto ast = frontend::parse_source(build_cf_path.string(), *raw);
    if (!ast) return std::unexpected(ast.error());

    std::error_code bcf_ec;
    auto bcf_abs = std::filesystem::weakly_canonical(build_cf_path, bcf_ec);
    auto bcf_dir = (bcf_ec ? std::filesystem::absolute(build_cf_path, bcf_ec) : bcf_abs).parent_path();

    // Determine deterministic target OS & arch for `build.os()` / `build.arch()` evaluation
    std::string target_os;
    std::string target_arch;
    {
        std::string tt(target_triple);
        if (tt == "wasm" || tt == "web" || tt.find("wasm") != std::string::npos) {
            target_os = "wasm";
            target_arch = "wasm32";
        } else if (tt == "ios" || tt == "ios-sim" || tt.find("apple-ios") != std::string::npos) {
            target_os = "ios";
            target_arch = "arm64";
        } else if (!tt.empty()) {
            if (tt.find("apple-macos") != std::string::npos || tt.find("apple-darwin") != std::string::npos) {
                target_os = "macos";
            } else if (tt.find("windows") != std::string::npos || tt.find("win32") != std::string::npos || tt.find("mingw") != std::string::npos) {
                target_os = "windows";
            } else if (tt.find("linux") != std::string::npos) {
                target_os = "linux";
            }
            if (tt.find("arm64") != std::string::npos || tt.find("aarch64") != std::string::npos) {
                target_arch = "arm64";
            } else if (tt.find("x86_64") != std::string::npos || tt.find("amd64") != std::string::npos) {
                target_arch = "x86_64";
            }
        }
        if (target_os.empty()) {
#if defined(__APPLE__)
            target_os = "macos";
#elif defined(_WIN32)
            target_os = "windows";
#elif defined(__linux__)
            target_os = "linux";
#else
            target_os = "unknown";
#endif
        }
        if (target_arch.empty()) {
#if defined(__aarch64__) || defined(_M_ARM64) || defined(__arm64__)
            target_arch = "arm64";
#elif defined(__x86_64__) || defined(_M_X64)
            target_arch = "x86_64";
#else
            target_arch = "unknown";
#endif
        }
    }

    struct ManifestVal {
        enum class Kind { Bool, Str, List, Map, SubStruct, TargetRef };
        Kind kind = Kind::Str;
        bool b = false;
        std::string s{};
        std::vector<std::string> list{};
        std::vector<std::pair<std::string, std::pair<bool, std::string>>> map_entries{}; // key -> (is_bool, str_or_bool_val)
        std::vector<std::pair<std::string, std::vector<std::string>>> map_list_entries{}; // key -> []str
        std::string sub_type{}; // "Run", "Sign", "AppleExtension", "Apple", "Web", "Step"
        RunSpec run{};
        SignSpec sign{};
        AppleExtensionSpec apple_extension{};
        AppleSpec apple{};
        WebSpec web{};
        TaskStepSpec step{};
    };
    std::unordered_map<std::string, ManifestVal> env;

    auto invalid_val = [&](int line, std::string_view msg) -> std::unexpected<std::string> {
        return std::unexpected(std::format("{}:{}: {} (cfire/INVALID-BUILD-VALUE)", build_cf_path.string(), line, msg));
    };
    auto retired_api = [&](int line, std::string_view msg) -> std::unexpected<std::string> {
        return std::unexpected(std::format("{}:{}: {} (cfire/RETIRED-API)", build_cf_path.string(), line, msg));
    };

    auto strip_build_type = [](std::string_view tname) -> std::string_view {
        if (tname.starts_with("build.")) return tname.substr(6);
        if (tname.starts_with("build::")) return tname.substr(7);
        return {};
    };

    auto validate_struct_fields = [&](std::string_view struct_name, const frontend::StructLitExpr& st_lit) -> std::expected<void, std::string> {
        const auto* spec = schema::find_build_struct(struct_name);
        if (!spec) {
            return invalid_val(st_lit.fields.empty() ? 1 : (st_lit.fields.front().value ? st_lit.fields.front().value->line : 1),
                std::format("unknown build manifest struct 'build.{}'", struct_name));
        }
        for (const auto& fld : st_lit.fields) {
            int fline = fld.value ? fld.value->line : 1;
            if (schema::find_build_field(struct_name, fld.name)) continue;
            if (auto hint = schema::retired_build_field_hint(struct_name, fld.name); !hint.empty()) {
                return retired_api(fline, std::format("field '{}' on 'build.{}' has been retired; {}", fld.name, struct_name, hint));
            }
            return invalid_val(fline, std::format("unknown field '{}' on 'build.{}' (allowed: {})",
                fld.name, struct_name, schema::allowed_fields_csv(*spec)));
        }
        return {};
    };

    auto is_likely_build_interp = [](std::string_view sv, const frontend::InterpPlaceholder& ph) -> bool {
        if (ph.start_pos + 1 >= sv.size()) return false;
        char first_raw = sv[ph.start_pos + 1];
        if (std::isspace(static_cast<unsigned char>(first_raw))) return false;
        if (!(std::isalnum(static_cast<unsigned char>(first_raw)) || first_raw == '_' || first_raw == '(' || first_raw == '*')) {
            return false;
        }
        bool in_q = false;
        for (std::size_t i = 0; i < ph.expr_text.size(); ++i) {
            char c = ph.expr_text[i];
            if (c == '"' && (i == 0 || ph.expr_text[i - 1] != '\\')) in_q = !in_q;
            else if (!in_q) {
                if (c == ';') return false;
                if (c == ':') {
                    bool is_dcol = (i + 1 < ph.expr_text.size() && ph.expr_text[i + 1] == ':') ||
                                   (i > 0 && ph.expr_text[i - 1] == ':');
                    if (!is_dcol) return false;
                }
            }
        }
        bool all_digits = !ph.expr_text.empty() && std::ranges::all_of(ph.expr_text, [](unsigned char c) {
            return std::isdigit(c) || c == ',';
        });
        return !all_digits;
    };

    auto unescape_braces = [](std::string_view seg) -> std::string {
        std::string out;
        out.reserve(seg.size());
        for (std::size_t i = 0; i < seg.size(); ++i) {
            if (seg[i] == '\\' && i + 1 < seg.size() && (seg[i + 1] == '{' || seg[i + 1] == '}')) {
                out.push_back(seg[i + 1]);
                ++i;
            } else {
                out.push_back(seg[i]);
            }
        }
        return out;
    };

    // Forward declarations of recursive sub-struct parsers
    std::function<std::expected<ManifestVal, std::string>(const frontend::Expr&)> eval_expr;
    std::function<std::expected<RunSpec, std::string>(const frontend::StructLitExpr&, int)> parse_run_spec;
    std::function<std::expected<SignSpec, std::string>(const frontend::StructLitExpr&, int)> parse_sign_spec;
    std::function<std::expected<AppleExtensionSpec, std::string>(const frontend::StructLitExpr&, int)> parse_apple_extension_spec;
    std::function<std::expected<AppleSpec, std::string>(const frontend::StructLitExpr&, int)> parse_apple_spec;
    std::function<std::expected<WebSpec, std::string>(const frontend::StructLitExpr&, int)> parse_web_spec;
    std::function<std::expected<TaskStepSpec, std::string>(const frontend::StructLitExpr&, int)> parse_step_spec;

    auto eval_interp_string = [&](int line, std::string_view sv) -> std::expected<std::string, std::string> {
        if (sv.find('{') == std::string_view::npos && sv.find('}') == std::string_view::npos) {
            return std::string(sv);
        }
        auto phs = frontend::scan_interpolation_placeholders(sv);
        std::string out;
        std::size_t cursor = 0;
        for (const auto& ph : phs) {
            if (!is_likely_build_interp(sv, ph)) continue;
            if (ph.start_pos > cursor) {
                out += unescape_braces(sv.substr(cursor, ph.start_pos - cursor));
            }
            auto parsed_snip = frontend::parse_expr_snippet("<build-interp>", ph.expr_text, line, 1);
            if (!parsed_snip || !parsed_snip->expr) {
                return invalid_val(line, std::format("invalid expression '{}' in build.cf string interpolation", ph.expr_text));
            }
            auto ev = eval_expr(*parsed_snip->expr);
            if (!ev) return std::unexpected(ev.error());
            if (ev->kind == ManifestVal::Kind::Str) {
                out += ev->s;
            } else if (ev->kind == ManifestVal::Kind::Bool) {
                out += ev->b ? "true" : "false";
            } else {
                return invalid_val(line, std::format("interpolated expression '{}' in build.cf must evaluate to string or bool", ph.expr_text));
            }
            cursor = ph.end_pos + 1;
        }
        if (cursor < sv.size()) {
            out += unescape_braces(sv.substr(cursor));
        }
        return out;
    };

    eval_expr = [&](const frontend::Expr& expr) -> std::expected<ManifestVal, std::string> {
        if (const auto* lit = std::get_if<frontend::LiteralExpr>(&expr.node)) {
            if (lit->kind == frontend::TokenKind::KwTrue) {
                return ManifestVal{ManifestVal::Kind::Bool, true, "true", {}, {}};
            }
            if (lit->kind == frontend::TokenKind::KwFalse) {
                return ManifestVal{ManifestVal::Kind::Bool, false, "false", {}, {}};
            }
            if (lit->kind == frontend::TokenKind::String) {
                auto interp = eval_interp_string(expr.line, lit->value);
                if (!interp) return std::unexpected(interp.error());
                return ManifestVal{ManifestVal::Kind::Str, false, std::move(*interp), {}, {}};
            }
            if (lit->kind == frontend::TokenKind::RawString) {
                if (schema::contains_retired_build_placeholder(lit->value)) {
                    return retired_api(expr.line,
                        "backtick `${...}` placeholders in build.cf have been retired; "
                        "use `build.env(...)`, `build.out(...)`, `build.manifest_dir()`, or `build.cfire_bin()` with native `\"{expr}\"` string interpolation");
                }
                return ManifestVal{ManifestVal::Kind::Str, false, lit->value, {}, {}};
            }
            if (lit->kind == frontend::TokenKind::Int || lit->kind == frontend::TokenKind::Float ||
                lit->kind == frontend::TokenKind::Char || lit->kind == frontend::TokenKind::Byte) {
                return ManifestVal{ManifestVal::Kind::Str, false, lit->value, {}, {}};
            }
            return invalid_val(expr.line, "unsupported literal kind in build.cf manifest value");
        }
        if (const auto* id = std::get_if<frontend::IdentExpr>(&expr.node)) {
            auto it = env.find(id->name);
            if (it == env.end()) {
                return invalid_val(expr.line, std::format("unknown or non-constant identifier '{}' in build.cf", id->name));
            }
            return it->second;
        }
        if (const auto* un = std::get_if<frontend::UnaryExpr>(&expr.node)) {
            if (!un->operand) return invalid_val(expr.line, "missing unary operand in build.cf");
            auto ov = eval_expr(*un->operand);
            if (!ov) return ov;
            if (un->op == "!") {
                if (ov->kind != ManifestVal::Kind::Bool) {
                    return invalid_val(expr.line, "'!' operand in build.cf must be bool");
                }
                return ManifestVal{ManifestVal::Kind::Bool, !ov->b, !ov->b ? "true" : "false", {}, {}};
            }
            if (un->op == "-") {
                if (ov->kind != ManifestVal::Kind::Str) {
                    return invalid_val(expr.line, "unary '-' operand in build.cf must be numeric literal");
                }
                return ManifestVal{ManifestVal::Kind::Str, false, "-" + ov->s, {}, {}};
            }
            return invalid_val(expr.line, std::format("unsupported unary operator '{}' in build.cf", un->op));
        }
        if (const auto* call = std::get_if<frontend::CallExpr>(&expr.node)) {
            if (call->callee) {
                if (const auto* mem = std::get_if<frontend::MemberExpr>(&call->callee->node)) {
                    if (mem->object) {
                        if (const auto* obj_id = std::get_if<frontend::IdentExpr>(&mem->object->node)) {
                            if (obj_id->name == "build") {
                                if (auto rh = schema::retired_build_call_hint(mem->field); !rh.empty()) {
                                    return retired_api(expr.line, std::format("'build.{}(...)' has been retired; {}", mem->field, rh));
                                }
                                if (call->args.empty()) {
                                    if (mem->field == "os") return ManifestVal{ManifestVal::Kind::Str, false, target_os, {}, {}};
                                    if (mem->field == "arch") return ManifestVal{ManifestVal::Kind::Str, false, target_arch, {}, {}};
                                    if (mem->field == "manifest_dir") return ManifestVal{ManifestVal::Kind::Str, false, bcf_dir.string(), {}, {}};
                                    if (mem->field == "cfire_bin") return ManifestVal{ManifestVal::Kind::Str, false, std::string(kBuildCfireBinMarker), {}, {}};
                                }
                                if (mem->field == "env" && !call->args.empty() && call->args[0].value) {
                                    auto kr = eval_expr(*call->args[0].value);
                                    if (!kr) return kr;
                                    if (kr->kind != ManifestVal::Kind::Str) {
                                        return invalid_val(expr.line, "build.env key must be a string");
                                    }
                                    std::string def_val;
                                    if (call->args.size() >= 2 && call->args[1].value) {
                                        auto dr = eval_expr(*call->args[1].value);
                                        if (!dr) return dr;
                                        def_val = dr->s;
                                    }
                                    const char* ev = std::getenv(kr->s.c_str());
                                    return ManifestVal{ManifestVal::Kind::Str, false, ev ? std::string(ev) : def_val, {}, {}};
                                }
                                if (mem->field == "out" && call->args.size() == 1 && call->args[0].value) {
                                    std::string tname;
                                    if (const auto* tid = std::get_if<frontend::IdentExpr>(&call->args[0].value->node)) {
                                        tname = tid->name;
                                    } else {
                                        auto tr = eval_expr(*call->args[0].value);
                                        if (!tr) return tr;
                                        tname = tr->s;
                                    }
                                    return ManifestVal{ManifestVal::Kind::Str, false,
                                        std::format("{}{}{}", kBuildOutMarkerPrefix, tname, kBuildOutMarkerSuffix), {}, {}};
                                }
                                return invalid_val(expr.line, std::format("unknown build helper 'build.{}'", mem->field));
                            }
                        }
                    }
                }
            }
            return invalid_val(expr.line, "call expression cannot be evaluated as a compile-time constant in build.cf");
        }
        if (const auto* bin = std::get_if<frontend::BinaryExpr>(&expr.node)) {
            if (!bin->left || !bin->right) {
                return invalid_val(expr.line, "incomplete binary expression in build.cf");
            }
            auto lv = eval_expr(*bin->left);
            if (!lv) return lv;
            if (bin->op == "&&") {
                if (lv->kind != ManifestVal::Kind::Bool) return invalid_val(expr.line, "'&&' requires bool operands in build.cf");
                if (!lv->b) return ManifestVal{ManifestVal::Kind::Bool, false, "false", {}, {}};
                auto rv = eval_expr(*bin->right);
                if (!rv) return rv;
                if (rv->kind != ManifestVal::Kind::Bool) return invalid_val(expr.line, "'&&' requires bool operands in build.cf");
                return rv;
            }
            if (bin->op == "||") {
                if (lv->kind != ManifestVal::Kind::Bool) return invalid_val(expr.line, "'||' requires bool operands in build.cf");
                if (lv->b) return ManifestVal{ManifestVal::Kind::Bool, true, "true", {}, {}};
                auto rv = eval_expr(*bin->right);
                if (!rv) return rv;
                if (rv->kind != ManifestVal::Kind::Bool) return invalid_val(expr.line, "'||' requires bool operands in build.cf");
                return rv;
            }
            auto rv = eval_expr(*bin->right);
            if (!rv) return rv;
            if (bin->op == "==" || bin->op == "!=") {
                if (lv->kind != rv->kind) {
                    return invalid_val(expr.line, std::format("cannot compare incompatible manifest value types with '{}'", bin->op));
                }
                bool eq = false;
                if (lv->kind == ManifestVal::Kind::Str) eq = (lv->s == rv->s);
                else if (lv->kind == ManifestVal::Kind::Bool) eq = (lv->b == rv->b);
                else if (lv->kind == ManifestVal::Kind::List) eq = (lv->list == rv->list);
                else return invalid_val(expr.line, "maps/structs cannot be compared in build.cf");
                bool res = (bin->op == "==") ? eq : !eq;
                return ManifestVal{ManifestVal::Kind::Bool, res, res ? "true" : "false", {}, {}};
            }
            if (bin->op == "+") {
                if (lv->kind == ManifestVal::Kind::Str && rv->kind == ManifestVal::Kind::Str) {
                    return ManifestVal{ManifestVal::Kind::Str, false, lv->s + rv->s, {}, {}};
                }
                if (lv->kind == ManifestVal::Kind::List && rv->kind == ManifestVal::Kind::List) {
                    std::vector<std::string> joined = lv->list;
                    joined.insert(joined.end(), rv->list.begin(), rv->list.end());
                    return ManifestVal{ManifestVal::Kind::List, false, {}, std::move(joined), {}};
                }
                return invalid_val(expr.line, "'+' in build.cf requires two strings or two string lists");
            }
            return invalid_val(expr.line, std::format("unsupported operator '{}' in build.cf expression", bin->op));
        }
        if (const auto* arr = std::get_if<frontend::ArrayLitExpr>(&expr.node)) {
            std::vector<std::string> items;
            items.reserve(arr->elements.size());
            for (const auto& el : arr->elements) {
                if (!el) continue;
                auto ev = eval_expr(*el);
                if (!ev) return ev;
                if (ev->kind != ManifestVal::Kind::Str) {
                    return invalid_val(el->line, "list elements in build.cf must evaluate to constant strings");
                }
                items.push_back(std::move(ev->s));
            }
            return ManifestVal{ManifestVal::Kind::List, false, {}, std::move(items), {}};
        }
        if (const auto* st_lit = std::get_if<frontend::StructLitExpr>(&expr.node)) {
            if (!st_lit->type_name.empty()) {
                std::string_view short_t = strip_build_type(st_lit->type_name);
                if (!short_t.empty()) {
                    if (auto rh = schema::retired_build_type_hint(short_t); !rh.empty()) {
                        return retired_api(expr.line, std::format("'build.{}' has been retired; {}", short_t, rh));
                    }
                    ManifestVal mv;
                    mv.kind = ManifestVal::Kind::SubStruct;
                    mv.sub_type = std::string(short_t);
                    if (short_t == "Run") {
                        auto r = parse_run_spec(*st_lit, expr.line);
                        if (!r) return std::unexpected(r.error());
                        mv.run = std::move(*r);
                        return mv;
                    }
                    if (short_t == "Sign") {
                        auto r = parse_sign_spec(*st_lit, expr.line);
                        if (!r) return std::unexpected(r.error());
                        mv.sign = std::move(*r);
                        return mv;
                    }
                    if (short_t == "AppleExtension") {
                        auto r = parse_apple_extension_spec(*st_lit, expr.line);
                        if (!r) return std::unexpected(r.error());
                        mv.apple_extension = std::move(*r);
                        return mv;
                    }
                    if (short_t == "Apple") {
                        auto r = parse_apple_spec(*st_lit, expr.line);
                        if (!r) return std::unexpected(r.error());
                        mv.apple = std::move(*r);
                        return mv;
                    }
                    if (short_t == "Web") {
                        auto r = parse_web_spec(*st_lit, expr.line);
                        if (!r) return std::unexpected(r.error());
                        mv.web = std::move(*r);
                        return mv;
                    }
                    if (short_t == "Step") {
                        auto r = parse_step_spec(*st_lit, expr.line);
                        if (!r) return std::unexpected(r.error());
                        mv.step = std::move(*r);
                        return mv;
                    }
                }
                return invalid_val(expr.line, std::format("struct literal '{}' cannot be used as a field value in build.cf", st_lit->type_name));
            }
            ManifestVal mv;
            mv.kind = ManifestVal::Kind::Map;
            for (const auto& mf : st_lit->fields) {
                if (!mf.value) {
                    mv.map_entries.emplace_back(mf.name, std::pair<bool, std::string>{true, "true"});
                    continue;
                }
                auto fv = eval_expr(*mf.value);
                if (!fv) return fv;
                if (fv->kind == ManifestVal::Kind::Bool) {
                    mv.map_entries.emplace_back(mf.name, std::pair<bool, std::string>{true, fv->b ? "true" : "false"});
                } else if (fv->kind == ManifestVal::Kind::Str) {
                    mv.map_entries.emplace_back(mf.name, std::pair<bool, std::string>{false, fv->s});
                } else if (fv->kind == ManifestVal::Kind::List) {
                    mv.map_list_entries.emplace_back(mf.name, fv->list);
                } else {
                    return invalid_val(mf.value->line, std::format("map field '{}' value in build.cf must be bool, string, or string list", mf.name));
                }
            }
            return mv;
        }
        if (const auto* me = std::get_if<frontend::MatchExpr>(&expr.node)) {
            if (!me->target) return invalid_val(expr.line, "missing condition/target in build.cf branch expression");
            auto eval_branch_body = [&](const std::vector<frontend::StmtPtr>& body) -> std::expected<ManifestVal, std::string> {
                if (body.size() != 1 || !body[0]) {
                    return invalid_val(expr.line, "conditional branch in build.cf must contain a single expression");
                }
                if (const auto* es = std::get_if<frontend::ExprStmt>(&body[0]->node); es && es->expr) {
                    return eval_expr(*es->expr);
                }
                if (const auto* rs = std::get_if<frontend::ReturnStmt>(&body[0]->node); rs && rs->value) {
                    return eval_expr(*rs->value);
                }
                return invalid_val(body[0]->line, "conditional branch statement cannot be evaluated at compile time in build.cf");
            };
            auto tv = eval_expr(*me->target);
            if (!tv) return tv;
            if (me->is_if) {
                if (tv->kind != ManifestVal::Kind::Bool) {
                    return invalid_val(me->target->line, "'if' condition in build.cf must evaluate to bool");
                }
                if (me->arms.size() < 2) {
                    return invalid_val(expr.line, "'if' expression in build.cf requires an 'else' branch");
                }
                return eval_branch_body(tv->b ? me->arms[0].body : me->arms[1].body);
            }
            auto pattern_matches = [&](const frontend::MatchPattern& pat) -> bool {
                if (pat.variant_name == "_") return true;
                if (tv->kind == ManifestVal::Kind::Str) {
                    std::string_view lit = pat.literal_val;
                    if (lit.size() >= 2 && lit.front() == '"' && lit.back() == '"') {
                        lit = lit.substr(1, lit.size() - 2);
                    } else if (lit.starts_with("R\"(") && lit.ends_with(")\"") && lit.size() >= 5) {
                        lit = lit.substr(3, lit.size() - 5);
                    }
                    return lit == tv->s;
                }
                if (tv->kind == ManifestVal::Kind::Bool) {
                    return (tv->b && pat.literal_val == "true") || (!tv->b && pat.literal_val == "false");
                }
                return false;
            };
            for (const auto& arm : me->arms) {
                if (arm.guard) {
                    return invalid_val(arm.line, "match guards are not supported in build.cf constant expressions");
                }
                if (arm.variant_name == "_") {
                    return eval_branch_body(arm.body);
                }
                bool matched = false;
                if (!arm.patterns.empty()) {
                    for (const auto& pat : arm.patterns) {
                        if (pattern_matches(pat)) {
                            matched = true;
                            break;
                        }
                    }
                } else {
                    matched = pattern_matches(arm.to_pattern());
                }
                if (matched) return eval_branch_body(arm.body);
            }
            return invalid_val(expr.line, "non-exhaustive match in build.cf constant expression");
        }
        return invalid_val(expr.line, "expression cannot be evaluated as a compile-time constant in build.cf");
    };

    std::string eval_err;
    auto eval_str = [&](const frontend::Expr& expr) -> std::string {
        if (!eval_err.empty()) return {};
        auto r = eval_expr(expr);
        if (!r) { eval_err = r.error(); return {}; }
        if (r->kind != ManifestVal::Kind::Str) {
            eval_err = invalid_val(expr.line, "expected constant string value in build.cf").error();
            return {};
        }
        return r->s;
    };
    auto eval_bool = [&](const frontend::Expr& expr) -> bool {
        if (!eval_err.empty()) return false;
        auto r = eval_expr(expr);
        if (!r) { eval_err = r.error(); return false; }
        if (r->kind != ManifestVal::Kind::Bool) {
            eval_err = invalid_val(expr.line, "expected constant bool value in build.cf").error();
            return false;
        }
        return r->b;
    };
    auto eval_u64 = [&](const frontend::Expr& expr, std::string_view field_name) -> std::uint64_t {
        if (!eval_err.empty()) return 0;
        std::string s = eval_str(expr);
        if (!eval_err.empty()) return 0;
        std::uint64_t out_v = 0;
        auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out_v);
        if (s.empty() || ec != std::errc{} || ptr != s.data() + s.size()) {
            eval_err = invalid_val(expr.line, std::format("field '{}' in build.cf must be a non-negative integer", field_name)).error();
            return 0;
        }
        return out_v;
    };
    auto collect_str_or_arr = [&](const frontend::Expr& expr, std::vector<std::string>& out, bool clear_arr = false) {
        if (!eval_err.empty()) return;
        auto r = eval_expr(expr);
        if (!r) { eval_err = r.error(); return; }
        if (r->kind == ManifestVal::Kind::List) {
            if (clear_arr) out = r->list;
            else out.insert(out.end(), r->list.begin(), r->list.end());
        } else if (r->kind == ManifestVal::Kind::Str) {
            if (clear_arr) out = {r->s};
            else out.push_back(r->s);
        } else {
            eval_err = invalid_val(expr.line, "expected constant string or string list in build.cf").error();
        }
    };
    auto collect_env_map = [&](const frontend::Expr& expr, std::vector<std::pair<std::string, std::string>>& out, std::string_view ctx_label) {
        if (!eval_err.empty()) return;
        auto r = eval_expr(expr);
        if (!r) { eval_err = r.error(); return; }
        if (r->kind != ManifestVal::Kind::Map) {
            eval_err = invalid_val(expr.line, std::format("field '{}' in {} must be a map literal", "env", ctx_label)).error();
            return;
        }
        if (!r->map_list_entries.empty()) {
            eval_err = invalid_val(expr.line, std::format("field 'env' in {} must contain only bool or string values", ctx_label)).error();
            return;
        }
        for (const auto& [k, vp] : r->map_entries) {
            out.emplace_back(k, vp.second);
        }
    };
    auto collect_ref_list = [&](const frontend::Expr& ex, std::vector<std::string>& out) {
        if (!eval_err.empty()) return;
        if (const auto* arr = std::get_if<frontend::ArrayLitExpr>(&ex.node)) {
            for (const auto& el : arr->elements) {
                if (!el) continue;
                if (const auto* id = std::get_if<frontend::IdentExpr>(&el->node)) out.push_back(id->name);
                else out.push_back(eval_str(*el));
            }
        } else if (const auto* id = std::get_if<frontend::IdentExpr>(&ex.node)) {
            out.push_back(id->name);
        } else {
            out.push_back(eval_str(ex));
        }
    };

    std::string def_err;
    auto push_define_raw = [&](std::vector<std::string>& out, std::string_view spec) {
        if (!def_err.empty()) return;
        auto norm = normalize_define_spec(spec);
        if (!norm) { def_err = norm.error(); return; }
        if (std::find(out.begin(), out.end(), *norm) == out.end()) out.push_back(std::move(*norm));
    };
    auto collect_defines_expr = [&](const frontend::Expr& expr, std::vector<std::string>& out) {
        if (!eval_err.empty() || !def_err.empty()) return;
        auto r = eval_expr(expr);
        if (!r) { eval_err = r.error(); return; }
        if (r->kind == ManifestVal::Kind::Map) {
            if (!r->map_list_entries.empty()) {
                eval_err = invalid_val(expr.line, "defines map in build.cf must contain only bool or string values").error();
                return;
            }
            for (const auto& [k, val_pair] : r->map_entries) {
                if (!def_err.empty()) return;
                if (!is_valid_c_macro_ident(k)) {
                    def_err = std::format("invalid C macro identifier '{}' in build.cf defines (expected [A-Za-z_][A-Za-z0-9_]*)", k);
                    return;
                }
                if (val_pair.first) {
                    if (val_pair.second == "true") push_define_raw(out, k);
                } else {
                    push_define_raw(out, std::format("{}={}", k, val_pair.second));
                }
            }
        } else if (r->kind == ManifestVal::Kind::List) {
            for (const auto& item : r->list) push_define_raw(out, item);
        } else if (r->kind == ManifestVal::Kind::Str) {
            push_define_raw(out, r->s);
        } else {
            eval_err = invalid_val(expr.line, "defines field must be a map, string list, or string in build.cf").error();
        }
    };
    auto collect_link_libs_expr = [&](const frontend::Expr& expr, std::vector<std::string>& out) {
        std::vector<std::string> raw;
        collect_str_or_arr(expr, raw);
        for (const auto& p : raw) {
            if (p.empty()) continue;
            std::filesystem::path lp(p);
            if (lp.is_relative() && !bcf_dir.empty()) lp = (bcf_dir / lp).lexically_normal();
            out.push_back(lp.string());
        }
    };
    auto validate_backend = [&](const frontend::Expr& expr) -> std::string {
        std::string bm = eval_str(expr);
        if (!eval_err.empty()) return {};
        if (!bm.empty() && bm != "auto" && bm != "c" && bm != "llvm" && bm != "cpp") {
            eval_err = invalid_val(expr.line, std::format("invalid backend '{}' in build.cf (expected auto, c, llvm, or cpp)", bm)).error();
            return {};
        }
        return bm;
    };
    auto validate_contracts = [&](const frontend::Expr& expr) -> std::string {
        std::string cm = eval_str(expr);
        if (!eval_err.empty()) return {};
        if (!cm.empty() && cm != "off" && cm != "requires" && cm != "requires-invariant" &&
            cm != "observe" && cm != "enforce") {
            eval_err = invalid_val(expr.line, std::format("invalid contracts mode '{}' in build.cf (expected off, requires, requires-invariant, observe, or enforce)", cm)).error();
            return {};
        }
        return cm;
    };

    parse_run_spec = [&](const frontend::StructLitExpr& st_lit, int) -> std::expected<RunSpec, std::string> {
        if (auto vr = validate_struct_fields("Run", st_lit); !vr) return std::unexpected(vr.error());
        RunSpec rs;
        for (const auto& fld : st_lit.fields) {
            if (!fld.value) continue;
            if (fld.name == "args") collect_str_or_arr(*fld.value, rs.args, true);
            else if (fld.name == "env") collect_env_map(*fld.value, rs.env, "build.Run");
            else if (fld.name == "work_dir") {
                std::string wd = eval_str(*fld.value);
                if (!wd.empty()) {
                    std::filesystem::path wp(wd);
                    if (wp.is_relative() && !bcf_dir.empty()) wp = (bcf_dir / wp).lexically_normal();
                    rs.work_dir = wp.string();
                }
            }
            if (!eval_err.empty()) return std::unexpected(eval_err);
        }
        return rs;
    };

    parse_sign_spec = [&](const frontend::StructLitExpr& st_lit, int) -> std::expected<SignSpec, std::string> {
        if (auto vr = validate_struct_fields("Sign", st_lit); !vr) return std::unexpected(vr.error());
        SignSpec ss;
        for (const auto& fld : st_lit.fields) {
            if (!fld.value) continue;
            if (fld.name == "identity") ss.identity = eval_str(*fld.value);
            else if (fld.name == "identifier") ss.identifier = eval_str(*fld.value);
            else if (fld.name == "required") { ss.required = eval_bool(*fld.value); ss.has_required = true; }
            else if (fld.name == "team_id") ss.team_id = eval_str(*fld.value);
            else if (fld.name == "entitlements") ss.entitlements = eval_str(*fld.value);
            else if (fld.name == "provisioning_profile") ss.provisioning_profile = eval_str(*fld.value);
            if (!eval_err.empty()) return std::unexpected(eval_err);
        }
        return ss;
    };

    auto apply_info_plist_map = [&](const frontend::Expr& expr,
                                    std::string_view ctx_name,
                                    std::vector<std::pair<std::string, std::string>>& extras,
                                    std::unordered_set<std::string>& bool_keys,
                                    std::vector<std::pair<std::string, std::vector<std::string>>>& list_entries) -> std::expected<void, std::string> {
        auto r = eval_expr(expr);
        if (!r) return std::unexpected(r.error());
        if (r->kind != ManifestVal::Kind::Map) {
            return invalid_val(expr.line, std::format("info_plist in {} must be a map literal", ctx_name));
        }
        auto erase_scalar = [&](const std::string& k) {
            extras.erase(std::remove_if(extras.begin(), extras.end(),
                [&](const auto& kv) { return kv.first == k; }), extras.end());
            bool_keys.erase(k);
        };
        auto erase_list = [&](const std::string& k) {
            list_entries.erase(std::remove_if(list_entries.begin(), list_entries.end(),
                [&](const auto& kv) { return kv.first == k; }), list_entries.end());
        };
        for (const auto& [k, vp] : r->map_entries) {
            erase_list(k);
            bool updated = false;
            for (auto& kv : extras) {
                if (kv.first == k) {
                    kv.second = vp.second;
                    if (vp.first) bool_keys.insert(k);
                    else bool_keys.erase(k);
                    updated = true;
                    break;
                }
            }
            if (!updated) {
                extras.emplace_back(k, vp.second);
                if (vp.first) bool_keys.insert(k);
            }
        }
        for (const auto& [k, items] : r->map_list_entries) {
            erase_scalar(k);
            bool updated = false;
            for (auto& kv : list_entries) {
                if (kv.first == k) {
                    kv.second = items;
                    updated = true;
                    break;
                }
            }
            if (!updated) {
                list_entries.emplace_back(k, items);
            }
        }
        return {};
    };

    auto eval_substruct = [&](const frontend::Expr& expr, std::string_view expect_type) -> std::expected<ManifestVal, std::string> {
        auto r = eval_expr(expr);
        if (!r) return std::unexpected(r.error());
        if (r->kind != ManifestVal::Kind::SubStruct || r->sub_type != expect_type) {
            return invalid_val(expr.line, std::format("expected 'build.{}' struct literal", expect_type));
        }
        return r;
    };

    parse_apple_extension_spec = [&](const frontend::StructLitExpr& st_lit, int line) -> std::expected<AppleExtensionSpec, std::string> {
        if (auto vr = validate_struct_fields("AppleExtension", st_lit); !vr) return std::unexpected(vr.error());
        AppleExtensionSpec ext;
        for (const auto& fld : st_lit.fields) {
            if (!fld.value) continue;
            if (fld.name == "name") ext.name = eval_str(*fld.value);
            else if (fld.name == "bundle_id") ext.bundle_id = eval_str(*fld.value);
            else if (fld.name == "display_name") ext.display_name = eval_str(*fld.value);
            else if (fld.name == "extension_point") ext.extension_point = eval_str(*fld.value);
            else if (fld.name == "principal_class") ext.principal_class = eval_str(*fld.value);
            else if (fld.name == "entry_point") ext.entry_point = eval_str(*fld.value);
            else if (fld.name == "entry") ext.entry = eval_str(*fld.value);
            else if (fld.name == "sources") collect_str_or_arr(*fld.value, ext.sources);
            else if (fld.name == "includes") collect_str_or_arr(*fld.value, ext.includes);
            else if (fld.name == "defines") collect_defines_expr(*fld.value, ext.defines);
            else if (fld.name == "cflags") collect_str_or_arr(*fld.value, ext.cflags);
            else if (fld.name == "ldflags") collect_str_or_arr(*fld.value, ext.ldflags);
            else if (fld.name == "frameworks") collect_str_or_arr(*fld.value, ext.frameworks);
            else if (fld.name == "resources") { collect_str_or_arr(*fld.value, ext.resources, true); ext.has_explicit_resources = true; }
            else if (fld.name == "swift_bridging_header") ext.swift_bridging_header = eval_str(*fld.value);
            else if (fld.name == "sign") {
                auto sub = eval_substruct(*fld.value, "Sign");
                if (!sub) return std::unexpected(sub.error());
                ext.sign_identity = std::move(sub->sign.identity);
                ext.sign_identifier = std::move(sub->sign.identifier);
                if (sub->sign.has_required) { ext.sign_required = sub->sign.required; ext.has_sign_required = true; }
                ext.team_id = std::move(sub->sign.team_id);
                ext.entitlements = std::move(sub->sign.entitlements);
                ext.provisioning_profile = std::move(sub->sign.provisioning_profile);
            } else if (fld.name == "info_plist") {
                if (auto pr = apply_info_plist_map(*fld.value, "build.AppleExtension",
                        ext.info_plist_extras, ext.info_plist_bool_keys, ext.info_plist_list_entries); !pr) {
                    return std::unexpected(pr.error());
                }
            }
            if (!eval_err.empty()) return std::unexpected(eval_err);
            if (!def_err.empty()) return std::unexpected(def_err);
        }
        if (ext.name.empty()) {
            return invalid_val(line, "build.AppleExtension requires a non-empty 'name' field");
        }
        if (ext.name.contains('/') || ext.name.contains('\\') || ext.name == "." || ext.name == ".." || ext.name.contains("..")) {
            return invalid_val(line, std::format("invalid build.AppleExtension name '{}': must be a simple bundle name without path separators or '..'", ext.name));
        }
        if (ext.extension_point.empty()) {
            return invalid_val(line, std::format("build.AppleExtension '{}' requires a non-empty 'extension_point' field (e.g. \"com.apple.widgetkit-extension\")", ext.name));
        }
        return ext;
    };

    parse_apple_spec = [&](const frontend::StructLitExpr& st_lit, int) -> std::expected<AppleSpec, std::string> {
        if (auto vr = validate_struct_fields("Apple", st_lit); !vr) return std::unexpected(vr.error());
        AppleSpec as;
        for (const auto& fld : st_lit.fields) {
            if (!fld.value) continue;
            if (fld.name == "bundle_id") as.bundle_id = eval_str(*fld.value);
            else if (fld.name == "app_name") as.app_name = eval_str(*fld.value);
            else if (fld.name == "build_number") as.build_number = eval_str(*fld.value);
            else if (fld.name == "macos_min") as.macos_min = eval_str(*fld.value);
            else if (fld.name == "ios_min") as.ios_min = eval_str(*fld.value);
            else if (fld.name == "orientations") collect_str_or_arr(*fld.value, as.orientations, true);
            else if (fld.name == "url_schemes") collect_str_or_arr(*fld.value, as.url_schemes);
            else if (fld.name == "privacy_manifest") as.privacy_manifest = eval_str(*fld.value);
            else if (fld.name == "scene_delegate") as.scene_delegate = eval_str(*fld.value);
            else if (fld.name == "device_family") {
                std::vector<std::string> fam_items;
                collect_str_or_arr(*fld.value, fam_items, true);
                for (const auto& item : fam_items) {
                    if (item == "1" || item == "iphone" || item == "iPhone") as.device_family.push_back(1);
                    else if (item == "2" || item == "ipad" || item == "iPad") as.device_family.push_back(2);
                }
            } else if (fld.name == "info_plist") {
                if (auto pr = apply_info_plist_map(*fld.value, "build.Apple",
                        as.info_plist_extras, as.info_plist_bool_keys, as.info_plist_list_entries); !pr) {
                    return std::unexpected(pr.error());
                }
            } else if (fld.name == "extensions") {
                const auto* arr = std::get_if<frontend::ArrayLitExpr>(&fld.value->node);
                if (!arr) return invalid_val(fld.value->line, "build.Apple extensions field must be a list of build.AppleExtension literals");
                for (const auto& el : arr->elements) {
                    if (!el) continue;
                    auto sub = eval_substruct(*el, "AppleExtension");
                    if (!sub) return std::unexpected(sub.error());
                    as.extensions.push_back(std::move(sub->apple_extension));
                }
            }
            if (!eval_err.empty()) return std::unexpected(eval_err);
        }
        return as;
    };

    parse_web_spec = [&](const frontend::StructLitExpr& st_lit, int) -> std::expected<WebSpec, std::string> {
        if (auto vr = validate_struct_fields("Web", st_lit); !vr) return std::unexpected(vr.error());
        WebSpec ws;
        for (const auto& fld : st_lit.fields) {
            if (!fld.value) continue;
            if (fld.name == "profile") ws.profile = eval_str(*fld.value);
            if (!eval_err.empty()) return std::unexpected(eval_err);
        }
        return ws;
    };

    parse_step_spec = [&](const frontend::StructLitExpr& st_lit, int) -> std::expected<TaskStepSpec, std::string> {
        if (auto vr = validate_struct_fields("Step", st_lit); !vr) return std::unexpected(vr.error());
        TaskStepSpec st;
        for (const auto& fld : st_lit.fields) {
            if (!fld.value) continue;
            if (fld.name == "command") st.command = eval_str(*fld.value);
            else if (fld.name == "args") collect_str_or_arr(*fld.value, st.args);
            else if (fld.name == "work_dir") st.work_dir = eval_str(*fld.value);
            else if (fld.name == "env") collect_env_map(*fld.value, st.env, "build.Step");
            if (!eval_err.empty()) return std::unexpected(eval_err);
        }
        return st;
    };

    auto apply_shared_native_field = [&](const frontend::StructLitField& fld,
                                         std::string& backend,
                                         std::string& contracts,
                                         std::vector<std::string>& deps,
                                         std::vector<std::string>& pre_build,
                                         std::vector<std::string>& sources,
                                         std::vector<std::string>& includes,
                                         std::vector<std::string>& defines,
                                         std::vector<std::string>& cflags,
                                         std::vector<std::string>& ldflags,
                                         std::vector<std::string>& pkg_config,
                                         std::vector<std::string>& libraries,
                                         std::vector<std::string>& link_libs,
                                         std::vector<std::string>& frameworks,
                                         std::string& swift_bridging_header) -> bool {
        if (!fld.value) return false;
        if (fld.name == "backend") { backend = validate_backend(*fld.value); return true; }
        if (fld.name == "contracts") { contracts = validate_contracts(*fld.value); return true; }
        if (fld.name == "deps") { collect_ref_list(*fld.value, deps); return true; }
        if (fld.name == "pre_build") { collect_ref_list(*fld.value, pre_build); return true; }
        if (fld.name == "sources") { collect_str_or_arr(*fld.value, sources); return true; }
        if (fld.name == "includes") { collect_str_or_arr(*fld.value, includes); return true; }
        if (fld.name == "defines") { collect_defines_expr(*fld.value, defines); return true; }
        if (fld.name == "cflags") { collect_str_or_arr(*fld.value, cflags); return true; }
        if (fld.name == "ldflags") { collect_str_or_arr(*fld.value, ldflags); return true; }
        if (fld.name == "pkg_config") { collect_str_or_arr(*fld.value, pkg_config); return true; }
        if (fld.name == "libraries") { collect_str_or_arr(*fld.value, libraries); return true; }
        if (fld.name == "link_libs") { collect_link_libs_expr(*fld.value, link_libs); return true; }
        if (fld.name == "frameworks") { collect_str_or_arr(*fld.value, frameworks); return true; }
        if (fld.name == "swift_bridging_header") { swift_bridging_header = eval_str(*fld.value); return true; }
        return false;
    };

    ParsedBuildCf parsed;
    for (const auto& gv : ast->global_vars) {
        if (!gv.value) continue;

        if (const auto* st_lit = std::get_if<frontend::StructLitExpr>(&gv.value->node)) {
            std::string_view short_t = strip_build_type(st_lit->type_name);
            if (short_t.empty() && !st_lit->type_name.empty()) {
                if (auto rh = schema::retired_build_type_hint(st_lit->type_name); !rh.empty()) {
                    return retired_api(gv.line, std::format("'{}' has been retired; {}", st_lit->type_name, rh));
                }
                if (schema::find_build_struct(st_lit->type_name)) {
                    return retired_api(gv.line, std::format("qualify manifest struct as 'build.{}'", st_lit->type_name));
                }
            }
            if (!short_t.empty()) {
                if (auto rh = schema::retired_build_type_hint(short_t); !rh.empty()) {
                    return retired_api(gv.line, std::format("'build.{}' has been retired; {}", short_t, rh));
                }
                if (auto vr = validate_struct_fields(short_t, *st_lit); !vr) return std::unexpected(vr.error());

                if (short_t == "Package") {
                    for (const auto& fld : st_lit->fields) {
                        apply_shared_native_field(fld,
                            parsed.backend, parsed.contracts, parsed.deps, parsed.pre_build,
                            parsed.sources, parsed.includes, parsed.defines,
                            parsed.cflags, parsed.ldflags, parsed.pkg_config,
                            parsed.libraries, parsed.link_libs, parsed.frameworks,
                            parsed.swift_bridging_header);
                        if (!eval_err.empty()) return std::unexpected(eval_err);
                        if (!def_err.empty()) return std::unexpected(def_err);
                    }
                    continue;
                }

                if (short_t == "Workspace") {
                    for (const auto& fld : st_lit->fields) {
                        if (fld.value && fld.name == "members") {
                            collect_str_or_arr(*fld.value, parsed.workspace_members, true);
                        }
                        if (!eval_err.empty()) return std::unexpected(eval_err);
                    }
                    continue;
                }

                if (short_t == "Executable") {
                    ExecutableSpec exe;
                    exe.var_name = gv.name;
                    for (const auto& fld : st_lit->fields) {
                        if (!fld.value) continue;
                        if (apply_shared_native_field(fld,
                                exe.backend, exe.contracts, exe.deps, exe.pre_build,
                                exe.sources, exe.includes, exe.defines,
                                exe.cflags, exe.ldflags, exe.pkg_config,
                                exe.libraries, exe.link_libs, exe.frameworks,
                                exe.swift_bridging_header)) {
                            // handled
                        } else if (fld.name == "name") exe.name = eval_str(*fld.value);
                        else if (fld.name == "entry") exe.entry = eval_str(*fld.value);
                        else if (fld.name == "out_dir") exe.out_dir = eval_str(*fld.value);
                        else if (fld.name == "targets") collect_str_or_arr(*fld.value, exe.targets, true);
                        else if (fld.name == "subsystem") exe.subsystem = eval_str(*fld.value);
                        else if (fld.name == "icon") exe.icon = eval_str(*fld.value);
                        else if (fld.name == "version") exe.version = eval_str(*fld.value);
                        else if (fld.name == "resources") { collect_str_or_arr(*fld.value, exe.resources, true); exe.has_explicit_resources = true; }
                        else if (fld.name == "portable") exe.portable = eval_bool(*fld.value);
                        else if (fld.name == "static_link") exe.static_link = eval_bool(*fld.value);
                        else if (fld.name == "universal") exe.universal = eval_bool(*fld.value);
                        else if (fld.name == "post_build") collect_ref_list(*fld.value, exe.post_build);
                        else if (fld.name == "run") {
                            auto sub = eval_substruct(*fld.value, "Run");
                            if (!sub) return std::unexpected(sub.error());
                            exe.run_args = std::move(sub->run.args);
                            exe.run_env = std::move(sub->run.env);
                            exe.run_work_dir = std::move(sub->run.work_dir);
                        } else if (fld.name == "sign") {
                            auto sub = eval_substruct(*fld.value, "Sign");
                            if (!sub) return std::unexpected(sub.error());
                            exe.sign_identity = std::move(sub->sign.identity);
                            exe.sign_identifier = std::move(sub->sign.identifier);
                            if (sub->sign.has_required) { exe.sign_required = sub->sign.required; exe.has_sign_required = true; }
                            exe.team_id = std::move(sub->sign.team_id);
                            exe.entitlements = std::move(sub->sign.entitlements);
                            exe.provisioning_profile = std::move(sub->sign.provisioning_profile);
                        } else if (fld.name == "apple") {
                            auto sub = eval_substruct(*fld.value, "Apple");
                            if (!sub) return std::unexpected(sub.error());
                            exe.bundle_id = std::move(sub->apple.bundle_id);
                            exe.app_name = std::move(sub->apple.app_name);
                            exe.build_number = std::move(sub->apple.build_number);
                            exe.macos_min = std::move(sub->apple.macos_min);
                            exe.ios_min = std::move(sub->apple.ios_min);
                            exe.ios_device_family = std::move(sub->apple.device_family);
                            exe.ios_orientations = std::move(sub->apple.orientations);
                            exe.url_schemes = std::move(sub->apple.url_schemes);
                            exe.privacy_manifest = std::move(sub->apple.privacy_manifest);
                            exe.scene_delegate = std::move(sub->apple.scene_delegate);
                            exe.info_plist_extras = std::move(sub->apple.info_plist_extras);
                            exe.info_plist_bool_keys = std::move(sub->apple.info_plist_bool_keys);
                            exe.info_plist_list_entries = std::move(sub->apple.info_plist_list_entries);
                            exe.apple_extensions = std::move(sub->apple.extensions);
                        } else if (fld.name == "web") {
                            auto sub = eval_substruct(*fld.value, "Web");
                            if (!sub) return std::unexpected(sub.error());
                            if (!sub->web.profile.empty()) exe.web_profile = std::move(sub->web.profile);
                        }
                        if (!eval_err.empty()) return std::unexpected(eval_err);
                        if (!def_err.empty()) return std::unexpected(def_err);
                    }
                    if (exe.name.empty()) exe.name = gv.name;
                    if (exe.targets.empty()) exe.targets.push_back("native");
                    if (exe.app_name.empty()) exe.app_name = exe.name;
                    if (exe.bundle_id.empty()) exe.bundle_id = "com.cfire." + exe.name;
                    if (!gv.name.empty() && gv.name != "_") {
                        env[gv.name] = ManifestVal{ManifestVal::Kind::TargetRef, false, exe.name, {}, {}};
                    }
                    parsed.executables.push_back(std::move(exe));
                    continue;
                }

                if (short_t == "Test") {
                    TestSpec ts;
                    ts.var_name = gv.name;
                    for (const auto& fld : st_lit->fields) {
                        if (!fld.value) continue;
                        if (apply_shared_native_field(fld,
                                ts.backend, ts.contracts, ts.deps, ts.pre_build,
                                ts.sources, ts.includes, ts.defines,
                                ts.cflags, ts.ldflags, ts.pkg_config,
                                ts.libraries, ts.link_libs, ts.frameworks,
                                ts.swift_bridging_header)) {
                            // handled
                        } else if (fld.name == "name") ts.name = eval_str(*fld.value);
                        else if (fld.name == "entry") ts.entry = eval_str(*fld.value);
                        else if (fld.name == "args") collect_str_or_arr(*fld.value, ts.args, true);
                        else if (fld.name == "work_dir") ts.work_dir = eval_str(*fld.value);
                        else if (fld.name == "inputs") collect_str_or_arr(*fld.value, ts.inputs);
                        else if (fld.name == "filter") ts.filter = eval_str(*fld.value);
                        else if (fld.name == "fuzz_runs") ts.fuzz_runs = eval_u64(*fld.value, fld.name);
                        else if (fld.name == "seed") ts.seed = eval_u64(*fld.value, fld.name);
                        else if (fld.name == "bench_time") ts.bench_time_ms = eval_u64(*fld.value, fld.name);
                        else if (fld.name == "timeout") ts.timeout_sec = eval_u64(*fld.value, fld.name);
                        else if (fld.name == "mem_limit") ts.mem_limit_mb = eval_u64(*fld.value, fld.name);
                        else if (fld.name == "release") ts.release = eval_bool(*fld.value);
                        else if (fld.name == "sanitize") ts.sanitize = eval_bool(*fld.value);
                        else if (fld.name == "env") collect_env_map(*fld.value, ts.env, "build.Test");
                        else if (fld.name == "params") {
                            const auto* pst = std::get_if<frontend::StructLitExpr>(&fld.value->node);
                            if (!pst || !pst->type_name.empty()) {
                                return invalid_val(fld.value->line, "params field in build.Test must be an anonymous key-value map literal");
                            }
                            for (const auto& mf : pst->fields) {
                                if (!mf.value) continue;
                                std::vector<std::string> vals;
                                if (const auto* arr = std::get_if<frontend::ArrayLitExpr>(&mf.value->node)) {
                                    for (const auto& el : arr->elements) {
                                        if (!el) continue;
                                        auto ev = eval_expr(*el);
                                        if (!ev) return std::unexpected(ev.error());
                                        if (ev->kind == ManifestVal::Kind::Bool) vals.push_back(ev->b ? "true" : "false");
                                        else if (ev->kind == ManifestVal::Kind::Str) vals.push_back(std::move(ev->s));
                                        else return invalid_val(el->line, std::format("params['{}'] list elements in build.Test must be scalars", mf.name));
                                    }
                                } else {
                                    auto fv = eval_expr(*mf.value);
                                    if (!fv) return std::unexpected(fv.error());
                                    if (fv->kind == ManifestVal::Kind::Bool) vals.push_back(fv->b ? "true" : "false");
                                    else if (fv->kind == ManifestVal::Kind::Str) vals.push_back(std::move(fv->s));
                                    else if (fv->kind == ManifestVal::Kind::List) vals = std::move(fv->list);
                                    else return invalid_val(mf.value->line, std::format("params['{}'] in build.Test must be a scalar or list of scalars", mf.name));
                                }
                                ts.params.emplace_back(mf.name, std::move(vals));
                            }
                        }
                        if (!eval_err.empty()) return std::unexpected(eval_err);
                        if (!def_err.empty()) return std::unexpected(def_err);
                    }
                    if (ts.name.empty()) ts.name = gv.name;
                    if (ts.entry.empty()) ts.entry = ".";
                    if (!gv.name.empty() && gv.name != "_") {
                        env[gv.name] = ManifestVal{ManifestVal::Kind::TargetRef, false, ts.name, {}, {}};
                    }
                    parsed.tests.push_back(std::move(ts));
                    continue;
                }

                if (short_t == "Task") {
                    TaskSpec task;
                    task.var_name = gv.name;
                    for (const auto& fld : st_lit->fields) {
                        if (!fld.value) continue;
                        if (fld.name == "name") task.name = eval_str(*fld.value);
                        else if (fld.name == "description") task.description = eval_str(*fld.value);
                        else if (fld.name == "depends_on") collect_ref_list(*fld.value, task.depends_on);
                        else if (fld.name == "command") task.command = eval_str(*fld.value);
                        else if (fld.name == "args") collect_str_or_arr(*fld.value, task.args);
                        else if (fld.name == "work_dir") task.work_dir = eval_str(*fld.value);
                        else if (fld.name == "inputs") collect_str_or_arr(*fld.value, task.inputs);
                        else if (fld.name == "outputs") collect_str_or_arr(*fld.value, task.outputs);
                        else if (fld.name == "env") collect_env_map(*fld.value, task.env, "build.Task");
                        else if (fld.name == "steps") {
                            const auto* arr = std::get_if<frontend::ArrayLitExpr>(&fld.value->node);
                            if (!arr) return invalid_val(fld.value->line, "build.Task steps field must be a list of build.Step literals");
                            for (const auto& el : arr->elements) {
                                if (!el) continue;
                                if (const auto* sst = std::get_if<frontend::StructLitExpr>(&el->node); sst && sst->type_name.empty()) {
                                    return retired_api(el->line, "anonymous struct literals in build.Task steps have been retired; use `build.Step{ command: \"...\", ... }`");
                                }
                                auto sub = eval_substruct(*el, "Step");
                                if (!sub) return std::unexpected(sub.error());
                                task.steps.push_back(std::move(sub->step));
                            }
                        }
                        if (!eval_err.empty()) return std::unexpected(eval_err);
                    }
                    if (task.name.empty()) task.name = gv.name;
                    if (!gv.name.empty() && gv.name != "_") {
                        env[gv.name] = ManifestVal{ManifestVal::Kind::TargetRef, false, task.name, {}, {}};
                    }
                    parsed.tasks.push_back(std::move(task));
                    continue;
                }

                if (schema::is_dep_driver(short_t)) {
                    ExternalDepSpec spec;
                    spec.name = gv.name;
                    spec.driver = std::string(short_t);
                    spec.base_dir = bcf_dir;
                    if (short_t == "Git") { spec.fetch_kind = "git"; spec.is_remote = true; spec.driver = "CC"; }
                    else if (short_t == "Archive") { spec.fetch_kind = "archive"; spec.is_remote = true; spec.driver = "CC"; }
                    for (const auto& fld : st_lit->fields) {
                        if (!fld.value) continue;
                        if (fld.name == "dir") spec.source = eval_str(*fld.value);
                        else if (fld.name == "url") { spec.url = eval_str(*fld.value); spec.is_remote = true; }
                        else if (fld.name == "ref") spec.ref = eval_str(*fld.value);
                        else if (fld.name == "sha256") spec.sha256 = eval_str(*fld.value);
                        else if (fld.name == "policy") spec.policy = eval_str(*fld.value);
                        else if (fld.name == "driver") spec.driver = eval_str(*fld.value);
                        else if (fld.name == "target") spec.target = eval_str(*fld.value);
                        else if (fld.name == "sources") collect_str_or_arr(*fld.value, spec.sources);
                        else if (fld.name == "includes") collect_str_or_arr(*fld.value, spec.includes);
                        else if (fld.name == "cflags") collect_str_or_arr(*fld.value, spec.extra_cflags);
                        else if (fld.name == "swift_bridging_header") spec.swift_bridging_header = eval_str(*fld.value);
                        else if (fld.name == "static_link") spec.static_link = eval_bool(*fld.value);
                        else if (fld.name == "defines") {
                            std::vector<std::string> defs_list;
                            collect_defines_expr(*fld.value, defs_list);
                            for (const auto& d : defs_list) {
                                auto eq = d.find('=');
                                if (eq == std::string::npos) spec.defines[d] = "1";
                                else spec.defines[d.substr(0, eq)] = d.substr(eq + 1);
                            }
                        }
                        if (!eval_err.empty()) return std::unexpected(eval_err);
                        if (!def_err.empty()) return std::unexpected(def_err);
                    }
                    if (spec.is_remote && spec.source.empty()) spec.source = spec.url;
                    if (!spec.is_remote && spec.source.empty()) spec.source = ".";
                    if (spec.is_remote && spec.fetch_kind.empty()) {
                        if (spec.url.ends_with(".git") || spec.url.starts_with("git@")) spec.fetch_kind = "git";
                        else if (spec.url.ends_with(".zip") || spec.url.ends_with(".tar.gz") || spec.url.ends_with(".tgz") || spec.url.ends_with(".tar.xz")) spec.fetch_kind = "archive";
                    }
                    if (!gv.name.empty() && gv.name != "_") {
                        env[gv.name] = ManifestVal{ManifestVal::Kind::TargetRef, false, spec.name, {}, {}};
                    }
                    parsed.external_deps.push_back(std::move(spec));
                    continue;
                }
                // Fall through for reusable sub-structs (build.Run, build.Sign, build.Apple, build.Web, build.Step)
            }
        }

        // Constant value bindings & reusable sub-structs (`home := build.env("HOME")`, `is_ios := build.os() == "ios"`, etc.)
        auto val_res = eval_expr(*gv.value);
        if (!val_res) return std::unexpected(val_res.error());
        if (!gv.name.empty() && gv.name != "_") {
            env[gv.name] = std::move(*val_res);
        }
    }
    if (!eval_err.empty()) return std::unexpected(eval_err);
    if (!def_err.empty()) return std::unexpected(def_err);

    // Post-pass 1: resolve `build.cfire_bin()` and `build.out(target)` markers uniformly across ALL fields.
    std::unordered_map<std::string, std::string> target_outputs;
    for (const auto& exe : parsed.executables) {
        auto out_p = resolve_exe_output_path(bcf_dir, exe, target_triple).string();
        if (!exe.name.empty()) target_outputs[exe.name] = out_p;
        if (!exe.var_name.empty()) target_outputs[exe.var_name] = out_p;
    }
    const std::string self_bin = resolve_self_cfire_binary_for_manifest({}).string();
    std::string marker_err;
    auto resolve_markers = [&](std::string& s) {
        if (!marker_err.empty() || s.find('\x1f') == std::string::npos) return;
        s = replace_build_markers(s, self_bin, target_outputs);
        auto p = s.find(kBuildOutMarkerPrefix);
        if (p != std::string::npos) {
            auto ns = p + kBuildOutMarkerPrefix.size();
            auto e = s.find(kBuildOutMarkerSuffix, ns);
            if (e != std::string::npos) {
                std::string missing_tgt = s.substr(ns, e - ns);
                marker_err = std::format("{}:1: unknown executable target '{}' in build.out(...) (cfire/INVALID-BUILD-VALUE)",
                    build_cf_path.string(), missing_tgt);
            }
        }
    };
    auto resolve_markers_vec = [&](std::vector<std::string>& v) {
        for (auto& s : v) resolve_markers(s);
    };
    auto resolve_markers_env = [&](std::vector<std::pair<std::string, std::string>>& e) {
        for (auto& [_, v] : e) resolve_markers(v);
    };
    for (auto& exe : parsed.executables) {
        resolve_markers_vec(exe.run_args);
        resolve_markers_env(exe.run_env);
        resolve_markers(exe.run_work_dir);
    }
    for (auto& ts : parsed.tests) {
        resolve_markers_vec(ts.args);
        resolve_markers_env(ts.env);
        resolve_markers(ts.work_dir);
    }
    for (auto& t : parsed.tasks) {
        resolve_markers(t.command);
        resolve_markers_vec(t.args);
        resolve_markers(t.work_dir);
        resolve_markers_env(t.env);
        resolve_markers_vec(t.inputs);
        resolve_markers_vec(t.outputs);
        for (auto& st : t.steps) {
            resolve_markers(st.command);
            resolve_markers_vec(st.args);
            resolve_markers(st.work_dir);
            resolve_markers_env(st.env);
        }
    }
    if (!marker_err.empty()) return std::unexpected(marker_err);

    // Post-pass 2: validate explicit `deps`, `pre_build`, and `post_build` references exist.
    auto has_dep = [&](std::string_view ref) {
        for (const auto& d : parsed.external_deps) if (d.name == ref) return true;
        return false;
    };
    auto has_task = [&](std::string_view ref) {
        for (const auto& t : parsed.tasks) if (t.name == ref || t.var_name == ref) return true;
        return false;
    };
    for (const auto& r : parsed.deps) {
        if (!has_dep(r)) {
            return std::unexpected(std::format("{}:1: unknown dependency '{}' in build.Package.deps (cfire/INVALID-BUILD-VALUE)", build_cf_path.string(), r));
        }
    }
    for (const auto& r : parsed.pre_build) {
        if (!has_task(r)) {
            return std::unexpected(std::format("{}:1: unknown task '{}' in build.Package.pre_build (cfire/INVALID-BUILD-VALUE)", build_cf_path.string(), r));
        }
    }
    for (const auto& exe : parsed.executables) {
        for (const auto& r : exe.deps) {
            if (!has_dep(r)) {
                return std::unexpected(std::format("{}:1: unknown dependency '{}' in build.Executable '{}'.deps (cfire/INVALID-BUILD-VALUE)", build_cf_path.string(), r, exe.name));
            }
        }
        for (const auto& r : exe.pre_build) {
            if (!has_task(r)) {
                return std::unexpected(std::format("{}:1: unknown task '{}' in build.Executable '{}'.pre_build (cfire/INVALID-BUILD-VALUE)", build_cf_path.string(), r, exe.name));
            }
        }
        for (const auto& r : exe.post_build) {
            if (!has_task(r)) {
                return std::unexpected(std::format("{}:1: unknown task '{}' in build.Executable '{}'.post_build (cfire/INVALID-BUILD-VALUE)", build_cf_path.string(), r, exe.name));
            }
        }
    }
    for (const auto& ts : parsed.tests) {
        for (const auto& r : ts.deps) {
            if (!has_dep(r)) {
                return std::unexpected(std::format("{}:1: unknown dependency '{}' in build.Test '{}'.deps (cfire/INVALID-BUILD-VALUE)", build_cf_path.string(), r, ts.name));
            }
        }
        for (const auto& r : ts.pre_build) {
            if (!has_task(r)) {
                return std::unexpected(std::format("{}:1: unknown task '{}' in build.Test '{}'.pre_build (cfire/INVALID-BUILD-VALUE)", build_cf_path.string(), r, ts.name));
            }
        }
    }

    return parsed;
}

[[nodiscard]] CFIRE_INFRA_INLINE auto resolve_build_target(
    const std::filesystem::path& base_dir_or_build_cf,
    std::string_view target_name,
    bool prefer_wasm) -> std::optional<TargetResolution> {
    std::filesystem::path bcf = base_dir_or_build_cf;
    std::error_code ec;
    if (std::filesystem::is_directory(bcf, ec)) bcf = bcf / "build.cf";
    if (!std::filesystem::exists(bcf, ec)) return std::nullopt;
    auto parsed = parse_build_cf(bcf);
    if (!parsed || parsed->executables.empty()) return std::nullopt;

    const ExecutableSpec* chosen = nullptr;
    if (!target_name.empty() && target_name != "all" && target_name != ".") {
        for (const auto& exe : parsed->executables) {
            if (exe.var_name == target_name) { chosen = &exe; break; }
        }
        if (!chosen) {
            for (const auto& exe : parsed->executables) {
                if (exe.name == target_name || exe.app_name == target_name) { chosen = &exe; break; }
            }
        }
    } else {
        if (prefer_wasm) {
            for (const auto& exe : parsed->executables) {
                for (const auto& t : exe.targets) {
                    if (t == "wasm" || t == "web" || t.starts_with("wasm32")) { chosen = &exe; break; }
                }
                if (chosen) break;
            }
        }
        if (!chosen && !parsed->executables.empty()) chosen = &parsed->executables.front();
    }
    if (!chosen) return std::nullopt;

    TargetResolution res;
    res.found = true;
    res.exe = *chosen;
    res.build_cf_path = std::filesystem::canonical(bcf, ec);
    auto proj_root = res.build_cf_path.parent_path();
    res.entry_file = chosen->entry;
    if (res.entry_file.is_relative()) res.entry_file = proj_root / res.entry_file;
    res.base_out_dir = chosen->out_dir.empty() ? proj_root : (proj_root / chosen->out_dir);
    for (const auto& t : chosen->targets) {
        if (t == "wasm" || t == "web" || t.starts_with("wasm32")) res.has_wasm_target = true;
        if (t == "native" || (!t.starts_with("wasm") && t != "web")) res.has_native_target = true;
    }
    res.wasm_html = res.base_out_dir / (chosen->name + ".html");
    res.wasm_js = res.base_out_dir / (chosen->name + ".js");
    res.wasm_wasm = res.base_out_dir / (chosen->name + ".wasm");
    auto candidate = res.base_out_dir / chosen->name;
    res.native_bin = std::filesystem::is_directory(candidate, ec) ? (candidate / chosen->name) : candidate;
    if (chosen->subsystem == "gui" || chosen->subsystem == "auto") {
        res.macos_app_bundle = res.native_bin.parent_path() / (chosen->name + ".app");
    }
    return res;
}

[[nodiscard]] CFIRE_INFRA_INLINE auto resolve_test_targets(
    const std::filesystem::path& base_dir_or_build_cf,
    std::string_view target_name,
    std::string* out_err
) -> std::optional<TestTargetResolution> {
    std::filesystem::path bcf = base_dir_or_build_cf;
    std::error_code ec;
    if (std::filesystem::is_directory(bcf, ec)) bcf = bcf / "build.cf";
    if (!std::filesystem::exists(bcf, ec)) return std::nullopt;
    auto parsed = parse_build_cf(bcf);
    if (!parsed) {
        if (out_err) *out_err = parsed.error();
        return std::nullopt;
    }
    if (parsed->tests.empty()) return std::nullopt;
    TestTargetResolution res;
    auto canon = std::filesystem::canonical(bcf, ec);
    res.build_cf_path = (!ec && !canon.empty()) ? canon : std::filesystem::absolute(bcf, ec);
    res.manifest_dir = res.build_cf_path.parent_path();
    if (!target_name.empty() && target_name != "all" && target_name != ".") {
        for (const auto& ts : parsed->tests) {
            if (ts.var_name == target_name || ts.name == target_name) res.tests.push_back(ts);
        }
        if (res.tests.empty()) return std::nullopt;
    } else {
        res.tests = parsed->tests;
    }
    return res;
}

CFIRE_INFRA_INLINE void parse_cmake_manifest(
    const std::filesystem::path& cmake_lists,
    ExternalDepSpec& dep
) {
    auto txt = read_file_text(cmake_lists);
    if (!txt) return;
    std::string content = *txt;
    auto extract_cmd_args = [&](std::string_view cmd_name) -> std::vector<std::string> {
        std::vector<std::string> args;
        std::size_t pos = content.find(cmd_name);
        if (pos == std::string::npos) return args;
        auto lp = content.find('(', pos + cmd_name.size());
        auto rp = content.find(')', lp != std::string::npos ? lp : 0);
        if (lp == std::string::npos || rp == std::string::npos || rp <= lp) return args;
        std::string inner = content.substr(lp + 1, rp - lp - 1);
        std::istringstream iss(inner);
        std::string tok;
        while (iss >> tok) {
            if (!tok.empty() && tok.front() == '"' && tok.back() == '"' && tok.size() >= 2) {
                tok = tok.substr(1, tok.size() - 2);
            }
            args.push_back(std::move(tok));
        }
        return args;
    };
    if (dep.sources.empty()) {
        auto lib_args = extract_cmd_args("add_library");
        for (std::size_t i = 1; i < lib_args.size(); ++i) {
            const auto& a = lib_args[i];
            if (a == "STATIC" || a == "SHARED" || a == "OBJECT" || a == "INTERFACE") continue;
            dep.sources.push_back(a);
        }
    }
    if (dep.includes.empty()) {
        auto inc_args = extract_cmd_args("target_include_directories");
        for (std::size_t i = 1; i < inc_args.size(); ++i) {
            const auto& a = inc_args[i];
            if (a == "PUBLIC" || a == "PRIVATE" || a == "INTERFACE") continue;
            dep.includes.push_back(a);
        }
    }
    auto def_args = extract_cmd_args("target_compile_definitions");
    for (std::size_t i = 1; i < def_args.size(); ++i) {
        std::string a = def_args[i];
        if (a == "PUBLIC" || a == "PRIVATE" || a == "INTERFACE") continue;
        if (a.starts_with("-D")) a = a.substr(2);
        if (auto eq = a.find('='); eq != std::string::npos) {
            dep.defines.try_emplace(a.substr(0, eq), a.substr(eq + 1));
        } else {
            dep.defines.try_emplace(a, "1");
        }
    }
}

CFIRE_INFRA_INLINE void apply_manifest_pkg_fields(
    BuildPlan& plan,
    const std::filesystem::path& bcf_dir,
    const std::vector<std::string>& pkg_configs,
    const std::vector<std::string>& libraries,
    const std::vector<std::string>& frameworks,
    const std::vector<std::string>& includes,
    const std::vector<std::string>& defines,
    const std::vector<std::string>& cflags,
    const std::vector<std::string>& ldflags
) {
    auto add_unique = [](std::vector<std::string>& vec, const std::string& item) {
        if (item.empty()) return;
        for (const auto& existing : vec) {
            if (existing == item) return;
        }
        vec.push_back(item);
    };
    const bool is_wasm = (plan.target_triple == "wasm" || plan.target_triple == "web" ||
                          plan.target_triple.find("wasm") != std::string::npos);

    for (const auto& pc : pkg_configs) add_unique(plan.pkg_config_deps, pc);
    for (const auto& def : defines) add_unique(plan.defines, def);
    for (const auto& inc : includes) {
        if (inc.empty()) continue;
        std::filesystem::path ip(inc);
        if (ip.is_relative() && !bcf_dir.empty()) {
            std::error_code ec;
            auto abs_inc = std::filesystem::weakly_canonical(bcf_dir / ip, ec);
            ip = ec ? (bcf_dir / ip) : abs_inc;
        }
        std::string resolved = ip.string();
        add_unique(plan.extra_includes, resolved);
        add_unique(plan.cflags, "-I" + resolved);
    }
    for (const auto& cf : cflags) {
        for (auto& tok : split_ws(cf)) add_unique(plan.cflags, std::move(tok));
    }
    if (is_wasm) return;

    const bool is_apple_tgt = plan.target_triple.empty()
#if defined(__APPLE__)
        ? true
#else
        ? false
#endif
        : (plan.target_triple.find("apple") != std::string::npos ||
           plan.target_triple == "ios" || plan.target_triple == "ios-sim");
    if (is_apple_tgt) {
        for (const auto& fw : frameworks) {
            if (fw.empty()) continue;
            bool already = false;
            for (std::size_t i = 0; i + 1 < plan.ldflags.size(); ++i) {
                if (plan.ldflags[i] == "-framework" && plan.ldflags[i + 1] == fw) {
                    already = true;
                    break;
                }
            }
            if (!already) {
                plan.ldflags.push_back("-framework");
                plan.ldflags.push_back(fw);
            }
        }
    }
    for (const auto& lib : libraries) {
        if (lib.empty()) continue;
        add_unique(plan.ldflags, lib.starts_with("-l") ? lib : ("-l" + lib));
    }
    for (const auto& lf : ldflags) {
        for (auto& tok : split_ws(lf)) add_unique(plan.ldflags, std::move(tok));
    }
}

CFIRE_INFRA_INLINE auto resolve_plan_pkg_configs(
    BuildPlan& plan,
    const std::filesystem::path& runtime_dir,
    const std::string& pc_override,
    bool strict_missing
) -> std::expected<void, std::string> {
    auto add_unique = [](std::vector<std::string>& vec, const std::string& item) {
        if (item.empty()) return;
        for (const auto& existing : vec) {
            if (existing == item) return;
        }
        vec.push_back(item);
    };
    for (const auto& epc : plan.extra_pkg_configs) add_unique(plan.pkg_config_deps, epc);
    if (!pc_override.empty()) add_unique(plan.pkg_config_deps, pc_override);
    const bool is_wasm = (plan.target_triple == "wasm" || plan.target_triple == "web" ||
                          plan.target_triple.find("wasm") != std::string::npos);
    if (is_wasm) return {};
    bool is_win = (plan.target_triple.find("windows") != std::string::npos ||
                   plan.target_triple.find("win32") != std::string::npos ||
                   plan.target_triple.find("mingw") != std::string::npos);
#if defined(_WIN32)
    if (plan.target_triple.empty()) is_win = true;
#endif
    const bool prefer_static = plan.static_link || plan.portable || is_win;
    const auto install_root = runtime_dir.empty() ? std::filesystem::path{} : derive_install_root(runtime_dir);
    const std::vector<std::string> snapshot = plan.pkg_config_deps;
    for (const auto& pc : snapshot) {
        if (pc.empty()) continue;
        if (std::find(plan.queried_pkg_configs.begin(), plan.queried_pkg_configs.end(), pc) != plan.queried_pkg_configs.end()) {
            continue;
        }
        plan.queried_pkg_configs.push_back(pc);
        if (plan.is_ios) {
            if (pc == "sqlite3") add_unique(plan.ldflags, "-lsqlite3");
            else if (pc == "libzstd") add_unique(plan.ldflags, "-lcompression");
            continue;
        }
        if (auto qr = query_pkg_config(pc, plan.cflags, plan.ldflags, install_root, prefer_static, strict_missing); !qr) {
            return std::unexpected(qr.error());
        }
    }
    return {};
}

[[nodiscard]] CFIRE_INFRA_INLINE auto resolve_plan_defines(
    BuildPlan& plan
) -> std::expected<void, std::string> {
    auto apply_one = [&](std::string_view raw) -> std::expected<void, std::string> {
        auto norm = normalize_define_spec(raw);
        if (!norm) return std::unexpected(norm.error());
        auto eq = norm->find('=');
        std::string_view key = (eq == std::string::npos) ? std::string_view(*norm) : std::string_view(*norm).substr(0, eq);
        if (key.contains("IMPLEMENTATION")) plan.has_impl_define = true;
        std::string flag = "-D" + *norm;
        if (std::find(plan.cflags.begin(), plan.cflags.end(), flag) == plan.cflags.end()) {
            plan.cflags.push_back(std::move(flag));
        }
        return {};
    };
    for (const auto& def : plan.defines) {
        if (auto r = apply_one(def); !r) return r;
    }
    for (const auto& def : plan.extra_defines) {
        if (auto r = apply_one(def); !r) return r;
    }
    return {};
}

#endif // !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_INFRA_IMPL)

} // namespace cfire::build

#undef CFIRE_INFRA_INLINE
