#pragma once
// src/frontend/display_path.hpp — Project / Entry / Library Relative Path Collapsing for Runtime Errors & Traces

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace cfire::frontend {

struct DisplayPathPrefix {
    std::string normalized_prefix; // canonical forward-slash directory ending with '/'
    std::string replacement;       // "" for project_root, or "<lib>/" for external library
};

struct DisplayPathAnchors {
    std::string project_root;                 // normalized, trailing '/'
    std::string pkg_cache_root;               // normalized, trailing '/' (optional)
    std::vector<DisplayPathPrefix> prefixes;  // sorted longest normalized_prefix first
    bool emit_runtime_prefixes = false;       // true only when generated code may carry collapsible paths
};

namespace display_path_detail {

[[nodiscard]] inline auto is_abs_or_drive(std::string_view p) noexcept -> bool {
    if (p.empty()) return false;
    if (p[0] == '/' || p[0] == '\\') return true;
    return p.size() >= 2 && std::isalpha(static_cast<unsigned char>(p[0])) != 0 && p[1] == ':';
}

[[nodiscard]] inline auto to_forward_slashes(std::string_view p) -> std::string {
    std::string out(p);
    std::replace(out.begin(), out.end(), '\\', '/');
    return out;
}

[[nodiscard]] inline auto ensure_trailing_slash(std::string s) -> std::string {
    if (!s.empty() && s.back() != '/') s.push_back('/');
    return s;
}

[[nodiscard]] inline auto ascii_path_eq(char a, char b) noexcept -> bool {
#if defined(_WIN32)
    return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
#else
    return a == b;
#endif
}

[[nodiscard]] inline auto starts_with_prefix(std::string_view path, std::string_view prefix) noexcept -> bool {
    if (prefix.empty() || path.size() < prefix.size()) return false;
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        if (!ascii_path_eq(path[i], prefix[i])) return false;
    }
    return true;
}

[[nodiscard]] inline auto equal_paths(std::string_view a, std::string_view b) noexcept -> bool {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (!ascii_path_eq(a[i], b[i])) return false;
    }
    return true;
}

[[nodiscard]] inline auto normalize_path_str(const std::filesystem::path& p, bool is_dir = false) -> std::string {
    if (p.empty()) return {};
    std::error_code ec;
    std::filesystem::path cand = p;
    if (!cand.is_absolute()) {
        auto abs = std::filesystem::absolute(cand, ec);
        if (!ec && !abs.empty()) cand = std::move(abs);
        ec.clear();
    }
    auto canon = std::filesystem::weakly_canonical(cand, ec);
    std::string out = (!ec && !canon.empty())
        ? canon.generic_string()
        : cand.lexically_normal().generic_string();
    if (is_dir) out = ensure_trailing_slash(std::move(out));
    return out;
}

[[nodiscard]] inline auto home_dir_norm() -> std::string {
    const char* h = std::getenv("HOME");
#if defined(_WIN32)
    if (!h || !*h) h = std::getenv("USERPROFILE");
#endif
    if (!h || !*h) return {};
    return normalize_path_str(std::filesystem::path(h), true);
}

[[nodiscard]] inline auto find_ancestor_build_cf_dir(const std::filesystem::path& start_dir, int max_levels)
    -> std::filesystem::path {
    std::error_code ec;
    std::filesystem::path cur = start_dir;
    if (cur.empty()) {
        cur = std::filesystem::current_path(ec);
        ec.clear();
    }
    std::string norm_home = home_dir_norm();
    std::filesystem::path cur_abs = std::filesystem::weakly_canonical(cur, ec);
    if (ec || cur_abs.empty()) {
        ec.clear();
        cur_abs = std::filesystem::absolute(cur, ec);
    }
    if (cur_abs.empty()) return {};

    for (int depth = 0; depth <= max_levels && !cur_abs.empty(); ++depth) {
        std::string cur_slash = ensure_trailing_slash(cur_abs.generic_string());
        if (!norm_home.empty() && equal_paths(cur_slash, norm_home)) break;
        if (std::filesystem::exists(cur_abs / "build.cf", ec) && !ec) {
            return cur_abs;
        }
        ec.clear();
        auto parent = cur_abs.parent_path();
        if (parent.empty() || parent == cur_abs) break;
        cur_abs = std::move(parent);
    }
    return {};
}

[[nodiscard]] inline auto infer_pkg_cache_root() -> std::string {
    if (const char* xdg = std::getenv("XDG_CACHE_HOME"); xdg && *xdg) {
        return normalize_path_str(std::filesystem::path(xdg) / "cfire" / "pkg", true);
    }
#if defined(_WIN32)
    if (const char* local = std::getenv("LOCALAPPDATA"); local && *local) {
        return normalize_path_str(std::filesystem::path(local) / "cfire" / "pkg", true);
    }
#endif
    if (const char* h = std::getenv("HOME"); h && *h) {
        return normalize_path_str(std::filesystem::path(h) / ".cache" / "cfire" / "pkg", true);
    }
    return {};
}

inline void add_unique_prefix(
    std::vector<DisplayPathPrefix>& out,
    std::string prefix,
    std::string replacement
) {
    if (prefix.empty()) return;
    prefix = ensure_trailing_slash(std::move(prefix));
    for (const auto& existing : out) {
        if (equal_paths(existing.normalized_prefix, prefix)) return;
    }
    out.push_back(DisplayPathPrefix{std::move(prefix), std::move(replacement)});
}

} // namespace display_path_detail

[[nodiscard]] inline auto build_display_path_anchors(
    const std::filesystem::path& entry_file,
    const std::vector<std::string>& extra_source_paths = {},
    const std::filesystem::path& pkg_cache_root = {},
    const std::filesystem::path& runtime_dir = {}
) -> DisplayPathAnchors {
    using namespace display_path_detail;
    DisplayPathAnchors anchors;

    std::filesystem::path entry_parent = entry_file.parent_path();
    std::filesystem::path build_root = find_ancestor_build_cf_dir(entry_parent, 8);
    if (!build_root.empty()) {
        anchors.project_root = normalize_path_str(build_root, true);
    } else if (!entry_parent.empty()) {
        anchors.project_root = normalize_path_str(entry_parent, true);
    } else {
        std::error_code ec;
        anchors.project_root = normalize_path_str(std::filesystem::current_path(ec), true);
    }

    if (!pkg_cache_root.empty()) {
        anchors.pkg_cache_root = normalize_path_str(pkg_cache_root, true);
    } else {
        anchors.pkg_cache_root = infer_pkg_cache_root();
    }

    std::string runtime_norm;
    if (!runtime_dir.empty()) {
        runtime_norm = normalize_path_str(runtime_dir, true);
        add_unique_prefix(anchors.prefixes, runtime_norm + "core/", "core/");
        add_unique_prefix(anchors.prefixes, runtime_norm, "runtime/");
    }

    add_unique_prefix(anchors.prefixes, anchors.project_root, "");

    auto register_extra = [&](std::string_view raw) {
        if (raw.empty() || raw == "<cfire-synthetic>") return;
        std::filesystem::path sp(raw);
        std::string sp_norm = normalize_path_str(sp, false);
        if (sp_norm.empty()) return;
        if (starts_with_prefix(sp_norm, anchors.project_root)) return;
        if (!runtime_norm.empty() && starts_with_prefix(sp_norm, runtime_norm)) return;
        if (!anchors.pkg_cache_root.empty() && starts_with_prefix(sp_norm, anchors.pkg_cache_root)) {
            std::string_view rest = std::string_view(sp_norm).substr(anchors.pkg_cache_root.size());
            auto slash = rest.find('/');
            if (slash != std::string_view::npos && slash > 0) {
                std::string pkg_name(rest.substr(0, slash));
                add_unique_prefix(anchors.prefixes, anchors.pkg_cache_root + pkg_name + "/", pkg_name + "/");
            }
            return;
        }
        std::filesystem::path sp_dir = sp.parent_path();
        if (sp_dir.empty()) return;
        std::filesystem::path lib_root = find_ancestor_build_cf_dir(sp_dir, 4);
        if (lib_root.empty()) {
            std::error_code ec;
            lib_root = std::filesystem::weakly_canonical(sp_dir, ec);
            if (ec || lib_root.empty()) lib_root = sp_dir.lexically_normal();
        }
        std::string lib_dir_norm = normalize_path_str(lib_root, true);
        if (lib_dir_norm.empty()) return;
        std::string label = lib_root.filename().generic_string();
        if (label.empty() || label == "/") {
            add_unique_prefix(anchors.prefixes, lib_dir_norm, "");
        } else {
            add_unique_prefix(anchors.prefixes, lib_dir_norm, label + "/");
        }
    };

    if (!entry_file.empty()) {
        std::string ef = entry_file.string();
        register_extra(ef);
    }
    for (const auto& sp : extra_source_paths) {
        register_extra(sp);
    }

    std::sort(anchors.prefixes.begin(), anchors.prefixes.end(),
        [](const DisplayPathPrefix& a, const DisplayPathPrefix& b) {
            return a.normalized_prefix.size() > b.normalized_prefix.size();
        });

    auto has_dir_or_abs = [](std::string_view p) noexcept -> bool {
        return is_abs_or_drive(p) || p.find('/') != std::string_view::npos || p.find('\\') != std::string_view::npos;
    };
    anchors.emit_runtime_prefixes = has_dir_or_abs(entry_file.generic_string());
    if (!anchors.emit_runtime_prefixes) {
        for (const auto& sp : extra_source_paths) {
            if (has_dir_or_abs(sp)) {
                anchors.emit_runtime_prefixes = true;
                break;
            }
        }
    }

    return anchors;
}

[[nodiscard]] inline auto collapse_display_path(
    std::string_view raw_path,
    const DisplayPathAnchors& anchors
) -> std::string {
    using namespace display_path_detail;
    if (raw_path.empty()) return {};
    if (raw_path == "<unknown>" || raw_path == "<cfire-synthetic>") return std::string(raw_path);

    // Keep single-segment relative filenames untouched (preserves golden codegen tests verbatim).
    if (!is_abs_or_drive(raw_path) &&
        raw_path.find('/') == std::string_view::npos &&
        raw_path.find('\\') == std::string_view::npos &&
        raw_path != "..") {
        return std::string(raw_path);
    }

    std::filesystem::path raw_fs{std::string(raw_path)};
    std::string norm = normalize_path_str(raw_fs, false);
    if (norm.empty()) return to_forward_slashes(raw_path);

    for (const auto& pref : anchors.prefixes) {
        if (starts_with_prefix(norm, pref.normalized_prefix)) {
            std::string_view tail = std::string_view(norm).substr(pref.normalized_prefix.size());
            if (!tail.empty()) {
                return pref.replacement + std::string(tail);
            }
        }
    }

    if (!anchors.pkg_cache_root.empty() && starts_with_prefix(norm, anchors.pkg_cache_root)) {
        std::string_view tail = std::string_view(norm).substr(anchors.pkg_cache_root.size());
        if (!tail.empty()) return std::string(tail);
    }

    for (std::string_view marker : {"/.cfire/cache/pkg/", "/.cfire/cache/deps/", "/cfire/pkg/"}) {
        if (auto pos = norm.find(marker); pos != std::string::npos) {
            std::string_view tail = std::string_view(norm).substr(pos + marker.size());
            if (!tail.empty()) return std::string(tail);
        }
    }

    std::error_code ec;
    std::string cwd_norm = normalize_path_str(std::filesystem::current_path(ec), true);
    if (!cwd_norm.empty() && starts_with_prefix(norm, cwd_norm)) {
        std::string_view tail = std::string_view(norm).substr(cwd_norm.size());
        if (!tail.empty()) return std::string(tail);
    }

    // Never leak full home directories (e.g. /Users/<user>/...) for files outside all anchors.
    std::filesystem::path norm_p(norm);
    std::string fname = norm_p.filename().generic_string();
    std::string pdir = norm_p.parent_path().filename().generic_string();
    if (!pdir.empty() && pdir != "/") {
        return pdir + "/" + fname;
    }
    return fname.empty() ? norm : fname;
}

} // namespace cfire::frontend
