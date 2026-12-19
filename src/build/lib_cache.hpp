#pragma once
// src/build/lib_cache.hpp — Per-Target Cached Runtime & Vendored Static Archives (`runtime-archive-v2`)

#include "../clang_bridge.hpp"
#include "cache_paths.hpp"
#include "deps.hpp"
#include "manifest.hpp"
#include "pch.hpp"
#include "toolchain_config.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_set>
#include <vector>

#ifndef CFIRE_INFRA_INLINE
#ifdef CFIRE_SPLIT_TUS
#define CFIRE_INFRA_INLINE
#else
#define CFIRE_INFRA_INLINE inline
#endif
#endif

namespace cfire::build {

struct VendoredArchiveSpec {
    std::string_view name;
    std::string_view subdir;
    std::string_view source_file;
    std::string_view header_file;
    std::string_view archive_file;
    bool is_cpp = false;
};

enum class RuntimeArchiveLang {
    C,
    Cxx,
    ObjCxx,
    Swift,
    Metal,
};

struct RuntimeArchiveUnit {
    std::string_view rel_path{};       // relative to runtime_dir, e.g. "src/rt_core.cpp"
    RuntimeArchiveLang lang = RuntimeArchiveLang::Cxx;
    std::string_view swift_module{};   // e.g. "CfireAppleHaptics" for Swift units
    std::string_view metal_symbol{};   // e.g. "cfire_surface_metallib" for Metal units
    bool apple_only = false;
    bool ios_only = false;
    bool macos_only = false;
    bool wasm_only = false;
};

struct RuntimeArchiveSpec {
    std::string_view id{};
    std::string_view archive_file{};
    std::string_view abi_header{};
    std::vector<RuntimeArchiveUnit> units{};
    std::vector<std::string_view> deps{};
    // Always compiled into this archive regardless of user .cf cflags
    std::vector<std::string_view> always_defines{};
    // Feature defines forwarded from plan.cflags when present (e.g. "-DSQLITE_HAS_CODEC=1")
    std::vector<std::string_view> forwarded_defines{};
    // Include subdirectories relative to runtime_dir
    std::vector<std::string_view> extra_include_subdirs{};
    bool apple_force_load = false;
    bool wasm_only = false;
    bool apple_only = false;
    // Forward -I include paths discovered via pkg-config / vendor into archive compile flags
    bool forward_include_cflags = false;
    // Defines added only when a Swift unit inside this archive is active on Apple
    std::vector<std::string_view> apple_swift_defines{};
};

[[nodiscard]] CFIRE_INFRA_INLINE auto compute_vendored_archive_path(
    const std::filesystem::path& runtime_dir,
    const BuildPlan& plan,
    const VendoredArchiveSpec& spec,
    std::string& out_compiler,
    std::string& out_ar,
    std::vector<std::string>& out_cflags,
    std::filesystem::path& out_src,
    std::filesystem::path& out_hdr
) -> std::expected<std::filesystem::path, std::string>;

[[nodiscard]] CFIRE_INFRA_INLINE auto ensure_vendored_sqlite3_archive(
    const std::filesystem::path& runtime_dir,
    const BuildPlan& plan
) -> std::expected<std::filesystem::path, std::string>;

[[nodiscard]] CFIRE_INFRA_INLINE auto ensure_vendored_simdjson_archive(
    const std::filesystem::path& runtime_dir,
    const BuildPlan& plan
) -> std::expected<std::filesystem::path, std::string>;

[[nodiscard]] CFIRE_INFRA_INLINE auto ensure_vendored_stb_archive(
    const std::filesystem::path& runtime_dir,
    const BuildPlan& plan
) -> std::expected<std::filesystem::path, std::string>;

[[nodiscard]] CFIRE_INFRA_INLINE auto ensure_apple_runtime_swift_obj(
    const std::filesystem::path& swift_file,
    std::string_view module_name,
    BuildPlan& plan,
    bool append_to_ldflags = true
) -> std::expected<std::filesystem::path, std::string>;

[[nodiscard]] CFIRE_INFRA_INLINE auto ensure_apple_runtime_metallib_obj(
    const std::filesystem::path& metal_file,
    std::string_view symbol_prefix,
    BuildPlan& plan,
    bool append_to_ldflags = true
) -> std::expected<std::filesystem::path, std::string>;

[[nodiscard]] CFIRE_INFRA_INLINE auto runtime_archive_specs() -> const std::vector<RuntimeArchiveSpec>&;

[[nodiscard]] CFIRE_INFRA_INLINE auto find_runtime_archive_spec(std::string_view id) -> const RuntimeArchiveSpec*;

// Returns archive IDs in reverse topological order (dependents first, dependencies last; rt_core last)
[[nodiscard]] CFIRE_INFRA_INLINE auto resolve_runtime_archive_order(
    const std::vector<std::string>& requested_ids,
    const BuildPlan& plan
) -> std::vector<std::string>;

[[nodiscard]] CFIRE_INFRA_INLINE auto ensure_runtime_archive(
    std::string_view id,
    const std::filesystem::path& runtime_dir,
    BuildPlan& plan
) -> std::expected<std::filesystem::path, std::string>;

namespace detail {

struct LibDirLockGuard {
    std::filesystem::path lock_dir;
    bool owned = false;

    explicit LibDirLockGuard(const std::filesystem::path& archive_path)
        : lock_dir(std::filesystem::path(archive_path.string() + ".lock")) {
        std::error_code ec;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(90);
        while (std::chrono::steady_clock::now() < deadline) {
            if (std::filesystem::create_directory(lock_dir, ec) && !ec) {
                owned = true;
                return;
            }
            if (std::filesystem::exists(lock_dir, ec)) {
                auto wt = std::filesystem::last_write_time(lock_dir, ec);
                if (!ec && std::filesystem::file_time_type::clock::now() - wt > std::chrono::seconds(180)) {
                    std::filesystem::remove_all(lock_dir, ec);
                    continue;
                }
            }
            if (std::filesystem::exists(archive_path, ec) && !ec &&
                std::filesystem::file_size(archive_path, ec) > 0 && !ec) {
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
    }

    ~LibDirLockGuard() {
        if (owned) {
            std::error_code ec;
            std::filesystem::remove_all(lock_dir, ec);
        }
    }
};

[[nodiscard]] inline bool ios_triple_has_version(std::string_view triple) noexcept {
    auto pos = triple.find("-apple-ios");
    if (pos == std::string_view::npos) return false;
    pos += std::string_view("-apple-ios").size();
    return pos < triple.size() && std::isdigit(static_cast<unsigned char>(triple[pos]));
}

[[nodiscard]] inline auto canonical_runtime_target_triple(const BuildPlan& plan) -> std::string {
    const bool is_wasm = is_wasm_triple(plan.target_triple);
    if (is_wasm) {
        return "wasm32-unknown-emscripten";
    }
    const bool is_apple = plan.is_ios || is_apple_triple(plan.target_triple);
    if (plan.is_ios) {
        std::string ios_min = resolve_effective_ios_min(plan.target_triple, plan.ios_min);
        std::string arch = plan.target_triple.starts_with("x86_64-") ? "x86_64" : "arm64";
        return plan.is_ios_sim
            ? (arch + "-apple-ios" + ios_min + "-simulator")
            : (arch + "-apple-ios" + ios_min);
    }
    if (!plan.target_triple.empty()) {
        return plan.target_triple;
    }
    if (is_apple) {
        std::string mac_min = !plan.macos_min.empty()
            ? plan.macos_min
            : resolve_effective_macos_min(plan.target_triple, plan.is_ios, is_wasm);
        if (mac_min.empty()) mac_min = std::string(kDefaultMacosMinVersion);
#if defined(__x86_64__) || defined(_M_X64)
        return "x86_64-apple-macos" + mac_min;
#else
        return "arm64-apple-macos" + mac_min;
#endif
    }
#if defined(_WIN32)
    return "host-windows";
#elif defined(__APPLE__)
    return "host-macos";
#elif defined(__linux__)
    return "host-linux";
#else
    return "host";
#endif
}

} // namespace detail

#if !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_INFRA_IMPL)

namespace detail {

[[nodiscard]] inline auto runtime_archive_unit_active(
    const RuntimeArchiveUnit& unit,
    const BuildPlan& plan,
    bool is_apple,
    bool is_wasm
) noexcept -> bool {
    if (unit.wasm_only && !is_wasm) return false;
    if (unit.apple_only && !is_apple) return false;
    if (unit.ios_only && !plan.is_ios) return false;
    if (unit.macos_only && (!is_apple || plan.is_ios || is_wasm)) return false;
    return true;
}

[[nodiscard]] inline auto compile_swift_runtime_object_impl(
    const std::filesystem::path& swift_file,
    std::string_view module_name,
    const BuildPlan& plan
) -> std::expected<std::filesystem::path, std::string> {
#if !defined(__APPLE__)
    (void)swift_file; (void)module_name; (void)plan;
    return std::unexpected("Apple Swift runtime compilation requires macOS with Xcode");
#else
    std::error_code ec;
    if (!std::filesystem::is_regular_file(swift_file, ec)) {
        return std::unexpected(std::format("Swift runtime helper not found: '{}'", swift_file.string()));
    }
    bool ok = false;
    std::string sha = sha256_file_hex(swift_file, &ok);
    if (!ok || sha.empty()) {
        sha = file_fingerprint_string(swift_file);
    }
    std::string sdk = apple_sdk_name_for_plan(plan);
    std::string sdk_path = resolve_swift_sdk_path(plan);
    std::string swift_triple = resolve_swift_target_triple(plan);
    if (sdk_path.empty()) {
        return std::unexpected(std::format("failed to locate Xcode SDK '{}' for Swift compilation", sdk));
    }

    const bool debug_dwarf = g_emit_dsym || g_debug_mode || g_profile_mode;
    const std::string san_key = plan.sanitized ? g_sanitizer_set : std::string{};
    std::string cache_key = sha256_hex(std::format(
        "rt-swift-v2|{}|{}|{}|{}|{}|{}",
        swift_file.filename().string(), sha, swift_triple, sdk_path,
        debug_dwarf ? 1 : 0, san_key)).substr(0, 16);
    auto cache_dir = user_libs_cache_dir() / "swift";
    std::filesystem::create_directories(cache_dir, ec);
    auto obj_path = cache_dir / std::format("{}_{}.o", swift_file.stem().string(), cache_key);

    if (!std::filesystem::is_regular_file(obj_path, ec) || std::filesystem::file_size(obj_path, ec) == 0) {
        LibDirLockGuard lock(obj_path);
        if (!std::filesystem::is_regular_file(obj_path, ec) || std::filesystem::file_size(obj_path, ec) == 0) {
            auto mod_cache = cache_dir / "module_cache";
            std::filesystem::create_directories(mod_cache, ec);
            auto tmp_obj = cache_dir / std::format("{}_{}.tmp.{}.o", swift_file.stem().string(), cache_key, current_pid());
            std::string opt_dbg = debug_dwarf ? "-O -g" : "-O";
            std::string cmd = std::format(
                "xcrun --sdk {} swiftc -parse-as-library -whole-module-optimization {} -emit-object "
                "-module-name {} -target {} -sdk {} -module-cache-path {} -Xcc -fmodules-cache-path={} {} -o {} 2>&1",
                sdk,
                opt_dbg,
                sanitize_swift_module_name(module_name),
                swift_triple,
                bridge::shell_quote(sdk_path),
                bridge::shell_quote(mod_cache.string()),
                bridge::shell_quote(mod_cache.string()),
                bridge::shell_quote(swift_file.string()),
                bridge::shell_quote(tmp_obj.string()));
            int rc = 0;
            std::string out = bridge::run_command_capture(cmd, rc);
            if (rc != 0 || !std::filesystem::is_regular_file(tmp_obj, ec)) {
                std::filesystem::remove(tmp_obj, ec);
                return std::unexpected(std::format("Swift compilation failed for '{}':\n{}", swift_file.string(), out));
            }
            std::filesystem::rename(tmp_obj, obj_path, ec);
            if (ec && !std::filesystem::is_regular_file(obj_path, ec)) {
                std::filesystem::copy_file(tmp_obj, obj_path, std::filesystem::copy_options::overwrite_existing, ec);
                std::filesystem::remove(tmp_obj, ec);
            }
        }
    }
    return obj_path;
#endif
}

[[nodiscard]] inline auto compile_metallib_runtime_object_impl(
    const std::filesystem::path& metal_file,
    std::string_view symbol_prefix,
    BuildPlan& plan
) -> std::expected<std::filesystem::path, std::string> {
#if !defined(__APPLE__)
    (void)metal_file; (void)symbol_prefix; (void)plan;
    return std::unexpected("Apple Metal runtime compilation requires macOS with Xcode");
#else
    std::error_code ec;
    if (!std::filesystem::is_regular_file(metal_file, ec)) {
        return std::unexpected(std::format("Metal shader source not found: '{}'", metal_file.string()));
    }
    bool ok = false;
    std::string sha = sha256_file_hex(metal_file, &ok);
    if (!ok || sha.empty()) {
        sha = file_fingerprint_string(metal_file);
    }
    std::string sdk = apple_sdk_name_for_plan(plan);
    std::string sdk_path = resolve_swift_sdk_path(plan);
    std::string swift_triple = resolve_swift_target_triple(plan);

    int probe_rc = 0;
    (void)bridge::run_command_capture(
        std::format("xcrun --sdk {} metal --version 2>/dev/null", sdk), probe_rc);
    const bool has_metal_cli = (probe_rc == 0);

    std::string cache_key = sha256_hex(std::format(
        "rt-metal-v2|{}|{}|{}|{}|{}",
        metal_file.filename().string(), sha, swift_triple, sdk_path, has_metal_cli ? 1 : 0)).substr(0, 16);
    auto cache_dir = user_libs_cache_dir() / "metal";
    std::filesystem::create_directories(cache_dir, ec);
    auto obj_path = cache_dir / std::format("{}_{}.o", metal_file.stem().string(), cache_key);
    auto cached_metallib = cache_dir / std::format("{}_{}.metallib", metal_file.stem().string(), cache_key);

    if (!std::filesystem::is_regular_file(obj_path, ec) || std::filesystem::file_size(obj_path, ec) == 0) {
        LibDirLockGuard lock(obj_path);
        if (!std::filesystem::is_regular_file(obj_path, ec) || std::filesystem::file_size(obj_path, ec) == 0) {
            std::vector<std::uint8_t> payload;
            std::int32_t is_binary = 0;

            if (has_metal_cli) {
                auto air_tmp = cache_dir / std::format("{}_{}.{}.air", metal_file.stem().string(), cache_key, current_pid());
                auto lib_tmp = cache_dir / std::format("{}_{}.{}.metallib", metal_file.stem().string(), cache_key, current_pid());
                std::string air_cmd = std::format(
                    "xcrun --sdk {} metal -O2 -c {} -o {} 2>&1",
                    sdk, bridge::shell_quote(metal_file.string()), bridge::shell_quote(air_tmp.string()));
                int air_rc = 0;
                (void)bridge::run_command_capture(air_cmd, air_rc);
                if (air_rc == 0 && std::filesystem::is_regular_file(air_tmp, ec)) {
                    std::string lib_cmd = std::format(
                        "xcrun --sdk {} metallib {} -o {} 2>&1",
                        sdk, bridge::shell_quote(air_tmp.string()), bridge::shell_quote(lib_tmp.string()));
                    int lib_rc = 0;
                    (void)bridge::run_command_capture(lib_cmd, lib_rc);
                    if (lib_rc == 0 && std::filesystem::is_regular_file(lib_tmp, ec)) {
                        std::ifstream ifs(lib_tmp, std::ios::binary | std::ios::ate);
                        if (ifs.is_open()) {
                            auto sz = ifs.tellg();
                            if (sz > 0) {
                                payload.resize(static_cast<std::size_t>(sz));
                                ifs.seekg(0);
                                if (ifs.read(reinterpret_cast<char*>(payload.data()), sz)) {
                                    is_binary = 1;
                                    std::filesystem::rename(lib_tmp, cached_metallib, ec);
                                    if (ec && !std::filesystem::is_regular_file(cached_metallib, ec)) {
                                        std::filesystem::copy_file(lib_tmp, cached_metallib,
                                            std::filesystem::copy_options::overwrite_existing, ec);
                                    }
                                } else {
                                    payload.clear();
                                }
                            }
                        }
                    }
                }
                std::filesystem::remove(air_tmp, ec);
                std::filesystem::remove(lib_tmp, ec);
            }

            if (payload.empty()) {
                std::ifstream ifs(metal_file, std::ios::binary | std::ios::ate);
                if (ifs.is_open()) {
                    auto sz = ifs.tellg();
                    if (sz > 0) {
                        payload.resize(static_cast<std::size_t>(sz));
                        ifs.seekg(0);
                        if (!ifs.read(reinterpret_cast<char*>(payload.data()), sz)) {
                            payload.clear();
                        }
                    }
                }
                if (payload.empty()) {
                    return std::unexpected(std::format("failed to read Metal shader '{}'", metal_file.string()));
                }
                payload.push_back(0);
                is_binary = 0;
            }

            auto c_tmp = cache_dir / std::format("{}_{}.{}.c", metal_file.stem().string(), cache_key, current_pid());
            auto o_tmp = cache_dir / std::format("{}_{}.{}.tmp.o", metal_file.stem().string(), cache_key, current_pid());
            std::string c_src;
            c_src.reserve(payload.size() * 5 + 256);
            std::string pfx = sanitize_swift_module_name(symbol_prefix);
            c_src += "#include <stdint.h>\n";
            c_src += std::format("const uint8_t {}_data[] = {{\n", pfx);
            for (std::size_t i = 0; i < payload.size(); ++i) {
                if ((i % 16) == 0) c_src += "  ";
                c_src += std::format("0x{:02X}", payload[i]);
                if (i + 1 < payload.size()) c_src += ",";
                if ((i % 16) == 15 || i + 1 == payload.size()) c_src += "\n";
            }
            c_src += "};\n";
            c_src += std::format("const unsigned long {}_size = {}UL;\n", pfx, payload.size());
            c_src += std::format("const int32_t {}_is_binary = {};\n", pfx, is_binary);
            c_src += std::format("const void* {}_ptr(void) {{ return {}_data; }}\n", pfx, pfx);
            c_src += std::format("unsigned long {}_len(void) {{ return {}_size; }}\n", pfx, pfx);
            c_src += std::format("int32_t {}_binary(void) {{ return {}_is_binary; }}\n", pfx, pfx);

            {
                std::ofstream ofs(c_tmp, std::ios::binary | std::ios::trunc);
                if (!ofs.is_open() || !ofs.write(c_src.data(), static_cast<std::streamsize>(c_src.size()))) {
                    return std::unexpected(std::format("failed to write Metal embed stub '{}'", c_tmp.string()));
                }
            }

            std::string cc_cmd = std::format(
                "xcrun --sdk {} clang -O2 -c -target {} {} -o {} 2>&1",
                sdk, swift_triple, bridge::shell_quote(c_tmp.string()), bridge::shell_quote(o_tmp.string()));
            int cc_rc = 0;
            std::string cc_out = bridge::run_command_capture(cc_cmd, cc_rc);
            std::filesystem::remove(c_tmp, ec);
            if (cc_rc != 0 || !std::filesystem::is_regular_file(o_tmp, ec)) {
                std::filesystem::remove(o_tmp, ec);
                return std::unexpected(std::format("failed to compile Metal embed object for '{}':\n{}", metal_file.string(), cc_out));
            }
            std::filesystem::rename(o_tmp, obj_path, ec);
            if (ec && !std::filesystem::is_regular_file(obj_path, ec)) {
                std::filesystem::copy_file(o_tmp, obj_path, std::filesystem::copy_options::overwrite_existing, ec);
                std::filesystem::remove(o_tmp, ec);
            }
        }
    }

    if (plan.compiled_metallib.empty() && std::filesystem::is_regular_file(cached_metallib, ec)) {
        plan.compiled_metallib = cached_metallib.string();
    }
    return obj_path;
#endif
}

[[nodiscard]] inline auto ensure_vendored_amalgamation_archive(
    const std::filesystem::path& runtime_dir,
    const BuildPlan& plan,
    const VendoredArchiveSpec& spec
) -> std::expected<std::filesystem::path, std::string> {
    std::string compiler;
    std::string ar_cmd;
    std::vector<std::string> cflags;
    std::filesystem::path src_path;
    std::filesystem::path hdr_path;
    auto ar_res = compute_vendored_archive_path(
        runtime_dir, plan, spec, compiler, ar_cmd, cflags, src_path, hdr_path);
    if (!ar_res) return std::unexpected(ar_res.error());
    std::filesystem::path archive_path = *ar_res;

    std::error_code ec;
    if (std::filesystem::is_regular_file(archive_path, ec) && !ec &&
        std::filesystem::file_size(archive_path, ec) > 0 && !ec) {
        return archive_path;
    }

    auto cache_root = user_libs_cache_dir();
    std::filesystem::permissions(
        cache_root, std::filesystem::perms::owner_all, std::filesystem::perm_options::replace, ec);
    ec.clear();
    std::filesystem::create_directories(archive_path.parent_path(), ec);
    if (ec) {
        return std::unexpected(std::format(
            "failed to create library cache directory '{}': {}", archive_path.parent_path().string(), ec.message()));
    }
    std::filesystem::permissions(
        archive_path.parent_path(), std::filesystem::perms::owner_all, std::filesystem::perm_options::replace, ec);
    ec.clear();

    LibDirLockGuard lock(archive_path);
    if (std::filesystem::is_regular_file(archive_path, ec) && !ec &&
        std::filesystem::file_size(archive_path, ec) > 0 && !ec) {
        return archive_path;
    }

    static std::atomic<uint64_t> lib_tmp_seq{0};
    uint64_t tmp_id = lib_tmp_seq.fetch_add(1, std::memory_order_relaxed);
    std::filesystem::path tmp_obj(std::format("{}.tmp.{}.{}.o", archive_path.string(), current_pid(), tmp_id));
    std::filesystem::path tmp_ar(std::format("{}.tmp.{}.{}.a", archive_path.string(), current_pid(), tmp_id));

    std::string cc_cmd = compiler;
    for (const auto& fl : cflags) {
        cc_cmd += " ";
        cc_cmd += fl;
    }
    cc_cmd += std::format(" -I\"{}\" -c \"{}\" -o \"{}\"",
        src_path.parent_path().string(), src_path.string(), tmp_obj.string());

    int cc_rc = 0;
    std::string cc_out = bridge::run_command_capture(cc_cmd, cc_rc);
    if (cc_rc != 0) {
        std::filesystem::remove(tmp_obj, ec);
        return std::unexpected(std::format(
            "failed to compile vendored '{}' amalgamation:\n{}\nCommand: {}",
            spec.name, cc_out, cc_cmd));
    }

    std::string ar_full_cmd = std::format("{} rcs \"{}\" \"{}\"", ar_cmd, tmp_ar.string(), tmp_obj.string());
    int ar_rc = 0;
    std::string ar_out = bridge::run_command_capture(ar_full_cmd, ar_rc);
    std::filesystem::remove(tmp_obj, ec);
    if (ar_rc != 0) {
        std::filesystem::remove(tmp_ar, ec);
        return std::unexpected(std::format(
            "failed to archive vendored '{}' static library:\n{}\nCommand: {}",
            spec.name, ar_out, ar_full_cmd));
    }

    std::filesystem::permissions(
        tmp_ar,
        std::filesystem::perms::owner_read | std::filesystem::perms::owner_write |
        std::filesystem::perms::group_read | std::filesystem::perms::others_read,
        std::filesystem::perm_options::replace,
        ec);
    ec.clear();

    std::filesystem::rename(tmp_ar, archive_path, ec);
    if (ec) {
        if (std::filesystem::is_regular_file(archive_path, ec) &&
            std::filesystem::file_size(archive_path, ec) > 0) {
            std::filesystem::remove(tmp_ar, ec);
            return archive_path;
        }
        std::filesystem::remove(tmp_ar, ec);
        return std::unexpected(std::format(
            "failed to commit vendored '{}' archive '{}': {}",
            spec.name, archive_path.string(), ec.message()));
    }
    return archive_path;
}

} // namespace detail

[[nodiscard]] CFIRE_INFRA_INLINE auto ensure_apple_runtime_swift_obj(
    const std::filesystem::path& swift_file,
    std::string_view module_name,
    BuildPlan& plan,
    bool append_to_ldflags
) -> std::expected<std::filesystem::path, std::string> {
    auto obj_res = detail::compile_swift_runtime_object_impl(swift_file, module_name, plan);
    if (!obj_res) return std::unexpected(obj_res.error());
    append_swift_runtime_ldflags(plan);
    if (append_to_ldflags) {
        std::string obj_str = obj_res->string();
        if (std::find(plan.ldflags.begin(), plan.ldflags.end(), obj_str) == plan.ldflags.end()) {
            plan.ldflags.push_back(std::move(obj_str));
        }
    }
    return obj_res;
}

[[nodiscard]] CFIRE_INFRA_INLINE auto ensure_apple_runtime_metallib_obj(
    const std::filesystem::path& metal_file,
    std::string_view symbol_prefix,
    BuildPlan& plan,
    bool append_to_ldflags
) -> std::expected<std::filesystem::path, std::string> {
    auto obj_res = detail::compile_metallib_runtime_object_impl(metal_file, symbol_prefix, plan);
    if (!obj_res) return std::unexpected(obj_res.error());
    if (append_to_ldflags) {
        std::string obj_str = obj_res->string();
        if (std::find(plan.ldflags.begin(), plan.ldflags.end(), obj_str) == plan.ldflags.end()) {
            plan.ldflags.push_back(std::move(obj_str));
        }
    }
    return obj_res;
}

[[nodiscard]] CFIRE_INFRA_INLINE auto compute_vendored_archive_path(
    const std::filesystem::path& runtime_dir,
    const BuildPlan& plan,
    const VendoredArchiveSpec& spec,
    std::string& out_compiler,
    std::string& out_ar,
    std::vector<std::string>& out_cflags,
    std::filesystem::path& out_src,
    std::filesystem::path& out_hdr
) -> std::expected<std::filesystem::path, std::string> {
    auto vendor_dir = runtime_dir / "vendor" / std::string(spec.subdir);
    out_src = vendor_dir / std::string(spec.source_file);
    out_hdr = vendor_dir / std::string(spec.header_file);

    std::error_code ec;
    if (!std::filesystem::is_regular_file(out_src, ec) || !std::filesystem::is_regular_file(out_hdr, ec)) {
        return std::unexpected(std::format(
            "vendored '{}' amalgamation files not found under '{}'", spec.name, vendor_dir.string()));
    }

    bool src_ok = false;
    bool hdr_ok = false;
    std::string src_sha = sha256_file_hex(out_src, &src_ok);
    std::string hdr_sha = sha256_file_hex(out_hdr, &hdr_ok);
    if (!src_ok || !hdr_ok) {
        return std::unexpected(std::format(
            "failed to hash vendored '{}' amalgamation under '{}'", spec.name, vendor_dir.string()));
    }

    const bool is_wasm = is_wasm_triple(plan.target_triple);
    const bool is_win = is_windows_triple(plan.target_triple);
    const bool is_apple = plan.is_ios || is_apple_triple(plan.target_triple);

    if (is_wasm) {
        if (spec.is_cpp) {
            out_compiler = plan.emscripten_compiler.empty()
                ? resolve_emscripten_compiler_cfg()
                : plan.emscripten_compiler;
        } else {
            out_compiler = resolve_emscripten_c_compiler_cfg();
            if (out_compiler.empty()) {
                std::string emxx = plan.emscripten_compiler.empty()
                    ? resolve_emscripten_compiler_cfg()
                    : plan.emscripten_compiler;
                if (!emxx.empty()) out_compiler = emxx + " -x c";
            }
        }
        if (out_compiler.empty()) {
            return std::unexpected(
                "WebAssembly target requires Emscripten (emcc/em++); set EMSDK or CFIRE_EMXX");
        }
        out_ar = resolve_archiver("wasm32-unknown-emscripten");
    } else {
        out_compiler = spec.is_cpp
            ? resolve_cxx_compiler(plan.target_triple)
            : resolve_c_compiler(plan.target_triple);
        out_ar = resolve_archiver(plan.target_triple);
    }

    out_cflags.clear();
    const std::string effective_ios_min = resolve_effective_ios_min(plan.target_triple, plan.ios_min);
    if (is_wasm) {
        if (spec.is_cpp) {
            out_cflags = {"-std=c++2b", "-O2", "-DNDEBUG", "-DSIMDJSON_DEVELOPMENT_CHECKS=0", "-sWASM=1", "-msimd128"};
        } else {
            out_cflags = {"-std=c17", "-O2", "-DNDEBUG", "-sWASM=1",
                          "-DSQLITE_OMIT_LOAD_EXTENSION=1", "-DSQLITE_THREADSAFE=0"};
        }
    } else {
        if (spec.is_cpp) {
            out_cflags = {"-std=c++2b", "-O2", "-DNDEBUG", "-DSIMDJSON_DEVELOPMENT_CHECKS=0"};
            if (!is_win) out_cflags.push_back("-fPIC");
            if (!is_win && !is_apple) out_cflags.push_back("-pthread");
        } else {
            out_cflags = {"-std=c17", "-O2", "-DNDEBUG",
                          "-DSQLITE_DQS=0", "-DSQLITE_ENABLE_FTS5=1",
                          "-DSQLITE_ENABLE_JSON1=1", "-DSQLITE_ENABLE_RTREE=1",
                          "-DSQLITE_ENABLE_MATH_FUNCTIONS=1"};
            if (is_win) {
                out_cflags.push_back("-DSQLITE_OS_WIN=1");
                out_cflags.push_back("-DSQLITE_THREADSAFE=1");
            } else {
                out_cflags.push_back("-fPIC");
                out_cflags.push_back("-DSQLITE_THREADSAFE=1");
            }
        }
        if (!plan.target_triple.empty() && !compiler_is_gcc_driver(out_compiler)) {
            out_cflags.push_back("--target=" + plan.target_triple);
        }
        if (!plan.sysroot.empty()) {
            if (is_apple) {
                out_cflags.push_back("-isysroot");
                out_cflags.push_back("\"" + plan.sysroot + "\"");
            } else {
                out_cflags.push_back("--sysroot=\"" + plan.sysroot + "\"");
            }
        }
        if (plan.is_ios && !detail::ios_triple_has_version(plan.target_triple)) {
            out_cflags.push_back(plan.is_ios_sim
                ? ("-mios-simulator-version-min=" + effective_ios_min)
                : ("-miphoneos-version-min=" + effective_ios_min));
        }
        std::string macos_min = plan.macos_min.empty()
            ? resolve_effective_macos_min(plan.target_triple, plan.is_ios, is_wasm)
            : plan.macos_min;
        if (!macos_min.empty() && is_macos_target(plan.target_triple, plan.is_ios, is_wasm)) {
            out_cflags.push_back("-mmacosx-version-min=" + macos_min);
        }
    }

    detail::Sha256State st;
    auto feed = [&](std::string_view tag, std::string_view val) {
        st.update(reinterpret_cast<const uint8_t*>(tag.data()), tag.size());
        const char sep1 = ':';
        const char sep2 = '\0';
        st.update(reinterpret_cast<const uint8_t*>(&sep1), 1);
        st.update(reinterpret_cast<const uint8_t*>(val.data()), val.size());
        st.update(reinterpret_cast<const uint8_t*>(&sep2), 1);
    };
    feed("schema", "vendor-archive-v1");
    feed("lib", spec.name);
    feed("src_sha", src_sha);
    feed("hdr_sha", hdr_sha);
    feed("compiler", compiler_binary_fingerprint(out_compiler));
    feed("ar", compiler_binary_fingerprint(out_ar));
    feed("target", plan.target_triple);
    feed("sysroot", plan.sysroot);
    feed("macos_min", plan.macos_min);
    feed("ios_min", plan.is_ios ? effective_ios_min : std::string_view{});
    for (const auto& f : out_cflags) {
        feed("cf", f);
    }

    std::string key = st.final_hex();
    return user_libs_cache_dir() / key / std::string(spec.archive_file);
}

[[nodiscard]] CFIRE_INFRA_INLINE auto ensure_vendored_sqlite3_archive(
    const std::filesystem::path& runtime_dir,
    const BuildPlan& plan
) -> std::expected<std::filesystem::path, std::string> {
    static constexpr VendoredArchiveSpec kSqliteSpec{
        "sqlite3", "sqlite3", "sqlite3.c", "sqlite3.h", "libcfire_sqlite3.a", false
    };
    return detail::ensure_vendored_amalgamation_archive(runtime_dir, plan, kSqliteSpec);
}

[[nodiscard]] CFIRE_INFRA_INLINE auto ensure_vendored_simdjson_archive(
    const std::filesystem::path& runtime_dir,
    const BuildPlan& plan
) -> std::expected<std::filesystem::path, std::string> {
    static constexpr VendoredArchiveSpec kSimdjsonSpec{
        "simdjson", "simdjson", "simdjson.cpp", "simdjson.h", "libcfire_simdjson.a", true
    };
    return detail::ensure_vendored_amalgamation_archive(runtime_dir, plan, kSimdjsonSpec);
}

[[nodiscard]] CFIRE_INFRA_INLINE auto ensure_vendored_stb_archive(
    const std::filesystem::path& runtime_dir,
    const BuildPlan& plan
) -> std::expected<std::filesystem::path, std::string> {
    static constexpr VendoredArchiveSpec kStbSpec{
        "stb", "stb", "stb_cfire.cpp", "stb_cfire.h", "libcfire_stb.a", true
    };
    return detail::ensure_vendored_amalgamation_archive(runtime_dir, plan, kStbSpec);
}

[[nodiscard]] CFIRE_INFRA_INLINE auto runtime_archive_specs() -> const std::vector<RuntimeArchiveSpec>& {
    static const std::vector<RuntimeArchiveSpec> kSpecs = {
        RuntimeArchiveSpec{
            .id = "rt_core",
            .archive_file = "libcfire_rt_core.a",
            .abi_header = "cfire_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/rt_core.cpp", .lang = RuntimeArchiveLang::Cxx},
                RuntimeArchiveUnit{.rel_path = "src/c11_rt_abi.c", .lang = RuntimeArchiveLang::C},
            },
            .deps = {},
        },
        RuntimeArchiveSpec{
            .id = "web_emscripten",
            .archive_file = "libcfire_web_emscripten.a",
            .abi_header = "cfire_web_host.h",
            .units = {
                RuntimeArchiveUnit{
                    .rel_path = "src/web_emscripten.cpp",
                    .lang = RuntimeArchiveLang::Cxx,
                    .wasm_only = true,
                },
            },
            .deps = {"rt_core"},
            .wasm_only = true,
        },
        RuntimeArchiveSpec{
            .id = "haptics",
            .archive_file = "libcfire_haptics.a",
            .abi_header = "abi/cfire_haptics_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/haptics.cpp", .lang = RuntimeArchiveLang::Cxx},
                RuntimeArchiveUnit{
                    .rel_path = "apple/cfire_apple_haptics.swift",
                    .lang = RuntimeArchiveLang::Swift,
                    .swift_module = "CfireAppleHaptics",
                    .apple_only = true,
                },
            },
            .deps = {"rt_core"},
            .apple_force_load = true,
            .apple_swift_defines = {"-DCFIRE_APPLE_HAPTICS_SWIFT=1"},
        },
        RuntimeArchiveSpec{
            .id = "compress",
            .archive_file = "libcfire_compress.a",
            .abi_header = "abi/cfire_compress_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/compress.cpp", .lang = RuntimeArchiveLang::Cxx},
            },
            .deps = {"rt_core"},
            .always_defines = {"-DCFIRE_USE_ZSTD=1"},
            .forward_include_cflags = true,
        },
        RuntimeArchiveSpec{
            .id = "crypto",
            .archive_file = "libcfire_crypto.a",
            .abi_header = "abi/cfire_crypto_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/crypto.cpp", .lang = RuntimeArchiveLang::Cxx},
            },
            .deps = {"rt_core"},
        },
        RuntimeArchiveSpec{
            .id = "sodium",
            .archive_file = "libcfire_sodium.a",
            .abi_header = "abi/cfire_sodium_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/sodium.cpp", .lang = RuntimeArchiveLang::Cxx},
            },
            .deps = {"rt_core", "crypto", "fs"},
            .always_defines = {"-DCFIRE_USE_SODIUM=1"},
            .forwarded_defines = {"-DCFIRE_HAS_LIBSODIUM=1", "-DSODIUM_STATIC=1"},
            .forward_include_cflags = true,
        },
        RuntimeArchiveSpec{
            .id = "fs",
            .archive_file = "libcfire_fs.a",
            .abi_header = "abi/cfire_fs_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/fs.cpp", .lang = RuntimeArchiveLang::Cxx},
            },
            .deps = {"rt_core"},
        },
        RuntimeArchiveSpec{
            .id = "platform",
            .archive_file = "libcfire_platform.a",
            .abi_header = "abi/cfire_platform_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/platform.cpp", .lang = RuntimeArchiveLang::Cxx},
                RuntimeArchiveUnit{
                    .rel_path = "apple/cfire_apple_platform.swift",
                    .lang = RuntimeArchiveLang::Swift,
                    .swift_module = "CfireApplePlatform",
                    .apple_only = true,
                },
            },
            .deps = {"rt_core", "fs", "web_emscripten"},
            .apple_force_load = true,
            .apple_swift_defines = {"-DCFIRE_APPLE_PLATFORM_SWIFT=1"},
        },
        RuntimeArchiveSpec{
            .id = "time",
            .archive_file = "libcfire_time.a",
            .abi_header = "abi/cfire_time_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/time.cpp", .lang = RuntimeArchiveLang::Cxx},
            },
            .deps = {"rt_core", "sync"},
        },
        RuntimeArchiveSpec{
            .id = "regex",
            .archive_file = "libcfire_regex.a",
            .abi_header = "abi/cfire_regex_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/regex.cpp", .lang = RuntimeArchiveLang::Cxx},
            },
            .deps = {"rt_core"},
        },
        RuntimeArchiveSpec{
            .id = "sync",
            .archive_file = "libcfire_sync.a",
            .abi_header = "abi/cfire_sync_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/sync.cpp", .lang = RuntimeArchiveLang::Cxx},
            },
            .deps = {"rt_core"},
        },
        RuntimeArchiveSpec{
            .id = "async",
            .archive_file = "libcfire_async.a",
            .abi_header = "abi/cfire_async_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/async.cpp", .lang = RuntimeArchiveLang::Cxx},
            },
            .deps = {"rt_core", "sync"},
        },
        RuntimeArchiveSpec{
            .id = "os",
            .archive_file = "libcfire_os.a",
            .abi_header = "abi/cfire_os_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/os.cpp", .lang = RuntimeArchiveLang::Cxx},
            },
            .deps = {"rt_core", "fs"},
        },
        RuntimeArchiveSpec{
            .id = "keychain",
            .archive_file = "libcfire_keychain.a",
            .abi_header = "abi/cfire_keychain_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/keychain.cpp", .lang = RuntimeArchiveLang::Cxx},
            },
            .deps = {"rt_core"},
        },
        RuntimeArchiveSpec{
            .id = "sqlite",
            .archive_file = "libcfire_sqlite.a",
            .abi_header = "abi/cfire_sqlite_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/sqlite.cpp", .lang = RuntimeArchiveLang::Cxx},
            },
            .deps = {"rt_core", "fs"},
            .always_defines = {"-DCFIRE_USE_SQLITE=1"},
            .forwarded_defines = {"-DSQLITE_HAS_CODEC=1"},
            .forward_include_cflags = true,
        },
        RuntimeArchiveSpec{
            .id = "json",
            .archive_file = "libcfire_json.a",
            .abi_header = "abi/cfire_json_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/json.cpp", .lang = RuntimeArchiveLang::Cxx},
            },
            .deps = {"rt_core"},
            .always_defines = {"-DCFIRE_USE_SIMDJSON=1", "-DSIMDJSON_DEVELOPMENT_CHECKS=0"},
            .extra_include_subdirs = {"vendor/simdjson"},
            .forward_include_cflags = true,
        },
        RuntimeArchiveSpec{
            .id = "collections",
            .archive_file = "libcfire_collections.a",
            .abi_header = "abi/cfire_collections_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/collections.cpp", .lang = RuntimeArchiveLang::Cxx},
            },
            .deps = {"rt_core"},
        },
        RuntimeArchiveSpec{
            .id = "ssh",
            .archive_file = "libcfire_ssh.a",
            .abi_header = "abi/cfire_ssh_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/ssh.cpp", .lang = RuntimeArchiveLang::Cxx},
            },
            .deps = {"rt_core", "fs", "crypto"},
            .forwarded_defines = {"-DCFIRE_HAS_LIBSSH=1", "-DLIBSSH_STATIC=1", "-DCFIRE_USE_SSH=1"},
            .forward_include_cflags = true,
        },
        RuntimeArchiveSpec{
            .id = "audio",
            .archive_file = "libcfire_audio.a",
            .abi_header = "abi/cfire_audio_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/audio.cpp", .lang = RuntimeArchiveLang::Cxx},
                RuntimeArchiveUnit{
                    .rel_path = "apple/cfire_ios_audio.swift",
                    .lang = RuntimeArchiveLang::Swift,
                    .swift_module = "CfireIosAudio",
                    .ios_only = true,
                },
            },
            .deps = {"rt_core", "fs", "web_emscripten"},
            .apple_force_load = true,
            .apple_swift_defines = {"-DCFIRE_IOS_AUDIO_SWIFT=1"},
        },
        RuntimeArchiveSpec{
            .id = "net_url",
            .archive_file = "libcfire_net_url.a",
            .abi_header = "abi/cfire_net_url_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/net_url.cpp", .lang = RuntimeArchiveLang::Cxx},
            },
            .deps = {"rt_core"},
        },
        RuntimeArchiveSpec{
            .id = "net_tcp",
            .archive_file = "libcfire_net_tcp.a",
            .abi_header = "abi/cfire_net_tcp_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/net_tcp.cpp", .lang = RuntimeArchiveLang::Cxx},
            },
            .deps = {"rt_core"},
        },
        RuntimeArchiveSpec{
            .id = "net_tls",
            .archive_file = "libcfire_net_tls.a",
            .abi_header = "abi/cfire_net_tls_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/net_tls.cpp", .lang = RuntimeArchiveLang::Cxx},
            },
            .deps = {"rt_core", "net_tcp"},
        },
        RuntimeArchiveSpec{
            .id = "net_ipc",
            .archive_file = "libcfire_net_ipc.a",
            .abi_header = "abi/cfire_net_ipc_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/net_ipc.cpp", .lang = RuntimeArchiveLang::Cxx},
            },
            .deps = {"rt_core", "net_tcp"},
        },
        RuntimeArchiveSpec{
            .id = "net_http",
            .archive_file = "libcfire_net_http.a",
            .abi_header = "abi/cfire_net_http_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/net_http.cpp", .lang = RuntimeArchiveLang::Cxx},
                RuntimeArchiveUnit{.rel_path = "src/net_websocket.cpp", .lang = RuntimeArchiveLang::Cxx},
            },
            .deps = {"rt_core", "net_url", "net_tcp", "net_tls", "web_emscripten"},
        },
        RuntimeArchiveSpec{
            .id = "gfx_raster",
            .archive_file = "libcfire_gfx_raster.a",
            .abi_header = "abi/cfire_gfx_raster_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/gfx_raster.cpp", .lang = RuntimeArchiveLang::Cxx},
            },
            .deps = {"rt_core", "fs"},
            .extra_include_subdirs = {"vendor/stb"},
        },
        RuntimeArchiveSpec{
            .id = "gfx_surface",
            .archive_file = "libcfire_gfx_surface.a",
            .abi_header = "abi/cfire_gfx_surface_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/gfx_surface.cpp", .lang = RuntimeArchiveLang::Cxx},
                RuntimeArchiveUnit{
                    .rel_path = "apple/cfire_surface_ui.metal",
                    .lang = RuntimeArchiveLang::Metal,
                    .metal_symbol = "cfire_surface_metallib",
                    .apple_only = true,
                },
                RuntimeArchiveUnit{
                    .rel_path = "apple/cfire_apple_surface.swift",
                    .lang = RuntimeArchiveLang::Swift,
                    .swift_module = "CfireAppleSurface",
                    .apple_only = true,
                },
            },
            .deps = {"rt_core", "fs", "os", "time", "gfx_raster", "web_emscripten"},
            .extra_include_subdirs = {"vendor/stb"},
            .apple_force_load = true,
            .apple_swift_defines = {"-DCFIRE_APPLE_SURFACE_SWIFT=1"},
        },
        RuntimeArchiveSpec{
            .id = "webui",
            .archive_file = "libcfire_webui.a",
            .abi_header = "abi/cfire_webui_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/webui.cpp", .lang = RuntimeArchiveLang::Cxx},
                RuntimeArchiveUnit{
                    .rel_path = "src/webui_macos_ios.mm",
                    .lang = RuntimeArchiveLang::ObjCxx,
                    .apple_only = true,
                },
            },
            .deps = {"rt_core", "fs", "os", "net_tcp", "net_http", "web_emscripten"},
            .always_defines = {"-DSIMDJSON_DEVELOPMENT_CHECKS=0"},
            .forwarded_defines = {"-DCFIRE_USE_SIMDJSON=1", "-DCFIRE_USE_WEBKITGTK=1"},
            .extra_include_subdirs = {"vendor/simdjson"},
            .apple_force_load = true,
            .forward_include_cflags = true,
        },
        RuntimeArchiveSpec{
            .id = "ai",
            .archive_file = "libcfire_ai.a",
            .abi_header = "abi/cfire_ai_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/ai.cpp", .lang = RuntimeArchiveLang::Cxx},
                RuntimeArchiveUnit{
                    .rel_path = "apple/cfire_apple_ai.swift",
                    .lang = RuntimeArchiveLang::Swift,
                    .swift_module = "CfireAppleAI",
                    .apple_only = true,
                },
            },
            .deps = {"rt_core", "fs", "os", "net_http"},
            .always_defines = {"-DSIMDJSON_DEVELOPMENT_CHECKS=0"},
            .forwarded_defines = {"-DCFIRE_USE_SIMDJSON=1"},
            .extra_include_subdirs = {"vendor/simdjson"},
            .apple_force_load = true,
            .forward_include_cflags = true,
            .apple_swift_defines = {"-DCFIRE_APPLE_AI_SWIFT=1"},
        },
        RuntimeArchiveSpec{
            .id = "tako_local",
            .archive_file = "libcfire_tako_local.a",
            .abi_header = "abi/cfire_tako_abi.h",
            .units = {
                RuntimeArchiveUnit{.rel_path = "src/tako_local.cpp", .lang = RuntimeArchiveLang::Cxx},
            },
            .deps = {"rt_core"},
            .always_defines = {"-DSIMDJSON_DEVELOPMENT_CHECKS=0"},
            .forwarded_defines = {"-DCFIRE_USE_SIMDJSON=1"},
            .extra_include_subdirs = {"vendor/simdjson"},
            .forward_include_cflags = true,
        },
    };
    return kSpecs;
}

[[nodiscard]] CFIRE_INFRA_INLINE auto find_runtime_archive_spec(std::string_view id) -> const RuntimeArchiveSpec* {
    for (const auto& spec : runtime_archive_specs()) {
        if (spec.id == id) return &spec;
    }
    return nullptr;
}

[[nodiscard]] CFIRE_INFRA_INLINE auto resolve_runtime_archive_order(
    const std::vector<std::string>& requested_ids,
    const BuildPlan& plan
) -> std::vector<std::string> {
    const bool is_wasm = is_wasm_triple(plan.target_triple);
    const bool is_win = is_windows_triple(plan.target_triple);
    const bool is_apple = !is_wasm && !is_win && (plan.is_ios || is_apple_triple(plan.target_triple)
#if defined(__APPLE__)
        || plan.target_triple.empty()
#endif
    );

    std::vector<std::string> post_order;
    std::unordered_set<std::string> visiting;
    std::unordered_set<std::string> visited;

    auto spec_allowed = [&](const RuntimeArchiveSpec* spec) -> bool {
        if (!spec) return false;
        if (spec->wasm_only && !is_wasm) return false;
        if (spec->apple_only && !is_apple) return false;
        return true;
    };

    auto dfs = [&](const auto& self, std::string_view id) -> void {
        std::string key(id);
        if (visited.contains(key) || visiting.contains(key)) return;
        const RuntimeArchiveSpec* spec = find_runtime_archive_spec(id);
        if (!spec_allowed(spec)) return;
        visiting.insert(key);
        if (id != "rt_core") {
            self(self, "rt_core");
        }
        for (std::string_view dep_id : spec->deps) {
            self(self, dep_id);
        }
        visiting.erase(key);
        visited.insert(key);
        post_order.push_back(std::move(key));
    };

    for (const auto& req : requested_ids) {
        dfs(dfs, req);
    }
    dfs(dfs, "rt_core");
    if (is_wasm) {
        dfs(dfs, "web_emscripten");
    }

    // Reverse post-order puts high-level dependents FIRST and low-level deps (and rt_core) LAST
    // for single-pass GNU/MinGW static linkers.
    std::reverse(post_order.begin(), post_order.end());
    if (auto it = std::find(post_order.begin(), post_order.end(), "rt_core"); it != post_order.end()) {
        std::rotate(it, it + 1, post_order.end());
    }
    return post_order;
}

[[nodiscard]] CFIRE_INFRA_INLINE auto ensure_runtime_archive(
    std::string_view id,
    const std::filesystem::path& runtime_dir,
    BuildPlan& plan
) -> std::expected<std::filesystem::path, std::string> {
    const RuntimeArchiveSpec* spec = find_runtime_archive_spec(id);
    if (!spec) {
        return std::unexpected(std::format("unknown runtime archive spec '{}'", id));
    }

    const bool is_wasm = is_wasm_triple(plan.target_triple);
    const bool is_win = is_windows_triple(plan.target_triple);
    const bool is_apple = !is_wasm && !is_win && (plan.is_ios || is_apple_triple(plan.target_triple)
#if defined(__APPLE__)
        || plan.target_triple.empty()
#endif
    );

    bool has_swift = false;
    std::vector<const RuntimeArchiveUnit*> active_units;
    for (const auto& u : spec->units) {
        if (detail::runtime_archive_unit_active(u, plan, is_apple, is_wasm)) {
            if (u.lang == RuntimeArchiveLang::Swift) has_swift = true;
            active_units.push_back(&u);
        }
    }
    if (active_units.empty()) {
        return std::unexpected(std::format(
            "runtime archive '{}' has no active translation units for target '{}'",
            id, detail::canonical_runtime_target_triple(plan)));
    }
    if (has_swift) {
        append_swift_runtime_ldflags(plan);
    }

    std::string cxx_compiler;
    std::string c_compiler;
    std::string ar_cmd;
    if (is_wasm) {
        cxx_compiler = plan.emscripten_compiler.empty()
            ? resolve_emscripten_compiler_cfg()
            : plan.emscripten_compiler;
        c_compiler = resolve_emscripten_c_compiler_cfg();
        if (c_compiler.empty() && !cxx_compiler.empty()) {
            c_compiler = cxx_compiler + " -x c";
        }
        if (cxx_compiler.empty()) {
            return std::unexpected("WebAssembly target requires Emscripten (emcc/em++); set EMSDK or CFIRE_EMXX");
        }
        ar_cmd = resolve_archiver("wasm32-unknown-emscripten");
    } else {
        cxx_compiler = resolve_cxx_compiler(plan.target_triple);
        c_compiler = resolve_c_compiler(plan.target_triple);
        ar_cmd = resolve_archiver(plan.target_triple);
    }

    const std::string effective_ios_min = resolve_effective_ios_min(plan.target_triple, plan.ios_min);
    const std::string canonical_triple = detail::canonical_runtime_target_triple(plan);
    const bool dev_debug = is_dev_debug_profile();
    const bool debug_dwarf = g_emit_dsym || g_debug_mode || g_profile_mode;
    const std::string san_set = plan.sanitized ? g_sanitizer_set : std::string{};

    std::vector<std::string> base_cflags;
    if (is_wasm) {
        base_cflags.push_back(plan.sanitized ? sanitizer_opt_flags() : (dev_debug ? "-O0 -g" : "-O2 -DNDEBUG"));
        base_cflags.push_back("-msimd128");
        base_cflags.push_back("-DPLATFORM_WEB");
    } else {
        if (plan.sanitized) {
            base_cflags.push_back(sanitizer_opt_flags());
        } else if (dev_debug) {
            base_cflags.push_back("-O0 -g");
        } else if (debug_dwarf) {
            base_cflags.push_back("-O2 -g");
            if (g_profile_mode) base_cflags.push_back("-fno-omit-frame-pointer");
            base_cflags.push_back("-DNDEBUG");
        } else {
            base_cflags.push_back("-O2 -DNDEBUG");
        }
        if (!is_win) base_cflags.push_back("-fPIC");
        if (!is_win && !is_apple) base_cflags.push_back("-pthread");
        if (!plan.target_triple.empty() && !compiler_is_gcc_driver(cxx_compiler)) {
            base_cflags.push_back("--target=" + plan.target_triple);
        }
        if (!plan.sysroot.empty()) {
            if (is_apple) {
                base_cflags.push_back("-isysroot");
                base_cflags.push_back(bridge::shell_quote(dep_strip_quotes(plan.sysroot)));
            } else {
                base_cflags.push_back("--sysroot=" + bridge::shell_quote(dep_strip_quotes(plan.sysroot)));
            }
        }
        if (plan.is_ios) {
            base_cflags.push_back("-DPLATFORM_IOS=1");
            if (!detail::ios_triple_has_version(plan.target_triple)) {
                base_cflags.push_back(plan.is_ios_sim
                    ? ("-mios-simulator-version-min=" + effective_ios_min)
                    : ("-miphoneos-version-min=" + effective_ios_min));
            }
        }
        std::string macos_min = plan.macos_min.empty()
            ? resolve_effective_macos_min(plan.target_triple, plan.is_ios, is_wasm)
            : plan.macos_min;
        if (!macos_min.empty() && is_macos_target(plan.target_triple, plan.is_ios, is_wasm)) {
            base_cflags.push_back("-mmacosx-version-min=" + macos_min);
        }
    }
    if (has_swift) {
        for (std::string_view sdef : spec->apple_swift_defines) {
            base_cflags.push_back(std::string(sdef));
        }
    }

    base_cflags.push_back("-Wall -Wextra -Wno-parentheses-equality");
    base_cflags.push_back("-I" + bridge::shell_quote(runtime_dir.string()));
    for (std::string_view inc_sub : spec->extra_include_subdirs) {
        auto inc_p = runtime_dir / std::string(inc_sub);
        base_cflags.push_back("-I" + bridge::shell_quote(inc_p.string()));
    }
    for (std::string_view def : spec->always_defines) {
        base_cflags.push_back(std::string(def));
    }
    for (std::string_view fdef : spec->forwarded_defines) {
        if (std::find(plan.cflags.begin(), plan.cflags.end(), fdef) != plan.cflags.end()) {
            base_cflags.push_back(std::string(fdef));
        }
    }
    if (spec->forward_include_cflags) {
        for (std::size_t i = 0; i < plan.cflags.size(); ++i) {
            const auto& fl = plan.cflags[i];
            if (fl == "-I" && i + 1 < plan.cflags.size()) {
                base_cflags.push_back("-I");
                base_cflags.push_back(bridge::shell_quote(dep_strip_quotes(plan.cflags[++i])));
            } else if (fl.starts_with("-I") && fl.size() > 2) {
                base_cflags.push_back("-I" + bridge::shell_quote(dep_strip_quotes(fl.substr(2))));
            }
        }
    }

    std::error_code ec;
    detail::Sha256State st;
    auto feed = [&](std::string_view tag, std::string_view val) {
        st.update(reinterpret_cast<const uint8_t*>(tag.data()), tag.size());
        const char sep1 = ':';
        const char sep2 = '\0';
        st.update(reinterpret_cast<const uint8_t*>(&sep1), 1);
        st.update(reinterpret_cast<const uint8_t*>(val.data()), val.size());
        st.update(reinterpret_cast<const uint8_t*>(&sep2), 1);
    };

    feed("schema", "runtime-archive-v2");
    feed("id", id);
    feed("triple", canonical_triple);
    feed("cxx", compiler_binary_fingerprint(cxx_compiler));
    feed("cc", compiler_binary_fingerprint(c_compiler));
    feed("ar", compiler_binary_fingerprint(ar_cmd));
    feed("ios_min", plan.is_ios ? effective_ios_min : std::string_view{});
    feed("macos_min", plan.macos_min);
    feed("sysroot", plan.sysroot);
    feed("dev_debug", dev_debug ? "1" : "0");
    feed("san", san_set);
    feed("dwarf", debug_dwarf ? "1" : "0");
    feed("rt_hdrs", runtime_headers_fingerprint(runtime_dir));
    for (const auto& f : base_cflags) {
        feed("cf", f);
    }

    std::vector<std::filesystem::path> unit_paths;
    unit_paths.reserve(active_units.size());
    for (const auto* u : active_units) {
        auto up = runtime_dir / std::string(u->rel_path);
        if (!std::filesystem::is_regular_file(up, ec)) {
            return std::unexpected(std::format(
                "runtime archive '{}' unit source not found: '{}'", id, up.string()));
        }
        bool ok = false;
        std::string sha = sha256_file_hex(up, &ok);
        feed("unit", u->rel_path);
        feed("unit_sha", ok ? sha : file_fingerprint_string(up));
        unit_paths.push_back(std::move(up));
    }

    const std::string key = st.final_hex();
    auto cache_root = user_libs_cache_dir();
    auto archive_path = cache_root / key / std::string(spec->archive_file);

    // If a Metal unit exists, ensure plan.compiled_metallib is populated even on archive cache hit
    std::vector<std::filesystem::path> extra_metal_objs;
    std::vector<std::filesystem::path> extra_swift_objs;
    for (std::size_t ui = 0; ui < active_units.size(); ++ui) {
        const auto* u = active_units[ui];
        if (u->lang == RuntimeArchiveLang::Metal) {
            auto m_res = detail::compile_metallib_runtime_object_impl(unit_paths[ui], u->metal_symbol, plan);
            if (!m_res) return std::unexpected(m_res.error());
            extra_metal_objs.push_back(*m_res);
        } else if (u->lang == RuntimeArchiveLang::Swift) {
            auto s_res = detail::compile_swift_runtime_object_impl(unit_paths[ui], u->swift_module, plan);
            if (!s_res) return std::unexpected(s_res.error());
            extra_swift_objs.push_back(*s_res);
        }
    }

    if (std::filesystem::is_regular_file(archive_path, ec) && !ec &&
        std::filesystem::file_size(archive_path, ec) > 0 && !ec) {
        return archive_path;
    }

    std::filesystem::create_directories(archive_path.parent_path(), ec);
    if (ec) {
        return std::unexpected(std::format(
            "failed to create runtime archive cache directory '{}': {}",
            archive_path.parent_path().string(), ec.message()));
    }

    detail::LibDirLockGuard lock(archive_path);
    if (std::filesystem::is_regular_file(archive_path, ec) && !ec &&
        std::filesystem::file_size(archive_path, ec) > 0 && !ec) {
        return archive_path;
    }

    static std::atomic<uint64_t> rt_tmp_seq{0};
    const uint64_t tmp_id = rt_tmp_seq.fetch_add(1, std::memory_order_relaxed);
    std::vector<std::filesystem::path> compiled_tmp_objs;
    std::vector<std::filesystem::path> ar_input_objs;

    auto cleanup_tmps = [&]() {
        std::error_code rec;
        for (const auto& p : compiled_tmp_objs) {
            std::filesystem::remove(p, rec);
        }
    };

    std::size_t swift_idx = 0;
    std::size_t metal_idx = 0;
    for (std::size_t ui = 0; ui < active_units.size(); ++ui) {
        const auto* u = active_units[ui];
        if (u->lang == RuntimeArchiveLang::Swift) {
            ar_input_objs.push_back(extra_swift_objs[swift_idx++]);
            continue;
        }
        if (u->lang == RuntimeArchiveLang::Metal) {
            ar_input_objs.push_back(extra_metal_objs[metal_idx++]);
            continue;
        }

        auto obj_tmp = archive_path.parent_path() /
            std::format("u{}.{}.{}.o", ui, current_pid(), tmp_id);
        compiled_tmp_objs.push_back(obj_tmp);
        ar_input_objs.push_back(obj_tmp);

        std::string cmd = (u->lang == RuntimeArchiveLang::C) ? c_compiler : cxx_compiler;
        if (u->lang == RuntimeArchiveLang::C) {
            cmd += " -std=c11 -Wno-unused-function";
        } else if (u->lang == RuntimeArchiveLang::ObjCxx) {
            cmd += " -std=c++2b -x objective-c++ -fobjc-arc";
        } else {
            cmd += " -std=c++2b";
        }
        for (const auto& f : base_cflags) {
            cmd += " ";
            cmd += f;
        }
        cmd += std::format(" -c {} -o {} 2>&1",
            bridge::shell_quote(unit_paths[ui].string()),
            bridge::shell_quote(obj_tmp.string()));

        int rc = 0;
        std::string out = bridge::run_command_capture(cmd, rc);
        if (rc != 0 || !std::filesystem::is_regular_file(obj_tmp, ec)) {
            cleanup_tmps();
            return std::unexpected(std::format(
                "failed to compile runtime archive '{}' unit '{}':\n{}\nCommand: {}",
                id, u->rel_path, out, cmd));
        }
    }

    auto ar_tmp = std::filesystem::path(std::format("{}.tmp.{}.{}.a",
        archive_path.string(), current_pid(), tmp_id));
    std::string ar_full_cmd = std::format("{} rcs {}", ar_cmd, bridge::shell_quote(ar_tmp.string()));
    for (const auto& obj : ar_input_objs) {
        ar_full_cmd += " ";
        ar_full_cmd += bridge::shell_quote(obj.string());
    }
    ar_full_cmd += " 2>&1";

    int ar_rc = 0;
    std::string ar_out = bridge::run_command_capture(ar_full_cmd, ar_rc);
    cleanup_tmps();
    if (ar_rc != 0 || !std::filesystem::is_regular_file(ar_tmp, ec)) {
        std::filesystem::remove(ar_tmp, ec);
        return std::unexpected(std::format(
            "failed to archive runtime library '{}':\n{}\nCommand: {}",
            id, ar_out, ar_full_cmd));
    }

    std::filesystem::permissions(
        ar_tmp,
        std::filesystem::perms::owner_read | std::filesystem::perms::owner_write |
        std::filesystem::perms::group_read | std::filesystem::perms::others_read,
        std::filesystem::perm_options::replace,
        ec);
    ec.clear();

    std::filesystem::rename(ar_tmp, archive_path, ec);
    if (ec) {
        if (std::filesystem::is_regular_file(archive_path, ec) &&
            std::filesystem::file_size(archive_path, ec) > 0) {
            std::filesystem::remove(ar_tmp, ec);
            return archive_path;
        }
        std::filesystem::remove(ar_tmp, ec);
        return std::unexpected(std::format(
            "failed to commit runtime archive '{}' at '{}': {}",
            id, archive_path.string(), ec.message()));
    }
    return archive_path;
}

#endif // !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_INFRA_IMPL)

} // namespace cfire::build

#undef CFIRE_INFRA_INLINE
