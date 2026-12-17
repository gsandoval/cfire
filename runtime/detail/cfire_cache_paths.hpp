#pragma once

#include "../cfire_prelude.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <random>
#include <string>
#include <string_view>
#include <utility>

#if !defined(_WIN32)
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace cfire::detail {

// --- Secure temporary storage & per-user caches ---
// Never use a predictable or shared name under the temp directory: on a multi-user machine another
// account can pre-create it (symlink attacks, cache poisoning, reading private documents). Temp data
// lives in a private directory created atomically (mkdtemp, mode 0700) that is removed on scope exit.
class SecureTempDir {
public:
    explicit SecureTempDir(std::string_view prefix = "cfire") {
        std::error_code ec;
        auto base = std::filesystem::temp_directory_path(ec);
        if (ec || base.empty()) base = std::filesystem::current_path(ec);
#if !defined(_WIN32)
        std::string tmpl = (base / (std::string(prefix) + "_XXXXXX")).string();
        if (char* res = ::mkdtemp(tmpl.data())) path_ = res;
#else
        std::random_device rd;
        for (int attempt = 0; attempt < 64 && path_.empty(); ++attempt) {
            rt_fmt::Spec hex_sp;
            hex_sp.zero = true;
            hex_sp.width = 16;
            hex_sp.type = 'x';
            const auto tag = (static_cast<std::uint64_t>(rd()) << 32) ^ rd();
            auto cand = base / rt_fmt::Buf{}.lit(prefix).push('_').fmt(tag, hex_sp).str();
            if (std::filesystem::create_directory(cand, ec)) path_ = cand;  // false if it already exists
        }
#endif
    }
    ~SecureTempDir() {
        if (!path_.empty() && !keep_) {
            std::error_code ec;
            std::filesystem::remove_all(path_, ec);
        }
    }
    SecureTempDir(const SecureTempDir&) = delete;
    SecureTempDir& operator=(const SecureTempDir&) = delete;
    SecureTempDir(SecureTempDir&& o) noexcept
        : path_(std::exchange(o.path_, {})), keep_(std::exchange(o.keep_, false)) {}
    SecureTempDir& operator=(SecureTempDir&& o) noexcept {
        if (this != &o) {
            if (!path_.empty() && !keep_) {
                std::error_code ec;
                std::filesystem::remove_all(path_, ec);
            }
            path_ = std::exchange(o.path_, {});
            keep_ = std::exchange(o.keep_, false);
        }
        return *this;
    }

    [[nodiscard]] auto ok() const noexcept -> bool { return !path_.empty(); }
    [[nodiscard]] auto path() const noexcept -> const std::filesystem::path& { return path_; }
    [[nodiscard]] auto file(std::string_view name) const -> std::filesystem::path { return path_ / name; }
    // Leaves the directory in place (e.g. a build output the caller hands to another process).
    auto release() noexcept -> std::filesystem::path { keep_ = true; return path_; }

private:
    std::filesystem::path path_{};
    bool keep_ = false;
};

inline constexpr std::string_view kCacheMarkerName = ".cfire-cache";

[[nodiscard]] inline auto is_known_cache_entry(std::string_view name) noexcept -> bool {
    if (name == "pch" || name == "bin" || name == "libs" || name == "headers" ||
        name == "ast" || name == "pkg" || name == "std" || name == "doc" || name == "mcp" || name == "test" ||
        name == "emscripten" || name == "ipc" || name == "ipc-test" ||
        name == "test-header-cache" || name == "secure-temp-test" || name == "probes.json") {
        return true;
    }
    return name.starts_with(".write_probe_") || name.starts_with("probes.json.tmp.");
}

[[nodiscard]] inline auto is_same_or_ancestor_path(
    const std::filesystem::path& candidate_anc,
    const std::filesystem::path& target
) -> bool {
    if (candidate_anc.empty() || target.empty()) return false;
    std::error_code aec, tec;
    auto anc = std::filesystem::weakly_canonical(candidate_anc, aec);
    if (aec || anc.empty()) anc = candidate_anc.lexically_normal();
    auto cur = std::filesystem::weakly_canonical(target, tec);
    if (tec || cur.empty()) cur = target.lexically_normal();
    while (!cur.empty()) {
        if (cur == anc) return true;
        auto parent = cur.parent_path();
        if (parent == cur) break;
        cur = std::move(parent);
    }
    return false;
}

[[nodiscard]] inline auto is_dangerous_cache_root(const std::filesystem::path& p) -> bool {
    if (p.empty()) return true;
    std::error_code ec;
    auto st = std::filesystem::symlink_status(p, ec);
    if (std::filesystem::is_symlink(st)) return true;
    auto canon = std::filesystem::weakly_canonical(p, ec);
    if (ec || canon.empty()) canon = p.lexically_normal();
    if (canon == canon.root_path()) return true;
    auto check_home = [&](const char* env_var) -> bool {
        if (const char* v = std::getenv(env_var); v && *v) {
            std::filesystem::path hp(v);
            if (is_same_or_ancestor_path(canon, hp)) return true;
            std::error_code hec;
            auto hcan = std::filesystem::weakly_canonical(hp / ".cfire", hec);
            if (hec || hcan.empty()) hcan = (hp / ".cfire").lexically_normal();
            if (canon == hcan) return true;
        }
        return false;
    };
    if (check_home("HOME")) return true;
#if defined(_WIN32)
    if (check_home("USERPROFILE")) return true;
#endif
    return false;
}

[[nodiscard]] inline auto has_foreign_cache_entries(const std::filesystem::path& root) -> bool {
    std::error_code ec;
    auto st = std::filesystem::symlink_status(root, ec);
    if (!std::filesystem::exists(st)) return false;
    if (std::filesystem::is_symlink(st) || !std::filesystem::is_directory(st)) return true;
    for (const auto& entry : std::filesystem::directory_iterator(root, ec)) {
        if (ec) return true;
        const std::string fname = entry.path().filename().string();
        if (fname == kCacheMarkerName) {
            auto mst = entry.symlink_status(ec);
            if (ec || std::filesystem::is_symlink(mst) || !std::filesystem::is_regular_file(mst)) return true;
            continue;
        }
        if (!is_known_cache_entry(fname)) return true;
    }
    return false;
}

// Read-only resolution of the configured user cache root (`Q63`):
//   CFIRE_CACHE_DIR > $XDG_CACHE_HOME/cfire > OS-native user cache.
[[nodiscard]] inline auto resolve_configured_cache_root() -> std::filesystem::path {
    auto env = [](const char* k) -> std::string {
        const char* v = std::getenv(k);
        return (v && *v) ? std::string(v) : std::string();
    };
    if (auto override_dir = env("CFIRE_CACHE_DIR"); !override_dir.empty()) {
        return std::filesystem::path(override_dir);
    }
#if defined(_WIN32)
    if (auto xdg = env("XDG_CACHE_HOME"); !xdg.empty()) {
        return std::filesystem::path(xdg) / "cfire";
    }
    if (auto la = env("LOCALAPPDATA"); !la.empty()) {
        return std::filesystem::path(la) / "cfire" / "cache";
    }
    if (auto up = env("USERPROFILE"); !up.empty()) {
        return std::filesystem::path(up) / "AppData" / "Local" / "cfire" / "cache";
    }
    if (auto home = env("HOME"); !home.empty()) {
        return std::filesystem::path(home) / ".cache" / "cfire";
    }
#else
    if (auto xdg = env("XDG_CACHE_HOME"); !xdg.empty() && xdg.starts_with("/")) {
        return std::filesystem::path(xdg) / "cfire";
    }
    if (auto home = env("HOME"); !home.empty()) {
#if defined(__APPLE__)
        return std::filesystem::path(home) / "Library" / "Caches" / "cfire";
#else
        return std::filesystem::path(home) / ".cache" / "cfire";
#endif
    }
#endif
    return {};
}

[[nodiscard]] inline auto write_cache_marker(const std::filesystem::path& root) -> bool {
    std::filesystem::path marker = root / kCacheMarkerName;
    std::error_code ec;
    auto mst = std::filesystem::symlink_status(marker, ec);
    if (std::filesystem::is_symlink(mst)) return false;
    if (std::filesystem::exists(mst)) {
        return std::filesystem::is_regular_file(mst);
    }
#if defined(_WIN32)
    std::FILE* fp = ::_wfopen(marker.wstring().c_str(), L"wb");
#else
    std::FILE* fp = std::fopen(marker.c_str(), "wb");
#endif
    if (!fp) return false;
    static constexpr char kHeader[] = "cfire-cache-v1\n";
    const std::size_t wrote = std::fwrite(kHeader, 1, sizeof(kHeader) - 1, fp);
    const int closed = std::fclose(fp);
    if (wrote != sizeof(kHeader) - 1 || closed != 0) return false;
#if !defined(_WIN32)
    ::chmod(marker.c_str(), 0600);
#endif
    return true;
}

[[nodiscard]] inline auto ensure_initialized_cache_root(const std::filesystem::path& root) -> bool {
    if (is_dangerous_cache_root(root)) return false;
    if (has_foreign_cache_entries(root)) return false;
    std::error_code ec;
    std::filesystem::create_directories(root, ec);
    if (ec || !std::filesystem::is_directory(root, ec)) return false;
#if !defined(_WIN32)
    ::chmod(root.c_str(), 0700);
#endif
    return write_cache_marker(root);
}

[[nodiscard]] inline auto fallback_secure_cache_root() -> const std::filesystem::path& {
    static SecureTempDir s_fallback("cfire_cache");
    if (s_fallback.ok()) {
        (void)write_cache_marker(s_fallback.path());
    }
    return s_fallback.path();
}

// Single OS-native / XDG user cache root with mode 0700 and `.cfire-cache` marker; falls back to
// a per-process SecureTempDir rather than any shared or predictable temp-dir name.
[[nodiscard]] inline auto user_cache_dir(std::string_view sub) -> std::filesystem::path {
    std::filesystem::path root = resolve_configured_cache_root();
    if (!ensure_initialized_cache_root(root)) {
        root = fallback_secure_cache_root();
    }
    if (root.empty()) return {};
    if (sub.empty()) return root;
    std::filesystem::path dir = root / sub;
    std::error_code ec;
    auto st = std::filesystem::symlink_status(dir, ec);
    if (std::filesystem::is_symlink(st)) return {};
    std::filesystem::create_directories(dir, ec);
    if (ec || !std::filesystem::is_directory(dir, ec)) return {};
#if !defined(_WIN32)
    ::chmod(dir.c_str(), 0700);
#endif
    return dir;
}

} // namespace cfire::detail
