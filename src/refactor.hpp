#pragma once
// src/refactor.hpp — Semantic CLI Renaming & Refactoring Engine for cfire (`cfire refactor rename`)

#ifndef CFIRE_REFACTOR_INLINE
#ifdef CFIRE_SPLIT_TUS
#define CFIRE_REFACTOR_INLINE
#else
#define CFIRE_REFACTOR_INLINE inline
#endif
#endif

#if !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_REFACTOR_IMPL)
#include "lsp.hpp"
#include "build/cache_paths.hpp"
#include "build/toolchain_layout.hpp"
#include <atomic>
#endif
#include <algorithm>
#include <cctype>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#if !defined(_WIN32)
#include <unistd.h>
#endif
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace cfire::refactor {

struct Occurrence {
    std::string file_path;
    int line{0};     // 1-indexed
    int col{0};      // 1-indexed
    int end_col{0};  // 1-indexed
};

struct FileModification {
    std::string file_path;
    std::string original_content;
    std::string modified_content;
    std::vector<Occurrence> occurrences;
};

struct RenameResult {
    bool success{false};
    std::string old_name;
    std::string new_name;
    std::string error;
    std::vector<FileModification> modifications;
    std::size_t total_occurrences{0};
};

[[nodiscard]] CFIRE_REFACTOR_INLINE auto generate_unified_diff(const RenameResult& res) -> std::string;
[[nodiscard]] CFIRE_REFACTOR_INLINE auto to_json(const RenameResult& res) -> std::string;
[[nodiscard]] CFIRE_REFACTOR_INLINE auto plan_rename(
    const std::filesystem::path& target_file,
    int line_1,
    int col_1,
    std::string_view new_name
) -> RenameResult;
[[nodiscard]] CFIRE_REFACTOR_INLINE auto apply_rename(const RenameResult& res) -> std::expected<void, std::string>;

#if !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_REFACTOR_IMPL)

using lsp::detail::is_valid_identifier;
using lsp::detail::check_rename_collision;

// a unified diff that `git apply` / `patch -p1` accept: paths relative to the current directory (when the
// file is under it), 3 lines of context, overlapping hunks merged, and correct line counts.
[[nodiscard]] CFIRE_REFACTOR_INLINE auto generate_unified_diff(const RenameResult& res) -> std::string {
    std::string diff;
    std::error_code ec;
    const auto cwd = std::filesystem::current_path(ec);
    for (const auto& mod : res.modifications) {
        auto orig_lines = lsp::detail::split_lines(mod.original_content);
        auto mod_lines = lsp::detail::split_lines(mod.modified_content);
        if (!mod.original_content.empty() && mod.original_content.ends_with('\n') && !orig_lines.empty() && orig_lines.back().empty()) orig_lines.pop_back();
        if (!mod.modified_content.empty() && mod.modified_content.ends_with('\n') && !mod_lines.empty() && mod_lines.back().empty()) mod_lines.pop_back();

        std::string shown = mod.file_path;
        if (!ec) {
            auto rel = std::filesystem::path(mod.file_path).lexically_relative(cwd);
            if (!rel.empty() && !rel.string().starts_with("..")) shown = rel.generic_string();
        }
        if (shown.starts_with('/')) shown.erase(0, 1);  // `a/<abs path>` instead of `a//<abs path>`
        diff += std::format("--- a/{}\n+++ b/{}\n", shown, shown);

        if (orig_lines.size() != mod_lines.size()) {  // renames keep line structure; anything else gets one hunk
            diff += std::format("@@ -1,{} +1,{} @@\n", orig_lines.size(), mod_lines.size());
            for (const auto& l : orig_lines) diff += "-" + l + "\n";
            for (const auto& l : mod_lines) diff += "+" + l + "\n";
            continue;
        }
        constexpr std::size_t kContext = 3;
        std::vector<std::size_t> changed;
        for (std::size_t i = 0; i < orig_lines.size(); ++i) {
            if (orig_lines[i] != mod_lines[i]) changed.push_back(i);
        }
        std::size_t c = 0;
        while (c < changed.size()) {
            std::size_t lo = changed[c] >= kContext ? changed[c] - kContext : 0;
            std::size_t hi = std::min(orig_lines.size(), changed[c] + kContext + 1);
            std::size_t next = c + 1;
            while (next < changed.size() && changed[next] < hi + kContext) {
                hi = std::min(orig_lines.size(), changed[next] + kContext + 1);
                ++next;
            }
            diff += std::format("@@ -{},{} +{},{} @@\n", lo + 1, hi - lo, lo + 1, hi - lo);
            for (std::size_t k = lo; k < hi; ++k) {
                if (orig_lines[k] == mod_lines[k]) {
                    diff += " " + orig_lines[k] + "\n";
                } else {
                    diff += "-" + orig_lines[k] + "\n";
                    diff += "+" + mod_lines[k] + "\n";
                }
            }
            c = next;
        }
    }
    return diff;
}

[[nodiscard]] CFIRE_REFACTOR_INLINE auto to_json(const RenameResult& res) -> std::string {
    if (!res.success) {
        return std::format(
            R"({{"success":false,"error":"{}"}})" "\n",
            lsp::detail::json_escape(res.error));
    }
    std::string out = "{\n";
    out += "  \"success\": true,\n";
    out += std::format("  \"old_name\": \"{}\",\n", lsp::detail::json_escape(res.old_name));
    out += std::format("  \"new_name\": \"{}\",\n", lsp::detail::json_escape(res.new_name));
    out += std::format("  \"files_modified\": {},\n", res.modifications.size());
    out += std::format("  \"total_occurrences\": {},\n", res.total_occurrences);
    out += "  \"files\": [\n";
    for (std::size_t i = 0; i < res.modifications.size(); ++i) {
        if (i > 0) out += ",\n";
        const auto& mod = res.modifications[i];
        out += "    {\n";
        out += std::format("      \"file\": \"{}\",\n", lsp::detail::json_escape(mod.file_path));
        out += std::format("      \"occurrences_count\": {},\n", mod.occurrences.size());
        out += "      \"occurrences\": [";
        for (std::size_t j = 0; j < mod.occurrences.size(); ++j) {
            if (j > 0) out += ", ";
            const auto& occ = mod.occurrences[j];
            out += std::format(R"({{"line":{},"col":{},"end_col":{}}})", occ.line, occ.col, occ.end_col);
        }
        out += "]\n    }";
    }
    out += "\n  ]\n}\n";
    return out;
}

[[nodiscard]] CFIRE_REFACTOR_INLINE auto plan_rename(
    const std::filesystem::path& target_file,
    int line_1,
    int col_1,
    std::string_view new_name
) -> RenameResult {
    RenameResult res;
    res.new_name = std::string(new_name);

    if (!is_valid_identifier(new_name)) {
        res.error = std::format("cfire/REFACTOR-INVALID-NAME: '{}' is not a valid non-keyword cfire identifier", new_name);
        return res;
    }

    auto raw_txt = build::read_file_text(target_file);
    if (!raw_txt) {
        res.error = std::format("cfire/FILE-NOT-FOUND: {}", raw_txt.error());
        return res;
    }

    auto lines = lsp::detail::split_lines(*raw_txt);
    int line_0 = line_1 - 1;
    int col_0 = col_1 - 1;

    auto sym = lsp::detail::symbol_at_position(lines, line_0, col_0);
    if (sym.name.empty()) {
        res.error = std::format("cfire/REFACTOR-NO-SYMBOL: no renameable identifier found at {}:{}:{}",
            target_file.string(), line_1, col_1);
        return res;
    }

    res.old_name = sym.name;
    if (res.old_name == res.new_name) {
        res.error = std::format("cfire/REFACTOR-NOOP: target symbol is already named '{}'", new_name);
        return res;
    }

    lsp::Server srv;
    std::filesystem::path abs_p = std::filesystem::absolute(target_file).parent_path();
    while (!abs_p.empty() && abs_p != abs_p.parent_path()) {
        std::error_code ec;
        if (std::filesystem::exists(abs_p / "build.cf", ec) ||
            std::filesystem::exists(abs_p / ".git", ec) ||
            std::filesystem::exists(abs_p / ".cfire", ec) ||
            std::filesystem::exists(abs_p / ".vscode", ec) ||
            std::filesystem::exists(abs_p / ".zed", ec)) {
            srv.set_workspace_root(abs_p.string());
            break;
        }
        abs_p = abs_p.parent_path();
    }
    std::string target_uri = lsp::detail::path_to_uri(target_file.string());

    auto occurrences_lsp = srv.find_symbol_occurrences(target_uri, line_0, col_0, sym.name, sym.qualifier);
    if (occurrences_lsp.empty()) {
        res.error = std::format("cfire/REFACTOR-NO-REFS: no references found for '{}'", sym.name);
        return res;
    }

    // Collision detection
    auto ast_res = frontend::parse_source(target_file.string(), *raw_txt);
    if (ast_res) {
        auto ws = srv.resolve_workspace(target_uri, *ast_res);
        auto coll = check_rename_collision(*ast_res, ws, lines, line_0, res.new_name);
        if (coll) {
            res.error = *coll;
            return res;
        }
    }

    std::unordered_map<std::string, std::vector<Occurrence>> by_file;
    std::unordered_set<std::string> seen_occ_keys;
    for (const auto& occ : occurrences_lsp) {
        std::string path = lsp::detail::uri_to_path(occ.uri);
        std::string occ_key = std::format("{}:{}:{}", path, occ.line, occ.start_col);
        if (!seen_occ_keys.insert(occ_key).second) continue;
        Occurrence o;
        o.file_path = path;
        o.line = occ.line + 1;
        o.col = occ.start_col + 1;
        o.end_col = occ.end_col + 1;
        by_file[path].push_back(o);
        res.total_occurrences++;
    }

    for (auto& [path, occs] : by_file) {
        auto file_raw = build::read_file_text(path);
        if (!file_raw) continue;

        FileModification mod;
        mod.file_path = path;
        mod.original_content = *file_raw;
        mod.occurrences = occs;

        auto file_lines = lsp::detail::split_lines(*file_raw);
        // Sort occurrences descending by line and column so string replacements don't offset subsequent indices
        std::sort(occs.begin(), occs.end(), [](const Occurrence& a, const Occurrence& b) {
            if (a.line != b.line) return a.line > b.line;
            return a.col > b.col;
        });

        for (const auto& occ : occs) {
            int ln_idx = occ.line - 1;
            if (ln_idx >= 0 && static_cast<std::size_t>(ln_idx) < file_lines.size()) {
                std::string& cur_line = file_lines[static_cast<std::size_t>(ln_idx)];
                std::size_t sc = static_cast<std::size_t>(occ.col - 1);
                std::size_t ec = static_cast<std::size_t>(occ.end_col - 1);
                if (sc <= cur_line.size() && ec <= cur_line.size() && ec >= sc) {
                    cur_line.replace(sc, ec - sc, res.new_name);
                }
            }
        }

        bool has_crlf = (file_raw->find("\r\n") != std::string::npos);
        std::string eol = has_crlf ? "\r\n" : "\n";

        std::string modded;
        for (std::size_t li = 0; li < file_lines.size(); ++li) {
            modded += file_lines[li];
            if (li + 1 < file_lines.size() || file_raw->ends_with("\n")) {
                modded += eol;
            }
        }
        mod.modified_content = std::move(modded);
        res.modifications.push_back(std::move(mod));
    }

    std::sort(res.modifications.begin(), res.modifications.end(), [](const FileModification& a, const FileModification& b) {
        return a.file_path < b.file_path;
    });

    res.success = true;
    return res;
}

[[nodiscard]] CFIRE_REFACTOR_INLINE auto apply_rename(const RenameResult& res) -> std::expected<void, std::string> {
    if (!res.success) return std::unexpected(res.error);
    if (res.modifications.empty()) return {};

    std::vector<std::string> tmp_files;
    std::vector<std::pair<std::string, std::string>> backups; // {backup_path, target_path}

    auto cleanup_tmps = [&]() {
        for (const auto& tf : tmp_files) {
            std::error_code ec;
            std::filesystem::remove(tf, ec);
        }
    };
    auto cleanup_backups = [&]() {
        for (const auto& [bp, _] : backups) {
            std::error_code ec;
            std::filesystem::remove(bp, ec);
        }
    };

    static std::atomic<std::uint64_t> s_apply_counter{0};
    std::uint64_t op_id = s_apply_counter++;

    // Step 1: Write all new contents to temporary files
    for (std::size_t i = 0; i < res.modifications.size(); ++i) {
        const auto& mod = res.modifications[i];
        auto tmp_file = std::format("{}.tmp_{}_{}_{}", mod.file_path, ::getpid(), op_id, i);
        {
            std::ofstream out(tmp_file, std::ios::binary | std::ios::trunc);
            if (!out) {
                cleanup_tmps();
                return std::unexpected(std::format("failed to write temporary file '{}'", tmp_file));
            }
            out << mod.modified_content;
            out.flush();
            if (!out.good()) {
                cleanup_tmps();
                return std::unexpected(std::format("failed to write data to '{}'", tmp_file));
            }
        }
        tmp_files.push_back(std::move(tmp_file));
    }

    // Step 2: Create backup of every original file before renaming
    for (std::size_t i = 0; i < res.modifications.size(); ++i) {
        const auto& mod = res.modifications[i];
        auto backup_file = std::format("{}.bak_{}_{}_{}", mod.file_path, ::getpid(), op_id, i);
        std::error_code ec;
        if (std::filesystem::exists(mod.file_path, ec)) {
            std::filesystem::copy_file(mod.file_path, backup_file, std::filesystem::copy_options::overwrite_existing, ec);
            if (ec) {
                cleanup_tmps();
                cleanup_backups();
                return std::unexpected(std::format("failed to create backup for '{}': {}", mod.file_path, ec.message()));
            }
            backups.push_back({std::move(backup_file), mod.file_path});
        }
    }

    // Step 3: Rename all temporary files to targets
    std::size_t applied_count = 0;
    for (std::size_t i = 0; i < res.modifications.size(); ++i) {
        const auto& mod = res.modifications[i];
        const auto& tmp_file = tmp_files[i];
        std::error_code ec;
        if (!cfire::build::atomic_replace_file(tmp_file, mod.file_path, ec)) {
            // Rollback already applied files!
            for (std::size_t j = 0; j < applied_count; ++j) {
                const auto& [bp, orig_path] = backups[j];
                std::error_code rbec;
                (void)cfire::build::atomic_replace_file(bp, orig_path, rbec);
            }
            cleanup_tmps();
            cleanup_backups();
            return std::unexpected(std::format("atomic apply failed on '{}': {}. Changes rolled back.", mod.file_path, ec.message()));
        }
        applied_count++;
    }

    // Step 4: All succeeded! Clean up backup files
    cleanup_backups();
    return {};
}

#endif // !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_REFACTOR_IMPL)

} // namespace cfire::refactor

#undef CFIRE_REFACTOR_INLINE
